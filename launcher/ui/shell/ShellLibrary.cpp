// SPDX-License-Identifier: GPL-3.0-only
#include "ShellLibrary.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QCoreApplication>
#include <QLocale>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QPointer>
#include <QUrlQuery>
#include <QThread>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "DiscordPresence.h"
#include "FileSystem.h"
#include "care/Housekeeper.h"
#include "IconImageProvider.h"
#include "InstanceCopyPrefs.h"
#include "InstanceCopyTask.h"
#include "InstanceImportTask.h"
#include "InstanceGoodSets.h"
#include "InstanceItem.h"
#include "InstanceScreenshots.h"
#include "InstanceList.h"
#include "LaunchMode.h"
#include "Leaving.h"
#include "LibraryView.h"
#include "PrivateServers.h"
#include "ShellCatalog.h"
#include "discover/DiscoverPrompts.h"
#include "ui/dialogs/BlockedModsDialog.h"
#include "settings/SettingsObject.h"
#include "icons/IconList.h"
#include "meta/Index.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/MinecraftLoadAndCheck.h"
#include "minecraft/VanillaInstanceCreationTask.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "minecraft/sync/SyncService.h"
#include "playflow/PastedThing.h"
#include "SharedWorlds.h"
#include "ShellBin.h"
#include "ShellNotice.h"
#include "Stake.h"
#include "tasks/SequentialTask.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

// What is known about an instance that is being taken away, kept until the move is over.
struct Library::Leaving {
    QString id;
    QString name;
    QString group;
    QString root;
    QList<ShortcutData> shortcuts;
    Store::Entry entry;
    bool forGood = false;
    int batch = 0;
};

namespace {

// The questions a pack can stop to ask while it becomes an instance, answered without a
// window: a new instance is made, optional files stay off, and a pack that needs files
// fetched by hand is stopped with a reason. Optional ones among those are left out and named.
class FilePrompts : public Discovery::Prompts {
   public:
    bool updateExisting(const QString&) override { return false; }
    bool takeNewName(const QString&, const QString&) override { return false; }
    bool chooseOptional(const QStringList&, QStringList* chosen) override
    {
        if (chosen)
            chosen->clear();
        return true;
    }
    bool blockedFiles(QList<BlockedMod>& files, const QString&) override
    {
        blocked = 0;
        leftOut.clear();
        for (const BlockedMod& file : files) {
            if (file.disabled)
                leftOut.append(file.name);
            else
                blocked++;
        }
        return blocked == 0;
    }
    bool carryOn(const QString&, const QString&) override { return true; }
    // A file from anywhere is exactly where these come from, so the person is asked.
    bool trustFiles(const QStringList& files) override { return library && library->askToTrustFiles(packName, files); }

    int blocked = 0;
    QStringList leftOut;
    Library* library = nullptr;
    QString packName;
};

FilePrompts& filePrompts()
{
    static FilePrompts prompts;
    return prompts;
}

QVariantList toVariants(const QList<InstanceItem*>& items)
{
    QVariantList out;
    out.reserve(items.size());
    for (InstanceItem* item : items)
        out.append(QVariant::fromValue(static_cast<QObject*>(item)));
    return out;
}

// Copies of covers that nothing points to any more: a pick that was replaced, or the cover of an
// instance that was deleted. Left alone while the store could not be read, as its covers are then unknown, and for two
// months after one was damaged: whoever puts the kept copy back wants the pictures with it.
void sweepCovers(const Store* store)
{
    if (!store->isRead() || !store->setAsidePath().isEmpty())
        return;
    const QFileInfo file(store->path());
    for (const QFileInfo& bad : file.dir().entryInfoList({ file.fileName() + QStringLiteral("*.bad") }, QDir::Files, QDir::Time)) {
        if (bad.birthTime().daysTo(QDateTime::currentDateTime()) < 60 || bad.lastModified().daysTo(QDateTime::currentDateTime()) < 60)
            return;
    }
    QSet<QString> kept;
    for (const QString& cover : store->covers())
        kept.insert(QFileInfo(cover).fileName());
    const QDir dir(FS::PathCombine(APPLICATION->dataRoot(), "covers"));
    for (const QString& name : dir.entryList(QDir::Files)) {
        if (!coverCopyOwner(name).isEmpty() && !kept.contains(name))
            QFile::remove(dir.filePath(name));
    }
}

}  // namespace

Library::~Library()
{
    leaveNoneAside();
}

