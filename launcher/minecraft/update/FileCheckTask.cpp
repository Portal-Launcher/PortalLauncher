// SPDX-License-Identifier: GPL-3.0-only
#include "FileCheckTask.h"

#include <QCoreApplication>
#include <QPointer>
#include <QtConcurrent>

FileCheckTask::FileCheckTask(Work work) : m_work(std::move(work)), m_stop(std::make_shared<std::atomic_bool>(false)) {}

FileCheckTask::~FileCheckTask()
{
    *m_stop = true;
}

void FileCheckTask::executeTask()
{
    connect(&m_watcher, &QFutureWatcher<QList<GameFiles::Finding>>::finished, this, [this] {
        if (!isRunning())
            return;
        m_findings = m_watcher.result();
        emitSucceeded();
    });

    QPointer<FileCheckTask> self(this);
    m_watcher.setFuture(QtConcurrent::run([work = m_work, stop = m_stop, self] {
        QElapsedTimer sinceTold;
        sinceTold.start();
        return work([&sinceTold, &stop, &self](qint64 done, qint64 total) {
            // Ten times a second is plenty for a progress line, and keeps the interface thread free.
            if (sinceTold.elapsed() >= 100) {
                sinceTold.restart();
                QMetaObject::invokeMethod(
                    qApp,
                    [self, done, total] {
                        if (self && self->isRunning())
                            self->setProgress(done, total);
                    },
                    Qt::QueuedConnection);
            }
            return !*stop;
        });
    }));
}

bool FileCheckTask::abort()
{
    *m_stop = true;
    if (isRunning())
        emitAborted();
    return true;
}
