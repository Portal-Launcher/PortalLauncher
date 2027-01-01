// SPDX-License-Identifier: GPL-3.0-only
#include "UpdatesBackend.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "CrashWatch.h"
#include "DiscoverBackend.h"
#include "DiscoverJob.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstancePins.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "UpdatesRun.h"
#include "WorldMove.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverInstall.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverQuery.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif
#include "modplatform/PackUpdateChecker.h"
#include "packsource/GitHubAsk.h"
#include "packsource/GitHubPacks.h"
#include "portalaccount/PlayLedger.h"
#include "settings/SettingsObject.h"

namespace Portal {

UpdatesBackend* UpdatesBackend::s_active = nullptr;

namespace {

const char* const kOnStart = "PortalUpdatesOnStart";
const char* const kEvery = "PortalUpdatesEveryHours";
// The bell's name for updates that were cut short, before the instance's id.
const QString UNFINISHED = QStringLiteral("unfinished.");

QUrl apiUrl(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

QString siteWord(const QString& site)
{
    return site == QLatin1String("curseforge") ? QStringLiteral("CurseForge") : QStringLiteral("Modrinth");
}

// A run driven by a script asks the sites about updates only through a local stand-in: with none
// set it asks nobody, so no test of the window ever reaches Modrinth or CurseForge.
bool keptFromSites()
{
#ifdef LAUNCHER_UI_DRIVER
    // PORTAL_LIVE_SITES lets a run that sets out to try the real sites (run-ui-script.ps1 -LiveSites) ask them.
    return UiDriver::requested() && Discovery::standInBase().isEmpty() && qEnvironmentVariableIsEmpty("PORTAL_LIVE_SITES");
#else
    return false;
#endif
}

// "Install what a mod needs" of the settings.
bool bringsNeeds()
{
    return !APPLICATION->settings()->get("ModDependenciesDisabled").toBool();
}

QString problemText(const QString& problem, const QString& site)
{
    if (problem == QLatin1String("scripted"))
        return UpdatesBackend::tr("This run is driven by a script with no stand-in, so it never asks Modrinth or CurseForge.");
    if (problem == QLatin1String("offline"))
        return UpdatesBackend::tr("No connection to %1.").arg(siteWord(site));
    if (problem == QLatin1String("rateLimited"))
        return UpdatesBackend::tr("%1 asked Portal to slow down.").arg(siteWord(site));
    if (problem == QLatin1String("server"))
        return UpdatesBackend::tr("%1 is having trouble.").arg(siteWord(site));
    return UpdatesBackend::tr("%1 gave an answer Portal could not read.").arg(siteWord(site));
}

}  // namespace

struct UpdatesBackend::Watch {
    // "", checking, ready, failed, waiting
    QString state;
    QString problem;
    QString problemSite;
    qint64 retryAt = 0;
    bool cached = false;
    bool loadedSaved = false;
    ::Updates::Saved saved;
    QList<::Updates::Have> haves;
    int untracked = 0;
    bool scanned = false;
    // Kept for as long as the instance is known: a change that could not be written yet is in them.
    UpdateChoices choices;
    Pins pins;
    QString choicesRoot;
    bool savingLater = false;
    QHash<QString, QVariantMap> changelogs;
    QList<::Updates::Journal> runs;
    QString unfinished;
    int unfinishedCount = 0;
};

struct UpdatesBackend::Sweep {
    QString instanceId;
    bool forced = false;
    Discovery::Target target;
    QStringList channels;
    QList<::Updates::Have> haves;
    QString fingerprint;
    QHash<QString, ::Updates::Build> current;
    QHash<QString, ::Updates::Build> newest;
    QHash<QString, QString> flameNewest;
    int pending = 0;
    bool failed = false;
    QString problem;
    QString site;
    int retryAfter = 0;
};

UpdatesBackend::UpdatesBackend(Library* library, App* app, QObject* parent) : QObject(parent), m_library(library), m_app(app)
{
    s_active = this;
    m_since = now();
    auto settings = APPLICATION->settings();
    if (!settings->contains(QLatin1String(kOnStart)))
        settings->registerSetting(QLatin1String(kOnStart), true);
    if (!settings->contains(QLatin1String(kEvery)))
        settings->registerSetting(QLatin1String(kEvery), 6);

    m_bumpTimer.setSingleShot(true);
    m_bumpTimer.setInterval(60);
    connect(&m_bumpTimer, &QTimer::timeout, this, [this] {
        m_revision++;
        emit revisionChanged();
    });
    // A look at the clock every ten minutes; the hours between looks are the setting's.
    m_timer.setTimerType(Qt::VeryCoarseTimer);
    m_timer.setInterval(10 * 60 * 1000);
    connect(&m_timer, &QTimer::timeout, this, &UpdatesBackend::tick);
    m_timer.start();

    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString& key) {
        if (action == QLatin1String("updates.finish"))
            finishUnfinished(key.mid(UNFINISHED.size()));
    });
    connect(m_app, &App::toastActionTriggered, this, [this](const QString& key) {
        if (key.startsWith(QLatin1String("updates.open:"))) {
            emit m_app->navigateRequested(QStringLiteral("instance"), QVariantMap{ { "id", key.mid(13) }, { "tab", QStringLiteral("content") } });
        }
    });
    // How a run of updates ended is said in a message or in the bell; its key names the instance and the run.
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString& key) {
        if (action != QLatin1String("updates.undo") && action != QLatin1String("updates.retry"))
            return;
        const QStringList parts = key.mid(int(qstrlen("updated."))).split(QLatin1Char('|'));
        if (parts.size() != 2)
            return;
        if (action == QLatin1String("updates.undo")) {
            undoRun(parts.at(0), parts.at(1));
            return;
        }
        for (const QPointer<UpdateRun>& run : std::as_const(m_runs)) {
            if (run && run->runId() == parts.at(1) && run->job()) {
                NoticeCentre::settle(key);
                retryFailed(run->job());
                return;
            }
        }
        // Portal was closed in between, so the run is gone. What was not updated is still on offer.
        NoticeCentre::settle(key);
        emit m_app->navigateRequested(QStringLiteral("instance"), QVariantMap{ { "id", parts.at(0) }, { "tab", QStringLiteral("content") } });
    });

    // The library may still be coming in; the first look waits for it and for the window to settle.
    auto begin = [this] {
        if (m_started)
            return;
        m_started = true;
        for (const InstanceItem* item : m_library->instances())
            loadRuns(item->instanceId());
        schedule();
    };
    if (m_library->loaded())
        QTimer::singleShot(0, this, begin);
    else
        connect(m_library, &Library::loadedChanged, this, [this, begin] {
            if (m_library->loaded())
                begin();
        });
}

UpdatesBackend::~UpdatesBackend()
{
    if (s_active == this)
        s_active = nullptr;
}

UpdatesBackend* UpdatesBackend::of(Window* window)
{
    if (!window || !window->library() || !window->app())
        return nullptr;
    if (auto* there = window->findChild<UpdatesBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new UpdatesBackend(window->library(), window->app(), window);
}

// ---- settings ----

bool UpdatesBackend::lookOnStart() const
{
    return APPLICATION->settings()->get(QLatin1String(kOnStart)).toBool();
}

void UpdatesBackend::setLookOnStart(bool on)
{
    if (on == lookOnStart())
        return;
    APPLICATION->settings()->set(QLatin1String(kOnStart), on);
    emit settingsChanged();
}

int UpdatesBackend::everyHours() const
{
    return std::max(0, APPLICATION->settings()->get(QLatin1String(kEvery)).toInt());
}

void UpdatesBackend::setEveryHours(int hours)
{
    hours = std::clamp(hours, 0, 24 * 7);
    if (hours == everyHours())
        return;
    APPLICATION->settings()->set(QLatin1String(kEvery), hours);
    emit settingsChanged();
    bump();
}

// ---- where things are ----

UpdatesBackend::Watch& UpdatesBackend::watchFor(const QString& instanceId)
{
    auto found = m_watches.find(instanceId);
    if (found == m_watches.end())
        found = m_watches.insert(instanceId, std::make_shared<Watch>());
    Watch& watch = *found.value();
    if (watch.choicesRoot.isEmpty())
        loadChoices(watch, instanceId);
    return watch;
}

const UpdatesBackend::Watch* UpdatesBackend::watchOf(const QString& instanceId) const
{
    const auto found = m_watches.constFind(instanceId);
    return found == m_watches.constEnd() ? nullptr : found.value().get();
}

QString UpdatesBackend::rootOf(const QString& instanceId) const
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    return item && item->instance() ? item->instance()->instanceRoot() : QString();
}

QString UpdatesBackend::runsDir(const QString& instanceId) const
{
    const QString root = rootOf(instanceId);
    return root.isEmpty() ? QString() : QDir(root).filePath(QStringLiteral(".portal-updates"));
}

::Updates::Home UpdatesBackend::homeOf(const QString& instanceId) const
{
    ::Updates::Home home{ instanceId, rootOf(instanceId), {} };
    for (const ::Updates::Place& place : placesOf(m_library->itemFor(instanceId)))
        home.folders.append(place.path);
    // Another version of a data pack can be picked by hand, so a run may have worked there too.
    if (const InstanceItem* item = m_library->itemFor(instanceId)) {
        if (auto* instance = dynamic_cast<MinecraftInstance*>(item->instance()))
            home.folders.append(instance->dataPacksDir());
    }
    return home;
}

QString UpdatesBackend::savedFile(const QString& instanceId) const
{
    const QString runs = runsDir(instanceId);
    return runs.isEmpty() ? QString() : QDir(runs).filePath(QStringLiteral("found.json"));
}

QList<::Updates::Place> UpdatesBackend::placesOf(const InstanceItem* item) const
{
    QList<::Updates::Place> out;
    auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
    if (!instance)
        return out;
    out.append({ QStringLiteral("mod"), instance->modsRoot() });
    out.append({ QStringLiteral("resourcepack"), instance->resourcePacksDir() });
    out.append({ QStringLiteral("shader"), instance->shaderPacksDir() });
    return out;
}

Discovery::Target UpdatesBackend::targetOf(const InstanceItem* item) const
{
    Discovery::Target target;
    if (!item)
        return target;
    target.mcVersion = item->versionKnown() ? item->mcVersion() : QString();
    const QString loader = item->loader().trimmed().toLower();
    target.loader = loader == QLatin1String("vanilla") || loader.contains(QLatin1String("unknown")) ? QString() : loader;
    return target;
}

bool UpdatesBackend::packManaged(const QString& instanceId) const
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    return item && item->instance() && item->instance()->isManagedPack();
}

void UpdatesBackend::loadChoices(Watch& watch, const QString& instanceId)
{
    const QString root = rootOf(instanceId);
    if (root.isEmpty())
        return;
    if (watch.choicesRoot != root) {
        watch.choicesRoot = root;
        watch.choices = UpdateChoices(root);
        watch.pins = Pins(root);
    }
    watch.choices.load();
    watch.pins.load();
}

// What the last look found, read once; whatever writes it back first starts from it.
void UpdatesBackend::loadSaved(Watch& watch, const QString& instanceId)
{
    if (watch.loadedSaved)
        return;
    watch.loadedSaved = true;
    QFile file(savedFile(instanceId));
    if (file.open(QIODevice::ReadOnly))
        ::Updates::readSaved(file.readAll(), &watch.saved);
    if (m_labAge > 0)
        watch.saved.checkedAt -= m_labAge;
}

void UpdatesBackend::saveChoices(const QString& instanceId)
{
    watchFor(instanceId).choices.save();
    saveLater(instanceId);
}

// What somebody else has open right now is written once they let go of it.
void UpdatesBackend::saveLater(const QString& instanceId)
{
    Watch& watch = watchFor(instanceId);
    if (watch.savingLater || (!watch.pins.unsaved() && !watch.choices.unsaved()) || rootOf(instanceId).isEmpty())
        return;
    watch.savingLater = true;
    QTimer::singleShot(5000, this, [this, instanceId] {
        Watch& watch = watchFor(instanceId);
        watch.savingLater = false;
        if (rootOf(instanceId).isEmpty())
            return;
        if (watch.pins.unsaved())
            watch.pins.save();
        if (watch.choices.unsaved())
            watch.choices.save();
        saveLater(instanceId);
    });
}

void UpdatesBackend::reloadChoices(const QString& instanceId)
{
    Watch& watch = watchFor(instanceId);
    loadChoices(watch, instanceId);
    publish(instanceId);
}

// The offers for what is in the folders now. Before they were read once, what was saved is all there is to go by.
QHash<QString, ::Updates::Offer> UpdatesBackend::offersOf(const Watch& watch)
{
    return watch.scanned ? ::Updates::offersHere(watch.saved.found.offers, watch.haves) : watch.saved.found.offers;
}

::Updates::Tally UpdatesBackend::tallyFor(const QString& instanceId) const
{
    const Watch* watch = watchOf(instanceId);
    if (!watch)
        return {};
    const Pins& pins = watch->pins;
    return ::Updates::tally(offersOf(*watch), [&pins](const QString& pin) { return pins.isPinned(pin); }, watch->choices, packManaged(instanceId));
}

QStringList UpdatesBackend::countedKeys(const QString& instanceId) const
{
    return tallyFor(instanceId).counted;
}

