// SPDX-License-Identifier: GPL-3.0-only
#include "People.h"

#include <algorithm>

namespace PortalAccount {

namespace {

QString text(const QJsonObject& from, const char* key)
{
    return from.value(QLatin1String(key)).toString();
}
qint64 number(const QJsonObject& from, const char* key)
{
    return static_cast<qint64>(from.value(QLatin1String(key)).toDouble());
}

// The invites this launcher has a screen for. Any other kind is not shown and cannot be accepted: an invite
// starts the game, and nothing a friend sends may start it somewhere the person was never shown.
bool offered(const Invite& invite)
{
    return invite.kind == QLatin1String("world") || invite.kind == QLatin1String("pack");
}

template <typename T>
bool dropById(QList<T>& list, const QString& id)
{
    return list.removeIf([&](const T& entry) { return entry.id == id; }) > 0;
}

}  // namespace

QString loaderTitle(const QString& loader)
{
    if (loader == QLatin1String("fabric"))
        return QStringLiteral("Fabric");
    if (loader == QLatin1String("quilt"))
        return QStringLiteral("Quilt");
    if (loader == QLatin1String("forge"))
        return QStringLiteral("Forge");
    if (loader == QLatin1String("neoforge"))
        return QStringLiteral("NeoForge");
    return {};
}

Game Game::read(const QJsonObject& from)
{
    return { text(from, "name"), text(from, "minecraft"), text(from, "loader"), text(from, "loaderVersion"), text(from, "pack"), text(from, "mark"), text(from, "server") };
}

QJsonObject Game::json() const
{
    QJsonObject out{ { QStringLiteral("name"), name },
                     { QStringLiteral("minecraft"), minecraft },
                     { QStringLiteral("loader"), loader },
                     { QStringLiteral("loaderVersion"), loaderVersion },
                     { QStringLiteral("pack"), pack } };
    if (!mark.isEmpty())
        out.insert(QStringLiteral("mark"), mark);
    if (!server.isEmpty())
        out.insert(QStringLiteral("server"), server);
    return out;
}

void Person::readPresence(const QJsonObject& from)
{
    const QString now = text(from, "state");
    state = now == QLatin1String("playing") ? State::Playing
            : now == QLatin1String("idle")  ? State::Idle
            : now == QLatin1String("open")  ? State::Open
                                            : State::Offline;
    since = number(from, "since");
    game = state == State::Playing ? Game::read(from.value(QStringLiteral("game")).toObject()) : Game();
    const QString may = text(from, "join");
    join = state != State::Playing                ? Join::No
           : may == QLatin1String("open")         ? Join::Open
           : may == QLatin1String("ask")          ? Join::Ask
                                                  : Join::No;
    const QJsonObject room = join == Join::No ? QJsonObject() : from.value(QStringLiteral("world")).toObject();
    world = join == Join::Open ? text(room, "name").left(80) : QString();
    inside = std::clamp(room.value(QStringLiteral("inside")).toInt(), 0, 100);
}

Person Person::read(const QJsonObject& from)
{
    Person out;
    out.id = text(from, "id");
    out.name = text(from, "name");
    out.friendsSince = number(from, "friendsSince");
    // a service that does not say it lets every friend in
    out.confirmed = from.value(QStringLiteral("confirmed")).toBool(true);
    out.chat = text(from, "chat");
    out.readPresence(from);
    return out;
}

qint64 People::aheadOf(qint64 theirs, qint64 here)
{
    constexpr qint64 minute = 60 * 1000;
    return theirs > 0 ? qRound64(static_cast<double>(theirs - here) / minute) * minute : 0;
}

bool People::clockMoved(qint64 then, qint64 here, qint64 passed)
{
    return qAbs(here - then - passed) > 30 * 1000;
}

Person People::readPerson(const QJsonObject& from) const
{
    Person out = Person::read(from);
    if (out.since > 0)
        out.since -= m_ahead;
    return out;
}

Invite People::readInvite(const QJsonObject& from) const
{
    return { text(from, "id"),   text(from, "from"), text(from, "name"), text(from, "kind"), Game::read(from.value(QStringLiteral("game")).toObject()),
             number(from, "expires") - m_ahead };
}

Request People::readRequest(const QJsonObject& from) const
{
    Request out{ text(from, "id"), text(from, "name"), number(from, "created") };
    if (out.created > 0)
        out.created -= m_ahead;
    return out;
}

void People::clear()
{
    // Said once when the line opens, and as true of the lists that come after it.
    const bool each = m_eachInvite;
    const qint64 ahead = m_ahead;
    *this = People();
    m_eachInvite = each;
    m_ahead = ahead;
}

void People::reset(const QJsonObject& all)
{
    clear();
    m_loaded = true;
    for (const auto& value : all.value(QStringLiteral("friends")).toArray())
        m_friends.append(readPerson(value.toObject()));
    m_whereKnown = false;
    const auto requests = [&](const char* key, QList<Request>& into) {
        for (const auto& value : all.value(QLatin1String(key)).toArray())
            into.append(readRequest(value.toObject()));
    };
    requests("incoming", m_incoming);
    requests("outgoing", m_outgoing);
    requests("blocked", m_blocked);
    for (const auto& value : all.value(QStringLiteral("imported")).toArray()) {
        const QJsonObject entry = value.toObject();
        m_imported.append({ text(entry, "provider"), text(entry, "remote"), text(entry, "name") });
    }
    for (const auto& value : all.value(QStringLiteral("invites")).toArray())
        if (const Invite invite = readInvite(value.toObject()); offered(invite))
            m_invites.append(invite);
    for (const auto& value : all.value(QStringLiteral("compares")).toArray()) {
        const QJsonObject entry = value.toObject();
        setComparing({ text(entry, "id"), text(entry, "name"), text(entry, "state") });
    }
}

void People::setComparing(const Comparing& one)
{
    dropById(m_comparing, one.id);
    if (!one.id.isEmpty() && one.state == QLatin1String("on"))
        m_comparing.append(one);
}

bool People::more(const QJsonArray& incoming)
{
    bool any = false;
    for (const auto& value : incoming) {
        const Request one = readRequest(value.toObject());
        const bool known = std::any_of(m_incoming.cbegin(), m_incoming.cend(), [&one](const Request& have) { return have.id == one.id; });
        if (one.id.isEmpty() || known)
            continue;
        m_incoming.append(one);
        any = true;
    }
    return any;
}

People::Change People::apply(const QJsonObject& message)
{
    const QString kind = text(message, "t");
    const QString id = text(message, "id");
    if (kind == QLatin1String("hello")) {
        m_eachInvite = message.value(QStringLiteral("eachInvite")).toBool();
        reset(message);
        return Change::List;
    }
    if (kind == QLatin1String("presence")) {
        const Person* known = find(id);
        if (!known)
            return Change::None;
        Person& person = m_friends[known - m_friends.constData()];
        const Person before = person;
        person.readPresence(message);
        if (person.since > 0)
            person.since -= m_ahead;
        return person == before ? Change::None : Change::Presence;
    }
    // Messages were switched on or off, by them or for everybody, or they have a Portal that knows them now.
    if (kind == QLatin1String("chat.can")) {
        const Person* known = find(id);
        if (!known || known->chat == text(message, "chat"))
            return Change::None;
        m_friends[known - m_friends.constData()].chat = text(message, "chat");
        return Change::Presence;
    }
    if (kind == QLatin1String("chat.off")) {
        for (Person& person : m_friends)
            person.chat.clear();
        return Change::Presence;
    }
    if (kind == QLatin1String("friend")) {
        dropById(m_incoming, id);
        dropById(m_outgoing, id);
        dropById(m_friends, id);
        m_friends.append(readPerson(message));
        m_whereKnown = false;
        return Change::List;
    }
    if (kind == QLatin1String("friend.gone")) {
        m_invites.removeIf([&](const Invite& invite) { return invite.from == id; });
        dropById(m_comparing, id);
        m_whereKnown = false;
        return dropById(m_friends, id) ? Change::List : Change::None;
    }
    if (kind == QLatin1String("request")) {
        dropById(m_incoming, id);
        m_incoming.prepend(readRequest(message));
        return Change::List;
    }
    // theirs, or one sent from here that was taken back on another PC
    if (kind == QLatin1String("request.gone")) {
        const bool theirs = dropById(m_incoming, id);
        return dropById(m_outgoing, id) || theirs ? Change::List : Change::None;
    }
    if (kind == QLatin1String("invite")) {
        const Invite invite = readInvite(message);
        if (!offered(invite))
            return Change::None;
        // A newer one from the same person to the same thing takes the place of the old. A pack goes by its name: the link
        // is another one in every invite.
        m_invites.removeIf([&](const Invite& old) {
            const bool same = old.kind == invite.kind && (invite.kind != QLatin1String("pack") || old.game.name == invite.game.name);
            return old.from == invite.from && (same || !m_eachInvite);
        });
        m_invites.prepend(invite);
        return Change::List;
    }
    // it does not change the list of friends; whoever shows it listens for the message itself
    if (kind == QLatin1String("compare")) {
        setComparing({ id, text(message, "name"), text(message, "state") });
        return Change::None;
    }
    // taken back by whoever sent it, or (said by this launcher to itself) answered
    if (kind == QLatin1String("invite.gone") || kind == QLatin1String("invite.done"))
        return dropById(m_invites, id) ? Change::List : Change::None;
    return Change::None;
}

void People::lineLost()
{
    for (Person& person : m_friends)
        person.readPresence({});
}

QList<Invite> People::invites(qint64 now) const
{
    QList<Invite> out;
    std::copy_if(m_invites.begin(), m_invites.end(), std::back_inserter(out), [&](const Invite& invite) { return invite.expires > now; });
    return out;
}

const Person* People::find(const QString& id) const
{
    if (!m_whereKnown) {
        m_where.clear();
        m_where.reserve(m_friends.size());
        for (qsizetype i = 0; i < m_friends.size(); i++)
            m_where.insert(m_friends.at(i).id, i);
        m_whereKnown = true;
    }
    const auto at = m_where.constFind(id);
    return at == m_where.constEnd() ? nullptr : &m_friends.at(*at);
}

QString People::nameOf(const QString& id) const
{
    if (const Person* person = find(id))
        return person->name;
    for (const auto* list : { &m_incoming, &m_outgoing, &m_blocked }) {
        for (const Request& entry : *list) {
            if (entry.id == id)
                return entry.name;
        }
    }
    return {};
}

}  // namespace PortalAccount
