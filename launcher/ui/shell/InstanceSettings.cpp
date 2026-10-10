// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSettings.h"

#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <cmath>

#include "Application.h"
#include "BaseInstance.h"
#include "HardwareInfo.h"
#include "Json.h"
#include "InstanceItem.h"
#include "ShellCatalog.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/Component.h"
#include "meta/Index.h"
#include "ShellWindow.h"
#include "SyncBackend.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

int snap(double value, int step)
{
    return static_cast<int>(std::round(value / step)) * step;
}

// Turns a group of settings into the instance's own, starting from what the
// instance was using a moment ago, so switching one value on does not quietly
// reset its neighbours to blank.
void takeOver(SettingsObject* settings, const QString& gate, const QStringList& keys)
{
    if (settings->get(gate).toBool())
        return;
    QVariantList current;
    for (const QString& key : keys)
        current.append(settings->get(key));
    settings->set(gate, true);
    for (int i = 0; i < keys.size(); i++)
        settings->set(keys.at(i), current.at(i));
}

const QStringList kMemoryKeys = { QStringLiteral("MinMemAlloc"), QStringLiteral("MaxMemAlloc"), QStringLiteral("PermGen"), QStringLiteral("LowMemWarning") };
const QStringList kWindowKeys = { QStringLiteral("LaunchMaximized"), QStringLiteral("MinecraftWinWidth"), QStringLiteral("MinecraftWinHeight") };
const QStringList kCommandKeys = { QStringLiteral("PreLoadCommand"), QStringLiteral("PreLaunchCommand"), QStringLiteral("WrapperCommand"),
                                   QStringLiteral("PostExitCommand") };
const QStringList kJavaArgKeys = { QStringLiteral("JvmArgs"), QStringLiteral("OptimizedGcArgs"), QStringLiteral("OptimizedGcPreset") };
const QStringList kEnvKeys = { QStringLiteral("Env") };
// Everything Portal Runtime keeps per instance sits behind one gate.
const QStringList kRuntimeKeys = { QStringLiteral("RuntimeBoost"),       QStringLiteral("RuntimeTunedJava"),
                                   QStringLiteral("RuntimeLaunchTiming"), QStringLiteral("RuntimeHighPerformanceGpu"),
                                   QStringLiteral("RuntimeProcessTuning"), QStringLiteral("RuntimeManagedMods"),
                                   QStringLiteral("RuntimeModTier"),      QStringLiteral("RuntimeKeepReady") };

}  // namespace

InstanceSettings::InstanceSettings(QObject* parent) : QObject(parent)
{
    if (Window* window = Window::active(); window && window->sync())
        connect(window->sync(), &SettingsSyncBackend::optionsChanged, this, &InstanceSettings::syncOptOutChanged);
}

QVariantMap InstanceSettings::syncOptOut() const
{
    Window* window = Window::active();
    return window && window->sync() && m_item ? window->sync()->optOutsFor(m_item->instanceId()) : QVariantMap();
}

void InstanceSettings::setSyncOptOut(const QString& key, bool out)
{
    Window* window = Window::active();
    if (window && window->sync() && m_item)
        window->sync()->setOptOut(m_item->instanceId(), key, out);
}

QObject* InstanceSettings::instance() const
{
    return m_item;
}

void InstanceSettings::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    emit instanceChanged();
    emit changed();
}

BaseInstance* InstanceSettings::base() const
{
    return m_item ? m_item->instance() : nullptr;
}

