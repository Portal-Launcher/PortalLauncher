// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023-2024 Trial97 <alexandru.tripon97@gmail.com>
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
#include "java/download/ArchiveDownloadTask.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QtConcurrent>
#include <memory>

#include "Application.h"
#include "FileSystem.h"
#include "archive/ArchiveReader.h"
#include "archive/ExtractZipTask.h"
#include "java/JavaCare.h"
#include "java/download/PlaceJava.h"
#include "minecraft/update/FileCheckTask.h"
#include "net/HttpMetaCache.h"
#include "net/NetJob.h"
#include "net/ResumableSink.h"
#include "tasks/Task.h"

namespace Java {
ArchiveDownloadTask::ArchiveDownloadTask(QUrl url, QString final_path, QString checksumType, QString checksumHash)
    : m_url(url), m_final_path(final_path), m_checksum_type(checksumType), m_checksum_hash(checksumHash)
{}

void ArchiveDownloadTask::executeTask()
{
    setStatus(tr("Downloading Java"));
    m_downloads = 0;
    m_archive = FS::PathCombine(APPLICATION->metacache()->getBasePath("java"), FS::RemoveInvalidFilenameChars(m_url.fileName()));

    // Without a sum there is no telling whether what is here belongs to this build, or is whole.
    if (m_checksum_hash.isEmpty()) {
        Net::ResumableSink::startOver(m_archive);
        download();
    } else if (QFileInfo::exists(m_archive)) {
        verify();
    } else {
        download();
    }
}

void ArchiveDownloadTask::download()
{
    m_downloads++;
    auto download = makeShared<NetJob>(QString("JRE::DownloadJava"), APPLICATION->network());
    auto action = Net::Request::makeCustomRequest({ .url = m_url, .name = QString("FILE:") + m_url.toString() });
    action->setSink(std::make_unique<Net::ResumableSink>(m_archive));
    download->addNetAction(action);

    connect(download.get(), &Task::failed, this, &ArchiveDownloadTask::emitFailed);
    connect(download.get(), &Task::progress, this, &ArchiveDownloadTask::setProgress);
    connect(download.get(), &Task::stepProgress, this, &ArchiveDownloadTask::propagateStepProgress);
    connect(download.get(), &Task::status, this, &ArchiveDownloadTask::setStatus);
    connect(download.get(), &Task::details, this, &ArchiveDownloadTask::setDetails);
    connect(download.get(), &Task::aborted, this, &ArchiveDownloadTask::emitAborted);
    connect(download.get(), &Task::succeeded, this, [this] {
        if (m_checksum_hash.isEmpty())
            extractJava();
        else
            verify();
    });
    m_task = download;
    m_task->start();
}

void ArchiveDownloadTask::verify()
{
    GameFiles::Wanted wanted;
    wanted.path = m_archive;
    if (m_checksum_type == "sha256")
        wanted.sha256 = m_checksum_hash;
    else
        wanted.sha1 = m_checksum_hash;
    auto check =
        makeShared<FileCheckTask>([wanted](const GameFiles::Step& step) { return GameFiles::check({ wanted }, GameFiles::Depth::Full, step); });
    auto* task = check.get();
    connect(task, &Task::aborted, this, &ArchiveDownloadTask::emitAborted);
    connect(task, &Task::succeeded, this, [this, task] {
        if (task->findings().isEmpty()) {
            extractJava();
            return;
        }
        // A part left from another version of the file shows up here too, so one fresh start is fair.
        qWarning() << "The Java in" << m_archive << "is not what was published, downloading it again";
        QFile::remove(m_archive);
        Net::ResumableSink::startOver(m_archive);
        if (m_downloads < 2)
            download();
        else
            emitFailed(tr("What arrived is not the Java that was published. Try again later."));
    });
    m_task = check;
    m_task->start();
}

void ArchiveDownloadTask::extractJava()
{
    setStatus(tr("Extracting Java"));

    // Listing a packed folder means reading through all of it.
    QPointer<ArchiveDownloadTask> self(this);
    (void)QtConcurrent::run([self, archive = m_archive, staging = JavaCare::stagingFor(m_final_path)] {
        MMCZip::ArchiveReader zip(archive);
        const auto result = zip.collectFiles();
        const QStringList files = zip.getFiles();
        FS::deletePath(staging);
        const QString error = !result           ? tr("Unable to open supplied zip file: %1").arg(result.error())
                              : files.isEmpty() ? tr("No files were found in the supplied zip file.")
                                                : QString();
        const QString folder = files.isEmpty() ? QString() : files.first().split('/', Qt::SkipEmptyParts).value(0);
        QMetaObject::invokeMethod(
            qApp,
            [self, error, folder] {
                if (!self || !self->isRunning())
                    return;
                if (error.isEmpty())
                    self->unpack(folder);
                else
                    self->emitFailed(error);
            },
            Qt::QueuedConnection);
    });
}

void ArchiveDownloadTask::unpack(const QString& subfolder)
{
    const QString staging = JavaCare::stagingFor(m_final_path);
    m_task = makeShared<MMCZip::ExtractZipTask>(m_archive, QDir(staging), subfolder);

    auto progressStep = std::make_shared<TaskStepProgress>();
    connect(m_task.get(), &Task::finished, this, [this, progressStep] {
        progressStep->state = TaskStepState::Succeeded;
        stepProgress(*progressStep);
    });

    connect(m_task.get(), &Task::succeeded, this, [this, staging] {
        placeJava(this, staging, m_final_path, [this](const QString& error) {
            if (!isRunning())
                return;
            if (!error.isEmpty()) {
                emitFailed(error);
                return;
            }
            // It is unpacked; the packed one would only take up room.
            QFile::remove(m_archive);
            emitSucceeded();
        });
    });
    connect(m_task.get(), &Task::aborted, this, &ArchiveDownloadTask::emitAborted);
    connect(m_task.get(), &Task::failed, this, [this, progressStep](QString reason) {
        progressStep->state = TaskStepState::Failed;
        stepProgress(*progressStep);
        emitFailed(reason);
    });
    connect(m_task.get(), &Task::stepProgress, this, &ArchiveDownloadTask::propagateStepProgress);

    connect(m_task.get(), &Task::progress, this, [this, progressStep](qint64 current, qint64 total) {
        progressStep->update(current, total);
        stepProgress(*progressStep);
    });
    connect(m_task.get(), &Task::status, this, [this, progressStep](QString status) {
        progressStep->status = status;
        stepProgress(*progressStep);
    });
    m_task->start();
}

bool ArchiveDownloadTask::abort()
{
    // The step under way says when it has stopped. Between two steps there is nothing to wait for.
    if (m_task && m_task->isRunning())
        return m_task->abort();
    if (isRunning())
        emitAborted();
    return true;
}
}  // namespace Java
