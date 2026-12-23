// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonDocument>
#include <QTest>

#include "portalsocial/SocialJson.h"

using namespace PortalSocial;

namespace {

QJsonDocument json(const char* text)
{
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(text), &error);
    if (error.error != QJsonParseError::NoError)
        qFatal("bad test json: %s", qPrintable(error.errorString()));
    return doc;
}

}  // namespace

class SocialJsonTest : public QObject {
    Q_OBJECT

   private slots:
    // "id" is the person the request was sent TO and "friend_id" is who sent it.
    void friend_list_reads_both_ends_of_a_request()
    {
        const auto list = parseFriendList(json(R"([
            { "id": "me", "friend_id": "alice", "accepted": true,  "created": "2026-05-01T10:00:00.000000Z" },
            { "id": "bob", "friend_id": "me",    "accepted": true,  "created": "2026-05-02T10:00:00.000000Z" },
            { "id": "me", "friend_id": "carol",  "accepted": false, "created": "2026-05-03T10:00:00.000000Z" },
            { "id": "dave", "friend_id": "me",   "accepted": false, "created": "2026-05-04T10:00:00.000000Z" }
        ])"),
                                          QStringLiteral("me"));
        QCOMPARE(list.size(), 4);

        // Sent by alice to me, already accepted: a friend.
        QCOMPARE(list[0].userId, QStringLiteral("alice"));
        QVERIFY(list[0].accepted);
        QVERIFY(!list[0].incoming);

        // Sent by me to bob, accepted: a friend, and the other end is bob.
        QCOMPARE(list[1].userId, QStringLiteral("bob"));
        QVERIFY(list[1].accepted);

        // Recipient is me, still open: carol asked me, so it waits for my answer.
        QCOMPARE(list[2].userId, QStringLiteral("carol"));
        QVERIFY(!list[2].accepted);
        QVERIFY(list[2].incoming);

