// SPDX-License-Identifier: GPL-3.0-only
#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "ExportSift.h"
#include "PrivateServers.h"
#include "minecraft/ServersDat.h"
#include "ui/shell/ExportSecrets.h"

using ExportSift::Answer;
using ExportSift::Ask;
using Portal::ExportSecrets;

namespace {

void put(const QString& path, const QByteArray& bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

// Made up.
QByteArray password()
{
    return "pass" + QByteArray("word = \"") + "q7Zk2mXw" + "9RtB\"\n";
}

void fill(const QTemporaryDir& dir)
{
    put(dir.filePath("instance.cfg"), "Env=" + password() + password());
    put(dir.filePath("minecraft/options.txt"), "fov:0.0\n");
    put(dir.filePath("minecraft/config/db.toml"), password());
    put(dir.filePath("minecraft/config/fine.toml"), "speed = 1\n");
    put(dir.filePath("minecraft/logs/latest.log"), password());
    put(dir.filePath("minecraft/accounts.json"), "{}");
}

Ask askFor(const QTemporaryDir& dir, const PrivateServers::Store& servers)
{
    Ask ask;
    ask.root = dir.path();
    ask.made = { "instance.cfg" };
    ask.servers = &servers;
    const QDir root(dir.path());
    ask.excluded = [root](const QFileInfo& file) { return root.relativeFilePath(file.absoluteFilePath()).startsWith("minecraft/logs"); };
    return ask;
}

QStringList names(const QTemporaryDir& dir, const QFileInfoList& files)
{
    QStringList out;
    for (const QFileInfo& file : files)
        out.append(QDir(dir.path()).relativeFilePath(file.absoluteFilePath()));
    out.sort();
    return out;
}

}  // namespace

class ExportSiftTest : public QObject {
    Q_OBJECT

   private slots:
    void privateFilesAreHeldBack()
    {
        QTemporaryDir dir;
        QTemporaryDir data;
        fill(dir);
        const PrivateServers::Store none(data.filePath("p.json"));
        Ask ask = askFor(dir, none);
        Answer answer = ExportSift::sift(ask);
        QVERIFY(answer.listed && !answer.cancelled);
        QCOMPARE(names(dir, answer.files), (QStringList{ "instance.cfg", "minecraft/config/fine.toml", "minecraft/options.txt" }));
        QCOMPARE(answer.held.size(), 2);
        QVERIFY(answer.held.contains("minecraft/accounts.json") && answer.held.contains("minecraft/config/db.toml"));
        QVERIFY(answer.instead.isEmpty() && answer.serverFiles.isEmpty());

        const auto filter = answer.filter(ask);
        QVERIFY(filter(QFileInfo(dir.filePath("minecraft/accounts.json"))));
        QVERIFY(filter(QFileInfo(dir.filePath("minecraft/logs/latest.log"))));
        QVERIFY(!filter(QFileInfo(dir.filePath("minecraft/options.txt"))));

        answer.include({ "minecraft/config/db.toml", "never/there" });
        QCOMPARE(answer.held.size(), 1);
        QVERIFY(names(dir, answer.files).contains("minecraft/config/db.toml"));

        // Told before, the same comes out.
        ask.included = { "minecraft/config/db.toml" };
        const Answer again = ExportSift::sift(ask);
        QCOMPARE(names(dir, again.files), names(dir, answer.files));
        QCOMPARE(again.secrets.found.size(), 2);

        const std::atomic_bool stop = true;
        const Answer stopped = ExportSift::sift(ask, &stop);
        QVERIFY(stopped.cancelled && stopped.files.isEmpty());

        // A pack of an instance that was never started is an empty one.
        ask.root = dir.filePath("not/there");
        QVERIFY(ExportSift::sift(ask).listed);
    }

