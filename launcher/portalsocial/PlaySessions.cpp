// SPDX-License-Identifier: GPL-3.0-only
#include "PlaySessions.h"

#include <QHash>

#include <algorithm>

namespace PortalSocial {

QString sessionKey(const PlayingPerson& person)
{
    if (!person.world.isEmpty())
        return QStringLiteral("world:") + person.userId;
    if (!person.packId.isEmpty())
        return QStringLiteral("pack:") + person.packId;
    if (!person.instanceId.isEmpty())
        return QStringLiteral("instance:") + person.instanceId;
    return QStringLiteral("name:") + person.playing.simplified().toLower();
}

QList<PlaySession> groupSessions(const QList<PlayingPerson>& people)
{
    QList<PlayingPerson> sorted = people;
    std::stable_sort(sorted.begin(), sorted.end(), [](const PlayingPerson& a, const PlayingPerson& b) {
        const int byName = a.name.compare(b.name, Qt::CaseInsensitive);
        return byName != 0 ? byName < 0 : a.userId < b.userId;
    });

    QList<PlaySession> sessions;
    QHash<QString, qsizetype> at;
    for (const PlayingPerson& person : std::as_const(sorted)) {
        const QString key = sessionKey(person);
        auto found = at.constFind(key);
        if (found == at.constEnd()) {
            PlaySession session;
            session.key = key;
            session.title = person.playing.simplified();
            found = at.insert(key, sessions.size());
            sessions.append(session);
        }
        PlaySession& session = sessions[*found];
        session.userIds.append(person.userId);
        if (session.title.isEmpty())
            session.title = person.playing.simplified();
        if (session.packId.isEmpty())
            session.packId = person.packId;
        if (session.instanceId.isEmpty())
            session.instanceId = person.instanceId;
        if (session.inviteId.isEmpty())
            session.inviteId = person.inviteId;
        if (session.server.isEmpty())
            session.server = person.server;
        if (session.world.isEmpty())
            session.world = person.world;
    }

    const auto rank = [](const PlaySession& s) { return !s.world.isEmpty() ? 0 : s.startsNow() ? 1 : s.installs() ? 2 : 3; };
    std::stable_sort(sessions.begin(), sessions.end(), [&](const PlaySession& a, const PlaySession& b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        if (a.userIds.size() != b.userIds.size())
            return a.userIds.size() > b.userIds.size();
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    return sessions;
}

}  // namespace PortalSocial
