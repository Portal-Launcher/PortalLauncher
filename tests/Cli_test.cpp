// SPDX-License-Identifier: GPL-3.0-only
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <functional>

#include "PlayStats.h"
#include "archive/ArchiveReader.h"
#include "cli/CliCommand.h"
#include "cli/CliLibrary.h"
#include "cli/CliTalk.h"
#include "cli/CliWork.h"

using Cli::Answer;
using Cli::Command;

namespace {

// JSON with single quotes, so that no line here needs a raw string: moc reads this file too.
QByteArray js(const char* text)
{
    return QByteArray(text).replace('\'', '"');
}

void put(const QString& path, const QByteArray& bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

// The launcher's own options that a command reads, as Application.cpp adds them.
Command parse(const QStringList& arguments, const QString& cwd = QDir::tempPath())
{
    QCommandLineParser parser;
    parser.addOptions({ { { "l", "launch" }, "x", "instance" },
                        { { "s", "server" }, "x", "address" },
                        { { "w", "world" }, "x", "world" },
                        { { "a", "profile" }, "x", "profile" },
                        { { "o", "offline" }, "x", "offline" } });
    parser.addOptions(Cli::options());
    if (!parser.parse(QStringList{ "launcher" } + arguments)) {
        Command wrong;
        wrong.problem = parser.errorText();
        return wrong;
    }
    return Cli::read(parser, cwd);
}

// A data folder with three instances in two folders.
Cli::Places library(const QTemporaryDir& dir)
{
    const QString data = dir.path();
    put(data + "/launcher.cfg", "[General]\nConfigVersion=1.3\nInstanceDir=instances\nAdditionalInstanceDirs=\"[\\\"" +
                                    QDir(data).filePath("more").toUtf8() + "\\\"]\"\nIconsDir=icons\n");
    put(data + "/instances/alpha/instance.cfg",
        "[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname=Sky pack\niconKey=mine\ntotalTimePlayed=45000\nlastTimePlayed=600\n"
        "lastLaunchTime=1790000000000\n");
    put(data + "/instances/alpha/mmc-pack.json",
        js("{'components':[{'uid':'org.lwjgl3','version':'3.3.3'},{'uid':'net.minecraft','version':'1.21.1'},"
           "{'uid':'net.fabricmc.intermediary','version':'1.21.1'},{'uid':'net.fabricmc.fabric-loader','version':'0.16.10'}],'formatVersion':1}"));
    put(data + "/instances/alpha/minecraft/saves/New World/level.dat", "x");
    put(data + "/instances/alpha/minecraft/saves/Broken/readme.txt", "x");
    put(data + "/instances/alpha/minecraft/mods/a.jar", "x");
    put(data + "/instances/alpha/minecraft/mods/b.jar.disabled", "x");
    put(data + "/instances/alpha/minecraft/mods/notes.txt", "x");
    put(data + "/instances/alpha/minecraft/options.txt", "fov:0.0\n");
    put(data + "/instances/alpha/minecraft/logs/latest.log", "x");
    put(data + "/instances/alpha/minecraft/screenshots/one.png", "x");
    put(data + "/instances/beta/instance.cfg", "[General]\nConfigVersion=1.3\nname=sky PACK\n");
    put(data + "/instances/beta/.minecraft/options.txt", "x");
    put(data + "/instances/notone/readme.txt", "x");
    put(data + "/instances/other/instance.cfg", "[General]\nConfigVersion=1.3\nInstanceType=Legacy\nname=Old\n");
    put(data + "/more/gamma/instance.cfg", "[General]\nConfigVersion=1.3\nname=Vanilla 2\n");
    put(data + "/more/gamma/mmc-pack.json", js("{'components':[{'uid':'net.minecraft','cachedVersion':'26.2'}]}"));
    put(data + "/instgroups.json", js("{'formatVersion':'1','groups':{'Modded':{'hidden':false,'instances':['alpha','gone']}}}"));
    put(data + "/icons/mine.png", "icon");
    put(data + "/accounts.json", js("{'formatVersion':3,'accounts':[{'type':'MSA','profile':{'id':'1','name':'Steve'}},{'type':'MSA'}]}"));
    return Cli::Places::fromDisk(data, { "launcher.cfg", "other.cfg" });
}

QStringList zipFiles(const QString& zip)
{
    MMCZip::ArchiveReader reader(zip);
    if (!reader.collectFiles())
        return { "unreadable" };
    QStringList files = reader.getFiles();
    files.sort();
    return files;
}

Answer exported(const Cli::Places& places, const Command& command)
{
    Answer result;
    bool done = false;
    QObject context;
    Cli::runExport(Cli::planExport(places, command), &context, [&](const Answer& answer) {
        result = answer;
        done = true;
    });
    if (!QTest::qWaitFor([&done] { return done; }, 30000))
        return Answer::failed(Cli::NoAnswer, "never finished");
    return result;
}

// What a running launcher does with the name it is given, from another thread since ask() blocks.
struct Answering {
    QList<QByteArray> answers;
    QList<QThread*> threads;
    int asked = 0;

    bool operator()(const QString& name)
    {
        const QByteArray bytes = answers.value(asked++);
        QThread* thread = QThread::create([name, bytes] {
            QLocalSocket socket;
            socket.connectToServer(name);
            if (!socket.waitForConnected(5000))
                return;
            if (!bytes.isEmpty()) {
                socket.write(bytes);
                socket.waitForBytesWritten(5000);
            }
            socket.disconnectFromServer();
        });
        threads.append(thread);
        thread->start();
        return true;
    }
    ~Answering()
    {
        for (QThread* thread : threads) {
            thread->wait();
            delete thread;
        }
    }
};

}  // namespace

class CliTest : public QObject {
    Q_OBJECT

