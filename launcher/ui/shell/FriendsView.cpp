// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsView.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

#include "FriendsBackend.h"
#include "portalsocial/PlaySessions.h"
#include "ShellWindow.h"

namespace Portal {

Friends* FriendsView::s_source = nullptr;

// A view made by QML reads the friends of the window it is made in.
FriendsView::FriendsView(QObject* parent) : FriendsView(s_source ? s_source : Friends::forWindow(Window::active()), parent) {}

FriendsView::FriendsView(Friends* source, QObject* parent) : QAbstractListModel(parent), m_source(source)
{
    connectSource();
    rebuild(false);
}

void FriendsView::connectSource()
{
    if (!m_source)
        return;
    connect(m_source, &Friends::changed, this, [this] { rebuild(true); });
    // Another account, or none, is a different list altogether.
    connect(m_source, &Friends::sessionChanged, this, [this] { rebuild(false); });
}

int FriendsView::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QHash<int, QByteArray> FriendsView::roleNames() const
{
    return { { KeyRole, "key" },
             { KindRole, "kind" },
             { SectionRole, "section" },
             { CountRole, "count" },
             { FoldedRole, "folded" },
             { UserIdRole, "userId" },
             { NameRole, "name" },
             { AvatarRole, "avatar" },
             { MinecraftNameRole, "minecraftName" },
             { MinecraftUuidRole, "minecraftUuid" },
             { PresenceRole, "presence" },
             { PlayingRole, "playing" },
             { InstanceIdRole, "instanceId" },
             { InviteIdRole, "inviteId" },
             { ServerRole, "server" },
             { SinceRole, "since" },
             { LastSeenRole, "lastSeen" },
             { FlashAtRole, "flashAt" },
             { MembersRole, "members" },
             { WorldRole, "world" },
             { DetailRole, "detail" },
             { ArtIdRole, "artId" },
             { PublicPackRole, "publicPack" },
             { IdleRole, "idle" },
             { GoneRole, "gone" },
             { NickRole, "nick" },
             { FavoriteRole, "favorite" },
             { BellRole, "bell" } };
}

QVariant FriendsView::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row& row = m_rows.at(index.row());
    switch (role) {
        case KeyRole: return row.key;
        case KindRole: return row.kind;
        case SectionRole: return row.section;
        case CountRole: return row.count;
        case FoldedRole: return row.folded;
        case UserIdRole: return row.userId;
        case NameRole: return row.name;
        case AvatarRole: return row.avatar;
        case MinecraftNameRole: return row.minecraftName;
        case MinecraftUuidRole: return row.minecraftUuid;
        case PresenceRole: return row.presence;
        case PlayingRole: return row.playing;
        case InstanceIdRole: return row.instanceId;
        case InviteIdRole: return row.inviteId;
        case ServerRole: return row.server;
        case SinceRole: return row.since;
        case LastSeenRole: return row.lastSeen;
        case FlashAtRole: return row.flashAt;
        case MembersRole: return row.members;
        case WorldRole: return row.world;
        case DetailRole: return row.detail;
        case ArtIdRole: return row.artId;
        case PublicPackRole: return row.publicPack;
        case IdleRole: return row.idle;
        case GoneRole: return row.gone;
        case NickRole: return row.nick;
        case FavoriteRole: return row.favorite;
        case BellRole: return row.bell;
        default: return {};
    }
}

QVariantMap FriendsView::toMap(const Row& row)
{
    return QVariantMap{ { QStringLiteral("key"), row.key },
                        { QStringLiteral("kind"), row.kind },
                        { QStringLiteral("section"), row.section },
                        { QStringLiteral("count"), row.count },
                        { QStringLiteral("folded"), row.folded },
                        { QStringLiteral("userId"), row.userId },
                        { QStringLiteral("name"), row.name },
                        { QStringLiteral("avatar"), row.avatar },
                        { QStringLiteral("minecraftName"), row.minecraftName },
                        { QStringLiteral("minecraftUuid"), row.minecraftUuid },
                        { QStringLiteral("presence"), row.presence },
                        { QStringLiteral("playing"), row.playing },
                        { QStringLiteral("instanceId"), row.instanceId },
                        { QStringLiteral("inviteId"), row.inviteId },
                        { QStringLiteral("server"), row.server },
                        { QStringLiteral("since"), row.since },
                        { QStringLiteral("lastSeen"), row.lastSeen },
                        { QStringLiteral("flashAt"), row.flashAt },
                        { QStringLiteral("members"), row.members },
                        { QStringLiteral("world"), row.world },
                        { QStringLiteral("detail"), row.detail },
                        { QStringLiteral("artId"), row.artId },
                        { QStringLiteral("publicPack"), row.publicPack },
                        { QStringLiteral("idle"), row.idle },
                        { QStringLiteral("gone"), row.gone },
                        { QStringLiteral("nick"), row.nick },
                        { QStringLiteral("favorite"), row.favorite },
                        { QStringLiteral("bell"), row.bell } };
}

