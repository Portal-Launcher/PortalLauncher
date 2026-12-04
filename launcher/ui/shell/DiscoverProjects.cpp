// SPDX-License-Identifier: GPL-3.0-only
// The project page and what the library already has: the half of Discover that
// answers "what is this" and "do I have it".
#include "DiscoverBackend.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QtConcurrent>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "discover/DiscoverFetch.h"
#include "minecraft/MinecraftInstance.h"

namespace Portal {

namespace {

constexpr qint64 kRescanAfter = 60 * 1000;
constexpr qint64 kRecheckAfter = 15 * 60 * 1000;

QString hashMemoFile()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("hashes.json"));
}

QString idList(const QStringList& ids)
{
    QJsonArray array;
    for (const QString& id : ids)
        array.append(id);
    return QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact))));
}

QUrl apiUrl(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

// Modrinth files data packs under "mod" with "datapack" as the loader.
QString modrinthType(const QJsonObject& project)
{
    const QString type = project.value(QStringLiteral("project_type")).toString();
    if (type == QLatin1String("mod")) {
        const QJsonArray loaders = project.value(QStringLiteral("loaders")).toArray();
        if (loaders.size() == 1 && loaders.first().toString() == QLatin1String("datapack"))
            return QStringLiteral("datapack");
    }
    return Discovery::knownType(type) ? type : QStringLiteral("mod");
}

}  // namespace

QString Discover::typeOf(const QString& key) const
{
    const auto found = m_hits.constFind(key);
    return found == m_hits.constEnd() ? QStringLiteral("mod") : found.value().value(QStringLiteral("type")).toString();
}

QString Discover::titleOf(const QString& key) const
{
    return m_titles.value(key);
}

ModPlatform::IndexedPack Discover::packFrom(const QVariantMap& hit)
{
    ModPlatform::IndexedPack pack;
    const QString key = hit.value(QStringLiteral("id")).toString();
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    pack.provider = flame ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
    if (flame)
        pack.addonId = Discovery::rawIdOfKey(key).toInt();
    else
        pack.addonId = Discovery::rawIdOfKey(key);
    pack.name = hit.value(QStringLiteral("title")).toString();
    pack.slug = hit.value(QStringLiteral("slug")).toString();
    pack.description = hit.value(QStringLiteral("summary")).toString();
    pack.logoUrl = Discovery::remoteImageUrl(hit.value(QStringLiteral("icon")).toString().mid(QStringLiteral("image://discover/").size()));
    return pack;
}

// Asks the sites what a list of projects are called, in one request per site.
void Discover::nameProjects(const QStringList& keys, std::function<void()> done)
{
    QStringList modrinth;
    QJsonArray curseforge;
    for (const QString& key : keys) {
        if (m_titles.contains(key))
            continue;
        if (Discovery::sourceOfKey(key) == QLatin1String("curseforge"))
            curseforge.append(Discovery::rawIdOfKey(key).toInt());
        else if (!modrinth.contains(key))
            modrinth.append(key);
    }
    auto pending = std::make_shared<int>(0);
    auto finished = std::make_shared<std::function<void()>>(std::move(done));
    auto settle = [pending, finished] {
        if (--*pending == 0)
            (*finished)();
    };
    if (!modrinth.isEmpty()) {
        ++*pending;
        Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + idList(modrinth.mid(0, 80))), [this, settle](const Discovery::Reply& reply) {
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                const QJsonObject project = value.toObject();
                const QVariantMap hit = Discovery::modrinthProject(project, modrinthType(project));
                const QString key = hit.value(QStringLiteral("id")).toString();
                if (key.isEmpty())
                    continue;
                m_titles.insert(key, hit.value(QStringLiteral("title")).toString());
                if (!m_hits.contains(key))
                    m_hits.insert(key, hit);
            }
            settle();
        });
    }
    if (!curseforge.isEmpty()) {
        ++*pending;
        const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("modIds"), curseforge } }).toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), body, [this, settle](const Discovery::Reply& reply) {
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toArray()) {
                const QVariantMap hit = Discovery::curseforgeProject(value.toObject(), QStringLiteral("mod"));
                const QString key = hit.value(QStringLiteral("id")).toString();
                m_titles.insert(key, hit.value(QStringLiteral("title")).toString());
                if (!m_hits.contains(key))
                    m_hits.insert(key, hit);
            }
            settle();
        });
    }
    if (*pending == 0)
        QMetaObject::invokeMethod(this, [finished] { (*finished)(); }, Qt::QueuedConnection);
}

// ---- the project page ----

