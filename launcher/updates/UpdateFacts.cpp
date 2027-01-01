// SPDX-License-Identifier: GPL-3.0-only
#include "UpdateFacts.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

#include "SafeNames.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverQuery.h"
#include "modplatform/ModIndex.h"

namespace Updates {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("Updates", text);
}

QString text(const QJsonObject& object, const char* name)
{
    return object.value(QLatin1String(name)).toString();
}

qint64 number(const QJsonObject& object, const char* name)
{
    return static_cast<qint64>(object.value(QLatin1String(name)).toDouble());
}

qint64 millis(const QString& iso)
{
    QDateTime when = QDateTime::fromString(iso, Qt::ISODateWithMs);
    if (!when.isValid())
        when = QDateTime::fromString(iso, Qt::ISODate);
    return when.isValid() ? when.toMSecsSinceEpoch() : 0;
}

QStringList strings(const QJsonValue& value)
{
    QStringList out;
    for (const QJsonValue& entry : value.toArray())
        out.append(entry.toString());
    return out;
}

const QStringList& allChannels()
{
    static const QStringList all{ QStringLiteral("release"), QStringLiteral("beta"), QStringLiteral("alpha") };
    return all;
}

// What the sites call the loaders a kind of file is made for, in a hash lookup.
QJsonArray loadersFor(const QString& type, const Discovery::Target& target)
{
    if (type == QLatin1String("resourcepack"))
        return { QStringLiteral("minecraft") };
    if (type == QLatin1String("shader"))
        return { QStringLiteral("iris"), QStringLiteral("optifine"), QStringLiteral("canvas"), QStringLiteral("vanilla") };
    if (type == QLatin1String("datapack"))
        return { QStringLiteral("datapack") };
    // An instance with no loader asks for a build with no loader, which there is none of.
    const QStringList run = loadersThatRun(target.loader, target.mcVersion);
    return run.isEmpty() ? QJsonArray{ target.loader } : QJsonArray::fromStringList(run);
}

bool sharesOne(const QStringList& a, const QStringList& b)
{
    return std::any_of(a.cbegin(), a.cend(), [&b](const QString& one) { return b.contains(one); });
}

QByteArray json(const QJsonObject& object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

}  // namespace

QStringList loadersThatRun(const QString& loader, const QString& mcVersion)
{
    return loader.isEmpty() ? QStringList() : Discovery::usableLoaders(loader, mcVersion);
}

bool fitsGame(const Build& build, const QString& mcVersion)
{
    return build.gameVersions.isEmpty() || mcVersion.isEmpty() || build.gameVersions.contains(mcVersion)
           || build.gameVersions.contains(Discovery::modrinthGameVersion(mcVersion));
}

QList<Build> versionsToShow(QList<Build> builds, const QString& mcVersion, const QString& installedId, qsizetype most)
{
    std::stable_sort(builds.begin(), builds.end(), [&mcVersion](const Build& a, const Build& b) {
        const bool fits = fitsGame(a, mcVersion);
        return fits == fitsGame(b, mcVersion) ? a.published > b.published : fits;
    });
    QList<Build> out = builds.mid(0, most);
    const auto isInstalled = [&installedId](const Build& build) { return build.id == installedId; };
    const auto installed = std::find_if(builds.cbegin(), builds.cend(), isInstalled);
    if (installed != builds.cend() && std::none_of(out.cbegin(), out.cend(), isInstalled)) {
        out.removeLast();
        out.append(*installed);
    }
    return out;
}

QString filePage(const Build& build, const QString& type, const QString& folder, const QString& slug)
{
    const QString kind = type.isEmpty() ? folder.section(QLatin1Char('/'), -1, -1, QString::SectionSkipEmpty) : type;
    const bool resources = kind.startsWith(QLatin1String("resourcepack"));
    const bool shaders = kind.startsWith(QLatin1String("shader"));
    const bool data = kind.startsWith(QLatin1String("datapack"));
    const QString id = Discovery::rawIdOfKey(build.key);
    const bool named = !slug.isEmpty() && slug != build.key;
    if (build.site == QLatin1String("curseforge")) {
        if (!named)
            return QStringLiteral("https://www.curseforge.com/projects/%1").arg(id);
        const QString section = resources ? QStringLiteral("texture-packs") : shaders ? QStringLiteral("shaders") : data ? QStringLiteral("data-packs") : QStringLiteral("mc-mods");
        return QStringLiteral("https://www.curseforge.com/minecraft/%1/%2/files/%3").arg(section, slug, build.id);
    }
    const QString section = resources ? QStringLiteral("resourcepack") : shaders ? QStringLiteral("shader") : data ? QStringLiteral("datapack") : QStringLiteral("mod");
    return QStringLiteral("https://modrinth.com/%1/%2/version/%3").arg(section, named ? slug : id, build.id);
}

QString flameVersionNumber(const QString& displayName, const QStringList& gameVersions)
{
    // CurseForge files are often named the way their jar is: "create-forge-1.20.1-0.5.1.j".
    // What follows the game version is the mod's own version; failing that, the last part that starts with a digit.
    static const QRegularExpression loaderFirst(QStringLiteral("^(neoforge|forge|fabric|quilt)[-_]"), QRegularExpression::CaseInsensitiveOption);
    for (const QString& game : gameVersions) {
        for (const QChar join : { QLatin1Char('-'), QLatin1Char('_'), QLatin1Char('+') }) {
            const QString marker = game + join;
            const qsizetype at = displayName.lastIndexOf(marker);
            if (at >= 0 && at + marker.size() < displayName.size()) {
                QString rest = displayName.mid(at + marker.size());
                rest.remove(loaderFirst);
                if (rest.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive))
                    rest.chop(4);
                return rest;
            }
        }
    }
    static const QRegularExpression tail(QStringLiteral("[-_ ]v?(\\d[\\w.+-]*)$"));
    const QRegularExpressionMatch match = tail.match(displayName);
    if (match.hasMatch() && match.capturedStart(1) > 0)
        return match.captured(1);
    return displayName;
}

