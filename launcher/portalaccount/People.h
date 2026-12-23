// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

// Who the person knows on Portal and what they are doing, as the live line tells it. Plain data and
// the rules for changing it; no network and no window, so it can be tested.
namespace PortalAccount {

// What somebody plays, with enough to find the same thing here.
struct Game {
    QString name;
    QString minecraft;
    QString loader;  // fabric, quilt, forge, neoforge, or empty for none
    QString loaderVersion;
    QString pack;  // "modrinth:<project>:<version>" and the like; empty when it came from nowhere
    // Of a pack shared through Modrinth: a word only its members can make out (sharedMark), and it is another one for
    // every person, so it says nothing to anybody else.
    QString mark = {};
    // A public server they are on, when they chose to show that.
    QString server = {};

    bool valid() const { return !minecraft.isEmpty(); }
    bool operator==(const Game& other) const = default;
    static Game read(const QJsonObject& from);
    QJsonObject json() const;
};

// "NeoForge" for neoforge; empty for none.
QString loaderTitle(const QString& loader);

struct Person {
    QString id;  // the Minecraft id, no dashes
    QString name;
    qint64 friendsSince = 0;
    enum class State { Offline, Open, Idle, Playing } state = State::Offline;
    qint64 since = 0;
    Game game;
    enum class Join { No, Open, Ask } join = Join::No;
    // The world they have open, told to those who may come in: its name (not to somebody who has to ask) and how many
    // friends are in it. Never who.
    QString world;
    int inside = 0;
    // False: the service lets them into a world open to friends only after a yes to them in particular.
    bool confirmed = true;
    // Up for a game until then, and for which; 0 when they did not say so.
    qint64 upUntil = 0;
    Game upGame;

    static Person read(const QJsonObject& from);
    void readPresence(const QJsonObject& from);
    bool operator==(const Person& other) const = default;
};

struct Request {
    QString id;
    QString name;
    qint64 created = 0;
    bool operator==(const Request& other) const = default;
};

struct Invite {
    QString id;
    QString from;
    QString name;
    QString kind;  // world, server or pack
    Game game;
    qint64 expires = 0;
    bool operator==(const Invite& other) const = default;
};

// A Modrinth friend who is waiting: they become a friend here once they do the same.
struct Imported {
    QString provider;
    QString remote;
    QString name;
    bool operator==(const Imported& other) const = default;
};

// A friend this player can compare statistics with: the service says so ("on") once they are one in their own launcher too.
struct Comparing {
    QString id;
    QString name;
    QString state;
    bool operator==(const Comparing& other) const = default;
};

class People {
   public:
    enum class Change { None, List, Presence };

    // Everything at once: the first message of the line, or the answer to GET /friends.
    void reset(const QJsonObject& all);
    void clear() { *this = People(); }
    // Whether the service has said who is on the list. Until then nobody on it means nothing.
    bool loaded() const { return m_loaded; }
    // Further requests, past the first page. True when any of them was new.
    bool more(const QJsonArray& incoming);
    // One message of the line. None when it is about something else or changed nothing.
    Change apply(const QJsonObject& message);
    // Nobody can be called online once the line is down.
    void lineLost();

    const QList<Person>& friends() const { return m_friends; }
    const QList<Request>& incoming() const { return m_incoming; }
    const QList<Request>& outgoing() const { return m_outgoing; }
    const QList<Request>& blocked() const { return m_blocked; }
    const QList<Imported>& imported() const { return m_imported; }
    QList<Invite> invites(qint64 now) const;
    const QList<Comparing>& comparing() const { return m_comparing; }
    // How it stands with one friend now; an empty state takes them off.
    void setComparing(const Comparing& one);
    const Person* find(const QString& id) const;
    // A name for any id that is known in whatever way.
    QString nameOf(const QString& id) const;

   private:
    bool m_loaded = false;
    QList<Person> m_friends;
    // Where each friend is in the list, made again when somebody joins or leaves it. A list of 500 is asked
    // about for every one of its rows, so looking through it each time adds up.
    mutable QHash<QString, qsizetype> m_where;
    mutable bool m_whereKnown = false;
    QList<Request> m_incoming;
    QList<Request> m_outgoing;
    QList<Request> m_blocked;
    QList<Imported> m_imported;
    QList<Invite> m_invites;
    QList<Comparing> m_comparing;
};

}  // namespace PortalAccount
