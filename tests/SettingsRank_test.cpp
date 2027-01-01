// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>
#include <QTest>

#include <algorithm>

#include "portalsettings/SettingsRank.h"
#include "portalsettings/SettingsSearch.h"

using namespace PortalSettings;

namespace {

// The panes in the order the page lists them (SettingsSections.js).
const QStringList kPanes = { "SettingsPaneGeneral.qml",     "SettingsPaneAppearance.qml", "SettingsPaneShortcuts.qml", "SettingsPaneMinecraft.qml",
                             "SettingsPanePerformance.qml", "SettingsPaneMods.qml",       "SettingsPaneFolders.qml",   "SettingsPaneStorage.qml",
                             "SettingsPaneNetwork.qml",     "SettingsPanePortal.qml",     "SettingsPaneSync.qml",      "SettingsPanePrivacy.qml",
                             "SettingsPaneExperimental.qml", "SettingsPaneAbout.qml" };

struct Row {
    int pane = 0;
    int at = 0;
    SearchRow row;
};

const QList<Row>& everyRow()
{
    static const QList<Row> rows = [] {
        QList<Row> out;
        for (int p = 0; p < kPanes.size(); p++) {
            QFile file(QDir(QStringLiteral(SETTINGS_QML_DIR)).filePath(kPanes.at(p)));
            if (!file.open(QIODevice::ReadOnly))
                continue;
            int at = 0;
            for (const SearchRow& row : paneRows(QString::fromUtf8(file.readAll()), QStringLiteral("windows")))
                out.append({ p, at++, row });
        }
        return out;
    }();
    return rows;
}

double scoreOf(const SearchRow& row, const RankQuery& query)
{
    return rankScore({ row.answers, row.label, row.keywords + (row.advanced ? " advanced" : ""), row.group, row.description }, query);
}

// What the page shows first: the section with the best answer leads, and in it the best row.
// Ties keep the order the page is written in.
QList<Row> ranked(const QString& typed)
{
    const RankQuery query = rankQuery(typed);
    QList<QPair<double, Row>> hits;
    QHash<int, double> paneBest;
    for (const Row& one : everyRow()) {
        const double score = scoreOf(one.row, query);
        if (score <= 0)
            continue;
        hits.append({ score, one });
        paneBest[one.pane] = std::max(paneBest.value(one.pane), score);
    }
    std::stable_sort(hits.begin(), hits.end(), [&](const auto& a, const auto& b) {
        const double pa = paneBest.value(a.second.pane);
        const double pb = paneBest.value(b.second.pane);
        if (pa != pb)
            return pa > pb;
        if (a.second.pane != b.second.pane)
            return a.second.pane < b.second.pane;
        if (a.first != b.first)
            return a.first > b.first;
        return a.second.at < b.second.at;
    });
    QList<Row> out;
    for (const auto& hit : hits)
        out.append(hit.second);
    return out;
}

QString listed(const QList<Row>& rows)
{
    QStringList names;
    for (int i = 0; i < std::min<qsizetype>(5, rows.size()); i++)
        names.append(rows.at(i).row.label);
    return names.join(QStringLiteral(" | "));
}

RankFields fields(const char* label, const char* keywords = "", const char* description = "", const char* answers = "", const char* group = "")
{
    return { QString::fromLatin1(answers), QString::fromLatin1(label), QString::fromLatin1(keywords), QString::fromLatin1(group), QString::fromLatin1(description) };
}

}  // namespace

class SettingsRankTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- The rules, on rows made up for them

    void whereAWordIsFound()
    {
        const RankQuery q = rankQuery("proxy");
        const double answer = rankScore(fields("Network", "", "", "proxy"), q);
        const double label = rankScore(fields("Proxy server"), q);
        const double keyword = rankScore(fields("Connection", "proxy socks"), q);
        const double description = rankScore(fields("Connection", "", "Goes through a proxy."), q);
        QVERIFY(answer > label);
        QVERIFY(label > keyword);
        QVERIFY(keyword > description);
        QVERIFY(description > 0);
        QCOMPARE(rankScore(fields("Connection", "socks", "Direct."), q), 0.0);
    }

    void howAWordIsFound()
    {
        const RankQuery q = rankQuery("java");
        const double whole = rankScore(fields("Java arguments"), q);
        const double start = rankScore(fields("Javascript engine"), q);
        const double inside = rankScore(fields("Nojavahere"), q);
        QVERIFY(whole > start);
        QVERIFY(start > inside);
        // One letter wrong still finds it, under the word spelt right.
        const double typo = rankScore(fields("Memory for the game"), rankQuery("memroy"));
        QVERIFY(typo > 0);
        QVERIFY(typo < rankScore(fields("Memory for the game"), rankQuery("memory")));
        QVERIFY(rankScore(fields("Instance folders"), rankQuery("folers")) > 0);
        // Asked for as typed only, a slip finds nothing and a word spelt right scores the same as ever.
        QCOMPARE(rankScore(fields("Instance folders"), rankQuery("folers"), false), 0.0);
        QCOMPARE(rankScore(fields("Move picked-up files instead of copying them"), rankQuery("cozy"), false), 0.0);
        QCOMPARE(rankScore(fields("Instance folders"), rankQuery("folders"), false), rankScore(fields("Instance folders"), rankQuery("folders")));
        // Short words are not guessed at: "jav" is a start, "jvaa" is nothing.
        QVERIFY(rankScore(fields("Java"), rankQuery("jav")) > 0);
        QCOMPARE(rankScore(fields("Java"), rankQuery("xyz")), 0.0);
    }

    void togetherAndInOrder()
    {
        const RankQuery q = rankQuery("game window");
        const double inOrder = rankScore(fields("Game window size"), q);
        const double swapped = rankScore(fields("Window of the game screen"), q);
        const double spread = rankScore(fields("Game", "window"), q);
        QVERIFY(inOrder > swapped);
        QVERIFY(swapped > spread);
        // Every word has to be there somewhere.
        QCOMPARE(rankScore(fields("Game log"), q), 0.0);
    }

    void theWholeNameIsTheTightestAnswer()
    {
        const RankQuery q = rankQuery("proxy");
        QVERIFY(rankScore(fields("Proxy"), q) > rankScore(fields("Proxy server"), q));
    }

    void littleWordsCarryNoWeight()
    {
        QCOMPARE(rankQuery("where are my instances").words, QStringList{ "instance" });
        QCOMPARE(rankQuery("how do i change the memory").words, QStringList{ "memory" });
        QCOMPARE(rankQuery("turn off animations").words, QStringList{ "motion" });
        // A search made only of little words still looks for them.
        QCOMPARE(rankQuery("off").words, QStringList{ "off" });
        QVERIFY(rankQuery("   ").isEmpty());
    }

    void formsMeet()
    {
        QCOMPARE(plainWord("instances"), plainWord("instance"));
        QCOMPARE(plainWord("colour"), plainWord("color"));
        QCOMPARE(plainWord("colours"), plainWord("color"));
        QCOMPARE(plainWord("libraries"), plainWord("library"));
        QCOMPARE(plainWord("caches"), plainWord("cache"));
        QCOMPARE(plainWord("downloading"), plainWord("download"));
        QCOMPARE(plainWord("optimise"), plainWord("optimize"));
        QCOMPARE(plainWord("centre"), plainWord("center"));
        QCOMPARE(plainWord("launcher"), plainWord("portal"));
        QCOMPARE(plainWord("RAM"), plainWord("memory"));
        QCOMPARE(plainWords("Sign out"), plainWords("log out"));
        QCOMPARE(plainWords("title bar"), plainWords("titlebar"));
        // Not every "our" is British.
        QCOMPARE(plainWord("your"), QStringLiteral("your"));
    }

    void lettersOff()
    {
        QCOMPARE(editDistance("memory", "memory"), 0);
        QCOMPARE(editDistance("memroy", "memory"), 1);
        QCOMPARE(editDistance("folers", "folders"), 1);
        QCOMPARE(editDistance("kitten", "sitting"), 3);
        QCOMPARE(editDistance("", "abc"), 3);
    }

    // ---- What people type, and the row that has to come first

    void answersComeFirst_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("first");
        const QList<QPair<const char*, const char*>> table = {
            { "where are my instances", "Instance folders" },
            { "change memory", "Memory for the game" },
            { "java path", "Use this Java instead" },
            { "dark mode", "Theme" },
            { "turn off animations", "Reduce motion" },
            { "proxy", "Proxy" },
            { "close launcher when game starts", "Close Portal when the game starts" },
            { "update channel", "Early versions" },
            { "sign out", "Signed-in accounts" },
            { "delete cache", "Clear every cache" },
            { "shared mods folder", "Mods folder" },
            { "language", "Language" },
            { "accent colour", "Accent color" },
            { "window title bar", "Use Windows' own title bar" },
            { "more ram", "Memory for the game" },
            { "how do i give minecraft more memory", "Memory for the game" },
            { "memroy", "Memory for the game" },
            { "folers", "Instance folders" },
            { "instances folder", "Instance folders" },
            { "change java", "Use this Java instead" },
            { "java folder", "Java folder" },
            { "skins folder", "Skins folder" },
            { "beta updates", "Early versions" },
            { "early versions", "Early versions" },
            { "check for updates", "Check for updates" },
            { "auto update", "Update automatically" },
            { "update automatically", "Update automatically" },
            { "roll back portal", "Choose another version" },
            { "fix portal", "Repair Portal" },
            { "jvm args", "Java arguments" },
            { "garbage collector", "Garbage collector" },
            { "fullscreen", "Start the game" },
            { "game resolution", "Window size" },
            { "console", "Show the game log" },
            { "discord", "Show on Discord that I am playing" },
            { "play time", "Keep track of play time" },
            { "double click", "Double-clicking an instance" },
            { "zoom", "Interface size" },
            { "reduce motion", "Reduce motion" },
            { "offline account", "Add an offline account" },
            { "curseforge key", "CurseForge API key" },
            { "timeout", "Server timeout" },
            { "downloads at once", "Downloads at once" },
            { "modpack updates", "Look for modpack updates" },
            { "dependencies", "Install what a mod needs" },
            { "environment variables", "Variables set for the game" },
            { "wrapper command", "Wrapper" },
            { "glfw", "Use the system's GLFW" },
            { "metadata server", "Version metadata server" },
            { "user agent", "User agent" },
            { "colour", "Accent color" },
            { "light theme", "Theme" },
            { "where is the mods folder", "Mods folder" },
            { "proxy password", "Proxy sign-in" },
            // Rows whose labels are worked out, or were made by a Repeater, are found by their names too.
            { "clear version lists", "Version lists" },
            { "old crash reports", "Old logs and crash reports" },
            { "clear downloaded modpack files", "Downloaded packs and pictures" },
            { "portal disk space", "Disk space Portal uses" },
            { "instances not played", "Instances not played for months" },
            { "duplicate mods", "Shared mods" },
            { "keyboard shortcuts", "Keyboard shortcuts" },
            { "release notes", "What's new" },
            { "report a bug", "Website, help, Discord and bug reports" },
        };
        for (const auto& [query, first] : table)
            QTest::newRow(query) << QString::fromLatin1(query) << QString::fromLatin1(first);
    }

    void answersComeFirst()
    {
        QFETCH(QString, query);
        QFETCH(QString, first);
        const QList<Row> rows = ranked(query);
        QVERIFY2(!rows.isEmpty(), qPrintable(QStringLiteral("\"%1\" found nothing").arg(query)));
        QVERIFY2(rows.first().row.label == first, qPrintable(QStringLiteral("\"%1\": %2").arg(query, listed(rows))));
    }

    // ---- What the index reads out of the panes

    // A name in the palette or the nearest offer is shown as it was read. A label worked out with a
    // number in it ("%1 files") must not come out as the words around the gap ("files").
    void everyNameReadsWhole()
    {
        static const QRegularExpression gap(QStringLiteral("%\\d"));
        // A mark with nothing before it, where a number was taken out ("packed into ." or "( )"); ".json" is a word.
        static const QRegularExpression loose(QStringLiteral("\\s[.,;:)](\\s|$)|\\(\\s|\\s{2}|^[.,;:]"));
        QStringList bad;
        for (const Row& one : everyRow()) {
            const SearchRow& r = one.row;
            const QString where = kPanes.at(one.pane) + QStringLiteral(": ");
            const bool oneShortWord = !r.label.contains(QLatin1Char(' ')) && r.label.size() < 4;
            if (r.label.isEmpty() || r.label.contains(gap) || r.label.at(0).isLower() || loose.match(r.label).hasMatch() || oneShortWord)
                bad.append(where + QStringLiteral("label \"%1\"").arg(r.label));
            if (r.description.contains(gap) || loose.match(r.description).hasMatch() || (!r.description.isEmpty() && r.description.at(0).isLower()))
                bad.append(where + QStringLiteral("\"%1\" has the description \"%2\"").arg(r.label, r.description));
        }
        QVERIFY2(bad.isEmpty(), qPrintable(bad.join(QLatin1Char('\n'))));
    }

    // Every row written in a pane is found by a search, the ones a Repeater makes included.
    void everyRowIsIndexed()
    {
        static const QRegularExpression rowStart(QStringLiteral("^\\s*(SettingRow|Settings\\w*Row|InstanceSettingRow)\\s*\\{"), QRegularExpression::MultilineOption);
        QStringList missing;
        for (int p = 0; p < kPanes.size(); p++) {
            QFile file(QDir(QStringLiteral(SETTINGS_QML_DIR)).filePath(kPanes.at(p)));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QString source = QString::fromUtf8(file.readAll());
            qsizetype written = 0;
            for (auto it = rowStart.globalMatch(source); it.hasNext();) {
                // A line of a list (Storage's instances, the backups of each world) is one of those, not a setting.
                if (const QString kind = it.next().captured(1); kind != QLatin1String("SettingsStorageRow") && kind != QLatin1String("SettingsSpaceRow"))
                    written++;
            }
            // The index here is Windows' own: a row that only another system has is not in it (paneRows).
            static const QRegularExpression elsewhere(QStringLiteral("^\\s*present\\s*:\\s*(Qt\\.platform\\.os === \"(?!windows)|.*// only on (?!.*windows))"),
                                                      QRegularExpression::MultilineOption);
            for (auto it = elsewhere.globalMatch(source); it.hasNext(); it.next())
                written--;
            const auto indexed = std::count_if(everyRow().begin(), everyRow().end(), [p](const Row& one) { return one.pane == p; });
            if (indexed != written)
                missing.append(QStringLiteral("%1: %2 rows written, %3 indexed").arg(kPanes.at(p)).arg(written).arg(indexed));
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char('\n'))));
    }

    // ---- Fast enough to run for every row on every letter

    void everyRowInUnderAFrame()
    {
        const QList<Row>& rows = everyRow();
        QVERIFY(rows.size() > 100);
        // Warm, as the page is after the first search: the rows' words are read once.
        for (const Row& one : rows)
            scoreOf(one.row, rankQuery("memory"));
        QElapsedTimer clock;
        clock.start();
        constexpr int kRounds = 20;
        for (int i = 0; i < kRounds; i++) {
            const RankQuery query = rankQuery(i % 2 ? "close launcher when game starts" : "memroy");
            for (const Row& one : rows)
                scoreOf(one.row, query);
        }
        const double perSearchMs = clock.nsecsElapsed() / 1e6 / kRounds;
        qInfo("%d rows ranked in %.3f ms", int(rows.size()), perSearchMs);
#ifdef QT_NO_DEBUG
        QVERIFY2(perSearchMs < 2.0, qPrintable(QString::number(perSearchMs)));
#else
        // An unoptimized build is several times slower than what people run: the Release builds check the budget
        QSKIP("the 2 ms budget is checked in optimized builds");
#endif
    }
};

QTEST_GUILESS_MAIN(SettingsRankTest)

#include "SettingsRank_test.moc"
