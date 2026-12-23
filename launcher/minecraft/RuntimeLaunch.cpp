// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Minecraft Launcher
 */

#include "RuntimeLaunch.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
#include <QUuid>

#include "AgentWorld.h"
#include <algorithm>

#include "Application.h"
#include "Commandline.h"
#include "FileSystem.h"
#include "HardwareInfo.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/ShaderPackFolderModel.h"
#include "minecraft/runtime/GpuAdapters.h"
#include "minecraft/runtime/LaunchStore.h"
#include "onboarding/MemoryAdvice.h"
#include "playflow/ProvedMods.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

RuntimeSwitches RuntimeSwitches::read(SettingsObject* settings)
{
    RuntimeSwitches out;
    out.boost = settings->get("RuntimeBoost").toBool();
    out.tunedJava = settings->get("RuntimeTunedJava").toBool();
    out.launchTiming = settings->get("RuntimeLaunchTiming").toBool();
    out.highPerformanceGpu = settings->get("RuntimeHighPerformanceGpu").toBool();
    out.processTuning = settings->get("RuntimeProcessTuning").toBool();
    out.managedMods = settings->get("RuntimeManagedMods").toBool();
    out.tier = Runtime::modTierFromId(settings->get("RuntimeModTier").toString()).value_or(Runtime::ModTier::Safe);
    out.keepReady = settings->get("RuntimeKeepReady").toBool();
    out.framesFile = settings->get("RuntimeFramesFile").toString().trimmed();
    return out;
}

RuntimeLaunch::RuntimeLaunch(MinecraftInstance* instance, const RuntimeSwitches& switches, bool warm)
    : QObject(nullptr), m_instance(instance), m_switches(switches), m_warm(warm)
{
    // Known from the start, so the launch log can take it out before anything is written that holds it.
    m_gateToken = QUuid::createUuid().toString(QUuid::Id128);
}

QString RuntimeLaunch::dataDir(const QString& sub)
{
    return FS::PathCombine(APPLICATION->dataRoot(), "portal", sub);
}

Runtime::Loader RuntimeLaunch::loaderOf(MinecraftInstance* instance, QString* loaderVersion, QString* mcVersion)
{
    auto* profile = instance->getPackProfile();
    if (mcVersion)
        *mcVersion = profile->getComponentVersion("net.minecraft");

    struct Known {
        const char* uid;
        Runtime::Loader loader;
    };
    static const Known known[] = {
        { "net.neoforged", Runtime::Loader::NeoForge },
        { "net.minecraftforge", Runtime::Loader::Forge },
        { "net.fabricmc.fabric-loader", Runtime::Loader::Fabric },
        { "org.quiltmc.quilt-loader", Runtime::Loader::Quilt },
    };
    for (const auto& entry : known) {
        auto component = profile->getComponent(QString::fromLatin1(entry.uid));
        if (component && component->isEnabled()) {
            if (loaderVersion)
                *loaderVersion = component->getVersion();
            return entry.loader;
        }
    }
    if (loaderVersion)
        loaderVersion->clear();
    return Runtime::Loader::Vanilla;
}

Runtime::JvmFacts RuntimeLaunch::jvmFactsOf(MinecraftInstance* instance, bool modsRead)
{
    Runtime::JvmFacts facts;
    auto* settings = instance->settings();
    facts.loader = loaderOf(instance, nullptr, &facts.minecraftVersion);
    facts.javaMajor = instance->getJavaVersion().major();
    facts.javaVendor = settings->get("JavaVendor").toString();
    facts.physicalRamMiB = static_cast<qint64>(HardwareInfo::totalRamMiB());
    facts.logicalCores = QThread::idealThreadCount();
    Runtime::SystemCpuTopology topology;
    facts.performanceCores = Runtime::ProcessTuning::performanceCoreCount(topology.cpuSets());
    Runtime::DxgiAdapters adapters;
    facts.gpuVendor = Runtime::analyzeAdapters(adapters.adapters()).primaryVendor();
    facts.userArgs = Commandline::splitArgs(settings->get("JvmArgs").toString());
    if (settings->get("OverrideMemory").toBool()) {
        // memory this instance chose for itself is the user's call, same as typing -Xmx
        const int min = settings->get("MinMemAlloc").toInt();
        const int max = settings->get("MaxMemAlloc").toInt();
        facts.userArgs << QStringLiteral("-Xms%1m").arg(std::min(min, max)) << QStringLiteral("-Xmx%1m").arg(std::max(min, max));
    }
    if (modsRead) {
        for (const auto* mod : instance->loaderModList()->allMods()) {
            if (mod->enabled())
                ++facts.modCount;
        }
        facts.shaderPacks = instance->shaderPackList()->size() > 0;
    } else {
        facts.modCount = static_cast<int>(QDir(instance->modsRoot()).entryList({ QStringLiteral("*.jar") }, QDir::Files).size());
        facts.shaderPacks = !QDir(instance->shaderPacksDir()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot);
    }
    return facts;
}

