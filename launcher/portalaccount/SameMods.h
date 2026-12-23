// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// What a friend's world runs, told by the host's launcher to the launcher of a friend who was let in,
// and what of it is not here. Only words and arithmetic: nothing in this file connects, downloads or
// touches a disk.
//
// Everything that comes in was written on somebody else's PC. A list is taken whole or not at all, and
// it never says where a file comes from: names and hashes are all there is, and the address of a file is
// only ever what Modrinth or CurseForge answer for its hash.
namespace PortalAccount {

struct WorldMod {
    enum class Side { Unknown, Both, Client, Server };
    QString file;     // plain, ends in .jar
    QString id;       // the mod's own id; empty when its jar does not say
    QString name;
    QString version;
    QString sha1;     // 40 hex digits, lower case
    QString sha512;   // 128 of them, or empty
    qint64 size = 0;
    // CurseForge's own sum of it, 0 when not known. Only good for finding the file there: it is short enough to forge.
    quint32 fingerprint = 0;
    Side side = Side::Unknown;

    bool operator==(const WorldMod& other) const = default;
};

// The name of a file in the mods folder and nothing else, on every system Portal runs on.
bool isJarName(const QString& name);

struct WorldMods {
    QString minecraft;
    QString loader;  // "fabric", "quilt", "forge", "neoforge" or "" for none
    QString loaderVersion;
    // sharedMark() of the shared pack it is, or empty, and what was mixed in: another one for every friend who asks,
    // so the same pack does not leave the same mark everywhere.
    QString shared;
    QString salt;
    // The published pack it came from, "modrinth:<project>:<version>", and what its author calls that version. Empty
    // when it came from nowhere, or from an older Portal.
    QString pack = {};
    QString packVersion = {};
    // rulesOf() the instance: what changes recipes and quests beside the mods. kNoRules when there is nothing of the
    // kind, empty when the host's Portal does not say.
    QString rules = {};
    QList<WorldMod> mods;

    bool operator==(const WorldMods& other) const = default;
};

inline constexpr QLatin1String kNoRules{ "none" };

// Whether two of "modrinth:<project>:<version>" are one pack, whichever version of it.
bool samePack(const QString& one, const QString& other);

// Says that two copies are of one shared pack to whoever has one, and nothing to anybody else.
QString sharedMark(const QString& sharedPackId, const QString& salt);

// The messages that carry a list, in order. Empty when it is too long to be told.
QList<QByteArray> tellMods(const WorldMods& world);
// Instead of a list: the host keeps it to themselves, or there is none to tell.
QByteArray tellNoMods();
// The list is still being made; it comes when it is there.
QByteArray tellModsSoon();

// What the friend's launcher says to the host's.
struct FriendSays {
    enum class Kind { Bad, Other, AskMods, Getting };
    Kind kind = Kind::Bad;
    // Getting: how far the mods are, 0 to 100.
    int percent = 0;
};
QByteArray askMods();
QByteArray tellGetting(int percent);
// Bad: not what a launcher says. Other: something a newer one might, and nothing to this one.
FriendSays readFriend(const QByteArray& message);

// Puts a list together again. Too much, too long, out of order or not what it should be: Bad, for good.
class ModsHeard {
   public:
    // None: the host said that there is no list.
    enum class State { Waiting, Whole, None, Bad };
    static constexpr qsizetype kMessage = 64 * 1024;
    static constexpr int kMods = 3000;
    // Told twice on one link and still under what a link carries (PeerLink::kMostWords).
    static constexpr int kMessages = 30;

    State hear(const QByteArray& message);
    State state() const { return m_state; }
    // The host said that it is still making the list.
    bool soon() const { return m_soon; }
    // Only when it is Whole.
    const WorldMods& world() const { return m_world; }

   private:
    State bad();
    bool take(const QJsonObject& mod);

    State m_state = State::Waiting;
    WorldMods m_world;
    QStringList m_names;
    int m_expected = -1;
    int m_messages = 0;
    bool m_soon = false;
};

struct ModsApart {
    struct Changed {
        WorldMod theirs;
        WorldMod mine;
    };
    // In the world and not here.
    QList<WorldMod> missing;
    // Here as well, in another version.
    QList<Changed> changed;
    // Here and not in the world. Only those that take part in a world; a minimap of your own is nobody's business.
    QList<WorldMod> extra;
    // Missing or in another version, and only for the screen of whoever has them: no reason not to get in.
    QList<WorldMod> onlyLooks;

    // What stands between this player and the world.
    int inTheWay() const { return int(missing.size() + changed.size()); }
    bool same() const { return missing.isEmpty() && changed.isEmpty() && extra.isEmpty(); }
};

// `mine` are the mods here that are switched on.
ModsApart compareMods(const QList<WorldMod>& theirs, const QList<WorldMod>& mine);

}  // namespace PortalAccount
