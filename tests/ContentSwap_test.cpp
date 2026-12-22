// SPDX-License-Identifier: GPL-3.0-only
#include <QDirIterator>
#include <QFile>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

#include "store/ContentSwap.h"

class ContentSwapTest : public QObject {
    Q_OBJECT

    static void put(const QString& path, const QByteArray& bytes)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }

    // Everything under the folder, by place and content. The swap's own folder shows up too.
    static QMap<QString, QByteArray> tree(const QString& root)
    {
        QMap<QString, QByteArray> out;
        QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile file(it.next());
            if (file.open(QIODevice::ReadOnly))
                out.insert(QDir(root).relativeFilePath(file.fileName()), file.readAll());
        }
        return out;
    }

    static void player(const QString& root)
    {
        put(root + "/mods/sodium-0.5.jar", "sodium five");
        put(root + "/mods/lithium.jar", "lithium old");
        put(root + "/mods/my-own-sodium.jar", "mine");
        put(root + "/mods/my-own-sodium.jar.disabled", "mine, older");
        put(root + "/mods/minimap.jar", "never touched");
        put(root + "/config/a.toml", "old a");
        put(root + "/saves/world/level.dat", "the world");
    }
    // A mod gone, one replaced under its name, two new files, the player's own copy switched off.
    static void plan(ContentSwap& swap)
    {
        swap.remove("mods/sodium-0.5.jar");
        put(swap.incoming("mods/sodium-0.6.jar"), "sodium six");
        put(swap.incoming("mods/lithium.jar"), "lithium new");
        put(swap.incoming("config/deep/b.toml"), "new b");
        swap.rename("mods/my-own-sodium.jar", "mods/my-own-sodium.jar.disabled");
    }
    using Trouble = ContentSwap::Trouble;
    using Recovered = ContentSwap::Recovered;
    static QMap<QString, QByteArray> after()
    {
        return { { "mods/sodium-0.6.jar", "sodium six" }, { "mods/lithium.jar", "lithium new" },
                 { "mods/my-own-sodium.jar.disabled", "mine" }, { "mods/minimap.jar", "never touched" },
                 { "config/a.toml", "old a" }, { "config/deep/b.toml", "new b" }, { "saves/world/level.dat", "the world" } };
    }

   private slots:
    void cleanup() { ContentSwap::s_cutAfter = -1; }

    void changesEverythingAtOnce()
    {
        QTemporaryDir dir;
        player(dir.path());
        const auto before = tree(dir.path());
        ContentSwap swap(dir.path());
        plan(swap);
        // gathering touches nothing the player has
        auto gathered = tree(dir.path());
        gathered.removeIf([](const std::pair<const QString&, QByteArray&> one) { return one.first.startsWith(".portal-swap/"); });
        QCOMPARE(gathered, before);

        QString stuck;
        QVERIFY2(swap.apply(&stuck) == Trouble::None, qPrintable(stuck));
        QVERIFY(swap.keep());
        QCOMPARE(tree(dir.path()), after());
        QVERIFY(!QFileInfo::exists(dir.path() + "/.portal-swap"));
        QCOMPARE(ContentSwap::recover(dir.path()), Recovered::Nothing);
    }

    // The PC goes off after the first move, the second, and so on to the last.
    void aPowerCutLeavesTheOldPackOrTheNewOne()
    {
        int cuts = 0;
        for (;; cuts++) {
            QTemporaryDir dir;
            player(dir.path());
            const auto before = tree(dir.path());
            ContentSwap swap(dir.path());
            plan(swap);
            ContentSwap::s_cutAfter = cuts;
            const bool done = swap.apply() == Trouble::None;
            ContentSwap::s_cutAfter = -1;
            if (done) {
                QVERIFY(swap.keep());
                QCOMPARE(tree(dir.path()), after());
                break;
            }
            // cut before the first move there was nothing to put back
            QCOMPARE(ContentSwap::recover(dir.path()), cuts == 0 ? Recovered::Nothing : Recovered::Done);
            const auto now = tree(dir.path());
            QVERIFY2(now == before, qPrintable(QStringLiteral("cut after %1: %2").arg(cuts).arg(QStringList(now.keys()).join(", "))));
        }
        // three leave, one is switched off over an older one, three come in
        QVERIFY2(cuts >= 7, qPrintable(QString::number(cuts)));
    }

    // Off again while it was putting things back.
    void recoversFromACutRecovery()
    {
        for (int first = 1; first < 8; first++) {
            for (int second = 0; second < 6; second++) {
                QTemporaryDir dir;
                player(dir.path());
                const auto before = tree(dir.path());
                ContentSwap swap(dir.path());
                plan(swap);
                ContentSwap::s_cutAfter = first;
                const bool done = swap.apply() == Trouble::None;
                if (done)
                    continue;
                ContentSwap::s_cutAfter = second;
                ContentSwap::recover(dir.path());
                ContentSwap::s_cutAfter = -1;
                ContentSwap::recover(dir.path());
                const auto now = tree(dir.path());
                QVERIFY2(now == before, qPrintable(QStringLiteral("cut after %1 and %2: %3").arg(first).arg(second).arg(QStringList(now.keys()).join(", "))));
            }
        }
        ContentSwap::s_cutAfter = -1;
    }

    void aFileInUseStopsAllOfIt()
    {
#ifndef Q_OS_WIN
        QSKIP("only Windows keeps an open file in place");
#else
        QTemporaryDir dir;
        player(dir.path());
        const auto before = tree(dir.path());
        QFile held(dir.path() + "/mods/lithium.jar");
        QVERIFY(held.open(QIODevice::ReadOnly));
        ContentSwap swap(dir.path());
        plan(swap);
        QString stuck;
        QCOMPARE(swap.apply(&stuck), Trouble::InUse);
        QCOMPARE(stuck, QStringLiteral("mods/lithium.jar"));
        held.close();
        swap.discard();
        QCOMPARE(tree(dir.path()), before);
#endif
    }

    void neverLeavesTheFolder()
    {
        for (const QString& bad : { QString("../x.jar"), QString("mods/../../x.jar"), QString("/x.jar"), QString("C:/x.jar"), QString("mods\\x.jar"),
                                    QString("mods/x.jar:stream"), QString(""), QString("."), QString(".portal-swap/plan.json") })
            QVERIFY2(ContentSwap::clean(bad).isEmpty(), qPrintable(bad));
        QCOMPARE(ContentSwap::clean("mods/./x.jar"), QStringLiteral("mods/x.jar"));

        // the note is only a file, so what it names is checked as well
        QTemporaryDir dir;
        put(dir.path() + "/outside.txt", "safe");
        const QString game = dir.path() + "/game";
        put(game + "/.portal-swap/plan.json", R"({"in":["../outside.txt"],"out":[],"renames":[["a","../outside.txt"]]})");
        QCOMPARE(ContentSwap::recover(game), Recovered::Done);
        QCOMPARE(tree(dir.path()), (QMap<QString, QByteArray>{ { "outside.txt", "safe" } }));
    }

    void waitsForEverythingToBeThere()
    {
        QTemporaryDir dir;
        player(dir.path());
        const auto before = tree(dir.path());
        ContentSwap swap(dir.path());
        plan(swap);
        QVERIFY(!swap.incoming("mods/never-arrived.jar").isEmpty());
        QString stuck;
        QCOMPARE(swap.apply(&stuck), Trouble::Gone);
        QCOMPARE(stuck, QStringLiteral("mods/never-arrived.jar"));
        swap.discard();
        QCOMPARE(tree(dir.path()), before);
    }

    // Which version it is lies beside the game folder. Off between the files and that: both go back.
    void theVersionAndItsFilesStayTogether()
    {
        QTemporaryDir dir;
        const QString game = dir.path() + "/minecraft";
        player(game);
        put(dir.path() + "/shared-instance.json", "version 4");
        const auto before = tree(dir.path());
        {
            ContentSwap swap(game);
            plan(swap);
            swap.alongside("shared-instance.json");
            swap.alongside("mmc-pack.json");
            // never anything else, however it is asked for
            swap.alongside("instance.cfg");
            QCOMPARE(swap.apply(), Trouble::None);
            put(dir.path() + "/shared-instance.json", "version 5");
            put(dir.path() + "/mmc-pack.json", "there was none");
        }
        QCOMPARE(ContentSwap::recover(game), Recovered::Done);
        QCOMPARE(tree(dir.path()), before);

        ContentSwap swap(game);
        plan(swap);
        swap.alongside("shared-instance.json");
        QCOMPARE(swap.apply(), Trouble::None);
        put(dir.path() + "/shared-instance.json", "version 5");
        QVERIFY(swap.keep());
        QCOMPARE(ContentSwap::recover(game), Recovered::Nothing);
        QCOMPARE(tree(dir.path()).value("shared-instance.json"), QByteArray("version 5"));
    }

    // The note is there and unreadable. Every old file has its place again, and none is thrown away.
    // There are two of them, so one can be damaged and everything still goes back to what it was, the new files included.
    void oneDamagedNoteChangesNothing()
    {
        const QList<QByteArray> damage{ "{\"in\":[\"mods/sod", "", "{}", "null" };
        for (int cut = 1; cut < 8; cut++) {
            for (const QByteArray& bytes : damage) {
                QTemporaryDir dir;
                player(dir.path());
                const auto before = tree(dir.path());
                ContentSwap swap(dir.path());
                plan(swap);
                ContentSwap::s_cutAfter = cut;
                const bool done = swap.apply() == Trouble::None;
                ContentSwap::s_cutAfter = -1;
                if (done)
                    continue;
                put(dir.path() + "/.portal-swap/plan.json", bytes);
                QCOMPARE(ContentSwap::recover(dir.path()), Recovered::Done);
                QCOMPARE(tree(dir.path()), before);
            }
        }
    }

    void aDamagedNoteLosesNoOldFile()
    {
        for (int cut = 1; cut < 8; cut++) {
            QTemporaryDir dir;
            player(dir.path());
            const auto before = tree(dir.path());
            ContentSwap swap(dir.path());
            plan(swap);
            ContentSwap::s_cutAfter = cut;
            const bool done = swap.apply() == Trouble::None;
            ContentSwap::s_cutAfter = -1;
            if (done)
                continue;
            put(dir.path() + "/.portal-swap/plan.json", "{\"in\":[\"mods/sod");
            put(dir.path() + "/.portal-swap/plan-2.json", "{}");
            QCOMPARE(ContentSwap::recover(dir.path()), Recovered::Done);
            const auto now = tree(dir.path());
            for (auto it = before.begin(); it != before.end(); ++it) {
                const bool there = std::any_of(now.begin(), now.end(), [&](const QByteArray& bytes) { return bytes == it.value(); });
                QVERIFY2(there, qPrintable(QStringLiteral("cut after %1: %2 is gone").arg(cut).arg(it.key())));
            }
        }
    }

    // A note that came with somebody's pack does not reach the instance's own settings.
    void aForeignNoteStaysOffTheInstance()
    {
        QTemporaryDir dir;
        const QString game = dir.path() + "/minecraft";
        put(dir.path() + "/instance.cfg", "mine");
        put(game + "/.portal-swap/beside/instance.cfg", "theirs");
        put(game + "/.portal-swap/plan.json", R"({"in":[],"out":[],"renames":[],"beside":["instance.cfg","../instance.cfg"],"had":["instance.cfg"]})");
        QCOMPARE(ContentSwap::recover(game), Recovered::Done);
        QCOMPARE(tree(dir.path()), (QMap<QString, QByteArray>{ { "instance.cfg", "mine" } }));
    }

    // A scanner took the new file after the PC went off, before the old one had stepped aside.
    void aLostNewFileDoesNotTakeTheOldOneWithIt()
    {
        QTemporaryDir dir;
        player(dir.path());
        const auto before = tree(dir.path());
        ContentSwap swap(dir.path());
        plan(swap);
        ContentSwap::s_cutAfter = 0;
        QVERIFY(swap.apply() != Trouble::None);
        ContentSwap::s_cutAfter = -1;
        QVERIFY(QFile::remove(dir.path() + "/.portal-swap/in/mods/lithium.jar"));
        // the note as the cut left it, also when the undo above already ran
        if (!QFile::exists(dir.path() + "/.portal-swap/plan.json"))
            put(dir.path() + "/.portal-swap/plan.json", R"({"in":["mods/lithium.jar"],"out":[],"renames":[],"over":["mods/lithium.jar"]})");
        QCOMPARE(ContentSwap::recover(dir.path()), Recovered::Done);
        QCOMPARE(tree(dir.path()), before);
    }

    // What could not be put back is not forgotten: nothing new goes over it, and it goes on once it can.
    void nothingNewGoesOverAHalfDoneChange()
    {
#ifndef Q_OS_WIN
        QSKIP("only Windows keeps an open file in place");
#else
        QTemporaryDir dir;
        player(dir.path());
        const auto before = tree(dir.path());
        {
            ContentSwap swap(dir.path());
            plan(swap);
            // everything has stepped aside, nothing is in yet
            ContentSwap::s_cutAfter = 3;
            QCOMPARE(swap.apply(), Trouble::HalfWay);
            ContentSwap::s_cutAfter = -1;
        }
        QFile held(dir.path() + "/.portal-swap/was/mods/my-own-sodium.jar");
        QVERIFY(held.open(QIODevice::ReadOnly));
        QCOMPARE(ContentSwap::recover(dir.path()), Recovered::Stuck);
        ContentSwap next(dir.path());
        QVERIFY(next.blocked());
        QVERIFY(next.incoming("mods/new.jar").isEmpty());
        next.remove("mods/minimap.jar");
        QCOMPARE(next.apply(), Trouble::HalfWay);
        next.discard();
        held.close();
        QCOMPARE(ContentSwap::recover(dir.path()), Recovered::Done);
        QCOMPARE(tree(dir.path()), before);
#endif
    }

    void aNewFileCanLandSwitchedOff()
    {
        QTemporaryDir dir;
        player(dir.path());
        ContentSwap swap(dir.path());
        put(swap.incoming("mods/lithium.jar"), "lithium new");
        swap.remove("mods/minimap.jar");
        QVERIFY(swap.landAs("mods/lithium.jar", "mods/lithium.jar.disabled"));
        QVERIFY(!swap.landAs("mods/lithium.jar", "mods/x.jar"));
        QCOMPARE(swap.apply(), Trouble::None);
        QVERIFY(swap.keep());
        const auto now = tree(dir.path());
        QCOMPARE(now.value("mods/lithium.jar.disabled"), QByteArray("lithium new"));
        QCOMPARE(now.value("mods/lithium.jar"), QByteArray("lithium old"));
        QVERIFY(!now.contains("mods/minimap.jar"));
    }
};

QTEST_GUILESS_MAIN(ContentSwapTest)

#include "ContentSwap_test.moc"