    void privateServersStay()
    {
        QTemporaryDir dir;
        QTemporaryDir data;
        fill(dir);
        const QString list = dir.filePath("minecraft/servers.dat");
        QCOMPARE(ServersDat::mergeAppend(list, { { "One", "one.example.com" }, { "Home", "home.example.com" } }), 2);
        put(dir.filePath("minecraft/map/home.example.com/a.png"), "x");
        PrivateServers::Store servers(data.filePath("p.json"));
        QVERIFY(servers.set("home.example.com", true));

        const Ask ask = askFor(dir, servers);
        const Answer answer = ExportSift::sift(ask);
        QCOMPARE(answer.instead.keys(), QStringList{ "minecraft/servers.dat" });
        QVERIFY(!answer.instead.value("minecraft/servers.dat").contains("home.example"));
        QCOMPARE(answer.serverFiles, QStringList{ "minecraft/map/home.example.com/a.png" });
        QVERIFY(!names(dir, answer.files).contains("minecraft/servers.dat"));
        QVERIFY(answer.filter(ask)(QFileInfo(list)));
        // A sentence for afterwards says so, without the address.
        QVERIFY(!ExportSecrets::stayed(answer).isEmpty());
        QVERIFY(!ExportSecrets::stayed(answer).contains("home"));
    }

    void thePageShowsAndRemembers()
    {
        QTemporaryDir dir;
        QTemporaryDir data;
        fill(dir);
        const PrivateServers::Store none(data.filePath("p.json"));
        const Ask ask = askFor(dir, none);
        ExportSecrets page;
        QAbstractItemModelTester tester(&page, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(page.state(), QString());

        page.look(ask);
        QCOMPARE(page.state(), QStringLiteral("looking"));
        QTRY_COMPARE(page.state(), QStringLiteral("found"));
        QCOMPARE(page.count(), 2);
        // What the pack may need stands last.
        QCOMPARE(page.data(page.index(0), ExportSecrets::PathRole).toString(), QStringLiteral("minecraft/accounts.json"));
        QVERIFY(page.data(page.index(1), ExportSecrets::NeededRole).toBool());
        QVERIFY(!page.data(page.index(1), ExportSecrets::IncludedRole).toBool());
        page.setIncluded(1, true);
        QCOMPARE(page.included(), QSet<QString>{ "minecraft/config/db.toml" });
        // The last look finds nothing new: the export goes on.
        QVERIFY(page.agrees(ExportSift::sift(ask)));

        // Something turned up since. It is shown first, and the choice made before stays.
        put(dir.filePath("minecraft/config/new.toml"), password());
        QVERIFY(!page.agrees(ExportSift::sift(ask)));
        QCOMPARE(page.count(), 3);
        QCOMPARE(page.includedCount(), 1);
        QVERIFY(page.agrees(ExportSift::sift(ask)));

        page.look(ask);
        page.stop();
        QCOMPARE(page.state(), QStringLiteral("cancelled"));
        page.again();
        QTRY_COMPARE(page.state(), QStringLiteral("found"));
        page.forget();
        QCOMPARE(page.state(), QString());
        QCOMPARE(page.count(), 0);
        QVERIFY(page.included().isEmpty());
    }

    void nothingFoundIsSaid()
    {
        QTemporaryDir dir;
        QTemporaryDir data;
        put(dir.filePath("options.txt"), "fov:0.0\n");
        const PrivateServers::Store none(data.filePath("p.json"));
        ExportSecrets page;
        page.look(askFor(dir, none));
        QTRY_COMPARE(page.state(), QStringLiteral("clear"));
        QVERIFY(ExportSecrets::stayed(ExportSift::sift(askFor(dir, none))).isEmpty());
    }

    void stoppingIsAtOnce()
    {
        QTemporaryDir dir;
        QTemporaryDir data;
        fill(dir);
        const PrivateServers::Store none(data.filePath("p.json"));
        ExportSift::SiftTask task(askFor(dir, none));
        QSignalSpy aborted(&task, &Task::aborted);
        QSignalSpy finished(&task, &Task::finished);
        task.start();
        QVERIFY(task.abort());
        QCOMPARE(aborted.count(), 1);
        QTest::qWait(200);
        QCOMPARE(finished.count(), 1);
        QVERIFY(!task.wasSuccessful());
    }
};

QTEST_GUILESS_MAIN(ExportSiftTest)

#include "ExportSift_test.moc"
