// SPDX-License-Identifier: GPL-3.0-only
// Discover's install queue: one job at a time is worked on, a job waiting for
// hand-downloaded files steps aside, and everything that touches an instance
// goes through the launcher's own tasks.
#include "DiscoverBackend.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "DiscoverImageProvider.h"
#include "DiscoverJob.h"
#include "FileSystem.h"
#include "InstanceImportTask.h"
#include "InstanceItem.h"
#include "InstanceContentFacts.h"
#include "InstanceList.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "QueueLeft.h"
#include "ShellLibrary.h"
#include "UpdatesBackend.h"
#include "PlayMods.h"
#include "discover/DiscoverFetch.h"
#include "discover/FittingBuild.h"
#include "icons/IconList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/InstanceReady.h"
#include "minecraft/WorldBackup.h"
#include "modplatform/PackRecord.h"
#include "modplatform/modrinth/shared/ModrinthSharedSyncTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "net/ApiRequest.h"
#include "net/NetJob.h"
#include "net/Online.h"
#include "settings/SettingsObject.h"
#include "net/SpeedLimit.h"
#include "SafeNames.h"
#include "packsource/GitHubAsk.h"
#include "packsource/GitHubPacks.h"
#include "ui/dialogs/BlockedModsDialog.h"
#include "portalaccount/PlayLedger.h"

namespace Portal {

namespace {

using Discovery::idList;

QUrl apiUrl(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

QString problemText(const QString& problem, const QString& site)
{
    if (site == QLatin1String("GitHub"))
        return GitHubPacks::problemText(problem);
    if (problem == QLatin1String("offline"))
        return Discover::tr("%1 could not be reached. Check your connection.").arg(site);
    if (problem == QLatin1String("rateLimited"))
        return Discover::tr("%1 is getting too many requests. Try again in a minute.").arg(site);
    if (problem == QLatin1String("notFound"))
        return Discover::tr("%1 no longer has this.").arg(site);
    return Discover::tr("%1 answered with an error. It usually clears up within minutes.").arg(site);
}

// What stopped something that could not be kept here: a full drive, or one that may not be written to.
QString whyHere()
{
    const QStorageInfo drive(APPLICATION->settings()->get("InstanceDir").toString());
    return drive.isValid() && drive.bytesAvailable() >= 0 && drive.bytesAvailable() < 64 * 1024 * 1024 ? QStringLiteral("diskFull") : QString();
}

// What stopped a download, in one word.
QString whyOf(const QList<Discovery::FilesTask::Failure>& failures)
{
    for (const Discovery::FilesTask::Failure& failure : failures) {
        if (!failure.problem.isEmpty())
            return whyHere().isEmpty() ? QStringLiteral("disk") : whyHere();
        // all of it came, and it was not the file it should have been
        if (failure.status >= 200 && failure.status < 300)
            return QStringLiteral("hashMismatch");
        if (failure.status == 404 || failure.status == 410)
            return QStringLiteral("notFound");
        if (failure.status == 401 || failure.status == 403)
            return QStringLiteral("browser");
        if (failure.status == 429 || failure.status >= 500)
            return QStringLiteral("server");
        if (failure.status == 0)
            return QStringLiteral("offline");
    }
    return {};
}

// Where a person downloads a file by hand.
QString filePage(const QString& source, const QString& type, const QString& slug, const QString& versionId)
{
    if (source == QLatin1String("curseforge")) {
        const QString section = type == QLatin1String("modpack")        ? QStringLiteral("modpacks")
                                : type == QLatin1String("resourcepack") ? QStringLiteral("texture-packs")
                                : type == QLatin1String("shader")       ? QStringLiteral("shaders")
                                : type == QLatin1String("datapack")     ? QStringLiteral("data-packs")
                                                                        : QStringLiteral("mc-mods");
        return QStringLiteral("https://www.curseforge.com/minecraft/%1/%2/files/%3").arg(section, slug, versionId);
    }
    if (source == GitHubPacks::kType)
        return QStringLiteral("https://github.com/%1/releases").arg(slug);
    return QStringLiteral("https://modrinth.com/%1/%2/version/%3").arg(type, slug, versionId);
}

}  // namespace

struct Discover::Run {
    DiscoverJob* job = nullptr;
    QString key;
    QString instanceId;
    QString versionId;
    QString type;
    Discovery::Target target;

    QList<Resolved> parts;
    QSet<QString> named;
    int pending = 0;
    QString failure;
    QString why;   // the reason in one word, for PlayLedger::failed
    QString from;  // where in Discover it was asked for, one of a few fixed names
    // What each of many was picked as, when it was asked for.
    QHash<QString, QString> pickedAs;
    QString wished;  // the folder of the world that was chosen for its data packs, if one was
    QString world;   // the one they go into: that, or the one played last
    // Its data packs change the land of a world, or are meant for a new one: the world is backed up before they go in.
    bool careful = false;
    bool backedUp = false;
    bool cancelled = false;
    // It failed while a server was silent, and whether that is the connection is being found out.
    bool doubted = false;

    QList<Discovery::InstallStep> steps;
    // Steps whose file has to be fetched by hand, with where it was found once it has been.
    QHash<int, QString> blocked;
    bool hashing = false;
    QHash<QString, Discovery::HandSum> sums;
    // Files picked up from the browser's folder, which leave it once they are in the instance: where
    // each was, and where in the game folder a pack put it.
    QHash<QString, QString> pickedUp;
    bool resume = false;
    shared_qobject_ptr<Discovery::FilesTask> files;

    // A modpack: the launcher's task, and the loop that holds it while files are fetched by hand.
    QPointer<Task> staged;
    QEventLoop* waiting = nullptr;
    QList<BlockedMod>* blockedMods = nullptr;
    QString hashType;

    // A pack update: the version the instance is leaving, for the way back.
    QString fromId;
    QString fromName;
    // The file of that version, while its list is being read (completeRecord).
    NetJob::Ptr record;

    // Work done elsewhere (a run of mod updates); empty for the queue's own installs.
    External external;

