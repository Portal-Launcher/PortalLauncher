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

#include "minecraft/sync/SyncService.h"

class SyncLaunchStep : public LaunchStep {
    Q_OBJECT
   public:
    explicit SyncLaunchStep(LaunchTask* parent);
    ~SyncLaunchStep() override = default;

    void executeTask() override;
    bool canAbort() const override { return false; }
    void finalize() override;

   private:
    void print(const Sync::HookReport& report);

    Sync::Facts m_facts;
    bool m_started = false;
};
