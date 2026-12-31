// SPDX-License-Identifier: GPL-3.0-only
// The part of Storage that puts instances away, brings them back, and says where room is to be had.
#include "SettingsStorage.h"
#include "SystemWords.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <QThread>
#include <QUrl>
#include <QtConcurrentRun>

#include <algorithm>

#include "ActivityLedger.h"
#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "InstanceWorlds.h"
#include "Leaving.h"
#include "SafeNames.h"
#include "ShellApp.h"
#include "ShellBin.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "archive/Staging.h"
#include "care/Housekeeper.h"
#include "discover/DiscoverFetch.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/WorldBackup.h"
#include "minecraft/sync/SyncService.h"
#include "net/ApiRequest.h"
#include "net/ChecksumValidator.h"
#include "net/ContentCache.h"
#include "net/NetJob.h"
#include "net/Online.h"
#include "net/SizeValidator.h"
#include "portalsettings/DiskScan.h"
#include "store/StoreKeeper.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

using PortalSettings::ArchiveInfo;
using PortalSettings::ArchiveRestore;
using PortalSettings::ElsewhereFile;
namespace MissingFiles = PortalSettings::MissingFiles;

namespace {

// Archives, restores and looks for missing files under way, by instance or archive id, against their line on the
// activity list.
constexpr const char* kLedger = "portalLedger";

// What was found out about an instance holds for this long. The archive itself looks at every file again.
constexpr qint64 kFresh = 10 * 60 * 1000;
constexpr qint64 kFreshOffline = 60 * 1000;
// Less than this is not worth a player's time.
constexpr qint64 kWorthIt = 100 * 1000 * 1000;
// How many instances nobody plays are looked at closely, the biggest first.
constexpr int kLookedAt = 5;
// Beside the archive the drive needs some room for everything else.
constexpr qint64 kSpare = 64 * 1000 * 1000;

using Stop = std::shared_ptr<std::atomic_bool>;

void ledgerAdd(QObject* owner, const QString& id, const QString& title, Activity::Hooks hooks, const QString& state = QStringLiteral("running"))
{
    Activity* activity = Activity::current();
    if (!activity)
        return;
    QVariantMap jobs = owner->property(kLedger).toMap();
    // One that failed before and is tried again.
    if (const QString old = jobs.value(id).toString(); !old.isEmpty())
        activity->drop(old);
    jobs.insert(id, activity->add(QStringLiteral("archive"), title, {}, std::move(hooks), state));
    owner->setProperty(kLedger, jobs);
}

QString ledgerJob(const QObject* owner, const QString& id)
{
    return owner->property(kLedger).toMap().value(id).toString();
}

QString ledgerTake(QObject* owner, const QString& id)
{
    QVariantMap jobs = owner->property(kLedger).toMap();
    const QString job = jobs.take(id).toString();
    owner->setProperty(kLedger, jobs);
    return job;
}

// Done when reason is empty.
void ledgerEnd(QObject* owner, const QString& id, const QString& reason = {})
{
    const QString job = ledgerTake(owner, id);
    Activity* activity = Activity::current();
    if (!activity || job.isEmpty())
        return;
    if (reason.isEmpty())
        activity->succeed(job);
    else
        activity->fail(job, reason);
}

// Stopped, or never begun: there is nothing to say about it.
void ledgerDrop(QObject* owner, const QString& id)
{
    const QString job = ledgerTake(owner, id);
    if (Activity* activity = Activity::current(); activity && !job.isEmpty())
        activity->drop(job);
}

QString sized(qint64 bytes)
{
    return QLocale().formattedDataSize(std::max<qint64>(0, bytes), 1, QLocale::DataSizeSIFormat);
}

// The folder itself may not be there yet.
PortalSettings::DriveInfo driveOf(const QString& folder)
{
    QString there = folder;
    while (!QFileInfo::exists(there)) {
        const QString up = QFileInfo(there).absolutePath();
        if (up == there)
            break;
        there = up;
    }
    return PortalSettings::driveOf(there);
}

void on(QObject* context, std::function<void()> work)
{
    QMetaObject::invokeMethod(context, std::move(work), Qt::QueuedConnection);
}

// Reading whole instances for a list nobody asked to hurry for: whatever else the PC does goes first.
class Unhurried {
   public:
    explicit Unhurried(bool on) : m_on(on), m_before(QThread::currentThread()->priority())
    {
        if (m_on)
            QThread::currentThread()->setPriority(QThread::LowestPriority);
    }
    ~Unhurried()
    {
        if (m_on)
            QThread::currentThread()->setPriority(m_before == QThread::InheritPriority ? QThread::NormalPriority : m_before);
    }
    Unhurried(const Unhurried&) = delete;
    Unhurried& operator=(const Unhurried&) = delete;

   private:
    bool m_on;
    QThread::Priority m_before;
};

QStringList titlesOf(const QList<ElsewhereFile>& files)
{
    QStringList names;
    for (const ElsewhereFile& file : files)
        names.append(file.title());
    names.sort(Qt::CaseInsensitive);
    return names;
}

}  // namespace

qint64 Storage::Prepared::leftOut() const
{
    qint64 bytes = 0;
    for (const ElsewhereFile& file : elsewhere)
        bytes += file.size;
    return bytes;
}

void Storage::setWorking(const QString& id, double progress)
{
    m_working.insert(id, progress);
    if (Activity* activity = Activity::current())
        activity->setProgress(ledgerJob(this, id), progress > 0 ? progress : -1);
    emit workingChanged();
}

void Storage::finishWork(const QString& id)
{
    m_working.remove(id);
    m_stoppedFetches.remove(id);
    emit workingChanged();
}

void Storage::reloadArchives()
{
    reloadArchives({});
}