    // What each part is, which decides the folder it goes in, and which of the projects asked for needs it.
    QHash<QString, QString> kinds;
    QHash<QString, QString> neededBy;
    // Many favorites into one instance: the projects asked for, and what was left out or went in as
    // a beta, for the message the job ends with.
    QStringList many;
    // Asked for by a start that waits for it and says itself how it went.
    bool forPlay = false;
    // Settled by whoever asked: nothing is looked up, these go in.
    bool isGiven = false;
    QList<Discovery::InstallStep> given;
    QList<int> givenByHand;
    QList<Discovery::FilesTask::Wake> rest;
    QStringList leftOut;
    QStringList betas;
    // Data packs, asked for or needed, that have no world to go into.
    QStringList worldless;
    // Needed, there already and switched off.
    QList<Discovery::FilesTask::Wake> wake;
    // Something needed is a mod, and nothing here loads mods.
    bool noLoader = false;
    // Settings say that Portal does not install what a mod needs: it is named, and left to the player.
    bool needsLeft = false;
    // The jars have been asked whether they start beside what is there, and where that changed the choice, why.
    bool fitted = false;
    QStringList fitNotes;
    bool willNotStart = false;
};

// ---- the list ----

QVariantList Discover::queue() const
{
    QVariantList out;
    for (DiscoverJob* job : m_queue)
        out.append(QVariant::fromValue(static_cast<QObject*>(job)));
    return out;
}

int Discover::activeCount() const
{
    return static_cast<int>(std::count_if(m_queue.cbegin(), m_queue.cend(), [](const DiscoverJob* job) { return job->phase() == QLatin1String("queued") || job->phase() == QLatin1String("working"); }));
}

int Discover::blockedCount() const
{
    return static_cast<int>(std::count_if(m_queue.cbegin(), m_queue.cend(), [](const DiscoverJob* job) { return job->phase() == QLatin1String("blocked"); }));
}

int Discover::failedCount() const
{
    return static_cast<int>(std::count_if(m_queue.cbegin(), m_queue.cend(), [](const DiscoverJob* job) { return job->phase() == QLatin1String("failed"); }));
}

int Discover::doneCount() const
{
    return static_cast<int>(std::count_if(m_queue.cbegin(), m_queue.cend(), [](const DiscoverJob* job) { return job->phase() == QLatin1String("done"); }));
}

QObject* Discover::workingJob() const
{
    for (DiscoverJob* job : m_queue) {
        if (job->phase() == QLatin1String("working"))
            return job;
    }
    return nullptr;
}

void Discover::changed()
{
    QueueLeft::touched(this);
    Net::SpeedLimit::get()->setWaited(std::any_of(m_queue.cbegin(), m_queue.cend(), [this](DiscoverJob* job) {
        const std::shared_ptr<Run> run = runOf(job);
        return run && run->forPlay && job->phase() == QLatin1String("working");
    }));
    emit queueChanged();
}

// A start that waits for its mods asks for them again itself, and a run of updates has notes of its own.
QList<Discovery::InstallLeft> Discover::installsLeft() const
{
    QList<Discovery::InstallLeft> out;
    for (DiscoverJob* job : m_queue) {
        const std::shared_ptr<Run> run = m_runs.value(job);
        if (!run || run->external.start || run->forPlay || run->isGiven || run->cancelled || job->kind() != QLatin1String("install") || job->phase() == QLatin1String("done") ||
            job->phase() == QLatin1String("failed"))
            continue;
        Discovery::InstallLeft one;
        one.key = run->key;
        one.instance = run->instanceId;
        one.version = run->versionId;
        one.title = job->title();
        one.many = run->many;
        const QStringList keys = run->many.isEmpty() ? QStringList{ run->key } : run->many;
        for (const QString& key : keys) {
            if (const auto hit = m_hits.constFind(key); hit != m_hits.constEnd())
                one.hits.append(hit.value());
        }
        out.append(one);
    }
    return out;
}

bool Discover::hasIn(const QString& key, const QString& instanceId) const
{
    if (instanceId.isEmpty())
        return packInstance(key) != nullptr;
    const auto content = m_content.constFind(instanceId);
    return content != m_content.constEnd() && installedOf(content.value(), key) != nullptr;
}

void Discover::takeUp(const Discovery::InstallLeft& one)
{
    for (const QVariantMap& hit : one.hits)
        know(hit);
    if (one.many.isEmpty())
        install(one.key, one.instance, one.version);
    else
        installMany(one.many, one.instance, one.title, {});
}

std::shared_ptr<Discover::Run> Discover::runOf(QObject* job) const
{
    return m_runs.value(job);
}

QObject* Discover::jobFor(const QString& projectId, const QString& instanceId) const
{
    for (qsizetype i = m_queue.size() - 1; i >= 0; i--) {
        DiscoverJob* job = m_queue.at(i);
        if (job->projectId() == projectId && instanceId.isEmpty() && (job->kind() == QLatin1String("update") || job->kind() == QLatin1String("rollback"))) {
            // A pack can be there more than once: the update of one copy says nothing about the one that is shown.
            const InstanceItem* shown = packInstance(projectId);
            if (shown && shown->instanceId() != job->instanceId())
                continue;
        }
        if (job->projectId() == projectId && (instanceId.isEmpty() || job->instanceId() == instanceId))
            return job;
        // A favorite going in with others: the batch speaks for it until it is in.
        if (const std::shared_ptr<Run> run = m_runs.value(job); run && run->many.contains(projectId) && (instanceId.isEmpty() || job->instanceId() == instanceId) &&
                                                               job->phase() != QLatin1String("done"))
            return job;
    }
    // A run of updates that this project is part of speaks for it while it goes.
    if (UpdatesBackend* updates = UpdatesBackend::active(); updates && !instanceId.isEmpty()) {
        const auto content = m_content.constFind(instanceId);
        const Discovery::Installed* have = content == m_content.constEnd() ? nullptr : installedOf(content.value(), projectId);
        if (have && updates->keysRunning(instanceId).contains(have->key))
            return updates->runFor(instanceId);
    }
    return nullptr;
}

DiscoverJob* Discover::makeJob(const QString& projectId, const QString& kind, const QString& instanceId, const QString& title, const QString& type)
{
    // Older jobs for the same thing give way to the new one.
    for (qsizetype i = m_queue.size() - 1; i >= 0; i--) {
        DiscoverJob* old = m_queue.at(i);
        // A pack's new copy has no instance yet, so one replaces the other; the update of another copy is its own.
        const bool copies = type == QLatin1String("modpack") && kind == QLatin1String("install") && old->kind() == kind;
        const bool same = old->projectId() == projectId && (old->instanceId() == instanceId || copies);
        if (same && (old->phase() == QLatin1String("done") || old->phase() == QLatin1String("failed"))) {
            m_queue.removeAt(i);
            m_runs.remove(old);
            old->deleteLater();
        }
    }
    auto* job = new DiscoverJob(this);
    const QVariantMap hit = m_hits.value(projectId);
    const InstanceItem* item = m_library->itemFor(instanceId);
    QUrl icon = hit.value(QStringLiteral("icon")).toUrl();
    if (hit.isEmpty() && item)
        icon = item->icon();
    job->setIdentity(QStringLiteral("job-%1").arg(++m_jobSerial), projectId, title, icon, type, kind, Discovery::sourceOfKey(projectId));
    job->setInstance(instanceId, item ? item->name() : QString());
    job->setStage(tr("Queued"));
    // Asked for again: how it went the last time is no news any more.
    NoticeCentre::settle(job->noticeKey());
    m_queue.append(job);
    return job;
}

QObject* Discover::install(const QString& projectId, const QString& instanceId, const QString& versionId, const QString& from, const QString& world)
{
    const QVariantMap hit = m_hits.value(projectId);
    if (hit.isEmpty())
        return nullptr;
    const QString type = hit.value(QStringLiteral("type")).toString();
    const QString target = type == QLatin1String("modpack") ? QString() : instanceId;
    if (type != QLatin1String("modpack") && !m_library->itemFor(target))
        return nullptr;
    // Something the instance has, with a newer version waiting: that is a run of updates, swapped whole
    // and kept for undo, rather than an install over the top of it.
    if (type != QLatin1String("modpack")) {
        UpdatesBackend* updates = UpdatesBackend::active();
        const Discovery::Installed* have = installedOf(contentFor(target), projectId);
        // There as the mod, and wanted as the data pack: an update of the one is not the other.
        const bool same = have && (have->type.isEmpty() || have->type == type);
        const QVariantMap offer = updates && same ? updates->offer(target, have->key) : QVariantMap();
        if (!offer.isEmpty() && (versionId.isEmpty() || versionId == offer.value(QStringLiteral("toId")).toString()))
            return updates->start(target, { have->key });
    }
    for (DiscoverJob* job : std::as_const(m_queue)) {
        const bool sameTarget = type == QLatin1String("modpack") ? job->kind() == QLatin1String("install") : job->instanceId() == target;
        const auto going = runOf(job);
        if (job->projectId() == projectId && sameTarget && (!going || going->wished == world) && job->phase() != QLatin1String("done") && job->phase() != QLatin1String("failed"))
            return job;
    }
    DiscoverJob* job = makeJob(projectId, QStringLiteral("install"), target, hit.value(QStringLiteral("title")).toString(), type);
    const QVariantMap known = plan(projectId, target, versionId).toMap();
    job->setVersion(versionId, known.value(QStringLiteral("versionNumber")).toString());
    auto run = std::make_shared<Run>();
    run->job = job;
    run->key = projectId;
    run->instanceId = target;
    run->versionId = versionId;
    run->type = type;
    run->from = from;
    run->wished = type == QLatin1String("datapack") ? world : QString();
    m_runs.insert(job, run);
    changed();
    pump();
    return job;
}

QObject* Discover::installMany(const QStringList& keys, const QString& instanceId, const QString& title, const QUrl& icon, const QString& from, const QString& world, bool careful)
{
    if (keys.isEmpty() || !m_library->itemFor(instanceId))
        return nullptr;
    // Pressed twice: the same ones into the same place are on their way already.
    for (DiscoverJob* job : std::as_const(m_queue)) {
        const auto going = runOf(job);
        if (going && going->many == keys && going->instanceId == instanceId && going->wished == world && job->phase() != QLatin1String("done") && job->phase() != QLatin1String("failed"))
            return job;
    }
    const QString batch = QStringLiteral("many:%1:%2").arg(instanceId).arg(m_jobSerial + 1);
    DiscoverJob* job = makeJob(batch, QStringLiteral("install"), instanceId, title, QStringLiteral("mod"));
    job->setIdentity(job->jobId(), batch, title, icon.isEmpty() ? job->icon() : icon, QStringLiteral("mod"), QStringLiteral("install"), Discovery::sourceOfKey(keys.constFirst()));
    auto run = std::make_shared<Run>();
    run->job = job;
    run->key = batch;
    run->instanceId = instanceId;
    run->type = QStringLiteral("mod");
    run->many = keys;
    for (const QString& key : keys)
        run->pickedAs.insert(key, typeOf(key));
    run->from = from;
    run->wished = world;
    run->careful = careful;
    m_runs.insert(job, run);
    changed();
    pump();
    return job;
}

void Discover::markForPlay(const std::shared_ptr<Run>& run)
{
    run->forPlay = true;
    // It has been put at the end of the line already.
    changed();
    pump();
}

QObject* Discover::addGiven(const QList<Discovery::InstallStep>& steps, const QList<int>& byHand, const QList<Discovery::FilesTask::Wake>& rest, const QString& instanceId, const QString& title)
{
    if (!m_library->itemFor(instanceId))
        return nullptr;
    const QString batch = QStringLiteral("given:%1").arg(instanceId);
    DiscoverJob* job = makeJob(batch, QStringLiteral("install"), instanceId, title, QStringLiteral("mod"));
    auto run = std::make_shared<Run>();
    run->job = job;
    run->key = batch;
    run->instanceId = instanceId;
    run->type = QStringLiteral("mod");
    run->isGiven = true;
    run->given = steps;
    run->givenByHand = byHand;
    run->rest = rest;
    run->forPlay = true;
    m_runs.insert(job, run);
    changed();
    pump();
    return job;
}

QObject* Discover::updatePack(const QString& projectId, const QString& versionId)
{
    const InstanceItem* item = packInstance(projectId);
    const QVariantMap what = updatePlan(projectId, versionId).toMap();
    if (!item || what.isEmpty())
        return nullptr;
    const QString toId = what.value(QStringLiteral("versionId")).toString();
    if (what.value(QStringLiteral("newest")).toBool()) {
        // Nothing to do, and whatever said there was an update no longer says so.
        item->instance()->setUpdateAvailableVersion(QString());
        item->instance()->setUpdateAvailable(false);
        return nullptr;
    }
    if (!toId.isEmpty() && toId == item->instance()->getManagedPackVersionID())
        return nullptr;
    for (DiscoverJob* job : std::as_const(m_queue)) {
        if (job->projectId() == projectId && job->instanceId() == item->instanceId() && job->phase() != QLatin1String("done") && job->phase() != QLatin1String("failed"))
            return job;
    }
    DiscoverJob* job = makeJob(projectId, QStringLiteral("update"), item->instanceId(), m_hits.value(projectId).value(QStringLiteral("title")).toString(), QStringLiteral("modpack"));
    // The version the player was shown. Without one the run asks for the list first, and picks from that.
    const QString wanted = toId.isEmpty() ? versionId : toId;
    job->setVersion(wanted, what.value(QStringLiteral("to")).toString());
    job->setFromVersion(what.value(QStringLiteral("from")).toString());
    auto run = std::make_shared<Run>();
    run->job = job;
    run->key = projectId;
    run->instanceId = item->instanceId();
    run->versionId = wanted;
    run->type = QStringLiteral("modpack");
    run->fromId = item->instance()->getManagedPackVersionID();
    run->fromName = item->instance()->getManagedPackVersionName();
    m_runs.insert(job, run);
    changed();
    pump();
    return job;
}

// The same update as above, to the version written down by the last one.
QObject* Discover::rollback(const QString& projectId)
{
    const QVariantMap back = packBack(projectId);
    const InstanceItem* item = packInstance(projectId);
    if (back.isEmpty() || !item)
        return nullptr;
    for (DiscoverJob* job : std::as_const(m_queue)) {
        if (job->projectId() == projectId && job->instanceId() == item->instanceId() && job->phase() != QLatin1String("done") && job->phase() != QLatin1String("failed"))
            return job;
    }
    DiscoverJob* job = makeJob(projectId, QStringLiteral("rollback"), item->instanceId(), m_hits.value(projectId).value(QStringLiteral("title")).toString(), QStringLiteral("modpack"));
    job->setVersion(back.value(QStringLiteral("versionId")).toString(), back.value(QStringLiteral("version")).toString());
    job->setFromVersion(back.value(QStringLiteral("from")).toString());
    auto run = std::make_shared<Run>();
    run->job = job;
    run->key = projectId;
    run->instanceId = item->instanceId();
    run->versionId = back.value(QStringLiteral("versionId")).toString();
    run->type = QStringLiteral("modpack");
    m_runs.insert(job, run);
    changed();
    pump();
    return job;
}

// The mods' own updates are a run of the updates backend; it is the one that knows what is held and skipped.
QObject* Discover::updateAll(const QString& instanceId)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    return updates ? updates->start(instanceId, {}) : nullptr;
}

DiscoverJob* Discover::addExternal(const QString& projectId, const QString& kind, const QString& instanceId, const QString& title, External hooks)
{
    DiscoverJob* job = makeJob(projectId, kind, instanceId, title, QStringLiteral("mod"));
    auto run = std::make_shared<Run>();
    run->job = job;
    run->key = projectId;
    run->instanceId = instanceId;
    run->type = QStringLiteral("mod");
    run->external = std::move(hooks);
    m_runs.insert(job, run);
    changed();
    pump();
    return job;
}

void Discover::externalFinished(DiscoverJob* job, bool ok, const QString& stage)
{
    if (!job || !m_queue.contains(job))
        return;
    if (ok)
        finishJob(job, stage);
    else
        failJob(job, stage);
}

void Discover::reopenExternal(DiscoverJob* job)
{
    if (!job || !m_queue.contains(job))
        return;
    job->setError(QString());
    job->setStage(tr("Queued"));
    job->setPhase(QStringLiteral("queued"));
    changed();
    pump();
}

Discover* Discover::ensure(Library* library, App* app, QObject* window)
{
    if (!s_active || s_active->parent() != window)
        new Discover(library, app, window);
    return s_active;
}

void Discover::pump()
{
    if (m_held)
        return;
    const auto awaited = [this](DiscoverJob* job) {
        const std::shared_ptr<Run> run = runOf(job);
        return run && run->forPlay;
    };
    auto* working = qobject_cast<DiscoverJob*>(workingJob());
    if (working && std::any_of(m_queue.cbegin(), m_queue.cend(), [&awaited](DiscoverJob* job) { return job->phase() == QLatin1String("working") && awaited(job); }))
        return;
    // What somebody waits for before they can play goes first.
    QList<DiscoverJob*> line = m_queue;
    std::stable_partition(line.begin(), line.end(), awaited);
    for (DiscoverJob* job : std::as_const(line)) {
        if (job->phase() != QLatin1String("queued"))
            continue;
        // It does not wait behind a long download either, as long as the two have nothing to do with each other.
        if (working && (!awaited(job) || job->type() == QLatin1String("modpack") || job->instanceId().isEmpty() || job->instanceId() == working->instanceId()))
            continue;
        // Only one modpack is built at a time; the launcher's tasks for it are not made to overlap.
        if (job->type() == QLatin1String("modpack") && m_packRun)
            continue;
        // Nor while a pack from a file goes in: its questions would be answered here. Library::creatingChanged comes
        // when it is done.
        if (job->type() == QLatin1String("modpack") && Discovery::Prompts::active() && Discovery::Prompts::active() != this)
            continue;
        // It would only fail. It keeps its place and starts by itself once the connection is back.
        if (Discovery::pointless()) {
            job->setWaitingFor(QStringLiteral("internet"));
            continue;
        }
        job->setWaitingFor(QString());
        startJob(job);
        return;
    }
}

void Discover::startJob(DiscoverJob* job)
{
    std::shared_ptr<Run> run = runOf(job);
    if (!run) {
        failJob(job, tr("This install lost its place in the queue. Start it again."));
        return;
    }
    job->setPhase(QStringLiteral("working"));
    changed();
    if (run->external.start) {
        job->addAttempt();
        run->external.start();
        return;
    }
    if (run->resume) {
        run->resume = false;
        placeFound(run);
        return;
    }
    job->addAttempt();
    job->setProgress(0.02);
    if (run->type == QLatin1String("modpack"))
        startPack(run);
    else
        startResource(run);
}

void Discover::failJob(DiscoverJob* job, const QString& reason, const QString& why)
{
    const std::shared_ptr<Run> lost = runOf(job);
    // Something did not answer a moment ago. Whether that was the connection is known in a few seconds, and until
    // then this is no failure.
    if (lost && !lost->cancelled && !lost->external.start && Net::Online::get()->doubtful() && !lost->doubted) {
        lost->doubted = true;
        QTimer::singleShot(Net::Online::HELLO_MS + 500, this, [this, guard = QPointer<DiscoverJob>(job), reason, why] {
            const std::shared_ptr<Run> run = guard ? runOf(guard) : nullptr;
            if (!run || run->cancelled || guard->phase() != QLatin1String("working"))
                return;
            failJob(guard, reason, why);
            run->doubted = false;
        });
        return;
    }
    if (lost && !lost->cancelled && !lost->external.start && Net::Online::silent()) {
        lost->failure.clear();
        lost->why.clear();
        job->setProgress(0);
        job->setStage(tr("Queued"));
        job->setWaitingFor(QStringLiteral("internet"));
        job->setPhase(QStringLiteral("queued"));
        changed();
        pump();
        return;
    }
    job->setError(reason);
    job->setStage(tr("Failed"));
    job->setPhase(QStringLiteral("failed"));
    changed();
    emit installFailed(job);
    // Mod updates are counted by the run itself, which knows what each file ran into.
    if ((job->kind() == QLatin1String("install") || job->kind() == QLatin1String("update")) && why != QLatin1String("stopped"))
        PortalAccount::PlayLedger::failed(job->kind(), why);
    // A run of mod updates says itself what went through and what did not.
    if (job->kind() == QLatin1String("modUpdate")) {
        pump();
        return;
    }
    if (const auto run = runOf(job); run && run->forPlay) {
        pump();
        return;
    }
    const QString headline = job->kind() == QLatin1String("update")     ? tr("%1 did not update").arg(job->title())
                             : job->kind() == QLatin1String("rollback") ? tr("%1 couldn't go back to the earlier version").arg(job->title())
                                                                         : tr("%1 did not install").arg(job->title());
    Notices::Notice n;
    n.key = job->noticeKey();
    n.act = Notices::Act::Fix;
    n.weight = Notices::Weight::Now;
    n.title = headline;
    n.detail = reason;
    n.icon = QStringLiteral("triangle-alert");
    n.button = tr("Try again");
    n.action = QStringLiteral("discover.retry");
    // What the button falls back on once Portal has been closed in between and the queue has forgotten the job.
    n.args = { { "projectId", job->projectId() }, { "type", job->type() } };
    NoticeCentre::outcome(job->askedAt(), QStringLiteral("error"), n);
    pump();
}

void Discover::finishJob(DiscoverJob* job, const QString& stage)
{
    job->setProgress(1);
    job->setStage(stage);
    job->setPhase(QStringLiteral("done"));
    bump();
    changed();
    emit installFinished(job);
    if (job->kind() == QLatin1String("modUpdate")) {
        pump();
        return;
    }
    if (job->kind() == QLatin1String("install")) {
        PortalAccount::PlayLedger::count(QStringLiteral("discover.install"));
        if (const auto done = runOf(job); done && !done->from.isEmpty())
            PortalAccount::PlayLedger::count(QStringLiteral("from.") + done->from);
    }
    if (const auto asked = runOf(job); asked && asked->forPlay) {
        pump();
        return;
    }
    const QString where = job->instanceName();
    QString title = tr("%1 installed").arg(job->title());
    QString detail = where.isEmpty() ? QString() : tr("Added to %1").arg(where);
    if (job->kind() == QLatin1String("update")) {
        title = tr("%1 updated to %2").arg(job->title(), job->versionNumber());
        detail = job->note().isEmpty() ? where : where + QStringLiteral(". ") + job->note();
    } else if (job->kind() == QLatin1String("rollback")) {
        title = tr("%1 is back on %2").arg(job->title(), job->versionNumber());
        detail = where;
    } else if (job->type() == QLatin1String("modpack")) {
        detail = tr("A new instance, %1, is in your library").arg(where);
    } else if (!job->alsoInstalls().isEmpty()) {
        detail = tr("Added to %1, with %2").arg(where, job->alsoInstalls().join(QStringLiteral(", ")));
    }
    const std::shared_ptr<Run> run = runOf(job);
    // Said of data packs that were asked for. One that a mod brought along is only named.
    const QString world = run && !run->world.isEmpty() && (!run->many.isEmpty() || run->type == QLatin1String("datapack")) && std::any_of(run->parts.cbegin(), run->parts.cend(), [&run](const Resolved& part) { return run->kinds.value(part.key) == QLatin1String("datapack"); })
                              ? worldName(run->instanceId, run->world)
                              : QString();
    if (!world.isEmpty() && job->kind() == QLatin1String("install"))
        detail = job->alsoInstalls().isEmpty() ? tr("Added to the world %1 in %2").arg(world, where) : tr("Added to the world %1 in %2, with %3").arg(world, where, job->alsoInstalls().join(QStringLiteral(", ")));
    const QString missing = job->missing().join(QStringLiteral(", "));
    const QString woken = run && run->files ? run->files->woken().join(QStringLiteral(", ")) : QString();
    const bool noLoader = run && run->noLoader;
    const QString worldless = run && !run->worldless.isEmpty() ? tr("Skipped, because this instance has no world yet: %1.").arg(run->worldless.join(QStringLiteral(", "))) : QString();
    const bool needsLeft = run && run->needsLeft;
    if (job->kind() == QLatin1String("install") && (!missing.isEmpty() || !woken.isEmpty() || !worldless.isEmpty())) {
        QStringList lines{ detail + QLatin1Char('.') };
        if (!woken.isEmpty())
            lines.append(tr("Switched on %1, which it needs.").arg(woken));
        if (!missing.isEmpty())
            lines.append(needsLeft  ? tr("It also needs %1. Your settings leave that to you.").arg(missing)
                         : noLoader ? tr("It also needs %1, but this instance has no mod loader. Add one on the instance's page first.").arg(missing)
                                    : tr("It also needs %1, which has nothing that fits this instance.").arg(missing));
        if (!worldless.isEmpty())
            lines.append(worldless);
        detail = lines.join(QLatin1Char(' '));
    }
    if (run && run->many.isEmpty() && !run->fitNotes.isEmpty())
        // First, because a message that is not pointed at shows two lines.
        detail = run->fitNotes.join(QLatin1Char(' ')) + QLatin1Char(' ') + detail + (detail.endsWith(QLatin1Char('.')) ? QString() : QStringLiteral("."));
    if (run && !run->many.isEmpty()) {
        // Many in one go: what went in, what came with them, and what did not, in one message.
        int added = 0;
        for (const Resolved& part : std::as_const(run->parts))
            added += run->many.contains(part.key) ? 1 : 0;
        // A collection has a name of its own.
        const bool named = run->from == QLatin1String("collection");
        title = added == 0 ? tr("Nothing new for %1").arg(where) : named ? tr("%1 added to %2").arg(job->title(), where) : added == 1 ? tr("1 favorite added to %1").arg(where) : tr("%1 favorites added to %2").arg(added).arg(where);
        QStringList lines;
        if (named && added > 0)
            lines.append(tr("%Ln are new.", "", added));
        if (added > 0 && !world.isEmpty())
            lines.append(tr("The data packs are in the world %1.").arg(world));
        if (added == 0)
            lines.append(run->leftOut.isEmpty() && worldless.isEmpty() ? tr("Everything was there already.") : tr("The others were there already."));
        if (!job->alsoInstalls().isEmpty())
            lines.append(tr("With %1, which they need.").arg(job->alsoInstalls().join(QStringLiteral(", "))));
        if (!woken.isEmpty())
            lines.append(tr("Switched on %1, which they need.").arg(woken));
        if (!run->leftOut.isEmpty())
            lines.append(tr("Skipped, because there's no version for this instance: %1.").arg(run->leftOut.join(QStringLiteral(", "))));
        if (!worldless.isEmpty())
            lines.append(worldless);
        if (!run->betas.isEmpty())
            lines.append(run->betas.size() == 1 ? tr("%1 is a beta, the only build there is.").arg(run->betas.constFirst())
                                                : tr("%1 are betas, the only builds there are.").arg(run->betas.join(QStringLiteral(", "))));
        lines += run->fitNotes;
        if (!missing.isEmpty())
            lines.append(needsLeft ? tr("Some of them also need %1. Your settings leave that to you.").arg(missing)
                                   : tr("Some of them also need %1, which has nothing that fits this instance.").arg(missing));
        detail = lines.join(QLatin1Char(' '));
    }
    const bool willNotStart = run && run->willNotStart;
    if (willNotStart && run->many.isEmpty())
        title = tr("The game won't start with %1 yet").arg(job->title());
    const QString tone = missing.isEmpty() && worldless.isEmpty() && !willNotStart ? QStringLiteral("success") : QStringLiteral("warning");
    const bool made = job->type() == QLatin1String("modpack") && job->kind() == QLatin1String("install") && !job->instanceId().isEmpty();
    if (made && QDateTime::currentMSecsSinceEpoch() - job->askedAt() >= NoticeCentre::LONG_WORK_MS) {
        NoticeCentre::settle(job->noticeKey());
        NoticeCentre::tell(NoticeCentre::ready(job->instanceId(), where, job->icon().toString()));
    } else if (job->instanceId().isEmpty()) {
        m_app->toast(tone, title, detail);
    } else {
        Notices::Notice n;
        n.key = job->noticeKey();
        n.act = Notices::Act::See;
        n.weight = Notices::Weight::Now;
        n.title = title;
        n.detail = detail;
        n.icon = missing.isEmpty() && !willNotStart ? QStringLiteral("package-check") : QStringLiteral("triangle-alert");
        n.image = job->icon().toString();
        n.button = tr("Open instance");
        n.page = QStringLiteral("instance");
        n.args = { { "id", job->instanceId() } };
        n.fold = QStringLiteral("installed");
        n.folded = tr("%1 downloads are done");
        n.until = QDateTime::currentMSecsSinceEpoch() + 7 * 24 * 3600 * 1000LL;
        NoticeCentre::outcome(job->askedAt(), tone, n);
    }
    pump();
}

// ---- mods, resource packs, shaders and data packs ----

void Discover::startResource(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    const InstanceItem* item = m_library->itemFor(run->instanceId);
    if (!item) {
        failJob(job, tr("The instance this was going into is no longer in the library."));
        return;
    }
    run->target = targetOf(item);
    if (run->isGiven) {
        run->steps = run->given;
        run->blocked.clear();
        for (const int at : std::as_const(run->givenByHand))
            run->blocked.insert(at, QString());
        if (run->blocked.isEmpty())
            startFiles(run);
        else
            blockJob(run);
        return;
    }
    const bool many = !run->many.isEmpty();
    // Which worlds there are is known once the folders have been read.
    if (!many && run->type != QLatin1String("datapack") && folderFor(item, run->type).isEmpty()) {
        failJob(job, fitFor(run->key, item).reason);
        return;
    }
    run->parts.clear();
    run->named.clear();
    run->failure.clear();
    run->why.clear();
    run->blocked.clear();
    run->kinds.clear();
    run->neededBy.clear();
    run->leftOut.clear();
    run->betas.clear();
    run->worldless.clear();
    run->backedUp = false;
    run->wake.clear();
    run->noLoader = false;
    run->fitted = false;
    run->fitNotes.clear();
    run->willNotStart = false;
    run->needsLeft = APPLICATION->settings()->get("ModDependenciesDisabled").toBool();
    job->setMissing({});
    job->setStage(tr("Resolving"));
    job->setProgress(0.05);
    // What is there is looked at again first: something may have been taken out or put in by hand since,
    // and that decides what else has to come along.
    whenRead(run->instanceId, [this, run] {
        if (!run->cancelled)
            resolveAsked(run);
    });
}

void Discover::resolveAsked(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    const InstanceItem* item = m_library->itemFor(run->instanceId);
    if (!item) {
        failJob(job, tr("The instance this was going into is no longer in the library."));
        return;
    }
    const bool many = !run->many.isEmpty();
    run->world = worldFor(item, run->wished);
    if (!many && run->type == QLatin1String("datapack") && folderFor(item, run->type, run->world).isEmpty()) {
        const QString why = fitFor(run->key, item).reason;
        failJob(job, run->world.isEmpty() && !why.isEmpty() ? why : tr("The world this was going into is no longer there."));
        return;
    }
    QList<QPair<QString, QString>> roots;
    if (many) {
        // Looked at now rather than when the plan was made: a second copy of a mod is what a player least wants.
        const Content& have = contentFor(run->instanceId);
        for (const QString& key : std::as_const(run->many)) {
            if (installedOf(have, key, run->world))
                continue;
            const QString type = run->pickedAs.value(key, typeOf(key));
            if (folderFor(item, type, run->world).isEmpty()) {
                (type == QLatin1String("datapack") ? run->worldless : run->leftOut).append(titleOf(key).isEmpty() ? key : titleOf(key));
                continue;
            }
            run->kinds.insert(key, type);
            roots.append({ key, QString() });
        }
        if (run->worldless.size() == run->many.size()) {
            failJob(job, tr("Data packs go into a world. Make one in the game first."));
            return;
        }
        if (run->leftOut.size() + run->worldless.size() == run->many.size()) {
            failJob(job, tr("None of them can go into this instance: %1.").arg((run->leftOut + run->worldless).join(QStringLiteral(", "))));
            return;
        }
        if (roots.isEmpty()) {
            finishJob(job, tr("Already there"));
            return;
        }
    } else {
        run->kinds.insert(run->key, run->type);
        roots.append({ run->key, run->versionId });
    }
    for (const auto& root : std::as_const(roots))
        run->named.insert(root.first);
    run->pending = static_cast<int>(roots.size());
    for (const auto& root : std::as_const(roots)) {
        resolveOne(run, root.first, root.second, run->kinds.value(root.first), run->target, [this, run, many](const Resolved& resolved) {
            if (run->cancelled)
                return;
            if (!resolved.ok && many && !resolved.unreached) {
                // One favorite with no build for this instance does not hold up the rest.
                run->leftOut.append(titleOf(resolved.key).isEmpty() ? resolved.key : titleOf(resolved.key));
            } else if (!resolved.ok) {
                if (run->failure.isEmpty()) {
                    run->failure = resolved.error;
                    run->why = resolved.why;
                }
            } else {
                run->parts.append(resolved);
                resolveNeeds(run, resolved);
            }
            if (--run->pending == 0)
                resolveSettled(run);
        });
    }
}

// Finds the build of one project that goes into the target: the one asked for by
// id, or the newest that fits. Also makes sure the project's name and slug are
// known, since the record written next to the file needs them.
void Discover::resolveOne(const std::shared_ptr<Run>& run,
                          const QString& key,
                          const QString& versionId,
                          const QString& type,
                          const Discovery::Target& target,
                          std::function<void(const Resolved&)> done)
{
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const QString raw = Discovery::rawIdOfKey(key);
    const QString site = sourceName(Discovery::sourceOfKey(key));

    // Second half: the project itself.
    auto withPack = [this, run, key, type, flame, raw, site, done](Resolved resolved) {
        if (m_projects.value(key).packKnown || m_hits.contains(key)) {
            resolved.pack = m_projects.value(key).packKnown ? m_projects.value(key).pack : packFrom(m_hits.value(key));
            resolved.title = resolved.pack.name;
            resolved.ok = true;
            done(resolved);
            return;
        }
        const QString url = flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/") + raw : Discovery::modrinthBase() + QStringLiteral("/project/") + raw;
        const bool github = Discovery::sourceOfKey(key) == GitHubPacks::kType;
        const auto answered = [this, run, key, type, flame, github, site, done, resolved](const Discovery::Reply& reply) mutable {
            if (run->cancelled)
                return;
            const QJsonObject root = QJsonDocument::fromJson(reply.body).object();
            const QJsonObject project = flame ? root.value(QStringLiteral("data")).toObject() : root;
            if (!reply.ok || project.isEmpty()) {
                resolved.error = problemText(reply.problem, site);
                resolved.why = reply.problem;
                resolved.unreached = reply.problem != QLatin1String("notFound");
                done(resolved);
                return;
            }
            QVariantMap hit = github ? GitHubPacks::readProject(reply.body).hit : flame ? Discovery::curseforgeProject(project, type) : Discovery::modrinthProject(project, type);
            hit.insert(QStringLiteral("id"), key);
            remember(hit);
            resolved.pack = packFrom(hit);
            resolved.title = resolved.pack.name;
            resolved.ok = true;
            done(resolved);
        };
        if (github)
            GitHubPacks::askProject(this, raw, GitHubPacks::Ask::Page, answered);
        else
            Discovery::fetch(this, apiUrl(url), answered);
    };

    // A pack's update is not simply its newest release: it has to be newer than the version that is there.
    const QString updating = versionId.isEmpty() && type == QLatin1String("modpack") && run->job->kind() == QLatin1String("update") ? run->instanceId : QString();
    auto choose = [this, key, versionId, type, target, updating, withPack, done](const QList<Discovery::ParsedVersion>& versions) {
        Resolved resolved;
        resolved.key = key;
        QVariantList rows;
        for (const Discovery::ParsedVersion& version : versions)
            rows.append(version.row);
        int at = -1;
        for (int i = 0; i < rows.size() && !versionId.isEmpty(); i++) {
            if (rows.at(i).toMap().value(QStringLiteral("id")).toString() == versionId)
                at = i;
        }
        if (!updating.isEmpty()) {
            const InstanceItem* item = m_library->itemFor(updating);
            at = item ? packUpdateIn(versions, item->instance()) : -1;
            if (at < 0) {
                resolved.error = tr("No newer pack version could be found.");
                done(resolved);
                return;
            }
        } else if (at < 0 && versionId.isEmpty()) {
            at = Discovery::pickVersion(rows, type, target);
        }
        if (at < 0) {
            const QString name = titleOf(key).isEmpty() ? tr("This") : titleOf(key);
            resolved.why = QStringLiteral("version");
            if (type == QLatin1String("modpack") || !versionId.isEmpty())
                resolved.error = tr("%1 has no version that can be downloaded.").arg(name);
            else if (Discovery::usesLoader(type))
                resolved.error = tr("%1 has no build for %2 on Minecraft %3.").arg(name, loaderLabel(target.loader), target.mcVersion);
            else
                resolved.error = tr("%1 has no version for Minecraft %2.").arg(name, target.mcVersion);
            done(resolved);
            return;
        }
        resolved.version = versions.at(at);
        // A build somebody chose is not exchanged for another. A release only makes way for a release.
        if (versionId.isEmpty() && type == QLatin1String("mod")) {
            const QString channel = rows.at(at).toMap().value(QStringLiteral("channel")).toString();
            for (int i = at + 1; i < rows.size() && resolved.older.size() < 12; i++) {
                const QVariantMap row = rows.at(i).toMap();
                if (Discovery::rowFits(type, row, target) && (channel != QLatin1String("release") || row.value(QStringLiteral("channel")).toString() == channel))
                    resolved.older.append(versions.at(i));
            }
        }
        if (type == QLatin1String("datapack") && !resolved.version.packed.downloadUrl.isEmpty())
            resolved.version.indexed = resolved.version.packed;
        withPack(resolved);
    };

    // Seen on its project page already: no need to ask again. The page may hold only the builds
    // for the instance it was opened for, so the list answers for this target only when it covers it,
    // and for the newest build only while it is current. A build asked for by id is in any list the same.
    const Discovery::VersionScope scope = Discovery::versionScope(type, target.mcVersion, target.loader);
    const auto cached = m_projects.constFind(key);
    if (cached != m_projects.constEnd() && cached.value().versionsLoaded) {
        bool has = versionId.isEmpty() && cached.value().covers(scope.key()) && cached.value().versionsCurrent(QDateTime::currentMSecsSinceEpoch());
        for (const Discovery::ParsedVersion& version : cached.value().versions)
            has = has || (!versionId.isEmpty() && version.row.value(QStringLiteral("id")).toString() == versionId);
        if (has) {
            const QList<Discovery::ParsedVersion> versions = cached.value().versions;
            QMetaObject::invokeMethod(this, [choose, versions] { choose(versions); }, Qt::QueuedConnection);
            return;
        }
    }

    QUrl url;
    if (!versionId.isEmpty()) {
        const QString id = QString::fromLatin1(QUrl::toPercentEncoding(versionId));
        url = apiUrl(flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/") + raw + QStringLiteral("/files/") + id
                           : Discovery::modrinthBase() + QStringLiteral("/version/") + id);
    } else {
        url = flame ? Discovery::curseforgeFilesUrl(Discovery::curseforgeBase(), raw, scope) : Discovery::modrinthVersionsUrl(Discovery::modrinthBase(), raw, scope);
    }
    const bool github = Discovery::sourceOfKey(key) == GitHubPacks::kType;
    const auto answered = [run, key, raw, flame, github, site, choose, done](const Discovery::Reply& reply) {
        if (run->cancelled)
            return;
        if (!reply.ok) {
            Resolved resolved;
            resolved.key = key;
            resolved.error = problemText(reply.problem, site);
            resolved.why = reply.problem;
            resolved.unreached = reply.problem != QLatin1String("notFound");
            done(resolved);
            return;
        }
        if (github) {
            choose(GitHubPacks::readReleases(reply.body, raw).packs);
            return;
        }
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        QJsonArray list;
        if (flame) {
            const QJsonValue data = document.object().value(QStringLiteral("data"));
            list = data.isArray() ? data.toArray() : QJsonArray{ data };
        } else {
            list = document.isArray() ? document.array() : QJsonArray{ document.object() };
        }
        QList<Discovery::ParsedVersion> versions;
        for (const QJsonValue& value : std::as_const(list)) {
            const Discovery::ParsedVersion version = flame ? Discovery::curseforgeVersion(value.toObject()) : Discovery::modrinthVersion(value.toObject());
            if (version.valid)
                versions.append(version);
        }
        std::stable_sort(versions.begin(), versions.end(), [](const Discovery::ParsedVersion& a, const Discovery::ParsedVersion& b) {
            return a.row.value(QStringLiteral("published")).toDouble() > b.row.value(QStringLiteral("published")).toDouble();
        });
        choose(versions);
    };
    if (github)
        GitHubPacks::askReleases(this, raw, GitHubPacks::Ask::Page, answered);
    else
        Discovery::fetch(this, url, answered);
}

// The same for something another project needs. It is not always what that one is: a resource pack can
// need a mod, and a mod belongs with the mods, in a build for this loader.
void Discover::resolveNeed(const std::shared_ptr<Run>& run, const QString& key, const QString& versionId, const QString& neededBy, std::function<void(const Resolved&)> done)
{
    auto go = [this, run, key, versionId, done](const QString& kind) {
        run->kinds.insert(key, kind);
        if (Discovery::usesLoader(kind) && run->target.loader.isEmpty()) {
            // Nothing loads a mod here, so there is no build to look for.
            Resolved resolved;
            resolved.key = key;
            resolved.error = tr("This instance has no mod loader.");
            resolved.why = QStringLiteral("version");
            run->noLoader = true;
            done(resolved);
            return;
        }
        if (kind == QLatin1String("datapack") && folderFor(m_library->itemFor(run->instanceId), kind, run->world).isEmpty()) {
            Resolved resolved;
            resolved.key = key;
            resolved.error = tr("Data packs go into a world. Make one in the game first.");
            resolved.why = QStringLiteral("world");
            done(resolved);
            return;
        }
        if (versionId.isEmpty()) {
            resolveOne(run, key, QString(), kind, run->target, done);
            return;
        }
        // The build its author named, as long as it is to be had and made for this game. Else the newest that is.
        resolveOne(run, key, versionId, kind, run->target, [this, run, key, kind, done](const Resolved& resolved) {
            if (resolved.unreached || (resolved.ok && Discovery::pickVersion(QVariantList{ QVariant(resolved.version.row) }, kind, run->target) == 0))
                done(resolved);
            else
                resolveOne(run, key, QString(), kind, run->target, done);
        });
    };
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const QString askerKind = run->kinds.value(neededBy);
    // A Modrinth project can be a mod and a data pack at once, and what is remembered of it is only the shelf it was
    // seen on. A mod asked for by a mod is settled; for anything else the project itself says what it has.
    const QString seenAs = m_hits.contains(key) ? typeOf(key) : QString();
    const bool either = !flame && (seenAs == QLatin1String("datapack") || (seenAs == QLatin1String("mod") && (run->target.loader.isEmpty() || askerKind == QLatin1String("datapack"))));
    if (!seenAs.isEmpty() && !either) {
        go(seenAs);
        return;
    }
    const QString raw = Discovery::rawIdOfKey(key);
    const QString url = flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/") + raw : Discovery::modrinthBase() + QStringLiteral("/project/") + raw;
    Discovery::fetch(this, apiUrl(url), [this, run, key, askerKind, flame, go, done](const Discovery::Reply& reply) {
        if (run->cancelled)
            return;
        const QJsonObject root = QJsonDocument::fromJson(reply.body).object();
        const QJsonObject project = flame ? root.value(QStringLiteral("data")).toObject() : root;
        if (!reply.ok || project.isEmpty()) {
            Resolved resolved;
            resolved.key = key;
            resolved.error = problemText(reply.problem, sourceName(Discovery::sourceOfKey(key)));
            resolved.why = reply.problem;
            resolved.unreached = reply.problem != QLatin1String("notFound");
            done(resolved);
            return;
        }
        QVariantMap hit = flame ? Discovery::curseforgeProject(project, askerKind) : Discovery::modrinthProject(project, Discovery::modrinthProjectType(project));
        hit.insert(QStringLiteral("id"), key);
        if (!m_hits.contains(key))
            remember(hit);
        if (flame) {
            go(typeOf(key));
            return;
        }
        QStringList loaders;
        for (const QJsonValue& value : project.value(QStringLiteral("loaders")).toArray())
            loaders.append(value.toString());
        go(Discovery::kindOfNeed(Discovery::modrinthProjectType(project), loaders, askerKind, run->target.loader));
    });
}

// Queues up what a build says it cannot run without, unless the instance has it
// or the install already includes it. Where Settings leave that to the player it is only named.
void Discover::resolveNeeds(const std::shared_ptr<Run>& run, const Resolved& from)
{
    const Content content = m_content.value(run->instanceId);
    const bool flame = Discovery::sourceOfKey(from.key) == QLatin1String("curseforge");
    const ModPlatform::ResourceProvider provider = flame ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
    const bool quilt = run->target.loader == QLatin1String("quilt");
    QStringList unnamed;
    QStringList left;
    QHash<QString, QString> pageNames;
    for (const QVariant& entry : from.version.row.value(QStringLiteral("dependencies")).toList()) {
        const QVariantMap dependency = entry.toMap();
        if (dependency.value(QStringLiteral("kind")).toString() != QLatin1String("required"))
            continue;
        QString key = dependency.value(QStringLiteral("projectId")).toString();
        QString versionId = dependency.value(QStringLiteral("versionId")).toString();
        if (key.isEmpty() && !versionId.isEmpty())
            unnamed.append(versionId);
        // The launcher's own rule: on Quilt the Fabric API is its Quilt twin, and the other way round on Fabric.
        if (quilt || run->target.loader == QLatin1String("fabric")) {
            const QString raw = Discovery::rawIdOfKey(key);
            for (const ModPlatform::OverrideDep& over : ModPlatform::getOverrideDeps()) {
                if (over.provider != provider || raw != (quilt ? over.fabric : over.quilt))
                    continue;
                versionId.clear();
                key = Discovery::projectKey(Discovery::sourceOfKey(key), quilt ? over.quilt : over.fabric);
            }
        }
        if (key.isEmpty() || run->named.contains(key))
            continue;
        if (run->needsLeft) {
            const Discovery::Installed* have = installedOf(content, key, run->world);
            if (have && !have->off)
                continue;
            run->named.insert(key);
            left.append(key);
            pageNames.insert(key, dependency.value(QStringLiteral("title")).toString());
            continue;
        }
        if (const Discovery::Installed* have = installedOf(content, key, run->world)) {
            // There, but switched off: the game would stop at that just as if it were not.
            if (have->off) {
                run->named.insert(key);
                const QString name = titleOf(key);
                run->wake.append({ folderFor(m_library->itemFor(run->instanceId), have->type, run->world), have->fileName, name.isEmpty() ? QFileInfo(have->fileName).completeBaseName() : name });
            }
            continue;
        }
        run->named.insert(key);
        run->pending++;
        run->neededBy.insert(key, run->neededBy.value(from.key, from.key));
        const QString said = dependency.value(QStringLiteral("title")).toString();
        resolveNeed(run, key, versionId, from.key, [this, run, said, asker = from.title](const Resolved& resolved) {
            if (run->cancelled)
                return;
            if (resolved.ok) {
                run->parts.append(resolved);
                resolveNeeds(run, resolved);
            } else {
                const QString name = !titleOf(resolved.key).isEmpty() ? titleOf(resolved.key) : !said.isEmpty() ? said : tr("an unnamed project");
                if (resolved.unreached) {
                    // It may well be there. Without it the game would not start, so nothing goes in until it can be had.
                    if (run->failure.isEmpty()) {
                        run->failure = tr("%1 needs %2. %3").arg(asker, name, resolved.error);
                        run->why = resolved.why;
                    }
                } else if (resolved.why == QLatin1String("world")) {
                    run->worldless.append(name);
                } else {
                    // There is no build of it to be had. The rest goes in, and the job says what it lacks.
                    qWarning() << "Discover: leaving out a dependency," << resolved.key << resolved.error;
                    run->job->setMissing(run->job->missing() + QStringList{ name });
                }
            }
            if (--run->pending == 0)
                resolveSettled(run);
        });
    }
    if (!left.isEmpty()) {
        run->pending++;
        nameProjects(left, [this, run, left, pageNames](bool) {
            if (run->cancelled)
                return;
            QStringList names = run->job->missing();
            for (const QString& key : left)
                names.append(!titleOf(key).isEmpty() ? titleOf(key) : !pageNames.value(key).isEmpty() ? pageNames.value(key) : tr("something its page does not name"));
            run->job->setMissing(names);
            if (--run->pending == 0)
                resolveSettled(run);
        });
    }
    if (!unnamed.isEmpty())
        nameNeeds(run, from, unnamed);
}

void Discover::nameNeeds(const std::shared_ptr<Run>& run, const Resolved& from, const QStringList& versionIds)
{
    run->pending++;
    Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/versions?ids=") + idList(versionIds.mid(0, 100))), [this, run, from](const Discovery::Reply& reply) {
        if (run->cancelled)
            return;
        if (!reply.ok && run->needsLeft) {
            // Only the name of something that was not going in anyway.
            run->job->setMissing(run->job->missing() + QStringList{ tr("something its page does not name") });
        } else if (!reply.ok && run->failure.isEmpty()) {
            run->failure = problemText(reply.problem, sourceName(QStringLiteral("modrinth")));
            run->why = reply.problem;
        } else {
            // The same once more, with only what was found. What is gone from the site has no name to tell the player.
            QVariantList named;
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                const QJsonObject version = value.toObject();
                const QString project = version.value(QStringLiteral("project_id")).toString();
                if (!project.isEmpty())
                    named.append(QVariantMap{ { "projectId", project }, { "versionId", version.value(QStringLiteral("id")).toString() }, { "title", QString() }, { "kind", "required" } });
            }
            Resolved again = from;
            again.version.row.insert(QStringLiteral("dependencies"), named);
            resolveNeeds(run, again);
        }
        if (--run->pending == 0)
            resolveSettled(run);
    });
}