void Discover::openProject(const QString& projectId, const QString& instanceId)
{
    const quint64 serial = ++m_projectSerial;
    m_project.clear();
    m_projectError.clear();
    m_projectProblem.clear();
    m_projectState = QStringLiteral("loading");
    emit projectChanged();
    if (projectId.isEmpty()) {
        m_projectError = QStringLiteral("missing");
        m_projectState = QStringLiteral("error");
        emit projectChanged();
        return;
    }
    if (!instanceId.isEmpty())
        ensureContent(instanceId);

    const QString key = projectId;
    const QString raw = Discovery::rawIdOfKey(key);
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    ProjectData& data = m_projects[key];
    if (data.detailLoaded && data.versionsLoaded) {
        // Seen this session already; the page opens at once.
        QMetaObject::invokeMethod(
            this,
            [this, serial, key, instanceId] {
                if (serial == m_projectSerial)
                    publishProject(key, instanceId);
            },
            Qt::QueuedConnection);
        return;
    }

    auto problem = [this, serial](const Discovery::Reply& reply, bool vital) {
        if (serial != m_projectSerial || reply.ok || !vital)
            return;
        if (reply.problem == QLatin1String("notFound"))
            m_projectProblem = QStringLiteral("missing");
        else if (m_projectProblem.isEmpty())
            m_projectProblem = reply.problem == QLatin1String("rateLimited") || reply.problem == QLatin1String("server") ? reply.problem : QStringLiteral("offline");
    };
    auto settle = [this, serial, key, instanceId] {
        if (serial == m_projectSerial && --m_projectPending == 0)
            projectArrived(serial, key, instanceId);
    };

    if (!flame) {
        m_projectPending = 3;
        const QString base = Discovery::modrinthBase() + QStringLiteral("/project/") + raw;
        Discovery::fetch(this, apiUrl(base), [this, key, problem, settle](const Discovery::Reply& reply) {
            problem(reply, true);
            const QJsonObject project = QJsonDocument::fromJson(reply.body).object();
            if (reply.ok && !project.isEmpty()) {
                const QString known = m_hits.contains(key) ? typeOf(key) : modrinthType(project);
                QVariantMap hit = Discovery::modrinthProject(project, known);
                // The id asked for stays the id, even when it was a slug.
                hit.insert(QStringLiteral("id"), key);
                const QVariantMap before = m_hits.value(key);
                for (const char* kept : { "author", "alsoOn", "alsoId", "cover" }) {
                    if (hit.value(QLatin1String(kept)).toString().isEmpty() && before.contains(QLatin1String(kept)))
                        hit.insert(QLatin1String(kept), before.value(QLatin1String(kept)));
                }
                remember(hit);
                ProjectData& data = m_projects[key];
                data.pack = packFrom(hit);
                data.pack.addonId = project.value(QStringLiteral("id")).toString();
                data.packKnown = true;
                // Filled in key by key: the members may have arrived first.
                data.detail.insert(QStringLiteral("description"), Discovery::projectDescriptionHtml(project.value(QStringLiteral("body")).toString(), true));
                data.detail.insert(QStringLiteral("gallery"), Discovery::modrinthGallery(project));
                data.detail.insert(QStringLiteral("links"), Discovery::modrinthLinks(project, hit.value(QStringLiteral("type")).toString(), QString()));
                data.detail.insert(QStringLiteral("published"), static_cast<double>(Discovery::isoMillis(project.value(QStringLiteral("published")).toString())));
                data.detailLoaded = true;
            }
            settle();
        });
        Discovery::fetch(this, apiUrl(base + QStringLiteral("/version?include_changelog=true")), [this, key, problem, settle](const Discovery::Reply& reply) {
            problem(reply, true);
            if (reply.ok) {
                ProjectData& data = m_projects[key];
                data.versions.clear();
                for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                    const Discovery::ParsedVersion version = Discovery::modrinthVersion(value.toObject());
                    if (version.valid)
                        data.versions.append(version);
                }
                std::stable_sort(data.versions.begin(), data.versions.end(), [](const Discovery::ParsedVersion& a, const Discovery::ParsedVersion& b) {
                    return a.row.value(QStringLiteral("published")).toDouble() > b.row.value(QStringLiteral("published")).toDouble();
                });
                data.versionsLoaded = true;
            }
            settle();
        });
        Discovery::fetch(this, apiUrl(base + QStringLiteral("/members")), [this, key, problem, settle](const Discovery::Reply& reply) {
            problem(reply, false);
            QVariantList members;
            QString owner;
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                const QJsonObject member = value.toObject();
                const QJsonObject user = member.value(QStringLiteral("user")).toObject();
                const QString name = user.value(QStringLiteral("username")).toString();
                if (name.isEmpty())
                    continue;
                const QString role = member.value(QStringLiteral("role")).toString();
                if (owner.isEmpty() || member.value(QStringLiteral("is_owner")).toBool() || role.compare(QLatin1String("Owner"), Qt::CaseInsensitive) == 0)
                    owner = name;
                members.append(QVariantMap{ { "name", name }, { "role", role }, { "avatar", Discovery::imageUrl(user.value(QStringLiteral("avatar_url")).toString()) } });
            }
            m_projects[key].detail.insert(QStringLiteral("members"), members);
            m_projects[key].detail.insert(QStringLiteral("owner"), owner);
            settle();
        });
        return;
    }

    m_projectPending = 3;
    const QString base = Discovery::curseforgeBase() + QStringLiteral("/mods/") + raw;
    Discovery::fetch(this, apiUrl(base), [this, key, problem, settle](const Discovery::Reply& reply) {
        problem(reply, true);
        const QJsonObject mod = QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toObject();
        if (reply.ok && !mod.isEmpty()) {
            QVariantMap hit = Discovery::curseforgeProject(mod, typeOf(key));
            const QVariantMap before = m_hits.value(key);
            for (const char* kept : { "alsoOn", "alsoId" }) {
                if (before.contains(QLatin1String(kept)))
                    hit.insert(QLatin1String(kept), before.value(QLatin1String(kept)));
            }
            remember(hit);
            ProjectData& data = m_projects[key];
            data.pack = packFrom(hit);
            data.pack.websiteUrl = mod.value(QStringLiteral("links")).toObject().value(QStringLiteral("websiteUrl")).toString();
            data.packKnown = true;
            QVariantList members;
            for (const QJsonValue& value : mod.value(QStringLiteral("authors")).toArray()) {
                const QJsonObject author = value.toObject();
                members.append(QVariantMap{ { "name", author.value(QStringLiteral("name")).toString() },
                                            { "role", tr("Author") },
                                            { "avatar", Discovery::imageUrl(author.value(QStringLiteral("avatarUrl")).toString()) } });
            }
            data.detail.insert(QStringLiteral("gallery"), Discovery::curseforgeGallery(mod));
            data.detail.insert(QStringLiteral("links"), Discovery::curseforgeLinks(mod));
            data.detail.insert(QStringLiteral("members"), members);
            data.detail.insert(QStringLiteral("published"), static_cast<double>(Discovery::isoMillis(mod.value(QStringLiteral("dateCreated")).toString())));
            data.detailLoaded = true;
        }
        settle();
    });
    Discovery::fetch(this, apiUrl(base + QStringLiteral("/description")), [this, key, problem, settle](const Discovery::Reply& reply) {
        problem(reply, false);
        const QString html = QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toString();
        m_projects[key].detail.insert(QStringLiteral("description"), Discovery::projectDescriptionHtml(html, false));
        settle();
    });
    Discovery::fetch(this, apiUrl(base + QStringLiteral("/files?pageSize=50&index=0")), [this, key, serial, base, problem, settle](const Discovery::Reply& reply) {
        problem(reply, true);
        if (!reply.ok) {
            settle();
            return;
        }
        ProjectData& data = m_projects[key];
        data.versions.clear();
        for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toArray()) {
            const Discovery::ParsedVersion version = Discovery::curseforgeVersion(value.toObject());
            if (version.valid)
                data.versions.append(version);
        }
        std::stable_sort(data.versions.begin(), data.versions.end(), [](const Discovery::ParsedVersion& a, const Discovery::ParsedVersion& b) {
            return a.row.value(QStringLiteral("published")).toDouble() > b.row.value(QStringLiteral("published")).toDouble();
        });
        data.versionsLoaded = true;
        if (data.versions.isEmpty() || serial != m_projectSerial) {
            settle();
            return;
        }
        // CurseForge keeps each file's changelog behind a call of its own, so only the newest is read.
        const QString newest = data.versions.constFirst().row.value(QStringLiteral("id")).toString();
        Discovery::fetch(this, apiUrl(base + QStringLiteral("/files/") + newest + QStringLiteral("/changelog")), [this, key, settle](const Discovery::Reply& changes) {
            ProjectData& data = m_projects[key];
            if (changes.ok && !data.versions.isEmpty()) {
                const QString html = QJsonDocument::fromJson(changes.body).object().value(QStringLiteral("data")).toString();
                data.versions.first().row.insert(QStringLiteral("changelog"), Discovery::descriptionHtml(html, false));
            }
            settle();
        });
    });
}

