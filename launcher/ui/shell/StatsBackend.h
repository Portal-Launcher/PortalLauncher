// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "stats/GameStats.h"

namespace Portal {

class Library;
class Window;

namespace Home {
struct Session;
class SessionRecorder;
}

// What the statistics views read: the play history Portal keeps on this PC (Home::SessionLog), the time each
// instance's settings keep, the launches Portal Runtime timed, the mods that changed between good games, and what Minecraft itself counted
// in every world and server (GameStats). It only reads: what the play statistics keep with the account and send
// (PortalAccount::PlayStats, PlayLedger) is theirs, and nothing here changes it or sends anything.
//
// The play history is in memory already and is worked out when asked, once per change. Worlds and servers are read
// on a worker of their own, one instance at a time, the one on screen first, and every place is kept by the size and
// time of its files: the second look at an instance only asks the disk for those. Each place keeps the first lists
// only (GameStats::kTopKept), and places of instances nobody looked at for a while are let go past a limit.
class StatsBackend : public QObject {
    Q_OBJECT
    // Goes up whenever anything the views read may have changed: a game ended, a place was read, a day went by.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    // Instances waiting to be read, and whether one is being read now.
    Q_PROPERTY(int waiting READ waiting NOTIFY readingChanged)
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)
    // Every instance has been read once since wantEverything().
    Q_PROPERTY(bool everythingRead READ everythingRead NOTIFY readingChanged)
    // The play history file could not be read, or not yet: what came before is not in the charts.
    Q_PROPERTY(bool historySetAside READ historySetAside NOTIFY revisionChanged)
    // How many instances of the library the player left out of the statistics of all of them.
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY revisionChanged)
    // The full list asked for with wantList(): { instanceId, place, kind, state (loading, ready), items: [{ id, name, space, n }] }.
    Q_PROPERTY(QVariantMap list READ list NOTIFY listChanged)

   public:
    // `player`: a Minecraft ID when only what this one played is counted, empty for every account of the launcher.
    StatsBackend(Library* library, QObject* parent, const QString& player = {});
    ~StatsBackend() override;
    // The one of a window, made when a view first asks.
    static StatsBackend* of(Window* window);

    int revision() const { return m_revision; }
    int waiting() const { return static_cast<int>(m_queue.size()); }
    bool reading() const { return m_busy; }
    bool everythingRead() const { return m_everything && m_queue.isEmpty() && !m_busy; }
    bool historySetAside() const;
    QVariantMap list() const { return m_list; }
    int hiddenCount() const;

    // Left out of what every instance adds up to, here and on the player's page. Its own statistics stay.
    Q_INVOKABLE bool hidden(const QString& instanceId) const;
    Q_INVOKABLE void hide(const QString& instanceId, bool hidden);

    // The play history of one instance, or of every one that is not hidden (empty id): see PlayHistory::Report for the parts, plus
    // `total` (what the instances' own counters say, from before the history began too), `recording` (false when
    // play time is not recorded for it) and the leaders of each chart.
    Q_INVOKABLE QVariantMap play(const QString& instanceId) const;
    // The same views for one player alone: sessions by who played them, worlds by that player's own file in them. What nobody
    // was noted for is in neither. Made when first asked for.
    Q_INVOKABLE QObject* forPlayer(const QString& player);
    // Seconds played each of the last `days` days, oldest first: the small chart of a card or a row. Empty when the
    // instance was not played in that time.
    Q_INVOKABLE QVariantList recentDays(const QString& instanceId, int days = 28) const;

    // Read the worlds and servers of an instance soon (they are read again only when their files changed).
    Q_INVOKABLE void want(const QString& instanceId);
    // Read every instance, the one asked for last first.
    Q_INVOKABLE void wantEverything();
    // What was read of an instance: { state (unread, reading, ready), places: [...], unreadable, readAt }, each place
    // { key, kind, folder, name, icon, mode, hardcore, lastPlayed, state, seconds, mined, placed, deaths, killed,
    // distance, advancements, recent (advancements of the last seven days) }.
    Q_INVOKABLE QVariantMap game(const QString& instanceId) const;
    // Every world and server read so far, of every instance in the library, last played first; each also says its instanceId.
    Q_INVOKABLE QVariantList places() const;
    // Everything counted in one place of an instance (`placeKey`), in all of its places (empty), or in every place of
    // every instance read so far (empty instance): totals, custom, distances, top lists, advancements.
    Q_INVOKABLE QVariantMap breakdown(const QString& instanceId, const QString& placeKey) const;
    // Asks for one whole list of a kind (mined, placed, crafted, used, broken, picked_up, dropped, killed,
    // killed_by) in the same scope; it comes as `list`.
    Q_INVOKABLE void wantList(const QString& instanceId, const QString& placeKey, const QString& kind);
    // The instance's life beside the game: { launches: [{ at, seconds }], usualLaunch,
    // changes: [{ at, added, removed, updated }], modNames: { namespace: name } }, read with the worlds.
    Q_INVOKABLE QVariantMap life(const QString& instanceId) const;
    // The advancements earned in an instance from one moment to another, oldest first, each once: [{ id, name, at }]. From
    // what was read of it so far.
    QVariantList earnedIn(const QString& instanceId, qint64 from, qint64 to) const;
    // A readable name for a block, item, mob or advancement id; `modNames` from life() names a mod's own namespace.
    Q_INVOKABLE QString nameOf(const QString& id) const;
    // Whether Portal counts servers in this version of Minecraft with this loader (StatsAgent::played).
    Q_INVOKABLE bool countsServers(const QString& loader, const QString& minecraft) const;
    // Counting on servers is switched off in this instance's own settings.
    Q_INVOKABLE bool serversOff(const QString& instanceId) const;
    // For scripted runs: the folder the play history is read from, and a way to read it again after a fixture
    // wrote it. Not used by the views.
    Q_INVOKABLE QVariantMap probe() const;

   signals:
    void revisionChanged();
    void readingChanged();
    void listChanged();

   private:
    struct Read {
        QString instanceId;
        QList<GameStats::Place> places;
        QVariantList launches;
        double usualLaunch = 0;
        QVariantList changes;
        QVariantMap modNames;
        qint64 readAt = 0;
        qint64 usedAt = 0;
        // The game's own names, from the jar this instance plays.
        std::shared_ptr<const GameStats::Names> names;
    };

    // Reads one instance: on the worker.
    static Read readNow(const QString& instanceId, const QString& gameRoot, const QString& instanceRoot,
                        const QStringList& players, const QHash<QString, GameStats::Place>& cached, const QString& launchDir);

    void bump();
    // Several reads in a row (everything being read) redraw a few times a second, not after each one.
    void bumpSoon();
    void pump();
    void finished(const Read& read);
    void armMidnight();
    void trim();
    QStringList ownPlayers() const;
    QList<const GameStats::Place*> scope(const QString& instanceId, const QString& placeKey) const;
    std::shared_ptr<const GameStats::Names> namesFor(const QString& instanceId) const;
    Home::SessionRecorder* recorder() const;
    // The history, or one player's part of it.
    QList<Home::Session> sessions() const;

    QPointer<Library> m_library;
    const QString m_player;
    QThreadPool m_pool;
    QStringList m_queue;
    QString m_current;
    bool m_busy = false;
    QTimer m_soon;
    bool m_everything = false;
    QHash<QString, Read> m_read;
    QSet<QString> m_stale;
    int m_revision = 0;
    QTimer m_midnight;
    QVariantMap m_list;
    int m_listSerial = 0;
    mutable QHash<QString, QVariantMap> m_playMemo;
    mutable QHash<QString, QVariantMap> m_breakdownMemo;
    mutable QHash<QString, QList<qint64>> m_recent;
    mutable int m_recentDays = 0;
    mutable int m_recentRevision = -1;
};

}  // namespace Portal
