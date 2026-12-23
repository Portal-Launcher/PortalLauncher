// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

#include "People.h"
#include "SameMods.h"

// A world friends keep going together, as the service tells it, and what this player can do with it now. Plain data
// and rules, no network, no drive and no window, so it can be tested.
namespace PortalAccount {

struct SharedWorld {
    enum class May { Play, Carry, Owner };
    struct Member {
        QString id;
        QString name;
        bool carries = false;  // may also have a copy and carry it on
        bool agreed = false;
        bool operator==(const Member& other) const = default;
    };
    // Whose PC has it now.
    struct Out {
        QString id;
        QString name;
        qint64 since = 0;
        bool connected = false;
        qint64 heard = 0;   // when that PC was last there
        QString device;     // only for one's own
        bool operator==(const Out& other) const = default;
    };
    struct Newest {
        int number = 0;
        QByteArray mark;
        qint64 bytes = 0;
        QString by;
        QString byName;
        qint64 at = 0;
        bool operator==(const Newest& other) const = default;
    };
    struct Copy {
        QString id;
        int number = 0;
        QString device;  // only for one's own
        bool operator==(const Copy& other) const = default;
    };

    QString id;
    QString name;
    Game game;
    QString ownerId;
    QString ownerName;
    May may = May::Play;
    // What the owner offers and this player did not say yes to: "play", "carry" or nothing.
    QString offered;
    QList<Member> people;
    int turn = 0;
    std::optional<Out> out;
    // Nothing until this player is in it.
    std::optional<Newest> save;
    QList<Copy> copies;
    // The newest save also lies in the Google Drive of somebody this player could have it from.
    bool placed = false;
    // Which key it is sealed with there. Empty while its owner has made none.
    QByteArray print;
    // Evenings somebody went on without, which the owner can still put back: each time that happened, the last one first.
    struct Aside {
        int batch = 0;
        int saves = 0;
        qint64 at = 0;
        bool operator==(const Aside& other) const = default;
    };
    QList<Aside> aside;

    bool mine() const { return may == May::Owner; }
    bool carries() const { return may != May::Play; }
    // Whether somebody may come in while this player has it open.
    bool lets(const QString& account) const;
    QString nameOf(const QString& account) const;

    // Nothing when it makes no sense. What is read here was said by the service or kept on this PC.
    static std::optional<SharedWorld> read(const QJsonObject& from);
    bool operator==(const SharedWorld& other) const = default;
};
// The ID of a world is part of a path.
bool isWorldId(const QString& id);

// How the world stands on this PC.
struct WorldHere {
    // The instance it is played in here: none chosen, chosen, or chosen and not found.
    enum class Place { None, There, Gone } place = Place::None;
    // The newest save of it that is complete here.
    int number = 0;
    QByteArray mark;
    // It is out to this PC, for the evening that began with this.
    bool taken = false;
    bool alone = false;  // begun without asking the service
    // The game has it open.
    bool open = false;
    // An evening that is kept here and not in the line yet.
    bool waiting = false;
    // Minecraft stopped in the middle of it, and nobody said yet what to do.
    bool question = false;
    // Portal can't tell what is with it: its note can't be read, or its folder isn't where it was.
    bool unclear = false;
    // That is because its folder is nowhere any more, and nothing of this evening was put away.
    bool gone = false;
    // It is no longer shared, and what is here is a copy.
    bool over = false;
    // This player was never connected to a Google Drive, and Portal has it to offer.
    bool driveless = false;
    // What friends put into their Google Drive can be read here: it knows how, has the key, and it was not found broken.
    bool fetches = false;
    // It was looked for where it should lie, and it isn't there any more.
    bool lost = false;
    enum class Doing { Nothing, Starting, Saving, Getting, Checking } doing = Doing::Nothing;

    bool operator==(const WorldHere& other) const = default;
};

// What the card of a world says, and what can be pressed.
struct WorldCard {
    enum class Is {
        Offered,     // a friend asks whether you want to be in it
        NoDrive,     // carrying it on takes a Google Drive of one's own
        NoPlace,     // it has to be said in which instance
        Free,        // Play
        Getting,     // the newest state is on its way here
        Missing,     // nobody who has the newest state is there
        Played,      // somebody is in it: Join
        Left,        // it was open on a PC that is gone
        OtherPc,     // it is open on another PC of yours
        Open,        // you are in it
        Starting,
        Saving,
        Waiting,     // your evening is kept here, and Portal can't tell the others yet
        Question,    // Minecraft stopped in the middle
        Closed,      // you only play along, and nobody has it open
        Offline,
        Unclear,
        Over,
    } is = Is::Closed;
    // Who it is about: who plays it, whose PC is gone, who has the newest state, who offers it.
    QString who;
    QString whoId;
    // Going on without what is missing: when that is possible at all, and from when on. 0 is at once.
    bool without = false;
    qint64 withoutFrom = 0;
    // It lies in a Google Drive, and this PC doesn't have the key yet.
    bool sealed = false;
    // The owner may play it from what is here without asking.
    bool alone = false;

    bool operator==(const WorldCard& other) const = default;
};
WorldCard cardOf(const SharedWorld& world, const WorldHere& here, const QString& me, const QString& device, bool online, qint64 now);

// How long everybody but the owner waits, as the service has it. Only for what the card says; the service decides.
inline constexpr qint64 kWithoutWait = 24LL * 60 * 60 * 1000;

// ---- what a world needs, kept with every save of it

struct WorldNeeds {
    WorldMods mods;
    // One sum over the folders that change the rules of a world without being mods; empty when there are none.
    QString rules;
    bool operator==(const WorldNeeds& other) const = default;
};
// Empty when there are more mods than can be told.
QByteArray writeNeeds(const WorldNeeds& needs);
// Written on somebody else's PC: whole or nothing.
std::optional<WorldNeeds> readNeeds(const QByteArray& bytes);
// The folders that count, in the game's folder.
QStringList rulesFolders();
// On a worker: it reads what is in them.
QString rulesOf(const QString& gameFolder);

}  // namespace PortalAccount
