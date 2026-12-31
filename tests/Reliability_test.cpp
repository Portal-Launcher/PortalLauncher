// SPDX-License-Identifier: GPL-3.0-only
// The small reliability rules from round 3 that need no window: archives are named by date and
// never overwrite each other, an instance with links in it is not archived half, a settings file
// with a bad line loses that line and is kept aside, and a failure is said in words.
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include "SetAside.h"
#include "portalsettings/InstanceArchive.h"
#include "settings/INIFile.h"
#include "ui/shell/ActivityLedger.h"
#include "ui/shell/InstanceWorlds.h"

class ReliabilityTest : public QObject {
    Q_OBJECT

    static void write(const QString& path, const QByteArray& data)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    }

   private slots:
    void archiveNamesAreDated()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const QDateTime when(QDate(2026, 12, 2), QTime(14, 5, 9));
        const QString first = PortalSettings::newArchiveId(folder.path(), QStringLiteral("My pack"), when);
        QCOMPARE(first, QStringLiteral("ar-My pack-20261202-140509"));
        QCOMPARE(PortalSettings::zipPathFor(folder.path(), first), QDir(folder.path()).filePath(QStringLiteral("My pack-20261202-140509.zip")));

        // A second archive of the same instance in the same second gets a name of its own.
        write(PortalSettings::zipPathFor(folder.path(), first), "zip");
        const QString second = PortalSettings::newArchiveId(folder.path(), QStringLiteral("My pack"), when);
        QVERIFY(second != first);
        QCOMPARE(second, first + QStringLiteral("-2"));
        // So does one whose description is there without its zip.
        write(QDir(folder.path()).filePath(second + QStringLiteral(".json")), "{}");
        QCOMPARE(PortalSettings::newArchiveId(folder.path(), QStringLiteral("My pack"), when), first + QStringLiteral("-3"));
    }

    void anArchiveBelongsOnlyToItsOwnInstance()
    {
        const QString foo = PortalSettings::archiveIdFor(QStringLiteral("foo"));
        QVERIFY(PortalSettings::isArchiveOf(QStringLiteral("ar-foo-20261219-120000"), foo));
        QVERIFY(PortalSettings::isArchiveOf(QStringLiteral("ar-foo-20261219-120000-2"), foo));
        // An instance whose id starts with this one's is a different instance.
        QVERIFY(!PortalSettings::isArchiveOf(QStringLiteral("ar-foo-bar-20261219-120005"), foo));
        QVERIFY(!PortalSettings::isArchiveOf(QStringLiteral("ar-foo-20261219-120000-20261219-120005"), foo));
        QVERIFY(!PortalSettings::isArchiveOf(foo, foo));
        // Whatever newArchiveId makes is found again, even for an id with dots or brackets in it.
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const QDateTime when(QDate(2026, 12, 19), QTime(12, 0, 0));
        const QString odd = QStringLiteral("My pack (1.21)");
        QVERIFY(PortalSettings::isArchiveOf(PortalSettings::newArchiveId(folder.path(), odd, when), PortalSettings::archiveIdFor(odd)));
    }

    void linksAreRefused()
    {
        QTemporaryDir work;
        QVERIFY(work.isValid());
        const QString instance = QDir(work.path()).filePath(QStringLiteral("inst"));
        const QString elsewhere = QDir(work.path()).filePath(QStringLiteral("elsewhere"));
        write(QDir(instance).filePath(QStringLiteral("minecraft/options.txt")), "fov:0.5\n");
        write(QDir(elsewhere).filePath(QStringLiteral("big.bin")), "data");
        QVERIFY(PortalSettings::linksIn(instance).isEmpty());

        // A junction is what Windows makes without asking for rights.
        const QString junction = QDir(instance).filePath(QStringLiteral("minecraft/shared"));
        const int made = QProcess::execute(QStringLiteral("cmd"), { QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"),
                                                                    QDir::toNativeSeparators(junction), QDir::toNativeSeparators(elsewhere) });
        if (made != 0 || !QFileInfo(junction).isJunction())
            QSKIP("Could not make a junction here");

        const QStringList links = PortalSettings::linksIn(instance);
        QCOMPARE(links.size(), 1);
        QVERIFY(links.constFirst().contains(QStringLiteral("shared")));

        QString error;
        const QString zip = QDir(work.path()).filePath(QStringLiteral("out.zip"));
        QVERIFY(!PortalSettings::writeArchive(instance, zip, {}, nullptr, &error));
        QVERIFY2(error.contains(QStringLiteral("links")), qPrintable(error));
        QVERIFY(!QFile::exists(zip));
        // Nothing behind the link was touched.
        QVERIFY(QFile::exists(QDir(elsewhere).filePath(QStringLiteral("big.bin"))));
        QDir(junction).removeRecursively();
        QFile::remove(junction);
    }

    void badIniLineLosesOnlyThatLine()
    {
        QTemporaryDir work;
        QVERIFY(work.isValid());
        const QString path = QDir(work.path()).filePath(QStringLiteral("instance.cfg"));
        const QByteArray damaged = "[General]\nConfigVersion=1.3\nname=\"Kept name\"\niconKey=grass\n[Broken\nkey without value\nlastLaunchTime=42\n";
        write(path, damaged);
        SetAside::take();

        INIFile ini;
        QVERIFY(ini.loadFile(path));
        QCOMPARE(ini.get(QStringLiteral("name"), {}).toString(), QStringLiteral("Kept name"));
        QCOMPARE(ini.get(QStringLiteral("iconKey"), {}).toString(), QStringLiteral("grass"));
        QCOMPARE(ini.get(QStringLiteral("lastLaunchTime"), {}).toLongLong(), 42LL);

        // The file as it was is kept before anything can write over it, and the window is told.
        QFile copy(path + QStringLiteral(".bad"));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), damaged);
        const QList<SetAside::Kept> kept = SetAside::take();
        QCOMPARE(kept.size(), 1);
        QCOMPARE(QFileInfo(kept.constFirst().file).fileName(), QStringLiteral("instance.cfg"));
        QVERIFY(!kept.constFirst().why.isEmpty());
    }

    void healthyIniIsLeftAlone()
    {
        QTemporaryDir work;
        QVERIFY(work.isValid());
        const QString path = QDir(work.path()).filePath(QStringLiteral("prismlauncher.cfg"));
        write(path, "[General]\nConfigVersion=1.3\nLanguage=en_US\n");
        SetAside::take();
        INIFile ini;
        QVERIFY(ini.loadFile(path));
        QCOMPARE(ini.get(QStringLiteral("Language"), {}).toString(), QStringLiteral("en_US"));
        QVERIFY(!QFile::exists(path + QStringLiteral(".bad")));
        QVERIFY(SetAside::take().isEmpty());
    }

    void failuresAreSaidInWords()
    {
        const QString said = Portal::InstanceWorlds::plainReason(
            QStringLiteral("Could not create C:/Users/someone/AppData/Roaming/PrismLauncher/instances/My pack/backups/worlds/New World: Access is denied."));
        QVERIFY2(!said.contains(QStringLiteral("C:/")), qPrintable(said));
        QVERIFY2(said.contains(QStringLiteral("New World")), qPrintable(said));
        QVERIFY2(said.contains(QStringLiteral("Access is denied")), qPrintable(said));
        // A place inside of a world is not a full path, and stays as it is.
        const QString inside = QStringLiteral("Could not add dimensions/minecraft/overworld/region/r.0.0.mca to the backup");
        QCOMPARE(Portal::InstanceWorlds::plainReason(inside), inside);
        QCOMPARE(Portal::InstanceWorlds::plainReason(QStringLiteral("Could not read \"/home/someone/saves/New World\"")), QStringLiteral("Could not read \"New World\""));
    }

    // "Try again" while another pack is being installed: what failed stays in the list and says why it cannot start yet.
    void aRetryThatCannotStartKeepsItsEntry()
    {
        Portal::Activity list;
        QString refused = QStringLiteral("Another pack is being installed.");
        int started = 0;
        Portal::Activity::Hooks hooks;
        hooks.again = [&refused, &started] {
            if (refused.isEmpty())
                started++;
            return refused;
        };
        const QString id = list.add(QStringLiteral("pack"), QStringLiteral("Importing Moss"), {}, hooks);
        list.fail(id, QStringLiteral("The connection was lost."));
        QVERIFY(list.data(list.index(0), Portal::Activity::CanRetryRole).toBool());

        list.retry(id);
        QCOMPARE(list.count(), 1);
        QCOMPARE(list.failed(), 1);
        QCOMPARE(list.data(list.index(0), Portal::Activity::DetailRole).toString(), refused);

        refused.clear();
        list.retry(id);
        QCOMPARE(started, 1);
        QCOMPARE(list.count(), 0);
    }
};

QTEST_GUILESS_MAIN(ReliabilityTest)

#include "Reliability_test.moc"