int UpdatesBackend::countFor(const QString& instanceId) const
{
    return static_cast<int>(tallyFor(instanceId).counted.size());
}

int UpdatesBackend::total() const
{
    int sum = 0;
    for (auto it = m_watches.constBegin(); it != m_watches.constEnd(); ++it) {
        if (m_library->itemFor(it.key()))
            sum += countFor(it.key());
    }
    return sum;
}

QVariantList UpdatesBackend::waiting() const
{
    QVariantList out;
    for (const InstanceItem* item : m_library->instances()) {
        const int count = countFor(item->instanceId());
        const BaseInstance* instance = item->instance();
        const bool pack = instance && instance->isManagedPack() && instance->hasUpdateAvailable();
        if (count == 0 && !pack)
            continue;
        out.append(QVariantMap{ { "instanceId", item->instanceId() },
                                { "name", item->name() },
                                { "count", count },
                                { "pack", pack ? instance->updateAvailableVersion() : QString() } });
    }
    return out;
}

QVariantMap UpdatesBackend::stateFor(const QString& instanceId) const
{
    QVariantMap out;
    const Watch* watch = watchOf(instanceId);
    const InstanceItem* item = m_library->itemFor(instanceId);
    const bool pack = item && item->instance() && item->instance()->isManagedPack();
    out.insert(QStringLiteral("packManaged"), pack);
    out.insert(QStringLiteral("packName"), pack ? item->instance()->getManagedPackName() : QString());
    out.insert(QStringLiteral("packUpdate"), pack && item->instance()->hasUpdateAvailable() ? item->instance()->updateAvailableVersion() : QString());
    out.insert(QStringLiteral("everyHours"), everyHours());
    if (!watch) {
        out.insert(QStringLiteral("state"), QString());
        out.insert(QStringLiteral("count"), 0);
        return out;
    }
    const ::Updates::Tally counts = tallyFor(instanceId);
    out.insert(QStringLiteral("state"), watch->state);
    out.insert(QStringLiteral("checkedAt"), static_cast<double>(watch->saved.checkedAt));
    out.insert(QStringLiteral("problem"), watch->problem);
    out.insert(QStringLiteral("problemText"), watch->problem.isEmpty() ? QString() : problemText(watch->problem, watch->problemSite));
    out.insert(QStringLiteral("retryAt"), static_cast<double>(watch->retryAt));
    out.insert(QStringLiteral("count"), static_cast<int>(counts.counted.size()));
    out.insert(QStringLiteral("held"), counts.held);
    out.insert(QStringLiteral("skipped"), counts.skipped);
    out.insert(QStringLiteral("packSet"), counts.packSet);
    out.insert(QStringLiteral("tracked"), static_cast<int>(watch->haves.size()));
    out.insert(QStringLiteral("untracked"), watch->untracked);
    out.insert(QStringLiteral("cached"), watch->cached);
    out.insert(QStringLiteral("running"), runFor(instanceId) != nullptr);
    if (!watch->unfinished.isEmpty())
        out.insert(QStringLiteral("unfinished"), QVariantMap{ { "runId", watch->unfinished }, { "count", watch->unfinishedCount } });
    return out;
}

// ---- rows for the page ----

QVariantList UpdatesBackend::offers(const QString& instanceId) const
{
    QVariantList out;
    const Watch* watch = watchOf(instanceId);
    if (!watch)
        return out;
    const QHash<QString, ::Updates::Offer> here = offersOf(*watch);
    QList<const ::Updates::Offer*> sorted;
    for (const ::Updates::Offer& one : here)
        sorted.append(&one);
    std::sort(sorted.begin(), sorted.end(), [](const ::Updates::Offer* a, const ::Updates::Offer* b) { return a->have.title.compare(b->have.title, Qt::CaseInsensitive) < 0; });
    for (const ::Updates::Offer* one : std::as_const(sorted))
        out.append(offer(instanceId, one->have.key));
    return out;
}

QVariantMap UpdatesBackend::offer(const QString& instanceId, const QString& key) const
{
    const Watch* watch = watchOf(instanceId);
    if (!watch)
        return {};
    const auto found = watch->saved.found.offers.constFind(key);
    if (found == watch->saved.found.offers.constEnd())
        return {};
    const ::Updates::Offer& o = found.value();
    if (watch->scanned && std::none_of(watch->haves.cbegin(), watch->haves.cend(), [&o](const ::Updates::Have& have) { return have.key == o.have.key && have.versionId == o.have.versionId; }))
        return {};
    const QString pin = ::Updates::pinKey(key);
    const bool held = watch->pins.isPinned(pin);
    const bool skipped = !held && watch->choices.skips.value(pin) == o.to.id;
    const bool pack = packManaged(instanceId) && o.have.origin == QLatin1String("pack");
    // What it would take, worked out the same way as for a whole run, so the warnings agree.
    const QVariantMap planned = plan(instanceId, { key });
    const QVariantList rows = planned.value(QStringLiteral("rows")).toList();
    const QVariantMap row = rows.isEmpty() ? QVariantMap() : rows.constFirst().toMap();
    const auto reason = watch->choices.reasons.constFind(pin);
    // What a row says, and the whole names for a hover and for a screen reader.
    const ::Updates::Told said = ::Updates::told(o);
    const QString heldAt = held ? watch->pins.versionOf(pin) : QString();
    QString crashNote;
    const auto crash = watch->choices.crashes.constFind(pin);
    if (crash != watch->choices.crashes.constEnd() && crash->versionId != o.have.versionId) {
        const QString version = ::Updates::shownVersion(crash->version, o.have.title);
        const QString day = CrashBook::dayOf(static_cast<double>(crash->when), static_cast<double>(now()));
        crashNote = crash->of == 1 ? tr("%1 crashed here %2.").arg(version, day)
                                   : tr("The game crashed %1 after %Ln updates. %2 is one of them, so it may not be the cause.", nullptr, crash->of).arg(day, version);
    }
    return { { "key", key },
             { "pinKey", pin },
             { "title", o.have.title },
             { "fileName", o.have.fileName },
             { "type", o.have.type },
             { "from", said.from },
             { "to", said.to },
             { "fromFull", o.have.versionNumber },
             { "toFull", ::Updates::shownName(o.to) },
             { "toId", o.to.id },
             { "channel", o.to.channel },
             { "published", static_cast<double>(o.to.published) },
             { "size", static_cast<double>(o.to.size) },
             { "site", o.to.site },
             { "counted", !held && !skipped && !pack },
             { "held", held },
             { "heldVersion", heldAt.isEmpty() ? QString() : ::Updates::tellApart(heldAt, ::Updates::shownName(o.to), o.have.title, o.to.gameVersions).from },
             { "heldVersionFull", heldAt },
             { "heldReason", reason != watch->choices.reasons.constEnd() ? reason->text : QString() },
             { "heldSince", reason != watch->choices.reasons.constEnd() ? static_cast<double>(reason->when) : 0.0 },
             { "skipped", skipped },
             { "crashNote", crashNote },
             { "crashSkipped", skipped && !crashNote.isEmpty() && crash->versionId == o.to.id },
             { "packSet", pack },
             { "browserOnly", o.to.browserOnly() },
             { "risks", row.value(QStringLiteral("risks")) },
             { "risky", row.value(QStringLiteral("risky")) },
             { "adds", row.value(QStringLiteral("adds")) },
             { "drops", row.value(QStringLiteral("drops")) } };
}

QVariantMap UpdatesBackend::sayChange(const QString& from, const QString& to, const QString& title) const
{
    const ::Updates::Told said = ::Updates::tellApart(from, to, title);
    return { { "from", said.from }, { "to", said.to } };
}

QHash<QString, QString> UpdatesBackend::rowVersions(const QString& instanceId) const
{
    return tallyFor(instanceId).rowVersions;
}

QStringList UpdatesBackend::keysRunning(const QString& instanceId) const
{
    QStringList out;
    for (const QPointer<UpdateRun>& run : m_runs) {
        if (!run || run->instanceId() != instanceId || run->ended())
            continue;
        for (const ::Updates::SwapStep& step : run->journal().steps)
            out.append(step.key);
    }
    return out;
}

QVariantMap UpdatesBackend::offerForFile(const QString& instanceId, const QString& fileName) const
{
    const Watch* watch = watchOf(instanceId);
    if (!watch)
        return {};
    const QString plain = fileName.endsWith(QLatin1String(".disabled")) ? fileName.chopped(9) : fileName;
    for (const ::Updates::Offer& o : watch->saved.found.offers) {
        if (o.have.fileName == plain)
            return offer(instanceId, o.have.key);
    }
    return {};
}

QVariantMap UpdatesBackend::plan(const QString& instanceId, const QStringList& keys) const
{
    const Watch* watch = watchOf(instanceId);
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!watch || !item)
        return {};
    ::Updates::PlanInput input;
    input.haves = watch->haves;
    input.offers = watch->saved.found.offers;
    input.current = watch->saved.found.current;
    input.chosen = keys.isEmpty() ? countedKeys(instanceId) : keys;
    input.packManaged = packManaged(instanceId);
    input.target = targetOf(item);
    input.bringsNeeds = bringsNeeds();
    QHash<QString, QString> titles;
    for (const ::Updates::Have& have : watch->haves)
        titles.insert(have.key, have.title);
    const QHash<QString, QString> known = m_titles;
    input.titleOf = [titles, known](const QString& key) { return titles.value(key, known.value(key)); };
    const ::Updates::Plan made = ::Updates::plan(input);

    auto named = [&input](const QStringList& list) {
        QVariantList out;
        for (const QString& key : list) {
            const QString title = input.titleOf(key);
            out.append(QVariantMap{ { "key", key }, { "title", title.isEmpty() ? UpdatesBackend::tr("A library it needs") : title } });
        }
        return out;
    };
    QVariantList rows;
    for (const ::Updates::PlanRow& row : made.rows) {
        QVariantList risks;
        bool risky = false;
        for (const ::Updates::Risk& risk : row.risks) {
            risks.append(QVariantMap{ { "kind", risk.kind }, { "text", risk.text }, { "by", risk.by } });
            risky = risky || risk.kind != QLatin1String("channel");
        }
        rows.append(QVariantMap{ { "key", row.key },
                                 { "title", row.title },
                                 { "from", row.from },
                                 { "to", row.to },
                                 { "channel", row.channel },
                                 { "published", static_cast<double>(row.published) },
                                 { "size", static_cast<double>(row.size) },
                                 { "adds", named(row.adds) },
                                 { "drops", named(row.drops) },
                                 { "risks", risks },
                                 { "risky", risky },
                                 { "browserOnly", row.browserOnly } });
    }
    const BaseInstance* instance = item->instance();
    return { { "count", static_cast<int>(made.rows.size()) },
             { "size", static_cast<double>(made.size) },
             { "risky", made.risky },
             { "browser", made.browser },
             { "rows", rows },
             { "adds", named(made.adds) },
             { "drops", named(made.drops) },
             { "packFirst", input.packManaged && instance && instance->hasUpdateAvailable() },
             { "packVersion", instance && instance->isManagedPack() ? instance->updateAvailableVersion() : QString() } };
}

QVariantMap UpdatesBackend::changelog(const QString& instanceId, const QString& key)
{
    Watch& watch = watchFor(instanceId);
    const auto known = watch.changelogs.constFind(key);
    if (known != watch.changelogs.constEnd())
        return known.value();
    auto found = watch.saved.found.offers.find(key);
    if (found == watch.saved.found.offers.end())
        return { { "state", QStringLiteral("none") } };
    ::Updates::Offer& offer = found.value();
    if (!offer.to.changelog.trimmed().isEmpty()) {
        const QVariantMap ready{ { "state", QStringLiteral("ready") }, { "html", Discovery::descriptionHtml(offer.to.changelog, !offer.to.changelogHtml) } };
        watch.changelogs.insert(key, ready);
        return ready;
    }
    if (offer.to.site != QLatin1String("curseforge")) {
        const QVariantMap none{ { "state", QStringLiteral("none") } };
        watch.changelogs.insert(key, none);
        return none;
    }
    if (keptFromSites()) {
        const QVariantMap none{ { "state", QStringLiteral("none") } };
        watch.changelogs.insert(key, none);
        return none;
    }
    // CurseForge keeps the changes apart from the file; they are asked for once, when someone looks.
    watch.changelogs.insert(key, { { "state", QStringLiteral("loading") } });
    const QString url = Discovery::curseforgeBase() + QStringLiteral("/mods/%1/files/%2/changelog").arg(Discovery::rawIdOfKey(key), offer.to.id);
    Discovery::fetch(this, apiUrl(url), [this, instanceId, key](const Discovery::Reply& reply) {
        Watch& watch = watchFor(instanceId);
        const QString html = reply.ok ? QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toString() : QString();
        if (!reply.ok) {
            watch.changelogs.insert(key, { { "state", QStringLiteral("failed") }, { "problem", reply.problem } });
        } else if (html.trimmed().isEmpty()) {
            watch.changelogs.insert(key, { { "state", QStringLiteral("none") } });
        } else {
            watch.changelogs.insert(key, { { "state", QStringLiteral("ready") }, { "html", Discovery::descriptionHtml(html, false) } });
            auto found = watch.saved.found.offers.find(key);
            if (found != watch.saved.found.offers.end())
                found->to.changelog = html;
        }
        bump();
    });
    return watch.changelogs.value(key);
}

