// SPDX-License-Identifier: GPL-3.0-only
#include "UpdatesRun.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QLocale>
#include <QStorageInfo>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

#include "Application.h"
#include "DiscoverBackend.h"
#include "DiscoverJob.h"
#include "InstanceItem.h"
#include "ShellLibrary.h"
#include "UpdatesBackend.h"
#include "discover/DiscoverInstall.h"
#include "discover/DiscoverParse.h"
#include "linkcheck/NewReach.h"
#include "minecraft/FolderSwap.h"
#include "modplatform/helpers/HashUtils.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "net/ApiRequest.h"
#include "net/ChecksumValidator.h"
#include "net/ContentCache.h"
#include "net/Online.h"
#include "settings/SettingsObject.h"
#include "tasks/WorkerTask.h"

namespace Portal {

namespace {

// Writes the index entry for a step's new file: the same entry an install from Discover writes.
bool writeIndex(const Updates::SwapStep& step)
{
    // The same file as before, only switched on: what is noted about it stays.
    if (step.woken())
        return true;
    const QJsonObject install = step.install;
    const QJsonObject raw = install.value(QStringLiteral("raw")).toObject();
    const bool flame = install.value(QStringLiteral("site")).toString() == QLatin1String("curseforge");
    Discovery::InstallStep out;
    out.pack.provider = flame ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
    out.pack.addonId = install.value(QStringLiteral("addonId")).toString();
    out.pack.name = install.value(QStringLiteral("name")).toString();
    out.pack.slug = install.value(QStringLiteral("slug")).toString();
    out.version = flame ? Discovery::curseforgeVersion(raw).indexed : Discovery::modrinthVersion(raw).indexed;
    if (out.version.fileName.isEmpty())
        return false;
    out.folder = step.folder;
    out.indexDir = step.indexDir;
    out.title = step.title;
    out.previousFile = step.oldName.endsWith(QLatin1String(".disabled")) ? step.oldName.chopped(9) : step.oldName;
    out.packOrigin = install.value(QStringLiteral("origin")).toString();
    out.userUpdated = !step.oldName.isEmpty();
    Discovery::writeIndexEntry(out);
    const QString plain = step.newName.endsWith(QLatin1String(".disabled")) ? step.newName.chopped(9) : step.newName;
    return !Updates::entriesNaming(step.indexDir, plain).isEmpty();
}

// Whether a mod that needs this one can do with what is there when the step is let go. Not with one that is switched off.
bool oldOneDoes(const Updates::SwapStep& step)
{
    return !step.oldName.isEmpty() && !step.along() && !step.switchesOn();
}

// What went wrong in a few words that can follow a mod's name: "Krypton: it arrived damaged".
QString clauseFor(const QString& problem)
{
    if (problem == QLatin1String("offline"))
        return UpdateRun::tr("no connection");
    if (problem == QLatin1String("rateLimited"))
        return UpdateRun::tr("the site asked to slow down");
    if (problem == QLatin1String("server"))
        return UpdateRun::tr("the site is having trouble");
    if (problem == QLatin1String("hashMismatch"))
        return UpdateRun::tr("it arrived damaged");
    if (problem == QLatin1String("diskFull"))
        return UpdateRun::tr("the disk is full");
    if (problem == QLatin1String("inUse"))
        return UpdateRun::tr("another program has it open");
    if (problem == QLatin1String("withdrawn"))
        return UpdateRun::tr("its author took that version down");
    if (problem == QLatin1String("browser"))
        return UpdateRun::tr("it only downloads in a browser");
    if (problem == QLatin1String("noPermission"))
        return UpdateRun::tr("Portal isn't allowed to write to the folder");
    if (problem == QLatin1String("missing"))
        return UpdateRun::tr("the old file is gone");
    if (problem == QLatin1String("needs"))
        return UpdateRun::tr("something it needs is not in yet");
    if (problem == QLatin1String("held"))
        return UpdateRun::tr("an older version of it is pinned");
    if (problem == QLatin1String("unfit"))
        return UpdateRun::tr("another mod doesn't work with that version");
    if (problem == QLatin1String("reach"))
        return UpdateRun::tr("that version can do more on this PC than the old one");
    return UpdateRun::tr("it could not be installed");
}

}  // namespace

UpdateRun::UpdateRun(UpdatesBackend* owner, const QString& instanceId, Updates::Journal journal, QObject* parent)
    : QObject(parent), m_owner(owner), m_instanceId(instanceId), m_journal(std::move(journal))
{
    for (const Updates::SwapStep& step : std::as_const(m_journal.steps)) {
        Item item;
        item.key = step.key;
        item.size = buildOf(step).size;
        item.state = step.finished() ? QStringLiteral("done") : QFileInfo::exists(step.staged) && step.state == QLatin1String("staged") ? QStringLiteral("staged")
                                                                                                                                         : QStringLiteral("queued");
        if (item.state == QLatin1String("staged"))
            item.received = item.size;
        m_items.append(item);
    }
    m_sampler.setInterval(500);
    connect(&m_sampler, &QTimer::timeout, this, &UpdateRun::sample);
    m_retryTimer.setInterval(1000);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        bool any = false;
        bool held = false;
        for (int at = 0; at < m_items.size(); at++) {
            Item& item = m_items[at];
            if (item.retryIn <= 0)
                continue;
            any = true;
            // No clock runs while nothing gets through; it goes on when the connection does.
            if (item.problem == QLatin1String("offline") && Net::Online::silent()) {
                held = true;
                continue;
            }
            if (--item.retryIn == 0 && item.state == QLatin1String("failed")) {
                item.state = QStringLiteral("queued");
                item.problem.clear();
            }
        }
        if (!any)
            m_retryTimer.stop();
        if (m_job && (held || m_job->waitingFor() == QLatin1String("internet")))
            m_job->setWaitingFor(held ? QStringLiteral("internet") : QString());
        publish();
        pump();
    });
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1000);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_journal.save(); });
    m_downloadsTimer.setInterval(2000);
    connect(&m_downloadsTimer, &QTimer::timeout, this, [this] {
        if (Discover* discover = Discover::active())
            offerDownloads(discover->downloadsFolder());
    });
}

UpdateRun::~UpdateRun()
{
    if (m_listing) {
        disconnect(m_listing.get(), nullptr, this, nullptr);
        m_listing->abort();
    }
    for (Item& item : m_items)
        stopNet(item);
}