Library::Library(Store* store, QObject* parent) : ItemSource(parent), m_store(store)
{
    m_covers = CoverPicker(QStringList{});

    // A pile of instances changing in one turn (all icons reloading, details
    // arriving) is announced once.
    m_touchTimer.setSingleShot(true);
    m_touchTimer.setInterval(0);
    connect(&m_touchTimer, &QTimer::timeout, this, &Library::touch);
    m_detailsTimer.setSingleShot(true);
    m_detailsTimer.setInterval(150);
    connect(&m_detailsTimer, &QTimer::timeout, this, &Library::touch);

    m_fillTimer.setSingleShot(true);
    m_fillTimer.setInterval(120);
    connect(&m_fillTimer, &QTimer::timeout, this, &Library::rebuild);

    // A game that stands still would hold up the PC turning off.
    connect(qGuiApp, &QGuiApplication::commitDataRequest, this, [this] { wakeAll(); });

    // Play says on every button when the default account cannot play.
    watchAccounts();

    // Which server a screenshot was taken on is written down in every instance.
    connect(&PrivateServers::Store::get(), &PrivateServers::Store::changed, this, [this, hidden = PrivateServers::Store::get().hosts()]() mutable {
        const QStringList now = PrivateServers::Store::get().hosts();
        const bool shown = std::any_of(hidden.cbegin(), hidden.cend(), [&now](const QString& host) { return !now.contains(host); });
        hidden = now;
        QStringList roots;
        for (const InstanceItem* item : std::as_const(m_items)) {
            if (item->instance())
                roots.append(item->instance()->instanceRoot());
        }
        InstanceScreenshots::privacyChanged(roots, shown);
    });

    InstanceList* list = APPLICATION->instances();
    connect(list, &QAbstractItemModel::rowsInserted, this, &Library::rowsArrived);
    connect(list, &InstanceList::loaded, this, [this] {
        m_fillTimer.stop();
        rebuild();
        emit loadedChanged();
    });
    connect(list, &QAbstractItemModel::rowsRemoved, this, &Library::rebuild);
    connect(list, &QAbstractItemModel::modelReset, this, &Library::rebuild);
    connect(list, &InstanceList::groupsChanged, this, &Library::touch);
    connect(list, &InstanceList::foldersChanged, this, &Library::missingFolderChanged);
    connect(list, &InstanceList::foldersLookedFor, this, [this] {
        if (!m_lookingForFolder)
            return;
        m_lookingForFolder = false;
        emit missingFolderChanged();
        if (const QString folder = missingFolder(); !folder.isEmpty())
            say(QStringLiteral("warning"), tr("This folder is not there right now"), folder);
    });
    // The list announces a freshly committed instance by id, which is how a
    // creation finds out which of the rows is the new one.
    connect(list, &InstanceList::instanceSelectRequest, this, [this](const QString& id) {
        if (m_creating)
            m_createdId = id;
    });
    connect(list, &InstanceList::settingsKept, this, [this, list](const QString& id, const QString& folder, int carried) {
        if (const BaseInstance* instance = list->getInstanceById(id))
            emit settingsKept(instance->name(), folder, carried);
    });
    m_packArt = new PackArt(store, this);
    connect(m_packArt, &PackArt::answered, this, [this](const QString& type, const QString& project) {
        for (InstanceItem* item : std::as_const(m_items)) {
            if (item->packProject() == project && item->packType() == type)
                item->packAnswered();
        }
        DiscordPresence::get()->packsChanged();
    });
    // The Discord status asks here for a pack's name, logo and page. What the site answered is all it
    // gets: nothing is fetched for it.
    DiscordPresence::get()->setPackLookup([art = QPointer<PackArt>(m_packArt)](const QString& type, const QString& project) {
        DiscordPresence::Pack pack;
        if (art) {
            const PackArt::Answer known = art->answer(type, project);
            pack.title = known.title;
            pack.icon = known.icon;
            pack.page = known.page;
        }
        return pack;
    });
    // Well after the window is up, and once for however many instances arrived together.
    m_packTimer.setSingleShot(true);
    m_packTimer.setInterval(3000);
    connect(&m_packTimer, &QTimer::timeout, this, [this] {
        for (InstanceItem* item : std::as_const(m_items)) {
            if (!item->packProject().isEmpty())
                m_packArt->want(item->packType(), item->packProject());
        }
    });

    connect(APPLICATION->icons(), &IconList::iconUpdated, this, [this](const QString& key) {
        // What was worked out about the old picture goes, here and in what is kept between runs.
        const QStringList gone = key.isEmpty() ? m_iconFacts.keys() : QStringList{ key };
        for (const QString& each : gone) {
            m_iconFacts.remove(each);
            m_iconAsked.remove(each);
            if (!m_store->value(QStringLiteral("iconFacts:") + each).isUndefined())
                m_store->setValue(QStringLiteral("iconFacts:") + each, QJsonValue());
        }
        // An empty key means "everything changed".
        for (InstanceItem* item : m_items) {
            if (key.isEmpty() || item->iconKey() == key)
                item->bumpIcon();
        }
    });
    sweepCovers(m_store);
    // Pins, covers and looks that could not be read at the start.
    connect(m_store, &Store::readAgain, this, [this] {
        for (InstanceItem* item : std::as_const(m_items)) {
            item->notifyPinned();
            item->notifyCover();
        }
        touch();
    });
    rebuild();
}

// Follows the instance list. Items that are still there are kept, new ones are
// made, and the ones that are gone are announced before they are deleted so the
// view can let go of them. Nothing is forgotten here: an instance that is not
// in the list right now (a drive that is unplugged) keeps its pin and cover.
void Library::rebuild()
{
    InstanceList* list = APPLICATION->instances();
    QHash<QString, InstanceItem*> old = m_byId;
    QList<InstanceItem*> next;
    QHash<QString, InstanceItem*> index;
    QList<InstanceItem*> added;
    QList<InstanceItem*> replaced;
    next.reserve(list->count());

    QSet<QString> present;
    for (int i = 0; i < list->count(); i++) {
        MinecraftInstance* instance = list->at(i);
        present.insert(instance->id());
        // On its way out: the list still has it, the interface no longer does.
        if (m_leaving.contains(instance->id()))
            continue;
        InstanceItem* item = old.take(instance->id());
        // An update can rebuild the instance object under the same id.
        if (item && item->instance() != instance) {
            replaced.append(item);
            item = nullptr;
        }
        if (!item) {
            // Back from the recycle bin: what the store knew about it is given back first.
            if (const auto back = m_restoring.take(instance->id()); back.pinned || !back.cover.isEmpty() || back.hasDetails)
                m_store->restore(instance->id(), back);
            if (const auto group = m_regroup.constFind(instance->id()); group != m_regroup.constEnd()) {
                const QString name = group.value();
                m_regroup.erase(group);
                list->setInstanceGroup(instance->id(), name);
            }
            item = new InstanceItem(instance, this);
            connect(item, &InstanceItem::changed, this, &Library::touchSoon);
            item->refreshDetails();
            added.append(item);
        }
        next.append(item);
        index.insert(instance->id(), item);
    }

    // The list has let go of what was taken away, so there is nothing left to hide.
    m_leaving.intersect(present);
    m_unsaved.removeIf([this](const std::pair<const QString&, QPointer<SettingsObject>&>& held) {
        if (m_leaving.contains(held.first))
            return false;
        if (held.second)
            held.second->resumeSave();
        return true;
    });

    const QList<InstanceItem*> gone = old.values() + replaced;
    // The list said something changed and none of it is anything the interface shows.
    if (added.isEmpty() && gone.isEmpty() && next == m_items)
        return;
    m_items = next;
    m_all = toVariants(m_items);
    m_byId = index;
    for (InstanceItem* item : gone) {
        emit itemRemoving(item);
        item->deleteLater();
    }
    for (InstanceItem* item : std::as_const(added))
        emit itemAdded(item);
    if (!added.isEmpty())
        m_packTimer.start();
    m_revision++;
    announce();
    emit runningChanged();
}

// Instances that arrive while the first load is still going are shown a few times a
// second, not once per handful, so a big library does not redo everything sixty times.
void Library::rowsArrived()
{
    if (loaded())
        rebuild();
    else if (!m_fillTimer.isActive())
        m_fillTimer.start(breather(120));
}

QString Library::missingFolder() const
{
    return QDir::toNativeSeparators(APPLICATION->instances()->missingMainDir());
}

void Library::lookForFolder()
{
    if (m_lookingForFolder || missingFolder().isEmpty())
        return;
    m_lookingForFolder = true;
    emit missingFolderChanged();
    APPLICATION->instances()->lookForFolders();
}

bool Library::loaded() const
{
    return APPLICATION->instances()->isLoaded();
}

int Library::expected() const
{
    return loaded() ? count() : APPLICATION->instances()->expectedCount();
}

// Tells everybody the library changed, and notes what that cost. Whoever listens decides the cost
// (a page that lists every instance redoes its list), and with a thousand instances it can be a
// large part of a second. The next announcements are spaced by what the last one took, so however
// many changes arrive, listening to them never takes more than a fifth of the time.
void Library::announce()
{
    QElapsedTimer cost;
    cost.start();
    emit changed();
    m_changeCostMs = static_cast<int>(std::min<qint64>(cost.elapsed(), 2000));
}

