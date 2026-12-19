// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "portalsettings/AppearanceValues.h"
#include "portalsettings/ThemeFile.h"

using namespace PortalSettings;

namespace {

// JSON written with single quotes, so the tests read without a backslash before every mark.
QByteArray js(const char* text)
{
    return QByteArray(text).replace('\'', '"');
}

void put(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

const char* const kGood =
    "{'format':'portal-theme','version':1,'name':'Cherry night','author':'Sam','look':'dark','accent':'#ff7fa8','size':110}";

}  // namespace

class ThemeFileTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- Reading one that is right

    void readsEveryValue()
    {
        const ThemeRead read = parseTheme(js(kGood));
        QVERIFY2(read.ok, qPrintable(read.problem));
        QCOMPARE(read.theme.name, QStringLiteral("Cherry night"));
        QCOMPARE(read.theme.author, QStringLiteral("Sam"));
        QCOMPARE(read.theme.theme, QStringLiteral("dark"));
        QCOMPARE(read.theme.accent, QColor(0xff, 0x7f, 0xa8));
        QCOMPARE(read.theme.scale, 110);
        QVERIFY(read.problem.isEmpty());
    }

    void authorAndSizeMayBeLeftOut()
    {
        const ThemeRead read = parseTheme(js("{'format':'portal-theme','version':1,'name':'Plain','look':'system','accent':'#49D6BD'}"));
        QVERIFY2(read.ok, qPrintable(read.problem));
        QVERIFY(read.theme.author.isEmpty());
        QCOMPARE(read.theme.scale, 0);
        QCOMPARE(read.theme.theme, QStringLiteral("system"));
        QCOMPARE(read.theme.accent.name(), QStringLiteral("#49d6bd"));
    }

    void whatIsWrittenReadsBackTheSame()
    {
        SharedTheme theme;
        theme.name = QStringLiteral("Late evening");
        theme.author = QStringLiteral("Robin");
        theme.theme = QStringLiteral("light");
        theme.accent = QColor(QStringLiteral("#8198ff"));
        theme.scale = 125;
        const QByteArray bytes = writeTheme(theme);
        QVERIFY(bytes.size() < 400);
        const ThemeRead read = parseTheme(bytes);
        QVERIFY2(read.ok, qPrintable(read.problem));
        QVERIFY(read.theme == theme);

        // Without a size and a maker the file does not mention them.
        theme.scale = 0;
        theme.author.clear();
        const QJsonObject object = QJsonDocument::fromJson(writeTheme(theme)).object();
        QVERIFY(!object.contains(QStringLiteral("size")));
        QVERIFY(!object.contains(QStringLiteral("author")));
        QVERIFY(parseTheme(writeTheme(theme)).theme == theme);
    }

    void writingCleansWhatItIsGiven()
    {
        SharedTheme theme;
        theme.name = QStringLiteral("  Two\nlines\u202e  ");
        theme.theme = QStringLiteral("purple");
        theme.accent = QColor(10, 20, 30, 40);
        theme.scale = 112;
        const ThemeRead read = parseTheme(writeTheme(theme));
        QVERIFY2(read.ok, qPrintable(read.problem));
        QCOMPARE(read.theme.name, QStringLiteral("Two lines"));
        QCOMPARE(read.theme.theme, QStringLiteral("dark"));
        QCOMPARE(read.theme.accent, QColor(10, 20, 30));
        QCOMPARE(read.theme.scale, 110);
    }

    void aNameKeepsItsLettersAndPictures()
    {
        const QString name = QString::fromUtf8("Caf\xc3\xa9 \xf0\x9f\x8c\x99 \xe5\xa4\x9c");
        QCOMPARE(cleanThemeName(name), name);
        SharedTheme theme;
        theme.name = name;
        theme.accent = QColor(QStringLiteral("#b46cff"));
        QCOMPARE(parseTheme(writeTheme(theme)).theme.name, name);
    }

    void namesAreHeldToALength()
    {
        QCOMPARE(cleanThemeName(QString(200, QLatin1Char('a'))).size(), kThemeNameMax);
        // Half a picture is not left at the cut.
        const QString moons = QString::fromUtf8("\xf0\x9f\x8c\x99").repeated(40);
        const QString cut = cleanThemeName(moons);
        QVERIFY(cut.size() <= kThemeNameMax);
        QVERIFY(!cut.back().isHighSurrogate());
        QCOMPARE(cleanThemeName(QStringLiteral("\t tabs\r\nand   gaps ")), QStringLiteral("tabs and gaps"));
        QCOMPARE(cleanThemeName(QString(QChar(0x7))), QString());
    }

