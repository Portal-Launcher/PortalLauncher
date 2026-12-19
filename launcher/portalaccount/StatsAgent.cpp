// SPDX-License-Identifier: GPL-3.0-only
#include "StatsAgent.h"

#include <QCryptographicHash>
#include <QFile>

#include "Account.h"
#include "AccountStore.h"
#include "Application.h"
#include "minecraft/MinecraftInstance.h"

#include "PortalStatsAgentHash.h"

namespace PortalAccount::StatsAgent {

namespace {

// Far more than the agent will ever be (it is about 40 KB): a file this big is not it, and is not read.
constexpr qint64 kJarAtMost = 4 * 1024 * 1024;

// The account note that says the service held the agent back; not there when it lets it in.
const QString kHeldNote = QStringLiteral("statsAgent:off");

}  // namespace

bool javaChecked(int major)
{
    switch (major) {
        case 8:
        case 11:
        case 16:
        case 17:
        case 21:
        case 22:
        case 23:
        case 24:
        case 25:
            return true;
        default:
            return false;
    }
}

bool isShipped(const QByteArray& jar)
{
    static const QByteArray shipped = QByteArrayLiteral(PORTAL_STATS_AGENT_SHA256);
    return shipped.size() == 64 && QCryptographicHash::hash(jar, QCryptographicHash::Sha256).toHex() == shipped;
}

QString jar()
{
    const QString path = APPLICATION->getJarPath(QStringLiteral("portal-stats-agent.jar"));
    if (path.isEmpty())
        return {};
    QFile file(path);
    if (file.size() > kJarAtMost || !file.open(QIODevice::ReadOnly))
        return {};
    return isShipped(file.readAll()) ? path : QString();
}

bool allowedBy(const QJsonObject& hello)
{
    return hello.value(QStringLiteral("statsAgent")).toBool(true);
}

void hear(Account& account, const QJsonObject& hello)
{
    if (hello.value(QStringLiteral("t")).toString() != QLatin1String("hello"))
        return;
    account.box().setNote(account.id(), kHeldNote, allowedBy(hello) ? QJsonValue() : QJsonValue(true));
}

bool allowed(Account& account)
{
    return !account.box().note(account.id(), kHeldNote).toBool();
}

QString heldBack(bool instanceOff, int javaMajor, bool allowed, bool jarThere)
{
    if (instanceOff)
        return QStringLiteral("this instance has \"No Portal agent\" on");
    if (!allowed)
        return QStringLiteral("Portal's service holds it back for now");
    if (javaMajor <= 0)
        return QStringLiteral("the instance's Java version is not known yet");
    if (!javaChecked(javaMajor))
        return QStringLiteral("it is not checked on Java %1 yet").arg(javaMajor);
    if (!jarThere)
        return QStringLiteral("portal-stats-agent.jar is missing or is not the one this Portal shipped");
    return {};
}

QString jarFor(MinecraftInstance* instance, bool allowed, QString* why)
{
    const bool off = instance->settings()->get(QString::fromLatin1(kOffSetting)).toBool();
    const int major = instance->getJavaVersion().major();
    // the jar is read and checked last, and only when nothing else keeps the agent out
    QString reason = heldBack(off, major, allowed, true);
    const QString path = reason.isEmpty() ? jar() : QString();
    if (reason.isEmpty() && path.isEmpty())
        reason = heldBack(off, major, allowed, false);
    if (why)
        *why = reason;
    return path;
}

QString argument(const QString& jar)
{
    return QStringLiteral("-javaagent:") + jar;
}

QString argumentFor(MinecraftInstance* instance, Account& account, QString* why)
{
    const QString path = jarFor(instance, allowed(account), why);
    return path.isEmpty() ? QString() : argument(path);
}

}  // namespace PortalAccount::StatsAgent