int Library::breather(int least) const
{
    return std::max(least, m_changeCostMs * 4);
}

void Library::touch()
{
    m_revision++;
    announce();
    emit invalidated();
}

void Library::touchSoon()
{
    // Not restarted while it runs: a stream of changes must not push the announcement away for ever.
    if (!m_touchTimer.isActive())
        m_touchTimer.start(breather(0));
}

void Library::detailsArrived()
{
    m_detailsTimer.start(breather(150));
}

QList<Listed*> Library::items() const
{
    QList<Listed*> out;
    out.reserve(m_items.size());
    for (InstanceItem* item : m_items)
        out.append(item);
    return out;
}

QVariantList Library::all() const
{
    return m_all;
}

QVariantList Library::pinned() const
{
    QList<InstanceItem*> out;
    for (InstanceItem* item : m_items) {
        if (item->pinned())
            out.append(item);
    }
    return toVariants(out);
}

QVariantList Library::running() const
{
    QList<InstanceItem*> out;
    for (InstanceItem* item : m_items) {
        if (item->running() || item->launching())
            out.append(item);
    }
    return toVariants(out);
}

QVariantList Library::updates() const
{
    QList<InstanceItem*> out;
    for (InstanceItem* item : m_items) {
        if (item->updateCount() > 0)
            out.append(item);
    }
    return toVariants(out);
}

int Library::totalPlaytime() const
{
    qint64 total = 0;
    for (InstanceItem* item : m_items)
        total += item->playtime();
    return static_cast<int>(total);
}

QVariantList Library::groups() const
{
    InstanceList* list = APPLICATION->instances();
    QHash<QString, int> counts;
    for (InstanceItem* item : m_items)
        counts[item->group()]++;

    QStringList names = list->getGroups();
    names.removeAll(QString());
    names = LibraryView::orderGroups(names, groupOrder());

    QVariantList out;
    auto add = [&](const QString& name) {
        const Store::GroupStyle style = m_store->groupStyle(name);
        out.append(QVariantMap{ { "name", name },
                                { "title", name.isEmpty() ? tr("Ungrouped") : name },
                                { "count", counts.value(name) },
                                { "icon", style.icon.isEmpty() ? QStringLiteral("folder") : style.icon },
                                { "color", style.color },
                                { "collapsed", list->isGroupCollapsed(name) } });
    };
    for (const QString& name : names)
        add(name);
    if (counts.contains(QString()))
        add(QString());
    return out;
}

QUrl Library::artUrl(const QString& name) const
{
    return QUrl(QStringLiteral("qrc:/portal/covers/%1.png").arg(name));
}

QUrl Library::defaultCoverFor(const QString& name) const
{
    Q_UNUSED(name);
    return {};
}

QColor Library::defaultCoverColorFor(const QString& name) const
{
    Q_UNUSED(name);
    return QColor(Qt::transparent);
}

QColor Library::coverColorFor(const QUrl& cover) const
{
    if (cover.scheme() != QLatin1String("qrc") || !cover.path().startsWith(QLatin1String("/portal/covers/")))
        return QColor(Qt::transparent);
    const QColor color = artColor(QFileInfo(cover.path()).completeBaseName());
    return color.isValid() ? color : QColor(Qt::transparent);
}

const Library::IconFacts& Library::iconFacts(const QString& key)
{
    const auto known = m_iconFacts.constFind(key);
    if (known != m_iconFacts.constEnd())
        return known.value();
    // Written down by an earlier run.
    const QString storeKey = QStringLiteral("iconFacts:") + key;
    const QJsonObject saved = m_store->value(storeKey).toObject();
    if (saved.contains(QLatin1String("sw"))) {
        IconFacts facts;
        facts.native = saved.value(QLatin1String("native")).toInt();
        facts.swatches = Poster::decode(saved.value(QLatin1String("sw")).toString());
        return *m_iconFacts.insert(key, facts);
    }
    static const IconFacts none;
    if (m_iconAsked.contains(key))
        return none;
    m_iconAsked.insert(key);
    // The icon is read here, on the thread that changes the icon list; only its colours are worked out elsewhere.
    int native = 0;
    QImage shrunk;
    {
        const QMutexLocker locked(&iconLock());
        const QIcon icon = APPLICATION->icons()->getIcon(key);
        for (const QSize& size : icon.availableSizes())
            native = std::max(native, std::max(size.width(), size.height()));
        if (native <= 0)
            native = icon.actualSize(QSize(256, 256)).width();
        const int side = std::clamp(native, 16, 64);
        shrunk = icon.pixmap(QSize(side, side)).toImage();
    }
    QPointer<Library> self(this);
    (void)QtConcurrent::run([self, key, storeKey, native, shrunk] {
        IconFacts facts;
        facts.native = native;
        facts.swatches = Poster::swatches(shrunk);
        QMetaObject::invokeMethod(
            qApp,
            [self, key, storeKey, facts] {
                if (!self || !self->m_iconAsked.remove(key))
                    return;
                self->m_iconFacts.insert(key, facts);
                self->m_store->setValue(storeKey, QJsonObject{ { QStringLiteral("native"), facts.native }, { QStringLiteral("sw"), Poster::encode(facts.swatches) } });
                for (InstanceItem* item : std::as_const(self->m_items)) {
                    if (item->iconKey() == key)
                        item->iconFactsArrived();
                }
                self->m_looks++;
                emit self->looksChanged();
            },
            Qt::QueuedConnection);
    });
    return none;
}

QVariantMap Library::posterFor(const QString& name, const QString& icon)
{
    QString key = icon;
    const QString scheme = QStringLiteral("image://icon/");
    if (key.startsWith(scheme)) {
        key = key.mid(scheme.size());
        if (const qsizetype query = key.indexOf(QLatin1Char('?')); query >= 0)
            key.truncate(query);
        key = QUrl::fromPercentEncoding(key.toUtf8());
    }
    const IconFacts& facts = iconFacts(key);
    const Poster::Colors made = Poster::colors(facts.swatches, name);
    return { { "ground", made.ground }, { "accent", made.accent }, { "plate", made.plate }, { "iconNative", facts.native } };
}

QVariant Library::pref(const QString& key, const QVariant& fallback) const
{
    const QJsonValue value = m_store->value(QStringLiteral("pref:") + key);
    return value.isUndefined() || value.isNull() ? fallback : value.toVariant();
}

void Library::setPref(const QString& key, const QVariant& value)
{
    m_store->setValue(QStringLiteral("pref:") + key, QJsonValue::fromVariant(value));
}

namespace {
const QString kAskedThisEvening = QStringLiteral("askedThisEvening");

QString evening()
{
    return QDateTime::currentDateTime().addSecs(-5 * 3600).date().toString(Qt::ISODate);
}
}  // namespace

