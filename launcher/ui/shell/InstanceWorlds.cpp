// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceWorlds.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrentRun>

#include <io/stream_reader.h>
#include <tag_primitive.h>
#include <tag_string.h>
#include <sstream>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "GZip.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellBin.h"
#include "ShellNotice.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/World.h"
#include "minecraft/WorldBackup.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

struct Found {
    QString folder;
    WorldEntry::Facts facts;
};

std::optional<int> byteOf(const nbt::tag_compound& data, const char* key)
{
    try {
        if (data.has_key(key))
            return static_cast<int>(data.at(key).as<nbt::tag_byte>().get());
    } catch (...) {
    }
    return std::nullopt;
}

// Difficulty, hardcore and cheats are not in the launcher's own World class.
void readLevel(const QString& levelDat, WorldEntry::Facts& facts)
{
    QFile file(levelDat);
    QByteArray plain;
    if (!file.open(QIODevice::ReadOnly) || !GZip::unzip(file.readAll(), plain))
        return;
    try {
        std::istringstream stream(std::string(plain.constData(), static_cast<size_t>(plain.size())));
        auto pair = nbt::io::read_compound(stream);
        if (!pair.second || !pair.second->has_key("Data"))
            return;
        const auto& data = pair.second->at("Data").as<nbt::tag_compound>();
        static const char* levels[] = { "peaceful", "easy", "normal", "hard" };
        if (const auto difficulty = byteOf(data, "Difficulty"); difficulty && *difficulty >= 0 && *difficulty < 4)
            facts.difficulty = QString::fromLatin1(levels[*difficulty]);
        if (byteOf(data, "hardcore").value_or(0) != 0)
            facts.gameMode = QStringLiteral("hardcore");
        facts.cheats = byteOf(data, "allowCommands").value_or(0) != 0;
    } catch (...) {
    }
}

double folderSize(const QString& dir)
{
    qint64 total = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return static_cast<double>(total);
}

QVariantList backupsOf(const QString& root, const QString& folder)
{
    QVariantList out;
    for (const QFileInfo& zip : WorldBackup::listBackups(root, folder)) {
        out.append(QVariantMap{ { "backupId", zip.fileName() },
                                { "when", static_cast<double>(zip.lastModified().toMSecsSinceEpoch()) },
                                { "size", static_cast<double>(zip.size()) },
                                { "reason", InstanceWorlds::reasonOf(zip.fileName()) } });
    }
    return out;
}

// Runs on a worker thread.
QList<Found> scanSaves(const QString& saves, const QString& root)
{
    QList<Found> out;
    const QDir dir(saves);
    for (const QFileInfo& entry : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
        World world(entry);
        if (!world.isValid())
            continue;
        // The name, mode and last played time are read from level.dat here, not by the constructor.
        world.loadMetadata();
        Found found;
        found.folder = entry.fileName();
        WorldEntry::Facts& facts = found.facts;
        facts.name = world.name().isEmpty() ? entry.fileName() : world.name();
        const QString icon = QDir(entry.absoluteFilePath()).filePath(QStringLiteral("icon.png"));
        if (QFile::exists(icon))
            facts.icon = ContentImageProvider::fileUrl(icon);
        switch (world.gameType().type) {
            case GameType::Creative:
                facts.gameMode = QStringLiteral("creative");
                break;
            case GameType::Adventure:
                facts.gameMode = QStringLiteral("adventure");
                break;
            case GameType::Spectator:
                facts.gameMode = QStringLiteral("spectator");
                break;
            default:
                break;
        }
        readLevel(QDir(entry.absoluteFilePath()).filePath(QStringLiteral("level.dat")), facts);
        facts.lastPlayed = static_cast<double>(world.lastPlayed().toMSecsSinceEpoch());
        facts.size = folderSize(entry.absoluteFilePath());
        facts.backups = backupsOf(root, entry.fileName());
        out.append(found);
    }
    std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.facts.lastPlayed > b.facts.lastPlayed; });
    return out;
}

