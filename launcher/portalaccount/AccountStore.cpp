// SPDX-License-Identifier: GPL-3.0-only
#include "AccountStore.h"

#include <QCoreApplication>
#include <QDebug>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QTimer>
#include <QtConcurrentRun>

#include <utility>

#include "SetAside.h"

#ifdef Q_OS_WIN
// clang-format off
#include <windows.h>
// The launcher is built with WIN32_LEAN_AND_MEAN, which leaves this out of windows.h.
#include <wincrypt.h>
#include <dpapi.h>
// clang-format on
#endif

namespace PortalAccount {

namespace {

#ifdef Q_OS_WIN
QByteArray run(QByteArray in, bool seal)
{
    DATA_BLOB from{ static_cast<DWORD>(in.size()), reinterpret_cast<BYTE*>(in.data()) };
    DATA_BLOB to{};
    const BOOL done = seal ? CryptProtectData(&from, L"Portal Launcher", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to)
                           : CryptUnprotectData(&from, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to);
    if (!done)
        return {};
    const QByteArray out(reinterpret_cast<const char*>(to.pbData), static_cast<qsizetype>(to.cbData));
    LocalFree(to.pbData);
    return out;
}
#else
QByteArray run(QByteArray in, bool)
{
    return in;
}
#endif

}  // namespace

AccountStore::AccountStore(const QString& path)
    : m_file(path, QCoreApplication::translate("PortalAccount::AccountStore", "Your Portal sign-in was in it. It is made again by itself the next time you are online."))
{
    if (const auto data = m_file.read(); data && !takeIn(*data))
        m_file.damaged();
}

bool AccountStore::takeIn(const QByteArray& data) const
{
    const QJsonDocument read = QJsonDocument::fromJson(data);
    if (!read.isObject())
        return false;
    QJsonObject merged = read.object();
    for (const QString& one : m_takenOff) {
        const qsizetype cut = one.indexOf(QLatin1Char('/'));
        QJsonObject entry = merged.value(one.left(cut)).toObject();
        entry.remove(one.mid(cut + 1));
        merged.insert(one.left(cut), entry);
    }
    for (auto account = m_all.begin(); account != m_all.end(); ++account) {
        QJsonObject entry = merged.value(account.key()).toObject();
        const QJsonObject here = account.value().toObject();
        for (auto note = here.begin(); note != here.end(); ++note)
            entry.insert(note.key(), note.value());
        merged.insert(account.key(), entry);
    }
    m_all = merged;
    return true;
}

void AccountStore::lookAgain() const
{
    if (m_file.state() == KeptFile::State::Unreadable)
        m_file.tryAgain([this](const QByteArray& data) { return takeIn(data); });
}

QString AccountStore::token(const QString& profileId) const
{
    lookAgain();
    const QString kept = m_all.value(profileId).toObject().value(QStringLiteral("token")).toString();
    return kept.isEmpty() ? QString() : QString::fromUtf8(run(QByteArray::fromBase64(kept.toLatin1()), false));
}

void AccountStore::setToken(const QString& profileId, const QString& token)
{
    setNote(profileId, QStringLiteral("token"),
            token.isEmpty() ? QJsonValue() : QJsonValue(QString::fromLatin1(run(token.toUtf8(), true).toBase64())));
    // A sign-in is not left waiting.
    flush();
}

struct AccountStore::Writer {
    QMutex lock;
    quint64 newest = 0;

    // Called with any thread; `turn` rises with every write that was asked for. False when it did not work.
    bool write(const QString& path, const QByteArray& bytes, quint64 turn)
    {
        QMutexLocker hold(&lock);
        if (turn < newest)
            return true;
        newest = turn;
        const QString why = KeptFile::save(path, bytes, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        if (!why.isEmpty())
            qWarning() << "The Portal sign-in could not be kept:" << why;
        return why.isEmpty();
    }
};

AccountStore::~AccountStore()
{
    flush();
    // A write on a worker finishes before the box is gone, so the file is whole when the launcher closes.
    if (m_writer)
        QMutexLocker hold(&m_writer->lock);
}

void AccountStore::saveSoon(int wait)
{
    m_dirty = true;
    if (m_planned)
        return;
    QCoreApplication* app = QCoreApplication::instance();
    if (!app)
        return;
    m_planned = true;
    QTimer::singleShot(wait, app, [this, life = std::weak_ptr<int>(m_life)] {
        if (life.expired())
            return;
        m_planned = false;
        flushAside();
    });
}

std::optional<QByteArray> AccountStore::toWrite()
{
    if (!m_dirty)
        return {};
    if (!m_file.ready([this](const QByteArray& data) { return takeIn(data); })) {
        saveSoon(2000);
        return {};
    }
    m_takenOff.clear();
    // Ours from now on: whatever is there next is what was written here, never something to take in.
    m_file.written();
    m_dirty = false;
    if (!m_writer)
        m_writer = std::make_shared<Writer>();
    return QJsonDocument(m_all).toJson(QJsonDocument::Compact);
}

// Still to be written, and said once when it goes on for half a minute.
void AccountStore::notWritten()
{
    if (!m_refused)
        m_refused = QDeadlineTimer(30 * 1000);
    else if (m_refused->hasExpired())
        SetAside::notSaved(m_file.path());
    saveSoon(5000);
}

void AccountStore::flush()
{
    const auto bytes = toWrite();
    if (!bytes)
        return;
    if (m_writer->write(m_file.path(), *bytes, ++m_written))
        m_refused.reset();
    else
        notWritten();
}

void AccountStore::flushAside()
{
    const auto bytes = toWrite();
    if (!bytes)
        return;
    (void)QtConcurrent::run([this, life = std::weak_ptr<int>(m_life), writer = m_writer, path = m_file.path(), bytes = *bytes, turn = ++m_written] {
        const bool worked = writer->write(path, bytes, turn);
        // The box is only touched on the thread it lives on, and only when it is still there.
        QCoreApplication* app = QCoreApplication::instance();
        if (!app)
            return;
        QMetaObject::invokeMethod(
            app,
            [this, life, worked] {
                if (life.expired())
                    return;
                if (worked)
                    m_refused.reset();
                else
                    notWritten();
            },
            Qt::QueuedConnection);
    });
}

QJsonValue AccountStore::note(const QString& profileId, const QString& key) const
{
    lookAgain();
    return m_all.value(profileId).toObject().value(key);
}

void AccountStore::setNote(const QString& profileId, const QString& key, const QJsonValue& value)
{
    if (profileId.isEmpty())
        return;
    lookAgain();
    if (m_file.state() == KeptFile::State::Unreadable) {
        // It may be in the file, and has to be gone from there as well.
        const QString one = profileId + QLatin1Char('/') + key;
        if (value.isNull() || value.isUndefined())
            m_takenOff.insert(one);
        else
            m_takenOff.remove(one);
        m_dirty = true;
        saveSoon(2000);
    }
    QJsonObject entry = m_all.value(profileId).toObject();
    if (value.isNull() || value.isUndefined())
        entry.remove(key);
    else
        entry.insert(key, value);
    if (entry == m_all.value(profileId).toObject())
        return;
    m_all.insert(profileId, entry);
    saveSoon();
    // Nothing can be planned without an application.
    if (!QCoreApplication::instance())
        flush();
}

}  // namespace PortalAccount