void Storage::reloadArchives(std::function<void()> then)
{
    struct Listed {
        QList<ArchiveInfo> archives;
    };
    const QString folder = PortalSettings::archiveFolder(APPLICATION->dataRoot());
    // While that folder is not there its name still goes along: a restore then says which one is missing.
    const QString missing = APPLICATION->instances()->missingMainDir();
    const QString instances = missing.isEmpty() ? APPLICATION->instances()->primaryDir() : missing;
    Discovery::offThread<Listed>(
        this, [folder, instances] { return Listed{ PortalSettings::listArchives(folder, instances) }; },
        [this, then = std::move(then)](const Listed& listed) {
            m_archives = listed.archives;
            // A restore that was cut off leaves gigabytes nobody would find, and so does a delete.
            QSet<QString> folders;
            for (const ArchiveInfo& info : std::as_const(m_archives))
                folders.insert(info.instancesDir);
            for (const QString& root : instanceRoots())
                folders.insert(QFileInfo(root).absolutePath());
            folders.remove(QString());
            (void)QtConcurrent::run([folders] {
                for (const QString& one : folders) {
                    MMCZip::Staging::settle(one);
                    FS::clearDeleted(one);
                }
            });
            emit archivesChanged();
            emit measured();
            if (then)
                then();
        });
}

// ---- What the sites have

void Storage::askSites(const QList<ElsewhereFile>& files, std::function<void(const QList<ElsewhereFile>&, bool)> done)
{
    struct Round {
        QByteArray modrinth;
        QByteArray curseforge;
        int open = 0;
        bool answered = false;
    };
    const QByteArray modrinth = PortalSettings::modrinthQuestion(files);
    // CurseForge answers nobody without a key.
    const QByteArray curseforge = APPLICATION->getFlameAPIKey().isEmpty() && Discovery::standInBase().isEmpty() ? QByteArray()
                                                                                                               : PortalSettings::curseforgeQuestion(files);
    auto round = std::make_shared<Round>();
    round->open = (modrinth.isEmpty() ? 0 : 1) + (curseforge.isEmpty() ? 0 : 1);
    if (round->open == 0) {
        done(files, files.isEmpty());
        return;
    }
    const auto answered = [this, round, files, done = std::move(done)] {
        if (--round->open > 0)
            return;
        // A long list of versions is a long answer.
        Discovery::offThread<QList<ElsewhereFile>>(
            this,
            [round, files] {
                QList<ElsewhereFile> out = files;
                PortalSettings::takeModrinthAnswer(out, round->modrinth);
                PortalSettings::takeCurseforgeAnswer(out, round->curseforge);
                return out;
            },
            [round, done](const QList<ElsewhereFile>& out) { done(out, round->answered); });
    };
    // Both are said to be open before either can answer.
    if (!modrinth.isEmpty()) {
        Discovery::fetchPost(this, QUrl(Discovery::modrinthBase() + QStringLiteral("/version_files")), modrinth, [round, answered](const Discovery::Reply& reply) {
            if (reply.ok) {
                round->modrinth = reply.body;
                round->answered = true;
            }
            answered();
        });
    }
    if (!curseforge.isEmpty()) {
        Discovery::fetchPost(this, QUrl(Discovery::curseforgeBase() + QStringLiteral("/mods/files")), curseforge, [round, answered](const Discovery::Reply& reply) {
            if (reply.ok) {
                round->curseforge = reply.body;
                round->answered = true;
            }
            answered();
        });
    }
}

void Storage::fetchFiles(const QString& work, const QList<QPair<ElsewhereFile, QString>>& files, bool askAgain, std::function<void()> done)
{
    auto job = makeShared<NetJob>(tr("Mods from the sites"), APPLICATION->network());
    job->setAskRetry(false);
    job->setRetries(2);
    for (const auto& [file, place] : files) {
        if (file.urls.isEmpty())
            continue;
        // The second time round the one a site has just named, which was added at the end.
        const QUrl url(askAgain ? file.urls.first() : file.urls.last());
        auto action = Net::ApiRequest::makeFile(url, place);
        action->addValidator(new Net::SizeValidator(file.size));
        action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, file.sha1));
        job->addNetAction(action);
    }
    if (job->size() == 0) {
        done();
        return;
    }
    connect(job.get(), &Task::progress, this, [this, work](qint64 now, qint64 all) {
        if (all > 0 && m_working.contains(work))
            setWorking(work, static_cast<double>(now) / static_cast<double>(all));
    });
    connect(job.get(), &Task::finished, this, [this, work, files, askAgain, done = std::move(done)] {
        m_fetches.remove(work);
        QList<QPair<ElsewhereFile, QString>> left;
        QList<ElsewhereFile> ask;
        for (const auto& one : files) {
            if (!QFileInfo(one.second).isFile()) {
                left.append(one);
                ask.append(one.first);
            }
        }
        if (left.isEmpty() || m_stoppedFetches.contains(work) || !askAgain || Net::Online::silent()) {
            done();
            return;
        }
        // An address can have changed since it was written down.
        askSites(ask, [this, work, left, done](const QList<ElsewhereFile>& asked, bool) {
            if (m_stoppedFetches.contains(work))
                return done();
            QList<QPair<ElsewhereFile, QString>> again;
            for (qsizetype i = 0; i < left.size() && i < asked.size(); i++)
                again.append({ asked.at(i), left.at(i).second });
            fetchFiles(work, again, false, done);
        });
    });
    m_fetches.insert(work, job);
    job->start();
}

void Storage::stopFetch(const QString& work)
{
    if (!m_working.contains(work))
        return;
    m_stoppedFetches.insert(work);
    if (const auto job = m_fetches.value(work))
        job->abort();
}

// ---- What it comes to