    void fileNames()
    {
        QCOMPARE(themeFileName(QStringLiteral("My look")), QStringLiteral("My look.portaltheme"));
        QCOMPARE(themeFileName(QStringLiteral("a/b\\c")), QStringLiteral("a-b-c.portaltheme"));
        QCOMPARE(themeFileName(QStringLiteral("  ")), QStringLiteral("My look.portaltheme"));
        QCOMPARE(themeFileName(QStringLiteral("dots...")), QStringLiteral("dots.portaltheme"));
        QVERIFY(!themeFileName(QStringLiteral("..")).startsWith(QLatin1Char('.')));
    }

    // ---- Turning down what is not right. Nothing is taken from a file that is partly wrong.

    void refuses_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        const auto row = [](const char* name, const char* json) { QTest::newRow(name) << js(json); };
        row("empty", "");
        row("not json", "accent = #ff0000");
        row("a list", "[1,2,3]");
        row("a word", "'portal-theme'");
        row("no format", "{'version':1,'name':'A','look':'dark','accent':'#ff7fa8'}");
        row("another format", "{'format':'prism-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8'}");
        row("format is a number", "{'format':1,'version':1,'name':'A','look':'dark','accent':'#ff7fa8'}");
        row("no version", "{'format':'portal-theme','name':'A','look':'dark','accent':'#ff7fa8'}");
        row("version as text", "{'format':'portal-theme','version':'1','name':'A','look':'dark','accent':'#ff7fa8'}");
        row("version zero", "{'format':'portal-theme','version':0,'name':'A','look':'dark','accent':'#ff7fa8'}");
        row("half a version", "{'format':'portal-theme','version':1.5,'name':'A','look':'dark','accent':'#ff7fa8'}");
        row("a newer version", "{'format':'portal-theme','version':2,'name':'A','look':'dark','accent':'#ff7fa8'}");
        row("no name", "{'format':'portal-theme','version':1,'look':'dark','accent':'#ff7fa8'}");
        row("empty name", "{'format':'portal-theme','version':1,'name':'  ','look':'dark','accent':'#ff7fa8'}");
        row("name is a number", "{'format':'portal-theme','version':1,'name':7,'look':'dark','accent':'#ff7fa8'}");
        row("name is a list", "{'format':'portal-theme','version':1,'name':['A'],'look':'dark','accent':'#ff7fa8'}");
        row("name with a bell", "{'format':'portal-theme','version':1,'name':'A\\u0007B','look':'dark','accent':'#ff7fa8'}");
        row("name turned around", "{'format':'portal-theme','version':1,'name':'A\\u202Etxt.exe','look':'dark','accent':'#ff7fa8'}");
        row("name with a hidden mark", "{'format':'portal-theme','version':1,'name':'A\\u200BB','look':'dark','accent':'#ff7fa8'}");
        row("author is a number", "{'format':'portal-theme','version':1,'name':'A','author':5,'look':'dark','accent':'#ff7fa8'}");
        row("author with a bell", "{'format':'portal-theme','version':1,'name':'A','author':'\\u0007','look':'dark','accent':'#ff7fa8'}");
        row("no look", "{'format':'portal-theme','version':1,'name':'A','accent':'#ff7fa8'}");
        row("a look that is not there", "{'format':'portal-theme','version':1,'name':'A','look':'neon','accent':'#ff7fa8'}");
        row("look in capitals", "{'format':'portal-theme','version':1,'name':'A','look':'Dark','accent':'#ff7fa8'}");
        row("look is a number", "{'format':'portal-theme','version':1,'name':'A','look':1,'accent':'#ff7fa8'}");
        row("no accent", "{'format':'portal-theme','version':1,'name':'A','look':'dark'}");
        row("accent by name", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'red'}");
        row("accent without the mark", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'ff7fa8'}");
        row("accent with three digits", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#f7a'}");
        row("accent you can see through", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#80ff7fa8'}");
        row("accent with a tail", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8;x'}");
        row("accent is a number", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':16744360}");
        row("accent as a function", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'rgb(1,2,3)'}");
        row("accent as an address", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'file:///c:/x.png'}");
        row("size too small", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','size':50}");
        row("size too big", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','size':400}");
        row("size off the steps", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','size':112}");
        row("size with a fraction", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','size':110.5}");
        row("size as text", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','size':'110'}");
        row("size is nothing", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','size':null}");
        // What a theme of ours never holds: something to run, somewhere to read from, a setting that is not a look.
        row("a script", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','script':'Qt.quit()'}");
        row("a picture path", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','background':'../../x.png'}");
        row("a stylesheet", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','qss':'* { color: red }'}");
        row("another setting", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','JavaPath':'c:/evil.exe'}");
        row("a nested part", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','more':{'a':1}}");
        row("an empty key", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','':1}");
        row("a key in capitals", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8','Accent':'#000000'}");
        row("something after the end", "{'format':'portal-theme','version':1,'name':'A','look':'dark','accent':'#ff7fa8'} x");
    }

    void refuses()
    {
        QFETCH(QByteArray, bytes);
        const ThemeRead read = parseTheme(bytes);
        QVERIFY(!read.ok);
        QVERIFY(!read.problem.isEmpty());
        // What is said to the person is one plain line.
        QVERIFY(!read.problem.contains(QLatin1Char('\n')));
        QVERIFY(!read.problem.contains(QLatin1Char('!')));
        QVERIFY(read.problem.endsWith(QLatin1Char('.')));
        QVERIFY(read.theme == SharedTheme());
    }

    void aNewerVersionSaysSo()
    {
        const ThemeRead read = parseTheme(js("{'format':'portal-theme','version':2,'name':'A','look':'dark','accent':'#ff7fa8'}"));
        QVERIFY(!read.ok);
        QVERIFY2(read.problem.contains(QStringLiteral("newer")), qPrintable(read.problem));
    }

    void bytesThatAreNotText()
    {
        QByteArray broken = js(kGood);
        broken.replace("Cherry", QByteArray("Ch\xff\xfe", 4));
        QVERIFY(!parseTheme(broken).ok);
        QByteArray zero = js(kGood);
        zero.replace("Sam", QByteArray("S\0m", 3));
        QVERIFY(!parseTheme(zero).ok);
        QVERIFY(!parseTheme(QByteArray(64, '\0')).ok);
        // A zip, by its first bytes.
        QVERIFY(!parseTheme(QByteArray("PK\x03\x04\x14\x00\x00\x00", 8)).ok);
    }

    void tooBigIsNotRead()
    {
        // Right in every other way, and padded: the size alone turns it down.
        QByteArray big = js(kGood);
        big.append(QByteArray(int(kThemeFileMaxBytes), ' '));
        const ThemeRead read = parseTheme(big);
        QVERIFY(!read.ok);
        QVERIFY2(read.problem.contains(QStringLiteral("too big")), qPrintable(read.problem));
        // Just under the limit the same padding is only spaces.
        QByteArray fits = js(kGood);
        fits.append(QByteArray(int(kThemeFileMaxBytes) - fits.size(), ' '));
        QVERIFY(parseTheme(fits).ok);
        // Deep nesting is turned down, not followed.
        QByteArray deep = QByteArray(5000, '[') + QByteArray(5000, ']');
        QVERIFY(!parseTheme(deep).ok);
    }

    void longNamesAreRefusedNotCut()
    {
        const QByteArray longName = "{\"format\":\"portal-theme\",\"version\":1,\"name\":\"" + QByteArray(kThemeNameMax + 1, 'a') +
                                    "\",\"look\":\"dark\",\"accent\":\"#ff7fa8\"}";
        QVERIFY(!parseTheme(longName).ok);
        const QByteArray fits = "{\"format\":\"portal-theme\",\"version\":1,\"name\":\"" + QByteArray(kThemeNameMax, 'a') +
                                "\",\"look\":\"dark\",\"accent\":\"#ff7fa8\"}";
        QVERIFY(parseTheme(fits).ok);
    }

    void spacesInANameAreTidied()
    {
        const ThemeRead read = parseTheme(js("{'format':'portal-theme','version':1,'name':'  Two   words ','look':'dark','accent':'#ff7fa8'}"));
        QVERIFY2(read.ok, qPrintable(read.problem));
        QCOMPARE(read.theme.name, QStringLiteral("Two words"));
    }

    // ---- The classic launcher's themes

    void classicThemeGivesItsHighlight()
    {
        const ThemeRead dark = parseClassicTheme(js("{'name':'Midnight','colors':{'Window':'#101014','WindowText':'#ffffff',"
                                                    "'Highlight':'#3fa9f5','Base':'#000000'},'widgets':'Fusion','qssFilePath':'themeStyle.css'}"));
        QVERIFY2(dark.ok, qPrintable(dark.problem));
        QCOMPARE(dark.theme.name, QStringLiteral("Midnight"));
        QCOMPARE(dark.theme.theme, QStringLiteral("dark"));
        QCOMPARE(dark.theme.accent.name(), QStringLiteral("#3fa9f5"));
        QCOMPARE(dark.theme.scale, 0);

        const ThemeRead light = parseClassicTheme(js("{'colors':{'Window':'#f0f0f0','Highlight':'#2e8b57'}}"));
        QVERIFY2(light.ok, qPrintable(light.problem));
        QCOMPARE(light.theme.theme, QStringLiteral("light"));
        QVERIFY(!light.theme.name.isEmpty());
    }

    void classicThemeNeedsItsColors()
    {
        QVERIFY(!parseClassicTheme(js("{'name':'A'}")).ok);
        QVERIFY(!parseClassicTheme(js("{'name':'A','colors':{'Window':'#101014'}}")).ok);
        QVERIFY(!parseClassicTheme(js("{'name':'A','colors':{'Window':'#101014','Highlight':'url(x)'}}")).ok);
        QVERIFY(!parseClassicTheme(js("{'name':'A','colors':'#101014'}")).ok);
        QVERIFY(!parseClassicTheme("nothing").ok);
        // Its name is shown, so it is cleaned like ours.
        const ThemeRead odd = parseClassicTheme(js("{'name':'A\\u0007\\u202EB','colors':{'Window':'#101014','Highlight':'#3fa9f5'}}"));
        QVERIFY(odd.ok);
        QCOMPARE(odd.theme.name, QStringLiteral("AB"));
    }

    // ---- From the disk

    void readsAFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("Cherry night.portaltheme");
        put(file, js(kGood));
        const ThemeRead read = readThemeAt(file);
        QVERIFY2(read.ok, qPrintable(read.problem));
        QCOMPARE(read.theme.name, QStringLiteral("Cherry night"));

        // The same under another ending is still ours; a classic theme is read as one.
        put(dir.filePath("ours.json"), js(kGood));
        QCOMPARE(readThemeAt(dir.filePath("ours.json")).theme.scale, 110);
        put(dir.filePath("classic.json"), js("{'name':'Old','colors':{'Window':'#f0f0f0','Highlight':'#2e8b57'}}"));
        QCOMPARE(readThemeAt(dir.filePath("classic.json")).theme.theme, QStringLiteral("light"));
        // A classic theme under our ending is not one of ours.
        put(dir.filePath("classic.portaltheme"), js("{'name':'Old','colors':{'Window':'#f0f0f0','Highlight':'#2e8b57'}}"));
        QVERIFY(!readThemeAt(dir.filePath("classic.portaltheme")).ok);

        QVERIFY(!readThemeAt(dir.filePath("not there.portaltheme")).ok);
        QVERIFY(!readThemeAt(QString()).ok);
    }

    void aBigFileIsTurnedDownBySize()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("big.portaltheme");
        put(file, js(kGood) + QByteArray(2 * 1024 * 1024, ' '));
        const ThemeRead read = readThemeAt(file);
        QVERIFY(!read.ok);
        QVERIFY2(read.problem.contains(QStringLiteral("too big")), qPrintable(read.problem));
    }

    void readsAFolder()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(!readThemeAt(dir.path()).ok);

        // Other files in the folder are nobody's business.
        put(dir.filePath("readme.txt"), "hello");
        put(dir.filePath("themeStyle.css"), "* { color: red }");
        put(dir.filePath("theme.json"), js("{'name':'Old','colors':{'Window':'#101014','Highlight':'#3fa9f5'}}"));
        ThemeRead read = readThemeAt(dir.path());
        QVERIFY2(read.ok, qPrintable(read.problem));
        QCOMPARE(read.theme.name, QStringLiteral("Old"));

        // Ours wins over the classic one beside it.
        put(dir.filePath("look.portaltheme"), js(kGood));
        read = readThemeAt(dir.path());
        QVERIFY2(read.ok, qPrintable(read.problem));
        QCOMPARE(read.theme.name, QStringLiteral("Cherry night"));

        // Two of ours: the person has to say which.
        put(dir.filePath("other.portaltheme"), js(kGood));
        read = readThemeAt(dir.path());
        QVERIFY(!read.ok);
        QVERIFY2(read.problem.contains(QStringLiteral("more than one")), qPrintable(read.problem));
    }

    void aFolderIsNotSearchedDeeper()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        put(dir.filePath("inner/look.portaltheme"), js(kGood));
        QVERIFY(!readThemeAt(dir.path()).ok);
        QVERIFY(readThemeAt(dir.filePath("inner")).ok);
        // A folder named like a theme is not a theme.
        QVERIFY(QDir(dir.path()).mkpath("named.portaltheme"));
        QVERIFY(!readThemeAt(dir.path()).ok);
    }

    void aLinkOutOfTheFolderIsNotFollowed()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows asks for a special right before it makes a link.");
#endif
        QTemporaryDir outside;
        QTemporaryDir dir;
        QVERIFY(outside.isValid() && dir.isValid());
        put(outside.filePath("real.portaltheme"), js(kGood));
        QVERIFY(QFile::link(outside.filePath("real.portaltheme"), dir.filePath("look.portaltheme")));
        const ThemeRead read = readThemeAt(dir.path());
        QVERIFY(!read.ok);
        // Picked by hand, the same file is fine: the person chose it.
        QVERIFY(readThemeAt(outside.filePath("real.portaltheme")).ok);
    }
};

QTEST_GUILESS_MAIN(ThemeFileTest)

#include "ThemeFile_test.moc"
