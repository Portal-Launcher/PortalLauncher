// SPDX-License-Identifier: GPL-3.0-only
#include "WorldModsFind.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

#include "SafeNames.h"
#include "DiscoverFetch.h"

namespace Discovery {

namespace {

// What the site calls the file, as the name it gets here.
bool aJar(const QString& name)
{
    return PortalAccount::isJarName(name) && SafeNames::isPlain(name);
}

using PortalAccount::WorldMod;

QByteArray compact(const QJsonObject& object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

// The sites' own file servers, over HTTPS, and nowhere else. A scripted run has a stand-in for both on this PC.
bool fromTheSite(const QString& address, const QString& host)
{
    const QUrl url(address, QUrl::StrictMode);
    if (!url.isValid() || !url.userInfo().isEmpty())
        return false;
    if (const QString local = standInBase(); !local.isEmpty() && url.host() == QUrl(local).host())
        return true;
    return url.scheme() == QLatin1String("https") && url.port() == -1 && (url.host() == host || url.host().endsWith(QLatin1Char('.') + host));
}

// It becomes part of a file name here.
QString plainSlug(const QString& slug)
{
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$"));
    return plain.match(slug).hasMatch() ? slug : QString();
}

// The site says how large its file is, and that is what the player is told and what a download may be. A friend's PC that
// names another size for the same sum is not telling the truth about one of them.
bool sizeFits(qint64 size, const WorldMod& mod)
{
    return size > 0 && (mod.size <= 0 || mod.size == size);
}

// The strongest sum the friend's PC gave: it decides whether what arrives is that file.
void holdTo(ModPlatform::IndexedVersion& version, const WorldMod& mod)
{
    version.hashType = mod.sha512.isEmpty() ? QStringLiteral("sha1") : QStringLiteral("sha512");
    version.hash = mod.sha512.isEmpty() ? mod.sha1 : mod.sha512;
}

}  // namespace

QHash<QString, WorldMatch> readModrinthFiles(const QByteArray& body, const QHash<QString, WorldMod>& wanted)
{
    QHash<QString, WorldMatch> out;
    const QJsonObject versions = QJsonDocument::fromJson(body).object();
    for (auto it = versions.begin(); it != versions.end(); ++it) {
        const auto mod = wanted.constFind(it.key());
        const QJsonObject version = it.value().toObject();
        const QString project = version.value(QLatin1String("project_id")).toString();
        const QString id = version.value(QLatin1String("id")).toString();
        // Older ones are "archived" and are as public as the others.
        const QString status = version.value(QLatin1String("status")).toString(QStringLiteral("listed"));
        if (mod == wanted.cend() || project.isEmpty() || id.isEmpty() || (status != QLatin1String("listed") && status != QLatin1String("archived")))
            continue;
        for (const QJsonValue& value : version.value(QLatin1String("files")).toArray()) {
            const QJsonObject file = value.toObject();
            const QJsonObject sums = file.value(QLatin1String("hashes")).toObject();
            const QString name = file.value(QLatin1String("filename")).toString();
            const QString url = file.value(QLatin1String("url")).toString();
            if (sums.value(QLatin1String("sha1")).toString() != mod->sha1 || (!mod->sha512.isEmpty() && sums.value(QLatin1String("sha512")).toString() != mod->sha512))
                continue;
            const auto size = static_cast<qint64>(file.value(QLatin1String("size")).toDouble());
            if (!aJar(name) || !sizeFits(size, *mod) || !fromTheSite(url, QStringLiteral("modrinth.com")))
                continue;
            WorldMatch match;
            match.where = WorldMatch::Where::Modrinth;
            match.mod = *mod;
            match.pack.addonId = project;
            match.pack.provider = ModPlatform::ResourceProvider::MODRINTH;
            match.version.addonId = project;
            match.version.fileId = id;
            match.version.version = version.value(QLatin1String("name")).toString();
            match.version.versionNumber = version.value(QLatin1String("version_number")).toString();
            match.version.downloadUrl = url;
            match.version.fileName = name;
            match.version.fileSize = size;
            holdTo(match.version, *mod);
            out.insert(mod->sha1, match);
            break;
        }
    }
    return out;
}

QHash<QString, WorldMatch> readCurseforgeFiles(const QByteArray& body, const QHash<QString, WorldMod>& wanted)
{
    QHash<QString, WorldMatch> out;
    const QJsonObject data = QJsonDocument::fromJson(body).object().value(QLatin1String("data")).toObject();
    for (const QJsonValue& value : data.value(QLatin1String("exactMatches")).toArray()) {
        const QJsonObject file = value.toObject().value(QLatin1String("file")).toObject();
        const int project = file.value(QLatin1String("modId")).toInt();
        const int id = file.value(QLatin1String("id")).toInt();
        const int status = file.value(QLatin1String("fileStatus")).toInt();
        const QString name = file.value(QLatin1String("fileName")).toString();
        // 4 is approved and 10 released, in CurseForge's own numbers.
        if (project <= 0 || id <= 0 || (status != 4 && status != 10) || !file.value(QLatin1String("isAvailable")).toBool() || !aJar(name))
            continue;
        QString sha1;
        for (const QJsonValue& sum : file.value(QLatin1String("hashes")).toArray()) {
            if (sum.toObject().value(QLatin1String("algo")).toInt() == 1)
                sha1 = sum.toObject().value(QLatin1String("value")).toString().toLower();
        }
        // Found by a short sum that is easy to forge; the long one says whether it is the file.
        const auto mod = wanted.constFind(sha1);
        const auto size = static_cast<qint64>(file.value(QLatin1String("fileLength")).toDouble());
        if (mod == wanted.cend() || out.contains(sha1) || !sizeFits(size, *mod))
            continue;
        WorldMatch match;
        match.mod = *mod;
        match.pack.addonId = project;
        match.pack.provider = ModPlatform::ResourceProvider::FLAME;
        match.version.addonId = project;
        match.version.fileId = id;
        match.version.version = file.value(QLatin1String("displayName")).toString();
        match.version.versionNumber = match.version.version;
        if (match.version.versionNumber.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive))
            match.version.versionNumber.chop(4);
        match.version.fileName = name;
        match.version.fileSize = size;
        const QString url = file.value(QLatin1String("downloadUrl")).toString();
        if (fromTheSite(url, QStringLiteral("forgecdn.net"))) {
            match.where = WorldMatch::Where::CurseForge;
            match.version.downloadUrl = url;
        } else {
            match.where = WorldMatch::Where::CurseForgePage;
        }
        holdTo(match.version, *mod);
        out.insert(sha1, match);
    }
    return out;
}

void listedOnModrinth(QHash<QString, WorldMatch>& found, const QByteArray& body)
{
    QHash<QString, QJsonObject> projects;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).array())
        projects.insert(value.toObject().value(QLatin1String("id")).toString(), value.toObject());
    for (auto& match : found) {
        const auto it = projects.constFind(match.pack.addonId.toString());
        if (it == projects.cend())
            continue;
        const QString status = it->value(QLatin1String("status")).toString();
        if (status != QLatin1String("approved") && status != QLatin1String("archived"))
            continue;
        match.title = it->value(QLatin1String("title")).toString();
        match.pack.name = match.title;
        match.pack.slug = plainSlug(it->value(QLatin1String("slug")).toString());
        match.page = QStringLiteral("https://modrinth.com/mod/") + (match.pack.slug.isEmpty() ? match.pack.addonId.toString() : match.pack.slug);
    }
}

