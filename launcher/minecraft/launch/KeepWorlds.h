// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFutureWatcher>

#include <atomic>
#include <memory>

#include <launch/LaunchStep.h>

#include "modkeep/ModKeep.h"

// Before the game starts: looks after the blocks and items of mods that were removed or are back since the last time. Costs
// nothing when the mods are the same.
class KeepWorlds : public LaunchStep {
    Q_OBJECT
   public:
    explicit KeepWorlds(LaunchTask* parent);
    ~KeepWorlds() override;

    void executeTask() override;
    bool canAbort() const override { return true; }
    bool abort() override;

   private:
    void done();

    QFutureWatcher<ModKeep::Looked> m_watcher;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
};
