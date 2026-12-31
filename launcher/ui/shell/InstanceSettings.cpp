// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSettings.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

#include "Application.h"
#include "BaseInstance.h"
#include "CrashWatch.h"
#include "HardwareInfo.h"
#include "InstanceComponents.h"
#include "InstanceItem.h"
#include "Json.h"
#include "portalaccount/PlayLedger.h"
#include "ShellWindow.h"
#include "SyncBackend.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "minecraft/MinecraftInstance.h"
#include "portalsettings/SettingsCatalog.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

using PortalSettings::CatalogEntry;
using PortalSettings::instanceCatalog;

int snap(double value, int step)
{
    return static_cast<int>(std::round(value / step)) * step;
}

// A scripted run must not open dialogs.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

const CatalogEntry* entryById(const QString& id)
{
    for (const CatalogEntry& entry : instanceCatalog()) {
        if (id == QLatin1String(entry.id))
            return &entry;
    }
    return nullptr;
}

bool onThisPlatform(const CatalogEntry& entry)
{
#ifdef Q_OS_LINUX
    Q_UNUSED(entry);
    return true;
#else
    return entry.platform == PortalSettings::Platform::Any;
#endif
}

// Everything Portal Runtime keeps per instance sits behind one gate.
const QString kRuntimeGate = QStringLiteral("OverrideRuntime");
const QStringList kRuntimeKeys = { QStringLiteral("RuntimeBoost"),         QStringLiteral("RuntimeTunedJava"),
                                   QStringLiteral("RuntimeLaunchTiming"),  QStringLiteral("RuntimeHighPerformanceGpu"),
                                   QStringLiteral("RuntimeProcessTuning"), QStringLiteral("RuntimeManagedMods"),
                                   QStringLiteral("RuntimeModTier"),       QStringLiteral("RuntimeKeepReady") };
const QString kJavaGate = QStringLiteral("OverrideJavaLocation");

// The launcher settings whose change is a change of some instance's default.
const QSet<QString>& inheritedIds()
{
    static const QSet<QString> ids = [] {
        QSet<QString> out;
        for (const CatalogEntry& entry : instanceCatalog()) {
            if (entry.gate[0] != '\0')
                out.insert(QString::fromLatin1(entry.id));
        }
        for (const QString& key : kRuntimeKeys)
            out.insert(key);
        out.insert(QStringLiteral("AutomaticJavaSwitch"));
        return out;
    }();
    return ids;
}

}  // namespace

InstanceSettings::InstanceSettings(QObject* parent) : QObject(parent), m_components(new InstanceComponents(this))
{
    if (Window* window = Window::active(); window && window->sync())
        connect(window->sync(), &SettingsSyncBackend::optionsChanged, this, &InstanceSettings::syncOptOutChanged);
    // A default changed in Settings: every row that follows it reads differently now.
    connect(APPLICATION->settings(), &SettingsObject::SettingChanged, this, [this](const Setting& setting, const QVariant&) {
        if (inheritedIds().contains(setting.id()))
            touch();
    });
    // The boost can be left off after a crash while this page is open.
    connect(CrashWatch::get(), &CrashWatch::changed, this, [this](const QString& id) {
        if (m_item && m_item->instanceId() == id)
            touch();
    });
    connect(APPLICATION->settings(), &SettingsObject::settingReset, this, [this](const Setting& setting) {
        if (inheritedIds().contains(setting.id()))
            touch();
    });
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
    m_components->setInstance(item);
    emit instanceChanged();
    touch();
}

QObject* InstanceSettings::components() const
{
    return m_components;
}

BaseInstance* InstanceSettings::base() const
{
    return m_item ? m_item->instance() : nullptr;
}

void InstanceSettings::touch()
{
    m_fresh = false;
    emit changed();
}

// ---- The table

PortalSettings::InheritStore InstanceSettings::store() const
{
    SettingsObject* mine = base() ? base()->settings() : nullptr;
    SettingsObject* launcher = APPLICATION->settings();
    return { [mine](const QString& id) { return mine && mine->contains(id) ? mine->get(id) : QVariant(); },
             [launcher](const QString& id) { return launcher->contains(id) ? launcher->get(id) : QVariant(); },
             [mine](const QString& id, const QVariant& value) {
                 if (mine)
                     mine->set(id, value);
             },
             [mine](const QString& id) {
                 if (mine)
                     mine->reset(id);
             } };
}