QString InstanceSettings::changeVersions(const QString& game, const QString& loader, const QString& version)
{
    auto* inst = qobject_cast<MinecraftInstance*>(base());
    if (!inst || !m_item || m_item->running() || m_item->launching())
        return tr("Stop the instance before changing versions.");
    const auto index = APPLICATION->metadataIndex();
    const QString uid = Catalog::loaderUid(loader);
    if (loader != QLatin1String("Vanilla") && uid.isEmpty())
        return tr("Choose a supported loader.");
    if (!index->get(QStringLiteral("net.minecraft"))->hasVersion(game))
        return tr("Choose a Minecraft version from the list.");
    if (!uid.isEmpty()) {
        const auto list = index->get(uid);
        if (!list->hasVersion(version))
            return tr("Choose a loader version from the list.");
        if (loader == QLatin1String("Forge") || loader == QLatin1String("NeoForge")) {
            bool matches = false;
            for (const auto& requirement : list->getVersion(version)->requiredSet())
                matches |= requirement.uid == QLatin1String("net.minecraft") && requirement.equalsVersion == game;
            if (!matches)
                return tr("That loader version does not support this Minecraft version.");
        } else if (!index->get(QStringLiteral("net.fabricmc.intermediary"))->hasVersion(game)) {
            return tr("This loader does not support that Minecraft version.");
        }
    }
    auto profile = inst->getPackProfile();
    if (profile->getCurrentTask())
        return tr("Wait for the instance components to finish updating, then try again.");
    const auto loaded = profile->reload(Net::Mode::Offline);
    if (!loaded)
        return loaded.error;
    const QStringList loaderIds = { QStringLiteral("net.minecraftforge"), QStringLiteral("net.neoforged"),
                                    QStringLiteral("net.fabricmc.fabric-loader"), QStringLiteral("org.quiltmc.quilt-loader"),
                                    QStringLiteral("com.mumfrey.liteloader") };
    for (const QString& id : loaderIds) {
        const auto component = profile->getComponent(id);
        if (component && (component->isCustom() || (id != uid && !component->isRemovable())))
            return tr("This instance has customized loader components. Review them in Advanced settings first.");
    }
    const auto intermediary = profile->getComponent(QStringLiteral("net.fabricmc.intermediary"));
    if (intermediary && intermediary->isCustom())
        return tr("This instance has customized mappings. Review them in Advanced settings first.");
    const auto minecraft = profile->getComponent(QStringLiteral("net.minecraft"));
    if (minecraft && minecraft->isCustom())
        return tr("This instance has a customized Minecraft component. Review it in Advanced settings first.");
    if (!profile->setComponentVersion(QStringLiteral("net.minecraft"), game))
        return tr("Could not change Minecraft. Check customized components in Advanced settings.");
    if ((loader == QLatin1String("Fabric") || loader == QLatin1String("Quilt")) &&
        !profile->setComponentVersion(QStringLiteral("net.fabricmc.intermediary"), game))
        return tr("Could not change the loader mappings.");
    if (!uid.isEmpty() && !profile->setComponentVersion(uid, version))
        return tr("Could not change the loader. Check customized components in Advanced settings.");
    for (const QString& other : loaderIds) {
        if (other != uid && profile->getComponent(other))
            profile->remove(other);
    }
    if (loader != QLatin1String("Fabric") && loader != QLatin1String("Quilt") && profile->getComponent(QStringLiteral("net.fabricmc.intermediary")))
        profile->remove(QStringLiteral("net.fabricmc.intermediary"));
    profile->saveNow();
    profile->resolve(Net::Mode::Online);
    m_item->refreshDetails(true);
    return {};
}

void InstanceSettings::put(const QString& key, const QVariant& value)
{
    if (BaseInstance* inst = base()) {
        inst->settings()->set(key, value);
        emit changed();
    }
}

bool InstanceSettings::has(const QString& name) const
{
    // Everything else the page can ask about has no setting behind it here.
    static const QSet<QString> real = { "notes", "memory", "java", "window", "gc", "commands", "worldBackups", "javaArguments", "environment", "boost" };
    return real.contains(name);
}

QString InstanceSettings::notes() const
{
    return base() ? base()->notes() : QString();
}

void InstanceSettings::setNotes(const QString& notes)
{
    if (base() && base()->notes() != notes) {
        base()->setNotes(notes);
        emit changed();
    }
}

int InstanceSettings::systemMemoryMb() const
{
    const int ram = static_cast<int>(HardwareInfo::totalRamMiB());
    return ram > 0 ? ram : 16384;
}

int InstanceSettings::ceilingFor(int systemMb)
{
    // A quarter of the RAM stays with the system.
    return std::max(2048, snap(systemMb * 0.75, 512));
}

int InstanceSettings::memoryCeilingMb() const
{
    return ceilingFor(systemMemoryMb());
}

int InstanceSettings::recommendedFor(int modCount, int systemMb)
{
    if (modCount < 0)
        return 4096;
    const int wanted = modCount > 600 ? 10240 : modCount > 150 ? 8192 : modCount > 0 ? 4096 : 2048;
    // Kept under half of the RAM so the PC stays usable while the game runs.
    return std::max(2048, std::min(wanted, snap(systemMb / 2.0, 512)));
}

