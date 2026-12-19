// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace PortalSocial {

// A friend who is in game, as far as the friends list knows it.
struct PlayingPerson {
    QString userId;
    QString name;
    QString playing;     // what the presence socket says they are playing
    QString packId;      // the shared pack it matched, if any
    QString instanceId;  // your copy of it, if any
    QString inviteId;    // an invite to it waiting for you, if any
    QString server;      // the pack's shared server, if it has one
    QString world;       // "open" or "ask" when you can come into the world they are in
};

// Everyone playing the same thing. The pack, your copy, the invite and the server are the
// first of the people in it who has one; they all come from the same match, so they agree.
struct PlaySession {
    QString key;
    QString title;
    QString packId;
    QString instanceId;
    QString inviteId;
    QString server;
    QString world;
    QStringList userIds;  // by name

    bool startsNow() const { return !instanceId.isEmpty(); }
    bool installs() const { return instanceId.isEmpty() && !inviteId.isEmpty(); }
};

// What makes two people be in the same session: a world you can come into is one of its own,
// since Join has to lead to one person. Then the same shared pack, else the same one of
// your instances, else the same name for what they play, read loosely (case and spacing).
QString sessionKey(const PlayingPerson& person);

// Groups people in game into sessions. Ones you can start right away come first, then the
// ones an invite installs, then the rest; bigger sessions before smaller, then by title.
QList<PlaySession> groupSessions(const QList<PlayingPerson>& people);

}  // namespace PortalSocial