// Asks the jars themselves whether they start beside the mods that are there, and takes an older build where the newest
// does not. True while that is under way; resolveSettled is then called again.
bool Discover::fitFirst(const std::shared_ptr<Run>& run)
{
    const InstanceItem* item = m_library->itemFor(run->instanceId);
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    if (run->fitted || !instance)
        return false;
    run->fitted = true;
    const ::Runtime::LoaderFacts facts = gameFactsOf(item);
    if (facts.loader == ::Runtime::Loader::Vanilla)
        return false;
    QList<Discovery::JarPart> parts;
    QList<int> indexes;
    for (int i = 0; i < run->parts.size(); i++) {
        const Resolved& part = run->parts.at(i);
        if (run->kinds.value(part.key) != QLatin1String("mod"))
            continue;
        Discovery::JarPart jar;
        jar.title = part.title;
        jar.builds.append(Discovery::jarBuildOf(part.version));
        jar.dependency = run->many.isEmpty() ? part.key != run->key : !run->many.contains(part.key);
        const Discovery::Installed* have = installedOf(contentFor(run->instanceId), part.key, run->world);
        if (have) {
            jar.replaces = have->fileName;
            if (jar.replaces.endsWith(QLatin1String(".disabled")))
                jar.replaces.chop(9);
        }
        for (const Discovery::ParsedVersion& older : part.older) {
            // Going back behind what is there is no update.
            if (have && older.indexed.fileId.toString() == have->versionId)
                break;
            jar.builds.append(Discovery::jarBuildOf(older));
        }
        parts.append(jar);
        indexes.append(i);
    }
    if (parts.isEmpty())
        return false;

    run->job->setStage(tr("Checking what fits"));
    auto* watcher = new QFutureWatcher<QList<Discovery::JarChoice>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, run, indexes] {
        watcher->deleteLater();
        if (run->cancelled)
            return;
        const QList<Discovery::JarChoice> choices = watcher->result();
        run->pending = 1;
        QList<Resolved> moved;
        for (qsizetype i = 0; i < choices.size(); i++) {
            const Discovery::JarChoice& choice = choices.at(i);
            if (!choice.note.isEmpty())
                run->fitNotes.append(choice.note);
            run->willNotStart = run->willNotStart || choice.stops;
            if (choice.at == 0)
                continue;
            Resolved& part = run->parts[indexes.at(i)];
            part.version = part.older.at(choice.at - 1);
            moved.append(part);
        }
        // An older build may need something the newest did not.
        for (const Resolved& part : std::as_const(moved))
            resolveNeeds(run, part);
        if (--run->pending == 0)
            resolveSettled(run);
    });
    watcher->setFuture(QtConcurrent::run([parts, facts, run, mods = instance->modsRoot(), game = instance->gameRoot()] {
        const auto rewritten = ::Runtime::rewrittenMods(game, facts.loader);
        if (!rewritten)
            return QList<Discovery::JarChoice>(parts.size());
        return Discovery::fittingBuilds(parts, ::Runtime::readModFolder(mods), facts, *rewritten, [run](const Discovery::JarBuild& build) { return Discovery::lookAtJar(build, [run] { return run->cancelled; }); });
    }));
    return true;
}

