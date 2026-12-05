// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include "onboarding/ImportMarks.h"
#include "portalsocial/PlaySessions.h"
#include "ui/shell/FriendsBusts.h"
#include "ui/shell/FriendsLinks.h"

using namespace PortalSocial;

namespace {

PlayingPerson person(const QString& id, const QString& name, const QString& playing, const QString& pack = {}, const QString& instance = {},
                     const QString& invite = {}, const QString& server = {})
{
    return PlayingPerson{ id, name, playing, pack, instance, invite, server };
}

QByteArray profile(const QJsonObject& textures)
{
    const QByteArray value = QJsonDocument(QJsonObject{ { "textures", textures } }).toJson(QJsonDocument::Compact).toBase64();
    return QJsonDocument(QJsonObject{ { "id", "0f3a" },
                                      { "properties", QJsonArray{ QJsonObject{ { "name", "textures" }, { "value", QString::fromLatin1(value) } } } } })
        .toJson();
}

}  // namespace

class FriendsSessionsTest : public QObject {
    Q_OBJECT

   private slots:
    void samePackIsOneSession()
    {
        const auto sessions = groupSessions({ person("u1", "Novaa", "Tinsley VS SERVER", "pack-1", "inst-1", "", "play.test"),
                                              person("u3", "brickmason_", "tinsley vs server", "pack-1", "inst-1", "", "play.test"),
                                              person("u9", "oak_and_iron", "All the Mods 10") });
        QCOMPARE(sessions.size(), 2);
        QCOMPARE(sessions.at(0).key, QStringLiteral("pack:pack-1"));
        // By name, whatever order the friends list had them in.
        QCOMPARE(sessions.at(0).userIds, QStringList({ "u3", "u1" }));
        QCOMPARE(sessions.at(0).instanceId, QStringLiteral("inst-1"));
        QCOMPARE(sessions.at(0).server, QStringLiteral("play.test"));
        QVERIFY(sessions.at(0).startsNow());
        QCOMPARE(sessions.at(1).title, QStringLiteral("All the Mods 10"));
        QVERIFY(!sessions.at(1).startsNow() && !sessions.at(1).installs());
    }

    void unknownPacksGroupByWhatTheyPlay()
    {
        const auto sessions = groupSessions({ person("a", "Ann", "All the Mods 10"), person("b", "Bo", "  all the  MODS 10 "), person("c", "Cy", "Vanilla") });
        QCOMPARE(sessions.size(), 2);
        // Two people before one, then by title.
        QCOMPARE(sessions.at(0).userIds.size(), 2);
        QCOMPARE(sessions.at(0).title, QStringLiteral("All the Mods 10"));
        QCOMPARE(sessions.at(1).title, QStringLiteral("Vanilla"));
    }

    void startsNowBeforeInvitesBeforeTheRest()
    {
        const auto sessions = groupSessions({ person("a", "Ann", "Big pack"), person("b", "Bo", "Big pack"), person("c", "Cy", "Skyblock", "pack-2", "", "inv-2"),
                                              person("d", "Di", "Mine", "pack-3", "inst-3") });
        QCOMPARE(sessions.size(), 3);
        QCOMPARE(sessions.at(0).key, QStringLiteral("pack:pack-3"));
        QVERIFY(sessions.at(1).installs());
        QCOMPARE(sessions.at(1).inviteId, QStringLiteral("inv-2"));
        QCOMPARE(sessions.at(2).title, QStringLiteral("Big pack"));
    }

    void instanceWithoutPackKeysOnTheInstance()
    {
        QCOMPARE(sessionKey(person("a", "Ann", "Mine", "", "inst-9")), QStringLiteral("instance:inst-9"));
        QCOMPARE(groupSessions({ person("a", "Ann", "Mine", "", "inst-9"), person("b", "Bo", "Other name", "", "inst-9") }).size(), 1);
    }

    void nobodyPlayingIsNoSession()
    {
        QVERIFY(groupSessions({}).isEmpty());
    }