// Worlds that have backups but no folder any more: deleted from the instance, still restorable.
QList<Found> scanDeleted(const QString& saves, const QString& root)
{
    QList<Found> out;
    const QDir backups(WorldBackup::backupsRoot(root));
    for (const QString& folder : backups.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (QFileInfo::exists(QDir(saves).filePath(folder)))
            continue;
        Found found;
        found.folder = folder;
        found.facts.name = folder;
        found.facts.backups = backupsOf(root, folder);
        if (found.facts.backups.isEmpty())
            continue;
        found.facts.lastPlayed = found.facts.backups.first().toMap().value(QStringLiteral("when")).toDouble();
        out.append(found);
    }
    return out;
}

QString uniqueName(const QDir& dir, const QString& base)
{
    QString name = base;
    for (int n = 2; dir.exists(name); n++)
        name = QStringLiteral("%1 (%2)").arg(base).arg(n);
    return name;
}

}  // namespace

void WorldEntry::assign(const Facts& facts)
{
    m_f = facts;
    emit changed();
}

void WorldEntry::setBusy(const QString& what)
{
    if (m_busy == what)
        return;
    m_busy = what;
    emit busyChanged();
}

void WorldEntry::setBackups(const QVariantList& backups)
{
    m_f.backups = backups;
    emit changed();
}

QString InstanceWorlds::reasonOf(const QString& fileName)
{
    for (const QString& reason : { QStringLiteral("manual"), QStringLiteral("deleted"), QStringLiteral("restore"), QStringLiteral("update") }) {
        if (fileName.endsWith(QLatin1Char('-') + reason + QLatin1String(".zip")))
            return reason;
    }
    // A plain timestamp is what the launcher writes before a launch.
    return QStringLiteral("launch");
}

QString InstanceWorlds::tagged(const QString& fileName, const QString& reason)
{
    QString base = fileName;
    if (base.endsWith(QLatin1String(".zip")))
        base.chop(4);
    return base + QLatin1Char('-') + reason + QLatin1String(".zip");
}

InstanceWorlds::InstanceWorlds(QObject* parent) : QObject(parent), m_watcher(this)
{
    // A world being saved touches its folder many times; read the list once afterwards.
    m_timer.setSingleShot(true);
    m_timer.setInterval(400);
    connect(&m_timer, &QTimer::timeout, this, &InstanceWorlds::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_timer.start(); });
}

InstanceWorlds::~InstanceWorlds() = default;

QObject* InstanceWorlds::instance() const
{
    return m_item;
}

QString InstanceWorlds::savesDir() const
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    return inst ? inst->worldDir() : QString();
}

QString InstanceWorlds::rootDir() const
{
    return m_item && m_item->instance() ? m_item->instance()->instanceRoot() : QString();
}

void InstanceWorlds::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    m_item = item;
    qDeleteAll(findChildren<WorldEntry*>(QString(), Qt::FindDirectChildrenOnly));
    m_all.clear();
    m_removed.clear();
    m_inBin.clear();
    emit instanceChanged();
    emit allChanged();
    if (m_item && !savesDir().isEmpty()) {
        QDir().mkpath(savesDir());
        m_watcher.addPath(savesDir());
        reload();
    }
}

void InstanceWorlds::reload()
{
    if (!m_item)
        return;
    const int generation = ++m_generation;
    const QString saves = savesDir();
    const QString root = rootDir();
    QPointer<InstanceWorlds> self(this);
    (void)QtConcurrent::run([self, saves, root, generation] {
        const QList<Found> worlds = scanSaves(saves, root);
        const QList<Found> gone = scanDeleted(saves, root);
        QMetaObject::invokeMethod(
            qApp,
            [self, worlds, gone, generation] {
                if (!self || generation != self->m_generation)
                    return;
                QList<QPair<QString, WorldEntry::Facts>> a;
                QList<QPair<QString, WorldEntry::Facts>> b;
                for (const Found& f : worlds)
                    a.append({ f.folder, f.facts });
                for (const Found& f : gone)
                    b.append({ f.folder, f.facts });
                self->apply(a, b);
            },
            Qt::QueuedConnection);
    });
}

