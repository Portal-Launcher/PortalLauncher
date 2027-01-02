// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFutureWatcher>

#include <atomic>
#include <memory>

#include "launch/LaunchStep.h"
#include "sandbox/GameBox.h"

// Just before the game: everything it needs is on the disk by now, and is opened for its sandbox. The first time that goes
// through every file of the instance; later only through what changed. A start whose sandbox does not hold ends here, and the
// player says whether to play without one.
class SandboxPrepare : public LaunchStep {
    Q_OBJECT
   public:
    explicit SandboxPrepare(LaunchTask* parent);
    ~SandboxPrepare() override;

    void executeTask() override;
    bool canAbort() const override { return true; }
    bool abort() override;

   private:
    void done();

    std::shared_ptr<std::atomic_bool> m_stop;
    QFutureWatcher<Sandbox::Outcome> m_work;
    qint64 m_began = 0;
};
