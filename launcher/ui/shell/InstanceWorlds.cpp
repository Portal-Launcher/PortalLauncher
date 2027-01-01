// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceWorlds.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include <memory>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "OnlyHere.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "SharedWorlds.h"
#include "ShellBin.h"
#include "ShellNotice.h"
#include "minecraft/MinecraftInstance.h"
#include "archive/ArchiveReader.h"
#include "minecraft/World.h"
#include "minecraft/WorldBackup.h"
#include "minecraft/WorldEdit.h"
#include "net/HttpMetaCache.h"
#include "stats/GameStats.h"
#include "worldshrink/BackupVault.h"
#include "worldspace/WhereLeft.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

struct Found {
    QString folder;
    WorldEntry::Facts facts;
};

// The number of the version in a client jar, which every world saved by it carries as well. 0 before 1.14, or when the
// jar is not there yet. Runs on a worker.
int dataVersionOf(const QString& clientJar)
{
    static QMutex lock;
    static QHash<QString, int> known;
    const QFileInfo file(clientJar);
    if (clientJar.isEmpty() || !file.isFile())
        return 0;
    const QString key = file.absoluteFilePath() + QLatin1Char('|') + QString::number(file.lastModified().toMSecsSinceEpoch());
    {
        const QMutexLocker locked(&lock);
        if (const auto it = known.constFind(key); it != known.cend())
            return *it;
    }
    MMCZip::ArchiveReader jar(file.absoluteFilePath());
    jar.takeWhatIsThere();
    const auto about = jar.readFile(QStringLiteral("version.json"));
    const int number = about ? QJsonDocument::fromJson(about.value()).object().value(QStringLiteral("world_version")).toInt() : 0;
    const QMutexLocker locked(&lock);
    known.insert(key, number);
    return number;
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
                                { "when", static_cast<double>(WorldBackup::madeAt(zip).toMSecsSinceEpoch()) },
                                { "size", static_cast<double>(zip.size()) },
                                { "reason", InstanceWorlds::reasonOf(zip.fileName()) } });
    }
    // The ones that were shrunk are restored like any other.
    const QDir zips(QDir(WorldBackup::backupsRoot(root)).filePath(folder));
    for (const auto& one : WorldShrink::shrunkOf(root)) {
        const QFileInfo was(one.origin);
        if (one.both || QDir(was.path()) != zips)
            continue;
        out.append(QVariantMap{ { "backupId", was.fileName() },
                                { "when", static_cast<double>(one.madeMs) },
                                { "size", static_cast<double>(one.zipBytes) },
                                { "reason", InstanceWorlds::reasonOf(was.fileName()) },
                                { "shrunk", true } });
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) { return a.toMap().value("when").toDouble() > b.toMap().value("when").toDouble(); });
    return out;
}

// Runs on a worker thread.
QList<Found> scanSaves(const QString& saves, const QString& root, const QString& clientJar)
{
    // A restore that was cut off is put right before anybody sees the list.
    WorldBackup::settle(saves);
    WorldEdit::clearUnfinished(saves);
    const int plays = dataVersionOf(clientJar);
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
        if (const QFileInfo picture(icon); picture.exists()) {
            facts.icon = ContentImageProvider::fileUrl(icon);
            // Another picture in the same place is another address, or the old one would stay on screen.
            QUrlQuery query(facts.icon);
            query.addQueryItem(QStringLiteral("t"), QString::number(picture.lastModified().toMSecsSinceEpoch()));
            facts.icon.setQuery(query);
        }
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
        if (world.hardcore())
            facts.gameMode = QStringLiteral("hardcore");
        facts.difficulty = world.difficulty();
        facts.cheats = world.cheats();
        facts.version = world.savedBy();
        facts.dataVersion = world.dataVersion();
        facts.days = world.days();
        // Only when both say so: a guess here would scare people away from a good world.
        facts.newer = plays > 0 && facts.dataVersion > plays;
        if (world.seed() != 0)
            facts.seed = QString::number(world.seed());
        facts.lastPlayed = static_cast<double>(world.lastPlayed().toMSecsSinceEpoch());
        facts.size = folderSize(entry.absoluteFilePath());
        facts.backups = backupsOf(root, entry.fileName());
        out.append(found);
    }
    std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.facts.lastPlayed > b.facts.lastPlayed; });
    return out;
}

