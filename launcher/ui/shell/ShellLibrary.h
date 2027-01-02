// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QFuture>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <optional>

#include "ShellCovers.h"
#include "ShellListed.h"
#include "ShellStore.h"
#include "playflow/PlayRun.h"
#include "playflow/SetAside.h"
#include "tasks/Task.h"

class SettingsObject;
class BaseInstance;

namespace Portal {

class InstanceItem;
class PackArt;

// The library as the interface sees it: every instance, the groups they are
// in, and the things you can do to them. Wraps InstanceList; owns nothing
// but the InstanceItem objects.
class Library : public ItemSource {
    Q_OBJECT
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    Q_PROPERTY(QVariantList pinned READ pinned NOTIFY changed)
    Q_PROPERTY(QVariantList running READ running NOTIFY runningChanged)
    // The instances with an update waiting. Worked out here: walking a big library from the
    // interface every time something changes is what made a delete stutter.
    Q_PROPERTY(QVariantList updates READ updates NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int totalPlaytime READ totalPlaytime NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool creating READ creating NOTIFY creatingChanged)
    // How far the instance being made is: between 0 and 1, and the step it is at in words.
    Q_PROPERTY(double createProgress READ createProgress NOTIFY createProgressChanged)
    Q_PROPERTY(QString createStage READ createStage NOTIFY createProgressChanged)
    // False while the instances are still coming in after the window opened. Until it is
    // true an empty library only means "not read yet".
    Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)
    // The folder new instances go into, while it is not there (its drive is not connected). Empty while it is.
    Q_PROPERTY(QString missingFolder READ missingFolder NOTIFY missingFolderChanged)
    Q_PROPERTY(bool lookingForFolder READ lookingForFolder NOTIFY missingFolderChanged)
    // What count will come to once loaded, or -1 while that is not known yet.
    Q_PROPERTY(int expected READ expected NOTIFY changed)
    // Goes up when the colours of an icon have been worked out, so a preview made with posterFor can be made again.
    Q_PROPERTY(int looks READ looks NOTIFY looksChanged)
    // Scripted runs only: false makes the stand-in recycle bin refuse, to see what the window does then.
    Q_PROPERTY(bool trashWorks READ trashWorks WRITE setTrashWorks NOTIFY trashWorksChanged)
    // True while the sizes on disk are being measured (they are only measured when something asks).
    Q_PROPERTY(bool measuringSizes READ measuringSizes NOTIFY sizesChanged)
    // Said on Play before it is pressed when the default account cannot play: { what, word, title,
    // detail, fix, fixLabel, accountId }, or empty while it can.
    Q_PROPERTY(QVariantMap playBlock READ playBlock NOTIFY playBlockChanged)

   public:
    explicit Library(Store* store, QObject* parent = nullptr);
    ~Library() override;

    Store* store() const { return m_store; }

    QVariantList all() const;
    QVariantList groups() const override;
    QVariantList pinned() const;
    QVariantList running() const;
    QVariantList updates() const;
    int count() const { return static_cast<int>(m_items.size()); }
    int totalPlaytime() const;
    int revision() const { return m_revision; }
    bool creating() const { return m_creating; }
    double createProgress() const { return m_createProgress; }
    QString createStage() const { return m_createStage; }
    bool loaded() const;
    QString missingFolder() const;
    bool lookingForFolder() const { return m_lookingForFolder; }
    int expected() const;
    int looks() const { return m_looks; }
    bool trashWorks() const;
    void setTrashWorks(bool works);

    const QList<InstanceItem*>& instances() const { return m_items; }
    InstanceItem* itemFor(const QString& id) const { return m_byId.value(id); }

    // ItemSource
    QList<Listed*> items() const override;
    const CoverPicker& covers() const override { return m_covers; }
    Q_INVOKABLE void wantSizes() override;

    bool measuringSizes() const { return m_measuring; }
    double sizeOf(const QString& id) const { return m_sizes.value(id, -1); }