QStringList Build::requiredKeys(const QString& loader) const
{
    QStringList out;
    for (const Need& need : needs) {
        const QString wanted = needOn(need.key, loader);
        if (need.kind == QLatin1String("required") && !wanted.isEmpty() && !out.contains(wanted))
            out.append(wanted);
    }
    return out;
}

QStringList needsOn(const QString& key, const QString& loader)
{
    const bool quilt = loader == QLatin1String("quilt");
    if (key.isEmpty() || (!quilt && loader != QLatin1String("fabric")))
        return { key };
    const QString site = Discovery::sourceOfKey(key);
    const auto provider = site == QLatin1String("curseforge") ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
    const QString raw = Discovery::rawIdOfKey(key);
    for (const ModPlatform::OverrideDep& over : ModPlatform::getOverrideDeps()) {
        if (over.provider != provider || (raw != over.fabric && raw != over.quilt))
            continue;
        const QString fabric = Discovery::projectKey(site, over.fabric);
        return quilt ? QStringList{ Discovery::projectKey(site, over.quilt), fabric } : QStringList{ fabric };
    }
    return { key };
}

bool needsOneOf(const Build& build, const QStringList& either)
{
    return std::any_of(build.needs.cbegin(), build.needs.cend(),
                       [&either](const Build::Need& need) { return need.kind == QLatin1String("required") && either.contains(need.key); });
}

QString needOn(const QString& key, const QString& loader, const QSet<QString>& there)
{
    const QStringList either = needsOn(key, loader);
    const auto one = std::find_if(either.cbegin(), either.cend(), [&there](const QString& name) { return there.contains(name); });
    return one != either.cend() ? *one : either.constFirst();
}

Build buildForNeed(const QList<Build>& builds, const QString& versionId, const QStringList& loaders, const QStringList& channels)
{
    const auto rank = [&channels](const Build& build) {
        return (build.loaders.isEmpty() ? 0 : 3) + (build.channel == QLatin1String("release") ? 2 : accepts(channels, build.channel) ? 1 : 0);
    };
    Build best;
    for (const Build& build : builds) {
        if (!build.valid() || !build.listed() || build.fileName.isEmpty())
            continue;
        if (!build.loaders.isEmpty() && std::none_of(loaders.cbegin(), loaders.cend(), [&build](const QString& loader) { return build.loaders.contains(loader); }))
            continue;
        if (!versionId.isEmpty() && build.id == versionId)
            return build;
        if (!best.valid() || rank(build) > rank(best) || (rank(build) == rank(best) && build.published > best.published))
            best = build;
    }
    return best;
}

Build modrinthBuild(const QJsonObject& version)
{
    Build build;
    build.site = QStringLiteral("modrinth");
    build.raw = version;
    build.key = text(version, "project_id");
    build.id = text(version, "id");
    build.number = text(version, "version_number");
    const QString type = text(version, "version_type");
    build.channel = type.isEmpty() ? QStringLiteral("release") : type;
    const QString status = text(version, "status");
    build.status = status.isEmpty() || status == QLatin1String("listed") ? QStringLiteral("listed") : status;
    build.published = millis(text(version, "date_published"));
    build.gameVersions = strings(version.value(QStringLiteral("game_versions")));
    build.loaders = strings(version.value(QStringLiteral("loaders")));
    build.changelog = text(version, "changelog");
    const QJsonArray files = version.value(QStringLiteral("files")).toArray();
    for (const QJsonValue& value : files) {
        const QJsonObject file = value.toObject();
        if (!build.fileName.isEmpty() && !file.value(QStringLiteral("primary")).toBool())
            continue;
        build.fileName = SafeNames::plain(text(file, "filename"));
        build.url = text(file, "url");
        build.size = number(file, "size");
        const QJsonObject hashes = file.value(QStringLiteral("hashes")).toObject();
        build.hashType = hashes.contains(QStringLiteral("sha512")) ? QStringLiteral("sha512") : QStringLiteral("sha1");
        build.hash = text(hashes, build.hashType == QLatin1String("sha512") ? "sha512" : "sha1");
    }
    for (const QJsonValue& value : version.value(QStringLiteral("dependencies")).toArray()) {
        const QJsonObject dependency = value.toObject();
        Build::Need need;
        need.key = text(dependency, "project_id");
        need.versionId = text(dependency, "version_id");
        need.kind = text(dependency, "dependency_type");
        if (!need.key.isEmpty())
            build.needs.append(need);
    }
    return build;
}