void UpdateRun::setJob(DiscoverJob* job)
{
    m_job = job;
    publish();
}

Updates::Build UpdateRun::buildOf(const Updates::SwapStep& step)
{
    const QJsonObject raw = step.install.value(QStringLiteral("raw")).toObject();
    return step.install.value(QStringLiteral("site")).toString() == QLatin1String("curseforge") ? Updates::flameBuild(raw) : Updates::modrinthBuild(raw);
}

bool UpdateRun::hasFile(const Updates::SwapStep& step)
{
    return step.woken() || !step.install.value(QStringLiteral("raw")).toObject().isEmpty();
}

QStringList UpdateRun::unfinishedKeys() const
{
    QStringList out;
    for (int at = 0; at < m_items.size(); at++) {
        if (m_items.at(at).state != QLatin1String("done"))
            out.append(m_items.at(at).key);
    }
    return out;
}

int UpdateRun::indexOf(const QString& key) const
{
    for (int at = 0; at < m_items.size(); at++) {
        if (m_items.at(at).key == key)
            return at;
    }
    return -1;
}

UpdateRun::Item* UpdateRun::itemFor(const QString& key)
{
    const int at = indexOf(key);
    return at < 0 ? nullptr : &m_items[at];
}

QString UpdateRun::hashOf(int at) const
{
    return buildOf(m_journal.steps.at(at)).hash;
}

QString UpdateRun::hashTypeOf(int at) const
{
    return buildOf(m_journal.steps.at(at)).hashType;
}

QString UpdateRun::urlOf(int at) const
{
    return buildOf(m_journal.steps.at(at)).url;
}

// Where a person gets a file the site keeps to its own pages.
QString UpdateRun::pageOf(int at) const
{
    const Updates::SwapStep& step = m_journal.steps.at(at);
    return Updates::filePage(buildOf(step), step.install.value(QStringLiteral("type")).toString(), step.folder, step.install.value(QStringLiteral("slug")).toString());
}

void UpdateRun::addStep(const Updates::SwapStep& step, const QString& problem)
{
    int at = indexOf(step.key);
    if (m_ended || (at >= 0 && hasFile(m_journal.steps.at(at))))
        return;
    if (at < 0) {
        at = static_cast<int>(m_items.size());
        m_journal.steps.append(step);
        Item item;
        item.key = step.key;
        m_items.append(item);
    } else {
        m_journal.steps[at] = step;
    }
    Item& item = m_items[at];
    item.size = step.woken() ? QFileInfo(QDir(step.folder).filePath(step.oldName)).size() : buildOf(step).size;
    // One let go or paused meanwhile stays that way.
    if (item.state != QLatin1String("cancelled") && item.state != QLatin1String("paused")) {
        item.state = problem.isEmpty() ? QStringLiteral("queued") : QStringLiteral("failed");
        item.problem = problem;
        waitOut(item);
    }
    publish();
}

void UpdateRun::dropStep(const QString& key)
{
    const int at = indexOf(key);
    if (at < 0 || hasFile(m_journal.steps.at(at)))
        return;
    takeOut(at);
    publish();
}

void UpdateRun::takeOut(int at)
{
    stopNet(m_items[at]);
    m_items.removeAt(at);
    m_journal.steps.removeAt(at);
}

void UpdateRun::setNeeds(const QString& key, const QStringList& needs)
{
    const int at = indexOf(key);
    if (at < 0 || m_journal.steps.at(at).needs() == needs)
        return;
    m_journal.steps[at].install.insert(QStringLiteral("needs"), QJsonArray::fromStringList(needs));
}

void UpdateRun::switchOn(const QString& key)
{
    const int at = indexOf(key);
    if (at >= 0)
        m_journal.steps[at].install.insert(QStringLiteral("switchOn"), true);
}

QList<int> UpdateRun::placeable() const
{
    QList<int> staged;
    QStringList letGo;
    for (int at = 0; at < m_items.size(); at++) {
        if (m_items.at(at).state == QLatin1String("staged"))
            staged.append(at);
        // Somebody chose to stay on the old one, and it is there.
        else if (m_items.at(at).state == QLatin1String("cancelled") && oldOneDoes(m_journal.steps.at(at)))
            letGo.append(m_items.at(at).key);
    }
    return Updates::placeable(m_journal, staged, letGo);
}

// What a file goes on from when it is tried again: one that is here only has to be put in place.
QString UpdateRun::again(int at) const
{
    const Updates::SwapStep& step = m_journal.steps.at(at);
    // One stuck between two moves has its new file in the folder or where it was fetched to; that is put right first.
    const bool stuck = step.state == QLatin1String("out") || step.state == QLatin1String("in");
    return stuck || (step.state == QLatin1String("staged") && QFileInfo::exists(step.staged)) ? QStringLiteral("staged") : QStringLiteral("queued");
}

// Trying a file again tries what it waits for again too, also what was let go: it does not go in without it.
void UpdateRun::reviveNeeds(int at)
{
    for (const QString& key : m_journal.steps.at(at).needs()) {
        const int place = indexOf(key);
        if (place < 0 || place == at)
            continue;
        Item& item = m_items[place];
        const Updates::SwapStep& step = m_journal.steps.at(place);
        // An update that was let go is not waited for, the old one is there.
        const bool letGo = item.state == QLatin1String("cancelled") && !oldOneDoes(step);
        if (item.state != QLatin1String("failed") && !letGo)
            continue;
        item.retryIn = 0;
        item.problem.clear();
        item.state = again(place);
        reviveNeeds(place);
    }
}

void UpdateRun::begin()
{
    m_started = true;
    m_ended = false;
    m_cancelled = false;
    m_clock.start();
    m_lastAt = 0;
    m_lastBytes = 0;
    m_speed = 0;
    if (m_job) {
        m_job->setStage(tr("Getting the new files"));
        m_job->setPaused(m_paused);
    }
    // A run tried again is under way once more, so a close part way through is put right on the next start.
    m_journal.state = QStringLiteral("running");
    m_journal.ended = 0;
    if (!QDir().mkpath(m_journal.newDir()) || !m_journal.save()) {
        for (Item& item : m_items) {
            if (item.state == QLatin1String("queued")) {
                item.state = QStringLiteral("failed");
                item.problem = QStringLiteral("noPermission");
            }
        }
    }
    publish();
    pump();
    settleIfIdle();
}