Runtime::JvmOptions RuntimeLaunch::jvmOptionsOf(MinecraftInstance* instance)
{
    Runtime::JvmOptions options;
    if (instance->settings()->get("OverrideMemory").toBool())
        return options;  // it is in the arguments already, see jvmFactsOf
    const auto most = APPLICATION->settings()->getSetting("MaxMemAlloc");
    if (most && Onboarding::memoryWasChosen(most->get().toInt(), most->defValue().toInt(), APPLICATION->settings()->get("MemoryByPortal").toInt()))
        options.maxHeapCapMiB = most->get().toInt();
    return options;
}

quint64 RuntimeLaunch::expectedHeapMiB(MinecraftInstance* instance)
{
    auto* settings = instance->settings();
    const quint64 set = std::max(settings->get("MinMemAlloc").toULongLong(), settings->get("MaxMemAlloc").toULongLong());
    const RuntimeSwitches switches = RuntimeSwitches::read(settings);
    if (!switches.boost || !switches.tunedJava || !instance->loadedPackProfile())
        return set;
    const qint64 expected = Runtime::JvmPolicy::expectedHeapMiB(jvmFactsOf(instance, false), jvmOptionsOf(instance));
    return expected > 0 ? static_cast<quint64>(expected) : set;
}

void RuntimeLaunch::setJvmPlan(const Runtime::JvmPlan& plan)
{
    m_jvmPlan = plan;
    m_hasJvmPlan = true;
    m_tunedJava = m_switches.tunedJava;
}

void RuntimeLaunch::setInjection(const Runtime::InjectionPlan& plan)
{
    m_injectionJvmArgs = plan.jvmArgs;
    m_gameParameters = plan.programArgs;
}

QString RuntimeLaunch::buildAgentSpec(const QString& jarPath,
                                      bool timeline,
                                      const QString& bridgeDir,
                                      const QString& framesFile,
                                      const QString& gateToken,
                                      int gatePort,
                                      QStringList* problems)
{
    // the JVM reads its command line in the local code page, so a folder that does not fit gets its short name
    auto local = [](const QString& path) {
#ifdef Q_OS_WIN
        return FS::getPathNameInLocal8bit(path);
#else
        return path;
#endif
    };
    // the agent argument is split at commas, so a path with one cannot be passed
    auto usable = [problems](const QString& what, const QString& path) {
        if (path.contains(QLatin1Char(','))) {
            if (problems)
                problems->append(QStringLiteral("%1 has a comma in its path and cannot be given to the agent: %2").arg(what, path));
            return false;
        }
        return true;
    };

    QStringList options;
    options << (timeline ? QStringLiteral("timeline=on") : QStringLiteral("timeline=off"));
    if (!bridgeDir.isEmpty()) {
        const QString dir = QDir::toNativeSeparators(local(bridgeDir));
        if (usable(QStringLiteral("The agent folder"), dir))
            options << QStringLiteral("bridgeDir=") + dir;
    }
    if (!framesFile.isEmpty()) {
        // the file may not exist yet, so only its folder is converted
        const QFileInfo info(framesFile);
        const QString file = QDir::toNativeSeparators(local(info.absolutePath()) + QLatin1Char('/') + info.fileName());
        if (usable(QStringLiteral("The frame file"), file))
            options << QStringLiteral("frames=") + file;
    }
    if (!gateToken.isEmpty() && gatePort > 0) {
        // a forgotten warm game ends after four hours instead of opening a window nobody asked for
        options << QStringLiteral("gate=") + gateToken << QStringLiteral("gatePort=") + QString::number(gatePort)
                << QStringLiteral("gateTimeout=14400") << QStringLiteral("gateExpire=exit");
    }
    const QString jar = QDir::toNativeSeparators(local(jarPath));
    if (!usable(QStringLiteral("The agent jar"), jar) || jar.contains(QLatin1Char('=')))
        return QString();
    return jar + QLatin1Char('=') + options.join(QLatin1Char(','));
}