QVariant InstanceSettings::stored(const QString& id) const
{
    return store().own(id);
}

void InstanceSettings::putOwn(const QString& id, const QVariant& value)
{
    if (!base())
        return;
    const CatalogEntry* entry = entryById(id);
    const QString gate = entry ? QString::fromLatin1(entry->gate) : QString();
    PortalSettings::setOwn(store(), gate, PortalSettings::gateIds(instanceCatalog(), gate), id, value);
    touch();
}

QVariantMap InstanceSettings::values() const
{
    if (m_fresh)
        return m_values;
    m_values.clear();
    m_inherited.clear();
    m_own.clear();
    if (base()) {
        const PortalSettings::InheritStore s = store();
        for (const CatalogEntry& entry : instanceCatalog()) {
            const QString id = QString::fromLatin1(entry.id);
            const QString gate = QString::fromLatin1(entry.gate);
            const QVariant mine = s.own(id);
            if (!mine.isValid() || !onThisPlatform(entry))
                continue;
            const QString key = QString::fromLatin1(entry.key);
            m_values.insert(key, PortalSettings::toPage(entry, mine));
            if (!gate.isEmpty()) {
                m_inherited.insert(key, PortalSettings::toPage(entry, s.base(id)));
                m_own.insert(key, PortalSettings::isOwn(s, gate, { id }));
            }
        }
        m_own.insert(QStringLiteral("java"), !javaManaged());
        m_own.insert(QStringLiteral("boost"), boostOwn());
    }
    m_fresh = true;
    return m_values;
}

QVariantMap InstanceSettings::inherited() const
{
    values();
    return m_inherited;
}

QVariantMap InstanceSettings::own() const
{
    values();
    return m_own;
}

QVariantMap InstanceSettings::levels() const
{
    return PortalSettings::levels(instanceCatalog(), { QStringLiteral("components"), QStringLiteral("syncKinds") });
}

void InstanceSettings::set(const QString& key, const QVariant& value)
{
    const CatalogEntry* entry = PortalSettings::findEntry(instanceCatalog(), key);
    if (!entry || !base())
        return;
    QVariant next = PortalSettings::toStored(*entry, value);
    if (!next.isValid())
        return;
    const QString id = QString::fromLatin1(entry->id);
    if (key == QLatin1String("minMemoryMb")) {
        // Never above what the game may use at most: the launcher refuses such a start.
        next = std::min(next.toInt(), std::max(128, memoryMb()));
    } else if (key == QLatin1String("memoryMb")) {
        setMemoryMb(next.toInt());
        return;
    }
    // An id left behind would go on choosing the account by itself.
    if (key == QLatin1String("ownAccount") && !next.toBool())
        base()->settings()->reset(QStringLiteral("InstanceAccountId"));
    if (next == stored(id))
        return;
    // The Java check sits behind the same gate as the choice of Java. Switching the check
    // must not turn a Java the launcher looks after into one picked by hand.
    const bool managed = id == QLatin1String("IgnoreJavaCompatibility") && javaManaged();
    putOwn(id, next);
    if (managed && stored(kJavaGate).toBool())
        base()->settings()->set(QStringLiteral("AutomaticJava"), true);
    touch();
}

void InstanceSettings::resetOwn(const QStringList& keys)
{
    if (!base())
        return;
    const PortalSettings::InheritStore s = store();
    for (const QString& key : keys) {
        if (key == QLatin1String("java")) {
            setJavaManaged(true);
        } else if (key == QLatin1String("boost")) {
            PortalSettings::resetOwn(s, kRuntimeGate, kRuntimeKeys, { QStringLiteral("RuntimeBoost") });
        } else if (const CatalogEntry* entry = PortalSettings::findEntry(instanceCatalog(), key)) {
            const QString gate = QString::fromLatin1(entry->gate);
            PortalSettings::resetOwn(s, gate, PortalSettings::gateIds(instanceCatalog(), gate), { QString::fromLatin1(entry->id) });
        }
    }
    // The most memory going back to the default can leave the instance's own starting memory above it.
    const int most = stored(QStringLiteral("MaxMemAlloc")).toInt();
    if (most > 0 && stored(QStringLiteral("MinMemAlloc")).toInt() > most)
        putOwn(QStringLiteral("MinMemAlloc"), most);
    touch();
}

