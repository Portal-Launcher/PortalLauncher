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
#include <QThreadPool>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "DiscoverImageProvider.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "UpdatesBackend.h"
#include "discover/DiscoverFetch.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/PackUpdateChecker.h"
#include "packsource/GitHubAsk.h"
#include "packsource/GitHubPacks.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

constexpr qint64 kRescanAfter = 60 * 1000;

QString hashMemoFile()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("hashes.json"));
}

using Discovery::idList;

QUrl apiUrl(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

bool fromGitHub(const QString& key)
{
    return Discovery::sourceOfKey(key) == GitHubPacks::kType;
}

// A site's list of versions as the page shows it, and for GitHub how many releases there were to look through.
struct ListedVersions {
    QList<Discovery::ParsedVersion> versions;
    int releases = -1;
};

ListedVersions listedIn(const QByteArray& body, const QString& key)
{
    if (!fromGitHub(key))
        return { Discovery::parseVersionList(body, Discovery::sourceOfKey(key) == QLatin1String("curseforge")), -1 };
    const GitHubPacks::Releases found = GitHubPacks::readReleases(body, Discovery::rawIdOfKey(key));
    return { found.packs, found.count };
}

using Stages = Discovery::ProjectStages;

// Projects loaded ahead of a click, a minute, for each site. Modrinth allows 300 requests a
// minute and a project costs two; CurseForge does not say, and a project costs three.
constexpr int kAheadModrinth = 24;
constexpr int kAheadCurseforge = 12;
// The size of the page CurseForge's file list is asked in.
constexpr int kFilesPage = 50;

// What publishOpen is told may have changed.
enum Publish { PublishProject = 1, PublishVersions = 2 };

QString keptFolder()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("projects"));
}

// The name a version list is kept under: the whole list, or the part one scope asked for.
QString versionsPart(const QString& scope)
{
    return scope.isEmpty() ? QStringLiteral("versions") : QStringLiteral("versions@") + scope;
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
// `done` hears whether every site that was asked answered.
void Discover::nameProjects(const QStringList& keys, std::function<void(bool ok)> done)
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
    auto answered = std::make_shared<bool>(true);
    auto finished = std::make_shared<std::function<void(bool)>>(std::move(done));
    auto settle = [pending, answered, finished] {
        if (--*pending == 0)
            (*finished)(*answered);
    };
    for (qsizetype from = 0; from < modrinth.size(); from += 100) {
        ++*pending;
        Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + idList(modrinth.mid(from, 100))), [this, settle, answered](const Discovery::Reply& reply) {
            if (!reply.ok)
                *answered = false;
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                const QJsonObject project = value.toObject();
                const QVariantMap hit = Discovery::modrinthProject(project, Discovery::modrinthProjectType(project));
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
        Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), body, [this, settle, answered](const Discovery::Reply& reply) {
            if (!reply.ok)
                *answered = false;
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
        QMetaObject::invokeMethod(this, [finished] { (*finished)(true); }, Qt::QueuedConnection);
}

QVariant Discover::packNamed(const QString& pack)
{
    const QString key = Discovery::packKey(pack);
    if (key.isEmpty())
        return jsNull();
    if (m_hits.contains(key))
        return m_hits.value(key);
    // Every card asks again whenever anything here changes, so a site that did not answer is left alone for a while.
    constexpr qint64 kAskAgainAfter = 10 * 60 * 1000;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_packsAsked.contains(key) || now - m_packsAsked.value(key) > kAskAgainAfter) {
        m_packsAsked.insert(key, now);
        nameProjects({ key }, [this, key](bool) {
            if (m_hits.contains(key))
                bump();
        });
    }
    return jsNull();
}

// ---- the project page ----
//
// A page is loaded in parts, each by its own request, and each part is published the
// moment it has answered: what the project is (and on Modrinth its description with it),
// CurseForge's description, the versions, Modrinth's members, and the names of what the
// versions need. The answers are kept on disk too, so a page seen before shows the kept
// copy at once and the fresh answer replaces it only when it says something else.

Discovery::ProjectCache Discover::keptProjects() const
{
    return Discovery::ProjectCache(keptFolder());
}

// Something was kept: the folder is swept back under its cap once things have gone quiet.
void Discover::keptChanged()
{
    if (!m_keptTrim.isSingleShot()) {
        m_keptTrim.setSingleShot(true);
        m_keptTrim.setInterval(20 * 1000);
        connect(&m_keptTrim, &QTimer::timeout, this, [this] {
            const Discovery::ProjectCache kept = keptProjects();
            QThreadPool::globalInstance()->start([kept] { kept.trim(); });
        });
    }
    m_keptTrim.start();
}

Discovery::VersionScope Discover::scopeFor(const QString& key, const InstanceItem* item, const QString& as) const
{
    if (!item)
        return {};
    const Discovery::Target target = targetOf(item);
    return Discovery::versionScope(as.isEmpty() ? typeOf(key) : as, target.mcVersion, target.loader);
}

// The projects the versions name as needed, which the page shows by name.
QStringList Discover::namesNeeded(const ProjectData& data) const
{
    QStringList needed;
    for (const Discovery::ParsedVersion& version : data.versions) {
        for (const QVariant& entry : version.row.value(QStringLiteral("dependencies")).toList()) {
            const QVariantMap dependency = entry.toMap();
            const QString kind = dependency.value(QStringLiteral("kind")).toString();
            const QString id = dependency.value(QStringLiteral("projectId")).toString();
            if (!id.isEmpty() && (kind == QLatin1String("required") || kind == QLatin1String("optional")) && !needed.contains(id) && needed.size() < 60)
                needed.append(id);
        }
    }
    return needed;
}

void Discover::openProject(const QString& projectId, const QString& instanceId)
{
    ++m_projectSerial;
    // What the page before this one still waited for is not wanted any more.
    if (!m_openKey.isEmpty() && m_openKey != projectId)
        cancelLoads(m_openKey);
    const bool again = m_openKey == projectId && m_openInstance == instanceId;
    if (!again)
        m_openAll = false;
    m_openKey = projectId;
    m_openInstance = instanceId;
    if (m_aheadKey == projectId)
        m_aheadKey.clear();
    // What could not be read the last time is asked for again.
    retryPackContents();
    // The clock runs from the click when the page said there was one. Asking again for
    // the page that is already open (to try a part once more) leaves it running.
    if (m_clicked || !again) {
        if (!m_clicked)
            m_openClock.start();
        m_marks.clear();
    }
    m_clicked = false;

    if (projectId.isEmpty()) {
        m_project.clear();
        m_projectVersions.clear();
        m_projectParts.clear();
        m_projectError = QStringLiteral("missing");
        m_projectState = QStringLiteral("error");
        emit projectChanged();
        emit projectVersionsChanged();
        emit projectPartsChanged();
        return;
    }
    const InstanceItem* item = instanceId.isEmpty() ? nullptr : m_library->itemFor(instanceId);
    if (item)
        ensureContent(instanceId);
    loadProject(projectId, scopeFor(projectId, item), true);
    publishOpen(PublishProject | PublishVersions);
}

void Discover::closeProject()
{
    if (m_openKey.isEmpty())
        return;
    ++m_projectSerial;
    cancelLoads(m_openKey);
    m_openKey.clear();
    m_openInstance.clear();
    m_openAll = false;
    m_project.clear();
    m_projectVersions.clear();
    m_projectParts.clear();
    m_projectError.clear();
    m_projectState = QStringLiteral("idle");
    emit projectChanged();
    emit projectVersionsChanged();
    emit projectPartsChanged();
}

