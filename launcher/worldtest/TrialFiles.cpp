// SPDX-License-Identifier: GPL-3.0-only
#include "TrialFiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "FileSystem.h"
#include "worldspace/Region.h"
#include "worldspace/WorldFiles.h"

namespace WorldTest {

namespace {

bool stopped(const std::atomic_bool* stop)
{
    return stop && stop->load(std::memory_order_relaxed);
}

bool isLink(const QFileInfo& info)
{
    return info.isSymLink() || info.isJunction();
}

// Goes through a folder without following anything. `skips` are paths from its top, lower case.
void walk(CopyPlan* plan, const QString& top, const QString& below, const QString& to, const QSet<QString>& skips, const std::atomic_bool* stop)
{
    const QString here = below.isEmpty() ? top : top + QLatin1Char('/') + below;
    plan->folders.append(below.isEmpty() ? to : to + QLatin1Char('/') + below);
    for (const QFileInfo& info : QDir(here).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        if (stopped(stop) || !plan->link.isEmpty())
            return;
        const QString path = below.isEmpty() ? info.fileName() : below + QLatin1Char('/') + info.fileName();
        if (skips.contains(path.toLower()))
            continue;
        if (isLink(info)) {
            plan->link = path;
            return;
        }
        if (info.isDir()) {
            walk(plan, top, path, to, skips, stop);
        } else if (info.isFile()) {
            plan->items.append({ info.filePath(), to + QLatin1Char('/') + path, info.size() });
            plan->bytes += info.size();
        }
    }
}

CopyPlan plan(const QString& from, const QString& to, const QSet<QString>& skips, const std::atomic_bool* stop)
{
    CopyPlan out;
    if (isLink(QFileInfo(from)))
        out.link = QFileInfo(from).fileName();
    else
        walk(&out, from, {}, to, skips, stop);
    out.whole = out.link.isEmpty() && !stopped(stop);
    return out;
}

bool copyOne(const CopyPlan::Item& item, bool sharing, QString* error)
{
    // Drives that can share the content of two files until one is changed do so: it is as good as a copy and takes no time.
    std::error_code failed;
    if (!sharing || item.size <= 0 || !FS::clone_file(item.from, item.to, failed)) {
        QFile::remove(item.to);
        QFile from(item.from);
        if (!from.copy(item.to)) {
            *error = from.errorString();
            return false;
        }
    }
    // Shared mods may not be written to, and the copy takes that over on some systems. This one is nobody else's.
    QFile::setPermissions(item.to, QFile::permissions(item.to) | QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

bool removeInside(const std::filesystem::path& folder)
{
    std::error_code failed;
    bool all = true;
    QList<std::filesystem::path> entries;
    for (auto it = std::filesystem::directory_iterator(folder, failed); !failed && it != std::filesystem::directory_iterator(); it.increment(failed))
        entries.append(it->path());
    for (const std::filesystem::path& path : std::as_const(entries)) {
        std::error_code why;
        // Of the thing itself: a link or a junction is none of its business where it leads.
        const bool folderItself = std::filesystem::symlink_status(path, why).type() == std::filesystem::file_type::directory;
        if (folderItself && !removeInside(path))
            all = false;
        if (!std::filesystem::remove(path, why) && why) {
            // Something the game marked as not to be written to.
            std::filesystem::permissions(path, std::filesystem::perms::owner_write, std::filesystem::perm_options::add | std::filesystem::perm_options::nofollow, why);
            if (!std::filesystem::remove(path, why) && why)
                all = false;
        }
    }
    return all && !failed;
}

}  // namespace

CopyPlan planWorld(const QString& world, const QString& to, const std::atomic_bool* stop)
{
    QSet<QString> skips{ QStringLiteral("session.lock") };
    for (const QString& path : WorldSpace::contentOf(world, stop).farView)
        skips.insert(path.toLower());
    return plan(world, to, skips, stop);
}

CopyPlan planGame(const QString& gameFolder, const QString& to, const std::atomic_bool* stop)
{
    static const QSet<QString> skips{
        // What the player made, which the copy has no use for
        QStringLiteral("saves"), QStringLiteral("screenshots"), QStringLiteral("backups"), QStringLiteral("simplebackups"), QStringLiteral("schematics"),
        QStringLiteral("replay_recordings"), QStringLiteral("replay_videos"), QStringLiteral("journeymap"), QStringLiteral("xaero"),
        QStringLiteral("xaerowaypoints"), QStringLiteral("xaeroworldmap"), QStringLiteral("voxelmap"), QStringLiteral("servers.dat"),
        // Looks, which say nothing about a world
        QStringLiteral("resourcepacks"), QStringLiteral("shaderpacks"), QStringLiteral("server-resource-packs"), QStringLiteral("downloads"),
        QStringLiteral("distant_horizons_server_data"), QStringLiteral(".bobby"),
        // What the game writes again
        QStringLiteral("logs"), QStringLiteral("crash-reports"), QStringLiteral(".fabric"), QStringLiteral(".quilt"), QStringLiteral(".mixin.out"),
        QStringLiteral(".cache"),
    };
    return plan(gameFolder, to, skips, stop);
}

CopyPlan planInstance(const QString& root, const QString& to, const std::atomic_bool* stop)
{
    CopyPlan out;
    out.whole = true;
    for (const char* name : { "mmc-pack.json", "instance.cfg" }) {
        const QFileInfo info(root + QLatin1Char('/') + QLatin1String(name));
        if (info.isFile()) {
            out.items.append({ info.filePath(), to + QLatin1Char('/') + info.fileName(), info.size() });
            out.bytes += info.size();
        }
    }
    for (const char* name : { "patches", "libraries", "jarmods" }) {
        const QString folder = root + QLatin1Char('/') + QLatin1String(name);
        if (QFileInfo(folder).isDir())
            out += plan(folder, to + QLatin1Char('/') + QLatin1String(name), {}, stop);
    }
    return out;
}

void operator+=(CopyPlan& to, const CopyPlan& more)
{
    to.items += more.items;
    to.folders += more.folders;
    to.bytes += more.bytes;
    if (to.link.isEmpty())
        to.link = more.link;
    to.whole = to.whole && more.whole;
}

bool copy(const CopyPlan& plan, const std::atomic_bool* stop, const std::function<void(qint64)>& told, QString* error)
{
    for (const QString& folder : plan.folders) {
        if (!QDir().mkpath(folder)) {
            *error = QCoreApplication::translate("WorldTest", "A folder for the copy could not be made.");
            return false;
        }
    }
    // Asked of each folder once: a world is on one drive, but thousands of files.
    QHash<QString, bool> shares;
    qint64 done = 0;
    for (const CopyPlan::Item& item : plan.items) {
        if (stopped(stop))
            return false;
        QString why;
        const QString folder = QFileInfo(item.from).path();
        auto sharing = shares.constFind(folder);
        if (sharing == shares.constEnd())
            sharing = shares.insert(folder, FS::canClone(folder, QFileInfo(item.to).path()));
        if (!copyOne(item, *sharing, &why)) {
            *error = QCoreApplication::translate("WorldTest", "%1 could not be copied: %2").arg(QFileInfo(item.from).fileName(), why);
            return false;
        }
        done += item.size;
        if (told)
            told(done);
    }
    return true;
}

QByteArray quietOptions(const QByteArray& options)
{
    const QList<QPair<QByteArray, QByteArray>> ours{ { "pauseOnLostFocus", "false" },    { "soundCategory_master", "0.0" }, { "fullscreen", "false" },
                                                     { "onboardAccessibility", "false" }, { "tutorialStep", "none" },        { "skipMultiplayerWarning", "true" },
                                                     { "narrator", "0" } };
    QByteArray out;
    for (const QByteArray& raw : options.split('\n')) {
        const QByteArray line = raw.trimmed();
        const QByteArray key = line.left(line.indexOf(':'));
        const bool replaced = std::any_of(ours.cbegin(), ours.cend(), [&key](const auto& one) { return one.first == key; });
        if (!line.isEmpty() && !replaced)
            out += line + '\n';
    }
    for (const auto& one : ours)
        out += one.first + ':' + one.second + '\n';
    return out;
}

bool removeCopy(const QString& folder, const QString& below)
{
    const QFileInfo info(folder);
    if (!info.exists() && !isLink(info))
        return true;
    if (isLink(info) || info.canonicalPath().isEmpty() || info.canonicalPath() != QFileInfo(below).canonicalFilePath())
        return false;
    const std::filesystem::path path = QFile(folder).filesystemFileName();
    std::error_code failed;
    return removeInside(path) && std::filesystem::remove(path, failed);
}

Heads headsOf(const QString& world)
{
    Heads out;
    const WorldSpace::Content content = WorldSpace::contentOf(world);
    const QDir top(world);
    for (const WorldSpace::Dimension& dimension : content.dimensions) {
        // What an upgrade moved away from is not what the game reads.
        if (dimension.leftBehind)
            continue;
        for (const WorldSpace::RegionFile& region : dimension.land) {
            QFile file(region.path);
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const auto head = WorldSpace::RegionHead::read(file);
            if (!head)
                continue;
            QList<quint32> saved(WorldSpace::CHUNKS, 0);
            for (qsizetype i = 0; i < saved.size(); i++) {
                const WorldSpace::RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
                // One without a time still is there.
                saved[i] = slot.there() ? std::max<quint32>(slot.saved, 1) : 0;
            }
            // By dimension and not by path: 26.1 moves the files when it opens an older world.
            out.insert(dimension.id + QLatin1Char('/') + QFileInfo(region.path).fileName(), saved);
        }
    }
    return out;
}

Changed changedSince(const Heads& before, const Heads& after)
{
    Changed out;
    for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
        const QList<quint32> now = after.value(it.key());
        for (qsizetype i = 0; i < it->size(); i++) {
            const quint32 then = it->at(i);
            if (then == 0)
                continue;
            const quint32 since = i < now.size() ? now.at(i) : 0;
            if (since == 0)
                out.vanished++;
            else if (since != then)
                out.saved++;
        }
    }
    return out;
}

}  // namespace WorldTest
