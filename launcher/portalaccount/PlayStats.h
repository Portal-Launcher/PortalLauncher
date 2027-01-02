// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include <functional>
#include <utility>

#include "People.h"
#include "PcParts.h"
#include "PlaySession.h"

class MinecraftInstance;

namespace PortalAccount {

class Account;
class Later;
class PlayLedger;

// One play session, as the account's statistics take it.
QJsonObject playRecord(const QString& id, qint64 startMs, qint64 endMs, int minutesEastOfUtc, const Game& game, bool crashed);

// A name for a world that says nothing about it: the same world gives the same name every time, and nobody can read
// the folder, the instance or the seed out of it. The seed tells two worlds in folders of the same name apart: on two
// PCs with an instance of the same name, and one made after another was deleted. Without one it is the name launchers
// up to 2.3.0 gave a world.
QString worldKey(const QString& accountId, const QString& instanceId, const QString& folder, const QString& seed = {});

// The statistics files Minecraft wrote for this player in the worlds played since `sinceMs`:
// [{ folder, stats, fresh, advancements, mode, hardcore, seed }], where fresh says the world was made in that time (a
// backup put back in it is not), seed is for its key alone and goes nowhere,
// stats is in the shape Minecraft has written since 1.13 (older files are turned into it), advancements is
// {id: doneAt} for the ones completed, and mode and hardcore come from level.dat. A world with any file that cannot
// be read whole is left out this time: nothing is ever sent half. Reads files: never on the window's thread.
QJsonArray worldsPlayed(const QString& gameRoot, const QString& dashedUuid, qint64 sinceMs);
// What Portal's statistics agent kept of the servers and Realms this player played on since `sinceMs`, from
// <game folder>/.portal/stats/<kind>-<id>.json, in the shape worldsPlayed() gives, with `kind` and (for a public
// name) `host`, and `folder` as "<kind>:<id>". A file for another player, or one that cannot be read whole, is left.
// Both say `reader` 2 for a file from before 1.13, which this launcher reads more of than the one before it (blocks and
// items the game counts by number), and then `achievements`, the ones earned, which have no time.
QJsonArray serversPlayed(const QString& gameRoot, const QString& dashedUuid, qint64 sinceMs);
// A statistics file from before 1.13 ({"stat.mineBlock.minecraft.stone": 12, ...}) in the shape of a newer one
// ({"minecraft:mined": {"minecraft:stone": 12}}), with the numbers up to 1.7.10 counts by named from `ids` (OldStats).
// What has no counterpart is left out.
QJsonObject modernStats(const QJsonObject& flat, const QHash<int, QString>& ids = {});
// What a file of the statistics agent counted, in that same shape: up to 1.12.2 it keeps the game's own old names, in
// `flat`, and those are read as a world's are.
QJsonObject agentStats(const QJsonObject& file);
// The advancements of a player's advancements file that are done, recipes left out: {id: when it was done, in ms},
// the time of its last criterion. Empty with `ok` false when the file is not one.
// Filter before the upload limit so a large modpack cannot crowd out the vanilla tabs.
QJsonObject advancementsDone(const QJsonObject& file, bool* ok = nullptr, bool (*include)(const QString&) = nullptr);

// Play statistics for the person's own look back at their year, and for Portal's admin. A signed-in account starts
// with them on; nothing is noted and nothing is sent once they are switched off. Sessions, what the game counted in
// its worlds, the instances played, feature use and the PC wait on this PC and go with the next round of what can
// wait (see Later and PlayLedger). Nothing is read from disk on the window's thread, and nothing is done per frame:
// the game's log lines are looked at as the console gets them, a few words each.
class PlayStats : public QObject {
    Q_OBJECT
   public:
    static PlayStats* get();
    // For the launcher there is the one get() gives. A test makes its own, on an account of its own.
    PlayStats(Account* account, Later* later);

    // How long a session can be, in milliseconds: a day. A PC that slept with the game open, or a clock that was
    // set, must not turn into a session the service refuses.
    static constexpr qint64 kLongest = 24LL * 60 * 60 * 1000;

    // What is known about a launch once the game is up, from the instance.
    struct Launch {
        QJsonObject source;
        int mods = -1;
        int memoryMb = -1;
        int java = -1;
        // Started held at its window ahead of Play: there was no press of Play to time from.
        bool warm = false;
        // The Minecraft ID the game runs as, no dashes. Its worlds are read only when it is the account's own.
        QString player;
        QString instanceFolder;
        QList<ModRef> modList;
        // The game's process, and whether the statistics agent is in it.
        qint64 pid = -1;
        bool agent = false;
    };

