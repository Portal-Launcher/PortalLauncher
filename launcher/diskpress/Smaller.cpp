// SPDX-License-Identifier: GPL-3.0-only
#include "Smaller.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QSet>
#include <QStorageInfo>
#include <QThread>
#include <QThreadPool>

#include <algorithm>

#include "Press.h"
#include "portalsettings/DiskScan.h"
#include "worldspace/PackTighter.h"

namespace DiskPress {

namespace {

// What was written a moment ago may be written again.
constexpr int SETTLED_SECS = 10 * 60;
constexpr qint64 SPARE = 1024LL * 1024 * 1024;

struct File {
    QString path;
    qint64 size = 0;
    Way way = Way::Beside;
};

using Take = std::function<void(const QFileInfo&, const QString& below)>;
using Enter = std::function<bool(const QString& below)>;

// Never through a link: what is behind it belongs to somebody else.
void walk(const QString& folder, const QString& below, const std::atomic_bool& stop, const Enter& enter, const Take& take)
{
    for (const QFileInfo& info : QDir(folder).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (stop.load(std::memory_order_relaxed))
            return;
        if (info.isSymLink() || info.isJunction())
            continue;
        const QString name = below + info.fileName();
        if (!info.isDir())
            take(info, name);
        else if (!enter || enter(name + QLatin1Char('/')))
            walk(info.filePath(), name + QLatin1Char('/'), stop, enter, take);
    }
}

// "mods" for minecraft/mods/sodium.jar
QString partOf(const QString& below)
{
    return below.section(QLatin1Char('/'), 1, 1).toLower();
}

bool isContent(const QString& below)
{
    static const QSet<QString> parts{ QStringLiteral("mods"), QStringLiteral("coremods"), QStringLiteral("resourcepacks"), QStringLiteral("texturepacks"), QStringLiteral("shaderpacks"),
                                      QStringLiteral("datapacks") };
    return below.count(QLatin1Char('/')) >= 2 && parts.contains(partOf(below));
}

// Worlds go their own way, and backups are packed already.
bool isElsewhere(const QString& below)
{
    if (below == QLatin1String("backups/"))
        return true;
    if (below.count(QLatin1Char('/')) != 2)
        return false;
    const QString part = partOf(below);
    return part == QLatin1String("saves") || part.contains(QLatin1String("backup"));
}

// Written into all the time while the game runs. Windows would unpack the whole of it at every start.
bool isDatabase(const QString& name)
{
    static const QStringList ends{ QStringLiteral(".sqlite"), QStringLiteral(".sqlite-wal"), QStringLiteral(".sqlite-shm"), QStringLiteral(".db"), QStringLiteral(".db3"),
                                   QStringLiteral(".mv.db"),  QStringLiteral(".ldb"),        QStringLiteral(".sst"),        QStringLiteral(".mdb") };
    return std::any_of(ends.begin(), ends.end(), [&name](const QString& end) { return name.endsWith(end, Qt::CaseInsensitive); });
}

QStringList worldsOf(const Places& places)
{
    QStringList worlds;
    for (const Home& home : places.homes) {
        for (const QFileInfo& info : QDir(home.saves).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (!info.isSymLink() && !info.isJunction() && QFileInfo::exists(info.filePath() + QStringLiteral("/level.dat")))
                worlds.append(info.filePath());
        }
    }
    return worlds;
}

QList<File> landOf(const QString& world, const std::atomic_bool& stop)
{
    QList<File> files;
    walk(world, {}, stop, {}, [&files](const QFileInfo& info, const QString&) {
        if (info.fileName().endsWith(QLatin1String(".mca")))
            files.append({ info.filePath(), info.size() });
    });
    return files;
}

QList<File> filesOf(const Places& places, Kind kind, const std::atomic_bool& stop)
{
    QList<File> files;
    const auto whole = [&files, &stop](const QStringList& folders) {
        for (const QString& folder : folders)
            walk(folder, {}, stop, {}, [&files](const QFileInfo& info, const QString&) { files.append({ info.filePath(), info.size(), Way::InPlace }); });
    };
    switch (kind) {
        case Kind::Worlds:
            for (const QString& world : worldsOf(places))
                files.append(landOf(world, stop));
            return files;
        case Kind::Game:
            whole(places.game);
            return files;
        case Kind::Mods:
            whole(places.stores);
            break;
        case Kind::Instances:
            break;
    }
    for (const Home& home : places.homes) {
        walk(home.root, {}, stop, [](const QString& below) { return !isElsewhere(below); },
             [&files, kind](const QFileInfo& info, const QString& below) {
                 const QString name = info.fileName();
                 if (isContent(below) != (kind == Kind::Mods) || isDatabase(name) || name.endsWith(QLatin1String(".mca")))
                     return;
                 // A shared mod is one file with many names. It is counted and packed once, where it is stored.
                 if (kind == Kind::Mods) {
                     const auto identity = PortalSettings::identityOf(info.filePath());
                     if (!identity || identity->links > 1)
                         return;
                 }
                 files.append({ info.filePath(), info.size() });
             });
    }
    return files;
}

// Runs it for every file, a few at once when somebody waits. False from `what` ends it.
void each(const QList<File>& files, const Watch& watch, const std::function<bool(const File&)>& what)
{
    qint64 all = 0;
    for (const File& file : files)
        all += file.size + 4096;
    std::atomic<qsizetype> next{ 0 };
    std::atomic<qint64> done{ 0 };
    std::atomic_bool over{ false };
    QThreadPool pool;
    pool.setMaxThreadCount(watch.awaited ? std::clamp(QThread::idealThreadCount() / 2, 1, 4) : 1);
    pool.setThreadPriority(watch.awaited ? QThread::NormalPriority : QThread::LowestPriority);
    for (int i = 0; i < pool.maxThreadCount(); i++) {
        pool.start([&] {
            for (qsizetype at = next++; at < files.size() && !over && !watch.stop.load(std::memory_order_relaxed); at = next++) {
                const File& file = files.at(at);
                if (!what(file))
                    over = true;
                const qint64 now = done += file.size + 4096;
                if (watch.told)
                    watch.told(static_cast<double>(now) / static_cast<double>(all));
            }
        });
    }
    pool.waitForDone();
}

Run pressWorlds(const Places& places, const Watch& watch, Tried& tried)
{
    Run run;
    const QStringList worlds = worldsOf(places);
    QList<qint64> sizes;
    qint64 all = 1;
    for (const QString& world : worlds) {
        qint64 size = 0;
        for (const File& file : landOf(world, watch.stop))
            size += file.size;
        sizes.append(size);
        all += size;
    }
    qint64 before = 0;
    for (qsizetype i = 0; i < worlds.size() && !watch.stop.load(); i++) {
        const auto told = [&watch, before, all, size = sizes.at(i)](double part) {
            if (watch.told)
                watch.told((static_cast<double>(before) + part * static_cast<double>(size)) / static_cast<double>(all));
        };
        const auto packed = WorldSpace::packWorld(worlds.at(i), watch.stop, told, &tried);
        run.count += packed.files;
        run.saved += packed.saved;
        run.busy += packed.notNow + (packed.end == WorldSpace::Packed::End::WorldOpen ? 1 : 0);
        if (packed.end == WorldSpace::Packed::End::NoRoom) {
            run.noRoom = true;
            break;
        }
        before += sizes.at(i);
    }
    return run;
}

}  // namespace

Tally tallyOf(const Places& places, Kind kind, const std::atomic_bool& stop)
{
    Tally tally;
    for (const File& file : filesOf(places, kind, stop)) {
        if (stop.load(std::memory_order_relaxed))
            break;
        const qint64 were = plainSize(file.size);
        const qint64 are = std::min(were, takenBy(file.path));
        tally.were += were;
        tally.are += are;
        tally.files++;
        tally.pressed += are < were ? 1 : 0;
    }
    return tally;
}

Run press(const Places& places, Kind kind, const Watch& watch)
{
    Tried tried(places.notes);
    Run run;
    if (kind == Kind::Worlds) {
        run = pressWorlds(places, watch, tried);
    } else {
        QMutex lock;
        const QDateTime settled = QDateTime::currentDateTime().addSecs(-SETTLED_SECS);
        each(filesOf(places, kind, watch.stop), watch, [&](const File& file) {
            const QFileInfo info(file.path);
            if (isLeftover(info.fileName())) {
                QFile::remove(file.path);
                return true;
            }
            if (info.lastModified() > settled)
                return true;
            qint64 saved = 0;
            const End end = press(file.path, file.way, tried, &saved);
            const QMutexLocker locked(&lock);
            run.count += end == End::Done ? 1 : 0;
            run.saved += saved;
            run.busy += end == End::Busy ? 1 : 0;
            run.noRoom = run.noRoom || end == End::NoRoom;
            return !run.noRoom;
        });
    }
    tried.save();
    run.stopped = watch.stop.load();
    return run;
}

Run unpress(const Places& places, Kind kind, const Watch& watch)
{
    Run run;
    QMutex lock;
    const auto back = [&](const File& file) {
        if (!isPressed(file.path))
            return true;
        const qint64 more = plainSize(file.size) - takenBy(file.path);
        // To the last byte is no state to leave a drive in.
        if (QStorageInfo(QFileInfo(file.path).absolutePath()).bytesAvailable() < more + SPARE) {
            const QMutexLocker locked(&lock);
            run.noRoom = true;
            return false;
        }
        const bool done = unpress(file.path);
        const QMutexLocker locked(&lock);
        run.count += done ? 1 : 0;
        run.saved -= done ? more : 0;
        run.busy += done ? 0 : 1;
        return true;
    };
    if (kind == Kind::Worlds) {
        const QStringList worlds = worldsOf(places);
        for (qsizetype i = 0; i < worlds.size() && !watch.stop.load() && !run.noRoom; i++) {
            const WorldSpace::WorldHold hold(worlds.at(i));
            if (!hold.held()) {
                run.busy++;
                continue;
            }
            const auto told = [&watch, i, many = worlds.size()](double part) {
                if (watch.told)
                    watch.told((static_cast<double>(i) + part) / static_cast<double>(many));
            };
            each(landOf(worlds.at(i), watch.stop), { watch.stop, told, watch.awaited }, back);
        }
    } else {
        each(filesOf(places, kind, watch.stop), watch, back);
    }
    run.stopped = watch.stop.load();
    return run;
}

}  // namespace DiskPress
