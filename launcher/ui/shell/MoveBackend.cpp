// SPDX-License-Identifier: GPL-3.0-only
#include "MoveBackend.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include <QUrl>
#include <QtQml>

#include <algorithm>
#include <utility>

#include "ActivityLedger.h"
#include "Application.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellCatalog.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "WorldMove.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverInstall.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/World.h"
#include "modkeep/ModKeep.h"
#include "moveversion/MoveCounts.h"
#include "moveversion/MoveLook.h"
#include "settings/SettingsObject.h"
#include "updates/KnownFiles.h"
#include "worldspace/WorldFiles.h"
#include "worldtest/TrialVerdict.h"

namespace Portal {

namespace {

using MoveVersion::Extra;
using MoveVersion::Item;
using MoveVersion::MoveLook;
using MoveVersion::Note;
using MoveVersion::State;

const QString VANILLA = QStringLiteral("Vanilla");

QStringList channels()
{
    return Updates::channelsFrom(APPLICATION->settings()->get("ModUpdateReleaseTypes").toString());
}

// The loader as the sites call it, empty for none.
QString siteLoader(const QString& loader)
{
    return loader == VANILLA ? QString() : loader.toLower().remove(QLatin1Char(' '));
}

Runtime::Loader runtimeLoader(const QString& loader)
{
    static const QHash<QString, Runtime::Loader> all{ { QStringLiteral("fabric"), Runtime::Loader::Fabric },
                                                      { QStringLiteral("quilt"), Runtime::Loader::Quilt },
                                                      { QStringLiteral("forge"), Runtime::Loader::Forge },
                                                      { QStringLiteral("neoforge"), Runtime::Loader::NeoForge } };
    return all.value(siteLoader(loader), Runtime::Loader::Vanilla);
}

QVariantMap sideMap(const Note::Side& side)
{
    return { { "minecraft", side.minecraft }, { "loader", side.loader }, { "loaderVersion", side.loaderVersion } };
}

QVariantList waitingList(const QList<Note::Waiting>& waiting)
{
    QVariantList out;
    for (const Note::Waiting& one : waiting)
        out.append(QVariantMap{ { "title", one.title }, { "text", one.text }, { "page", one.page } });
    return out;
}

MoveLook::Ask askFor(MinecraftInstance* instance, const QList<Updates::Have>& haves, const Note::Side& target)
{
    MoveLook::Ask ask;
    ask.haves = haves;
    ask.target = { target.minecraft, siteLoader(target.loader) };
    ask.loader = { runtimeLoader(target.loader), target.loaderVersion, {}, target.minecraft };
    ask.channels = channels();
    ask.game = instance->gameRoot();
    ask.downloads = APPLICATION->settings()->get("DownloadsDir").toString();
    ask.keep = WorldMove::handFolder();
    return ask;
}

}  // namespace

// ---- What is under way

MoveJobs* MoveJobs::get()
{
    static QPointer<MoveJobs> s_jobs;
    if (!s_jobs)
        s_jobs = new MoveJobs(qApp);
    return s_jobs;
}

const MoveJobs::Job& MoveJobs::of(const QString& instanceId) const
{
    static const Job none;
    const auto job = m_jobs.constFind(instanceId);
    return job == m_jobs.cend() ? none : *job;
}

QString MoveJobs::notNow(const InstanceItem* item)
{
    if (!item || !item->instance())
        return tr("The instance is no longer there.");
    if (item->running() || item->launching())
        return tr("Close the game first. The version cannot change while Minecraft is open.");
    return {};
}

void MoveJobs::run(InstanceItem* item, const QString& way, const QString& goal, Task* task, const QString& title, std::function<void(Job&)> done)
{
    const QString id = item->instanceId();
    Job job;
    job.state = QStringLiteral("working");
    job.way = way;
    job.goal = goal;
    job.task = task;
    m_jobs.insert(id, job);
    connect(task, &Task::progress, this, [this, id](qint64 current, qint64 total) {
        m_jobs[id].progress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : -1;
        emit changed(id);
    });
    connect(task, &Task::status, this, [this, id](const QString& status) {
        m_jobs[id].stage = status;
        m_jobs[id].progress = -1;
        emit changed(id);
    });
    const QPointer<InstanceItem> guard(item);
    connect(task, &Task::finished, this, [this, id, task, guard, done = std::move(done)] {
        Job& ended = m_jobs[id];
        ended.task.clear();
        if (task->wasSuccessful()) {
            ended.state = QStringLiteral("done");
            done(ended);
        } else {
            ended.problem = task->failReason();
            ended.state = ended.problem.isEmpty() || task->getState() == Task::State::AbortedByUser ? QStringLiteral("stopped") : QStringLiteral("failed");
        }
        task->deleteLater();
        if (guard)
            guard->refreshDetails(true);
        emit changed(id);
    });
    if (Activity* activity = Activity::current())
        activity->track(task, way == QLatin1String("copy") ? QStringLiteral("copy") : QStringLiteral("update"), title, id, { .cancel = [this, id] { cancel(id); } });
    emit changed(id);
    task->start();
}

QString MoveJobs::copy(InstanceItem* item, const MoveVersion::Want& want, const QString& name)
{
    if (const QString why = notNow(item); !why.isEmpty())
        return why;
    auto* made = new MoveVersion::MoveCopy(item->instance(), want);
    made->setName(name);
    made->setIcon(item->instance()->iconKey());
    made->setGroup(APPLICATION->instances()->getInstanceGroup(item->instanceId()));
    Task* staged = APPLICATION->instances()->wrapInstanceTask(made);
    auto madeId = std::make_shared<QString>();
    connect(APPLICATION->instances(), &InstanceList::instanceSelectRequest, staged, [madeId](const QString& id) { *madeId = id; });
    const QPointer<Library> library(item->library());
    run(item, QStringLiteral("copy"), want.to.minecraft, staged, tr("Making %1").arg(name), [this, library, madeId, fromId = item->instanceId()](Job& job) {
        job.madeId = *madeId;
        if (const BaseInstance* instance = APPLICATION->instances()->getInstanceById(*madeId))
            job.note = Note::read(instance->instanceRoot());
        handOver(library, fromId, *madeId, 0);
    });
    return {};
}

// The library hears about the new folder a moment after the task ends.
void MoveJobs::handOver(QPointer<Library> library, const QString& fromId, const QString& madeId, int tries)
{
    InstanceItem* made = library ? library->itemFor(madeId) : nullptr;
    if (made) {
        library->finishCopy(fromId, made);
        emit changed(fromId);
    } else if (library && tries < 30) {
        QTimer::singleShot(100, this, [this, library, fromId, madeId, tries] { handOver(library, fromId, madeId, tries + 1); });
    }
}

QString MoveJobs::here(InstanceItem* item, const MoveVersion::Want& want)
{
    if (const QString why = notNow(item); !why.isEmpty())
        return why;
    auto* task = new MoveVersion::MoveHere(item->instance(), want);
    run(item, QStringLiteral("here"), want.to.minecraft, task, tr("%1 to Minecraft %2").arg(item->name(), want.to.minecraft),
        [root = item->instance()->instanceRoot()](Job& job) { job.note = Note::read(root); });
    return {};
}

QString MoveJobs::back(InstanceItem* item)
{
    if (const QString why = notNow(item); !why.isEmpty())
        return why;
    const QString goal = Note::read(item->instance()->instanceRoot()).from.minecraft;
    run(item, QStringLiteral("back"), goal, new MoveVersion::MoveBack(item->instance()), tr("%1 back to Minecraft %2").arg(item->name(), goal),
        [name = item->name(), goal](Job&) { say(QStringLiteral("success"), MoveJobs::tr("%1 is on Minecraft %2 again").arg(name, goal), MoveJobs::tr("Its mods are the ones from before.")); });
    return {};
}

QString MoveJobs::bring(InstanceItem* item, const MoveVersion::Plan& plan)
{
    if (const QString why = notNow(item); !why.isEmpty())
        return why;
    const QString root = item->instance()->instanceRoot();
    const QString mods = item->instance()->modsRoot();
    const Note before = Note::read(root);
    const QList<Discovery::InstallStep> steps = MoveVersion::stepsOf(plan, [mods](const QString&) { return mods; });
    auto* task = new Discovery::FilesTask(steps, before.to.minecraft, siteLoader(before.to.loader));
    task->setInstance(root, item->instance()->gameRoot());
    QStringList files;
    QStringList old;
    for (const Item& one : plan.items) {
        files.append(one.state == State::Ready ? one.build.fileName : one.have.fileName);
        old.append(one.have.fileName);
    }
    run(item, QStringLiteral("again"), before.to.minecraft, task, tr("The mods %1 was waiting for").arg(item->name()), [root, mods, files, old, index = Note::indexOf(mods)](Job& job) {
        // A new version of a mod that is off comes in switched off.
        for (const QString& file : files) {
            const QString path = QDir(mods).filePath(file);
            if (QFileInfo(path + QStringLiteral(".disabled")).isFile() && !QFileInfo::exists(path) && !QFile::rename(path + QStringLiteral(".disabled"), path))
                continue;
            job.found++;
        }
        Note note = Note::read(root);
        note.noteBrought(mods, index);
        note.waiting.removeIf([&old](const Note::Waiting& one) { return old.contains(one.file); });
        note.write(root);
        job.note = note;
        say(QStringLiteral("success"), MoveJobs::tr("%Ln mods are back on", "", job.found), note.waiting.isEmpty() ? QString() : MoveJobs::tr("%Ln still have no version for this.", "", static_cast<int>(note.waiting.size())));
    });
    return {};
}

void MoveJobs::cancel(const QString& instanceId)
{
    const QPointer<Task> task = m_jobs.value(instanceId).task;
    if (task)
        APPLICATION->instances()->cancelInstanceTask(task);
}

void MoveJobs::forget(const QString& instanceId)
{
    if (busy(instanceId) || m_jobs.remove(instanceId) == 0)
        return;
    emit changed(instanceId);
}

// ---- The window's view of it

InstanceMove::InstanceMove(QObject* parent) : QObject(parent)
{
    connect(MoveJobs::get(), &MoveJobs::changed, this, [this](const QString& instanceId) {
        if (!m_item || instanceId != m_item->instanceId())
            return;
        if (!MoveJobs::get()->busy(instanceId))
            readNote();
        emit jobChanged();
    });
}

InstanceMove::~InstanceMove()
{
    stopLosses();
}

void InstanceMove::registerTypes(const char* uri)
{
    qmlRegisterType<InstanceMove>(uri, 1, 0, "InstanceMove");
}

QObject* InstanceMove::instance() const
{
    return m_item;
}

QObject* InstanceMove::catalog() const
{
    return m_catalog;
}

void InstanceMove::setCatalog(QObject* catalog)
{
    auto* made = qobject_cast<Catalog*>(catalog);
    if (made == m_catalog)
        return;
    if (m_catalog)
        disconnect(m_catalog, nullptr, this, nullptr);
    m_catalog = made;
    if (made) {
        const auto again = [this] {
            if (m_open && m_wasRead)
                count();
            emit countsChanged();
            emit worldsChanged();
        };
        connect(made, &Catalog::versionsChanged, this, again);
        connect(made, &Catalog::loadingChanged, this, again);
    }
    emit instanceChanged();
}

void InstanceMove::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    close();
    m_item = item;
    m_wasRead = false;
    m_haves.clear();
    m_worlds.clear();
    m_ids.clear();
    m_spaces.clear();
    m_known.clear();
    m_also.clear();
    delete std::exchange(m_again, nullptr);
    if (item) {
        // Its mods can be switched on, or taken away, in any other way.
        connect(item, &InstanceItem::detailsChanged, this, &InstanceMove::readNote);
    }
    readNote();
    emit instanceChanged();
    emit changed();
    emit jobChanged();
}