void Discover::prefetch(const QString& projectId, const QString& instanceId)
{
    // GitHub's sixty questions an hour are too few for guesses.
    if (projectId.isEmpty() || projectId == m_openKey || Discovery::pretendOffline() || fromGitHub(projectId))
        return;
    const InstanceItem* item = instanceId.isEmpty() ? nullptr : m_library->itemFor(instanceId);
    const Discovery::VersionScope scope = scopeFor(projectId, item);
    // All there already, or on its way.
    if (!loadProject(projectId, scope, false, true))
        return;
    const bool flame = Discovery::sourceOfKey(projectId) == QLatin1String("curseforge");
    if (!m_aheadBudget.take(Discovery::sourceOfKey(projectId), QDateTime::currentMSecsSinceEpoch(), flame ? kAheadCurseforge : kAheadModrinth))
        return;
    // One guess at a time: the one before it is dropped, unless its page was opened since.
    if (!m_aheadKey.isEmpty() && m_aheadKey != projectId && m_aheadKey != m_openKey)
        cancelLoads(m_aheadKey);
    m_aheadKey = projectId;
    loadProject(projectId, scope, false);
}

void Discover::cancelPrefetch(const QString& projectId)
{
    if (projectId.isEmpty() || projectId == m_openKey)
        return;
    if (m_aheadKey == projectId)
        m_aheadKey.clear();
    cancelLoads(projectId);
}

void Discover::loadAllVersions(const QString& projectId)
{
    if (projectId.isEmpty() || projectId != m_openKey)
        return;
    m_openAll = true;
    loadProject(projectId, Discovery::VersionScope(), true);
    publishOpen(PublishVersions);
}

QString Discover::movingFile(const QString& picture) const
{
    const QLatin1String wrapper("image://discover/");
    if (!picture.startsWith(wrapper))
        return {};
    const QString path = DiscoverImageProvider::fileFor(Discovery::remoteImageUrl(picture.mid(wrapper.size())));
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && Discovery::movingPicture(file.read(32)) ? path : QString();
}

QVariantList Discover::videosIn(const QString& html) const
{
    return Discovery::videosIn(html);
}

void Discover::mark(const QString& name)
{
    if (name == QLatin1String("click")) {
        m_openClock.start();
        m_clicked = true;
        return;
    }
    if (m_marks.contains(name) || !m_openClock.isValid())
        return;
    const qint64 ms = m_openClock.elapsed();
    m_marks.insert(name, static_cast<double>(ms));
    qDebug().noquote() << "<> Discover:" << m_openKey << name << "after" << ms << "ms";
}

// Starts whatever of a project is neither there and fresh nor already asked for. With
// `onlyAsk` nothing is started; the answer says whether anything would be.
bool Discover::loadProject(const QString& key, const Discovery::VersionScope& scope, bool forPage, bool onlyAsk)
{
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    ProjectData& data = m_projects[key];
    auto wants = [&data, now](Stages::Part part) {
        return !data.stages.loading(part) && (!data.stages.has(part) || now - data.freshAt[part] > ProjectData::kFreshFor);
    };
    bool started = false;

    if (wants(Stages::Detail)) {
        started = true;
        if (!onlyAsk)
            loadDetail(key);
    }
    if (flame && wants(Stages::Description)) {
        started = true;
        if (!onlyAsk)
            loadDescription(key);
    }

    const QString wanted = scope.key();
    bool out = data.stages.loading(Stages::Versions);
    // A request for every version answers any page; one for another instance's builds does not.
    if (out && !data.versionsAsked.isEmpty() && data.versionsAsked != wanted) {
        if (!onlyAsk) {
            ++data.stamps[Stages::Versions];
            if (data.replies[Stages::Versions])
                data.replies[Stages::Versions]->abort();
            data.replies[Stages::Versions].clear();
            data.stages.cancelled(Stages::Versions);
            data.versionsAsked.clear();
        }
        out = false;
    }
    if (!out && (!data.covers(wanted) || now - data.freshAt[Stages::Versions] > ProjectData::kFreshFor)) {
        started = true;
        if (!onlyAsk) {
            // What is there may be the builds for another instance. Going from a part of the list
            // to all of it, the part stays up while the rest is fetched; otherwise it is not this page's.
            if (data.versionsLoaded && !data.covers(wanted) && !wanted.isEmpty()) {
                data.versions.clear();
                data.versionsLoaded = false;
                data.versionsScope.clear();
                data.freshAt[Stages::Versions] = 0;
                data.stages.clear(Stages::Versions);
                data.stages.clear(Stages::Names);
            }
            loadVersions(key, scope);
        }
    }

    if (forPage && !flame && !fromGitHub(key) && wants(Stages::Members)) {
        started = true;
        if (!onlyAsk)
            loadMembers(key);
    }
    if (forPage && !onlyAsk && data.versionsLoaded && !data.stages.has(Stages::Names) && !data.stages.loading(Stages::Names))
        loadNames(key);
    return started;
}

void Discover::loadDetail(const QString& key)
{
    ProjectData& data = m_projects[key];
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const bool github = fromGitHub(key);
    const QString raw = Discovery::rawIdOfKey(key);
    const QString asType = m_hits.contains(key) ? typeOf(key) : QString();
    const QString role = tr("Author");
    const Discovery::ProjectCache kept = keptProjects();

    if (!data.stages.has(Stages::Detail)) {
        Discovery::offThread<Discovery::ProjectAnswer>(
            this,
            [kept, key, flame, github, asType, role] {
                const QByteArray body = kept.read(key, QStringLiteral("project"));
                return github ? GitHubPacks::readProject(body) : Discovery::parseProject(body, flame, asType, role);
            },
            [this, key](const Discovery::ProjectAnswer& answer) {
                if (answer.ok)
                    applyDetail(key, answer, true);
            });
    }

    data.stages.begin(Stages::Detail);
    // Modrinth sends the description with the project.
    if (!flame)
        data.stages.begin(Stages::Description);
    const quint64 stamp = ++data.stamps[Stages::Detail];
    const QString url = flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/") + raw : Discovery::modrinthBase() + QStringLiteral("/project/") + raw;
    const auto answered = [this, key, flame, github, asType, role, kept, stamp](const Discovery::Reply& reply) {
        ProjectData& data = m_projects[key];
        if (data.stamps[Stages::Detail] != stamp)
            return;
        if (!reply.ok) {
            if (!flame)
                data.stages.failed(Stages::Description, reply.problem);
            partFailed(key, Stages::Detail, reply);
            return;
        }
        keptChanged();
        // Reading it (a long description is turned from Markdown) is not for the window's thread.
        const bool shown = data.stages.has(Stages::Detail);
        const QByteArray body = reply.body;
        Discovery::offThread<Discovery::ProjectAnswer>(
            this,
            [kept, key, flame, github, asType, role, body, shown] {
                // The same answer as the copy on screen says nothing new.
                if (!kept.store(key, QStringLiteral("project"), body) && shown)
                    return Discovery::ProjectAnswer();
                return github ? GitHubPacks::readProject(body) : Discovery::parseProject(body, flame, asType, role);
            },
            [this, key, flame, stamp, shown](const Discovery::ProjectAnswer& answer) {
                ProjectData& data = m_projects[key];
                if (data.stamps[Stages::Detail] != stamp)
                    return;
                if (!answer.ok && !(shown && data.stages.has(Stages::Detail))) {
                    Discovery::Reply empty;
                    empty.problem = QStringLiteral("notFound");
                    if (!flame)
                        data.stages.failed(Stages::Description, empty.problem);
                    partFailed(key, Stages::Detail, empty);
                    return;
                }
                if (answer.ok) {
                    applyDetail(key, answer, false);
                    return;
                }
                // Unchanged: what is shown is now known to be current.
                data.freshAt[Stages::Detail] = QDateTime::currentMSecsSinceEpoch();
                data.stages.arrived(Stages::Detail);
                if (!flame) {
                    data.freshAt[Stages::Description] = data.freshAt[Stages::Detail];
                    data.stages.arrived(Stages::Description);
                }
                if (key == m_openKey)
                    publishOpen(0);
            });
    };
    if (github)
        GitHubPacks::askProject(this, raw, GitHubPacks::Ask::Page, answered);
    else
        data.replies[Stages::Detail] = Discovery::fetch(this, apiUrl(url), answered);
}