bool Library::mayAsk(const QString& what) const
{
    if (!running().isEmpty())
        return false;
    const QJsonObject last = m_store->value(kAskedThisEvening).toObject();
    return last.value(QStringLiteral("on")).toString() != evening() || last.value(QStringLiteral("what")).toString() == what;
}

void Library::asked(const QString& what)
{
    m_store->setValue(kAskedThisEvening, QJsonObject{ { "on", evening() }, { "what", what } });
}

bool Library::screenshotCovers() const
{
    const QJsonValue value = m_store->value(QStringLiteral("screenshotCovers"));
    return value.isUndefined() ? true : value.toBool();
}

InstanceItem* Library::cast(QObject* object) const
{
    return qobject_cast<InstanceItem*>(object);
}

QObject* Library::byId(const QString& id) const
{
    return m_byId.value(id);
}

QObject* Library::lastPlayedItem() const
{
    InstanceItem* best = nullptr;
    for (InstanceItem* item : m_items) {
        if (item->lastPlayed() > 0 && (!best || item->lastPlayed() > best->lastPlayed()))
            best = item;
    }
    return best ? best : m_items.value(0);
}

void Library::downloadGameFiles(QObject* object)
{
    fetchGameFiles(cast(object), false);
}

void Library::repairGameFiles(QObject* object)
{
    fetchGameFiles(cast(object), true);
}

void Library::fetchGameFiles(InstanceItem* item, bool repair, bool quiet)
{
    if (!item || !item->instance() || item->fetching())
        return;
    if (item->running() || item->launching()) {
        if (!quiet)
            say(QStringLiteral("info"), tr("%1 is starting").arg(item->name()), tr("Its files will be downloaded as it starts."));
        return;
    }
    // The same rule the launcher has always had: Mojang's files are for people with an account.
    if (!APPLICATION->accounts()->anyAccountIsValid()) {
        if (!quiet)
            say(QStringLiteral("warning"), tr("Sign in first"), tr("The game files can only be downloaded with a Microsoft account added."));
        return;
    }
    const QList<Task::Ptr> steps = item->instance()->createUpdateTask();
    if (steps.isEmpty()) {
        if (!quiet)
            say(QStringLiteral("success"), tr("Nothing to download"), tr("%1 has everything it needs.").arg(item->name()));
        return;
    }
    MinecraftInstance* instance = item->instance();
    if (repair)
        instance->requestFullFileCheck();
    instance->takeFilesReplaced();
    auto* job = new SequentialTask(repair ? tr("Checking the game files") : tr("Downloading the game files"));
    // Which files those are is only known once the versions have been read.
    job->addTask(makeShared<MinecraftLoadAndCheck>(instance, Net::Mode::Online));
    for (const Task::Ptr& step : steps)
        job->addTask(step);
    QPointer<InstanceItem> guard(item);
    const QString name = item->name();
    m_fetches.insert(item->instanceId(), job);
    item->setFetching(true, 0, tr("Getting ready"));
    connect(job, &Task::progress, this, [guard](qint64 current, qint64 total) {
        if (guard && guard->fetching())
            guard->setFetching(true, total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0, guard->stage());
    });
    connect(job, &Task::status, this, [guard](const QString& status) {
        if (guard && guard->fetching())
            guard->setFetching(true, guard->progress(), status);
    });
    connect(job, &Task::finished, this, [job, guard, name, repair] {
        const bool ok = job->wasSuccessful();
        const bool stopped = job->getState() == Task::State::AbortedByUser;
        const int replaced = guard && guard->instance() ? guard->instance()->takeFilesReplaced() : 0;
        const QString reason = job->failReason();
        job->deleteLater();
        if (guard)
            guard->setFetching(false);
        if (stopped)
            return;
        if (ok && repair)
            say(QStringLiteral("success"), replaced > 0 ? tr("%1 is repaired").arg(name) : tr("Nothing to repair"),
                replaced == 0   ? tr("All game files of %1 are fine.").arg(name)
                : tr("%Ln files were missing or damaged and have been downloaded again.", "", replaced));
        else if (ok)
            say(QStringLiteral("success"), tr("%1 is ready to play").arg(name), tr("Every game file it needs is on this PC."));
        else
            say(QStringLiteral("error"), (repair ? tr("Could not repair the files of %1") : tr("Could not download the files of %1")).arg(name), reason.isEmpty() ? tr("Check the connection and try again.") : reason);
    });
    if (Activity* activity = Activity::current()) {
        QPointer<Library> self(this);
        Activity::Hooks hooks;
        hooks.retry = [self, guard, repair] {
            if (self && guard)
                self->fetchGameFiles(guard, repair);
        };
        activity->track(job, QStringLiteral("files"), (repair ? tr("Checking the files of %1") : tr("Downloading the files of %1")).arg(name), item->instanceId(), std::move(hooks));
    }
    job->start();
}

void Library::stopFetching(InstanceItem* item)
{
    if (!item)
        return;
    const QPointer<Task> job = m_fetches.take(item->instanceId());
    if (job && job->isRunning())
        job->abort();
    // what was fetched so far stays; the launch checks every file anyway
    item->setFetching(false);
}

void Library::stageLaunch(QObject* object, const QString& state, double progress, const QString& stage)
{
#ifdef LAUNCHER_UI_DRIVER
    InstanceItem* item = cast(object);
    if (item && UiDriver::requested())
        item->stageLaunch(state, progress, stage);
#else
    Q_UNUSED(object)
    Q_UNUSED(state)
    Q_UNUSED(progress)
    Q_UNUSED(stage)
#endif
}

void Library::togglePinned(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item)
        return;
    m_store->setPinned(item->instanceId(), !item->pinned());
    item->notifyPinned();
    touch();
}

void Library::remove(QObject* object)
{
    if (InstanceItem* item = cast(object))
        askFirst({ item });
}

void Library::removeSure(const QStringList& ids)
{
    QList<InstanceItem*> going;
    for (const QString& id : ids) {
        if (InstanceItem* item = itemFor(id))
            going.append(item);
    }
    if (going.size() == 1) {
        takeAway(going.first(), false);
        return;
    }
    const int batch = ++m_lastRemoval;
    for (InstanceItem* item : std::as_const(going))
        takeAway(item, false, batch);
}