// Worlds that have backups and cannot be played: deleted from the instance, or with a folder that is no world any more.
// `shared` are the folders of worlds friends keep going together. Those are not among the others most of the time and
// are not deleted: a backup put back would be a second one that goes its own way.
QList<Found> scanDeleted(const QList<Found>& worlds, const QString& root, const QStringList& shared)
{
    QSet<QString> there;
    QSet<QString> kept;
    for (const QString& folder : shared)
        kept.insert(folder.toLower());
    for (const Found& world : worlds)
        there.insert(world.folder.toLower());
    QList<Found> out;
    const QDir backups(WorldBackup::backupsRoot(root));
    for (const QString& folder : backups.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (there.contains(folder.toLower()))
            continue;
        Found found;
        found.folder = folder;
        found.facts.name = folder;
        found.facts.backups = backupsOf(root, folder);
        if (found.facts.backups.isEmpty())
            continue;
        // Another world of that name may have been deleted here since.
        if (kept.contains(folder.toLower()) && found.facts.backups.first().toMap().value(QStringLiteral("reason")).toString() != QLatin1String("deleted"))
            continue;
        found.facts.lastPlayed = found.facts.backups.first().toMap().value(QStringLiteral("when")).toDouble();
        out.append(found);
    }
    return out;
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
    for (const QString& reason : { QStringLiteral("manual"), QStringLiteral("deleted"), QStringLiteral("restore"), QStringLiteral("update"), QStringLiteral("datapack"), QStringLiteral("hunt") }) {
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

namespace {
QHash<QString, QString> g_busy;
QList<InstanceWorlds*> g_pages;

QString busyKey(const QString& saves, const QString& folder)
{
    return QDir::cleanPath(QDir(saves).absoluteFilePath(folder)).toLower();
}
}  // namespace

QString InstanceWorlds::busyWith(const QString& saves, const QString& folder)
{
    return g_busy.value(busyKey(saves, folder));
}

void InstanceWorlds::setBusy(const QString& saves, const QString& folder, const QString& what)
{
    const QString key = busyKey(saves, folder);
    if (what.isEmpty())
        g_busy.remove(key);
    else
        g_busy.insert(key, what);
    for (InstanceWorlds* page : std::as_const(g_pages)) {
        for (const QVariantList* list : { &page->m_all, &page->m_removed }) {
            for (const QVariant& value : *list) {
                auto* entry = value.value<WorldEntry*>();
                if (busyKey(page->savesDir(), entry->folder()) == key)
                    entry->setBusy(what);
            }
        }
    }
}

bool InstanceWorlds::holds(const QString& folder) const
{
    return std::any_of(m_all.cbegin(), m_all.cend(), [&folder](const QVariant& value) { return value.value<WorldEntry*>()->folder() == folder; });
}

InstanceWorlds::InstanceWorlds(QObject* parent) : QObject(parent), m_watcher(this)
{
    g_pages.append(this);
    // A world being saved touches its folder many times; read the list once afterwards.
    m_timer.setSingleShot(true);
    m_timer.setInterval(400);
    connect(&m_timer, &QTimer::timeout, this, &InstanceWorlds::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_timer.start(); });
}

InstanceWorlds::~InstanceWorlds()
{
    g_pages.removeOne(this);
}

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
    if (m_item)
        disconnect(m_item, &InstanceItem::detailsChanged, this, nullptr);
    m_item = item;
    // Another version of the game: a world can be too new for it now, or no longer.
    if (m_item) {
        connect(m_item, &InstanceItem::detailsChanged, this, [this] {
            if (m_item && m_item->mcVersion() != m_version)
                reload();
        });
    }
    qDeleteAll(findChildren<WorldEntry*>(QString(), Qt::FindDirectChildrenOnly));
    m_all.clear();
    m_removed.clear();
    m_inBin.clear();
    m_deleted.clear();
    emit instanceChanged();
    emit allChanged();
    if (m_item && !savesDir().isEmpty()) {
        QDir().mkpath(savesDir());
        m_watcher.addPath(savesDir());
        reload();
    }
}