Note::Side InstanceMove::now() const
{
    if (!m_item)
        return {};
    const QString loader = m_item->loader();
    return { m_item->versionKnown() ? m_item->mcVersion() : QString(), loader == VANILLA ? QString() : loader, m_item->loaderVersion() };
}

QList<Updates::Place> InstanceMove::places() const
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance)
        return {};
    QList<Updates::Place> out{ { QStringLiteral("mod"), instance->modsRoot() }, { QStringLiteral("resourcepack"), instance->resourcePacksDir() }, { QStringLiteral("shader"), instance->shaderPacksDir() } };
    if (instance->settings()->get("GlobalDataPacksEnabled").toBool())
        out.append({ QStringLiteral("datapack"), instance->dataPacksDir() });
    return out;
}

QList<MoveVersion::Version> InstanceMove::listed() const
{
    QList<MoveVersion::Version> out;
    if (!m_catalog)
        return out;
    for (const QVariant& one : m_catalog->versions()) {
        const QVariantMap version = one.toMap();
        out.append({ version.value(QStringLiteral("id")).toString(), version.value(QStringLiteral("kind")).toString() });
    }
    return out;
}

void InstanceMove::open()
{
    if (!m_item || m_open)
        return;
    m_open = true;
    m_loader = m_item->loader().isEmpty() ? VANILLA : m_item->loader();
    m_planState.clear();
    m_known.clear();
    m_also.clear();
    emit planChanged();
    read();
    readWorlds();
}