Build flameBuild(const QJsonObject& file)
{
    Build build;
    build.site = QStringLiteral("curseforge");
    build.raw = file;
    build.changelogHtml = true;
    const qint64 mod = number(file, "modId");
    build.key = mod > 0 ? Discovery::projectKey(QStringLiteral("curseforge"), QString::number(mod)) : QString();
    const qint64 id = number(file, "id");
    build.id = id > 0 ? QString::number(id) : QString();
    build.number = text(file, "displayName");
    if (build.number.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) || build.number.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
        build.number.chop(4);
    switch (number(file, "releaseType")) {
        case 2:
            build.channel = QStringLiteral("beta");
            break;
        case 3:
            build.channel = QStringLiteral("alpha");
            break;
        default:
            build.channel = QStringLiteral("release");
    }
    // Approved and released are the two states a file can be downloaded in.
    const qint64 fileStatus = number(file, "fileStatus");
    const bool available = !file.contains(QStringLiteral("isAvailable")) || file.value(QStringLiteral("isAvailable")).toBool();
    build.status = available && (fileStatus == 0 || fileStatus == 4 || fileStatus == 10) ? QStringLiteral("listed") : QStringLiteral("unavailable");
    build.published = millis(text(file, "fileDate"));
    build.size = number(file, "fileLength");
    build.fileName = SafeNames::plain(text(file, "fileName"));
    build.url = text(file, "downloadUrl");
    for (const QJsonValue& value : file.value(QStringLiteral("hashes")).toArray()) {
        const QJsonObject hash = value.toObject();
        if (number(hash, "algo") == 1) {
            build.hash = text(hash, "value");
            build.hashType = QStringLiteral("sha1");
        }
    }
    static const QStringList known{ QStringLiteral("forge"), QStringLiteral("neoforge"), QStringLiteral("fabric"), QStringLiteral("quilt") };
    for (const QString& name : strings(file.value(QStringLiteral("gameVersions")))) {
        if (!name.isEmpty() && name.at(0).isDigit())
            build.gameVersions.append(name);
        else if (known.contains(name.toLower()))
            build.loaders.append(name.toLower());
    }
    build.number = flameVersionNumber(build.number, build.gameVersions);
    for (const QJsonValue& value : file.value(QStringLiteral("dependencies")).toArray()) {
        const QJsonObject dependency = value.toObject();
        Build::Need need;
        need.key = Discovery::projectKey(QStringLiteral("curseforge"), QString::number(number(dependency, "modId")));
        switch (number(dependency, "relationType")) {
            case 1:
            case 6:
                need.kind = QStringLiteral("embedded");
                break;
            case 3:
                need.kind = QStringLiteral("required");
                break;
            case 5:
                need.kind = QStringLiteral("incompatible");
                break;
            default:
                need.kind = QStringLiteral("optional");
        }
        if (number(dependency, "modId") > 0)
            build.needs.append(need);
    }
    return build;
}

QStringList channelsFrom(const QString& setting)
{
    QStringList out;
    for (const QJsonValue& value : QJsonDocument::fromJson(setting.toUtf8()).array()) {
        const QString channel = value.toString().toLower();
        if (allChannels().contains(channel) && !out.contains(channel))
            out.append(channel);
    }
    return out.isEmpty() ? allChannels() : out;
}

bool accepts(const QStringList& channels, const QString& channel)
{
    return channels.contains(channel.isEmpty() ? QStringLiteral("release") : channel);
}

QList<Ask> modrinthAsks(const QList<Have>& haves, const Discovery::Target& target, const QStringList& channels, int batch)
{
    // Grouped by hash kind and kind of file, since one request names one of each.
    QMap<QString, QStringList> groups;
    for (const Have& have : haves) {
        if (Discovery::sourceOfKey(have.key) == QLatin1String("curseforge") || have.hash.isEmpty())
            continue;
        const QString format = have.hashFormat.isEmpty() ? QStringLiteral("sha1") : have.hashFormat;
        if (format != QLatin1String("sha1") && format != QLatin1String("sha512"))
            continue;
        QStringList& list = groups[format + QLatin1Char('|') + have.type];
        if (!list.contains(have.hash))
            list.append(have.hash);
    }
    QList<Ask> out;
    const QJsonArray games{ Discovery::modrinthGameVersion(target.mcVersion) };
    QJsonArray types;
    for (const QString& channel : channels)
        types.append(channel);
    for (auto it = groups.constBegin(); it != groups.constEnd(); ++it) {
        const QString format = it.key().section(QLatin1Char('|'), 0, 0);
        const QString type = it.key().section(QLatin1Char('|'), 1);
        const QStringList& all = it.value();
        for (qsizetype at = 0; at < all.size(); at += batch) {
            QJsonArray hashes;
            for (const QString& hash : all.mid(at, batch))
                hashes.append(hash);
            Ask current{ QStringLiteral("modrinth"), QStringLiteral("current"), QStringLiteral("/version_files"),
                         json({ { "hashes", hashes }, { "algorithm", format } }), static_cast<int>(hashes.size()) };
            Ask newest{ QStringLiteral("modrinth"), QStringLiteral("newest"), QStringLiteral("/version_files/update"),
                        json({ { "hashes", hashes }, { "algorithm", format }, { "loaders", loadersFor(type, target) }, { "game_versions", games }, { "version_types", types } }),
                        static_cast<int>(hashes.size()) };
            out.append(current);
            out.append(newest);
        }
    }
    return out;
}

QList<Ask> flameModAsks(const QList<Have>& haves, int batch)
{
    QList<qint64> ids;
    for (const Have& have : haves) {
        if (Discovery::sourceOfKey(have.key) != QLatin1String("curseforge"))
            continue;
        const qint64 id = Discovery::rawIdOfKey(have.key).toLongLong();
        if (id > 0 && !ids.contains(id))
            ids.append(id);
    }
    QList<Ask> out;
    for (qsizetype at = 0; at < ids.size(); at += batch) {
        QJsonArray list;
        for (qint64 id : ids.mid(at, batch))
            list.append(static_cast<double>(id));
        out.append({ QStringLiteral("curseforge"), QStringLiteral("mods"), QStringLiteral("/mods"), json({ { "modIds", list } }), static_cast<int>(list.size()) });
    }
    return out;
}