void Discover::projectArrived(quint64 serial, const QString& key, const QString& instanceId)
{
    if (serial != m_projectSerial)
        return;
    ProjectData& data = m_projects[key];
    if (!data.detailLoaded || !data.versionsLoaded) {
        m_projectError = m_projectProblem.isEmpty() ? QStringLiteral("offline") : m_projectProblem;
        m_projectState = QStringLiteral("error");
        emit projectChanged();
        return;
    }
    // What the versions depend on is shown by name, so the names are asked for first.
    QStringList needed;
    for (const Discovery::ParsedVersion& version : std::as_const(data.versions)) {
        for (const QVariant& entry : version.row.value(QStringLiteral("dependencies")).toList()) {
            const QVariantMap dependency = entry.toMap();
            const QString kind = dependency.value(QStringLiteral("kind")).toString();
            const QString id = dependency.value(QStringLiteral("projectId")).toString();
            if ((kind == QLatin1String("required") || kind == QLatin1String("optional")) && !needed.contains(id) && needed.size() < 60)
                needed.append(id);
        }
    }
    nameProjects(needed, [this, serial, key, instanceId] {
        if (serial == m_projectSerial)
            publishProject(key, instanceId);
    });
}

QVariantList Discover::versionRows(const QString& key, const InstanceItem* item) const
{
    QVariantList rows;
    const auto found = m_projects.constFind(key);
    if (found == m_projects.constEnd())
        return rows;
    const QString type = typeOf(key);
    const Discovery::Target target = targetOf(item);
    for (const Discovery::ParsedVersion& version : found.value().versions) {
        QVariantMap row = version.row;
        QVariantList dependencies;
        for (const QVariant& entry : row.value(QStringLiteral("dependencies")).toList()) {
            QVariantMap dependency = entry.toMap();
            const QString kind = dependency.value(QStringLiteral("kind")).toString();
            // A modpack lists every mod inside it this way; that is not what "needs" means.
            if (kind != QLatin1String("required") && kind != QLatin1String("optional"))
                continue;
            const QString title = titleOf(dependency.value(QStringLiteral("projectId")).toString());
            if (title.isEmpty())
                continue;
            dependency.insert(QStringLiteral("title"), title);
            dependencies.append(dependency);
        }
        row.insert(QStringLiteral("dependencies"), dependencies);
        row.insert(QStringLiteral("compatible"), !item || Discovery::versionFits(type, row.value(QStringLiteral("gameVersions")).toStringList(), row.value(QStringLiteral("loaders")).toStringList(), target));
        rows.append(row);
    }
    return rows;
}

void Discover::publishProject(const QString& key, const QString& instanceId)
{
    const ProjectData& data = m_projects[key];
    QVariantMap project = m_hits.value(key);
    const QString owner = data.detail.value(QStringLiteral("owner")).toString();
    if (project.value(QStringLiteral("author")).toString().isEmpty() && !owner.isEmpty()) {
        project.insert(QStringLiteral("author"), owner);
        remember(project);
    }
    for (auto it = data.detail.constBegin(); it != data.detail.constEnd(); ++it)
        project.insert(it.key(), it.value());
    for (const char* list : { "gallery", "links", "members" }) {
        if (!project.contains(QLatin1String(list)))
            project.insert(QLatin1String(list), QVariantList());
    }
    if (!project.contains(QStringLiteral("description")))
        project.insert(QStringLiteral("description"), QString());
    const QVariantList rows = versionRows(key, instanceId.isEmpty() ? nullptr : m_library->itemFor(instanceId));
    project.insert(QStringLiteral("versions"), rows);
    if (project.value(QStringLiteral("latestVersion")).toString().isEmpty() && !rows.isEmpty()) {
        project.insert(QStringLiteral("latestVersion"), rows.constFirst().toMap().value(QStringLiteral("number")));
        QVariantMap hit = m_hits.value(key);
        hit.insert(QStringLiteral("latestVersion"), project.value(QStringLiteral("latestVersion")));
        remember(hit);
    }
    m_project = project;
    m_projectState = QStringLiteral("ready");
    emit projectChanged();
    // The versions say what the newest fitting build is, which the buttons want to know.
    bump();
}

// ---- what instances have ----

QList<Discovery::Folder> Discover::foldersFor(const InstanceItem* item) const
{
    QList<Discovery::Folder> folders;
    for (const char* type : { "mod", "resourcepack", "shader", "datapack" }) {
        const QString path = folderFor(item, QLatin1String(type));
        if (!path.isEmpty())
            folders.append({ QLatin1String(type), path });
    }
    return folders;
}

QString Discover::folderFor(const InstanceItem* item, const QString& type) const
{
    auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
    if (!instance)
        return {};
    if (type == QLatin1String("mod"))
        return instance->modsRoot();
    if (type == QLatin1String("resourcepack"))
        return instance->resourcePacksDir();
    if (type == QLatin1String("shader"))
        return instance->shaderPacksDir();
    if (type == QLatin1String("datapack"))
        return instance->dataPacksDir();
    return {};
}

Discover::Content& Discover::contentFor(const QString& instanceId)
{
    return m_content[instanceId];
}

void Discover::ensureContent(const QString& instanceId, bool force)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item)
        return;
    Content& content = contentFor(instanceId);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (content.scanning || (!force && content.ready && now - content.scannedAt < kRescanAfter))
        return;
    content.scanning = true;
    const QList<Discovery::Folder> folders = foldersFor(item);
    // Files with no entry of their own are only looked up for the instance the page is open for.
    const bool hashToo = !content.asked;
    const QString memo = hashMemoFile();
    auto* watcher = new QFutureWatcher<Discovery::Scan>(this);
    connect(watcher, &QFutureWatcher<Discovery::Scan>::finished, this, [this, watcher, instanceId, hashToo] {
        watcher->deleteLater();
        const Discovery::Scan scan = watcher->result();
        Content& content = contentFor(instanceId);
        // Matches found by hash earlier are still true for files that are still there.
        Discovery::InstalledSet next = scan.set;
        for (const Discovery::Installed& old : content.set.all()) {
            if (next.contains(old.key) || old.hash.isEmpty())
                continue;
            for (const Discovery::UnknownFile& file : scan.unknown) {
                if (file.fileName == old.fileName) {
                    next.add(old);
                    break;
                }
            }
        }
        content.set = next;
        content.scanning = false;
        content.ready = true;
        content.scannedAt = QDateTime::currentMSecsSinceEpoch();
        bump();
        if (hashToo) {
            content.asked = true;
            lookupUnknown(instanceId, scan.unknown);
        }
    });
    watcher->setFuture(QtConcurrent::run([folders, hashToo, memo] {
        Discovery::Scan scan = Discovery::scanFolders(folders);
        if (hashToo && !scan.unknown.isEmpty()) {
            Discovery::HashMemo hashes(memo);
            Discovery::hashUnknown(scan, hashes);
        }
        return scan;
    }));
}