QString InstanceWorlds::clientJarOf(const QString& version)
{
    return version.isEmpty() ? QString() : QDir(APPLICATION->metacache()->getBasePath(QStringLiteral("libraries"))).filePath(QStringLiteral("com/mojang/minecraft/%1/minecraft-%1-client.jar").arg(version));
}

void InstanceWorlds::recall(QObject* world)
{
    const WorldEntry* entry = entryFor(world);
    if (!entry || !m_item)
        return;
    const QString folder = entry->folder();
    const QString path = QDir(savesDir()).filePath(folder);
    const QString clientJar = clientJarOf(m_item->mcVersion());
    QPointer<InstanceWorlds> self(this);
    (void)QtConcurrent::run([self, folder, path, clientJar] {
        const WorldSpace::WhereLeft left = WorldSpace::readWhereLeft(path);
        QVariantMap out;
        if (left.valid) {
            const auto names = GameStats::gameNames(clientJar);
            const auto spot = [](const WorldSpace::WhereLeft::Spot& at) {
                return at.dimension.isEmpty() ? QVariantMap() : QVariantMap{ { "dimension", at.dimension }, { "x", at.x }, { "y", at.y }, { "z", at.z } };
            };
            const auto word = [&names](const WorldSpace::WhereLeft::Thing& thing) {
                if (thing.id.isEmpty())
                    return QString();
                const QString what = GameStats::nameOf(names.get(), thing.id, QStringLiteral("used"));
                //: A tool with a name of its own, then what it is: "Digger (Diamond Pickaxe)"
                return thing.name.isEmpty() ? what : tr("%1 (%2)").arg(thing.name, what);
            };
            QStringList bar;
            for (const auto& thing : left.bar) {
                if (const QString name = word(thing); !bar.contains(name))
                    bar.append(name);
            }
            out = spot(left.here);
            out.insert({ { "bed", spot(left.bed) }, { "death", spot(left.death) }, { "held", word(left.held) }, { "bar", bar }, { "level", left.level } });
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, folder, out] {
                if (self)
                    emit self->recalled(folder, out);
            },
            Qt::QueuedConnection);
    });
}