   private slots:
    void commandsAreRead()
    {
        QCOMPARE(parse({}).kind, Command::Kind::None);
        QVERIFY(parse({}).problem.isEmpty());

        const Command list = parse({ "--list", "--json" });
        QCOMPARE(list.kind, Command::Kind::List);
        QVERIFY(list.json && list.isQuery() && list.problem.isEmpty());

        const Command info = parse({ "--info", "My pack" });
        QCOMPARE(info.kind, Command::Kind::Info);
        QCOMPARE(info.target, QStringLiteral("My pack"));

        const Command launch = parse({ "-l", "alpha", "-s", "play.example.org", "-a", "Steve", "-o", "Alex" });
        QCOMPARE(launch.kind, Command::Kind::Launch);
        QVERIFY(!launch.isQuery());
        QCOMPARE(launch.server, QStringLiteral("play.example.org"));
        QCOMPARE(launch.account, QStringLiteral("Steve"));
        QVERIFY(launch.offline);
        QCOMPARE(launch.offlineName, QStringLiteral("Alex"));

        const Command out = parse({ "--export", "alpha", "--output", "backups/a", "--leave-out", "minecraft\\saves\\", "--leave-out",
                                    "minecraft/saves", "--leave-out", "notes.txt", "--no-playtime", "--overwrite", "--include-private" });
        QVERIFY2(out.problem.isEmpty(), qPrintable(out.problem));
        QCOMPARE(out.kind, Command::Kind::Export);
        QCOMPARE(out.output, QDir::cleanPath(QDir(QDir::tempPath()).absoluteFilePath("backups/a")) + ".zip");
        QCOMPARE(out.leaveOut, (QStringList{ "minecraft/saves", "notes.txt" }));
        QVERIFY(!out.playtime && out.overwrite && out.includePrivate);
        QVERIFY(!parse({ "--export", "alpha", "--output", "a.zip" }).includePrivate);
        QVERIFY(parse({ "--export", "alpha", "--output", "a.ZIP" }).output.endsWith("/a.ZIP"));
        QVERIFY(parse({ "--export", "alpha", "--output", "a.zip" }).playtime);

        const Command in = parse({ "--import-instance", "../pack.zip", "--name", " Mine ", "--group", "Modded" });
        QVERIFY2(in.problem.isEmpty(), qPrintable(in.problem));
        QCOMPARE(in.target, QDir::cleanPath(QDir(QDir::tempPath()).absoluteFilePath("../pack.zip")));
        QCOMPARE(in.name, QStringLiteral("Mine"));
        QCOMPARE(in.group, QStringLiteral("Modded"));
    }