// ---- looking ----

void UpdatesBackend::schedule()
{
    if (!lookOnStart() || keptFromSites())
        return;
    // A little after start, so the window's own first moments are not shared with it.
    QTimer::singleShot(6000, this, [this] { startSweep({}, false); });
}

void UpdatesBackend::tick()
{
    const int hours = everyHours();
    if (hours <= 0 || checking() || keptFromSites())
        return;
    if (now() - m_sweptAt >= qint64(hours) * 3600 * 1000)
        startSweep({}, false);
}

void UpdatesBackend::checkAll()
{
    startSweep({}, true);
}

void UpdatesBackend::check(const QString& instanceId)
{
    if (!m_library->itemFor(instanceId))
        return;
    if (m_current == instanceId)
        return;
    m_sweep.removeAll(instanceId);
    m_sweep.prepend(instanceId);
    m_forced = true;
    m_loud.insert(instanceId);
    Watch& watch = watchFor(instanceId);
    watch.state = QStringLiteral("checking");
    bump();
    if (m_current.isEmpty() && !m_busy)
        nextInSweep();
}

void UpdatesBackend::look(const QString& instanceId)
{
    if (!m_library->itemFor(instanceId))
        return;
    m_loud.insert(instanceId);
    if (m_current == instanceId)
        return;
    const Watch* watch = watchOf(instanceId);
    if (watch && !watch->state.isEmpty() && !m_sweep.contains(instanceId))
        return;
    m_sweep.removeAll(instanceId);
    // The one somebody just opened goes ahead of the rest of a sweep, and is told about as it goes.
    m_sweep.prepend(instanceId);
    m_loud.insert(instanceId);
    bump();
    if (m_current.isEmpty() && !m_busy)
        nextInSweep();
}

void UpdatesBackend::startSweep(const QStringList& ids, bool forced)
{
    QList<InstanceItem*> items;
    for (InstanceItem* item : m_library->instances()) {
        if ((ids.isEmpty() || ids.contains(item->instanceId())) && dynamic_cast<MinecraftInstance*>(item->instance()))
            items.append(item);
    }
    // The instances played lately first: those are the ones somebody is about to open.
    std::stable_sort(items.begin(), items.end(), [](const InstanceItem* a, const InstanceItem* b) { return a->lastPlayed() > b->lastPlayed(); });
    for (const InstanceItem* item : std::as_const(items)) {
        if (!m_sweep.contains(item->instanceId()) && m_current != item->instanceId())
            m_sweep.append(item->instanceId());
    }
    m_forced = m_forced || forced;
    // A look across the library that nobody asked for says what it found once, at the end, rather
    // than redrawing the window instance by instance while somebody is doing something else.
    if (!forced && m_current.isEmpty() && !m_busy)
        m_quiet = true;
    bump();
    if (m_current.isEmpty() && !m_busy)
        nextInSweep();
}

void UpdatesBackend::nextInSweep()
{
    m_current.clear();
    if (m_sweep.isEmpty()) {
        m_forced = false;
        m_sweptAt = now();
        m_loud.clear();
        if (m_quiet) {
            m_quiet = false;
            const QSet<QString> told = std::exchange(m_untold, {});
            for (const QString& id : told) {
                if (InstanceItem* item = m_library->itemFor(id))
                    item->notifyChanged();
            }
        }
        bump();
        return;
    }
    const QString next = m_sweep.takeFirst();
    m_current = next;
    lookAt(next, m_forced);
}

void UpdatesBackend::lookAt(const QString& instanceId, bool forced)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    // An instance whose files a run is swapping is looked at once the run is over (it asks then).
    if (!item || !dynamic_cast<MinecraftInstance*>(item->instance()) || runFor(instanceId)) {
        if (Watch* skipped = m_watches.value(instanceId).get(); skipped && skipped->state == QLatin1String("checking")) {
            skipped->state = skipped->saved.checkedAt > 0 ? QStringLiteral("ready") : QString();
            bump();
        }
        QTimer::singleShot(0, this, &UpdatesBackend::nextInSweep);
        return;
    }
    Watch& watch = watchFor(instanceId);
    loadSaved(watch, instanceId);
    loadChoices(watch, instanceId);
    watch.state = QStringLiteral("checking");
    bump();
    const QList<::Updates::Place> places = placesOf(item);
    m_busy = true;
    auto* watcher = new QFutureWatcher<::Updates::Scanned>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, instanceId, forced] {
        const ::Updates::Scanned scan = watcher->result();
        watcher->deleteLater();
        m_busy = false;
        scanned(instanceId, scan, forced);
    });
    watcher->setFuture(QtConcurrent::run([places] { return ::Updates::scanPlaces(places); }));
}

void UpdatesBackend::scanned(const QString& instanceId, const ::Updates::Scanned& scan, bool forced)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item) {
        nextInSweep();
        return;
    }
    Watch& watch = watchFor(instanceId);
    watch.haves = scan.haves;
    watch.untracked = scan.untracked;
    watch.scanned = true;

    auto sweep = std::make_shared<Sweep>();
    sweep->instanceId = instanceId;
    sweep->forced = forced;
    sweep->target = targetOf(item);
    sweep->channels = ::Updates::channelsFrom(APPLICATION->settings()->get("ModUpdateReleaseTypes").toString());
    sweep->haves = scan.haves;
    sweep->fingerprint = ::Updates::fingerprint(scan.haves, sweep->target, sweep->channels);

    // The same files on the same game: the last answer still stands while it is fresh.
    if (!forced && watch.saved.fingerprint == sweep->fingerprint && ::Updates::stillFresh(watch.saved.checkedAt, now(), everyHours(), lookOnStart() ? m_since : 0)) {
        watch.state = QStringLiteral("ready");
        watch.cached = true;
        watch.problem.clear();
        publish(instanceId);
        // The answer was kept from before; what the libraries in it are called is not in it.
        nameUnknown(instanceId);
        checkPack(instanceId);
        QTimer::singleShot(0, this, &UpdatesBackend::nextInSweep);
        return;
    }
    if (scan.haves.isEmpty() || sweep->target.mcVersion.isEmpty()) {
        watch.saved = { sweep->fingerprint, now(), {} };
        watch.state = QStringLiteral("ready");
        watch.cached = false;
        watch.problem.clear();
        publish(instanceId);
        checkPack(instanceId);
        QTimer::singleShot(0, this, &UpdatesBackend::nextInSweep);
        return;
    }
    // A script's look with no stand-in says so rather than go out; what was found before still shows.
    if (keptFromSites()) {
#ifdef LAUNCHER_UI_DRIVER
        // A run for pictures (run-ui-script.ps1 on a real-looking library) shows the ordinary day: looked, nothing new.
        if (!qEnvironmentVariableIsEmpty("PORTAL_LAB_PICTURES")) {
            watch.saved = { sweep->fingerprint, now(), {} };
            watch.state = QStringLiteral("ready");
            watch.cached = false;
            watch.problem.clear();
            publish(instanceId);
            QTimer::singleShot(0, this, &UpdatesBackend::nextInSweep);
            return;
        }
#endif
        watch.state = QStringLiteral("failed");
        watch.problem = QStringLiteral("scripted");
        watch.problemSite.clear();
        watch.retryAt = 0;
        publish(instanceId);
        QTimer::singleShot(0, this, &UpdatesBackend::nextInSweep);
        return;
    }
    // A site that said to wait is not asked again before it is time, however often a look comes round.
    bool needsModrinth = false;
    bool needsFlame = false;
    for (const ::Updates::Have& have : scan.haves)
        (Discovery::sourceOfKey(have.key) == QLatin1String("curseforge") ? needsFlame : needsModrinth) = true;
    const qint64 at = now();
    const ::Updates::Backoff* waiting = needsModrinth && m_modrinth.waiting(at) ? &m_modrinth : needsFlame && m_curseforge.waiting(at) ? &m_curseforge : nullptr;
    // Somebody pressing "Check now" after the network came back is answered at once; a site that
    // asked for a pause still gets its pause.
    if (waiting && forced && waiting->problem() != QLatin1String("rateLimited"))
        waiting = nullptr;
    if (waiting) {
        watch.state = QStringLiteral("waiting");
        watch.problem = waiting->problem();
        watch.problemSite = waiting == &m_modrinth ? QStringLiteral("modrinth") : QStringLiteral("curseforge");
        watch.retryAt = waiting->until();
        publish(instanceId);
        QTimer::singleShot(0, this, &UpdatesBackend::nextInSweep);
        // Once the wait is over, this instance is looked at again.
        QTimer::singleShot(static_cast<int>(std::min<qint64>(waiting->until() - at + 500, 60LL * 60 * 1000)), this, [this, instanceId] {
            const Watch* watch = watchOf(instanceId);
            if (watch && watch->state == QLatin1String("waiting"))
                startSweep({ instanceId }, false);
        });
        return;
    }
    ask(sweep);
}

void UpdatesBackend::ask(const std::shared_ptr<Sweep>& sweep)
{
    const QList<::Updates::Ask> modrinth = ::Updates::modrinthAsks(sweep->haves, sweep->target, sweep->channels);
    const QList<::Updates::Ask> flame = ::Updates::flameModAsks(sweep->haves);
    QHash<QString, const ::Updates::Have*> byHash;
    for (const ::Updates::Have& have : sweep->haves) {
        if (!have.hash.isEmpty())
            byHash.insert(have.hash, &have);
    }
    sweep->pending = static_cast<int>(modrinth.size() + flame.size());
    if (sweep->pending == 0) {
        settled(sweep);
        return;
    }
    for (const ::Updates::Ask& ask : modrinth) {
        const bool current = ask.kind == QLatin1String("current");
        Discovery::fetchPost(this, apiUrl(Discovery::modrinthBase() + ask.path), ask.body, [this, sweep, current](const Discovery::Reply& reply) {
            if (sweep->failed)
                return;
            if (!reply.ok) {
                failed(sweep, QStringLiteral("modrinth"), reply.problem, reply.retryAfter);
                return;
            }
            const QHash<QString, ::Updates::Build> found = ::Updates::parseModrinthByHash(reply.body);
            for (const ::Updates::Have& have : sweep->haves) {
                const auto build = found.constFind(have.hash);
                if (build == found.constEnd())
                    continue;
                (current ? sweep->current : sweep->newest).insert(have.key, build.value());
            }
            if (--sweep->pending == 0)
                settled(sweep);
        });
    }
    for (const ::Updates::Ask& ask : flame) {
        Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + ask.path), ask.body, [this, sweep](const Discovery::Reply& reply) {
            if (sweep->failed)
                return;
            if (!reply.ok) {
                failed(sweep, QStringLiteral("curseforge"), reply.problem, reply.retryAfter);
                return;
            }
            const QHash<QString, QString> newest = ::Updates::flameNewest(reply.body, sweep->target, sweep->channels);
            QStringList files;
            for (auto it = newest.constBegin(); it != newest.constEnd(); ++it) {
                sweep->flameNewest.insert(it.key(), it.value());
                files.append(it.value());
            }
            for (const ::Updates::Have& have : sweep->haves) {
                if (newest.contains(have.key))
                    files.append(have.versionId);
            }
            // The files themselves, installed and newest, say what each needs, how big it is and where it is.
            const QList<::Updates::Ask> asks = ::Updates::flameFileAsks(files);
            sweep->pending += static_cast<int>(asks.size());
            for (const ::Updates::Ask& filesAsk : asks) {
                Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + filesAsk.path), filesAsk.body, [this, sweep](const Discovery::Reply& reply) {
                    if (sweep->failed)
                        return;
                    if (!reply.ok) {
                        failed(sweep, QStringLiteral("curseforge"), reply.problem, reply.retryAfter);
                        return;
                    }
                    for (const ::Updates::Build& build : ::Updates::parseFlameFiles(reply.body)) {
                        for (const ::Updates::Have& have : sweep->haves) {
                            if (have.key != build.key)
                                continue;
                            if (build.id == have.versionId)
                                sweep->current.insert(have.key, build);
                            if (build.id == sweep->flameNewest.value(have.key))
                                sweep->newest.insert(have.key, build);
                        }
                    }
                    if (--sweep->pending == 0)
                        settled(sweep);
                });
            }
            if (--sweep->pending == 0)
                settled(sweep);
        });
    }
}

void UpdatesBackend::failed(const std::shared_ptr<Sweep>& sweep, const QString& site, const QString& problem, int retryAfter)
{
    sweep->failed = true;
    sweep->site = site;
    sweep->problem = problem.isEmpty() ? QStringLiteral("failed") : problem;
    sweep->retryAfter = retryAfter;
    ::Updates::Backoff& backoff = site == QLatin1String("curseforge") ? m_curseforge : m_modrinth;
    backoff.failed(sweep->problem, retryAfter, now());
    // No network means neither site is there.
    if (sweep->problem == QLatin1String("offline"))
        (site == QLatin1String("curseforge") ? m_modrinth : m_curseforge).failed(sweep->problem, 0, now());
    settled(sweep);
}