// Keeps the entry objects the page already holds, so a card does not blink when the folder changes.
void InstanceWorlds::apply(const QList<QPair<QString, WorldEntry::Facts>>& worlds, const QList<QPair<QString, WorldEntry::Facts>>& gone)
{
    // An entry keeps its object when it moves between the two lists, so a card or an undo that holds it stays valid.
    QHash<QString, WorldEntry*> existing;
    for (const QVariant& value : std::as_const(m_all))
        existing.insert(value.value<WorldEntry*>()->folder(), value.value<WorldEntry*>());
    for (const QVariant& value : std::as_const(m_removed))
        existing.insert(value.value<WorldEntry*>()->folder(), value.value<WorldEntry*>());

    auto make = [this, &existing](const QString& folder, const WorldEntry::Facts& facts) {
        WorldEntry* entry = existing.take(folder);
        if (!entry)
            entry = new WorldEntry(folder, this);
        entry->assign(facts);
        return QVariant::fromValue(entry);
    };
    QVariantList nextAll;
    QVariantList nextGone;
    for (const auto& pair : worlds)
        nextAll.append(make(pair.first, pair.second));
    for (const auto& pair : gone)
        nextGone.append(make(pair.first, pair.second));
    // Entries a card may still be showing go after the page has dropped them.
    for (WorldEntry* leftover : std::as_const(existing))
        leftover->deleteLater();
    m_all = nextAll;
    m_removed = nextGone;
    emit allChanged();
}

WorldEntry* InstanceWorlds::entryFor(QObject* object) const
{
    return qobject_cast<WorldEntry*>(object);
}

void InstanceWorlds::play(QObject* world)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item || !m_item->library())
        return;
    m_item->library()->launch(m_item, QVariantMap{ { "world", entry->folder() } });
}

QString InstanceWorlds::plainReason(const QString& error)
{
    // A full path does not fit a message and gets cut off mid word; the last part of it says enough.
    // Folder names have spaces in them, so a path runs until a colon, a quote, a bracket or a comma,
    // or the words " to " and " because " that join two halves of a message.
    static const QRegularExpression path(QStringLiteral("([A-Za-z]:)?[\\\\/][^\"'\\n:(),]*[\\\\/][^\"'\\n:(),]*"));
    QString out = error;
    QRegularExpressionMatch match;
    qsizetype from = 0;
    while ((match = path.match(out, from)).hasMatch()) {
        QString whole = match.captured(0);
        for (const QLatin1String joint : { QLatin1String(" to "), QLatin1String(" because ") }) {
            if (const qsizetype at = whole.indexOf(joint); at > 0)
                whole.truncate(at);
        }
        // The sentence's own full stop and spaces stay where they are.
        while (whole.endsWith(QLatin1Char('.')) || whole.endsWith(QLatin1Char(' ')))
            whole.chop(1);
        QString last = whole;
        while (last.endsWith(QLatin1Char('/')) || last.endsWith(QLatin1Char('\\')))
            last.chop(1);
        last = last.mid(std::max(last.lastIndexOf(QLatin1Char('/')), last.lastIndexOf(QLatin1Char('\\'))) + 1);
        out.replace(match.capturedStart(0), whole.size(), last);
        from = match.capturedStart(0) + std::max<qsizetype>(1, last.size());
    }
    return out.trimmed();
}

