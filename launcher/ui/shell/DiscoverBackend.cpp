// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverBackend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>
#include <QtConcurrent>

#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "DiscoverJob.h"
#include "DiscoverList.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "InstanceItem.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverHide.h"
#include "meta/Index.h"
#include "meta/VersionList.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/flame/FlameModIndex.h"
#include "modplatform/modrinth/ModrinthPackIndex.h"
#include "net/Online.h"
#include "net/SpeedLimit.h"
#include "portalaccount/PlayLedger.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Portal {

Discover* Discover::s_active = nullptr;

namespace {

constexpr int kPageSize = 30;
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;

QString cacheDir()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"));
}

int problemRank(const QString& problem)
{
    if (problem == QLatin1String("rateLimited"))
        return 4;
    if (problem == QLatin1String("offline"))
        return 3;
    if (problem == QLatin1String("server"))
        return 2;
    return problem.isEmpty() ? 0 : 1;
}

}  // namespace

Discover::Discover(Library* library, App* app, QObject* parent) : QObject(parent), m_library(library), m_app(app), m_results(new DiscoverList(this))
{
    s_active = this;
    if (const auto setting = APPLICATION->settings()->getSetting(QStringLiteral("DownloadsDir"))) {
        connect(setting.get(), &Setting::SettingChanged, this, &Discover::downloadsFolderChanged);
        connect(setting.get(), &Setting::settingReset, this, &Discover::downloadsFolderChanged);
    }
    // Whether an install brings along what a mod needs, which the cards say.
    if (const auto setting = APPLICATION->settings()->getSetting(QStringLiteral("ModDependenciesDisabled"))) {
        connect(setting.get(), &Setting::SettingChanged, this, &Discover::bump);
        connect(setting.get(), &Setting::settingReset, this, &Discover::bump);
    }

    m_nothingFound.setSingleShot(true);
    m_nothingFound.setInterval(2000);
    connect(&m_nothingFound, &QTimer::timeout, this, [this] {
        if (!std::exchange(m_nothingCounted, true))
            PortalAccount::PlayLedger::count(QStringLiteral("search.none.discover"));
    });
    m_retryTick.setInterval(1000);
    connect(&m_retryTick, &QTimer::timeout, this, [this] {
        m_retryAfter = std::max(0, m_retryAfter - 1);
        emit retryAfterChanged();
        if (m_retryAfter == 0) {
            m_retryTick.stop();
            retrySearch();
        }
    });

    // Several things can change at once (an install, a rescan); the page hears it once.
    m_revisionTimer.setSingleShot(true);
    m_revisionTimer.setInterval(60);
    connect(&m_revisionTimer, &QTimer::timeout, this, [this] {
        m_revision++;
        emit revisionChanged();
    });

    m_downloadsTimer.setInterval(1500);
    connect(&m_downloadsTimer, &QTimer::timeout, this, &Discover::checkDownloads);

    // Back online: what stands empty for want of a connection fills in, and what waited goes on.
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        if (m_searchState == QLatin1String("error") && m_searchError == QLatin1String("offline") && m_lastFilters.contains(QStringLiteral("type")))
            retrySearch();
        // Only the parts that are missing or were kept from earlier are asked for.
        if (!m_openKey.isEmpty())
            openProject(QString(m_openKey), QString(m_openInstance));
        if (m_changelogs.removeIf([](QHash<QString, Changelog>::iterator it) { return it.value().state == QLatin1String("error"); }) > 0) {
            m_changelogRevision++;
            emit changelogChanged();
        }
        pump();
    });

    connect(this, &QObject::destroyed, Net::SpeedLimit::get(), [] { Net::SpeedLimit::get()->setWaited(false); });

    // The Try again button of a failure, in its message or in the bell.
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString& key) {
        if (action != QLatin1String("discover.retry"))
            return;
        for (DiscoverJob* job : std::as_const(m_queue)) {
            if (job->phase() == QLatin1String("failed") && job->noticeKey() == key) {
                retry(job);
                return;
            }
        }
        // Portal was closed in between: the project's page is where it is asked for again.
        NoticeCentre::settle(key);
        const QString project = key.mid(8, key.lastIndexOf(QLatin1Char('@')) - 8);
        const bool known = !project.startsWith(QLatin1String("many:")) && !project.startsWith(QLatin1String("given:"));
        emit m_app->navigateRequested(QStringLiteral("discover"), known ? QVariantMap{ { "projectId", project } } : QVariantMap());
    });

    // The list announces a freshly made instance by id, which is how a modpack
    // install finds out which one is its own.
    connect(APPLICATION->instances(), &InstanceList::instanceSelectRequest, this, [this](const QString& id) { m_createdId = id; });

    // The library moves around while games run, so its changes are folded into one.
    auto* libraryTimer = new QTimer(this);
    libraryTimer->setSingleShot(true);
    libraryTimer->setInterval(500);
    connect(libraryTimer, &QTimer::timeout, this, [this] { bump(); });
    connect(m_library, &Library::changed, libraryTimer, qOverload<>(&QTimer::start));
    connect(m_library, &Library::changed, this, [this] { m_packIndexFresh = false; });
    // A pack that waited for an import to end.
    connect(m_library, &Library::creatingChanged, this, &Discover::pump, Qt::QueuedConnection);
    // An install that goes on would make the folder of a deleted instance again, and the bin could not give it back.
    connect(m_library, &Library::leaving, this, [this](const QString& instanceId) {
        const QList<DiscoverJob*> queue = m_queue;
        for (DiscoverJob* job : queue) {
            if (job->instanceId() == instanceId && job->type() != QLatin1String("modpack") && job->phase() != QLatin1String("failed"))
                cancel(job);
        }
    });

    // The version lists arrive a little after start; ask again until they are there.
    rebuildGameVersions();
    auto* versionsTimer = new QTimer(this);
    versionsTimer->setInterval(2500);
    int tries = 0;
    connect(versionsTimer, &QTimer::timeout, this, [this, versionsTimer, tries]() mutable {
        rebuildGameVersions();
        if (++tries >= 12 || m_gameVersions.size() > 12)
            versionsTimer->stop();
    });
    versionsTimer->start();
}