QVariant FriendsView::get(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return QVariant::fromValue(static_cast<QObject*>(nullptr));
    return toMap(m_rows.at(row));
}

int FriendsView::indexOfUser(const QString& userId) const
{
    for (int i = 0; i < m_rows.size(); i++) {
        const Row& row = m_rows.at(i);
        if (row.kind == QLatin1String("friend") && row.userId == userId)
            return i;
        if (row.kind == QLatin1String("session")) {
            for (const QVariant& member : row.members) {
                if (member.toMap().value(QStringLiteral("userId")).toString() == userId)
                    return i;
            }
        }
    }
    return -1;
}

void FriendsView::setSearch(const QString& search)
{
    if (search == m_search)
        return;
    m_search = search;
    m_words = search.toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    emit searchChanged();
    rebuild(false);
}

void FriendsView::setLead(const QString& userId)
{
    if (userId == m_lead)
        return;
    m_lead = userId;
    emit leadChanged();
    rebuild(true);
}

void FriendsView::setPeople(bool on)
{
    if (on == m_people)
        return;
    m_people = on;
    emit peopleChanged();
    rebuild(false);
}

void FriendsView::setLabel(const QString& label)
{
    if (label == m_label)
        return;
    m_label = label;
    emit labelChanged();
    rebuild(false);
}

void FriendsView::setFolded(const QString& section, bool value)
{
    m_folded.insert(section, value);
    emit foldedChanged();
    rebuild(false);
}

QString FriendsView::title(const QString& section) const
{
    if (section == QLatin1String("playing"))
        return m_people ? tr("Playing") : tr("In game now");
    if (section == QLatin1String("online"))
        return tr("Online");
    // With the presence socket down nobody can be called offline.
    return m_source && !m_source->presenceKnown() ? tr("Friends") : tr("Offline");
}

bool FriendsView::matches(const QString& name, const QString& playing) const
{
    if (m_words.isEmpty())
        return true;
    const QString hay = (name + QLatin1Char(' ') + playing).toLower();
    return std::all_of(m_words.begin(), m_words.end(), [&](const QString& word) { return hay.contains(word); });
}