    void whatDoesNotFitIsSaid_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("two commands") << QStringList{ "--list", "--info", "a" };
        QTest::newRow("launch and export") << QStringList{ "--launch", "a", "--export", "a", "--output", "x" };
        QTest::newRow("json alone") << QStringList{ "--json" };
        QTest::newRow("export without a file") << QStringList{ "--export", "a" };
        QTest::newRow("output without export") << QStringList{ "--list", "--output", "x" };
        QTest::newRow("leave out without export") << QStringList{ "--info", "a", "--leave-out", "x" };
        QTest::newRow("private without export") << QStringList{ "--list", "--include-private" };
        QTest::newRow("name without import") << QStringList{ "--list", "--name", "x" };
        QTest::newRow("leaving the folder") << QStringList{ "--export", "a", "--output", "x", "--leave-out", "../other" };
        QTest::newRow("a whole path") << QStringList{ "--export", "a", "--output", "x", "--leave-out", "C:\\Users" };
        QTest::newRow("server and world") << QStringList{ "--launch", "a", "--server", "s", "--world", "w" };
        QTest::newRow("no value") << QStringList{ "--info" };
        QTest::newRow("empty value") << QStringList{ "--info", " " };
        QTest::newRow("unknown") << QStringList{ "--lsit" };
    }
    void whatDoesNotFitIsSaid()
    {
        QFETCH(QStringList, arguments);
        QVERIFY(!parse(arguments).problem.isEmpty());
    }

    void pathsStayInside()
    {
        QCOMPARE(Cli::insidePath("minecraft/saves/"), QStringLiteral("minecraft/saves"));
        QCOMPARE(Cli::insidePath(" a\\b "), QStringLiteral("a/b"));
        for (const char* wrong : { "", "/", "/etc", "..", "a/../b", "a//b", "./a", "C:/x", "a/..", "\\\\server\\share" })
            QVERIFY2(Cli::insidePath(wrong).isEmpty(), wrong);
    }

    void helpNamesEveryOption()
    {
        const QString help = Cli::help("portal");
        for (const QCommandLineOption& option : Cli::options()) {
            for (const QString& name : option.names())
                QVERIFY2(help.contains("--" + name), qPrintable(name));
        }
        for (const char* own : { "--launch", "--server", "--world", "--profile", "--offline", "--dir", "--import", "--show",
                                 "--show-window",
                                 "--classic", "--alive", "--warm", "--release", "--help", "--version", "Exit codes" })
            QVERIFY2(help.contains(own), own);
        QVERIFY(help.startsWith("Usage: portal "));
        QVERIFY(!help.contains("%1") && !help.contains("%2"));
        for (const QString& line : help.split('\n'))
            QVERIFY2(line.size() <= 130, qPrintable(line));
    }

    void timeReadsShort()
    {
        QCOMPARE(Cli::duration(0), QStringLiteral("0 min"));
        QCOMPARE(Cli::duration(-5), QStringLiteral("0 min"));
        QCOMPARE(Cli::duration(59 * 60 + 59), QStringLiteral("59 min"));
        QCOMPARE(Cli::duration(3600), QStringLiteral("1 h"));
        QCOMPARE(Cli::duration(45000), QStringLiteral("12 h 30 min"));
    }