void Discover::ensureAllContent()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_allScannedAt < kRescanAfter)
        return;
    m_allScannedAt = now;
    for (const InstanceItem* item : m_library->instances()) {
        Content& content = contentFor(item->instanceId());
        if (content.ready || content.scanning)
            continue;
        // No hashing here: this is every instance, and only their own records are read.
        content.asked = true;
        ensureContent(item->instanceId());
        content.asked = false;
    }
}

// Files somebody dropped into the folder have no record of where they came from.
// Modrinth can say what a file is from its hash, all of them in one request.
void Discover::lookupUnknown(const QString& instanceId, const QList<Discovery::UnknownFile>& files)
{
    QJsonArray hashes;
    QHash<QString, Discovery::UnknownFile> byHash;
    for (const Discovery::UnknownFile& file : files) {
        if (file.sha1.isEmpty() || hashes.size() >= 400)
            continue;
        hashes.append(file.sha1);
        byHash.insert(file.sha1, file);
    }
    if (hashes.isEmpty())
        return;
    const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("hashes"), hashes }, { QStringLiteral("algorithm"), QStringLiteral("sha1") } }).toJson(QJsonDocument::Compact);
    Discovery::fetchPost(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/version_files")), body, [this, instanceId, byHash](const Discovery::Reply& reply) {
        if (!reply.ok)
            return;
        const QJsonObject found = QJsonDocument::fromJson(reply.body).object();
        Content& content = contentFor(instanceId);
        int added = 0;
        for (auto it = found.constBegin(); it != found.constEnd(); ++it) {
            const QJsonObject version = it.value().toObject();
            const Discovery::UnknownFile file = byHash.value(it.key());
            Discovery::Installed have;
            have.key = version.value(QStringLiteral("project_id")).toString();
            have.versionId = version.value(QStringLiteral("id")).toString();
            have.versionNumber = version.value(QStringLiteral("version_number")).toString();
            have.fileName = file.fileName;
            have.hash = it.key();
            have.hashFormat = QStringLiteral("sha1");
            have.type = file.type;
            if (have.key.isEmpty() || content.set.contains(have.key))
                continue;
            content.set.add(have);
            added++;
        }
        if (added > 0)
            bump();
    });
}

// Asks which of an instance's mods have a newer build for its game version and
// loader: Modrinth by the files' hashes, CurseForge by the projects' ids, one
// request each however many mods there are.
void Discover::checkUpdates(const QString& instanceId)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    Content& content = contentFor(instanceId);
    if (!item || !content.ready || content.updatesState == QLatin1String("checking"))
        return;
    const Discovery::Target target = targetOf(item);
    QHash<QString, QJsonArray> byFormat;
    QJsonArray flame;
    for (const Discovery::Installed& have : content.set.all()) {
        if (have.type != QLatin1String("mod"))
            continue;
        if (Discovery::sourceOfKey(have.key) == QLatin1String("curseforge")) {
            if (flame.size() < 1000)
                flame.append(Discovery::rawIdOfKey(have.key).toInt());
            continue;
        }
        if (have.hash.isEmpty())
            continue;
        const QString format = have.hashFormat.isEmpty() ? QStringLiteral("sha1") : have.hashFormat;
        if (format == QLatin1String("sha1") || format == QLatin1String("sha512"))
            byFormat[format].append(have.hash);
    }
    content.latest.clear();
    if ((byFormat.isEmpty() && flame.isEmpty()) || target.mcVersion.isEmpty() || target.isVanilla()) {
        content.updatesState = QStringLiteral("checked");
        bump();
        return;
    }
    content.updatesState = QStringLiteral("checking");
    bump();
    QJsonArray loaders{ target.loader };
    if (target.loader == QLatin1String("quilt"))
        loaders.append(QStringLiteral("fabric"));
    auto pending = std::make_shared<int>(static_cast<int>(byFormat.size()) + (flame.isEmpty() ? 0 : 1));
    if (!flame.isEmpty()) {
        // CurseForge lists each project's newest file per game version and loader, which is all this needs.
        const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("modIds"), flame } }).toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), body, [this, instanceId, target, pending](const Discovery::Reply& reply) {
            Content& content = contentFor(instanceId);
            QStringList wanted{ target.loader };
            if (target.loader == QLatin1String("quilt"))
                wanted.append(QStringLiteral("fabric"));
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toArray()) {
                const QJsonObject mod = value.toObject();
                const QString key = Discovery::projectKey(QStringLiteral("curseforge"), QString::number(mod.value(QStringLiteral("id")).toInt()));
                const Discovery::Installed* have = content.set.find(key);
                if (!reply.ok || !have)
                    continue;
                qint64 newest = 0;
                QString name;
                bool release = false;
                for (const QJsonValue& entry : mod.value(QStringLiteral("latestFilesIndexes")).toArray()) {
                    const QJsonObject index = entry.toObject();
                    const int loader = index.value(QStringLiteral("modLoader")).toInt(-1);
                    bool fits = false;
                    for (const QString& one : std::as_const(wanted))
                        fits = fits || Discovery::curseforgeLoaderId(one) == loader;
                    if (!fits || index.value(QStringLiteral("gameVersion")).toString() != target.mcVersion)
                        continue;
                    // Releases before betas and alphas, then the newer file.
                    const bool isRelease = index.value(QStringLiteral("releaseType")).toInt() == 1;
                    const qint64 id = static_cast<qint64>(index.value(QStringLiteral("fileId")).toDouble());
                    if ((isRelease && !release) || (isRelease == release && id > newest)) {
                        newest = id;
                        release = isRelease;
                        name = index.value(QStringLiteral("filename")).toString();
                    }
                }
                if (newest > have->versionId.toLongLong()) {
                    if (name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive))
                        name.chop(4);
                    content.latest.insert(key, { QString::number(newest), name });
                }
            }
            if (--*pending == 0) {
                content.updatesState = QStringLiteral("checked");
                bump();
            }
        });
    }
    for (auto it = byFormat.constBegin(); it != byFormat.constEnd(); ++it) {
        const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("hashes"), it.value() },
                                                           { QStringLiteral("algorithm"), it.key() },
                                                           { QStringLiteral("loaders"), loaders },
                                                           { QStringLiteral("game_versions"), QJsonArray{ Discovery::modrinthGameVersion(target.mcVersion) } } })
                                    .toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/version_files/update")), body, [this, instanceId, pending](const Discovery::Reply& reply) {
            Content& content = contentFor(instanceId);
            if (reply.ok) {
                const QJsonObject found = QJsonDocument::fromJson(reply.body).object();
                for (auto it = found.constBegin(); it != found.constEnd(); ++it) {
                    const QJsonObject version = it.value().toObject();
                    const Discovery::Installed* have = content.set.findByHash(it.key());
                    const QString id = version.value(QStringLiteral("id")).toString();
                    if (!have || id.isEmpty() || id == have->versionId)
                        continue;
                    // The same file under another id is not an update.
                    bool sameFile = false;
                    for (const QJsonValue& file : version.value(QStringLiteral("files")).toArray()) {
                        const QJsonObject sums = file.toObject().value(QStringLiteral("hashes")).toObject();
                        sameFile = sameFile || sums.value(QStringLiteral("sha1")).toString() == it.key() || sums.value(QStringLiteral("sha512")).toString() == it.key();
                    }
                    if (!sameFile)
                        content.latest.insert(have->key, { id, version.value(QStringLiteral("version_number")).toString() });
                }
            }
            if (--*pending == 0) {
                content.updatesState = QStringLiteral("checked");
                bump();
            }
        });
    }
}