void InstanceWorlds::reload()
{
    if (!m_item)
        return;
    const int generation = ++m_generation;
    const QString saves = savesDir();
    const QString root = rootDir();
    // Where the game itself is kept. By the version alone: what the instance is made of may not have been read yet.
    m_version = m_item->mcVersion();
    const QString clientJar = clientJarOf(m_version);
    const QStringList shared = SharedWorlds::formerFolders(m_item->instanceId());
    QPointer<InstanceWorlds> self(this);
    (void)QtConcurrent::run([self, saves, root, clientJar, shared, generation] {
        const QList<Found> worlds = scanSaves(saves, root, clientJar);
        const QList<Found> gone = scanDeleted(worlds, root, shared);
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
        entry->setBusy(busyWith(savesDir(), folder));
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
    for (const QVariant& value : std::as_const(nextGone)) {
        auto* entry = value.value<WorldEntry*>();
        if (m_deleted.contains(entry->folder()))
            emit worldRemoved(entry, m_deleted.take(entry->folder()));
    }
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
    // One that begins inside of a word is only a part of a world, such as DIM-1/region/r.0.0.mca, and says enough as it is.
    static const QRegularExpression path(QStringLiteral("(?<![^\\s\"'(])([A-Za-z]:)?[\\\\/][^\"'\\n:(),]*[\\\\/][^\"'\\n:(),]*"));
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
    const QString saves = savesDir();
    if (!world || !busyWith(saves, world->folder()).isEmpty())
        return;
    const QString folder = world->folder();
    setBusy(saves, folder, what);
    // Copying a world cannot be stopped half way without leaving half a world, so it is waited for.
    QString ledger;
    Activity* activity = Activity::current();
    if (activity && (what == QLatin1String("backup") || what == QLatin1String("restore") || what == QLatin1String("copy") || what == QLatin1String("zip"))) {
        const QString title = what == QLatin1String("backup")    ? tr("Backing up %1").arg(world->name())
                              : what == QLatin1String("restore") ? tr("Restoring %1").arg(world->name())
                              : what == QLatin1String("zip")     ? tr("Saving %1").arg(world->name())
                                                                 : tr("Copying %1").arg(world->name());
        ledger = activity->add(QStringLiteral("world"), title, m_item ? m_item->instanceId() : QString(), {});
    }
    (void)QtConcurrent::run([saves, folder, job, after, failed, ledger] {
        const QString error = job();
        QMetaObject::invokeMethod(
            qApp,
            [saves, folder, error, after, failed, ledger] {
                setBusy(saves, folder, QString());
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
                for (InstanceWorlds* page : std::as_const(g_pages)) {
                    if (page->savesDir() == saves)
                        page->reload();
                }
            },
            Qt::QueuedConnection);
    });
}

QString InstanceWorlds::backUpAs(const QString& root, const QString& worldDir, const QString& reason)
{
    QString error;
    // A backup somebody asked for is never one of those that make room for newer ones.
    if (!WorldBackup::backupOneWorld(root, worldDir, WorldBackup::KeepAll, &error, reason))
        return error.isEmpty() ? tr("The backup could not be written.") : error;
    return {};
}

void InstanceWorlds::backUp(QObject* world)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item || isOpen(entry, tr("A world cannot be backed up while Minecraft has it open.")))
        return;
    const QString root = rootDir();
    const QString dir = QDir(savesDir()).filePath(entry->folder());
    const QString name = entry->name();
    work(
        entry, QStringLiteral("backup"), tr("%1 was not backed up").arg(name),
        [root, dir] { return InstanceWorlds::backUpAs(root, dir, QStringLiteral("manual")); },
        [name] { say(QStringLiteral("success"), tr("Backed up %1").arg(name)); });
}

// One that friends keep going together: going back or deleting it here would change what the others get, or leave Portal
// looking for it. Its own card does both the right way.
bool InstanceWorlds::isShared(const WorldEntry* world) const
{
    if (!m_item || !SharedWorlds::isOut(m_item->instanceId(), world->folder()))
        return false;
    say(QStringLiteral("info"), tr("%1 is shared with friends").arg(world->name()), tr("To go back to an earlier save or stop sharing it, use its own card."));
    return true;
}

void InstanceWorlds::restore(QObject* world, const QString& backupId)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item || isShared(entry) || isOpen(entry, tr("A world cannot be replaced while Minecraft has it open.")))
        return;
    const QString root = rootDir();
    const QString saves = savesDir();
    const QString folder = entry->folder();
    const QString name = entry->name();
    const QString zip = QDir(WorldBackup::backupsRoot(root)).filePath(folder + QLatin1Char('/') + backupId);
    work(
        entry, QStringLiteral("restore"), tr("%1 was not restored").arg(name),
        [root, saves, folder, zip] {
            QString error;
            QString from = zip;
            if (!QFileInfo::exists(zip)) {
                // A shrunk one is made a zip again for this, beside the others under a name no list shows.
                const auto all = WorldShrink::shrunkOf(root);
                const auto one = std::find_if(all.begin(), all.end(), [&zip](const auto& each) { return QFileInfo(each.origin) == QFileInfo(zip) || each.origin == QDir::cleanPath(zip); });
                from = WorldShrink::folderOf(root) + QStringLiteral("/restoring.zip");
                QFile::remove(from);
                if (one == all.end())
                    return InstanceWorlds::tr("This backup isn't there any more.");
                const auto end = WorldShrink::writeZip(root, *one, from, { {}, {}, true });
                if (end == WorldShrink::End::NoRoom)
                    return InstanceWorlds::tr("There isn't enough room on the drive to unpack this backup.");
                if (end != WorldShrink::End::Done)
                    return InstanceWorlds::tr("This backup is damaged, so nothing was changed. Try another one.");
            }
            const bool restored = WorldBackup::restoreBackup(root, saves, folder, from, &error);
            if (from != zip)
                QFile::remove(from);
            if (!restored)
                return error.isEmpty() ? InstanceWorlds::tr("The backup could not be restored.") : error;
            return QString();
        },
        [name] { say(QStringLiteral("success"), tr("Restored %1").arg(name), tr("The previous version of the world was saved as a new backup.")); });
}

