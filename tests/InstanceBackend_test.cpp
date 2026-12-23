// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <algorithm>
#include <random>

#include "minecraft/ServersDat.h"
#include "modplatform/ModIndex.h"

#include "ui/pages/instance/ServerPingTask.h"

#include "ui/shell/InstanceContent.h"
#include "ui/shell/InstanceHealth.h"
#include "ui/shell/InstanceLog.h"
#include "ui/shell/InstanceScreenshots.h"
#include "ui/shell/InstanceServers.h"
#include "ui/shell/InstanceSettings.h"
#include "ui/shell/InstanceWorlds.h"
#include "ui/shell/ShellBin.h"

using Portal::InstanceContent;
using Portal::InstanceContentView;
using Portal::InstanceHealth;
using Portal::InstanceLog;
using Portal::InstanceScreenshots;
using Portal::InstanceServers;
using Portal::InstanceSettings;
using Portal::InstanceWorlds;
using Portal::ServerEntry;

namespace {

using Entry = InstanceContentView::Entry;

Entry mod(const QString& name, const QString& author = {}, bool enabled = true, bool update = false, double size = 0, double added = 0,
          const QString& group = {})
{
    Entry e;
    e.name = name;
    e.author = author;
    e.fileName = name.toLower().replace(' ', '-') + QStringLiteral(".jar");
    e.group = group;
    e.enabled = enabled;
    e.hasUpdate = update;
    e.size = size;
    e.added = added;
    return e;
}

bool put(const QString& path, const QByteArray& bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QStringList names(const QList<Entry>& entries, const InstanceContentView::Result& result)
{
    QStringList out;
    for (int i : result.order)
        out.append(entries.at(i).name);
    return out;
}

// What the model does with a plan, on plain lists: the rows that go, the rows that stay in their new order, the new rows.
QList<quintptr> applyPlan(QList<quintptr> shown, const QList<quintptr>& wanted)
{
    const auto steps = InstanceContentView::plan(shown, wanted);
    for (int position : steps.removals)
        shown.removeAt(position);
    QList<quintptr> ordered;
    for (int position : steps.kept)
        ordered.append(shown.at(position));
    shown = ordered;
    for (int position : steps.inserts)
        shown.insert(position, wanted.at(position));
    return shown;
}

}  // namespace

class InstanceBackendTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- the content list: filter, search, sort ----

    void filtersByState()
    {
        const QList<Entry> entries = { mod("Sodium"), mod("Iris", {}, false), mod("Jade", {}, true, true), mod("Lithium", {}, false, true) };
        InstanceContentView::Query query;

        auto result = InstanceContentView::arrange(entries, query);
        QCOMPARE(names(entries, result), (QStringList{ "Iris", "Jade", "Lithium", "Sodium" }));
        QCOMPARE(result.all, 4);
        QCOMPARE(result.enabled, 2);
        QCOMPARE(result.disabled, 2);
        QCOMPARE(result.updates, 2);

        query.filter = QStringLiteral("enabled");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Jade", "Sodium" }));
        query.filter = QStringLiteral("disabled");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Iris", "Lithium" }));
        query.filter = QStringLiteral("updates");
        result = InstanceContentView::arrange(entries, query);
        QCOMPARE(names(entries, result), (QStringList{ "Jade", "Lithium" }));
        // The counts say what each filter would show, whichever one is on.
        QCOMPARE(result.all, 4);
        QCOMPARE(result.enabled, 2);
    }

