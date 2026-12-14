// SPDX-License-Identifier: GPL-3.0-only
#pragma once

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
#include "discover/DiscoverContent.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverInstall.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverPrompts.h"
#include "discover/DiscoverQuery.h"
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

    Q_PROPERTY(QString frontState READ frontState NOTIFY frontChanged)
    Q_PROPERTY(QVariantMap front READ front NOTIFY frontChanged)
    // True when the front page on screen is the copy kept on disk because the sites could not be reached.
    Q_PROPERTY(bool frontSaved READ frontSaved NOTIFY frontChanged)
    // When that copy was made, in milliseconds.
    Q_PROPERTY(double frontSavedAt READ frontSavedAt NOTIFY frontChanged)

    Q_PROPERTY(QString projectState READ projectState NOTIFY projectChanged)
    Q_PROPERTY(QString projectError READ projectError NOTIFY projectChanged)
    Q_PROPERTY(QVariant project READ project NOTIFY projectChanged)

    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY queueChanged)
    Q_PROPERTY(int blockedCount READ blockedCount NOTIFY queueChanged)
    Q_PROPERTY(int failedCount READ failedCount NOTIFY queueChanged)
    Q_PROPERTY(int doneCount READ doneCount NOTIFY queueChanged)
    Q_PROPERTY(QObject* workingJob READ workingJob NOTIFY queueChanged)
    Q_PROPERTY(QString downloadsFolder READ downloadsFolder NOTIFY downloadsFolderChanged)

   public:
    Q_INVOKABLE void selectPackInstance(const QString& id) { m_packInstanceId = id; }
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

    int revision() const { return m_revision; }

    QVariantList queue() const;
    int activeCount() const;
    int blockedCount() const;
    int failedCount() const;
    int doneCount() const;
    QObject* workingJob() const;
    QString downloadsFolder() const { return m_downloadsFolder; }

    Q_INVOKABLE QVariantList loadersFor(const QString& type) const;
    Q_INVOKABLE QVariantList categoriesFor(const QString& type) const;
    Q_INVOKABLE QString categoryLabel(const QString& key) const;
    Q_INVOKABLE QString loaderLabel(const QString& key) const;
    Q_INVOKABLE QString sourceName(const QString& source) const;

    Q_INVOKABLE void search(const QString& query, const QVariantMap& filters);
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void retrySearch();
    Q_INVOKABLE void loadFront(const QString& type);

    Q_INVOKABLE QVariant hit(const QString& projectId) const;
    Q_INVOKABLE void openProject(const QString& projectId, const QString& instanceId);

    Q_INVOKABLE QVariantMap status(const QString& projectId, const QString& instanceId);
    Q_INVOKABLE QVariantList installedIn(const QString& projectId);
    Q_INVOKABLE QVariantList targets(const QString& projectId);
    Q_INVOKABLE QVariant plan(const QString& projectId, const QString& instanceId, const QString& versionId);
    Q_INVOKABLE QVariant updatePlan(const QString& projectId, const QString& versionId);
    Q_INVOKABLE QVariantMap canRollback(const QString& projectId) const;
    Q_INVOKABLE QObject* updatePack(const QString& projectId, const QString& versionId);
    Q_INVOKABLE QObject* rollback(const QString& projectId);

    // What a modpack version holds, as Modrinth lists it: { state, versionNumber,
    // count, items: [{ id, title, icon, type, summary }] }. state is "none" when the
    // site does not say (CurseForge, or an older pack), else "loading", "ready" or
    // "error"; `revision` moves when it changes. An empty version id means the one
    // an install would take.
    Q_INVOKABLE QVariantMap packContents(const QString& projectId, const QString& versionId);
    // Opens Discover on the project an installed file came from, with its instance
    // as the place installs go; the web page when the file cannot be traced.
    Q_INVOKABLE void openInstalled(const QString& instanceId, const QString& fileName, const QString& link);

    Q_INVOKABLE QObject* install(const QString& projectId, const QString& instanceId, const QString& versionId);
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

    // For Favorites (FavoritesDiscover.cpp): takes in what was saved of a project not seen this
    // session, without writing over what Discover knows; whether an instance has a mod that loads
    // shader packs; whether its files have been read; and many projects into one instance as one job.
    void know(const QVariantMap& hit);
    bool loadsShaders(const QString& instanceId);
    bool contentReady(const QString& instanceId);
    QObject* installMany(const QStringList& keys, const QString& instanceId, const QString& title, const QUrl& icon);

    // Answers for a modpack install that would otherwise open a window (Discovery::Prompts).
    bool updateExisting(const QString& versionText) override;
    bool takeNewName(const QString& oldName, const QString& newName) override;
    bool chooseOptional(const QStringList& files, QStringList* chosen) override;
    bool blockedFiles(QList<BlockedMod>& files, const QString& hashType) override;
    bool carryOn(const QString& title, const QString& text) override;
    bool trustFiles(const QStringList& files) override;

   signals:
    void gameVersionsChanged();
    void searchChanged();
    void retryAfterChanged();
    void frontChanged();
    void projectChanged();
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
        bool ready = false;
        bool scanning = false;
        qint64 scannedAt = 0;
        bool asked = false;
    };

    struct ProjectData {
        ModPlatform::IndexedPack pack;
        bool packKnown = false;
        QVariantMap detail;
        bool detailLoaded = false;
        QList<Discovery::ParsedVersion> versions;
        bool versionsLoaded = false;
    };

    struct PackPlan {
        bool asked = false;
        bool ready = false;
        QVariantList added;
        QVariantList removed;
        QVariantList updated;
    };

    struct Run;
    struct Resolved {
        bool ok = false;
        QString error;
        QString key;
        QString title;
        ModPlatform::IndexedPack pack;
        Discovery::ParsedVersion version;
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
    void projectArrived(quint64 serial, const QString& key, const QString& instanceId);
    void publishProject(const QString& key, const QString& instanceId);
    QString typeOf(const QString& key) const;
    QString titleOf(const QString& key) const;
    void nameProjects(const QStringList& keys, std::function<void()> done);
    QVariantList versionRows(const QString& key, const InstanceItem* item) const;
    static ModPlatform::IndexedPack packFrom(const QVariantMap& hit);

    // what instances have
    Content& contentFor(const QString& instanceId);
    void ensureContent(const QString& instanceId, bool force = false);
    void ensureAllContent();
    void lookupUnknown(const QString& instanceId, const QList<Discovery::UnknownFile>& files);
    bool hides(const QVariantMap& row) const;
    void hideNowInstalled();
    QList<Discovery::Folder> foldersFor(const InstanceItem* item) const;
    QString folderFor(const InstanceItem* item, const QString& type) const;
    const Discovery::Installed* installedOf(const Content& content, const QString& key) const;
    InstanceItem* packInstance(const QString& key) const;
    Discovery::Fit fitFor(const QString& key, const InstanceItem* item) const;
    QPair<QString, QString> latestFor(const QString& key, const QString& instanceId, const InstanceItem* item) const;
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
    void resolveNeeds(const std::shared_ptr<Run>& run, const Resolved& from);
    void resolveSettled(const std::shared_ptr<Run>& run);
    void startFiles(const std::shared_ptr<Run>& run);
    void placeFound(const std::shared_ptr<Run>& run);
    void runPackTask(const std::shared_ptr<Run>& run, const Resolved& resolved);
    void failJob(DiscoverJob* job, const QString& reason);
    void finishJob(DiscoverJob* job, const QString& stage);
    void blockJob(const std::shared_ptr<Run>& run);
    void checkDownloads();
    void resumeIfReady(const std::shared_ptr<Run>& run);
    void changed();
    std::shared_ptr<Run> runOf(QObject* job) const;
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
    quint64 m_projectSerial = 0;
    int m_projectPending = 0;
    QString m_projectProblem;
    QHash<QString, ProjectData> m_projects;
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
    QString m_downloadsFolder;

    static Discover* s_active;
};

}  // namespace Portal