void Storage::prepare(const QString& instanceId, const Stop& cancel, std::function<void(const Prepared&)> done)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (const auto at = m_prepared.constFind(instanceId); at != m_prepared.constEnd() && now - at->at < (at->asked ? kFresh : kFreshOffline)) {
        const Prepared known = *at;
        done(known);
        return;
    }
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || !item->instance()) {
        done({});
        return;
    }
    struct Look {
        QList<ElsewhereFile> files;
        QStringList links;
        qint64 bytes = 0;
    };
    const bool unhurried = m_measuringStale && !m_plan && !m_archiving;
    Discovery::offThread<Look>(
        this,
        [root = item->instance()->instanceRoot(), cancel, unhurried] {
            const Unhurried pace(unhurried);
            Look look;
            PortalSettings::ScanOptions options;
            options.cancel = cancel.get();
            look.links = PortalSettings::linksIn(root);
            look.bytes = PortalSettings::sizeOf(root, options);
            if (look.links.isEmpty())
                look.files = PortalSettings::filesFromSites(root, cancel.get());
            return look;
        },
        [this, instanceId, cancel, done = std::move(done)](const Look& look) {
            auto out = std::make_shared<Prepared>();
            out->links = look.links;
            out->originalBytes = look.bytes;
            if (cancel->load()) {
                done(*out);
                return;
            }
            askSites(look.files, [this, instanceId, cancel, out, done](const QList<ElsewhereFile>& files, bool asked) {
                out->elsewhere = PortalSettings::confirmed(files);
                out->asked = asked;
                if (cancel->load()) {
                    done(*out);
                    return;
                }
                m_waitingForCost[instanceId].append([this, instanceId, out, done](qint64 frees) {
                    out->frees = frees;
                    out->at = QDateTime::currentMSecsSinceEpoch();
                    m_prepared.insert(instanceId, *out);
                    done(*out);
                });
                if (!m_keeper || !m_keeper->measureDelete(instanceId)) {
                    for (const auto& waiting : m_waitingForCost.take(instanceId))
                        waiting(0);
                }
            });
        });
}

void Storage::planArchive(const QStringList& instanceIds, const QString& folder)
{
    dropPlan();
    Plan plan;
    plan.ids = instanceIds;
    plan.folder = folder.isEmpty() ? PortalSettings::archiveFolder(APPLICATION->dataRoot()) : QDir::fromNativeSeparators(folder);
    plan.cancel = std::make_shared<std::atomic_bool>(false);
    m_plan = plan;
    planNext();
}

void Storage::dropPlan()
{
    if (m_plan)
        m_plan->cancel->store(true);
    m_plan.reset();
}

void Storage::planNext()
{
    if (!m_plan)
        return;
    const Stop cancel = m_plan->cancel;
    if (m_plan->at < m_plan->ids.size()) {
        prepare(m_plan->ids.at(m_plan->at), cancel, [this, cancel](const Prepared&) {
            if (cancel->load() || !m_plan || m_plan->cancel != cancel)
                return;
            m_plan->at++;
            // Not straight on: with hundreds of them known already that would go very deep.
            on(this, [this] { planNext(); });
        });
        return;
    }

    struct One {
        QString name;
        QString root;
        Prepared known;
    };
    QList<One> all;
    QVariantList refused;
    const auto refuse = [&refused](const QString& name, const QString& why) { refused.append(QVariantMap{ { "name", name }, { "why", why } }); };
    QStringList ids;
    for (const QString& id : std::as_const(m_plan->ids)) {
        const InstanceItem* item = m_library->itemFor(id);
        if (!item || !item->instance() || !m_prepared.contains(id))
            continue;
        const Prepared known = m_prepared.value(id);
        if (item->running() || item->launching()) {
            refuse(item->name(), tr("Its game is running."));
        } else if (!known.links.isEmpty()) {
            refuse(item->name(), tr("It has links to other folders in it, which an archive cannot keep."));
        } else if (m_working.contains(id)) {
            refuse(item->name(), tr("Portal is already working on it."));
        } else {
            ids.append(id);
            all.append({ item->name(), item->instance()->instanceRoot(), known });
        }
    }
    const QString folder = m_plan->folder;
    Discovery::offThread<QVariantMap>(
        this,
        [all, folder] {
            const PortalSettings::DriveInfo drive = driveOf(folder);
            qint64 original = 0;
            qint64 needs = 0;
            qint64 most = 0;
            qint64 frees = 0;
            qint64 leftOutBytes = 0;
            int leftOut = 0;
            bool asked = true;
            bool same = true;
            for (const One& one : all) {
                const qint64 left = one.known.leftOut();
                const qint64 packed = std::max<qint64>(0, one.known.originalBytes - left);
                const bool here = PortalSettings::driveOf(one.root).drive == drive.drive;
                original += one.known.originalBytes;
                needs += packed;
                most = std::max(most, packed);
                frees += one.known.frees - (here ? packed : 0);
                leftOut += static_cast<int>(one.known.elsewhere.size());
                leftOutBytes += left;
                asked = asked && one.known.asked;
                same = same && here;
            }
            return QVariantMap{ { "drive", drive.drive },
                                { "freeBytes", static_cast<double>(drive.freeBytes) },
                                // Unknown is no reason to stop anybody; the archive finds out by itself.
                                { "room", !drive.valid || drive.freeBytes >= needs + kSpare },
                                { "roomOneByOne", !drive.valid || drive.freeBytes >= most + kSpare },
                                { "originalBytes", static_cast<double>(original) },
                                { "needs", static_cast<double>(needs) },
                                { "frees", static_cast<double>(std::max<qint64>(0, frees)) },
                                { "leftOut", leftOut },
                                { "leftOutBytes", static_cast<double>(leftOutBytes) },
                                { "asked", asked },
                                { "sameDrive", same } };
        },
        [this, cancel, ids, refused, folder](const QVariantMap& found) {
            if (cancel->load())
                return;
            m_plan.reset();
            QVariantMap plan = found;
            plan.insert(QStringLiteral("ids"), ids);
            plan.insert(QStringLiteral("refused"), refused);
            plan.insert(QStringLiteral("folder"), QDir::toNativeSeparators(folder));
            emit archivePlanned(plan);
        });
}

QString Storage::pickArchiveFolder(const QString& now)
{
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run never opens a window of its own.
    if (UiDriver::requested())
        return {};
#endif
    const QString dir = QFileDialog::getExistingDirectory(nullptr, tr("A folder for the archive"), now);
    return dir.isEmpty() ? QString() : QDir::toNativeSeparators(QDir::cleanPath(dir));
}

