// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QPointer>

#include <atomic>
#include <functional>
#include <memory>

#include "Result.h"
#include "tasks/Task.h"

/** A task whose work is one function on another thread.
 *
 *  The function gets values of its own and a Job, and nothing else: never the task, or whoever made it. So either may
 *  go while it works. It answers with what went wrong, if anything did.
 *
 *  Stopping only asks. The task ends when the function has come back, so whoever then deletes a half made folder does
 *  not delete it from under a copy that is still filling it. Portal closing asks as well.
 *
 *  To be made and used on the interface thread. */
class WorkerTask : public Task {
    Q_OBJECT
   public:
    class Job {
       public:
        // Looked at between two files, or whatever else is a safe place to stop.
        bool stopped() const;
        // From the worker. Said on now and then, not for every file.
        void progress(qint64 current, qint64 total);

       private:
        friend class WorkerTask;
        QPointer<WorkerTask> m_task;  // looked at on the interface thread only
        std::atomic_bool m_stop = false;
        QElapsedTimer m_lastSaid;
    };
    using Work = std::function<Result<>(Job&)>;

    explicit WorkerTask(Work work) : m_work(std::move(work)) { setAbortable(true); }
    ~WorkerTask() override;

    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void ended(const Result<>& result);

    Work m_work;
    std::shared_ptr<Job> m_job;
};