    void searchLooksAtNameAuthorFileAndGroup()
    {
        const QList<Entry> entries = { mod("Sodium", "jellysquid3", true, false, 0, 0, "Performance"), mod("Create", "simibubi", true, false, 0, 0, "Tech"),
                                       mod("Create Deco", "Talonos", true, false, 0, 0, "Tech") };
        InstanceContentView::Query query;

        query.search = QStringLiteral("create");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Create", "Create Deco" }));
        query.search = QStringLiteral("JELLY");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Sodium" }));
        query.search = QStringLiteral("sodium.jar");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Sodium" }));
        query.search = QStringLiteral("tech");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)).size(), 2);
        // Every word has to be found, in any order.
        query.search = QStringLiteral("deco create");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Create Deco" }));
        query.search = QStringLiteral("create nothing");
        QVERIFY(InstanceContentView::arrange(entries, query).order.isEmpty());
        // A search narrows the rows, not the counts the filter chips show.
        QCOMPARE(InstanceContentView::arrange(entries, query).all, 3);
    }

    void sortsNamesTheWayPeopleDo()
    {
        const QList<Entry> entries = { mod("Mod 10"), mod("mod 2"), mod("Alpha"), mod("zeta"), mod("Mod 1") };
        InstanceContentView::Query query;
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Alpha", "Mod 1", "mod 2", "Mod 10", "zeta" }));
    }

    void numbersInNamesCountAsNumbers()
    {
        using V = InstanceContentView;
        QCOMPARE(V::naturalCompare(QStringLiteral("Mod 2"), QStringLiteral("Mod 10")), -1);
        QCOMPARE(V::naturalCompare(QStringLiteral("Mod 10"), QStringLiteral("Mod 2")), 1);
        QCOMPARE(V::naturalCompare(QStringLiteral("Mod 02"), QStringLiteral("Mod 2")), 0);
        QCOMPARE(V::naturalCompare(QStringLiteral("Mod 007"), QStringLiteral("Mod 8")), -1);
        QCOMPARE(V::naturalCompare(QStringLiteral("create"), QStringLiteral("Create")), 0);
        QCOMPARE(V::naturalCompare(QStringLiteral("Create"), QStringLiteral("Create Deco")), -1);
        QCOMPARE(V::naturalCompare(QString(), QStringLiteral("a")), -1);
        QCOMPARE(V::naturalCompare(QStringLiteral("v1.20.1"), QStringLiteral("v1.9")), 1);
        QCOMPARE(V::naturalCompare(QStringLiteral("Mod 0"), QStringLiteral("Mod 1")), -1);
    }

    void sortsByAddedSizeAuthorAndGroup()
    {
        const QList<Entry> entries = { mod("B", "zed", true, false, 300, 10, "Tools"), mod("A", {}, true, false, 100, 30), mod("C", "amy", true, false, 200, 20, "Art"),
                                       mod("D", "amy", true, false, 200, 5) };
        InstanceContentView::Query query;

        query.sort = QStringLiteral("added");  // newest first
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "A", "C", "B", "D" }));
        query.sort = QStringLiteral("size");  // biggest first
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "B", "C", "D", "A" }));
        query.sort = QStringLiteral("author");  // no author goes last, ties by name
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "C", "D", "B", "A" }));
        query.sort = QStringLiteral("group");
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "C", "B", "A", "D" }));
    }

    void sortsAThousandRows()
    {
        QList<Entry> entries;
        for (int i = 0; i < 1000; i++)
            entries.append(mod(QStringLiteral("Mod %1").arg((i * 7919) % 1000), QStringLiteral("author%1").arg(i % 17), i % 9 != 0, i % 40 == 0));
        InstanceContentView::Query query;
        const auto result = InstanceContentView::arrange(entries, query);
        QCOMPARE(result.order.size(), 1000);
        QCOMPARE(entries.at(result.order.first()).name, QStringLiteral("Mod 0"));
        QCOMPARE(entries.at(result.order.last()).name, QStringLiteral("Mod 999"));
        QCOMPARE(result.updates, 25);
    }

    // ---- the model's moves: rows that stay keep their place in the list ----

    void planKeepsRowsThatStay()
    {
        const QList<quintptr> shown = { 1, 2, 3, 4, 5 };
        // Nothing changed.
        auto steps = InstanceContentView::plan(shown, shown);
        QVERIFY(steps.removals.isEmpty());
        QVERIFY(steps.inserts.isEmpty());
        QCOMPARE(applyPlan(shown, shown), shown);

        // A filter that cuts 2 and 4.
        steps = InstanceContentView::plan(shown, { 1, 3, 5 });
        QCOMPARE(steps.removals, (QList<int>{ 3, 1 }));  // from the back
        QVERIFY(steps.inserts.isEmpty());
        QCOMPARE(applyPlan(shown, { 1, 3, 5 }), (QList<quintptr>{ 1, 3, 5 }));

        // Clearing the filter brings them back in their places.
        QCOMPARE(applyPlan({ 1, 3, 5 }, shown), shown);
        steps = InstanceContentView::plan({ 1, 3, 5 }, shown);
        QCOMPARE(steps.inserts, (QList<int>{ 1, 3 }));

        // A sort that only reorders.
        QCOMPARE(applyPlan(shown, { 5, 4, 3, 2, 1 }), (QList<quintptr>{ 5, 4, 3, 2, 1 }));
        QVERIFY(InstanceContentView::plan(shown, { 5, 4, 3, 2, 1 }).removals.isEmpty());

        // Everything at once: some go, some move, some are new.
        QCOMPARE(applyPlan(shown, { 9, 5, 1, 8, 3 }), (QList<quintptr>{ 9, 5, 1, 8, 3 }));
        QCOMPARE(applyPlan(shown, {}), (QList<quintptr>{}));
        QCOMPARE(applyPlan({}, shown), shown);
    }

    void planWorksOnAnyShuffle()
    {
        // Whatever the two lists are, applying the plan gives the wanted one.
        quint32 state = 12345;
        auto next = [&state](int bound) {
            state = state * 1664525u + 1013904223u;
            return static_cast<int>((state >> 8) % static_cast<quint32>(bound));
        };
        for (int round = 0; round < 200; round++) {
            QList<quintptr> pool;
            for (int i = 1; i <= 40; i++)
                pool.append(static_cast<quintptr>(i));
            std::shuffle(pool.begin(), pool.end(), std::mt19937(static_cast<unsigned>(round)));
            QList<quintptr> shown = pool.mid(0, next(40));
            std::shuffle(pool.begin(), pool.end(), std::mt19937(static_cast<unsigned>(round + 1000)));
            const QList<quintptr> wanted = pool.mid(0, next(40));
            QCOMPARE(applyPlan(shown, wanted), wanted);
        }
    }

    // ---- what the launcher can tell about a mod ----

    void wrongLoaderIsNamed()
    {
        const QSet<ModLoaderType> fabric{ ModLoaderType::Fabric };
        const QSet<ModLoaderType> neo{ ModLoaderType::NeoForge };
        const QSet<ModLoaderType> forgeOrNeo{ ModLoaderType::Forge, ModLoaderType::NeoForge };
        // Nothing said, nothing wrong.
        QVERIFY(InstanceContent::loaderMismatch({}, neo).isEmpty());
        QVERIFY(InstanceContent::loaderMismatch(fabric, {}).isEmpty());
        QVERIFY(InstanceContent::loaderMismatch(neo, neo).isEmpty());
        QVERIFY(InstanceContent::loaderMismatch(forgeOrNeo, neo).isEmpty());
        const QString wrong = InstanceContent::loaderMismatch(fabric, neo);
        QVERIFY(wrong.contains(QStringLiteral("Fabric")));
        QVERIFY(wrong.contains(QStringLiteral("NeoForge")));
        // A data pack names no loader to be wrong about.
        QVERIFY(InstanceContent::loaderMismatch({ ModLoaderType::DataPack }, neo).isEmpty());
    }

    void quiltTakesFabricMods()
    {
        const QSet<ModLoaderType> quilt = InstanceContent::supportedLoaders(QStringLiteral("Quilt"), QStringLiteral("1.21.1"));
        QVERIFY(quilt.contains(ModLoaderType::Fabric));
        QVERIFY(quilt.contains(ModLoaderType::Quilt));
        QVERIFY(!quilt.contains(ModLoaderType::Forge));
        QVERIFY(InstanceContent::supportedLoaders(QStringLiteral("Vanilla"), QStringLiteral("1.21.1")).isEmpty());
        // NeoForge on 1.20.1 still runs Forge mods.
        QVERIFY(InstanceContent::supportedLoaders(QStringLiteral("NeoForge"), QStringLiteral("1.20.1")).contains(ModLoaderType::Forge));
        QVERIFY(!InstanceContent::supportedLoaders(QStringLiteral("NeoForge"), QStringLiteral("1.21.1")).contains(ModLoaderType::Forge));
    }

    // ---- the log ----

    void logLevelsFollowStackTraces()
    {
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("[12:00:00] [main/INFO]: Loading"), 0), 0);
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("[12:00:00] [Render thread/WARN]: Missing sound"), 0), 1);
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("[12:00:00] [Render thread/ERROR]: Failed"), 0), 2);
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("[12:00:00] [Render thread/FATAL]: Crash"), 1), 2);
        // The lines of a stack trace belong to the line above them.
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("\tat net.minecraft.Foo.bar(Foo.java:12)"), 2), 2);
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("Caused by: java.lang.IllegalStateException: x"), 2), 2);
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("\tat net.minecraft.Foo.bar(Foo.java:12)"), 0), 0);
        // A plain line ends it.
        QCOMPARE(InstanceLog::levelOf(QStringLiteral("[12:00:01] [main/INFO]: Stopping!"), 2), 0);
    }

    void crashStartsAtTheLastBlockOfErrors()
    {
        QStringList lines = { "a", "b", "ERROR one", "trace", "info", "ERROR two", "trace", "trace", "Process exited with code -1" };
        QList<int> levels = { 0, 0, 2, 2, 0, 2, 2, 2, 0 };
        QCOMPARE(InstanceLog::crashStart(levels, lines), 5);
        QCOMPARE(InstanceLog::crashStart({ 0, 0, 0 }, { "a", "b", "c" }), -1);
        QCOMPARE(InstanceLog::crashStart({ 0, 0, 0, 0 }, { "a", "---- Minecraft Crash Report ----", "c", "d" }), 1);
    }

    void aLogThatIsLostIsExplainedInPlainWords()
    {
        const QVariantMap said = InstanceHealth::explain(QStringLiteral("[12:00:09] [Server thread/ERROR]: Encountered an unexpected exception\n"
                                                                        "java.lang.OutOfMemoryError: Java heap space\n"),
                                                         QString(), {});
        QVERIFY(said.value("cause").toString().contains(QStringLiteral("memory"), Qt::CaseInsensitive));
        QVERIFY(!said.value("trigger").toString().isEmpty());

        // A report with a description and nothing the analyzer knows still says something true.
        const QVariantMap generic = InstanceHealth::explain(QString(), QStringLiteral("---- Minecraft Crash Report ----\nDescription: Ticking entity\n"), {});
        QVERIFY(generic.value("cause").toString().contains(QStringLiteral("Ticking entity")));

        QVERIFY(InstanceHealth::explain(QStringLiteral("[12:00:00] [main/INFO]: all fine\n"), QString(), {}).isEmpty());
    }

    // ---- settings, screenshots, worlds ----

    void memoryAdviceStaysInsideTheMachine()
    {
        QCOMPARE(InstanceSettings::recommendedFor(0, 16384), 2048);
        QCOMPARE(InstanceSettings::recommendedFor(40, 16384), 4096);
        QCOMPARE(InstanceSettings::recommendedFor(200, 16384), 8192);
        QCOMPARE(InstanceSettings::recommendedFor(1000, 16384), 8192);  // never past half of 16 GB
        QCOMPARE(InstanceSettings::recommendedFor(1000, 32768), 10240);
        QCOMPARE(InstanceSettings::recommendedFor(1000, 4096), 2048);   // and never below the floor
        QCOMPARE(InstanceSettings::ceilingFor(16384), 12288);           // three quarters
        QCOMPARE(InstanceSettings::ceilingFor(2048), 2048);
    }

    void screenshotNamesGiveTheTime()
    {
        const double fallback = 42;
        const double taken = InstanceScreenshots::takenFromName(QStringLiteral("2026-10-02_14.31.52.png"), fallback);
        const QDateTime when = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(taken));
        QCOMPARE(when.date(), QDate(2026, 10, 2));
        QCOMPARE(when.time(), QTime(14, 31, 52));
        QCOMPARE(InstanceScreenshots::takenFromName(QStringLiteral("tinsley.apexmc.co_25565.png"), fallback), fallback);
        QCOMPARE(InstanceScreenshots::takenFromName(QStringLiteral("2026-13-45_99.99.99.png"), fallback), fallback);
    }

    void deletedScreenshotsComeBackTogether()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // Not every PC has a recycle bin, and the ones that do are not for tests.
        Portal::Bin::setStandIn(dir.filePath("bin"));
        const QString root = dir.filePath("one");
        const QString game = root + "/minecraft";
        const QStringList files{ "2026-10-02_14.31.52.png", "2026-10-02_14.31.53.png", "sub/2026-10-02_14.31.54.png" };
        for (const QString& name : files)
            QVERIFY(put(game + "/screenshots/" + name, name.toUtf8()));
        QVERIFY(put(dir.filePath("two/minecraft/screenshots/2026-10-03_10.00.00.png"), "other"));
        InstanceScreenshots shots;
        QList<int> tokens;
        QList<int> counts;
        QStringList refused;
        connect(&shots, &InstanceScreenshots::removed, this, [&](const QString&, int count, int token) {
            counts.append(count);
            tokens.append(token);
        });
        connect(&shots, &InstanceScreenshots::refused, this, [&](const QStringList& ids) { refused = ids; });
        shots.look(root, game);
        QTRY_COMPARE(shots.all().size(), 3);
        // Newest first, and each goes by where it is.
        QCOMPARE(shots.all().first().toMap().value("shotId").toString(), files.at(2));
        shots.favorite({ files.at(0) }, true);

        // Asked twice, as an impatient key does.
        shots.remove({ files.at(0), files.at(2), "../../elsewhere.png" });
        shots.remove({ files.at(0) });
        // Out of the list at once, whatever the bin takes.
        QCOMPARE(shots.all().size(), 1);
        QTRY_COMPARE(counts, QList<int>{ 2 });
        QVERIFY(!QFileInfo::exists(game + "/screenshots/" + files.at(0)));
        QVERIFY(tokens.at(0) > 0);
        QVERIFY(shots.favorites().isEmpty());
        shots.remove({ files.at(1) });
        QTRY_COMPARE(tokens.size(), 2);

        // The first two, although another was deleted after them.
        QVERIFY(shots.undoRemove(tokens.at(0)));
        QVERIFY(QFileInfo::exists(game + "/screenshots/" + files.at(0)));
        QVERIFY(QFileInfo::exists(game + "/screenshots/" + files.at(2)));
        QVERIFY(!QFileInfo::exists(game + "/screenshots/" + files.at(1)));
        QVERIFY(shots.favorites().contains(files.at(0)));
        QVERIFY(!shots.undoRemove(tokens.at(0)));  // once each
        QVERIFY(shots.undoRemove(tokens.at(1)));
        QTRY_COMPARE(shots.all().size(), 3);
        QFile second(game + "/screenshots/" + files.at(1));
        QVERIFY(second.open(QIODevice::ReadOnly));
        QCOMPARE(second.readAll(), files.at(1).toUtf8());
        second.close();

        // Undone from another instance: the picture and its star go back to their own.
        shots.remove({ files.at(0) });
        QTRY_COMPARE(tokens.size(), 3);
        shots.look(dir.filePath("two"), dir.filePath("two/minecraft"));
        QTRY_COMPARE(shots.all().size(), 1);
        QVERIFY(shots.undoRemove(tokens.at(2)));
        QVERIFY(shots.favorites().isEmpty());
        shots.look(root, game);
        QTRY_COMPARE(shots.all().size(), 3);
        QVERIFY(shots.favorites().contains(files.at(0)));

        // No bin: they stay, and the page asks.
        Portal::Bin::setRefusing(true);
        shots.remove({ files.at(1), files.at(2) });
        QCOMPARE(shots.all().size(), 1);
        QTRY_COMPARE(refused.size(), 2);
        QCOMPARE(shots.all().size(), 3);
        QCOMPARE(shots.all().first().toMap().value("shotId").toString(), files.at(2));
        QVERIFY(QFileInfo::exists(game + "/screenshots/" + files.at(1)));
        Portal::Bin::setRefusing(false);
        shots.removeForGood({ files.at(1) });
        QCOMPARE(shots.all().size(), 2);
        QCOMPARE(tokens.last(), 0);
        Portal::Bin::setStandIn({});
    }

    void aServerComesBackToItsPlace()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        {
            ServersDat::File file(path);
            file.read();
            file.servers = { { "One", "one.example.net" }, { "Two", "two.example.net" }, { "Three", "three.example.net" } };
            ServersDat::Entry typed{ "Minecraft Server", "typed.example.net" };
            typed.hidden = true;
            file.servers.append(typed);
            QCOMPARE(file.write(), QString());
        }
        const auto kept = [&path] {
            QStringList out;
            for (const ServersDat::Entry& entry : ServersDat::read(path))
                out.append(entry.name + (entry.hidden ? "*" : ""));
            return out;
        };
        InstanceServers servers;
        servers.look(dir.path());
        QCOMPARE(servers.names().value("two.example.net"), QString("Two"));
        const auto row = [&servers](int at) { return servers.all().at(at).value<ServerEntry*>(); };
        QCOMPARE(servers.all().size(), 3);
        const int two = servers.remove(row(1));
        const int three = servers.remove(row(1));
        QVERIFY(two > 0 && three > 0);
        QCOMPARE(kept(), (QStringList{ "One", "Minecraft Server*" }));
        // The last one first, as Undo does.
        QVERIFY(servers.putBack(three));
        QVERIFY(servers.putBack(two));
        QVERIFY(!servers.putBack(two));
        QCOMPARE(kept(), (QStringList{ "One", "Two", "Three", "Minecraft Server*" }));
        servers.move(row(0), 2);
        QCOMPARE(kept(), (QStringList{ "Two", "Three", "One", "Minecraft Server*" }));
        // Another list is no place for it.
        const int again = servers.remove(row(0));
        servers.look(dir.filePath("elsewhere"));
        QVERIFY(!servers.putBack(again));
    }

    void aDeletedInstanceGetsNoServerBack()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        const QString game = dir.filePath("game");
        QVERIFY(QDir().mkpath(root) && QDir().mkpath(game));
        {
            ServersDat::File file(game + "/servers.dat");
            file.read();
            file.servers = { { "One", "one.example.net" } };
            QCOMPARE(file.write(), QString());
        }
        InstanceServers servers;
        servers.look(game, root);
        QCOMPARE(servers.all().size(), 1);
        const int token = servers.remove(servers.all().first().value<ServerEntry*>());
        QVERIFY(token > 0);
        QVERIFY(QDir(root).removeRecursively());
        QVERIFY(!servers.putBack(token));
        QVERIFY(servers.all().isEmpty());
        QVERIFY(ServersDat::read(game + "/servers.dat").isEmpty());
        // Its own Undo brought it back, and then this one works as well.
        QVERIFY(QDir().mkpath(root));
        QVERIFY(servers.putBack(token));
        QCOMPARE(ServersDat::read(game + "/servers.dat").size(), 1);
    }

    void aServerThatWasNotSavedIsNotShown()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        const QString game = root + "/minecraft";
        QVERIFY(QDir().mkpath(game));
        {
            ServersDat::File file(game + "/servers.dat");
            file.read();
            file.servers = { { "One", "one.example.net" } };
            QCOMPARE(file.write(), QString());
        }
        InstanceServers servers;
        servers.look(game, root);
        QCOMPARE(servers.all().size(), 1);
        auto* one = servers.all().first().value<ServerEntry*>();
        // Nothing can be written there any more.
        QVERIFY(QDir(root).removeRecursively());
        QVERIFY(!servers.add("Two", "two.example.net"));
        QCOMPARE(servers.all().size(), 1);
        QVERIFY(!servers.edit(one, "Other", "other.example.net"));
        QCOMPARE(one->name(), QString("One"));
        QCOMPARE(one->address(), QString("one.example.net"));
    }

    void onlyNamesOfPlayersCount()
    {
        const auto player = [](const QString& name, const QString& id = "8667ba71-b85a-4004-af54-457a9734eed7") { return QJsonObject{ { "name", name }, { "id", id } }; };
        const QJsonArray sample{ player("Steve"), player("Vote for us!"), player(QString::fromUtf8("\xc2\xa7" "aRules")), player("Anonymous", "00000000-0000-0000-0000-000000000000"), player("Alex_2"), player("Steve") };
        QCOMPARE(ServerPingTask::sampleOf({ { "players", QJsonObject{ { "sample", sample } } } }), (QStringList{ "Steve", "Alex_2" }));
        QVERIFY(ServerPingTask::sampleOf({}).isEmpty());
        QJsonArray crowd;
        for (int i = 0; i < 100; i++)
            crowd.append(player(QStringLiteral("Player%1").arg(i)));
        QCOMPARE(ServerPingTask::sampleOf({ { "players", QJsonObject{ { "sample", crowd } } } }).size(), 12);
    }

    void aGameThatClosedSaysWhereItsPicturesAre()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        const QString game = root + "/minecraft";
        const auto put = [](const QString& path, const QByteArray& data) {
            QFile file(path);
            return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QVERIFY(put(game + "/screenshots/2026-10-02_14.31.52.png", "x"));
        const QByteArray log =
            "[14:30:00] [Render thread/INFO]: Connecting to play.example.net, 25565\n"
            "[14:30:05] [Render thread/INFO]: [CHAT] Welcome\n"
            "[14:31:52] [Render thread/INFO]: [CHAT] Saved screenshot as 2026-10-02_14.31.52.png\n";
        QVERIFY(put(game + "/logs/latest.log", log));
        InstanceScreenshots::afterGame(root, game);
        QTRY_VERIFY(QFile::exists(root + "/" + Shots::Book::kFile));
        // The next game has written over the log, and the picture still knows.
        QVERIFY(put(game + "/logs/latest.log", "[15:00:00] [Render thread/INFO]: Hello\n"));
        Shots::Book book(root);
        book.load();
        QCOMPARE(book.kept("2026-10-02_14.31.52.png").place.name, QString("play.example.net"));
        // A deleted instance does not come back for it.
        QVERIFY(QDir(root).removeRecursively());
        InstanceScreenshots::afterGame(root, game);
        QTest::qWait(200);
        QVERIFY(!QDir(root).exists());
    }

    void aScreenshotKnowsItsServer()
    {
        QTemporaryDir dir;
        const QString game = dir.filePath("minecraft");
        QVERIFY(QDir().mkpath(game + "/screenshots"));
        QVERIFY(QDir().mkpath(game + "/logs"));
        QFile shot(game + "/screenshots/2026-10-02_14.31.52.png");
        QVERIFY(shot.open(QIODevice::WriteOnly));
        shot.close();
        QFile log(game + "/logs/latest.log");
        QVERIFY(log.open(QIODevice::WriteOnly));
        QVERIFY(log.write("[14:30:00] [Render thread/INFO]: Connecting to play.example.net, 25565\n"
                          "[14:30:05] [Render thread/INFO]: [CHAT] Welcome\n"
                          "[14:31:52] [Render thread/INFO]: [CHAT] Saved screenshot as 2026-10-02_14.31.52.png\n") > 0);
        log.close();
        InstanceScreenshots shots;
        shots.look(dir.path(), game);
        QTRY_COMPARE(shots.places().size(), 1);
        const QVariantMap place = shots.places().first().toMap();
        QCOMPARE(place.value("key").toString(), InstanceScreenshots::serverKey("Play.Example.net:25565"));
        QVERIFY(InstanceScreenshots::serverKey("play.example.net:25570") != InstanceScreenshots::serverKey("play.example.net"));
        QCOMPARE(place.value("count").toInt(), 1);
        QCOMPARE(place.value("name").toString(), QString("play.example.net"));
        shots.setServerNames({ { InstanceScreenshots::serverKey("play.example.net"), "Friday build night" } });
        QCOMPARE(shots.places().first().toMap().value("name").toString(), QString("Friday build night"));
        QCOMPARE(shots.count(), 1);

        // Another look at the folder that finds the same says nothing; one more picture does.
        QSignalSpy told(&shots, &InstanceScreenshots::allChanged);
        shots.setServerNames({ { InstanceScreenshots::serverKey("play.example.net"), "Friday build night" } });
        QFile note(game + "/screenshots/note.txt");
        QVERIFY(note.open(QIODevice::WriteOnly));
        note.close();
        QTest::qWait(1200);
        QCOMPARE(told.count(), 0);
        QVERIFY(QFile::copy(shot.fileName(), game + "/screenshots/2026-10-02_14.40.00.png"));
        QTRY_COMPARE(shots.count(), 2);
    }

    void backupsRememberWhyTheyExist()
    {
        QCOMPARE(InstanceWorlds::reasonOf(QStringLiteral("2026-10-02-143152.zip")), QStringLiteral("launch"));
        const QString manual = InstanceWorlds::tagged(QStringLiteral("2026-10-02-143152.zip"), QStringLiteral("manual"));
        QCOMPARE(manual, QStringLiteral("2026-10-02-143152-manual.zip"));
        QCOMPARE(InstanceWorlds::reasonOf(manual), QStringLiteral("manual"));
        QCOMPARE(InstanceWorlds::reasonOf(InstanceWorlds::tagged(QStringLiteral("x.zip"), QStringLiteral("deleted"))), QStringLiteral("deleted"));
        QCOMPARE(InstanceWorlds::reasonOf(InstanceWorlds::tagged(QStringLiteral("x.zip"), QStringLiteral("restore"))), QStringLiteral("restore"));
    }

    void aServerIconThatChangesGetsANewPicture()
    {
        ServerEntry entry(QStringLiteral("s1"), nullptr);
        ServerEntry::Stored stored;
        stored.name = QStringLiteral("Homestead");
        stored.address = QStringLiteral("play.example.net");
        stored.icon = QByteArray("first icon").toBase64().toStdString();
        entry.setStored(stored);
        const QUrl first = entry.icon();
        entry.setStored(stored);
        QCOMPARE(entry.icon(), first);
        stored.icon = QByteArray("second icon").toBase64().toStdString();
        entry.setStored(stored);
        QVERIFY(entry.icon() != first);
    }
};

QTEST_GUILESS_MAIN(InstanceBackendTest)

#include "InstanceBackend_test.moc"