void InstanceMove::close()
{
    m_open = false;
    m_turn++;
    m_reading = false;
    delete std::exchange(m_counts, nullptr);
    delete std::exchange(m_look, nullptr);
    m_planState.clear();
    stopLosses();
    m_ids.clear();
    m_spaces.clear();
    m_lossState.clear();
    m_lossFor.clear();
}

void InstanceMove::read()
{
    m_reading = true;
    m_wasRead = false;
    m_siteProblem.clear();
    emit changed();
    auto* known = new Updates::KnownFiles(places(), this);
    connect(known, &Updates::KnownFiles::finished, this, [this, known, turn = ++m_turn](const QString& problem) {
        known->deleteLater();
        if (turn != m_turn)
            return;
        m_reading = false;
        m_siteProblem = problem;
        m_haves = known->haves();
        m_wasRead = problem.isEmpty();
        emit changed();
        if (m_wasRead)
            count();
    });
    known->start();
}

int InstanceMove::mods() const
{
    return static_cast<int>(std::ranges::count_if(m_haves, [](const Updates::Have& have) { return have.type == QLatin1String("mod") && !have.disabled && !Updates::KnownFiles::stranger(have.key); }));
}

int InstanceMove::strangers() const
{
    return static_cast<int>(std::ranges::count_if(m_haves, [](const Updates::Have& have) { return have.type == QLatin1String("mod") && !have.disabled && Updates::KnownFiles::stranger(have.key); }));
}