QList<Ask> flameFileAsks(const QStringList& fileIds, int batch)
{
    QStringList unique;
    for (const QString& id : fileIds) {
        if (id.toLongLong() > 0 && !unique.contains(id))
            unique.append(id);
    }
    QList<Ask> out;
    for (qsizetype at = 0; at < unique.size(); at += batch) {
        QJsonArray list;
        for (const QString& id : unique.mid(at, batch))
            list.append(static_cast<double>(id.toLongLong()));
        out.append({ QStringLiteral("curseforge"), QStringLiteral("files"), QStringLiteral("/mods/files"), json({ { "fileIds", list } }), static_cast<int>(list.size()) });
    }
    return out;
}

QList<Build> parseModrinthVersions(const QByteArray& body)
{
    QList<Build> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).array())
        out.append(modrinthBuild(value.toObject()));
    return out;
}

QList<Have> unknownByHash(const QList<Have>& haves, const QHash<QString, Build>& currentByHash)
{
    QList<Have> out;
    for (const Have& have : haves) {
        if (!have.key.isEmpty() && Discovery::sourceOfKey(have.key) != QLatin1String("curseforge") && !currentByHash.contains(have.hash))
            out.append(have);
    }
    return out;
}

Build newestThatFits(const QList<Build>& builds, const QString& type, const Discovery::Target& target, const QStringList& channels)
{
    Build best;
    for (const Build& build : builds) {
        if (!build.valid() || !build.listed() || build.fileName.isEmpty() || !accepts(channels, build.channel) || !Discovery::versionFits(type, build.gameVersions, build.loaders, target))
            continue;
        if (!best.valid() || build.published > best.published)
            best = build;
    }
    return best;
}

QHash<QString, Build> parseModrinthByHash(const QByteArray& body)
{
    QHash<QString, Build> out;
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        const Build build = modrinthBuild(it.value().toObject());
        if (build.valid())
            out.insert(it.key(), build);
    }
    return out;
}

QHash<QString, QString> flameNewest(const QByteArray& body, const Discovery::Target& target, const QStringList& channels)
{
    QHash<QString, QString> out;
    QList<int> loaders;
    for (const QString& loader : loadersThatRun(target.loader, target.mcVersion)) {
        const int id = Discovery::curseforgeLoaderId(loader);
        if (id > 0)
            loaders.append(id);
    }
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("data")).toArray()) {
        const QJsonObject mod = value.toObject();
        const QString key = Discovery::projectKey(QStringLiteral("curseforge"), QString::number(number(mod, "id")));
        qint64 best = 0;
        for (const QJsonValue& entry : mod.value(QStringLiteral("latestFilesIndexes")).toArray()) {
            const QJsonObject index = entry.toObject();
            if (text(index, "gameVersion") != target.mcVersion)
                continue;
            // Files that are not mods carry no loader; a mod's must be one this instance runs.
            const QJsonValue loader = index.value(QStringLiteral("modLoader"));
            if (!loader.isNull() && !loader.isUndefined() && !loaders.isEmpty() && !loaders.contains(loader.toInt()))
                continue;
            const qint64 release = number(index, "releaseType");
            const QString channel = release == 2 ? QStringLiteral("beta") : release == 3 ? QStringLiteral("alpha") : QStringLiteral("release");
            if (!accepts(channels, channel))
                continue;
            best = std::max(best, number(index, "fileId"));
        }
        if (best > 0)
            out.insert(key, QString::number(best));
    }
    return out;
}

QList<Build> parseFlameFiles(const QByteArray& body)
{
    QList<Build> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("data")).toArray()) {
        const Build build = flameBuild(value.toObject());
        if (build.valid())
            out.append(build);
    }
    return out;
}

Found settle(const QList<Have>& haves,
             const QHash<QString, Build>& currentByKey,
             const QHash<QString, Build>& newestByKey,
             const QStringList& channels,
             const Discovery::Target& target)
{
    Found found;
    for (const Have& have : haves) {
        const auto current = currentByKey.constFind(have.key);
        const auto newest = newestByKey.constFind(have.key);
        if (current == currentByKey.constEnd() && newest == newestByKey.constEnd()) {
            found.unknown.append(have.key);
            continue;
        }
        if (current != currentByKey.constEnd())
            found.current.insert(have.key, current.value());
        if (newest == newestByKey.constEnd() || !newest->valid())
            continue;
        const Build& to = newest.value();
        if (!to.listed()) {
            found.withdrawn.append(have.key);
            continue;
        }
        if (to.id == have.versionId || (!to.hash.isEmpty() && to.hash.compare(have.hash, Qt::CaseInsensitive) == 0))
            continue;
        if (!accepts(channels, to.channel))
            continue;
        // A newer build of an older line is no update: someone on a beta is not offered the release before it.
        if (current != currentByKey.constEnd() && current->published > 0 && to.published > 0 && to.published < current->published)
            continue;
        // Nor is the same version for the other loader this one runs, sent up a minute after the one that is here.
        if (current != currentByKey.constEnd() && current->loaders.contains(target.loader) && !to.loaders.isEmpty() && !to.loaders.contains(target.loader) &&
            shownVersion(shownName(current.value()), have.title).compare(shownVersion(shownName(to), have.title), Qt::CaseInsensitive) == 0)
            continue;
        Offer offer;
        offer.have = have;
        offer.to = to;
        if (current != currentByKey.constEnd()) {
            offer.from = current.value();
            offer.fromKnown = true;
        }
        found.offers.insert(have.key, offer);
    }
    return found;
}