// ---- Putting away

void Storage::archive(const QString& instanceId)
{
    archiveAll({ instanceId }, {}, false);
}

void Storage::archiveAll(const QStringList& instanceIds, const QString& folder, bool freeNow)
{
    const QPointer<Storage> self(this);
    for (const QString& id : instanceIds) {
        const InstanceItem* item = m_library->itemFor(id);
        if (!item || !item->instance() || m_working.contains(id))
            continue;
        Order order;
        order.id = id;
        order.folder = folder.isEmpty() ? PortalSettings::archiveFolder(APPLICATION->dataRoot()) : QDir::fromNativeSeparators(folder);
        order.freeNow = freeNow;
        // Its own flag, so stopping this archive leaves the others alone. Closing the window stops them all, and the
        // window waits for that before it goes.
        order.cancel = std::make_shared<std::atomic_bool>(false);
        connect(this, &QObject::destroyed, qApp, [cancel = order.cancel] { cancel->store(true); });
        Activity::Hooks hooks;
        hooks.cancel = [self, id, cancel = order.cancel] {
            cancel->store(true);
            // One that has not begun yet is over at once.
            if (self && !(self->m_archiving && !self->m_orders.isEmpty() && self->m_orders.first().id == id)) {
                on(self, [self, id] {
                    if (!self)
                        return;
                    self->m_orders.removeIf([&id](const Order& waiting) { return waiting.id == id; });
                    self->finishWork(id);
                    ledgerDrop(self, id);
                    if (self->m_orders.isEmpty())
                        emit self->archivingOver();
                });
            }
        };
        hooks.retry = [self, id, folder, freeNow] {
            if (self)
                self->archiveAll({ id }, folder, freeNow);
        };
        m_orders.append(order);
        ledgerAdd(this, id, tr("Archiving %1").arg(item->name()), std::move(hooks), QStringLiteral("queued"));
        setWorking(id, 0);
    }
    archiveNext();
}

void Storage::endOrder(const QString& instanceId)
{
    m_orders.removeIf([&instanceId](const Order& order) { return order.id == instanceId; });
    m_archiving = false;
    if (m_orders.isEmpty())
        emit archivingOver();
    on(this, [this] { archiveNext(); });
}

void Storage::archiveNext()
{
    if (m_archiving || m_orders.isEmpty())
        return;
    m_archiving = true;
    const Order order = m_orders.first();
    const QString id = order.id;
    const auto refuse = [this, &id](const QString& title, const QString& why) {
        m_app->toast(QStringLiteral("info"), title, why);
        finishWork(id);
        ledgerDrop(this, id);
        endOrder(id);
    };
    InstanceItem* item = m_library->itemFor(id);
    if (order.cancel->load() || !item || !item->instance()) {
        finishWork(id);
        ledgerDrop(this, id);
        endOrder(id);
        return;
    }
    if (item->running() || item->launching())
        return refuse(tr("Close the game first"), tr("An instance that is running cannot be archived."));
    const QString root = item->instance()->instanceRoot();
    const QString notArchived = tr("%1 was not archived").arg(item->name());
    if (SafeNames::isInside(root, order.folder))
        return refuse(notArchived, tr("The archive cannot go into the instance's own folder. Choose another one."));
    if (FolderSwap::beingRead(root))
        return refuse(notArchived, tr("It is being copied or exported right now. Try again when that is done."));
    // The files are read one after the other. A game started meanwhile would leave a world that is half old and half new.
    if (!FolderSwap::claim(root, tr("It is being archived right now. Stop that first to play it.")))
        return refuse(notArchived, FolderSwap::settle(root));
    if (Activity* activity = Activity::current())
        activity->setState(ledgerJob(this, id), QStringLiteral("running"));

    ArchiveInfo info;
    const QString main = PortalSettings::archiveFolder(APPLICATION->dataRoot());
    QDateTime now = QDateTime::currentDateTime();
    // Free in both places: the zip may go to another drive, and the description stays here, where the library finds it.
    do {
        info.archiveId = PortalSettings::newArchiveId(main, id, now);
        info.zipPath = PortalSettings::zipPathFor(order.folder, info.archiveId);
        now = now.addSecs(1);
    } while (QFileInfo::exists(info.zipPath));
    if (!SafeNames::sameFolder(main, order.folder))
        info.infoFile = QDir(main).filePath(info.archiveId + QStringLiteral(".json"));
    info.name = item->name();
    info.iconKey = item->iconKey();
    info.loader = item->loader();
    info.mcVersion = item->mcVersion();
    info.group = item->group();
    info.folderName = QFileInfo(root).fileName();
    info.instancesDir = QFileInfo(root).absolutePath();
    info.archivedAtMs = QDateTime::currentMSecsSinceEpoch();
    info.madeBy = BuildConfig.versionString();
    setWorking(id, 0);

    prepare(id, order.cancel, [this, order, info, root](const Prepared& known) mutable {
        info.elsewhere = known.elsewhere;
        info.originalBytes = known.originalBytes;
        runArchive(order, info, root, known.frees);
    });
}