void RuntimeLaunch::setAgent(const QString& jarPath, const QString& bridgeDir)
{
    m_agentJar = jarPath;
    m_bridgeDir = bridgeDir;
    QStringList problems;
    const int port = m_gateServer ? m_gateServer->serverPort() : 0;
    m_agentSpec = buildAgentSpec(jarPath, m_switches.launchTiming, bridgeDir, m_switches.framesFile, m_gateServer ? m_gateToken : QString(), port,
                                 &problems);
    if (!m_agentSpec.isEmpty()) {
        m_agentSpec += QStringLiteral(",players=on,covers=on");
        if (m_world)
            m_agentSpec += QLatin1Char(',') + m_world->agentOptions();
    }
    for (const QString& problem : problems) {
        qWarning().noquote() << "Portal Runtime:" << problem;
        emit log(QStringLiteral("Portal Runtime: ") + problem, MessageLevel::Warning);
    }
    if (m_agentSpec.isEmpty()) {
        qWarning() << "Portal Runtime: the agent is not attached because its path cannot be passed.";
        emit log(QStringLiteral("Portal Runtime: the agent is not attached because its path cannot be passed."), MessageLevel::Warning);
    }
}

QStringList RuntimeLaunch::adjustJavaArguments(const QStringList& launcherArgs) const
{
    QStringList args = launcherArgs;
    if (tunesJava()) {
        args = m_jvmPlan.mergeInto(args);
        if (m_jvmPlan.heapMaxMiB == 0) {
            // the user's own arguments set the heap, and the launcher's memory settings must not override them
            const QSet<QString> user(m_jvmPlan.userArgs.cbegin(), m_jvmPlan.userArgs.cend());
            QStringList kept;
            for (const QString& arg : args) {
                const bool heap = arg.startsWith(QLatin1String("-Xmx")) || arg.startsWith(QLatin1String("-Xms"));
                if (!heap || user.contains(arg))
                    kept.append(arg);
            }
            args = kept;
        }
    }
    args.append(m_injectionJvmArgs);
    if (!m_agentSpec.isEmpty())
        args.append(QStringLiteral("-javaagent:") + m_agentSpec);
    return args;
}

AgentWorld* RuntimeLaunch::startWorld()
{
    auto* world = new AgentWorld(this);
    // the key goes next to the agent's other files, in the launcher's own folder
    QString error;
    if (world->listen(dataDir(QStringLiteral("agent")), &error)) {
        m_world = world;
    } else {
        delete world;
        const QString said = QStringLiteral("Portal Runtime: friends cannot be let into this game's world, because %1.").arg(error);
        qWarning().noquote() << said;
        emit log(said, MessageLevel::Warning);
    }
    return m_world;
}

bool RuntimeLaunch::startGate(QString* error)
{
    auto* server = new QTcpServer(this);
    if (!server->listen(QHostAddress::LocalHost, 0)) {
        if (error)
            *error = server->errorString();
        delete server;
        return false;
    }
    m_gateServer = server;
    connect(m_gateServer, &QTcpServer::newConnection, this, &RuntimeLaunch::onGateConnection);
    return true;
}

void RuntimeLaunch::onGateConnection()
{
    // The game says hello as soon as it is connected, and its lines are short.
    constexpr int helloMs = 5000;
    constexpr qsizetype lineBytes = 256;
    constexpr qsizetype mostOpen = 64;
    while (QTcpSocket* socket = m_gateServer->nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        // one game, one connection
        if (m_gateSocket || m_gateServer->findChildren<QTcpSocket*>(Qt::FindDirectChildrenOnly).size() > mostOpen) {
            socket->abort();
            continue;
        }
        // Only a hello with the token takes the game's place. Whoever just connects is gone after a moment.
        QTimer::singleShot(helloMs, socket, [this, socket] {
            if (socket != m_gateSocket)
                socket->abort();
        });
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
            *buffer += socket->readAll();
            if (buffer->size() > lineBytes) {
                socket->abort();
                return;
            }
            qsizetype end = 0;
            while ((end = buffer->indexOf('\n')) >= 0) {
                const QString line = QString::fromLatin1(buffer->left(end)).trimmed();
                buffer->remove(0, end + 1);
                if (socket == m_gateSocket) {
                    onGateLine(line);
                } else if (!m_gateSocket && line == QLatin1String("hello ") + m_gateToken) {
                    m_gateSocket = socket;
                    if (m_releaseRequested && !m_released)
                        sendToGate("go\n");
                } else {
                    // not our game: closing the connection makes it leave
                    socket->abort();
                    return;
                }
            }
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            if (m_gateSocket == socket)
                m_gateSocket = nullptr;
        });
    }
}