qint64 Backoff::waitFor(const QString& problem, int retryAfterSeconds, int strikes)
{
    qint64 base = 300;
    qint64 cap = 3600;
    if (problem == QLatin1String("rateLimited")) {
        base = std::max(30, retryAfterSeconds);
        cap = std::max<qint64>(base, 3600);
    } else if (problem == QLatin1String("offline")) {
        base = 60;
        cap = 1800;
    } else if (problem == QLatin1String("server")) {
        base = 120;
        cap = 3600;
    }
    qint64 wait = base;
    for (int i = 1; i < strikes && wait < cap; i++)
        wait *= 2;
    return std::min(wait, cap);
}

void Backoff::failed(const QString& problem, int retryAfterSeconds, qint64 now)
{
    m_strikes++;
    m_problem = problem;
    m_until = now + waitFor(problem, retryAfterSeconds, m_strikes) * 1000;
}

void Backoff::succeeded()
{
    m_strikes = 0;
    m_until = 0;
    m_problem.clear();
}

QString fingerprint(const QList<Have>& haves, const Discovery::Target& target, const QStringList& channels)
{
    QStringList lines;
    for (const Have& have : haves)
        lines.append(have.key + QLatin1Char('|') + have.versionId + QLatin1Char('|') + have.hash);
    lines.sort();
    lines.append(target.mcVersion + QLatin1Char('|') + target.loader + QLatin1Char('|') + channels.join(QLatin1Char(',')));
    return QString::fromLatin1(QCryptographicHash::hash(lines.join(QLatin1Char('\n')).toUtf8(), QCryptographicHash::Sha1).toHex());
}

namespace {

QJsonObject saveBuild(const Build& build)
{
    return { { "site", build.site }, { "raw", build.raw }, { "changelog", build.changelog } };
}

Build loadBuild(const QJsonObject& object)
{
    const QJsonObject raw = object.value(QStringLiteral("raw")).toObject();
    Build build = text(object, "site") == QLatin1String("curseforge") ? flameBuild(raw) : modrinthBuild(raw);
    const QString changelog = text(object, "changelog");
    if (!changelog.isEmpty())
        build.changelog = changelog;
    return build;
}

QJsonObject saveHave(const Have& have)
{
    return { { "key", have.key },         { "versionId", have.versionId }, { "versionNumber", have.versionNumber }, { "fileName", have.fileName },
             { "hash", have.hash },       { "hashFormat", have.hashFormat }, { "type", have.type },                 { "title", have.title },
             { "slug", have.slug },       { "origin", have.origin },       { "disabled", have.disabled } };
}

Have loadHave(const QJsonObject& object)
{
    Have have;
    have.key = text(object, "key");
    have.versionId = text(object, "versionId");
    have.versionNumber = text(object, "versionNumber");
    have.fileName = text(object, "fileName");
    have.hash = text(object, "hash");
    have.hashFormat = text(object, "hashFormat");
    have.type = text(object, "type");
    have.title = text(object, "title");
    have.slug = text(object, "slug");
    have.origin = text(object, "origin");
    have.disabled = object.value(QStringLiteral("disabled")).toBool();
    return have;
}

}  // namespace