int InstanceSettings::memoryRecommendedMb() const
{
    return recommendedFor(m_item ? m_item->modCount() : -1, systemMemoryMb());
}

int InstanceSettings::memoryDefaultMb() const
{
    return APPLICATION->settings()->get("MaxMemAlloc").toInt();
}

int InstanceSettings::memoryMb() const
{
    return base() ? base()->settings()->get("MaxMemAlloc").toInt() : memoryDefaultMb();
}

void InstanceSettings::setMemoryMb(int mb)
{
    BaseInstance* inst = base();
    if (!inst || mb == memoryMb())
        return;
    SettingsObject* settings = inst->settings();
    if (mb == memoryDefaultMb()) {
        settings->set(QStringLiteral("OverrideMemory"), false);
    } else {
        takeOver(settings, QStringLiteral("OverrideMemory"), kMemoryKeys);
        settings->set(QStringLiteral("MaxMemAlloc"), mb);
        // The game refuses to start with a minimum above the maximum.
        if (settings->get(QStringLiteral("MinMemAlloc")).toInt() > mb)
            settings->set(QStringLiteral("MinMemAlloc"), mb);
    }
    emit changed();
}

bool InstanceSettings::javaManaged() const
{
    BaseInstance* inst = base();
    if (!inst)
        return true;
    SettingsObject* settings = inst->settings();
    return !settings->get(QStringLiteral("OverrideJavaLocation")).toBool() || settings->get(QStringLiteral("AutomaticJava")).toBool();
}

void InstanceSettings::setJavaManaged(bool on)
{
    BaseInstance* inst = base();
    if (!inst)
        return;
    SettingsObject* settings = inst->settings();
    if (on) {
        settings->set(QStringLiteral("AutomaticJava"), true);
        settings->set(QStringLiteral("OverrideJavaLocation"), false);
    } else {
        const QString path = javaPath();
        settings->set(QStringLiteral("AutomaticJava"), false);
        settings->set(QStringLiteral("OverrideJavaLocation"), true);
        settings->set(QStringLiteral("JavaPath"), path);
    }
    emit changed();
}

QString InstanceSettings::javaManagedVersion() const
{
    BaseInstance* inst = base();
    const QString version = inst ? inst->settings()->get(QStringLiteral("JavaVersion")).toString() : QString();
    return version.isEmpty() ? tr("The right Java") : tr("Java %1").arg(version);
}

QString InstanceSettings::javaPath() const
{
    return base() ? base()->settings()->get(QStringLiteral("JavaPath")).toString() : QString();
}

void InstanceSettings::setJavaPath(const QString& path)
{
    BaseInstance* inst = base();
    if (!inst)
        return;
    SettingsObject* settings = inst->settings();
    settings->set(QStringLiteral("AutomaticJava"), false);
    settings->set(QStringLiteral("OverrideJavaLocation"), true);
    settings->set(QStringLiteral("JavaPath"), path);
    emit changed();
}

QVariantList InstanceSettings::javaInstalls()
{
    JavaInstallList* list = APPLICATION->javalist();
    auto read = [this, list] {
        QVariantList out;
        for (int i = 0; i < list->count(); i++) {
            const auto java = std::dynamic_pointer_cast<JavaInstall>(list->at(i));
            if (!java || java->path.isEmpty())
                continue;
            out.append(QVariantMap{ { "path", java->path }, { "label", tr("Java %1 (%2)").arg(java->id.toString(), java->arch) } });
        }
        if (out != m_javaInstalls) {
            m_javaInstalls = out;
            emit javaInstallsChanged();
        }
    };
    if (list->isLoaded()) {
        read();
    } else if (!m_javaAsked) {
        // The scan starts java to ask its version, so it only happens when the list is wanted.
        m_javaAsked = true;
        Task::Ptr task = list->getLoadTask();
        connect(task.get(), &Task::finished, this, read);
        task->start();
    }
    return m_javaInstalls;
}

bool InstanceSettings::fullscreen() const
{
    return base() && base()->settings()->get(QStringLiteral("LaunchMaximized")).toBool();
}