// Undo and the recycle bin are there for an ordinary instance. One somebody has lived in is worth a question.
void Library::askFirst(const QList<InstanceItem*>& items)
{
    struct Place {
        QString root;
        QString game;
    };
    QStringList ids;
    QList<Place> places;
    QString name;
    for (InstanceItem* item : items) {
        if (!item->instance() || item->running() || item->launching() || m_lookingInto.contains(item->instanceId()))
            continue;
        ids.append(item->instanceId());
        name = item->name();
        places.append({ item->instance()->instanceRoot(), item->instance()->gameRoot() });
        m_lookingInto.insert(item->instanceId());
    }
    if (ids.isEmpty())
        return;
    // That one has a question of its own, with more at stake.
    if (ids.size() == 1 && !SharedWorlds::onlyIn(ids.first()).isEmpty()) {
        m_lookingInto.remove(ids.first());
        removeSure(ids);
        return;
    }
    QPointer<Library> self(this);
    (void)QtConcurrent::run([self, ids, places, name] {
        Stake::Inside inside;
        for (const Place& place : places)
            inside.add(Stake::look(place.root, place.game));
        QMetaObject::invokeMethod(
            qApp,
            [self, ids, name, inside] {
                if (!self)
                    return;
                for (const QString& id : ids)
                    self->m_lookingInto.remove(id);
                if (inside.nothing())
                    self->removeSure(ids);
                else
                    emit self->muchInside(ids, name, Stake::said(inside, ids.size() > 1));
            },
            Qt::QueuedConnection);
    });
}

void Library::lookInside(const QString& instanceId)
{
    InstanceItem* item = itemFor(instanceId);
    if (!item || !item->instance())
        return;
    QPointer<Library> self(this);
    (void)QtConcurrent::run([self, instanceId, root = item->instance()->instanceRoot(), game = item->instance()->gameRoot()] {
        const Stake::Inside inside = Stake::look(root, game);
        QMetaObject::invokeMethod(
            qApp,
            [self, instanceId, inside] {
                if (self)
                    emit self->lookedInside(instanceId, Stake::said(inside));
            },
            Qt::QueuedConnection);
    });
}

void Library::removeAnyway(const QString& instanceId, bool forGood)
{
    m_sureOf.insert(instanceId);
    takeAway(itemFor(instanceId), forGood);
    m_sureOf.remove(instanceId);
}

void Library::removeForGood(QObject* object)
{
    takeAway(cast(object), true);
}

// The row leaves at once. Moving the folder to the recycle bin (or deleting it) can
// take seconds, so it runs on another thread, and the instance list finds out from
// the folder itself afterwards. Until then the instance is only hidden here.
void Library::takeAway(InstanceItem* item, bool forGood, int batch)
{
    if (!item || !item->instance() || item->running() || item->launching())
        return;
    BaseInstance* instance = item->instance();
    // Its files are being moved this very moment.
    if (FolderSwap::underWay(instance->instanceRoot())) {
        emit removeFailed(item->name());
        return;
    }
    if (!m_sureOf.contains(item->instanceId())) {
        if (const QStringList worlds = SharedWorlds::onlyIn(item->instanceId()); !worlds.isEmpty()) {
            emit worldsAtStake(item->instanceId(), item->name(), worlds, forGood);
            return;
        }
    }
    Leaving job;
    job.id = item->instanceId();
    if (m_leaving.contains(job.id))
        return;
    stopFetching(item);
    job.name = item->name();
    job.group = item->group();
    job.root = instance->instanceRoot();
    job.shortcuts = instance->shortcuts();
    job.entry = m_store->entry(job.id);
    job.forGood = forGood;
    job.batch = batch;
    if (batch != 0)
        m_batches[batch].pending++;

    // As the list does before it deletes: out of its group first, so a group left empty goes with it.
    APPLICATION->instances()->setInstanceGroup(job.id, QString());
    m_leaving.insert(job.id);
    instance->settings()->suspendSave();
    m_unsaved.insert(job.id, instance->settings());
    emit leaving(job.id);
    rebuild();

    QPointer<Library> self(this);
    (void)QtConcurrent::run([self, job] {
        bool ok = false;
        QString trashPath;
        QList<QPair<QString, QString>> shortcuts;
        if (job.forGood) {
            FS::deletePath(job.root);
            ok = !QDir(job.root).exists();
        } else {
            // Whoever watched the folder lets go of it a moment after it was said to leave.
            ok = Bin::toBin(job.root, &trashPath);
            for (int again = 0; !ok && again < 4 && QDir(job.root).exists(); ++again) {
                QThread::msleep(200);
                ok = Bin::toBin(job.root, &trashPath);
            }
        }
        if (ok) {
            // A shortcut to an instance that is gone is of no use; one the bin will not take is deleted.
            for (const ShortcutData& shortcut : job.shortcuts) {
                QString where;
                if (!job.forGood && Bin::toBin(shortcut.filePath, &where))
                    shortcuts.append({ shortcut.filePath, where });
                else
                    FS::deletePath(shortcut.filePath);
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, job, ok, trashPath, shortcuts] {
                if (self)
                    self->leavingDone(job, ok, trashPath, shortcuts);
            },
            Qt::QueuedConnection);
    });
}

void Library::leavingDone(const Leaving& job, bool ok, const QString& trashPath, const QList<QPair<QString, QString>>& shortcuts)
{
    // A removal of many says so once, when the last of them is over.
    auto batchStep = [this, &job](bool went) {
        if (job.batch == 0)
            return;
        Batch& batch = m_batches[job.batch];
        batch.pending--;
        if (went) {
            batch.done++;
            batch.lastName = job.name;
        }
        if (batch.pending > 0)
            return;
        const Batch over = m_batches.take(job.batch);
        if (over.done == 1)
            emit removed(over.lastName, job.batch);
        else if (over.done > 1)
            emit removed(tr("%1 instances").arg(over.done), job.batch);
    };
    if (!ok) {
        // Nothing was deleted, so it comes back as it was, and the person is told.
        m_leaving.remove(job.id);
        APPLICATION->instances()->setInstanceGroup(job.id, job.group);
        rebuild();
        if (job.forGood)
            emit removeFailed(job.name);
        else
            emit removeBlocked(job.id, job.name);
        batchStep(false);
        return;
    }
    m_store->forget(job.id);
    Care::Housekeeper::forget(job.root);
    m_sizes.remove(job.id);
    if (auto* sync = Sync::Service::instance())
        sync->forget(job.id);
    // The pin, cover and group are given back if this is undone.
    const int removal = job.forGood ? 0 : job.batch != 0 ? job.batch : ++m_lastRemoval;
    if (removal != 0)
        m_trashed.append({ job.id, job.name, job.group, job.root, trashPath, shortcuts, job.entry, removal });
    emit leftLibrary(job.id, job.name, removal);
    if (job.batch == 0)
        emit removed(job.name, removal);
    batchStep(true);
}

bool Library::trashWorks() const
{
    return !Bin::refusing();
}

void Library::setTrashWorks(bool works)
{
    if (works == trashWorks())
        return;
#ifdef LAUNCHER_UI_DRIVER
    if (!UiDriver::requested())
        return;
    Bin::setRefusing(!works);
    emit trashWorksChanged();
#endif
}

