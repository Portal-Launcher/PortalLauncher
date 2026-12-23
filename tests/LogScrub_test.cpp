// SPDX-License-Identifier: GPL-3.0-only
#include <QElapsedTimer>
#include <QTest>
#include <QUrl>

#include "crashfix/LogScrub.h"
#include "net/PasteUpload.h"

// What has to be gone from a log before anyone sees, copies or uploads it, and what has to stay so the
// log is still worth reading.
class LogScrubTest : public QObject {
    Q_OBJECT

    static LogScrub::Known ann()
    {
        LogScrub::Known known;
        known.names = { "AnnPlays" };
        known.ids = { "0a1b2c3d4e5f60718293a4b5c6d7e8f9" };
        known.people = { "Ann Lee", "LAPTOP-ANN" };
        known.secrets = { "0", "opaqueSecretValue123" };
        known.homes = { "D:/Profiles/annlee" };
        known.servers = { "home.example.com", "localhost" };
        return known;
    }

   private slots:
    void viewHides_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("seen");

        const auto row = [](const char* name, const char* line,
                            const char* seen) { QTest::newRow(name) << QString(line) << QString(seen); };

        row("argument", "--accessToken, abc.def-ghi, --x", "--accessToken, <token>, --x");
        row("argument with equals", "--accessToken=abc123 --version", "--accessToken=<token> --version");
        row("already censored", "--accessToken <ACCESS TOKEN> --version 1", "--accessToken <ACCESS TOKEN> --version 1");
        row("old session", "--session token:aaaaaaaabbbb:0a1b2c3d4e5f60718293a4b5c6d7e8f9 x", "--session <token> x");
        row("sign-in code", "\"device_code\" :  \"Zq7xxxxxxxxxxxx\"", "\"device_code\" :  \"<token>\"");
        row("session id", "(Session ID is token:aaaaaaaabbbb:0a1b2c3d4e5f60718293a4b5c6d7e8f9)", "(Session ID is <token>)");
        row("no session", "Session ID is not valid", "Session ID is not valid");
        row("json", R"({"accessToken":"abc","x":1})", R"({"accessToken":"<token>","x":1})");
        row("json in a string", R"({\"access_token\":\"abc\",\"x\":1})", R"({\"access_token\":\"<token>\",\"x\":1})");
        row("address", "GET /auth?access_token=abc&y=2", "GET /auth?access_token=<token>&y=2");
        row("no token", "accessToken: null", "accessToken: null");
        row("refresh token", "refresh_token: M.C5xx", "refresh_token: <token>");
        row("sentence", "the refresh token is invalid", "the refresh token is invalid");
        row("header", "Authorization: Bearer abcdefghijkl", "Authorization: <token>");
        row("bearer alone", "got Bearer abcdefghijklmnop from", "got Bearer <token> from");
        row("xbox", "XBL3.0 x=123;abc", "XBL3.0 x=<token>");
        row("cookie", "Set-Cookie: sid=abc; path=/", "Set-Cookie: <token>");
        row("item called cookie", "minecraft:cookie: no model", "minecraft:cookie: no model");
        row("session value", "GET /x?session=abc123&y=1", "GET /x?session=<token>&y=1");
        row("session property", "play_session=abc123; x", "play_session=<token>; x");
        row("session as a word", "session = null", "session = null");
        row("other word", "obsession=abc123", "obsession=abc123");
        row("private server", "Connecting to Home.Example.com., 25565", "Connecting to <server>., 25565");
        row("private server and where it is", "x home.example.com/203.0.113.7:25565 y", "x <server>:25565 y");
        row("private server looked up", "SRV _minecraft._tcp.home.example.com failed", "SRV <server> failed");
        row("another server", "to myhome.example.com and home.example.com.net", "to myhome.example.com and home.example.com.net");
        row("this PC", "Connecting to localhost, 25565", "Connecting to localhost, 25565");
        row("jwt", "id eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NTY3ODkwIn0.dozjgNryP4J3 x", "id <token> x");
        row("github key", "key ghp_abcdefghijklmnopqrstuvwxyz0123456789", "key <token>");
        row("webhook", ("post https://discord" + QByteArray(".com/api/web") + "hooks/123456789012345678/" + QByteArray(60, 'a')).constData(), "post <token>");
        row("proxy password", "http://me:secret@proxy.example:80/", "http://me:<token>@proxy.example:80/");
        row("token of an account", "value opaqueSecretValue123 seen", "value <token> seen");
        row("offline token is no secret", "took 0 ms, 100 left", "took 0 ms, 100 left");
        row("bare token", "token=abc123 next", "token=<token> next");
        row("token in an address", "GET /join?token=abc&x=1", "GET /join?token=<token>&x=1");
        row("ticket", "Ticket: abc-123", "Ticket: <token>");
        row("client secret", R"({"client_secret":"s3cr3t","x":1})", R"({"client_secret":"<token>","x":1})");
        row("one word token", "apitoken=abc123", "apitoken=<token>");
        row("secret as a word", "the secret is out", "the secret is out");
        row("no ticket", "ticket: none", "ticket: none");
        row("agent keys", "portal-agent.jar=timeline=on,gate=0123456789abcdef0123456789abcdef,gatePort=5000",
            "portal-agent.jar=timeline=on,gate=<token>,gatePort=5000");
        row("old world key", "covers=on,world=0123456789ABCDEF0123456789abcdef,worldPort=5001", "covers=on,world=<token>,worldPort=5001");
        row("world key file", "worldKey=C:\\x\\world-1.key,worldPort=5001", "worldKey=C:\\x\\world-1.key,worldPort=5001");