    // Default cover art.
    QStringList artNames() const { return m_artNames; }
    QUrl artUrl(const QString& name) const;
    QColor artColor(const QString& art) const { return m_artColors.value(art); }
    bool screenshotCovers() const;

    // What an icon is like, for the cover that is composed from it: its own size in pixels and the
    // colours it is made of. Drawing an icon to find out can take a while, so it is done on another
    // thread the first time a card asks and written down; until the answer is in, the facts are empty.
    struct IconFacts {
        int native = 0;
        QList<QColor> swatches;
    };
    const IconFacts& iconFacts(const QString& key);
    PackArt* packArt() const { return m_packArt; }

    // An instance has just read its version, loader or mod count; the view is told once things settle.
    void detailsArrived();

    // The flat colour behind a default cover that has not loaded yet; transparent for any other url.
    Q_INVOKABLE QColor coverColorFor(const QUrl& cover) const;
    // The picture and flat colour a new instance with this name would start with.
    Q_INVOKABLE QUrl defaultCoverFor(const QString& name) const;
    Q_INVOKABLE QColor defaultCoverColorFor(const QString& name) const;
    // The composed cover an instance with this name and icon gets while it has no picture:
    // { ground, accent, plate, iconNative }. `icon` is an icon's address or its key.
    Q_INVOKABLE QVariantMap posterFor(const QString& name, const QString& icon);
    // Small choices about how the library and the instance page look (a density, a way of grouping),
    // kept with the rest of what the interface remembers.
    Q_INVOKABLE QVariant pref(const QString& key, const QVariant& fallback = QVariant()) const;
    Q_INVOKABLE void setPref(const QString& key, const QVariant& value);
    // Portal asks one thing an evening, and nothing while a game runs. Whoever wants to ask looks here first and says when
    // they did; the same one may go on with its question. An evening ends at five in the morning.
    Q_INVOKABLE bool mayAsk(const QString& what) const;
    Q_INVOKABLE void asked(const QString& what);
    Q_INVOKABLE QObject* byId(const QString& id) const;
    // The instance played most recently, or the first one when none has been played.
    Q_INVOKABLE QObject* lastPlayedItem() const;
    // target: optional { server, world, offline, accountId, offlineName }
    Q_INVOKABLE void launch(QObject* instance, const QVariantMap& target = QVariantMap());
    // The start that the sandbox stopped, once more and without it.
    void launchWithoutSandbox(InstanceItem* item);
    Q_INVOKABLE void stop(QObject* instance);
    // Saves the world and lets the game stand still without its memory until Play is pressed again.
    Q_INVOKABLE void setAside(QObject* instance);
    // Lets a running game save and close, waits for updates that wait for that, and starts it again with the same account,
    // in the same world or on the same server where Minecraft can be started right into it.
    Q_INVOKABLE void restart(QObject* instance);
    // What a Play button does: starts it, or stops it while it is starting or running. The press that
    // started it, doubled or held down, does not also stop it.
    Q_INVOKABLE void press(QObject* instance);
    // Fetches everything the instance needs to start (the game, its libraries, its assets, the loader)
    // now, so the first launch does not wait for it. The instance says how far along it is.
    Q_INVOKABLE void downloadGameFiles(QObject* instance);
    // The same, but every file that is already there is read and compared first, and fetched again
    // when it is not what it should be.
    Q_INVOKABLE void repairGameFiles(QObject* instance);
    Q_INVOKABLE void togglePinned(QObject* instance);
    // To the recycle bin, so it can be undone. When the bin will not take it nothing
    // is deleted: `removeBlocked` asks the person, and removeForGood is the answer.
    // One with worlds or favorite screenshots the player would miss is asked about first: `muchInside`, answered with
    // removeSure().
    Q_INVOKABLE void remove(QObject* instance);
    Q_INVOKABLE void removeSure(const QStringList& ids);
    // For a window that asks anyway: `lookedInside` says what the instance holds.
    Q_INVOKABLE void lookInside(const QString& instanceId);
    // Deletes for good. Only for after the person has been asked.
    Q_INVOKABLE void removeForGood(QObject* instance);
    // After `worldsAtStake`: the player knows what is lost with it.
    Q_INVOKABLE void removeAnyway(const QString& instanceId, bool forGood);
    // Brings back what one removal took: the number `removed` and `leftLibrary` gave it, or the newest one
    // when there is none. False when that has been undone already.
    Q_INVOKABLE bool undoRemove(int removal = 0);
    // Scripted runs never start the game; this is what the last request to start it asked for.
    Q_INVOKABLE QVariantMap lastLaunch() const { return m_scriptedLaunch; }
    // Scripted runs only: puts an instance through the states of a launch (preparing, stage,
    // running, failed, cancelled, closed) the way a real one would, without starting anything.
    Q_INVOKABLE void stageLaunch(QObject* instance, const QString& state, double progress = 0, const QString& stage = QString());
    Q_INVOKABLE void setGroup(QObject* instance, const QString& group);
    // The same for many at once. A removal of many is one trip to the recycle bin: one
    // message when it is over, and one undoRemove brings them all back.
    Q_INVOKABLE void setGroupMany(const QVariantList& instances, const QString& group);
    Q_INVOKABLE void setPinnedMany(const QVariantList& instances, bool pinned);
    Q_INVOKABLE void removeMany(const QVariantList& instances);
    // Moves a group to place `to` among the groups as they are shown. Ungrouped stays last.
    Q_INVOKABLE void moveGroup(const QString& group, int to);
    Q_INVOKABLE void rename(QObject* instance, const QString& name);
    Q_INVOKABLE void setIcon(QObject* instance, const QUrl& icon);
    Q_INVOKABLE void setCover(QObject* instance, const QUrl& cover);
    // What the copy task does not know about: a copy gets the cover the player chose for the instance it was made from.
    void finishCopy(const QString& fromId, InstanceItem* made);
    Q_INVOKABLE void setCollapsed(const QString& group, bool collapsed);
    Q_INVOKABLE void setGroupStyle(const QString& group, const QString& icon, const QString& color);
    Q_INVOKABLE void renameGroup(const QString& from, const QString& to);
    Q_INVOKABLE void deleteGroup(const QString& group);
    Q_INVOKABLE void openFolder(QObject* instance);
    // spec: { name, mcVersion, loader, loaderVersion, icon, group }. Runs in
    // the background; `creating` is true until it ends in `created` or `createFailed`.
    // What the dialog's advanced part adds:
    //   memoryMb   the most memory the game may take, 0 to follow the launcher's setting
    //   from       "instance" to start as a copy of `sourceId` (copyWorlds says whether its
    //              worlds come along), or "file" to start from the pack or exported instance
    //              at `file`. The game version and loader then come from the source.
    Q_INVOKABLE void create(const QVariantMap& spec);
    // Stops it, and `createFailed` says so once it has. False when the step it is at has to finish first.
    Q_INVOKABLE bool cancelCreate();
    // Looks whether missingFolder is there again, and says so when it is not.
    Q_INVOKABLE void lookForFolder();