void RuntimeLaunch::onGateLine(const QString& line)
{
    if (line.startsWith(QLatin1String("waiting "))) {
        m_gateWaiting = true;
        qInfo() << "Portal Runtime: the game is loaded and waiting at its window.";
        emit log(QStringLiteral("Portal Runtime: the game is loaded and waiting at its window."), MessageLevel::Launcher);
    } else if (line.startsWith(QLatin1String("expired "))) {
        emit log(QStringLiteral("Portal Runtime: the game waited too long and was stopped."), MessageLevel::Warning);
    }
}

void RuntimeLaunch::sendToGate(const char* line)
{
    if (!m_gateSocket)
        return;
    m_gateSocket->write(line);
    m_gateSocket->flush();
    if (qstrcmp(line, "go\n") == 0) {
        m_released = true;
        qInfo() << "[portal] go-written" << QDateTime::currentMSecsSinceEpoch();
        emit log(QStringLiteral("Portal Runtime: the window was released."), MessageLevel::Launcher);
        emit windowReleased();
    }
}

bool RuntimeLaunch::release(QString* message)
{
    auto say = [message](const QString& text) {
        if (message)
            *message = text;
    };
    if (!m_warm || !m_gateServer) {
        say(QStringLiteral("this launch was not started held"));
        return false;
    }
    if (m_released || m_releaseRequested) {
        say(QStringLiteral("already released"));
        return true;
    }
    m_releaseRequested = true;
    qInfo() << "[portal] release-requested" << QDateTime::currentMSecsSinceEpoch();
    const bool reached = m_gateSocket != nullptr;
    if (reached)
        sendToGate("go\n");
    say(reached ? QStringLiteral("released") : QStringLiteral("the game has not reached its window yet, it will open when it does"));
    return true;
}

void RuntimeLaunch::abortGate()
{
    if (m_gateSocket && !m_released)
        sendToGate("abort\n");
}

void RuntimeLaunch::onGameLog(QStringList lines, MessageLevel level)
{
    if (level != MessageLevel::StdOut)
        return;
    for (const QString& line : lines) {
        // every other line of the game's output has nothing for the timeline, so skip the parse
        if (!line.contains(QLatin1String("[portal] ")))
            continue;
        m_timeline.addLine(line);
        if (line.contains(QLatin1String("[portal] gate-waiting")))
            m_gateWaiting = true;
    }
}

QStringList RuntimeLaunch::processStarted(qint64 pid)
{
    m_sinceStart.start();
    QStringList out;
    if (!m_switches.processTuning)
        return out;
    Runtime::TuningUndo undo;
    const Runtime::TuningReport report = Runtime::ProcessTuning::apply(pid, Runtime::TuningOptions(), &undo);
    m_tuningUndo = undo;
    m_tuned = true;
    out << QStringLiteral("Portal Runtime process tuning (process %1):").arg(pid);
    for (const QString& line : report.summary().split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        out << QStringLiteral("  ") + line;
    return out;
}

QStringList RuntimeLaunch::processEnded()
{
    QStringList out;
    if (m_gateServer) {
        m_gateServer->close();
    }
    const Runtime::LaunchTimeline timeline = m_timeline.timeline();
    if (timeline.markers.isEmpty())
        return out;

    // It got all the way: whatever its jars say, this set of mods starts.
    if (std::any_of(timeline.markers.cbegin(), timeline.markers.cend(), [](const Runtime::LaunchMarker& marker) { return marker.event == Runtime::LaunchEvent::TitleScreen; }))
        PlayFlow::modsReached(m_instance->id());

    QStringList parts;
    for (const Runtime::LaunchMarker& marker : timeline.markers)
        parts << QStringLiteral("%1 %2").arg(Runtime::launchEventId(marker.event)).arg(marker.millis);
    out << QStringLiteral("Portal Runtime launch timeline (ms since the JVM started): ") + parts.join(QStringLiteral(", "));
    for (const QString& warning : timeline.warnings)
        out << QStringLiteral("  note: ") + warning;

    QString loaderVersion;
    QString mcVersion;
    const Runtime::Loader loader = loaderOf(m_instance, &loaderVersion, &mcVersion);
    const QString label = QStringLiteral("%1 %2").arg(Runtime::loaderName(loader), mcVersion);

    Runtime::LaunchStore store(dataDir(QStringLiteral("launches")));
    QString error;
    if (!store.record(m_instance->id(), Runtime::LaunchRecord::fromTimeline(timeline, QDateTime::currentDateTime(), label), &error)) {
        out << QStringLiteral("Portal Runtime could not save the timeline: ") + error;
        return out;
    }
    const Runtime::LaunchSummary summary = store.summaryForLatest(m_instance->id());
    if (!summary.text.isEmpty())
        out << QStringLiteral("Portal Runtime: ") + summary.text;
    return out;
}