bool Library::undoRemove(int removal)
{
    if (removal == 0 && !m_trashed.isEmpty())
        removal = m_trashed.last().removal;
    // Every instance of it when many went together.
    QList<Trashed> going;
    m_trashed.removeIf([&going, removal](const Trashed& gone) {
        if (gone.removal != removal)
            return false;
        going.append(gone);
        return true;
    });
    if (going.isEmpty())
        return false;

    bool regained = false;
    int returned = 0;
    for (const Trashed& back : std::as_const(going)) {
        // Out of the bin and back where it was: on the same drive that is a rename.
        if (back.trashPath.isEmpty() || QDir(back.root).exists() || !QFile::rename(back.trashPath, back.root)) {
            qWarning() << "Moving" << back.trashPath << "back to" << back.root << "failed";
            emit undoFailed(back.name);
            continue;
        }
        for (const auto& [where, binned] : back.shortcuts) {
            if (!QFileInfo::exists(where))
                QFile::rename(binned, where);
        }
        returned++;
        m_restoring.insert(back.id, back.entry);
        if (!back.group.isEmpty())
            m_regroup.insert(back.id, back.group);
        // Undone before the list had noticed it was gone: it never left the list, only this view.
        regained = m_leaving.remove(back.id) || regained;
    }
    if (regained)
        rebuild();
    return returned > 0;
}

void Library::setGroup(QObject* object, const QString& group)
{
    InstanceItem* item = cast(object);
    if (!item)
        return;
    APPLICATION->instances()->setInstanceGroup(item->instanceId(), group);
    item->notifyChanged();
}

void Library::setGroupMany(const QVariantList& instances, const QString& group)
{
    InstanceList* list = APPLICATION->instances();
    for (const QVariant& value : instances) {
        if (InstanceItem* item = cast(value.value<QObject*>()); item && item->group() != group) {
            list->setInstanceGroup(item->instanceId(), group);
            item->notifyChanged();
        }
    }
}

void Library::setPinnedMany(const QVariantList& instances, bool pinned)
{
    bool any = false;
    for (const QVariant& value : instances) {
        InstanceItem* item = cast(value.value<QObject*>());
        if (!item || item->pinned() == pinned)
            continue;
        m_store->setPinned(item->instanceId(), pinned);
        item->notifyPinned();
        any = true;
    }
    if (any)
        touch();
}

void Library::removeMany(const QVariantList& instances)
{
    QList<InstanceItem*> going;
    for (const QVariant& value : instances) {
        if (InstanceItem* item = cast(value.value<QObject*>()))
            going.append(item);
    }
    askFirst(going);
}

QStringList Library::groupOrder() const
{
    QStringList order;
    for (const QJsonValue& name : m_store->value(QStringLiteral("groupOrder")).toArray())
        order.append(name.toString());
    return order;
}

void Library::moveGroup(const QString& group, int to)
{
    if (group.isEmpty())
        return;
    QStringList shown = APPLICATION->instances()->getGroups();
    shown.removeAll(QString());
    shown = LibraryView::orderGroups(shown, groupOrder());
    const QStringList next = LibraryView::moveInOrder(shown, group, to);
    if (next == shown)
        return;
    m_store->setValue(QStringLiteral("groupOrder"), QJsonArray::fromStringList(next));
    touch();
}

// Sizes are measured on another thread the first time something asks, then kept for the
// session; an instance that was just played is measured again the next time.
void Library::wantSizes()
{
    if (m_measuring)
        return;
    QList<QPair<QString, QString>> roots;
    for (InstanceItem* item : std::as_const(m_items)) {
        if (!m_sizes.contains(item->instanceId()) && item->instance())
            roots.append({ item->instanceId(), item->instance()->instanceRoot() });
    }
    if (roots.isEmpty())
        return;
    m_measuring = true;
    emit sizesChanged();
    QPointer<Library> self(this);
    (void)QtConcurrent::run([self, roots] {
        QHash<QString, double> found;
        for (const auto& [id, root] : roots) {
            qint64 total = 0;
            QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                if (::Leaving::begun())
                    return;
                it.next();
                total += it.fileInfo().size();
            }
            found.insert(id, static_cast<double>(total));
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, found] {
                if (!self)
                    return;
                self->m_measuring = false;
                for (auto it = found.cbegin(); it != found.cend(); ++it) {
                    self->m_sizes.insert(it.key(), it.value());
                    if (InstanceItem* item = self->m_byId.value(it.key()))
                        item->notifySize();
                }
                emit self->sizesChanged();
                emit self->invalidated();
            },
            Qt::QueuedConnection);
    });
}

void Library::rename(QObject* object, const QString& name)
{
    InstanceItem* item = cast(object);
    // A name is one line: a line break or a tab pasted in becomes a space.
    const QString clean = name.simplified();
    if (!item || !item->instance() || clean.isEmpty() || clean == item->name())
        return;
    item->instance()->setName(clean);
    item->notifyCover();
}

void Library::setIcon(QObject* object, const QUrl& icon)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance())
        return;
    QString key;
    if (icon.scheme() == QLatin1String("image")) {
        key = icon.path().mid(1);
    } else if (icon.isLocalFile()) {
        // A picture from disk becomes a custom icon named after the file and what is in it. One
        // already in the icons folder is used as it is.
        const QFileInfo file(icon.toLocalFile());
        if (QDir(file.absolutePath()) == QDir(APPLICATION->icons()->getDirectory())) {
            key = file.completeBaseName();
        } else {
            QFile picture(file.absoluteFilePath());
            if (!picture.open(QIODevice::ReadOnly))
                return;
            key = iconCopyKey(file.completeBaseName(), picture.readAll());
            APPLICATION->icons()->installIcon(file.absoluteFilePath(), key + QLatin1Char('.') + file.suffix());
        }
    }
    if (key.isEmpty())
        return;
    item->instance()->setIconKey(key);
    item->bumpIcon();
}

void Library::setCover(QObject* object, const QUrl& cover)
{
    InstanceItem* item = cast(object);
    if (!item)
        return;
    QString value;
    if (cover.scheme() == QLatin1String("qrc")) {
        value = QStringLiteral("art:") + QFileInfo(cover.path()).completeBaseName();
    } else if (cover.isLocalFile()) {
        const QFileInfo source(cover.toLocalFile());
        // The newest screenshot is what the automatic cover already shows, so
        // choosing it again (undoing a change, say) goes back to automatic.
        if (item->shotIsUsable() && source.absoluteFilePath() == item->screenshotPath()) {
            m_store->setCover(item->instanceId(), QString());
            item->notifyCover();
            return;
        }
        // Keep our own copy, so the cover survives the original being moved or deleted. Each picture
        // gets its own name, so the one it replaces is still there to go back to.
        QFile picture(source.absoluteFilePath());
        if (!picture.open(QIODevice::ReadOnly))
            return;
        const QByteArray bytes = picture.readAll();
        picture.close();
        const QString dir = FS::PathCombine(APPLICATION->dataRoot(), "covers");
        FS::ensureFolderPathExists(dir);
        const QString target = FS::PathCombine(dir, coverCopyName(item->instanceId(), source.suffix(), bytes));
        if (source.absoluteFilePath() != QFileInfo(target).absoluteFilePath()) {
            QFile::remove(target);
            if (!QFile::copy(source.absoluteFilePath(), target))
                return;
        }
        value = target;
    }
    m_store->setCover(item->instanceId(), value);
    item->notifyCover();
}