    // Play (ShellPlay.cpp). The answer to a question a start asked through launchAsked, by the
    // key of the choice; "cancel" when the window closed it unanswered.
    Q_INVOKABLE void answerLaunch(const QString& questionId, const QString& choice);
    // Scripted runs only: asks the question a start would ask (packUpdate, unverified, memory,
    // chooseAccount, java, signIn, signInAgain, running, stopGame) in its real words.
    Q_INVOKABLE void stageAsk(QObject* instance, const QString& what);
    QVariantMap playBlock() const;
    // A pack being made into an instance brings files neither site checked: asks in the window
    // (the same question Play uses) and waits for the answer. True when the person said to put them in.
    bool askToTrustFiles(const QString& packName, const QStringList& files);
    // The same for a pack from GitHub: the websites it downloads from that no pack is meant to, and its unchecked files.
    bool askAboutGitHub(const QString& packName, const QStringList& places, const QStringList& files);
    // The same for a pack somebody shares, with what it asks for.
    bool askAboutPack(const QString& packName, const ModrinthShared::PackQuestion& question);

    // quiet: started by Portal itself (after creating an instance), so it says nothing unless it fails or finishes.
    void fetchGameFiles(InstanceItem* item, bool repair, bool quiet = false);
    // A launch fetches what is missing itself: the files being fetched ahead of it stop first.
    void stopFetching(InstanceItem* item);