void Discover::applyDetail(const QString& key, const Discovery::ProjectAnswer& answer, bool saved)
{
    ProjectData& data = m_projects[key];
    // A kept copy only ever fills an empty place.
    if (saved && data.stages.has(Stages::Detail))
        return;
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const QVariantMap before = m_hits.value(key);
    QVariantMap hit = answer.hit;
    if (flame) {
        for (const char* held : { "alsoOn", "alsoId" }) {
            if (before.contains(QLatin1String(held)))
                hit.insert(QLatin1String(held), before.value(QLatin1String(held)));
        }
    } else {
        // The id asked for stays the id, even when it was a slug.
        hit.insert(QStringLiteral("id"), key);
        for (const char* held : { "author", "alsoOn", "alsoId", "cover" }) {
            if (hit.value(QLatin1String(held)).toString().isEmpty() && before.contains(QLatin1String(held)))
                hit.insert(QLatin1String(held), before.value(QLatin1String(held)));
        }
        // Only a search names both.
        if (hit.value(QStringLiteral("authorId")).toString().isEmpty() && before.contains(QStringLiteral("authorId"))) {
            hit.insert(QStringLiteral("authorId"), before.value(QStringLiteral("authorId")));
            hit.insert(QStringLiteral("group"), before.value(QStringLiteral("group")));
        }
    }
    // What a search said a moment ago is newer than a copy kept from another day.
    if (!saved || before.isEmpty())
        remember(hit);
    data.pack = packFrom(hit);
    if (flame)
        data.pack.websiteUrl = answer.websiteUrl;
    else
        data.pack.addonId = answer.addonId;
    data.packKnown = true;
    // Filled in key by key: Modrinth's members or CurseForge's description may have arrived first.
    for (auto it = answer.detail.constBegin(); it != answer.detail.constEnd(); ++it)
        data.detail.insert(it.key(), it.value());
    data.detailLoaded = true;
    data.stages.arrived(Stages::Detail, saved);
    if (!flame)
        data.stages.arrived(Stages::Description, saved);
    if (!saved) {
        data.freshAt[Stages::Detail] = QDateTime::currentMSecsSinceEpoch();
        if (!flame)
            data.freshAt[Stages::Description] = data.freshAt[Stages::Detail];
    }
    if (key != m_openKey)
        return;
    // A page opened by a link learns only now what kind of thing this is, and with that which
    // versions its instance can use.
    if (before.isEmpty() && !m_openAll && !m_openInstance.isEmpty())
        loadProject(key, scopeFor(key, m_library->itemFor(m_openInstance)), true);
    publishOpen(PublishProject | PublishVersions);
}

// CurseForge keeps the description behind a request of its own.
void Discover::loadDescription(const QString& key)
{
    ProjectData& data = m_projects[key];
    const QString raw = Discovery::rawIdOfKey(key);
    const Discovery::ProjectCache kept = keptProjects();
    auto read = [](const QByteArray& body) {
        const QJsonObject root = QJsonDocument::fromJson(body).object();
        // An answer without the text is no answer; an empty text is a project without a description.
        if (!root.contains(QStringLiteral("data")))
            return QString();
        return QStringLiteral("<!--ok-->") + Discovery::projectDescriptionHtml(root.value(QStringLiteral("data")).toString(), false);
    };

    if (!data.stages.has(Stages::Description)) {
        Discovery::offThread<QString>(
            this, [kept, key, read] { return read(kept.read(key, QStringLiteral("description"))); },
            [this, key](const QString& html) {
                if (!html.isEmpty())
                    applyDescription(key, html.mid(9), true);
            });
    }

    data.stages.begin(Stages::Description);
    const quint64 stamp = ++data.stamps[Stages::Description];
    const QString url = Discovery::curseforgeBase() + QStringLiteral("/mods/") + raw + QStringLiteral("/description");
    data.replies[Stages::Description] = Discovery::fetch(this, apiUrl(url), [this, key, kept, read, stamp](const Discovery::Reply& reply) {
        ProjectData& data = m_projects[key];
        if (data.stamps[Stages::Description] != stamp)
            return;
        if (!reply.ok) {
            partFailed(key, Stages::Description, reply);
            return;
        }
        keptChanged();
        const bool shown = data.stages.has(Stages::Description);
        const QByteArray body = reply.body;
        Discovery::offThread<QString>(
            this,
            [kept, key, read, body, shown] {
                if (!kept.store(key, QStringLiteral("description"), body) && shown)
                    return QStringLiteral("<!--same-->");
                return read(body);
            },
            [this, key, stamp](const QString& html) {
                ProjectData& data = m_projects[key];
                if (data.stamps[Stages::Description] != stamp)
                    return;
                if (html == QLatin1String("<!--same-->") && data.stages.has(Stages::Description)) {
                    data.freshAt[Stages::Description] = QDateTime::currentMSecsSinceEpoch();
                    data.stages.arrived(Stages::Description);
                    if (key == m_openKey)
                        publishOpen(0);
                    return;
                }
                if (!html.startsWith(QLatin1String("<!--ok-->"))) {
                    Discovery::Reply empty;
                    empty.problem = QStringLiteral("failed");
                    partFailed(key, Stages::Description, empty);
                    return;
                }
                applyDescription(key, html.mid(9), false);
            });
    });
}

void Discover::applyDescription(const QString& key, const QString& html, bool saved)
{
    ProjectData& data = m_projects[key];
    if (saved && data.stages.has(Stages::Description))
        return;
    data.detail.insert(QStringLiteral("description"), html);
    data.stages.arrived(Stages::Description, saved);
    if (!saved)
        data.freshAt[Stages::Description] = QDateTime::currentMSecsSinceEpoch();
    if (key == m_openKey)
        publishOpen(PublishProject);
}