    void theLibraryIsReadFromDisk()
    {
        QTemporaryDir dir;
        const Cli::Places places = library(dir);
        QCOMPARE(places.instanceDirs.size(), 2);
        const QList<Cli::Instance> all = Cli::instances(places, { "beta" });
        QCOMPARE(all.size(), 3);
        // By name, and the same name by id.
        QCOMPARE(all.at(0).id, QStringLiteral("alpha"));
        QCOMPARE(all.at(1).id, QStringLiteral("beta"));
        QCOMPARE(all.at(2).id, QStringLiteral("gamma"));

        const Cli::Instance& alpha = all.at(0);
        QCOMPARE(alpha.name, QStringLiteral("Sky pack"));
        QCOMPARE(alpha.group, QStringLiteral("Modded"));
        QCOMPARE(alpha.minecraft, QStringLiteral("1.21.1"));
        QCOMPARE(alpha.loader, QStringLiteral("Fabric"));
        QCOMPARE(alpha.loaderVersion, QStringLiteral("0.16.10"));
        QCOMPARE(alpha.playedSeconds, qint64(45000));
        QVERIFY(!alpha.running);
        QVERIFY(alpha.gameRoot.endsWith("/alpha/minecraft"));
        QCOMPARE(alpha.worlds(), QStringList{ "New World" });
        const QJsonObject json = alpha.toJson(true);
        QCOMPARE(json.value("mods").toObject().value("total").toInt(), 2);
        QCOMPARE(json.value("mods").toObject().value("disabled").toInt(), 1);
        QCOMPARE(json.value("lastPlayed").toString(), QStringLiteral("2026-09-21T14:13:20Z"));
        QVERIFY(!alpha.toJson(false).contains("worlds"));

        QVERIFY(all.at(1).running);
        QVERIFY(all.at(1).gameRoot.endsWith("/beta/.minecraft"));
        QVERIFY(all.at(1).loader.isEmpty());
        QVERIFY(all.at(1).toJson(false).value("lastPlayed").isNull());
        QCOMPARE(all.at(2).minecraft, QStringLiteral("26.2"));
        QCOMPARE(Cli::profiles(dir.path()), QStringList{ "Steve" });

        // A data folder nobody has used yet is an empty library, not a mistake.
        QTemporaryDir fresh;
        const Cli::Places none = Cli::Places::fromDisk(fresh.path(), { "launcher.cfg" });
        QVERIFY(none.instanceDirs.first().endsWith("/instances"));
        QVERIFY(Cli::instances(none).isEmpty());
        QCOMPARE(Cli::list(none).exit, int(Cli::Ok));
        QVERIFY(Cli::list(none).text(Command::Kind::List).contains("no instances"));
    }

    void anInstanceIsFoundByIdOrName()
    {
        QTemporaryDir dir;
        const QList<Cli::Instance> all = Cli::instances(library(dir));
        QCOMPARE(Cli::find(all, "gamma").index, 2);
        QCOMPARE(Cli::find(all, "vanilla 2").index, 2);
        const Cli::Found twice = Cli::find(all, "Sky Pack");
        QCOMPARE(twice.index, -1);
        QVERIFY(twice.problem.contains("alpha, beta"));
        const Cli::Found none = Cli::find(all, "nothing");
        QCOMPARE(none.index, -1);
        QVERIFY(none.problem.contains("nothing"));
        // An id is never mistaken for a name.
        QCOMPARE(Cli::find(all, "beta").index, 1);
    }

    void answersReadWell()
    {
        QTemporaryDir dir;
        const Cli::Places places = library(dir);
        const QString list = Cli::list(places, { "gamma" }).text(Command::Kind::List);
        const QStringList lines = list.split('\n', Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 4);
        QVERIFY(lines.at(0).startsWith("ID "));
        QCOMPARE(lines.at(1), QStringLiteral("alpha  Sky pack   1.21.1     Fabric 0.16.10  12 h 30 min"));
        QCOMPARE(lines.at(3), QStringLiteral("gamma  Vanilla 2  26.2       -               0 min        running"));

        const Answer info = Cli::info(places, "alpha");
        QCOMPARE(info.exit, int(Cli::Ok));
        const QString words = info.text(Command::Kind::Info);
        QVERIFY(words.contains("Loader       Fabric 0.16.10"));
        QVERIFY(words.contains("Mods         2 (1 off)"));
        QVERIFY(words.contains("Worlds       New World"));
        QVERIFY(words.contains("Group        Modded"));
        const QJsonObject printed = QJsonDocument::fromJson(info.json()).object();
        QCOMPARE(printed.value("instance").toObject().value("id").toString(), QStringLiteral("alpha"));

        const Answer missing = Cli::info(places, "nothing");
        QCOMPARE(missing.exit, int(Cli::NotFound));
        QVERIFY(missing.text(Command::Kind::Info).isEmpty());
        const QJsonObject error = QJsonDocument::fromJson(missing.json()).object().value("error").toObject();
        QCOMPARE(error.value("code").toInt(), 3);
        QVERIFY(!error.value("message").toString().isEmpty());
    }