    void readsTheSkinFromAProfile()
    {
        const auto wide = Portal::Busts::parseProfile(profile(QJsonObject{ { "SKIN", QJsonObject{ { "url", "http://textures.minecraft.net/texture/abc" } } } }));
        QVERIFY(wide.ok);
        QCOMPARE(wide.url, QStringLiteral("https://textures.minecraft.net/texture/abc"));
        QVERIFY(!wide.slim);

        const auto slim = Portal::Busts::parseProfile(profile(QJsonObject{
            { "SKIN", QJsonObject{ { "url", "https://textures.minecraft.net/texture/def" }, { "metadata", QJsonObject{ { "model", "slim" } } } } } }));
        QVERIFY(slim.ok && slim.slim);
    }

    void refusesWhatIsNotASkin()
    {
        QVERIFY(!Portal::Busts::parseProfile("not json").ok);
        QVERIFY(!Portal::Busts::parseProfile(profile(QJsonObject{})).ok);
        // Only Mojang's own host is fetched from.
        QVERIFY(!Portal::Busts::parseProfile(profile(QJsonObject{ { "SKIN", QJsonObject{ { "url", "https://example.com/skin.png" } } } })).ok);
    }

    void uuidsWithAndWithoutDashes()
    {
        QCOMPARE(Portal::Busts::plainUuid("069A79F4-44E9-4726-A5BE-FCA90E38AAF5"), QStringLiteral("069a79f444e94726a5befca90e38aaf5"));
        QCOMPARE(Portal::Busts::plainUuid("{069a79f444e94726a5befca90e38aaf5}"), QStringLiteral("069a79f444e94726a5befca90e38aaf5"));
        QVERIFY(Portal::Busts::plainUuid("Notch").isEmpty());
        QVERIFY(Portal::Busts::plainUuid("../../evil").isEmpty());
    }

    void keptSkinsGoStale()
    {
        const QDateTime now = QDateTime::currentDateTime();
        QVERIFY(!Portal::Busts::stale(now.addSecs(-3600), now));
        QVERIFY(Portal::Busts::stale(now.addDays(-4), now));
        QVERIFY(Portal::Busts::stale(QDateTime(), now));
        // A clock that jumped back is not trusted.
        QVERIFY(Portal::Busts::stale(now.addDays(2), now));
    }

    void placesReadShort()
    {
        Onboarding::Places places;
        places.home = "C:/Users/pat";
        places.appData = "C:/Users/pat/AppData/Roaming";
        places.localAppData = "C:/Users/pat/AppData/Local";

        QCOMPARE(Onboarding::shortPlace("C:/Users/pat/AppData/Roaming/ModrinthApp/profiles", places), QStringLiteral("%APPDATA%\\ModrinthApp\\profiles"));
        QCOMPARE(Onboarding::shortPlace("C:\\Users\\pat\\curseforge\\minecraft\\Instances", places), QStringLiteral("%USERPROFILE%\\curseforge\\minecraft\\Instances"));
        QCOMPARE(Onboarding::shortPlace("c:/users/PAT/AppData/Local/gdlauncher_carbon/data/instances/", places),
                 QStringLiteral("%LOCALAPPDATA%\\gdlauncher_carbon\\data\\instances"));
        QCOMPARE(Onboarding::shortPlace("D:/Games/Minecraft/Launchers/MultiMC/instances", places), QStringLiteral("D:\\Games\\Minecraft\\...\\MultiMC\\instances"));
        QCOMPARE(Onboarding::shortPlace("D:/MultiMC", places), QStringLiteral("D:\\MultiMC"));
        QCOMPARE(Onboarding::shortPlace("C:/Users/pat/AppData/Roaming", places), QStringLiteral("%APPDATA%"));
        QVERIFY(Onboarding::shortPlace("", places).isEmpty());
    }