bool InstanceSettings::has(const QString& name) const
{
    // Starting straight into a world needs a game new enough to take the request.
    if (name == QLatin1String("joinWorld")) {
        auto* inst = dynamic_cast<MinecraftInstance*>(base());
        return inst && inst->traits().contains(QStringLiteral("feature:is_quick_play_singleplayer"));
    }
    // Everything else the page can ask about has no setting behind it here.
    static const QSet<QString> real = { "notes",       "memory",        "java",    "window",     "gc",      "commands",   "worldBackups",
                                        "javaArguments", "environment", "boost",   "console",    "join",    "account",    "components",
                                        "playTime",    "compatibility", "dataPacks" };
    return real.contains(name);
}

// ---- Notes, memory

QString InstanceSettings::notes() const
{
    return base() ? base()->notes() : QString();
}

void InstanceSettings::setNotes(const QString& notes)
{
    if (base() && base()->notes() != notes) {
        base()->setNotes(notes);
        touch();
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
    return base() ? stored(QStringLiteral("MaxMemAlloc")).toInt() : memoryDefaultMb();
}

void InstanceSettings::setMemoryMb(int mb)
{
    if (!base() || mb == memoryMb())
        return;
    // The game refuses to start with a minimum above the maximum, so the minimum gives way first.
    if (stored(QStringLiteral("MinMemAlloc")).toInt() > mb)
        putOwn(QStringLiteral("MinMemAlloc"), mb);
    putOwn(QStringLiteral("MaxMemAlloc"), mb);
}

int InstanceSettings::minMemoryMb() const
{
    return base() ? stored(QStringLiteral("MinMemAlloc")).toInt() : 512;
}

void InstanceSettings::setMinMemoryMb(int mb)
{
    set(QStringLiteral("minMemoryMb"), mb);
}

// ---- Java

bool InstanceSettings::javaManaged() const
{
    BaseInstance* inst = base();
    if (!inst)
        return true;
    SettingsObject* settings = inst->settings();
    return !settings->get(kJavaGate).toBool() || settings->get(QStringLiteral("AutomaticJava")).toBool();
}

void InstanceSettings::setJavaManaged(bool on)
{
    BaseInstance* inst = base();
    if (!inst || on == javaManaged())
        return;
    SettingsObject* settings = inst->settings();
    if (on) {
        settings->set(QStringLiteral("AutomaticJava"), true);
        // The gate also holds the Java check; it stays on only while that is the instance's own.
        PortalSettings::resetOwn(store(), kJavaGate, PortalSettings::gateIds(instanceCatalog(), kJavaGate), { QStringLiteral("JavaPath") });
    } else {
        chooseJava(javaPath());
    }
    touch();
}

QString InstanceSettings::javaManagedVersion() const
{
    BaseInstance* inst = base();
    const QString version = inst ? inst->settings()->get(QStringLiteral("JavaVersion")).toString() : QString();
    return version.isEmpty() ? tr("The right Java") : tr("Java %1").arg(version);
}

QString InstanceSettings::javaDefaultText() const
{
    SettingsObject* launcher = APPLICATION->settings();
    if (launcher->get("AutomaticJavaSwitch").toBool())
        return tr("managed by Portal");
    const QString path = launcher->get("JavaPath").toString();
    if (path.isEmpty())
        return tr("not chosen");
    // The version says more than a long path does; the path is in Settings for whoever wants it.
    const QString version = launcher->get("JavaVersion").toString();
    if (!version.isEmpty())
        return tr("Java %1").arg(version);
    // javaw.exe says nothing; the folder it sits in (java-runtime-delta, jdk-21) does.
    QDir dir = QFileInfo(path).dir();
    if (dir.dirName().compare(QLatin1String("bin"), Qt::CaseInsensitive) == 0)
        dir.cdUp();
    return dir.dirName().isEmpty() ? QFileInfo(path).fileName() : dir.dirName();
}

QString InstanceSettings::javaPath() const
{
    return base() ? base()->settings()->get(QStringLiteral("JavaPath")).toString() : QString();
}

void InstanceSettings::setJavaPath(const QString& path)
{
    BaseInstance* inst = base();
    if (!inst || path.isEmpty())
        return;
    chooseJava(QDir::fromNativeSeparators(path));
    touch();
}

// The path stays the instance's own even when it is the launcher's: this row is own by being chosen, not by its value.
void InstanceSettings::chooseJava(const QString& path)
{
    SettingsObject* settings = base()->settings();
    // The Java check behind the same switch goes on following the launcher unless it was the instance's own already.
    if (!settings->get(kJavaGate).toBool())
        settings->reset(QStringLiteral("IgnoreJavaCompatibility"));
    settings->set(QStringLiteral("AutomaticJava"), false);
    settings->set(QStringLiteral("JavaPath"), path);
    settings->set(kJavaGate, true);
}

void InstanceSettings::browseJava()
{
    if (scripted() || !base())
        return;
    const QString now = javaPath();
    const QString file = QFileDialog::getOpenFileName(nullptr, tr("Choose a Java program"), now.isEmpty() ? APPLICATION->javaPath() : QFileInfo(now).absolutePath(),
#ifdef Q_OS_WIN
                                                      tr("Java (javaw.exe java.exe)")
#else
                                                      tr("Java (java)")
#endif
    );
    if (!file.isEmpty())
        setJavaPath(file);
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
    } else if (!m_javaAsked && !scripted()) {
        // The scan starts java to ask its version, so it only happens when the list is wanted.
        m_javaAsked = true;
        Task::Ptr task = list->getLoadTask();
        connect(task.get(), &Task::finished, this, [this, read] {
            read();
            // The search is over even when it found what the list already had.
            emit javaInstallsChanged();
        });
        task->start();
        // Said after the binding that asked has finished reading.
        QMetaObject::invokeMethod(this, &InstanceSettings::javaInstallsChanged, Qt::QueuedConnection);
    }
    return m_javaInstalls;
}

