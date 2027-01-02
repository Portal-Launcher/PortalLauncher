// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Portal Runtime
 */

#include "RuntimePrepare.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtConcurrent>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "archive/ArchiveReader.h"
#include "Leaving.h"
#include "launch/LaunchTask.h"
#include "minecraft/AgentWorld.h"
#include "minecraft/Library.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/ShaderPackFolderModel.h"
#include "minecraft/runtime/GpuAdapters.h"
#include "minecraft/runtime/GpuPreference.h"
#include "minecraft/runtime/JvmPolicy.h"
#include "minecraft/runtime/ModrinthClient.h"
#include "net/ChecksumValidator.h"
#include "portalaccount/Worlds.h"
#include "settings/SettingsObject.h"

#include "BuildConfig.h"
#include "portalsocial/RunNotes.h"
#include "sandbox/BoxSession.h"

namespace {

// a resolved list is reused for a day, as long as nothing it was resolved from changed
constexpr qint64 SavedListSeconds = 24 * 60 * 60;

QJsonObject toJson(const Runtime::ChosenMod& mod)
{
    QJsonObject o;
    o["slug"] = mod.slug;
    o["name"] = mod.name;
    o["role"] = mod.role;
    o["tier"] = Runtime::modTierId(mod.tier);
    o["projectId"] = mod.projectId;
    o["versionId"] = mod.versionId;
    o["versionNumber"] = mod.versionNumber;
    o["versionType"] = mod.versionType;
    o["buildLoader"] = mod.buildLoader;
    o["fileName"] = mod.fileName;
    o["url"] = mod.url;
    o["sha1"] = mod.sha1;
    o["sha512"] = mod.sha512;
    o["size"] = mod.size;
    o["license"] = mod.license;
    o["licenseNote"] = mod.licenseNote;
    o["neededBy"] = mod.neededBy;
    o["why"] = mod.why;
    return o;
}

Runtime::ChosenMod chosenFromJson(const QJsonObject& o)
{
    Runtime::ChosenMod mod;
    mod.slug = o["slug"].toString();
    mod.name = o["name"].toString();
    mod.role = o["role"].toString();
    mod.tier = Runtime::modTierFromId(o["tier"].toString()).value_or(Runtime::ModTier::Safe);
    mod.projectId = o["projectId"].toString();
    mod.versionId = o["versionId"].toString();
    mod.versionNumber = o["versionNumber"].toString();
    mod.versionType = o["versionType"].toString();
    mod.buildLoader = o["buildLoader"].toString();
    mod.fileName = o["fileName"].toString();
    mod.url = o["url"].toString();
    mod.sha1 = o["sha1"].toString();
    mod.sha512 = o["sha512"].toString();
    mod.size = o["size"].toInteger();
    mod.license = o["license"].toString();
    mod.licenseNote = o["licenseNote"].toString();
    mod.neededBy = o["neededBy"].toString();
    mod.why = o["why"].toString();
    return mod;
}

QString savedListPath(const QString& layerDir)
{
    return QDir(layerDir).filePath("chosen.json");
}

// the saved list when it was made from the same inputs, and recently unless `stale` is allowed
std::optional<QList<Runtime::ChosenMod>> loadSavedList(const QString& layerDir, const QString& key, bool stale)
{
    QFile file(savedListPath(layerDir));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (root["key"].toString() != key)
        return std::nullopt;
    if (!stale && QDateTime::currentSecsSinceEpoch() - root["when"].toInteger() > SavedListSeconds)
        return std::nullopt;
    QList<Runtime::ChosenMod> list;
    for (const QJsonValue& value : root["chosen"].toArray())
        list.append(chosenFromJson(value.toObject()));
    return list;
}

void saveList(const QString& layerDir, const QString& key, const QList<Runtime::ChosenMod>& chosen)
{
    QJsonArray array;
    for (const auto& mod : chosen)
        array.append(toJson(mod));
    QJsonObject root;
    root["key"] = key;
    root["when"] = QDateTime::currentSecsSinceEpoch();
    root["chosen"] = array;
    FS::ensureFolderPathExists(layerDir);
    QFile file(savedListPath(layerDir));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

// Quilt loads Fabric mods as a certain version of Fabric Loader, which its own jar names
QString fabricLoaderQuiltStandsInFor(MinecraftInstance* instance)
{
    const auto profile = instance->getPackProfile()->getProfile();
    for (const auto& library : profile->getLibraries()) {
        if (library->artifactId() != QLatin1String("quilt-loader"))
            continue;
        QStringList jars, natives, natives32, natives64;
        library->getApplicableFiles(instance->runtimeContext(), jars, natives, natives32, natives64, instance->getLocalLibraryPath());
        if (jars.isEmpty())
            return {};
        MMCZip::ArchiveReader jar(jars.first());
        jar.takeWhatIsThere();
        const auto contents = jar.readFile(QStringLiteral("quilt.mod.json"));
        if (!contents)
            return {};
        const QJsonObject root = QJsonDocument::fromJson(*contents).object();
        const QJsonArray provides = root["quilt_loader"].toObject()["provides"].toArray();
        for (const QJsonValue& value : provides) {
            const QJsonObject provided = value.toObject();
            if (provided["id"].toString() == QLatin1String("fabricloader"))
                return provided["version"].toString();
        }
    }
    return {};
}

bool fileMatches(const Runtime::JarSlot& slot)
{
    QFile file(slot.path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    if (slot.size > 0 && file.size() != slot.size)
        return false;
    if (!slot.sha1.isEmpty()) {
        QCryptographicHash hash(QCryptographicHash::Sha1);
        if (!hash.addData(&file))
            return false;
        return hash.result().toHex().compare(slot.sha1.toLatin1(), Qt::CaseInsensitive) == 0;
    }
    return true;
}

}  // namespace

RuntimePrepare::RuntimePrepare(LaunchTask* parent, bool online)
    : LaunchStep(parent), m_online(online), m_stop(std::make_shared<std::atomic_bool>(false))
{}

RuntimePrepare::~RuntimePrepare()
{
    m_stop->store(true);
}

bool RuntimePrepare::abort()
{
    if (!canAbort())
        return false;
    m_stop->store(true);
    // The lookups end by themselves within a moment, and resolved() says so.
    if (m_job && m_job->isRunning())
        m_job->abort();
    return true;
}

void RuntimePrepare::say(const QString& text, MessageLevel level)
{
    // the console shows it, and the launcher log keeps it for later
    if (!text.isEmpty())
        qInfo().noquote() << text;
    emit logLine(text, level);
}

void RuntimePrepare::executeTask()
{
    m_runtime = m_parent->instance()->runtimeLaunch();
    if (!m_runtime) {
        emitSucceeded();
        return;
    }
    const auto& sw = m_runtime->switches();
    if (sw.boost)
        say(QStringLiteral("Portal Runtime is on for this launch%1.").arg(m_runtime->warm() ? QStringLiteral(" (the game is started held at its window)") : QString()));

    m_agentJar = APPLICATION->getJarPath("portal-agent.jar");
    const QFuture<Runtime::AgentJar::State> checked = QtConcurrent::run(&m_agentThread, [jar = m_agentJar] { return Runtime::AgentJar::check(jar); });

    // nothing below may fail the launch: each part says what it did and the game goes on
    if (sw.tunedJava)
        prepareJava();
    prepareGpu();
    // was read meanwhile, so this hardly waits
    connect(&m_agentCheck, &QFutureWatcher<Runtime::AgentJar::State>::finished, this, &RuntimePrepare::agentChecked);
    m_agentCheck.setFuture(checked);
}

void RuntimePrepare::agentChecked()
{
    // The agent tells Portal and friends who is playing; a trial is nobody's game.
    if (!m_parent->instance()->isTrial() || m_parent->instance()->boxSession())
        prepareAgent();
    if (m_runtime->switches().managedMods) {
        prepareMods();
        return;
    }
    finish();
}

void RuntimePrepare::finish()
{
    say(QString());
    emitSucceeded();
}

void RuntimePrepare::prepareJava()
{
    auto* instance = m_parent->instance();
    const Runtime::JvmFacts facts = RuntimeLaunch::jvmFactsOf(instance, true);

    Runtime::JvmPlan plan = Runtime::JvmPolicy::plan(facts, RuntimeLaunch::jvmOptionsOf(instance));
    if (m_runtime->warm()) {
        // a game that waits at its window for hours should not hold a heap it has not used yet
        plan.args.removeIf([](const Runtime::JvmPlan::Arg& arg) { return arg.key == QLatin1String("AlwaysPreTouch"); });
        for (auto& decision : plan.decisions) {
            if (decision.topic == QLatin1String("pretouch")) {
                decision.text = QStringLiteral("The heap is not touched at start, because the game is started held at its window and would keep it all while it waits.");
                decision.args.clear();
            }
        }
    }
    // the launcher's own arguments as they are before Portal's plan is in, which is what the plan changes
    const QStringList launcherArgs = instance->javaArguments();
    m_runtime->setJvmPlan(plan);

    say(QStringLiteral("Portal Runtime Java arguments:"));
    for (const auto& decision : plan.decisions)
        say(QStringLiteral("  ") + decision.text);
    for (const auto& warning : plan.warnings)
        say(QStringLiteral("  warning: ") + warning, MessageLevel::Warning);
    for (const auto& change : plan.diffAgainst(launcherArgs)) {
        QString line = QStringLiteral("  %1 %2").arg(change.kind == Runtime::ArgChange::Kind::Added     ? QStringLiteral("added")
                                                     : change.kind == Runtime::ArgChange::Kind::Changed ? QStringLiteral("changed")
                                                                                                         : QStringLiteral("removed"),
                                                     change.after.isEmpty() ? change.before : change.after);
        if (change.kind == Runtime::ArgChange::Kind::Changed)
            line += QStringLiteral(" (was %1)").arg(change.before);
        say(line);
    }
}

void RuntimePrepare::prepareGpu()
{
#ifdef Q_OS_WIN
    const bool wanted = m_runtime->switches().highPerformanceGpu;
    const QString note = FS::PathCombine(RuntimeLaunch::dataDir(QStringLiteral("gpu")), "preferences.json");
    // Never set by Portal, so there is nothing to put back either.
    if (!wanted && !QFile::exists(note))
        return;
    const QString javaExe = FS::ResolveExecutable(m_parent->instance()->settings()->get("JavaPath").toString());
    Runtime::WindowsUserRegistry registry;
    Runtime::GpuPreference preference(registry, note);
    FS::ensureFolderPathExists(RuntimeLaunch::dataDir(QStringLiteral("gpu")));
    bool alone = true;
    auto* instances = APPLICATION->instances();
    for (int i = 0; instances && i < instances->count(); i++) {
        const BaseInstance* other = instances->at(i);
        alone = alone && (other == m_parent->instance() || !other->isRunning());
    }
    Runtime::DxgiAdapters adapters;
    const Runtime::GpuPrefResult result = preference.decide(adapters, javaExe, wanted, alone);
    if (wanted || result.changed || !result.ok)
        say(QStringLiteral("Portal Runtime GPU: ") + result.message, result.ok ? MessageLevel::Launcher : MessageLevel::Warning);
#else
    if (m_runtime->switches().highPerformanceGpu)
        say(QStringLiteral("Portal Runtime GPU: the high performance GPU preference is a Windows setting. On Linux, Run on the dedicated graphics card in the Minecraft settings does this."));
#endif
}

void RuntimePrepare::prepareAgent()
{
    const auto& sw = m_runtime->switches();
    const Runtime::AgentJar::State state = m_agentCheck.result();
    const bool shipped = state == Runtime::AgentJar::State::Shipped;
    const int java = m_parent->instance()->getJavaVersion().major();
    const bool fits = RuntimeLaunch::javaTakesAgent(java);
    const auto box = m_parent->instance()->boxSession();
    if (box && (!shipped || !fits))
        box->noAgent();
    const bool worlds = PortalAccount::Worlds::wanted() && !m_parent->instance()->isTrial();
    if (worlds)
        PortalAccount::Worlds::get()->setCanOpen(shipped && fits);
    if (!shipped) {
        say(QStringLiteral("Portal Runtime: the agent (portal-agent.jar) %1, so the game starts without it: there is no launch timeline%2%3. "
                           "Installing Portal again brings it back.")
                .arg(state == Runtime::AgentJar::State::Missing ? QStringLiteral("could not be found")
                                                                : QStringLiteral("is not the one this Portal came with"),
                     m_runtime->warm() ? QStringLiteral(", the game cannot be held") : QString(),
                     worlds ? QStringLiteral(", and friends cannot be let into its worlds") : QString()),
            MessageLevel::Warning);
        return;
    }
    if (!fits) {
        say(QStringLiteral("Portal Runtime: the agent needs Java 8 or newer and this game runs on Java %1, so it starts without it: there is "
                           "no launch timeline%2%3.")
                .arg(QString::number(java), m_runtime->warm() ? QStringLiteral(", the game cannot be held") : QString(),
                     worlds ? QStringLiteral(", and friends cannot be let into its worlds") : QString()),
            MessageLevel::Warning);
        return;
    }
    // In the sandbox the agent's files are the game's own: one mod could change them for every other instance.
    const QString bridgeDir = box && box->opened().ok() ? box->box().talk() : RuntimeLaunch::dataDir(QStringLiteral("agent"));
    m_runtime->setBox(box);
    if (!FS::ensureFolderPathExists(bridgeDir)) {
        say(QStringLiteral("Portal Runtime: could not create %1, the agent is not attached.").arg(bridgeDir), MessageLevel::Warning);
        return;
    }
    if (m_runtime->warm()) {
        QString error;
        if (!m_runtime->startGate(&error))
            say(QStringLiteral("Portal Runtime: could not open the local port that holds the game (%1), it starts normally.").arg(error),
                MessageLevel::Warning);
    }
    if (worlds) {
        if (AgentWorld* world = m_runtime->startWorld())
            PortalAccount::Worlds::get()->attach(m_parent->instance()->id(), world);
    }
    // The meter starts its file anew. What the last game left in it is added up first.
    if (!sw.framesFile.isEmpty())
        PortalSocial::RunNotes(m_parent->instance()->instanceRoot()).gather(false);
    m_runtime->setAgent(m_agentJar, bridgeDir);
    if (box && m_runtime->agentSpec().isEmpty())
        box->noAgent();
    say(QStringLiteral("Portal Runtime agent attached%1%2.")
            .arg(sw.launchTiming ? QStringLiteral(", launch timeline on") : QString(),
                 sw.framesFile.isEmpty() ? QString() : QStringLiteral(", frame meter writing to ") + sw.framesFile));
}

void RuntimePrepare::prepareMods()
{
    auto* instance = m_parent->instance();
    m_loader = RuntimeLaunch::loaderOf(instance, &m_loaderVersion, &m_minecraftVersion);
    if (m_loader == Runtime::Loader::Vanilla) {
        say(QStringLiteral("Portal Runtime mods: none. A vanilla instance has no mod loader to hand them to, and adding Fabric underneath is an "
                           "opt-in that is not available yet."));
        finish();
        return;
    }

    m_request = Runtime::ResolveRequest();
    m_request.loader = m_loader;
    m_request.loaderVersion = m_loaderVersion;
    if (m_loader == Runtime::Loader::Quilt)
        m_request.standsInForFabric = fabricLoaderQuiltStandsInFor(instance);
    m_request.minecraftVersion = m_minecraftVersion;
    m_request.tier = m_runtime->switches().tier;
    m_request.hasShaderPacks = instance->shaderPackList()->size() > 0;
    Runtime::DxgiAdapters adapters;
    m_request.gpu = Runtime::analyzeAdapters(adapters.adapters()).primaryVendor();
    QStringList ids;
    for (const auto* mod : instance->loaderModList()->allMods()) {
        if (!mod->enabled())
            continue;
        m_request.installed.append({ mod->modId(), QString(), mod->fileinfo().fileName() });
        ids << mod->modId().toLower() + QLatin1Char('/') + mod->fileinfo().fileName().toLower();
    }
    ids.sort();

    m_layerDir = RuntimeLaunch::dataDir(QStringLiteral("mod-layer/") + instance->id());
    const QString keyText = QStringLiteral("2|%1|%2|%3|%4|%5|%6|%7")
                                .arg(Runtime::loaderId(m_loader), m_loaderVersion, m_minecraftVersion, Runtime::modTierId(m_request.tier),
                                     QString::number(static_cast<int>(m_request.gpu)), QString::number(m_request.hasShaderPacks ? 1 : 0),
                                     ids.join(QLatin1Char(';')));
    m_cacheKey = QString::fromLatin1(QCryptographicHash::hash(keyText.toUtf8(), QCryptographicHash::Sha1).toHex());

    if (auto saved = loadSavedList(m_layerDir, m_cacheKey, false)) {
        say(QStringLiteral("Portal Runtime mods: using the list chosen earlier (%1 mods).").arg(saved->size()));
        injectChosen(*saved);
        return;
    }

    say(QStringLiteral("Portal Runtime mods: asking Modrinth what fits %1 %2 (%3 tier).")
            .arg(Runtime::loaderName(m_loader), m_minecraftVersion, Runtime::modTierId(m_request.tier)));
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished, this, &RuntimePrepare::resolved);
    const Runtime::ResolveRequest request = m_request;
    const QString cacheDir = RuntimeLaunch::dataDir(QStringLiteral("modrinth-cache"));
    const QString userAgent = QStringLiteral("PortalLauncher/%1 (github.com/Portal-Launcher/PortalLauncher)").arg(BuildConfig.printableVersionString());
    // the lookups block on the network, so they run on a worker; its own network manager follows the launcher's proxy settings
    // because those are set application wide
    setAbortable(true);
    m_watcher.setFuture(QtConcurrent::run([request, cacheDir, userAgent, online = m_online, stop = m_stop] {
        Outcome outcome;
        Runtime::ModrinthClient::Config config;
        config.cacheDir = cacheDir;
        config.userAgent = userAgent;
        config.online = online;
        config.stop = [stop] { return stop->load() || Leaving::begun(); };
        // Somebody is waiting to play: a network that swallows requests costs seconds, not minutes.
        config.timeoutMs = 10000;
        config.maxRetries = 1;
        Runtime::ModrinthClient client(config);
        const Runtime::ModTable table = Runtime::ModTable::builtIn();
        Runtime::ModResolver resolver(table, client);
        outcome.result = resolver.resolve(request);
        return outcome;
    }));
}

void RuntimePrepare::resolved()
{
    setAbortable(false);
    if (m_stop->load()) {
        emitAborted();
        return;
    }
    const Runtime::ResolveResult result = m_watcher.result().result;
    bool lookupFailed = false;
    for (const auto& skipped : result.skipped) {
        if (skipped.reason == Runtime::SkipReason::LookupFailed)
            lookupFailed = true;
    }
    for (const auto& warning : result.warnings)
        say(QStringLiteral("  warning: ") + warning, MessageLevel::Warning);
    for (const auto& note : result.notes)
        say(QStringLiteral("  ") + note);
    for (const auto& skipped : result.skipped)
        say(QStringLiteral("  skipped %1: %2").arg(skipped.name, skipped.detail));

    if (lookupFailed) {
        // offline or Modrinth is down: an older list still works, because the jars are on disk
        if (auto older = loadSavedList(m_layerDir, m_cacheKey, true)) {
            say(QStringLiteral("Portal Runtime mods: Modrinth could not be reached, using the older list (%1 mods).").arg(older->size()),
                MessageLevel::Warning);
            injectChosen(*older);
            return;
        }
        say(QStringLiteral("Portal Runtime mods: Modrinth could not be reached and there is no earlier list, so no mods are added."),
            MessageLevel::Warning);
        finish();
        return;
    }
    saveList(m_layerDir, m_cacheKey, result.chosen);
    injectChosen(result.chosen);
}

void RuntimePrepare::injectChosen(const QList<Runtime::ChosenMod>& chosen)
{
    m_chosen = chosen;
    if (chosen.isEmpty()) {
        say(QStringLiteral("Portal Runtime mods: nothing to add for this instance."));
        finish();
        return;
    }
    m_plan = Runtime::LoaderInjection::plan(m_loader, m_loaderVersion, m_minecraftVersion, chosen, m_layerDir);
    // only a hook that was read in the loader's source for this exact generation is passed
    if (m_plan.status != Runtime::InjectionStatus::Ready || !m_plan.verifiedBySource) {
        say(QStringLiteral("Portal Runtime mods: none passed. No verified way to load mods from outside the mods folder for %1 %2.")
                .arg(Runtime::loaderName(m_loader), m_minecraftVersion));
        for (const QString& note : m_plan.notes)
            say(QStringLiteral("  ") + note);
        finish();
        return;
    }

    QList<Runtime::JarSlot> missing;
    for (const auto& slot : m_plan.jars) {
        if (!fileMatches(slot))
            missing.append(slot);
    }
    if (missing.isEmpty()) {
        QString error;
        if (!Runtime::LoaderInjection::applyFiles(m_plan, &error)) {
            say(QStringLiteral("Portal Runtime mods: could not write the list files (%1), no mods are added.").arg(error), MessageLevel::Warning);
            finish();
            return;
        }
        Runtime::LoaderInjection::removeStaleJars(m_layerDir, chosen);
        m_runtime->setInjection(m_plan);
        QStringList names;
        for (const auto& mod : chosen)
            names << mod.name + QLatin1Char(' ') + mod.versionNumber;
        say(QStringLiteral("Portal Runtime mods: %1 passed to %2 (%3): %4.")
                .arg(chosen.size())
                .arg(Runtime::loaderName(m_loader), m_plan.mechanism, names.join(QStringLiteral(", "))));
        for (const QString& note : m_plan.notes)
            say(QStringLiteral("  ") + note);
        finish();
        return;
    }

    if (m_downloaded) {
        say(QStringLiteral("Portal Runtime mods: %1 file(s) are still missing after the download, no mods are added.").arg(missing.size()),
            MessageLevel::Warning);
        finish();
        return;
    }
    m_downloaded = true;
    say(QStringLiteral("Portal Runtime mods: downloading %1 file(s).").arg(missing.size()));
    m_job.reset(new NetJob(QStringLiteral("Portal::Mods"), APPLICATION->network()));
    m_job->setAskRetry(false);
    for (const auto& slot : missing) {
        FS::ensureFilePathExists(slot.path);
        auto download = Net::Request::makeFile(QUrl(slot.url), slot.path);
        if (!slot.sha512.isEmpty())
            download->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha512, QByteArray::fromHex(slot.sha512.toLatin1())));
        else if (!slot.sha1.isEmpty())
            download->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, QByteArray::fromHex(slot.sha1.toLatin1())));
        m_job->addNetAction(download);
    }
    connect(m_job.get(), &Task::aborted, this, [this] {
        setAbortable(false);
        emitAborted();
    });
    connect(m_job.get(), &Task::succeeded, this, [this] {
        setAbortable(false);
        // the files are there now, so the same check runs again and takes the short way
        injectChosen(m_chosen);
    });
    connect(m_job.get(), &Task::failed, this, [this](QString reason) {
        setAbortable(false);
        say(QStringLiteral("Portal Runtime mods: the download failed (%1), no mods are added.").arg(reason), MessageLevel::Warning);
        finish();
    });
    setAbortable(true);
    m_job->start();
}