    void aLaunchIsCheckedFirst()
    {
        QTemporaryDir dir;
        const Cli::Places places = library(dir);
        Command launch;
        launch.kind = Command::Kind::Launch;
        launch.target = "Vanilla 2";
        Answer ok = Cli::checkLaunch(places, launch);
        QCOMPARE(ok.exit, int(Cli::Ok));
        QCOMPARE(ok.data.value("instance").toObject().value("id").toString(), QStringLiteral("gamma"));
        QCOMPARE(ok.text(Command::Kind::Launch), QStringLiteral("Starting Vanilla 2.\n"));

        launch.target = "alpha";
        launch.world = "New World";
        launch.account = "Steve";
        QCOMPARE(Cli::checkLaunch(places, launch).exit, int(Cli::Ok));
        launch.world = "Broken";
        QCOMPARE(Cli::checkLaunch(places, launch).exit, int(Cli::NotFound));
        QVERIFY(Cli::checkLaunch(places, launch).problem.contains("New World"));
        launch.world.clear();
        launch.account = "steve";
        QCOMPARE(Cli::checkLaunch(places, launch).exit, int(Cli::NotFound));
        launch.account.clear();
        launch.offline = true;
        QCOMPARE(Cli::checkLaunch(places, launch).exit, int(Cli::WrongUse));
        launch.target = "nothing";
        QCOMPARE(Cli::checkLaunch(places, launch).exit, int(Cli::NotFound));
    }

    void anExportIsWrittenWhole()
    {
        QTemporaryDir dir;
        const Cli::Places places = library(dir);
        Command command;
        command.kind = Command::Kind::Export;
        command.target = "Sky pack";
        command.output = dir.filePath("out/a.zip");
        // Two are called that.
        QCOMPARE(exported(places, command).exit, int(Cli::NotFound));
        command.target = "alpha";
        // Nowhere to write.
        QCOMPARE(exported(places, command).exit, int(Cli::NotFound));
        QVERIFY(QDir(dir.path()).mkdir("out"));

        // Not while its files are half of one version and half of the next, nor with mods a search has switched off.
        const QString alpha = dir.filePath("instances/alpha");
        put(alpha + "/.portal-swap/swap.json", "{}");
        const Answer half = exported(places, command);
        QCOMPARE(half.exit, int(Cli::Failed));
        QVERIFY(half.problem.contains("update"));
        QVERIFY(QFile::exists(alpha + "/.portal-swap/swap.json"));
        QVERIFY(QDir(alpha + "/.portal-swap").removeRecursively());
        put(alpha + "/.portal-hunt.json", js("{'applied':true,'off':['b.jar']}"));
        QCOMPARE(exported(places, command).exit, int(Cli::Failed));
        // One that has put everything back is no obstacle, and stays here.
        put(alpha + "/.portal-hunt.json", js("{'applied':false}"));
        QVERIFY(!QFile::exists(command.output));

        const Answer first = exported(places, command);
        QVERIFY2(first.exit == Cli::Ok, qPrintable(first.problem));
        QCOMPARE(first.data.value("file").toString(), command.output);
        QVERIFY(first.data.value("bytes").toInteger() > 0);
        QVERIFY(first.text(Command::Kind::Export).startsWith("Exported Sky pack to "));
        QCOMPARE(zipFiles(command.output),
                 (QStringList{ "instance.cfg", "mine.png", "minecraft/mods/a.jar", "minecraft/mods/b.jar.disabled",
                               "minecraft/mods/notes.txt",
                               "minecraft/options.txt", "minecraft/saves/Broken/readme.txt", "minecraft/saves/New World/level.dat",
                               "minecraft/screenshots/one.png", "mmc-pack.json", "portal-playtime.json" }));
        MMCZip::ArchiveReader reader(command.output);
        const auto stats = PlayStats::fromJson(reader.readFile(PlayStats::FileName).value_or(QByteArray()), 1800000000000);
        QVERIFY(stats.has_value());
        QCOMPARE(stats->totalSeconds, qint64(45000));
        QCOMPARE(stats->lastLaunch, qint64(1790000000000));
        QVERIFY(!QFile::exists(command.output + ".part"));

        // Not over a file that is there, unless asked.
        const Answer again = exported(places, command);
        QCOMPARE(again.exit, int(Cli::Failed));
        QVERIFY(again.problem.contains("--overwrite"));

        command.overwrite = true;
        command.playtime = false;
        command.leaveOut = QStringList{ "minecraft/saves", "minecraft/mods/notes.txt", "mine.png" };
        const Answer second = exported(places, command);
        QVERIFY2(second.exit == Cli::Ok, qPrintable(second.problem));
        QCOMPARE(zipFiles(command.output), (QStringList{ "instance.cfg", "mine.png", "minecraft/mods/a.jar",
                                                         "minecraft/mods/b.jar.disabled",
                                                         "minecraft/options.txt", "minecraft/screenshots/one.png", "mmc-pack.json" }));
        MMCZip::ArchiveReader lean(command.output);
        const QByteArray cfg = lean.readFile("instance.cfg").value_or(QByteArray());
        QVERIFY(cfg.contains("name=Sky pack"));
        QVERIFY(!cfg.contains("TimePlayed") && !cfg.contains("lastLaunchTime"));
        // The instance itself still knows.
        QCOMPARE(Cli::instances(places).first().playedSeconds, qint64(45000));
    }

