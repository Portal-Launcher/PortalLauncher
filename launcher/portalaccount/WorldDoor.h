// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonValue>
#include <QList>
#include <QSet>
#include <QString>

#include "People.h"

// Who comes into the world here without a question. The service keeps the friends list; that somebody on it is really
// a friend of the person at this PC is remembered here, from what they did in this launcher. Plain data and rules, no
// network and no window, so it can be tested.
namespace PortalAccount {

class WorldDoor {
   public:
    // What is kept on this PC for an account. Where nothing is kept yet the account was in use here before this was
    // remembered, and whoever is on its list then counts as known. What was kept can also have been lost with its file,
    // so somebody the service says never got a yes in a launcher does not.
    static WorldDoor read(const QJsonValue& kept, const People& people);
    QJsonValue json() const;

    // The person here added them, accepted them, asked them in or let them in for good.
    void meet(const QString& id);
    // Added by name: the id comes with the list. True when somebody on it was met that way.
    void asked(const QString& name);
    bool recognise(const People& people);
    // Taken off the list here. Being on it again takes adding them again.
    void forget(const QString& id);
    bool knows(const QString& id) const { return m_known.contains(id); }

    // ---- for as long as one world is played
    void newWorld();
    // A yes to them in particular: an invite, or an answer to their question.
    void welcome(const QString& id);
    // Sent away: they ask from now on, whatever was said before.
    void sendAway(const QString& id);
    // The door was closed to everybody. Opened again, everybody asks again; who was sent away still does as well.
    void takeBack() { m_welcome.clear(); }
    // Not a friend any more.
    void keepOnly(const People& people);

    // Whether they come in without a question. `audience` is what the person chose.
    bool straightIn(const QString& id, const QString& audience) const;
    // Who the service is told may come. With "friends" chosen and somebody on the list who has to ask, it is "ask", so
    // that they can: the launcher answers yes for everybody else by itself.
    QString told(const QString& audience, const People& people) const;

   private:
    QSet<QString> m_known;
    QSet<QString> m_asked;
    QSet<QString> m_welcome;
    QSet<QString> m_away;
};

}  // namespace PortalAccount