QByteArray writeSaved(const Saved& saved)
{
    QJsonArray offers;
    for (const Offer& offer : saved.found.offers) {
        QJsonObject entry{ { "have", saveHave(offer.have) }, { "to", saveBuild(offer.to) } };
        if (offer.fromKnown)
            entry.insert(QStringLiteral("from"), saveBuild(offer.from));
        offers.append(entry);
    }
    QJsonArray current;
    for (const Build& build : saved.found.current)
        current.append(saveBuild(build));
    const QJsonObject root{ { "formatVersion", 1 },
                            { "fingerprint", saved.fingerprint },
                            { "checkedAt", static_cast<double>(saved.checkedAt) },
                            { "offers", offers },
                            { "current", current },
                            { "withdrawn", QJsonArray::fromStringList(saved.found.withdrawn) },
                            { "unknown", QJsonArray::fromStringList(saved.found.unknown) } };
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool readSaved(const QByteArray& bytes, Saved* out)
{
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    if (root.value(QStringLiteral("formatVersion")).toInt() != 1)
        return false;
    Saved saved;
    saved.fingerprint = text(root, "fingerprint");
    saved.checkedAt = number(root, "checkedAt");
    for (const QJsonValue& value : root.value(QStringLiteral("offers")).toArray()) {
        const QJsonObject entry = value.toObject();
        Offer offer;
        offer.have = loadHave(entry.value(QStringLiteral("have")).toObject());
        offer.to = loadBuild(entry.value(QStringLiteral("to")).toObject());
        if (entry.contains(QStringLiteral("from"))) {
            offer.from = loadBuild(entry.value(QStringLiteral("from")).toObject());
            offer.fromKnown = offer.from.valid();
        }
        if (offer.to.valid() && !offer.have.key.isEmpty() && SafeNames::isPlain(offer.have.fileName))
            saved.found.offers.insert(offer.have.key, offer);
    }
    for (const QJsonValue& value : root.value(QStringLiteral("current")).toArray()) {
        const Build build = loadBuild(value.toObject());
        if (build.valid())
            saved.found.current.insert(build.key, build);
    }
    saved.found.withdrawn = strings(root.value(QStringLiteral("withdrawn")));
    saved.found.unknown = strings(root.value(QStringLiteral("unknown")));
    *out = saved;
    return true;
}

bool stillFresh(qint64 checkedAt, qint64 now, int hours, qint64 startedAt)
{
    if (checkedAt <= 0)
        return false;
    return hours > 0 ? now - checkedAt < qint64(hours) * 3600 * 1000 : checkedAt >= startedAt;
}

Choices Choices::parse(const QByteArray& bytes)
{
    Choices out;
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    const QJsonObject reasons = root.value(QStringLiteral("reasons")).toObject();
    for (auto it = reasons.constBegin(); it != reasons.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        out.reasons.insert(it.key(), { text(entry, "text"), number(entry, "when") });
    }
    const QJsonObject skips = root.value(QStringLiteral("skips")).toObject();
    for (auto it = skips.constBegin(); it != skips.constEnd(); ++it) {
        if (!it.value().toString().isEmpty())
            out.skips.insert(it.key(), it.value().toString());
    }
    const QJsonObject crashes = root.value(QStringLiteral("crashes")).toObject();
    for (auto it = crashes.constBegin(); it != crashes.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        if (const QString id = text(entry, "id"); !id.isEmpty())
            out.crashes.insert(it.key(), { id, text(entry, "version"), number(entry, "when"), std::max(1, entry.value(QStringLiteral("of")).toInt(1)) });
    }
    return out;
}

QByteArray Choices::write() const
{
    QJsonObject reasonList;
    for (auto it = reasons.constBegin(); it != reasons.constEnd(); ++it)
        reasonList.insert(it.key(), QJsonObject{ { "text", it.value().text }, { "when", static_cast<double>(it.value().when) } });
    QJsonObject skipList;
    for (auto it = skips.constBegin(); it != skips.constEnd(); ++it)
        skipList.insert(it.key(), it.value());
    QJsonObject root{ { "formatVersion", 1 }, { "reasons", reasonList }, { "skips", skipList } };
    QJsonObject crashList;
    for (auto it = crashes.constBegin(); it != crashes.constEnd(); ++it)
        crashList.insert(it.key(), QJsonObject{ { "id", it.value().versionId }, { "version", it.value().version }, { "when", static_cast<double>(it.value().when) }, { "of", it.value().of } });
    if (!crashList.isEmpty())
        root.insert(QStringLiteral("crashes"), crashList);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

int leaveOutAfterCrash(Choices& choices, const QList<WentOut>& out, const QString& culprit, qint64 crashed)
{
    QList<WentOut> marked;
    for (const WentOut& one : out) {
        if (one.key.isEmpty() || one.versionId.isEmpty() || (one.came > 0 && one.came > crashed))
            continue;
        marked.append(one);
    }
    if (!culprit.isEmpty()) {
        const auto named = std::find_if(marked.cbegin(), marked.cend(), [&culprit](const WentOut& one) { return one.fileName.compare(culprit, Qt::CaseInsensitive) == 0; });
        if (named != marked.cend())
            marked = QList<WentOut>{ WentOut(*named) };
    }
    for (const WentOut& one : std::as_const(marked)) {
        choices.skips.insert(pinKey(one.key), one.versionId);
        choices.crashes.insert(pinKey(one.key), { one.versionId, one.version, crashed, static_cast<int>(marked.size()) });
    }
    return static_cast<int>(marked.size());
}

QString pinKey(const QString& key)
{
    if (key.isEmpty())
        return {};
    return Discovery::sourceOfKey(key) == QLatin1String("curseforge") ? QStringLiteral("curseforge:") + Discovery::rawIdOfKey(key)
                                                                      : QStringLiteral("modrinth:") + key;
}

namespace {

// A version name cut where its words meet, each word with what stood before it.
struct Word {
    QString before;
    QString text;
};

QList<Word> wordsOf(QString name)
{
    if (name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive))
        name.chop(4);
    static const QRegularExpression gap(QStringLiteral("[\\s\\-_+|,()\\[\\]]+"));
    QList<Word> out;
    QString before;
    qsizetype at = 0;
    QRegularExpressionMatchIterator it = gap.globalMatch(name);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        if (match.capturedStart() > at)
            out.append({ before, name.mid(at, match.capturedStart() - at) });
        before = match.captured();
        at = match.capturedEnd();
    }
    if (at < name.size())
        out.append({ before, name.mid(at) });
    return out;
}

QSet<QString> lettersOf(const QString& text)
{
    static const QRegularExpression apart(QStringLiteral("[^\\p{L}\\p{N}']+"));
    QSet<QString> out;
    for (const QString& part : text.toLower().split(apart, Qt::SkipEmptyParts)) {
        out.insert(part);
        // A file name has no room for the mark: "Biomes O' Plenty" is biomes-o-plenty, "Let's Do" letsdo.
        if (part.contains(QLatin1Char('\''))) {
            QString bare = part;
            out.insert(bare.remove(QLatin1Char('\'')));
        }
    }
    return out;
}

// Says nothing about which build it is: a loader, a game version, or the mod's own name.
bool saysNothing(const QString& word, const QSet<QString>& titleWords, const QStringList& games)
{
    static const QStringList loaders{ QStringLiteral("neoforge"), QStringLiteral("forge"), QStringLiteral("fabric"), QStringLiteral("quilt"),
                                      QStringLiteral("neo"), QStringLiteral("mc"), QStringLiteral("minecraft") };
    // The yearly ones (26.1, 26.1.2) only with the "mc": plenty of mods are at a 31.0.2 of their own.
    static const QRegularExpression game(QStringLiteral("^((mc)?1\\.([7-9]|\\d{2})|mc(2[6-9]|[3-9]\\d)\\.\\d{1,2})(\\.\\d{1,2})?(\\.x)?$"), QRegularExpression::CaseInsensitiveOption);
    const QString lower = word.toLower();
    if (loaders.contains(lower) || game.match(lower).hasMatch() || games.contains(lower))
        return true;
    static const QRegularExpression letter(QStringLiteral("\\p{L}"));
    const QSet<QString> parts = lettersOf(word);
    // Only marks, like the ampersand of "Slice & Dice": nothing to read.
    if (parts.isEmpty())
        return true;
    for (const QString& part : parts) {
        if (!titleWords.contains(part) || !part.contains(letter))
            return false;
    }
    return true;
}

QString joined(const QList<Word>& words)
{
    QString out;
    for (const Word& word : words) {
        if (!out.isEmpty()) {
            const QString between = word.before.trimmed();
            out += between.isEmpty() ? QStringLiteral(" ") : between.left(1);
        }
        out += word.text;
    }
    return out;
}

}  // namespace

