// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "ui/shell/WardrobeHistory.h"
#include "wardrobe/SkinHistory.h"

using Wardrobe::SkinHistory;

namespace {

QByteArray png(QRgb color, int height = 64, int quality = -1)
{
    QImage image(64, height, QImage::Format_ARGB32);
    image.fill(color);
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG", quality);
    return out;
}

// Distinct opaque colours, so every one is its own picture.
QRgb shade(int i)
{
    return qRgba(i % 256, (i / 256) % 256, 40 + i % 7, 255);
}

constexpr qint64 Day = 24LL * 60 * 60 * 1000;
constexpr qint64 Start = 1780000000000LL;

}  // namespace

class SkinHistoryTest : public QObject {
    Q_OBJECT

   private slots:
    void sameTextureFromTwoSourcesIsOneEntry()
    {
        QTemporaryDir dir;
        SkinHistory history(dir.path());
        QVERIFY(history.sawWorn(png(shade(1)), "https://textures.minecraft.net/texture/abc123", false, QString(), Start, "account"));
        // The same pixels written by another program, so the bytes differ but the skin does not.
        const QByteArray other = png(shade(1), 64, 0);
        QVERIFY(history.addFound(other, false, "official", QString(), "Favourite hoodie", Start - Day));
        QCOMPARE(history.entries().size(), 1);
        const auto& entry = history.entries().first();
        QVERIFY(entry.hasSource("portal"));
        QVERIFY(entry.hasSource("official"));
        QVERIFY(entry.dated());
        QCOMPARE(entry.textureHash, QString("abc123"));
        QCOMPARE(entry.name, QString("Favourite hoodie"));
        // Found again from the same place, nothing changes.
        QVERIFY(!history.addFound(other, false, "official", QString(), "Favourite hoodie", Start - Day));
        // From a second launcher it is credited too, still one entry.
        QVERIFY(history.addFound(png(shade(1)), false, "launcher", "Prism Launcher", "x", 0));
        QCOMPARE(history.entries().size(), 1);
        QCOMPARE(history.entries().first().sources.size(), 3);
    }

    void undatedComeAfterWhatWasSeen()
    {
        QTemporaryDir dir;
        SkinHistory history(dir.path());
        history.addFound(png(shade(2)), true, "official", QString(), "Old one", Start + 5 * Day);
        history.sawWorn(png(shade(3)), QString(), false, QString(), Start, "account");
        QCOMPARE(history.entries().size(), 2);
        QVERIFY(history.entries().at(0).dated());
        QVERIFY(!history.entries().at(1).dated());
        QVERIFY(history.entries().at(1).slim);
    }

    void sameSkinWornTwiceIsOneEntryWithTwoSpells()
    {
        QTemporaryDir dir;
        SkinHistory history(dir.path());
        history.sawWorn(png(shade(10)), QString(), false, QString(), Start, "account");
        history.sawWorn(png(shade(11)), QString(), true, "vortex", Start + Day, "wore");
        history.sawWorn(png(shade(10)), QString(), false, QString(), Start + 2 * Day, "account");
        QCOMPARE(history.entries().size(), 2);
        const auto& top = history.entries().first();
        QCOMPARE(top.spells, 2);
        QCOMPARE(top.firstSeen, Start);
        QCOMPARE(top.lastOn, Start + 2 * Day);
        QCOMPARE(history.wearing(), top.key);
        const auto& second = history.entries().at(1);
        QVERIFY(second.slim);
        QCOMPARE(second.capeId, QString("vortex"));

        // Seen again a moment later is not worth a write.
        QVERIFY(history.save());
        QVERIFY(!history.sawWorn(png(shade(10)), QString(), false, QString(), Start + 2 * Day + 60000, "wardrobe"));
        QVERIFY(!history.isDirty());
        // Hours later it is.
        QVERIFY(history.sawWorn(png(shade(10)), QString(), false, QString(), Start + 3 * Day, "wardrobe"));
        QCOMPARE(history.entries().first().spells, 2);
        // Arms changed on the same picture: noted at once.
        QVERIFY(history.sawWorn(png(shade(10)), QString(), true, QString(), Start + 3 * Day + 1000, "wardrobe"));
        QVERIFY(history.entries().first().slim);
    }