void UpdateRun::pump()
{
    if (!m_started || m_ended || m_cancelled || m_paused || m_swapping)
        return;
    const int most = std::max(1, APPLICATION->settings()->get("NumberOfConcurrentDownloads").toInt());
    int running = 0;
    for (const Item& item : std::as_const(m_items))
        running += item.state == QLatin1String("fetching") ? 1 : 0;
    for (int at = 0; at < m_items.size() && running < most; at++) {
        if (m_items.at(at).state != QLatin1String("queued") || m_items.at(at).work)
            continue;
        running++;
        fetch(at);
    }
    if (running > 0 && !m_sampler.isActive())
        m_sampler.start();
}

void UpdateRun::fetch(int at)
{
    Item& item = m_items[at];
    Updates::SwapStep& step = m_journal.steps[at];
    const Updates::Build build = buildOf(step);
    item.state = QStringLiteral("fetching");
    item.problem.clear();
    item.received = 0;
    item.fromPool = false;
    if (!hasFile(step)) {
        // Its site is asked once more what there is of it, and it is fetched when that comes back with something.
        const auto asked = [this, key = item.key] {
            const int at = indexOf(key);
            if (at >= 0 && m_items.at(at).state == QLatin1String("fetching") && !hasFile(m_journal.steps.at(at))) {
                m_items[at].state = QStringLiteral("failed");
                m_items[at].problem = QStringLiteral("server");
            }
            publish();
            pump();
            settleIfIdle();
        };
        // Not from here: whoever hands out the places is still at it.
        QMetaObject::invokeMethod(
            this,
            [this, asked] {
                if (m_owner)
                    m_owner->prepare(this, asked);
                else
                    asked();
            },
            Qt::QueuedConnection);
        return;
    }
    step.staged = QDir(m_journal.newDir()).filePath(QString::number(at) + QLatin1Char('-') + (step.woken() ? step.newName : build.fileName));
    QFile::remove(step.staged);
    if (step.woken()) {
        const QDir folder(step.folder);
        const QString plain = step.newName;
        const QString to = step.staged;
        const auto copied = std::make_shared<bool>(false);
        workOn(at, new WorkerTask([folder, plain, to, copied](WorkerTask::Job&) -> Result<> {
                   const QString off = folder.filePath(plain + QStringLiteral(".disabled"));
                   *copied = QFile::copy(QFileInfo::exists(off) ? off : folder.filePath(plain), to);
                   return {};
               }),
               [this, copied](int at) {
                   m_items[at].fromPool = *copied;
                   if (*copied) {
                       staged(at);
                       return;
                   }
                   m_items[at].state = QStringLiteral("failed");
                   m_items[at].problem = QStringLiteral("missing");
                   publish();
                   pump();
                   settleIfIdle();
               });
        return;
    }

    if (m_fault == QLatin1String("offline")) {
        QMetaObject::invokeMethod(this, [this, at] { fetched(at, false, 0, QStringLiteral("offline")); }, Qt::QueuedConnection);
        return;
    }
    // A file this PC already has, in any instance, is copied from there and not fetched again.
    if (!build.hash.isEmpty() && !ContentCache::find(build.hashType, build.hash).isEmpty()) {
        const QString path = step.staged;
        auto* take = new ContentCache::TakeTask({ { .path = path, .hashType = build.hashType, .hash = build.hash } });
        workOn(at, take, [this, take, path, size = build.size](int at) {
            if (!take->taken().contains(path)) {
                download(at);
                return;
            }
            m_items[at].fromPool = true;
            m_items[at].received = size;
            fetched(at, true, 200, QString());
        });
        return;
    }
    download(at);
}

void UpdateRun::workOn(int at, Task* work, const std::function<void(int at)>& then)
{
    const QString key = m_items.at(at).key;
    const QString state = m_items.at(at).state;
    const Task::Ptr task(work);
    m_items[at].work = task;
    connect(work, &Task::finished, this, [this, key, state, then] {
        const int at = indexOf(key);
        if (at < 0)
            return;
        m_items[at].work.reset();
        if (m_items.at(at).state == state && !m_ended && !m_cancelled)
            then(at);
        else if (!m_ended)
            pump();
    });
    task->start();
}

void UpdateRun::download(int at)
{
    Item& item = m_items[at];
    const Updates::SwapStep& step = m_journal.steps.at(at);
    const Updates::Build build = buildOf(step);
    if (build.browserOnly()) {
        item.state = QStringLiteral("browser");
        item.problem = QStringLiteral("browser");
        // It took a place among the downloads and gives it back at once, or the ones behind it would never be started.
        // Not from here: whoever hands out the places is still at it.
        QMetaObject::invokeMethod(
            this,
            [this] {
                pump();
                settleIfIdle();
            },
            Qt::QueuedConnection);
        return;
    }

    auto net = NetJob::Ptr(new NetJob(QStringLiteral("Update %1").arg(step.title), APPLICATION->network()));
    net->setAskRetry(false);
    auto action = Net::ApiRequest::makeFile(QUrl(build.url), step.staged);
    switch (Hashing::algorithmFromString(build.hashType)) {
        case Hashing::Algorithm::Sha1:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, build.hash));
            break;
        case Hashing::Algorithm::Sha512:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha512, build.hash));
            break;
        case Hashing::Algorithm::Md5:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Md5, build.hash));
            break;
        default:
            break;
    }
    net->addNetAction(action);
    item.net = net;
    const QString key = item.key;
    // A job of one download reports bytes while it runs and its count of tasks when it ends, so
    // the size the site gave stands, and only bytes up to it are believed.
    const qint64 expected = build.size;
    connect(net.get(), &Task::progress, this, [this, key, expected](qint64 current, qint64 total) {
        Item* it = itemFor(key);
        if (!it || current <= 1)
            return;
        if (expected <= 0 && total > it->size)
            it->size = total;
        it->received = it->size > 0 ? std::min(current, it->size) : current;
    });
    connect(net.get(), &Task::succeeded, this, [this, key] {
        const int at = indexOf(key);
        if (at >= 0 && m_items.at(at).state == QLatin1String("fetching"))
            fetched(at, true, 200, QString());
    });
    connect(net.get(), &Task::failed, this, [this, key, net](const QString& reason) {
        const int at = indexOf(key);
        if (at < 0 || m_items.at(at).state != QLatin1String("fetching"))
            return;
        const QList<Net::Request*> failures = net->getFailedActions();
        const int status = failures.isEmpty() || !failures.constFirst() ? 0 : failures.constFirst()->replyStatusCode();
        fetched(at, false, status, reason);
    });
    net->start();
}

