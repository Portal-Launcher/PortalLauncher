// SPDX-License-Identifier: GPL-3.0-only
#include "PlaySession.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>

namespace PortalAccount {

namespace {

// What the service takes, field by field (src/stats.ts in portal-api). A value it would refuse makes the whole
// session refused, so a value that does not fit is not sent at all.
const QRegularExpression& projectId()
{
    static const QRegularExpression pattern(QStringLiteral("^[\\w.+-]{0,64}$"));
    return pattern;
}
const QRegularExpression& loaderVersionId()
{
    static const QRegularExpression pattern(QStringLiteral("^[\\w.+-]{0,32}$"));
    return pattern;
}
const QRegularExpression& causeId()
{
    static const QRegularExpression pattern(QStringLiteral("^[\\w.:+-]{1,80}$"));
    return pattern;
}
const QRegularExpression& instanceId()
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{40}$"));
    return pattern;
}
const QRegularExpression& playerId()
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{32}$"));
    return pattern;
}

const QStringList& endings()
{
    static const QStringList list{ QStringLiteral("closed"), QStringLiteral("crashed"), QStringLiteral("killed"), QStringLiteral("lost") };
    return list;
}
const QStringList& kinds()
{
    static const QStringList list{ QStringLiteral("single"), QStringLiteral("server"), QStringLiteral("realms"), QStringLiteral("lan") };
    return list;
}

bool fits(const QString& value, const QRegularExpression& pattern)
{
    return pattern.match(value).hasMatch();
}

}  // namespace

QJsonObject Session::record() const
{
    QJsonObject out{ { QStringLiteral("id"), id },
                     { QStringLiteral("start"), static_cast<double>(start) },
                     { QStringLiteral("seconds"), static_cast<double>(std::max<qint64>(0, (end - start) / 1000)) },
                     { QStringLiteral("offset"), offset },
                     { QStringLiteral("pack"), game.name.left(80) },
                     { QStringLiteral("minecraft"), game.minecraft },
                     { QStringLiteral("loader"), game.loader },
                     // For readers that know only this one.
                     { QStringLiteral("crashed"), crashed() } };
    if (fits(instance, instanceId()))
        out.insert(QStringLiteral("instance"), instance);
    if (!source.isEmpty())
        out.insert(QStringLiteral("source"), source);
    if (!game.loaderVersion.isEmpty() && fits(game.loaderVersion, loaderVersionId()))
        out.insert(QStringLiteral("loaderVersion"), game.loaderVersion);
    if (mods >= 0)
        out.insert(QStringLiteral("mods"), std::min(mods, 10000));
    if (endings().contains(ended))
        out.insert(QStringLiteral("ended"), ended);
    if (crashed()) {
        QJsonObject crash;
        if (hasCode && code >= -(1LL << 31) && code <= (1LL << 32) - 1)
            crash.insert(QStringLiteral("code"), static_cast<double>(code));
        if (fits(cause, causeId()))
            crash.insert(QStringLiteral("cause"), cause);
        out.insert(QStringLiteral("crash"), crash);
    }
    if (fixed)
        out.insert(QStringLiteral("fixed"), true);
    if (launchMs > 0 && launchMs <= 3600 * 1000)
        out.insert(QStringLiteral("launchMs"), static_cast<double>(launchMs));
    if (!joins.isEmpty()) {
        QJsonArray places;
        for (const Join& join : joins) {
            if (places.size() >= kJoinsAtMost)
                break;
            if (!kinds().contains(join.kind))
                continue;
            QJsonObject place{ { QStringLiteral("kind"), join.kind } };
            if (join.kind == QLatin1String("server") && !join.host.isEmpty())
                place.insert(QStringLiteral("host"), join.host);
            places.append(place);
        }
        out.insert(QStringLiteral("joins"), places);
    }
    if (!with.isEmpty()) {
        QJsonArray friends;
        for (const QString& one : with) {
            if (friends.size() >= kWithAtMost)
                break;
            if (fits(one, playerId()))
                friends.append(one);
        }
        out.insert(QStringLiteral("with"), friends);
    }
    if (shots >= 0)
        out.insert(QStringLiteral("shots"), std::min(shots, 100000));
    if (memoryMb > 0 && memoryMb <= 1048576)
        out.insert(QStringLiteral("memoryMb"), memoryMb);
    if (java > 0 && java <= 99)
        out.insert(QStringLiteral("java"), java);
    return out;
}

QJsonObject withoutHelp(QJsonObject record)
{
    for (const QString& key : { QStringLiteral("crashed"), QStringLiteral("crash"), QStringLiteral("fixed"), QStringLiteral("memoryMb"), QStringLiteral("java") })
        record.remove(key);
    if (record.value(QStringLiteral("ended")).toString() == QLatin1String("crashed"))
        record.remove(QStringLiteral("ended"));
    return record;
}