QList<FriendsView::Row> FriendsView::wanted()
{
    QList<QVariantMap> playing;
    QList<QVariantMap> online;
    QList<QVariantMap> offline;
    if (m_source && m_source->signedIn()) {
        for (const QVariant& value : m_source->all()) {
            const QVariantMap person = value.toMap();
            if (m_label == QLatin1String("*") ? !person.value(QStringLiteral("favorite")).toBool()
                                              : !m_label.isEmpty() && !person.value(QStringLiteral("labels")).toStringList().contains(m_label))
                continue;
            if (!matches(person.value(QStringLiteral("name")).toString() + QLatin1Char(' ') + person.value(QStringLiteral("nick")).toString() + QLatin1Char(' ') + person.value(QStringLiteral("minecraftName")).toString(), person.value(QStringLiteral("playing")).toString()))
                continue;
            const QString presence = person.value(QStringLiteral("presence")).toString();
            (presence == QLatin1String("playing") ? playing : presence == QLatin1String("online") ? online : offline).append(person);
        }
    }
    m_matchCount = static_cast<int>(playing.size() + online.size() + offline.size());

    const auto called = [](const QVariantMap& person) {
        const QString nick = person.value(QStringLiteral("nick")).toString();
        return nick.isEmpty() ? person.value(QStringLiteral("name")).toString() : nick;
    };
    const auto byName = [&](const QVariantMap& a, const QVariantMap& b) { return called(a).compare(called(b), Qt::CaseInsensitive) < 0; };
    std::sort(online.begin(), online.end(), byName);
    std::sort(offline.begin(), offline.end(), [&](const QVariantMap& a, const QVariantMap& b) {
        const double la = a.value(QStringLiteral("lastSeen")).toDouble();
        const double lb = b.value(QStringLiteral("lastSeen")).toDouble();
        return la != lb ? la > lb : byName(a, b);
    });
    // Favourites first in each section, in the order they had.
    const auto dearer = [](const QVariantMap& a, const QVariantMap& b) { return a.value(QStringLiteral("favorite")).toBool() && !b.value(QStringLiteral("favorite")).toBool(); };
    std::stable_sort(online.begin(), online.end(), dearer);
    std::stable_sort(offline.begin(), offline.end(), dearer);

    const double now = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    QList<Row> out;
    QHash<QString, QString> seen;
    const struct {
        const char* section;
        const QList<QVariantMap>* list;
    } sections[] = { { "playing", &playing }, { "online", &online }, { "offline", &offline } };
    for (const auto& section : sections) {
        if (section.list->isEmpty())
            continue;
        const QString name = QString::fromLatin1(section.section);
        const bool folded = m_folded.value(name).toBool() && m_search.isEmpty() && m_label.isEmpty();
        Row header;
        header.key = QStringLiteral("section:") + name;
        header.kind = QStringLiteral("header");
        header.section = name;
        header.count = static_cast<int>(section.list->size());
        header.folded = folded;
        header.name = title(name);
        out.append(header);
        QList<Row> people;
        for (const QVariantMap& person : *section.list) {
            Row row;
            row.key = person.value(QStringLiteral("userId")).toString();
            row.kind = QStringLiteral("friend");
            row.section = name;
            row.userId = row.key;
            row.name = person.value(QStringLiteral("name")).toString();
            row.avatar = person.value(QStringLiteral("avatar")).toString();
            row.minecraftName = person.value(QStringLiteral("minecraftName")).toString();
            row.minecraftUuid = person.value(QStringLiteral("minecraftUuid")).toString();
            row.presence = person.value(QStringLiteral("presence")).toString();
            row.playing = person.value(QStringLiteral("playing")).toString();
            row.instanceId = person.value(QStringLiteral("instanceId")).toString();
            row.inviteId = person.value(QStringLiteral("inviteId")).toString();
            row.server = person.value(QStringLiteral("server")).toString();
            row.since = person.value(QStringLiteral("since")).toInt();
            row.lastSeen = person.value(QStringLiteral("lastSeen")).toDouble();
            row.world = person.value(QStringLiteral("world")).toString();
            row.detail = person.value(QStringLiteral("detail")).toString();
            row.artId = person.value(QStringLiteral("artId")).toString();
            row.publicPack = person.value(QStringLiteral("publicPack")).toString();
            row.idle = person.value(QStringLiteral("idle")).toBool();
            row.gone = person.value(QStringLiteral("gone")).toBool();
            row.nick = person.value(QStringLiteral("nick")).toString();
            row.favorite = person.value(QStringLiteral("favorite")).toBool();
            row.bell = person.value(QStringLiteral("bell")).toBool();
            const auto was = m_lastPresence.constFind(row.key);
            row.flashAt = was != m_lastPresence.constEnd() && *was != row.presence ? now : 0;
            seen.insert(row.key, row.presence);
            if (name == QLatin1String("playing"))
                row.packId = person.value(QStringLiteral("packId")).toString();
            people.append(row);
        }
        if (folded)
            continue;
        if (name == QLatin1String("playing")) {
            QList<Row> sessions = sessionRows(people);
            // The one most worth joining leads; the others keep their order behind it.
            std::stable_partition(sessions.begin(), sessions.end(), [this](const Row& session) {
                return std::any_of(session.members.cbegin(), session.members.cend(),
                                   [this](const QVariant& member) { return member.toMap().value(QStringLiteral("userId")).toString() == m_lead; });
            });
            if (m_people) {
                QHash<QString, Row> byId;
                for (const Row& row : people)
                    byId.insert(row.userId, row);
                for (const Row& session : sessions) {
                    for (const QVariant& member : session.members)
                        out.append(byId.value(member.toMap().value(QStringLiteral("userId")).toString()));
                }
            } else {
                out.append(sessions);
            }
        } else {
            out.append(people);
        }
    }
    m_lastPresence = seen;
    return out;
}

