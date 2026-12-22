// SPDX-License-Identifier: GPL-3.0-only
#include <QDirIterator>
#include <QFile>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>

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
        QVERIFY2(swap.apply(&stuck), qPrintable(stuck));
        QCOMPARE(tree(dir.path()), after());
        QVERIFY(!QFileInfo::exists(dir.path() + "/.portal-swap"));
        QVERIFY(!ContentSwap::recover(dir.path()));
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
            const bool done = swap.apply();
            ContentSwap::s_cutAfter = -1;
            if (done) {
                QCOMPARE(tree(dir.path()), after());
                break;
            }
            QVERIFY(ContentSwap::recover(dir.path()));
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
                const bool done = swap.apply();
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
        QVERIFY(!swap.apply(&stuck));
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
        QVERIFY(ContentSwap::recover(game));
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
        QVERIFY(!swap.apply(&stuck));
        QCOMPARE(stuck, QStringLiteral("mods/never-arrived.jar"));
        swap.discard();
        QCOMPARE(tree(dir.path()), before);
    }
};

QTEST_GUILESS_MAIN(ContentSwapTest)

#include "ContentSwap_test.moc"