    void eachAccountKeepsItsOwn()
    {
        QTemporaryDir dir;
        const QString a = QDir(dir.path()).filePath(Wardrobe::historyFolderName("0000000000004000800000000000000A"));
        const QString b = QDir(dir.path()).filePath(Wardrobe::historyFolderName("1111-2222-3333-4444"));
        QVERIFY(a != b);
        QCOMPARE(Wardrobe::historyFolderName("../..\\x:1f"), QString("1f"));
        {
            SkinHistory first(a);
            first.sawWorn(png(shade(20)), QString(), false, QString(), Start, "account");
            QVERIFY(first.save());
            SkinHistory second(b);
            second.sawWorn(png(shade(21)), QString(), false, QString(), Start, "account");
            second.sawWorn(png(shade(22)), QString(), false, QString(), Start + Day, "account");
            QVERIFY(second.save());
        }
        SkinHistory first(a);
        QVERIFY(first.load());
        SkinHistory second(b);
        QVERIFY(second.load());
        QCOMPARE(first.entries().size(), 1);
        QCOMPARE(second.entries().size(), 2);
        QVERIFY(!second.find(first.entries().first().key));
    }

    void aKillWhileWritingLeavesTheOldFile()
    {
        QTemporaryDir dir;
        SkinHistory history(dir.path());
        history.sawWorn(png(shade(30)), QString(), false, QString(), Start, "account");
        QVERIFY(history.save());
        const QByteArray before = [&] {
            QFile f(history.filePath());
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        }();
        QVERIFY(!before.isEmpty());

        // A write that never finished: the process died between writing and committing.
        {
            QSaveFile dying(history.filePath());
            QVERIFY(dying.open(QIODevice::WriteOnly));
            dying.write("{\"version\":1,\"entries\":[{\"key\":\"half");
            // Destroyed without commit, which is what a kill leaves behind on disk.
        }
        QFile after(history.filePath());
        QVERIFY(after.open(QIODevice::ReadOnly));
        QCOMPARE(after.readAll(), before);
        after.close();

        SkinHistory again(dir.path());
        QVERIFY(again.load());
        QCOMPARE(again.entries().size(), 1);
        QVERIFY(again.setAsidePath().isEmpty());
    }