QList<FriendsView::Row> FriendsView::sessionRows(const QList<Row>& people)
{
    QList<PortalSocial::PlayingPerson> playing;
    QHash<QString, const Row*> byId;
    for (const Row& row : people) {
        playing.append({ row.userId, row.name, row.playing, row.packId, row.instanceId, row.inviteId, row.server, row.world });
        byId.insert(row.userId, &row);
    }
    QList<Row> out;
    for (const PortalSocial::PlaySession& session : PortalSocial::groupSessions(playing)) {
        Row row;
        row.key = QStringLiteral("session:") + session.key;
        row.kind = QStringLiteral("session");
        row.section = QStringLiteral("playing");
        row.presence = QStringLiteral("playing");
        row.name = session.title;
        row.playing = session.title;
        row.instanceId = session.instanceId;
        row.inviteId = session.inviteId;
        row.server = session.server;
        row.world = session.world;
        row.count = static_cast<int>(session.userIds.size());
        for (const QString& userId : session.userIds) {
            const Row* person = byId.value(userId);
            if (row.userId.isEmpty())
                row.userId = userId;
            if (row.detail.isEmpty())
                row.detail = person->detail;
            if (row.artId.isEmpty())
                row.artId = person->artId;
            if (row.publicPack.isEmpty())
                row.publicPack = person->publicPack;
            row.since = std::max(row.since, person->since);
            // Whoever just came in washes the whole card once.
            row.flashAt = std::max(row.flashAt, person->flashAt);
            row.members.append(QVariantMap{ { QStringLiteral("userId"), person->userId },
                                            { QStringLiteral("name"), person->nick.isEmpty() ? person->name : person->nick },
                                            { QStringLiteral("avatar"), person->avatar },
                                            { QStringLiteral("minecraftName"), person->minecraftName },
                                            { QStringLiteral("minecraftUuid"), person->minecraftUuid } });
        }
        out.append(row);
    }
    return out;
}

bool FriendsView::same(const Row& a, const Row& b)
{
    return a.key == b.key && a.kind == b.kind && a.section == b.section && a.count == b.count && a.folded == b.folded && a.userId == b.userId &&
           a.name == b.name && a.avatar == b.avatar && a.minecraftName == b.minecraftName && a.minecraftUuid == b.minecraftUuid && a.presence == b.presence && a.playing == b.playing && a.instanceId == b.instanceId &&
           a.inviteId == b.inviteId && a.server == b.server && a.since == b.since && a.lastSeen == b.lastSeen && a.flashAt == b.flashAt && a.members == b.members && a.world == b.world &&
           a.detail == b.detail && a.artId == b.artId && a.publicPack == b.publicPack && a.idle == b.idle && a.gone == b.gone &&
           a.nick == b.nick && a.favorite == b.favorite && a.bell == b.bell;
}

void FriendsView::rebuild(bool inPlace)
{
    const int before = count();
    const int matchBefore = m_matchCount;
    const QList<Row> target = wanted();

    QSet<QString> known;
    for (const Row& row : std::as_const(m_rows))
        known.insert(row.key);
    qsizetype shared = 0;
    for (const Row& row : target)
        shared += known.contains(row.key) ? 1 : 0;

    // A different list altogether (another account, a new search) is replaced in one go; moving
    // rows only makes sense for small changes.
    if (!inPlace || m_rows.isEmpty() || static_cast<double>(shared) < static_cast<double>(std::max(target.size(), m_rows.size())) * 0.6) {
        m_settled = false;
        emit settledChanged();
        beginResetModel();
        m_rows = target;
        endResetModel();
        m_settled = true;
        emit settledChanged();
    } else {
        QStringList live;
        for (const Row& row : std::as_const(m_rows))
            live.append(row.key);
        QSet<QString> want;
        for (const Row& row : target)
            want.insert(row.key);

        for (int i = static_cast<int>(live.size()) - 1; i >= 0; i--) {
            if (want.contains(live.at(i)))
                continue;
            beginRemoveRows(QModelIndex(), i, i);
            m_rows.removeAt(i);
            endRemoveRows();
            live.removeAt(i);
        }
        for (int i = 0; i < target.size(); i++) {
            const QString& key = target.at(i).key;
            if (i >= live.size() || live.at(i) != key) {
                const int from = static_cast<int>(live.indexOf(key, i + 1));
                if (from >= 0) {
                    beginMoveRows(QModelIndex(), from, from, QModelIndex(), i);
                    m_rows.move(from, i);
                    endMoveRows();
                    live.move(from, i);
                } else {
                    beginInsertRows(QModelIndex(), i, i);
                    m_rows.insert(i, target.at(i));
                    endInsertRows();
                    live.insert(i, key);
                    continue;
                }
            }
            if (!same(m_rows.at(i), target.at(i))) {
                m_rows[i] = target.at(i);
                emit dataChanged(index(i), index(i));
            }
        }
    }
    if (before != count() || matchBefore != m_matchCount)
        emit countChanged();
}

}  // namespace Portal