void Storage::runArchive(const Order& order, const ArchiveInfo& what, const QString& root, qint64 frees)
{
    const QPointer<Storage> self(this);
    const QString id = order.id;
    // The worker's last word, on the interface thread, with the page or without it.
    const auto over = [self, order, root, frees](const ArchiveInfo& info, bool ok, const QString& error) {
        on(qApp, [self, order, root, frees, info, ok, error] {
            FolderSwap::release(root);
            if (ok)
                Care::Housekeeper::forget(root);
            if (auto* sync = Sync::Service::instance(); ok && sync)
                sync->forget(order.id);
            if (self)
                self->finishArchive(order, info, frees, ok, error);
        });
    };
    const auto clear = [](const ArchiveInfo& info) {
        for (const QString& path : PortalSettings::filesOfArchive(info))
            QFile::remove(path);
    };

    // Deletes the original, or moves it to the recycle bin. Whoever watched the folder lets go of it a moment after it was
    // said to leave. Whatever the bin says: once the instance is not there anymore, the archive is what is left of it.
    const auto takeAway = [order, root, over, clear](const ArchiveInfo& info) {
        const auto there = [&root] { return QFileInfo::exists(root + QStringLiteral("/instance.cfg")); };
        bool gone = false;
        for (int again = 0; !gone && again < 5 && !order.cancel->load(); again++) {
            if (again > 0)
                QThread::msleep(200);
            gone = (order.freeNow ? FS::deleteWhole(root) : Bin::toBin(root, nullptr)) || !there();
        }
        if (gone)
            return over(info, true, {});
        // Broken or stopped: no part of an archive is left behind, even with the page gone.
        clear(info);
        // An empty reason is how a stop is told apart from a failure.
        if (order.cancel->load())
            return over(info, false, {});
        over(info, false,
             order.freeNow ? tr("The instance could not be deleted because something has a file of it open, so nothing was changed.")
             : OnWindows   ? tr("The instance could not be moved to the recycle bin, so nothing was changed.")
                           : tr("The instance could not be moved to the trash, so nothing was changed."));
    };

    (void)QtConcurrent::run([self, order, info = what, root, id, over, clear, takeAway]() mutable {
        QString error;
        if (order.cancel->load())
            return over(info, false, {});
        // Nothing is begun that cannot be finished.
        qint64 needs = info.originalBytes;
        for (const ElsewhereFile& file : std::as_const(info.elsewhere))
            needs -= file.size;
        if (const PortalSettings::DriveInfo drive = driveOf(QFileInfo(info.zipPath).absolutePath()); drive.valid && drive.freeBytes < needs + kSpare) {
            return over(info, false,
                        tr("The archive needs up to %1 on %2, and only %3 is free there. Nothing was changed.").arg(sized(needs), drive.drive, sized(drive.freeBytes)));
        }
        QElapsedTimer since;
        since.start();
        bool ok = PortalSettings::packInstance(
            root, info,
            [self, id, &since](double fraction) {
                // A few times a second is plenty for a progress bar.
                if (since.elapsed() < 120)
                    return;
                since.restart();
                on(qApp, [self, id, fraction] {
                    if (self && self->m_working.contains(id))
                        self->setWorking(id, fraction);
                });
            },
            order.cancel.get(), &error);
        // The instance only leaves once its archive is safe, with the description that brings it back.
        ok = ok && !order.cancel->load() && PortalSettings::saveInfo(info, &error);
        if (!ok || order.cancel->load()) {
            clear(info);
            return over(info, false, order.cancel->load() ? QString() : error);
        }
        on(qApp, [self, info, order, takeAway] {
            // The page of an instance watches its folders, and Windows moves no folder that is being watched.
            if (self)
                emit self->m_library->leaving(order.id);
            (void)QtConcurrent::run([info, takeAway] { takeAway(info); });
        });
    });
}

// Back on the GUI thread with the archive made and the instance gone, or neither.
void Storage::finishArchive(const Order& order, const ArchiveInfo& info, qint64 frees, bool ok, const QString& error)
{
    const QString id = order.id;
    m_prepared.remove(id);
    if (!ok) {
        finishWork(id);
        // Stopped from the activity list or by closing: nothing to report, the instance is as it was.
        if (error.isEmpty()) {
            ledgerDrop(this, id);
        } else {
            ledgerEnd(this, id, error);
            m_app->toast(QStringLiteral("error"), tr("%1 was not archived").arg(info.name), error);
        }
        endOrder(id);
        return;
    }
    m_sizes.remove(id);
    if (m_missing.remove(id))
        emit missingFilesChanged();
    // The launcher watches its folders, but asking makes it certain and quick.
    APPLICATION->instances()->loadList();
    const bool sameDrive = driveOf(info.instancesDir).drive == driveOf(QFileInfo(info.zipPath).absolutePath()).drive;
    const qint64 freed = std::max<qint64>(0, frees - (sameDrive ? info.bytes : 0));
    if (!order.freeNow)
        m_binned += static_cast<double>(frees);
    // The next one looks at how much is free, so it waits for this one to be over.
    reloadArchives([this, order, info, freed] {
        finishWork(order.id);
        ledgerEnd(this, order.id);
        scheduleRebuild();
        waysChanged();
        emit archived(order.id, info.name, static_cast<double>(freed), !order.freeNow);
        endOrder(order.id);
    });
}

// ---- Bringing back

void Storage::restore(const QString& asked)
{
    auto at = std::find_if(m_archives.begin(), m_archives.end(), [&asked](const auto& info) { return info.archiveId == asked; });
    // The page's Undo names an archive by "ar-" and the instance id; archives are dated now, and the
    // newest of that instance is the one just made (the list is newest first).
    if (at == m_archives.end())
        at = std::find_if(m_archives.begin(), m_archives.end(), [&asked](const auto& info) { return PortalSettings::isArchiveOf(info.archiveId, asked); });
    if (at == m_archives.end() || m_working.contains(at->archiveId))
        return;
    const auto work = std::make_shared<ArchiveRestore>(*at);
    const QString archiveId = at->archiveId;
    setWorking(archiveId, 0);
    const QPointer<Storage> self(this);
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    // Nothing of it is in the library before all of it is there, so stopping leaves the archive and nothing else.
    Activity::Hooks hooks;
    hooks.cancel = [self, cancel, archiveId] {
        cancel->store(true);
        if (self)
            self->stopFetch(archiveId);
    };
    hooks.retry = [self, archiveId] {
        if (self)
            self->restore(archiveId);
    };
    ledgerAdd(this, archiveId, tr("Restoring %1").arg(at->name), std::move(hooks));
    (void)QtConcurrent::run([self, work, cancel, archiveId] {
        QString error;
        QElapsedTimer since;
        since.start();
        const bool ok = work->unpack(&error, [&](double fraction) {
            if (since.elapsed() >= 120) {
                since.restart();
                on(qApp, [self, archiveId, fraction] {
                    if (self && self->m_working.contains(archiveId))
                        self->setWorking(archiveId, fraction);
                });
            }
            return !cancel->load();
        });
        if (!ok || cancel->load())
            work->drop();
        on(qApp, [self, work, cancel, ok, error] {
            if (!self)
                return;
            if (!ok || cancel->load())
                return self->endRestore(work->info(), {}, false, cancel->load() ? QString() : (error.isEmpty() ? tr("It did not finish.") : error));
            QList<QPair<ElsewhereFile, QString>> files;
            for (const ElsewhereFile& file : work->missing())
                files.append({ file, work->placeOf(file) });
            // Without a connection it comes back all the same, and what it is short of follows later.
            if (files.isEmpty() || Discovery::pointless())
                return self->finishRestore(work, cancel);
            self->fetchFiles(work->info().archiveId, files, true, [self, work, cancel] {
                if (self)
                    self->finishRestore(work, cancel);
            });
        });
    });
}