void InstanceSettings::setFullscreen(bool on)
{
    BaseInstance* inst = base();
    if (!inst || on == fullscreen())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideWindow"), kWindowKeys);
    inst->settings()->set(QStringLiteral("LaunchMaximized"), on);
    emit changed();
}

int InstanceSettings::windowWidth() const
{
    return base() ? base()->settings()->get(QStringLiteral("MinecraftWinWidth")).toInt() : 854;
}

void InstanceSettings::setWindowWidth(int width)
{
    BaseInstance* inst = base();
    if (!inst || width == windowWidth())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideWindow"), kWindowKeys);
    inst->settings()->set(QStringLiteral("MinecraftWinWidth"), width);
    emit changed();
}

int InstanceSettings::windowHeight() const
{
    return base() ? base()->settings()->get(QStringLiteral("MinecraftWinHeight")).toInt() : 480;
}

void InstanceSettings::setWindowHeight(int height)
{
    BaseInstance* inst = base();
    if (!inst || height == windowHeight())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideWindow"), kWindowKeys);
    inst->settings()->set(QStringLiteral("MinecraftWinHeight"), height);
    emit changed();
}

bool InstanceSettings::boostFrames() const
{
    return base() && base()->settings()->get(QStringLiteral("OptimizedGcArgs")).toBool();
}

void InstanceSettings::setBoostFrames(bool on)
{
    BaseInstance* inst = base();
    if (!inst || on == boostFrames())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideJavaArgs"), kJavaArgKeys);
    inst->settings()->set(QStringLiteral("OptimizedGcArgs"), on);
    emit changed();
}

bool InstanceSettings::boost() const
{
    return base() && base()->settings()->get(QStringLiteral("RuntimeBoost")).toBool();
}

void InstanceSettings::setBoost(bool on)
{
    BaseInstance* inst = base();
    if (!inst || on == boost())
        return;
    // The instance takes the runtime's switches over as they stand, then changes the one.
    takeOver(inst->settings(), QStringLiteral("OverrideRuntime"), kRuntimeKeys);
    inst->settings()->set(QStringLiteral("RuntimeBoost"), on);
    emit changed();
}

QString InstanceSettings::preLaunchCommand() const
{
    return base() ? base()->settings()->get(QStringLiteral("PreLaunchCommand")).toString() : QString();
}

void InstanceSettings::setPreLaunchCommand(const QString& command)
{
    BaseInstance* inst = base();
    if (!inst || command == preLaunchCommand())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideCommands"), kCommandKeys);
    inst->settings()->set(QStringLiteral("PreLaunchCommand"), command);
    emit changed();
}

QString InstanceSettings::wrapperCommand() const
{
    return base() ? base()->settings()->get(QStringLiteral("WrapperCommand")).toString() : QString();
}

void InstanceSettings::setWrapperCommand(const QString& command)
{
    BaseInstance* inst = base();
    if (!inst || command == wrapperCommand())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideCommands"), kCommandKeys);
    inst->settings()->set(QStringLiteral("WrapperCommand"), command);
    emit changed();
}

QString InstanceSettings::postExitCommand() const
{
    return base() ? base()->settings()->get(QStringLiteral("PostExitCommand")).toString() : QString();
}

void InstanceSettings::setPostExitCommand(const QString& command)
{
    BaseInstance* inst = base();
    if (!inst || command == postExitCommand())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideCommands"), kCommandKeys);
    inst->settings()->set(QStringLiteral("PostExitCommand"), command);
    emit changed();
}

QString InstanceSettings::jvmArgs() const
{
    return base() ? base()->settings()->get(QStringLiteral("JvmArgs")).toString() : QString();
}

QString InstanceSettings::jvmArgsDefault() const
{
    return APPLICATION->settings()->get("JvmArgs").toString();
}

void InstanceSettings::setJvmArgs(const QString& args)
{
    BaseInstance* inst = base();
    // One line: the launcher splits it the way a shell would.
    const QString clean = QString(args).replace(QLatin1Char('\n'), QLatin1Char(' ')).trimmed();
    if (!inst || clean == jvmArgs())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideJavaArgs"), kJavaArgKeys);
    inst->settings()->set(QStringLiteral("JvmArgs"), clean);
    emit changed();
}

int InstanceSettings::minMemoryMb() const
{
    return base() ? base()->settings()->get(QStringLiteral("MinMemAlloc")).toInt() : 512;
}

