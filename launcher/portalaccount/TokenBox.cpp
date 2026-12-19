// SPDX-License-Identifier: GPL-3.0-only
#include "TokenBox.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>

#include <utility>

#ifdef Q_OS_WIN
// clang-format off
#include <windows.h>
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

TokenBox::TokenBox(const QString& path) : m_path(path)
{
    QFile file(path);
    if (file.open(QIODevice::ReadOnly))
        m_all = QJsonDocument::fromJson(file.readAll()).object();
}

QString TokenBox::token(const QString& profileId) const
{
    const QString kept = m_all.value(profileId).toObject().value(QStringLiteral("token")).toString();
    return kept.isEmpty() ? QString() : QString::fromUtf8(run(QByteArray::fromBase64(kept.toLatin1()), false));
}

void TokenBox::setToken(const QString& profileId, const QString& token)
{
    setNote(profileId, QStringLiteral("token"),
            token.isEmpty() ? QJsonValue() : QJsonValue(QString::fromLatin1(run(token.toUtf8(), true).toBase64())));
    // A sign-in is not left waiting.
    flush();
}

TokenBox::~TokenBox()
{
    flush();
}

void TokenBox::saveSoon()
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
        flush();
    });
}

void TokenBox::flush()
{
    if (!std::exchange(m_dirty, false))
        return;
    save();
}

QJsonValue TokenBox::note(const QString& profileId, const QString& key) const
{
    return m_all.value(profileId).toObject().value(key);
}

void TokenBox::setNote(const QString& profileId, const QString& key, const QJsonValue& value)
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

void TokenBox::save() const
{
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "The Portal sign-in could not be kept:" << file.errorString();
        return;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(QJsonDocument(m_all).toJson(QJsonDocument::Compact));
    if (!file.commit())
        qWarning() << "The Portal sign-in could not be kept:" << file.errorString();
}

}  // namespace PortalAccount