void Discover::loadVersions(const QString& key, const Discovery::VersionScope& scope)
{
    ProjectData& data = m_projects[key];
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const bool github = fromGitHub(key);
    const QString raw = Discovery::rawIdOfKey(key);
    const QString wanted = scope.key();
    const QString part = versionsPart(wanted);
    const Discovery::ProjectCache kept = keptProjects();

    struct Kept {
        bool ok = false;
        QString scope;
        ListedVersions list;
        QVariantMap names;
    };
    if (!data.covers(wanted)) {
        Discovery::offThread<Kept>(
            this,
            [kept, key, part, wanted, flame] {
                Kept out;
                out.scope = wanted;
                QByteArray body = kept.read(key, part);
                // Modrinth's whole list, kept from a page that showed every version, holds this instance's builds too.
                if (body.isEmpty() && !wanted.isEmpty() && !flame) {
                    body = kept.read(key, versionsPart(QString()));
                    out.scope.clear();
                }
                if (body.isEmpty())
                    return out;
                out.ok = true;
                out.list = listedIn(body, key);
                out.names = QJsonDocument::fromJson(kept.read(key, QStringLiteral("names"))).object().toVariantMap();
                return out;
            },
            [this, key, wanted](const Kept& found) {
                ProjectData& data = m_projects[key];
                // Only while nothing better is there, and while this is still the list that is wanted.
                if (!found.ok || data.covers(wanted) || (data.versionsAsked != wanted && !data.versionsAsked.isEmpty()))
                    return;
                for (auto it = found.names.constBegin(); it != found.names.constEnd(); ++it) {
                    if (!m_titles.contains(it.key()))
                        m_titles.insert(it.key(), it.value().toString());
                }
                if (found.list.releases >= 0)
                    data.detail.insert(QStringLiteral("releases"), found.list.releases);
                applyVersions(key, found.list.versions, found.scope, true);
            });
    }

    data.stages.begin(Stages::Versions);
    data.versionsAsked = wanted;
    const quint64 stamp = ++data.stamps[Stages::Versions];
    const QUrl url = flame ? Discovery::curseforgeFilesUrl(Discovery::curseforgeBase(), raw, scope) : Discovery::modrinthVersionsUrl(Discovery::modrinthBase(), raw, scope);
    const auto answered = [this, key, part, wanted, kept, stamp](const Discovery::Reply& reply) {
        ProjectData& data = m_projects[key];
        if (data.stamps[Stages::Versions] != stamp)
            return;
        if (!reply.ok) {
            data.versionsAsked.clear();
            partFailed(key, Stages::Versions, reply);
            return;
        }
        keptChanged();
        // A list of a thousand builds takes a while to read: not on the window's thread.
        const bool shown = data.versionsLoaded && data.versionsScope == wanted;
        const QByteArray body = reply.body;
        struct Read {
            bool same = false;
            ListedVersions list;
        };
        Discovery::offThread<Read>(
            this,
            [kept, key, part, body, shown] {
                Read out;
                if (!kept.store(key, part, body) && shown) {
                    out.same = true;
                    return out;
                }
                out.list = listedIn(body, key);
                return out;
            },
            [this, key, wanted, stamp](const Read& read) {
                ProjectData& data = m_projects[key];
                if (data.stamps[Stages::Versions] != stamp)
                    return;
                data.versionsAsked.clear();
                if (read.same && data.versionsLoaded && data.versionsScope == wanted) {
                    data.freshAt[Stages::Versions] = QDateTime::currentMSecsSinceEpoch();
                    data.stages.arrived(Stages::Versions);
                    if (key == m_openKey)
                        publishOpen(0);
                    return;
                }
                if (read.list.releases >= 0)
                    data.detail.insert(QStringLiteral("releases"), read.list.releases);
                applyVersions(key, read.list.versions, wanted, false);
            });
    };
    if (github)
        GitHubPacks::askReleases(this, raw, GitHubPacks::Ask::Page, answered);
    else
        data.replies[Stages::Versions] = Discovery::fetch(this, url, answered);
}

void Discover::applyVersions(const QString& key, const QList<Discovery::ParsedVersion>& versions, const QString& scope, bool saved)
{
    ProjectData& data = m_projects[key];
    data.versions = versions;
    data.versionsScope = scope;
    data.versionsLoaded = true;
    // CurseForge gives its files a page at a time; a full page may not be all of them.
    data.versionsWhole = Discovery::sourceOfKey(key) != QLatin1String("curseforge") || versions.size() < kFilesPage;
    data.stages.arrived(Stages::Versions, saved);
    if (!saved)
        data.freshAt[Stages::Versions] = QDateTime::currentMSecsSinceEpoch();

    // What they need is shown by name. Names already known cost nothing; the rest are
    // asked for when the page is open, and the rows are published again once they are in.
    bool named = true;
    for (const QString& id : namesNeeded(data))
        named = named && m_titles.contains(id);
    if (named)
        data.stages.arrived(Stages::Names);
    else if (!data.stages.loading(Stages::Names))
        data.stages.clear(Stages::Names);
    if (key != m_openKey)
        return;
    if (!named && !data.stages.loading(Stages::Names))
        loadNames(key);
    publishOpen(fromGitHub(key) ? PublishVersions | PublishProject : PublishVersions);
}

void Discover::loadNames(const QString& key)
{
    ProjectData& data = m_projects[key];
    const QStringList needed = namesNeeded(data);
    data.stages.begin(Stages::Names);
    const quint64 stamp = ++data.stamps[Stages::Names];
    const Discovery::ProjectCache kept = keptProjects();
    nameProjects(needed, [this, key, needed, kept, stamp](bool ok) {
        ProjectData& data = m_projects[key];
        if (data.stamps[Stages::Names] != stamp)
            return;
        QJsonObject names;
        for (const QString& id : needed) {
            if (m_titles.contains(id))
                names.insert(id, m_titles.value(id));
        }
        if (ok || names.size() == needed.size()) {
            data.stages.arrived(Stages::Names);
            data.freshAt[Stages::Names] = QDateTime::currentMSecsSinceEpoch();
        } else {
            data.stages.failed(Stages::Names, QStringLiteral("offline"));
        }
        if (!names.isEmpty()) {
            const QByteArray body = QJsonDocument(names).toJson(QJsonDocument::Compact);
            QThreadPool::globalInstance()->start([kept, key, body] { kept.store(key, QStringLiteral("names"), body); });
        }
        if (key == m_openKey)
            publishOpen(PublishVersions);
    });
}

// Modrinth names the people behind a project in a request of its own.
void Discover::loadMembers(const QString& key)
{
    ProjectData& data = m_projects[key];
    const QString raw = Discovery::rawIdOfKey(key);
    const Discovery::ProjectCache kept = keptProjects();

    if (!data.stages.has(Stages::Members)) {
        Discovery::offThread<QByteArray>(
            this, [kept, key] { return kept.read(key, QStringLiteral("members")); },
            [this, key](const QByteArray& body) {
                if (body.isEmpty())
                    return;
                const Discovery::MembersAnswer answer = Discovery::parseMembers(body);
                applyMembers(key, answer.members, answer.owner, true);
            });
    }

    data.stages.begin(Stages::Members);
    const quint64 stamp = ++data.stamps[Stages::Members];
    const QString url = Discovery::modrinthBase() + QStringLiteral("/project/") + raw + QStringLiteral("/members");
    data.replies[Stages::Members] = Discovery::fetch(this, apiUrl(url), [this, key, kept, stamp](const Discovery::Reply& reply) {
        ProjectData& data = m_projects[key];
        if (data.stamps[Stages::Members] != stamp)
            return;
        if (!reply.ok) {
            partFailed(key, Stages::Members, reply);
            return;
        }
        const QByteArray body = reply.body;
        QThreadPool::globalInstance()->start([kept, key, body] { kept.store(key, QStringLiteral("members"), body); });
        const Discovery::MembersAnswer answer = Discovery::parseMembers(body);
        applyMembers(key, answer.members, answer.owner, false);
    });
}

void Discover::applyMembers(const QString& key, const QVariantList& members, const QString& owner, bool saved)
{
    ProjectData& data = m_projects[key];
    if (saved && data.stages.has(Stages::Members))
        return;
    data.detail.insert(QStringLiteral("members"), members);
    data.detail.insert(QStringLiteral("owner"), owner);
    data.stages.arrived(Stages::Members, saved);
    if (!saved)
        data.freshAt[Stages::Members] = QDateTime::currentMSecsSinceEpoch();
    if (key == m_openKey)
        publishOpen(PublishProject);
}