    // InstanceItem tells us when it starts or stops being busy.
    void activityChangedFor(InstanceItem* item);

   signals:
    void changed();
    void runningChanged();
    void creatingChanged();
    void createProgressChanged();
    void created(QObject* instance);
    void createFailed(const QString& reason);
    // `removal` is what undoRemove takes to bring it back, or 0 when it is gone for good.
    void removed(const QString& name, int removal);
    // It is on its way out: whoever still writes to it stops now.
    void leaving(const QString& instanceId);
    // The same, with the id, for whoever asked for a removal and waits to hear how it went.
    void leftLibrary(const QString& instanceId, const QString& name, int removal);
    // It holds the only copy of the newest evening in these worlds friends keep going together, so nothing was done yet.
    // removeAnyway() is the answer to it.
    void worldsAtStake(const QString& instanceId, const QString& name, const QStringList& worlds, bool forGood);
    // Nothing was done yet: `said` is what is in them, in a sentence.
    void muchInside(const QStringList& ids, const QString& name, const QString& said);
    // `said` is empty when there is nothing to miss.
    void lookedInside(const QString& instanceId, const QString& said);
    // The recycle bin would not take the instance, so it is still there.
    void removeBlocked(const QString& instanceId, const QString& name);
    void removeFailed(const QString& name);
    // The recycle bin did not give the instance back.
    void undoFailed(const QString& name);
    // A pack update changed files the player had changed too. Theirs were copied to `folder` first.
    void settingsKept(const QString& name, const QString& folder, int carried);
    void loadedChanged();
    void missingFolderChanged();
    void looksChanged();
    void trashWorksChanged();
    void sizesChanged();
    // An instance is about to start.
    void launchStarting();
    void playBlockChanged();
    // A start has something to ask or say: { id, what, title, detail, items, choices, blocked,
    // instanceId, instanceName, accountId }. The window answers with answerLaunch.
    void launchAsked(const QVariantMap& question);
    void launchQuestionClosed(const QString& id);
    // "Update and play" was chosen: the window runs the pack's update, then starts the game.
    // 	arget is everything Play was given and chose on the way, for the start after the update.
    void packUpdateForPlay(const QString& instanceId, const QString& projectKey, const QVariantMap& target);

   private:
    struct Leaving;
    void rebuild();
    void rowsArrived();
    void takeAway(InstanceItem* item, bool forGood, int batch = 0);
    void askFirst(const QList<InstanceItem*>& items);
    QStringList groupOrder() const;
    void leavingDone(const Leaving& job, bool ok, const QString& trashPath, const QList<QPair<QString, QString>>& shortcuts);
    void touch();
    void touchSoon();
    void announce();
    // How long to wait before the next announcement, at least `least` ms.
    int breather(int least) const;
    // Starts what create() was asked for. Says why when it cannot, or nothing once it is under way.
    QString begin(const QVariantMap& spec);
    void finishCreating();
    void applyAfterCreate(InstanceItem* item);
    InstanceItem* cast(QObject* object) const;
    void watchAccounts();
    void refreshPlayBlock();
    void askToStop(InstanceItem* item);
    void askStillOpen(InstanceItem* item);
    void stopAnswered(InstanceItem* item, const QString& answer);
    void closeGame(InstanceItem* item, bool again);
    bool canSetAside(InstanceItem* item) const;
    void wentAside(const QString& id, const std::optional<PlayFlow::AsideGame>& game);
    bool wakeGame(InstanceItem* item, bool show);
    void asideEnded(InstanceItem* item);
    void wakeAll();
    void leaveNoneAside();
#ifdef LAUNCHER_UI_DRIVER
    bool realLaunchAllowed(InstanceItem* item, bool offline) const;
#endif