    void scriptedRunsOnlyLookBesideTheData()
    {
        Onboarding::Places places;
        places.localAppData = "C:/Users/pat/AppData/Local";
        const QStringList scripted = Onboarding::programCandidates("prism", "D:/Prism/instances", places, true);
        QVERIFY(scripted.contains(QStringLiteral("D:\\Prism\\prismlauncher.exe")));
        for (const QString& path : scripted)
            QVERIFY(path.startsWith(QStringLiteral("D:\\Prism")));
        QVERIFY(Onboarding::programCandidates("modrinth", "C:/x", places, true).isEmpty());
        QVERIFY(Onboarding::programCandidates("modrinth", "C:/x", places, false)
                    .contains(QStringLiteral("C:\\Users\\pat\\AppData\\Local\\Programs\\Modrinth App\\Modrinth App.exe")));
    }

    void pastedInvitesInEveryShape()
    {
        using Portal::FriendsLinks::inviteIdFromText;
        QCOMPARE(inviteIdFromText("https://modrinth.com/share/Abc123"), QStringLiteral("Abc123"));
        QCOMPARE(inviteIdFromText("  http://www.modrinth.com/share/Abc123?ref=chat  "), QStringLiteral("Abc123"));
        // Chat apps drop the scheme.
        QCOMPARE(inviteIdFromText("modrinth.com/share/Abc123"), QStringLiteral("Abc123"));
        QCOMPARE(inviteIdFromText("WWW.Modrinth.com/share/Abc123/"), QStringLiteral("Abc123"));
        QCOMPARE(inviteIdFromText("portal://pack/Abc123"), QStringLiteral("Abc123"));
        QCOMPARE(inviteIdFromText("\"portal://pack/Abc123\""), QStringLiteral("Abc123"));
        QCOMPARE(inviteIdFromText("Abc123"), QStringLiteral("Abc123"));

        QVERIFY(inviteIdFromText("").isEmpty());
        QVERIFY(inviteIdFromText("   ").isEmpty());
        QVERIFY(inviteIdFromText("hello there").isEmpty());
        QVERIFY(inviteIdFromText("https://modrinth.com/mod/sodium").isEmpty());
        QVERIFY(inviteIdFromText("https://evil.example/share/Abc123").isEmpty());
        QVERIFY(inviteIdFromText("example.com/share/Abc123").isEmpty());
        QVERIFY(inviteIdFromText("portal://friend/Novaa").isEmpty());
        QVERIFY(inviteIdFromText("https://modrinth.com/share/abc$def").isEmpty());
        QVERIFY(inviteIdFromText(QString(65, QLatin1Char('a'))).isEmpty());
    }

    void inviteLookupsSayWhatHappened()
    {
        using Portal::FriendsLinks::inviteOutcome;
        QCOMPARE(inviteOutcome(true, 200, "pack-1", false), QStringLiteral("found"));
        QCOMPARE(inviteOutcome(true, 200, "pack-1", true), QStringLiteral("already"));
        // An answer that names no pack is as good as a dead link.
        QCOMPARE(inviteOutcome(true, 200, "", false), QStringLiteral("gone"));
        QCOMPARE(inviteOutcome(false, 404, "", false), QStringLiteral("gone"));
        QCOMPARE(inviteOutcome(false, 410, "", false), QStringLiteral("gone"));
        QCOMPARE(inviteOutcome(false, 0, "", false), QStringLiteral("offline"));
        QCOMPARE(inviteOutcome(false, 503, "", false), QStringLiteral("offline"));
    }

    void friendRequestsSayWhatHappened()
    {
        using Portal::FriendsLinks::requestOutcome;
        QCOMPARE(requestOutcome(true, 200), QStringLiteral("sent"));
        QCOMPARE(requestOutcome(true, 204), QStringLiteral("sent"));
        QCOMPARE(requestOutcome(false, 404), QStringLiteral("notFound"));
        QCOMPARE(requestOutcome(false, 429), QStringLiteral("limited"));
        QCOMPARE(requestOutcome(false, 0), QStringLiteral("offline"));
        QCOMPARE(requestOutcome(false, 500), QStringLiteral("offline"));
    }
};

QTEST_GUILESS_MAIN(FriendsSessionsTest)

#include "FriendsSessions_test.moc"
