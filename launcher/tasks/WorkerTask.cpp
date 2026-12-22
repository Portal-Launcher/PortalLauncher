// SPDX-License-Identifier: GPL-3.0-only
#include "WorkerTask.h"

#include <QCoreApplication>
#include <QThreadPool>

#include "Leaving.h"

bool WorkerTask::Job::stopped() const
{
    return m_stop.load(std::memory_order_relaxed) || Leaving::begun();
}

void WorkerTask::Job::progress(qint64 current, qint64 total)
{
    if (current < total && m_lastSaid.isValid() && m_lastSaid.elapsed() < 50) {
        return;
    }
    m_lastSaid.start();
    QMetaObject::invokeMethod(
        qApp,
        [task = m_task, current, total] {
            if (task && task->isRunning()) {
                task->setProgress(current, total);
            }
        },
        Qt::QueuedConnection);
}

WorkerTask::~WorkerTask()
{
    if (m_job) {
        m_job->m_stop = true;
    }
}

void WorkerTask::executeTask()
{
    m_job = std::make_shared<Job>();
    m_job->m_task = this;
    QThreadPool::globalInstance()->start([job = m_job, work = m_work] {
        const Result<> result = work(*job);
        QMetaObject::invokeMethod(
            qApp,
            [job, result] {
                if (job->m_task) {
                    job->m_task->ended(result);
                }
            },
            Qt::QueuedConnection);
    });
}

void WorkerTask::ended(const Result<>& result)
{
    if (!isRunning()) {
        return;
    }
    if (m_job->m_stop) {
        emitAborted();
    } else if (!result) {
        emitFailed(result.error());
    } else {
        emitSucceeded();
    }
}

bool WorkerTask::abort()
{
    if (!isRunning() || !m_job) {
        return false;
    }
    m_job->m_stop = true;
    return true;
}