void Discover::partFailed(const QString& key, Stages::Part part, const Discovery::Reply& reply)
{
    ProjectData& data = m_projects[key];
    data.stages.failed(part, reply.problem);
    // The site asked for fewer requests: nothing is loaded ahead of a click for a while.
    if (reply.problem == QLatin1String("rateLimited") && !fromGitHub(key))
        m_aheadBudget.holdOff(Discovery::sourceOfKey(key), QDateTime::currentMSecsSinceEpoch() + (reply.retryAfter + 60) * 1000LL);
    if (key == m_openKey)
        publishOpen(0);
}

// Calls off every request still out for a project. What has already arrived stays.
void Discover::cancelLoads(const QString& key)
{
    const auto found = m_projects.find(key);
    if (found == m_projects.end())
        return;
    ProjectData& data = found.value();
    for (int i = 0; i < Stages::PartCount; i++) {
        const Stages::Part part = static_cast<Stages::Part>(i);
        if (!data.stages.loading(part))
            continue;
        ++data.stamps[i];
        // Taken out first: aborting ends the request, and its ending must find nothing to do.
        const QPointer<QNetworkReply> reply = data.replies[i];
        data.replies[i].clear();
        data.stages.cancelled(part);
        if (reply)
            reply->abort();
    }
    data.versionsAsked.clear();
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
        // On a data pack's page, its builds as a mod are not what anybody there would get.
        if (type == QLatin1String("datapack") && !Discovery::isOfKind(type, row))
            continue;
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
        row.insert(QStringLiteral("compatible"), !item || Discovery::rowFits(type, row, target));
        rows.append(row);
    }
    return rows;
}

// Puts what is there of the open project in front of the page. `what` names the parts that
// may have changed; each of the page's properties is only told about when it really did.
void Discover::publishOpen(int what)
{
    const QString key = m_openKey;
    if (key.isEmpty())
        return;
    const ProjectData& data = m_projects[key];
    const InstanceItem* item = m_openInstance.isEmpty() ? nullptr : m_library->itemFor(m_openInstance);

    bool versionsChanged = false;
    if (what & PublishVersions) {
        // A part of the list stands in for all of it while the rest is on its way.
        const bool usable = data.versionsLoaded && (m_openAll || data.covers(scopeFor(key, item).key()));
        const QVariantList rows = usable ? versionRows(key, item) : QVariantList();
        QVariantMap hit = m_hits.value(key);
        if (!hit.isEmpty() && hit.value(QStringLiteral("latestVersion")).toString().isEmpty() && !rows.isEmpty()) {
            hit.insert(QStringLiteral("latestVersion"), rows.constFirst().toMap().value(QStringLiteral("number")));
            remember(hit);
            what |= PublishProject;
        }
        if (rows != m_projectVersions) {
            m_projectVersions = rows;
            versionsChanged = true;
        }
        if (usable)
            mark(QStringLiteral("versions"));
    }

    bool projectChange = false;
    if (what & PublishProject) {
        QVariantMap project;
        if (data.detailLoaded) {
            project = m_hits.value(key);
            const QString owner = data.detail.value(QStringLiteral("owner")).toString();
            if (project.value(QStringLiteral("author")).toString().isEmpty() && !owner.isEmpty()) {
                project.insert(QStringLiteral("author"), owner);
                if (project.value(QStringLiteral("authorId")).toString().isEmpty()) {
                    for (const QVariant& member : data.detail.value(QStringLiteral("members")).toList()) {
                        if (member.toMap().value(QStringLiteral("name")).toString() == owner)
                            project.insert(QStringLiteral("authorId"), member.toMap().value(QStringLiteral("id")));
                    }
                }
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
        }
        if (project != m_project) {
            m_project = project;
            projectChange = true;
        }
    }
    if (data.stages.has(Stages::Description))
        mark(QStringLiteral("description"));

    const QString state = data.stages.pageState();
    const QString error = data.stages.pageError();
    if (state != m_projectState || error != m_projectError) {
        m_projectState = state;
        m_projectError = error;
        projectChange = true;
    }

    QVariantMap parts = data.stages.toMap();
    parts.insert(QStringLiteral("id"), key);
    parts.insert(QStringLiteral("versionsScope"), data.versionsLoaded && !data.versionsScope.isEmpty() ? QStringLiteral("fit") : QStringLiteral("all"));
    const bool partsChanged = parts != m_projectParts;
    m_projectParts = parts;

    // Everything is in place before anybody is told, so the page never reads half a change.
    if (projectChange)
        emit projectChanged();
    if (versionsChanged)
        emit projectVersionsChanged();
    if (partsChanged)
        emit projectPartsChanged();
    // The versions say what the newest fitting build is, which the buttons want to know.
    if (versionsChanged)
        bump();
}

QVariantMap Discover::changelog(const QString& projectId, const QString& versionId)
{
    if (projectId.isEmpty() || versionId.isEmpty())
        return { { "state", QStringLiteral("ready") }, { "html", QString() } };
    const QString id = projectId + QLatin1Char('|') + versionId;
    const auto known = m_changelogs.constFind(id);
    if (known != m_changelogs.constEnd())
        return { { "state", known->state }, { "html", known->html } };
    // They are small, but a long session reads many.
    if (m_changelogs.size() > 600)
        m_changelogs.clear();
    // GitHub sends the notes with the list, and they are there when the list is.
    if (fromGitHub(projectId)) {
        const QString html = packVersionRow(projectId, versionId).value(QStringLiteral("changelog")).toString();
        return { { "state", QStringLiteral("ready") }, { "html", html } };
    }
    m_changelogs.insert(id, Changelog{ QStringLiteral("loading"), QString() });

    const bool flame = Discovery::sourceOfKey(projectId) == QLatin1String("curseforge");
    const QString version = QString::fromLatin1(QUrl::toPercentEncoding(versionId));
    const QString url = flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/") + Discovery::rawIdOfKey(projectId) + QStringLiteral("/files/") + version + QStringLiteral("/changelog")
                              : Discovery::modrinthBase() + QStringLiteral("/version/") + version;
    Discovery::fetchKept(this, apiUrl(url), [this, id, flame](const Discovery::Reply& reply) {
        Changelog entry;
        entry.state = reply.ok ? QStringLiteral("ready") : QStringLiteral("error");
        if (reply.ok) {
            static const QRegularExpression pictures(QStringLiteral("<img[^>]*>"));
            const QJsonObject root = QJsonDocument::fromJson(reply.body).object();
            entry.html = flame ? Discovery::descriptionHtml(root.value(QStringLiteral("data")).toString(), false)
                               : Discovery::descriptionHtml(root.value(QStringLiteral("changelog")).toString(), true).remove(pictures);
        }
        m_changelogs.insert(id, entry);
        m_changelogRevision++;
        emit changelogChanged();
    });
    return { { "state", QStringLiteral("loading") }, { "html", QString() } };
}

QString Discover::siteProblem(const QString& projectId, const QString& problem) const
{
    if (!fromGitHub(projectId) || problem.isEmpty())
        return {};
    return GitHubPacks::problemText(problem == QLatin1String("missing") ? QStringLiteral("notFound") : problem);
}

void Discover::retryChangelog(const QString& projectId, const QString& versionId)
{
    const QString id = projectId + QLatin1Char('|') + versionId;
    const auto known = m_changelogs.constFind(id);
    if (known == m_changelogs.constEnd() || known->state != QLatin1String("error"))
        return;
    m_changelogs.remove(id);
    changelog(projectId, versionId);
    m_changelogRevision++;
    emit changelogChanged();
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

QString Discover::folderFor(const InstanceItem* item, const QString& type, const QString& world) const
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
        return packFolderOf(item, world);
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
    if (content.scanning) {
        // The running reading may have listed the folders before a new file landed.
        if (force)
            content.again = true;
        return;
    }
    if (!force && content.ready && now - content.scannedAt < kRescanAfter)
        return;
    content.scanning = true;
    const QList<Discovery::Folder> folders = foldersFor(item);
    const auto* game = dynamic_cast<MinecraftInstance*>(item->instance());
    const QString saves = game ? game->worldDir() : QString();
    // Files with no entry of their own are only looked up for the instance the page is open for.
    const bool hashToo = !content.asked;
    const QString memo = hashMemoFile();
    using Read = QPair<Discovery::Scan, QList<Discovery::WorldPacks>>;
    auto* watcher = new QFutureWatcher<Read>(this);
    connect(watcher, &QFutureWatcher<Read>::finished, this, [this, watcher, instanceId, hashToo] {
        watcher->deleteLater();
        const Read read = watcher->result();
        const Discovery::Scan& scan = read.first;
        Content& content = contentFor(instanceId);
        content.worlds = read.second;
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
        const bool known = content.ready;
        content.set = next;
        content.scanning = false;
        content.ready = true;
        content.scannedAt = QDateTime::currentMSecsSinceEpoch();
        bump();
        // Only the first reading takes rows away: something installed from these results stays
        // where it is, saying it is installed, rather than vanishing under the pointer.
        if (!known && instanceId == m_search.hideFor)
            hideNowInstalled();
        if (hashToo) {
            content.asked = true;
            lookupUnknown(instanceId, scan.unknown);
        }
        if (content.again) {
            content.again = false;
            ensureContent(instanceId, true);
        }
        contentRead(instanceId);
    });
    watcher->setFuture(QtConcurrent::run([folders, saves, hashToo, memo]() -> Read {
        Discovery::Scan scan = Discovery::scanFolders(folders);
        if (hashToo && !scan.unknown.isEmpty()) {
            Discovery::HashMemo hashes(memo);
            Discovery::hashUnknown(scan, hashes);
        }
        return { scan, saves.isEmpty() ? QList<Discovery::WorldPacks>() : Discovery::readWorlds(saves) };
    }));
}

void Discover::whenRead(const QString& instanceId, std::function<void()> done)
{
    contentFor(instanceId).waiting.append(std::move(done));
    ensureContent(instanceId, true);
    // An instance that is gone has nothing to read.
    contentRead(instanceId);
}

void Discover::contentRead(const QString& instanceId)
{
    Content& content = contentFor(instanceId);
    if (content.scanning)
        return;
    const QList<std::function<void()>> waiting = std::exchange(content.waiting, {});
    for (const std::function<void()>& next : waiting)
        next();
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
            have.off = file.path.endsWith(QLatin1String(".disabled"), Qt::CaseInsensitive);
            if (have.key.isEmpty() || content.set.contains(have.key))
                continue;
            content.set.add(have);
            added++;
        }
        if (added > 0) {
            bump();
            if (instanceId == m_search.hideFor)
                hideNowInstalled();
        }
    });
}