// After an instance was copied: whether the copy still shares folders with the first one.
static void sayWhatACopyShares(const QString& copyGameRoot, const QString& original)
{
    const QStringList shared = InstanceCopyTask::linkedFolders(copyGameRoot);
    if (!shared.isEmpty())
        say(QStringLiteral("warning"), QCoreApplication::translate("Portal::InstanceTransfer", "The copy shares folders with %1").arg(original),
            QCoreApplication::translate("Portal::InstanceTransfer", "Both use the same files there, because these folders are links: %1. A change in one changes the other.")
                .arg(QLocale().createSeparatedList(shared)));
}

void Library::finishCopy(const QString& fromId, InstanceItem* made)
{
    if (!made || !made->instance())
        return;
    // The copy task takes the whole folder. The sets kept for "go back" are hard links in the
    // original and would be full files in the copy, which has not been played yet anyway.
    (void)QtConcurrent::run([sets = GoodSets::rootFor(made->instance()->instanceRoot())] { QDir(sets).removeRecursively(); });
    if (const InstanceItem* original = itemFor(fromId))
        sayWhatACopyShares(made->instance()->gameRoot(), original->name());
    const QString cover = m_store->cover(fromId);
    if (cover.startsWith(QLatin1String("art:"))) {
        m_store->setCover(made->instanceId(), cover);
        made->notifyCover();
    } else if (!cover.isEmpty()) {
        // A picture of its own: the other one goes when its instance does.
        setCover(made, QUrl::fromLocalFile(cover));
    }
}

void Library::setCollapsed(const QString& group, bool collapsed)
{
    APPLICATION->instances()->on_GroupStateChanged(group, collapsed);
    touch();
}

void Library::setGroupStyle(const QString& group, const QString& icon, const QString& color)
{
    m_store->setGroupStyle(group, { icon, color });
    touch();
}

void Library::renameGroup(const QString& from, const QString& to)
{
    if (from == to)
        return;
    m_store->renameGroup(from, to);
    APPLICATION->instances()->renameGroup(from, to);
    // A renamed group keeps its place.
    QStringList order = groupOrder();
    if (const qsizetype at = order.indexOf(from); at >= 0) {
        order[at] = to;
        m_store->setValue(QStringLiteral("groupOrder"), QJsonArray::fromStringList(order));
    }
    touch();
}

void Library::deleteGroup(const QString& group)
{
    m_store->renameGroup(group, QString());
    APPLICATION->instances()->deleteGroup(group);
    touch();
}

void Library::openFolder(QObject* object)
{
    InstanceItem* item = cast(object);
    if (item && item->instance())
        DesktopServices::openPath(item->instance()->instanceRoot());
}

void Library::create(const QVariantMap& spec)
{
    // What is said about one that did not start would reach whoever waits for the one under way.
    const bool busy = m_creating;
    if (const QString why = begin(spec); !why.isEmpty() && !busy)
        emit createFailed(why);
}