    void started(const QString& instanceId, const Game& game, const QString& gameRoot);
    // What the instance says about the launch. Before or with gameUp().
    void launched(const QString& instanceId, const Launch& launch);
    // How the game's process ended: its exit code, and whether the launcher stopped it or it crashed.
    void exited(const QString& instanceId, int code, bool stoppedByLauncher, bool crashExit);
    // A line of the game's log, as the console shows it.
    void gameLine(const QString& instanceId, const QString& line);
    // It is over. `stoppedAt` is what a start that never came up stopped at (LaunchController::stoppedAt).
    void stopped(const QString& instanceId, bool crashed, const QString& stoppedAt = {});
    // The crash of this instance's last game is being fixed with "Fix it": if its next game runs, the crash was fixed.
    void fixTried(const QString& instanceId);
    // "Help make Portal better": which features are used, what kind of PC it is, and crashes. Asked once during setup
    // and changed in Settings. Until somebody answers, nothing of the kind is kept or sent. It has nothing to do with
    // the player's year (`stats`): either may be on alone. An answer waits on this PC until the service has it: under
    // the account that gave it, or, given before anybody was signed in, for the next account that has not answered.
    // `named`: the words that were answered named the processor and the graphics cards, so the yes is one to them too.
    void answerHelp(bool on, bool named);
    // The names alone, for somebody who said yes before the question spoke of them, or changes only that. Counts only
    // together with a yes to the rest.
    void answerNames(bool on);
    // That answer: true, false, or null while nobody has given one (and while they do not help at all).
    QJsonValue namesAnswer() const;
    // They help, from before the words named any hardware, and have not been asked about it: nothing named is sent.
    bool namesUnasked() const;
    // The answer as far as it is known: true, false, or null when nobody has given one.
    QJsonValue helpAnswer() const;
    // Whether that can be said yet: not for an account whose choices have not been read.
    bool helpKnown() const;
    // Whether there is an answer the service has not taken yet: with no connection, or because it said no.
    bool helpWaiting() const;
    // Sessions that waited to be sent are dropped: the person removed their statistics.
    void forget();
    // The game of this instance is up: downloads and the loader's own start are over, the time played begins.
    void gameUp(const QString& instanceId);
    // A clock that only goes forward and stands still while the PC sleeps, in milliseconds. A test brings its own.
    void setClock(std::function<qint64()> clock) { m_clock = std::move(clock); }
    // The PC's own clock, which anybody may change at any time. A test brings its own.
    void setWall(std::function<qint64()> wall) { m_wall = std::move(wall); }
    // One that only goes forward, also while the PC sleeps. A test brings its own.
    void setPassed(std::function<qint64()> passed) { m_passed = std::move(passed); }
    // A game that is up is written down every few minutes and when the launcher closes. If the launcher or the PC
    // goes down with the game, the next start finds it and keeps it as a session that ended at the last mark.
    void mark();

    // For tests: who is a friend on Portal (by Minecraft ID, no dashes), and whether a host name leads only to
    // addresses anybody can reach (the answer may come later).
    void setFriends(std::function<bool(const QString& id)> isFriend) { m_isFriend = std::move(isFriend); }
    void setResolver(std::function<void(const QString& host, QObject* context, std::function<void(bool reachable)>)> resolve)
    {
        m_resolve = std::move(resolve);
    }
    // Whether a name leads to a server that is kept private (see behindPrivate).
    void setPrivateLookup(std::function<void(const QString& name, QObject* context, const std::function<void(bool hidden)>&)> lookup)
    {
        m_behindPrivate = std::move(lookup);
    }
    PlayLedger* ledger() const { return m_ledger; }

    // The hook for Portal's statistics agent, where the launch puts together the game's Java arguments: the
    // `-javaagent:<path>` argument for a game started as `playerId` (no dashes needed), or empty with why in `why`.
    // Only when it is the account's own player and statistics are on for it, and then only as StatsAgent::jarFor
    // allows: the jar in the launcher's jars folder with the SHA-256 this launcher was built with, the service not
    // holding it back, the instance's "No Portal agent" (`instanceOff`) off and its Java one the agent is checked on.
    // `game` is one it was played with.
    QString agentArgument(const QString& playerId, const Game& game, bool instanceOff, int javaMajor, QString* why = nullptr) const;
    // Whether the service allows the agent (its hello can switch it off): by default what its last hello said for
    // this account, kept on this PC. A test brings its own.
    void setAgentAllowed(std::function<bool(const Game&)> allowed) { m_agentAllowed = std::move(allowed); }

    // Whether this account has statistics switched on. Asked of the service when it has answered, and
    // remembered on this PC, so a session played with no connection is kept for later like any other, and so is one
    // that ends after another account was chosen.
    bool wanted(const QString& account) const;

   signals:
    // What helpAnswer() says may have changed.
    void helpChanged();
    // The game went to a public server, by its name, or to somewhere that is nobody's business: then `address` is empty.
    // Said whether or not statistics are on, and only on this PC. Service decides whether friends hear it.
    void onServer(const QString& instanceId, const QString& address);