void UpdatesBackend::settled(const std::shared_ptr<Sweep>& sweep)
{
    const QString instanceId = sweep->instanceId;
    Watch& watch = watchFor(instanceId);
    if (sweep->failed) {
        // What was found before still shows, marked as from earlier; the page says why it is not newer.
        watch.state = QStringLiteral("failed");
        watch.problem = sweep->problem;
        watch.problemSite = sweep->site;
        const ::Updates::Backoff& backoff = sweep->site == QLatin1String("curseforge") ? m_curseforge : m_modrinth;
        watch.retryAt = backoff.until();
        publish(instanceId);
        // Nothing more is asked of anyone while there is no network or a site wants a pause.
        if (sweep->problem == QLatin1String("offline") || sweep->problem == QLatin1String("rateLimited")) {
            for (const QString& id : std::as_const(m_sweep)) {
                Watch& other = watchFor(id);
                other.state = QStringLiteral("waiting");
                other.problem = sweep->problem;
                other.problemSite = sweep->site;
                other.retryAt = watch.retryAt;
            }
            m_sweep.clear();
            const qint64 wait = std::max<qint64>(1000, watch.retryAt - now() + 500);
            QTimer::singleShot(static_cast<int>(std::min<qint64>(wait, 60LL * 60 * 1000)), this, [this] {
                QStringList again;
                for (auto it = m_watches.constBegin(); it != m_watches.constEnd(); ++it) {
                    if (it.value()->state == QLatin1String("waiting") || it.value()->state == QLatin1String("failed"))
                        again.append(it.key());
                }
                if (!again.isEmpty())
                    startSweep(again, false);
            });
        }
        QTimer::singleShot(300, this, &UpdatesBackend::nextInSweep);
        return;
    }
    if (sweep->site.isEmpty()) {
        m_modrinth.succeeded();
        m_curseforge.succeeded();
    }
    ::Updates::Saved saved;
    saved.fingerprint = sweep->fingerprint;
    saved.checkedAt = now();
    saved.found = ::Updates::settle(sweep->haves, sweep->current, sweep->newest, sweep->channels, sweep->target);
    watch.saved = saved;
    watch.state = QStringLiteral("ready");
    watch.cached = false;
    watch.problem.clear();
    watch.retryAt = 0;
    watch.changelogs.clear();
    const QString file = savedFile(instanceId);
    if (!file.isEmpty() && QDir().mkpath(QFileInfo(file).absolutePath())) {
        QSaveFile out(file);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(::Updates::writeSaved(saved));
            out.commit();
        }
    }
    nameUnknown(instanceId);
    publish(instanceId);
    checkPack(instanceId);
    // A short breath between instances: the sites are shared by everybody.
    QTimer::singleShot(300, this, &UpdatesBackend::nextInSweep);
}

// The libraries a newer version would bring in are named before anyone reads about them.
void UpdatesBackend::nameUnknown(const QString& instanceId)
{
    const Watch& watch = watchFor(instanceId);
    QSet<QString> have;
    for (const ::Updates::Have& h : watch.haves)
        have.insert(h.key);
    const InstanceItem* item = m_library->itemFor(instanceId);
    const QString loader = item ? targetOf(item).loader : QString();
    QStringList missing;
    for (const ::Updates::Offer& offer : watch.saved.found.offers) {
        for (const QString& one : offer.to.requiredKeys(loader)) {
            const QString key = ::Updates::needOn(one, loader, have);
            if (!have.contains(key) && !missing.contains(key))
                missing.append(key);
        }
    }
    nameKeys(missing, [] {});
}

void UpdatesBackend::nameKeys(const QStringList& keys, const std::function<void()>& then)
{
    QStringList modrinth;
    QJsonArray flame;
    for (const QString& key : keys) {
        if (m_titles.contains(key))
            continue;
        if (Discovery::sourceOfKey(key) == QLatin1String("curseforge"))
            flame.append(Discovery::rawIdOfKey(key).toLongLong());
        else
            modrinth.append(key);
    }
    if ((modrinth.isEmpty() && flame.isEmpty()) || keptFromSites()) {
        then();
        return;
    }
    const auto open = std::make_shared<int>((modrinth.isEmpty() ? 0 : 1) + (flame.isEmpty() ? 0 : 1));
    if (!modrinth.isEmpty()) {
        const QString list = QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(modrinth)).toJson(QJsonDocument::Compact))));
        Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + list), [this, open, then](const Discovery::Reply& reply) {
            if (reply.ok) {
                for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                    const QJsonObject project = value.toObject();
                    m_titles.insert(project.value(QStringLiteral("id")).toString(), project.value(QStringLiteral("title")).toString());
                    m_slugs.insert(project.value(QStringLiteral("id")).toString(), project.value(QStringLiteral("slug")).toString());
                }
                bump();
            }
            if (--*open == 0)
                then();
        });
    }
    if (!flame.isEmpty()) {
        const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("modIds"), flame } }).toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), body, [this, open, then](const Discovery::Reply& reply) {
            if (reply.ok) {
                for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toArray()) {
                    const QJsonObject mod = value.toObject();
                    const QString key = Discovery::projectKey(QStringLiteral("curseforge"), QString::number(mod.value(QStringLiteral("id")).toInteger()));
                    m_titles.insert(key, mod.value(QStringLiteral("name")).toString());
                    m_slugs.insert(key, mod.value(QStringLiteral("slug")).toString());
                }
                bump();
            }
            if (--*open == 0)
                then();
        });
    }
}

// The pack an instance was made from is looked at in the same round as its mods.
void UpdatesBackend::checkPack(const QString& instanceId)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    BaseInstance* instance = item ? item->instance() : nullptr;
    if (!instance || !instance->isManagedPack() || instance->getManagedPackID().isEmpty())
        return;
    if (!APPLICATION->settings()->get("CheckPackUpdates").toBool() || keptFromSites())
        return;
    const QString type = instance->getManagedPackType();
    const bool github = type == GitHubPacks::kType;
    if (type != QLatin1String("modrinth") && type != QLatin1String("flame") && !github)
        return;
    const bool flame = type == QLatin1String("flame");
    if (!github && (flame ? m_curseforge : m_modrinth).waiting(now()))
        return;
    const QString url = flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/%1/files?pageSize=50").arg(instance->getManagedPackID())
                              : Discovery::modrinthBase() + QStringLiteral("/project/%1/version?include_changelog=false").arg(instance->getManagedPackID());
    QPointer<InstanceItem> guard(item);
    const auto answered = [this, guard, flame, github, type](const Discovery::Reply& reply) {
        if (!guard || !guard->instance() || !reply.ok)
            return;
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        const QJsonArray list = github ? QJsonArray() : flame ? document.object().value(QStringLiteral("data")).toArray() : document.array();
        QVector<ModPlatform::IndexedVersion> versions;
        for (const QJsonValue& value : list) {
            const Discovery::ParsedVersion parsed = flame ? Discovery::curseforgeVersion(value.toObject()) : Discovery::modrinthVersion(value.toObject());
            if (parsed.indexed.fileId.isValid())
                versions.append(parsed.indexed);
        }
        BaseInstance* instance = guard->instance();
        if (github) {
            for (const Discovery::ParsedVersion& parsed : GitHubPacks::readReleases(reply.body, instance->getManagedPackID()).packs)
                versions.append(parsed.indexed);
        }
        // One that came from another launcher may only know its version's id. The site has just said what it is called.
        if (instance->getManagedPackVersionName().isEmpty()) {
            for (const ModPlatform::IndexedVersion& version : std::as_const(versions)) {
                if (version.fileId.toString() == instance->getManagedPackVersionID() && !version.version.isEmpty()) {
                    instance->setManagedPack(type, instance->getManagedPackID(), instance->getManagedPackName(), instance->getManagedPackVersionID(), version.version);
                    guard->notifyChanged();
                }
            }
        }
        const auto newer = PackUpdateChecker::findNewerVersion(instance, type, versions);
        const bool was = instance->hasUpdateAvailable();
        const QString before = instance->updateAvailableVersion();
        instance->setUpdateAvailableVersion(newer ? newer->version : QString());
        instance->setUpdateAvailable(newer.has_value());
        if (was != instance->hasUpdateAvailable() || before != instance->updateAvailableVersion())
            publish(guard->instanceId());
    };
    // In the round of every day a few hours old will do there; somebody who asks gets what is there now.
    if (github)
        GitHubPacks::askReleases(this, instance->getManagedPackID(), m_loud.contains(instanceId) ? GitHubPacks::Ask::Now : GitHubPacks::Ask::Seldom, answered);
    else
        Discovery::fetch(this, apiUrl(url), answered);
}

void UpdatesBackend::publish(const QString& instanceId)
{
    if (m_quiet && !m_loud.contains(instanceId)) {
        m_untold.insert(instanceId);
        return;
    }
    if (InstanceItem* item = m_library->itemFor(instanceId))
        item->notifyChanged();
    bump();
}

void UpdatesBackend::bump()
{
    if (m_quiet && m_loud.isEmpty())
        return;
    if (!m_bumpTimer.isActive())
        m_bumpTimer.start();
}

// After files changed here (an install, a run, an undo): what is offered follows the folder, without asking the sites.
void UpdatesBackend::refreshLocal(const QString& instanceId, const std::function<void()>& then)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item)
        return;
    const QList<::Updates::Place> places = placesOf(item);
    auto* watcher = new QFutureWatcher<::Updates::Scanned>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, instanceId, then] {
        const ::Updates::Scanned scan = watcher->result();
        watcher->deleteLater();
        Watch& watch = watchFor(instanceId);
        loadSaved(watch, instanceId);
        watch.haves = scan.haves;
        watch.untracked = scan.untracked;
        watch.scanned = true;
        QHash<QString, const ::Updates::Have*> now;
        for (const ::Updates::Have& have : watch.haves)
            now.insert(have.key, &have);
        for (auto it = watch.saved.found.offers.begin(); it != watch.saved.found.offers.end();) {
            const ::Updates::Have* have = now.value(it.key());
            // No longer the version the offer was made against: that offer is over. One that is gone may be put back.
            if (have && have->versionId != it->have.versionId) {
                it = watch.saved.found.offers.erase(it);
                continue;
            }
            if (have)
                it->have = *have;
            ++it;
        }
        const InstanceItem* item = m_library->itemFor(instanceId);
        const QStringList channels = ::Updates::channelsFrom(APPLICATION->settings()->get("ModUpdateReleaseTypes").toString());
        watch.saved.fingerprint = ::Updates::fingerprint(watch.haves, targetOf(item), channels);
        const QString file = savedFile(instanceId);
        if (!file.isEmpty() && QDir().mkpath(QFileInfo(file).absolutePath())) {
            QSaveFile out(file);
            if (out.open(QIODevice::WriteOnly)) {
                out.write(::Updates::writeSaved(watch.saved));
                out.commit();
            }
        }
        publish(instanceId);
        if (then)
            then();
    });
    watcher->setFuture(QtConcurrent::run([places] { return ::Updates::scanPlaces(places); }));
}

// The answer of the last look stays as it is, fingerprint and all: a mod that is put back finds its offer again, and
// one that is new in the folder is asked about by the next look.
void UpdatesBackend::filesChanged(const QString& instanceId)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const Watch* watch = watchOf(instanceId);
    // Never read yet, or a run is swapping files: the look, or the end of the run, reads them.
    if (!item || !watch || !watch->scanned || runFor(instanceId))
        return;
    const QList<::Updates::Place> places = placesOf(item);
    auto* watcher = new QFutureWatcher<::Updates::Scanned>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, instanceId] {
        const ::Updates::Scanned scan = watcher->result();
        watcher->deleteLater();
        Watch& now = watchFor(instanceId);
        now.haves = scan.haves;
        now.untracked = scan.untracked;
        publish(instanceId);
    });
    watcher->setFuture(QtConcurrent::run([places] { return ::Updates::scanPlaces(places); }));
}

// ---- choices ----

void UpdatesBackend::hold(const QString& instanceId, const QString& key, const QString& reason)
{
    Watch& watch = watchFor(instanceId);
    const QString pin = ::Updates::pinKey(key);
    QString version;
    for (const ::Updates::Have& have : watch.haves) {
        if (have.key == key)
            version = have.versionNumber;
    }
    if (pin.isEmpty())
        return;
    watch.pins.load();
    watch.pins.pin(pin, version);
    watch.pins.save();
    if (reason.trimmed().isEmpty())
        watch.choices.reasons.remove(pin);
    else
        watch.choices.reasons.insert(pin, { reason.trimmed(), now() });
    saveChoices(instanceId);
    publish(instanceId);
    emit choicesChanged(instanceId);
}

void UpdatesBackend::release(const QString& instanceId, const QString& key)
{
    Watch& watch = watchFor(instanceId);
    const QString pin = ::Updates::pinKey(key);
    watch.pins.load();
    watch.pins.unpin(pin);
    watch.pins.save();
    watch.choices.reasons.remove(pin);
    saveChoices(instanceId);
    publish(instanceId);
    emit choicesChanged(instanceId);
}

void UpdatesBackend::skip(const QString& instanceId, const QString& key)
{
    Watch& watch = watchFor(instanceId);
    const auto found = watch.saved.found.offers.constFind(key);
    if (found == watch.saved.found.offers.constEnd())
        return;
    watch.choices.skips.insert(::Updates::pinKey(key), found->to.id);
    saveChoices(instanceId);
    publish(instanceId);
    emit choicesChanged(instanceId);
}

