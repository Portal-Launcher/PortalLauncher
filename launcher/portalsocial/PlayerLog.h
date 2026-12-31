// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>

// What Portal has seen of other Minecraft players: the names they went by, the skins
// and capes they wore, and when you were in a game with them. Mojang stopped answering
// questions about past names in 2022 and its profile service only says what a player
// wears right now, so the only history there can be is the one written down here, each
// time Portal looks. Nothing in this file talks to the network.
//
// One small JSON file (players.json) and the pictures beside it under textures\, named
// by what they look like. The file is written whole through a save file, so it is the old
// one or the new one and never half of each. One that cannot be read is set aside as .bad
// and the record starts again; one written by a newer Portal is read as far as it can be
// and never written over.
namespace PortalSocial {

// "0f3a..." without dashes, lower case; empty for anything that is not a UUID.
QString plainUuid(const QString& uuid);
// The same with dashes, the way people copy it.
QString dashedUuid(const QString& uuid);

// A player who never picked a skin wears the game's default. Which one goes by Java's
// hash of their UUID: even is Steve with wide arms, odd is Alex with slim ones.
bool defaultSkinIsSlim(const QString& uuid);
// Where Mojang keeps those two, on its own texture host.
QString defaultSkinUrl(bool slim);

// What the session server says about a player right now.
struct MojangProfile {
    bool ok = false;
    QString id;  // plain
    QString name;
    QString skinUrl;  // empty when they wear the default
    bool slim = false;
    QString capeUrl;  // empty when there is nothing on their back
    // The same as Mojang signed it, for whoever wants proof. Empty when it was not asked to sign.
    QString value;
    QString signature;
};
// Reads GET sessionserver.mojang.com/session/minecraft/profile/<uuid>. Texture addresses
// that do not point at Mojang's texture host are dropped, and http becomes https.
MojangProfile parseMojangProfile(const QByteArray& json);

// One line of a game's usercache.json: a name the game looked up, and roughly when.
struct CachedName {
    QString uuid;  // plain
    QString name;
    qint64 seenAt = 0;  // ms; the game keeps a line for a month from when it last used it
};
QList<CachedName> parseUsercache(const QByteArray& json);

// A cape sheet is 64 by 32 at its smallest, bigger in steps of that, and an animated one
// has its frames stacked downwards. Anything else is not drawn.
struct CapeShape {
    bool ok = false;
    int scale = 1;
    int frames = 1;
};
CapeShape capeShape(const QSize& size);

struct NameSpell {
    QString name;
    qint64 first = 0;  // 0 for both: Portal knew the name but not when (a link made by hand)
    qint64 last = 0;
    QString how;  // "mojang", "game", "usercache", "linked"
    bool dated() const { return last > 0; }
};

struct SkinSeen {
    QString key;      // digest of the pixels
    QString texture;  // the name Mojang's texture host gave it, when Portal saw an address
    bool slim = false;
    bool legacy = false;    // 64 by 32, from before 1.8
    bool fallback = false;  // the game's default, because they never picked one
    qint64 first = 0;
    qint64 last = 0;
    int spells = 0;  // separate times it was seen put on
    QString cape;    // the cape seen with it last time
    QString how;     // "mojang" or "cache" (from the bust cache of an older Portal)
};

struct CapeSeen {
    QString key;
    QString texture;
    int scale = 1;
    int frames = 1;
    qint64 first = 0;
    qint64 last = 0;
    int spells = 0;
};

// A stretch of time you and they were in the same game, as the game's own player list said.
struct Meeting {
    QString instance;
    qint64 first = 0;
    qint64 last = 0;
};

struct PlayerRecord {
    QString uuid;
    QList<NameSpell> names;  // undated first, then oldest to newest
    QList<SkinSeen> skins;   // most recently seen first
    QList<CapeSeen> capes;   // most recently seen first
    QString wearing;         // the skin last seen on them
    qint64 wornAt = 0;
    QString cape;            // the cape last seen on them; empty for none
    bool capeKnown = false;  // Mojang has said what is on their back at least once
    qint64 checked = 0;      // when Mojang last answered about them
    qint64 missing = 0;      // when Mojang last said it has no such player; 0 once it knows them again
    QList<Meeting> met;      // newest first