Told tellApart(const QString& from, const QString& to, const QString& title, const QStringList& games)
{
    const QList<Word> a = wordsOf(from);
    const QList<Word> b = wordsOf(to);
    const QSet<QString> titleWords = lettersOf(title);
    auto keep = [&titleWords, &games](const QList<Word>& words) {
        QList<Word> out;
        for (const Word& word : words) {
            if (!saysNothing(word.text, titleWords, games))
                out.append(word);
        }
        return out;
    };
    const QString shortFrom = joined(keep(a));
    const QString shortTo = joined(keep(b));
    if (from.isEmpty() || to.isEmpty() || shortFrom.isEmpty() || shortTo.isEmpty() || shortFrom.compare(shortTo, Qt::CaseInsensitive) == 0)
        return { from, to };
    return { shortFrom, shortTo };
}

QString shownVersion(const QString& name, const QString& title, const QStringList& games)
{
    const QSet<QString> titleWords = lettersOf(title);
    QList<Word> kept;
    for (const Word& word : wordsOf(name)) {
        if (!saysNothing(word.text, titleWords, games))
            kept.append(word);
    }
    // A name that is nothing but what it says nothing about ("1.21.1", "fabric") is shown as it is.
    const QString out = joined(kept);
    return out.isEmpty() ? name : out;
}

QString shownName(const Build& build)
{
    if (build.site == QLatin1String("curseforge")) {
        const QString display = build.raw.value(QStringLiteral("displayName")).toString();
        if (!display.isEmpty())
            return display;
    }
    return build.number;
}

Told told(const Offer& offer)
{
    return tellApart(offer.have.versionNumber, shownName(offer.to), offer.have.title, offer.to.gameVersions + offer.from.gameVersions);
}

QHash<QString, Offer> offersHere(const QHash<QString, Offer>& offers, const QList<Have>& haves)
{
    QHash<QString, Offer> out;
    for (const Have& have : haves) {
        const auto found = offers.constFind(have.key);
        if (found == offers.constEnd() || found->have.versionId != have.versionId)
            continue;
        Offer offer = found.value();
        offer.have = have;
        out.insert(have.key, offer);
    }
    return out;
}

Tally tally(const QHash<QString, Offer>& offers, const std::function<bool(const QString& pinKey)>& pinned, const Choices& choices, bool packManaged)
{
    Tally out;
    for (const Offer& offer : offers) {
        const QString pin = pinKey(offer.have.key);
        if (pinned && pinned(pin)) {
            out.held++;
            out.rowVersions.insert(offer.have.key, told(offer).to);
            continue;
        }
        if (choices.skips.value(pin) == offer.to.id) {
            out.skipped++;
            continue;
        }
        if (packManaged && offer.have.origin == QLatin1String("pack")) {
            out.packSet++;
            continue;
        }
        out.counted.append(offer.have.key);
        out.rowVersions.insert(offer.have.key, told(offer).to);
    }
    out.counted.sort();
    return out;
}

