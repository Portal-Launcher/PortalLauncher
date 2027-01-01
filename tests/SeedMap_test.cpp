// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QElapsedTimer>
#include <QTest>

#include <cmath>

#include "worldspace/Nbt.h"
#include "worldspace/SeedCheck.h"
#include "worldspace/SeedMap.h"
#include "worldspace/WorldFiles.h"

using namespace WorldSpace;

class SeedMapTest : public QObject {
    Q_OBJECT

   private slots:
    void knownSeeds()
    {
        // From cubiomes' own readme.
        const SeedMap mushrooms(262, QStringLiteral("1.18.2"));
        QVERIFY(mushrooms.good());
        QCOMPARE(mushrooms.biomeAt(Ground::Overworld, 0, 0), QByteArray("minecraft:mushroom_fields"));
        QVERIFY(mushrooms.biomeAt(Ground::Nether, 0, 0).startsWith("minecraft:"));
        QCOMPARE(mushrooms.biomeAt(Ground::End, 0, 0), QByteArray("minecraft:the_end"));
    }

    void onlyVersionsItKnows()
    {
        QVERIFY(SeedMap::knows(QStringLiteral("1.21.8")));
        QVERIFY(SeedMap::knows(QStringLiteral("26.3.1")));
        QVERIFY(!SeedMap::knows(QStringLiteral("27.1")));
        QVERIFY(!SeedMap::knows(QStringLiteral("25w14a")));
        QVERIFY(!SeedMap::knows(QStringLiteral("1.21.5-pre1")));
        QVERIFY(!SeedMap::knows({}));
        const SeedMap none(1, QStringLiteral("27.1"));
        QVERIFY(none.tile(Ground::Overworld, 0, 0, 0).isNull());
        QVERIFY(none.within(Ground::Overworld, QRect(0, 0, 5000, 5000), 10).isEmpty());
    }

    void seedsAsTheGameReadsThem()
    {
        QCOMPARE(SeedMap::seedFrom(QStringLiteral(" -42 ")), std::optional<qint64>(-42));
        QCOMPARE(SeedMap::seedFrom(QStringLiteral("glacier")), std::optional<qint64>(108181935));
        QCOMPARE(SeedMap::seedFrom(QStringLiteral("  ")), std::nullopt);
    }

    void squaresFitTogether_data()
    {
        QTest::addColumn<QString>("game");
        for (const char* game : { "1.12.2", "1.16.5", "1.21.1", "26.4" })
            QTest::newRow(game) << QString::fromLatin1(game);
    }
    void squaresFitTogether()
    {
        QFETCH(QString, game);
        const SeedMap map(1234, game);
        // The same block has the same colour in a square and in the one a level up.
        const QImage near = map.tile(Ground::Overworld, 0, 0, 0);
        QCOMPARE(near.width(), SeedMap::TILE);
        if (game != QLatin1String("1.12.2") && game != QLatin1String("1.16.5")) {
            const QImage far = map.tile(Ground::Overworld, 1, 0, 0);
            QCOMPARE(far.pixel(10, 20), near.pixel(20, 40));
        }
        for (int level = 0; level <= SeedMap::FARTHEST; level++)
            QVERIFY(qAlpha(map.tile(Ground::Overworld, level, -1, 0).pixel(5, 5)) == 255);
        QVERIFY(!map.tile(Ground::Nether, 2, 0, 0).isNull());
        QVERIFY(!map.tile(Ground::End, 2, 0, 0).isNull());
    }

    void noSeams_data()
    {
        squaresFitTogether_data();
    }
    void noSeams()
    {
        QFETCH(QString, game);
        // Between two squares the land changes as little as it does inside of one.
        int inside = 0;
        int between = 0;
        for (qint64 seed = 1; seed <= 3; seed++) {
            const SeedMap map(seed * 7919, game);
            for (const int level : { 0, 2 }) {
                for (int x = -2; x < 2; x++) {
                    const QImage above = map.tile(Ground::Overworld, level, x, -1);
                    const QImage below = map.tile(Ground::Overworld, level, x, 0);
                    for (int i = 0; i < SeedMap::TILE; i++) {
                        between += above.pixel(i, SeedMap::TILE - 1) != below.pixel(i, 0);
                        inside += above.pixel(i, SeedMap::TILE - 2) != above.pixel(i, SeedMap::TILE - 1);
                        inside += below.pixel(i, 0) != below.pixel(i, 1);
                    }
                }
            }
        }
        QVERIFY(between * 2 <= inside * 3 / 2 + 40);
    }

    void theNearestIsTheNearest()
    {
        const SeedMap map(1, QStringLiteral("1.21.1"));
        const auto village = map.nearest(Spot::Village, 300, -200, 8000);
        QVERIFY(village.has_value());
        const auto far = [](const SeedPlace& place) { return std::hypot(place.x - 300, place.z + 200); };
        for (const SeedPlace& place : map.within(Ground::Overworld, QRect(-3000, -3000, 6000, 6000), 10000)) {
            if (place.spot == Spot::Village)
                QVERIFY(far(place) >= far(*village));
        }
        // One that is ruled out is passed over.
        const auto next = map.nearest(Spot::Village, 300, -200, 8000, [&](const SeedPlace& place) { return place != *village; });
        QVERIFY(next && far(*next) >= far(*village));
        QVERIFY(map.nearest(Spot::Stronghold, 0, 0, 30000).has_value());
        QVERIFY(!map.nearest(Spot::Camp, 0, 0, 3000).has_value());
    }

    // Against worlds Minecraft made. Only where somebody says so: SEEDMAP_WORLDS is a list of world folders, and they are only read.
    void realWorlds()
    {
        const QStringList worlds = qEnvironmentVariable("SEEDMAP_WORLDS").split(QLatin1Char(';'), Qt::SkipEmptyParts);
        if (worlds.isEmpty())
            QSKIP("no worlds named");
        for (const QString& world : worlds) {
            const LevelFacts facts = readLevel(world);
            const LandType type = landTypeOf(world);
            const SeedMap map(facts.seed, facts.minecraft, type == LandType::Large);
            const Content content = contentOf(world, nullptr);
            for (const Dimension& dimension : content.dimensions) {
                const auto ground = groundOf(dimension.id);
                if (!ground || dimension.land.isEmpty())
                    continue;
                QElapsedTimer timer;
                timer.start();
                const SeedAgreement a = agreementOf(map, *ground, dimension.land);
                qInfo().noquote() << QDir(world).dirName() << facts.minecraft << dimension.id << "type" << static_cast<int>(type) << "biomes" << a.same << "of" << a.looked << "places"
                                  << a.found << "of" << a.places << "word" << static_cast<int>(a.word()) << timer.elapsed() << "ms";
            }
        }
    }
};

QTEST_GUILESS_MAIN(SeedMapTest)

#include "SeedMap_test.moc"
