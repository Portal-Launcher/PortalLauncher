// SPDX-License-Identifier: GPL-3.0-only
#include "SealedStore.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMutexLocker>
#include <QSaveFile>
#include <QSysInfo>
#include <QThread>

#include <utility>

#include "KeptFile.h"
#include "SetAside.h"

#ifdef Q_OS_WIN
// clang-format off
#include <windows.h>
// The launcher is built with WIN32_LEAN_AND_MEAN, which leaves these out of windows.h.
#include <wincrypt.h>
#include <dpapi.h>
#include <sddl.h>
// clang-format on
#endif

namespace {

// What is sealed: one byte for the layout, the hash of what it replaced (zeros for nothing), the value.
constexpr char kLayout = '1';
constexpr qsizetype kHash = 32;

QByteArray hashOf(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

#ifdef Q_OS_WIN
std::optional<QByteArray> turn(QByteArray in, bool seal)
{
    DATA_BLOB from{ static_cast<DWORD>(in.size()), reinterpret_cast<BYTE*>(in.data()) };
    DATA_BLOB to{};
    const BOOL done = seal ? CryptProtectData(&from, L"Portal Launcher", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to)
                           : CryptUnprotectData(&from, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to);
    if (!done) {
        const DWORD error = GetLastError();
        qWarning() << "Windows could not" << (seal ? "seal" : "open") << "a saved sign-in, error" << error;
        return std::nullopt;
    }
    QByteArray out(reinterpret_cast<const char*>(to.pbData), static_cast<qsizetype>(to.cbData));
    LocalFree(to.pbData);
    return out;
}

// The user's own number, which stays the same when the user is renamed.
QByteArray windowsUser()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return {};
    QByteArray out;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    QByteArray buffer(static_cast<qsizetype>(size), '\0');
    LPWSTR text = nullptr;
    if (size > 0 && GetTokenInformation(token, TokenUser, buffer.data(), size, &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &text)) {
        out = QString::fromWCharArray(text).toLatin1();
        LocalFree(text);
    }
    CloseHandle(token);
    return out;
}
#endif

}  // namespace

namespace Sealing {

bool works()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

std::optional<QByteArray> seal(const QByteArray& plain)
{
#ifdef Q_OS_WIN
    return turn(plain, true);
#else
    return plain;
#endif
}

std::optional<QByteArray> open(const QByteArray& sealed)
{
#ifdef Q_OS_WIN
    return turn(sealed, false);
#else
    return sealed;
#endif
}

}  // namespace Sealing

bool SealedStore::Entry::replaced(const QByteArray& plain) const
{
    return state == State::Open && (plain.isEmpty() || plain == value || hashOf(plain) == over);
}

SealedStore::SealedStore(const QString& path, Sealer sealer) : m_path(path), m_sealer(std::move(sealer))
{
    read();
}

SealedStore::~SealedStore()
{
    // A sign-out that could not be written yet gets one more try.
    if (!m_forget.isEmpty())
        write({});
}

QString SealedStore::fileName()
{
#ifdef Q_OS_WIN
    const QByteArray user = windowsUser();
    const QByteArray pc = QSysInfo::machineUniqueId();
    if (user.isEmpty() || pc.isEmpty())
        return {};
    return QStringLiteral("sealed-%1.json").arg(QString::fromLatin1(hashOf(pc + '\n' + user).toHex().left(16)));
#else
    return {};
#endif
}