void UpdateRun::stopNet(Item& item)
{
    if (item.work)
        item.work->abort();
    if (!item.net)
        return;
    NetJob::Ptr net = item.net;
    item.net.reset();
    disconnect(net.get(), nullptr, this, nullptr);
    if (net->isRunning())
        net->abort();
}

void UpdateRun::fetched(int at, bool ok, int status, const QString& reason)
{
    Item& item = m_items[at];
    Updates::SwapStep& step = m_journal.steps[at];
    const Updates::Build build = buildOf(step);
    item.net.reset();
    if (ok) {
        item.received = std::max(item.received, build.size);
        if (!item.fromPool && !build.hash.isEmpty()) {
            // Not put in place before the store has let go of it.
            workOn(at, new ContentCache::KeepTask({ { .path = step.staged, .hashType = build.hashType, .hash = build.hash } }),
                   [this](int at) { staged(at); });
            return;
        }
        staged(at);
        return;
    }
    QFile::remove(step.staged);
    item.state = QStringLiteral("failed");
    item.received = 0;
    if (reason == QLatin1String("offline"))
        item.problem = QStringLiteral("offline");
    else if (status == 429)
        item.problem = QStringLiteral("rateLimited");
    else if (status >= 500)
        item.problem = QStringLiteral("server");
    else if (status == 404 || status == 410)
        item.problem = QStringLiteral("withdrawn");
    else if (status == 403)
        item.problem = build.site == QLatin1String("curseforge") ? QStringLiteral("browser") : QStringLiteral("other");
    else if (status >= 200 && status < 300)
        item.problem = QStringLiteral("hashMismatch");
    else {
        // Nothing came back from anyone: no network, or a file that could not be written here.
        const QStorageInfo disk(m_journal.dir);
        if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < build.size + 1024 * 1024)
            item.problem = QStringLiteral("diskFull");
        else if (!QFileInfo(m_journal.newDir()).isWritable())
            item.problem = QStringLiteral("noPermission");
        else
            item.problem = QStringLiteral("offline");
    }
    if (item.problem == QStringLiteral("browser"))
        item.state = QStringLiteral("browser");
    waitOut(item);
    item.detail = reason;
    publish();
    pump();
    settleIfIdle();
}

void UpdateRun::waitOut(Item& item)
{
    // A site that asked us to slow down is asked again by itself, once, after a pause.
    if (item.problem == QLatin1String("rateLimited")) {
        item.retryIn = 30;
        m_retryTimer.start();
    }
    // So is everybody when it was the connection. One that turns out to be fine leaves it at this one more try.
    if (item.problem == QLatin1String("offline") && m_fault.isEmpty() && (Net::Online::silent() || Net::Online::get()->doubtful())) {
        item.retryIn = Net::Online::HELLO_MS / 1000 + 1;
        m_retryTimer.start();
    }
}

void UpdateRun::staged(int at)
{
    m_items[at].state = QStringLiteral("staged");
    m_journal.steps[at].state = QStringLiteral("staged");
    // Written down at most once a second while files come in: a run of fifty is not fifty writes.
    if (!m_saveTimer.isActive())
        m_saveTimer.start();
    publish();
    pump();
    settleIfIdle();
}

void UpdateRun::sample()
{
    qint64 bytes = 0;
    bool fetching = false;
    for (const Item& item : std::as_const(m_items)) {
        if (item.state == QLatin1String("fetching") || item.state == QLatin1String("staged") || item.state == QLatin1String("done"))
            bytes += item.received;
        fetching = fetching || item.state == QLatin1String("fetching");
    }
    const qint64 now = m_clock.elapsed();
    if (m_lastAt > 0 && now > m_lastAt) {
        const double instant = static_cast<double>(std::max<qint64>(0, bytes - m_lastBytes)) * 1000.0 / static_cast<double>(now - m_lastAt);
        m_speed = m_speed <= 0 ? instant : m_speed * 0.6 + instant * 0.4;
    }
    m_lastAt = now;
    m_lastBytes = bytes;
    if (!fetching) {
        m_sampler.stop();
        m_speed = 0;
        m_lastAt = 0;
    }
    publish();
}

void UpdateRun::settleIfIdle()
{
    if (!m_started || m_ended || m_swapping)
        return;
    for (const Item& item : std::as_const(m_items)) {
        if (item.state == QLatin1String("fetching") || item.state == QLatin1String("queued") || item.state == QLatin1String("paused"))
            return;
        // A file that is waited out (a site that asked us to slow down) is still to come.
        if (item.state == QLatin1String("failed") && item.retryIn > 0)
            return;
    }
    if (m_cancelled) {
        end();
        return;
    }
    // Fetched, but with something it needs still missing, a file waits: without that the game would not start.
    if (!placeable().isEmpty()) {
        swap();
        return;
    }
    bool browser = false;
    for (const Item& item : std::as_const(m_items))
        browser = browser || item.state == QLatin1String("browser");
    if (browser && m_job) {
        // The rest is in; what is left can only come through a browser.
        QVariantList manual;
        for (int at = 0; at < m_items.size(); at++) {
            if (m_items.at(at).state != QLatin1String("browser"))
                continue;
            const Updates::Build build = buildOf(m_journal.steps.at(at));
            manual.append(QVariantMap{ { "id", m_items.at(at).key },
                                       { "name", build.fileName },
                                       { "title", m_journal.steps.at(at).title },
                                       { "size", build.size },
                                       { "optional", false },
                                       { "url", pageOf(at) },
                                       { "state", QStringLiteral("needed") } });
        }
        m_job->setManual(manual);
        m_job->setStage(tr("Waiting for files from your browser"));
        m_job->setPhase(QStringLiteral("blocked"));
        if (Discover* discover = Discover::active())
            emit discover->manualDownloadNeeded(m_job);
        m_downloadsTimer.start();
        publish();
        return;
    }
    for (int at = 0; at < m_items.size(); at++) {
        Item& item = m_items[at];
        if (item.state != QLatin1String("staged"))
            continue;
        // What only comes along goes with the mod it came for. Trying that again brings it back.
        if (m_journal.steps.at(at).along()) {
            item.state = QStringLiteral("cancelled");
            continue;
        }
        item.state = QStringLiteral("failed");
        item.problem = QStringLiteral("needs");
    }
    // Every file was let go one by one: that is the whole run cancelled.
    m_cancelled = !m_items.isEmpty() && std::all_of(m_items.cbegin(), m_items.cend(), [](const Item& item) { return item.state == QLatin1String("cancelled"); });
    end();
}