        row("windows", R"(C:\Users\Ann Lee\AppData\x.jar)", R"(C:\Users\<user>\AppData\x.jar)");
        row("windows doubled", R"(C:\\Users\\Ann Lee\\AppData)", R"(C:\\Users\\<user>\\AppData)");
        row("windows forward", "c:/users/ann/AppData/x.jar", "c:/users/<user>/AppData/x.jar");
        row("windows short name", R"(C:\Users\ANNLEE~1\AppData)", R"(C:\Users\<user>\AppData)");
        row("windows end of path", R"(Cannot open C:\Users\ann and C:\foo)", R"(Cannot open C:\Users\<user> and C:\foo)");
        row("windows quoted", R"("C:\Users\ann")", R"("C:\Users\<user>")");
        row("windows list", R"([C:\Users\ann\a.jar, C:\Users\ann\b.jar])", R"([C:\Users\<user>\a.jar, C:\Users\<user>\b.jar])");
        row("file address", "file:///C:/Users/Ann%20Lee/AppData", "file:///C:/Users/<user>/AppData");
        row("union address", "union:/C:/Users/Ann%20Lee/x!/", "union:/C:/Users/<user>/x!/");
        row("escaped address", "C%3A%5CUsers%5Cann%5CAppData", "C%3A%5CUsers%5C<user>%5CAppData");
        row("moved home", R"(D:\Profiles\annlee\mods)", R"(D:\Profiles\<user>\mods)");
        row("linux", "/home/ann/.minecraft", "/home/<user>/.minecraft");
        row("linux sentence", "/home/ann and /etc/passwd", "/home/<user> and /etc/passwd");
        row("linux image based", "/var/home/ann/x", "/var/home/<user>/x");
        row("mac", "/Users/ann/Library", "/Users/<user>/Library");
        row("wsl", "/mnt/c/Users/ann/x", "/mnt/c/Users/<user>/x");
        row("usb stick", "/run/media/ann/disk", "/run/media/<user>/disk");
        row("web page", "https://example.com/home/page", "https://example.com/home/page");
        row("resource", "assets/home/icon.png", "assets/home/icon.png");