Discover::~Discover()
{
    if (Discovery::Prompts::active() == this)
        Discovery::Prompts::setActive(nullptr);
    if (s_active == this)
        s_active = nullptr;
}

QObject* Discover::results() const
{
    return m_results;
}

void Discover::rebuildGameVersions()
{
    QStringList next;
    if (Meta::Index* index = APPLICATION->metadataIndex()) {
        const Meta::VersionList::Ptr list = index->get(QStringLiteral("net.minecraft"));
        if (list && list->isLoaded()) {
            QList<Meta::Version::Ptr> all = list->versions();
            std::stable_sort(all.begin(), all.end(), [](const Meta::Version::Ptr& a, const Meta::Version::Ptr& b) { return a->rawTime() > b->rawTime(); });
            for (const Meta::Version::Ptr& version : std::as_const(all)) {
                if (version->type() == QLatin1String("release"))
                    next.append(version->version());
            }
        }
    }
    if (next.isEmpty())
        next = { "1.21.1", "1.20.6", "1.20.4", "1.20.1", "1.19.4", "1.19.2", "1.18.2", "1.16.5", "1.12.2" };
    if (next != m_gameVersions) {
        m_gameVersions = next;
        emit gameVersionsChanged();
    }
}

QVariantList Discover::types() const
{
    auto entry = [](const char* key, const QString& label, const char* icon) {
        return QVariantMap{ { "key", QLatin1String(key) }, { "label", label }, { "icon", QLatin1String(icon) } };
    };
    return { entry("modpack", tr("Modpacks"), "package"), entry("mod", tr("Mods"), "puzzle"), entry("resourcepack", tr("Resource packs"), "brush"),
             entry("shader", tr("Shaders"), "sun"), entry("datapack", tr("Data packs"), "braces") };
}

QVariantList Discover::loadersFor(const QString& type) const
{
    auto entry = [](const char* key, const char* label) { return QVariantMap{ { "key", QLatin1String(key) }, { "label", QLatin1String(label) } }; };
    if (type == QLatin1String("mod") || type == QLatin1String("modpack"))
        return { entry("fabric", "Fabric"), entry("neoforge", "NeoForge"), entry("forge", "Forge"), entry("quilt", "Quilt") };
    if (type == QLatin1String("shader"))
        return { entry("iris", "Iris"), entry("optifine", "OptiFine") };
    return {};
}

QVariantList Discover::categoriesFor(const QString& type) const
{
    QVariantList out;
    for (const QString& key : Discovery::categoryKeys(type))
        out.append(QVariantMap{ { "key", key }, { "label", categoryLabel(key) } });
    return out;
}