QString Library::begin(const QVariantMap& spec)
{
    if (m_creating)
        return tr("Another instance is being created. Try again when it is done.");

    const QString from = spec.value("from").toString();
    // A name is one line, and one of only spaces is no name.
    QString name = spec.value("name").toString().simplified();
    // A pack brings its own name; everything else needs one.
    if (name.isEmpty() && from != QLatin1String("file")) {
        return tr("The instance needs a name.");
    }

    InstanceTask* task = nullptr;
    QString iconFallback = QStringLiteral("default");
    m_createFromFile = false;
    if (from == QLatin1String("instance")) {
        InstanceItem* source = m_byId.value(spec.value("sourceId").toString());
        if (!source || !source->instance()) {
            return tr("The instance to copy is no longer in the library.");
        }
        if (source->running() || source->launching()) {
            return tr("%1 is running. Stop it before copying it.").arg(source->name());
        }
        InstanceCopyPrefs prefs;
        prefs.copySaves = spec.value("copyWorlds", true).toBool();
        // A copy starts its own count of hours.
        prefs.keepPlaytime = false;
        auto* copy = new InstanceCopyTask(source->instance(), prefs);
        copy->setTestNote(spec.value("testNote").toByteArray());
        task = copy;
        iconFallback = source->iconKey();
    } else if (from == QLatin1String("file")) {
        // A file on this PC, an address to download a pack from, or a CurseForge share code.
        const QString file = spec.value("file").toString().trimmed();
        const PlayFlow::Pasted read = PlayFlow::readPasted(file);
        QUrl source;
        if (read.kind == PlayFlow::Pasted::Kind::ShareCode) {
            source = QUrl(PlayFlow::shareCodeDownload(read.id));
            if (name.isEmpty())
                name = tr("Shared CurseForge pack");
        } else if (read.kind == PlayFlow::Pasted::Kind::PackUrl) {
            source = QUrl(read.id);
            if (name.isEmpty())
                name = QFileInfo(source.path()).completeBaseName();
            if (name.isEmpty())
                name = tr("Imported pack");
        } else if (!file.isEmpty() && QFileInfo::exists(file)) {
            source = QUrl::fromLocalFile(file);
        } else {
            return file.contains(QStringLiteral("://")) ? tr("That link is not a pack Portal can create an instance from.") : tr("The file could not be found.");
        }
        // Only one install at a time can have its questions answered in the window.
        if (Discovery::Prompts::active()) {
            return tr("Another pack is being installed. Try again when it is done.");
        }
        // Without a name of its own it is called what the file is called.
        if (name.isEmpty())
            name = QFileInfo(file).completeBaseName();
        // A share code comes from CurseForge itself, as the classic import treats it.
        task = new InstanceImportTask(source, read.kind == PlayFlow::Pasted::Kind::ShareCode, nullptr);
        m_createFromFile = true;
    } else {
        Meta::Index* index = APPLICATION->metadataIndex();
        const QString mcId = spec.value("mcVersion").toString();
        const Meta::VersionList::Ptr games = index->get(QStringLiteral("net.minecraft"));
        // getVersion() would invent an empty entry for a version nobody has heard of.
        if (!games->hasVersion(mcId)) {
            return tr("Minecraft %1 is not in the version list. Wait for the list to load and try again.").arg(mcId);
        }
        const BaseVersion::Ptr game = games->getVersion(mcId);

        const QString loaderUid = Catalog::loaderUid(spec.value("loader").toString());
        if (loaderUid.isEmpty()) {
            task = new VanillaCreationTask(game);
        } else {
            const Meta::VersionList::Ptr loaders = index->get(loaderUid);
            const QString loaderVersion = spec.value("loaderVersion").toString();
            if (!loaders->hasVersion(loaderVersion)) {
                return tr("%1 %2 is not in the version list. Wait for the list to load and try again.").arg(spec.value("loader").toString(), loaderVersion);
            }
            task = new VanillaCreationTask(game, loaderUid, loaders->getVersion(loaderVersion));
        }
    }

    // The icon arrives as image://icon/<key>, the same url the interface shows.
    const QUrl iconUrl = spec.value("icon").toUrl();
    QString iconKey = iconUrl.scheme() == QLatin1String("image") ? iconUrl.path().mid(1) : iconUrl.toString();
    if (iconKey.isEmpty() || APPLICATION->icons()->getIconIndex(iconKey) < 0)
        iconKey = iconFallback;

    if (!name.isEmpty())
        task->setName(name);
    task->setIcon(iconKey);
    // The dialog closes once the instance exists. Its game files (hundreds of MB for a new version) come
    // afterwards in the background, with their progress on its card, instead of behind a spinning button.
    const bool fetchAfter = APPLICATION->settings()->get("DownloadGameFilesDuringInstanceCreation").toBool();
    task->setFetchGameFiles(false);
    task->setGroup(spec.value("group").toString());
    m_createMemoryMb = spec.value("memoryMb").toInt();

    Task* staged = APPLICATION->instances()->wrapInstanceTask(task);
    if (m_createFromFile) {
        filePrompts().blocked = 0;
        filePrompts().leftOut.clear();
        filePrompts().library = this;
        filePrompts().packName = name;
        Discovery::Prompts::setActive(&filePrompts());
    }
    const QString copyOf = from == QLatin1String("instance") ? spec.value("sourceId").toString() : QString();
    connect(staged, &Task::succeeded, this, [this, fetchAfter, copyOf] {
        InstanceItem* item = m_byId.value(m_createdId);
        const QStringList leftOut = m_createFromFile ? filePrompts().leftOut : QStringList();
        finishCreating();
        if (item) {
            applyAfterCreate(item);
            if (!copyOf.isEmpty())
                finishCopy(copyOf, item);
            // the files start first, so what is said about the new instance can say they are coming
            if (fetchAfter)
                fetchGameFiles(item, false, true);
            emit created(item);
            if (!leftOut.isEmpty()) {
                QStringList names = leftOut.mid(0, 5);
                if (leftOut.size() > names.size())
                    names.append(QStringLiteral("\u2026"));
                say(QStringLiteral("info"), tr("%Ln optional files of the pack are not in it", "", static_cast<int>(leftOut.size())),
                    tr("CurseForge only gives these out on its own site: %1").arg(names.join(QStringLiteral(", "))));
            }
        } else {
            emit createFailed(tr("The instance was created but could not be found in the library."));
        }
    });
    connect(staged, &Task::failed, this, [this](const QString& reason) {
        const int blocked = m_createFromFile ? filePrompts().blocked : 0;
        finishCreating();
        if (blocked > 0)
            emit createFailed(blocked == 1 ? tr("This pack needs a file that CurseForge only gives out on its own site. Install the pack from Discover, "
                                                "which walks you through it.")
                                           : tr("This pack needs %1 files that CurseForge only gives out on its own site. Install the pack from Discover, "
                                                "which walks you through them.").arg(blocked));
        else
            emit createFailed(reason);
    });
    connect(staged, &Task::aborted, this, [this] {
        const int blocked = m_createFromFile ? filePrompts().blocked : 0;
        finishCreating();
        if (blocked > 0)
            emit createFailed(blocked == 1 ? tr("This pack needs a file that CurseForge only gives out on its own site. Install the pack from Discover, "
                                                "which walks you through it.")
                                           : tr("This pack needs %1 files that CurseForge only gives out on its own site. Install the pack from Discover, "
                                                "which walks you through them.").arg(blocked));
        else
            emit createFailed(tr("Creating the instance was cancelled."));
    });
    connect(staged, &Task::finished, staged, &QObject::deleteLater);
    connect(staged, &Task::progress, this, [this](qint64 current, qint64 total) {
        m_createProgress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
        emit createProgressChanged();
    });
    connect(staged, &Task::status, this, [this](const QString& status) {
        m_createStage = status;
        emit createProgressChanged();
    });

    m_creation = staged;
    m_createProgress = 0;
    m_createStage.clear();
    emit createProgressChanged();
    m_creating = true;
    m_createdId.clear();
    emit creatingChanged();
    if (Activity* activity = Activity::current()) {
        const QString title = from == QLatin1String("instance") ? tr("Copying into %1").arg(name)
                              : from == QLatin1String("file")   ? tr("Importing %1").arg(name)
                                                                : tr("Creating %1").arg(name);
        QPointer<Library> self(this);
        Activity::Hooks hooks;
        hooks.cancel = [self, guard = QPointer<Task>(staged)] {
            if (self && guard && self->m_creation == guard)
                self->cancelCreate();
        };
        hooks.again = [self, spec] { return self ? self->begin(spec) : QString(); };
        activity->track(staged, from == QLatin1String("file") ? QStringLiteral("pack") : QStringLiteral("create"), title, {}, std::move(hooks));
    }
    staged->start();
    return {};
}

// What the dialog's advanced part asked for that only an instance that exists can take.
void Library::applyAfterCreate(InstanceItem* item)
{
    if (m_createMemoryMb <= 0 || !item->instance())
        return;
    SettingsObject* settings = item->instance()->settings();
    settings->set("OverrideMemory", true);
    settings->set("MaxMemAlloc", m_createMemoryMb);
    // The least it starts with never sits above the most it may take.
    if (settings->get("MinMemAlloc").toInt() > m_createMemoryMb)
        settings->set("MinMemAlloc", m_createMemoryMb);
}

bool Library::cancelCreate()
{
    // For good: a plain abort can mean "skip" to the step it reaches.
    return m_creation && APPLICATION->instances()->cancelInstanceTask(m_creation);
}

void Library::finishCreating()
{
    if (m_createFromFile && Discovery::Prompts::active() == &filePrompts())
        Discovery::Prompts::setActive(nullptr);
    m_createFromFile = false;
    if (!m_creating)
        return;
    m_creating = false;
    emit creatingChanged();
}

void Library::activityChangedFor(InstanceItem* item)
{
    // A game that ran has written worlds and logs, so its size is measured again when next asked.
    if (item && item->running() && m_sizes.remove(item->instanceId()))
        item->notifySize();
    if (item && !item->running())
        asideEnded(item);
    emit runningChanged();
}

}  // namespace Portal