void Storage::finishRestore(const std::shared_ptr<ArchiveRestore>& work, const Stop& cancel)
{
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, work, cancel] {
        QString error;
        const bool ok = !cancel->load() && work->finish(&error);
        if (ok) {
            // Kept with the ones other instances use, so the next one that wants them has them.
            const QDir root(QDir(work->info().instancesDir).filePath(work->info().folderName));
            for (const ElsewhereFile& file : work->info().elsewhere) {
                if (const QString path = root.filePath(file.path); QFileInfo(path).isFile())
                    ContentCache::store(QStringLiteral("sha1"), file.sha1, path);
            }
            // Unpacked and checked, the archive has done its work. The recycle bin keeps it a while longer.
            for (const QString& path : PortalSettings::filesOfArchive(work->info())) {
                if (QFileInfo::exists(path) && !Bin::toBin(path))
                    QFile::remove(path);
            }
        } else {
            work->drop();
        }
        on(qApp, [self, work, ok, error, stopped = cancel->load()] {
            if (self)
                self->endRestore(work->info(), ok ? work->missing() : QList<ElsewhereFile>(), ok, ok || stopped ? QString() : (error.isEmpty() ? tr("It did not finish.") : error));
        });
    });
}

void Storage::endRestore(const ArchiveInfo& info, const QList<ElsewhereFile>& missing, bool ok, const QString& error)
{
    finishWork(info.archiveId);
    if (!ok) {
        if (error.isEmpty()) {
            ledgerDrop(this, info.archiveId);
            return;
        }
        ledgerEnd(this, info.archiveId, error);
        m_app->toast(QStringLiteral("error"), tr("%1 was not restored").arg(info.name), error);
        return;
    }
    ledgerEnd(this, info.archiveId);
    APPLICATION->instances()->loadList();
    // The group it was in is still written down under its folder name, unless it was the only one in it.
    if (!info.group.isEmpty() && APPLICATION->instances()->getInstanceById(info.folderName))
        APPLICATION->instances()->setInstanceGroup(info.folderName, info.group);
    if (missing.isEmpty())
        m_missing.remove(info.folderName);
    else
        m_missing.insert(info.folderName, missing);
    emit missingFilesChanged();
    reloadArchives([this, info, count = static_cast<int>(missing.size())] {
        scheduleRebuild();
        emit restored(info.name, info.folderName, count);
        // The instance is back on disk and has no size yet.
        if (m_everScanned)
            rescan();
    });
}

// ---- What an instance came back without

QVariantMap Storage::missingFiles() const
{
    QVariantMap out;
    for (auto it = m_missing.constBegin(); it != m_missing.constEnd(); ++it)
        out.insert(it.key(), titlesOf(it.value()));
    return out;
}

void Storage::lookForMissing()
{
    if (m_lookingForMissing)
        return;
    m_lookingForMissing = true;
    using Found = QHash<QString, QList<ElsewhereFile>>;
    Discovery::offThread<Found>(
        this,
        [pairs = instancePairs()] {
            Found found;
            for (const auto& [id, root] : pairs) {
                if (const auto missing = MissingFiles::read(root); !missing.isEmpty())
                    found.insert(id, missing);
            }
            return found;
        },
        [this](const Found& found) {
            m_lookingForMissing = false;
            m_missing = found;
            emit missingFilesChanged();
            for (const QString& id : found.keys())
                searchMissing(id, true);
        });
}

void Storage::getMissing(const QString& instanceId)
{
    searchMissing(instanceId, false);
}