void UpdatesBackend::wentBack(const QString& instanceId, const QList<::Updates::WentOut>& out)
{
    const CrashBook::Entry* crash = CrashBook::newest(CrashWatch::get()->book(instanceId));
    if (out.isEmpty() || !crash || crash->solved || crash->dismissed)
        return;
    Watch& watch = watchFor(instanceId);
    if (::Updates::leaveOutAfterCrash(watch.choices, out, crash->modFile, static_cast<qint64>(crash->when)) == 0)
        return;
    saveChoices(instanceId);
    publish(instanceId);
    emit choicesChanged(instanceId);
}

void UpdatesBackend::unskip(const QString& instanceId, const QString& key)
{
    Watch& watch = watchFor(instanceId);
    if (watch.choices.skips.remove(::Updates::pinKey(key)) == 0)
        return;
    // Trying it again is a clean start for it.
    watch.choices.crashes.remove(::Updates::pinKey(key));
    saveChoices(instanceId);
    publish(instanceId);
    emit choicesChanged(instanceId);
}

// ---- runs ----

QObject* UpdatesBackend::runFor(const QString& instanceId) const
{
    for (const QPointer<UpdateRun>& run : m_runs) {
        if (run && run->instanceId() == instanceId && !run->ended() && run->job())
            return run->job();
    }
    return nullptr;
}

QObject* UpdatesBackend::lastRun(const QString& instanceId) const
{
    for (qsizetype i = m_runs.size() - 1; i >= 0; i--) {
        const QPointer<UpdateRun>& run = m_runs.at(i);
        if (run && run->instanceId() == instanceId && run->job())
            return run->job();
    }
    return nullptr;
}

UpdateRun* UpdatesBackend::runOf(QObject* job) const
{
    for (const QPointer<UpdateRun>& run : m_runs) {
        if (run && run->job() == job)
            return run;
    }
    return nullptr;
}

namespace {

// What takes the update: the file that is there, the one that comes, and where.
::Updates::SwapStep stepFor(const MinecraftInstance* instance, const ::Updates::Offer& offer)
{
    const QString type = offer.have.type;
    const QString folder = type == QLatin1String("resourcepack") ? instance->resourcePacksDir() : type == QLatin1String("shader") ? instance->shaderPacksDir() : instance->modsRoot();
    ::Updates::SwapStep step;
    step.key = offer.have.key;
    step.title = offer.have.title.isEmpty() ? offer.to.fileName : offer.have.title;
    step.folder = folder;
    step.indexDir = QDir(step.folder).filePath(QStringLiteral(".index"));
    step.oldName = offer.have.fileName + (offer.have.disabled ? QStringLiteral(".disabled") : QString());
    step.newName = offer.to.fileName + (offer.have.disabled ? QStringLiteral(".disabled") : QString());
    const ::Updates::Told said = ::Updates::told(offer);
    step.fromVersion = said.from;
    step.toVersion = said.to;
    step.install = { { "site", offer.to.site },
                     { "raw", offer.to.raw },
                     { "type", offer.have.type },
                     { "slug", offer.have.slug },
                     { "name", offer.have.title },
                     { "addonId", Discovery::rawIdOfKey(offer.have.key) },
                     { "origin", offer.have.origin } };
    return step;
}

}  // namespace

std::optional<::Updates::SwapStep> UpdatesBackend::stepForFile(const QString& instanceId, const QString& fileName) const
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const auto* instance = item ? dynamic_cast<const MinecraftInstance*>(item->instance()) : nullptr;
    const Watch* watch = watchOf(instanceId);
    if (!instance || !watch || fileName.isEmpty())
        return {};
    const QHash<QString, ::Updates::Offer> here = offersOf(*watch);
    // Not one that is pinned, skipped or set by the pack.
    for (const QString& key : countedKeys(instanceId)) {
        const auto found = here.constFind(key);
        if (found != here.constEnd() && found->have.fileName == fileName && !found->have.disabled)
            return stepFor(instance, *found);
    }
    return {};
}

QObject* UpdatesBackend::start(const QString& instanceId, const QStringList& keys)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
    if (!instance)
        return nullptr;
    if (QObject* running = runFor(instanceId)) {
        // One run per instance at a time, so two never swap the same folder; the rest waits for this one.
        m_app->toast(QStringLiteral("info"), tr("%1 is already updating").arg(item->name()), tr("You can install the other updates when this is done."));
        return running;
    }
    Watch& watch = watchFor(instanceId);
    const QStringList chosen = keys.isEmpty() ? countedKeys(instanceId) : keys;
    const QHash<QString, ::Updates::Offer> here = offersOf(watch);
    QList<const ::Updates::Offer*> offers;
    for (const QString& key : chosen) {
        const auto found = here.constFind(key);
        if (found != here.constEnd())
            offers.append(&found.value());
    }
    if (offers.isEmpty())
        return nullptr;

    ::Updates::Journal journal;
    journal.id = QStringLiteral("run-%1-%2").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))).arg(QRandomGenerator::global()->bounded(1000, 9999));
    journal.dir = QDir(runsDir(instanceId)).filePath(journal.id);
    journal.instanceId = instanceId;
    journal.started = now();
    for (const ::Updates::Offer* offer : std::as_const(offers))
        journal.steps.append(stepFor(instance, *offer));
    return enqueue(instanceId, journal, true);
}

bool UpdatesBackend::scriptedWithoutStandIn()
{
    return keptFromSites();
}

void UpdatesBackend::versionsOf(const QString& instanceId, const QString& key, const QString& type, const QString& installedId,
                                const std::function<void(bool ok, const QList<::Updates::Build>& builds)>& done)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || key.isEmpty() || keptFromSites()) {
        done(false, {});
        return;
    }
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const QString raw = Discovery::rawIdOfKey(key);
    const Discovery::Target target = targetOf(item);
    const QStringList loaders = type == QLatin1String("mod") ? ::Updates::loadersThatRun(target.loader, target.mcVersion) : QStringList();
    QList<QUrl> urls;
    if (flame) {
        // It gives out its newest fifty and no more. Those can all be for other games, so the ones for this game are
        // asked for on their own.
        urls.append(Discovery::curseforgeFilesUrl(Discovery::curseforgeBase(), raw, { QString(), loaders }));
        if (!target.mcVersion.isEmpty())
            urls.append(Discovery::curseforgeFilesUrl(Discovery::curseforgeBase(), raw, { target.mcVersion, loaders }));
    } else {
        QString url = Discovery::modrinthBase() + QStringLiteral("/project/%1/version").arg(raw);
        if (!loaders.isEmpty())
            url += QStringLiteral("?loaders=") +
                   QString::fromLatin1(QUrl::toPercentEncoding(QStringLiteral("[\"%1\"]").arg(loaders.join(QStringLiteral("\",\"")))));
        urls.append(apiUrl(url));
    }

    struct Answers {
        qsizetype open = 0;
        bool ok = true;
        QHash<QString, ::Updates::Build> builds;
    };
    const auto answers = std::make_shared<Answers>();
    answers->open = urls.size();
    const auto finish = [answers, target, installedId, done] { done(answers->ok, ::Updates::versionsToShow(answers->builds.values(), target.mcVersion, installedId)); };
    const auto buildFrom = [flame](const QJsonObject& one) { return flame ? ::Updates::flameBuild(one) : ::Updates::modrinthBuild(one); };
    const auto taken = [this, answers, flame, raw, loaders, installedId, buildFrom, finish](const Discovery::Reply& reply) {
        answers->ok = answers->ok && reply.ok;
        const QJsonDocument document = QJsonDocument::fromJson(reply.ok ? reply.body : QByteArray());
        const QJsonArray list = flame ? document.object().value(QStringLiteral("data")).toArray() : document.array();
        for (const QJsonValue& value : list) {
            const ::Updates::Build build = buildFrom(value.toObject());
            const bool runs = loaders.isEmpty() || build.loaders.isEmpty() ||
                              std::any_of(loaders.cbegin(), loaders.cend(), [&build](const QString& loader) { return build.loaders.contains(loader); });
            if (build.valid() && !build.fileName.isEmpty() && (build.id == installedId || (runs && build.listed())))
                answers->builds.insert(build.id, build);
        }
        if (--answers->open > 0)
            return;
        if (!answers->ok || installedId.isEmpty() || answers->builds.contains(installedId)) {
            finish();
            return;
        }
        // The one that is there is older than all of these, or for another loader.
        const QString id = QString::fromLatin1(QUrl::toPercentEncoding(installedId));
        const QString url = flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/") + raw + QStringLiteral("/files/") + id : Discovery::modrinthBase() + QStringLiteral("/version/") + id;
        Discovery::fetch(this, apiUrl(url), [answers, flame, buildFrom, finish](const Discovery::Reply& there) {
            const QJsonObject body = QJsonDocument::fromJson(there.ok ? there.body : QByteArray()).object();
            const ::Updates::Build build = buildFrom(flame ? body.value(QStringLiteral("data")).toObject() : body);
            if (build.valid() && !build.fileName.isEmpty())
                answers->builds.insert(build.id, build);
            finish();
        });
    };
    for (const QUrl& url : std::as_const(urls))
        Discovery::fetch(this, url, taken);
}

void UpdatesBackend::changeTo(const QString& instanceId, const HandPick& pick, std::function<void(bool ok, const QString& why)> done)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    auto refuse = [this, pick, done](const QString& why) {
        m_app->toast(QStringLiteral("error"), tr("Could not change %1").arg(pick.title), why);
        done(false, why);
    };
    if (!item || pick.key.isEmpty() || !pick.build.valid() || pick.build.fileName.isEmpty())
        return refuse(tr("This file isn't linked to a site, so Portal can't get another version."));
    if (runFor(instanceId))
        return refuse(tr("%1 is already updating. Pick the version again when that's done.").arg(item->name()));
    if (keptFromSites())
        return refuse(problemText(QStringLiteral("scripted"), QString()));

    ::Updates::Journal journal;
    journal.id = QStringLiteral("run-%1-%2").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))).arg(QRandomGenerator::global()->bounded(1000, 9999));
    journal.dir = QDir(runsDir(instanceId)).filePath(journal.id);
    journal.instanceId = instanceId;
    journal.started = now();
    // The new file is fetched, checked and indexed the way an update's is, from the build the list showed.
    ::Updates::SwapStep step;
    step.key = pick.key;
    step.title = pick.title.isEmpty() ? pick.build.fileName : pick.title;
    step.folder = pick.folder;
    step.indexDir = pick.indexDir;
    step.oldName = pick.fileName + (pick.disabled ? QStringLiteral(".disabled") : QString());
    step.newName = pick.build.fileName + (pick.disabled ? QStringLiteral(".disabled") : QString());
    const ::Updates::Told said = ::Updates::tellApart(pick.fromVersion, ::Updates::shownName(pick.build), pick.title, pick.build.gameVersions + QStringList{ targetOf(item).mcVersion });
    step.fromVersion = said.from;
    step.toVersion = said.to;
    step.install = { { "site", pick.build.site },
                     { "raw", pick.build.raw },
                     { "type", pick.type },
                     { "slug", pick.slug },
                     { "name", pick.title },
                     { "addonId", Discovery::rawIdOfKey(pick.key) },
                     { "origin", pick.origin },
                     { "picked", true } };
    // The new version is held where it was put; undoing the run gives back the hold there was before.
    Watch& watch = watchFor(instanceId);
    watch.pins.load();
    if (const QString pin = ::Updates::pinKey(pick.key); watch.pins.isPinned(pin))
        step.install.insert(QStringLiteral("pinBefore"), watch.pins.versionOf(pin));
    journal.steps.append(step);
    if (!enqueue(instanceId, journal, false) || m_runs.isEmpty())
        return refuse(tr("It could not be added to the install queue."));

    QPointer<UpdateRun> run(m_runs.constLast());
    auto told = std::make_shared<bool>(false);
    connect(run, &UpdateRun::finished, this, [this, run, told, done, instanceId, pick] {
        if (!run)
            return;
        *told = true;
        const bool ok = !run->journal().steps.isEmpty() && run->journal().steps.constFirst().finished();
        if (ok)
            setPin(instanceId, pick.key, true, pick.build.number);
        done(ok, ok || !run->job() ? QString() : run->job()->error());
    });
    // Let go of from the queue before it ended: the file stayed as it was.
    connect(run, &QObject::destroyed, this, [told, done] {
        if (!*told)
            done(false, QString());
    });
}

