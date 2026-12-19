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
    QFile file(path);
    if (file.open(QIODevice::ReadOnly))
        m_all = QJsonDocument::fromJson(file.readAll()).object();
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
    if (!std::exchange(m_dirty, false))
        return;
    if (!m_writer)
        m_writer = std::make_shared<Writer>();
    m_writer->write(m_path, QJsonDocument(m_all).toJson(QJsonDocument::Compact), ++m_written);
}

void AccountStore::flushAside()
{
    if (!std::exchange(m_dirty, false))
        return;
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
    QJsonObject entry = m_all.value(profileId).toObject();
    if (value.isNull() || value.isUndefined())
        entry.remove(key);
    else
        entry.insert(key, value);
    if (entry == m_all.value(profileId).toObject())
        return;
    m_all.insert(profileId, entry);
    saveSoon();
}

}  // namespace PortalAccount