bool InstanceSettings::javaScanning() const
{
    JavaInstallList* list = APPLICATION->javalist();
    return m_javaAsked && list && !list->isLoaded();
}

bool InstanceSettings::javaMissing() const
{
    // Only a Java picked for this instance can be missing; the launcher's own choice is Settings' to say.
    if (!base() || javaManaged())
        return false;
    const QString path = javaPath();
    if (path.isEmpty())
        return false;
    // A bare name ("javaw") is looked for on the PATH, as the launch does.
    if (QFileInfo(path).isAbsolute())
        return !QFileInfo(path).isFile();
    return QStandardPaths::findExecutable(path).isEmpty();
}

bool InstanceSettings::skipJavaCheck() const
{
    return base() && stored(QStringLiteral("IgnoreJavaCompatibility")).toBool();
}

void InstanceSettings::setSkipJavaCheck(bool on)
{
    set(QStringLiteral("skipJavaCheck"), on);
}

QString InstanceSettings::jvmArgs() const
{
    return base() ? stored(QStringLiteral("JvmArgs")).toString() : QString();
}

QString InstanceSettings::jvmArgsDefault() const
{
    return APPLICATION->settings()->get("JvmArgs").toString();
}

void InstanceSettings::setJvmArgs(const QString& args)
{
    set(QStringLiteral("javaArguments"), args);
}

// ---- Window, log, where Play goes

bool InstanceSettings::fullscreen() const
{
    return base() && stored(QStringLiteral("LaunchMaximized")).toBool();
}

void InstanceSettings::setFullscreen(bool on)
{
    set(QStringLiteral("maximized"), on);
}

int InstanceSettings::windowWidth() const
{
    return base() ? stored(QStringLiteral("MinecraftWinWidth")).toInt() : 854;
}

void InstanceSettings::setWindowWidth(int width)
{
    set(QStringLiteral("windowWidth"), width);
}

int InstanceSettings::windowHeight() const
{
    return base() ? stored(QStringLiteral("MinecraftWinHeight")).toInt() : 480;
}

void InstanceSettings::setWindowHeight(int height)
{
    set(QStringLiteral("windowHeight"), height);
}

QString InstanceSettings::consoleModeOf(bool always, bool onError)
{
    return always ? QStringLiteral("always") : onError ? QStringLiteral("crash") : QStringLiteral("never");
}

QString InstanceSettings::consoleMode() const
{
    if (!base())
        return consoleModeDefault();
    return consoleModeOf(stored(QStringLiteral("ShowConsole")).toBool(), stored(QStringLiteral("ShowConsoleOnError")).toBool());
}

QString InstanceSettings::consoleModeDefault() const
{
    SettingsObject* launcher = APPLICATION->settings();
    return consoleModeOf(launcher->get("ShowConsole").toBool(), launcher->get("ShowConsoleOnError").toBool());
}

