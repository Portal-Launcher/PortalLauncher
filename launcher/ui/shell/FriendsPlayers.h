// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <functional>
#include <memory>

#include "portalsocial/PlayerLog.h"

namespace Portal {

// Where Mojang's answers come from: the network, or (scripted runs) replies written down
// in a folder. Answers arrive later on the GUI thread, and never once `ctx` is gone.
class MojangSource {
   public:
    struct Reply {
        int status = 0;  // HTTP status; 0 when nothing answered
        QByteArray body;
        int retryAfter = 0;  // seconds, when Mojang said how long to wait
        bool tooBig = false;
    };
    using Done = std::function<void(const Reply&)>;

    virtual ~MojangSource() = default;
    virtual void get(QObject* ctx, const QUrl& url, qint64 maxBytes, Done done) = 0;
};

// Replies from a folder, for scripted runs: profiles\<uuid>.json is what the session server
// says (missing: it knows no such player), profiles\<uuid>.429 makes it ask Portal to slow
// down, textures\<hash>.png are the pictures and names\<name>.json the name lookups. With
// no folder, or `offline`, nothing answers at all, which is how the network looks when it is down.
class RecordedMojang : public MojangSource {
   public:
    explicit RecordedMojang(const QString& folder = QString()) : m_folder(folder) {}
    void get(QObject* ctx, const QUrl& url, qint64 maxBytes, Done done) override;
    void setOffline(bool offline) { m_offline = offline; }
    void setLimited(bool limited) { m_limited = limited; }
    int asked() const { return m_asked; }

   private:
    QString m_folder;
    bool m_offline = false;
    bool m_limited = false;
    int m_asked = 0;
};

// The other Minecraft players Portal knows: who they are now and what it has seen of them
// before (PlayerLog), one for the whole run, so every window and every figure on screen
// asks Mojang through the same queue.
//
// Nothing here runs by itself. Mojang is asked only when something on screen wants a player
// and what is known about them is older than that something allows. Requests go one at a time
// with a gap between them; a "slow down" from Mojang stops them all until the time it gave,
// and no answer at all (offline) stops them for a while that grows each time. A player
// Mojang does not know is not asked about again in the same run. The record is read and
// written off the GUI thread; pictures are checked and decoded there too.
class PlayerWatch : public QObject {
    Q_OBJECT

   public:
    static PlayerWatch* instance();
    ~PlayerWatch() override;

    // Asks Mojang about these players, each only when what is known of them is older than
    // `maxAgeMs`. `soon` puts them ahead of the rest (a profile somebody is looking at).
    void want(const QStringList& uuids, qint64 maxAgeMs, bool soon = false);
    // The same, past any pause for being offline: somebody pressed Try again.
    void retry(const QString& uuid);

    // What the game's player list and the person's own links say, with no network.
    void sawInGame(const QString& uuid, const QString& name, const QString& instance);
    void sawLink(const QString& uuid, const QString& name);

    // Old records Portal has that are worth a first look: names and times from the friends
    // page's own lists, and the games' usercache files. Read once, off the GUI thread.
    struct Seeds {
        QList<QVariantMap> recent;  // { uuid, name, instance, lastSeen }
        QList<QVariantMap> links;   // { uuid, name, lastPlayed }
        QStringList gameRoots;
    };
    void seed(const Seeds& seeds);

    // A player's name now, from Mojang's own answer when there was one. Empty when unknown.
    QString nameOf(const QString& uuid) const;
    const PortalSocial::PlayerRecord* record(const QString& uuid) const;
    // Those you were in a game with, by a name they have or had (see PlayerLog::search).
    QList<PortalSocial::PlayerLog::Known> search(const QString& text, int limit) const { return m_log.search(text, limit); }
    QString texturePath(const QString& key) const;
    // The picture of a cape by the name Mojang's texture host gave it. `done` gets its file, empty when there is none.
    void wantCape(const QString& textureHash, QObject* ctx, std::function<void(const QString& file)> done);
    // And of a skin.
    void wantSkin(const QString& textureHash, QObject* ctx, std::function<void(const QString& file)> done);
    // "idle", "queued", "asking", "offline", "limited", "missing" or "failed".
    QString status(const QString& uuid) const;
    // When Mojang may be asked again after it said to slow down, or after no answer; 0 when now.
    qint64 retryAt() const;

    // "loading", "ready", "setAside" (the file was damaged and moved), "newer" (a newer Portal's
    // file: shown, never written) or "unwritable".
    QString logState() const { return m_logState; }
    QString setAsidePath() const { return m_setAside; }

    // Finds a player by name (to link a friend). `done` gets the uuid and the name as Mojang
    // spells it, both empty when there is nobody by that name or no answer.
    void lookupName(const QString& name, QObject* ctx, std::function<void(const QString& uuid, const QString& name, int status)> done);

    // Scripted runs answer from a folder instead of the network. Takes the source.
    void setSource(MojangSource* source);
    MojangSource* source() const { return m_source.get(); }
    // Writes the record now, on this thread, when it changed. For the end of the run.
    void flush();

   signals:
    // Something about this player changed; an empty uuid means anyone may have.
    void changed(const QString& uuid);
    // Mojang said who this player is now, and signed it.
    void signedProfile(const QString& uuid, const QString& value, const QString& signature);
    void stateChanged();

   private:
    explicit PlayerWatch(QObject* parent = nullptr);

    struct Picture {
        QString key;
        bool ok = false;
        bool slim = false;
        bool legacy = false;
        int scale = 1;
        int frames = 1;
    };

    void readLog(int tries);
    void loaded(const PortalSocial::PlayerLog& log, PortalSocial::PlayerLog::Loaded how);
    void enqueue(const QString& plain, bool soon);
    void pump();
    void ask(const QString& plain);
    void answered(const QString& plain, const MojangSource::Reply& reply);
    void wantTexture(const QString& textureHash, bool cape, QObject* ctx, std::function<void(const QString& file)> done);
    void fetchTexture(const QString& url, bool cape, std::function<void(const Picture&)> done);
    void finish(const QString& plain, const PortalSocial::MojangProfile& profile, const Picture& skin, const QString& skinUrl, const Picture& cape, const QString& capeUrl);
    void setStatus(const QString& plain, const QString& status);
    void pause(qint64 until);
    void scheduleSave();
    void writeNow();
    void runSeeds();
    QString knownTexture(const QString& textureHash) const;

    QString m_folder;
    PortalSocial::PlayerLog m_log;
    bool m_ready = false;
    QString m_logState = QStringLiteral("loading");
    QString m_setAside;
    std::unique_ptr<MojangSource> m_source;

    QStringList m_queue;
    QSet<QString> m_soon;
    QString m_asking;
    QHash<QString, QString> m_status;
    QSet<QString> m_missing;
    QHash<QString, qint64> m_failedAt;
    QHash<QString, qint64> m_askedAt;
    qint64 m_pausedUntil = 0;
    QString m_pauseKind;  // "limited" or "offline" while paused
    int m_offlineStreak = 0;
    int m_limitStreak = 0;
    QTimer m_resume;
    QTimer m_gap;

    // Sightings that came before the record was read, played back once it is.
    QList<std::function<void()>> m_early;
    Seeds m_seeds;
    bool m_hasSeeds = false;
    bool m_seeding = false;

    QTimer m_saveTimer;
    QThreadPool m_writer;
    int m_failedWrites = 0;
};

}  // namespace Portal
