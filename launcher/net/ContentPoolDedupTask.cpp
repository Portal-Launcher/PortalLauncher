// SPDX-License-Identifier: GPL-3.0-only
#include "ContentPoolDedupTask.h"

#include <QThreadPool>
#include <QtConcurrentRun>

ContentPoolDedupTask::ContentPoolDedupTask(QList<StoreTakeIn::Instance> instances, QObject* parent)
    : Task(parent), m_instances(std::move(instances))
{}

bool ContentPoolDedupTask::abort()
{
    m_aborted = true;
    return true;
}

void ContentPoolDedupTask::executeTask()
{
    setStatus(tr("Sharing the mods and packs of every instance…"));

    m_future = QtConcurrent::run(QThreadPool::globalInstance(), [this] {
        StoreTakeIn::Options options;
        options.stop = &m_aborted;
        // Someone is waiting on this one: full speed.
        options.background = false;
        options.progress = [this](const StoreTakeIn::Progress& progress) {
            QMetaObject::invokeMethod(this, [this, progress] { setProgress(progress.done, progress.total); }, Qt::QueuedConnection);
        };
        m_report = StoreTakeIn::takeIn(m_instances, options);
        if (!m_aborted)
            m_swept = StoreTakeIn::sweep(&m_aborted);
    });
    connect(&m_watcher, &QFutureWatcher<void>::finished, this, [this] {
        if (m_aborted)
            emitAborted();
        else
            emitSucceeded();
    });
    m_watcher.setFuture(m_future);
}