    void privateFilesStayUnlessAskedFor()
    {
        QTemporaryDir dir;
        const Cli::Places places = library(dir);
        // Made up.
        const QByteArray value = QByteArray("q7Zk2mXw") + "9RtB4vNc";
        put(dir.filePath("instances/alpha/minecraft/config/db.yml"), "a: 1\npass" + QByteArray("word: ") + value + "\n");
        put(dir.filePath("instances/alpha/minecraft/accounts.json"), "{}");
        Command command;
        command.kind = Command::Kind::Export;
        command.target = "alpha";
        command.output = dir.filePath("a.zip");
        const Answer without = exported(places, command);
        QVERIFY2(without.exit == Cli::Ok, qPrintable(without.problem));
        QVERIFY(!zipFiles(command.output).contains("minecraft/config/db.yml"));
        QVERIFY(!zipFiles(command.output).contains("minecraft/accounts.json"));
        QCOMPARE(without.data.value("heldBack").toArray().size(), 2);
        const QString said = without.text(Command::Kind::Export);
        QVERIFY2(said.contains("minecraft/config/db.yml, line 2: a password. The pack may need it"), qPrintable(said));
        QVERIFY(said.contains("--include-private"));
        QVERIFY(!said.contains(QString::fromLatin1(value)) && !without.json().contains(value));

        command.includePrivate = true;
        command.overwrite = true;
        const Answer with = exported(places, command);
        QVERIFY2(with.exit == Cli::Ok, qPrintable(with.problem));
        QVERIFY(zipFiles(command.output).contains("minecraft/config/db.yml"));
        QVERIFY(zipFiles(command.output).contains("minecraft/accounts.json"));
        QVERIFY(!with.data.contains("heldBack"));
        QVERIFY(with.text(Command::Kind::Export).contains("Taken along"));
    }

