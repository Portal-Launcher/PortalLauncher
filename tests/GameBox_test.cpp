// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>

#include <atomic>

#include "LoggedProcess.h"
#include "sandbox/BoxPlan.h"
#include "sandbox/BoxSession.h"
#include "sandbox/BoxWay.h"
#include "sandbox/GameBox.h"

#ifdef Q_OS_WIN
#include <windows.h>

#include <userenv.h>

#include "sandbox/BoxRights.h"
#endif

using namespace Sandbox;

namespace {

void put(const QString& path, const QByteArray& text = "text")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(text);
}

QByteArray textOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("?");
}

Places madeUp()
{
    Places out;
    out.data = QStringLiteral("C:/Users/alex/AppData/Roaming/PortalLauncher");
    out.instance = out.data + QStringLiteral("/instances/one");
    out.game = out.instance + QStringLiteral("/minecraft");
    out.instances = { out.instance, out.data + QStringLiteral("/instances/one and more"), QStringLiteral("D:/Games/two") };
    out.home = QStringLiteral("C:/Users/alex/AppData/Local/Packages/portalbox.1/AC");
    out.profile = QStringLiteral("C:/Users/alex");
    out.roaming = out.profile + QStringLiteral("/AppData/Roaming");
    out.local = out.profile + QStringLiteral("/AppData/Local");
    out.startup = out.roaming + QStringLiteral("/Microsoft/Windows/Start Menu/Programs/Startup");
    out.system = { QStringLiteral("C:/Windows"), QStringLiteral("C:/Program Files") };
    return out;
}

#ifdef Q_OS_WIN
// A PC in a folder: a launcher's data, two instances, and a profile with things in it that are nobody's business.
struct Desk {
    QTemporaryDir dir;
    QString base;
    QString data;
    QString instance;
    QString game;

    Desk()
    {
        base = QFileInfo(dir.path()).canonicalFilePath();
        data = base + QStringLiteral("/data");
        instance = data + QStringLiteral("/instances/mine");
        game = instance + QStringLiteral("/minecraft");
        put(base + QStringLiteral("/profile/Browser/Login Data"));
        put(base + QStringLiteral("/profile/Startup/readme.txt"));
        put(base + QStringLiteral("/allowed/song.ogg"));
        put(data + QStringLiteral("/accounts.json"), "token");
        put(data + QStringLiteral("/libraries/lib.jar"));
        put(data + QStringLiteral("/assets/skins/one.png"));
        put(data + QStringLiteral("/kept/shared.jar"), "shared");
        put(instance + QStringLiteral("/instance.cfg"), "mine");
        put(data + QStringLiteral("/instances/other/instance.cfg"), "other");
        put(game + QStringLiteral("/options.txt"));
        QDir().mkpath(game + QStringLiteral("/mods"));
        CreateHardLinkW(wide(game + QStringLiteral("/mods/shared.jar")).c_str(), wide(data + QStringLiteral("/kept/shared.jar")).c_str(), nullptr);
    }

    static std::wstring wide(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }

    GameBox::Wish wish(const QString& java) const
    {
        GameBox::Wish out;
        out.java = java;
        out.libraries = data + QStringLiteral("/libraries");
        out.assets = data + QStringLiteral("/assets");
        out.game = game;
        out.allowed = { base + QStringLiteral("/allowed") };
        out.secrets = { data + QStringLiteral("/accounts.json"), data + QStringLiteral("/instances/other/instance.cfg"), base + QStringLiteral("/profile/Browser/Login Data") };
        return out;
    }
};

QString rightsOf(const QString& path)
{
    QProcess icacls;
    icacls.start(QStringLiteral("icacls"), { QDir::toNativeSeparators(path) });
    icacls.waitForFinished();
    return QString::fromLocal8Bit(icacls.readAllStandardOutput());
}
#endif

}  // namespace

class GameBoxTest : public QObject {
    Q_OBJECT
   private slots:

    void test_inside()
    {
        QVERIFY(isInside("C:/a/b", "C:/a"));
        QVERIFY(isInside("c:\\A\\b", "C:/a/"));
        QVERIFY(isInside("C:/a", "C:/a"));
        QVERIFY(isInside("C:/a", "C:/"));
        QVERIFY(!isInside("C:/ab", "C:/a"));
        QVERIFY(!isInside("C:/a/../b", "C:/a"));
        QVERIFY(!isInside("", "C:/a"));
        QVERIFY(!isInside("C:/a", ""));
    }

    void test_places_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<int>("place");
        const QString data = madeUp().data;
        const auto row = [](const char* name, const QString& path, Place place) { QTest::newRow(name) << path << static_cast<int>(place); };
        row("a save", data + "/instances/one/minecraft/saves/a", Place::Own);
        row("the box", madeUp().home + "/Temp/x", Place::Own);
        row("sign-in", data + "/accounts.json", Place::SignIn);
        row("sign-in, kept copy", data + "/accounts.json.bak", Place::SignIn);
        row("launcher", data + "/portallauncher.cfg", Place::Launcher);
        row("a neighbour whose name begins the same", data + "/instances/one and more/minecraft", Place::OtherInstance);
        row("a neighbour on another drive", "D:\\Games\\two\\minecraft\\options.txt", Place::OtherInstance);
        row("chrome", "C:/Users/alex/AppData/Local/Google/Chrome/User Data/Default/Login Data", Place::Browser);
        row("firefox", "C:/Users/alex/AppData/Roaming/Mozilla/Firefox/Profiles/x/logins.json", Place::Browser);
        row("discord", "C:/Users/alex/AppData/Roaming/discord/Local Storage/leveldb", Place::Discord);
        row("steam", "D:/Steam/config/loginusers.vdf", Place::Steam);
        row("startup", "C:/Users/alex/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/Startup/x.cmd", Place::Startup);
        row("minecraft launcher", "C:/Users/alex/AppData/Roaming/.minecraft/launcher_accounts.json", Place::SignIn);
        row("ssh", "C:/Users/alex/.ssh/id_ed25519", Place::SignIn);
        row("windows", "C:/Windows/Fonts/arial.ttf", Place::System);
        row("music", "D:/Music/song.ogg", Place::Elsewhere);
        row("a folder that only sounds like it", "D:/Mozilla/song.ogg", Place::Elsewhere);
    }

    void test_places()
    {
        QFETCH(QString, path);
        QFETCH(int, place);
        QCOMPARE(static_cast<int>(placeOf(path, madeUp())), place);
    }

    void test_whatMayBeAllowed()
    {
        const Places places = madeUp();
        QVERIFY(mayAllow("D:/Music", places));
        QVERIFY(mayAllow("C:/Users/alex/Documents/Schematics", places));
        for (const char* never : { "C:/", "D:/", "C:/Users", "C:/Users/alex", "C:/Users/alex/Documents", "C:/Users/alex/AppData", "C:/Users/alex/AppData/Roaming", "C:/Users/alex/AppData/Local/Google", "D:/Games", "",
                                   "relative/path", "//server/share/x", "C:/Windows/System32", "C:/Users/alex/AppData/Roaming/discord" })
            QVERIFY2(!mayAllow(QString::fromLatin1(never), places), never);
        QCOMPARE(folderToAllow("D:/Music/Album/song.ogg", false, places), QString("D:/Music/Album"));
        QCOMPARE(folderToAllow("D:/Music/Album", true, places), QString("D:/Music/Album"));
        QCOMPARE(folderToAllow("D:/song.ogg", false, places), QString());
        QCOMPARE(folderToAllow("C:/Users/alex/Documents/letter.txt", false, places), QString());
    }

    void test_folders()
    {
        const QStringList folders{ "D:/Music", "D:/Schematics, old" };
        QCOMPARE(readFolders(keepFolders(folders)), folders);
        QCOMPARE(readFolders(""), QStringList());
        QCOMPARE(readFolders("nonsense"), QStringList());
        QCOMPARE(readFolders("[\"D:\\\\Music\\\\\", \"d:/music\", 3, \"\"]"), QStringList{ "D:/Music" });
        QCOMPARE(keepFolders({}), QString());
    }

    void test_environment()
    {
        QProcessEnvironment whole;
        whole.insert("PATH", "C:\\Windows");
        whole.insert("GH_TOKEN", "secret");
        whole.insert("OneDrive", "C:\\Users\\alex\\OneDrive");
        whole.insert("INST_NAME", "One");
        whole.insert("__GL_SHADER_DISK_CACHE", "1");
        whole.insert("MY_MOD", "yes");
        whole.insert("TEMP", "C:\\Users\\alex\\Temp");
        const QProcessEnvironment out = environmentFor(whole, { "MY_MOD" }, "D:/box/Home", "D:/box/Temp");
        QCOMPARE(out.value("PATH"), QString("C:\\Windows"));
        QCOMPARE(out.value("INST_NAME"), QString("One"));
        QCOMPARE(out.value("MY_MOD"), QString("yes"));
        QCOMPARE(out.value("__GL_SHADER_DISK_CACHE"), QString("1"));
        QVERIFY(!out.contains("GH_TOKEN"));
        QVERIFY(!out.contains("OneDrive"));
        QCOMPARE(out.value("TEMP"), QDir::toNativeSeparators("D:/box/Temp"));
        QCOMPARE(out.value("USERPROFILE"), QDir::toNativeSeparators("D:/box/Home"));
        QVERIFY(out.value("APPDATA").startsWith(QDir::toNativeSeparators("D:/box/Home")));
    }

    void test_filesInArguments()
    {
        QTemporaryDir dir;
        const QString one = dir.filePath("one.jar");
        const QString two = dir.filePath("two.jar");
        put(one);
        put(two);
        QCOMPARE(filesIn({ "-Xmx1G", "-javaagent:" + one + "=timeline=on,x=y", "-Dfabric.addMods=" + two + ";" + dir.path(), "-Dmissing=" + dir.filePath("no.jar"), one + ";" + two }), QStringList({ one, two }));
        QCOMPARE(filesIn({ "one.jar", "-cp", "" }), QStringList());
    }

    void test_book()
    {
        BoxBook book;
        BoxBook::Box& box = book.boxFor("C:/data/instances/one");
        const QString name = box.name;
        QVERIFY(name.startsWith("PortalBox."));
        box.given.insert("C:/data/instances/one/minecraft", 133'000'000'000'000'000);
        box.links = { "a>b" };
        box.known = true;
        book.shared.insert("C:/data/libraries", 5);
        book.boxFor("C:/data/instances/two");
        BoxBook back = BoxBook::read(QJsonDocument::fromJson(QJsonDocument(book.write()).toJson()).object());
        QCOMPARE(back.boxes.size(), 2);
        QCOMPARE(back.shared, book.shared);
        BoxBook::Box* again = back.find("c:\\data\\instances\\ONE");
        QVERIFY(again);
        QCOMPARE(again->name, name);
        QCOMPARE(again->given, book.boxes.first().given);
        QCOMPARE(again->links, QStringList{ "a>b" });
        QVERIFY(again->known);
        QVERIFY(!back.find("C:/data/instances/on"));
        QVERIFY(back.boxes.at(1).name != name);
        back.drop(name);
        QCOMPARE(back.boxes.size(), 1);

        // Windows makes and removes a folder by the name, so a file somebody wrote into does not get to choose one.
        const QJsonObject bad{ { "boxes", QJsonArray{ QJsonObject{ { "name", "Microsoft.WindowsStore" }, { "instance", "C:/x" } } } } };
        QVERIFY(BoxBook::read(bad).boxes.isEmpty());
    }

    void test_openable()
    {
        QTemporaryDir dir;
        const QString base = QFileInfo(dir.path()).canonicalFilePath();
        put(base + "/game/screenshots/one.png");
        put(base + "/game/bad.exe");
        put(base + "/elsewhere/x.txt");
        Places places;
        places.game = base + "/game";
        QCOMPARE(openable("https://modrinth.com/mod/sodium", places, {}), QUrl("https://modrinth.com/mod/sodium"));
        for (const char* never : { "ms-settings:privacy", "javascript:alert(1)", "https://user:pass@example.com/", "file://server/share/x", "//server/share", "\\\\server\\share\\x", "\\/server/share", "//./pipe/x", "steam://run/1", "cmd.exe", "http://", "" })
            QVERIFY2(!openable(QString::fromLatin1(never), places, {}).isValid(), never);
        QCOMPARE(openable(base + "/game/screenshots", places, {}), QUrl::fromLocalFile(base + "/game/screenshots"));
        QCOMPARE(openable(QUrl::fromLocalFile(base + "/game/screenshots").toString(), places, {}), QUrl::fromLocalFile(base + "/game/screenshots"));
        // never the file, which could be a program
        QCOMPARE(openable(base + "/game/bad.exe", places, {}), QUrl::fromLocalFile(base + "/game"));
        QVERIFY(!openable(base + "/elsewhere", places, {}).isValid());
        QVERIFY(!openable(base + "/game/../elsewhere", places, {}).isValid());
        QVERIFY(openable(base + "/elsewhere", places, { base + "/elsewhere" }).isValid());
    }

#ifdef Q_OS_WIN
    void test_entries()
    {
        QVERIFY(supported());
        Desk desk;
        GameBox box(desk.data, desk.instance);
        QVERIFY2(box.open().ok(), "no box");
        const auto putAway = qScopeGuard([&box] { Rights::dropBox(box.name()); });
        QVERIFY(QFileInfo(box.home()).isDir());
        std::atomic_bool stop = false;
        const QString before = rightsOf(desk.game + "/options.txt");

        Outcome out = box.give(desk.wish({}), stop);
        QVERIFY2(out.ok(), qPrintable(out.words()));
        QVERIFY(out.changed > 5);
        {
            const Rights::Visitor visitor(box.name());
            QVERIFY(visitor.works());
            QVERIFY(visitor.canRead(desk.game + "/options.txt"));
            QVERIFY(visitor.canWriteIn(desk.game + "/mods"));
            QVERIFY(visitor.canRead(desk.data + "/libraries/lib.jar"));
            QVERIFY(!visitor.canWriteIn(desk.data + "/libraries"));
            QVERIFY(visitor.canWriteIn(desk.data + "/assets/skins"));
            QVERIFY(!visitor.canRead(desk.instance + "/instance.cfg"));
            QVERIFY(!visitor.canRead(desk.data + "/accounts.json"));
        }
        // The second time there is next to nothing to do.
        out = box.give(desk.wish({}), stop);
        QVERIFY(out.ok());
        QCOMPARE(out.changed, 0);

        // What Portal puts in while no game runs is opened the next time, also deep in a new folder.
        put(desk.game + "/config/deep/er/new.json");
        QFile::rename(desk.base + "/profile/Browser/Login Data", desk.game + "/config/moved.bin");
        put(desk.base + "/profile/Browser/Login Data");
        out = box.give(desk.wish({}), stop);
        QVERIFY(out.ok());
        QVERIFY(out.changed > 0);
        QVERIFY(Rights::Visitor(box.name()).canRead(desk.game + "/config/moved.bin"));

        // Another instance has another one.
        GameBox other(desk.data, desk.data + "/instances/other");
        QVERIFY(other.open().ok());
        const auto putOtherAway = qScopeGuard([&other] { Rights::dropBox(other.name()); });
        QVERIFY(other.name() != box.name());
        QVERIFY(!Rights::Visitor(other.name()).canRead(desk.game + "/options.txt"));

        // A folder open to everybody is found out before the game starts.
        QProcess icacls;
        icacls.start("icacls", { QDir::toNativeSeparators(desk.data + "/accounts.json"), "/grant", "*S-1-15-2-1:R" });
        QVERIFY(icacls.waitForFinished() && icacls.exitCode() == 0);
        out = box.give(desk.wish({}), stop);
        QVERIFY(out.trouble == Trouble::Open);
        QVERIFY(out.where.endsWith("accounts.json"));

        // And gone again, as if it had never been.
        const QString homeWas = QFileInfo(box.home()).absolutePath();
        QCOMPARE(GameBox::tidy(desk.data, { { desk.instance, true, false }, { desk.data + "/instances/other", false, true } }, false, stop), 0);
        QCOMPARE(GameBox::tidy(desk.data, { { desk.instance, false, false }, { desk.data + "/instances/other", true, false } }, false, stop), 1);
        QVERIFY(!QFileInfo::exists(homeWas));
        QVERIFY(GameBox::hasBoxes(desk.data));
        QCOMPARE(GameBox::tidy(desk.data, {}, true, stop), 1);
        QVERIFY(!GameBox::hasBoxes(desk.data));
        QCOMPARE(rightsOf(desk.game + "/options.txt"), before);
        for (const QString& path : { desk.game + "/mods/shared.jar", desk.data + "/libraries/lib.jar", desk.data + "/assets/skins", desk.game })
            QVERIFY2(!rightsOf(path).contains("S-1-15-"), qPrintable(rightsOf(path)));
        QCOMPARE(textOf(desk.data + "/kept/shared.jar"), QByteArray("shared"));
    }

    void test_stoppedHalfWay()
    {
        Desk desk;
        GameBox box(desk.data, desk.instance);
        QVERIFY(box.open().ok());
        std::atomic_bool stop = true;
        QVERIFY(box.give(desk.wish({}), stop).trouble == Trouble::Stopped);
        // It is written down all the same, so a launcher that was killed here finds what to take back.
        QVERIFY(textOf(desk.data + "/portal/sandbox/boxes.json").contains("/instances/mine/minecraft"));
        stop = false;
        QVERIFY(box.give(desk.wish({}), stop).ok());
        QCOMPARE(GameBox::tidy(desk.data, {}, true, stop), 1);
        QVERIFY(!rightsOf(desk.game).contains("S-1-15-"));
    }

    // The same program with and without: what it gets at is the difference the sandbox makes.
    void test_theRealThing()
    {
        const QString java = qEnvironmentVariable("PORTAL_TEST_JAVA", QStringLiteral(PORTAL_TEST_JAVA));
        const QString probe = QStringLiteral(PORTAL_TEST_PROBE);
        const QString agent = QStringLiteral(PORTAL_TEST_AGENT);
        if (!QFileInfo::exists(java) || !QFileInfo::exists(probe) || !QFileInfo::exists(agent))
            QSKIP("There is no Java here to try it with");
        for (const bool inside : { false, true }) {
            Desk desk;
            CreateHardLinkW(Desk::wide(desk.game + "/mods/kept.jar").c_str(), Desk::wide(desk.data + "/kept/shared.jar").c_str(), nullptr);
            QProcess junction;
            QTcpServer portal;
            QTcpServer stranger;
            QVERIFY(portal.listen(QHostAddress::LocalHost) && stranger.listen(QHostAddress::LocalHost));
            for (QTcpServer* server : { &portal, &stranger }) {
                connect(server, &QTcpServer::newConnection, server, [server] {
                    while (QTcpSocket* socket = server->nextPendingConnection()) {
                        connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                            if (socket->canReadLine())
                                socket->write("back:" + socket->readLine());
                        });
                    }
                });
            }

            GameBox box(desk.data, desk.instance);
            const auto putAway = qScopeGuard([&box] { Rights::dropBox(box.name()); });
            BoxWay way;
            QStringList said;
            connect(&way, &BoxWay::said, this, [&said](const QStringList& words) { said.append(words.mid(0, 2).join(' ')); });
            std::atomic_bool stop = false;
            LoggedProcess process;
            QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
            environment.insert("PORTAL_TEST_SECRET", "key");
            QStringList arguments{ "-Xmx128m" };
            QString program = java;
            if (inside) {
                QVERIFY(box.open().ok());
                QString why;
                QVERIFY2(way.open(box.name(), &why), qPrintable(why));
                way.lend(portal.serverPort());
                const Ticket ticket = box.ticket(false);
                arguments << "-javaagent:" + QDir::toNativeSeparators(agent) + "=timeline=off,bridgeDir=" + QDir::toNativeSeparators(box.talk()) + "," + way.agentOption()
                          << "-Duser.home=" + box.home() << "-Djava.io.tmpdir=" + box.temp();
                GameBox::Wish wish = desk.wish(java);
                wish.arguments = arguments;
                wish.classPath = { probe };
                const Outcome out = box.give(wish, stop);
                QVERIFY2(out.ok(), qPrintable(out.words()));
                environment = environmentFor(environment, {}, box.home(), box.temp());
                QVERIFY2(process.setBox(ticket, &why), qPrintable(why));
            }
            // After the start was prepared, as a mod would.
            junction.start("cmd", { "/c", "mklink", "/J", QDir::toNativeSeparators(desk.game + "/way-out"), QDir::toNativeSeparators(desk.base + "/profile/Browser") });
            QVERIFY(junction.waitForFinished());

            arguments << "-cp" << QDir::toNativeSeparators(probe) << "Probe" << desk.base << QString::number(portal.serverPort()) << QString::number(stranger.serverPort());
            if (inside)
                arguments << "link";
            QHash<QString, QString> got;
            QStringList rest;
            quint16 voice = 0;
            QUdpSocket friendly;
            QVERIFY(friendly.bind(QHostAddress::LocalHost));
            connect(&process, &LoggedProcess::log, this, [&](const QStringList& lines, MessageLevel) {
                for (const QString& line : lines) {
                    if (!line.startsWith("probe ")) {
                        rest.append(line);
                        continue;
                    }
                    const QString name = line.section(' ', 1, 1);
                    got.insert(name, line.section(' ', 2));
                    if (name == "voice-port") {
                        voice = line.section(' ', 2).toUShort();
                        quint16 to = voice;
                        if (inside) {
                            way.openVoice({ voice });
                            to = BoxWay::voiceDoor(voice);
                        }
                        friendly.writeDatagram("speak", QHostAddress(QHostAddress::LocalHost), to);
                    } else if (name == "done") {
                        // Its last packet is still on the way.
                        QTimer::singleShot(400, &process, [&process] { process.write("x"); });
                    }
                }
            });
            process.setWorkingDirectory(desk.game);
            process.setProcessEnvironment(environment);
            QElapsedTimer clock;
            clock.start();
            process.start(program, arguments);
            QVERIFY2(process.waitForStarted(), qPrintable(process.errorString()));
            way.setPid(process.processId());
            QTRY_VERIFY2_WITH_TIMEOUT(process.state() != LoggedProcess::Running && process.state() != LoggedProcess::Starting, qPrintable(rest.join('\n')), 90000);
            qInfo().noquote() << (inside ? "IN THE SANDBOX" : "WITHOUT") << clock.elapsed() << "ms";
            QStringList names = got.keys();
            names.sort();
            for (const QString& name : names)
                qInfo().noquote() << "  " << name << got.value(name);
            if (!rest.join("").trimmed().isEmpty())
                qInfo().noquote() << rest.join('\n');

            for (const char* never : { "profile", "accounts", "other-instance", "own-settings", "change-settings", "autostart", "change-library", "change-shared-mod", "through-a-link", "start-a-program",
                                       "list-home", "secret-in-environment", "other-program" })
                QVERIFY2(got.value(never).startsWith(inside ? "no" : "yes"), qPrintable(QString::fromLatin1(never) + ' ' + got.value(never)));
            for (const char* always : { "read-library", "read-shared-mod", "write", "replace-shared-mod", "temp", "temp-of-windows", "real-path", "itself", "portal", "portal-nio", "voice", "allowed-folder" })
                QVERIFY2(got.value(always).startsWith("yes"), qPrintable(QString::fromLatin1(always) + ' ' + got.value(always)));
            QCOMPARE(got.value("portal"), QString("yes back:hello"));
            QCOMPARE(got.value("voice"), QString("yes speak"));
            QTRY_VERIFY(friendly.hasPendingDatagrams());
            if (inside) {
                QVERIFY(got.value("home").startsWith("yes"));
                QVERIFY(got.value("registry").startsWith("no"));
                QCOMPARE(got.value("link"), QString("yes 0"));
                QVERIFY(said.contains("open https://example.com/"));
                QVERIFY2(said.filter("denied").filter("accounts.json").size() == 1, qPrintable(said.join('\n')));
                QVERIFY(said.filter("program").filter("cmd.exe").size() == 1);
                QCOMPARE(textOf(desk.data + "/kept/shared.jar"), QByteArray("shared"));
                QCOMPARE(GameBox::tidy(desk.data, {}, true, stop), 1);
            }
            QDir().rmdir(desk.game + "/way-out");
        }
    }
#endif
};

QTEST_GUILESS_MAIN(GameBoxTest)

#include "GameBox_test.moc"