int Discover::updateCount(const QString& instanceId)
{
    if (!m_library->itemFor(instanceId))
        return 0;
    ensureContent(instanceId);
    Content& content = contentFor(instanceId);
    if (content.ready && content.updatesState.isEmpty())
        checkUpdates(instanceId);
    return static_cast<int>(content.latest.size());
}

QString Discover::updatesState(const QString& instanceId)
{
    return m_content.value(instanceId).updatesState;
}

const Discovery::Installed* Discover::installedOf(const Content& content, const QString& key) const
{
    if (const Discovery::Installed* have = content.set.find(key))
        return have;
    const QString also = m_hits.value(key).value(QStringLiteral("alsoId")).toString();
    return also.isEmpty() ? nullptr : content.set.find(also);
}

InstanceItem* Discover::packInstance(const QString& key) const
{
    InstanceItem* first = nullptr;
    const QString wanted = Discovery::sourceOfKey(key) == QLatin1String("curseforge") ? QStringLiteral("flame") : QStringLiteral("modrinth");
    const QString raw = Discovery::rawIdOfKey(key);
    const QString slug = m_hits.value(key).value(QStringLiteral("slug")).toString();
    // Every card on the page asks this, again each time anything changes, so the
    // library is read once into an index rather than once per card.
    if (!m_packIndexFresh) {
        m_packIndex.clear();
        for (InstanceItem* item : m_library->instances()) {
            const BaseInstance* instance = item->instance();
            if (instance && instance->isManagedPack())
                m_packIndex[instance->getManagedPackType() + QLatin1Char('|') + instance->getManagedPackID()].append(item);
        }
        m_packIndexFresh = true;
    }
    QList<InstanceItem*> made = m_packIndex.value(wanted + QLatin1Char('|') + raw);
    if (!slug.isEmpty() && slug != raw)
        made += m_packIndex.value(wanted + QLatin1Char('|') + slug);
    for (InstanceItem* item : std::as_const(made)) {
        if (item->instanceId() == m_packInstanceId)
            return item;
        if (!first)
            first = item;
    }
    return first;
}

Discovery::Fit Discover::fitFor(const QString& key, const InstanceItem* item) const
{
    const QVariantMap hit = m_hits.value(key);
    const QString type = hit.value(QStringLiteral("type")).toString();
    Discovery::Fit fit = Discovery::projectFits(type, hit.value(QStringLiteral("gameVersions")).toStringList(), hit.value(QStringLiteral("loaders")).toStringList(), targetOf(item));
    if (fit.ok && folderFor(item, type).isEmpty()) {
        fit.ok = false;
        if (type == QLatin1String("datapack")) {
            fit.reason = tr("No shared data pack folder");
            fit.detail = tr("Turn on global data packs in the instance's settings");
        } else {
            fit.reason = tr("Not a Minecraft instance");
        }
    }
    return fit;
}

QPair<QString, QString> Discover::latestFor(const QString& key, const QString& instanceId, const InstanceItem* item) const
{
    const auto content = m_content.constFind(instanceId);
    if (content != m_content.constEnd()) {
        const auto known = content.value().latest.constFind(key);
        if (known != content.value().latest.constEnd())
            return known.value();
    }
    const auto data = m_projects.constFind(key);
    if (data == m_projects.constEnd() || !data.value().versionsLoaded)
        return {};
    QVariantList rows;
    for (const Discovery::ParsedVersion& version : data.value().versions)
        rows.append(version.row);
    const int at = Discovery::pickVersion(rows, typeOf(key), targetOf(item));
    if (at < 0)
        return {};
    const QVariantMap row = rows.at(at).toMap();
    return { row.value(QStringLiteral("id")).toString(), row.value(QStringLiteral("number")).toString() };
}