    QString currentName() const;
    // When Portal first saw anything of them; 0 when nothing it has is dated.
    qint64 since() const;
    // The newest thing known about them, to keep the busiest when the record is trimmed.
    qint64 latest() const;
    const SkinSeen* skin(const QString& key) const;
    const CapeSeen* capeEntry(const QString& key) const;
};

class PlayerLog {
   public:
    static constexpr int FormatVersion = 1;
    static constexpr int MaxPlayers = 800;
    static constexpr int MaxNames = 64;
    static constexpr int MaxSkins = 120;
    static constexpr int MaxCapes = 40;
    static constexpr int MaxMeetings = 60;
    // A sighting this close to the last one only moves the end of a spell in memory; a refresh
    // every few minutes is not worth a write each.
    static constexpr qint64 QuietMs = 10 * 60 * 1000;
    // Two sightings in the same game this close together are one time played together.
    static constexpr qint64 MeetingGapMs = 30 * 60 * 1000;

    enum class Loaded {
        Fresh,     // there was no file yet
        Read,      // read as it was
        Busy,      // there, and another program has it: nothing is known and nothing is written; try again later
        SetAside,  // makes no sense; moved to setAsidePath() and started again
        Newer,     // written by a newer Portal: read as far as possible, never written
    };

    explicit PlayerLog(const QString& folder = QString());

    QString folder() const { return m_folder; }
    QString filePath() const;
    QString texturePath(const QString& key) const;

    Loaded load();
    // False when `data` is not a record this can read. `format` gets the version it says it is.
    bool parse(const QByteArray& data, int* format = nullptr);
    QByteArray serialize() const;
    // Writes the file when something worth keeping changed. False when it could not be
    // written, or must not be (a newer Portal's file).
    bool save();

    bool readOnly() const { return m_readOnly; }
    QString setAsidePath() const { return m_setAside; }
    bool isDirty() const { return m_dirty; }
    void markSaved() { m_dirty = false; }
    // A write that was handed off failed; the next one has to carry it.
    void markDirty() { m_dirty = true; }
    bool seeded() const { return m_seeded; }
    void markSeeded()
    {
        m_seeded = true;
        m_dirty = true;
    }

    const PlayerRecord* find(const QString& uuid) const;
    struct Known {
        QString uuid;
        QString name;     // now
        QString was;      // the earlier name the words were found in, when it is not in the one they have
        qint64 met = 0;   // when you were last in a game together
    };
    // Those you were in a game with whose name, or one they had, holds `text`; with nothing asked, all of them. A name
    // that begins with it comes first, then who was met last.
    QList<Known> search(const QString& text, int limit) const;
    QStringList uuids() const { return m_players.keys(); }
    int count() const { return static_cast<int>(m_players.size()); }

    struct Look {
        QString key;
        QString texture;
        bool slim = false;
        bool legacy = false;
        bool fallback = false;
    };
    struct Back {
        QString key;  // empty: nothing on their back
        QString texture;
        int scale = 1;
        int frames = 1;
    };

    // Mojang answered: this is their name, skin and cape at `at`. True when the record
    // changed in a way worth writing down.
    bool sawProfile(const QString& uuid, const QString& name, const Look& skin, const Back& cape, qint64 at);
    // Only a name, from the game's player list, a usercache or a link (`at` 0: no date).
    bool sawName(const QString& uuid, const QString& name, qint64 at, const QString& how);
    // A skin with no word on the rest, from the bust cache an older Portal left.
    bool sawSkin(const QString& uuid, const Look& skin, qint64 at, const QString& how);
    // Mojang answered and the answer could not be used, or (missing) it has no such player: only the time moves.
    void sawChecked(const QString& uuid, qint64 at, bool missing = false);
    // You and they were in a game together.
    bool sawTogether(const QString& uuid, const QString& instance, qint64 at);

    // Every picture the record still points at, so the others can be cleared away.
    QSet<QString> textureKeys() const;

   private:
    PlayerRecord& record(const QString& uuid);
    bool addName(PlayerRecord& player, const QString& name, qint64 at, const QString& how);
    bool addSkin(PlayerRecord& player, const Look& skin, qint64 at, const QString& how);
    bool addCape(PlayerRecord& player, const Back& cape, qint64 at);
    void trim(PlayerRecord& player);
    // Drops the quietest players past MaxPlayers, never `keep`.
    void trimPlayers(const QString& keep);

    QString m_folder;
    QHash<QString, PlayerRecord> m_players;
    QString m_setAside;
    bool m_readOnly = false;
    bool m_dirty = false;
    bool m_seeded = false;
};

}  // namespace PortalSocial