void UpdatesBackend::bringAlong(const QString& instanceId, const QJsonArray& taken, std::function<void(int left)> done)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
    if (!instance || runFor(instanceId) || keptFromSites()) {
        done(-1);
        return;
    }
    ::Updates::Journal journal;
    journal.id = QStringLiteral("run-%1-%2").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))).arg(QRandomGenerator::global()->bounded(1000, 9999));
    journal.dir = QDir(runsDir(instanceId)).filePath(journal.id);
    journal.instanceId = instanceId;
    journal.started = now();
    Watch& watch = watchFor(instanceId);
    watch.pins.load();
    QHash<QString, QString> held;  // key -> the number it is held at from now on
    const QDir mods(instance->modsRoot());
    for (const QJsonValue& value : taken) {
        const QJsonObject one = value.toObject();
        const QString old = one.value(QStringLiteral("old")).toString();
        const QString file = one.value(QStringLiteral("file")).toString();
        // Not there any more, or there already: nothing to bring.
        if (file.isEmpty() || (!old.isEmpty() && !QFileInfo::exists(mods.filePath(old))) || (old != file && QFileInfo::exists(mods.filePath(file))))
            continue;
        ::Updates::SwapStep step;
        step.key = one.value(QStringLiteral("key")).toString();
        step.title = one.value(QStringLiteral("title")).toString();
        step.folder = mods.path();
        step.indexDir = mods.filePath(QStringLiteral(".index"));
        step.oldName = old;
        step.newName = file;
        const ::Updates::Told said = ::Updates::tellApart(one.value(QStringLiteral("from")).toString(), one.value(QStringLiteral("to")).toString(), step.title, { targetOf(item).mcVersion });
        step.fromVersion = said.from;
        step.toVersion = said.to;
        step.install = { { "site", one.value(QStringLiteral("site")) },
                         { "raw", one.value(QStringLiteral("raw")) },
                         { "type", QStringLiteral("mod") },
                         { "slug", one.value(QStringLiteral("slug")) },
                         { "name", step.title },
                         { "addonId", Discovery::rawIdOfKey(step.key) },
                         { "origin", one.value(QStringLiteral("origin")) } };
        if (const QString pin = ::Updates::pinKey(step.key); watch.pins.isPinned(pin)) {
            step.install.insert(QStringLiteral("pinBefore"), watch.pins.versionOf(pin));
            held.insert(step.key, one.value(QStringLiteral("to")).toString());
        }
        journal.steps.append(step);
    }
    if (journal.steps.isEmpty()) {
        done(0);
        return;
    }
    if (!enqueue(instanceId, journal, false) || m_runs.isEmpty()) {
        done(-1);
        return;
    }
    QPointer<UpdateRun> run(m_runs.constLast());
    auto told = std::make_shared<bool>(false);
    connect(run, &UpdateRun::finished, this, [this, run, told, done, instanceId, held] {
        if (!run)
            return;
        *told = true;
        int left = 0;
        for (const ::Updates::SwapStep& step : run->journal().steps) {
            if (!step.finished())
                left++;
            else if (held.contains(step.key))
                setPin(instanceId, step.key, true, held.value(step.key));
        }
        done(left);
        // What was found for the old version says nothing about this one.
        check(instanceId);
    });
    connect(run, &QObject::destroyed, this, [told, done] {
        if (!*told)
            done(-1);
    });
}

void UpdatesBackend::setPin(const QString& instanceId, const QString& key, bool on, const QString& version)
{
    Watch& watch = watchFor(instanceId);
    const QString pin = ::Updates::pinKey(key);
    if (pin.isEmpty())
        return;
    watch.pins.load();
    if (on)
        watch.pins.pin(pin, version);
    else
        watch.pins.unpin(pin);
    watch.pins.save();
    saveLater(instanceId);
    publish(instanceId);
    emit choicesChanged(instanceId);
}

QObject* UpdatesBackend::enqueue(const QString& instanceId, const ::Updates::Journal& journal, bool resolveNeeds)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item)
        return nullptr;
    auto* run = new UpdateRun(this, instanceId, journal, this);
    m_runs.append(run);
    if (!m_labFail.isEmpty()) {
        run->injectFault(m_labFail, m_labFailAt);
        m_labFail.clear();
    }
    run->holdBeforeSwap(m_labHold);
    auto* window = qobject_cast<Window*>(parent());
    Discover* discover = Discover::ensure(m_library, m_app, parent());
    if (window && window->activity())
        window->activity()->watchDiscover(discover);

    const int count = static_cast<int>(journal.steps.size());
    const bool picked = count == 1 && journal.steps.constFirst().install.value(QStringLiteral("picked")).toBool();
    const QString title = picked       ? tr("%1 to %2").arg(journal.steps.constFirst().title, journal.steps.constFirst().toVersion)
                          : count == 1 ? journal.steps.constFirst().title
                                       : tr("%1 mods").arg(count);
    QPointer<UpdateRun> guard(run);
    const QString folder = discover->downloadsFolder();
    Discover::External hooks;
    hooks.start = [this, guard, resolveNeeds] {
        if (!guard)
            return;
        // Started from the event loop: the queue may be in the middle of something of its own.
        QMetaObject::invokeMethod(
            this,
            [this, guard, resolveNeeds] {
                if (!guard)
                    return;
                if (resolveNeeds)
                    prepare(guard, [guard] { guard->begin(); });
                else
                    guard->begin();
            },
            Qt::QueuedConnection);
    };
    hooks.cancel = [guard] {
        if (guard)
            guard->cancel();
    };
    hooks.retry = [guard] {
        if (guard)
            guard->retryFailed();
    };
    hooks.rescan = [guard, discover] {
        if (guard && discover)
            guard->offerDownloads(discover->downloadsFolder());
    };
    Q_UNUSED(folder)
    connect(run, &UpdateRun::finished, this, [this, guard] {
        if (guard)
            runFinished(guard);
    });
    DiscoverJob* job = discover->addExternal(QStringLiteral("updates:") + instanceId, QStringLiteral("modUpdate"), instanceId, title, std::move(hooks));
    run->setJob(job);
    connect(job, &QObject::destroyed, run, [this, guard] {
        // The job was taken off the queue (cancelled, cleared): the run goes with it.
        if (guard && guard->ended()) {
            m_runs.removeAll(guard);
            guard->deleteLater();
        }
        bump();
    });
    Watch& watch = watchFor(instanceId);
    if (watch.unfinished == journal.id) {
        watch.unfinished.clear();
        watch.unfinishedCount = 0;
    }
    publish(instanceId);
    return job;
}

// Sees to it that the instance has what the new versions need: a library that is not there comes along as a file of its
// own, one that is switched off is switched on, and what those need themselves is looked at the same way.
void UpdatesBackend::prepare(UpdateRun* run, const std::function<void()>& then)
{
    if (run->job())
        run->job()->setMissing({});
    if (keptFromSites()) {
        then();
        return;
    }
    const auto search = std::make_shared<Search>();
    search->then = then;
    // A run finished after a start can come before anybody looked at what the instance has.
    if (m_library->itemFor(run->instanceId()) && !watchFor(run->instanceId()).scanned) {
        const QPointer<UpdateRun> guard(run);
        refreshLocal(run->instanceId(), [this, guard, search] {
            if (guard && !guard->ended())
                lookForNeeds(guard, search);
        });
        return;
    }
    lookForNeeds(run, search);
}

// One round: what the steps of the run need, as far as they are known. What it finds can need more, so there is another
// round until nothing new comes up. Each project is asked about once.
void UpdatesBackend::lookForNeeds(UpdateRun* run, const std::shared_ptr<Search>& search)
{
    const InstanceItem* item = m_library->itemFor(run->instanceId());
    const auto* instance = item ? dynamic_cast<const MinecraftInstance*>(item->instance()) : nullptr;
    if (!instance) {
        search->then();
        return;
    }
    const Discovery::Target target = targetOf(item);
    const QDir mods(instance->modsRoot());
    const Watch& watch = watchFor(run->instanceId());
    QHash<QString, ::Updates::Have> haves;
    for (const ::Updates::Have& have : watch.haves)
        haves.insert(have.key, have);
    const QList<::Updates::SwapStep> steps = run->journal().steps;
    QHash<QString, bool> inRun;  // key -> whether there is a file for it
    for (const ::Updates::SwapStep& step : steps)
        inRun.insert(step.key, UpdateRun::hasFile(step));
    QStringList wanted;
    QHash<QString, QString> versions;  // key -> the build asked for by id
    QSet<QString> switched;
    for (const ::Updates::SwapStep& step : steps) {
        if (step.switchesOn())
            switched.insert(step.key);
    }
    bool more = false;  // something is switched on that was off when this round began, and what it needs is not known yet
    // Which of the projects that do for a need this run goes by: one that is on, one it has itself, one that is off,
    // and after those the first whose site was not asked yet.
    const auto pick = [&haves, &inRun, &search](const QStringList& either) {
        for (const QString& key : either) {
            if (const auto have = haves.constFind(key); have != haves.constEnd() && !have->disabled)
                return key;
        }
        for (const QString& key : either) {
            if (inRun.contains(key))
                return key;
        }
        for (const QString& key : either) {
            if (haves.contains(key))
                return key;
        }
        for (const QString& key : either) {
            if (!search->asked.contains(key))
                return key;
        }
        return either.constFirst();
    };
    for (const ::Updates::SwapStep& step : steps) {
        // A mod that is switched off itself does not need anything switched on.
        const bool off = step.newName.endsWith(QLatin1String(".disabled")) && !step.switchesOn();
        // What the version there now needs too, and does without since it is switched off, stays off.
        const ::Updates::Build current = haves.contains(step.key) ? watch.saved.found.current.value(step.key) : ::Updates::Build();
        const bool known = !step.woken() && current.id == haves.value(step.key).versionId;
        // One that is only switched on needs what it needed before.
        const ::Updates::Build build = step.woken() ? current : UpdateRun::buildOf(step);
        QStringList needs;
        for (const ::Updates::Build::Need& need : build.needs) {
            const QStringList either = ::Updates::needsOn(need.key, target.loader);
            const QString key = pick(either);
            if (need.kind != QLatin1String("required") || key.isEmpty() || key == step.key || needs.contains(key))
                continue;
            const auto have = haves.constFind(key);
            const bool there = have != haves.constEnd()
                               && (off || step.finished() || !have->disabled || have->type != QLatin1String("mod")
                                   || (known && ::Updates::needsOneOf(current, either)));
            if (inRun.contains(key)) {
                needs.append(key);
                if (have != haves.constEnd() && !there && bringsNeeds() && !switched.contains(key)) {
                    run->switchOn(key);
                    switched.insert(key);
                    more = true;
                }
                if (!inRun.value(key) && !search->asked.contains(key) && !wanted.contains(key))
                    wanted.append(key);
                continue;
            }
            if (there || search->asked.contains(key))
                continue;
            if (!bringsNeeds()) {
                for (const QString& one : either)
                    search->asked.insert(one);
                search->missing.append(key);
                continue;
            }
            if (have != haves.constEnd()) {
                ::Updates::SwapStep wake;
                wake.key = key;
                wake.title = have->title.isEmpty() ? have->fileName : have->title;
                wake.folder = mods.path();
                wake.indexDir = mods.filePath(QStringLiteral(".index"));
                wake.oldName = have->fileName + QStringLiteral(".disabled");
                wake.newName = have->fileName;
                wake.toVersion = have->versionNumber;
                wake.install = { { "wake", true }, { "type", "mod" } };
                run->addStep(wake);
                inRun.insert(key, true);
                needs.append(key);
                more = true;
                continue;
            }
            if (!wanted.contains(key))
                wanted.append(key);
            if (key == need.key && !need.versionId.isEmpty())
                versions.insert(key, need.versionId);
        }
        run->setNeeds(step.key, needs);
    }

    if (more) {
        lookForNeeds(run, search);
        return;
    }
    const QPointer<UpdateRun> guard(run);
    if (wanted.isEmpty()) {
        QHash<QString, QString> titles;
        for (const ::Updates::Have& have : std::as_const(haves))
            titles.insert(have.key, have.title.isEmpty() ? have.fileName : have.title);
        const auto finish = [this, guard, search, titles] {
            if (!guard || guard->ended())
                return;
            QStringList names;
            for (const QString& key : std::as_const(search->missing))
                names.append(titles.contains(key) ? titles.value(key) : m_titles.value(key, tr("A library it needs")));
            if (guard->job() && !names.isEmpty())
                guard->job()->setMissing(names);
            search->then();
        };
        nameKeys(search->missing, finish);
        return;
    }
    if (run->job())
        run->job()->setStage(tr("Finding what the new versions need"));
    // By name first: one that cannot be had is said by its name.
    nameKeys(wanted, [this, guard, search, wanted, versions] {
        if (!guard || guard->ended())
            return;
        const auto pending = std::make_shared<qsizetype>(wanted.size());
        for (const QString& key : wanted) {
            search->asked.insert(key);
            askForNeed(guard, key, versions.value(key), search, [this, guard, search, pending] {
                if (--*pending == 0 && guard && !guard->ended())
                    lookForNeeds(guard, search);
            });
        }
    });
}