QVariantMap Discover::status(const QString& projectId, const QString& instanceId)
{
    QVariantMap out{ { "state", QStringLiteral("available") }, { "count", 0 } };
    const auto known = m_hits.constFind(projectId);
    if (known == m_hits.constEnd())
        return out;
    const QString type = known.value().value(QStringLiteral("type")).toString();
    if (type == QLatin1String("modpack")) {
        const InstanceItem* item = packInstance(projectId);
        if (!item)
            return out;
        const BaseInstance* instance = item->instance();
        const QString have = instance->getManagedPackVersionName();
        QString latestId;
        QString latest;
        const auto data = m_projects.constFind(projectId);
        if (data != m_projects.constEnd() && data.value().versionsLoaded) {
            // The newest release, or the newest of anything when the pack has none.
            for (const Discovery::ParsedVersion& version : data.value().versions) {
                if (latestId.isEmpty() || version.row.value(QStringLiteral("channel")).toString() == QLatin1String("release")) {
                    latestId = version.row.value(QStringLiteral("id")).toString();
                    latest = version.row.value(QStringLiteral("number")).toString();
                    if (version.row.value(QStringLiteral("channel")).toString() == QLatin1String("release"))
                        break;
                }
            }
        }
        const bool newer = !latestId.isEmpty() && latestId != instance->getManagedPackVersionID();
        out.insert(QStringLiteral("state"), newer ? QStringLiteral("update") : QStringLiteral("installed"));
        out.insert(QStringLiteral("instanceId"), item->instanceId());
        out.insert(QStringLiteral("instanceName"), item->name());
        out.insert(QStringLiteral("installed"), have);
        out.insert(QStringLiteral("installedId"), instance->getManagedPackVersionID());
        out.insert(QStringLiteral("latestId"), latestId);
        out.insert(QStringLiteral("latest"), newer ? latest : have);
        return out;
    }

    const InstanceItem* item = instanceId.isEmpty() ? nullptr : m_library->itemFor(instanceId);
    if (!item) {
        out.insert(QStringLiteral("count"), installedIn(projectId).size());
        return out;
    }
    ensureContent(instanceId);
    const Content& content = contentFor(instanceId);
    const QPair<QString, QString> latest = latestFor(projectId, instanceId, item);
    const Discovery::Status status = Discovery::statusFor(installedOf(content, projectId), latest.first, latest.second, fitFor(projectId, item));
    out.insert(QStringLiteral("state"), status.state);
    out.insert(QStringLiteral("installed"), status.installed);
    out.insert(QStringLiteral("latest"), status.latest);
    out.insert(QStringLiteral("reason"), status.reason);
    out.insert(QStringLiteral("detail"), status.detail);
    return out;
}

QVariantList Discover::installedIn(const QString& projectId)
{
    ensureAllContent();
    QVariantList out;
    for (const InstanceItem* item : m_library->instances()) {
        const auto content = m_content.constFind(item->instanceId());
        if (content == m_content.constEnd())
            continue;
        if (const Discovery::Installed* have = installedOf(content.value(), projectId))
            out.append(QVariantMap{ { "instanceId", item->instanceId() }, { "name", item->name() }, { "version", have->versionNumber } });
    }
    return out;
}

QVariantList Discover::targets(const QString& projectId)
{
    ensureAllContent();
    struct Row {
        InstanceItem* item;
        QVariantMap map;
        bool compatible;
    };
    QList<Row> rows;
    for (InstanceItem* item : m_library->instances()) {
        const Discovery::Fit fit = fitFor(projectId, item);
        const auto content = m_content.constFind(item->instanceId());
        const Discovery::Installed* have = content == m_content.constEnd() ? nullptr : installedOf(content.value(), projectId);
        const QPair<QString, QString> latest = fit.ok ? latestFor(projectId, item->instanceId(), item) : QPair<QString, QString>();
        // The picker treats "installed equals latest" as nothing to do, so an unknown latest reads as up to date.
        const QString installed = have ? (have->versionNumber.isEmpty() ? tr("installed") : have->versionNumber) : QString();
        const bool newer = have && !latest.first.isEmpty() && latest.first != have->versionId;
        rows.append({ item,
                      { { "instance", QVariant::fromValue(static_cast<QObject*>(item)) },
                        { "compatible", fit.ok },
                        { "reason", fit.reason },
                        { "detail", fit.detail },
                        { "installed", installed },
                        { "latest", have ? (newer ? latest.second : installed) : latest.second } },
                      fit.ok });
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.compatible != b.compatible)
            return a.compatible;
        return a.item->lastPlayed() > b.item->lastPlayed();
    });
    QVariantList out;
    for (const Row& row : std::as_const(rows))
        out.append(row.map);
    return out;
}

QVariant Discover::plan(const QString& projectId, const QString& instanceId, const QString& versionId)
{
    const auto known = m_hits.constFind(projectId);
    if (known == m_hits.constEnd())
        return jsNull();
    const QVariantMap hit = known.value();
    const QString type = hit.value(QStringLiteral("type")).toString();
    const bool pack = type == QLatin1String("modpack");
    const InstanceItem* item = instanceId.isEmpty() ? nullptr : m_library->itemFor(instanceId);

    QVariantMap version;
    const QVariantList rows = versionRows(projectId, item);
    for (const QVariant& row : rows) {
        if (!versionId.isEmpty() && row.toMap().value(QStringLiteral("id")).toString() == versionId)
            version = row.toMap();
    }
    if (version.isEmpty() && !rows.isEmpty()) {
        // A pack fits anywhere, so this is its newest release, the one an install takes.
        const int at = item || pack ? Discovery::pickVersion(rows, type, targetOf(item)) : 0;
        if (at >= 0)
            version = rows.at(at).toMap();
    }

    QVariantList needs;
    if (!pack) {
        const Content content = m_content.value(instanceId);
        for (const QVariant& entry : version.value(QStringLiteral("dependencies")).toList()) {
            const QVariantMap dependency = entry.toMap();
            const QString key = dependency.value(QStringLiteral("projectId")).toString();
            if (dependency.value(QStringLiteral("kind")).toString() != QLatin1String("required") || (item && installedOf(content, key)))
                continue;
            needs.append(QVariantMap{ { "projectId", key }, { "title", dependency.value(QStringLiteral("title")) } });
        }
    }
    const QStringList games = hit.value(QStringLiteral("gameVersions")).toStringList();
    const QStringList loaders = hit.value(QStringLiteral("loaders")).toStringList();
    return QVariantMap{
        { "versionId", version.value(QStringLiteral("id")).toString() },
        { "versionNumber", version.isEmpty() ? hit.value(QStringLiteral("latestVersion")).toString() : version.value(QStringLiteral("number")).toString() },
        { "size", version.value(QStringLiteral("size"), 0) },
        { "requires", needs },
        { "newInstance", pack },
        { "mcVersion", pack ? version.value(QStringLiteral("gameVersions")).toStringList().value(0, games.value(0)) : item ? item->mcVersion() : QString() },
        { "loader", pack ? loaderLabel(version.value(QStringLiteral("loaders")).toStringList().value(0, loaders.value(0))) : item ? item->loader() : QString() },
        { "channel", version.value(QStringLiteral("channel")).toString() },
        { "modCount", hit.value(QStringLiteral("modCount"), 0) },
        { "manual", QVariantList() },
    };
}

// ---- modpack updates ----

QString Discover::packBackFile(const BaseInstance* instance)
{
    return instance ? FS::PathCombine(instance->instanceRoot(), QStringLiteral("portal-pack-back.json")) : QString();
}

