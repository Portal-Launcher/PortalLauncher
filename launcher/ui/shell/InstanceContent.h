// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <optional>

#include "InstanceContentFacts.h"
#include "InstanceGoodSets.h"
#include "InstancePins.h"
#include "InstanceSettings.h"
#include "ShellNull.h"
#include "minecraft/ModLoaderType.h"
#include "updates/UpdateFacts.h"

class BaseInstance;
class MinecraftInstance;
class ResourceFolderModel;
class ModFolderModel;
class Resource;
class ModLoadouts;

namespace Portal {

struct VersionChoice;

class InstanceItem;

// One file of an instance's mods, resource packs, shader packs or data packs.
// Plain facts, filled in by InstanceContent from the launcher's own folder
// models; the page only reads them.
class ContentItem : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString fileId READ fileId CONSTANT)
    Q_PROPERTY(QString kind READ kind CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString author READ author NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    // The version as a list shows it: without the mod's own name, the loader and the game (Updates::shownVersion).
    Q_PROPERTY(QString shownVersion READ shownVersion NOTIFY changed)
    Q_PROPERTY(QString fileName READ fileName NOTIFY changed)
    Q_PROPERTY(QString filePath READ filePath NOTIFY changed)
    Q_PROPERTY(QUrl icon READ icon NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(QString updateVersion READ updateVersion NOTIFY changed)
    Q_PROPERTY(bool updating READ updating NOTIFY changed)
    Q_PROPERTY(QString group READ group NOTIFY changed)
    Q_PROPERTY(double size READ size NOTIFY changed)
    Q_PROPERTY(double added READ added NOTIFY changed)
    Q_PROPERTY(QString issue READ issue NOTIFY changed)
    Q_PROPERTY(QString homepage READ homepage NOTIFY changed)
    Q_PROPERTY(bool pinned READ pinned NOTIFY changed)
    Q_PROPERTY(QString previousVersion READ previousVersion NOTIFY changed)
    Q_PROPERTY(double lastUpdated READ lastUpdated NOTIFY changed)
    Q_PROPERTY(bool hasUpdate READ hasUpdate NOTIFY changed)
    // What the file says it is, in a sentence. Empty when it does not say.
    Q_PROPERTY(QString description READ description NOTIFY changed)
    // Where it came from: "modrinth", "curseforge", or "" for a file no site keeps track of.
    Q_PROPERTY(QString source READ source NOTIFY changed)
    // The project a star on this row stands for: the one its record names, or for a file with no record
    // the one Modrinth found by its bytes. Empty when neither knows it.
    Q_PROPERTY(QString favoriteKey READ favoriteKey NOTIFY changed)
    // "client" or "server" for a mod its site lists for one side only, else "".
    Q_PROPERTY(QString side READ side NOTIFY changed)
    // In an instance made from a pack: "pack" for what the pack brought, "added" for what came later. Else "".
    Q_PROPERTY(QString origin READ origin NOTIFY changed)
    Q_PROPERTY(bool userUpdated READ userUpdated NOTIFY changed)
    Q_PROPERTY(QString modId READ modId NOTIFY changed)
    // The mod's own site and where its problems are reported, when the file names them.
    Q_PROPERTY(QString website READ website NOTIFY changed)
    Q_PROPERTY(QString issuesPage READ issuesPage NOTIFY changed)
    Q_PROPERTY(QString license READ license NOTIFY changed)
    // "beta" or "alpha" for a version its site does not call a release, else "".
    Q_PROPERTY(QString channel READ channel NOTIFY changed)
    // The loaders and game versions its site lists it for, as text. Empty when unknown.
    Q_PROPERTY(QString madeFor READ madeFor NOTIFY changed)
    // What the newer version changes, as its author wrote it. Known after a check found one.
    Q_PROPERTY(QString changelog READ changelog NOTIFY changed)
    // How many other mods here it needs, and how many need it.
    Q_PROPERTY(int needsCount READ needsCount NOTIFY changed)
    Q_PROPERTY(int neededByCount READ neededByCount NOTIFY changed)
    // Ids it asks for that no file here calls itself (libraries a mod carries inside itself are not listed).
    Q_PROPERTY(QStringList elsewhere READ elsewhere NOTIFY changed)
    // Something that will go wrong as things stand: "duplicate" (the same mod is on twice) or
    // "needsOff" (a mod it needs is switched off), with a sentence that says which.
    Q_PROPERTY(QString trouble READ trouble NOTIFY changed)
    Q_PROPERTY(QString troubleText READ troubleText NOTIFY changed)
    // One word for how the row is drawn: "on", "off", "broken" (cannot run here), "duplicate" or "warning".
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // A resource pack the game has selected, or the shader pack that is in use.
    Q_PROPERTY(bool inUse READ inUse NOTIFY changed)
    // A selected resource pack's place in the order the game applies them, 0 first; -1 otherwise.
    Q_PROPERTY(int order READ order NOTIFY changed)

   public:
    struct Data {
        QString name, author, version, shownVersion, fileName, filePath, updateVersion, group, issue, homepage, previousVersion;
        QString description, source, side, origin, website, issuesPage, license, channel, madeFor, changelog;
        // The site's own id of the project, and the ids the mod says it depends on.
        QString project;
        // A file with no record that Modrinth knows by its bytes: the project it is of.
        QString lookedUp;
        QStringList wants;
        // The id the mod gives itself (not shown); a crash report names mods by it.
        QString modId;
        // The picture inside the file that serves as its logo, when it says it has one.
        QString iconEntry;
        QUrl icon;
        // What the file is pinned under: the project it came from. Empty for a file no site tracks.
        QString pinKey;
        bool enabled = true;
        bool updating = false;
        bool pinned = false;
        bool userUpdated = false;
        // Built for another loader, or an empty file: it is not going to load.
        bool cannotRun = false;
        // Nothing in the file at all.
        bool empty = false;
        double size = 0;
        double added = 0;
        double lastUpdated = 0;
        bool operator==(const Data&) const = default;
    };

    // What is worked out from the whole folder rather than read from the one file.
    struct Ties {
        QStringList needs;     // file ids
        QStringList neededBy;  // file ids
        QStringList elsewhere;
        QString trouble;
        QString troubleText;
        bool inUse = false;
        int order = -1;
        bool operator==(const Ties&) const = default;
    };

    ContentItem(const QString& kind, const QString& id, QObject* parent)
        : QObject(parent), m_kind(kind), m_id(id), m_born(QDateTime::currentMSecsSinceEpoch())
    {}

    // When the file first turned up, in ms since the epoch: a file that came in a moment ago is a fresh one.
    qint64 born() const { return m_born; }

    QString fileId() const { return m_kind + QLatin1Char(':') + m_id; }
    QString resourceId() const { return m_id; }
    QString kind() const { return m_kind; }
    QString name() const { return m_d.name; }
    QString author() const { return m_d.author; }
    QString version() const { return m_d.version; }
    QString shownVersion() const { return m_d.shownVersion; }
    QString fileName() const { return m_d.fileName; }
    QString modId() const { return m_d.modId; }
    QString iconEntry() const { return m_d.iconEntry; }
    QString filePath() const { return m_d.filePath; }
    QUrl icon() const { return m_d.icon; }
    bool enabled() const { return m_d.enabled; }
    QString updateVersion() const { return m_d.updateVersion; }
    bool updating() const { return m_d.updating; }
    QString group() const { return m_d.group; }
    double size() const { return m_d.size; }
    double added() const { return m_d.added; }
    QString issue() const { return m_d.issue; }
    QString homepage() const { return m_d.homepage; }
    bool pinned() const { return m_d.pinned; }
    QString pinKey() const { return m_d.pinKey; }
    QString previousVersion() const { return m_d.previousVersion; }
    double lastUpdated() const { return m_d.lastUpdated; }
    // A newer version exists and nobody asked to hold this one back.
    bool hasUpdate() const { return !m_d.updateVersion.isEmpty() && !m_d.pinned; }
    QString description() const { return m_d.description; }
    QString source() const { return m_d.source; }
    QString side() const { return m_d.side; }
    QString origin() const { return m_d.origin; }
    bool userUpdated() const { return m_d.userUpdated; }
    QString website() const { return m_d.website; }
    QString issuesPage() const { return m_d.issuesPage; }
    QString license() const { return m_d.license; }
    QString channel() const { return m_d.channel; }
    QString madeFor() const { return m_d.madeFor; }
    QString changelog() const { return m_d.changelog; }
    QString project() const { return m_d.project; }
    QString lookedUp() const { return m_d.lookedUp; }
    QString favoriteKey() const;
    QStringList wants() const { return m_d.wants; }
    int needsCount() const { return static_cast<int>(m_t.needs.size()); }
    int neededByCount() const { return static_cast<int>(m_t.neededBy.size()); }
    QStringList elsewhere() const { return m_t.elsewhere; }
    QString trouble() const { return m_t.trouble; }
    QString troubleText() const { return m_t.troubleText; }
    QString state() const;
    bool inUse() const { return m_t.inUse; }
    int order() const { return m_t.order; }
    const Data& data() const { return m_d; }
    const Ties& ties() const { return m_t; }
    bool setTies(const Ties& next);

    // Returns true when something changed.
    bool assign(const Data& next);
    void setEnabledNow(bool on);
    void setUpdating(bool on);
    void setUpdateVersion(const QString& version);

   signals:
    void changed();

   private:
    QString m_kind;
    QString m_id;
    qint64 m_born = 0;
    Data m_d;
    Ties m_t;
};

// Every mod, resource pack, shader pack and data pack of one instance, the
// saved loadouts, and the changes that can be taken back. Wraps the folder
// models the launcher already keeps (parsing, metadata and file watching stay
// theirs); nothing here opens a dialog.
class InstanceContent : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY countsChanged)
    Q_PROPERTY(int enabledCount READ enabledCount NOTIFY enabledCountChanged)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY updateCountChanged)
    // Every file of every kind. Cheaper to ask for than the length of `items`.
    Q_PROPERTY(int count READ count NOTIFY countsChanged)
    // The files with an update that is not held back, and how many pinned files have a newer version waiting.
    Q_PROPERTY(QVariantList updatable READ updatable NOTIFY updateCountChanged)
    Q_PROPERTY(int heldCount READ heldCount NOTIFY updateCountChanged)
    Q_PROPERTY(bool updating READ updating NOTIFY updatingChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY checkingChanged)
    Q_PROPERTY(double checkedAt READ checkedAt NOTIFY checkingChanged)
    Q_PROPERTY(QStringList groups READ groups NOTIFY groupsChanged)
    Q_PROPERTY(QVariantList loadouts READ loadouts NOTIFY loadoutsChanged)
    Q_PROPERTY(QString activeLoadout READ activeLoadout NOTIFY loadoutsChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    // The sets saved at each clean exit of the game, newest first: [{ snapshotId, when, reason, modCount, enabledCount }]
    Q_PROPERTY(QVariantList snapshots READ snapshots NOTIFY snapshotsChanged)
    // The version list last asked for with versionsFor: "", "loading", "ready", "failed", "empty" when its site has none for
    // this instance, or "untracked" for a file no site knows.
    Q_PROPERTY(QString versionsState READ versionsState NOTIFY versionsChanged)
    // True in an instance made from a pack whose file list the launcher still has: rows then say
    // whether the pack brought them or they were added later.
    Q_PROPERTY(bool originKnown READ originKnown NOTIFY factsChanged)
    // True when the game's own list of selected resource packs could be read, so their order can be shown and changed.
    Q_PROPERTY(bool orderKnown READ orderKnown NOTIFY factsChanged)
    // How many files have something wrong with them as things stand (cannot run here, on twice, needs a mod that is off).
    Q_PROPERTY(int troubleCount READ troubleCount NOTIFY troubleCountChanged)

   public:
    explicit InstanceContent(QObject* parent = nullptr);
    ~InstanceContent() override;

    QObject* instance() const;
    void setInstance(QObject* instance);

    bool loading() const { return m_loading; }
    QVariantList items() const { return m_itemsVariant; }
    QVariantMap counts() const { return m_counts; }
    int enabledCount() const { return m_enabledCount; }
    int updateCount() const { return m_updateCount; }
    int count() const { return static_cast<int>(m_all.size()); }
    QVariantList updatable() const { return m_updatable; }
    int heldCount() const { return m_heldCount; }
    bool updating() const { return m_updating; }
    bool checking() const { return m_checking; }
    // When the last check for newer versions finished, 0 until one has.
    double checkedAt() const { return m_checkedAt; }
    QStringList groups() const { return m_groups; }
    QVariantList loadouts() const { return m_loadouts; }
    QString activeLoadout() const { return m_activeLoadout; }
    QVariantList history() const;
    QVariantList snapshots() const;
    QString versionsState() const { return m_versionsState; }
    bool originKnown() const { return m_pack.known; }
    bool orderKnown() const { return m_orderKnown; }
    int troubleCount() const { return m_troubleCount; }

    const QList<ContentItem*>& all() const { return m_all; }

    Q_INVOKABLE void setEnabled(const QVariantList& list, bool on);
    Q_INVOKABLE void remove(const QVariantList& list);
    Q_INVOKABLE void setGroup(const QVariantList& list, const QString& name);
    Q_INVOKABLE void applyLoadout(const QString& loadoutId);
    Q_INVOKABLE void saveLoadout(const QString& name);
    Q_INVOKABLE void removeLoadout(const QString& loadoutId);
    // False when nothing was put back: no such change, or the game is open.
    // By value: undoing makes the lists anew, and the id may come out of one of them.
    Q_INVOKABLE bool undo(QString changeId);
    Q_INVOKABLE QObject* find(const QString& name) const;
    Q_INVOKABLE QObject* byId(const QString& fileId) const;
    // The mods a mod needs ("needs") or the ones that need it ("neededBy"): [{ fileId, name, enabled }].
    Q_INVOKABLE QVariantList related(QObject* item, const QString& which) const;
    // Copies files somebody dropped on the page into the folder of `kind`. Returns how many were taken;
    // the ones that are not that kind of file are left alone. History can undo it.
    Q_INVOKABLE int addFiles(const QVariantList& urls, const QString& kind);
    // Whether a dropped file could be content of this kind at all, by its name.
    Q_INVOKABLE static bool accepts(const QString& fileName, const QString& kind);
    // Resource packs: selects one in the game (or takes it out), and moves a selected one to another
    // place in the order the game applies them. Both rewrite one line of options.txt and nothing else.
    Q_INVOKABLE void setInUse(QObject* item, bool on);
    Q_INVOKABLE void moveInOrder(QObject* item, int to);
    // Looks for newer versions now, whatever the last look said, and installs the ones asked
    // for as one run in the queue. Without a list, every update that is not held or skipped.
    // Both go through the updates backend, which every other count reads too.
    Q_INVOKABLE void check();
    Q_INVOKABLE void update(const QVariantList& list);
    Q_INVOKABLE void updateAll();
    // Holding a file at the version it has, with a reason a person can read later, and letting it go.
    // Skipping only the newer version on offer now. History can undo each of them.
    Q_INVOKABLE void hold(const QVariantList& list, const QString& reason);
    Q_INVOKABLE void release(const QVariantList& list);
    Q_INVOKABLE void skipVersion(QObject* item);
    // Takes the newer version of one file even when it is skipped or the pack sets it.
    Q_INVOKABLE void updateNow(QObject* item);
    Q_INVOKABLE void unskipVersion(QObject* item);
    // The key the updates backend knows a file's project by, or "" for a file no site tracks.
    Q_INVOKABLE QString updateKey(QObject* item) const;
    // The file of a project, by that key; null when no file here is of it.
    Q_INVOKABLE QObject* byUpdateKey(const QString& key) const;
    // The file in its folder, selected where the system can do that.
    Q_INVOKABLE void reveal(QObject* item);
    // The versions the site has of a file, the ones for this game first and each lot newest first:
    // [{ id, version, gameVersion, loader, channel, date, compatible, current, latest }]
    // The site is asked the first time, so the list is empty until versionsState is "ready".
    Q_INVOKABLE QVariantList versionsFor(QObject* item);
    // Holds a file at one of those versions, by its id, fetching it when it is not the one installed.
    // Update all and every other update skip a pinned file until it is unpinned.
    Q_INVOKABLE void pinTo(QObject* item, const QString& buildId);
    Q_INVOKABLE void unpin(const QVariantList& list);
    Q_INVOKABLE bool rollback(QObject* item, bool quiet = false);
    // The newest set saved before a moment, or null.
    Q_INVOKABLE QVariant lastGoodBefore(double when) const;
    // What going back to a set would change now: [{ key, fileId, name, kind, from, to, back, said }], kind: version, on, off
    // for mods and "setting" for the rest, see PlaySetup::Line. `back` says whether Portal can do it, `said` what
    // happened since ("Sodium 0.6.1 to 0.6.2").
    Q_INVOKABLE QVariantList snapshotDiff(const QVariant& snapshot) const;
    // Goes back to a set, or puts back one of its lines by `key`, and returns how much it changed. History can undo it.
    Q_INVOKABLE int restoreSnapshot(const QString& snapshotId, const QString& only = {});
    // Settings are put back through these, so the settings page shows it.
    void setSettings(InstanceSettings* settings) { m_settings = settings; }
    // Reads the settings files again, for what changed since a set.
    void lookAgain() { loadGoodSets(); }
    bool looking() const { return m_goodReading; }
    // Whether the last good game before `when` had no boost, or another Portal. Nothing when that is not known.
    bool boostNewSince(double when) const;

#ifdef LAUNCHER_UI_DRIVER
    // Hooks for scripted runs, which cannot start the game: { what: "captureGood", when } saves the
    // mods as they are now as a set, the way a clean exit at that moment would have.
    Q_INVOKABLE void lab(const QVariantMap& command);
#endif

    // The same as lastGoodBefore and snapshotDiff, for the health checks.
    std::optional<GoodSets::Set> goodSetBefore(double when) const;
    QList<GoodSets::Step> stepsTo(const QString& snapshotId) const;

    // Release notes as plain words: one site writes them in Markdown, the other in HTML.
    static QString plainNotes(const QString& notes);
    // The parts of the loading that do not need the launcher, for tests.
    static QString loaderMismatch(const QSet<ModLoaderType>& fileLoaders, const QSet<ModLoaderType>& instanceLoaders);
    // The loaders a mod may be built for to run on this loader.
    static QSet<ModLoaderType> supportedLoaders(const QString& loader, const QString& game);

   signals:
    void instanceChanged();
    void loadingChanged();
    void itemsChanged();
    void countsChanged();
    void enabledCountChanged();
    void updateCountChanged();
    void updatingChanged();
    void checkingChanged();
    void groupsChanged();
    void loadoutsChanged();
    void historyChanged();
    // Files were added or removed.
    void changed();
    // The names of the files have been read, so the order a sort gives is now the final one.
    void settled();
    void snapshotsChanged();
    void versionsChanged();
    void factsChanged();
    void troubleCountChanged();
    // Something the person should hear about, in plain words.
    void notice(const QString& kind, const QString& title, const QString& detail);
    // A file went and another of the same project took its place (an update swapped it): what was said
    // of the one goes for the other. Sent before the list changes.
    void replaced(const QString& fromFileId, const QString& toFileId);

   private:
    struct Change {
        QString id;
        double when = 0;
        QString title;
        QString detail;
        // Says what it could not put back. The entry stays then, and trying again goes on with the rest.
        std::function<QStringList()> undo;
        // Putting it back changes the game's files.
        bool files = true;
    };

    MinecraftInstance* minecraft() const;
    ResourceFolderModel* modelFor(const QString& kind) const;
    ::Updates::WentOut leaving(ContentItem* item) const;
    QList<ResourceFolderModel*> models() const;
    void attach();
    void detach(bool now = false);
    void scheduleSync();
    // Something about these rows of one folder changed, and nothing came or went.
    void touchRows(const QString& kind, int first, int last);
    void sync();
    void syncRows(const QHash<QString, QSet<int>>& dirty);
    void finishLoading();
    void recount();
    void refreshLoadouts();
    void refreshHistory();
    void record(const QString& title, const QString& detail, std::function<QStringList()> undo, bool files = true);
    // Something Portal keeps for itself, such as a pin: that can always be taken back.
    void recordChoice(const QString& title, const QString& detail, const std::function<void()>& undo);
    QList<ContentItem*> itemsFrom(const QVariantList& list) const;
    QHash<QString, int> rowsOf(ResourceFolderModel* model) const;
    bool refuseWhileRunning();
    // Returns the ones that are not as asked afterwards: another program has them open, or they are gone.
    QStringList switchFiles(const QStringList& keys, bool enable);
    QStringList namesOf(const QStringList& keys) const;
    void loadGoodSets();
    // What the game would be played with now; not known until the files were read.
    PlaySetup::Setup setupNow() const;
    QList<PlaySetup::Line> linesTo(const GoodSets::Set& then) const;
    // Puts back what is not a mod. Appends how to undo each to `undo`, and what could not be done to `failed`.
    int putBackSetup(const GoodSets::Set& then, const QString& only, QList<std::function<QStringList()>>& undo, QStringList& failed);
    void loadVersions(ContentItem* item, int lookup = 0);
    void storePins();
    void applyOffers();
    QVariantList versionRows() const;
    void probeIcons();
    void probeRemoteIcons();
    void probeAuthors();
    // Asks Modrinth which project each file with no record is, by its bytes (InstanceContentLookup.cpp).
    void probeProjects();
    void relink();
    void loadSurroundings();
    void writeOrder(const QStringList& files, const QString& title);
    ContentItem::Data read(const QString& kind, int row, ResourceFolderModel* model, const QString& loaderName, const QSet<ModLoaderType>& loaders) const;

    QPointer<InstanceItem> m_item;
    QList<QMetaObject::Connection> m_links;
    QList<ContentItem*> m_all;
    QHash<QString, ContentItem*> m_byKey;
    QSet<QString> m_gone;
    QVariantList m_itemsVariant;
    QVariantMap m_counts;
    int m_enabledCount = 0;
    int m_updateCount = 0;
    int m_heldCount = 0;
    QVariantList m_updatable;
    bool m_loading = true;
    bool m_updating = false;
    bool m_checking = false;
    double m_checkedAt = 0;
    bool m_updated = false;
    QStringList m_groups;
    QVariantList m_loadouts;
    QString m_activeLoadout;
    QList<Change> m_history;
    QList<Change> m_snapshotHistory;
    int m_serial = 0;
    QTimer m_syncTimer;
    QTimer m_loadTimer;
    // Rows that changed in place since the last pass, by kind. A change in the set of files makes the next pass read everything.
    QHash<QString, QSet<int>> m_dirty;
    bool m_everything = true;
    // The files and which are on, as one number, when the updates backend was last told about them.
    size_t m_filesTold = 0;
    // A name was read from a file since the views last put the rows in order.
    bool m_namesMoved = false;
    // Whether the logo a file names is really inside it. Mods that name a logo they do not ship are common,
    // so every claim is checked once, off the GUI thread, before the page is asked to draw it.
    QHash<QString, bool> m_icons;
    QSet<QString> m_probing;
    QHash<QString, QUrl> m_remoteIcons;
    QSet<QString> m_iconRequests;
    QHash<QString, QString> m_packAuthors;
    QSet<QString> m_authorProbing;
    // Files with no record, by path: the Modrinth project their bytes are of, and those asked about already
    // (by path, size and time, so a file replaced under the same name is asked about again).
    QHash<QString, QString> m_lookedUp;
    QSet<QString> m_projectAsked;
    // What the updates backend has for this instance: project key -> newer version, and the keys a run is working on.
    QHash<QString, QString> m_offerVersions;
    QSet<QString> m_running;
    // Update history read from the launcher's snapshots, by file name.
    QHash<QString, QPair<QString, double>> m_before;
    Pins m_pins;
    // The versions of the one file last asked about, and the fetch that brings them.
    std::unique_ptr<VersionChoice> m_versions;
    QString m_versionsState;
    int m_versionsSerial = 0;
    // The sets saved at clean exits, newest first, and the files each still holds.
    QList<GoodSets::Set> m_goodSets;
    QHash<QString, QSet<QString>> m_goodKept;
    QHash<QString, QSet<QString>> m_goodConfig;
    PlaySetup::Setup m_setupNow;
    bool m_goodReading = false;
    QPointer<InstanceSettings> m_settings;
    int m_goodGeneration = 0;
    // What the pack brought, the resource packs the game has selected (in its order) and the shader in use:
    // read off the GUI thread when the instance is bound, and again after the game was open.
    ContentFacts::PackFiles m_pack;
    // The site the pack is from, as rows name their source.
    QString m_packSource;
    QStringList m_order;
    bool m_orderKnown = false;
    QString m_shader;
    int m_surroundings = 0;
    int m_troubleCount = 0;
};

