// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverParse.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

#include "CleanHtml.h"
#include "DiscoverMatch.h"
#include "DiscoverQuery.h"
#include "Json.h"
#include "Markdown.h"
#include "modplatform/flame/FlameModIndex.h"
#include "modplatform/modrinth/ModrinthPackIndex.h"

namespace Discovery {

namespace {

QString say(const char* text)
{
    return QCoreApplication::translate("Discover", text);
}

const QSet<QString>& knownLoaders()
{
    static const QSet<QString> loaders = { "fabric", "forge", "neoforge", "quilt", "iris", "optifine" };
    return loaders;
}

QStringList loadersOf(const QJsonArray& array)
{
    QStringList out;
    for (const QJsonValue& value : array) {
        const QString name = value.toString();
        if (knownLoaders().contains(name) && !out.contains(name))
            out.append(name);
    }
    return out;
}

// Nothing a mod loader runs: data packs, plain packs, shaders, and what is made for servers.
bool forNoModLoader(const QString& tag)
{
    static const QSet<QString> others = { "datapack", "minecraft", "iris", "optifine", "canvas", "vanilla", "bukkit", "spigot", "paper", "purpur", "folia", "sponge", "bungeecord", "velocity", "waterfall", "geyser" };
    return others.contains(tag);
}

bool isZip(const QString& fileName)
{
    return fileName.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive);
}

QString text(const QJsonObject& object, const char* key)
{
    return object.value(QLatin1String(key)).toString();
}

qint64 number(const QJsonObject& object, const char* key, qint64 fallback = 0)
{
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isDouble() ? static_cast<qint64>(value.toDouble()) : fallback;
}

QString typeOfClass(int classId, const QString& fallback)
{
    switch (classId) {
        case 6:
            return QStringLiteral("mod");
        case 4471:
            return QStringLiteral("modpack");
        case 12:
            return QStringLiteral("resourcepack");
        case 6552:
            return QStringLiteral("shader");
        case 6945:
            return QStringLiteral("datapack");
        default:
            return fallback;
    }
}

bool numericVersion(const QString& version, QList<int>* parts)
{
    parts->clear();
    for (const QString& piece : version.split(QLatin1Char('.'))) {
        bool ok = false;
        const int value = piece.toInt(&ok);
        if (!ok)
            return false;
        parts->append(value);
    }
    return !parts->isEmpty();
}

bool newerVersion(const QString& a, const QString& b)
{
    QList<int> left;
    QList<int> right;
    const bool leftNumeric = numericVersion(a, &left);
    const bool rightNumeric = numericVersion(b, &right);
    if (leftNumeric != rightNumeric)
        return leftNumeric;
    if (!leftNumeric)
        return a > b;
    const int longest = static_cast<int>(std::max(left.size(), right.size()));
    for (int i = 0; i < longest; i++) {
        const int x = i < left.size() ? left.at(i) : 0;
        const int y = i < right.size() ? right.at(i) : 0;
        if (x != y)
            return x > y;
    }
    return false;
}

bool gameVersionName(const QString& name)
{
    // CurseForge mixes loader and side names in with the game versions.
    if (name.isEmpty() || !name.at(0).isDigit())
        return false;
    return name.contains(QLatin1Char('.')) || name.contains(QLatin1Char('w'));
}

QString flameLoaderKey(int id)
{
    switch (id) {
        case 1:
            return QStringLiteral("forge");
        case 4:
            return QStringLiteral("fabric");
        case 5:
            return QStringLiteral("quilt");
        case 6:
            return QStringLiteral("neoforge");
        default:
            return {};
    }
}

QString siteDirectory(const QString& type)
{
    return type;
}

// Badges are vector art that the page cannot draw.
QString drawnPicture(const QString& url)
{
    const QString lower = url.toLower();
    if (lower.contains(QLatin1String("shields.io")) || lower.contains(QLatin1String("badgen.net")) || lower.endsWith(QLatin1String(".svg")) ||
        lower.contains(QLatin1String(".svg?")))
        return {};
    return imageUrl(url);
}

QString versionChannel(const QString& raw)
{
    const QString lower = raw.toLower();
    if (lower == QLatin1String("beta") || lower == QLatin1String("alpha"))
        return lower;
    return QStringLiteral("release");
}

// The fields a hit and a project share on Modrinth. A search result and the
// project call spell some of them differently.
QVariantMap modrinthFields(const QJsonObject& object, const QString& type)
{
    QVariantMap hit;
    QString id = text(object, "project_id");
    if (id.isEmpty())
        id = text(object, "id");
    hit.insert(QStringLiteral("id"), id);
    hit.insert(QStringLiteral("slug"), text(object, "slug"));
    hit.insert(QStringLiteral("type"), type);
    hit.insert(QStringLiteral("source"), QStringLiteral("modrinth"));
    hit.insert(QStringLiteral("alsoOn"), QString());
    hit.insert(QStringLiteral("title"), text(object, "title"));
    hit.insert(QStringLiteral("author"), text(object, "author"));
    // Whom following it would follow: a group when it belongs to one, else its author.
    // A search names the group and gives its ID beside; the project itself gives only the ID.
    const QString group = text(object, object.contains(QStringLiteral("project_id")) ? "organization_id" : "organization");
    hit.insert(QStringLiteral("authorId"), group.isEmpty() ? text(object, "author_id") : group);
    hit.insert(QStringLiteral("group"), !group.isEmpty());
    hit.insert(QStringLiteral("summary"), text(object, "description"));
    hit.insert(QStringLiteral("icon"), imageUrl(text(object, "icon_url")));

    QString cover = text(object, "featured_gallery");
    if (cover.isEmpty()) {
        const QJsonArray gallery = object.value(QStringLiteral("gallery")).toArray();
        for (const QJsonValue& entry : gallery) {
            // Search results list plain addresses; a project lists objects.
            cover = entry.isString() ? entry.toString() : entry.toObject().value(QStringLiteral("url")).toString();
            if (!cover.isEmpty())
                break;
        }
    }
    hit.insert(QStringLiteral("cover"), imageUrl(cover));

    hit.insert(QStringLiteral("downloads"), number(object, "downloads"));
    hit.insert(QStringLiteral("weekly"), -1);
    hit.insert(QStringLiteral("follows"), object.contains(QStringLiteral("follows")) ? number(object, "follows") : number(object, "followers", -1));
    hit.insert(QStringLiteral("updated"), isoMillis(object.contains(QStringLiteral("date_modified")) ? text(object, "date_modified") : text(object, "updated")));
    hit.insert(QStringLiteral("created"), isoMillis(object.contains(QStringLiteral("date_created")) ? text(object, "date_created") : text(object, "published")));

    QJsonArray categories = object.value(QStringLiteral("display_categories")).toArray();
    if (categories.isEmpty())
        categories = object.value(QStringLiteral("categories")).toArray();
    QStringList keys;
    for (const QJsonValue& value : categories) {
        const QString key = value.toString();
        if (!key.isEmpty() && !knownLoaders().contains(key) && key != QLatin1String("datapack") && key != QLatin1String("minecraft") && !keys.contains(key))
            keys.append(key);
    }
    hit.insert(QStringLiteral("categories"), keys);
    // It changes the land of a world, whichever of its categories its maker puts first.
    const QJsonValue land(QStringLiteral("worldgen"));
    hit.insert(QStringLiteral("land"), object.value(QStringLiteral("categories")).toArray().contains(land) || object.value(QStringLiteral("additional_categories")).toArray().contains(land));

    // Loaders live among the categories in a search result and have a list of their own in a project.
    QStringList loaders = loadersOf(object.value(QStringLiteral("loaders")).toArray());
    if (loaders.isEmpty())
        loaders = loadersOf(object.value(QStringLiteral("categories")).toArray());
    if (!usesLoader(type) && type != QLatin1String("shader"))
        loaders.clear();
    hit.insert(QStringLiteral("loaders"), loaders);

    QStringList versions;
    const QJsonArray listed = object.contains(QStringLiteral("game_versions")) ? object.value(QStringLiteral("game_versions")).toArray() : object.value(QStringLiteral("versions")).toArray();
    for (const QJsonValue& value : listed)
        versions.prepend(value.toString());
    hit.insert(QStringLiteral("gameVersions"), versions);
    hit.insert(QStringLiteral("latestVersion"), QString());
    hit.insert(QStringLiteral("clientSide"), text(object, "client_side"));
    hit.insert(QStringLiteral("serverSide"), text(object, "server_side"));

    QString licenseId;
    QString licenseName;
    const QJsonValue license = object.value(QStringLiteral("license"));
    if (license.isObject()) {
        licenseId = license.toObject().value(QStringLiteral("id")).toString();
        licenseName = license.toObject().value(QStringLiteral("name")).toString();
    } else {
        licenseId = license.toString();
    }
    hit.insert(QStringLiteral("license"), licenseText(licenseId, licenseName));
    hit.insert(QStringLiteral("openSource"), !licenseId.isEmpty() && !licenseId.startsWith(QLatin1String("LicenseRef-")));
    hit.insert(QStringLiteral("modCount"), 0);
    return hit;
}

QVariantMap curseforgeFields(const QJsonObject& object, const QString& type)
{
    QVariantMap hit;
    const QString id = QString::number(number(object, "id"));
    const QString kind = typeOfClass(static_cast<int>(number(object, "classId")), type);
    hit.insert(QStringLiteral("id"), projectKey(QStringLiteral("curseforge"), id));
    hit.insert(QStringLiteral("slug"), text(object, "slug"));
    hit.insert(QStringLiteral("type"), kind);
    hit.insert(QStringLiteral("source"), QStringLiteral("curseforge"));
    hit.insert(QStringLiteral("alsoOn"), QString());
    hit.insert(QStringLiteral("title"), text(object, "name"));
    const QJsonArray authors = object.value(QStringLiteral("authors")).toArray();
    hit.insert(QStringLiteral("author"), authors.isEmpty() ? QString() : authors.first().toObject().value(QStringLiteral("name")).toString());
    const qint64 author = authors.isEmpty() ? 0 : number(authors.first().toObject(), "id");
    hit.insert(QStringLiteral("authorId"), author > 0 ? QString::number(author) : QString());
    hit.insert(QStringLiteral("group"), false);
    hit.insert(QStringLiteral("summary"), text(object, "summary"));
    const QJsonObject logo = object.value(QStringLiteral("logo")).toObject();
    QString icon = logo.value(QStringLiteral("thumbnailUrl")).toString();
    if (icon.isEmpty())
        icon = logo.value(QStringLiteral("url")).toString();
    hit.insert(QStringLiteral("icon"), imageUrl(icon));
    const QJsonArray screenshots = object.value(QStringLiteral("screenshots")).toArray();
    hit.insert(QStringLiteral("cover"), screenshots.isEmpty() ? QString() : imageUrl(screenshots.first().toObject().value(QStringLiteral("url")).toString()));
    hit.insert(QStringLiteral("downloads"), number(object, "downloadCount"));
    hit.insert(QStringLiteral("weekly"), -1);
    hit.insert(QStringLiteral("follows"), -1);
    hit.insert(QStringLiteral("updated"), isoMillis(text(object, "dateModified")));
    hit.insert(QStringLiteral("created"), isoMillis(text(object, "dateCreated")));

    QStringList categories;
    for (const QJsonValue& entry : object.value(QStringLiteral("categories")).toArray()) {
        const QJsonObject category = entry.toObject();
        const QString key = categoryKeyForFlame(kind, static_cast<int>(number(category, "id")), text(category, "name"));
        if (!key.isEmpty() && !categories.contains(key))
            categories.append(key);
    }
    hit.insert(QStringLiteral("categories"), categories);
    hit.insert(QStringLiteral("land"), categories.contains(QStringLiteral("worldgen")));

    QStringList loaders;
    QStringList versions;
    for (const QJsonValue& entry : object.value(QStringLiteral("latestFilesIndexes")).toArray()) {
        const QJsonObject index = entry.toObject();
        const QString loader = flameLoaderKey(static_cast<int>(number(index, "modLoader", -1)));
        if (!loader.isEmpty() && !loaders.contains(loader))
            loaders.append(loader);
        const QString version = text(index, "gameVersion");
        if (gameVersionName(version) && !versions.contains(version))
            versions.append(version);
    }
    if (!usesLoader(kind))
        loaders.clear();
    hit.insert(QStringLiteral("loaders"), loaders);
    hit.insert(QStringLiteral("gameVersions"), sortedNewestFirst(versions));
    const QJsonArray files = object.value(QStringLiteral("latestFiles")).toArray();
    hit.insert(QStringLiteral("latestVersion"), files.isEmpty() ? QString() : files.first().toObject().value(QStringLiteral("displayName")).toString());
    hit.insert(QStringLiteral("clientSide"), QString());
    hit.insert(QStringLiteral("serverSide"), QString());
    hit.insert(QStringLiteral("license"), QString());
    hit.insert(QStringLiteral("openSource"), false);
    hit.insert(QStringLiteral("modCount"), 0);
    // The author asked other launchers not to download this one's files.
    const QJsonValue distribution = object.value(QStringLiteral("allowModDistribution"));
    hit.insert(QStringLiteral("thirdPartyBlocked"), distribution.isBool() && !distribution.toBool());
    return hit;
}

}  // namespace