void InstanceSettings::setConsoleMode(const QString& mode)
{
    if (!base() || mode == consoleMode())
        return;
    const bool always = mode == QLatin1String("always");
    const bool crash = mode == QLatin1String("crash");
    const QString gate = QStringLiteral("OverrideConsole");
    const QStringList ids = PortalSettings::gateIds(instanceCatalog(), gate);
    const PortalSettings::InheritStore s = store();
    PortalSettings::setOwn(s, gate, ids, QStringLiteral("ShowConsole"), always);
    PortalSettings::setOwn(s, gate, ids, QStringLiteral("ShowConsoleOnError"), crash);
    touch();
}

QString InstanceSettings::joinKind() const
{
    if (!base() || !stored(QStringLiteral("JoinServerOnLaunch")).toBool())
        return {};
    if (!stored(QStringLiteral("JoinServerOnLaunchAddress")).toString().isEmpty())
        return QStringLiteral("server");
    return stored(QStringLiteral("JoinWorldOnLaunch")).toString().isEmpty() ? QStringLiteral("server") : QStringLiteral("world");
}

// The launcher reads the address first and the world second, so only one of the two is kept.
void InstanceSettings::setJoinKind(const QString& kind)
{
    BaseInstance* inst = base();
    if (!inst || kind == joinKind())
        return;
    SettingsObject* settings = inst->settings();
    settings->set(QStringLiteral("JoinServerOnLaunch"), !kind.isEmpty());
    if (kind != QLatin1String("server"))
        settings->reset(QStringLiteral("JoinServerOnLaunchAddress"));
    if (kind != QLatin1String("world"))
        settings->reset(QStringLiteral("JoinWorldOnLaunch"));
    touch();
}

// ---- Performance

bool InstanceSettings::boostFrames() const
{
    return base() && stored(QStringLiteral("OptimizedGcArgs")).toBool();
}

void InstanceSettings::setBoostFrames(bool on)
{
    set(QStringLiteral("gcTuning"), on);
}

bool InstanceSettings::boost() const
{
    return base() && stored(QStringLiteral("RuntimeBoost")).toBool();
}

bool InstanceSettings::boostDefault() const
{
    return APPLICATION->settings()->contains("RuntimeBoost") && APPLICATION->settings()->get("RuntimeBoost").toBool();
}

bool InstanceSettings::boostOwn() const
{
    return base() && PortalSettings::isOwn(store(), kRuntimeGate, { QStringLiteral("RuntimeBoost") });
}

void InstanceSettings::setBoost(bool on)
{
    if (!base() || on == boost())
        return;
    // The instance takes the runtime's switches over as they stand, then changes the one.
    PortalSettings::setOwn(store(), kRuntimeGate, kRuntimeKeys, QStringLiteral("RuntimeBoost"), on);
    if (on)
        PortalAccount::PlayLedger::count(QStringLiteral("boost.on"));
    touch();
}

void InstanceSettings::leaveBoostOff(BaseInstance* instance)
{
    SettingsObject* mine = instance->settings();
    SettingsObject* launcher = APPLICATION->settings();
    const PortalSettings::InheritStore s{ [mine](const QString& id) { return mine->contains(id) ? mine->get(id) : QVariant(); },
                                          [launcher](const QString& id) { return launcher->contains(id) ? launcher->get(id) : QVariant(); },
                                          [mine](const QString& id, const QVariant& value) { mine->set(id, value); },
                                          [mine](const QString& id) { mine->reset(id); } };
    PortalSettings::setOwn(s, kRuntimeGate, kRuntimeKeys, QStringLiteral("RuntimeBoost"), false);
}

bool InstanceSettings::useFastChip()
{
    const QString id = QStringLiteral("RuntimeHighPerformanceGpu");
    if (!base() || base()->settings()->get(id).toBool())
        return false;
    PortalSettings::setOwn(store(), kRuntimeGate, kRuntimeKeys, id, true);
    touch();
    return true;
}

void InstanceSettings::leaveChip()
{
    if (!base())
        return;
    PortalSettings::setOwn(store(), kRuntimeGate, kRuntimeKeys, QStringLiteral("RuntimeHighPerformanceGpu"), false);
    touch();
}

// ---- Commands and variables

QString InstanceSettings::preLaunchCommand() const
{
    return base() ? stored(QStringLiteral("PreLaunchCommand")).toString() : QString();
}

void InstanceSettings::setPreLaunchCommand(const QString& command)
{
    set(QStringLiteral("preLaunchCommand"), command);
}

QString InstanceSettings::wrapperCommand() const
{
    return base() ? stored(QStringLiteral("WrapperCommand")).toString() : QString();
}