QString Discover::categoryLabel(const QString& key) const
{
    static const QHash<QString, QString> names = {
        { "adventure", tr("Adventure") }, { "decoration", tr("Decoration") }, { "equipment", tr("Equipment") }, { "food", tr("Food") },
        { "game-mechanics", tr("Game mechanics") }, { "library", tr("Library") }, { "magic", tr("Magic") }, { "mobs", tr("Mobs") },
        { "optimization", tr("Optimization") }, { "social", tr("Social") }, { "storage", tr("Storage") }, { "technology", tr("Technology") },
        { "transportation", tr("Transportation") }, { "utility", tr("Utility") }, { "worldgen", tr("World generation") },
        { "cursed", tr("Cursed") }, { "economy", tr("Economy") }, { "management", tr("Management") }, { "minigame", tr("Minigame") },
        { "challenging", tr("Challenging") }, { "combat", tr("Combat") }, { "kitchen-sink", tr("Kitchen sink") }, { "lightweight", tr("Lightweight") },
        { "multiplayer", tr("Multiplayer") }, { "quests", tr("Quests") }, { "8x-", tr("8x or smaller") }, { "16x", QStringLiteral("16x") },
        { "32x", QStringLiteral("32x") }, { "64x", QStringLiteral("64x") }, { "128x", QStringLiteral("128x") }, { "256x", QStringLiteral("256x") },
        { "512x+", tr("512x or larger") }, { "audio", tr("Audio") }, { "blocks", tr("Blocks") }, { "core-shaders", tr("Core shaders") },
        { "entities", tr("Entities") }, { "environment", tr("Environment") }, { "fonts", tr("Fonts") }, { "gui", tr("GUI") }, { "items", tr("Items") },
        { "locale", tr("Localization") }, { "modded", tr("Modded") }, { "models", tr("Models") }, { "realistic", tr("Realistic") },
        { "simplistic", tr("Simplistic") }, { "themed", tr("Themed") }, { "tweaks", tr("Tweaks") }, { "vanilla-like", tr("Vanilla-like") },
        { "atmosphere", tr("Atmosphere") }, { "bloom", tr("Bloom") }, { "cartoon", tr("Cartoon") }, { "colored-lighting", tr("Colored lighting") },
        { "fantasy", tr("Fantasy") }, { "foliage", tr("Foliage") }, { "path-tracing", tr("Path tracing") }, { "pbr", tr("PBR") },
        { "potato", tr("Potato") }, { "low", tr("Low-end PCs") }, { "medium", tr("Mid-range PCs") }, { "high", tr("High-end PCs") },
        { "reflections", tr("Reflections") }, { "screenshot", tr("Screenshot") }, { "semi-realistic", tr("Semi-realistic") }, { "shadows", tr("Shadows") },
        { "low-end", tr("Low-end PCs") },
    };
    const auto found = names.constFind(key);
    if (found != names.constEnd())
        return found.value();
    // CurseForge's own category names pass through as they are.
    if (key.isEmpty() || key.contains(QLatin1Char(' ')) || key.at(0).isUpper())
        return key;
    QString out = key;
    out.replace(QLatin1Char('-'), QLatin1Char(' '));
    return out.left(1).toUpper() + out.mid(1);
}

QString Discover::loaderLabel(const QString& key) const
{
    if (key == QLatin1String("neoforge"))
        return QStringLiteral("NeoForge");
    if (key == QLatin1String("optifine"))
        return QStringLiteral("OptiFine");
    if (key.isEmpty())
        return key;
    return key.left(1).toUpper() + key.mid(1);
}

QString Discover::sourceName(const QString& source) const
{
    if (source == QLatin1String("curseforge"))
        return QStringLiteral("CurseForge");
    if (source == QLatin1String("github"))
        return QStringLiteral("GitHub");
    if (source == QLatin1String("modrinth"))
        return QStringLiteral("Modrinth");
    return {};
}

QString Discover::loaderKey(const QString& shown) const
{
    const QString key = shown.trimmed().toLower();
    if (key == QLatin1String("vanilla") || key.contains(QLatin1String("unknown")))
        return {};
    return key;
}

Discovery::Target Discover::targetOf(const InstanceItem* item) const
{
    Discovery::Target target;
    if (!item)
        return target;
    target.mcVersion = item->versionKnown() ? item->mcVersion() : QString();
    target.loader = loaderKey(item->loader());
    return target;
}

Discovery::Filters Discover::filtersFrom(const QVariantMap& map) const
{
    Discovery::Filters filters = Discovery::Filters::fromVariant(map);
    const QString id = map.value(QStringLiteral("compatibleWith")).toString();
    if (!id.isEmpty()) {
        if (const InstanceItem* item = m_library->itemFor(id)) {
            const Discovery::Target target = targetOf(item);
            filters.fitVersion = target.mcVersion;
            filters.fitLoader = target.loader;
        }
    }
    return filters;
}

