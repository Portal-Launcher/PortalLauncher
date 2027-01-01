// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

#include "ShellNull.h"
#include "discover/DiscoverByHand.h"
#include "discover/DiscoverContent.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverInstall.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverProjectCache.h"
#include "discover/DiscoverPrompts.h"
#include "discover/DiscoverQuery.h"
#include "discover/DiscoverStages.h"
#include "discover/InstallsLeft.h"
#include "modplatform/ModIndex.h"
#include "tasks/Task.h"

class BaseInstance;

namespace Portal {

class App;
class DiscoverJob;
class DiscoverList;
class InstanceItem;
class Library;

// Browsing and installing from Modrinth and CurseForge for the Discover page:
// searches, project pages, the front page, what each instance already has, and
// the install queue. It reads through the sites' public APIs and writes only
// into the instances an install was asked for.
class Discover : public QObject, public Discovery::Prompts {
    Q_OBJECT
    Q_PROPERTY(QVariantList types READ types CONSTANT)
    Q_PROPERTY(QStringList gameVersions READ gameVersions NOTIFY gameVersionsChanged)
    Q_PROPERTY(QString dataset READ dataset CONSTANT)
    // The sites do not say how many results each category would have, so the page does not count.
    Q_PROPERTY(bool hasFacetCounts READ hasFacetCounts CONSTANT)
    // After a pack update the version it had before is remembered, and going back to it
    // runs the same update the other way.
    Q_PROPERTY(bool canRollBack READ canRollBack CONSTANT)

    Q_PROPERTY(QString searchState READ searchState NOTIFY searchChanged)
    Q_PROPERTY(QString searchError READ searchError NOTIFY searchChanged)
    Q_PROPERTY(QString failedSource READ failedSource NOTIFY searchChanged)
    Q_PROPERTY(int retryAfter READ retryAfter NOTIFY retryAfterChanged)
    Q_PROPERTY(QObject* results READ results CONSTANT)
    Q_PROPERTY(int total READ total NOTIFY searchChanged)
    Q_PROPERTY(QVariantMap facets READ facets NOTIFY searchChanged)
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY searchChanged)
    Q_PROPERTY(bool loadingMore READ loadingMore NOTIFY searchChanged)
    // A later page did not come: { sources: [names], problem }, or empty. The results are not at their end then.
    Q_PROPERTY(QVariantMap moreFailed READ moreFailed NOTIFY searchChanged)

    Q_PROPERTY(QString frontState READ frontState NOTIFY frontChanged)
    Q_PROPERTY(QVariantMap front READ front NOTIFY frontChanged)
    // True when the front page on screen is the copy kept on disk because the sites could not be reached.
    Q_PROPERTY(bool frontSaved READ frontSaved NOTIFY frontChanged)
    // When that copy was made, in milliseconds.
    Q_PROPERTY(double frontSavedAt READ frontSavedAt NOTIFY frontChanged)