QVariantMap Discover::packBack(const QString& key) const
{
    const InstanceItem* item = packInstance(key);
    const BaseInstance* instance = item ? item->instance() : nullptr;
    if (!instance)
        return {};
    QFile file(packBackFile(instance));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QVariantMap back = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
    // Written for this pack and for a version the instance is not already on.
    if (back.value(QStringLiteral("project")).toString() != key || back.value(QStringLiteral("versionId")).toString().isEmpty() ||
        back.value(QStringLiteral("versionId")).toString() == instance->getManagedPackVersionID())
        return {};
    back.insert(QStringLiteral("instanceId"), item->instanceId());
    back.insert(QStringLiteral("from"), instance->getManagedPackVersionName());
    return back;
}

QVariantMap Discover::canRollback(const QString& projectId) const
{
    const QVariantMap back = packBack(projectId);
    return { { "available", !back.isEmpty() }, { "version", back.value(QStringLiteral("version")) }, { "from", back.value(QStringLiteral("from")) } };
}

// ---- what a pack holds ----

QVariantMap Discover::packVersionRow(const QString& key, const QString& versionId) const
{
    const auto data = m_projects.constFind(key);
    if (data == m_projects.constEnd() || !data.value().versionsLoaded)
        return {};
    QVariantList rows;
    for (const Discovery::ParsedVersion& version : data.value().versions) {
        if (!versionId.isEmpty() && version.row.value(QStringLiteral("id")).toString() == versionId)
            return version.row;
        rows.append(version.row);
    }
    const int at = Discovery::pickVersion(rows, QStringLiteral("modpack"), Discovery::Target());
    return at < 0 ? QVariantMap() : rows.at(at).toMap();
}

QVariantMap Discover::packContents(const QString& projectId, const QString& versionId)
{
    QVariantMap out{ { "state", QStringLiteral("none") }, { "count", 0 }, { "items", QVariantList() } };
    if (typeOf(projectId) != QLatin1String("modpack") || Discovery::sourceOfKey(projectId) != QLatin1String("modrinth"))
        return out;
    const QVariantMap version = packVersionRow(projectId, versionId);
    QStringList ids;
    for (const QVariant& entry : version.value(QStringLiteral("dependencies")).toList()) {
        const QVariantMap dependency = entry.toMap();
        const QString id = dependency.value(QStringLiteral("projectId")).toString();
        if (dependency.value(QStringLiteral("kind")).toString() == QLatin1String("embedded") && !id.isEmpty() && !ids.contains(id))
            ids.append(id);
    }
    // Older packs and packs whose files are not on Modrinth do not list what is inside.
    if (ids.isEmpty())
        return out;
    out.insert(QStringLiteral("versionNumber"), version.value(QStringLiteral("number")));
    out.insert(QStringLiteral("count"), ids.size());
    const QString contentsKey = projectId + QLatin1Char('|') + version.value(QStringLiteral("id")).toString();
    auto known = m_packContents.find(contentsKey);
    if (known == m_packContents.end()) {
        m_packContents[contentsKey].ids = ids;
        askPackContents(contentsKey, ids);
        out.insert(QStringLiteral("state"), QStringLiteral("loading"));
        return out;
    }
    if (!known->ready) {
        out.insert(QStringLiteral("state"), known->failed ? QStringLiteral("error") : QStringLiteral("loading"));
        return out;
    }
    QVariantList items;
    for (const QString& id : std::as_const(known->ids)) {
        const QVariantMap hit = m_hits.value(id);
        if (hit.isEmpty())
            continue;
        items.append(QVariantMap{ { "id", id },
                                  { "title", hit.value(QStringLiteral("title")) },
                                  { "icon", hit.value(QStringLiteral("icon")) },
                                  { "type", hit.value(QStringLiteral("type")) },
                                  { "summary", hit.value(QStringLiteral("summary")) },
                                  { "downloads", hit.value(QStringLiteral("downloads")) } });
    }
    // The ones people know first, so the list reads as what the pack is built on.
    std::stable_sort(items.begin(), items.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QStringLiteral("downloads")).toDouble() > b.toMap().value(QStringLiteral("downloads")).toDouble();
    });
    out.insert(QStringLiteral("state"), QStringLiteral("ready"));
    out.insert(QStringLiteral("items"), items);
    return out;
}

void Discover::askPackContents(const QString& contentsKey, const QStringList& ids)
{
    QStringList unknown;
    for (const QString& id : ids) {
        if (!m_hits.contains(id))
            unknown.append(id);
    }
    auto pending = std::make_shared<int>(0);
    auto failed = std::make_shared<bool>(false);
    auto settle = [this, contentsKey, pending, failed] {
        if (--*pending > 0)
            return;
        PackContents& contents = m_packContents[contentsKey];
        contents.ready = !*failed;
        contents.failed = *failed;
        bump();
    };
    // A hundred ids at a time keeps each address well under what servers accept.
    for (qsizetype from = 0; from < unknown.size(); from += 100) {
        ++*pending;
        Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + idList(unknown.mid(from, 100))),
                         [this, settle, failed](const Discovery::Reply& reply) {
                             if (!reply.ok)
                                 *failed = true;
                             for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                                 const QJsonObject project = value.toObject();
                                 const QVariantMap hit = Discovery::modrinthProject(project, modrinthType(project));
                                 const QString key = hit.value(QStringLiteral("id")).toString();
                                 if (key.isEmpty())
                                     continue;
                                 m_titles.insert(key, hit.value(QStringLiteral("title")).toString());
                                 if (!m_hits.contains(key))
                                     m_hits.insert(key, hit);
                             }
                             settle();
                         });
    }
    if (*pending == 0) {
        ++*pending;
        QMetaObject::invokeMethod(this, settle, Qt::QueuedConnection);
    }
}

// ---- from an installed file back to its page ----

void Discover::openInstalled(const QString& instanceId, const QString& fileName, const QString& link)
{
    QString key;
    InstanceItem* item = m_library->itemFor(instanceId);
    if (item && !fileName.isEmpty()) {
        const auto known = m_content.constFind(instanceId);
        Discovery::InstalledSet set;
        if (known != m_content.constEnd() && known.value().ready) {
            set = known.value().set;
        } else {
            // A few small index files, read once; the full scan is for the page itself.
            set = Discovery::scanFolders(foldersFor(item)).set;
        }
        for (const Discovery::Installed& entry : set.all()) {
            if (entry.fileName == fileName) {
                key = entry.key;
                break;
            }
        }
    }
    // A Modrinth address names the project by its slug, which the site takes as an id.
    if (key.isEmpty()) {
        static const QRegularExpression modrinth(QStringLiteral("^https?://(?:www\\.)?modrinth\\.com/(?:mod|resourcepack|shader|datapack|plugin)/([^/?#]+)"));
        const QRegularExpressionMatch found = modrinth.match(link);
        if (found.hasMatch())
            key = found.captured(1);
    }
    if (key.isEmpty()) {
        if (!link.isEmpty())
            m_app->openExternal(link);
        return;
    }
    QVariantMap args{ { "projectId", key } };
    if (item)
        args.insert(QStringLiteral("instanceId"), instanceId);
    emit m_app->navigateRequested(QStringLiteral("discover"), args);
}