SealedStore::Seen SealedStore::read()
{
    QFile file(m_path);
    if (!file.exists()) {
        m_lost = !m_file.isEmpty();
        return Seen::Fine;
    }
    // Another program, such as a virus scanner, can hold it for a moment.
    for (int attempt = 0; !file.open(QIODevice::ReadOnly); attempt++) {
        if (attempt == 4) {
            qWarning() << "The sealed sign-ins could not be read:" << file.errorString();
            return Seen::Busy;
        }
        QThread::msleep(40);
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        qWarning() << "The sealed sign-ins could not be read whole:" << file.errorString();
        return Seen::Busy;
    }
    file.close();

    const QJsonValue entries = QJsonDocument::fromJson(bytes).object().value(QLatin1String("entries"));
    if (!entries.isObject()) {
        // Damaged: written over only once a copy of it is safe.
        const QByteArray damaged = hashOf(bytes);
        if (damaged != m_setAside) {
            const QString why = QCoreApplication::translate("SealedStore", "The sign-ins saved in it could not be read. Sign in again to carry on.");
            if (!SetAside::keep(m_path, why))
                return Seen::Broken;
            m_setAside = damaged;
        }
        m_lost = true;
        return Seen::Fine;
    }
    m_lost = false;
    m_file.clear();
    const QJsonObject all = entries.toObject();
    for (auto entry = all.constBegin(); entry != all.constEnd(); ++entry)
        m_file.insert(entry.key(), entry.value().toString().toLatin1());
    return Seen::Fine;
}

bool SealedStore::write(const QHash<QString, QByteArray>& add)
{
    // Another copy of Portal may be writing: whoever comes second starts from what the first one wrote.
    QLockFile lock(m_path + QStringLiteral(".lock"));
    if (!lock.tryLock(1000)) {
        qWarning() << "The sealed sign-ins are being written by somebody else.";
        return false;
    }
    if (read() != Seen::Fine)
        return false;
    QHash<QString, QByteArray> next = m_file;
    for (const QString& name : std::as_const(m_forget))
        next.remove(name);
    for (auto one = add.constBegin(); one != add.constEnd(); ++one)
        next.insert(one.key(), one.value());
    if (next == m_file && !m_lost) {
        m_forget.clear();
        return true;
    }

    QJsonObject entries;
    for (auto one = next.constBegin(); one != next.constEnd(); ++one)
        entries.insert(one.key(), QString::fromLatin1(one.value()));
    const QByteArray bytes = QJsonDocument(QJsonObject{ { QStringLiteral("formatVersion"), 1 }, { QStringLiteral("entries"), entries } }).toJson();

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "The sealed sign-ins could not be written:" << file.errorString();
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(bytes);
    if (!file.commit()) {
        qWarning() << "The sealed sign-ins could not be written:" << file.errorString();
        return false;
    }
    QFile check(m_path);
    if (!check.open(QIODevice::ReadOnly) || check.readAll() != bytes) {
        qWarning() << "The sealed sign-ins do not read back as they were written.";
        m_lost = true;
        return false;
    }
    m_file = next;
    m_lost = false;
    m_forget.clear();
    return true;
}

SealedStore::Entry SealedStore::opened(const QString& name)
{
    const auto at = m_file.constFind(name);
    if (at == m_file.constEnd() || m_forget.contains(name))
        return {};
    const auto known = m_known.constFind(name);
    if (known != m_known.constEnd() && known->text == *at)
        return known->entry;

    Entry entry;
    entry.state = State::Closed;
    const QByteArray bytes = QByteArray::fromBase64(*at);
    const std::optional<QByteArray> plain = bytes.isEmpty() || !m_sealer.open ? std::nullopt : m_sealer.open(bytes);
    if (plain && plain->size() > kHash && plain->at(0) == kLayout) {
        entry.state = State::Open;
        entry.over = plain->mid(1, kHash);
        entry.value = plain->mid(1 + kHash);
    } else {
        qWarning() << "A saved entry could not be opened and is left as it is:" << name.section(QLatin1Char(':'), 0, 0);
    }
    m_known.insert(name, Known{ *at, entry });
    return entry;
}

SealedStore::Entry SealedStore::find(const QString& name)
{
    QMutexLocker hold(&m_lock);
    const Entry entry = opened(name);
    if (entry.state == State::Open)
        m_mine.insert(name, entry.value);
    return entry;
}

void SealedStore::tryAgain()
{
    QMutexLocker hold(&m_lock);
    for (auto one = m_known.begin(); one != m_known.end();) {
        if (one->entry.state == State::Closed)
            one = m_known.erase(one);
        else
            ++one;
    }
    if (m_file.isEmpty())
        read();
    // A damaged one is set aside by now. Without a new one in its place, every start would say so again.
    if (m_lost)
        write({});
}

