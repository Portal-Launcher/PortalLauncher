// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QFutureWatcher>

#include <atomic>
#include <functional>
#include <memory>

#include "minecraft/update/GameFiles.h"
#include "tasks/Task.h"

// A GameFiles::check on a worker thread, with progress and a way to stop it. It succeeds
// whatever it finds: what to do about damaged files is up to the one who asked.
class FileCheckTask : public Task {
    Q_OBJECT
   public:
    // Runs on the worker. Given a step to hand on to GameFiles::check.
    using Work = std::function<QList<GameFiles::Finding>(const GameFiles::Step& step)>;

    explicit FileCheckTask(Work work);
    ~FileCheckTask() override;

    const QList<GameFiles::Finding>& findings() const { return m_findings; }

    bool canAbort() const override { return true; }
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    Work m_work;
    // Outlives the task: the worker may still be looking at it when the task is gone.
    std::shared_ptr<std::atomic_bool> m_stop;
    QFutureWatcher<QList<GameFiles::Finding>> m_watcher;
    QList<GameFiles::Finding> m_findings;
};