void Storage::searchMissing(const QString& instanceId, bool quiet)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const QList<ElsewhereFile> wanted = m_missing.value(instanceId);
    if (!item || !item->instance() || wanted.isEmpty() || m_working.contains(instanceId))
        return;
    const QString name = item->name();
    if (item->running() || item->launching()) {
        if (!quiet)
            m_app->toast(QStringLiteral("info"), tr("Close %1 first").arg(name), tr("The game has its mods open."));
        return;
    }
    if (Discovery::pointless()) {
        if (!quiet)
            m_app->toast(QStringLiteral("info"), tr("There is no connection"), tr("Portal looks for the files again once there is one."));
        return;
    }
    const QString root = item->instance()->instanceRoot();
    const QPointer<Storage> self(this);
    setWorking(instanceId, 0);
    const auto stopped = std::make_shared<bool>(false);
    if (!quiet) {
        Activity::Hooks hooks;
        hooks.cancel = [self, instanceId, stopped] {
            *stopped = true;
            if (self)
                self->stopFetch(instanceId);
        };
        hooks.retry = [self, instanceId] {
            if (self)
                self->getMissing(instanceId);
        };
        ledgerAdd(this, instanceId, tr("Getting the missing files of %1").arg(name), std::move(hooks));
    }

    // What came, or was put there by hand meanwhile, is off the list; the rest stays on it for the next time.
    const auto settle = [self, instanceId, root, wanted, quiet, name, stopped] {
        if (!self)
            return;
        Discovery::offThread<QList<ElsewhereFile>>(
            self,
            [root, wanted] {
                QList<ElsewhereFile> left;
                for (const ElsewhereFile& file : wanted) {
                    if (!MissingFiles::isThere(root, file)) {
                        left.append(file);
                        continue;
                    }
                    MissingFiles::giveIndexBack(root, file);
                    if (const QString path = QDir(root).filePath(file.path); QFileInfo(path).isFile() && QFileInfo(path).size() == file.size)
                        ContentCache::store(QStringLiteral("sha1"), file.sha1, path);
                }
                // An instance that was deleted meanwhile must not get its folder back.
                if (QFileInfo::exists(root + QStringLiteral("/instance.cfg")))
                    MissingFiles::write(root, left);
                return left;
            },
            [self, instanceId, quiet, name, stopped](const QList<ElsewhereFile>& left) {
                self->finishWork(instanceId);
                if (left.isEmpty())
                    self->m_missing.remove(instanceId);
                else
                    self->m_missing.insert(instanceId, left);
                emit self->missingFilesChanged();
                if (!quiet)
                    ledgerEnd(self, instanceId);
                // Stopped, or the instance was deleted meanwhile: nobody is waiting for a word.
                if (*stopped || !self->m_library->itemFor(instanceId))
                    return;
                if (left.isEmpty())
                    self->m_app->toast(QStringLiteral("success"), tr("%1 has all its files again").arg(name));
                else if (!quiet)
                    self->m_app->toast(QStringLiteral("warning"), tr("%Ln files of %1 are still missing", "", static_cast<int>(left.size())).arg(name),
                                       tr("Neither Modrinth nor CurseForge has them right now: %1").arg(titlesOf(left).mid(0, 5).join(QStringLiteral(", "))));
            });
    };

    // Another instance may have them by now.
    Discovery::offThread<QList<ElsewhereFile>>(
        this,
        [root, wanted] {
            QList<ElsewhereFile> left;
            for (const ElsewhereFile& file : wanted) {
                const QString stored = ContentCache::find(QStringLiteral("sha1"), file.sha1);
                if (!MissingFiles::isThere(root, file) &&
                    (stored.isEmpty() || !ContentCache::deploy(stored, QDir(root).filePath(file.path), QStringLiteral("sha1"), file.sha1)))
                    left.append(file);
            }
            return left;
        },
        [this, instanceId, root, settle](const QList<ElsewhereFile>& left) {
            QList<QPair<ElsewhereFile, QString>> files;
            for (const ElsewhereFile& file : left)
                files.append({ file, QDir(root).filePath(file.path) });
            fetchFiles(instanceId, files, true, settle);
        });
}

void Storage::forgetMissing(const QString& instanceId)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || !item->instance() || m_working.contains(instanceId))
        return;
    if (const QString why = MissingFiles::write(item->instance()->instanceRoot(), {}); !why.isEmpty()) {
        m_app->toast(QStringLiteral("error"), tr("That could not be written down"), why);
        return;
    }
    m_missing.remove(instanceId);
    emit missingFilesChanged();
}

// ---- The quickest ways to more room

void Storage::findRoom()
{
    m_wantsRoom = true;
    ensureScanned();
    listBackups();
    waysChanged();
    if (!m_scanning)
        measureNextStale();
}

// What it really gives is only known after a close look, one instance after the other and in no hurry.
void Storage::measureNextStale()
{
    // A running game has the disk to itself. The next one who asks starts this again.
    if (m_measuringStale || !m_library->running().isEmpty())
        return;
    int looked = 0;
    for (const QVariant& row : std::as_const(m_stale)) {
        const QString id = row.toMap().value(QStringLiteral("instanceId")).toString();
        const InstanceItem* item = m_library->itemFor(id);
        if (!item || ownBytesOf(id) < kWorthIt)
            continue;
        if (++looked > kLookedAt)
            break;
        if (m_prepared.contains(id) || m_working.contains(id) || item->running() || item->launching())
            continue;
        m_measuringStale = true;
        prepare(id, m_cancel, [this, id](const Prepared& known) {
            m_measuringStale = false;
            // Nothing came of it, so it is not asked about for ever.
            if (!m_prepared.contains(id))
                m_prepared.insert(id, known);
            waysChanged();
            on(this, [this] { measureNextStale(); });
        });
        break;
    }
    waysChanged();
}