void InstanceWorlds::copyTo(QObject* world, QObject* target)
{
    WorldEntry* entry = entryFor(world);
    auto* other = qobject_cast<InstanceItem*>(target);
    auto* otherInstance = other ? dynamic_cast<MinecraftInstance*>(other->instance()) : nullptr;
    if (!entry || !otherInstance || isOpen(entry, tr("A world cannot be copied while Minecraft has it open.")))
        return;
    const QString from = QDir(savesDir()).filePath(entry->folder());
    const QString targetSaves = otherInstance->worldDir();
    const QString folder = entry->folder();
    const QString name = entry->name();
    const QString targetName = other->name();
    QPointer<InstanceItem> otherItem(other);
    work(
        entry, QStringLiteral("copy"), tr("%1 was not copied to %2").arg(name, targetName),
        [from, targetSaves, folder] { return WorldEdit::copyTo(from, targetSaves, folder); },
        [name, targetName] { say(QStringLiteral("success"), tr("Copied %1").arg(name), tr("It is now in %1 as well.").arg(targetName)); });
}

void InstanceWorlds::openFolder(QObject* world)
{
    if (WorldEntry* entry = entryFor(world))
        DesktopServices::openPath(QDir(savesDir()).filePath(entry->folder()));
}

bool InstanceWorlds::isOpen(const WorldEntry* world, const QString& why) const
{
    const bool here = m_item && (m_item->running() || m_item->launching());
    if (!here && !WorldEdit::inUse(QDir(savesDir()).filePath(world->folder())))
        return false;
    say(QStringLiteral("warning"), tr("Close the game first"), why);
    return true;
}

void InstanceWorlds::rename(QObject* world, const QString& name)
{
    WorldEntry* entry = entryFor(world);
    const QString wanted = name.simplified();
    if (!entry || !m_item || wanted.isEmpty() || wanted == entry->name())
        return;
    // The game writes the name it knows when it closes, over ours.
    if (isOpen(entry, tr("A world cannot be renamed while Minecraft has it open.")))
        return;
    const QString root = rootDir();
    const QString folder = entry->folder();
    const QString former = entry->name();
    const QString dir = QDir(savesDir()).filePath(folder);
    QPointer<InstanceWorlds> self(this);
    work(entry, QStringLiteral("rename"), tr("%1 was not renamed").arg(former), [dir, wanted] { return WorldEdit::setName(dir, wanted); },
         [self, root, folder, former] {
             if (self)
                 emit self->worldRenamed(root, folder, former);
         });
}

QString InstanceWorlds::copyName(QObject* world) const
{
    const WorldEntry* entry = entryFor(world);
    if (!entry)
        return {};
    QStringList taken;
    for (const QVariant& value : m_all)
        taken.append(value.value<WorldEntry*>()->name());
    //: The name of a duplicated world: "Skyblock (copy)"
    QString name = tr("%1 (copy)").arg(entry->name());
    for (int n = 2; taken.contains(name, Qt::CaseInsensitive); n++)
        //: The next one of the same world: "Skyblock (copy 2)"
        name = tr("%1 (copy %2)").arg(entry->name(), QString::number(n));
    return name;
}