    // The open project page arrives in parts, each as soon as its own request has answered.
    // `projectState` is the page as a whole: "loading" until what the project is and its
    // versions have both settled, then "ready" when either is there, "error" when neither is.
    Q_PROPERTY(QString projectState READ projectState NOTIFY projectChanged)
    Q_PROPERTY(QString projectError READ projectError NOTIFY projectChanged)
    // What the project is, once that is known: the fields of a result plus description,
    // gallery, links and members. Null until then. The versions are a list of their own.
    Q_PROPERTY(QVariant project READ project NOTIFY projectChanged)
    Q_PROPERTY(QVariantList projectVersions READ projectVersions NOTIFY projectVersionsChanged)
    // Where each part stands: { id, detail, description, versions, members, names } as "idle",
    // "loading", "ready" or "error", "<part>Error" with the kind of failure, `saved` when a part
    // shown is the copy kept from an earlier run, and `versionsScope`: "fit" when the versions
    // are only the ones the instance can run, "all" otherwise.
    Q_PROPERTY(QVariantMap projectParts READ projectParts NOTIFY projectPartsChanged)
    // Moves when a changelog asked for with changelog() has arrived.
    Q_PROPERTY(int changelogRevision READ changelogRevision NOTIFY changelogChanged)

    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY queueChanged)
    Q_PROPERTY(int blockedCount READ blockedCount NOTIFY queueChanged)
    Q_PROPERTY(int failedCount READ failedCount NOTIFY queueChanged)
    Q_PROPERTY(int doneCount READ doneCount NOTIFY queueChanged)
    Q_PROPERTY(QObject* workingJob READ workingJob NOTIFY queueChanged)
    Q_PROPERTY(QString downloadsFolder READ downloadsFolder NOTIFY downloadsFolderChanged)

   public:
    Q_INVOKABLE void selectPackInstance(const QString& id);
    Discover(Library* library, App* app, QObject* parent = nullptr);
    ~Discover() override;

    // The one the window made, for the registration of the type.
    static Discover* active() { return s_active; }

    QVariantList types() const;
    QStringList gameVersions() const { return m_gameVersions; }
    QString dataset() const { return QStringLiteral("real"); }
    bool hasFacetCounts() const { return false; }
    bool canRollBack() const { return true; }

    QString searchState() const { return m_searchState; }
    QString searchError() const { return m_searchError; }
    QString failedSource() const { return m_failedSource; }
    int retryAfter() const { return m_retryAfter; }
    QObject* results() const;
    int total() const { return m_total; }
    QVariantMap facets() const { return {}; }
    bool hasMore() const;
    bool loadingMore() const { return m_loadingMore; }
    QVariantMap moreFailed() const;

    QString frontState() const { return m_frontState; }
    // Always with both lists: the page reads them in the same breath as the state, in either order.
    QVariantMap front() const
    {
        return m_front.isEmpty() ? QVariantMap{ { QStringLiteral("featured"), QVariantList() }, { QStringLiteral("sections"), QVariantList() } } : m_front;
    }
    bool frontSaved() const { return m_frontSaved; }
    double frontSavedAt() const { return m_frontSavedAt; }

    QString projectState() const { return m_projectState; }
    QString projectError() const { return m_projectError; }
    QVariant project() const { return m_project.isEmpty() ? jsNull() : QVariant(m_project); }
    QVariantList projectVersions() const { return m_projectVersions; }
    QVariantMap projectParts() const { return m_projectParts; }
    int changelogRevision() const { return m_changelogRevision; }

    int revision() const { return m_revision; }

    QVariantList queue() const;
    int activeCount() const;
    int blockedCount() const;
    int failedCount() const;
    int doneCount() const;
    QObject* workingJob() const;
    // The folder the player's browser saves to: the one from Settings, or the system's when that is not there.
    QString downloadsFolder() const;

    Q_INVOKABLE QVariantList loadersFor(const QString& type) const;
    Q_INVOKABLE QVariantList categoriesFor(const QString& type) const;
    Q_INVOKABLE QString categoryLabel(const QString& key) const;
    Q_INVOKABLE QString loaderLabel(const QString& key) const;
    Q_INVOKABLE QString sourceName(const QString& source) const;

    Q_INVOKABLE void search(const QString& query, const QVariantMap& filters);
    Q_INVOKABLE void loadMore();
    // Asks again for the page that did not come, from where the list stopped.
    Q_INVOKABLE void retryMore();
    Q_INVOKABLE void retrySearch();
    Q_INVOKABLE void loadFront(const QString& type);

    Q_INVOKABLE QVariant hit(const QString& projectId) const;
    // The same for a pack as a friend's game names it, "modrinth:<project>:<version>". Null until its site
    // has said what it is, which is asked once; `revision` moves when it has.
    Q_INVOKABLE QVariant packNamed(const QString& pack);
    Q_INVOKABLE void openProject(const QString& projectId, const QString& instanceId);
    // The page was left: what it still waits for is called off.
    Q_INVOKABLE void closeProject();
    // Starts loading a project before its page is asked for (the pointer rests on a result, or
    // is pressed on it), so the click finds the answers on their way or already there. Held to
    // a few projects a minute; cancelPrefetch calls off one the pointer left again.
    Q_INVOKABLE void prefetch(const QString& projectId, const QString& instanceId);
    Q_INVOKABLE void cancelPrefetch(const QString& projectId);
    // A page opened for an instance asks only for the versions that instance can run. This
    // asks for all of them, for the page that was told to show every version.
    Q_INVOKABLE void loadAllVersions(const QString& projectId);
    // What one version changed, read from the site the first time it is asked for:
    // { state: "loading" | "ready" | "error", html }. `changelogRevision` moves when it is in.
    Q_INVOKABLE QVariantMap changelog(const QString& projectId, const QString& versionId);
    // What to tell somebody about a repository on GitHub that could not be read, and nothing for the two sites.
    Q_INVOKABLE QString siteProblem(const QString& projectId, const QString& problem) const;
    Q_INVOKABLE void retryChangelog(const QString& projectId, const QString& versionId);
    // Timing of the open page, for scripted runs and the log: mark("click") starts the clock at
    // the click, any other name notes how long after it (or after the page was asked for) that
    // came. projectMarks() gives them back, with "description" and "versions" set by the backend.
    Q_INVOKABLE void mark(const QString& name);
    // The file of a picture that has been shown and that moves, for something that plays it; empty for a still one.
    Q_INVOKABLE QString movingFile(const QString& picture) const;
    // The videos of a description, as rows of its gallery.
    Q_INVOKABLE QVariantList videosIn(const QString& html) const;
    Q_INVOKABLE QVariantMap projectMarks() const { return m_marks; }

    // A project can be a mod and a data pack at once. `as` is which of them is meant, for a card that knows; without it, it is
    // what the project was last opened or installed as.
    Q_INVOKABLE QVariantMap status(const QString& projectId, const QString& instanceId, const QString& as = {});
    // The player picked it as what this row says: from here on that is what it is.
    Q_INVOKABLE void takeAs(const QVariantMap& hit);
    Q_INVOKABLE QVariantList installedIn(const QString& projectId);
    // How many of these are in an instance, or are the pack of one.
    Q_INVOKABLE int held(const QStringList& keys);
    Q_INVOKABLE QVariantList targets(const QString& projectId, const QString& versionId = QString());
    Q_INVOKABLE QVariant plan(const QString& projectId, const QString& instanceId, const QString& versionId);
    Q_INVOKABLE QVariant updatePlan(const QString& projectId, const QString& versionId);
    // Comparisons that got no answer are made again the next time updatePlan is asked.
    Q_INVOKABLE void askPlansAgain();
    Q_INVOKABLE QVariantMap canRollback(const QString& projectId) const;
    Q_INVOKABLE QObject* updatePack(const QString& projectId, const QString& versionId);
    Q_INVOKABLE QObject* rollback(const QString& projectId);

    // What a modpack version holds, as Modrinth lists it: { state, versionNumber,
    // count, items: [{ id, title, icon, type, summary }] }. state is "none" when the
    // site does not say (CurseForge, or an older pack), else "loading", "ready" or
    // "error"; `revision` moves when it changes. An empty version id means the one
    // an install would take.
    Q_INVOKABLE QVariantMap packContents(const QString& projectId, const QString& versionId);
    // Reads again what is inside the open pack, when that failed.
    Q_INVOKABLE void retryPackContents();
    // The file an install would take here, to look into before there is one: { url, size, number, gameVersion, loader }.
    // Empty while the versions aren't known, and when its author keeps the file to the site.
    Q_INVOKABLE QVariantMap fileToLookInto(const QString& projectId, const QString& instanceId) const;
    // Opens Discover on the project an installed file came from, with its instance
    // as the place installs go; the web page when the file cannot be traced.
    Q_INVOKABLE void openInstalled(const QString& instanceId, const QString& fileName, const QString& link);

    // `world` is the folder of the world a data pack goes into; the one played last without it.
    Q_INVOKABLE QObject* install(const QString& projectId, const QString& instanceId, const QString& versionId, const QString& from = {}, const QString& world = {});
    // Where data packs can go in this instance: its worlds, the one played last first, as { folder, name, has, installed,
    // latest, same }. With a folder for all worlds set up, that comes first, with an empty `folder`. `has` is whether this
    // project is there and `installed` its version; `latest` is the one it would get, the version asked for or the newest
    // that fits. With `same` there is nothing to do.
    Q_INVOKABLE QVariantList worldsOf(const QString& instanceId, const QString& projectId = {}, const QString& versionId = {});
    // Whether this, as a data pack, changes the land of a world, which taking it out does not undo. The world is asked
    // for even when there is only one, and backed up before the pack goes in.
    Q_INVOKABLE bool changesLand(const QString& projectId) const;
    // Whether the folders of an instance have been read, its worlds with them. They are, if not: `revision` says when.
    Q_INVOKABLE bool contentReady(const QString& instanceId);
    Q_INVOKABLE void skipFile(QObject* job, const QString& fileId);
    Q_INVOKABLE void rescan(QObject* job);
    Q_INVOKABLE void cancel(QObject* job);
    Q_INVOKABLE void retry(QObject* job);
    Q_INVOKABLE void dismiss(QObject* job);
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE QObject* jobFor(const QString& projectId, const QString& instanceId) const;

    // Updates to the mods an instance already has: how many there are (the sites are
    // asked the first time, and `revision` moves when they have answered), and one
    // job that installs them all. `updatesState` is "", "checking" or "checked".
    Q_INVOKABLE int updateCount(const QString& instanceId);
    Q_INVOKABLE QString updatesState(const QString& instanceId);
    Q_INVOKABLE QObject* updateAll(const QString& instanceId);

    // Steps the scripted runs use to put the page in a state that is hard to reach for real.
    Q_INVOKABLE void lab(const QVariantMap& command);

    // Installed things left out of a search for an instance, and how many were left out so far.
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY searchChanged)
    int hiddenCount() const { return m_search.hidden; }

    // A job whose work is done elsewhere (a run of mod updates): the queue gives it its turn,
    // its place in the tray and the controls; the owner does the work and says when it ends.
    struct External {
        std::function<void()> start;
        std::function<void()> cancel;
        std::function<void()> retry;
        std::function<void()> rescan;
    };
    DiscoverJob* addExternal(const QString& projectId, const QString& kind, const QString& instanceId, const QString& title, External hooks);
    void externalFinished(DiscoverJob* job, bool ok, const QString& stage);
    // A finished one is working again (a file of it is tried once more).
    void reopenExternal(DiscoverJob* job);
    // The one for a window, made when first needed, by the page or by anything else.
    static Discover* ensure(Library* library, App* app, QObject* window);
    // What these files, by SHA-1, say on Modrinth they cannot run without and this instance does not have.
    // Empty when nothing is known, or nobody could be asked.
    void whatTheyNeed(const QString& instanceId, const QStringList& sha1, std::function<void(const QHash<QString, QList<Discovery::Require>>&)> done);
    // Puts those in on the way to a start. The start says how it went, so the queue does not say it as well.
    QObject* addForPlay(const QStringList& keys, const QString& instanceId, const QString& title);
    // Files that are already settled down to the build, as one job: the mods of a friend's world. `byHand` are the
    // steps the person has to fetch on their site; `rest` is switched off in the same change. Whoever asked says
    // how it went.
    QObject* addGiven(const QList<Discovery::InstallStep>& steps, const QList<int>& byHand, const QList<Discovery::FilesTask::Wake>& rest, const QString& instanceId, const QString& title);

    // For Favorites (FavoritesDiscover.cpp): takes in what was saved of a project not seen this
    // session, without writing over what Discover knows; whether an instance has a mod that loads
    // shader packs; reading what every instance has a record of; and many projects into one instance as one job.
    void know(const QVariantMap& hit);
    bool loadsShaders(const QString& instanceId);
    void ensureAllContent();
    // What an instance has, as last read (PlayedWith.cpp).
    QList<Discovery::Installed> contentOf(const QString& instanceId) const;
    // The same project on the other site, when a search has shown the two together.
    QString twinOf(const QString& key) const { return m_hits.value(key).value(QStringLiteral("alsoId")).toString(); }
    // For what is left over when Portal closes (QueueLeft.cpp): the installs the player asked for that are not in yet,
    // whether a project is in an instance (without one: whether there is an instance of that pack), and one of them again.
    QList<Discovery::InstallLeft> installsLeft() const;
    bool hasIn(const QString& key, const QString& instanceId) const;
    void takeUp(const Discovery::InstallLeft& one);
    // For the front page (StorefrontBackend.cpp): the Modrinth mods an instance has, by ID.
    QStringList modsOf(const QString& instanceId) const;
    // For reviews (ReviewsBackend.cpp): a project's own ID, also when it was opened by the word in its address and its
    // page has said which one that is.
    QString idOf(const QString& projectId) const;
    // `from` is what they are: "favorites", or "collection" for one that goes in under its own name. With `careful` the
    // world is backed up before data packs go into it, whatever they are.
    QObject* installMany(const QStringList& keys, const QString& instanceId, const QString& title, const QUrl& icon, const QString& from = QStringLiteral("favorites"), const QString& world = {}, bool careful = false);
    // How many of these projects an instance has.
    int heldIn(const QString& instanceId, const QStringList& keys);
    // Whether a project has something for an instance, as far as its row says.
    bool fits(const QString& key, const InstanceItem* item, const QString& as = {}) const { return fitFor(key, item, as).ok; }

    // Answers for a modpack install that would otherwise open a window (Discovery::Prompts).
    bool updateExisting(const QString& versionText) override;
    bool takeNewName(const QString& oldName, const QString& newName) override;
    bool chooseOptional(const QStringList& files, QStringList* chosen) override;
    bool blockedFiles(QList<BlockedMod>& files, const QString& hashType) override;
    bool carryOn(const QString& title, const QString& text) override;
    bool trustFiles(const QStringList& files) override;
    bool trustPlaces(const QStringList& places, const QStringList& files) override;

   signals:
    void gameVersionsChanged();
    void searchChanged();
    void retryAfterChanged();
    void frontChanged();
    void projectChanged();
    void projectVersionsChanged();
    void projectPartsChanged();
    void changelogChanged();
    void revisionChanged();
    void queueChanged();
    void downloadsFolderChanged();
    void installFinished(QObject* job);
    void installFailed(QObject* job);
    void manualDownloadNeeded(QObject* job);

   private:
    struct Stream {
        QString source;
        QString gameVersion;
        int offset = 0;
        qint64 total = 0;
        bool done = false;
        // Its last page did not come. It is not asked by itself again, and it is not at its end.
        QString failed;
    };
    struct Search {
        quint64 serial = 0;
        QString query;
        Discovery::Filters filters;
        QList<Stream> streams;
        Discovery::MergeState merge;
        QVariantList rows;
        int pending = 0;
        QList<QPointer<QNetworkReply>> replies;
        QList<QVariantMap> modrinth;
        QList<QVariantMap> curseforge;
        QStringList failedSources;
        QString problem;
        int retryAfter = 0;
        int answered = 0;
        bool first = true;
        // Hiding what the instance has: how many were left out, and how many pages were
        // asked for in a row to fill this one.
        int hidden = 0;
        int refills = 0;
        int pageShown = 0;
        QString hideFor;
    };

    struct Content {
        Discovery::InstalledSet set;
        // The one played last first.
        QList<Discovery::WorldPacks> worlds;
        bool ready = false;
        bool scanning = false;
        qint64 scannedAt = 0;
        bool asked = false;
        // A forced reading asked for while one was running, done once that one ends.
        bool again = false;
        // Who waits for a reading that began after they asked.
        QList<std::function<void()>> waiting;
    };

    struct ProjectData {
        ModPlatform::IndexedPack pack;
        bool packKnown = false;
        QVariantMap detail;
        bool detailLoaded = false;
        QList<Discovery::ParsedVersion> versions;
        bool versionsLoaded = false;
        // Which part of the list `versions` is: "" for all of it, else the key of the
        // scope it was asked with (the builds one instance can run).
        QString versionsScope;
        Discovery::ProjectStages stages;
        // When a fresh answer last came for each part; 0 while only a kept copy is there.
        qint64 freshAt[Discovery::ProjectStages::PartCount] = {};
        QPointer<QNetworkReply> replies[Discovery::ProjectStages::PartCount];
        // Moves whenever a request for the part is started or called off, which is how an
        // answer nobody waits for any more is told from the one that is wanted.
        quint64 stamps[Discovery::ProjectStages::PartCount] = {};
        // False when the whole list is only the site's newest page (CurseForge past fifty files).
        bool versionsWhole = true;
        // The scope the versions request that is out asked with.
        QString versionsAsked;

        // How long an answer is taken as current. A page opened again inside this shows what is
        // there and asks for nothing; after it, what is there is shown and asked for again.
        static constexpr qint64 kFreshFor = 5 * 60 * 1000;
        // A kept copy, or a list of this morning, may miss the build that came out since.
        bool versionsCurrent(qint64 now) const { return versionsLoaded && now - freshAt[Discovery::ProjectStages::Versions] <= kFreshFor; }

        // Whether `versions` holds every build the scope could want: the list asked with that
        // scope, or the whole list when the site gave all of it.
        bool covers(const QString& scope) const { return versionsLoaded && (versionsScope == scope || (versionsScope.isEmpty() && versionsWhole)); }
    };
    struct Changelog {
        QString state;
        QString html;
    };

    struct PackPlan {
        bool asked = false;
        bool ready = false;
        // The two could be compared.
        bool known = false;
        // The site gave no answer. Kept only until the dialog is opened again.
        bool failed = false;
        QVariantList added;
        QVariantList removed;
        QVariantList updated;
    };

    struct Run;
    struct Resolved {
        bool ok = false;
        QString error;
        QString why;  // the same in one word, for PlayLedger::failed
        // The site could not be asked, which says nothing about whether there is a build.
        bool unreached = false;
        QString key;
        QString title;
        ModPlatform::IndexedPack pack;
        Discovery::ParsedVersion version;
        // Older ones that fit as far as the site knows, for when this one does not get along with what is there.
        QList<Discovery::ParsedVersion> older;
    };

    // search
    void abortSearch();
    void fetchPage();
    void pageArrived(quint64 serial, int stream, const Discovery::Reply& reply);
    void finishPage();
    void failSearch(const QString& kind, int retryAfter);
    QString loaderKey(const QString& shown) const;
    Discovery::Target targetOf(const InstanceItem* item) const;
    Discovery::Filters filtersFrom(const QVariantMap& map) const;
    void remember(const QVariantMap& hit);
    void rebuildGameVersions();

    // front page
    QString frontFile(const QString& type) const;
    bool readFront(const QString& type, bool fresh, QVariantMap* out, double* savedAt = nullptr) const;
    void writeFront(const QString& type, const QVariantMap& front, const QString& combo) const;

    // project page
    bool loadProject(const QString& key, const Discovery::VersionScope& scope, bool forPage, bool onlyAsk = false);
    void loadDetail(const QString& key);
    void loadDescription(const QString& key);
    void loadVersions(const QString& key, const Discovery::VersionScope& scope);
    void loadMembers(const QString& key);
    void loadNames(const QString& key);
    void applyDetail(const QString& key, const Discovery::ProjectAnswer& answer, bool saved);
    void applyDescription(const QString& key, const QString& html, bool saved);
    void applyVersions(const QString& key, const QList<Discovery::ParsedVersion>& versions, const QString& scope, bool saved);
    void applyMembers(const QString& key, const QVariantList& members, const QString& owner, bool saved);
    void partFailed(const QString& key, Discovery::ProjectStages::Part part, const Discovery::Reply& reply);
    void cancelLoads(const QString& key);
    void publishOpen(int what);
    void keptChanged();
    Discovery::ProjectCache keptProjects() const;
    Discovery::VersionScope scopeFor(const QString& key, const InstanceItem* item, const QString& as = {}) const;
    QStringList namesNeeded(const ProjectData& data) const;
    QString typeOf(const QString& key) const;
    QString titleOf(const QString& key) const;
    void nameProjects(const QStringList& keys, std::function<void(bool ok)> done);
    QVariantList versionRows(const QString& key, const InstanceItem* item) const;
    static ModPlatform::IndexedPack packFrom(const QVariantMap& hit);

    // what instances have
    Content& contentFor(const QString& instanceId);
    void ensureContent(const QString& instanceId, bool force = false);
    // Reads the instance's folders anew, then goes on with `done`.
    void whenRead(const QString& instanceId, std::function<void()> done);
    void contentRead(const QString& instanceId);
    void lookupUnknown(const QString& instanceId, const QList<Discovery::UnknownFile>& files);
    bool hides(const QVariantMap& row) const;
    void hideNowInstalled();
    QList<Discovery::Folder> foldersFor(const InstanceItem* item) const;
    QString folderFor(const InstanceItem* item, const QString& type, const QString& world = {}) const;
    // Without a world, a data pack counts as there once every world has it. `only` asks about the folder for all worlds alone.
    const Discovery::Installed* installedOf(const Content& content, const QString& key, const QString& world = {}, bool only = false) const;
    // The folder all worlds share, when the instance is set up to have one.
    static QString sharedPacksOf(const InstanceItem* item);
    static QString packFolderOf(const InstanceItem* item, const QString& world);
    QString worldFor(const InstanceItem* item, const QString& world);
    QString worldName(const QString& instanceId, const QString& world);
    InstanceItem* packInstance(const QString& key) const;
    // Where in the pack's versions the one is that this instance can update to, or -1 when it has the newest.
    static int packUpdateIn(const QList<Discovery::ParsedVersion>& versions, BaseInstance* instance);
    Discovery::Fit fitFor(const QString& key, const InstanceItem* item, const QString& as = {}) const;
    QPair<QString, QString> latestFor(const QString& key, const QString& instanceId, const InstanceItem* item, const QString& as = {}) const;
    void bump();

    // the queue
    DiscoverJob* makeJob(const QString& projectId, const QString& kind, const QString& instanceId, const QString& title, const QString& type);
    void pump();
    void startJob(DiscoverJob* job);
    void startResource(const std::shared_ptr<Run>& run);
    void startPack(const std::shared_ptr<Run>& run);
    void startUpdates(const std::shared_ptr<Run>& run);
    void resolveOne(const std::shared_ptr<Run>& run,
                    const QString& key,
                    const QString& versionId,
                    const QString& type,
                    const Discovery::Target& target,
                    std::function<void(const Resolved&)> done);
    void resolveAsked(const std::shared_ptr<Run>& run);
    void resolveNeed(const std::shared_ptr<Run>& run, const QString& key, const QString& versionId, const QString& neededBy, std::function<void(const Resolved&)> done);
    void resolveNeeds(const std::shared_ptr<Run>& run, const Resolved& from);
    // Looks up the projects of builds that were named without one, then goes on with resolveNeeds.
    void nameNeeds(const std::shared_ptr<Run>& run, const Resolved& from, const QStringList& versionIds);
    bool fitFirst(const std::shared_ptr<Run>& run);
    void resolveSettled(const std::shared_ptr<Run>& run);
    bool backUpFirst(const std::shared_ptr<Run>& run);
    void startFiles(const std::shared_ptr<Run>& run);
    void placeFound(const std::shared_ptr<Run>& run);
    // What the version that is there brought, for a pack that came from another launcher; then `then`.
    void completeRecord(const std::shared_ptr<Run>& run, std::function<void()> then);
    void runPackTask(const std::shared_ptr<Run>& run, const Resolved& resolved);
    void failJob(DiscoverJob* job, const QString& reason, const QString& why = {});
    void finishJob(DiscoverJob* job, const QString& stage);
    void blockJob(const std::shared_ptr<Run>& run);
    void checkDownloads();
    // Every folder a file downloaded by hand can be picked up from.
    QList<Discovery::HandFolder> handFolders() const;
    // Folders that are never cleared of a file, though it was picked up there: a player's downloads can lie around them.
    QStringList foldersInUse() const;
    // Takes what was picked up out of the browser's folder, for who asked for that in Settings.
    void clearPickedUp(const std::shared_ptr<Run>& run, const QString& gameRoot);
    void resumeIfReady(const std::shared_ptr<Run>& run);
    void changed();
    std::shared_ptr<Run> runOf(QObject* job) const;
    void markForPlay(const std::shared_ptr<Run>& run);
    void askPackPlan(const QString& key, const QString& fromId, const QString& toId);
    QVariantMap packVersionRow(const QString& key, const QString& versionId) const;
    void askPackContents(const QString& contentsKey, const QStringList& ids);
    // Where the version a pack had before its last update is written down, in the instance's own folder.
    static QString packBackFile(const BaseInstance* instance);
    QVariantMap packBack(const QString& key) const;

    Library* m_library;
    App* m_app;

    QStringList m_gameVersions;

    // search
    DiscoverList* m_results;
    Search m_search;
    quint64 m_searchSerial = 0;
    QString m_lastQuery;
    QTimer m_nothingFound;  // a search that found nothing, until it counts as one
    bool m_nothingCounted = false;
    QVariantMap m_lastFilters;
    QString m_searchState = QStringLiteral("idle");
    QString m_searchError;
    QString m_failedSource;
    int m_retryAfter = 0;
    int m_total = 0;
    bool m_loadingMore = false;
    QTimer m_retryTick;
    QString m_labFail;

    // front
    QString m_frontState = QStringLiteral("idle");
    QVariantMap m_front;
    bool m_frontSaved = false;
    double m_frontSavedAt = 0;
    quint64 m_frontSerial = 0;
    QList<QPointer<QNetworkReply>> m_frontReplies;

    // project
    QString m_projectState = QStringLiteral("idle");
    QString m_projectError;
    QVariantMap m_project;
    QVariantList m_projectVersions;
    QVariantMap m_projectParts;
    quint64 m_projectSerial = 0;
    // The page that is open, the instance it was opened for, and whether it was told to show every version.
    QString m_openKey;
    QString m_openInstance;
    bool m_openAll = false;
    // The project being loaded ahead of a click.
    QString m_aheadKey;
    Discovery::PrefetchBudget m_aheadBudget;
    QElapsedTimer m_openClock;
    bool m_clicked = false;
    QVariantMap m_marks;
    QHash<QString, ProjectData> m_projects;
    QHash<QString, Changelog> m_changelogs;
    int m_changelogRevision = 0;
    QTimer m_keptTrim;
    QString m_packInstanceId;
    // The instances made from each pack ("modrinth|id"), in library order; made again after the library changes.
    mutable QHash<QString, QList<InstanceItem*>> m_packIndex;
    mutable bool m_packIndexFresh = false;
    QHash<QString, QVariantMap> m_hits;
    QHash<QString, QString> m_titles;
    QHash<QString, PackPlan> m_packPlans;
    struct PackContents {
        bool ready = false;
        bool failed = false;
        QStringList ids;
    };
    // "project|version" -> what that pack version holds
    QHash<QString, PackContents> m_packContents;

    // instances
    QHash<QString, Content> m_content;
    // Packs whose site was asked what they are, and when.
    QHash<QString, qint64> m_packsAsked;
    int m_revision = 0;
    QTimer m_revisionTimer;
    qint64 m_allScannedAt = 0;

    // queue
    QList<DiscoverJob*> m_queue;
    QHash<QObject*, std::shared_ptr<Run>> m_runs;
    std::shared_ptr<Run> m_packRun;
    int m_jobSerial = 0;
    bool m_held = false;
    bool m_labBlock = false;
    QString m_labFailInstall;
    QString m_createdId;
    QTimer m_downloadsTimer;
    // A script's own folder, in place of all the others.
    QString m_labDownloads;

    static Discover* s_active;
};

}  // namespace Portal