// Runs `job` on a worker thread with the world marked busy; `job` returns an error text or nothing.
// `after` is for success only: a failure says what failed (`failed`) and why, and nothing else.
void InstanceWorlds::work(WorldEntry* world, const QString& what, const QString& failed, std::function<QString()> job, std::function<void()> after)
{
    if (!world || !world->busy().isEmpty())
        return;
    world->setBusy(what);
    QPointer<InstanceWorlds> self(this);
    QPointer<WorldEntry> entry(world);
    // Copying a world cannot be stopped half way without leaving half a world, so it is waited for.
    QString ledger;
    Activity* activity = Activity::current();
    if (activity && (what == QLatin1String("backup") || what == QLatin1String("restore") || what == QLatin1String("copy"))) {
        const QString title = what == QLatin1String("backup")    ? tr("Backing up %1").arg(world->name())
                              : what == QLatin1String("restore") ? tr("Restoring %1").arg(world->name())
                                                                 : tr("Copying %1").arg(world->name());
        ledger = activity->add(QStringLiteral("world"), title, m_item ? m_item->instanceId() : QString(), {});
    }
    (void)QtConcurrent::run([self, entry, job, after, failed, ledger] {
        const QString error = job();
        QMetaObject::invokeMethod(
            qApp,
            [self, entry, error, after, failed, ledger] {
                if (entry)
                    entry->setBusy(QString());
                if (Activity* activity = Activity::current(); activity && !ledger.isEmpty()) {
                    if (error.isEmpty())
                        activity->succeed(ledger);
                    else
                        activity->fail(ledger, plainReason(error));
                }
                if (!error.isEmpty())
                    say(QStringLiteral("error"), failed, plainReason(error));
                else if (after)
                    after();
                if (self)
                    self->reload();
            },
            Qt::QueuedConnection);
    });
}

QString InstanceWorlds::backUpAs(const QString& root, const QString& worldDir, const QString& reason, int keep)
{
    const QString folder = QFileInfo(worldDir).fileName();
    QStringList before;
    for (const QFileInfo& zip : WorldBackup::listBackups(root, folder))
        before.append(zip.fileName());
    QString error;
    // Counted with the ones already there: a backup somebody asked for is never the one pruned.
    if (!WorldBackup::backupOneWorld(root, worldDir, std::max(keep, static_cast<int>(before.size()) + 1), &error))
        return error.isEmpty() ? tr("The backup could not be written.") : error;
    for (const QFileInfo& zip : WorldBackup::listBackups(root, folder)) {
        if (!before.contains(zip.fileName())) {
            QFile::rename(zip.absoluteFilePath(), zip.absoluteDir().filePath(tagged(zip.fileName(), reason)));
            break;
        }
    }
    return {};
}

void InstanceWorlds::backUp(QObject* world)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item)
        return;
    const QString root = rootDir();
    const QString dir = QDir(savesDir()).filePath(entry->folder());
    const QString name = entry->name();
    const int keep = m_item->instance()->settings()->get(QStringLiteral("WorldBackupKeep")).toInt();
    work(
        entry, QStringLiteral("backup"), tr("%1 was not backed up").arg(name),
        [root, dir, keep] { return InstanceWorlds::backUpAs(root, dir, QStringLiteral("manual"), keep); },
        [name] { say(QStringLiteral("success"), tr("Backed up %1").arg(name)); });
}

void InstanceWorlds::restore(QObject* world, const QString& backupId)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item)
        return;
    if (m_item->running() || m_item->launching()) {
        say(QStringLiteral("warning"), tr("Close the game first"), tr("A world cannot be replaced while Minecraft has it open."));
        return;
    }
    const QString root = rootDir();
    const QString saves = savesDir();
    const QString folder = entry->folder();
    const QString name = entry->name();
    const QString zip = QDir(WorldBackup::backupsRoot(root)).filePath(folder + QLatin1Char('/') + backupId);
    work(
        entry, QStringLiteral("restore"), tr("%1 was not restored").arg(name),
        [root, saves, folder, zip] {
            QStringList before;
            for (const QFileInfo& file : WorldBackup::listBackups(root, folder))
                before.append(file.fileName());
            QString error;
            if (!WorldBackup::restoreBackup(root, saves, folder, zip, &error))
                return error.isEmpty() ? InstanceWorlds::tr("The backup could not be restored.") : error;
            // restoreBackup keeps the world as it was first; say so in its name.
            for (const QFileInfo& file : WorldBackup::listBackups(root, folder)) {
                if (!before.contains(file.fileName())) {
                    QFile::rename(file.absoluteFilePath(), file.absoluteDir().filePath(InstanceWorlds::tagged(file.fileName(), QStringLiteral("restore"))));
                    break;
                }
            }
            return QString();
        },
        [name] { say(QStringLiteral("success"), tr("Restored %1").arg(name), tr("The world as it was before is kept as a new backup.")); });
}

