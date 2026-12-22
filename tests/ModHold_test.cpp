// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Mods a search for a broken mod switched off, and every way they come back.
 */
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "crashfix/CrashHunt.h"
#include "crashfix/ModHold.h"

using ModHold::Answer;

namespace {

struct Rig {
    QTemporaryDir root;
    QDir mods;

    Rig()
    {
        QDir(root.path()).mkpath(QStringLiteral("mods"));
        mods.setPath(QDir(root.path()).filePath(QStringLiteral("mods")));
    }
    QString path() const { return root.path(); }
    void put(const QString& name)
    {
        QFile file(mods.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(name.toUtf8());
    }
    bool has(const QString& name) const { return QFile::exists(mods.filePath(name)); }
    void journal(const QStringList& off)
    {
        QVERIFY(ModHold::write(path(), QJsonObject{ { "formatVersion", 1 }, { "applied", true }, { "off", QJsonArray::fromStringList(off) }, { "startedAt", 5.0 } }));
    }
};

QString off(const QString& name)
{
    return name + QStringLiteral(".disabled");
}

}  // namespace

class ModHoldTest : public QObject {
    Q_OBJECT

   private slots:
    void withoutASearchNothingIsTouched()
    {
        Rig rig;
        rig.put(QStringLiteral("sodium.jar"));
        rig.put(off(QStringLiteral("iris.jar")));
        QVERIFY(!ModHold::held(rig.path()));
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(off(QStringLiteral("iris.jar"))));
        QVERIFY(!QFile::exists(ModHold::journalOf(rig.path())));
    }

    // What the player switched off is theirs, also when it was one of the suspects.
    void onlyWhatTheSearchSwitchedOffComesBack()
    {
        Rig rig;
        rig.put(off(QStringLiteral("sodium.jar")));
        rig.put(off(QStringLiteral("iris.jar")));
        rig.put(QStringLiteral("lithium.jar"));
        rig.journal({ QStringLiteral("sodium.jar") });
        QVERIFY(ModHold::held(rig.path()));
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(QStringLiteral("sodium.jar")));
        QVERIFY(rig.has(off(QStringLiteral("iris.jar"))));
        QVERIFY(!ModHold::held(rig.path()));
        // The search itself is kept, to be picked up.
        QCOMPARE(ModHold::read(rig.path()).value(QStringLiteral("startedAt")).toDouble(), 5.0);
    }

    // The journal is written before the first rename, so it can name files that never moved.
    void aSearchCutOffBetweenTheJournalAndTheFiles()
    {
        Rig rig;
        rig.put(off(QStringLiteral("sodium.jar")));
        rig.put(QStringLiteral("iris.jar"));
        rig.journal({ QStringLiteral("sodium.jar"), QStringLiteral("iris.jar"), QStringLiteral("deleted.jar") });
        const ModHold::Released released = ModHold::release(rig.path(), rig.mods.path());
        QCOMPARE(released.back, 1);
        QVERIFY(released.stuck.isEmpty());
        QVERIFY(rig.has(QStringLiteral("sodium.jar")));
        QVERIFY(rig.has(QStringLiteral("iris.jar")));
        QVERIFY(!ModHold::held(rig.path()));
    }

    // An update put a new copy beside the one that is off: neither is overwritten.
    void aNewerCopyIsNotOverwritten()
    {
        Rig rig;
        rig.put(QStringLiteral("sodium.jar"));
        rig.put(off(QStringLiteral("sodium.jar")));
        rig.journal({ QStringLiteral("sodium.jar") });
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(QStringLiteral("sodium.jar")));
        QVERIFY(rig.has(off(QStringLiteral("sodium.jar"))));
    }

    // A journal that came with somebody's instance and names a file elsewhere.
    void onlyFilesInTheModsFolderAreSwitched()
    {
        Rig rig;
        rig.put(off(QStringLiteral("sodium.jar")));
        rig.put(off(QStringLiteral("../outside.jar")));
        rig.journal({ QStringLiteral("../outside.jar"), QStringLiteral("sodium.jar") });
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(QStringLiteral("sodium.jar")));
        QVERIFY(!rig.has(QStringLiteral("../outside.jar")));
        QVERIFY(rig.has(off(QStringLiteral("../outside.jar"))));

        QJsonObject older = CrashHunt::toJson(CrashHunt::begin({ { .file = QStringLiteral("../outside.jar"), .name = {}, .version = {}, .needs = {} },
                                                                 { .file = QStringLiteral("a.jar"), .name = {}, .version = {}, .needs = {} } }));
        rig.put(off(QStringLiteral("a.jar")));
        QVERIFY(ModHold::write(rig.path(), QJsonObject{ { "formatVersion", 1 }, { "applied", true }, { "state", older } }));
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(QStringLiteral("a.jar")));
        QVERIFY(!rig.has(QStringLiteral("../outside.jar")));
    }

    // Portal 2.2 and older wrote every suspect and not which ones were off.
    void aJournalFromAnOlderVersion()
    {
        Rig rig;
        QList<CrashHunt::Mod> suspects;
        for (const char* name : { "a.jar", "b.jar", "c.jar", "d.jar" }) {
            CrashHunt::Mod mod;
            mod.file = QString::fromLatin1(name);
            mod.name = mod.file;
            suspects.append(mod);
        }
        rig.put(off(QStringLiteral("a.jar")));
        rig.put(off(QStringLiteral("b.jar")));
        rig.put(QStringLiteral("c.jar"));
        rig.put(QStringLiteral("d.jar"));
        rig.put(off(QStringLiteral("mine.jar")));
        QVERIFY(ModHold::write(rig.path(), QJsonObject{ { "formatVersion", 1 }, { "applied", true }, { "state", CrashHunt::toJson(CrashHunt::begin(suspects)) } }));
        QCOMPARE(ModHold::release(rig.path(), rig.mods.path()).back, 2);
        for (const CrashHunt::Mod& mod : suspects)
            QVERIFY(rig.has(mod.file));
        QVERIFY(rig.has(off(QStringLiteral("mine.jar"))));
        QVERIFY(!ModHold::held(rig.path()));
        QCOMPARE(ModHold::release(rig.path(), rig.mods.path()).back, 0);
    }

    void nothingMovesWhileTheGameRunsOrTheSearchIsOpen()
    {
        Rig rig;
        rig.put(off(QStringLiteral("sodium.jar")));
        rig.journal({ QStringLiteral("sodium.jar") });
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), true), Answer::Busy);
        QVERIFY(!rig.has(QStringLiteral("sodium.jar")));
        ModHold::setLive(rig.path() + QLatin1Char('/'), true);
        QVERIFY(ModHold::live(rig.path()));
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Search);
        QVERIFY(!rig.has(QStringLiteral("sodium.jar")));
        ModHold::setLive(rig.path(), false);
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(QStringLiteral("sodium.jar")));
    }