    void commandsTravel()
    {
        Command command;
        command.kind = Command::Kind::Export;
        command.target = "alpha";
        command.output = "/x/a.zip";
        command.leaveOut = QStringList{ "minecraft/saves" };
        command.playtime = false;
        command.overwrite = true;
        command.includePrivate = true;
        QJsonObject wire = command.toJson();
        const Command back = Command::fromJson(wire);
        QCOMPARE(back.kind, Command::Kind::Export);
        QCOMPARE(back.target, command.target);
        QCOMPARE(back.output, command.output);
        QCOMPARE(back.leaveOut, command.leaveOut);
        QVERIFY(!back.playtime && back.overwrite && back.includePrivate);
        // What arrives is checked again.
        wire.insert("leaveOut", QJsonArray{ "../../etc", "ok/this", 5 });
        wire.insert("kind", "format-disk");
        QCOMPARE(Command::fromJson(wire).leaveOut, QStringList{ "ok/this" });
        QCOMPARE(Command::fromJson(wire).kind, Command::Kind::None);

        Answer answer = Answer::failed(Cli::NotFound, "No such thing.");
        answer.data.insert("a", 1);
        const Answer same = Answer::fromWire(answer.toWire());
        QCOMPARE(same.exit, int(Cli::NotFound));
        QCOMPARE(same.problem, answer.problem);
        QCOMPARE(same.data, answer.data);
        QVERIFY(!same.busy);
        QCOMPARE(Answer::fromWire("").exit, int(Cli::NoAnswer));
        QCOMPARE(Answer::fromWire("{\"exi").exit, int(Cli::NoAnswer));
        QCOMPARE(Answer::fromWire("[]").exit, int(Cli::NoAnswer));
        QCOMPARE(Answer::fromWire("{\"exit\":900}").exit, int(Cli::Failed));
    }

    void replyNamesAreOurs()
    {
        const QString name = Cli::newReplyName();
        QVERIFY(Cli::isReplyName(name));
        QVERIFY(name != Cli::newReplyName());
        for (const char* wrong : { "", "portal-cli-", "portal-cli-XYZ", "pl0123456789ab", "portal-cli-0123456789abcdef0123456789abcdef-x",
                                   "../portal-cli-0123456789abcdef0123456789abcdef" })
            QVERIFY2(!Cli::isReplyName(wrong), wrong);
    }

    void theAnswerComesBack()
    {
        Answer told;
        told.data.insert("instances", QJsonArray());
        Answering running;
        running.answers = { told.toWire() };
        QString name;
        const Answer got = Cli::ask([&](const QString& reply) {
            name = reply;
            return running(reply);
        });
        QVERIFY(Cli::isReplyName(name));
        QCOMPARE(got.exit, int(Cli::Ok));
        QVERIFY(got.data.contains("instances"));
    }

    void aStartingLauncherIsAskedAgain()
    {
        Answer busy = Answer::failed(Cli::NoAnswer, "Still starting.");
        busy.busy = true;
        Answering running;
        running.answers = { busy.toWire(), busy.toWire(), Answer().toWire() };
        QCOMPARE(Cli::ask(std::ref(running)).exit, int(Cli::Ok));
        QCOMPARE(running.asked, 3);

        // Not for ever.
        Answering never;
        never.answers = { busy.toWire(), busy.toWire() };
        const Answer gaveUp = Cli::ask(std::ref(never), 0);
        QCOMPARE(gaveUp.exit, int(Cli::NoAnswer));
        QCOMPARE(never.asked, 1);
    }

    void aLauncherThatLeavesIsNoAnswer()
    {
        Answering quits;
        QCOMPARE(Cli::ask(std::ref(quits)).exit, int(Cli::NoAnswer));
        QCOMPARE(Cli::ask([](const QString&) { return false; }).exit, int(Cli::NoAnswer));
    }

    void aReplyReachesTheOneWhoAsked()
    {
        const QString name = Cli::newReplyName();
        QLocalServer server;
        server.setSocketOptions(QLocalServer::UserAccessOption);
        QVERIFY(server.listen(name));
        Answer answer;
        answer.data.insert("file", "a.zip");
        QObject context;
        Cli::Reply::send(name, answer, &context);
        QVERIFY(server.hasPendingConnections() || server.waitForNewConnection(5000));
        QLocalSocket* socket = server.nextPendingConnection();
        QVERIFY(socket);
        QByteArray bytes = socket->readAll();
        while (socket->state() == QLocalSocket::ConnectedState && socket->waitForReadyRead(2000))
            bytes += socket->readAll();
        bytes += socket->readAll();
        QCOMPARE(Answer::fromWire(bytes).data.value("file").toString(), QStringLiteral("a.zip"));
        // A name that is not one of ours is not called.
        Cli::Reply::send("somebody-elses-pipe", answer, &context);
    }
};

QTEST_GUILESS_MAIN(CliTest)

#include "Cli_test.moc"
