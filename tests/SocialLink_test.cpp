// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "portalsocial/SocialLink.h"

using namespace PortalSocial;

class SocialLinkTest : public QObject {
    Q_OBJECT

   private slots:
    void parses_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("id");

        const auto K = [](Link::Kind kind) { return static_cast<int>(kind); };
        QTest::newRow("pack") << "portal://pack/Xk29dPq4" << K(Link::Kind::Pack) << "Xk29dPq4";
        QTest::newRow("pack trailing slash") << "portal://pack/Xk29dPq4/" << K(Link::Kind::Pack) << "Xk29dPq4";
        QTest::newRow("pack upper case scheme and kind") << "PORTAL://Pack/abc" << K(Link::Kind::Pack) << "abc";
        QTest::newRow("pack kind in the path") << "portal:///pack/abc" << K(Link::Kind::Pack) << "abc";
        QTest::newRow("pack without slashes") << "portal:pack/abc" << K(Link::Kind::Pack) << "abc";
        QTest::newRow("quoted by a protocol handler") << "\"portal://pack/abc\"" << K(Link::Kind::Pack) << "abc";
        QTest::newRow("padded") << "  portal://pack/abc \n" << K(Link::Kind::Pack) << "abc";
        QTest::newRow("friend") << "portal://friend/ZambieD" << K(Link::Kind::Friend) << "ZambieD";
        QTest::newRow("friend keeps its case") << "portal://friend/saltmarsh_dev" << K(Link::Kind::Friend) << "saltmarsh_dev";
        QTest::newRow("friend with a dash") << "portal://friend/a-b_c" << K(Link::Kind::Friend) << "a-b_c";
        QTest::newRow("instance") << "portal://instance/Survival" << K(Link::Kind::Instance) << "Survival";
        QTest::newRow("instance with spaces and dots") << "portal://instance/1.21.1%20Survival" << K(Link::Kind::Instance) << "1.21.1 Survival";
        QTest::newRow("modpack") << "modrinth://modpack/fabulously-optimized" << K(Link::Kind::Modpack) << "fabulously-optimized";
        QTest::newRow("mod") << "modrinth://mod/sodium" << K(Link::Kind::Mod) << "sodium";
        QTest::newRow("mod by project id") << "modrinth://mod/AANobbMI" << K(Link::Kind::Mod) << "AANobbMI";
        QTest::newRow("one version of a project") << "modrinth://version/Yp8wLY1P" << K(Link::Kind::Version) << "Yp8wLY1P";
        QTest::newRow("as a second launcher process hands it over") << "portal://friend/Novaa" << K(Link::Kind::Friend) << "Novaa";
        QTest::newRow("pasted invite link") << "https://modrinth.com/share/xYz09" << K(Link::Kind::Pack) << "xYz09";
        QTest::newRow("invite link with www") << "https://www.modrinth.com/share/xYz09/" << K(Link::Kind::Pack) << "xYz09";
    }

    void parses()
    {
        QFETCH(QString, text);
        QFETCH(int, kind);
        QFETCH(QString, id);
        const Link link = parseLink(text);
        QCOMPARE(static_cast<int>(link.kind), kind);
        QCOMPARE(link.id, id);
        QVERIFY(link.valid());
    }

    void refuses_data()
    {
        QTest::addColumn<QString>("text");

        QTest::newRow("empty") << "";
        QTest::newRow("spaces") << "   ";
        QTest::newRow("other scheme") << "curseforge://install?addonId=1&fileId=2";
        QTest::newRow("the launcher's own scheme") << "prismlauncher://install?platform=curseforge";
        QTest::newRow("no id") << "portal://pack";
        QTest::newRow("no id with slash") << "portal://pack/";
        QTest::newRow("unknown kind") << "portal://settings/accounts";
        QTest::newRow("extra segment") << "portal://pack/abc/def";
        QTest::newRow("pack id with a symbol") << "portal://pack/ab$c";
        QTest::newRow("pack id too long") << "portal://pack/" + QString(65, 'a');
        QTest::newRow("encoded slash in a pack id") << "portal://pack/a%2Fb";
        QTest::newRow("friend with a space") << "portal://friend/Zambie%20D";
        QTest::newRow("friend with an at sign") << "portal://friend/@ZambieD";
        QTest::newRow("friend too long") << "portal://friend/" + QString(40, 'a');
        QTest::newRow("instance climbing out") << "portal://instance/..";
        QTest::newRow("instance with an encoded backslash") << "portal://instance/a%5Cb";
        QTest::newRow("instance with a colon") << "portal://instance/C%3A";
        QTest::newRow("modrinth without a slug") << "modrinth://modpack/";
        QTest::newRow("modrinth unknown project type") << "modrinth://plugin/thing";
        QTest::newRow("modrinth slug with a symbol") << "modrinth://mod/so$dium";
        QTest::newRow("web link from another site") << "https://example.com/share/abc";
        QTest::newRow("web link on a look alike host") << "https://notmodrinth.com/share/abc";
        QTest::newRow("web link that is not a share") << "https://modrinth.com/mod/sodium";
        QTest::newRow("web link without an id") << "https://modrinth.com/share/";
        QTest::newRow("a file path") << "C:/Users/me/pack.mrpack";
    }

    void refuses()
    {
        QFETCH(QString, text);
        QVERIFY2(!parseLink(text).valid(), qPrintable(text));
    }

    void says_where_it_came_from()
    {
        QVERIFY(parseLink(QStringLiteral("portal://pack/abc")).isPortal());
        QVERIFY(parseLink(QStringLiteral("portal://friend/abc")).isPortal());
        QVERIFY(parseLink(QStringLiteral("portal://instance/abc")).isPortal());
        QVERIFY(!parseLink(QStringLiteral("modrinth://modpack/abc")).isPortal());
        QVERIFY(!parseLink(QStringLiteral("modrinth://mod/abc")).isPortal());
        QVERIFY(parseLink(QStringLiteral("https://modrinth.com/share/abc")).fromWeb);
        QVERIFY(!parseLink(QStringLiteral("portal://pack/abc")).fromWeb);
    }

    void links_it_writes_read_back()
    {
        QCOMPARE(parseLink(packLink(QStringLiteral("Xk29dPq4"))).id, QStringLiteral("Xk29dPq4"));
        QCOMPARE(parseLink(friendLink(QStringLiteral("saltmarsh_dev"))).id, QStringLiteral("saltmarsh_dev"));
        const Link instance = parseLink(instanceLink(QStringLiteral("1.21.1 Survival")));
        QCOMPARE(instance.kind, Link::Kind::Instance);
        QCOMPARE(instance.id, QStringLiteral("1.21.1 Survival"));
        const Link web = parseLink(inviteWebLink(QStringLiteral("abc123")));
        QCOMPARE(web.kind, Link::Kind::Pack);
        QCOMPARE(web.id, QStringLiteral("abc123"));
    }

    void kinds_have_names()
    {
        QCOMPARE(kindName(parseLink(QStringLiteral("portal://pack/abc")).kind), QStringLiteral("pack"));
        QCOMPARE(kindName(parseLink(QStringLiteral("portal://friend/abc")).kind), QStringLiteral("friend"));
        QCOMPARE(kindName(parseLink(QStringLiteral("portal://instance/abc")).kind), QStringLiteral("instance"));
        QCOMPARE(kindName(parseLink(QStringLiteral("modrinth://modpack/abc")).kind), QStringLiteral("modpack"));
        QCOMPARE(kindName(parseLink(QStringLiteral("modrinth://mod/abc")).kind), QStringLiteral("mod"));
        QCOMPARE(kindName(parseLink(QStringLiteral("modrinth://version/abc")).kind), QStringLiteral("version"));
        QVERIFY(kindName(parseLink(QStringLiteral("nothing")).kind).isEmpty());
    }

    // What the launcher's own argument handling makes of a link before it gets here.
    void survives_the_command_line()
    {
        const Link pack = parseLink(QUrl::fromUserInput(QStringLiteral("portal://pack/Xk29dPq4")));
        QCOMPARE(pack.kind, Link::Kind::Pack);
        QCOMPARE(pack.id, QStringLiteral("Xk29dPq4"));
        const Link person = parseLink(QUrl::fromUserInput(QStringLiteral("portal://friend/ZambieD")));
        QCOMPARE(person.kind, Link::Kind::Friend);
        QCOMPARE(person.id, QStringLiteral("ZambieD"));
        const Link share = parseLink(QUrl::fromUserInput(QStringLiteral("https://modrinth.com/share/xYz09")));
        QCOMPARE(share.kind, Link::Kind::Pack);
        QVERIFY(share.fromWeb);
        // Portal's own address for the same invite, and what it makes of one it hands out.
        const Link join = parseLink(QUrl::fromUserInput(QStringLiteral("https://portallauncher.com/join/xYz09")));
        QCOMPARE(join.kind, Link::Kind::Pack);
        QCOMPARE(join.id, QStringLiteral("xYz09"));
        QVERIFY(join.fromWeb);
        QCOMPARE(parseLink(joinLink(QStringLiteral("xYz09"))).id, QStringLiteral("xYz09"));
        QVERIFY(!parseLink(QStringLiteral("https://portallauncher.com/help/xYz09")).valid());
        QVERIFY(!parseLink(QStringLiteral("https://portallauncher.com/join/xYz09/more")).valid());
        QVERIFY(!parseLink(QStringLiteral("https://portallauncher.com.evil.example/join/xYz09")).valid());
        // A file somebody dropped on the launcher is not a link.
        QVERIFY(!parseLink(QUrl::fromLocalFile(QStringLiteral("C:/packs/portal.mrpack"))).valid());
    }

    void usernames()
    {
        QVERIFY(validUsername(QStringLiteral("ZambieD")));
        QVERIFY(validUsername(QStringLiteral("a")));
        QVERIFY(validUsername(QStringLiteral("a_b-C9")));
        QVERIFY(validUsername(QString(39, 'a')));
        QVERIFY(!validUsername(QString(40, 'a')));
        QVERIFY(!validUsername(QString()));
        QVERIFY(!validUsername(QStringLiteral("two words")));
        QVERIFY(!validUsername(QStringLiteral("dot.name")));
    }
};

QTEST_GUILESS_MAIN(SocialLinkTest)

#include "SocialLink_test.moc"