void UpdatesBackend::askForNeed(UpdateRun* run, const QString& key, const QString& versionId, const std::shared_ptr<Search>& search, const std::function<void()>& then)
{
    const InstanceItem* item = m_library->itemFor(run->instanceId());
    const auto* instance = item ? dynamic_cast<const MinecraftInstance*>(item->instance()) : nullptr;
    const Discovery::Target target = targetOf(item);
    const QStringList loaders = ::Updates::loadersThatRun(target.loader, target.mcVersion);
    if (!instance || loaders.isEmpty()) {
        // Nothing here loads a mod.
        search->missing.append(key);
        run->dropStep(key);
        then();
        return;
    }
    ::Updates::SwapStep step;
    step.key = key;
    step.title = m_titles.value(key, tr("A library it needs"));
    step.folder = instance->modsRoot();
    step.indexDir = QDir(step.folder).filePath(QStringLiteral(".index"));
    step.newName = ::Updates::nameUntilKnown(key);
    step.install = { { "site", Discovery::sourceOfKey(key) },
                     { "type", QStringLiteral("mod") },
                     // Never the key itself: the file of a "cf:123" cannot be written on Windows.
                     { "slug", m_slugs.value(key, Discovery::rawIdOfKey(key)) },
                     { "name", step.title },
                     { "addonId", Discovery::rawIdOfKey(key) },
                     { "origin", QStringLiteral("added") },
                     { "along", true } };
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const Discovery::VersionScope scope{ target.mcVersion, loaders };
    const QUrl url = flame ? Discovery::curseforgeFilesUrl(Discovery::curseforgeBase(), Discovery::rawIdOfKey(key), scope)
                           : Discovery::modrinthVersionsUrl(Discovery::modrinthBase(), Discovery::rawIdOfKey(key), scope);
    const QPointer<UpdateRun> guard(run);
    const QStringList either = ::Updates::needsOn(key, target.loader);
    Discovery::fetch(this, url, [this, guard, step, flame, versionId, loaders, either, search, then](const Discovery::Reply& reply) {
        if (!guard || guard->ended())
            return;
        if (!reply.ok && reply.problem != QLatin1String("notFound")) {
            // It may well be there. What needs it waits for it, and the next try asks again.
            guard->addStep(step, reply.problem == QLatin1String("offline") || reply.problem == QLatin1String("rateLimited") ? reply.problem : QStringLiteral("server"));
            then();
            return;
        }
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        const QJsonArray list = flame ? document.object().value(QStringLiteral("data")).toArray() : document.array();
        QList<::Updates::Build> builds;
        for (const QJsonValue& value : list)
            builds.append(flame ? ::Updates::flameBuild(value.toObject()) : ::Updates::modrinthBuild(value.toObject()));
        const QStringList channels = ::Updates::channelsFrom(APPLICATION->settings()->get("ModUpdateReleaseTypes").toString());
        const ::Updates::Build best = ::Updates::buildForNeed(reply.ok ? builds : QList<::Updates::Build>(), versionId, loaders, channels);
        if (!best.valid()) {
            // There is no build of it to be had. Makers get their needs wrong, so the update goes in, and it is said what is
            // missing. One that has a twin is not missing yet: the next round asks for that.
            if (std::all_of(either.cbegin(), either.cend(), [&search](const QString& one) { return search->asked.contains(one); }))
                search->missing.append(step.key);
            guard->dropStep(step.key);
            then();
            return;
        }
        ::Updates::SwapStep found = step;
        if (!m_titles.contains(found.key)) {
            found.title = best.fileName;
            found.install.insert(QStringLiteral("name"), best.fileName);
        }
        found.newName = best.fileName;
        found.toVersion = best.number;
        found.install.insert(QStringLiteral("site"), best.site);
        found.install.insert(QStringLiteral("raw"), best.raw);
        guard->addStep(found);
        then();
    });
}

void UpdatesBackend::runFinished(UpdateRun* run)
{
    const QString instanceId = run->instanceId();
    const ::Updates::Journal& journal = run->journal();
    DiscoverJob* job = run->job();
    int updated = 0;
    int added = 0;
    bool picked = false;
    QString single;
    QStringList woken;
    for (const ::Updates::SwapStep& step : journal.steps) {
        if (!step.finished())
            continue;
        if (step.woken()) {
            woken.append(step.title);
            continue;
        }
        (step.oldName.isEmpty() ? added : updated)++;
        picked = step.install.value(QStringLiteral("picked")).toBool();
        single = step.oldName.isEmpty() ? tr("%1 added").arg(step.title)
                 : picked               ? tr("%1 is now on %2").arg(step.title, step.toVersion)
                                        : tr("%1 updated to %2").arg(step.title, step.toVersion);
    }
    const int done = updated + added;
    // Each mod brought to a newer version counts for the play statistics.
    if (updated > 0)
        PortalAccount::PlayLedger::count(QStringLiteral("mod.update"), updated);
    const int failed = job ? job->failedFiles() : 0;
    // A run that did not go through as a whole counts once, by the first thing it ran into.
    if (failed > 0) {
        for (const QVariant& value : job->files()) {
            const QString problem = value.toMap().value(QStringLiteral("problem")).toString();
            if (problem.isEmpty())
                continue;
            PortalAccount::PlayLedger::failed(QStringLiteral("update"), problem);
            break;
        }
    }
    // A version its author took down is looked for again at once: the offer it came from is out of date.
    bool withdrawn = false;
    if (job) {
        for (const QVariant& value : job->files())
            withdrawn = withdrawn || value.toMap().value(QStringLiteral("problem")).toString() == QLatin1String("withdrawn");
    }
    const InstanceItem* item = m_library->itemFor(instanceId);
    const QString where = item ? item->name() : QString();
    if (Discover* discover = Discover::active(); discover && job) {
        // Every file of it was cancelled: it leaves the queue the way a cancelled run does.
        if (done == 0 && failed == 0 && journal.state == QLatin1String("cancelled"))
            discover->cancel(job);
        else
            discover->externalFinished(job, failed == 0, failed == 0 ? tr("Updated") : job->error());
    }
    const qint64 asked = job ? job->askedAt() : 0;
    // One line per instance: this run is what there is to know about it now.
    const QString told = QStringLiteral("updated.") + instanceId + QLatin1Char('|');
    NoticeCentre::settleAll(told);
    if (done > 0 || !woken.isEmpty()) {
        QString heading = done > 0 ? single : tr("Nothing was updated in %1").arg(where);
        if (done > 1)
            heading = added == 0 ? tr("%1 mods updated in %2").arg(updated).arg(where)
                                 : tr("%1 updated and %2 added in %3").arg(updated).arg(added).arg(where);
        QString detail = failed > 0 ? (tr("%Ln failed. See the queue for details. Undo puts the old versions back.", "", failed))
                                          : done == 1 && picked ? tr("It stays on this version until you unpin it. Undo puts the old file back.")
                                          : done == 1 ? tr("In %1. Undo puts the old version back.").arg(where)
                                                      : tr("Undo puts the old versions back.");
        const QStringList missing = job ? job->missing() : QStringList();
        const QString comma = QStringLiteral(", ");
        if (!missing.isEmpty())
            detail = tr("Still needs %1.").arg(missing.join(comma)) + QLatin1Char(' ') + detail;
        // With nothing updated there is nobody that needs it.
        if (!woken.isEmpty())
            detail = (done == 0 ? tr("Switched on %1").arg(woken.join(comma)) + QLatin1Char('.')
                      : done == 1 ? tr("Switched on %1, which it needs.").arg(woken.join(comma))
                                  : tr("Switched on %1, which they need.").arg(woken.join(comma)))
                     + QLatin1Char(' ') + detail;
        const bool amiss = failed > 0 || !missing.isEmpty();
        Notices::Notice n;
        n.key = told + journal.id;
        n.act = Notices::Act::See;
        n.weight = Notices::Weight::Now;
        n.title = heading;
        n.detail = detail;
        n.icon = amiss ? QStringLiteral("triangle-alert") : QStringLiteral("circle-check");
        n.image = item ? item->icon().toString() : QString();
        if (NoticeCentre::quick(asked)) {
            n.button = tr("Undo");
            n.action = QStringLiteral("updates.undo");
        } else {
            n.button = tr("Open");
            n.page = QStringLiteral("instance");
            n.args = { { "id", instanceId }, { "tab", QStringLiteral("content") } };
            n.other = tr("Undo");
            n.otherAction = QStringLiteral("updates.undo");
        }
        n.until = QDateTime::currentMSecsSinceEpoch() + 7 * 24 * 3600 * 1000LL;
        NoticeCentre::outcome(asked, amiss ? QStringLiteral("warning") : QStringLiteral("success"), n);
    } else if (journal.state == QLatin1String("cancelled")) {
        // Stopped on purpose before anything went in: nothing to retry, nothing to undo.
        m_app->toast(QStringLiteral("info"), tr("Update of %1 cancelled").arg(where), tr("Its mods were not changed."));
    } else if (failed > 0 && job) {
        Notices::Notice n;
        n.key = told + journal.id;
        n.act = Notices::Act::Fix;
        n.weight = Notices::Weight::Now;
        n.title = tr("Nothing was updated in %1").arg(where);
        n.detail = job->error() + QLatin1Char('.');
        n.icon = QStringLiteral("triangle-alert");
        n.image = item ? item->icon().toString() : QString();
        n.button = tr("Try again");
        n.action = QStringLiteral("updates.retry");
        NoticeCentre::outcome(asked, QStringLiteral("error"), n);
    }
    loadRuns(instanceId);
    refreshLocal(instanceId);
    emit runEnded(instanceId);
    if (withdrawn)
        check(instanceId);
}

QObject* UpdatesBackend::retryFailed(QObject* object)
{
    UpdateRun* run = runOf(object);
    if (!run)
        return nullptr;
    if (Discover* discover = Discover::active()) {
        auto* job = qobject_cast<DiscoverJob*>(object);
        if (job && job->phase() == QLatin1String("failed")) {
            discover->retry(job);
            return job;
        }
        run->retryFailed();
        discover->reopenExternal(run->job());
    }
    return object;
}

void UpdatesBackend::pause(QObject* job)
{
    if (UpdateRun* run = runOf(job))
        run->pauseAll();
}

void UpdatesBackend::resume(QObject* job)
{
    if (UpdateRun* run = runOf(job))
        run->resumeAll();
}

void UpdatesBackend::pauseFile(QObject* job, const QString& key)
{
    if (UpdateRun* run = runOf(job))
        run->pauseFile(key);
}

void UpdatesBackend::resumeFile(QObject* job, const QString& key)
{
    if (UpdateRun* run = runOf(job))
        run->resumeFile(key);
}

void UpdatesBackend::cancelFile(QObject* job, const QString& key)
{
    if (UpdateRun* run = runOf(job))
        run->cancelFile(key);
}

void UpdatesBackend::retryFile(QObject* job, const QString& key)
{
    UpdateRun* run = runOf(job);
    if (!run)
        return;
    // A version taken down is looked for again rather than fetched again.
    for (const QVariant& value : run->job() ? run->job()->files() : QVariantList()) {
        const QVariantMap file = value.toMap();
        if (file.value(QStringLiteral("key")).toString() == key && file.value(QStringLiteral("problem")).toString() == QLatin1String("withdrawn")) {
            run->cancelFile(key);
            check(run->instanceId());
            return;
        }
    }
    run->retryFile(key);
}

// ---- what was done, and taking it back ----