#ifdef Q_OS_WIN
    // Only Windows refuses to rename a file that is open.
    void aFileInUseStaysWrittenDownUntilItComesBack()
    {
        Rig rig;
        rig.put(off(QStringLiteral("sodium.jar")));
        rig.put(off(QStringLiteral("iris.jar")));
        rig.journal({ QStringLiteral("sodium.jar"), QStringLiteral("iris.jar") });
        QStringList stuck;
        {
            QFile open(rig.mods.filePath(off(QStringLiteral("sodium.jar"))));
            QVERIFY(open.open(QIODevice::ReadOnly));
            QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false, &stuck), Answer::Stuck);
        }
        QCOMPARE(stuck, QStringList{ QStringLiteral("sodium.jar") });
        QVERIFY(ModHold::reason(Answer::Stuck, stuck).contains(QStringLiteral("sodium.jar")));
        QVERIFY(rig.has(QStringLiteral("iris.jar")));
        QVERIFY(ModHold::held(rig.path()));
        QCOMPARE(ModHold::offIn(ModHold::read(rig.path())), stuck);
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(QStringLiteral("sodium.jar")));
    }
#endif

    // A journal says names in the mods folder. One that points anywhere else is not followed.
    void aJournalNeverReachesOutOfTheFolder()
    {
        Rig rig;
        const auto outside = [&rig](const QString& name) { return QDir(rig.path()).filePath(name); };
        QVERIFY(QDir(rig.path()).mkpath(QStringLiteral("mods/deeper")));
        for (const QString& name : { QStringLiteral("outside.jar.disabled"), QStringLiteral("mods/deeper/inside.jar.disabled") }) {
            QFile file(outside(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        rig.put(off(QStringLiteral("sodium.jar")));
        rig.journal({ QStringLiteral("../outside.jar"), QStringLiteral("..\\outside.jar"), outside(QStringLiteral("outside.jar")), QStringLiteral("deeper/inside.jar"),
                      QStringLiteral("sodium.jar") });
        const ModHold::Released released = ModHold::release(rig.path(), rig.mods.path());
        QCOMPARE(released.back, 1);
        QVERIFY(released.stuck.isEmpty());
        QVERIFY(rig.has(QStringLiteral("sodium.jar")));
        QVERIFY(QFile::exists(outside(QStringLiteral("outside.jar.disabled"))));
        QVERIFY(!QFile::exists(outside(QStringLiteral("outside.jar"))));
        QVERIFY(QFile::exists(outside(QStringLiteral("mods/deeper/inside.jar.disabled"))));
    }

    // Another program has it open: not the same as no search. Here a folder in its place, which no system reads as a file.
    void aJournalNobodyCanReadIsNoYes()
    {
        Rig rig;
        rig.put(off(QStringLiteral("sodium.jar")));
        QVERIFY(QDir().mkpath(ModHold::journalOf(rig.path())));
        QVERIFY(ModHold::held(rig.path()));
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Unread);
        QVERIFY(!ModHold::reason(Answer::Unread, {}).isEmpty());
        QVERIFY(!ModHold::write(rig.path(), QJsonObject{ { "applied", false } }));
        QVERIFY(rig.has(off(QStringLiteral("sodium.jar"))));
    }

    void aDamagedJournalMovesNothing()
    {
        Rig rig;
        rig.put(off(QStringLiteral("sodium.jar")));
        QFile file(ModHold::journalOf(rig.path()));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{ \"applied\": tr");
        file.close();
        QCOMPARE(ModHold::settle(rig.path(), rig.mods.path(), false), Answer::Free);
        QVERIFY(rig.has(off(QStringLiteral("sodium.jar"))));
    }
};

QTEST_GUILESS_MAIN(ModHoldTest)

#include "ModHold_test.moc"