QJsonObject Session::mark() const
{
    QJsonObject out = record();
    out.insert(QStringLiteral("seenAt"), static_cast<double>(end));
    out.insert(QStringLiteral("game"), game.json());
    // A host waiting for its check is not in the record yet; the mark keeps only what was checked, the same.
    return out;
}

Session Session::fromMark(const QJsonObject& mark)
{
    Session out;
    out.id = mark.value(QStringLiteral("id")).toString();
    out.start = static_cast<qint64>(mark.value(QStringLiteral("start")).toDouble());
    out.end = static_cast<qint64>(mark.value(QStringLiteral("seenAt")).toDouble());
    out.offset = mark.value(QStringLiteral("offset")).toInt();
    out.game = Game::read(mark.value(QStringLiteral("game")).toObject());
    out.instance = mark.value(QStringLiteral("instance")).toString();
    out.source = mark.value(QStringLiteral("source")).toObject();
    out.ended = mark.value(QStringLiteral("ended")).toString();
    const QJsonObject crash = mark.value(QStringLiteral("crash")).toObject();
    out.hasCode = crash.value(QStringLiteral("code")).isDouble();
    out.code = static_cast<qint64>(crash.value(QStringLiteral("code")).toDouble());
    out.cause = crash.value(QStringLiteral("cause")).toString();
    out.fixed = mark.value(QStringLiteral("fixed")).toBool();
    const auto count = [&mark](const char* key) {
        const QJsonValue value = mark.value(QLatin1String(key));
        return value.isDouble() ? static_cast<qint64>(value.toDouble()) : -1;
    };
    out.mods = static_cast<int>(count("mods"));
    out.launchMs = count("launchMs");
    out.shots = static_cast<int>(count("shots"));
    out.memoryMb = static_cast<int>(count("memoryMb"));
    out.java = static_cast<int>(count("java"));
    for (const auto& value : mark.value(QStringLiteral("joins")).toArray()) {
        const QJsonObject place = value.toObject();
        out.joins.append(Join{ place.value(QStringLiteral("kind")).toString(), place.value(QStringLiteral("host")).toString() });
    }
    for (const auto& value : mark.value(QStringLiteral("with")).toArray())
        out.with.append(value.toString());
    return out;
}

QString instanceKey(const QString& accountId, const QString& instanceId)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(accountId.toUtf8());
    hash.addData(QByteArrayView("\n"));
    hash.addData(instanceId.toUtf8());
    return QString::fromLatin1(hash.result().toHex().left(40));
}

QJsonObject sourceOf(const QString& type, const QString& id, const QString& versionId, const QString& title)
{
    QString site;
    if (type == QLatin1String("modrinth"))
        site = QStringLiteral("modrinth");
    else if (type == QLatin1String("flame"))
        site = QStringLiteral("curseforge");
    else if (type == QLatin1String("ftb"))
        site = QStringLiteral("ftb");
    else if (type == QLatin1String("technic"))
        site = QStringLiteral("technic");
    else
        return {};
    QString project = id.trimmed();
    QString version = versionId.trimmed();
    // A pack installed from a file: what it is called is known, where it is on its site is not.
    if (project.isEmpty() || !fits(project, projectId())) {
        site = QStringLiteral("import");
        project.clear();
        version.clear();
    }
    if (!fits(version, projectId()))
        version.clear();
    return QJsonObject{ { QStringLiteral("site"), site },
                        { QStringLiteral("project"), project },
                        { QStringLiteral("version"), version },
                        { QStringLiteral("title"), title.trimmed().left(100) } };
}

int heapMbOf(const QStringList& javaArguments)
{
    static const QRegularExpression size(QStringLiteral("^-Xmx(\\d{1,15})([kKmMgGtT]?)$"));
    for (auto it = javaArguments.crbegin(); it != javaArguments.crend(); ++it) {
        const auto match = size.match(it->trimmed());
        if (!match.hasMatch())
            continue;
        qint64 bytes = match.captured(1).toLongLong();
        const QString unit = match.captured(2).toLower();
        switch (unit.isEmpty() ? 0 : unit.at(0).toLatin1()) {
            case 't':
                bytes *= 1024;
                [[fallthrough]];
            case 'g':
                bytes *= 1024;
                [[fallthrough]];
            case 'm':
                bytes *= 1024;
                [[fallthrough]];
            case 'k':
                bytes *= 1024;
                break;
            default:
                break;
        }
        return static_cast<int>(std::min<qint64>(bytes / (1024 * 1024), 1 << 30));
    }
    return -1;
}