// The counts come from the updates backend, which every other place reads too.
int Discover::updateCount(const QString& instanceId)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    return updates && m_library->itemFor(instanceId) ? updates->countFor(instanceId) : 0;
}

QString Discover::updatesState(const QString& instanceId)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!updates)
        return {};
    const QString state = updates->stateFor(instanceId).value(QStringLiteral("state")).toString();
    return state == QLatin1String("checking") ? state : state.isEmpty() ? QString() : QStringLiteral("checked");
}

const Discovery::Installed* Discover::installedOf(const Content& content, const QString& key, const QString& world, bool only) const
{
    const QString also = m_hits.value(key).value(QStringLiteral("alsoId")).toString();
    const auto in = [&key, &also](const Discovery::InstalledSet& set) {
        const Discovery::Installed* have = set.find(key);
        return have || also.isEmpty() ? have : set.find(also);
    };
    if (const Discovery::Installed* have = in(content.set))
        return have;
    if (only && world.isEmpty())
        return nullptr;
    const Discovery::Installed* first = nullptr;
    for (const Discovery::WorldPacks& one : content.worlds) {
        if (!world.isEmpty() && one.folder != world)
            continue;
        const Discovery::Installed* have = in(one.set);
        if (!have)
            return nullptr;
        first = first ? first : have;
    }
    return first;
}

void Discover::selectPackInstance(const QString& id)
{
    if (m_packInstanceId == id)
        return;
    m_packInstanceId = id;
    bump();
}

