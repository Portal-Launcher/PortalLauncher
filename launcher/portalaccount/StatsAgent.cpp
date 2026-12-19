// SPDX-License-Identifier: GPL-3.0-only
#include "StatsAgent.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "Account.h"
#include "AccountStore.h"
#include "Application.h"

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
    // the launcher's jars folder; with no launcher around it (a test), the jars folder next to the program
    const QString name = QStringLiteral("portal-stats-agent.jar");
    QString path;
    if (Application* launcher = APPLICATION_DYN) {
        path = launcher->getJarPath(name);
    } else {
        const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("jars/") + name);
        if (QFileInfo(beside).isFile())
            path = beside;
    }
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

void hear(Account& account, const QJsonObject& message)
{
    const QString kind = message.value(QStringLiteral("t")).toString();
    bool on;
    if (kind == QLatin1String("hello"))
        on = allowedBy(message);
    else if (kind == QLatin1String("statsAgent"))
        on = message.value(QStringLiteral("on")).toBool(true);  // the switch flipped while the line is open
    else
        return;
    account.box().setNote(account.id(), kHeldNote, on ? QJsonValue() : QJsonValue(true));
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

QString jarFor(bool instanceOff, int javaMajor, bool allowed, QString* why)
{
    // the jar is read and checked last, and only when nothing else keeps the agent out
    QString reason = heldBack(instanceOff, javaMajor, allowed, true);
    const QString path = reason.isEmpty() ? jar() : QString();
    if (reason.isEmpty() && path.isEmpty())
        reason = heldBack(instanceOff, javaMajor, allowed, false);
    if (why)
        *why = reason;
    return path;
}

QString argument(const QString& jar)
{
    return QStringLiteral("-javaagent:") + jar;
}

}  // namespace PortalAccount::StatsAgent