LogLine readLogLine(const QString& line)
{
    LogLine out;
    if (line.startsWith(QLatin1String("PORTAL_PLAYER "))) {
        static const QRegularExpression player(QStringLiteral("^PORTAL_PLAYER ([0-9a-fA-F-]{36}) [A-Za-z0-9_]{1,16}$"));
        const auto match = player.match(line);
        if (match.hasMatch()) {
            out.says = LogLine::Says::Player;
            out.what = match.captured(1).remove(QLatin1Char('-')).toLower();
        }
        return out;
    }
    // The agent's own marker, when Portal Runtime times the launch.
    if (line.startsWith(QLatin1String("[portal] window-create"))) {
        out.says = LogLine::Says::Window;
        return out;
    }
    // "[12:00:00] [Render thread/INFO]: text", or with the logger after the thread: what comes before the text
    // says who wrote it.
    const qsizetype cut = line.indexOf(QLatin1String("]: "));
    if (cut < 0)
        return out;
    const QStringView who = QStringView(line).left(cut);
    const QStringView text = QStringView(line).mid(cut + 3);
    const bool realms = who.contains(QLatin1String("realms"), Qt::CaseInsensitive);
    if (text.startsWith(QLatin1String("Backend library: LWJGL")) || text.startsWith(QLatin1String("LWJGL Version: "))) {
        out.says = LogLine::Says::Window;
    } else if (text.startsWith(QLatin1String("Starting integrated minecraft server"))) {
        out.says = LogLine::Says::OwnWorld;
    } else if (text.startsWith(QLatin1String("Started serving on "))) {
        out.says = LogLine::Says::OpenedToLan;
    } else if (text.startsWith(QLatin1String("Connecting to "))) {
        static const QRegularExpression address(QStringLiteral("^Connecting to (.+), (\\d{1,5})\\s*$"));
        const auto match = address.match(text.toString());
        if (match.hasMatch()) {
            out.says = realms ? LogLine::Says::Realms : LogLine::Says::Connecting;
            out.what = match.captured(1).trimmed();
        }
    } else if (realms) {
        // Realms said something just before the game connects: the next address is probably a realm's.
        out.says = LogLine::Says::Realms;
    }
    return out;
}

QString publicName(const QString& address)
{
    QString host = address.trimmed().toLower();
    static const QRegularExpression port(QStringLiteral(":\\d{1,5}$"));
    host.remove(port);
    if (host.endsWith(QLatin1Char('.')))
        host.chop(1);
    static const QRegularExpression name(QStringLiteral("^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?(?:\\.[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?)+$"));
    if (host.size() > 253 || !name.match(host).hasMatch())
        return {};
    // The last part is a top-level domain, never a number: that also rules out every IPv4 address.
    static const QRegularExpression number(QStringLiteral("^\\d+$"));
    if (number.match(host.section(QLatin1Char('.'), -1)).hasMatch())
        return {};
    static const QRegularExpression home(
        QStringLiteral("(^|\\.)(localhost|local|lan|home|internal|intranet|corp|private|localdomain|home\\.arpa|arpa|test|invalid|example)$"));
    if (home.match(host).hasMatch())
        return {};
    static const QRegularExpression carried(QStringLiteral("(^|[.-])\\d{1,3}[.-]\\d{1,3}[.-]\\d{1,3}[.-]\\d{1,3}([.-]|$)"));
    if (carried.match(host).hasMatch())
        return {};
    return host;
}

bool privateAddress(const QHostAddress& address)
{
    if (address.isNull() || address == QHostAddress(QHostAddress::AnyIPv6) || address == QHostAddress(QHostAddress::AnyIPv4))
        return true;
    if (address.isLoopback() || address.isLinkLocal() || address.isSiteLocal() || address.isUniqueLocalUnicast() || address.isPrivateUse() ||
        address.isMulticast() || address.isBroadcast())
        return true;
    bool v4 = false;
    const quint32 ip = address.toIPv4Address(&v4);
    if (v4) {
        const quint32 first = ip >> 24;
        if (first == 0 || first == 10 || first == 127)
            return true;
        if ((ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE)
            return true;
        // Shared by a provider among its customers (100.64.0.0/10): not a place anybody else can reach.
        if ((ip >> 22) == 0x191)
            return true;
    }
    return false;
}

bool localAddress(const QString& address)
{
    QString host = address.trimmed().toLower();
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')))
        host = host.mid(1, host.size() - 2);
    const QHostAddress ip(host);
    if (!ip.isNull())
        return privateAddress(ip);
    if (host.endsWith(QLatin1Char('.')))
        host.chop(1);
    static const QRegularExpression home(QStringLiteral("(^|\\.)(localhost|local|lan|home|internal|localdomain|home\\.arpa)$"));
    return home.match(host).hasMatch();
}

}  // namespace PortalAccount