void Discover::resolveSettled(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    if (run->cancelled)
        return;
    const bool many = !run->many.isEmpty();
    if (!run->failure.isEmpty() || run->parts.isEmpty()) {
        if (many && run->failure.isEmpty())
            failJob(job, tr("None of them has a build for this instance: %1.").arg(run->leftOut.join(QStringLiteral(", "))), QStringLiteral("version"));
        else
            failJob(job, run->failure.isEmpty() ? tr("Nothing to install was found.") : run->failure, run->why);
        return;
    }
    if (fitFirst(run))
        return;
    const InstanceItem* target = m_library->itemFor(run->instanceId);
    QStringList also;
    run->steps.clear();
    for (const Resolved& part : std::as_const(run->parts)) {
        const bool dependency = many ? !run->many.contains(part.key) : part.key != run->key;
        if (dependency)
            also.append(part.title);
        else if (many && part.version.row.value(QStringLiteral("channel")).toString() != QLatin1String("release"))
            run->betas.append(part.title);
        Discovery::InstallStep step;
        step.pack = part.pack;
        step.version = part.version.indexed;
        step.folder = folderFor(target, run->kinds.value(part.key), run->world);
        if (step.folder.isEmpty()) {
            // Moved or deleted while the sites were asked.
            failJob(job, tr("The world this was going into is no longer there."));
            return;
        }
        step.indexDir = QDir(step.folder).filePath(QStringLiteral(".index"));
        if (run->kinds.value(part.key) == QLatin1String("datapack") && !run->world.isEmpty())
            step.world = QFileInfo(step.folder).path();
        step.title = part.title;
        step.dependency = dependency;
        step.dependentOn = dependency ? Discovery::rawIdOfKey(run->neededBy.value(part.key)) : QString();
        // Also by its number on the other site: the search shows the two as one project.
        if (const auto* have = installedOf(contentFor(run->instanceId), part.key, run->world)) {
            step.previousFile = have->fileName;
            step.userUpdated = have->versionId != step.version.fileId.toString();
            const auto* item = m_library->itemFor(run->instanceId);
            const auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
            if (instance) {
                auto bytes = [](const QString& path) {
                    QFile file(path);
                    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
                };
                const QString root = instance->instanceRoot();
                const bool flame = QFileInfo(PackRecord::folder(root, item->packType())).fileName() == QLatin1String("flame");
                const auto pack = flame ? ContentFacts::flamePack(bytes(root + QStringLiteral("/flame/manifest.json")), bytes(root + QStringLiteral("/flame/overrides.txt")))
                                       : ContentFacts::modrinthPack(bytes(root + QStringLiteral("/mrpack/modrinth.index.json")), bytes(root + QStringLiteral("/mrpack/overrides.txt")) + '\n' + bytes(root + QStringLiteral("/mrpack/client-overrides.txt")));
                if (pack.known) {
                    const QString path = QDir(instance->gameRoot()).relativeFilePath(QDir(step.folder).filePath(have->fileName));
                    const QString source = flame ? QStringLiteral("curseforge") : QStringLiteral("modrinth");
                    step.packOrigin = ContentFacts::fromPack(pack, path, Discovery::sourceOfKey(have->key) == source ? Discovery::rawIdOfKey(have->key) : QString())
                                          ? QStringLiteral("pack") : QStringLiteral("added");
                }
            }
        }
        run->steps.append(step);
        if (!dependency && !many)
            job->setVersion(part.version.row.value(QStringLiteral("id")).toString(), part.version.row.value(QStringLiteral("number")).toString());
    }
    job->setAlsoInstalls(also);
    changed();

    if (!m_labFailInstall.isEmpty()) {
        const QString reason = m_labFailInstall;
        m_labFailInstall.clear();
        job->setProgress(0.61);
        failJob(job, reason);
        return;
    }
    if (m_labBlock) {
        // A scripted run asks to see the by-hand step with a file that is in fact free to download.
        m_labBlock = false;
        run->blocked.insert(0, QString());
        blockJob(run);
        return;
    }
    startFiles(run);
}