void InstanceWorlds::copyTo(QObject* world, QObject* target)
{
    WorldEntry* entry = entryFor(world);
    auto* other = qobject_cast<InstanceItem*>(target);
    auto* otherInstance = other ? dynamic_cast<MinecraftInstance*>(other->instance()) : nullptr;
    if (!entry || !otherInstance)
        return;
    const QString from = QDir(savesDir()).filePath(entry->folder());
    const QString targetSaves = otherInstance->worldDir();
    const QString folder = entry->folder();
    const QString name = entry->name();
    const QString targetName = other->name();
    QPointer<InstanceItem> otherItem(other);
    work(
        entry, QStringLiteral("copy"), tr("%1 was not copied to %2").arg(name, targetName),
        [from, targetSaves, folder] {
            QDir().mkpath(targetSaves);
            const QString to = QDir(targetSaves).filePath(uniqueName(QDir(targetSaves), folder));
            FS::copy copier(from, to);
            copier.followSymlinks(false).copyDirectories(true);
            if (!copier())
                return InstanceWorlds::tr("The world could not be copied completely.");
            return QString();
        },
        [name, targetName] { say(QStringLiteral("success"), tr("Copied %1").arg(name), tr("It is now in %1 as well.").arg(targetName)); });
}

void InstanceWorlds::openFolder(QObject* world)
{
    if (WorldEntry* entry = entryFor(world))
        DesktopServices::openPath(QDir(savesDir()).filePath(entry->folder()));
}

void InstanceWorlds::importWorld()
{
    if (!m_item)
        return;
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run has no one to pick a file.
    if (UiDriver::requested())
        return;
#endif
    const QString instanceId = m_item->instanceId();
    const QString file = QFileDialog::getOpenFileName(nullptr, tr("Choose a world"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                      tr("Worlds (*.zip)"));
    // The dialog runs its own loop; the page may show another instance by now.
    if (file.isEmpty() || !m_item || m_item->instanceId() != instanceId)
        return;
    importFrom({ file });
}

void InstanceWorlds::importFrom(const QVariantList& files)
{
    if (!m_item || savesDir().isEmpty())
        return;
    QStringList paths;
    for (const QVariant& file : files) {
        const QUrl url = file.toUrl();
        const QString path = url.isLocalFile() ? url.toLocalFile() : file.toString();
        if (!path.isEmpty())
            paths.append(path);
    }
    if (paths.isEmpty())
        return;
    const QString saves = savesDir();
    m_importing++;
    emit importingChanged();
    QPointer<InstanceWorlds> self(this);
    // Reading a zip and unpacking it takes a while for a big world.
    (void)QtConcurrent::run([self, paths, saves] {
        QStringList done;
        QStringList refused;
        for (const QString& path : paths) {
            World world{ QFileInfo(path) };
            // The name and where the world sits inside a zip are only known once it has been read.
            world.loadMetadata();
            if (!world.isValid()) {
                refused.append(QFileInfo(path).fileName());
                continue;
            }
            // What install() answers is not to be trusted for a zip, so the saves folder is asked instead:
            // a world came in when there is a folder with a level.dat that was not there before.
            auto worldsIn = [&saves] {
                QSet<QString> names;
                for (const QString& name : QDir(saves).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    if (QFile::exists(QDir(saves).filePath(name + QStringLiteral("/level.dat"))))
                        names.insert(name);
                }
                return names;
            };
            const QSet<QString> before = worldsIn();
            world.install(saves);
            if (worldsIn() != before)
                done.append(world.name().isEmpty() ? QFileInfo(path).completeBaseName() : world.name());
            else
                refused.append(QFileInfo(path).fileName());
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, done, refused] {
                if (!self)
                    return;
                self->m_importing--;
                emit self->importingChanged();
                if (!done.isEmpty()) {
                    self->reload();
                    say(QStringLiteral("success"), done.size() == 1 ? tr("Imported %1").arg(done.first()) : tr("Imported %1 worlds").arg(done.size()));
                }
                if (!refused.isEmpty())
                    say(QStringLiteral("error"),
                        refused.size() == 1 ? tr("%1 is not a world").arg(refused.first()) : tr("%1 files are not worlds").arg(refused.size()),
                        tr("A world is a folder with a level.dat in it, or a .zip of one."));
            },
            Qt::QueuedConnection);
    });
}