bool InstanceMove::worthPlan() const
{
    return !m_haves.isEmpty() || !m_worlds.isEmpty();
}

bool InstanceMove::managed() const
{
    return m_item && m_item->instance() && m_item->instance()->isManagedPack();
}

bool InstanceMove::follower() const
{
    return m_item && m_item->shareRole() == QLatin1String("member");
}

// ---- How many mods there are for each version

void InstanceMove::countFor(const QString& loader)
{
    if (loader == m_loader)
        return;
    m_loader = loader;
    count();
}

void InstanceMove::countAlso(const QString& minecraft)
{
    if (m_also.contains(minecraft) || minecraft.isEmpty())
        return;
    m_also.append(minecraft);
    count();
}

void InstanceMove::count()
{
    delete std::exchange(m_counts, nullptr);
    if (!m_open || !m_wasRead || !m_catalog || m_loader == VANILLA || m_loader.isEmpty() || mods() == 0) {
        emit countsChanged();
        return;
    }
    QStringList ask;
    QStringList wanted = MoveVersion::worthAsking(listed(), m_item->mcVersion());
    wanted += m_also;
    // Around the newest and the nearest first, which is where most people go.
    for (const QString& version : std::as_const(wanted)) {
        if (!ask.contains(version) && !m_known.contains(m_loader + QLatin1Char('|') + version))
            ask.append(version);
    }
    if (ask.isEmpty()) {
        emit countsChanged();
        return;
    }
    m_counts = new MoveVersion::MoveCounts(m_haves, siteLoader(m_loader), ask, channels(), this);
    connect(m_counts, &MoveVersion::MoveCounts::changed, this, [this, ask, loader = m_loader] {
        for (const QString& version : ask) {
            if (const int ready = m_counts->ready(version); ready >= 0)
                m_known.insert(loader + QLatin1Char('|') + version, { ready, m_counts->total() });
        }
        if (!m_counts->problem().isEmpty()) {
            m_siteProblem = m_counts->problem();
            emit changed();
        }
        emit countsChanged();
    });
    m_counts->start();
}

bool InstanceMove::counting() const
{
    return m_reading || (m_counts && m_counts->running());
}

QVariantList InstanceMove::versions() const
{
    QVariantList out;
    if (!m_item || !m_catalog)
        return out;
    const QList<MoveVersion::Version> all = listed();
    const QString here = m_item->mcVersion();
    QStringList ids = MoveVersion::worthAsking(all, here);
    for (const QString& also : m_also) {
        if (!ids.contains(also) && also != here)
            ids.append(also);
    }
    std::ranges::stable_sort(ids, [&all](const QString& a, const QString& b) { return MoveVersion::newerThan(a, b, all); });
    for (const QString& id : std::as_const(ids)) {
        const QPair<int, int> known = m_known.value(m_loader + QLatin1Char('|') + id, { -1, 0 });
        out.append(QVariantMap{ { "id", id }, { "newer", MoveVersion::newerThan(id, here, all) }, { "ready", known.first }, { "total", known.second } });
    }
    return out;
}

// ---- The plan for one of them

void InstanceMove::look(const QString& minecraft, const QString& loader, const QString& loaderVersion)
{
    if (!m_item || !m_item->instance() || !m_wasRead)
        return;
    delete std::exchange(m_look, nullptr);
    m_target = { minecraft, loader == VANILLA ? QString() : loader, loader == VANILLA ? QString() : loaderVersion };
    m_planState = QStringLiteral("asking");
    m_siteProblem.clear();
    m_look = new MoveLook(askFor(m_item->instance(), m_haves, m_target), this);
    connect(m_look, &MoveLook::changed, this, [this] {
        if (!m_look->problem().isEmpty()) {
            m_planState = QStringLiteral("failed");
            m_siteProblem = m_look->problem();
        } else {
            m_planState = m_look->settled() ? QStringLiteral("ready") : QStringLiteral("checking");
        }
        emit planChanged();
        emit changed();
        // Which mods go is only certain once the builds were held against each other.
        if (m_look->settled() && m_planState == QLatin1String("ready"))
            readLosses();
    });
    emit planChanged();
    emit worldsChanged();
    m_look->start();
}