QString imageUrl(const QString& remote)
{
    if (remote.isEmpty())
        return {};
    return QStringLiteral("image://discover/") + QString::fromLatin1(QUrl::toPercentEncoding(remote));
}

QString remoteImageUrl(const QString& id)
{
    if (id.startsWith(QLatin1String("http://")) || id.startsWith(QLatin1String("https://")))
        return id;
    return QUrl::fromPercentEncoding(id.toUtf8());
}

qint64 isoMillis(const QString& value)
{
    if (value.isEmpty())
        return 0;
    QDateTime date = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!date.isValid())
        date = QDateTime::fromString(value, Qt::ISODate);
    return date.isValid() ? date.toMSecsSinceEpoch() : 0;
}

QStringList sortedNewestFirst(const QStringList& versions)
{
    QStringList out = versions;
    std::stable_sort(out.begin(), out.end(), newerVersion);
    return out;
}

QString licenseText(const QString& id, const QString& name)
{
    if (id == QLatin1String("LicenseRef-All-Rights-Reserved"))
        return say(QT_TRANSLATE_NOOP("Discover", "All rights reserved"));
    if (id == QLatin1String("LicenseRef-Custom") || id == QLatin1String("LicenseRef-"))
        return name.isEmpty() ? say(QT_TRANSLATE_NOOP("Discover", "Custom license")) : name;
    if (id.startsWith(QLatin1String("LicenseRef-")))
        return name.isEmpty() ? id.mid(11).replace(QLatin1Char('-'), QLatin1Char(' ')) : name;
    if (!name.isEmpty() && (id.isEmpty() || name.size() <= 24))
        return name;
    return id;
}