void InstanceWorlds::duplicate(QObject* world, const QString& name)
{
    WorldEntry* entry = entryFor(world);
    const QString wanted = name.simplified();
    if (!entry || !m_item || wanted.isEmpty())
        return;
    // Half of what the game is about to write would be missing from the copy.
    if (isOpen(entry, tr("A world cannot be copied while Minecraft has it open.")))
        return;
    const QString saves = savesDir();
    const QString folder = entry->folder();
    work(
        entry, QStringLiteral("copy"), tr("%1 was not duplicated").arg(entry->name()), [saves, folder, wanted] { return WorldEdit::duplicate(saves, folder, wanted); },
        [wanted] { say(QStringLiteral("success"), tr("Made %1").arg(wanted)); });
}

void InstanceWorlds::saveAs(QObject* world)
{
    WorldEntry* entry = entryFor(world);
    const QString why = tr("A world cannot be saved to a file while Minecraft has it open.");
    if (!entry || !m_item || isOpen(entry, why))
        return;
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run has no one to pick a place.
    if (UiDriver::requested())
        return;
#endif
    const QString dir = QDir(savesDir()).filePath(entry->folder());
    const QPointer<WorldEntry> still(entry);
    const QString name = entry->name();
    const QString place = QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath(FS::RemoveInvalidFilenameChars(name, QLatin1Char('-')) + QStringLiteral(".zip"));
    QString file = QFileDialog::getSaveFileName(nullptr, tr("Save the world as"), place, tr("Worlds (*.zip)"));
    // The dialog runs its own loop; the page may show another instance by now.
    if (file.isEmpty() || !still)
        return;
    // Nor is it certain that the game stayed closed meanwhile.
    if (isOpen(still, why))
        return;
    if (!file.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
        file += QLatin1String(".zip");
    work(
        still, QStringLiteral("zip"), tr("%1 was not saved").arg(name),
        [dir, file] {
            if (WorldEdit::linked(dir))
                return InstanceWorlds::tr("Part of it is a link to another folder, which can't be included in the file.");
            QString error;
            const WorldEdit::Before before(dir);
            const auto touched = [&before] {
                return before.touched() ? InstanceWorlds::tr("Minecraft opened the world while it was being saved. Close the game and try again.") : QString();
            };
            if (!WorldBackup::zipTo(dir, file, &error, touched))
                return error.isEmpty() ? InstanceWorlds::tr("The file could not be written.") : error;
            return QString();
        },
        [name, file, dir] {
            say(QStringLiteral("success"), tr("Saved %1").arg(name), QFileInfo(file).fileName());
            OnlyHere::get()->copied(dir, file);
        });
}

void InstanceWorlds::copySeed(QObject* world)
{
    const WorldEntry* entry = entryFor(world);
    if (!entry || entry->seed().isEmpty())
        return;
    QGuiApplication::clipboard()->setText(entry->seed());
    say(QStringLiteral("success"), tr("Seed copied"), entry->seed());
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
        // Worlds that could not be unpacked, with why.
        QList<QPair<QString, QString>> failed;
        for (const QString& path : paths) {
            QList<World> worlds = World::worldsIn(QFileInfo(path));
            if (worlds.isEmpty())
                refused.append(QFileInfo(path).fileName());
            for (World& world : worlds) {
                const QString name = world.name().isEmpty() ? QFileInfo(path).completeBaseName() : world.name();
                QString why;
                if (world.install(saves, {}, &why))
                    done.append(name);
                else
                    failed.append({ name, why });
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, done, refused, failed] {
                if (!self)
                    return;
                self->m_importing--;
                emit self->importingChanged();
                if (!done.isEmpty()) {
                    self->reload();
                    say(QStringLiteral("success"), done.size() == 1 ? tr("Imported %1").arg(done.first()) : tr("Imported %Ln worlds", nullptr, static_cast<int>(done.size())));
                }
                for (const auto& [name, why] : failed)
                    say(QStringLiteral("error"), tr("%1 was not imported").arg(name),
                        why.isEmpty() ? tr("The world could not be copied into the instance. Check if the disk is full, then try again.") : why);
                if (!refused.isEmpty())
                    say(QStringLiteral("error"),
                        refused.size() == 1 ? tr("%1 is not a world").arg(refused.first()) : tr("%Ln files are not worlds", nullptr, static_cast<int>(refused.size())),
                        tr("A world is a folder with a level.dat in it, or a .zip of one."));
            },
            Qt::QueuedConnection);
    });
}