void listedOnCurseforge(QHash<QString, WorldMatch>& found, const QByteArray& body)
{
    QHash<int, QJsonObject> projects;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QLatin1String("data")).toArray())
        projects.insert(value.toObject().value(QLatin1String("id")).toInt(), value.toObject());
    for (auto& match : found) {
        const auto it = projects.constFind(match.pack.addonId.toInt());
        // 4 is approved.
        if (it == projects.cend() || it->value(QLatin1String("status")).toInt() != 4 || !it->value(QLatin1String("isAvailable")).toBool())
            continue;
        match.pack.slug = plainSlug(it->value(QLatin1String("slug")).toString());
        // Without it there is no page to point at, and none to trust.
        if (match.pack.slug.isEmpty())
            continue;
        match.title = it->value(QLatin1String("name")).toString();
        match.pack.name = match.title;
        match.page = QStringLiteral("https://www.curseforge.com/minecraft/mc-mods/") + match.pack.slug;
        // The author's own word on it, whatever the file says.
        const QJsonValue may = it->value(QLatin1String("allowModDistribution"));
        if (may.isBool() && !may.toBool()) {
            match.where = WorldMatch::Where::CurseForgePage;
            match.version.downloadUrl.clear();
        }
    }
}

WorldModsFind::WorldModsFind(QList<WorldMod> mods, Done done, QObject* parent) : QObject(parent), m_mods(std::move(mods)), m_done(std::move(done)) {}

QHash<QString, WorldMod> WorldModsFind::left() const
{
    QHash<QString, WorldMod> out;
    for (const WorldMod& mod : m_mods) {
        if (!m_found.contains(mod.sha1))
            out.insert(mod.sha1, mod);
    }
    return out;
}