void InstanceWorlds::remove(QObject* world)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item)
        return;
    if (m_item->running() || m_item->launching()) {
        say(QStringLiteral("warning"), tr("Close the game first"), tr("A world cannot be deleted while Minecraft has it open."));
        return;
    }
    const QString root = rootDir();
    const QString dir = QDir(savesDir()).filePath(entry->folder());
    const QString folder = entry->folder();
    QPointer<InstanceWorlds> self(this);
    work(entry, QStringLiteral("backup"), tr("%1 was not deleted").arg(entry->name()), [root, dir, folder, self] {
        // A copy goes into the backups first, so the world stays restorable after the bin is emptied.
        QStringList before;
        for (const QFileInfo& zip : WorldBackup::listBackups(root, folder))
            before.append(zip.fileName());
        QString error;
        if (!WorldBackup::backupOneWorld(root, dir, static_cast<int>(before.size()) + 1, &error))
            return error.isEmpty() ? InstanceWorlds::tr("The world could not be backed up, so it was not deleted.") : error;
        for (const QFileInfo& zip : WorldBackup::listBackups(root, folder)) {
            if (!before.contains(zip.fileName())) {
                QFile::rename(zip.absoluteFilePath(), zip.absoluteDir().filePath(InstanceWorlds::tagged(zip.fileName(), QStringLiteral("deleted"))));
                break;
            }
        }
        QString inBin;
        if (!Bin::toBin(dir, &inBin) && !FS::deletePath(dir))
            return InstanceWorlds::tr("The world could not be deleted.");
        if (self && !inBin.isEmpty()) {
            QMetaObject::invokeMethod(
                self.data(),
                [self, folder, inBin] {
                    if (self)
                        self->m_inBin.insert(folder, inBin);
                },
                Qt::QueuedConnection);
        }
        return QString();
    });
}

void InstanceWorlds::restoreRemoved(QObject* world)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item)
        return;
    if (m_item->running() || m_item->launching()) {
        say(QStringLiteral("warning"), tr("Close the game first"), tr("A world cannot be replaced while Minecraft has it open."));
        return;
    }
    const QString saves = savesDir();
    const QString root = rootDir();
    const QString folder = entry->folder();
    // A world still in the saves folder was not taken away, so no backup is put over it.
    if (QFileInfo::exists(QDir(saves).filePath(folder))) {
        if (!entry->busy().isEmpty())
            say(QStringLiteral("info"), tr("%1 is still being deleted").arg(entry->name()), tr("Once it is done, it can be brought back from the deleted worlds."));
        return;
    }
    const QString inBin = m_inBin.take(folder);
    const QVariantList backups = entry->backups();
    const QString newest = backups.isEmpty() ? QString() : backups.first().toMap().value(QStringLiteral("backupId")).toString();
    work(entry, QStringLiteral("restore"), tr("%1 was not restored").arg(entry->name()), [saves, root, folder, inBin, newest] {
        // Still in the recycle bin: put the folder itself back, which is instant and exact.
        if (!inBin.isEmpty() && QFileInfo::exists(inBin) && !QFileInfo::exists(QDir(saves).filePath(folder))) {
            if (QFile::rename(inBin, QDir(saves).filePath(folder)))
                return QString();
        }
        if (newest.isEmpty())
            return InstanceWorlds::tr("There is no backup of this world to restore.");
        QString error;
        const QString zip = QDir(WorldBackup::backupsRoot(root)).filePath(folder + QLatin1Char('/') + newest);
        if (!WorldBackup::restoreBackup(root, saves, folder, zip, &error))
            return error.isEmpty() ? InstanceWorlds::tr("The backup could not be restored.") : error;
        return QString();
    });
}

}  // namespace Portal