void Discover::remember(const QVariantMap& hit)
{
    const QString id = hit.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return;
    m_hits.insert(id, hit);
    m_titles.insert(id, hit.value(QStringLiteral("title")).toString());
}

void Discover::bump()
{
    if (!m_revisionTimer.isActive())
        m_revisionTimer.start();
}

QVariant Discover::hit(const QString& projectId) const
{
    const auto found = m_hits.constFind(projectId);
    if (found == m_hits.constEnd())
        return jsNull();
    return found.value();
}

// ---- search ----

bool Discover::hasMore() const
{
    if (m_searchState != QLatin1String("ready"))
        return false;
    for (const Stream& stream : m_search.streams) {
        if (!stream.done && stream.failed.isEmpty())
            return true;
    }
    return false;
}

QVariantMap Discover::moreFailed() const
{
    if (m_searchState != QLatin1String("ready") || m_loadingMore)
        return {};
    QStringList sources;
    QString problem;
    for (const Stream& stream : m_search.streams) {
        if (stream.failed.isEmpty())
            continue;
        const QString name = sourceName(stream.source);
        if (!sources.contains(name))
            sources.append(name);
        if (problemRank(stream.failed) > problemRank(problem))
            problem = stream.failed;
    }
    return sources.isEmpty() ? QVariantMap() : QVariantMap{ { QStringLiteral("sources"), sources }, { QStringLiteral("problem"), problem } };
}

void Discover::retryMore()
{
    if (m_loadingMore)
        return;
    for (Stream& stream : m_search.streams)
        stream.failed.clear();
    loadMore();
}

void Discover::abortSearch()
{
    for (const QPointer<QNetworkReply>& reply : std::as_const(m_search.replies)) {
        if (reply)
            reply->abort();
    }
    m_search.replies.clear();
}

void Discover::search(const QString& query, const QVariantMap& filters)
{
    abortSearch();
    // A new search counts for the play statistics; the same one typed on, or paged through, does not.
    PortalAccount::PlayLedger::searched(QStringLiteral("discover"), m_lastQuery, query);
    m_nothingFound.stop();
    // once for a search, however often it is typed on or filtered
    if (PortalAccount::PlayLedger::newSearch(m_lastQuery, query))
        m_nothingCounted = false;
    m_lastQuery = query;
    m_lastFilters = filters;
    m_search = Search();
    m_search.serial = ++m_searchSerial;
    m_search.query = query.trimmed();
    m_search.filters = filtersFrom(filters);
    m_results->reset();
    m_total = 0;
    m_loadingMore = false;
    m_failedSource.clear();
    m_searchError.clear();
    m_retryAfter = 0;
    m_retryTick.stop();
    m_searchState = QStringLiteral("loading");
    emit searchChanged();
    emit retryAfterChanged();

    if (!m_search.filters.fitVersion.isEmpty() && !filters.value(QStringLiteral("compatibleWith")).toString().isEmpty())
        ensureContent(filters.value(QStringLiteral("compatibleWith")).toString());
    // What the instance has is left out, and pages are asked for until there is a page of the rest.
    m_search.hideFor = filters.value(QStringLiteral("hideInstalledIn")).toString();
    if (!m_library->itemFor(m_search.hideFor))
        m_search.hideFor.clear();
    if (!m_search.hideFor.isEmpty())
        ensureContent(m_search.hideFor);

    bool skipCurseforge = false;
    if (!m_labFail.isEmpty()) {
        const QString kind = m_labFail;
        m_labFail.clear();
        if (kind == QLatin1String("partial")) {
            skipCurseforge = true;
            m_search.failedSources.append(QStringLiteral("curseforge"));
        } else {
            failSearch(kind, kind == QLatin1String("rateLimited") ? 12 : 0);
            return;
        }
    }

    const Discovery::Filters& f = m_search.filters;
    if (f.source != QLatin1String("curseforge"))
        m_search.streams.append({ QStringLiteral("modrinth"), QString(), 0, 0, false });
    const bool flame = !skipCurseforge && f.source != QLatin1String("modrinth") && (APPLICATION->capabilities() & Application::SupportsFlame) && f.curseforgeCanAnswer();
    if (flame) {
        for (const QString& version : f.curseforgeVersions())
            m_search.streams.append({ QStringLiteral("curseforge"), version, 0, 0, false });
    }
    fetchPage();
}