InstanceItem* Discover::packInstance(const QString& key) const
{
    InstanceItem* first = nullptr;
    const QString wanted = Discovery::packTypeOf(Discovery::sourceOfKey(key));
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

int Discover::packUpdateIn(const QList<Discovery::ParsedVersion>& versions, BaseInstance* instance)
{
    if (!instance)
        return -1;
    QVector<ModPlatform::IndexedVersion> all;
    all.reserve(versions.size());
    for (const Discovery::ParsedVersion& version : versions)
        all.append(version.indexed);
    return PackUpdateChecker::newerVersion(all, instance->getManagedPackType(), instance->getManagedPackVersionID(), instance->getManagedPackVersionName(),
                                           PackUpdateChecker::runsOf(instance));
}

Discovery::Fit Discover::fitFor(const QString& key, const InstanceItem* item, const QString& as) const
{
    const QVariantMap hit = m_hits.value(key);
    const QString type = as.isEmpty() ? hit.value(QStringLiteral("type")).toString() : as;
    Discovery::Fit fit = Discovery::projectFits(type, hit.value(QStringLiteral("gameVersions")).toStringList(), hit.value(QStringLiteral("loaders")).toStringList(), targetOf(item));
    if (fit.ok && type == QLatin1String("datapack")) {
        // Data packs go into a world. Until the folders have been read it is not known whether there is one.
        const auto content = m_content.constFind(item->instanceId());
        if (content != m_content.constEnd() && content->ready && content->worlds.isEmpty() && sharedPacksOf(item).isEmpty()) {
            fit.ok = false;
            fit.reason = tr("No world yet");
            fit.detail = tr("Data packs go into a world. Make one in the game first.");
        }
    } else if (fit.ok && folderFor(item, type).isEmpty()) {
        fit.ok = false;
        fit.reason = tr("Not a Minecraft instance");
    }
    return fit;
}

QPair<QString, QString> Discover::latestFor(const QString& key, const QString& instanceId, const InstanceItem* item, const QString& as) const
{
    const QString type = as.isEmpty() ? typeOf(key) : as;
    const auto content = m_content.constFind(instanceId);
    const Discovery::Installed* have = content == m_content.constEnd() ? nullptr : installedOf(content.value(), key);
    // What the updates backend found decides. A held or skipped update, or one the instance's pack
    // sets, reads as nothing newer: the card says "Installed", as the instance's own lists do.
    if (have && UpdatesBackend::active()) {
        const QVariantMap offer = UpdatesBackend::active()->offer(instanceId, have->key);
        if (!offer.isEmpty()) {
            if (offer.value(QStringLiteral("counted")).toBool())
                return { offer.value(QStringLiteral("toId")).toString(), offer.value(QStringLiteral("to")).toString() };
            return { have->versionId, have->versionNumber };
        }
        // There as the other thing it can be: a build of this one is no update for that.
        if (!have->type.isEmpty() && have->type != type)
            return { have->versionId, have->versionNumber };
        if (UpdatesBackend::active()->stateFor(instanceId).value(QStringLiteral("state")).toString() == QLatin1String("ready"))
            return { have->versionId, have->versionNumber };
    }
    // Only a list that holds every build this instance could take says which is newest.
    const auto data = m_projects.constFind(key);
    if (data == m_projects.constEnd() || !data.value().covers(scopeFor(key, item, type).key()))
        return {};
    QVariantList rows;
    for (const Discovery::ParsedVersion& version : data.value().versions)
        rows.append(version.row);
    int at = Discovery::pickVersion(rows, type, targetOf(item));
    if (at < 0)
        return {};
    if (have)
        at = Discovery::notOlder(rows, have->versionId, at, type, targetOf(item));
    const QVariantMap row = rows.at(at).toMap();
    return { row.value(QStringLiteral("id")).toString(), row.value(QStringLiteral("number")).toString() };
}

QVariantMap Discover::status(const QString& projectId, const QString& instanceId, const QString& as)
{
    QVariantMap out{ { "state", QStringLiteral("available") }, { "count", 0 } };
    const auto known = m_hits.constFind(projectId);
    if (known == m_hits.constEnd())
        return out;
    const QString type = as.isEmpty() ? known.value().value(QStringLiteral("type")).toString() : as;
    if (type == QLatin1String("modpack")) {
        const InstanceItem* item = packInstance(projectId);
        if (!item)
            return out;
        BaseInstance* instance = item->instance();
        const QString have = instance->getManagedPackVersionName();
        QVariantMap newer;
        const auto data = m_projects.constFind(projectId);
        if (data != m_projects.constEnd() && data.value().versionsLoaded) {
            const int at = packUpdateIn(data.value().versions, instance);
            if (at >= 0)
                newer = data.value().versions.at(at).row;
        }
        out.insert(QStringLiteral("state"), newer.isEmpty() ? QStringLiteral("installed") : QStringLiteral("update"));
        out.insert(QStringLiteral("instanceId"), item->instanceId());
        out.insert(QStringLiteral("instanceName"), item->name());
        out.insert(QStringLiteral("installed"), have);
        out.insert(QStringLiteral("installedId"), instance->getManagedPackVersionID());
        out.insert(QStringLiteral("latestId"), newer.isEmpty() ? instance->getManagedPackVersionID() : newer.value(QStringLiteral("id")).toString());
        out.insert(QStringLiteral("latest"), newer.isEmpty() ? have : newer.value(QStringLiteral("number")).toString());
        return out;
    }

    const InstanceItem* item = instanceId.isEmpty() ? nullptr : m_library->itemFor(instanceId);
    if (!item) {
        out.insert(QStringLiteral("count"), installedIn(projectId).size());
        return out;
    }
    ensureContent(instanceId);
    const Content& content = contentFor(instanceId);
    const QPair<QString, QString> latest = latestFor(projectId, instanceId, item, type);
    const Discovery::Status status = Discovery::statusFor(installedOf(content, projectId), latest.first, latest.second, fitFor(projectId, item, type));
    out.insert(QStringLiteral("state"), status.state);
    out.insert(QStringLiteral("installed"), status.installed);
    out.insert(QStringLiteral("latest"), status.latest);
    out.insert(QStringLiteral("reason"), status.reason);
    out.insert(QStringLiteral("detail"), status.detail);
    return out;
}

int Discover::held(const QStringList& keys)
{
    int n = 0;
    for (const QString& key : keys)
        n += packInstance(key) || !installedIn(key).isEmpty() ? 1 : 0;
    return n;
}

int Discover::heldIn(const QString& instanceId, const QStringList& keys)
{
    const auto content = m_content.constFind(instanceId);
    if (content == m_content.constEnd())
        return 0;
    return static_cast<int>(std::count_if(keys.cbegin(), keys.cend(), [this, &content](const QString& key) { return installedOf(content.value(), key) != nullptr; }));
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

QVariantList Discover::targets(const QString& projectId, const QString& versionId)
{
    // One build picked from the list: what counts is whether that one fits and whether it is the one that is there.
    QVariantMap picked;
    if (const auto data = m_projects.constFind(projectId); !versionId.isEmpty() && data != m_projects.constEnd()) {
        for (const Discovery::ParsedVersion& version : data.value().versions) {
            if (version.row.value(QStringLiteral("id")).toString() == versionId)
                picked = version.row;
        }
    }
    ensureAllContent();
    // The open page may hold only the builds for its own instance. The picker speaks of every
    // instance, so the whole list is fetched behind it (Modrinth's; CurseForge's is a page).
    if (projectId == m_openKey && Discovery::sourceOfKey(projectId) != QLatin1String("curseforge")) {
        const auto open = m_projects.constFind(projectId);
        if (open != m_projects.constEnd() && open.value().versionsLoaded && !open.value().versionsScope.isEmpty() && !open.value().stages.loading(Stages::Versions))
            loadProject(projectId, Discovery::VersionScope(), true);
    }
    struct Row {
        InstanceItem* item;
        QVariantMap map;
        bool compatible;
    };
    QList<Row> rows;
    for (InstanceItem* item : m_library->instances()) {
        Discovery::Fit fit = fitFor(projectId, item);
        if (fit.ok && !picked.isEmpty() && !Discovery::rowFits(typeOf(projectId), picked, targetOf(item))) {
            fit.ok = false;
            fit.reason = tr("Doesn't fit this instance");
            fit.detail = tr("%1 is made for another Minecraft version or loader.").arg(picked.value(QStringLiteral("number")).toString());
        }
        const auto content = m_content.constFind(item->instanceId());
        const Discovery::Installed* have = content == m_content.constEnd() ? nullptr : installedOf(content.value(), projectId);
        const QPair<QString, QString> latest = fit.ok && !picked.isEmpty() ? QPair<QString, QString>(versionId, picked.value(QStringLiteral("number")).toString()) : fit.ok ? latestFor(projectId, item->instanceId(), item) : QPair<QString, QString>();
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
    // A list asked for another instance cannot say what this one would get; the install asks then.
    const auto data = m_projects.constFind(projectId);
    const bool covered = data != m_projects.constEnd() && (!versionId.isEmpty() || data.value().covers(scopeFor(projectId, item).key()));
    const QVariantList rows = covered ? versionRows(projectId, item) : QVariantList();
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
    if (!pack && !APPLICATION->settings()->get("ModDependenciesDisabled").toBool()) {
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
    // An id is letters and digits on either site. Anything else is not one, and would become part of an address.
    static const QRegularExpression id(QStringLiteral("^[A-Za-z0-9]{1,24}\\z"));
    if (!id.match(back.value(QStringLiteral("versionId")).toString()).hasMatch())
        return {};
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
    if (typeOf(projectId) != QLatin1String("modpack"))
        return out;
    const QVariantMap version = packVersionRow(projectId, versionId);
    QStringList ids;
    // Modrinth lists what a pack holds as embedded, CurseForge as included (relation 6).
    for (const QVariant& entry : version.value(QStringLiteral("dependencies")).toList()) {
        const QVariantMap dependency = entry.toMap();
        const QString id = dependency.value(QStringLiteral("projectId")).toString();
        const QString kind = dependency.value(QStringLiteral("kind")).toString();
        if ((kind == QLatin1String("embedded") || kind == QLatin1String("include")) && !id.isEmpty() && !ids.contains(id))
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

QVariantMap Discover::fileToLookInto(const QString& projectId, const QString& instanceId) const
{
    const auto data = m_projects.constFind(projectId);
    if (data == m_projects.constEnd() || !data.value().versionsLoaded)
        return {};
    const QString type = typeOf(projectId);
    const InstanceItem* item = instanceId.isEmpty() ? nullptr : m_library->itemFor(instanceId);
    const Discovery::Target target = targetOf(item);
    const QVariantList rows = versionRows(projectId, item);
    if (rows.isEmpty())
        return {};
    // With none for this instance, the newest one still shows what the project is.
    const QVariantMap row = rows.at(std::max(0, Discovery::pickVersion(rows, type, target))).toMap();
    const QString id = row.value(QStringLiteral("id")).toString();
    const auto& versions = data.value().versions;
    const auto version = std::find_if(versions.cbegin(), versions.cend(), [&id](const Discovery::ParsedVersion& one) { return one.row.value(QStringLiteral("id")).toString() == id; });
    if (version == versions.cend() || row.value(QStringLiteral("thirdPartyBlocked")).toBool())
        return {};
    const bool packed = type == QLatin1String("datapack") && !version->packed.downloadUrl.isEmpty();
    const QStringList games = row.value(QStringLiteral("gameVersions")).toStringList();
    const QStringList loaders = row.value(QStringLiteral("loaders")).toStringList();
    return { { "url", QUrl(packed ? version->packed.downloadUrl : version->indexed.downloadUrl).toString() },
             { "size", row.value(QStringLiteral("size")) },
             { "number", row.value(QStringLiteral("number")) },
             { "gameVersion", games.contains(target.mcVersion) ? target.mcVersion : games.value(0) },
             { "loader", loaders.contains(target.loader) ? target.loader : loaders.value(0) } };
}

void Discover::retryPackContents()
{
    if (m_packContents.removeIf([](std::pair<const QString&, PackContents&> one) { return one.second.failed; }) > 0)
        bump();
}

void Discover::askPackContents(const QString& contentsKey, const QStringList& ids)
{
    QStringList unknown;
    QJsonArray flame;
    for (const QString& id : ids) {
        if (m_hits.contains(id))
            continue;
        if (Discovery::sourceOfKey(id) == QLatin1String("curseforge"))
            flame.append(Discovery::rawIdOfKey(id).toLongLong());
        else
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
                                 const QVariantMap hit = Discovery::modrinthProject(project, Discovery::modrinthProjectType(project));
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
    // CurseForge takes the ids in the body, a hundred at a time as well.
    for (qsizetype from = 0; from < flame.size(); from += 100) {
        ++*pending;
        QJsonArray part;
        for (qsizetype i = from; i < std::min<qsizetype>(from + 100, flame.size()); i++)
            part.append(flame.at(i));
        const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("modIds"), part } }).toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), body, [this, settle, failed](const Discovery::Reply& reply) {
            if (!reply.ok)
                *failed = true;
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toArray()) {
                const QVariantMap hit = Discovery::curseforgeProject(value.toObject(), QStringLiteral("mod"));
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
    BaseInstance* instance = item->instance();
    QVariantMap to;
    bool newest = false;
    if (data != m_projects.constEnd()) {
        const QList<Discovery::ParsedVersion>& versions = data.value().versions;
        if (versionId.isEmpty()) {
            const int at = packUpdateIn(versions, instance);
            if (at >= 0)
                to = versions.at(at).row;
            else
                newest = data.value().versionsCurrent(QDateTime::currentMSecsSinceEpoch());
        }
        for (const Discovery::ParsedVersion& version : versions) {
            if (!versionId.isEmpty() && version.row.value(QStringLiteral("id")).toString() == versionId)
                to = version.row;
        }
    }
    const QString fromId = instance->getManagedPackVersionID();
    const QString toId = to.value(QStringLiteral("id")).toString();
    // A link can ask for any version, also one from before the installed one.
    bool older = false;
    if (!versionId.isEmpty() && !toId.isEmpty() && toId != fromId && data != m_projects.constEnd()) {
        const QString fromName = instance->getManagedPackVersionName();
        const qint64 fromNumber = fromId.toLongLong();
        // A CurseForge file that is not listed any more still has its number, and those only go up.
        older = Discovery::sourceOfKey(projectId) == QLatin1String("curseforge") && fromNumber > toId.toLongLong();
        QVariantMap from;
        for (const Discovery::ParsedVersion& version : data.value().versions) {
            if (version.row.value(QStringLiteral("id")).toString() == fromId) {
                from = version.row;
                break;
            }
            // Its name counts where the id is not listed; a pack for several loaders can have the same one twice.
            if (from.isEmpty() && !fromName.isEmpty() && (version.indexed.version == fromName || version.indexed.versionNumber == fromName))
                from = version.row;
        }
        if (!from.isEmpty())
            older = to.value(QStringLiteral("published")).toDouble() < from.value(QStringLiteral("published")).toDouble();
    }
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
        // Empty when nothing newer is listed; `newest` when that is sure, and not a list that may be old.
        { "versionId", toId },
        { "newest", newest },
        { "older", older },
        { "size", to.value(QStringLiteral("size"), 0) },
        { "added", changes.added },
        { "removed", changes.removed },
        { "updated", changes.updated },
        // False: the pack does not list its mods, or (changesFailed) the site gave no answer.
        // What its maker wrote about it, where the site sends that along with the list.
        { "notes", fromGitHub(projectId) ? to.value(QStringLiteral("changelog")).toString() : QString() },
        { "changesKnown", comparable && changes.known },
        { "changesFailed", comparable && changes.failed },
        { "loading", comparable && !changes.ready },
        // What the pack's own settings files would change is only known once it is unpacked.
        { "configChanged", -1 },
        { "configKept", QStringList() },
        { "keeps", QVariantList{ QVariantMap{ { "label", tr("Your worlds and their backups") }, { "detail", tr("Nothing in saves is touched") } },
                                 QVariantMap{ { "label", tr("Mods you added yourself") }, { "detail", tr("Only files the pack installed are replaced") } } } },
    };
}

void Discover::askPlansAgain()
{
    m_packPlans.removeIf([](const std::pair<const QString&, PackPlan&>& one) { return one.second.failed; });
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
            // Nothing to compare: an older pack that does not list its mods, or no answer, which is worth asking again.
            PackPlan plan;
            plan.asked = true;
            plan.ready = true;
            plan.failed = !reply.ok;
            m_packPlans.insert(planKey, plan);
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
            plan.known = true;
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
        nameProjects(projects, [this, versions, numbers, finish](bool) {
            // A pack can change more of them than fit in one question.
            const qsizetype parts = (versions.size() + 199) / 200;
            if (parts == 0) {
                finish();
                return;
            }
            auto left = std::make_shared<qsizetype>(parts);
            for (qsizetype part = 0; part < parts; part++) {
                const QUrl url = apiUrl(Discovery::modrinthBase() + QStringLiteral("/versions?ids=") + idList(versions.mid(part * 200, 200)));
                Discovery::fetch(this, url, [numbers, left, finish](const Discovery::Reply& named) {
                    for (const QJsonValue& value : QJsonDocument::fromJson(named.body).array()) {
                        const QJsonObject version = value.toObject();
                        numbers->insert(version.value(QStringLiteral("id")).toString(), version.value(QStringLiteral("version_number")).toString());
                    }
                    if (--*left == 0)
                        finish();
                });
            }
        });
    });
}

}  // namespace Portal