    void aDamagedFileIsSetAsideAndTheRecordStartsAgain()
    {
        QTemporaryDir dir;
        {
            SkinHistory history(dir.path());
            history.sawWorn(png(shade(40)), QString(), false, QString(), Start, "account");
            QVERIFY(history.save());
        }
        {
            QFile f(QDir(dir.path()).filePath("history.json"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("{\"version\":1,\"entries\":[{\"key\":");
        }
        SkinHistory history(dir.path());
        QVERIFY(!history.load());
        QVERIFY(history.entries().isEmpty());
        QVERIFY(!history.setAsidePath().isEmpty());
        QVERIFY(QFile::exists(history.setAsidePath()));
        // And the next sighting is kept as usual.
        QVERIFY(history.sawWorn(png(shade(41)), QString(), false, QString(), Start, "account"));
        QVERIFY(history.save());
        SkinHistory again(dir.path());
        QVERIFY(again.load());
        QCOMPARE(again.entries().size(), 1);

        // An entry whose picture went missing is left out rather than shown blank.
        QFile::remove(again.picturePath(again.entries().first().key));
        SkinHistory third(dir.path());
        QVERIFY(third.load());
        QVERIFY(third.entries().isEmpty());
    }

    void brokenAndOldPictures()
    {
        QTemporaryDir dir;
        SkinHistory history(dir.path());
        QVERIFY(!history.sawWorn("not a png at all", QString(), false, QString(), Start, "account"));
        QVERIFY(!history.addFound(png(shade(50)).left(40), false, "official", QString(), "cut short", 0));
        QVERIFY(history.entries().isEmpty());
        // 64 by 32, the layout from before 1.8, is still a skin.
        QVERIFY(history.sawWorn(png(shade(51), 32), QString(), false, QString(), Start, "account"));
        QVERIFY(history.entries().first().legacy);
    }

    void removeClearAndUndo()
    {
        QTemporaryDir dir;
        SkinHistory history(dir.path());
        for (int i = 0; i < 5; i++)
            history.sawWorn(png(shade(60 + i)), QString(), false, QString(), Start + i * Day, "account");
        const QString worn = history.wearing();
        const QString key = history.entries().at(2).key;
        auto one = history.remove({ key });
        QCOMPARE(one.size(), 1);
        QVERIFY(!QFile::exists(history.picturePath(key)));
        QCOMPARE(history.entries().size(), 4);
        history.restore(one);
        QCOMPARE(history.entries().size(), 5);
        QCOMPARE(history.entries().at(2).key, key);
        QVERIFY(QFile::exists(history.picturePath(key)));

        auto all = history.clear();
        QCOMPARE(all.size(), 5);
        QVERIFY(history.entries().isEmpty());
        QVERIFY(history.wearing().isEmpty());
        history.restore(all);
        QCOMPARE(history.entries().size(), 5);
        // Undone at once, the skin on now is still the one on now: no second spell.
        QCOMPARE(history.wearing(), worn);
        history.sawWorn(png(shade(64)), QString(), false, QString(), Start + 5 * Day, "account");
        QCOMPARE(history.entries().first().spells, 1);
    }

    void aThousandEntries()
    {
        QTemporaryDir dir;
        QElapsedTimer clock;
        clock.start();
        {
            SkinHistory history(dir.path());
            for (int i = 0; i < 1000; i++) {
                if (i % 3 == 0)
                    history.addFound(png(shade(1000 + i)), i % 2 == 0, "official", QString(), QString("Skin %1").arg(i), Start - i);
                else
                    history.sawWorn(png(shade(1000 + i)), QString(), i % 2 == 0, QString(), Start + i * 60 * 60 * 1000LL, "account");
            }
            QCOMPARE(history.entries().size(), 1000);
            QVERIFY(history.save());
        }
        const qint64 building = clock.restart();
        SkinHistory history(dir.path());
        QVERIFY(history.load());
        const qint64 reading = clock.elapsed();
        QCOMPARE(history.entries().size(), 1000);
        // Newest first, the dated ones before the rest.
        bool undated = false;
        qint64 last = std::numeric_limits<qint64>::max();
        for (const auto& entry : history.entries()) {
            if (!entry.dated()) {
                undated = true;
                continue;
            }
            QVERIFY(!undated);
            QVERIFY(entry.lastSeen <= last);
            last = entry.lastSeen;
        }
        qInfo() << "1000 entries: built and saved in" << building << "ms, read in" << reading << "ms";
        QVERIFY2(reading < 1500, "Reading a thousand entries should be quick enough for a worker thread to hand over at once");
    }

    void textureNames()
    {
        QCOMPARE(Wardrobe::textureHashOf("http://textures.minecraft.net/texture/1a2B3c"), QString("1a2b3c"));
        QCOMPARE(Wardrobe::textureHashOf("https://example.com/texture/1a2b3c"), QString());
        QCOMPARE(Wardrobe::textureHashOf("https://textures.minecraft.net/texture/../x"), QString("x"));
        QCOMPARE(Wardrobe::textureHashOf(""), QString());
    }

    void undoStaysWithTheAccountItCameFrom()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString first = QStringLiteral("aaaa1111");
        const QString second = QStringLiteral("bbbb2222");
        {
            Portal::WardrobeHistory history(root.path());
            history.setAccount(QStringLiteral("ready"), first, QStringLiteral("First"));
            QTRY_COMPARE(history.state(), QStringLiteral("ready"));
            history.sawWorn(png(shade(3)), QString(), false, QString(), QStringLiteral("account"));
            QCOMPARE(history.count(), 1);

            QSignalSpy removed(&history, &Portal::WardrobeHistory::removed);
            history.remove(history.keyAt(0));
            QCOMPARE(history.count(), 0);
            QCOMPARE(removed.count(), 1);
            const int token = removed.first().first().toInt();

            // Another account comes in before the undo is pressed: the entry does not go into its record.
            history.setAccount(QStringLiteral("ready"), second, QStringLiteral("Second"));
            QTRY_COMPARE(history.state(), QStringLiteral("ready"));
            history.undo(token);
            QCOMPARE(history.count(), 0);
        }
        QVERIFY(QDir(root.filePath(second + "/textures")).entryList({ QStringLiteral("*.png") }, QDir::Files).isEmpty());
    }
};

QTEST_GUILESS_MAIN(SkinHistoryTest)

#include "SkinHistory_test.moc"