   public:
    // What Play is started with again once the pack update it waited for is in: the same target, the
    // account chosen on the way, and nothing that would offer the update a second time.
    static QVariantMap playAgainAfterUpdate(const QVariantMap& target, const QString& chosenAccount);

   private:
    Store* m_store;
    QList<InstanceItem*> m_items;
    // `all` as the pages get it, made once per change. A page that walks it (indexOf, a loop)
    // reads the property again for every step, and building a thousand entries each time adds up.
    QVariantList m_all;
    QHash<QString, InstanceItem*> m_byId;
    QHash<QString, QPointer<Task>> m_fetches;
    QStringList m_artNames;
    CoverPicker m_covers;
    QHash<QString, QColor> m_artColors;
    QHash<QString, IconFacts> m_iconFacts;
    QSet<QString> m_iconAsked;
    PackArt* m_packArt;
    // Runs a little after the instances are in: asks about the packs whose answer has gone stale.
    QTimer m_packTimer;
    // What the store knew about instances sent to the recycle bin, newest last,
    // for giving it back on undo.
    struct Trashed {
        QString id;
        QString name;
        QString group;
        QString root;       // where the instance was
        QString trashPath;  // where the recycle bin put it
        QList<QPair<QString, QString>> shortcuts;  // (where it was, where it is in the bin)
        Store::Entry entry;
        // The removal it went with. Several that were removed together share one, and come back together.
        int removal = 0;
    };
    QList<Trashed> m_trashed;
    // Removals of many that are still under way: how many are left, and how many went.
    struct Batch {
        int pending = 0;
        int done = 0;
        QString lastName;
    };
    QHash<int, Batch> m_batches;
    int m_lastRemoval = 0;
    QHash<QString, double> m_sizes;
    bool m_measuring = false;
    QHash<QString, Store::Entry> m_restoring;
    QHash<QString, QString> m_regroup;
    // Instances on their way to the recycle bin (or gone for good). Their rows leave at once;
    // the move itself runs on another thread and the list hears about it afterwards.
    QSet<QString> m_leaving;
    // Their settings are not saved meanwhile. Saving makes the folder, and an instance that had just gone to the bin came
    // back as an empty one.
    QHash<QString, QPointer<SettingsObject>> m_unsaved;
    QSet<QString> m_sureOf;
    // Being looked into before they go; a second press waits for the first.
    QSet<QString> m_lookingInto;
    // While the instances come in after the window opened, the library fills in a few times a second.
    QTimer m_fillTimer;
    QVariantMap m_scriptedLaunch;
    QTimer m_touchTimer;
    QTimer m_detailsTimer;
    int m_revision = 0;
    // What the last `changed` took everybody who listens, in ms.
    int m_changeCostMs = 0;
    int m_looks = 0;
    bool m_creating = false;
    bool m_lookingForFolder = false;
    QPointer<Task> m_creation;
    double m_createProgress = 0;
    QString m_createStage;
    QString m_createdId;
    // What the instance being made gets once it exists.
    int m_createMemoryMb = 0;
    bool m_createFromFile = false;
    // Presses of Play under way, by instance id, and the questions they have open.
    QHash<QString, QPointer<PlayFlow::PlayRun>> m_runs;
    QHash<QString, QString> m_questions;
    // Games that were asked to close, and how each was started last, by instance id.
    QHash<QString, QObject*> m_closing;
    QHash<QString, QVariantMap> m_playedWith;
    // Games that stand still, by instance id.
    QHash<QString, PlayFlow::AsideGame> m_aside;
    QList<QFuture<std::optional<PlayFlow::AsideGame>>> m_goingAside;
    QVariantMap m_playBlock;
    bool askInPlace(const QString& packName, const QString& title, const QString& detail, const QStringList& items, const QString& yes = QString());
    // Questions somebody waits on in place (askToTrustFiles), by id, with what to do with the answer.
    QHash<QString, std::function<void(const QString&)>> m_answers;
    int m_askSerial = 0;
};

}  // namespace Portal