Updates::FileOps UpdateRun::ops() const
{
    Updates::FileOps real = Updates::FileOps::real(writeIndex);
    if (m_fault.isEmpty() || m_fault == QLatin1String("offline"))
        return real;
    // A scripted run's fault: the step it names fails at the one move where that kind of fault happens
    // (setting the old file aside for a file in use, bringing the new one in for a full disk or a folder
    // that may not be written), and every other move, putting things back included, works.
    const QString fault = m_fault;
    const Updates::Journal journal = m_journal;
    const int at = m_faultAt;
    Updates::FileOps faulty = real;
    faulty.move = [real, fault, journal, at](const QString& from, const QString& to) {
        if (at >= 0 && at < journal.steps.size()) {
            const Updates::SwapStep& step = journal.steps.at(at);
            const bool oldOut = !step.oldName.isEmpty() && from == QDir(step.folder).filePath(step.oldName) && to.contains(QLatin1String("/kept/"));
            const bool newIn = QFileInfo(from).fileName() == QFileInfo(step.staged).fileName() && to == QDir(step.folder).filePath(step.newName);
            if (fault == QLatin1String("inUse") && oldOut)
                return Updates::FileProblem::InUse;
            if (fault == QLatin1String("diskFull") && newIn)
                return Updates::FileProblem::DiskFull;
            if (fault == QLatin1String("noPermission") && newIn)
                return Updates::FileProblem::NoPermission;
        }
        return real.move(from, to);
    };
    if (fault == QLatin1String("index")) {
        faulty.index = [real, journal, at](const Updates::SwapStep& step) {
            if (at >= 0 && at < journal.steps.size() && journal.steps.at(at).key == step.key)
                return false;
            return real.index(step);
        };
    }
    return faulty;
}

void UpdateRun::swap()
{
    InstanceItem* item = m_owner ? m_owner->m_library->itemFor(m_instanceId) : nullptr;
    // Files the game has open cannot be swapped, and swapping under a running game is asking for a crash.
    if (item && (item->running() || item->launching())) {
        if (!m_gameWatch) {
            m_gameWatch = connect(item, &InstanceItem::activityChanged, this, [this, item] {
                if (item->running() || item->launching())
                    return;
                disconnect(m_gameWatch);
                m_gameWatch = {};
                if (m_job)
                    m_job->setWaitingFor(QString());
                settleIfIdle();
            });
        }
        if (m_job) {
            m_job->setWaitingFor(QStringLiteral("game"));
            m_job->setStage(tr("Waits for %1 to close").arg(item->name()));
        }
        publish();
        return;
    }
    if (m_hold) {
        if (m_job)
            m_job->setStage(tr("Ready to install"));
        publish();
        return;
    }
    if (item && FolderSwap::beingRead(item->instance()->instanceRoot())) {
        if (m_job)
            m_job->setStage(tr("Waits until %1 has been copied").arg(item->name()));
        publish();
        QTimer::singleShot(1000, this, &UpdateRun::settleIfIdle);
        return;
    }
    if (item && !m_turn) {
        if (std::exchange(m_asked, true))
            return;
        const auto mine = [this] {
            m_asked = false;
            m_turn = true;
            // Looked at again from the start: the game can have been started while this waited.
            settleIfIdle();
            if (!m_swapping)
                giveTurnBack();
        };
        if (ModrinthShared::PackTurn::get()->take(item->instance()->instanceRoot(), this, mine)) {
            if (m_job)
                m_job->setStage(tr("Waits for another change to %1").arg(item->name()));
            publish();
        }
        return;
    }
    m_saveTimer.stop();
    m_journal.save();
    m_swapping = true;
    const QList<int> order = placeable();
    for (const int at : order)
        m_items[at].state = QStringLiteral("placing");
    if (m_job)
        m_job->setStage(tr("Installing the new files"));
    publish();

    const Updates::Journal journal = m_journal;
    const Updates::FileOps fileOps = ops();
    const QString loader = item ? m_owner->targetOf(item).loader : QString();
    const QStringList held = item ? m_owner->pinnedFiles(m_instanceId) : QStringList();
    auto* watcher = new QFutureWatcher<Placed>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const Placed result = watcher->result();
        watcher->deleteLater();
        swapped(result);
    });
    const QString mods = item ? item->instance()->modsRoot() : QString();
    watcher->setFuture(QtConcurrent::run([journal, fileOps, order, loader, held, mods, anyway = m_anyway, trusted = m_trusted] {
        Placed out;
        out.journal = journal;
        // What did not go in, and what therefore does not either.
        QStringList without;
        QList<LinkCheck::Change> changes;
        for (const int at : order) {
            const Updates::SwapStep& step = journal.steps.at(at);
            if (!mods.isEmpty() && QDir(step.folder) == QDir(mods) && step.state == QLatin1String("staged")) {
                if (!step.oldName.isEmpty() && !trusted.contains(step.key)) {
                    const LinkCheck::Reaches more = LinkCheck::newReach(QDir(mods).filePath(step.oldName), step.staged);
                    if (more) {
                        out.reach.insert(step.key, more.testFlag(LinkCheck::Reach::Programs) ? QStringLiteral("programs")
                                                   : more.testFlag(LinkCheck::Reach::SignIn) ? QStringLiteral("signin")
                                                                                             : QStringLiteral("code"));
                        without.append(step.key);
                        continue;
                    }
                }
                changes.append({ step.key, step.oldName, step.staged, step.newName });
            }
        }
        for (const LinkCheck::Hold& hold : changes.isEmpty() ? QList<LinkCheck::Hold>() : LinkCheck::holdsFor(mods, changes, anyway)) {
            out.unfit.insert(hold.key, hold);
            without.append(hold.key);
        }
        for (const int at : order) {
            const QString key = out.journal.steps.at(at).key;
            if (out.unfit.contains(key) || out.reach.contains(key))
                continue;
            const QStringList needs = out.journal.steps.at(at).needs();
            if (std::any_of(needs.cbegin(), needs.cend(), [&without](const QString& need) { return without.contains(need); })) {
                without.append(key);
                continue;
            }
            bool isHeld = false;
            if (Updates::alreadyThere(out.journal, at, loader, held, &isHeld)) {
                out.there.append(key);
                continue;
            }
            if (isHeld) {
                out.held.append(key);
                without.append(key);
                continue;
            }
            QList<int> on;
            Updates::FileProblem problem = Updates::switchOnFor(out.journal, at, fileOps, &on);
            if (problem == Updates::FileProblem::None)
                problem = Updates::swapOne(out.journal, at, fileOps);
            if (problem != Updates::FileProblem::None) {
                Updates::switchBack(out.journal, on, fileOps);
                out.problems.insert(key, problem);
                without.append(key);
            }
        }
        // A mod whose old file could not even be put back is put back once more before anyone hears of it,
        // the way a start after a crash would.
        Updates::repair(out.journal, Updates::FileOps::real(writeIndex));
        return out;
    }));
}