void Discover::fetchPage()
{
    Search& s = m_search;
    s.modrinth.clear();
    s.curseforge.clear();
    s.problem.clear();
    s.retryAfter = 0;
    s.answered = 0;
    s.pending = 0;
    const quint64 serial = s.serial;
    for (int i = 0; i < s.streams.size(); i++) {
        const Stream& stream = s.streams.at(i);
        if (stream.done || !stream.failed.isEmpty())
            continue;
        const QUrl url = stream.source == QLatin1String("modrinth")
                             ? Discovery::modrinthSearchUrl(Discovery::modrinthBase(), s.query, s.filters, stream.offset, kPageSize)
                             : Discovery::curseforgeSearchUrl(Discovery::curseforgeBase(), s.query, s.filters, stream.gameVersion, stream.offset, kPageSize);
        s.pending++;
        s.replies.append(Discovery::fetchKept(this, url, [this, serial, i](const Discovery::Reply& reply) { pageArrived(serial, i, reply); }));
    }
    if (s.pending == 0)
        finishPage();
}

void Discover::pageArrived(quint64 serial, int index, const Discovery::Reply& reply)
{
    if (serial != m_search.serial)
        return;
    Search& s = m_search;
    Stream& stream = s.streams[index];
    const bool modrinth = stream.source == QLatin1String("modrinth");
    Discovery::Page page;
    if (reply.ok)
        page = modrinth ? Discovery::parseModrinthSearch(reply.body, s.filters.type) : Discovery::parseCurseforgeSearch(reply.body, s.filters.type);
    if (!page.valid) {
        if (s.first && !s.failedSources.contains(stream.source))
            s.failedSources.append(stream.source);
        const QString problem = reply.ok ? QStringLiteral("server") : reply.problem;
        if (problemRank(problem) > problemRank(s.problem)) {
            s.problem = problem;
            s.retryAfter = reply.retryAfter;
        }
        // On the first page the whole search is asked again. Later the list only stops here, and goes on from here.
        if (s.first)
            stream.done = true;
        else
            stream.failed = problem;
    } else {
        s.answered++;
        stream.total = page.total;
        stream.offset += static_cast<int>(page.hits.size());
        const bool lastCurseforgePage = !modrinth && stream.offset + kPageSize > 10000;
        if (page.hits.size() < kPageSize || stream.offset >= stream.total || lastCurseforgePage)
            stream.done = true;
        (modrinth ? s.modrinth : s.curseforge).append(page.hits);
    }
    if (--s.pending == 0)
        finishPage();
}

void Discover::failSearch(const QString& kind, int retryAfter)
{
    m_searchError = kind == QLatin1String("offline") || kind == QLatin1String("rateLimited") ? kind : QStringLiteral("server");
    m_searchState = QStringLiteral("error");
    m_loadingMore = false;
    if (m_searchError == QLatin1String("rateLimited")) {
        m_retryAfter = retryAfter > 0 ? retryAfter : 15;
        m_retryTick.start();
    }
    emit searchChanged();
    emit retryAfterChanged();
}