void InstanceMove::dropPlan()
{
    delete std::exchange(m_look, nullptr);
    m_planState.clear();
    stopLosses();
    m_lossState.clear();
    m_lossFor.clear();
    emit planChanged();
    emit worldsChanged();
}

void InstanceMove::lookInDownloads()
{
    if (!m_look || !m_look->planned())
        return;
    const auto waits = [this] { return std::ranges::count_if(m_look->plan().items, [](const Item& item) { return item.why == QLatin1String("hand"); }); };
    const auto before = waits();
    connect(
        m_look, &MoveLook::changed, this,
        [waits, before] {
            if (waits() == before)
                say(QStringLiteral("info"), tr("Nothing new in your downloads"), tr("Get the file from its page first. Portal looks in the downloads folder that is set in Settings."));
        },
        Qt::SingleShotConnection);
    m_look->lookInDownloads();
}

QVariantMap InstanceMove::plan() const
{
    if (!m_look || !m_look->planned())
        return {};
    const MoveVersion::Plan& plan = m_look->plan();
    const auto rowOf = [](const QString& title, const QString& type) { return QVariantMap{ { "title", title }, { "type", type }, { "from", QString() }, { "to", QString() }, { "detail", QString() }, { "page", QString() }, { "off", false } }; };
    const auto sorted = [](QVariantList rows) {
        std::ranges::stable_sort(rows, [](const QVariant& a, const QVariant& b) { return a.toMap().value(QStringLiteral("title")).toString().localeAwareCompare(b.toMap().value(QStringLiteral("title")).toString()) < 0; });
        return rows;
    };
    QVariantList hand;
    QVariantList clash;
    QVariantList needs;
    QVariantList none;
    QVariantList stays;
    QVariantList unknown;
    QVariantList adds;
    QVariantList ready;
    QVariantList fits;
    QVariantList look;
    for (const Item& item : plan.items) {
        QVariantMap row = rowOf(item.have.title.isEmpty() ? item.have.fileName : item.have.title, item.have.type);
        row.insert(QStringLiteral("off"), item.have.disabled);
        row.insert(QStringLiteral("page"), item.page);
        if (item.state == State::Ready && item.build.valid()) {
            const Updates::Told told = Updates::tellApart(item.have.versionNumber, Updates::shownName(item.build), item.have.title, item.build.gameVersions);
            row.insert(QStringLiteral("from"), told.from);
            row.insert(QStringLiteral("to"), told.to);
            row.insert(QStringLiteral("fromFull"), item.have.versionNumber);
            row.insert(QStringLiteral("toFull"), Updates::shownName(item.build));
        } else {
            row.insert(QStringLiteral("to"), Updates::shownVersion(item.have.versionNumber, item.have.title, {}));
        }
        if (item.why == QLatin1String("hand")) {
            row.insert(QStringLiteral("detail"), tr("There is a version, and its author only lets you download it from the page itself."));
            hand.append(row);
        } else if (item.goesOff && item.why == QLatin1String("needs")) {
            row.insert(QStringLiteral("detail"), item.because.isEmpty() ? tr("It needs a mod that has no version for this yet.") : tr("It needs %1, which has no version for this yet.").arg(item.because));
            needs.append(row);
        } else if (item.goesOff && item.why == QLatin1String("clash")) {
            row.insert(QStringLiteral("detail"), item.note);
            clash.append(row);
        } else if (item.goesOff) {
            none.append(row);
        } else if (item.state == State::None && item.mod()) {
            // It is off already and stays off.
            stays.append(row);
        } else if (item.state == State::None) {
            look.append(row);
        } else if (item.state == State::Unknown) {
            (item.mod() ? unknown : look).append(row);
        } else if (item.state == State::Ready) {
            row.insert(QStringLiteral("detail"), item.note);
            ready.append(row);
        } else {
            fits.append(row);
        }
    }
    for (const Extra& extra : plan.extras) {
        QVariantMap row = rowOf(extra.title, QStringLiteral("mod"));
        row.insert(QStringLiteral("to"), Updates::shownVersion(Updates::shownName(extra.build), extra.title, extra.build.gameVersions));
        row.insert(QStringLiteral("toFull"), Updates::shownName(extra.build));
        row.insert(QStringLiteral("detail"), extra.by.size() > 2 ? tr("Needed by %1 and %Ln more", "", static_cast<int>(extra.by.size()) - 1).arg(extra.by.constFirst()) : tr("Needed by %1").arg(extra.by.join(QStringLiteral(", "))));
        adds.append(row);
    }
    QVariantList groups;
    const auto add = [&groups, &sorted](const char* key, const QVariantList& rows) {
        if (!rows.isEmpty())
            groups.append(QVariantMap{ { "key", QLatin1String(key) }, { "rows", sorted(rows) } });
    };
    add("hand", hand);
    add("clash", clash);
    add("needs", needs);
    add("none", none);
    add("unknown", unknown);
    add("adds", adds);
    add("ready", ready);
    add("fits", fits);
    add("off", stays);
    add("look", look);
    return { { "minecraft", m_target.minecraft },
             { "loader", m_target.loader },
             { "loaderVersion", m_target.loaderVersion },
             { "older", MoveVersion::newerThan(m_item ? m_item->mcVersion() : QString(), m_target.minecraft, listed()) },
             { "known", plan.known },
             { "running", plan.running },
             { "goesOff", plan.off },
             { "unknown", plan.unknown },
             { "bytes", static_cast<double>(plan.bytes) },
             { "groups", groups } };
}

