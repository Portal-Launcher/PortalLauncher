// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>
#include <optional>

#include "portalaccount/Keeper.h"

namespace Portal {

class App;
class InstanceItem;
class Library;
class Window;

// Worlds friends keep going together, for the pages: what the card of each says, and what can be pressed on it. The
// rules and the work are the Keeper's; this starts the game for it, and says to the player what it found out.
class SharedWorlds : public QObject {
    Q_OBJECT
    // The service knows shared worlds, and the player is signed in.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // Which there are. Only told when one comes or goes, so the cards of the others stay as they are.
    Q_PROPERTY(QStringList ids READ ids NOTIFY idsChanged)
    // Read it before world(): what that returns is new each time this is.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // This player's own Google Drive: { offered, state: none|connecting|connected|lost, address, problem, worlds, bytes,
    // leaving, resting, only, uploading }. worlds, bytes and leaving are about what this PC put there.
    // resting: worlds that ended and still lie in a Google Drive, also after it was disconnected: [{ id, name, game,
    // until, bytes, address, connected, getting, wanted, older, before, offered, have, empty, here, progress, left,
    // problem }], the one that goes first first. wanted: asked for and not here yet, so it isn't deleted on its day. older:
    // when the save they have back is from, when the newer ones are gone; else 0. before: from when the save is that can be
    // had while the newest doesn't come, -1 when that isn't known, else 0; offered: getBefore() gets it. have: the same of
    // the older save they have already, while the newest is still there. empty: nothing of it is left. here: a complete copy
    // is in Portal's own folder on this PC, and nowhere else.
    // only: what was in the way of deleting it all, as its newest save isn't on this PC: [{ id, name, bytes }].
    // uploading: the names of the worlds that go up right now.
    Q_PROPERTY(QVariantMap drive READ drive NOTIFY driveChanged)

   public:
    static SharedWorlds* of(Window* window);
    // Whether there is a Google Drive to connect: this build can, and the service has shared worlds.
    static bool driveOffered();
    // Whether a world that ended can still be had back.
    static bool anyEnded();
    // Whether this folder among an instance's worlds is a shared one that is out to this PC.
    static bool isOut(const QString& instanceId, const QString& folder);
    // Shared worlds in this instance whose newest evening is nowhere else, by name: deleting it would lose that.
    static QStringList onlyIn(const QString& instanceId);

    bool available() const;
    QStringList ids() const { return m_ids; }
    int revision() const { return m_revision; }
    QVariantMap drive() const { return m_drive; }

    Q_INVOKABLE QVariantMap world(const QString& id) const;
    Q_INVOKABLE QStringList inInstance(const QString& instanceId) const;
    // Their folders among Minecraft's worlds, while they are there.
    Q_INVOKABLE QStringList foldersIn(const QString& instanceId) const;
    // The same, with every name those folders had: while a world is kept with friends, backups under them are not of a
    // deleted world.
    Q_INVOKABLE static QStringList formerFolders(const QString& instanceId);
    // Everybody it could be: [{ id, name, uuid, may: ""|"play"|"carry", agreed }], those who are in it first.
    Q_INVOKABLE QVariantList friendsFor(const QString& id) const;

    // people: [{ id, carries }]. Says under which ID, or nothing when it said already why it can't be.
    Q_INVOKABLE QString share(const QString& instanceId, const QString& folder, const QString& name, const QVariantList& people);
    // Not after all, while it isn't through yet.
    Q_INVOKABLE void unshare(const QString& id);
    Q_INVOKABLE void let(const QString& id, const QString& who, bool carries);
    Q_INVOKABLE void unlet(const QString& id, const QString& who);
    Q_INVOKABLE void agree(const QString& id, bool yes, bool carries);
    Q_INVOKABLE void end(const QString& id);