void Discover::finishPage()
{
    Search& s = m_search;
    // A search that is only an unsupported filter on CurseForge has nothing to ask.
    if (s.answered == 0 && !s.streams.isEmpty()) {
        if (s.first)
            failSearch(s.problem.isEmpty() ? QStringLiteral("server") : s.problem, s.retryAfter);
        else {
            m_loadingMore = false;
            emit searchChanged();
        }
        return;
    }

    const qsizetype before = s.rows.size();
    QStringList seenAlso;
    for (qsizetype i = 0; i < before; i++)
        seenAlso.append(s.rows.at(i).toMap().value(QStringLiteral("alsoOn")).toString());
    Discovery::mergeHits(s.rows, s.merge, s.modrinth, s.curseforge, s.filters.sort, s.query);
    for (qsizetype i = 0; i < before; i++) {
        const QVariantMap row = s.rows.at(i).toMap();
        if (row.value(QStringLiteral("alsoOn")).toString() != seenAlso.at(i)) {
            remember(row);
            // Hidden rows are not in the list, so a row is found by its id rather than its place.
            const int at = m_results->rowOf(row.value(QStringLiteral("id")).toString());
            if (at >= 0)
                m_results->replace(at, row);
        }
    }
    QList<QVariantMap> arrived;
    for (qsizetype i = before; i < s.rows.size(); i++) {
        const QVariantMap row = s.rows.at(i).toMap();
        remember(row);
        arrived.append(row);
    }
    bool more = false;
    bool stopped = false;
    for (const Stream& stream : std::as_const(s.streams)) {
        more = more || (!stream.done && stream.failed.isEmpty());
        stopped = stopped || !stream.failed.isEmpty();
    }
    const Discovery::Thinned thinned = Discovery::thinPage(arrived, [this](const QVariantMap& row) { return hides(row); }, !s.hideFor.isEmpty(), s.pageShown,
                                                           kPageSize, s.refills, more);
    const QList<QVariantMap>& added = thinned.shown;
    const int hiddenNow = thinned.hidden;
    s.hidden += hiddenNow;
    m_results->append(added);

    qint64 total = 0;
    for (const Stream& stream : std::as_const(s.streams))
        total += stream.total;
    // Rows that were the same project on both sites are counted once.
    // What was hidden is not counted as a result: the number is of what can be shown.
    m_total = more || stopped ? static_cast<int>(std::max<qint64>(total - s.hidden, m_results->count())) : m_results->count();
    if (s.first && !s.failedSources.isEmpty() && s.filters.source == QLatin1String("all") && !s.failedSources.contains(QLatin1String("modrinth")))
        m_failedSource = s.failedSources.constFirst();
    else if (s.first && s.failedSources.contains(QLatin1String("modrinth")) && s.filters.source == QLatin1String("all"))
        m_failedSource = QStringLiteral("modrinth");
    m_searchState = QStringLiteral("ready");
    const bool firstPage = s.first;
    s.first = false;
    // A page that was all repeats shows nothing new: the next one is asked for rather than stop.
    // A page thinned out by hiding what the instance has is filled up from the next ones, a few at
    // most, so hiding never leaves half a page and never asks the sites without end. Either way the
    // page hears that more is coming in the same breath as the rows, so nothing it does on hearing
    // them can ask for the same page a second time.
    const bool repeats = added.isEmpty() && more && firstPage && hiddenNow == 0;
    s.pageShown += static_cast<int>(added.size());
    const bool refill = !repeats && thinned.askAgain;
    if (refill)
        s.refills++;
    m_loadingMore = repeats || refill;
    // Nothing on either site for what was typed. Counted once it has stood there for a moment: half a word finds nothing too.
    if (firstPage && !more && !stopped && m_results->count() == 0 && s.hidden == 0 && !s.query.isEmpty())
        m_nothingFound.start();
    emit searchChanged();
    if (repeats || refill)
        fetchPage();
}

bool Discover::hides(const QVariantMap& row) const
{
    if (m_search.hideFor.isEmpty())
        return false;
    const auto content = m_content.constFind(m_search.hideFor);
    return content != m_content.constEnd() && content->ready && installedOf(content.value(), row.value(QStringLiteral("id")).toString()) != nullptr;
}

// What the instance has became known after some results were shown: those leave now.
void Discover::hideNowInstalled()
{
    if (m_search.hideFor.isEmpty() || m_searchState != QLatin1String("ready"))
        return;
    const int gone = m_results->removeWhere([this](const QVariantMap& row) { return hides(row); });
    if (gone == 0)
        return;
    m_search.hidden += gone;
    m_search.pageShown = std::max(0, m_search.pageShown - gone);
    m_total = std::max(m_results->count(), m_total - gone);
    const bool refill = hasMore() && !m_loadingMore && m_search.pageShown < kPageSize && m_search.refills < Discovery::kMostRefills;
    if (refill) {
        m_search.refills++;
        m_loadingMore = true;
    }
    emit searchChanged();
    if (refill)
        fetchPage();
}

void Discover::loadMore()
{
    if (!hasMore() || m_loadingMore)
        return;
    m_search.pageShown = 0;
    m_search.refills = 0;
    m_loadingMore = true;
    emit searchChanged();
    fetchPage();
}

void Discover::retrySearch()
{
    search(m_lastQuery, m_lastFilters);
}

// ---- the front page ----

namespace {

struct FrontSpec {
    QString key;
    QString title;
    QString note;
    QString sort;
    QString loader;
    QString version;
    Discovery::Filters filters;
    bool featured = false;
    QList<QVariantMap> modrinth;
    QList<QVariantMap> curseforge;
    int answered = 0;
};

struct FrontRun {
    quint64 serial = 0;
    QString type;
    QString combo;
    QList<FrontSpec> specs;
    int pending = 0;
    int answered = 0;
    QString problem;
    int retryAfter = 0;
};

}  // namespace

QString Discover::frontFile(const QString& type) const
{
    return QDir(cacheDir()).filePath(QStringLiteral("front-%1.json").arg(type));
}

