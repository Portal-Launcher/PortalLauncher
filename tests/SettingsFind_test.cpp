// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QHash>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>

#include "portalsettings/SettingsCatalog.h"
#include "portalsettings/SettingsChecks.h"
#include "portalsettings/SettingsSearch.h"

using namespace PortalSettings;

namespace {

// The panes the page lists, read from the tree, so the tests see what a person sees.
const QStringList kPanes = { "SettingsPaneGeneral.qml", "SettingsPaneAppearance.qml", "SettingsPaneMinecraft.qml", "SettingsPanePerformance.qml",
                             "SettingsPaneMods.qml",    "SettingsPaneFolders.qml",    "SettingsPaneNetwork.qml",   "SettingsPanePortal.qml",
                             "SettingsPaneSync.qml",    "SettingsPaneStorage.qml",    "SettingsPanePrivacy.qml",   "SettingsPaneShortcuts.qml",
                             "SettingsPaneAbout.qml" };

struct Found {
    QString pane;
    SearchRow row;
};

// As Windows shows them, wherever the test runs; the other systems have their own test below.
QList<Found> everyRow(const QString& system = QStringLiteral("windows"), const QStringList& panes = kPanes)
{
    QList<Found> out;
    for (const QString& pane : panes) {
        QFile file(QDir(QStringLiteral(SETTINGS_QML_DIR)).filePath(pane));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        for (const SearchRow& row : paneRows(QString::fromUtf8(file.readAll()), system))
            out.append({ pane, row });
    }
    return out;
}

// The texts of one pane in one of the languages Portal comes in, by what the pane says.
QHash<QString, QString> translationsOf(const QString& language, const QString& context)
{
    QHash<QString, QString> out;
    QFile file(QDir(QStringLiteral(SETTINGS_QML_DIR)).filePath("../../../../i18n/launcher/" + language + ".ts"));
    if (!file.open(QIODevice::ReadOnly))
        return out;
    QXmlStreamReader xml(&file);
    QString name;
    QString source;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (xml.name() == QLatin1String("name"))
            name = xml.readElementText();
        else if (name == context && xml.name() == QLatin1String("source"))
            source = xml.readElementText();
        else if (name == context && xml.name() == QLatin1String("translation"))
            out.insert(source, xml.readElementText(QXmlStreamReader::IncludeChildElements));
    }
    return out;
}

QStringList labelsFor(const QList<Found>& rows, const QString& query)
{
    const QStringList words = searchWords(query);
    QStringList out;
    for (const Found& found : rows) {
        if (matchesAll(found.row.hay(), words))
            out.append(found.row.label);
    }
    return out;
}

}  // namespace

class SettingsFindTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- How a query is read

    void littleWordsAndPluralsGo_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QStringList>("words");
        QTest::newRow("a sentence") << "where are my instances" << QStringList{ "instance" };
        QTest::newRow("a wish") << "more memory" << QStringList{ "memory" };
        QTest::newRow("a verb") << "change java" << QStringList{ "java" };
        QTest::newRow("turning off") << "turn off update checks" << QStringList{ "update", "check" };
        QTest::newRow("one word") << "Proxy" << QStringList{ "proxy" };
        QTest::newRow("punctuation") << "proxy?" << QStringList{ "proxy" };
        QTest::newRow("a word said twice") << "java javas" << QStringList{ "java" };
        QTest::newRow("libraries") << "libraries" << QStringList{ "librar" };
        QTest::newRow("downloading") << "downloading" << QStringList{ "download" };
        QTest::newRow("only little words keep them") << "off" << QStringList{ "off" };
        QTest::newRow("nothing") << "   " << QStringList{};
        QTest::newRow("not a plural") << "glass" << QStringList{ "glass" };
    }

    void littleWordsAndPluralsGo()
    {
        QFETCH(QString, query);
        QTEST(searchWords(query), "words");
    }

    void everyWordHasToBeThere()
    {
        QVERIFY(matchesAll("memory for the game", { "memory", "game" }));
        QVERIFY(!matchesAll("memory for the game", { "memory", "java" }));
        QVERIFY(matchesAll("anything", {}));
    }

    // ---- In another language

    void aTranslatedRowIsCutAfterItIsTranslated()
    {
        const QString source = QStringLiteral(
            "SettingsGroup {\n"
            "    title: qsTr(\"Java\")\n"
            "    SettingRow {\n"
            "        label: qsTr(\"Memory\")\n"
            "        description: qsTr(\"%1 is free. More is not always better.\").arg(n)\n"
            "        keywords: \"ram\"\n"
            "    }\n"
            "}\n");
        const QHash<QString, QString> german = { { "Memory", "Arbeitsspeicher" },
                                                 { "%1 is free. More is not always better.", "%1 ist frei. Mehr ist nicht immer besser." } };
        const QList<SearchRow> rows = paneRows(source, "windows", [&german](const QString& text) { return german.value(text, text); });
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.at(0).label, QStringLiteral("Arbeitsspeicher"));
        QCOMPARE(rows.at(0).written, QStringLiteral("Memory"));
        QCOMPARE(rows.at(0).description, QStringLiteral("Mehr ist nicht immer besser."));
        QCOMPARE(rows.at(0).group, QStringLiteral("Java"));
        QCOMPARE(rows.at(0).keywords, QStringLiteral("ram"));
        QVERIFY(paneRows(source).at(0).written.isEmpty());
    }

    void rowsAreFoundByTheirNameInEveryLanguage_data()
    {
        QTest::addColumn<QString>("language");
        for (const char* language : { "de", "es", "fr", "ja", "ko", "pt_BR", "ru", "zh_CN" })
            QTest::newRow(language) << QString(language);
    }

    void rowsAreFoundByTheirNameInEveryLanguage()
    {
        QFETCH(QString, language);
        int translated = 0;
        for (const QString& pane : kPanes) {
            QFile file(QDir(QStringLiteral(SETTINGS_QML_DIR)).filePath(pane));
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(pane));
            const QString source = QString::fromUtf8(file.readAll());
            const QHash<QString, QString> texts = translationsOf(language, pane.chopped(4));
            QVERIFY2(!texts.isEmpty(), qPrintable(pane));
            const auto translate = [&texts](const QString& text) {
                const QString there = texts.value(text);
                return there.isEmpty() ? text : there;
            };
            const QList<SearchRow> english = paneRows(source, "windows");
            const QList<SearchRow> rows = paneRows(source, "windows", translate);
            QCOMPARE(rows.size(), english.size());
            for (int i = 0; i < rows.size(); i++) {
                // One without a name of its own goes by the first thing it answers.
                if (!texts.contains(english.at(i).label) || english.at(i).answers.startsWith("; " + english.at(i).label))
                    continue;
                const QString name = translate(english.at(i).label).simplified();
                QCOMPARE(rows.at(i).label, name);
                QVERIFY2(matchesAll(rows.at(i).hay(), { name.toLower() }), qPrintable(name));
                translated += rows.at(i).written.isEmpty() ? 0 : 1;
            }
        }
        QVERIFY2(translated > 40, qPrintable(QString::number(translated)));
    }

    // ---- What a pane file says about its rows

    void readsARowAndItsGroup()
    {
        const QString source = QStringLiteral(
            "SettingsSection {\n"
            "    SettingsGroup {\n"
            "        title: qsTr(\"Updates\")\n"
            "        SettingRow {\n"
            "            label: phase === \"available\" ? qsTr(\"Portal %1 is available\").arg(v)\n"
            "                 : qsTr(\"Check for updates\")\n"
            "            description: phase === \"x\" ? qsTr(\"One way.\")\n"
            "                       : qsTr(\"The other way.\")\n"
            "            keywords: \"update version\"\n"
            "            advanced: true\n"
            "            settingKeys: [\"a\", \"b\"]\n"
            "            notes: SettingsNote {\n"
            "                text: qsTr(\"Not the row's words\")\n"
            "                label: qsTr(\"Not the row's label\")\n"
            "            }\n"
            "        }\n"
            "        Repeater {\n"
            "            SettingRow { label: modelData.path }\n"
            "        }\n"
            "        SettingsToggleRow {\n"
            "            label: qsTr(\"Second\") // a { in a comment\n"
            "            settingKey: \"c\"\n"
            "        }\n"
            "    }\n"
            "}\n");
        const QList<SearchRow> rows = paneRows(source);
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.at(0).label, QStringLiteral("Check for updates"));
        QCOMPARE(rows.at(0).group, QStringLiteral("Updates"));
        QVERIFY(rows.at(0).description.contains("One way."));
        QVERIFY(rows.at(0).description.contains("The other way."));
        QVERIFY(!rows.at(0).description.contains("Not the row"));
        QCOMPARE(rows.at(0).keywords, QStringLiteral("update version"));
        QVERIFY(rows.at(0).advanced);
        QCOMPARE(rows.at(0).keys, (QStringList{ "a", "b" }));
        QCOMPARE(rows.at(1).label, QStringLiteral("Second"));
        QCOMPARE(rows.at(1).keys, QStringList{ "c" });
        QVERIFY(!rows.at(1).advanced);
    }

    // ---- The real panes

    void thePanesAreThere()
    {
        const QList<Found> rows = everyRow();
        QVERIFY2(rows.size() > 100, qPrintable(QString::number(rows.size())));
        QSet<QString> panes;
        for (const Found& found : rows)
            panes.insert(found.pane);
        // Every pane but the two that hold lists rather than rows.
        for (const QString& pane : kPanes) {
            if (pane != QLatin1String("SettingsPaneShortcuts.qml") && pane != QLatin1String("SettingsPaneSync.qml"))
                QVERIFY2(panes.contains(pane), qPrintable(pane));
        }
    }

    // Every row comes up when its own name is typed.
    void everyRowIsFoundByItsName()
    {
        for (const Found& found : everyRow()) {
            const QStringList words = searchWords(found.row.label);
            QVERIFY2(matchesAll(found.row.hay(), words), qPrintable(found.pane + ": " + found.row.label));
        }
    }

    // What people type, and the row they mean.
    void findsWhatPeopleAskFor_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("row");
        QTest::newRow("more memory") << "more memory" << "Memory for the game";
        QTest::newRow("ram") << "ram" << "Memory for the game";
        QTest::newRow("give it more ram") << "give it more ram" << "Memory for the game";
        QTest::newRow("change java") << "change java" << "Use this Java instead";
        QTest::newRow("java version") << "java version" << "Get another Java";
        QTest::newRow("where are my instances") << "where are my instances" << "Instance folders";
        QTest::newRow("instance folder") << "instance folder" << "Instance folders";
        QTest::newRow("second drive") << "second drive" << "Instance folders";
        QTest::newRow("turn off update checks") << "turn off update checks" << "Update automatically";
        QTest::newRow("automatic updates") << "automatic updates" << "Update automatically";
        QTest::newRow("how often updates") << "how often update" << "Update automatically";
        QTest::newRow("downgrade") << "downgrade" << "Choose another version";
        QTest::newRow("older version") << "older version" << "Choose another version";
        QTest::newRow("repair") << "repair" << "Repair Portal";
        QTest::newRow("broken files") << "broken files" << "Repair Portal";
        QTest::newRow("proxy") << "proxy" << "Proxy";
        QTest::newRow("proxy password") << "proxy password" << "Proxy sign-in";
        QTest::newRow("socks") << "socks" << "Proxy";
        QTest::newRow("dark mode") << "dark mode" << "Theme";
        QTest::newRow("bigger text") << "font size" << "Interface size";
        QTest::newRow("title bar") << "title bar" << "Use Windows' own title bar";
        QTest::newRow("date format") << "date format" << "Dates and numbers the way Windows writes them";
        QTest::newRow("language") << "language" << "Language";
        QTest::newRow("fullscreen") << "fullscreen" << "Start the game";
        QTest::newRow("resolution") << "resolution" << "Window size";
        QTest::newRow("console") << "console" << "Show the game log";
        QTest::newRow("jvm args") << "jvm args" << "Java arguments";
        QTest::newRow("aikar flags") << "aikar" << "Steadier frames";
        QTest::newRow("wrapper") << "wrapper" << "Wrapper";
        QTest::newRow("env vars") << "environment variables" << "Variables set for the game";
        QTest::newRow("mods folder") << "mods folder" << "Mods folder";
        QTest::newRow("blocked mods") << "blocked mods" << "Look for them on Modrinth first";
        QTest::newRow("dependencies") << "dependencies" << "Install what a mod needs";
        QTest::newRow("modpack updates") << "modpack update" << "Look for modpack updates";
        QTest::newRow("timeout") << "timeout" << "Server timeout";
        QTest::newRow("parallel downloads") << "parallel downloads" << "Downloads at once";
        QTest::newRow("curseforge key") << "curseforge key" << "CurseForge API key";
        QTest::newRow("discord") << "discord" << "Show on Discord that I am playing";
        QTest::newRow("play time") << "play time" << "Keep track of play time";
        QTest::newRow("close launcher") << "close launcher" << "Close Portal when the game starts";
        QTest::newRow("json editor") << "json editor" << "Editor for component files";
        QTest::newRow("glfw") << "glfw" << "Use the system's GLFW";
        QTest::newRow("animations") << "animations" << "Reduce motion";
        QTest::newRow("classic ui") << "classic ui" << "UI style";
    }

    void findsWhatPeopleAskFor()
    {
        QFETCH(QString, query);
        QFETCH(QString, row);
        const QStringList hits = labelsFor(everyRow(), query);
        QVERIFY2(hits.contains(row), qPrintable(QStringLiteral("\"%1\" found: %2").arg(query, hits.join(QStringLiteral(" | ")))));
    }

    // What another system alone has is not found, and a sentence is found as this system says it.
    void findsWhatThisSystemHas()
    {
        const auto windows = everyRow(QStringLiteral("windows"));
        const auto mac = everyRow(QStringLiteral("osx"));
        const auto linuxRows = everyRow(QStringLiteral("linux"));
        const QString titleBar = QStringLiteral("Use Windows' own title bar");
        QVERIFY(labelsFor(windows, "title bar").contains(titleBar));
        QVERIFY(!labelsFor(mac, "title bar").contains(titleBar));
        QVERIFY(!labelsFor(linuxRows, "title bar").contains(titleBar));
        QVERIFY(!labelsFor(linuxRows, "mangohud").isEmpty());
        QVERIFY(labelsFor(windows, "mangohud").isEmpty());
        const QString shrink = QStringLiteral("Shrink resource packs before sharing");
        QVERIFY(labelsFor(windows, "shrink resource packs").contains(shrink));
        QVERIFY(!labelsFor(mac, "shrink resource packs").contains(shrink));
        QVERIFY(!labelsFor(linuxRows, "shrink resource packs").contains(shrink));
        const QString controller = QStringLiteral("Use a controller");
        const QStringList pad = { "SettingsPaneController.qml" };
        QVERIFY(labelsFor(everyRow("windows", pad), "gamepad").contains(controller));
        QVERIFY(labelsFor(everyRow("linux", pad), "gamepad").contains(controller));
        QVERIFY(!labelsFor(everyRow("osx", pad), "gamepad").contains(controller));
        QCOMPARE(labelsFor(windows, "date format"), QStringList{ "Dates and numbers the way Windows writes them" });
        QCOMPARE(labelsFor(linuxRows, "date format"), QStringList{ "Dates and numbers the way your system writes them" });
        for (const QList<Found>& rows : { mac, linuxRows }) {
            for (const Found& found : rows)
                QVERIFY2(!found.row.label.contains("Windows"), qPrintable(found.row.label));
        }
    }

    // Every setting in the table has a row that binds it, so nothing the table carries is
    // left without a place on the page.
    void everySettingHasARow()
    {
        QSet<QString> bound;
        for (const char* const system : { "windows", "osx", "linux" }) {
            for (const Found& found : everyRow(QString::fromLatin1(system))) {
                for (const QString& key : found.row.keys)
                    bound.insert(key);
            }
        }
        // Only the classic log window can close by itself, and the classic settings have it.
        bound.insert(QStringLiteral("consoleAutoClose"));
        for (const CatalogEntry& entry : launcherCatalog())
            QVERIFY2(bound.contains(QString::fromLatin1(entry.key)), entry.key);
    }

    // ---- The settings ported this round: read, write, check, reset

    void systemLocaleReadsAndWrites()
    {
        const CatalogEntry* entry = findEntry(launcherCatalog(), "systemLocale");
        QVERIFY(entry);
        QCOMPARE(QString::fromLatin1(entry->id), QStringLiteral("UseSystemLocale"));
        QCOMPARE(toPage(*entry, true).toBool(), true);
        QCOMPARE(toStored(*entry, false).toBool(), false);
        // Reset is the launcher's default put back through the same path.
        QCOMPARE(toStored(*entry, toPage(*entry, false)).toBool(), false);
    }

    void titleBarIsTheOtherWayRound()
    {
        const CatalogEntry* entry = findEntry(launcherCatalog(), "systemTitleBar");
        QVERIFY(entry);
        QCOMPARE(QString::fromLatin1(entry->id), QStringLiteral("ShellCustomTitleBar"));
        // The launcher keeps "Portal draws its own"; the row says "Windows draws it".
        QCOMPARE(toPage(*entry, true).toBool(), false);
        QCOMPARE(toStored(*entry, true).toBool(), false);
        QCOMPARE(toStored(*entry, toPage(*entry, true)).toBool(), true);
    }

    void uiStyleIsTheClassicWindowOrNot()
    {
        const CatalogEntry* entry = findEntry(launcherCatalog(), "uiStyle");
        QVERIFY(entry);
        QCOMPARE(QString::fromLatin1(entry->id), QStringLiteral("ClassicInterface"));
        QCOMPARE(toPage(*entry, false).toString(), QStringLiteral("portal"));
        QCOMPARE(toPage(*entry, true).toString(), QStringLiteral("prism"));
        QCOMPARE(toStored(*entry, "prism").toBool(), true);
        QCOMPARE(toStored(*entry, "portal").toBool(), false);
    }

    void modsFolderIsOneLine()
    {
        const CatalogEntry* entry = findEntry(launcherCatalog(), "modsDir");
        QVERIFY(entry);
        QCOMPARE(QString::fromLatin1(entry->id), QStringLiteral("CentralModsDir"));
        QCOMPARE(toStored(*entry, "  D:\\mods\n").toString(), QStringLiteral("D:\\mods"));
        QCOMPARE(toPage(*entry, "mods").toString(), QStringLiteral("mods"));
    }

    void logUploadAddressMustBeOne()
    {
        const CatalogEntry* entry = findEntry(launcherCatalog(), "logUploadUrl");
        QVERIFY(entry);
        QCOMPARE(toStored(*entry, "https://paste.example.org/api").toString(), QStringLiteral("https://paste.example.org/api"));
        QCOMPARE(toStored(*entry, "http://localhost:8080").toString(), QStringLiteral("http://localhost:8080"));
        // Kept as typed: the paste services add their own paths to it.
        QCOMPARE(toStored(*entry, " https://a.example/x ").toString(), QStringLiteral("https://a.example/x"));
        QVERIFY(!toStored(*entry, "paste.example.org").isValid());
        QVERIFY(!toStored(*entry, "ftp://paste.example.org").isValid());
        QVERIFY(!toStored(*entry, "https://two words").isValid());
        // Empty is the service's own address again.
        QCOMPARE(toStored(*entry, "").toString(), QString());
    }

    void microsoftIdMustBeOne()
    {
        const CatalogEntry* entry = findEntry(launcherCatalog(), "msaClientId");
        QVERIFY(entry);
        QCOMPARE(toStored(*entry, "1b2c3d4e-5f60-4a7b-8c9d-0e1f2a3b4c5d").toString(), QStringLiteral("1b2c3d4e-5f60-4a7b-8c9d-0e1f2a3b4c5d"));
        // Pasted in capitals, kept the way Microsoft writes it.
        QCOMPARE(toStored(*entry, " 1B2C3D4E-5F60-4A7B-8C9D-0E1F2A3B4C5D ").toString(), QStringLiteral("1b2c3d4e-5f60-4a7b-8c9d-0e1f2a3b4c5d"));
        QVERIFY(!toStored(*entry, "my-app").isValid());
        // Not version 4.
        QVERIFY(!toStored(*entry, "1b2c3d4e-5f60-3a7b-8c9d-0e1f2a3b4c5d").isValid());
        QCOMPARE(toStored(*entry, "").toString(), QString());
        QVERIFY(isClientId("1b2c3d4e-5f60-4a7b-8c9d-0e1f2a3b4c5d"));
        QVERIFY(isLink("https://x.example"));
    }

    void instanceCountsTowardTheTotal()
    {
        const CatalogEntry* entry = findEntry(instanceCatalog(), "countPlayTime");
        QVERIFY(entry);
        QCOMPARE(QString::fromLatin1(entry->id), QStringLiteral("CountGameTime"));
        // The instance's alone: nothing in the launcher stands behind it.
        QCOMPARE(QString::fromLatin1(entry->gate), QString());
        QCOMPARE(toPage(*entry, false).toBool(), false);
    }

    void updateIntervalStaysInRange()
    {
        QCOMPARE(intervalHours(86400), 24);
        QCOMPARE(intervalHours(3600), 1);
        QCOMPARE(intervalHours(60), 1);
        QCOMPARE(intervalHours(86400.0 * 30), 168);
        // Nothing stored yet reads as the updater's own day.
        QCOMPARE(intervalHours(0), 24);
        QCOMPARE(intervalSeconds(6), 21600.0);
        QCOMPARE(intervalSeconds(0), 3600.0);
        QCOMPARE(intervalSeconds(1000), 168 * 3600.0);
    }

    // ---- Paths that cannot work

    void drivesOfPaths()
    {
#ifdef Q_OS_WIN
        QCOMPARE(pathDrive("E:\\Games\\instances"), QStringLiteral("E:/"));
        QCOMPARE(pathDrive("e:/x"), QStringLiteral("E:/"));
        QCOMPARE(pathDrive("\\\\nas\\games\\mc"), QStringLiteral("//nas/games"));
#else
        // One tree from "/"; drive letters and shares are Windows ways of writing a path.
        QCOMPARE(pathDrive("/media/pat/Games/instances"), QStringLiteral("/"));
        QCOMPARE(pathDrive("E:\\Games\\instances"), QString());
#endif
        QCOMPARE(pathDrive("instances"), QString());
    }

    void foldersThatAreNotThere()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile file(dir.filePath("a file"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QCOMPARE(folderState(dir.path()), PathState::Fine);
        QCOMPARE(folderState(dir.filePath("gone")), PathState::Missing);
        QCOMPARE(folderState(dir.filePath("a file")), PathState::NotAFolder);
        // Inside the data folder the launcher makes what it needs.
        QCOMPARE(folderState("icons"), PathState::Fine);
        QCOMPARE(folderState(""), PathState::Fine);
#ifdef Q_OS_WIN
        // A drive letter that no PC hands out first.
        QString unused;
        for (char letter = 'Z'; letter > 'D'; letter--) {
            if (!QDir(QStringLiteral("%1:/").arg(QChar(letter))).exists()) {
                unused = QStringLiteral("%1:/Games/instances").arg(QChar(letter));
                break;
            }
        }
        if (!unused.isEmpty())
            QCOMPARE(folderState(unused), PathState::DriveGone);
#endif
    }

    void programsAndFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile file(dir.filePath("lib.dll"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QCOMPARE(fileState(dir.filePath("lib.dll")), PathState::Fine);
        QCOMPARE(fileState(dir.filePath("gone.dll")), PathState::Missing);
        QCOMPARE(fileState(dir.path()), PathState::NotAFile);
        QCOMPARE(programState(dir.filePath("gone.exe")), PathState::Missing);
        QCOMPARE(programState("surely-no-program-is-called-this"), PathState::Missing);
        QCOMPARE(programState(""), PathState::Fine);
#ifdef Q_OS_WIN
        QCOMPARE(programState("cmd"), PathState::Fine);
        QCOMPARE(programState(dir.filePath("lib.dll")), PathState::NotAProgram);
#endif
    }
};

QTEST_GUILESS_MAIN(SettingsFindTest)

#include "SettingsFind_test.moc"
