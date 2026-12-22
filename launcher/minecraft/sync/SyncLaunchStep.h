// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  The launch step that keeps game settings in step across instances. It sits
 *  just before the game process is created: it runs the engine's before-launch
 *  step there, and its finalize() runs the after-exit step once the game is gone.
 *  A problem in sync is written to the game log and never fails the launch.
 */
#pragma once

#include <launch/LaunchStep.h>
#include <QPointer>

#include "minecraft/sync/SyncService.h"

class SyncLaunchStep : public LaunchStep {
    Q_OBJECT
   public:
    explicit SyncLaunchStep(LaunchTask* parent);
    ~SyncLaunchStep() override;

    /** For a launch that is not the launcher's own (a test): the service to use and the instance it is about. */
    void setSubject(Sync::Service* service, const Sync::Facts& facts);

    void executeTask() override;
    bool canAbort() const override { return false; }
    void finalize() override;

   private:
    void print(const Sync::HookReport& report);

    QPointer<Sync::Service> m_service;
    Sync::Facts m_facts;
    bool m_given = false;
    bool m_started = false;
};