QVariantMap modrinthHit(const QJsonObject& object, const QString& type)
{
    return modrinthFields(object, type);
}

QVariantMap curseforgeHit(const QJsonObject& object, const QString& type)
{
    return curseforgeFields(object, type);
}

Page parseModrinthSearch(const QByteArray& body, const QString& type)
{
    Page page;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(body, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject() || !document.object().value(QStringLiteral("hits")).isArray())
        return page;
    const QJsonObject root = document.object();
    for (const QJsonValue& value : root.value(QStringLiteral("hits")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString id = text(object, "project_id");
        if (id.isEmpty() || text(object, "title").isEmpty())
            continue;
        page.hits.append(modrinthFields(object, type));
    }
    page.total = number(root, "total_hits");
    page.valid = true;
    return page;
}

Page parseCurseforgeSearch(const QByteArray& body, const QString& type)
{
    Page page;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(body, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject() || !document.object().value(QStringLiteral("data")).isArray())
        return page;
    const QJsonObject root = document.object();
    for (const QJsonValue& value : root.value(QStringLiteral("data")).toArray()) {
        const QJsonObject object = value.toObject();
        if (number(object, "id") == 0 || text(object, "name").isEmpty())
            continue;
        page.hits.append(curseforgeFields(object, type));
    }
    page.total = number(root.value(QStringLiteral("pagination")).toObject(), "totalCount");
    page.valid = true;
    return page;
}

QVariantMap modrinthProject(const QJsonObject& object, const QString& type)
{
    return modrinthFields(object, type);
}

QVariantMap curseforgeProject(const QJsonObject& object, const QString& type)
{
    return curseforgeFields(object, type);
}

QVariantList modrinthGallery(const QJsonObject& project)
{
    struct Shot {
        double order;
        QVariantMap row;
    };
    QList<Shot> shots;
    for (const QJsonValue& value : project.value(QStringLiteral("gallery")).toArray()) {
        const QJsonObject entry = value.toObject();
        QString url = text(entry, "raw_url");
        if (url.isEmpty())
            url = text(entry, "url");
        if (url.isEmpty())
            continue;
        shots.append({ entry.value(QStringLiteral("ordering")).toDouble(0),
                       { { "url", imageUrl(url) }, { "title", text(entry, "title") }, { "description", text(entry, "description") } } });
    }
    std::stable_sort(shots.begin(), shots.end(), [](const Shot& a, const Shot& b) { return a.order < b.order; });
    QVariantList out;
    for (const Shot& shot : std::as_const(shots))
        out.append(shot.row);
    return out;
}

QVariantList curseforgeGallery(const QJsonObject& mod)
{
    QVariantList out;
    for (const QJsonValue& value : mod.value(QStringLiteral("screenshots")).toArray()) {
        const QJsonObject entry = value.toObject();
        const QString url = text(entry, "url");
        if (url.isEmpty())
            continue;
        out.append(QVariantMap{ { "url", imageUrl(url) }, { "title", text(entry, "title") }, { "description", text(entry, "description") } });
    }
    return out;
}

QVariantList videosIn(const QString& html)
{
    static const QRegularExpression tags(QStringLiteral(R"re(<(iframe|video|source|a)\b[^>]*>|https?://[^\s<>"']+)re"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression address(QStringLiteral(R"re(\s(?:src|href)="([^"]*)")re"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression poster(QStringLiteral(R"re(\sposter="([^"]*)")re"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression inPath(QStringLiteral("^/(?:embed|shorts|live)/([A-Za-z0-9_-]{11})/?$"));
    static const QRegularExpression isId(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    static const QRegularExpression vimeo(QStringLiteral("^/video/(\\d+)$"));
    static const QRegularExpression videoFile(QStringLiteral("\\.(?:mp4|webm|m4v|mov|ogv)$"), QRegularExpression::CaseInsensitiveOption);
    QVariantList out;
    QSet<QString> had;
    QString cover;
    const auto add = [&out, &had](const QString& picture, const QString& play, const QString& page, bool file) {
        if (had.contains(play))
            return;
        had.insert(play);
        out.append(QVariantMap{ { "url", imageUrl(picture) }, { "title", QString() }, { "description", QString() }, { "kind", "video" },
                                { "play", play }, { "page", page }, { "file", file } });
    };
    for (auto it = tags.globalMatch(html); it.hasNext();) {
        const QRegularExpressionMatch tag = it.next();
        const QString name = tag.captured(1).toLower();
        const auto unescaped = [](QString text) { return text.replace(QLatin1String("&amp;"), QLatin1String("&")); };
        if (name == QLatin1String("video"))
            cover = unescaped(poster.match(tag.captured()).captured(1));
        // Plenty of authors write the address on its own, without making a link of it.
        const QUrl url(unescaped(name.isEmpty() ? tag.captured() : address.match(tag.captured()).captured(1)));
        if (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))
            continue;
        QString host = url.host().toLower();
        for (const QLatin1String front : { QLatin1String("www."), QLatin1String("m.") }) {
            if (host.startsWith(front))
                host = host.mid(front.size());
        }
        QString id;
        if (host == QLatin1String("youtu.be"))
            id = url.path().mid(1);
        else if (host == QLatin1String("youtube.com") || host == QLatin1String("youtube-nocookie.com"))
            id = url.path() == QLatin1String("/watch") ? QUrlQuery(url).queryItemValue(QStringLiteral("v")) : inPath.match(url.path()).captured(1);
        if (isId.match(id).hasMatch()) {
            add(QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(id), QStringLiteral("https://www.youtube-nocookie.com/embed/%1").arg(id),
                QStringLiteral("https://www.youtube.com/watch?v=%1").arg(id), false);
        } else if (const auto clip = vimeo.match(url.path()); host == QLatin1String("player.vimeo.com") && clip.hasMatch()) {
            add({}, QStringLiteral("https://player.vimeo.com/video/%1").arg(clip.captured(1)), QStringLiteral("https://vimeo.com/%1").arg(clip.captured(1)), false);
        } else if (name == QLatin1String("video") || name == QLatin1String("source") || (name == QLatin1String("a") && videoFile.match(url.path()).hasMatch())) {
            const QString file = url.toString(QUrl::FullyEncoded);
            add(name == QLatin1String("a") ? QString() : cover, file, file, true);
        }
    }
    return out;
}

bool movingPicture(const QByteArray& head)
{
    if (head.startsWith("GIF8"))
        return true;
    // An extended webp says in its flags that it is an animation.
    return head.size() > 20 && head.startsWith("RIFF") && head.mid(8, 8) == "WEBPVP8X" && (head.at(20) & 0x02) != 0;
}

QVariantList modrinthLinks(const QJsonObject& project, const QString& typeKey, const QString& siteUrl)
{
    QVariantList links;
    auto add = [&links](const char* kind, const QString& label, const QString& url) {
        if (CleanHtml::isWeb(url))
            links.append(QVariantMap{ { "kind", QLatin1String(kind) }, { "label", label }, { "url", url } });
    };
    const QString slug = text(project, "slug").isEmpty() ? text(project, "id") : text(project, "slug");
    add("site", say(QT_TRANSLATE_NOOP("Discover", "Project page on Modrinth")), siteUrl.isEmpty() ? QStringLiteral("https://modrinth.com/%1/%2").arg(siteDirectory(typeKey), slug) : siteUrl);
    add("source", say(QT_TRANSLATE_NOOP("Discover", "Source code")), text(project, "source_url"));
    add("issues", say(QT_TRANSLATE_NOOP("Discover", "Report an issue")), text(project, "issues_url"));
    add("wiki", say(QT_TRANSLATE_NOOP("Discover", "Wiki")), text(project, "wiki_url"));
    add("discord", say(QT_TRANSLATE_NOOP("Discover", "Discord")), text(project, "discord_url"));
    const QJsonArray donations = project.value(QStringLiteral("donation_urls")).toArray();
    if (!donations.isEmpty()) {
        const QJsonObject first = donations.first().toObject();
        const QString platform = text(first, "platform");
        add("donate", platform.isEmpty() ? say(QT_TRANSLATE_NOOP("Discover", "Support the author")) : say(QT_TRANSLATE_NOOP("Discover", "Support on %1")).arg(platform), text(first, "url"));
    }
    return links;
}

QVariantList curseforgeLinks(const QJsonObject& mod)
{
    QVariantList links;
    const QJsonObject source = mod.value(QStringLiteral("links")).toObject();
    auto add = [&links](const char* kind, const QString& label, const QString& url) {
        if (CleanHtml::isWeb(url))
            links.append(QVariantMap{ { "kind", QLatin1String(kind) }, { "label", label }, { "url", url } });
    };
    add("site", say(QT_TRANSLATE_NOOP("Discover", "Project page on CurseForge")), text(source, "websiteUrl"));
    add("source", say(QT_TRANSLATE_NOOP("Discover", "Source code")), text(source, "sourceUrl"));
    add("issues", say(QT_TRANSLATE_NOOP("Discover", "Report an issue")), text(source, "issuesUrl"));
    add("wiki", say(QT_TRANSLATE_NOOP("Discover", "Wiki")), text(source, "wikiUrl"));
    return links;
}

QString descriptionHtml(const QString& body, bool isMarkdown)
{
    if (body.trimmed().isEmpty())
        return {};
    return CleanHtml::rebuilt(isMarkdown ? markdownToHTML(body) : body, drawnPicture).trimmed();
}

ParsedVersion modrinthVersion(const QJsonObject& object)
{
    ParsedVersion parsed;
    QJsonObject copy = object;
    auto indexed = Modrinth::loadIndexedPackVersion(copy);
    if (!indexed) {
        return parsed;
    }
    parsed.indexed = *indexed;
    if (!parsed.indexed.fileId.isValid() || parsed.indexed.downloadUrl.isEmpty())
        return parsed;

    QStringList games;
    for (const QJsonValue& value : object.value(QStringLiteral("game_versions")).toArray())
        games.prepend(value.toString());

    qint64 size = 0;
    const QJsonArray files = object.value(QStringLiteral("files")).toArray();
    for (const QJsonValue& value : files) {
        const QJsonObject file = value.toObject();
        if (file.value(QStringLiteral("primary")).toBool() || size == 0)
            size = number(file, "size");
    }

    QVariantList dependencies;
    for (const QJsonValue& value : object.value(QStringLiteral("dependencies")).toArray()) {
        const QJsonObject dependency = value.toObject();
        const QString project = text(dependency, "project_id");
        // An author can name one exact build, and then the project is sometimes left out.
        const QString version = text(dependency, "version_id");
        if (project.isEmpty() && version.isEmpty())
            continue;
        dependencies.append(QVariantMap{ { "projectId", project }, { "versionId", version }, { "title", QString() }, { "kind", text(dependency, "dependency_type") } });
    }

    // The game reads a world's data packs from .zip files only. Most data packs are offered as a mod too, in builds of
    // their own or as the main file with the data pack beside it.
    QStringList kinds;
    const QJsonArray tags = object.value(QStringLiteral("loaders")).toArray();
    if (std::any_of(tags.cbegin(), tags.cend(), [](const QJsonValue& tag) { return !forNoModLoader(tag.toString()); }))
        kinds.append(QStringLiteral("mod"));
    if (tags.contains(QJsonValue(QStringLiteral("datapack")))) {
        if (!isZip(parsed.indexed.fileName)) {
            QJsonArray zips;
            for (const QJsonValue& value : files) {
                const QJsonObject file = value.toObject();
                if (isZip(text(file, "filename")) && !text(file, "file_type").contains(QLatin1String("resource-pack")))
                    zips.append(file);
            }
            QJsonObject other = object;
            other.insert(QStringLiteral("files"), zips);
            if (!zips.isEmpty()) {
                if (auto packed = Modrinth::loadIndexedPackVersion(other); packed && !packed->downloadUrl.isEmpty())
                    parsed.packed = *packed;
            }
        }
        if (isZip(parsed.indexed.fileName) || !parsed.packed.downloadUrl.isEmpty())
            kinds.append(QStringLiteral("datapack"));
    }

    // A list asked for without changelogs has none to turn into a page, a thousand times over.
    static const QRegularExpression pictures(QStringLiteral("<img[^>]*>"));
    const QString changes = text(object, "changelog");
    parsed.row = {
        { "id", text(object, "id") },
        { "number", text(object, "version_number") },
        { "name", text(object, "name") },
        { "channel", versionChannel(text(object, "version_type")) },
        { "gameVersions", games },
        { "loaders", loadersOf(tags) },
        { "kinds", kinds },
        { "published", isoMillis(text(object, "date_published")) },
        { "downloads", number(object, "downloads") },
        { "size", size },
        { "changelog", changes.isEmpty() ? QString() : descriptionHtml(changes, true).remove(pictures) },
        { "compatible", true },
        { "dependencies", dependencies },
    };
    parsed.valid = true;
    return parsed;
}

ParsedVersion curseforgeVersion(const QJsonObject& object)
{
    ParsedVersion parsed;
    QJsonObject copy = object;
    auto indexed = FlameMod::loadIndexedPackVersion(copy, false);
    if (!indexed) {
        return parsed;
    }
    parsed.indexed = *indexed;
    if (!parsed.indexed.fileId.isValid() || parsed.indexed.downloadUrl.isEmpty())
        return parsed;

    QStringList games;
    QStringList loaders;
    for (const QJsonValue& value : object.value(QStringLiteral("gameVersions")).toArray()) {
        const QString name = value.toString();
        const QString lower = name.toLower();
        if (gameVersionName(name)) {
            if (!games.contains(name))
                games.append(name);
        } else if (knownLoaders().contains(lower) && !loaders.contains(lower)) {
            loaders.append(lower);
        }
    }

    QVariantList dependencies;
    for (const QJsonValue& value : object.value(QStringLiteral("dependencies")).toArray()) {
        const QJsonObject dependency = value.toObject();
        const qint64 project = number(dependency, "modId");
        if (project == 0)
            continue;
        QString kind = QStringLiteral("required");
        switch (number(dependency, "relationType")) {
            case 1:
                kind = QStringLiteral("embedded");
                break;
            case 2:
                kind = QStringLiteral("optional");
                break;
            case 3:
                kind = QStringLiteral("required");
                break;
            case 5:
                kind = QStringLiteral("incompatible");
                break;
            // What a modpack file says it is made of.
            case 6:
                kind = QStringLiteral("include");
                break;
            default:
                kind = QStringLiteral("other");
                break;
        }
        dependencies.append(QVariantMap{ { "projectId", projectKey(QStringLiteral("curseforge"), QString::number(project)) }, { "title", QString() }, { "kind", kind } });
    }

    QString name = text(object, "displayName");
    if (name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) || name.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
        name.chop(4);
    parsed.row = {
        { "id", QString::number(number(object, "id")) },
        { "number", name },
        { "name", text(object, "displayName") },
        { "channel", number(object, "releaseType") == 2 ? QStringLiteral("beta") : number(object, "releaseType") == 3 ? QStringLiteral("alpha") : QStringLiteral("release") },
        { "gameVersions", sortedNewestFirst(games) },
        { "loaders", loaders },
        { "published", isoMillis(text(object, "fileDate")) },
        { "downloads", number(object, "downloadCount") },
        { "size", number(object, "fileLength") },
        { "changelog", QString() },
        { "compatible", true },
        { "dependencies", dependencies },
        { "thirdPartyBlocked", object.value(QStringLiteral("downloadUrl")).toString().isEmpty() },
    };
    parsed.valid = true;
    return parsed;
}

QString categoryKeyForFlame(const QString& type, int id, const QString& name)
{
    for (const QString& key : categoryKeys(type)) {
        if (curseforgeCategoryId(type, key) == id)
            return key;
    }
    return name;
}

QString modrinthProjectType(const QJsonObject& project)
{
    const QString type = project.value(QStringLiteral("project_type")).toString();
    if (type == QLatin1String("mod")) {
        const QJsonArray loaders = project.value(QStringLiteral("loaders")).toArray();
        if (loaders.size() == 1 && loaders.first().toString() == QLatin1String("datapack"))
            return QStringLiteral("datapack");
    }
    return knownType(type) ? type : QStringLiteral("mod");
}

ProjectAnswer parseProject(const QByteArray& body, bool curseforge, const QString& asType, const QString& authorRole)
{
    ProjectAnswer out;
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    if (curseforge) {
        const QJsonObject mod = root.value(QStringLiteral("data")).toObject();
        if (mod.isEmpty())
            return out;
        out.hit = curseforgeProject(mod, asType.isEmpty() ? QStringLiteral("mod") : asType);
        out.websiteUrl = mod.value(QStringLiteral("links")).toObject().value(QStringLiteral("websiteUrl")).toString();
        QVariantList members;
        for (const QJsonValue& value : mod.value(QStringLiteral("authors")).toArray()) {
            const QJsonObject author = value.toObject();
            members.append(QVariantMap{ { "name", author.value(QStringLiteral("name")).toString() },
                                        { "role", authorRole },
                                        { "avatar", imageUrl(author.value(QStringLiteral("avatarUrl")).toString()) } });
        }
        out.detail.insert(QStringLiteral("gallery"), curseforgeGallery(mod));
        out.detail.insert(QStringLiteral("links"), curseforgeLinks(mod));
        out.detail.insert(QStringLiteral("members"), members);
        out.detail.insert(QStringLiteral("published"), static_cast<double>(isoMillis(mod.value(QStringLiteral("dateCreated")).toString())));
        out.ok = true;
        return out;
    }
    if (root.isEmpty())
        return out;
    out.hit = modrinthProject(root, asType.isEmpty() ? modrinthProjectType(root) : asType);
    out.addonId = root.value(QStringLiteral("id")).toString();
    out.detail.insert(QStringLiteral("description"), projectDescriptionHtml(root.value(QStringLiteral("body")).toString(), true));
    out.detail.insert(QStringLiteral("gallery"), modrinthGallery(root));
    out.detail.insert(QStringLiteral("links"), modrinthLinks(root, out.hit.value(QStringLiteral("type")).toString(), QString()));
    out.detail.insert(QStringLiteral("published"), static_cast<double>(isoMillis(root.value(QStringLiteral("published")).toString())));
    out.ok = true;
    return out;
}

QList<ParsedVersion> parseVersionList(const QByteArray& body, bool curseforge)
{
    QList<ParsedVersion> versions;
    const QJsonDocument document = QJsonDocument::fromJson(body);
    const QJsonArray list = curseforge ? document.object().value(QStringLiteral("data")).toArray() : document.array();
    versions.reserve(list.size());
    for (const QJsonValue& value : list) {
        ParsedVersion version = curseforge ? curseforgeVersion(value.toObject()) : modrinthVersion(value.toObject());
        if (version.valid)
            versions.append(std::move(version));
    }
    std::stable_sort(versions.begin(), versions.end(), [](const ParsedVersion& a, const ParsedVersion& b) {
        return a.row.value(QStringLiteral("published")).toDouble() > b.row.value(QStringLiteral("published")).toDouble();
    });
    return versions;
}

MembersAnswer parseMembers(const QByteArray& body)
{
    MembersAnswer out;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).array()) {
        const QJsonObject member = value.toObject();
        const QJsonObject user = member.value(QStringLiteral("user")).toObject();
        const QString name = user.value(QStringLiteral("username")).toString();
        if (name.isEmpty())
            continue;
        const QString role = member.value(QStringLiteral("role")).toString();
        if (out.owner.isEmpty() || member.value(QStringLiteral("is_owner")).toBool() || role.compare(QLatin1String("Owner"), Qt::CaseInsensitive) == 0)
            out.owner = name;
        out.members.append(QVariantMap{ { "name", name }, { "id", user.value(QStringLiteral("id")).toString() }, { "role", role }, { "avatar", imageUrl(user.value(QStringLiteral("avatar_url")).toString()) } });
    }
    return out;
}

}  // namespace Discovery
