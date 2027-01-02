// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Minecraft Launcher
 *
 *  What Portal Runtime does for one launch of one instance. Player detection can use the agent
 *  with runtime tuning turned off. The RuntimePrepare launch step fills it in, the instance reads it when it
 *  builds the Java command line, and LauncherPartLaunch feeds it the game's output and the process
 *  id. Tuning settings are inactive when the master switch is off.
 */
#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>

#include <memory>

#include "MessageLevel.h"
#include "minecraft/runtime/JvmPolicy.h"
#include "minecraft/runtime/LaunchTimeline.h"
#include "minecraft/runtime/LoaderInjection.h"
#include "minecraft/runtime/ModTable.h"
#include "minecraft/runtime/ProcessTuning.h"

class MinecraftInstance;
class SettingsObject;
class QTcpServer;
class QTcpSocket;

/** The settings of Portal Runtime, as one instance sees them (its own values when it overrides the global ones). */
struct RuntimeSwitches {
    bool boost = false;
    bool tunedJava = true;
    bool launchTiming = true;
    bool highPerformanceGpu = true;
    bool processTuning = true;
    bool managedMods = true;
    Runtime::ModTier tier = Runtime::ModTier::Safe;
    bool keepReady = false;
    /** Where the frame meter writes, empty for no meter. Per instance only, used for benchmarks. */
    QString framesFile;

    static RuntimeSwitches read(SettingsObject* settings);
};

class AgentWorld;

namespace Sandbox {
class BoxSession;
}

class RuntimeLaunch : public QObject {
    Q_OBJECT
   public:
    RuntimeLaunch(MinecraftInstance* instance, const RuntimeSwitches& switches, bool warm);

    const RuntimeSwitches& switches() const { return m_switches; }
    /** The game is started with its window held until release(). */
    bool warm() const { return m_warm; }

    // ---- filled in by the RuntimePrepare step
    void setJvmPlan(const Runtime::JvmPlan& plan);
    void setInjection(const Runtime::InjectionPlan& plan);
    /** Attaches the agent. `jarPath` is the agent jar, `bridgeDir` a folder the agent may write to. */
    void setAgent(const QString& jarPath, const QString& bridgeDir);
    /** The game runs in the sandbox: the agent finds its way to the launcher through it. Before the three below. */
    void setBox(std::shared_ptr<Sandbox::BoxSession> box) { m_box = std::move(box); }
    /** Opens the loopback port the held game connects to. */
    bool startGate(QString* error);
    /** Lets the launcher open this game's singleplayer world for friends. Before setAgent(). Null when no port could be opened. */
    AgentWorld* startWorld();

    // ---- read when the command line is built
    /** True when Portal's Java arguments replace the launcher's own GC preset. */
    bool tunesJava() const { return m_tunedJava; }
    // The secret the game's agent answers the launcher with: hidden in the game's log like the sign-in.
    QString gateToken() const { return m_gateToken; }
    /** The launcher's arguments with Portal's merged in, then the agent and the loader hook after them. */
    QStringList adjustJavaArguments(const QStringList& launcherArgs) const;
    /** Extra parameters for the game's main class (the Forge and NeoForge mod folder arguments). */
    QStringList gameParameters() const { return m_gameParameters; }
    /** The value of -javaagent: for the current settings, empty without an agent. */
    QString agentSpec() const { return m_agentSpec; }
    const Runtime::JvmPlan& jvmPlan() const { return m_jvmPlan; }

    // ---- the gate
    bool gateHeld() const { return m_gateWaiting && !m_released; }
    /** Lets a held game open its window. Also remembers the wish when the game is not there yet. */
    bool release(QString* message);
    /** Tells a held game to quit. */
    void abortGate();

    // ---- while the game runs
    /** Lines of the game's output. Picks out the markers. */
    void onGameLog(QStringList lines, MessageLevel level);
    /** The process is up: tuning. Returns what to show in the log. */
    QStringList processStarted(qint64 pid);
    /** The process is gone: the timeline goes to the store. Returns what to show in the log. */
    QStringList processEnded();

    /**
     * The text after -javaagent: for these options, empty when the jar path itself cannot be passed.
     * An option whose path holds a comma is left out and named in `problems`. Public for the tests.
     */
    static QString buildAgentSpec(const QString& jarPath,
                                  bool timeline,
                                  const QString& bridgeDir,
                                  const QString& framesFile,
                                  const QString& gateToken,
                                  int gatePort,
                                  QStringList* problems = nullptr);
    /** Where the launcher keeps Portal's own files, under its data folder. */
    static QString dataDir(const QString& sub);
    /** The loader an instance runs on (vanilla when it has none), with its version and the game version. */
    static Runtime::Loader loaderOf(MinecraftInstance* instance, QString* loaderVersion = nullptr, QString* mcVersion = nullptr);

    /**
     * What Portal's Java arguments are worked out from, for this instance on this PC. `modsRead` says the
     * launch has already read the mods folder; without it the files are counted, which is close enough for
     * saying beforehand how much memory the game will ask for.
     */
    static Runtime::JvmFacts jvmFactsOf(MinecraftInstance* instance, bool modsRead);
    /** The most memory, in MiB, the next launch lets the game take: Portal's choice while it tunes Java, the setting otherwise. */
    static quint64 expectedHeapMiB(MinecraftInstance* instance);
    /** Whether a Java can load the agent, which is made for Java 8. An older one gives up on it, and on the game with it.
     *  0 is a Java nobody knows the version of: it is taken for a new one. */
    static bool javaTakesAgent(int major) { return major == 0 || major >= 8; }
    /** The most memory the player chose for every instance, when they did, is the most Portal's own number may be. */
    static Runtime::JvmOptions jvmOptionsOf(MinecraftInstance* instance);

   signals:
    /** Something for the instance console. */
    void log(QString line, MessageLevel level);
    /** A held game was let go: its window opens now. */
    void windowReleased();

   private slots:
    void onGateConnection();

   private:
    void onGateLine(const QString& line);
    void sendToGate(const char* line);

    MinecraftInstance* m_instance;
    RuntimeSwitches m_switches;
    bool m_warm;

    bool m_tunedJava = false;
    Runtime::JvmPlan m_jvmPlan;
    bool m_hasJvmPlan = false;
    QStringList m_injectionJvmArgs;
    QStringList m_gameParameters;
    QString m_agentSpec;
    QString m_agentJar;
    QString m_bridgeDir;

    AgentWorld* m_world = nullptr;
    std::shared_ptr<Sandbox::BoxSession> m_box;
    QTcpServer* m_gateServer = nullptr;
    QTcpSocket* m_gateSocket = nullptr;
    QByteArray m_gateBuffer;
    QString m_gateToken;
    bool m_gateHello = false;
    bool m_gateWaiting = false;
    bool m_releaseRequested = false;
    bool m_released = false;

    Runtime::LaunchTimelineParser m_timeline;
    QElapsedTimer m_sinceStart;
    Runtime::TuningUndo m_tuningUndo;
    bool m_tuned = false;
};
