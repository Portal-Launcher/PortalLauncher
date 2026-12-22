// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Portal Runtime
 *
 *  Launch step that decides what Portal Runtime does for this launch: the Java arguments, the GPU
 *  preference, the agent and its gate, and the managed performance mods. It never fails the launch:
 *  when something cannot be done the log says so and the game starts without it.
 *  Appended only when the master switch is on for the instance.
 */
#pragma once

#include <QFutureWatcher>
#include <QList>
#include <QString>
#include <QThreadPool>

#include <launch/LaunchStep.h>

#include "QObjectPtr.h"
#include "minecraft/runtime/AgentJar.h"
#include "minecraft/runtime/LoaderInjection.h"
#include "minecraft/runtime/ModResolver.h"
#include "net/NetJob.h"

class RuntimeLaunch;

class RuntimePrepare : public LaunchStep {
    Q_OBJECT
   public:
    explicit RuntimePrepare(LaunchTask* parent);
    virtual ~RuntimePrepare() = default;

    void executeTask() override;
    bool canAbort() const override { return false; }

   private:
    struct Outcome {
        Runtime::ResolveResult result;
    };

    void prepareJava();
    void prepareGpu();
    void agentChecked();
    void prepareAgent();
    void prepareMods();
    void resolved();
    void injectChosen(const QList<Runtime::ChosenMod>& chosen);
    void finish();
    void say(const QString& text, MessageLevel level = MessageLevel::Launcher);

    std::shared_ptr<RuntimeLaunch> m_runtime;
    QFutureWatcher<Outcome> m_watcher;
    QString m_agentJar;
    QFutureWatcher<Runtime::AgentJar::State> m_agentCheck;
    // a thread of its own: the shared ones may all be busy, and the game would wait for them
    QThreadPool m_agentThread;
    shared_qobject_ptr<NetJob> m_job;

    // what the resolution was asked, kept until it answers
    Runtime::Loader m_loader = Runtime::Loader::Vanilla;
    QString m_loaderVersion;
    QString m_minecraftVersion;
    Runtime::ResolveRequest m_request;
    QString m_layerDir;
    QString m_cacheKey;
    Runtime::InjectionPlan m_plan;
    QList<Runtime::ChosenMod> m_chosen;
    bool m_downloaded = false;
};