    Q_INVOKABLE void play(const QString& id);
    // The owner, although Portal can't see whether somebody else plays it.
    Q_INVOKABLE void playUnseen(const QString& id);
    // The owner, with the instance as it is.
    Q_INVOKABLE void playAsIs(const QString& id);
    // Gets the very mods the world has into an instance for it.
    Q_INVOKABLE void getMods(const QString& id);
    Q_INVOKABLE void join(const QString& id);
    Q_INVOKABLE void setPlace(const QString& id, const QString& instanceId);
    // An instance made for it.
    Q_INVOKABLE void makePlace(const QString& id);
    Q_INVOKABLE void goOnWithout(const QString& id);
    // The owner puts back what somebody went on without.
    Q_INVOKABLE void bringBack(const QString& id, int batch);
    // Opens the browser.
    Q_INVOKABLE void connectDrive();
    Q_INVOKABLE void stopConnectingDrive();
    // With `files`, what this PC put there is deleted first, unless something of it is nowhere else: then drive.only says
    // what. Answers with driveLeft.
    Q_INVOKABLE void leaveDrive(bool files);
    // Fetches what drive.only names.
    Q_INVOKABLE void getFirst();
    // The question of placeWanted was closed. `making`: an instance is being made for it, and told() says when it is there.
    Q_INVOKABLE void placeAnswered(const QString& id, bool making);
    // Of drive.resting. Asks with placeWanted when its instance isn't there any more.
    Q_INVOKABLE void getBack(const QString& id);
    // The save before the newest, when that one doesn't come.
    Q_INVOKABLE void getBefore(const QString& id);
    Q_INVOKABLE void stopBack(const QString& id);
    Q_INVOKABLE void dropRest(const QString& id);
    Q_INVOKABLE void useEvening(const QString& id);
    Q_INVOKABLE void leaveEvening(const QString& id);
    Q_INVOKABLE void again(const QString& id);
    Q_INVOKABLE void letGo(const QString& id);
    Q_INVOKABLE void keepAsOwn(const QString& id);
    Q_INVOKABLE void forget(const QString& id);
    // Answers with pastKnown.
    Q_INVOKABLE void askPast(const QString& id);
    Q_INVOKABLE void goBack(const QString& id, const QString& mark);
    // Shows made-up worlds, for scripted runs.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void changed();
    void idsChanged();
    void driveChanged();
    // `gone`: it is disconnected. Otherwise not all of it could be deleted, and nothing else changed.
    void driveLeft(bool gone);
    // A Google Drive has to be connected before this world can be opened.
    void driveWanted(const QString& id);
    // Something that was asked for is done, or why it is not.
    void told(const QString& id, const QString& what, const QString& problem);
    void pastKnown(const QString& id, const QVariantList& evenings);
    // It has to be said in which instance it is played: [{ instanceId, name, loader, fit }]
    void placeWanted(const QString& id, const QVariantList& options);
    // What the world runs is not what the instance has. `scriptsOnly`: the mods are the same.
    void differs(const QString& id, bool scriptsOnly);
    // To stop getting it back was pressed somewhere else than on its row, and there is something to say first.
    void restStopWanted(const QString& id);
    // It was pressed on a notice.
    void showWanted(const QString& id);

   private:
    SharedWorlds(Window* window, Library* library, App* app);
    bool mine() const;
    void follow();
    void tidyNotices();
    void followDrive();
    void followWork(const QList<PortalAccount::Keeper::Shown>& all);
    void start(const QString& world, const QString& instanceId, const QString& folder, bool running);
    void news(const QString& kind, const QString& world, const QString& detail);
    void lookFor(const QString& id, const PortalAccount::WorldNeeds& needs, bool make);
    std::function<void(const QString&)> teller(const QString& id, const QString& what);
    QString nameOf(const QString& id) const;
    QVariantMap mapOf(const PortalAccount::Keeper::Shown& one) const;
    std::optional<PortalAccount::Keeper::Rest> restOf(const QString& id) const;
    void askPlace(const QString& id, const QVariantMap& game);
    void askNext();
    // No instance was made for the one that was asked for, so the next one is.
    std::function<void()> passer(const QString& id);

    QPointer<Window> m_window;
    Library* m_library;
    App* m_app;
    QStringList m_ids;
    int m_revision = 0;
    QVariantMap m_drive;
    bool m_leavingDrive = false;
    // Worlds that getFirst() still has to ask a place for, the one it asks for now, and whether an instance is made for it.
    QStringList m_toAsk;
    QString m_asking;
    bool m_making = false;
    bool m_tidied = false;
    // What each world runs, from the last time it was not what is here.
    QHash<QString, PortalAccount::WorldNeeds> m_needs;
    // Rows on the list of running work, by world: "keep" while an evening is put away, "give" while it travels.
    struct Row {
        QString at;
        double progress = -1;
        QString world;
    };
    QHash<QString, Row> m_rows;
    // The player said to stop everything and quit, so an upload isn't on the list any more. It would never let them go.
    bool m_quitting = false;
    // Those that are on this PC again since the list of running work was last looked through.
    QSet<QString> m_cameBack;
    QPointer<InstanceItem> m_started;
    QMetaObject::Connection m_startWatch;
    QVariantMap m_lab;
};

}  // namespace Portal