void UpdatesBackend::loadRuns(const QString& instanceId)
{
    Watch& watch = watchFor(instanceId);
    watch.runs.clear();
    const QString dir = runsDir(instanceId);
    if (dir.isEmpty() || !QDir(dir).exists())
        return;
    const QStringList names = QDir(dir).entryList({ QStringLiteral("run-*") }, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
    int kept = 0;
    for (const QString& name : names) {
        const QString path = QDir(dir).filePath(name);
        bool leave = false;
        std::optional<::Updates::Journal> journal = ::Updates::Journal::load(path, homeOf(instanceId), &leave);
        if (leave) {
            // Held by another program, damaged, from a newer Portal, or no run of this instance. Nothing it says is done,
            // and the old files in it stay: they may be the only ones.
            qWarning() << "The update run" << name << "in" << instanceId << "cannot be used, so it is left alone";
            continue;
        }
        if (!journal) {
            QDir(path).removeRecursively();
            continue;
        }
        // A run of this session is known as it is; the folder only speaks for runs of earlier ones.
        bool mine = false;
        for (const QPointer<UpdateRun>& run : std::as_const(m_runs))
            mine = mine || (run && run->runId() == journal->id);
        // One that is over but has an old file still to put back is left for the next start as a running one.
        const bool running = journal->state == QLatin1String("running");
        if (mine) {
            if (journal->doneCount() > 0 && (journal->state == QLatin1String("done") || (running && journal->ended > 0)))
                watch.runs.append(*journal);
            continue;
        }
        const ::Updates::FileOps files = ::Updates::FileOps::real([](const ::Updates::SwapStep&) { return false; });
        // Taking it back was cut off: half of it back would be mods that do not go together. One under way holds the turn.
        if (journal->state == QLatin1String("undoing") && !ModrinthShared::PackTurn::get()->busy(rootOf(instanceId))) {
            const ::Updates::Journal before = *journal;
            if (::Updates::undo(*journal, files))
                releasePicks(instanceId, before);
        }
        // Cut off in the middle by a close or a crash: any mod caught halfway is put back as it was.
        if (running || ::Updates::keepsOldFile(*journal))
            ::Updates::repair(*journal, files);
        // An old file that cannot be put back yet is the only one there is.
        const bool holds = ::Updates::keepsOldFile(*journal);
        if (running) {
            if (journal->unfinishedCount() > 0 && watch.unfinished.isEmpty()) {
                watch.unfinished = journal->id;
                watch.unfinishedCount = journal->unfinishedCount();
            }
            if (journal->doneCount() == 0)
                continue;
        }
        if (journal->state == QLatin1String("undone") || journal->state == QLatin1String("empty") || (journal->doneCount() == 0 && journal->state != QLatin1String("running") && journal->state != QLatin1String("undoing"))) {
            if (!holds)
                QDir(path).removeRecursively();
            continue;
        }
        // The old files of the last few runs are kept for undo; older ones are let go.
        if (++kept > 5) {
            if (!holds)
                QDir(path).removeRecursively();
            continue;
        }
        watch.runs.append(*journal);
    }
    // Mods on their way after a change of version have a notice of their own, which brings all of them.
    const bool told = WorldMove::active() && WorldMove::active()->owes(instanceId);
    if (!watch.unfinished.isEmpty() && !told && !m_toldUnfinished.contains(instanceId)) {
        m_toldUnfinished.insert(instanceId);
        const InstanceItem* item = m_library->itemFor(instanceId);
        Notices::Notice n;
        n.key = UNFINISHED + instanceId;
        n.stamp = watch.unfinished;
        n.act = Notices::Act::Fix;
        n.weight = Notices::Weight::Now;
        n.title = watch.unfinishedCount == 1 ? tr("An update in %1 did not finish").arg(item ? item->name() : QString())
                                             : tr("%1 updates in %2 did not finish").arg(watch.unfinishedCount).arg(item ? item->name() : QString());
        n.detail = tr("Portal closed before they were installed.");
        n.image = item ? item->icon().toString() : QString();
        n.button = tr("Finish updates");
        n.action = QStringLiteral("updates.finish");
        NoticeCentre::tell(n);
    } else if (watch.unfinished.isEmpty()) {
        NoticeCentre::settle(UNFINISHED + instanceId);
    }
    bump();
}

QVariantList UpdatesBackend::runs(const QString& instanceId) const
{
    QVariantList out;
    const Watch* watch = watchOf(instanceId);
    if (!watch)
        return out;
    for (const ::Updates::Journal& journal : watch->runs) {
        if (journal.doneCount() == 0)
            continue;
        QStringList names;
        QStringList woken;
        for (const ::Updates::SwapStep& step : journal.steps) {
            if (step.finished())
                (step.woken() ? woken : names).append(step.title);
        }
        const int count = static_cast<int>(names.size());
        int added = 0;
        for (const ::Updates::SwapStep& step : journal.steps)
            added += step.finished() && step.oldName.isEmpty() ? 1 : 0;
        QString title;
        // The mod itself can have failed after what it needs went in or was switched on.
        if (count == 0)
            title = tr("Switched on %1").arg(woken.join(QStringLiteral(", ")));
        else if (count == 1)
            title = (added == 1 ? tr("%1 added") : tr("Updated %1")).arg(names.constFirst());
        else if (added == count)
            title = tr("Added %Ln mods", "", added);
        else if (added > 0)
            title = tr("%1, %Ln added", "", added).arg(tr("Updated %Ln mods", "", count - added));
        else
            title = tr("Updated %Ln mods", "", count);
        if (count == 1) {
            for (const ::Updates::SwapStep& step : journal.steps) {
                if (step.finished() && !step.fromVersion.isEmpty())
                    title = tr("Updated %1 to %2").arg(step.title, step.toVersion);
            }
        }
        out.append(QVariantMap{ { "runId", journal.id },
                                { "when", static_cast<double>(journal.ended > 0 ? journal.ended : journal.started) },
                                { "title", title },
                                { "detail", names.mid(0, 3).join(QStringLiteral(", ")) + (count > 3 ? tr(" and %1 more").arg(count - 3) : QString()) },
                                { "count", count },
                                { "names", names } });
    }
    return out;
}

bool UpdatesBackend::undoRun(const QString& instanceId, const QString& runId)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item)
        return false;
    if (item->running() || item->launching()) {
        m_app->toast(QStringLiteral("info"), tr("Close %1 first").arg(item->name()), tr("The game has these files open. Undo works once it is closed."));
        return false;
    }
    if (runFor(instanceId)) {
        m_app->toast(QStringLiteral("info"), tr("An update of %1 is still running").arg(item->name()), tr("Undo works once it has finished."));
        return false;
    }
    // The shared pack, an update of the whole instance and a copy being made use the same files.
    const QString root = item->instance()->instanceRoot();
    if (ModrinthShared::PackTurn::get()->busy(root) || FolderSwap::underWay(root) || FolderSwap::beingRead(root)) {
        m_app->toast(QStringLiteral("info"), tr("Another change to %1 is still running").arg(item->name()), tr("Undo works once it has finished."));
        return false;
    }
    const QString dir = QDir(runsDir(instanceId)).filePath(runId);
    std::optional<::Updates::Journal> journal = ::Updates::Journal::load(dir, homeOf(instanceId));
    if (!journal || journal->doneCount() == 0)
        return false;
    const ::Updates::Journal copy = *journal;
    auto* watcher = new QFutureWatcher<QPair<bool, QStringList>>(this);
    // Nobody else changes them until this is over; the turn ends with the watcher.
    ModrinthShared::PackTurn::get()->take(root, watcher, [] {});
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, instanceId, runId, copy] {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (result.first) {
            NoticeCentre::settle(QStringLiteral("updated.") + instanceId + QLatin1Char('|') + runId);
            releasePicks(instanceId, copy);
        }
        // What the queue still says about that run is over: it was taken back.
        for (const QPointer<UpdateRun>& run : std::as_const(m_runs)) {
            if (run && run->runId() == runId && run->ended() && run->job() && Discover::active())
                Discover::active()->dismiss(run->job());
        }
        const InstanceItem* item = m_library->itemFor(instanceId);
        if (result.first) {
            QList<::Updates::WentOut> out;
            for (const ::Updates::SwapStep& step : copy.steps) {
                // Something that was new has nothing older to go back to, but it left all the same.
                if (step.finished())
                    out.append({ step.key, step.install.value(QStringLiteral("raw")).toObject().value(QStringLiteral("id")).toVariant().toString(), step.toVersion,
                                 step.newName.endsWith(QLatin1String(".disabled")) ? step.newName.chopped(9) : step.newName, copy.started });
            }
            wentBack(instanceId, out);
        }
        if (result.first)
            m_app->toast(QStringLiteral("success"), tr("Update undone"), item ? tr("%1 has its old versions again.").arg(item->name()) : QString());
        else {
            QStringList held;
            QStringList newer;
            const Watch& watch = watchFor(instanceId);
            for (const QString& problem : result.second) {
                const qsizetype at = problem.lastIndexOf(QLatin1Char(':'));
                const QString title = problem.left(at);
                if (problem.mid(at + 1) != QLatin1String("newer")) {
                    held.append(title);
                    continue;
                }
                // Said with the version it is on, so it is clear which change is the later one.
                QString version;
                for (const ::Updates::SwapStep& step : copy.steps) {
                    const auto have = step.title == title ? std::find_if(watch.haves.cbegin(), watch.haves.cend(), [&step](const ::Updates::Have& one) { return one.key == step.key; })
                                                          : watch.haves.cend();
                    if (have != watch.haves.cend())
                        version = ::Updates::shownVersion(have->versionNumber, title, { targetOf(m_library->itemFor(instanceId)).mcVersion });
                }
                newer.append(version.isEmpty() ? title : title + QLatin1Char(' ') + version);
            }
            QStringList words;
            if (!newer.isEmpty())
                words.append(tr("Changed again since, so left as it is: %1. Undo the later change first.").arg(newer.join(QStringLiteral(", "))));
            if (!held.isEmpty())
                words.append(tr("%1. Close anything that has the mods folder open and try again.").arg(held.join(QStringLiteral(", "))));
            m_app->toast(held.isEmpty() ? QStringLiteral("info") : QStringLiteral("error"), tr("Some could not be put back"), words.join(QLatin1Char(' ')));
        }
        loadRuns(instanceId);
        refreshLocal(instanceId);
        emit runEnded(instanceId);
        // The old versions are back, so what is newer than them is worth knowing again.
        check(instanceId);
    });
    watcher->setFuture(QtConcurrent::run([copy] {
        ::Updates::Journal journal = copy;
        QStringList problems;
        const bool all = ::Updates::undo(journal,::Updates::FileOps::real([](const ::Updates::SwapStep&) { return true; }), &problems);
        return qMakePair(all, problems);
    }));
    return true;
}

QStringList UpdatesBackend::pinnedFiles(const QString& instanceId)
{
    const Watch& watch = watchFor(instanceId);
    QStringList files;
    for (const ::Updates::Have& have : watch.haves) {
        if (const QString pin = ::Updates::pinKey(have.key); !pin.isEmpty() && watch.pins.isPinned(pin))
            files.append(have.fileName);
    }
    return files;
}

void UpdatesBackend::releasePicks(const QString& instanceId, const ::Updates::Journal& journal)
{
    for (const ::Updates::SwapStep& step : journal.steps) {
        if (step.finished() && step.install.value(QStringLiteral("picked")).toBool())
            setPin(instanceId, step.key, step.install.contains(QStringLiteral("pinBefore")), step.install.value(QStringLiteral("pinBefore")).toString());
    }
}

QObject* UpdatesBackend::finishUnfinished(const QString& instanceId)
{
    Watch& watch = watchFor(instanceId);
    NoticeCentre::settle(UNFINISHED + instanceId);
    if (watch.unfinished.isEmpty())
        return nullptr;
    if (QObject* running = runFor(instanceId))
        return running;
    std::optional<::Updates::Journal> journal = ::Updates::Journal::load(QDir(runsDir(instanceId)).filePath(watch.unfinished), homeOf(instanceId));
    if (!journal) {
        watch.unfinished.clear();
        bump();
        return nullptr;
    }
    ::Updates::Journal next = ::Updates::carryUnfinished(*journal);
    if (next.steps.isEmpty()) {
        watch.unfinished.clear();
        bump();
        return nullptr;
    }
    watch.unfinished.clear();
    watch.unfinishedCount = 0;
    return enqueue(instanceId, next, false);
}

void UpdatesBackend::dropUnfinished(const QString& instanceId)
{
    Watch& watch = watchFor(instanceId);
    if (watch.unfinished.isEmpty())
        return;
    std::optional<::Updates::Journal> journal = ::Updates::Journal::load(QDir(runsDir(instanceId)).filePath(watch.unfinished), homeOf(instanceId));
    if (journal) {
        QDir(journal->newDir()).removeRecursively();
        ::Updates::dropUnfinished(*journal);
    }
    watch.unfinished.clear();
    watch.unfinishedCount = 0;
    loadRuns(instanceId);
}

// ---- scripted runs ----

void UpdatesBackend::lab(const QVariantMap& command)
{
    const QString op = command.value(QStringLiteral("op")).toString();
#ifdef LAUNCHER_UI_DRIVER
    if (op == QLatin1String("standin")) {
        const QString base = qEnvironmentVariable("PORTAL_CONTENT_STANDIN");
        if (base.isEmpty() || qEnvironmentVariableIsEmpty("PORTAL_UI_SCRIPT"))
            return;
        const QByteArray body = QJsonDocument(QJsonObject::fromVariantMap(command.value(QStringLiteral("body")).toMap())).toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, QUrl(base + QStringLiteral("/_control")), body, [](const Discovery::Reply&) {});
        return;
    }
#endif
    if (op == QLatin1String("fail")) {
        m_labFail = command.value(QStringLiteral("what")).toString();
        m_labFailAt = command.value(QStringLiteral("at"), 0).toInt();
    } else if (op == QLatin1String("hold")) {
        m_labHold = command.value(QStringLiteral("on")).toBool();
        for (const QPointer<UpdateRun>& run : std::as_const(m_runs)) {
            if (run)
                run->holdBeforeSwap(m_labHold);
        }
    } else if (op == QLatin1String("age")) {
        m_labAge = qint64(command.value(QStringLiteral("hours")).toDouble() * 3600 * 1000);
        for (auto it = m_watches.begin(); it != m_watches.end(); ++it)
            it.value()->saved.checkedAt -= m_labAge;
        bump();
    } else if (op == QLatin1String("check")) {
        const QString id = command.value(QStringLiteral("instance")).toString();
        if (id.isEmpty())
            checkAll();
        else
            check(id);
    } else if (op == QLatin1String("offline")) {
        Discovery::setPretendOffline(command.value(QStringLiteral("on")).toBool());
    } else if (op == QLatin1String("forgetWaits")) {
        m_modrinth.succeeded();
        m_curseforge.succeeded();
    } else if (op == QLatin1String("start")) {
        start(command.value(QStringLiteral("instance")).toString(), command.value(QStringLiteral("keys")).toStringList());
    } else if (op == QLatin1String("startNamed")) {
        // By title, which a script knows, rather than by project id, which it does not.
        const QString id = command.value(QStringLiteral("instance")).toString();
        QStringList keys;
        if (const Watch* watch = watchOf(id)) {
            const QStringList names = command.value(QStringLiteral("names")).toStringList();
            for (const ::Updates::Offer& offer : watch->saved.found.offers) {
                if (names.contains(offer.have.title))
                    keys.append(offer.have.key);
            }
        }
        start(id, keys);
    }
}

}  // namespace Portal
