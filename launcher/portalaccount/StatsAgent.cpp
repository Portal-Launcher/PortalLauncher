// SPDX-License-Identifier: GPL-3.0-only
#include "StatsAgent.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>

#include <algorithm>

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
// And the single games it holds it back from.
const QString kHeldGamesNote = QStringLiteral("statsAgent:offGames");
constexpr qsizetype kHeldGamesAtMost = 100;

const QString kJarName = QStringLiteral("portal-stats-agent.jar");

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

QString gameName(const Game& game)
{
    const QString loader = game.loader.trimmed().toLower();
    return (loader.isEmpty() ? QStringLiteral("vanilla") : loader) + QLatin1Char(' ') + game.minecraft.trimmed();
}

bool played(const Game& game)
{
    static const QString games = QStringLiteral(PORTAL_STATS_AGENT_PLAYED);
    const QString name = gameName(game);
    return !name.contains(QLatin1Char('|')) && games.contains(QLatin1Char('|') + name + QLatin1Char('|'));
}

bool isShipped(const QByteArray& jar)
{
    static const QByteArray shipped = QByteArrayLiteral(PORTAL_STATS_AGENT_SHA256);
    return shipped.size() == 64 && QCryptographicHash::hash(jar, QCryptographicHash::Sha256).toHex() == shipped;
}

QString jar()
{
    // the launcher's jars folder; with no launcher around it (a test), the jars folder next to the program
    QString path;
    if (Application* launcher = APPLICATION_DYN) {
        path = launcher->getJarPath(kJarName);
    } else {
        const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("jars/") + kJarName);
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
    QJsonArray games;
    if (kind == QLatin1String("hello")) {
        on = allowedBy(message);
        games = message.value(QStringLiteral("statsAgentOff")).toArray();
    } else if (kind == QLatin1String("statsAgent")) {
        on = message.value(QStringLiteral("on")).toBool(true);  // the switch flipped while the line is open
        games = message.value(QStringLiteral("off")).toArray();
    } else {
        return;
    }
    while (games.size() > kHeldGamesAtMost)
        games.removeLast();
    account.box().setNote(account.id(), kHeldNote, on ? QJsonValue() : QJsonValue(true));
    account.box().setNote(account.id(), kHeldGamesNote, games.isEmpty() ? QJsonValue() : QJsonValue(games));
}

bool allowed(Account& account, const Game& game)
{
    return !account.box().note(account.id(), kHeldNote).toBool() && !account.box().note(account.id(), kHeldGamesNote).toArray().contains(gameName(game));
}

QString heldBack(bool instanceOff, int javaMajor, bool played, bool allowed, bool jarThere)
{
    if (instanceOff)
        return QStringLiteral("this instance has \"No Portal agent\" on");
    if (!played)
        return QStringLiteral("it was not played with this version and loader");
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

QString jarFor(bool instanceOff, int javaMajor, const Game& game, bool allowed, QString* why)
{
    // the jar is read and checked last, and only when nothing else keeps the agent out
    const bool known = played(game);
    QString reason = heldBack(instanceOff, javaMajor, known, allowed, true);
    const QString path = reason.isEmpty() ? jar() : QString();
    if (reason.isEmpty() && path.isEmpty())
        reason = heldBack(instanceOff, javaMajor, known, allowed, false);
    if (why)
        *why = reason;
    return path;
}

QString argument(const QString& jar, const Game& game)
{
    if (jar.contains(QLatin1Char('=')))
        return {};
    const QString name = gameName(game);
    return QStringLiteral("-javaagent:%1=mc=%2,loader=%3").arg(jar, name.section(QLatin1Char(' '), 1), name.section(QLatin1Char(' '), 0, 0));
}

bool isIn(const QStringList& javaArguments)
{
    return std::any_of(javaArguments.cbegin(), javaArguments.cend(),
                       [](const QString& one) { return one.startsWith(QLatin1String("-javaagent:")) && one.contains(kJarName); });
}

}  // namespace PortalAccount::StatsAgent
