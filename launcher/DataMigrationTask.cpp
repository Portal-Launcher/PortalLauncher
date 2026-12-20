// SPDX-FileCopyrightText: 2022 Sefa Eyeoglu <contact@scrumplex.net>
//
// SPDX-License-Identifier: GPL-3.0-only

#include "DataMigrationTask.h"

#include "FileSystem.h"

#include <QFileInfo>
#include <QLocale>
#include <QStorageInfo>
#include <QMap>

#include <QtConcurrent>

DataMigrationTask::DataMigrationTask(const QString& sourcePath, const QString& targetPath, Filter pathMatcher)
    : Task(), m_sourcePath(sourcePath), m_targetPath(targetPath), m_pathMatcher(pathMatcher), m_copy(sourcePath, targetPath)
{
    // A copy that was stopped part way (Portal closed, or an installer ended it) picks up where it was.
    // A file cut off when it stopped has another size, and is copied again over the piece that is there.
    m_copy.matcher(m_pathMatcher).whitelist(true).skipSame(true).overwrite(true);
}

void DataMigrationTask::executeTask()
{
    setStatus(tr("Scanning files..."));

    // 1. Scan
    // Check how many files we gotta copy
    m_copyFuture = QtConcurrent::run(QThreadPool::globalInstance(), [this] {
        return m_copy(true);  // dry run to collect amount of files
    });
    connect(&m_copyFutureWatcher, &QFutureWatcher<bool>::finished, this, &DataMigrationTask::dryRunFinished);
    connect(&m_copyFutureWatcher, &QFutureWatcher<bool>::canceled, this, &DataMigrationTask::dryRunAborted);
    m_copyFutureWatcher.setFuture(m_copyFuture);
}

void DataMigrationTask::dryRunFinished()
{
    disconnect(&m_copyFutureWatcher, &QFutureWatcher<bool>::finished, this, &DataMigrationTask::dryRunFinished);
    disconnect(&m_copyFutureWatcher, &QFutureWatcher<bool>::canceled, this, &DataMigrationTask::dryRunAborted);

    if (!m_copyFuture.isValid() || !m_copyFuture.result()) {
        emitFailed(tr("Failed to scan source path."));
        return;
    }

    // 2. Room for it: a copy that runs out of space part way leaves a half-filled folder behind.
    m_toCopy = m_copy.totalCopied();
    const qint64 needed = m_copy.totalBytes();
    QStorageInfo target(QFileInfo(m_targetPath).absolutePath());
    if (target.isValid() && target.bytesAvailable() >= 0) {
        // what is already there from an earlier, stopped copy is not needed twice, so this errs on the safe side
        const qint64 margin = qint64(512) * 1024 * 1024;
        if (target.bytesAvailable() < needed + margin) {
            QLocale locale;
            emitFailed(tr("This needs %1 free on %2, and it has %3. Free up some space, then start Portal again: it asks again.")
                           .arg(locale.formattedDataSize(needed + margin), target.rootPath(), locale.formattedDataSize(target.bytesAvailable())));
            return;
        }
    }

    // 3. Copy
    // Actually copy all files now.
    connect(&m_copy, &FS::copy::fileCopied, this, [this](const QString& relativeName) {
        QString shortenedName = relativeName;
        // shorten the filename to hopefully fit into one line
        if (shortenedName.length() > 50)
            shortenedName = relativeName.left(20) + "…" + relativeName.right(29);
        setProgress(m_copy.totalCopied(), m_toCopy);
        setStatus(tr("Copying file %1 of %2. Portal opens when this is done.").arg(QLocale().toString(m_copy.totalCopied()), QLocale().toString(m_toCopy)));
        setDetails(shortenedName);
    });
    m_copyFuture = QtConcurrent::run(QThreadPool::globalInstance(), [this] {
        return m_copy(false);  // actually copy now
    });
    connect(&m_copyFutureWatcher, &QFutureWatcher<bool>::finished, this, &DataMigrationTask::copyFinished);
    connect(&m_copyFutureWatcher, &QFutureWatcher<bool>::canceled, this, &DataMigrationTask::copyAborted);
    m_copyFutureWatcher.setFuture(m_copyFuture);
}

void DataMigrationTask::dryRunAborted()
{
    emitAborted();
}

void DataMigrationTask::copyFinished()
{
    disconnect(&m_copyFutureWatcher, &QFutureWatcher<bool>::finished, this, &DataMigrationTask::copyFinished);
    disconnect(&m_copyFutureWatcher, &QFutureWatcher<bool>::canceled, this, &DataMigrationTask::copyAborted);

    if (!m_copyFuture.isValid() || !m_copyFuture.result()) {
        const QStringList failed = m_copy.failed();
        emitFailed(failed.isEmpty() ? tr("Some files could not be copied.")
                                    : tr("%1 files could not be copied, the first being %2. Start Portal again to try once more: what was copied stays.")
                                          .arg(QLocale().toString(failed.size()), failed.first()));
        return;
    }

    emitSucceeded();
}

void DataMigrationTask::copyAborted()
{
    emitAborted();
}