void Storage::waysChanged()
{
    // Nobody has asked.
    if (!m_wantsRoom)
        return;
    QVariantList returning;
    QVariantList costly;
    // Without a connection nothing of this comes back, and clearCaches() leaves it alone.
    const qint64 caches = (Net::Online::silent() ? 0 : m_downloads + m_metadata) + m_logs;
    if (caches >= kWorthIt) {
        returning.append(QVariantMap{ { "key", "caches" },
                                 { "bytes", static_cast<double>(caches) },
                                 { "count", 0 },
                                 { "ids", QStringList() },
                                 { "title", tr("Clear what Portal can download again") },
                                 { "detail", tr("Downloads, version lists and old logs. They come back by themselves when something needs them.") },
                                 { "button", tr("Clear") } });
    }

    double older = 0;
    int copies = 0;
    for (const QVariant& row : std::as_const(m_backupList)) {
        const QVariantList all = row.toMap().value(QStringLiteral("copies")).toList();
        for (qsizetype i = 1; i < all.size(); i++) {
            older += all.at(i).toMap().value(QStringLiteral("bytes")).toDouble();
            copies++;
        }
    }
    if (older >= static_cast<double>(kWorthIt)) {
        costly.append(QVariantMap{ { "key", "backups" },
                                   { "bytes", older },
                                   { "count", copies },
                                   { "ids", QStringList() },
                                   { "title", tr("Look through old backups of your worlds") },
                                   { "detail", tr("%Ln older copies, besides the newest of each world.", "", copies) },
                                   { "button", tr("Look through") } });
    }

    qint64 gain = 0;
    QStringList ids;
    QStringList names;
    for (const QVariant& row : std::as_const(m_stale)) {
        const QString id = row.toMap().value(QStringLiteral("instanceId")).toString();
        const auto known = m_prepared.constFind(id);
        const InstanceItem* item = m_library->itemFor(id);
        if (known == m_prepared.constEnd() || !item || !known->links.isEmpty() || m_working.contains(id) || item->running() || item->launching())
            continue;
        const qint64 one = known->frees - std::max<qint64>(0, known->originalBytes - known->leftOut());
        if (one < kWorthIt / 4)
            continue;
        gain += one;
        ids.append(id);
        names.append(item->name());
    }
    if (gain >= kWorthIt) {
        const QString who = names.size() <= 2 ? names.join(QStringLiteral(", ")) : tr("%1, %2 and %Ln more", "", static_cast<int>(names.size()) - 2).arg(names.at(0), names.at(1));
        costly.append(QVariantMap{ { "key", "archive" },
                                   { "bytes", static_cast<double>(gain) },
                                   { "count", static_cast<int>(ids.size()) },
                                   { "ids", ids },
                                   { "title", tr("Archive %Ln instances you haven't played for six months", "", static_cast<int>(ids.size())) },
                                   { "detail", tr("%1. Each becomes one file, and Restore brings it back.").arg(who) },
                                   { "button", tr("Archive") } });
    }
    std::stable_sort(costly.begin(), costly.end(),
                     [](const QVariant& a, const QVariant& b) { return a.toMap().value(QStringLiteral("bytes")).toDouble() > b.toMap().value(QStringLiteral("bytes")).toDouble(); });
    m_ways = (returning + costly).mid(0, 3);
    emit roomWaysChanged();

    Discovery::offThread<PortalSettings::DriveInfo>(
        this, [folder = APPLICATION->dataRoot()] { return PortalSettings::driveOf(folder); },
        [this](const PortalSettings::DriveInfo& drive) {
            QVariantMap now;
            if (drive.valid)
                now = { { "drive", drive.drive }, { "freeBytes", static_cast<double>(drive.freeBytes) }, { "totalBytes", static_cast<double>(drive.totalBytes) } };
            if (now == m_drive)
                return;
            m_drive = now;
            emit roomWaysChanged();
        });
}

// ---- Copies of worlds

void Storage::listBackups()
{
    struct Place {
        QString id;
        QString name;
        QString root;
    };
    QList<Place> places;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            places.append({ item->instanceId(), item->name(), item->instance()->instanceRoot() });
    }
    Discovery::offThread<QVariantList>(
        this,
        [places] {
            QVariantList worlds;
            for (const Place& place : places) {
                for (const QString& world : QDir(WorldBackup::backupsRoot(place.root)).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    QVariantList copies;
                    double bytes = 0;
                    for (const QFileInfo& zip : WorldBackup::listBackups(place.root, world)) {
                        bytes += static_cast<double>(zip.size());
                        copies.append(QVariantMap{ { "path", zip.absoluteFilePath() },
                                                   { "bytes", static_cast<double>(zip.size()) },
                                                   { "at", static_cast<double>(zip.lastModified().toMSecsSinceEpoch()) },
                                                   { "reason", InstanceWorlds::reasonOf(zip.fileName()) } });
                    }
                    if (!copies.isEmpty())
                        worlds.append(QVariantMap{ { "instanceId", place.id }, { "instance", place.name }, { "world", world }, { "bytes", bytes }, { "copies", copies } });
                }
            }
            std::stable_sort(worlds.begin(), worlds.end(), [](const QVariant& a, const QVariant& b) {
                return a.toMap().value(QStringLiteral("bytes")).toDouble() > b.toMap().value(QStringLiteral("bytes")).toDouble();
            });
            return worlds;
        },
        [this](const QVariantList& worlds) {
            m_backupList = worlds;
            m_backupsKnown = true;
            emit backupsListed();
            waysChanged();
        });
}

void Storage::binBackup(const QString& path)
{
    // Only what stands in the list, whoever asks.
    QString world;
    double bytes = 0;
    for (const QVariant& row : std::as_const(m_backupList)) {
        for (const QVariant& copy : row.toMap().value(QStringLiteral("copies")).toList()) {
            if (copy.toMap().value(QStringLiteral("path")).toString() == path) {
                world = row.toMap().value(QStringLiteral("world")).toString();
                bytes = copy.toMap().value(QStringLiteral("bytes")).toDouble();
            }
        }
    }
    if (world.isEmpty())
        return;
    struct Went {
        bool ok = false;
        QString where;
    };
    Discovery::offThread<Went>(
        this,
        [path] {
            Went went;
            went.ok = Bin::toBin(path, &went.where);
            return went;
        },
        [this, path, world, bytes](const Went& went) {
            if (!went.ok) {
                m_app->toast(QStringLiteral("warning"), tr("The backup was not deleted"), OnWindows ? tr("The recycle bin would not take it.") : tr("The trash would not take it."));
                return;
            }
            m_binnedBackups.append({ path, went.where });
            m_binned += bytes;
            m_backups = std::max<qint64>(0, m_backups - static_cast<qint64>(bytes));
            m_backupCount = std::max(0, m_backupCount - 1);
            emit measured();
            listBackups();
            emit backupBinned(world, bytes);
        });
}

void Storage::undoBackup()
{
    if (m_binnedBackups.isEmpty())
        return;
    const BinnedBackup last = m_binnedBackups.takeLast();
    if (last.where.isEmpty() || QFileInfo::exists(last.path) || !FS::move(last.where, last.path)) {
        m_app->toast(QStringLiteral("warning"), tr("The backup could not be taken back"), OnWindows ? tr("Look for it in the recycle bin.") : tr("Look for it in the trash."));
        return;
    }
    const qint64 bytes = QFileInfo(last.path).size();
    m_binned = std::max(0.0, m_binned - static_cast<double>(bytes));
    m_backups += bytes;
    m_backupCount++;
    emit measured();
    listBackups();
}

}  // namespace Portal