void InstanceSettings::setWrapperCommand(const QString& command)
{
    set(QStringLiteral("wrapperCommand"), command);
}

QString InstanceSettings::postExitCommand() const
{
    return base() ? stored(QStringLiteral("PostExitCommand")).toString() : QString();
}

void InstanceSettings::setPostExitCommand(const QString& command)
{
    set(QStringLiteral("postExitCommand"), command);
}

QString InstanceSettings::environmentNameProblem(const QString& name)
{
    if (name.isEmpty())
        return tr("The variable needs a name.");
    if (name.contains(QLatin1Char('=')) || name.contains(QLatin1Char(' ')) || name.contains(QLatin1Char('\t')))
        return tr("A name cannot hold spaces or an equals sign.");
    if (name.at(0).isDigit())
        return tr("A name cannot start with a digit.");
    for (const QChar c : name) {
        if (c.isSpace() || c.category() == QChar::Other_Control || c.isNull())
            return tr("A name cannot hold spaces or an equals sign.");
    }
    return {};
}

QString InstanceSettings::environmentValueProblem(const QString& value)
{
    for (const QChar c : value) {
        if (c.isNull() || c == QLatin1Char('\n') || c == QLatin1Char('\r'))
            return tr("A value has to fit on one line.");
    }
    // Windows takes 32767 characters for all of them together.
    return value.size() > 16384 ? tr("This value is too long.") : QString();
}

QString InstanceSettings::environmentWith(const QString& stored, const QString& name, const QString& value)
{
    QVariantMap map = Json::toMap(stored);
#ifdef Q_OS_WIN
    // Path and PATH are one variable on Windows, and only one of them would reach the game.
    for (const QString& other : map.keys()) {
        if (!value.isNull() && other != name && other.compare(name, Qt::CaseInsensitive) == 0)
            map.remove(other);
    }
#endif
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
    return base() ? environmentList(stored(QStringLiteral("Env")).toString()) : QVariantList();
}

QVariantList InstanceSettings::environmentDefault() const
{
    return environmentList(APPLICATION->settings()->get("Env").toString());
}

QString InstanceSettings::setEnvironment(const QString& name, const QString& value)
{
    const QString clean = name.trimmed();
    QString problem = environmentNameProblem(clean);
    if (problem.isEmpty())
        problem = environmentValueProblem(value);
    if (!base() || !problem.isEmpty())
        return problem;
    // Never null: an empty value still sets the variable.
    putOwn(QStringLiteral("Env"), environmentWith(stored(QStringLiteral("Env")).toString(), clean, value.isNull() ? QStringLiteral("") : value));
    return {};
}

void InstanceSettings::removeEnvironment(const QString& name)
{
    if (base())
        putOwn(QStringLiteral("Env"), environmentWith(stored(QStringLiteral("Env")).toString(), name, QString()));
}

// ---- Backups, data packs

bool InstanceSettings::backupOnLaunch() const
{
    return base() && base()->settings()->get(QStringLiteral("BackupWorldsOnLaunch")).toBool();
}

void InstanceSettings::setBackupOnLaunch(bool on)
{
    if (base() && on != backupOnLaunch()) {
        base()->settings()->set(QStringLiteral("BackupWorldsOnLaunch"), on);
        touch();
    }
}

int InstanceSettings::backupKeep() const
{
    return base() ? base()->settings()->get(QStringLiteral("WorldBackupKeep")).toInt() : 3;
}

void InstanceSettings::setBackupKeep(int keep)
{
    if (base() && keep != backupKeep()) {
        base()->settings()->set(QStringLiteral("WorldBackupKeep"), keep);
        touch();
    }
}

void InstanceSettings::browseDataPacks()
{
    BaseInstance* inst = base();
    if (scripted() || !inst)
        return;
    const QDir game(inst->gameRoot());
    const QString now = stored(QStringLiteral("GlobalDataPacksPath")).toString();
    const QString picked = QFileDialog::getExistingDirectory(nullptr, tr("Choose the data packs folder"), now.isEmpty() ? game.absolutePath() : game.absoluteFilePath(now));
    if (picked.isEmpty())
        return;
    // Kept relative while it is inside the game folder, so the instance can be moved or shared.
    const QString relative = game.relativeFilePath(picked);
    set(QStringLiteral("dataPacksPath"), relative.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(relative) ? picked : relative);
}

}  // namespace Portal