QVariant Discover::updatePlan(const QString& projectId, const QString& versionId)
{
    const InstanceItem* item = packInstance(projectId);
    const auto data = m_projects.constFind(projectId);
    if (!item || typeOf(projectId) != QLatin1String("modpack"))
        return jsNull();
    const BaseInstance* instance = item->instance();
    QVariantMap to;
    if (data != m_projects.constEnd()) {
        for (const Discovery::ParsedVersion& version : data.value().versions) {
            const QString id = version.row.value(QStringLiteral("id")).toString();
            if (versionId.isEmpty() ? (to.isEmpty() || version.row.value(QStringLiteral("channel")).toString() == QLatin1String("release")) : id == versionId) {
                to = version.row;
                if (!versionId.isEmpty() || version.row.value(QStringLiteral("channel")).toString() == QLatin1String("release"))
                    break;
            }
        }
    }
    const QString fromId = instance->getManagedPackVersionID();
    const QString toId = to.value(QStringLiteral("id")).toString();
    const QString planKey = projectId + QLatin1Char('|') + fromId + QLatin1Char('|') + toId;
    // Modrinth lists what is inside each pack version, so the two lists can be compared. CurseForge does not.
    const bool comparable = Discovery::sourceOfKey(projectId) == QLatin1String("modrinth") && !fromId.isEmpty() && !toId.isEmpty();
    if (comparable && !m_packPlans.value(planKey).asked) {
        m_packPlans[planKey].asked = true;
        askPackPlan(planKey, fromId, toId);
    }
    const PackPlan changes = m_packPlans.value(planKey);
    return QVariantMap{
        { "projectId", projectId },
        { "instanceId", item->instanceId() },
        { "instanceName", item->name() },
        { "from", instance->getManagedPackVersionName() },
        { "to", to.value(QStringLiteral("number")).toString() },
        { "size", to.value(QStringLiteral("size"), 0) },
        { "added", changes.added },
        { "removed", changes.removed },
        { "updated", changes.updated },
        { "changesKnown", comparable && changes.ready },
        { "loading", comparable && !changes.ready },
        // What the pack's own settings files would change is only known once it is unpacked.
        { "configChanged", -1 },
        { "configKept", QStringList() },
        { "keeps", QVariantList{ QVariantMap{ { "label", tr("Your worlds and their backups") }, { "detail", tr("Nothing in saves is touched") } },
                                 QVariantMap{ { "label", tr("Mods you added yourself") }, { "detail", tr("Only files the pack installed are replaced") } } } },
    };
}

void Discover::askPackPlan(const QString& planKey, const QString& fromId, const QString& toId)
{
    Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/versions?ids=") + idList({ fromId, toId })), [this, planKey, fromId, toId](const Discovery::Reply& reply) {
        QHash<QString, QString> before;
        QHash<QString, QString> after;
        for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
            const QJsonObject version = value.toObject();
            QHash<QString, QString>& into = version.value(QStringLiteral("id")).toString() == fromId ? before : after;
            for (const QJsonValue& entry : version.value(QStringLiteral("dependencies")).toArray()) {
                const QJsonObject dependency = entry.toObject();
                const QString project = dependency.value(QStringLiteral("project_id")).toString();
                if (!project.isEmpty() && dependency.value(QStringLiteral("dependency_type")).toString() == QLatin1String("embedded"))
                    into.insert(project, dependency.value(QStringLiteral("version_id")).toString());
            }
        }
        if (!reply.ok || before.isEmpty() || after.isEmpty()) {
            // Nothing to compare (an older pack that does not list its mods): the dialog shows the two versions only.
            m_packPlans.remove(planKey);
            m_packPlans[planKey].asked = true;
            m_packPlans[planKey].ready = true;
            bump();
            return;
        }
        QStringList projects;
        QStringList versions;
        for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
            if (!before.contains(it.key()) || before.value(it.key()) != it.value()) {
                projects.append(it.key());
                versions.append(it.value());
                if (before.contains(it.key()))
                    versions.append(before.value(it.key()));
            }
        }
        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            if (!after.contains(it.key())) {
                projects.append(it.key());
                versions.append(it.value());
            }
        }
        versions.removeAll(QString());
        auto numbers = std::make_shared<QHash<QString, QString>>();
        auto finish = [this, planKey, before, after, numbers] {
            PackPlan plan;
            plan.asked = true;
            plan.ready = true;
            auto title = [this](const QString& project) { return titleOf(project).isEmpty() ? project : titleOf(project); };
            for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
                if (!before.contains(it.key()))
                    plan.added.append(QVariantMap{ { "title", title(it.key()) }, { "version", numbers->value(it.value()) } });
                else if (before.value(it.key()) != it.value())
                    plan.updated.append(QVariantMap{ { "title", title(it.key()) }, { "from", numbers->value(before.value(it.key())) }, { "to", numbers->value(it.value()) } });
            }
            for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
                if (!after.contains(it.key()))
                    plan.removed.append(QVariantMap{ { "title", title(it.key()) }, { "version", numbers->value(it.value()) } });
            }
            auto byTitle = [](const QVariant& a, const QVariant& b) {
                return a.toMap().value(QStringLiteral("title")).toString().compare(b.toMap().value(QStringLiteral("title")).toString(), Qt::CaseInsensitive) < 0;
            };
            std::sort(plan.added.begin(), plan.added.end(), byTitle);
            std::sort(plan.removed.begin(), plan.removed.end(), byTitle);
            std::sort(plan.updated.begin(), plan.updated.end(), byTitle);
            m_packPlans.insert(planKey, plan);
            bump();
        };
        if (projects.isEmpty()) {
            finish();
            return;
        }
        nameProjects(projects, [this, versions, numbers, finish] {
            Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/versions?ids=") + idList(versions.mid(0, 300))), [numbers, finish](const Discovery::Reply& named) {
                for (const QJsonValue& value : QJsonDocument::fromJson(named.body).array()) {
                    const QJsonObject version = value.toObject();
                    numbers->insert(version.value(QStringLiteral("id")).toString(), version.value(QStringLiteral("version_number")).toString());
                }
                finish();
            });
        });
    });
}

}  // namespace Portal