   public slots:
    // From the instance: the game itself is up (or down again).
    void gameChanged(bool up);
    // A game that stands still is not played.
    void asideChanged(bool aside);

   private:
    struct Running;
    // Like wanted(), for helping make Portal better.
    bool helps(const QString& account) const;
    // The names of the processor and the graphics cards.
    bool names(const QString& account) const;
    // Hands an answer that waits on this PC to the account.
    void sendAnswer(bool changed = false);
    // One given with no account goes to the account that is signed in now, if it has not answered.
    void takeUpAnswer();
    // The answer the service has not been told yet, and what the account itself is known to say; null for none.
    QJsonValue waitingAnswer() const;
    QJsonValue accountAnswer() const;
    QJsonValue waitingNames() const;
    QJsonValue accountNames() const;
    // Which graphics card a game runs on, looked up once it has been up for a while.
    void lookAtCard(const QString& instanceId, const QString& runId);
    // The start as it counts for which PCs and versions have trouble (PlayLedger::start).
    void countStart(const Running& run, const QString& ended, qint64 played);
    static QJsonObject startOf(const Running& run);
    void noteChoice();
    // Statistics were turned off while installing: the account is told so (InstallChoice.h).
    void turnOffForInstall();
    void addSections();
    void recover(const QString& account);
    // What was done in the worlds of a session that is recovered, once it is read: `files` is where its mark says.
    void lookForWorlds(const QString& account, const Session& session, const QJsonObject& files);
    // The starts the last run of the launcher left open, each counted once.
    void recoverStarts(const QString& account);
    // What waits of the player's year, and of helping make Portal better.
    void dropYear(const QString& account);
    void dropHelp(const QString& account);
    void watch(MinecraftInstance* instance);
    void markSoon();
    // Adds to a session that waits to be sent what was found out after it ended. Gone already: nothing.
    void amend(const QString& account, const QString& id, const QJsonObject& fields);

    void sendWorlds(const QJsonArray& worlds, const Running& run, const QString& account, int year, const QString& instanceId, qint64 end);

    struct Running {
        // The session's own id, the same in the marks and in the record that is sent.
        QString id;
        QString instanceId;
        Game game;
        QString root;
        // When the game itself came up: by the clock on the wall, and by the one that only goes forward.
        qint64 start = 0;
        qint64 upAt = 0;
        // Since when it is set aside, on the same clock; -1 while it is not. Waking it moves upAt on by as much.
        qint64 asideAt = -1;
        // The same moment on the clock that goes on while the PC sleeps.
        qint64 upPassed = 0;
        // When Play was pressed, on the clock that only goes forward.
        qint64 playAt = 0;
        bool up = false;
        // Whose session it is: the account that was signed in when it began.
        QString account;
        Launch launch;
        bool launchKnown = false;
        // The session as it is known so far: the record's fields.
        Session session;
        // How the process ended, when it is known.
        bool exitKnown = false;
        int exitCode = 0;
        bool stoppedByLauncher = false;
        bool crashExit = false;
        // A connection to an IP address soon after Realms wrote to the log is to a realm.
        qint64 realmsAt = -1;
        // Server names asked about, so the same one is not asked twice.
        QSet<QString> asked;
        // Those of them that are public, and where the game went last, with its port when that is not the usual one.
        QSet<QString> open;
        QString last;
        // The graphics card it runs on, once that is known, and the name its start goes by.
        QString card;
        QString startId;
        // The console this game writes to, while it runs.
        QMetaObject::Connection lines;
    };

    Account* m_service;
    bool m_installOffAsked = false;  // the account is being told of an off from the installer
    bool m_installOffSent = false;   // and has been, but has not answered with its new choice yet
    bool m_answering = false;        // the account is being told of an answer
    // Neither is offered again before these times, on m_clock.
    qint64 m_installOffAfter = 0;
    qint64 m_answerAfter = 0;
    QString m_answerRefused;  // the account whose answer waits until then
    Later* m_later;
    PlayLedger* m_ledger;
    std::function<qint64()> m_clock;
    std::function<qint64()> m_wall;
    // The launcher is closing.
    bool m_leaving = false;
    std::function<qint64()> m_passed;
    std::function<bool(const QString&)> m_isFriend;
    std::function<bool(const Game&)> m_agentAllowed;
    std::function<void(const QString&, QObject*, std::function<void(bool)>)> m_resolve;
    std::function<void(const QString&, QObject*, const std::function<void(bool)>&)> m_behindPrivate;
    QHash<QString, Running> m_running;
    QTimer m_marks;
    bool m_counting = false;
    // The account's statistics are full: nothing more is sent until they are deleted.
    bool m_full = false;
};

}  // namespace PortalAccount
