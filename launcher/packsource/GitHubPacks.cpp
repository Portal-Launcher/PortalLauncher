// SPDX-License-Identifier: GPL-3.0-only
#include "GitHubPacks.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

#include "SafeNames.h"
#include "minecraft/ModLoaderType.h"

namespace GitHubPacks {

namespace {

QString text(const QJsonObject& object, const char* key)
{
    return object.value(QLatin1String(key)).toString();
}

bool isMrpack(const QString& name)
{
    return name.endsWith(QLatin1String(".mrpack"), Qt::CaseInsensitive);
}

bool isPack(const QString& name)
{
    return isMrpack(name) || name.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive);
}

// A zip beside a release can be many things. These say themselves that they are no CurseForge pack.
bool otherZip(const QString& name)
{
    static const QRegularExpression words(
        QStringLiteral("(?:^|[^a-z])(?:servers?|serverpack|server_?files|sources?|src|resource[-_ ]?packs?|texture[-_ ]?packs?|shaders?|data[-_ ]?packs?|multimc|mmc|prism|technic)(?:[^a-z]|$)"),
        QRegularExpression::CaseInsensitiveOption);
    return words.match(name).hasMatch();
}

bool safeAddress(const QUrl& url)
{
#ifdef LAUNCHER_UI_DRIVER
    // The stand-in of the scripted runs, which is this PC.
    if (url.scheme() == QLatin1String("http") && url.host() == QLatin1String("127.0.0.1"))
        return true;
#endif
    return url.scheme() == QLatin1String("https") && !url.host().isEmpty();
}

// The pages GitHub has where an owner's name would be.
bool isGitHubsOwn(const QString& owner)
{
    static const QSet<QString> own{ "about",   "apps",  "collections", "contact",       "customer-stories", "enterprise", "explore", "features", "gist",  "issues",
                                    "join",    "login", "marketplace", "notifications", "orgs",             "pricing",    "pulls",   "search",   "security", "settings",
                                    "site",    "sponsors", "stars",    "topics",        "trending",         "users" };
    return own.contains(owner);
}

// "My-Pack-Fabric-1.4.0+mc1.21.mrpack" without what changes from one release to the next.
QString shapeOf(const QString& file)
{
    static const QRegularExpression stage(QStringLiteral("(?<![a-z])(?:alpha|beta|rc|pre|release|hotfix)(?![a-z])"));
    static const QRegularExpression number(QStringLiteral("v?\\d+(?:[._]\\d+)*[a-z]?(?![a-z])"));
    static const QRegularExpression gaps(QStringLiteral("[-_ .+()\\[\\]]+"));
    QString shape = file.toLower();
    shape.replace(stage, QStringLiteral("-"));
    shape.replace(number, QStringLiteral("-"));
    shape.replace(gaps, QStringLiteral("-"));
    return shape;
}

// Only what the file's name says outright: "fabric", and "mc1.21.1". Anything else could be the pack's own version.
QStringList loadersIn(const QString& file)
{
    static const QRegularExpression word(QStringLiteral("(?<![a-z])(neoforge|forge|fabric|quilt)(?![a-z])"), QRegularExpression::CaseInsensitiveOption);
    QStringList out;
    for (auto it = word.globalMatch(file); it.hasNext();) {
        if (const QString loader = it.next().captured(1).toLower(); !out.contains(loader))
            out.append(loader);
    }
    return out;
}

QStringList gamesIn(const QString& file)
{
    static const QRegularExpression game(QStringLiteral("(?<![a-z])(?:mc|minecraft)[-_ ]?(\\d+\\.\\d+(?:\\.\\d+)?)(?![\\d])"), QRegularExpression::CaseInsensitiveOption);
    const auto found = game.match(file);
    return found.hasMatch() ? QStringList{ found.captured(1) } : QStringList();
}

// A README points at its pictures and pages by where they are in the repository.
QString withWholeLinks(QString readme, const QString& repo)
{
    const QString raw = QStringLiteral("https://raw.githubusercontent.com/%1/HEAD/").arg(repo);
    const QString page = QStringLiteral("https://github.com/%1/blob/HEAD/").arg(repo);
    static const QRegularExpression written(QStringLiteral("(!?)(\\[[^\\]\\n]*\\]\\(\\s*<?)(?!#|[a-z][a-z0-9+.-]*:|//)(?:\\./|/)?([^)\\s>]+)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tagged(QStringLiteral("(<img\\b[^>]*?\\bsrc\\s*=\\s*[\"'])(?![a-z][a-z0-9+.-]*:|//)(?:\\./|/)?([^\"']+)"), QRegularExpression::CaseInsensitiveOption);
    QString out;
    qsizetype from = 0;
    for (auto it = written.globalMatch(readme); it.hasNext();) {
        const auto one = it.next();
        out += QStringView(readme).mid(from, one.capturedStart() - from);
        // A picture that leads somewhere is one link inside another: "[![", and the picture is the inner one.
        const bool picture = !one.captured(1).isEmpty() || one.captured(2).startsWith(QLatin1String("[!["));
        out += one.captured(1) + one.captured(2) + (picture ? raw : page) + one.captured(3);
        from = one.capturedEnd();
    }
    out += QStringView(readme).mid(from);
    return out.replace(tagged, QStringLiteral("\\1%1\\2").arg(raw));
}

const QSet<QString>& allowedHosts()
{
    // https://support.modrinth.com/en/articles/8802351-modrinth-modpack-format-mrpack
    static const QSet<QString> hosts{ "cdn.modrinth.com", "github.com", "raw.githubusercontent.com", "gitlab.com" };
    return hosts;
}

}  // namespace

bool isRepo(const QString& text)
{
    static const QRegularExpression shape(QStringLiteral("\\A[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})/(?!\\.{1,2}\\z)[A-Za-z0-9._-]{1,100}\\z"));
    return shape.match(text).hasMatch();
}

Link readLink(const QUrl& url)
{
    Link link;
    const QString host = url.host().toLower();
    if (host != QLatin1String("github.com") && host != QLatin1String("www.github.com"))
        return link;
    // A tag can have a slash in it, so the parts are taken apart before they are decoded.
    QStringList parts = url.path(QUrl::FullyEncoded).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (QString& part : parts)
        part = QUrl::fromPercentEncoding(part.toUtf8());
    if (parts.size() < 2 || isGitHubsOwn(parts.at(0).toLower()))
        return link;
    QString name = parts.at(1);
    if (name.endsWith(QLatin1String(".git"), Qt::CaseInsensitive))
        name.chop(4);
    const QString repo = (parts.at(0) + QLatin1Char('/') + name).toLower();
    if (!isRepo(repo))
        return link;
    // A file out of the repository itself is a file like any other, not a release.
    const QString section = parts.value(2).toLower();
    if (section == QLatin1String("raw") || section == QLatin1String("archive") || section == QLatin1String("zipball"))
        return link;
    link.repo = repo;
    if (section != QLatin1String("releases") || parts.size() < 5)
        return link;
    const QString what = parts.at(3).toLower();
    if (what == QLatin1String("tag") || what == QLatin1String("expanded_assets")) {
        link.tag = parts.mid(4).join(QLatin1Char('/'));
    } else if (what == QLatin1String("download") && parts.size() >= 6) {
        link.tag = parts.mid(4, parts.size() - 5).join(QLatin1Char('/'));
        link.file = isPack(parts.constLast()) ? parts.constLast() : QString();
    } else if (what == QLatin1String("latest") && parts.at(4).toLower() == QLatin1String("download")) {
        link.file = isPack(parts.constLast()) ? parts.constLast() : QString();
    }
    return link;
}

bool canBePack(const QString& file)
{
    return isMrpack(file) || (isPack(file) && !otherZip(file));
}

QString titleFrom(const QString& repoName)
{
    QString title = repoName;
    title.replace(QLatin1Char('_'), QLatin1Char(' '));
    title.replace(QLatin1Char('-'), QLatin1Char(' '));
    title = title.simplified();
    if (title != title.toLower())
        return title;
    bool start = true;
    for (QChar& c : title) {
        if (start)
            c = c.toUpper();
        start = c == QLatin1Char(' ');
    }
    return title;
}

Discovery::ProjectAnswer readProject(const QByteArray& body)
{
    Discovery::ProjectAnswer out;
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    const QJsonObject repo = root.value(QLatin1String("repo")).toObject();
    const QString full = text(repo, "full_name");
    if (!isRepo(full))
        return out;
    const QJsonObject owner = repo.value(QLatin1String("owner")).toObject();
    const QString license = text(repo.value(QLatin1String("license")).toObject(), "spdx_id");
    const QString page = QStringLiteral("https://github.com/") + full;

    out.hit = { { "id", QString() },
                { "slug", full },
                { "type", QStringLiteral("modpack") },
                { "source", kType },
                { "alsoOn", QString() },
                { "title", titleFrom(text(repo, "name")) },
                { "author", text(owner, "login") },
                { "authorId", QString() },
                { "group", false },
                { "summary", text(repo, "description") },
                { "icon", Discovery::imageUrl(text(owner, "avatar_url")) },
                { "cover", QString() },
                // GitHub counts downloads for each file, and stars for the whole.
                { "downloads", -1 },
                { "weekly", -1 },
                { "follows", repo.value(QLatin1String("stargazers_count")).toDouble(-1) },
                { "updated", static_cast<double>(Discovery::isoMillis(text(repo, "pushed_at"))) },
                { "created", static_cast<double>(Discovery::isoMillis(text(repo, "created_at"))) },
                { "categories", QStringList() },
                { "gameVersions", QStringList() },
                { "loaders", QStringList() },
                { "latestVersion", QString() },
                { "clientSide", QString() },
                { "serverSide", QString() },
                { "license", license == QLatin1String("NOASSERTION") ? QString() : Discovery::licenseText(license, QString()) } };

    out.addonId = full.toLower();
    out.websiteUrl = page;
    QVariantList links{ QVariantMap{ { "kind", "site" }, { "label", QCoreApplication::translate("Discover", "Repository on GitHub") }, { "url", page } },
                        QVariantMap{ { "kind", "source" }, { "label", QCoreApplication::translate("Discover", "All releases") }, { "url", page + QStringLiteral("/releases") } } };
    if (repo.value(QLatin1String("has_issues")).toBool())
        links.append(QVariantMap{ { "kind", "issues" }, { "label", QCoreApplication::translate("Discover", "Report an issue") }, { "url", page + QStringLiteral("/issues") } });
    out.detail = { { "description", Discovery::projectDescriptionHtml(withWholeLinks(text(root, "readme"), full), true) },
                   { "gallery", QVariantList() },
                   { "links", links },
                   { "members", QVariantList() },
                   { "published", out.hit.value(QStringLiteral("created")) } };
    out.ok = true;
    return out;
}

Releases readReleases(const QByteArray& body, const QString& repo)
{
    Releases out;
    static const QRegularExpression pictures(QStringLiteral("<img[^>]*>"));
    for (const QJsonValue& value : QJsonDocument::fromJson(body).array()) {
        const QJsonObject release = value.toObject();
        const QString tag = text(release, "tag_name");
        if (tag.isEmpty() || release.value(QLatin1String("draft")).toBool())
            continue;
        ++out.count;

        QList<QJsonObject> packs;
        QList<QJsonObject> zips;
        for (const QJsonValue& entry : release.value(QLatin1String("assets")).toArray()) {
            const QJsonObject asset = entry.toObject();
            const QString name = text(asset, "name");
            // One that is still on its way up has no file behind it yet.
            if (!isPack(name) || asset.value(QLatin1String("id")).toDouble() <= 0 || (asset.contains(QLatin1String("state")) && text(asset, "state") != QLatin1String("uploaded")))
                continue;
            if (!safeAddress(QUrl(text(asset, "browser_download_url"))))
                continue;
            if (isMrpack(name))
                packs.append(asset);
            else if (!otherZip(name))
                zips.append(asset);
        }
        // The same pack in both formats is offered once.
        if (packs.isEmpty())
            packs = zips;
        // Packs for several loaders side by side: by name, so that a list of releases reads the same all the way down.
        std::sort(packs.begin(), packs.end(), [](const QJsonObject& a, const QJsonObject& b) { return text(a, "name").compare(text(b, "name"), Qt::CaseInsensitive) < 0; });

        const QString notes = Discovery::descriptionHtml(text(release, "body"), true).remove(pictures);
        const bool test = release.value(QLatin1String("prerelease")).toBool();
        const QString named = text(release, "name").trimmed();
        for (const QJsonObject& asset : std::as_const(packs)) {
            const QString file = text(asset, "name");
            Discovery::ParsedVersion version;
            version.valid = true;
            ModPlatform::IndexedVersion& of = version.indexed;
            of.addonId = repo;
            of.fileId = QString::number(static_cast<qint64>(asset.value(QLatin1String("id")).toDouble()));
            of.version = tag;
            of.versionNumber = tag;
            of.versionType = test ? ModPlatform::IndexedVersionTypeValue::Beta : ModPlatform::IndexedVersionTypeValue::Release;
            of.date = text(release, "published_at");
            of.downloads = static_cast<qint64>(asset.value(QLatin1String("download_count")).toDouble());
            of.downloadUrl = text(asset, "browser_download_url");
            of.fileName = SafeNames::plain(file);
            of.isPreferred = true;
            of.changelog = text(release, "body");
            of.mcVersion = gamesIn(file);
            const QStringList loaders = loadersIn(file);
            for (const QString& loader : loaders)
                of.loaders.insert(ModLoaderType::fromString(loader));
            if (const QString digest = text(asset, "digest"); digest.startsWith(QLatin1String("sha256:"))) {
                of.hashType = QStringLiteral("sha256");
                of.hash = digest.mid(7);
            }
            version.row = { { "id", of.fileId.toString() },
                            { "number", tag },
                            { "name", packs.size() > 1 || named.isEmpty() || named == tag ? file : named },
                            { "file", file },
                            { "channel", test ? QStringLiteral("beta") : QStringLiteral("release") },
                            { "gameVersions", of.mcVersion },
                            { "loaders", loaders },
                            { "kinds", QStringList() },
                            { "published", static_cast<double>(Discovery::isoMillis(of.date)) },
                            { "downloads", static_cast<double>(of.downloads) },
                            { "size", asset.value(QLatin1String("size")).toDouble() },
                            { "changelog", notes },
                            { "compatible", true },
                            { "dependencies", QVariantList() } };
            out.packs.append(version);
        }
    }
    std::stable_sort(out.packs.begin(), out.packs.end(), [](const Discovery::ParsedVersion& a, const Discovery::ParsedVersion& b) {
        return a.row.value(QStringLiteral("published")).toDouble() > b.row.value(QStringLiteral("published")).toDouble();
    });
    return out;
}

bool follows(const QVector<ModPlatform::IndexedVersion>& versions, int next, int installed)
{
    const QString& here = versions.at(installed).fileName;
    const QString& there = versions.at(next).fileName;
    if (isMrpack(here) != isMrpack(there))
        return false;
    if (shapeOf(here) == shapeOf(there))
        return true;
    // The only pack of its release is the next one of this pack, whatever its maker calls the file by now.
    return std::count_if(versions.cbegin(), versions.cend(), [&](const auto& one) { return one.version == versions.at(next).version; }) == 1;
}

int named(const QVector<ModPlatform::IndexedVersion>& versions, const QString& name)
{
    // The pack calls itself 1.4.0 where the release says v1.4.0.
    const auto bare = [](const QString& text) { return text.startsWith(QLatin1Char('v'), Qt::CaseInsensitive) ? text.mid(1) : text; };
    int found = -1;
    for (int i = 0; i < versions.size() && !name.isEmpty(); ++i) {
        if (bare(versions.at(i).version) != bare(name))
            continue;
        if (found >= 0)
            return -1;
        found = i;
    }
    return found;
}

Places placesOf(const QByteArray& indexJson)
{
    Places out;
    QHash<QString, int> files;
    for (const QJsonValue& value : QJsonDocument::fromJson(indexJson).object().value(QLatin1String("files")).toArray()) {
        const QJsonObject file = value.toObject();
        const QJsonObject env = file.value(QLatin1String("env")).toObject();
        if (!env.isEmpty() && env.value(QLatin1String("client")).toString(QStringLiteral("unsupported")) == QLatin1String("unsupported"))
            continue;
        QSet<QString> hosts;
        bool open = false;
        bool unchecked = false;
        for (const QJsonValue& download : file.value(QLatin1String("downloads")).toArray()) {
            const QUrl url(download.toString());
            const QString host = url.host().toLower();
            open = open || !safeAddress(url);
            if (!allowedHosts().contains(host))
                hosts.insert(host);
            else
                unchecked = unchecked || host != QLatin1String("cdn.modrinth.com");
        }
        if (open)
            out.unsafe.append(text(file, "path"));
        if (unchecked && hosts.isEmpty())
            out.unchecked.append(text(file, "path"));
        for (const QString& host : std::as_const(hosts))
            ++files[host];
    }
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        out.others.append({ it.key(), it.value() });
    std::sort(out.others.begin(), out.others.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    return out;
}

Question questionFor(const Places& now, const QStringList& jars, const Places& before, bool hadJars)
{
    Question out;
    for (const auto& [host, files] : now.others) {
        const bool known = std::any_of(before.others.cbegin(), before.others.cend(), [&host](const auto& one) { return one.first == host; });
        if (!known)
            out.places.append(QCoreApplication::translate("GitHubPacks", "%1 (%Ln files)", "", files).arg(host));
    }
    if (before.unchecked.isEmpty())
        out.files += now.unchecked;
    if (!hadJars)
        out.files += jars;
    return out;
}

}  // namespace GitHubPacks
