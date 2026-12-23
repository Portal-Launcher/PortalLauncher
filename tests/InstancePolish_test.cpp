// SPDX-License-Identifier: GPL-3.0-only
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSet>
#include <QTest>

#include <cmath>

#include "ui/shell/InstancePackArt.h"
#include "ui/shell/InstancePackNotes.h"
#include "ui/shell/InstancePoster.h"

using Portal::PackArt;
namespace Poster = Portal::Poster;

namespace {

// A grass block the way a 16 pixel icon draws one: green on top, brown below, clear corners.
QImage grassBlock()
{
    QImage image(16, 16, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.fillRect(1, 1, 14, 5, QColor(104, 168, 56));
    painter.fillRect(1, 6, 14, 9, QColor(121, 85, 58));
    painter.fillRect(4, 9, 3, 2, QColor(70, 45, 30));
    return image;
}

double contrastWithWhite(const QColor& color)
{
    auto channel = [](double c) { return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    const double luminance = 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
    return 1.05 / (luminance + 0.05);
}

}  // namespace

class InstancePolishTest : public QObject {
    Q_OBJECT

   private slots:
    void swatchesAreTheIconsOwnColours()
    {
        const QList<QColor> found = Poster::swatches(grassBlock());
        QCOMPARE(found.size(), 3);
        // Most used first: the brown side, then the green top, then the dark speck.
        QCOMPARE(found.at(0), QColor(121, 85, 58));
        QCOMPARE(found.at(1), QColor(104, 168, 56));
        QCOMPARE(found.at(2), QColor(70, 45, 30));
    }

    void swatchesIgnoreWhatIsSeeThrough()
    {
        QImage clear(16, 16, QImage::Format_ARGB32);
        clear.fill(Qt::transparent);
        QVERIFY(Poster::swatches(clear).isEmpty());
        QVERIFY(Poster::swatches(QImage()).isEmpty());
    }

    void closeShadesAreOneColour()
    {
        QImage image(8, 8, QImage::Format_ARGB32);
        image.fill(QColor(200, 40, 40));
        QPainter painter(&image);
        painter.fillRect(0, 0, 8, 2, QColor(206, 46, 44));
        painter.end();
        QCOMPARE(Poster::swatches(image).size(), 1);
    }

    void groundIsAlwaysDarkEnoughForWhiteText()
    {
        const QList<QList<QColor>> palettes = {
            { QColor(255, 255, 255) },
            { QColor(250, 240, 90), QColor(30, 30, 30) },
            { QColor(104, 168, 56), QColor(121, 85, 58) },
            { QColor(0, 0, 0) },
            {},
        };
        for (const QList<QColor>& palette : palettes) {
            for (const QString& name : { QStringLiteral("a"), QStringLiteral("Survival"), QStringLiteral("compat-26.2-fabric") }) {
                const Poster::Colors made = Poster::colors(palette, name);
                QVERIFY2(contrastWithWhite(made.ground) >= 4.5, qPrintable(made.ground.name()));
                // The numerals sit tone on tone: lighter than the ground, the plate darker.
                QVERIFY(made.accent.lightnessF() > made.ground.lightnessF());
                QVERIFY(made.plate.lightnessF() < made.ground.lightnessF());
            }
        }
    }

    void groundKeepsTheHueOfTheIcon()
    {
        const Poster::Colors made = Poster::colors({ QColor(104, 168, 56) }, QStringLiteral("anything"));
        QVERIFY(std::abs(made.ground.hslHue() - QColor(104, 168, 56).hslHue()) <= 2);
        // A grey icon gets a grey ground, not a colour it never had.
        const Poster::Colors grey = Poster::colors({ QColor(128, 128, 128) }, QStringLiteral("anything"));
        QVERIFY(grey.ground.hslSaturationF() < 0.08f);
    }

    void namePicksAmongTheIconsColours()
    {
        const QList<QColor> palette = { QColor(121, 85, 58), QColor(104, 168, 56), QColor(60, 90, 200) };
        QSet<QRgb> grounds;
        for (int i = 0; i < 40; i++)
            grounds.insert(Poster::colors(palette, QStringLiteral("compat-%1").arg(i)).ground.rgb());
        // Forty instances with one icon do not come out as forty copies of one card.
        QCOMPARE(grounds.size(), 3);
        // And the same name always gets the same ground.
        QCOMPARE(Poster::colors(palette, QStringLiteral("Survival")), Poster::colors(palette, QStringLiteral("Survival")));
    }

    void nearBlackAndWhiteOnlyWinWhenAlone()
    {
        const QList<QColor> palette = { QColor(8, 8, 8), QColor(250, 250, 250), QColor(200, 60, 60) };
        for (int i = 0; i < 20; i++) {
            const Poster::Colors made = Poster::colors(palette, QString::number(i));
            QVERIFY(std::abs(made.ground.hslHue() - QColor(200, 60, 60).hslHue()) <= 2);
        }
    }

    void fit_data()
    {
        QTest::addColumn<QSize>("picture");
        QTest::addColumn<bool>("fills");
        QTest::newRow("a screenshot") << QSize(1920, 1080) << true;
        QTest::newRow("a small screenshot") << QSize(854, 480) << true;
        QTest::newRow("a gallery banner") << QSize(1280, 360) << true;
        QTest::newRow("a pack logo") << QSize(512, 512) << false;
        QTest::newRow("a small logo") << QSize(96, 96) << false;
        QTest::newRow("a thumbnail") << QSize(320, 180) << false;
        QTest::newRow("a tall picture") << QSize(1080, 1920) << false;
        QTest::newRow("nearly square") << QSize(1000, 900) << false;
        QTest::newRow("nothing") << QSize() << false;
    }

    void fit()
    {
        QFETCH(QSize, picture);
        QFETCH(bool, fills);
        QCOMPARE(Poster::fit(picture) == Poster::Fit::Fill, fills);
    }

    void pixelScaleIsAWholeNumber()
    {
        QCOMPARE(Poster::pixelScale(16, 64), 4);
        QCOMPARE(Poster::pixelScale(16, 70), 4);
        QCOMPARE(Poster::pixelScale(32, 64), 2);
        // As large as the room or nearly: scaled down smoothly instead.
        QCOMPARE(Poster::pixelScale(48, 64), 0);
        QCOMPARE(Poster::pixelScale(128, 64), 0);
        QCOMPARE(Poster::pixelScale(0, 64), 0);
    }

    void aMenuIsNotACover()
    {
        // A world: every pixel a little different from the next, the way lit blocks are.
        QImage world(1280, 720, QImage::Format_RGB32);
        for (int y = 0; y < world.height(); y++) {
            QRgb* line = reinterpret_cast<QRgb*>(world.scanLine(y));
            for (int x = 0; x < world.width(); x++)
                line[x] = qRgb(60 + (x * 7 + y * 3) % 90, 110 + (x * 5 + y * 11) % 80, 50 + (x * 13 + y) % 60);
        }
        QVERIFY(!Poster::looksLikeMenu(world));

        // The same world with an inventory open: a flat grey panel in the middle.
        QImage inventory = world;
        QPainter panel(&inventory);
        panel.fillRect(464, 194, 352, 332, QColor(198, 198, 198));
        panel.end();
        QVERIFY(Poster::looksLikeMenu(inventory));

        // The pause screen: a column of buttons and not much else.
        QImage paused = world;
        QPainter buttons(&paused);
        for (int row = 0; row < 5; row++)
            buttons.fillRect(440, 200 + row * 48, 400, 40, QColor(111, 111, 111));
        buttons.end();
        QVERIFY(Poster::looksLikeMenu(paused));

        // Grey that is not flat is stone, not a panel.
        QImage cave(1280, 720, QImage::Format_RGB32);
        for (int y = 0; y < cave.height(); y++) {
            QRgb* line = reinterpret_cast<QRgb*>(cave.scanLine(y));
            for (int x = 0; x < cave.width(); x++) {
                const int v = 100 + (x * 31 + y * 17) % 60;
                line[x] = qRgb(v, v, v);
            }
        }
        QVERIFY(!Poster::looksLikeMenu(cave));

        // A night sky is flat too, and dark; a picture that small is not judged at all.
        QImage night(1280, 720, QImage::Format_RGB32);
        night.fill(QColor(8, 8, 12));
        QVERIFY(!Poster::looksLikeMenu(night));
        QVERIFY(!Poster::looksLikeMenu(QImage()));
        QVERIFY(!Poster::looksLikeMenu(QImage(64, 64, QImage::Format_RGB32)));
    }

    void swatchesSurviveBeingWrittenDown()
    {
        const QList<QColor> palette = { QColor(121, 85, 58), QColor(104, 168, 56) };
        QCOMPARE(Poster::decode(Poster::encode(palette)), palette);
        QVERIFY(Poster::decode(QString()).isEmpty());
        QCOMPARE(Poster::decode(QStringLiteral("#102030,nonsense")).size(), 1);
    }

    // The answers about packs

    void answerAges()
    {
        const qint64 now = 1800000000000LL;
        PackArt::Answer answer;
        QVERIFY(PackArt::due(answer, now));
        answer.at = now - 60 * 1000;
        QVERIFY(!PackArt::due(answer, now));
        answer.at = now - PackArt::kFreshMs + 1;
        QVERIFY(!PackArt::due(answer, now));
        answer.at = now - PackArt::kFreshMs;
        QVERIFY(PackArt::due(answer, now));
        // "No picture" is an answer too, and stands just as long.
        PackArt::Answer none;
        none.at = now - 1000;
        QVERIFY(none.picture.isEmpty());
        QVERIFY(!PackArt::due(none, now));
        // A clock that was set back does not keep an answer for ever.
        answer.at = now + 2 * PackArt::kFreshMs;
        QVERIFY(PackArt::due(answer, now));
    }

    void answerSurvivesTheStore()
    {
        PackArt::Answer answer;
        answer.picture = QStringLiteral("https://cdn.modrinth.com/data/abc/images/def.webp");
        answer.size = QSize(1920, 1080);
        answer.swatches = { QColor(10, 20, 30), QColor(200, 100, 50) };
        answer.title = QStringLiteral("Fabulously Optimized");
        answer.summary = QStringLiteral("Beautiful graphics, speedy performance and familiar features in a simple package.");
        answer.page = QStringLiteral("https://modrinth.com/modpack/fabulously-optimized");
        answer.icon = QStringLiteral("https://cdn.modrinth.com/data/abc/icon.png");
        answer.at = 1800000000000LL;
        QCOMPARE(PackArt::fromJson(PackArt::toJson(answer)), answer);

        PackArt::Answer logo;
        logo.picture = QStringLiteral("https://cdn.modrinth.com/data/abc/icon.png");
        logo.logo = true;
        logo.at = 5;
        QCOMPARE(PackArt::fromJson(PackArt::toJson(logo)), logo);
    }

    void olderBuildsKeptOnlyTheAddress()
    {
        const PackArt::Answer old = PackArt::fromJson(QJsonValue(QStringLiteral("image://discover/https%3A%2F%2Fcdn.modrinth.com%2Fdata%2Fabc%2Ficon.png")));
        QCOMPARE(old.picture, QStringLiteral("https://cdn.modrinth.com/data/abc/icon.png"));
        // Nothing is known about when it was asked, so it is asked again.
        QVERIFY(PackArt::due(old, 1800000000000LL));
        QVERIFY(PackArt::due(PackArt::fromJson(QJsonValue()), 1800000000000LL));
    }

    // Builds before the Discord card wrote nothing about the square logo. Those packs are asked about once
    // more; one that is known to have none is not.
    void theLogoIsAskedForOnce()
    {
        const qint64 now = 1800000000000LL;
        const PackArt::Answer old = PackArt::fromJson(QJsonObject{ { "url", "https://cdn/first.png" }, { "at", double(now - 1000) } });
        QVERIFY(old.icon.isEmpty());
        QVERIFY(PackArt::due(old, now));
        PackArt::Answer none;
        none.at = now - 1000;
        QVERIFY(!PackArt::due(PackArt::fromJson(PackArt::toJson(none)), now));
    }

    void modrinthPicksTheFeaturedPicture()
    {
        QJsonObject project{ { "id", "1KVo5zza" },
                             { "slug", "fabulously-optimized" },
                             { "title", "Fabulously Optimized" },
                             { "description", "Speedy and pretty." },
                             { "icon_url", "https://cdn/icon.png" } };
        project.insert("gallery", QJsonArray{ QJsonObject{ { "url", "https://cdn/first.png" }, { "featured", false } },
                                              QJsonObject{ { "url", "https://cdn/featured.png" }, { "featured", true } },
                                              QJsonObject{ { "url", "https://cdn/last.png" }, { "featured", false } } });
        const PackArt::Answer found = PackArt::pick(project, true);
        QCOMPARE(found.picture, QStringLiteral("https://cdn/featured.png#cover"));
        // The logo is kept beside whichever picture leads.
        QCOMPARE(found.icon, QStringLiteral("https://cdn/icon.png"));
        // In its full size where the site gives that.
        project.insert("raw_icon_url", "https://cdn/icon-full.png");
        QCOMPARE(PackArt::pick(project, true).icon, QStringLiteral("https://cdn/icon-full.png"));
        QVERIFY(!found.logo);
        QCOMPARE(found.title, QStringLiteral("Fabulously Optimized"));
        QCOMPARE(found.page, QStringLiteral("https://modrinth.com/modpack/fabulously-optimized"));
    }

    void modrinthFallsBackToTheFirstThenTheLogo()
    {
        QJsonObject project{ { "icon_url", "https://cdn/icon.png" } };
        project.insert("gallery", QJsonArray{ QJsonObject{ { "url", "https://cdn/first.png" } }, QJsonObject{ { "url", "https://cdn/second.png" } } });
        QCOMPARE(PackArt::pick(project, true).picture, QStringLiteral("https://cdn/first.png#cover"));
        project.remove(QStringLiteral("gallery"));
        const PackArt::Answer logo = PackArt::pick(project, true);
        QCOMPARE(logo.picture, QStringLiteral("https://cdn/icon.png"));
        QVERIFY(logo.logo);
        project.remove(QStringLiteral("icon_url"));
        QVERIFY(PackArt::pick(project, true).picture.isEmpty());
    }

    void theFullPictureIsTakenAndMenusAreNot()
    {
        QJsonObject project{ { "icon_url", "https://cdn/icon.png" } };
        project.insert("gallery", QJsonArray{ QJsonObject{ { "url", "https://cdn/a_350.webp" }, { "raw_url", "https://cdn/a.png" }, { "title", "Title screen" } },
                                              QJsonObject{ { "url", "https://cdn/b_350.webp" }, { "raw_url", "https://cdn/b.png" }, { "title", "A valley" } } });
        QCOMPARE(PackArt::pick(project, true).picture, QStringLiteral("https://cdn/b.png#cover"));
        // The menu is still there to fall back on.
        QCOMPARE(PackArt::pictures(project, true), QStringList({ "https://cdn/b.png#cover", "https://cdn/a.png#cover" }));
        // An answer that holds the small copy is asked about again, however fresh it is.
        const qint64 now = 1'800'000'000'000;
        const PackArt::Answer old = PackArt::fromJson(QJsonObject{ { "at", double(now - 1000) }, { "url", "https://cdn/b_350.webp" }, { "icon", "https://cdn/icon.png" } });
        QVERIFY(PackArt::due(old, now));
        PackArt::Answer fresh = PackArt::pick(project, true);
        fresh.at = now - 1000;
        QVERIFY(!PackArt::due(PackArt::fromJson(PackArt::toJson(fresh)), now));
    }

    void curseforgeReadsItsOwnShape()
    {
        QJsonObject project{ { "id", 925200 }, { "name", "All the Mods 10" }, { "summary", "Everything." } };
        project.insert("links", QJsonObject{ { "websiteUrl", "https://www.curseforge.com/minecraft/modpacks/all-the-mods-10" } });
        project.insert("authors", QJsonArray{ QJsonObject{ { "name", "ATMTeam" } }, QJsonObject{ { "name", "whatthedrunk" } } });
        project.insert("logo", QJsonObject{ { "url", "https://media/logo.png" } });
        project.insert("screenshots", QJsonArray{});
        const PackArt::Answer found = PackArt::pick(project, false);
        QCOMPARE(found.picture, QStringLiteral("https://media/logo.png"));
        QVERIFY(found.logo);
        QCOMPARE(found.icon, QStringLiteral("https://media/logo.png"));
        QCOMPARE(found.author, QStringLiteral("ATMTeam, whatthedrunk"));
        QCOMPARE(found.page, QStringLiteral("https://www.curseforge.com/minecraft/modpacks/all-the-mods-10"));
    }
    void packNotesFindTheFileOfAVersion()
    {
        QJsonArray files;
        files.append(QJsonObject{ { "id", 7001 }, { "displayName", "Homestead 1.4.0" }, { "fileName", "Homestead-1.4.0.zip" } });
        files.append(QJsonObject{ { "id", 6990 }, { "displayName", "Homestead 1.3.7" }, { "fileName", "Homestead-1.3.7.zip" } });
        files.append(QJsonObject{ { "id", 6800 }, { "displayName", "Server pack" }, { "fileName", "Homestead-Server-1.3.7.zip" } });
        const QByteArray listing = QJsonDocument(QJsonObject{ { "data", files } }).toJson();
        QCOMPARE(Portal::InstancePackNotes::flameFileFor(listing, QStringLiteral("1.4.0")), 7001);
        // The newest file that carries the name, which is the pack itself rather than its server files.
        QCOMPARE(Portal::InstancePackNotes::flameFileFor(listing, QStringLiteral("1.3.7")), 6990);
        QCOMPARE(Portal::InstancePackNotes::flameFileFor(listing, QStringLiteral("2.0")), 0);
        QCOMPARE(Portal::InstancePackNotes::flameFileFor(listing, QString()), 0);
        QCOMPARE(Portal::InstancePackNotes::flameFileFor("not json", QStringLiteral("1.4.0")), 0);
    }
};

QTEST_GUILESS_MAIN(InstancePolishTest)
#include "InstancePolish_test.moc"