bool Discover::readFront(const QString& type, bool fresh, QVariantMap* out, double* savedAt) const
{
    QFile file(frontFile(type));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.isEmpty() || !root.value(QStringLiteral("front")).isObject())
        return false;
    const qint64 saved = static_cast<qint64>(root.value(QStringLiteral("saved")).toDouble());
    if (fresh && QDateTime::currentMSecsSinceEpoch() - saved > kDay)
        return false;
    if (savedAt)
        *savedAt = static_cast<double>(saved);
    *out = root.value(QStringLiteral("front")).toObject().toVariantMap();
    (*out)[QStringLiteral("combo")] = root.value(QStringLiteral("combo")).toString();
    return true;
}

void Discover::writeFront(const QString& type, const QVariantMap& front, const QString& combo) const
{
    QDir().mkpath(cacheDir());
    QFile file(frontFile(type));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    QJsonObject root;
    root.insert(QStringLiteral("saved"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
    root.insert(QStringLiteral("combo"), combo);
    root.insert(QStringLiteral("front"), QJsonObject::fromVariantMap(front));
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void Discover::loadFront(const QString& type)
{
    for (const QPointer<QNetworkReply>& reply : std::as_const(m_frontReplies)) {
        if (reply)
            reply->abort();
    }
    m_frontReplies.clear();
    const quint64 serial = ++m_frontSerial;
    if (!Discovery::knownType(type))
        return;

    // What the library is played on the most decides the last shelf.
    struct Combo {
        QString loader;
        QString version;
        qint64 time = 0;
        int count = 0;
    };
    QHash<QString, Combo> played;
    for (const InstanceItem* item : m_library->instances()) {
        const QString loader = loaderKey(item->loader());
        if (loader.isEmpty() || !item->versionKnown())
            continue;
        Combo& combo = played[loader + QLatin1Char('|') + item->mcVersion()];
        combo.loader = loader;
        combo.version = item->mcVersion();
        combo.time += item->playtime() + 1;
        combo.count++;
    }
    Combo top;
    for (const Combo& combo : std::as_const(played)) {
        if (combo.time > top.time || (combo.time == top.time && combo.version > top.version))
            top = combo;
    }
    const QString comboKey = top.count > 0 ? top.loader + QLatin1Char('|') + top.version : QString();

    QVariantMap cached;
    if (!Discovery::pretendOffline() && readFront(type, true, &cached) && cached.value(QStringLiteral("combo")).toString() == comboKey) {
        cached.remove(QStringLiteral("combo"));
        for (const QVariant& section : cached.value(QStringLiteral("sections")).toList()) {
            for (const QVariant& item : section.toMap().value(QStringLiteral("items")).toList())
                remember(item.toMap());
        }
        for (const QVariant& item : cached.value(QStringLiteral("featured")).toList())
            remember(item.toMap());
        m_front = cached;
        m_frontSaved = false;
        m_frontState = QStringLiteral("ready");
        emit frontChanged();
        return;
    }

    m_frontState = QStringLiteral("loading");
    emit frontChanged();

    auto run = std::make_shared<FrontRun>();
    run->serial = serial;
    run->type = type;
    run->combo = comboKey;

    auto spec = [&](const QString& key, const QString& title, const QString& sort) {
        FrontSpec s;
        s.key = key;
        s.title = title;
        s.sort = sort;
        s.filters.type = type;
        s.filters.sort = sort;
        return s;
    };
    run->specs.append(spec(QStringLiteral("downloads"), tr("Most downloaded"), QStringLiteral("downloads")));
    run->specs.append(spec(QStringLiteral("updated"), tr("Recently updated"), QStringLiteral("updated")));
    if (top.count > 0) {
        FrontSpec s = spec(QStringLiteral("foryou"), Discovery::usesLoader(type) ? tr("Because you play %1 %2").arg(loaderLabel(top.loader), top.version) : tr("Because you play %1").arg(top.version),
                           QStringLiteral("downloads"));
        s.note = tr("Fits %Ln of your instances", "", top.count);
        s.filters.fitVersion = top.version;
        s.filters.fitLoader = top.loader;
        s.version = top.version;
        s.loader = Discovery::usesLoader(type) ? top.loader : QString();
        run->specs.append(s);
    }
    if (type == QLatin1String("modpack")) {
        FrontSpec s = spec(QStringLiteral("featured"), QString(), QStringLiteral("follows"));
        s.featured = true;
        run->specs.append(s);
    }

    auto assemble = [this, run, type] {
        if (run->serial != m_frontSerial)
            return;
        QVariantMap front;
        QVariantList sections;
        QVariantList featured;
        for (FrontSpec& s : run->specs) {
            Discovery::MergeState state;
            QVariantList rows;
            if (s.featured) {
                QList<QVariantMap> covered;
                for (const QVariantMap& row : std::as_const(s.modrinth)) {
                    if (!row.value(QStringLiteral("cover")).toString().isEmpty())
                        covered.append(row);
                }
                if (covered.size() < 3)
                    covered = s.modrinth;
                Discovery::mergeHits(rows, state, covered.mid(0, 6), {}, QStringLiteral("relevance"));
                for (const QVariant& row : std::as_const(rows))
                    featured.append(row);
                continue;
            }
            Discovery::mergeHits(rows, state, s.modrinth, s.curseforge, s.sort);
            QVariantList items;
            // Two rows of four on a wide window; the page shows as many as its columns take.
            for (qsizetype i = 0; i < rows.size() && i < 8; i++)
                items.append(rows.at(i));
            if (items.isEmpty())
                continue;
            sections.append(QVariantMap{ { "key", s.key }, { "title", s.title }, { "note", s.note }, { "sort", s.sort }, { "loader", s.loader }, { "version", s.version }, { "items", items } });
        }
        if (sections.isEmpty() && featured.isEmpty()) {
            // Nothing came back. A copy from an earlier day is better than an empty page.
            QVariantMap old;
            if (run->answered == 0 && readFront(type, false, &old, &m_frontSavedAt)) {
                old.remove(QStringLiteral("combo"));
                for (const QVariant& section : old.value(QStringLiteral("sections")).toList()) {
                    for (const QVariant& item : section.toMap().value(QStringLiteral("items")).toList())
                        remember(item.toMap());
                }
                for (const QVariant& item : old.value(QStringLiteral("featured")).toList())
                    remember(item.toMap());
                m_front = old;
                m_frontSaved = true;
                m_frontState = QStringLiteral("ready");
                emit frontChanged();
                return;
            }
            qDebug() << "Discover: no front page for" << type << "because of" << run->problem;
            m_searchError = run->problem == QLatin1String("offline") || run->problem == QLatin1String("rateLimited") ? run->problem : QStringLiteral("server");
            m_front = {};
            m_frontState = QStringLiteral("error");
            emit searchChanged();
            emit frontChanged();
            return;
        }
        front.insert(QStringLiteral("featured"), featured);
        front.insert(QStringLiteral("sections"), sections);
        for (const QVariant& section : std::as_const(sections)) {
            for (const QVariant& item : section.toMap().value(QStringLiteral("items")).toList())
                remember(item.toMap());
        }
        for (const QVariant& item : std::as_const(featured))
            remember(item.toMap());
        // Only a complete page is worth keeping for the day.
        if (run->problem.isEmpty())
            writeFront(type, front, run->combo);
        m_front = front;
        m_frontSaved = false;
        m_frontState = QStringLiteral("ready");
        emit frontChanged();
    };

    for (int i = 0; i < run->specs.size(); i++) {
        FrontSpec& s = run->specs[i];
        const int limit = s.featured ? 24 : 14;
        auto take = [this, run, i, assemble, type](bool modrinth) {
            return [this, run, i, assemble, type, modrinth](const Discovery::Reply& reply) {
                if (run->serial != m_frontSerial)
                    return;
                Discovery::Page page;
                if (reply.ok)
                    page = modrinth ? Discovery::parseModrinthSearch(reply.body, type) : Discovery::parseCurseforgeSearch(reply.body, type);
                if (page.valid) {
                    run->answered++;
                    (modrinth ? run->specs[i].modrinth : run->specs[i].curseforge) = page.hits;
                } else if (problemRank(reply.ok ? QStringLiteral("server") : reply.problem) > problemRank(run->problem)) {
                    run->problem = reply.ok ? QStringLiteral("server") : reply.problem;
                }
                if (--run->pending == 0)
                    assemble();
            };
        };
        run->pending++;
        m_frontReplies.append(Discovery::fetch(this, Discovery::modrinthSearchUrl(Discovery::modrinthBase(), QString(), s.filters, 0, limit), take(true)));
        if (!s.featured && (APPLICATION->capabilities() & Application::SupportsFlame) && s.filters.curseforgeCanAnswer()) {
            run->pending++;
            const QString version = s.filters.versionsWanted().value(0);
            m_frontReplies.append(Discovery::fetch(this, Discovery::curseforgeSearchUrl(Discovery::curseforgeBase(), QString(), s.filters, version, 0, limit), take(false)));
        }
    }
}

}  // namespace Portal