QString InstanceMove::copyName() const
{
    if (!m_item || m_target.minecraft.isEmpty())
        return {};
    const QString name = m_item->name();
    QString made = Discovery::updatedInstanceName(name, m_item->mcVersion(), m_target.minecraft);
    if (made == name)
        made = QStringLiteral("%1 (%2)").arg(name, m_target.minecraft == m_item->mcVersion() ? m_target.loader : m_target.minecraft);
    QStringList taken;
    if (const Library* library = m_item->library()) {
        for (const InstanceItem* other : library->instances())
            taken.append(other->name());
    }
    return Discovery::freeInstanceName(made, taken);
}

// ---- The worlds

void InstanceMove::readWorlds()
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance)
        return;
    m_worlds.clear();
    Discovery::offThread<QList<WorldRow>>(
        this,
        [saves = instance->worldDir()] {
            QList<WorldRow> out;
            for (const QFileInfo& info : QDir(saves).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                World world(info);
                if (!world.isValid())
                    continue;
                world.loadMetadata();
                out.append({ info.fileName(), world.name().isEmpty() ? info.fileName() : world.name(), world.savedBy(), info.filePath(), {}, false });
            }
            return out;
        },
        [this, id = m_item->instanceId()](const QList<WorldRow>& rows) {
            if (!m_item || m_item->instanceId() != id)
                return;
            m_worlds = rows;
            emit worldsChanged();
            emit changed();
            if (m_planState == QLatin1String("ready"))
                readLosses();
        });
}

bool InstanceMove::tooNew(const WorldRow& world) const
{
    return !m_target.minecraft.isEmpty() && MoveVersion::newerThan(world.savedBy, m_target.minecraft, listed());
}

bool InstanceMove::worldsTooNew() const
{
    return std::ranges::any_of(m_worlds, [this](const WorldRow& world) { return tooNew(world); });
}

QVariantList InstanceMove::worlds() const
{
    QVariantList out;
    for (const WorldRow& world : m_worlds)
        out.append(QVariantMap{ { "folder", world.folder }, { "name", world.name }, { "version", world.savedBy }, { "stays", tooNew(world) }, { "lines", world.lines }, { "unsure", world.unsure } });
    return out;
}

void InstanceMove::stopLosses()
{
    m_lossTurn++;
    if (m_lossStop)
        m_lossStop->store(true);
    m_lossStop.reset();
}