        row("mail", "mail ann.lee+x@mail.example.co.uk now", "mail <email> now");
        row("java object", "net.minecraft.Foo@1a2b3c4d", "net.minecraft.Foo@1a2b3c4d");
        row("mod version", "fabric-api@0.100.8+1.21", "fabric-api@0.100.8+1.21");
        row("module in a stack frame", "\tat netty.transport@4.1.82.Final/io.netty.channel.X.y(X.java:1)",
            "\tat netty.transport@4.1.82.Final/io.netty.channel.X.y(X.java:1)");
        row("module and its path", "at cpw.mods.securejarhandler@2.1.10/cpw.mods.niofs.X", "at cpw.mods.securejarhandler@2.1.10/cpw.mods.niofs.X");
        row("mail at the end of a sentence", "write to ann@mail.example.com.", "write to <email>.");
        row("stack trace", "\tat net.minecraft.client.main.Main.main(Main.java:12)",
            "\tat net.minecraft.client.main.Main.main(Main.java:12)");
        // On one's own screen the player stays readable: chat and deaths make no sense without names.
        row("player", "<AnnPlays> hello", "<AnnPlays> hello");
    }
    void viewHides()
    {
        QFETCH(QString, line);
        QFETCH(QString, seen);
        const QString once = LogScrub::hide(line, ann());
        QCOMPARE(once, seen);
        // Copies and uploads run it again over what is on screen.
        QCOMPARE(LogScrub::hide(once, ann()), seen);
    }

    void uploadsHideThePlayerToo()
    {
        const QString log = QStringLiteral("Setting user: AnnPlays\n"
                                           "--username, AnnPlays, --uuid, 0a1b2c3d4e5f60718293a4b5c6d7e8f9, --accessToken, zzz\n"
                                           "AnnPlays joined (0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f9) from LAPTOP-ANN\n"
                                           "C:\\Users\\Ann Lee\\mods and Ann Lee again");
        const QString out = LogScrub::scrub(log, ann());
        for (const char* gone : { "AnnPlays", "0a1b2c3d4e5f", "a4b5c6d7e8f9", "zzz", "LAPTOP-ANN", "Ann Lee" })
            QVERIFY2(!out.contains(QLatin1String(gone), Qt::CaseInsensitive), qPrintable(QString(gone) + " in " + out));
        QCOMPARE(out.count(QLatin1Char('\n')), log.count(QLatin1Char('\n')));
        QCOMPARE(LogScrub::scrub(out, ann()), out);
    }

    void aPersonCalledUserBreaksNoMark()
    {
        LogScrub::Known known;
        known.people = { "user", "token" };
        const QString out = LogScrub::scrub(QStringLiteral("C:\\Users\\user\\x --accessToken abc"), known);
        QCOMPARE(out, QStringLiteral("C:\\Users\\<user>\\x --accessToken <token>"));
    }

    // An account on a PC called like a word of the log names nobody; taking it out would break the log.
    void aPersonCalledMinecraftBreaksNoName()
    {
        LogScrub::Known known;
        known.people = { "minecraft", "admin", "user", "Administrator" };
        const QString log = QStringLiteral("\tat net.minecraft.client.Main.run(Main.java:1)\nadmin rights for the user of minecraft");
        QCOMPARE(LogScrub::scrub(log, known), log);
        // and in a path they go with the home folder all the same
        QCOMPARE(LogScrub::scrub(QStringLiteral("C:\\Users\\minecraft\\x"), known), QStringLiteral("C:\\Users\\<user>\\x"));
    }

    // A real name goes wherever it stands as a word, and stays where it is part of a name in the code.
    void aNameInTheCodeStays()
    {
        LogScrub::Known known;
        known.people = { "ann" };
        QCOMPARE(LogScrub::scrub(QStringLiteral("com.ann.mod, ann.Mod and D:\\ann\\saves, by ann."), known),
                 QStringLiteral("com.ann.mod, ann.Mod and D:\\<user>\\saves, by <user>."));
    }

    // Uploads carry no address of the internet or of the person's network; this PC to itself stays.
    void uploadsHideAddresses()
    {
        const QString log = QStringLiteral(
            "Connecting to 203.0.113.7:25565, local 192.168.1.20, loop 127.0.0.1, any 0.0.0.0\n"
            "v6 2001:db8::1 and [fe80::1%3] and 2001:0db8:0000:0000:0000:ff00:0042:8329, self ::1\n"
            "time 12:34:56, version 1.20.1, mac 00:1a:2b:3c:4d:5e, java Foo::add, mod-1.2.3.4");
        const QString out = LogScrub::scrub(log, LogScrub::Known());
        QCOMPARE(out, QStringLiteral("Connecting to <ip>:25565, local <ip>, loop 127.0.0.1, any 0.0.0.0\n"
                                     "v6 <ip> and [<ip>%3] and <ip>, self ::1\n"
                                     "time 12:34:56, version 1.20.1, mac 00:1a:2b:3c:4d:5e, java Foo::add, mod-1.2.3.4"));
        QCOMPARE(LogScrub::scrub(out, LogScrub::Known()), out);
        // on one's own screen they stay: they are what a connection problem is about
        QCOMPARE(LogScrub::hide(log, LogScrub::Known()), log);
    }

    // Four numbers can also be the version of a mod, which is what a helper reads a log for. A log says which ones are.
    void uploadsKeepVersions_data()
    {
        QTest::addColumn<QString>("log");
        QTest::addColumn<QString>("sent");

        const auto row = [](const char* name, const char* log, const char* sent) { QTest::newRow(name) << QString(log) << QString(sent); };
        const auto same = [&row](const char* name, const char* log) { row(name, log, log); };

        same("fabric's list", "[12:00:00] [main/INFO]: Loading 3 mods:\n\t- jei 15.20.0.106\n\t   |-- inner 10.4.6.20 via jei\n\t   \\-- last 1.2.3.4\n");
        same("fabric's crash report", "\tFabric Mods: \n\t\tjei: Just Enough Items 15.20.0.106\r\n\t\tminecraft: Minecraft 1.20.1\n");
        same("forge's table", "\tjei-1.20.1-forge-15.20.0.106.jar |Just Enough Items |jei |15.20.0.106 |DONE |Manifest: NOSIGNATURE\n");
        same("older table", "\t| LCH | jei | 4.16.1.30 | jei_1.12.2.jar | None |\n");
        same("said once, meant everywhere", "Found mod file jei-1.20.1-15.20.0.106.jar\nMod 'JEI' (jei) 15.20.0.106, at jei@15.20.0.106/mezz.jei.X");
        same("needed", "Mod 'A' (a) 1.0 requires version 15.2.0.27 or later of jei, which is missing!");
        same("range", "Expected range: '[15.2.0.27,)', or (,10.4.6.20]");
        same("java", "Java is version 17.0.8.1, using 64-bit\nopenjdk version \"17.0.8.1\" (17.0.8.1+1)");

        row("address beside a version", "requires version 1.20.1, joined 203.0.113.7", "requires version 1.20.1, joined <ip>");
        row("address below the list", "Loading 1 mod:\n\t- jei 15.20.0.106\nserver 203.0.113.7\n\t- jei 203.0.113.8",
            "Loading 1 mod:\n\t- jei 15.20.0.106\nserver <ip>\n\t- jei <ip>");
        row("address in a mod's sentence", "- jei 203.0.113.7 is here | 203.0.113.8 |", "- jei <ip> is here | <ip> |");
        row("a list of addresses", "[203.0.113.7, 203.0.113.8] (203.0.113.9)", "[<ip>, <ip>] (<ip>)");
        row("the same numbers as an address", "mekanism-1.20.1-10.4.6.20.jar\nConnecting to 10.4.6.20:25565, x/10.4.6.20 and 10.4.6.20, 25565",
            "mekanism-1.20.1-10.4.6.20.jar\nConnecting to <ip>:25565, x/<ip> and <ip>, 25565");
        row("said in the chat", "[12:00:00] [Render thread/INFO]: [System] [CHAT] <Ann> my server version 203.0.113.7\nlooking up 203.0.113.7",
            "[12:00:00] [Render thread/INFO]: [System] [CHAT] <Ann> my server version <ip>\nlooking up <ip>");
        row("a file said in the chat", "[CHAT] get pack-203.0.113.7.jar\nmy friend 203.0.113.7", "[CHAT] get pack-203.0.113.7.jar\nmy friend <ip>");
        row("ip version", "ip version 203.0.113.7", "ip version <ip>");
    }
    void uploadsKeepVersions()
    {
        QFETCH(QString, log);
        QFETCH(QString, sent);
        const QString out = LogScrub::scrub(log, LogScrub::Known());
        QCOMPARE(out, sent);
        QCOMPARE(LogScrub::scrub(out, LogScrub::Known()), sent);
    }

    // Read as a form, the body gives the log back letter for letter: a plus sign is no space, "%41" no "A".
    void anUploadArrivesAsItWas()
    {
        const QString log = QStringLiteral("fabric-api 0.92.2+1.20.1 & 100% of a=b\n%41 %2B \u00fc");
        QByteArray body = PasteUpload::formBody(log);
        QVERIFY(body.startsWith("content="));
        body = body.mid(8);
        QVERIFY(!body.contains('&') && !body.contains('='));
        body.replace('+', ' ');
        QCOMPARE(QUrl::fromPercentEncoding(body), log);
    }

    void thisPcIsHidden()
    {
        const LogScrub::Known known = LogScrub::ofThisPc();
        QVERIFY(!known.homes.isEmpty());
        const QString home = known.homes.first();
        const QString out = LogScrub::hide(home + QStringLiteral("/.minecraft/mods"), known);
        if (home.count(QLatin1Char('/')) >= 2)
            QVERIFY2(!out.contains(home), qPrintable(out));
        QVERIFY(out.endsWith(QLatin1String("/.minecraft/mods")));
    }

    // A game can write anything; none of it may make the launcher think for long.
    void hugeLinesStayQuick()
    {
        const QStringList nasty = {
            QString(400000, QLatin1Char('A')),
            QStringLiteral("eyJ") + QString(400000, QLatin1Char('A')),
            QStringLiteral("a.b-").repeated(100000),
            QStringLiteral("C:\\Users\\") + QStringLiteral("a b ").repeated(100000),
            QStringLiteral("://a:").repeated(80000),
            QStringLiteral("session id ").repeated(40000),
            QStringLiteral("X-").repeated(150000),
        };
        for (const QString& line : nasty) {
            QElapsedTimer timer;
            timer.start();
            LogScrub::hide(line, ann());
            QVERIFY2(timer.elapsed() < 4000, qPrintable(line.left(20) + QString::number(timer.elapsed())));
        }
        // and the rules that only uploads have
        const QStringList forUploads = {
            QStringLiteral("token").repeated(100000),
            QStringLiteral("a:").repeated(200000),
            QStringLiteral("1.").repeated(200000),
            QStringLiteral("1.2.3.4 ").repeated(50000),
            QStringLiteral("Loading 1 mods:\n\t- a 1.2.3.4\n").repeated(15000),
            QStringLiteral("ann.").repeated(100000),
            QString(400000, QLatin1Char('f')) + QStringLiteral("::1"),
        };
        LogScrub::Known known = ann();
        known.people.append(QStringLiteral("ann"));
        for (const QString& line : forUploads) {
            QElapsedTimer timer;
            timer.start();
            LogScrub::scrub(line, known);
            QVERIFY2(timer.elapsed() < 4000, qPrintable(line.left(20) + QString::number(timer.elapsed())));
        }
    }

    // It has no word in it that gives it away, so the quick look has to see its shape.
    void aBotsTokenIsHidden()
    {
        // put together here, so that nothing in this file looks like one
        const QString token = QStringLiteral("M") + QString(11, 'T') + "4" + QString(11, 'z') + '.' + QString(6, 'G') + '.' + QString(38, 'k');
        QCOMPARE(LogScrub::secrets("[bridge] starting with " + token + " now"), QStringLiteral("[bridge] starting with <token> now"));
        QCOMPARE(LogScrub::hide("[bridge] starting with " + token, {}), QStringLiteral("[bridge] starting with <token>"));
        const QString plain = QStringLiteral("at net.minecraft.client.renderer.chunk.ChunkRenderDispatcher.upload(ChunkRenderDispatcher.java:42)");
        QCOMPARE(LogScrub::secrets(plain), plain);
    }
};

QTEST_GUILESS_MAIN(LogScrubTest)

#include "LogScrub_test.moc"
