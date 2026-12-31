// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <climits>
#include <memory>
#include <optional>

// What Minecraft counted in a world or on a server, read from the game's own files on this PC: the player's
// statistics file (saves/<world>/stats/<uuid>.json), the advancements file beside it and level.dat; for servers and
// Realms the files Portal's statistics agent writes in <game folder>/.portal/stats. Nothing here is sent anywhere.
// Plain Qt and files, no window, so all of it can be tested. Everything that takes a path reads the disk: never on
// the window's thread.
namespace Portal::GameStats {

// One thing the game counted, and how many times.
struct Count {
    QString id;
    double n = 0;
    bool operator==(const Count& other) const = default;
};

struct Advancement {
    QString id;
    qint64 at = 0;  // ms since 1970
    bool operator==(const Advancement& other) const = default;
};

// How long each list of a place is kept once it is read: the views show the first few, and a place of a big modpack
// can count thousands of items. The whole list is read again when somebody asks for all of it. Several times what is
// shown: a thing that is far down in every world can be among the first in all of them together.
constexpr int kTopKept = 48;
// A file bigger than this is not read. The biggest modpacks write a few megabytes.
constexpr qint64 kFileAtMost = 16LL * 1024 * 1024;

// The kinds of count Minecraft keeps per block, item or mob, without the namespace, in the order they are shown.
// "placed" is worked out from "used": the blocks among the things used.
QStringList kinds();

struct Place {
    // "world/<folder>", "server/<id>" or "realms/<id>": unique within an instance.
    QString key;
    // world, server or realms
    QString kind;
    // The world's folder, or the id the agent's file is named by.
    QString folder;
    // The world's own name; a server's public name; empty for a Realm or a server without one.
    QString name;
    // A world's icon.png, empty without one.
    QString icon;
    // survival, creative, adventure or spectator; empty when not known.
    QString mode;
    bool hardcore = false;
    // A world's seed; 0 when not known.
    qint64 seed = 0;
    // ms since 1970; 0 when not known.
    qint64 lastPlayed = 0;
    // ok, none (nothing counted of this player there yet), unreadable (a file that is damaged or half written) or
    // tooBig.
    QString state = QStringLiteral("none");
    // Every count of each kind added up, as the whole file had them.
    QHash<QString, double> totals;
    // The biggest counts of each kind, biggest first, at most as many as the read kept.
    QHash<QString, QList<Count>> top;
    // minecraft:custom and its modded counterparts, whole: play time, every distance, deaths, jumps and the rest.
    QHash<QString, double> custom;
    // Done advancements, recipes left out, newest first.
    QList<Advancement> advancements;
    // How many different things the file counted.
    int entries = 0;
    // What it was read from: every file's size and time, and for a server's whose files were asked for. The same
    // signature reads the same.
    QString signature;
};

// Counts of a kind, by id, for the ones still being added up.
using Tally = QHash<QString, QHash<QString, double>>;

// The JSON object a file holds, whole. Nothing when it is not there, is bigger than kFileAtMost (`tooBig` is set
// then), or is not JSON from start to end (half written while the game saved, say).
std::optional<QJsonObject> readObject(const QString& path, bool* tooBig = nullptr);

// A statistics file in the shape Minecraft has written since 1.13 ({"stats": {"minecraft:mined": {...}}}), from
// either that or the flat shape of before ({"stat.mineBlock.minecraft.stone": 12}). `ok` is false for an object that
// is neither.
QJsonObject modernOf(const QJsonObject& file, bool* ok = nullptr, const QString& levelDat = {});

// Adds one player's statistics, in the modern shape, to a tally. Kinds and ids lose nothing; anything that is not a
// count is passed over.
void add(Tally& tally, const QJsonObject& modern);

// Whether a used item is a block that was placed: a tool, a weapon, food and the like are used, not placed. For a
// mod's own things there is no telling from the name, so only one that was also mined counts.
bool placeable(const QString& id, const QHash<QString, double>& mined);

// Puts what a tally counted into a place: totals, the top lists cut to `kept`, the custom counts and `entries`.
void settle(Place& place, const Tally& tally, int kept = kTopKept);

// A place's vanilla advancements from the {id: doneAt} lists of one or more players: a done one counts once, at the
// earliest time it was done. Newest first.
QList<Advancement> mergeAdvancements(const QList<QJsonObject>& lists);

// What a world folder's statistics are read from, for `uuids` (dashed, lower case): level.dat and each player's two
// files, each as "name:size:time". A file that is not there is said too, so its coming changes the signature.
QString worldSignature(const QString& worldDir, const QStringList& uuids);

// One world. `cached` is an earlier read of the same folder: when the signature is the same it is given back as it is.
// `kept` is how long each list is (INT_MAX for all of it).
Place readWorld(const QString& worldDir, const QStringList& uuids, const Place* cached = nullptr, int kept = kTopKept);

// The servers and Realms the agent wrote down in <gameRoot>/.portal/stats for any of `uuids`, with `cached` by key the
// same way.
QList<Place> readServers(const QString& gameRoot, const QStringList& uuids, const QHash<QString, Place>& cached = {}, int kept = kTopKept);

// Every world in <gameRoot>/saves and every server and Realm. A world folder without a level.dat is not a world.
QList<Place> readGame(const QString& gameRoot, const QStringList& uuids, const QHash<QString, Place>& cached = {}, int kept = kTopKept);

// Several places as one: totals, custom counts and top lists added up (each top list cut to `kept`), advancements
// put together newest first (the same one done in two worlds counts twice: it was earned twice).
//
// The time played goes by its name of today, play_time, whichever of the two a place had.
Place sum(const QList<const Place*>& places, int kept = kTopKept);

// The time a place was played, by the game's own clock, in seconds: play_time, or play_one_minute before 1.17
// (both are ticks, 20 a second).
double playedSeconds(const QHash<QString, double>& custom);
// Every distance the game counts, in centimetres, by way of moving ("walk", "sprint", "aviate", ...): the custom
// counts that end in _one_cm, falling left out. Biggest first.
QList<Count> distances(const QHash<QString, double>& custom);

// A name people can read for an id: "minecraft:deepslate_diamond_ore" is "Deepslate diamond ore",
// "create:mechanical_press" is "Mechanical press". Advancements lose their tab: "minecraft:story/mine_diamond" is
// "Mine diamond".
QString readableName(const QString& id);
// The game's own English names, read from the Minecraft jar on this PC (assets/minecraft/lang/en_us.json, 1.13 on):
// blocks, items, mobs and advancement titles, by their lang keys. Nothing of the game is shipped with Portal.
using Names = QHash<QString, QString>;
// The names in a client jar, read once per jar (by path, size and time) and kept for a few versions; empty when the
// jar is missing or has no such file. Safe from any thread; reads the disk the first time.
std::shared_ptr<const Names> gameNames(const QString& clientJar);
// The names from an en_us.json document, only the keys used here.
Names namesFromLang(const QByteArray& json);
// The game's name for an id of a kind ("mined", "killed", ..., "advancement", or "advancementAbout" for what an
// advancement asks), or empty when it has none.
QString nameIn(const Names& names, const QString& id, const QString& kind);
// The game's name when it has one, readableName() when not.
QString nameOf(const Names* names, const QString& id, const QString& kind);

// The namespace of an id, "minecraft" when it has none.
QString spaceOf(const QString& id);
// The tab of an advancement ("story", "nether", "end", "adventure", "husbandry"), or its mod's namespace.
QString advancementGroup(const QString& id);
// Whether an advancement is the root of its tab: earned by opening the tab, not by doing anything.
bool rootAdvancement(const QString& id);

// A dashed, lower case UUID from either form; empty when it is not one.
QString dashedUuid(const QString& id);

}  // namespace Portal::GameStats
