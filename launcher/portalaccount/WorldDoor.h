// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonValue>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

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
    // That yes taken back before they came. Nothing is held against them: they come in or ask as anybody else would.
    void unwelcome(const QString& id) { m_welcome.remove(id); }
    // Sent away: they ask from now on, whatever was said before.
    void sendAway(const QString& id);
    // The list as the service has it now. Whoever has gone from it is not known any more, also when that happened on
    // another PC or on the website: being on it again takes adding them again. True when that changed what is kept.
    bool follow(const People& people);

    // The world that is open is one friends keep going together: only these come in, whoever else may otherwise. Nothing:
    // any world of the player's own.
    void setOnly(const std::optional<QSet<QString>>& only) { m_only = only; }
    // Whether they may be in this world at all. Asked before every yes, the player's own included.
    bool allows(const QString& id) const { return !m_only || m_only->contains(id); }

    // What the person chose: "friends", "ask", "list" or "off". Until it is said nobody comes in. "off" takes back every
    // yes that was given: opened again, everybody asks again, and who was sent away still does as well. With "list" the
    // `people` on it come straight in, picked by hand for this very world, and nobody else can even ask.
    void setAudience(const QString& audience, const QSet<QString>& people = {});
    // Whether they come in without a question.
    bool straightIn(const QString& id) const;
    // Who the service is told may come. With "friends" chosen and somebody on the list who has to ask, it is "ask", so
    // that they can: the launcher answers yes for everybody else by itself.
    QString told(const People& people) const;
    // With "list": whom the service is told, the ones who come straight in.
    QStringList toldList(const People& people) const;

   private:
    QString m_audience = QStringLiteral("off");
    QSet<QString> m_list;
    QSet<QString> m_known;
    // Of those, who has not been seen on the list yet: added here, and the other side did not answer so far.
    QSet<QString> m_coming;
    // On the list without a yes that a launcher gave. A question is what gets them one.
    QSet<QString> m_unconfirmed;
    QSet<QString> m_asked;
    QSet<QString> m_welcome;
    QSet<QString> m_away;
    std::optional<QSet<QString>> m_only;
};

}  // namespace PortalAccount