        // I am the sender, still open: dave has not answered, so it is one I sent.
        QCOMPARE(list[3].userId, QStringLiteral("dave"));
        QVERIFY(!list[3].accepted);
        QVERIFY(!list[3].incoming);
    }

    void friend_list_dates()
    {
        const auto list = parseFriendList(json(R"([
            { "id": "me", "friend_id": "a", "accepted": false, "created": "2026-05-01T10:00:00Z" },
            { "id": "me", "friend_id": "b", "accepted": false, "created": "2026-05-01T10:00:00.250000Z" },
            { "id": "me", "friend_id": "c", "accepted": false },
            { "id": "me", "friend_id": "d", "accepted": false, "created": "last tuesday" }
        ])"),
                                          QStringLiteral("me"));
        QCOMPARE(list.size(), 4);
        QCOMPARE(list[0].sentAt, 1777629600000.0);
        QVERIFY(list[1].sentAt > list[0].sentAt);
        QCOMPARE(list[2].sentAt, 0.0);
        QCOMPARE(list[3].sentAt, 0.0);
    }

    void friend_list_skips_what_is_not_a_person()
    {
        const auto list = parseFriendList(json(R"([
            { "id": "me", "friend_id": "me", "accepted": true },
            { "id": "me", "accepted": true },
            { "friend_id": "", "id": "me" },
            "not an object",
            { "id": "me", "friend_id": "kept", "accepted": true }
        ])"),
                                          QStringLiteral("me"));
        QCOMPARE(list.size(), 1);
        QCOMPARE(list[0].userId, QStringLiteral("kept"));
    }

    void friend_list_keeps_the_accepted_line_when_there_are_two()
    {
        const auto list = parseFriendList(json(R"([
            { "id": "me", "friend_id": "x", "accepted": false },
            { "id": "x", "friend_id": "me", "accepted": true }
        ])"),
                                          QStringLiteral("me"));
        QCOMPARE(list.size(), 1);
        QVERIFY(list[0].accepted);
        QVERIFY(!list[0].incoming);
    }

    void friend_list_of_nothing()
    {
        QVERIFY(parseFriendList(json("[]"), QStringLiteral("me")).isEmpty());
        QVERIFY(parseFriendList(json("{}"), QStringLiteral("me")).isEmpty());
        QVERIFY(parseFriendList(QJsonDocument(), QStringLiteral("me")).isEmpty());
    }

    // The slashes in addresses are written the long JSON way: moc takes "//" inside a raw string for a comment.
    void users()
    {
        const auto users = parseUsers(json(R"([
            { "id": "alice", "username": "Alice", "avatar_url": "https:\/\/cdn.modrinth.com\/user\/alice\/a.png", "role": "developer" },
            { "id": "bob", "username": "bob_the_builder", "avatar_url": null },
            { "username": "no id" }
        ])"));
        QCOMPARE(users.size(), 2);
        QCOMPARE(users["alice"].username, QStringLiteral("Alice"));
        QCOMPARE(users["alice"].avatar, QStringLiteral("https://cdn.modrinth.com/user/alice/a.png"));
        QCOMPARE(users["bob"].username, QStringLiteral("bob_the_builder"));
        QVERIFY(users["bob"].avatar.isEmpty());
    }

    void invites_come_from_notifications()
    {
        const auto invites = parseInviteNotifications(json(R"([
            { "id": "n1", "type": "other", "body": { "type": "project_update" } },
            { "id": "n2", "created": "2026-05-04T08:00:00Z",
              "body": { "type": "shared_instance_invite", "shared_instance_id": "p1", "shared_instance_name": "Skyblock but cursed" } },
            { "id": "n3", "type": "shared_instance_invite", "body": { "shared_instance_id": "p2", "shared_instance_name": "   " } },
            { "id": "n4", "body": { "type": "shared_instance_invite", "shared_instance_id": "p1", "shared_instance_name": "Again" } },
            { "id": "n5", "body": { "type": "shared_instance_invite", "shared_instance_id": "p3", "shared_instance_name": "Already mine" } },
            { "id": "n6", "body": { "type": "shared_instance_invite", "shared_instance_name": "No id" } }
        ])"),
                                                 { QStringLiteral("p3") });
        QCOMPARE(invites.size(), 2);
        QCOMPARE(invites[0].instanceId, QStringLiteral("p1"));
        QCOMPARE(invites[0].name, QStringLiteral("Skyblock but cursed"));
        QCOMPARE(invites[0].notificationId, QStringLiteral("n2"));
        QVERIFY(invites[0].sentAt > 0);
        // A name that is only spaces falls back to something that can be shown.
        QCOMPARE(invites[1].instanceId, QStringLiteral("p2"));
        QVERIFY(!invites[1].name.trimmed().isEmpty());
    }

    void members_in_every_shape_the_service_has_been_read_as()
    {
        QCOMPARE(parseMemberIds(json(R"({ "users": [ { "id": "a" }, { "id": "b" } ] })")), (QStringList{ "a", "b" }));
        QCOMPARE(parseMemberIds(json(R"([ "a", "b", "a" ])")), (QStringList{ "a", "b" }));
        QCOMPARE(parseMemberIds(json(R"([ { "user_id": "a" }, { "id": "b" } ])")), (QStringList{ "a", "b" }));
        QVERIFY(parseMemberIds(json("{}")).isEmpty());
    }

    void owner_only_when_the_reply_says_so()
    {
        QCOMPARE(parseOwnerId(json(R"({ "owner_id": "o", "users": [ { "id": "o" }, { "id": "m" } ] })")), QStringLiteral("o"));
        QCOMPARE(parseOwnerId(json(R"({ "users": [ { "id": "m", "role": "member" }, { "id": "o", "role": "owner" } ] })")), QStringLiteral("o"));
        QVERIFY(parseOwnerId(json(R"({ "users": [ { "id": "m" }, { "id": "o" } ] })")).isEmpty());
        QVERIFY(parseOwnerId(json(R"([ "a", "b" ])")).isEmpty());
    }

    void remote_version()
    {
        const auto version = parseRemoteVersion(json(R"({
            "version": 8, "ready": true, "game_version": "1.21.1", "loader": "fabric", "loader_version": "0.16.10",
            "modrinth_ids": [ "v1", "v2" ],
            "external_files": [
                { "file_name": "spawn.zip", "file_type": "resourcepack", "url": "https:\/\/x\/y", "file_size": 2048 },
                { "file_name": "configs.zip", "file_type": "configs", "url": "https:\/\/x\/z" }
            ]
        })"));
        QVERIFY(version.has_value());
        QCOMPARE(version->version, 8);
        QVERIFY(version->ready);
        QCOMPARE(version->gameVersion, QStringLiteral("1.21.1"));
        QCOMPARE(version->loader, QStringLiteral("fabric"));
        QCOMPARE(version->modrinthIds, (QStringList{ "v1", "v2" }));
        QCOMPARE(version->externalFiles.size(), 2);
        QCOMPARE(version->externalFiles[0].size, 2048.0);
        QCOMPARE(version->externalFiles[1].size, -1.0);
        QCOMPARE(version->pushedAt, 0.0);
    }

    void remote_version_that_is_not_ready_or_not_there()
    {
        const auto unready = parseRemoteVersion(json(R"({ "version": 3, "ready": false })"));
        QVERIFY(unready.has_value());
        QVERIFY(!unready->ready);
        // Ready is assumed when the service does not say.
        QVERIFY(parseRemoteVersion(json(R"({ "version": 3 })"))->ready);
        QVERIFY(!parseRemoteVersion(json(R"({ "game_version": "1.21" })")).has_value());
        QVERIFY(!parseRemoteVersion(json("[]")).has_value());
    }

    void catalogue_replies()
    {
        const auto versions = parseVersions(json(R"([
            { "id": "v1", "project_id": "AANobbMI", "version_number": "0.6.13", "name": "Sodium 0.6.13",
              "files": [ { "filename": "other.jar", "primary": false }, { "filename": "sodium-0.6.13.jar", "primary": true, "hashes": { "sha1": "aaa" } } ] }
        ])"));
        QCOMPARE(versions.size(), 1);
        QCOMPARE(versions["v1"].projectId, QStringLiteral("AANobbMI"));
        QCOMPARE(versions["v1"].number, QStringLiteral("0.6.13"));
        QCOMPARE(versions["v1"].fileName, QStringLiteral("sodium-0.6.13.jar"));
        QCOMPARE(versions["v1"].sha1, QStringLiteral("aaa"));

        const auto titles = parseProjectTitles(json(R"([ { "id": "AANobbMI", "title": "Sodium" }, { "title": "no id" } ])"));
        QCOMPARE(titles.size(), 1);
        QCOMPARE(titles["AANobbMI"], QStringLiteral("Sodium"));

        const auto files = parseVersionFiles(json(R"({ "aaa": { "id": "v1" }, "bbb": { "name": "no id" } })"));
        QCOMPARE(files.size(), 1);
        QCOMPARE(files["aaa"], QStringLiteral("v1"));
    }

    void presence_follows_the_socket()
    {
        PresenceTable table;
        QVERIFY(table.apply(R"({ "type": "friend_statuses", "statuses": [
            { "user_id": "a", "profile_name": "Tinsley VS SERVER" }, { "user_id": "b", "profile_name": null }, { "user_id": 7, "profile_name": "Numbers" } ] })"));
        QVERIFY(table.online(QStringLiteral("a")));
        QCOMPARE(table.playing(QStringLiteral("a")), QStringLiteral("Tinsley VS SERVER"));
        // Online and not in a pack.
        QVERIFY(table.online(QStringLiteral("b")));
        QVERIFY(table.playing(QStringLiteral("b")).isEmpty());
        // Ids that arrive as numbers are the same ids.
        QVERIFY(table.online(QStringLiteral("7")));
        QVERIFY(!table.online(QStringLiteral("c")));

        QVERIFY(table.apply(R"({ "type": "status_update", "status": { "user_id": "c", "profile_name": "Cobblemon" } })"));
        QCOMPARE(table.playing(QStringLiteral("c")), QStringLiteral("Cobblemon"));
        // The same thing again changes nothing.
        QVERIFY(!table.apply(R"({ "type": "status_update", "status": { "user_id": "c", "profile_name": "Cobblemon" } })"));
        QVERIFY(table.apply(R"({ "type": "status_update", "status": { "user_id": "c", "profile_name": null } })"));
        QVERIFY(table.playing(QStringLiteral("c")).isEmpty());

        QVERIFY(table.apply(R"({ "type": "user_offline", "id": "a" })"));
        QVERIFY(!table.online(QStringLiteral("a")));
        QVERIFY(!table.apply(R"({ "type": "user_offline", "id": "a" })"));

        // Things that are not presence are left alone.
        QVERIFY(!table.apply(R"({ "type": "friend_request" })"));
        QVERIFY(!table.apply(QStringLiteral("not json")));

        // A new list of statuses replaces the old one.
        QVERIFY(table.apply(R"({ "type": "friend_statuses", "statuses": [ { "user_id": "z", "profile_name": null } ] })"));
        QCOMPARE(table.onlineIds(), (QSet<QString>{ QStringLiteral("z") }));
    }

    // Portal's ids and Modrinth's never match, so an invite's row goes with whoever joins next.
    void invitesGoWhenFriendsJoin()
    {
        const double day = 24.0 * 3600 * 1000;
        const auto row = [](const char* friendId, const char* name, double sentAt, bool accepted) {
            return QVariant(QVariantMap{ { QStringLiteral("userId"), QString::fromLatin1(friendId) },
                                         { QStringLiteral("name"), QString::fromLatin1(name) },
                                         { QStringLiteral("sentAt"), sentAt },
                                         { QStringLiteral("inviteId"), QString::fromLatin1(friendId) + QStringLiteral("-invite") },
                                         { QStringLiteral("accepted"), accepted } });
        };
        const auto left = [](const QVariantList& rows) {
            QStringList out;
            for (const QVariant& one : rows)
                out.append(one.toMap().value(QStringLiteral("userId")).toString());
            return out;
        };
        QVariantList waiting{ row("ann", "Ann", 0, false), row("bob", "Bob", day, true), row("cat", "Cat", 2 * day, true) };
        // An invite on Modrinth has no such row number and is none of this.
        waiting.append(QVariantMap{ { QStringLiteral("userId"), QStringLiteral("m9") }, { QStringLiteral("name"), QStringLiteral("Ann") }, { QStringLiteral("sentAt"), 0.0 } });
        const QVariantList all = waiting;

        QVERIFY(settleInvites(waiting, {}, 3 * day).isEmpty());
        QCOMPARE(waiting, all);
        // One goes by another name on Modrinth, the other by the same.
        const QHash<QString, QString> came = settleInvites(waiting, { { QStringLiteral("m1"), QStringLiteral("SomeoneElse") }, { QStringLiteral("m2"), QStringLiteral("cat") } }, 3 * day);
        QCOMPARE(came, (QHash<QString, QString>{ { QStringLiteral("m1"), QStringLiteral("bob") }, { QStringLiteral("m2"), QStringLiteral("cat") } }));
        QCOMPARE(left(waiting), (QStringList{ QStringLiteral("ann"), QStringLiteral("m9") }));
        // Nobody said yes: a stranger with the link takes nobody's place.
        QVERIFY(settleInvites(waiting, { { QStringLiteral("m3"), QStringLiteral("Zoe") } }, 3 * day).isEmpty());
        QCOMPARE(left(waiting), (QStringList{ QStringLiteral("ann"), QStringLiteral("m9") }));
        // The invite's week is over.
        QVERIFY(settleInvites(waiting, {}, 8 * day).isEmpty());
        QCOMPARE(left(waiting), QStringList{ QStringLiteral("m9") });
    }
};

QTEST_GUILESS_MAIN(SocialJsonTest)

#include "SocialJson_test.moc"