void InstanceWorlds::remove(QObject* world)
{
    WorldEntry* entry = entryFor(world);
    if (!entry || !m_item || isShared(entry) || isOpen(entry, tr("A world cannot be deleted while Minecraft has it open.")))
        return;
    const QString root = rootDir();
    const QString dir = QDir(savesDir()).filePath(entry->folder());
    const QString folder = entry->folder();
    const QString name = entry->name();
    const QString saves = savesDir();
    const auto inBin = std::make_shared<QString>();
    QPointer<InstanceWorlds> self(this);
    work(
        entry, QStringLiteral("backup"), tr("%1 was not deleted").arg(name),
        [root, dir, inBin] {
            // A copy goes into the backups first, so the world stays restorable after the bin is emptied.
            QString error;
            if (!WorldBackup::backupOneWorld(root, dir, WorldBackup::KeepAll, &error, QStringLiteral("deleted")))
                return error.isEmpty() ? InstanceWorlds::tr("The world could not be backed up, so it was not deleted.") : error;
            if (WorldEdit::inUse(dir))
                return InstanceWorlds::tr("A world cannot be deleted while Minecraft has it open.");
            // A bin that refuses often means that a program has a file of it open. Then it stays whole.
            if (!Bin::toBin(dir, inBin.get()) && !WorldEdit::deleteWhole(dir))
                return InstanceWorlds::tr("The world could not be deleted.");
            return QString();
        },
        [self, saves, folder, name, inBin] {
            // The page may show another instance by now, which can have a world of the same name.
            if (!self || self->savesDir() != saves)
                return;
            if (!inBin->isEmpty())
                self->m_inBin.insert(folder, *inBin);
            else  // An older world of that name may still lie there, and is not the one to bring back.
                self->m_inBin.remove(folder);
            self->m_deleted.insert(folder, name);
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
    // A world that is still there was not taken away, so no backup is put over it. What is left of a folder that is no
    // world any more goes into the backups first, like any world a backup replaces.
    if (holds(folder) || !entry->busy().isEmpty()) {
        if (entry->busy() == QLatin1String("backup"))
            say(QStringLiteral("info"), tr("%1 is still being deleted").arg(entry->name()), tr("When it's done, you can restore it from the deleted worlds."));
        return;
    }
    const QString inBin = m_inBin.take(folder);
    work(entry, QStringLiteral("restore"), tr("%1 was not restored").arg(entry->name()), [saves, root, folder, inBin] {
        // Still in the recycle bin: put the folder itself back, which is instant and exact.
        if (!inBin.isEmpty() && QFileInfo::exists(inBin) && !QFileInfo::exists(QDir(saves).filePath(folder))) {
            if (QFile::rename(inBin, QDir(saves).filePath(folder)))
                return QString();
        }
        const QString zip = WorldBackup::newestWhole(root, folder);
        if (zip.isEmpty())
            return InstanceWorlds::tr("There is no backup of this world to restore.");
        QString error;
        if (!WorldBackup::restoreBackup(root, saves, folder, zip, &error))
            return error.isEmpty() ? InstanceWorlds::tr("The backup could not be restored.") : error;
        return QString();
    });
}

}  // namespace Portal