QByteArray SealedStore::sealedBytes(const QString& name)
{
    QMutexLocker hold(&m_lock);
    return m_forget.contains(name) ? QByteArray() : m_file.value(name);
}

std::optional<QByteArray> SealedStore::sealed(const Item& item) const
{
    const QByteArray over = item.replaces.isEmpty() ? QByteArray(kHash, '\0') : hashOf(item.replaces);
    const QByteArray plain = QByteArray(1, kLayout) + over + item.value;
    const std::optional<QByteArray> bytes = m_sealer.seal(plain);
    // Tried at once: one that seals but does not open again would be found out too late.
    if (!bytes || bytes->isEmpty() || !m_sealer.open || m_sealer.open(*bytes).value_or(QByteArray()) != plain) {
        qWarning() << "A saved entry could not be sealed, so it stays where it was:" << item.name.section(QLatin1Char(':'), 0, 0);
        return std::nullopt;
    }
    return bytes->toBase64();
}

bool SealedStore::stands(const Item& item)
{
    if (!seals() || !m_file.contains(item.name))
        return false;
    const Entry entry = opened(item.name);
    if (entry.state != State::Open)
        return false;
    if (entry.value == item.value)
        return entry.replaced(item.replaces);
    // Another copy of Portal kept a newer one, and this one has not changed its own since.
    const auto mine = m_mine.constFind(item.name);
    return mine != m_mine.constEnd() && *mine == item.value;
}

QSet<QString> SealedStore::keep(const QList<Item>& items)
{
    QMutexLocker hold(&m_lock);
    for (const Item& item : items)
        m_forget.remove(item.name);
    const Seen seen = read();
    QSet<QString> safe;
    QHash<QString, QByteArray> add;
    QHash<QString, QByteArray> values;
    for (const Item& item : items) {
        if (!item.sealed.isEmpty()) {
            if (!m_file.contains(item.name))
                add.insert(item.name, item.sealed);
            continue;
        }
        if (stands(item)) {
            safe.insert(item.name);
            continue;
        }
        if (seen != Seen::Fine || !seals())
            continue;
        if (const std::optional<QByteArray> text = sealed(item)) {
            add.insert(item.name, *text);
            values.insert(item.name, item.value);
        }
    }
    // Busy: the file is there, and what was read from it earlier in this run still is what it says.
    if (seen != Seen::Fine)
        return seen == Seen::Busy ? safe : QSet<QString>();
    if (add.isEmpty() && !m_lost && m_forget.isEmpty())
        return safe;
    const bool lost = m_lost;
    if (!write(add))
        return lost || m_lost ? QSet<QString>() : safe;
    for (auto one = values.constBegin(); one != values.constEnd(); ++one) {
        safe.insert(one.key());
        m_mine.insert(one.key(), one.value());
    }
    // Remembered as it was sealed, so it is not opened again.
    for (const Item& item : items) {
        if (values.contains(item.name)) {
            Entry entry;
            entry.state = State::Open;
            entry.value = item.value;
            entry.over = item.replaces.isEmpty() ? QByteArray(kHash, '\0') : hashOf(item.replaces);
            m_known.insert(item.name, Known{ m_file.value(item.name), entry });
        }
    }
    return safe;
}

bool SealedStore::forget(const QStringList& names)
{
    QMutexLocker hold(&m_lock);
    for (const QString& name : names) {
        m_known.remove(name);
        m_mine.remove(name);
        if (m_file.contains(name))
            m_forget.insert(name);
    }
    if (!names.isEmpty()) {
        // Also out of the copies that were set aside. One that says nothing any more goes whole.
        KeptFile::cleanCopies(m_path, [&names](const QByteArray& bytes) -> std::optional<QByteArray> {
            QJsonObject root = QJsonDocument::fromJson(bytes).object();
            QJsonObject entries = root.value(QLatin1String("entries")).toObject();
            const qsizetype before = entries.size();
            for (const QString& name : names)
                entries.remove(name);
            if (entries.isEmpty())
                return std::nullopt;
            if (entries.size() == before)
                return bytes;
            root.insert(QStringLiteral("entries"), entries);
            return QJsonDocument(root).toJson();
        });
    }
    return m_forget.isEmpty() || write({});
}