void InstanceSettings::setMinMemoryMb(int mb)
{
    BaseInstance* inst = base();
    // Never above what the game may use at most.
    const int bounded = std::clamp(mb, 256, std::max(256, memoryMb()));
    if (!inst || bounded == minMemoryMb())
        return;
    takeOver(inst->settings(), QStringLiteral("OverrideMemory"), kMemoryKeys);
    inst->settings()->set(QStringLiteral("MinMemAlloc"), bounded);
    emit changed();
}

bool InstanceSettings::skipJavaCheck() const
{
    return base() && base()->settings()->get(QStringLiteral("IgnoreJavaCompatibility")).toBool();
}

void InstanceSettings::setSkipJavaCheck(bool on)
{
    BaseInstance* inst = base();
    if (!inst || on == skipJavaCheck())
        return;
    // The check belongs to the choice of Java; taking it over keeps the Java the instance was using.
    takeOver(inst->settings(), QStringLiteral("OverrideJavaLocation"),
             { QStringLiteral("JavaPath"), QStringLiteral("IgnoreJavaCompatibility"), QStringLiteral("AutomaticJava") });
    inst->settings()->set(QStringLiteral("IgnoreJavaCompatibility"), on);
    emit changed();
}

QString InstanceSettings::environmentNameProblem(const QString& name)
{
    if (name.isEmpty())
        return tr("The variable needs a name.");
    if (name.contains(QLatin1Char('=')) || name.contains(QLatin1Char(' ')) || name.contains(QLatin1Char('\t')))
        return tr("A name cannot hold spaces or an equals sign.");
    if (name.at(0).isDigit())
        return tr("A name cannot start with a digit.");
    return {};
}

QString InstanceSettings::environmentWith(const QString& stored, const QString& name, const QString& value)
{
    QVariantMap map = Json::toMap(stored);
    if (value.isNull())
        map.remove(name);
    else
        map.insert(name, value);
    return Json::fromMap(map);
}

QVariantList InstanceSettings::environmentList(const QString& stored)
{
    QVariantList out;
    const QVariantMap map = Json::toMap(stored);
    for (auto it = map.begin(); it != map.end(); ++it)
        out.append(QVariantMap{ { "name", it.key() }, { "value", it.value().toString() } });
    return out;
}

QVariantList InstanceSettings::environment() const
{
    return base() ? environmentList(base()->settings()->get(QStringLiteral("Env")).toString()) : QVariantList();
}

QString InstanceSettings::setEnvironment(const QString& name, const QString& value)
{
    BaseInstance* inst = base();
    const QString clean = name.trimmed();
    const QString problem = environmentNameProblem(clean);
    if (!inst || !problem.isEmpty())
        return problem;
    SettingsObject* settings = inst->settings();
    takeOver(settings, QStringLiteral("OverrideEnv"), kEnvKeys);
    // Never null: an empty value still sets the variable.
    settings->set(QStringLiteral("Env"), environmentWith(settings->get(QStringLiteral("Env")).toString(), clean, value.isNull() ? QStringLiteral("") : value));
    emit changed();
    return {};
}

void InstanceSettings::removeEnvironment(const QString& name)
{
    BaseInstance* inst = base();
    if (!inst)
        return;
    SettingsObject* settings = inst->settings();
    takeOver(settings, QStringLiteral("OverrideEnv"), kEnvKeys);
    settings->set(QStringLiteral("Env"), environmentWith(settings->get(QStringLiteral("Env")).toString(), name, QString()));
    emit changed();
}

bool InstanceSettings::backupOnLaunch() const
{
    return base() && base()->settings()->get(QStringLiteral("BackupWorldsOnLaunch")).toBool();
}

void InstanceSettings::setBackupOnLaunch(bool on)
{
    if (base() && on != backupOnLaunch())
        put(QStringLiteral("BackupWorldsOnLaunch"), on);
}

int InstanceSettings::backupKeep() const
{
    return base() ? base()->settings()->get(QStringLiteral("WorldBackupKeep")).toInt() : 3;
}

void InstanceSettings::setBackupKeep(int keep)
{
    if (base() && keep != backupKeep())
        put(QStringLiteral("WorldBackupKeep"), keep);
}

}  // namespace Portal