// What the worlds have of the mods that go. Reading a world takes a while, so each is read once, and only when it matters.
void InstanceMove::readLosses()
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance || !m_look || !m_look->settled())
        return;
    QHash<QString, QString> gone;  // file -> name
    for (const Item& item : m_look->plan().items) {
        if (item.goesOff)
            gone.insert(item.have.fileName, item.have.title);
    }
    QStringList named = gone.keys();
    named.sort();
    const QString mark = m_target.minecraft + QLatin1Char('|') + named.join(QLatin1Char('|'));
    if (mark == m_lossFor && !m_lossState.isEmpty())
        return;
    stopLosses();
    m_lossFor = mark;
    QList<QPair<QString, QString>> toRead;
    for (WorldRow& world : m_worlds) {
        world.lines.clear();
        if (!tooNew(world))
            toRead.append({ world.folder, world.path });
    }
    if (gone.isEmpty() || toRead.isEmpty()) {
        m_lossState = QStringLiteral("done");
        emit worldsChanged();
        return;
    }
    m_lossState = QStringLiteral("reading");
    m_lossProgress = 0;
    emit worldsChanged();
    struct Read {
        QHash<QString, WorldSpace::WorldIds> ids;
        QHash<QByteArray, QString> spaces;
    };
    m_lossStop = std::make_shared<std::atomic_bool>(false);
    const QPointer<InstanceMove> self(this);
    Discovery::offThread<Read>(
        this,
        [self, turn = m_lossTurn, stop = m_lossStop, toRead, ids = m_ids, spaces = m_spaces, mods = instance->modsRoot()] {
            Read out{ ids, spaces };
            if (out.spaces.isEmpty()) {
                const auto found = ModKeep::spacesIn(mods);
                for (auto it = found.cbegin(); it != found.cend(); ++it)
                    out.spaces.insert(it.key(), QFileInfo(it->jar).fileName());
            }
            for (qsizetype i = 0; i < toRead.size() && !stop->load(); i++) {
                const auto& [folder, path] = toRead.at(i);
                if (out.ids.contains(folder))
                    continue;
                const auto told = [&](double part) {
                    QMetaObject::invokeMethod(
                        qApp,
                        [self, turn, whole = (static_cast<double>(i) + part) / static_cast<double>(toRead.size())] {
                            if (self && self->m_lossTurn == turn && whole - self->m_lossProgress > 0.01) {
                                self->m_lossProgress = whole;
                                emit self->worldsChanged();
                            }
                        },
                        Qt::QueuedConnection);
                };
                const WorldSpace::WorldIds read = WorldSpace::idsOf(path, WorldSpace::contentOf(path, stop.get()), stop.get(), told);
                if (!stop->load())
                    out.ids.insert(folder, read);
            }
            return out;
        },
        [this, turn = m_lossTurn, gone](const Read& read) {
            if (turn != m_lossTurn)
                return;
            m_ids = read.ids;
            m_spaces = read.spaces;
            QHash<QByteArray, QString> away;
            for (auto it = m_spaces.cbegin(); it != m_spaces.cend(); ++it) {
                if (const auto title = gone.constFind(*it); title != gone.cend())
                    away.insert(it.key(), *title);
            }
            for (WorldRow& world : m_worlds) {
                world.lines.clear();
                const WorldSpace::WorldIds ids = m_ids.value(world.folder);
                world.unsure = ids.unread > 0 || !ids.whole;
                for (const WorldTest::Line& line : WorldTest::lossesOf(ids, away))
                    world.lines.append(QVariantMap{ { "title", line.title }, { "detail", line.detail } });
            }
            m_lossState = QStringLiteral("done");
            emit worldsChanged();
        });
}

// ---- Doing it

void InstanceMove::refuse(const QString& why)
{
    say(QStringLiteral("warning"), tr("Nothing was changed"), why);
}

void InstanceMove::start(const QString& way, const QString& name, bool withWorlds)
{
    if (!m_item || !m_look || !m_look->settled() || !m_look->problem().isEmpty())
        return;
    MoveJobs* jobs = MoveJobs::get();
    if (jobs->busy(m_item->instanceId()))
        return;
    MoveVersion::Want want;
    want.from = now();
    want.to = m_target;
    want.loaderUid = Catalog::loaderUid(m_target.loader);
    want.plan = m_look->plan();
    want.worlds = withWorlds;
    for (const WorldRow& world : std::as_const(m_worlds)) {
        if (tooNew(world)) {
            want.worldsLeft.append(world.folder);
            want.worldNamesLeft.append(world.name);
        }
    }
    QString why;
    if (way == QLatin1String("here")) {
        if (managed() || follower() || !want.worldsLeft.isEmpty())
            return;
        why = jobs->here(m_item, want);
    } else {
        const QString clean = name.simplified();
        if (clean.isEmpty())
            return;
        why = jobs->copy(m_item, want, clean);
    }
    if (!why.isEmpty())
        refuse(why);
}

void InstanceMove::cancel()
{
    if (m_item)
        MoveJobs::get()->cancel(m_item->instanceId());
}

void InstanceMove::forget()
{
    if (m_item)
        MoveJobs::get()->forget(m_item->instanceId());
}

void InstanceMove::openPage(const QString& url) const
{
    const QUrl page(url);
    if (page.scheme() == QLatin1String("https"))
        QDesktopServices::openUrl(page);
}

QVariantMap InstanceMove::job() const
{
    const MoveJobs::Job& job = MoveJobs::get()->of(m_item ? m_item->instanceId() : QString());
    if (job.state.isEmpty())
        return { { "state", QString() } };
    return { { "state", job.state },
             { "way", job.way },
             { "goal", job.goal },
             { "stage", job.stage },
             { "progress", job.progress },
             { "problem", job.problem },
             { "madeId", job.madeId },
             { "found", job.found },
             { "canCancel", job.task && job.task->canAbort() },
             { "waiting", waitingList(job.note.waiting) },
             { "left", job.note.left } };
}

// ---- What the instance remembers