// What a data pack does to the land of a world stays when the pack is taken out, so the world is kept as it was. True
// when there is nothing to do; else the install goes on from here once it is done.
bool Discover::backUpFirst(const std::shared_ptr<Run>& run)
{
    const auto lasts = [this, &run](const Resolved& part) { return run->kinds.value(part.key) == QLatin1String("datapack") && (run->careful || changesLand(part.key)); };
    if (run->backedUp || std::none_of(run->parts.cbegin(), run->parts.cend(), lasts))
        return true;
    const InstanceItem* item = m_library->itemFor(run->instanceId);
    auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
    if (!instance)
        return true;
    // Without a world of its own it goes into the folder for all of them.
    QStringList worlds;
    for (const Discovery::WorldPacks& world : contentFor(run->instanceId).worlds) {
        if (run->world.isEmpty() || world.folder == run->world)
            worlds.append(QDir(instance->worldDir()).filePath(world.folder));
    }
    if (worlds.isEmpty())
        return true;
    DiscoverJob* job = run->job;
    job->setStage(tr("Backing up the world"));
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, run, job, watcher] {
        watcher->deleteLater();
        if (run->cancelled)
            return;
        if (const QString why = watcher->result(); !why.isEmpty()) {
            failJob(job, tr("The world could not be backed up, so nothing was added: %1").arg(why));
            return;
        }
        run->backedUp = true;
        startFiles(run);
    });
    watcher->setFuture(QtConcurrent::run([root = instance->instanceRoot(), worlds] {
        for (const QString& world : worlds) {
            QString why;
            if (!WorldBackup::backupOnce(root, world, QStringLiteral("datapack"), &why))
                return why.isEmpty() ? world : why;
        }
        return QString();
    }));
    return false;
}