void UpdateRun::giveTurnBack()
{
    if (m_turn || m_asked)
        ModrinthShared::PackTurn::get()->done(this);
    m_turn = false;
    m_asked = false;
}

void UpdateRun::swapped(const Placed& placed)
{
    m_swapping = false;
    giveTurnBack();
    // Only the files that were being placed: others can have come in meanwhile, which the copy does not know.
    for (const Updates::SwapStep& step : placed.journal.steps) {
        const int at = indexOf(step.key);
        if (at < 0 || m_items.at(at).state != QLatin1String("placing"))
            continue;
        if (placed.there.contains(step.key)) {
            QFile::remove(step.staged);
            takeOut(at);
            continue;
        }
        Item& item = m_items[at];
        m_journal.steps[at] = step;
        if (step.finished()) {
            item.state = QStringLiteral("done");
            item.problem.clear();
        } else if (placed.held.contains(step.key)) {
            item.state = QStringLiteral("failed");
            item.problem = QStringLiteral("held");
        } else if (placed.unfit.contains(step.key)) {
            item.state = QStringLiteral("failed");
            item.problem = QStringLiteral("unfit");
            const LinkCheck::Hold hold = placed.unfit.value(step.key);
            item.detail = hold.other;
            const auto both = m_owner && !step.oldName.isEmpty() ? m_owner->stepForFile(m_instanceId, hold.file) : std::nullopt;
            item.beside = both && indexOf(both->key) < 0 ? hold.file : QString();
        } else if (placed.reach.contains(step.key)) {
            item.state = QStringLiteral("failed");
            item.problem = QStringLiteral("reach");
            item.detail = placed.reach.value(step.key);
        } else if (!placed.problems.contains(step.key)) {
            // It was its turn after something it needs, and that did not go in.
            item.state = QStringLiteral("staged");
        } else {
            item.state = QStringLiteral("failed");
            item.problem = Updates::problemWord(placed.problems.value(step.key));
        }
    }
    m_journal.save();
    publish();
    // One tried again while the others went in was not started then.
    pump();
    settleIfIdle();
}

void UpdateRun::end()
{
    m_ended = true;
    giveTurnBack();
    m_saveTimer.stop();
    m_sampler.stop();
    m_retryTimer.stop();
    m_downloadsTimer.stop();
    m_speed = 0;
    if (m_gameWatch) {
        disconnect(m_gameWatch);
        m_gameWatch = {};
    }
    m_journal.ended = QDateTime::currentMSecsSinceEpoch();
    const int done = m_journal.doneCount();
    // Over, one way or the other: only a run that never got here is one a later start finishes.
    m_journal.state = done > 0 ? QStringLiteral("done") : m_cancelled ? QStringLiteral("cancelled") : QStringLiteral("failed");
    // Files that were fetched and not used are let go; what was set aside stays for undo. A file that
    // only failed to go in stays fetched for this session, so trying again does not fetch it again.
    // So does everything while an old file could not be put back: the folder has the only copy, and the next start tries.
    const bool stuck = Updates::keepsOldFile(m_journal);
    bool keepStaged = stuck;
    for (int at = 0; at < m_items.size(); at++)
        keepStaged = keepStaged || (m_items.at(at).state == QLatin1String("failed") && m_journal.steps.at(at).state == QLatin1String("staged"));
    if (!keepStaged)
        QDir(m_journal.newDir()).removeRecursively();
    if (done > 0 || keepStaged) {
        Updates::Journal written = m_journal;
        if (stuck)
            written.state = QStringLiteral("running");
        written.save();
    } else {
        QDir(m_journal.dir).removeRecursively();
        // A download stopped a moment ago can still put its folder back as it lets go; the empty folder goes too.
        if (m_owner) {
            const QString dir = m_journal.dir;
            QTimer::singleShot(2000, m_owner.data(), [dir] {
                if (!QFileInfo::exists(QDir(dir).filePath(QStringLiteral("run.json"))))
                    QDir(dir).removeRecursively();
            });
        }
    }
    publish();
    emit finished();
}

void UpdateRun::cancel()
{
    m_cancelled = true;
    for (Item& item : m_items) {
        if (item.state == QLatin1String("fetching") || item.state == QLatin1String("queued") || item.state == QLatin1String("paused")
            || item.state == QLatin1String("browser") || (item.state == QLatin1String("staged") && !m_swapping)) {
            stopNet(item);
            item.state = QStringLiteral("cancelled");
        }
    }
    if (!m_swapping && !m_ended)
        end();
}

void UpdateRun::pauseAll()
{
    m_paused = true;
    for (Item& item : m_items) {
        if (item.state == QLatin1String("fetching")) {
            stopNet(item);
            item.state = QStringLiteral("queued");
            item.received = 0;
        }
    }
    if (m_job) {
        m_job->setPaused(true);
        m_job->setStage(tr("Paused"));
    }
    publish();
}

void UpdateRun::resumeAll()
{
    m_paused = false;
    if (m_job) {
        m_job->setPaused(false);
        m_job->setStage(tr("Getting the new files"));
    }
    publish();
    pump();
    settleIfIdle();
}

void UpdateRun::pauseFile(const QString& key)
{
    Item* item = itemFor(key);
    if (!item || (item->state != QLatin1String("fetching") && item->state != QLatin1String("queued")))
        return;
    stopNet(*item);
    item->state = QStringLiteral("paused");
    item->received = 0;
    publish();
    pump();
}

void UpdateRun::resumeFile(const QString& key)
{
    Item* item = itemFor(key);
    if (!item || item->state != QLatin1String("paused"))
        return;
    item->state = QStringLiteral("queued");
    publish();
    pump();
}