void InstanceMove::readNote()
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance) {
        m_note = {};
        m_canBack = false;
        emit noteChanged();
        return;
    }
    struct Read {
        Note note;
        bool back = false;
    };
    Discovery::offThread<Read>(
        this,
        [root = instance->instanceRoot(), mods = instance->modsRoot()] {
            Read out;
            out.note = Note::read(root);
            // One that is on again, or gone, waits for nothing.
            out.note.waiting.removeIf([&mods](const Note::Waiting& one) { return !QFileInfo(QDir(mods).filePath(one.file + QStringLiteral(".disabled"))).isFile(); });
            out.back = MoveVersion::MoveBack::can(root, out.note);
            return out;
        },
        [this, id = m_item->instanceId()](const Read& read) {
            if (!m_item || m_item->instanceId() != id)
                return;
            m_note = read.note;
            m_canBack = read.back;
            emit noteChanged();
        });
}

QVariantMap InstanceMove::note() const
{
    if (!m_note.valid() || !m_item)
        return {};
    // It was changed again since, in another way: what waited for that version waits no more.
    const Note::Side side = now();
    if (side.minecraft != m_note.to.minecraft || side.loader != m_note.to.loader)
        return {};
    return { { "from", sideMap(m_note.from) }, { "to", sideMap(m_note.to) }, { "copyOf", m_note.copyOf }, { "waiting", waitingList(m_note.waiting) }, { "left", m_note.left }, { "seen", m_note.seen }, { "canBack", m_canBack } };
}

void InstanceMove::lookAgain()
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance || m_again || m_note.waiting.isEmpty() || MoveJobs::get()->busy(m_item->instanceId()))
        return;
    QStringList files;
    for (const Note::Waiting& one : std::as_const(m_note.waiting))
        files.append(one.file);
    const auto trouble = [this](const QString& problem) {
        say(QStringLiteral("warning"), tr("Portal could not look"),
            problem == QLatin1String("offline") ? tr("There is no connection to the mod sites.") : problem == QLatin1String("rateLimited") ? tr("The mod sites ask to be left alone for a while. Try again in a few minutes.") : tr("The mod sites do not answer right now."));
    };
    auto* known = new Updates::KnownFiles({ { QStringLiteral("mod"), instance->modsRoot() } }, this);
    // Something to show for it while the files are read.
    m_again = new MoveLook({}, this);
    emit jobChanged();
    connect(known, &Updates::KnownFiles::finished, this, [this, known, files, trouble, id = m_item->instanceId()](const QString& problem) {
        known->deleteLater();
        delete std::exchange(m_again, nullptr);
        if (!m_item || m_item->instanceId() != id || !m_item->instance()) {
            emit jobChanged();
            return;
        }
        if (!problem.isEmpty()) {
            trouble(problem);
            emit jobChanged();
            return;
        }
        // Thought through as if they were on, which is what they are to be.
        QList<Updates::Have> haves = known->haves();
        for (Updates::Have& have : haves)
            have.disabled = have.disabled && !files.contains(have.fileName);
        m_again = new MoveLook(askFor(m_item->instance(), haves, now()), this);
        connect(m_again, &MoveLook::changed, this, [this, files, trouble] {
            if (!m_again->settled())
                return;
            const QString wrong = m_again->problem();
            MoveVersion::Plan plan = m_again->plan();
            std::exchange(m_again, nullptr)->deleteLater();
            emit jobChanged();
            if (!wrong.isEmpty()) {
                trouble(wrong);
                return;
            }
            plan.items.removeIf([&files](const Item& item) { return !files.contains(item.have.fileName) || item.goesOff || (item.state != State::Ready && item.state != State::Fits); });
            QStringList titles;
            for (const Item& item : std::as_const(plan.items))
                titles.append(item.have.title);
            plan.extras.removeIf([&titles](const Extra& extra) { return std::ranges::none_of(extra.by, [&titles](const QString& by) { return titles.contains(by); }); });
            if (plan.items.isEmpty()) {
                say(QStringLiteral("info"), tr("Nothing new yet"), tr("None of the mods that are waiting has a version for Minecraft %1.").arg(now().minecraft));
                return;
            }
            if (const QString why = MoveJobs::get()->bring(m_item, plan); !why.isEmpty())
                refuse(why);
        });
        m_again->start();
        emit jobChanged();
    });
    known->start();
}

void InstanceMove::goBack()
{
    if (!m_item || !m_canBack)
        return;
    if (const QString why = MoveJobs::get()->back(m_item); !why.isEmpty())
        refuse(why);
}

void InstanceMove::markSeen()
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance || !m_note.valid() || m_note.seen)
        return;
    m_note.seen = true;
    m_note.write(instance->instanceRoot());
    emit noteChanged();
}

}  // namespace Portal
