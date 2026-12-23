// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2025 Trial97 <alexandru.tripon97@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#include "ExtractZipTask.h"
#include <QElapsedTimer>
#include <QtConcurrent>

namespace MMCZip {

void ExtractZipTask::executeTask()
{
    m_stop = false;
    connect(&m_zipWatcher, &QFutureWatcher<Result<Unpacked>>::finished, this, &ExtractZipTask::finish, Qt::UniqueConnection);
    setStatus(tr("Extracting files..."));
    m_zipFuture = QtConcurrent::run(QThreadPool::globalInstance(), [this]() { return extractZip(); });
    m_zipWatcher.setFuture(m_zipFuture);
}

auto ExtractZipTask::extractZip() -> Result<Unpacked>
{
    qDebug() << "Extracting subdir" << m_subdirectory << "from" << m_input << "to" << m_outputDir.absolutePath();

    UnpackJob job;
    job.archive = m_input;
    job.target = m_outputDir.absolutePath();
    job.subfolder = m_subdirectory;
    job.source = m_source;
    // Thousands of small files a second: said as often as anybody can read it.
    QElapsedTimer said;
    job.step = [this, &said](qint64 done, qint64 total, const QString& path) {
        if (total > 0 && (!said.isValid() || said.elapsed() >= 50 || done == total)) {
            said.start();
            setProgress(done, total);
            if (!path.isEmpty())
                setStatus(tr("Unpacking: %1").arg(path));
        }
        return !m_stop.load();
    };
    return unpack(job);
}

void ExtractZipTask::finish()
{
    if (m_stop.load()) {
        emitAborted();
        return;
    }
    const auto result = m_zipFuture.result();
    if (!result) {
        emitFailed(result.error());
        return;
    }
    if (result->files.isEmpty())
        logWarning(tr("There was nothing to unpack in this archive."));
    if (!result->leftOut.isEmpty())
        logWarning(tr("Links to other places were left out: %1").arg(result->leftOut.join(QStringLiteral(", "))));
    emitSucceeded();
}

bool ExtractZipTask::abort()
{
    if (m_zipFuture.isRunning()) {
        // emitAborted() comes from finish(), once the work has really stopped and taken its files away.
        m_stop = true;
        return true;
    }
    return false;
}

}  // namespace MMCZip