void UpdateRun::cancelFile(const QString& key)
{
    Item* item = itemFor(key);
    if (!item || item->state == QLatin1String("done") || item->state == QLatin1String("placing"))
        return;
    stopNet(*item);
    QFile::remove(m_journal.steps[indexOf(key)].staged);
    item->state = QStringLiteral("cancelled");
    item->received = 0;
    publish();
    pump();
    settleIfIdle();
}

void UpdateRun::retryFile(const QString& key)
{
    Item* item = itemFor(key);
    if (!item || (item->state != QLatin1String("failed") && item->state != QLatin1String("cancelled") && item->state != QLatin1String("browser")))
        return;
    const int at = indexOf(key);
    const bool ended = std::exchange(m_ended, false);
    if (item->problem == QLatin1String("unfit")) {
        if (const QString beside = std::exchange(item->beside, {}); beside.isEmpty()) {
            m_anyway.insert(key);
        } else if (const auto both = m_owner ? m_owner->stepForFile(m_instanceId, beside) : std::nullopt) {
            // The other one comes along, and whether the two fit is looked at again before either goes in.
            addStep(*both);
            item = itemFor(key);
        }
    }
    if (item->problem == QLatin1String("reach"))
        m_trusted.insert(key);
    item->retryIn = 0;
    item->problem.clear();
    item->state = again(at);
    reviveNeeds(at);
    if (ended) {
        // It starts anew, with another look at what the new versions need.
        m_started = false;
        if (Discover* discover = Discover::active())
            discover->reopenExternal(m_job);
        return;
    }
    publish();
    pump();
    settleIfIdle();
}

void UpdateRun::retryFailed()
{
    for (int at = 0; at < m_items.size(); at++) {
        Item& item = m_items[at];
        // One that was cancelled was let go on purpose; it has a retry of its own.
        if (item.state != QLatin1String("failed") && item.state != QLatin1String("browser"))
            continue;
        item.retryIn = 0;
        item.problem.clear();
        item.state = again(at);
        reviveNeeds(at);
    }
    if (m_ended)
        m_started = false;
    m_ended = false;
    m_fault.clear();
}

void UpdateRun::offerDownloads(const QString& folder)
{
    if (folder.isEmpty() || m_listing || std::none_of(m_items.cbegin(), m_items.cend(), [](const Item& item) { return item.state == QLatin1String("browser") && !item.work; }))
        return;
    const auto found = std::make_shared<QList<Download>>();
    auto* list = new WorkerTask([folder, found](WorkerTask::Job& job) -> Result<> {
        for (const QFileInfo& info : QDir(folder).entryInfoList(QDir::Files)) {
            if (job.stopped())
                return {};
            found->append({ info.fileName(), info.size(), info.lastModified().toMSecsSinceEpoch() });
        }
        return {};
    });
    m_listing = Task::Ptr(list);
    connect(list, &Task::finished, this, [this, folder, found] {
        m_listing.reset();
        if (!m_ended && !m_cancelled)
            matchDownloads(folder, *found);
    });
    list->start();
}

void UpdateRun::matchDownloads(const QString& folder, const QList<Download>& downloads)
{
    for (int at = 0; at < m_items.size(); at++) {
        Item& item = m_items[at];
        if (item.state != QLatin1String("browser") || item.work)
            continue;
        const Updates::Build build = buildOf(m_journal.steps.at(at));
        // Under its own name, or as the second copy a browser calls "mod (1).jar". That one is only told by what is in it,
        // so it takes a file whose hash the site gave.
        const Download* next = nullptr;
        for (const Download& one : downloads) {
            const bool named = one.name == build.fileName;
            if (!named && (build.hash.isEmpty() || build.size <= 0 || one.size != build.size))
                continue;
            // A browser writes a download in pieces: one that is not right yet is looked at again once there is more of it.
            if (const auto before = item.looked.constFind(one.name); before != item.looked.constEnd() && before.value() == std::make_pair(one.size, one.modified))
                continue;
            if (named || !next)
                next = &one;
        }
        if (!next)
            continue;
        const QString name = next->name;
        const std::pair<qint64, qint64> look(next->size, next->modified);
        const QString path = QDir(folder).filePath(name);
        const QString staged = QDir(m_journal.newDir()).filePath(QString::number(at) + QLatin1Char('-') + build.fileName);
        QDir().mkpath(m_journal.newDir());
        m_journal.steps[at].staged = staged;
        enum class Is { Unread, Another, Right };
        const auto found = std::make_shared<Is>(Is::Unread);
        auto* check = new WorkerTask([path, staged, build, found](WorkerTask::Job& job) -> Result<> {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return {};
            QCryptographicHash hash(build.hashType == QLatin1String("sha512") ? QCryptographicHash::Sha512 : QCryptographicHash::Sha1);
            hash.addData(&file);
            file.close();
            if (!build.hash.isEmpty() && QString::fromLatin1(hash.result().toHex()).compare(build.hash, Qt::CaseInsensitive) != 0) {
                *found = Is::Another;
                return {};
            }
            if (job.stopped())
                return {};
            QFile::remove(staged);
            // A copy: the download belongs to the person who made it.
            if (QFile::copy(path, staged))
                *found = Is::Right;
            return {};
        });
        workOn(at, check, [this, found, name, look, size = build.size](int at) {
            if (*found == Is::Another)
                m_items[at].looked.insert(name, look);
            if (*found != Is::Right)
                return;
            m_items[at].problem.clear();
            m_items[at].received = size;
            if (m_job && m_job->phase() == QLatin1String("blocked")) {
                m_job->setPhase(QStringLiteral("working"));
                m_job->setResumed(true);
            }
            this->staged(at);
        });
    }
}

void UpdateRun::holdBeforeSwap(bool on)
{
    m_hold = on;
    if (!on)
        settleIfIdle();
}

