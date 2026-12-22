// SPDX-License-Identifier: GPL-3.0-only
#include "AnonymizeLogTask.h"

#include <QtConcurrentRun>

#include <utility>

#include "AnonymizeLog.h"

AnonymizeLogTask::AnonymizeLogTask(QString log, LogScrub::Known known, std::function<QString(const QString&)> first)
    : m_log(std::move(log)), m_known(std::move(known)), m_first(std::move(first))
{
    connect(&m_working, &QFutureWatcher<QString>::finished, this, [this] {
        // Stopped in the meantime: the worker runs to its end, and nobody asks for what it made.
        if (!isRunning())
            return;
        m_result = m_working.result();
        emitSucceeded();
    });
}

void AnonymizeLogTask::executeTask()
{
    setStatus(tr("Taking names, sign-ins and addresses out of the log"));
    // How long it takes is not known.
    setProgress(0, 0);
    m_working.setFuture(QtConcurrent::run([log = m_log, known = m_known, first = m_first] {
        QString text = first ? first(log) : log;
        anonymizeLog(text, known);
        return text;
    }));
}
