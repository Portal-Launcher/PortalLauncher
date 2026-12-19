// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QSet>
#include <QTest>
#include <cmath>

#include "SyncTestSupport.h"
#include "minecraft/GameKeys.h"
#include "minecraft/GameOptions.h"
#include "minecraft/sync/SyncDisplay.h"
#include "ui/shell/InstanceOptions.h"

using GameOptions::Kind;
using GameOptions::Option;
using Sync::OptionsDocument;

namespace {

QList<Option> from(const QByteArray& bytes)
{
    return GameOptions::options(OptionsDocument::parse(bytes, OptionsDocument::Syntax::ColonLines));
}

Option one(const QList<Option>& all, const QString& key)
{
    for (const Option& option : all) {
        if (option.key == key)
            return option;
    }
    return {};
}

void put(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

QByteArray get(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

class GameOptionsTest : public QObject {
    Q_OBJECT

   private slots:
    void everySettingIsThereOnce_data()
    {
        QTest::addColumn<QString>("file");
        for (const char* file : { "1.8.9", "1.12.2", "1.20.1", "1.21.1", "1.21.1-modded", "26.1.2", "26.2" })
            QTest::newRow(file) << QStringLiteral("options-%1.txt").arg(QLatin1String(file));
    }
    void everySettingIsThereOnce()
    {
        QFETCH(QString, file);
        const auto document = OptionsDocument::parse(Testing::fixture(file), OptionsDocument::Syntax::ColonLines);
        QVERIFY(document.keys().size() > 50);
        const QList<Option> all = GameOptions::options(document);
        QSet<QString> keys;
        QStringList groups;
        for (const Option& option : all) {
            QVERIFY(!keys.contains(option.key));
            keys.insert(option.key);
            QVERIFY2(!option.title.isEmpty(), qPrintable(option.key));
            if (groups.isEmpty() || groups.last() != option.group)
                groups.append(option.group);
            // What is there already can always be saved again, and changes nothing.
            const QString input = option.kind == Kind::Slider ? QString::number(option.number, 'g', 12)
                                  : option.kind == Kind::Text ? option.text
                                                              : option.value;
            const GameOptions::Value value = GameOptions::valueFor(option, input);
            QVERIFY2(value.ok(), qPrintable(option.key + ": " + value.problem));
            if (option.kind == Kind::Slider)
                QVERIFY2(std::abs(value.text.toDouble() - option.value.toDouble()) < 0.006, qPrintable(option.key + " " + value.text));
            else if (option.kind != Kind::Number)
                QCOMPARE(value.text, option.value);
        }
        // A group is one stretch of the list.
        QCOMPARE(QSet<QString>(groups.begin(), groups.end()).size(), groups.size());
        // The game's own notes stay out of sight.
        QVERIFY(!keys.contains("version") && !keys.contains("lastServer"));
    }

    void kindsAreTold()
    {
        const QList<Option> all = from(Testing::fixture("options-26.2.txt"));
        QCOMPARE(one(all, "enableVsync").kind, Kind::Toggle);
        QCOMPARE(one(all, "fov").kind, Kind::Slider);
        QCOMPARE(one(all, "fov").number, 70.0);
        QCOMPARE(one(all, "renderDistance").shown, QStringLiteral("16 chunks"));
        QCOMPARE(one(all, "soundCategory_master").shown, QStringLiteral("100%"));
        QCOMPARE(one(all, "renderClouds").kind, Kind::Choice);
        QCOMPARE(one(all, "key_key.jump").kind, Kind::Key);
        QCOMPARE(one(all, "key_key.jump").group, QStringLiteral("keys"));
        QCOMPARE(one(all, "resourcePacks").kind, Kind::List);
        QCOMPARE(one(all, "tutorialStep").kind, Kind::Text);
        QCOMPARE(one(all, "biomeBlendRadius").group, QStringLiteral("video"));
        QCOMPARE(one(all, "sprintWindow").title, QStringLiteral("Sprint window"));
        QCOMPARE(one(all, "key_discordrpc.key.open_config").title, QStringLiteral("Discordrpc open config"));
        // 1.8 wrote clouds as a switch and keys as numbers.
        const QList<Option> old = from(Testing::fixture("options-1.8.9.txt"));
        QCOMPARE(one(old, "key_key.jump").shown, QStringLiteral("Space"));
        QVERIFY(GameOptions::valueFor(one(old, "key_key.jump"), "key.keyboard.w").problem.size() > 0);
        QVERIFY(GameOptions::valueFor(one(all, "key_key.jump"), "17").problem.size() > 0);
        QCOMPARE(GameOptions::valueFor(one(old, "key_key.jump"), "17").text, QStringLiteral("17"));
        QCOMPARE(GameOptions::valueFor(one(from("key_map:33:CONTROL\n"), "key_map"), "34").text, QStringLiteral("34"));
    }

    void graphicsChoice()
    {
        const Option graphics = one(from(Testing::fixture("options-26.2.txt")), GameOptions::GraphicsKey);
        QCOMPARE(graphics.kind, Kind::Choice);
        QCOMPARE(graphics.group, QStringLiteral("video"));
        QCOMPARE(graphics.choices.size(), 3);
        QCOMPARE(GameOptions::valueFor(graphics, "\"vulkan\"").text, QStringLiteral("\"vulkan\""));
        QVERIFY(!GameOptions::valueFor(graphics, "\"metal\"").ok());
        // A word a later version adds is kept as a choice.
        QCOMPARE(one(from("preferredGraphicsBackend:\"metal\"\n"), GameOptions::GraphicsKey).choices.size(), 4);

        for (const char* yes : { "26.2", "26.2.1", "26.2-snapshot-1", "26.2-pre-1", "26.3", "26.10", "27.1" })
            QVERIFY2(GameOptions::offersGraphicsChoice(yes), yes);
        for (const char* no : { "26.1", "26.1.2", "26.1-snapshot-2", "1.21.11", "1.26.2", "25w14a", "Unknown version", "", "b1.7.3" })
            QVERIFY2(!GameOptions::offersGraphicsChoice(no), no);
    }

    void numbersAreWrittenAsTheGameDoes()
    {
        const QList<Option> all = from("fov:0.5\ngamma:0.5\nmaxFps:120\nsprintWindow:7\nchatDelay:0.0\nsoundCategory_music:1.0\nrenderDistance:48\n");
        const auto text = [&all](const char* key, const char* input) { return GameOptions::valueFor(one(all, key), input).text; };
        QCOMPARE(text("fov", "70"), QStringLiteral("0.0"));
        QCOMPARE(text("fov", "110"), QStringLiteral("1.0"));
        QCOMPARE(text("fov", "85"), QStringLiteral("0.375"));
        QCOMPARE(text("gamma", "100"), QStringLiteral("1.0"));
        QCOMPARE(text("maxFps", "60"), QStringLiteral("60"));
        QCOMPARE(text("soundCategory_music", "35"), QStringLiteral("0.35"));
        QCOMPARE(text("chatDelay", "1,5"), QStringLiteral("1.5"));
        QCOMPARE(text("chatDelay", "2"), QStringLiteral("2.0"));
        QCOMPARE(text("sprintWindow", "9"), QStringLiteral("9"));
        for (const char* wrong : { "x", "", "1.5", "nan", "inf", "1e99" })
            QVERIFY2(!GameOptions::valueFor(one(all, "sprintWindow"), wrong).ok(), wrong);
        QVERIFY(!GameOptions::valueFor(one(all, "maxFps"), "9999").ok());
        // Further than the game's own slider goes, but it is what is set.
        QCOMPARE(one(all, "renderDistance").to, 48.0);
    }

    void textStaysOnItsLine()
    {
        const QList<Option> all = from("lang:en_us\nsoundDevice:\"\"\nresourcePacks:[\"vanilla\"]\nchatLinks:true\n");
        QCOMPARE(GameOptions::valueFor(one(all, "soundDevice"), "Speakers (USB)").text, QStringLiteral("\"Speakers (USB)\""));
        QVERIFY(!GameOptions::valueFor(one(all, "soundDevice"), "a\"b").ok());
        QVERIFY(!GameOptions::valueFor(one(all, "lang"), "en_us\nversion:1").ok());
        QCOMPARE(GameOptions::valueFor(one(all, "resourcePacks"), "[\"vanilla\",\"file/A.zip\"]").text,
                 QStringLiteral("[\"vanilla\",\"file/A.zip\"]"));
        QVERIFY(!GameOptions::valueFor(one(all, "resourcePacks"), "[vanilla]").ok());
        QVERIFY(!GameOptions::valueFor(one(all, "resourcePacks"), "{}").ok());
        QVERIFY(!GameOptions::valueFor(one(all, "chatLinks"), "yes").ok());
    }

    void onlyTheValueChanges()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("options.txt");
        const QString backups = dir.filePath("backups/options");
        // Odd on purpose: a mark at the start, mixed line ends, an unknown line, a doubled key, no end of line.
        const QByteArray before = "\xEF\xBB\xBFversion:4903\r\nfov:0.0\nnot a setting\r\nmod.thing:a:b:c\nlang:en_us\nlang:de_de\r\n\r\ngamma:0.5";
        put(path, before);
        const auto saved = GameOptions::write(path, { { "gamma", "1.0" }, { "lang", "fr_fr" } }, backups);
        QVERIFY2(saved.ok, qPrintable(saved.problem));
        QByteArray expected = before;
        expected.replace("lang:de_de", "lang:fr_fr").replace("gamma:0.5", "gamma:1.0");
        QCOMPARE(get(path), expected);

        const QStringList copies = QDir(backups).entryList(QDir::Files);
        QCOMPARE(copies.size(), 1);
        QCOMPARE(get(QDir(backups).filePath(copies.first())), before);

        const auto back = GameOptions::takeBack(path, saved);
        QVERIFY(back.ok);
        QCOMPARE(get(path), before);
        // Not over something that came in between.
        QVERIFY(!GameOptions::takeBack(path, saved).ok);
        QCOMPARE(get(path), before);
    }

    void nothingIsAddedOrMade()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("options.txt");
        QVERIFY(!GameOptions::write(path, { { "fov", "1.0" } }, {}).ok);
        QVERIFY(!QFile::exists(path));
        put(path, "fov:0.0\n");
        QVERIFY(!GameOptions::write(path, { { "fov", "1.0" }, { "gamma", "1.0" } }, {}).ok);
        QCOMPARE(get(path), QByteArray("fov:0.0\n"));
        // Without a place for the copy nothing is written.
        put(dir.filePath("inTheWay"), "x");
        QVERIFY(!GameOptions::write(path, { { "fov", "1.0" } }, dir.filePath("inTheWay/options")).ok);
        QCOMPARE(get(path), QByteArray("fov:0.0\n"));
        // Saving what is there makes no copy.
        QVERIFY(GameOptions::write(path, { { "fov", "0.0" } }, dir.filePath("copies")).ok);
        QVERIFY(!QDir(dir.filePath("copies")).exists());
        for (int i = 0; i < 14; i++)
            QVERIFY(GameOptions::write(path, { { "fov", i % 2 ? "0.0" : "1.0" } }, dir.filePath("copies")).ok);
        QCOMPARE(QDir(dir.filePath("copies")).entryList(QDir::Files).size(), 10);
    }

    void keysArePressed()
    {
        using GameOptions::keyFor;
        using GameOptions::ScanCodes;
        QCOMPARE(keyFor(Qt::Key_W, false, 0x11, ScanCodes::Windows, false), QStringLiteral("key.keyboard.w"));
        QCOMPARE(keyFor(Qt::Key_W, false, 0x11, ScanCodes::Windows, true), QStringLiteral("17"));
        // The key in the place of W on a French keyboard says Z; the game still calls it W.
        QCOMPARE(keyFor(Qt::Key_Z, false, 0x11, ScanCodes::Windows, false), QStringLiteral("key.keyboard.w"));
        QCOMPARE(keyFor(Qt::Key_Shift, false, 0x2a, ScanCodes::Windows, false), QStringLiteral("key.keyboard.left.shift"));
        QCOMPARE(keyFor(Qt::Key_Shift, false, 0x36, ScanCodes::Windows, false), QStringLiteral("key.keyboard.right.shift"));
        QCOMPARE(keyFor(Qt::Key_Control, false, 0x11d, ScanCodes::Windows, false), QStringLiteral("key.keyboard.right.control"));
        QCOMPARE(keyFor(Qt::Key_Up, true, 0x148, ScanCodes::Windows, false), QStringLiteral("key.keyboard.up"));
        QCOMPARE(keyFor(Qt::Key_Up, false, 111, ScanCodes::Evdev, false), QStringLiteral("key.keyboard.up"));
        QCOMPARE(keyFor(Qt::Key_Shift, false, 62, ScanCodes::Evdev, false), QStringLiteral("key.keyboard.right.shift"));
        QCOMPARE(keyFor(Qt::Key_Pause, false, 0x45, ScanCodes::Windows, false), QStringLiteral("key.keyboard.pause"));
        QCOMPARE(keyFor(Qt::Key_5, true, 0, ScanCodes::None, false), QStringLiteral("key.keyboard.keypad.5"));
        QCOMPARE(keyFor(Qt::Key_5, false, 0, ScanCodes::None, false), QStringLiteral("key.keyboard.5"));
        QVERIFY(keyFor(Qt::Key_MediaPlay, false, 0, ScanCodes::None, false).isEmpty());
        QCOMPARE(GameOptions::mouseFor(Qt::MiddleButton, false), QStringLiteral("key.mouse.middle"));
        QCOMPARE(GameOptions::mouseFor(Qt::LeftButton, true), QStringLiteral("-100"));
        QCOMPARE(GameOptions::mouseFor(Qt::BackButton, true), QStringLiteral("-97"));
        QCOMPARE(Sync::friendlyKeyCode(GameOptions::mouseFor(Qt::BackButton, true)),
                 Sync::friendlyKeyCode(GameOptions::mouseFor(Qt::BackButton, false)));

        // Both ways to write a key read the same to a person.
        for (int code = 1; code < 256; code++) {
            const GameKeys::Key* key = GameKeys::byCode(code);
            if (key)
                QCOMPARE(Sync::friendlyKeyCode(QString::number(code)), Sync::friendlyKeyCode(QStringLiteral("key.keyboard.") + key->name));
        }
    }

    void doubledKeysAreNamed()
    {
        const QList<Option> all = from("key_key.jump:key.keyboard.space\nkey_key.sneak:key.keyboard.space\nkey_key.drop:key.keyboard.unknown\n"
                                       "key_key.chat:key.keyboard.unknown\nkey_key.debug.crash:key.keyboard.space\n");
        QCOMPARE(one(all, "key_key.jump").clashes, QStringList{ "Sneak" });
        QVERIFY(one(all, "key_key.drop").clashes.isEmpty());
        QVERIFY(one(all, "key_key.debug.crash").clashes.isEmpty());
    }

    void searchFindsBothNames()
    {
        Portal::OptionRows rows;
        rows.setOptions(from(Testing::fixture("options-26.2.txt")));
        const int all = rows.count();
        QVERIFY(all > 150);
        rows.setQuery("music vol");
        QCOMPARE(rows.count(), 1);
        rows.setQuery("preferredGraphics");
        QCOMPARE(rows.count(), 1);
        rows.setQuery("no such thing");
        QCOMPARE(rows.count(), 0);
        rows.setQuery("");
        QCOMPARE(rows.count(), all);
    }
};

QTEST_GUILESS_MAIN(GameOptionsTest)

#include "GameOptions_test.moc"