QString UpdateRun::describe(const QString& problem, QString* fix, QString* fixLabel) const
{
    const QString site = m_items.isEmpty() ? QString() : QString();
    Q_UNUSED(site)
    if (problem == QLatin1String("offline")) {
        *fix = tr("Check the connection, then try again.");
        *fixLabel = tr("Try again");
        return tr("No connection");
    }
    if (problem == QLatin1String("rateLimited")) {
        *fix = tr("Portal will try again in a moment.");
        *fixLabel = tr("Try again now");
        return tr("The site asked Portal to slow down");
    }
    if (problem == QLatin1String("server")) {
        *fix = tr("It usually clears up within minutes.");
        *fixLabel = tr("Try again");
        return tr("The site is having trouble");
    }
    if (problem == QLatin1String("hashMismatch")) {
        *fix = tr("It was deleted and nothing was changed. Download it again.");
        *fixLabel = tr("Download again");
        return tr("The file arrived damaged");
    }
    if (problem == QLatin1String("diskFull")) {
        *fix = tr("Free some space on this disk, then try again.");
        *fixLabel = tr("Try again");
        return tr("The disk is full");
    }
    if (problem == QLatin1String("inUse")) {
        *fix = tr("Close the program that has it open, usually the game, then try again.");
        *fixLabel = tr("Try again");
        return tr("Another program has the old file open");
    }
    if (problem == QLatin1String("withdrawn")) {
        *fix = tr("Check again for the newest version.");
        *fixLabel = tr("Check again");
        return tr("Its author took this version down");
    }
    if (problem == QLatin1String("browser")) {
        *fix = tr("Download it in your browser; Portal picks it up from your downloads folder.");
        *fixLabel = tr("Download in browser");
        return tr("Its author only allows downloads in a browser");
    }
    if (problem == QLatin1String("noPermission")) {
        *fix = tr("Check the permissions of the mods folder, then try again.");
        *fixLabel = tr("Try again");
        return tr("Portal isn't allowed to write to the mods folder");
    }
    if (problem == QLatin1String("missing")) {
        *fix = tr("Check again to see what's there now.");
        *fixLabel = tr("Check again");
        return tr("The old file is gone from the folder");
    }
    if (problem == QLatin1String("needs")) {
        *fix = tr("The game would not start without that, so this was left as it was. Try again.");
        *fixLabel = tr("Try again");
        return tr("Something it needs is not in yet");
    }
    if (problem == QLatin1String("held")) {
        *fix = tr("The updates that need it wait for a newer one. Unpin it, then try again.");
        *fixLabel = tr("Try again");
        return tr("An older version of it is pinned");
    }
    if (problem == QLatin1String("unfit")) {
        *fix = tr("The old version was kept.");
        *fixLabel = tr("Update anyway");
        return tr("Another mod doesn't work with this version");
    }
    if (problem == QLatin1String("reach")) {
        *fix = tr("The old version was kept. If you didn't expect this, look at the mod's page first.");
        *fixLabel = tr("Update anyway");
        return tr("This version can do more on this PC than the old one");
    }
    *fix = tr("Nothing was changed. Try again.");
    *fixLabel = tr("Try again");
    return tr("It could not be installed");
}

void UpdateRun::publish()
{
    if (!m_job)
        return;
    QVariantList files;
    qint64 received = 0;
    qint64 total = 0;
    int done = 0;
    int failed = 0;
    int pooled = 0;
    QStringList failedNames;
    for (int at = 0; at < m_items.size(); at++) {
        const Item& item = m_items.at(at);
        const Updates::SwapStep& step = m_journal.steps.at(at);
        QString fix;
        QString fixLabel;
        QString problemText = item.problem.isEmpty() ? QString() : describe(item.problem, &fix, &fixLabel);
        if (item.problem == QLatin1String("unfit")) {
            problemText = tr("This version doesn't work with %1").arg(item.detail);
            if (step.oldName.isEmpty()) {
                fix = tr("It was left out.");
                fixLabel = tr("Install anyway");
            } else if (!item.beside.isEmpty()) {
                fix = tr("%1 has an update too, and the two may work together.").arg(item.detail);
                fixLabel = tr("Update both");
            }
        } else if (item.problem == QLatin1String("reach")) {
            problemText = item.detail == QLatin1String("programs") ? tr("Unlike the old one, this version can start other programs on this PC")
                          : item.detail == QLatin1String("signin") ? tr("Unlike the old one, this version can read your Minecraft sign-in")
                                                                   : tr("Unlike the old one, this version can run code from outside the mod");
        }
        files.append(QVariantMap{ { "key", item.key },
                                  { "title", step.title },
                                  { "from", step.fromVersion },
                                  { "to", step.toVersion },
                                  { "isNew", step.oldName.isEmpty() || step.woken() },
                                  { "state", item.state },
                                  { "problem", item.problem },
                                  { "problemText", problemText },
                                  { "fix", fix },
                                  { "fixLabel", fixLabel },
                                  { "both", item.problem == QLatin1String("unfit") && !item.beside.isEmpty() },
                                  { "received", static_cast<double>(item.received) },
                                  { "size", static_cast<double>(item.size) },
                                  { "fromPool", item.fromPool },
                                  { "retryIn", item.retryIn },
                                  { "url", item.state == QLatin1String("browser") ? pageOf(at) : QString() } });
        if (item.state == QLatin1String("cancelled"))
            continue;
        total += item.size;
        received += item.state == QLatin1String("fetching") ? item.received : (item.state == QLatin1String("staged") || item.state == QLatin1String("placing") || item.state == QLatin1String("done")) ? item.size : 0;
        done += item.state == QLatin1String("done") ? 1 : 0;
        pooled += item.fromPool ? 1 : 0;
        if (item.state == QLatin1String("failed")) {
            failed++;
            failedNames.append(step.title + QStringLiteral(": ") + (item.problem == QLatin1String("unfit") ? tr("that version doesn't work with %1").arg(item.detail) : clauseFor(item.problem)));
        }
    }
    m_job->setFiles(files);
    m_job->setBytes(static_cast<double>(received), static_cast<double>(total));
    m_job->setSpeed(m_speed, m_speed > 1 ? static_cast<int>(static_cast<double>(std::max<qint64>(0, total - received)) / m_speed) : -1);
    m_job->setPaused(m_paused);
    const double fetchShare = total > 0 ? static_cast<double>(received) / static_cast<double>(total) : 0;
    const double placeShare = m_items.isEmpty() ? 0 : static_cast<double>(done) / static_cast<double>(m_items.size());
    m_job->setProgress(m_ended ? 1 : 0.02 + 0.83 * fetchShare + 0.15 * placeShare);
    QStringList notes;
    if (pooled > 0)
        notes.append(tr("%Ln files were already on this PC", "", pooled));
    m_job->setNote(notes.join(QStringLiteral(". ")));
    m_job->setCounts(done, failed);
    if (failed > 0)
        m_job->setError(failed == 1 ? failedNames.constFirst() : tr("%1 did not update: %2").arg(failed).arg(failedNames.mid(0, 3).join(QStringLiteral("; "))));
    else
        m_job->setError(QString());
}

}  // namespace Portal