Plan plan(const PlanInput& input)
{
    Plan out;
    auto title = [&input](const QString& key) {
        const QString known = input.titleOf ? input.titleOf(key) : QString();
        return known.isEmpty() ? key : known;
    };
    QHash<QString, const Have*> haves;
    QSet<QString> on;
    QSet<QString> off;
    for (const Have& have : input.haves) {
        haves.insert(have.key, &have);
        (have.disabled ? off : on).insert(have.key);
    }
    // What does for a need in this instance: one that is on before one that is off.
    auto needHere = [&](const QString& key) {
        const QString one = needOn(key, input.target.loader, on);
        return on.contains(one) ? one : needOn(key, input.target.loader, off);
    };
    auto requiredOf = [&](const Build& build) {
        QStringList keys;
        for (const QString& key : build.requiredKeys(input.target.loader)) {
            const QString one = needHere(key);
            if (!keys.contains(one))
                keys.append(one);
        }
        return keys;
    };
    QSet<QString> chosen;
    for (const QString& key : input.chosen) {
        if (input.offers.contains(key))
            chosen.insert(key);
    }
    // What each installed project will need once the chosen updates are in.
    auto needsAfter = [&](const QString& key) -> QList<Build::Need> {
        if (chosen.contains(key))
            return input.offers.value(key).to.needs;
        return input.current.value(key).needs;
    };
    auto neededByOthers = [&](const QString& wanted, const QString& except) {
        for (const Have& have : input.haves) {
            if (have.key == except || have.key == wanted)
                continue;
            for (const Build::Need& need : needsAfter(have.key)) {
                if (need.kind == QLatin1String("required") && needHere(need.key) == wanted)
                    return true;
            }
        }
        return false;
    };

    for (const QString& key : input.chosen) {
        if (!chosen.contains(key))
            continue;
        const Offer& offer = input.offers[key];
        PlanRow row;
        row.key = key;
        row.title = offer.have.title.isEmpty() ? title(key) : offer.have.title;
        row.from = offer.have.versionNumber.isEmpty() && offer.fromKnown ? offer.from.number : offer.have.versionNumber;
        row.to = offer.to.number;
        row.channel = offer.to.channel;
        row.published = offer.to.published;
        row.size = offer.to.size;
        row.changelog = offer.to.changelog;
        row.changelogHtml = offer.to.changelogHtml;
        row.browserOnly = offer.to.browserOnly();

        const QStringList newNeeds = requiredOf(offer.to);
        const QStringList oldNeeds = requiredOf(input.current.value(key));
        for (const QString& need : newNeeds) {
            if (haves.contains(need)) {
                // Somebody switched it off, which is no trouble until now. What the version there now does without, the new
                // one can do without too.
                const Have* there = haves.value(need);
                if (there->disabled && there->type == QLatin1String("mod") && !offer.have.disabled && !oldNeeds.contains(need)) {
                    const QString name = there->title.isEmpty() ? there->fileName : there->title;
                    row.risks.append({ QStringLiteral("needsOff"),
                                       input.bringsNeeds ? tr("It needs %1, which is switched off. The update switches it on.").arg(name)
                                                         : tr("It needs %1, which is switched off.").arg(name),
                                       need });
                }
                continue;
            }
            if (input.bringsNeeds) {
                row.adds.append(need);
                continue;
            }
            const QString name = input.titleOf ? input.titleOf(need) : QString();
            row.risks.append({ QStringLiteral("needsMissing"),
                               name.isEmpty() ? tr("It needs a library that is not in this instance.") : tr("It needs %1, which is not in this instance.").arg(name), QString() });
        }
        for (const QString& old : oldNeeds) {
            if (newNeeds.contains(old) || !haves.contains(old) || chosen.contains(old))
                continue;
            if (!neededByOthers(old, key))
                row.drops.append(old);
        }

        if (input.packManaged && offer.have.origin == QLatin1String("pack"))
            row.risks.append({ QStringLiteral("pack"), tr("The modpack sets this version. The next pack update puts its own back."), QString() });
        for (const Have& other : input.haves) {
            if (other.key == key)
                continue;
            for (const Build::Need& need : needsAfter(other.key)) {
                if (need.key == key && !need.versionId.isEmpty() && need.versionId == offer.have.versionId && need.versionId != offer.to.id) {
                    row.risks.append({ QStringLiteral("needsOld"), tr("%1 needs the version you have now.").arg(title(other.key)), other.key });
                    break;
                }
            }
        }
        if (row.browserOnly)
            row.risks.append({ QStringLiteral("browser"), tr("Its author only allows downloads in a browser. Portal opens the page and picks the file up."), QString() });
        if (row.channel == QLatin1String("beta"))
            row.risks.append({ QStringLiteral("channel"), tr("A beta: newer, and not yet called finished by its author."), QString() });
        else if (row.channel == QLatin1String("alpha"))
            row.risks.append({ QStringLiteral("channel"), tr("An alpha: an early build its author expects to have problems."), QString() });
        if (!offer.to.gameVersions.isEmpty() && !input.target.mcVersion.isEmpty() && !offer.to.gameVersions.contains(input.target.mcVersion)) {
            row.risks.append({ QStringLiteral("game"), tr("Made for Minecraft %1, and this instance runs %2.").arg(offer.to.gameVersions.constFirst(), input.target.mcVersion), QString() });
        } else if (offer.have.type == QLatin1String("mod") && !offer.to.loaders.isEmpty() && !input.target.loader.isEmpty()
                   && !sharesOne(loadersThatRun(input.target.loader, input.target.mcVersion), offer.to.loaders)) {
            row.risks.append({ QStringLiteral("loader"), tr("Made for %1, and this instance runs %2.").arg(offer.to.loaders.join(QStringLiteral(", ")), input.target.loader), QString() });
        }
        if (!offer.to.listed())
            row.risks.append({ QStringLiteral("withdrawn"), tr("Its author took this version down."), QString() });

        for (const QString& add : std::as_const(row.adds)) {
            if (!out.adds.contains(add) && !chosen.contains(add))
                out.adds.append(add);
        }
        for (const QString& drop : std::as_const(row.drops)) {
            if (!out.drops.contains(drop))
                out.drops.append(drop);
        }
        out.size += row.size;
        // A beta is something to know, not a danger; it does not count as one.
        const bool risky = std::any_of(row.risks.cbegin(), row.risks.cend(), [](const Risk& risk) { return risk.kind != QLatin1String("channel"); });
        out.risky += risky ? 1 : 0;
        out.browser += row.browserOnly ? 1 : 0;
        out.rows.append(row);
    }
    // A library one update drops may be one another update brings back in.
    for (const QString& add : std::as_const(out.adds))
        out.drops.removeAll(add);
    std::stable_sort(out.rows.begin(), out.rows.end(), [](const PlanRow& a, const PlanRow& b) { return a.title.compare(b.title, Qt::CaseInsensitive) < 0; });
    return out;
}

}  // namespace Updates