void WorldModsFind::inParts(const QStringList& all, int most, const std::function<void(const QStringList&, std::function<void()>)>& send, const std::function<void()>& then)
{
    if (all.isEmpty())
        return then();
    auto open = std::make_shared<int>((static_cast<int>(all.size()) + most - 1) / most);
    for (qsizetype from = 0; from < all.size(); from += most) {
        send(all.mid(from, most), [open, then] {
            if (--*open == 0)
                then();
        });
    }
}

void WorldModsFind::start()
{
    askModrinth();
}

void WorldModsFind::askModrinth()
{
    const auto wanted = left();
    inParts(wanted.keys(), 500,
            [this, wanted](const QStringList& part, std::function<void()> answered) {
                const QByteArray body = compact({ { QStringLiteral("hashes"), QJsonArray::fromStringList(part) }, { QStringLiteral("algorithm"), QStringLiteral("sha1") } });
                fetchPost(this, QUrl(modrinthBase() + QStringLiteral("/version_files")), body, [this, wanted, answered](const Reply& reply) {
                    m_unsure = m_unsure || !reply.ok;
                    m_looking.insert(readModrinthFiles(reply.body, wanted));
                    answered();
                });
            },
            [this] { askModrinthProjects(); });
}

void WorldModsFind::askModrinthProjects()
{
    QStringList projects;
    for (const WorldMatch& match : std::as_const(m_looking))
        projects.append(match.pack.addonId.toString());
    projects.removeDuplicates();
    inParts(projects, 80,
            [this](const QStringList& part, std::function<void()> answered) {
                QUrl url(modrinthBase() + QStringLiteral("/projects"));
                QUrlQuery query;
                query.addQueryItem(QStringLiteral("ids"), QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(part)).toJson(QJsonDocument::Compact)));
                url.setQuery(query);
                fetch(this, url, [this, answered](const Reply& reply) {
                    m_unsure = m_unsure || !reply.ok;
                    listedOnModrinth(m_looking, reply.body);
                    answered();
                });
            },
            [this] {
                m_looking.removeIf([](const QHash<QString, WorldMatch>::iterator& one) { return one->title.isEmpty(); });
                m_found.insert(m_looking);
                m_looking.clear();
                askCurseforge();
            });
}

void WorldModsFind::askCurseforge()
{
    const auto wanted = left();
    QStringList marks;
    for (const WorldMod& mod : wanted) {
        if (mod.fingerprint != 0)
            marks.append(QString::number(mod.fingerprint));
    }
    inParts(marks, 500,
            [this, wanted](const QStringList& part, std::function<void()> answered) {
                QJsonArray numbers;
                for (const QString& mark : part)
                    numbers.append(static_cast<qint64>(mark.toLongLong()));
                fetchPost(this, QUrl(curseforgeBase() + QStringLiteral("/fingerprints")), compact({ { QStringLiteral("fingerprints"), numbers } }), [this, wanted, answered](const Reply& reply) {
                    m_unsure = m_unsure || !reply.ok;
                    m_looking.insert(readCurseforgeFiles(reply.body, wanted));
                    answered();
                });
            },
            [this] { askCurseforgeProjects(); });
}

void WorldModsFind::askCurseforgeProjects()
{
    QStringList projects;
    for (const WorldMatch& match : std::as_const(m_looking))
        projects.append(match.pack.addonId.toString());
    projects.removeDuplicates();
    inParts(projects, 500,
            [this](const QStringList& part, std::function<void()> answered) {
                QJsonArray ids;
                for (const QString& id : part)
                    ids.append(id.toInt());
                fetchPost(this, QUrl(curseforgeBase() + QStringLiteral("/mods")), compact({ { QStringLiteral("modIds"), ids } }), [this, answered](const Reply& reply) {
                    m_unsure = m_unsure || !reply.ok;
                    listedOnCurseforge(m_looking, reply.body);
                    answered();
                });
            },
            [this] {
                m_looking.removeIf([](const QHash<QString, WorldMatch>::iterator& one) { return one->title.isEmpty(); });
                m_found.insert(m_looking);
                m_looking.clear();
                finish();
            });
}

void WorldModsFind::finish()
{
    QList<WorldMatch> out;
    QStringList names;
    for (const WorldMod& mod : m_mods) {
        WorldMatch match = m_found.value(mod.sha1);
        // Two projects that call their file the same cannot both lie in one folder.
        const QString name = match.version.fileName.toCaseFolded();
        const bool taken = !name.isEmpty() && names.contains(name);
        if (match.title.isEmpty() || taken) {
            match = {};
            match.mod = mod;
            match.where = m_unsure && !taken ? WorldMatch::Where::Unknown : WorldMatch::Where::NotListed;
        } else {
            names.append(name);
        }
        out.append(match);
    }
    m_done(out);
}

}  // namespace Discovery