void Discover::startFiles(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    QList<Discovery::InstallStep> steps;
    QList<int> indexes;
    for (int i = 0; i < run->steps.size(); i++) {
        if (!run->blocked.contains(i)) {
            steps.append(run->steps.at(i));
            indexes.append(i);
        }
    }
    auto done = [this, run] {
        DiscoverJob* job = run->job;
        if (run->files && !run->files->alreadyThere().isEmpty()) {
            // Said as it turned out: the instance had these from the other site.
            QStringList also = job->alsoInstalls();
            for (const QString& title : run->files->alreadyThere())
                also.removeOne(title);
            job->setAlsoInstalls(also);
        }
        // A file the instance did not take, as it had the mod already, is still the player's.
        if (run->files && run->files->alreadyThere().isEmpty())
            clearPickedUp(run, QString());
        ensureContent(run->instanceId, true);
        // What the instance has changed; the counts of waiting updates follow without asking the sites again.
        if (UpdatesBackend* updates = UpdatesBackend::active())
            updates->refreshLocal(run->instanceId);
        m_allScannedAt = 0;
        finishJob(job, tr("Installed"));
    };
    if (steps.isEmpty() && run->rest.isEmpty()) {
        done();
        return;
    }
    if (!backUpFirst(run))
        return;
    job->setStage(tr("Downloading"));
    job->setProgress(0.15);
    run->files.reset(new Discovery::FilesTask(steps, run->target.mcVersion, run->target.loader));
    Discovery::FilesTask* task = run->files.get();
    const InstanceItem* item = m_library->itemFor(run->instanceId);
    task->setWake(run->wake);
    task->setRest(run->rest);
    if (!item) {
        failJob(job, tr("The instance this was going into is no longer in the library."));
        return;
    }
    if (auto* instance = dynamic_cast<MinecraftInstance*>(item->instance())) {
        // What was cut off earlier is put right first, with the list of what the instance is made of.
        // A new version of the whole pack that goes in right now is waited for by the task itself.
        if (!FolderSwap::underWay(instance->instanceRoot())) {
            if (const QString half = InstanceReady::whole(instance); !half.isEmpty()) {
                failJob(job, half);
                return;
            }
        }
        task->setInstance(instance->instanceRoot(), instance->gameRoot());
    }
    connect(task, &Task::progress, this, [run, job](qint64 current, qint64 total) {
        // A cancelled job is gone; its task may still say a last word.
        if (!run->cancelled && total > 0)
            job->setProgress(0.15 + 0.75 * static_cast<double>(current) / static_cast<double>(total));
    });
    connect(task, &Task::status, this, [run, job](const QString& status) {
        if (!run->cancelled && !status.isEmpty())
            job->setStage(status);
    });
    connect(task, &Task::succeeded, this, [run, job, done] {
        if (run->cancelled)
            return;
        job->setStage(tr("Installing"));
        done();
    });
    connect(task, &Task::failed, this, [this, run, job, task, indexes](const QString& reason) {
        if (run->cancelled)
            return;
        // A CurseForge file whose author keeps it off other launchers is refused by the
        // file server. That is not a failure: the person fetches it, and the install goes on.
        bool refused = false;
        for (const Discovery::FilesTask::Failure& failure : task->failures()) {
            if (failure.step < 0 || failure.step >= indexes.size() || (failure.status != 403 && failure.status != 404))
                continue;
            const int at = indexes.at(failure.step);
            const QString key = Discovery::projectKey(run->steps.at(at).pack.provider == ModPlatform::ResourceProvider::FLAME ? QStringLiteral("curseforge") : QStringLiteral("modrinth"),
                                                      run->steps.at(at).pack.addonId.toString());
            for (const Resolved& part : std::as_const(run->parts)) {
                if (part.key == key && part.version.row.value(QStringLiteral("thirdPartyBlocked")).toBool()) {
                    run->blocked.insert(at, QString());
                    refused = true;
                }
            }
        }
        if (refused)
            blockJob(run);
        else
            failJob(job, reason, whyOf(task->failures()));
    });
    connect(task, &Task::aborted, this, [this, run, job] {
        if (!run->cancelled)
            failJob(job, tr("The download was stopped."), QStringLiteral("stopped"));
    });
    task->start();
}

// ---- files that have to be downloaded by hand ----

void Discover::blockJob(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    QVariantList manual;
    if (run->blockedMods) {
        for (int i = 0; i < run->blockedMods->size(); i++) {
            const BlockedMod& mod = run->blockedMods->at(i);
            manual.append(QVariantMap{ { "id", QString::number(i) }, { "name", mod.name }, { "title", QFileInfo(mod.name).completeBaseName() }, { "size", 0 },
                                       { "optional", mod.disabled }, { "url", mod.websiteUrl }, { "state", QStringLiteral("needed") } });
        }
    } else {
        // The page of a needed mod is a mod's page, whatever it was that needs it.
        const auto kindOf = [&run](const Discovery::InstallStep& step) {
            const QString source = step.pack.provider == ModPlatform::ResourceProvider::FLAME ? QStringLiteral("curseforge") : QStringLiteral("modrinth");
            return run->kinds.value(Discovery::projectKey(source, step.pack.addonId.toString()), run->type);
        };
        for (auto it = run->blocked.constBegin(); it != run->blocked.constEnd(); ++it) {
            const Discovery::InstallStep& step = run->steps.at(it.key());
            const bool flame = step.pack.provider == ModPlatform::ResourceProvider::FLAME;
            qint64 size = 0;
            for (const Resolved& part : std::as_const(run->parts)) {
                if (part.version.indexed.fileId == step.version.fileId)
                    size = part.version.row.value(QStringLiteral("size")).toLongLong();
            }
            manual.append(QVariantMap{ { "id", QString::number(it.key()) },
                                       { "name", step.version.fileName },
                                       { "title", step.title },
                                       { "size", size },
                                       { "optional", false },
                                       { "url", filePage(flame ? QStringLiteral("curseforge") : QStringLiteral("modrinth"), kindOf(step), step.pack.slug, step.version.fileId.toString()) },
                                       { "state", QStringLiteral("needed") } });
        }
    }
    job->setManual(manual);
    job->setStage(tr("Waiting for files"));
    job->setPhase(QStringLiteral("blocked"));
    changed();
    // Whoever asked for these shows them itself.
    if (!(run->isGiven && run->forPlay))
        emit manualDownloadNeeded(job);
    m_downloadsTimer.start();
    checkDownloads();
    // The queue does not wait with it.
    pump();
}

QString Discover::downloadsFolder() const
{
    if (!m_labDownloads.isEmpty())
        return m_labDownloads;
    // A settings file from another PC or launcher can name a folder that is not here.
    const QString chosen = APPLICATION->settings()->get("DownloadsDir").toString();
    const bool there = !chosen.isEmpty() && QFileInfo(chosen).isDir();
    return QDir::toNativeSeparators(there ? chosen : QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
}

QList<Discovery::HandFolder> Discover::handFolders() const
{
    if (!m_labDownloads.isEmpty())
        return { { m_labDownloads, false, false } };
    SettingsObject* settings = APPLICATION->settings();
    // Files are only ever taken out of the folder named in Settings, not out of the one that stands in for it.
    const QString chosen = settings->get("DownloadsDir").toString();
    return { { chosen, settings->get("DownloadsDirWatchRecursive").toBool(), false },
             { QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), false, true },
             { settings->get("CentralModsDir").toString(), true, true } };
}

QStringList Discover::foldersInUse() const
{
    const InstanceList* instances = APPLICATION->instances();
    QStringList out = instances->instanceDirs();
    // An instance can be linked in from somewhere else, and its game can be in a folder of its own.
    for (int i = 0; i < instances->count(); i++)
        out << instances->at(i)->instanceRoot() << instances->at(i)->gameRoot();
    out.append(APPLICATION->dataRoot());
    out.append(APPLICATION->settings()->get("CentralModsDir").toString());
    // An empty one would stand for the folder Portal runs in.
    out.removeAll(QString());
    return out;
}