// A filtered, sorted view of one kind of content, for a ListView to show. It
// is a model of its own: a filter or a sort moves, adds and drops rows, and
// the rows that stay keep their delegates. Each row's `modelData` is the
// ContentItem, which announces its own changes.
class InstanceContentView : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY kindChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY sortChanged)
    // Rows under headings: "" for none, or "origin" (from the pack, added by you), "source" (the site
    // it came from), "enabled" or "group" (the tags). Each row then carries its heading in the role `section`.
    Q_PROPERTY(QString groupBy READ groupBy WRITE setGroupBy NOTIFY groupByChanged)
    // The headings shown, in order: [{ key, count }].
    Q_PROPERTY(QVariantList sections READ sections NOTIFY sectionsChanged)
    // True when some files of this kind came with the pack and some were added later. Only then is
    // "added by you" worth a mark on a row; when every row would carry it, it says nothing.
    Q_PROPERTY(bool originVaries READ originVaries NOTIFY originVariesChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int matchCount READ count NOTIFY countChanged)
    Q_PROPERTY(QVariantMap filterCounts READ filterCounts NOTIFY filterCountsChanged)

   public:
    enum Roles { ItemRole = Qt::UserRole + 1, SectionRole };

    struct Entry {
        QString name, author, fileName, group;
        double size = 0;
        double added = 0;
        bool enabled = true;
        bool hasUpdate = false;
        QString description;
        QString source;  // modrinth, curseforge or empty
        QString origin;  // pack, added or empty
        bool trouble = false;
        double updated = 0;
        int order = -1;
    };
    struct Query {
        QString filter = QStringLiteral("all");
        QString search;
        QString sort = QStringLiteral("name");
        QString groupBy;
    };
    struct Result {
        QList<int> order;  // indexes into the entries, in the order to show them
        int all = 0;
        int enabled = 0;
        int disabled = 0;
        int updates = 0;
        int trouble = 0;
        // The heading of each row in `order`, and the headings with how many rows each has. Empty without grouping.
        QStringList heads;
        QList<QPair<QString, int>> sections;
    };
    // The heading a row goes under for a way of grouping, and where that heading sorts.
    static QString sectionOf(const Entry& entry, const QString& groupBy);
    static int sectionRank(const QString& groupBy, const QString& section);
    // Names the way people sort them: case is ignored and numbers count as numbers. -1, 0 or 1.
    static int naturalCompare(const QString& a, const QString& b);
    // The whole filter and sort, on plain values.
    static Result arrange(const QList<Entry>& entries, const Query& query);
    // The steps that turn the rows shown into the rows wanted, as plain
    // numbers: `removals` are positions in `shown` to drop, from the back; then
    // what is left is put in the order `kept` says (positions in the list as it
    // stands after the removals); then `inserts` give, front to back, the
    // position in `wanted` of each row that is new.
    struct Plan {
        QList<int> removals;
        QList<int> kept;
        QList<int> inserts;
    };
    static Plan plan(const QList<quintptr>& shown, const QList<quintptr>& wanted);

    explicit InstanceContentView(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_rows.size()); }
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(m_rows.size()); }
    Q_INVOKABLE QObject* itemAt(int row) const;

    QObject* source() const;
    void setSource(QObject* source);
    QString kind() const { return m_kind; }
    void setKind(const QString& kind);
    QString filter() const { return m_query.filter; }
    void setFilter(const QString& filter);
    QString search() const { return m_query.search; }
    void setSearch(const QString& search);
    // the model's own sort(column, order) stays in sight next to the property
    using QAbstractListModel::sort;
    QString sort() const { return m_query.sort; }
    void setSort(const QString& sort);
    QString groupBy() const { return m_query.groupBy; }
    void setGroupBy(const QString& groupBy);
    QVariantList sections() const { return m_sections; }
    bool originVaries() const { return m_originVaries; }
    QVariantMap filterCounts() const { return m_counts; }
    // The row a file is on, or -1.
    Q_INVOKABLE int rowOf(QObject* item) const;

   signals:
    void sourceChanged();
    void kindChanged();
    void filterChanged();
    void searchChanged();
    void sortChanged();
    void groupByChanged();
    void sectionsChanged();
    void originVariesChanged();
    void countChanged();
    // The rows were reshuffled, added to or cut: whatever the page remembers by position is stale.
    void arranged();
    void filterCountsChanged();

   private:
    void schedule();
    void rebuild();
    void recount();

    QPointer<InstanceContent> m_source;
    QString m_kind = QStringLiteral("mod");
    Query m_query;
    QList<ContentItem*> m_rows;
    QStringList m_heads;
    QVariantList m_sections;
    bool m_originVaries = false;
    QVariantMap m_counts;
    QTimer m_timer;
};

}  // namespace Portal
