// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Portal {

class Friends;

// The friends list as the page shows it: filtered, split into In game, Online and Offline, and
// flattened into rows. It is the model itself. A change to the friends reaches the list as the
// smallest set of inserted, removed, moved and changed rows, so a list can animate someone
// changing status instead of being rebuilt.
//
// Roles of a row: key, kind ("header", "session" or "friend"), section, count, folded, userId,
// name, avatar, presence, playing, instanceId, inviteId, server, since, lastSeen, flashAt, members,
// world, detail, artId, idle.
//
// Who is in game is not listed person by person: everyone playing the same thing is one
// "session" row, named for what they play, with the people in members ({ userId, name, avatar,
// minecraftName, minecraftUuid }) and the first of them in userId. Its count is how many. With `people` on,
// the same people stand in the same order as "friend" rows.
class FriendsView : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    // Only people with this label; "*" for favourites, empty for everybody.
    Q_PROPERTY(QString label READ label WRITE setLabel NOTIFY labelChanged)
    // The friend whose game stands first among the ones being played: the one most worth joining.
    Q_PROPERTY(QString lead READ lead WRITE setLead NOTIFY leadChanged)
    // Everybody has a row of their own, also those in game: whoever plays together stands together, and there are no
    // "session" rows.
    Q_PROPERTY(bool people READ people WRITE setPeople NOTIFY peopleChanged)
    Q_PROPERTY(QVariantMap folded READ folded NOTIFY foldedChanged)
    Q_PROPERTY(QAbstractItemModel* rows READ rows CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY countChanged)
    // False while the list is being replaced as a whole (a search, signing in); a view skips
    // its move animations then.
    Q_PROPERTY(bool settled READ settled NOTIFY settledChanged)

   public:
    enum Role {
        KeyRole = Qt::UserRole + 1,
        KindRole,
        SectionRole,
        CountRole,
        FoldedRole,
        UserIdRole,
        NameRole,
        AvatarRole,
        MinecraftNameRole,
        MinecraftUuidRole,
        PresenceRole,
        PlayingRole,
        InstanceIdRole,
        InviteIdRole,
        ServerRole,
        SinceRole,
        LastSeenRole,
        FlashAtRole,
        MembersRole,
        WorldRole,
        DetailRole,
        ArtIdRole,
        PublicPackRole,
        IdleRole,
        GoneRole,
        NickRole,
        FavoriteRole,
        BellRole
    };

    // The one a QML-made view reads from.
    static void setSource(Friends* source) { s_source = source; }

    explicit FriendsView(QObject* parent = nullptr);
    explicit FriendsView(Friends* source, QObject* parent = nullptr);

    QString search() const { return m_search; }
    void setSearch(const QString& search);
    QString label() const { return m_label; }
    void setLabel(const QString& label);
    QString lead() const { return m_lead; }
    void setLead(const QString& userId);
    bool people() const { return m_people; }
    void setPeople(bool on);
    QVariantMap folded() const { return m_folded; }
    QAbstractItemModel* rows() { return this; }
    int count() const { return static_cast<int>(m_rows.size()); }
    int matchCount() const { return m_matchCount; }
    bool settled() const { return m_settled; }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void setFolded(const QString& section, bool value);
    Q_INVOKABLE int indexOfUser(const QString& userId) const;
    // The row as an object, or null.
    Q_INVOKABLE QVariant get(int row) const;

    // Applies what changed in the friends right now.
    void flush() { rebuild(true); }

   signals:
    void searchChanged();
    void labelChanged();
    void leadChanged();
    void peopleChanged();
    void foldedChanged();
    void countChanged();
    void settledChanged();

   private:
    struct Row {
        QString key;
        QString kind;
        QString section;
        int count = 0;
        bool folded = false;
        QString userId;
        QString name;
        QString avatar;
        QString nick;
        bool favorite = false;
        bool bell = false;
        QString minecraftName;
        QString minecraftUuid;
        QString presence;
        QString playing;
        QString instanceId;
        QString inviteId;
        QString server;
        int since = 0;
        double lastSeen = 0;
        double flashAt = 0;
        QVariantList members;
        QString world;   // "open" or "ask": you can come into the world they are in
        QString detail;  // "1.21.1 · Fabric", when the service says it
        QString artId;   // your own instance that looks like what they play, for its picture only
        // "modrinth:<project>:<version>" when what they play is a pack anybody can get.
        QString publicPack;
        bool idle = false;
        bool gone = false;  // the account behind them was deleted
        QString packId;  // only read while sessions are made
    };

    void connectSource();
    QList<Row> wanted();
    static QList<Row> sessionRows(const QList<Row>& people);
    bool matches(const QString& name, const QString& playing) const;
    QString title(const QString& section) const;
    void rebuild(bool inPlace);
    static bool same(const Row& a, const Row& b);
    static QVariantMap toMap(const Row& row);

    static Friends* s_source;

    QPointer<Friends> m_source;
    QString m_search;
    QString m_label;
    QString m_lead;
    QStringList m_words;
    bool m_people = false;
    QVariantMap m_folded;
    QList<Row> m_rows;
    QHash<QString, QString> m_lastPresence;
    int m_matchCount = 0;
    bool m_settled = true;
};

}  // namespace Portal