void Discover::checkDownloads()
{
    bool any = false;
    for (DiscoverJob* job : std::as_const(m_queue)) {
        if (job->phase() != QLatin1String("blocked"))
            continue;
        any = true;
        std::shared_ptr<Run> run = runOf(job);
        // A run of updates watches the folder for its own files.
        if (!run || run->hashing || run->external.start)
            continue;
        QList<Discovery::HandFile> wanted;
        for (const QVariant& entry : job->manual()) {
            const QVariantMap file = entry.toMap();
            if (file.value(QStringLiteral("state")).toString() != QLatin1String("needed"))
                continue;
            const int at = file.value(QStringLiteral("id")).toInt();
            Discovery::HandFile want{ file.value(QStringLiteral("id")).toString(), file.value(QStringLiteral("name")).toString(), file.value(QStringLiteral("size")).toLongLong(),
                                      QStringLiteral("sha1"), QString() };
            if (run->blockedMods) {
                want.hashType = run->hashType;
                want.hash = run->blockedMods->value(at).hash;
            } else if (at >= 0 && at < run->steps.size()) {
                want.hashType = run->steps.at(at).version.hashType;
                want.hash = run->steps.at(at).version.hash;
            }
            wanted.append(want);
        }
        if (wanted.isEmpty())
            continue;
        run->hashing = true;
        auto* watcher = new QFutureWatcher<Discovery::HandLook>(this);
        connect(watcher, &QFutureWatcher<Discovery::HandLook>::finished, this, [this, watcher, run, job] {
            watcher->deleteLater();
            run->hashing = false;
            if (run->cancelled || job->phase() != QLatin1String("blocked"))
                return;
            const Discovery::HandLook look = watcher->result();
            run->sums = look.sums;
            if (look.found.isEmpty())
                return;
            const bool take = APPLICATION->settings()->get("MoveModsFromDownloadsDir").toBool();
            QVariantList manual = job->manual();
            for (QVariant& entry : manual) {
                QVariantMap file = entry.toMap();
                for (const Discovery::HandMatch& match : look.found) {
                    // One that was skipped while the folder was read stays skipped.
                    if (match.id != file.value(QStringLiteral("id")).toString() || file.value(QStringLiteral("state")).toString() != QLatin1String("needed"))
                        continue;
                    file.insert(QStringLiteral("state"), QStringLiteral("found"));
                    entry = file;
                    run->blocked.insert(match.id.toInt(), match.path);
                    if (take && !match.keep) {
                        const BlockedMod mod = run->blockedMods ? run->blockedMods->value(match.id.toInt()) : BlockedMod();
                        run->pickedUp.insert(match.path, run->blockedMods ? mod.targetFolder + QLatin1Char('/') + mod.name : QString());
                    }
                }
            }
            job->setManual(manual);
            changed();
            resumeIfReady(run);
        });
        watcher->setFuture(QtConcurrent::run([wanted, folders = handFolders(), inUse = foldersInUse(), sums = run->sums] { return Discovery::findByHand(wanted, folders, inUse, sums); }));
    }
    if (!any)
        m_downloadsTimer.stop();
}

void Discover::clearPickedUp(const std::shared_ptr<Run>& run, const QString& gameRoot)
{
    for (auto it = run->pickedUp.constBegin(); it != run->pickedUp.constEnd(); ++it) {
        // A pack goes on without a file it could not copy; the player's own is then the only one there is.
        const QString put = it.value().isEmpty() ? QString() : FS::PathCombine(gameRoot, it.value());
        const qint64 size = QFileInfo(it.key()).size();
        if (put.isEmpty() || QFileInfo(put).size() == size || QFileInfo(put + QStringLiteral(".disabled")).size() == size)
            QFile::remove(it.key());
    }
    run->pickedUp.clear();
}

void Discover::skipFile(QObject* object, const QString& fileId)
{
    auto* job = qobject_cast<DiscoverJob*>(object);
    std::shared_ptr<Run> run = runOf(object);
    if (!job || !run || job->phase() != QLatin1String("blocked"))
        return;
    QVariantList manual = job->manual();
    for (QVariant& entry : manual) {
        QVariantMap file = entry.toMap();
        if (file.value(QStringLiteral("id")).toString() == fileId && file.value(QStringLiteral("optional")).toBool() && file.value(QStringLiteral("state")).toString() == QLatin1String("needed")) {
            file.insert(QStringLiteral("state"), QStringLiteral("skipped"));
            entry = file;
        }
    }
    job->setManual(manual);
    resumeIfReady(run);
}

void Discover::rescan(QObject* object)
{
    auto* job = qobject_cast<DiscoverJob*>(object);
    if (!job || job->phase() != QLatin1String("blocked"))
        return;
    std::shared_ptr<Run> run = runOf(job);
    if (run && run->external.rescan)
        run->external.rescan();
    else
        checkDownloads();
}

// Required files are all here: carry on, and let go of optional ones that never came.
void Discover::resumeIfReady(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    if (job->phase() != QLatin1String("blocked"))
        return;
    QVariantList manual = job->manual();
    for (const QVariant& entry : std::as_const(manual)) {
        const QVariantMap file = entry.toMap();
        if (!file.value(QStringLiteral("optional")).toBool() && file.value(QStringLiteral("state")).toString() == QLatin1String("needed"))
            return;
    }
    for (QVariant& entry : manual) {
        QVariantMap file = entry.toMap();
        if (file.value(QStringLiteral("state")).toString() == QLatin1String("needed")) {
            file.insert(QStringLiteral("state"), QStringLiteral("skipped"));
            entry = file;
        }
    }
    job->setManual(manual);
    job->setResumed(true);
    job->setStage(tr("Resuming"));
    if (run->waiting) {
        // A modpack: its task has been standing still all along and simply goes on.
        job->setPhase(QStringLiteral("working"));
        changed();
        run->waiting->quit();
        return;
    }
    run->resume = true;
    job->setPhase(QStringLiteral("queued"));
    changed();
    pump();
}

// Hands on the files that were fetched by hand, and downloads whatever else the install has.
void Discover::placeFound(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    job->setStage(tr("Installing"));
    // Skipped ones stay out; the others go in with the rest, all at once.
    for (auto it = run->blocked.begin(); it != run->blocked.end();) {
        if (it.value().isEmpty()) {
            ++it;
            continue;
        }
        run->steps[it.key()].local = it.value();
        it = run->blocked.erase(it);
    }
    startFiles(run);
}

// ---- modpacks ----

void Discover::startPack(const std::shared_ptr<Run>& run)
{
    DiscoverJob* job = run->job;
    job->setStage(tr("Reading pack"));
    job->setProgress(0.03);
    run->parts.clear();
    resolveOne(run, run->key, run->versionId, QStringLiteral("modpack"), Discovery::Target(), [this, run, job](const Resolved& resolved) {
        if (run->cancelled)
            return;
        if (!resolved.ok) {
            failJob(job, resolved.error, resolved.why);
            return;
        }
        run->parts.append(resolved);
        completeRecord(run, [this, run, resolved] { runPackTask(run, resolved); });
    });
}

// An update takes away what the old version brought, by the list kept of it. A pack from another launcher has no such list
// yet, and going on without one would leave the old mods beside the new ones: it is read from the old version's own file.
void Discover::completeRecord(const std::shared_ptr<Run>& run, std::function<void()> then)
{
    BaseInstance* instance = run->job->kind() == QLatin1String("install") ? nullptr : APPLICATION->instances()->getInstanceById(run->instanceId);
    const QString have = instance ? instance->getManagedPackVersionID() : QString();
    const QString kind = instance ? instance->getManagedPackType() : QString();
    if (have.isEmpty() || PackRecord::whole(instance->instanceRoot(), kind)) {
        then();
        return;
    }
    const QString root = instance->instanceRoot();
    run->job->setStage(tr("Reading the version you have"));
    resolveOne(run, run->key, have, QStringLiteral("modpack"), Discovery::Target(), [this, run, root, kind, then = std::move(then)](const Resolved& old) {
        if (run->cancelled)
            return;
        const QString failed = tr("The version you have could not be read again, and without it the old mods would stay beside the new ones. Nothing was changed.");
        const QUrl url(old.version.indexed.downloadUrl);
        if (!old.ok && old.unreached) {
            failJob(run->job, failed);
            return;
        }
        // The site has it no more, or gives it to nobody: what is known has to do.
        if (!old.ok || url.isEmpty()) {
            then();
            return;
        }
        auto place = std::make_shared<QTemporaryDir>();
        const QString file = place->filePath(QStringLiteral("pack.zip"));
        run->record = NetJob::Ptr(new NetJob(QStringLiteral("The installed version of a pack"), APPLICATION->network()));
        run->record->setAskRetry(false);
        run->record->addNetAction(Net::ApiRequest::makeFile(url, file));
        connect(run->record.get(), &Task::finished, this, [this, run, place, file, root, kind, failed, then] {
            const bool here = run->record->wasSuccessful() && QFileInfo(file).isFile();
            if (run->cancelled)
                return;
            if (!here) {
                failJob(run->job, failed);
                return;
            }
            auto* reading = new QFutureWatcher<bool>(this);
            connect(reading, &QFutureWatcherBase::finished, this, [run, reading, place, then] {
                reading->deleteLater();
                if (!run->cancelled)
                    then();
            });
            reading->setFuture(QtConcurrent::run([file, root, kind] { return PackRecord::takeArchive(file, root, kind); }));
        });
        run->record->start();
    });
}

