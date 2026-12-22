// SPDX-License-Identifier: GPL-3.0-only
#include "AccountStore.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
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

AccountStore::AccountStore(const QString& path) : m_path(path)
{
    read();
}

void AccountStore::read()
{
    QFile file(m_path);
    m_held = file.exists();
    QJsonObject kept;
    if (m_held) {
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning() << "The Portal sign-ins could not be read:" << file.errorString();
            return;
        }
        const QByteArray bytes = file.readAll();
        if (file.error() != QFileDevice::NoError) {
            qWarning() << "The Portal sign-ins could not be read whole:" << file.errorString();
            return;
        }
        file.close();
        const QJsonDocument doc = QJsonDocument::fromJson(bytes);
        // Damaged: written over only when a copy of it is safe.
        if (!doc.isObject() && SetAside::keep(m_path, QCoreApplication::translate("PortalAccount::AccountStore", "it is damaged")).isEmpty())
            return;
        kept = doc.object();
        m_held = false;
    }
    for (auto account = m_since.constBegin(); account != m_since.constEnd(); ++account) {
        QJsonObject entry = kept.value(account.key()).toObject();
        const QJsonObject changes = account.value().toObject();
        for (auto one = changes.constBegin(); one != changes.constEnd(); ++one) {
            if (one.value().isNull())
                entry.remove(one.key());
            else
                entry.insert(one.key(), one.value());
        }
        kept.insert(account.key(), entry);
    }
    m_since = {};
    m_all = kept;
}

bool AccountStore::mayWrite()
{
    if (m_held)
        read();
    return !m_held;
}

QString AccountStore::token(const QString& profileId) const
{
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

    // Called with any thread; `turn` rises with every write that was asked for.
    void write(const QString& path, const QByteArray& bytes, quint64 turn)
    {
        QMutexLocker hold(&lock);
        if (turn < newest)
            return;
        newest = turn;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            qWarning() << "The Portal sign-in could not be kept:" << file.errorString();
            return;
        }
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        file.write(bytes);
        if (!file.commit())
            qWarning() << "The Portal sign-in could not be kept:" << file.errorString();
    }
};

AccountStore::~AccountStore()
{
    flush();
    // A write on a worker finishes before the box is gone, so the file is whole when the launcher closes.
    if (m_writer)
        QMutexLocker hold(&m_writer->lock);
}

void AccountStore::saveSoon()
{
    m_dirty = true;
    if (m_planned)
        return;
    QCoreApplication* app = QCoreApplication::instance();
    if (!app) {
        flush();
        return;
    }
    m_planned = true;
    QTimer::singleShot(1500, app, [this, life = std::weak_ptr<int>(m_life)] {
        if (life.expired())
            return;
        m_planned = false;
        flushAside();
    });
}

void AccountStore::flush()
{
    // What cannot be written yet waits for the next change, or for the launcher to close.
    if (!m_dirty || !mayWrite())
        return;
    m_dirty = false;
    if (!m_writer)
        m_writer = std::make_shared<Writer>();
    m_writer->write(m_path, QJsonDocument(m_all).toJson(QJsonDocument::Compact), ++m_written);
}

void AccountStore::flushAside()
{
    if (!m_dirty || !mayWrite())
        return;
    m_dirty = false;
    if (!m_writer)
        m_writer = std::make_shared<Writer>();
    (void)QtConcurrent::run([writer = m_writer, path = m_path, bytes = QJsonDocument(m_all).toJson(QJsonDocument::Compact), turn = ++m_written] {
        writer->write(path, bytes, turn);
    });
}

QJsonValue AccountStore::note(const QString& profileId, const QString& key) const
{
    return m_all.value(profileId).toObject().value(key);
}

void AccountStore::setNote(const QString& profileId, const QString& key, const QJsonValue& value)
{
    if (profileId.isEmpty())
        return;
    const bool gone = value.isNull() || value.isUndefined();
    if (m_held) {
        QJsonObject changes = m_since.value(profileId).toObject();
        changes.insert(key, gone ? QJsonValue(QJsonValue::Null) : value);
        m_since.insert(profileId, changes);
        saveSoon();
    }
    QJsonObject entry = m_all.value(profileId).toObject();
    if (gone)
        entry.remove(key);
    else
        entry.insert(key, value);
    if (entry == m_all.value(profileId).toObject())
        return;
    m_all.insert(profileId, entry);
    saveSoon();
}

}  // namespace PortalAccount