// The same thing the New Instance window does: the launcher's import task, fed
// the pack's file, staged and committed by the instance list.
void Discover::runPackTask(const std::shared_ptr<Run>& run, const Resolved& resolved)
{
    DiscoverJob* job = run->job;
    const bool update = job->kind() == QLatin1String("update") || job->kind() == QLatin1String("rollback");
    const QString number = resolved.version.row.value(QStringLiteral("number")).toString();
    job->setVersion(resolved.version.row.value(QStringLiteral("id")).toString(), number);

    if (!m_labFailInstall.isEmpty()) {
        const QString reason = m_labFailInstall;
        m_labFailInstall.clear();
        job->setProgress(0.61);
        failJob(job, reason);
        return;
    }

    QMap<QString, QString> extra;
    extra.insert(QStringLiteral("pack_id"), resolved.pack.addonId.toString());
    extra.insert(QStringLiteral("pack_version_id"), resolved.version.indexed.fileId.toString());
    extra.insert(QStringLiteral("pack_hash"), resolved.version.indexed.hash);
    extra.insert(QStringLiteral("pack_hash_type"), resolved.version.indexed.hashType);
    const bool github = Discovery::sourceOfKey(run->key) == GitHubPacks::kType;
    if (github)
        extra.insert(QStringLiteral("pack_site"), GitHubPacks::kType);
    BaseInstance* original = nullptr;
    if (update) {
        original = APPLICATION->instances()->getInstanceById(run->instanceId);
        if (!original) {
            failJob(job, tr("The instance this pack was installed as is no longer in the library."));
            return;
        }
        extra.insert(QStringLiteral("original_instance_id"), run->instanceId);
    }

    auto* task = new InstanceImportTask(QUrl(resolved.version.indexed.downloadUrl), !github, nullptr, std::move(extra));
    if (original) {
        // As the instance's own update page does it: a name that carries the old version follows the new one.
        task->setOriginalName(original->getManagedPackName(), number);
        task->setName(Discovery::updatedInstanceName(original->name(), original->getManagedPackVersionName(), number));
        task->setGroup(APPLICATION->instances()->getInstanceGroup(original->id()));
        task->setIcon(original->iconKey());
        task->setConfirmUpdate(false);
    } else {
        // The version is written down with the pack, so a later update knows what it is leaving.
        task->setOriginalName(resolved.title, number);
        QStringList taken;
        InstanceList* instances = APPLICATION->instances();
        for (int i = 0; i < instances->count(); i++)
            taken.append(instances->at(i)->name());
        task->setName(Discovery::freeInstanceName(resolved.title, taken));
        // The pack's own picture becomes the instance's icon when it is already on disk.
        const QString slug = SafeNames::plain(resolved.pack.slug.isEmpty() ? resolved.pack.addonId.toString() : resolved.pack.slug);
        const QString cached = DiscoverImageProvider::fileFor(resolved.pack.logoUrl);
        QString icon = QStringLiteral("default");
        if (!resolved.pack.logoUrl.isEmpty() && QFileInfo::exists(cached)) {
            const QString key = QStringLiteral("discover_") + slug;
            const QString file = QDir(QDir::tempPath()).filePath(key + QStringLiteral(".png"));
            if (QImage(cached).save(file, "PNG")) {
                APPLICATION->icons()->installIcon(file, key + QStringLiteral(".png"));
                QFile::remove(file);
                icon = key;
            }
        }
        task->setIcon(icon);
    }

    connect(task, &InstanceImportTask::fetchedPart, this, [run, job](qint64 received, qint64 whole) {
        const QLocale locale;
        if (!run->cancelled)
            job->setNote(tr("Downloaded %1 instead of %2").arg(locale.formattedDataSize(received, 1, QLocale::DataSizeTraditionalFormat), locale.formattedDataSize(whole, 1, QLocale::DataSizeTraditionalFormat)));
    });

    Task* staged = APPLICATION->instances()->wrapInstanceTask(task);
    run->staged = staged;
    m_packRun = run;
    m_createdId.clear();
    Discovery::Prompts::setActive(this);

    connect(staged, &Task::progress, this, [run, job](qint64 current, qint64 total) {
        if (!run->cancelled && total > 0)
            job->setProgress(0.08 + 0.88 * static_cast<double>(current) / static_cast<double>(total));
    });
    connect(staged, &Task::status, this, [run, job](QString text) {
        if (run->cancelled)
            return;
        // The task's own words for what it is doing, without the trailing dots.
        while (text.endsWith(QLatin1Char('.')))
            text.chop(1);
        if (!text.isEmpty() && job->phase() == QLatin1String("working"))
            job->setStage(text);
    });
    connect(staged, &Task::succeeded, this, [this, run, job, update] {
        // Cancelled too late to stop it: the instance is there, the job is not.
        if (run->cancelled) {
            bump();
            return;
        }
        const QString id = update ? run->instanceId : m_createdId;
        const InstanceItem* item = m_library->itemFor(id);
        BaseInstance* made = APPLICATION->instances()->getInstanceById(id);
        if (update && made)
            PackRecord::settled(made->instanceRoot(), made->getManagedPackType());
        job->setInstance(id, item ? item->name() : made ? made->name() : job->title());
        m_packPlans.clear();
        // An update writes down where it came from; going back uses that up.
        const QString backFile = packBackFile(made);
        if (job->kind() == QLatin1String("rollback")) {
            QFile::remove(backFile);
        } else if (update && !backFile.isEmpty() && !run->fromId.isEmpty() && run->fromId != made->getManagedPackVersionID()) {
            const QJsonObject back{ { "project", run->key }, { "versionId", run->fromId }, { "version", run->fromName } };
            // Only the way back is lost if this cannot be written; the update itself went through.
            TRY_OR_LOG(FS::write(backFile, QJsonDocument(back).toJson(QJsonDocument::Compact)))
        }
        clearPickedUp(run, made ? made->gameRoot() : QString());
        finishJob(job, update ? tr("Updated") : tr("Installed"));
        // What the instance is offered was found for the version it no longer has.
        if (UpdatesBackend* updates = UpdatesBackend::active(); updates && update)
            updates->check(id);
    });
    connect(staged, &Task::failed, this, [this, run, job](QString reason) {
        if (run->cancelled)
            return;
        reason.remove(QStringLiteral("Error while creating new instance:\n"));
        failJob(job, reason.trimmed().isEmpty() ? tr("The pack could not be installed.") : reason.trimmed(), Net::Online::silent() ? QStringLiteral("offline") : whyHere());
    });
    connect(staged, &Task::aborted, this, [this, run, job] {
        if (!run->cancelled)
            failJob(job, tr("The install was stopped."), QStringLiteral("stopped"));
    });
    connect(staged, &Task::finished, this, [this, run, staged] {
        if (m_packRun == run) {
            m_packRun.reset();
            Discovery::Prompts::setActive(nullptr);
        }
        staged->deleteLater();
        pump();
    });
    job->setStage(tr("Downloading pack"));
    // Started from the event loop: the task spins loops of its own, and this call may sit under a button's handler.
    QTimer::singleShot(0, staged, [staged] { staged->start(); });
}

bool Discover::updateExisting(const QString&)
{
    // Installing a pack from Discover always makes its own instance; updating is a different button.
    return false;
}

bool Discover::takeNewName(const QString&, const QString&)
{
    return true;
}

bool Discover::chooseOptional(const QStringList&, QStringList* chosen)
{
    // Optional files arrive switched off. The instance's content tab is where they are switched on.
    chosen->clear();
    return true;
}

bool Discover::carryOn(const QString&, const QString&)
{
    return true;
}

bool Discover::trustFiles(const QStringList& files)
{
    // Packs from the sites are installed as trusted, so this comes up only if that ever changes;
    // the person is asked all the same rather than answered for.
    const std::shared_ptr<Run> run = m_packRun;
    if (!run || run->cancelled)
        return false;
    run->job->setStage(tr("Waiting for your answer"));
    const bool take = m_library->askToTrustFiles(run->job->title(), files);
    return take && !run->cancelled;
}

bool Discover::trustPlaces(const QStringList& places, const QStringList& files)
{
    const std::shared_ptr<Run> run = m_packRun;
    if (!run || run->cancelled)
        return false;
    run->job->setStage(tr("Waiting for your answer"));
    const bool take = m_library->askAboutGitHub(run->job->title(), places, files);
    return take && !run->cancelled;
}

bool Discover::blockedFiles(QList<BlockedMod>& files, const QString& hashType)
{
    std::shared_ptr<Run> run = m_packRun;
    if (!run || run->cancelled)
        return false;
    run->blockedMods = &files;
    run->hashType = hashType;
    run->blocked.clear();
    QEventLoop loop;
    run->waiting = &loop;
    blockJob(run);
    if (run->job->phase() == QLatin1String("blocked"))
        loop.exec();
    run->waiting = nullptr;
    run->blockedMods = nullptr;
    if (run->cancelled)
        return false;
    for (auto it = run->blocked.constBegin(); it != run->blocked.constEnd(); ++it) {
        if (it.value().isEmpty() || it.key() < 0 || it.key() >= files.size())
            continue;
        files[it.key()].matched = true;
        files[it.key()].localPath = it.value();
    }
    return true;
}

// ---- what the page can do to a job ----

void Discover::cancel(QObject* object)
{
    auto* job = qobject_cast<DiscoverJob*>(object);
    if (!job || job->phase() == QLatin1String("done") || !m_queue.contains(job))
        return;
    if (job->phase() == QLatin1String("failed"))
        NoticeCentre::settle(job->noticeKey());
    std::shared_ptr<Run> run = runOf(job);
    if (run) {
        if (run->staged && !run->waiting && job->phase() == QLatin1String("working") && !run->staged->canAbort()) {
            m_app->toast(QStringLiteral("info"), tr("%1 cannot be stopped right now").arg(job->title()), tr("It is at a step that has to finish. Try again in a moment."));
            return;
        }
        run->cancelled = true;
        // Off the queue first: what the owner says while it stops is no longer about a job in it.
        if (run->external.cancel) {
            m_queue.removeAll(job);
            m_runs.remove(job);
            run->external.cancel();
            job->deleteLater();
            changed();
            pump();
            return;
        }
        if (run->files)
            run->files->abort();
        if (run->record && run->record->isRunning())
            run->record->abort();
        if (run->waiting)
            run->waiting->quit();
        else if (run->staged)
            APPLICATION->instances()->cancelInstanceTask(run->staged);
    }
    m_queue.removeAll(job);
    m_runs.remove(job);
    job->deleteLater();
    changed();
    pump();
}

void Discover::retry(QObject* object)
{
    auto* job = qobject_cast<DiscoverJob*>(object);
    std::shared_ptr<Run> run = runOf(object);
    if (!job || !run || job->phase() != QLatin1String("failed"))
        return;
    run->cancelled = false;
    run->resume = false;
    run->blocked.clear();
    run->pickedUp.clear();
    if (run->external.retry)
        run->external.retry();
    NoticeCentre::settle(job->noticeKey());
    job->setAskedNow();
    job->setError(QString());
    job->setProgress(0);
    job->setManual({});
    job->setStage(tr("Queued"));
    job->setPhase(QStringLiteral("queued"));
    changed();
    pump();
}

void Discover::dismiss(QObject* object)
{
    auto* job = qobject_cast<DiscoverJob*>(object);
    if (!job || !m_queue.contains(job) || (job->phase() != QLatin1String("done") && job->phase() != QLatin1String("failed")))
        return;
    if (job->phase() == QLatin1String("failed"))
        NoticeCentre::settle(job->noticeKey());
    m_queue.removeAll(job);
    m_runs.remove(job);
    job->deleteLater();
    changed();
}

void Discover::clearFinished()
{
    for (qsizetype i = m_queue.size() - 1; i >= 0; i--) {
        DiscoverJob* job = m_queue.at(i);
        if (job->phase() != QLatin1String("done"))
            continue;
        m_queue.removeAt(i);
        m_runs.remove(job);
        job->deleteLater();
    }
    changed();
}

// ---- for scripted runs ----

void Discover::lab(const QVariantMap& command)
{
    const QString op = command.value(QStringLiteral("op")).toString();
#ifdef LAUNCHER_UI_DRIVER
    if (op == QLatin1String("progress")) {
        auto* job = makeJob(command.value(QStringLiteral("project")).toString(), QStringLiteral("install"), QString(), tr("Download preview"), QStringLiteral("modpack"));
        job->setStage(command.value(QStringLiteral("stage")).toString());
        job->setProgress(command.value(QStringLiteral("progress")).toDouble());
        job->setPhase(QStringLiteral("working"));
        changed();
        return;
    }
#endif
    if (op == QLatin1String("fail")) {
        m_labFail = command.value(QStringLiteral("kind")).toString();
    } else if (op == QLatin1String("failInstall")) {
        m_labFailInstall = command.value(QStringLiteral("reason"), tr("The download stopped at 61% and the file did not match its checksum.")).toString();
    } else if (op == QLatin1String("hold")) {
        m_held = command.value(QStringLiteral("on")).toBool();
        if (!m_held)
            pump();
    } else if (op == QLatin1String("block")) {
        m_labBlock = true;
    } else if (op == QLatin1String("downloads")) {
        m_labDownloads = QDir::toNativeSeparators(command.value(QStringLiteral("path")).toString());
        emit downloadsFolderChanged();
    } else if (op == QLatin1String("offline")) {
        Discovery::setPretendOffline(command.value(QStringLiteral("on")).toBool());
    } else if (op == QLatin1String("install")) {
        install(command.value(QStringLiteral("project")).toString(), command.value(QStringLiteral("instance")).toString(), command.value(QStringLiteral("version")).toString());
    } else if (op == QLatin1String("update")) {
        updatePack(command.value(QStringLiteral("project")).toString(), command.value(QStringLiteral("version")).toString());
    } else if (op == QLatin1String("updateAll")) {
        updateAll(command.value(QStringLiteral("instance")).toString());
    } else if (op == QLatin1String("retry")) {
        retry(jobFor(command.value(QStringLiteral("project")).toString(), QString()));
    } else if (op == QLatin1String("clearQueue")) {
        const QList<DiscoverJob*> jobs = m_queue;
        for (DiscoverJob* job : jobs) {
            if (job->phase() == QLatin1String("done") || job->phase() == QLatin1String("failed"))
                dismiss(job);
            else
                cancel(job);
        }
    } else if (op == QLatin1String("packBack")) {
        // As if the pack had been updated from this version, so the way back shows without a real update.
        const QString key = command.value(QStringLiteral("project")).toString();
        if (const InstanceItem* item = packInstance(key)) {
            const QJsonObject back{ { "project", key },
                                    { "versionId", command.value(QStringLiteral("versionId")).toString() },
                                    { "version", command.value(QStringLiteral("version")).toString() } };
            // Only the way back would be lost if this cannot be written.
            TRY_OR_LOG(FS::write(packBackFile(item->instance()), QJsonDocument(back).toJson(QJsonDocument::Compact)))
            bump();
        }
    } else if (op == QLatin1String("mark")) {
        qInfo().noquote() << "MARK" << command.value(QStringLiteral("label")).toString();
    }
}

}  // namespace Portal
