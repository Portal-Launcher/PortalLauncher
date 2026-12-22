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
#pragma once

#include <QDir>
#include <QFileInfoList>
#include <QFuture>
#include <QFutureWatcher>
#include <atomic>
#include <memory>

#include "Result.h"
#include "archive/ArchiveWriter.h"
#include "tasks/Task.h"

namespace MMCZip {
class ExportToZipTask : public Task {
    Q_OBJECT
   public:
    ExportToZipTask(QString outputPath, QDir dir, QFileInfoList files, QString destinationPrefix = "", bool followSymlinks = false)
        : m_outputPath(outputPath)
        , m_partPath(outputPath + ".part")
        , m_output(m_partPath)
        , m_dir(dir)
        , m_files(files)
        , m_destinationPrefix(destinationPrefix)
        , m_followSymlinks(followSymlinks)
    {
        setAbortable(true);
    };
    ExportToZipTask(QString outputPath, QString dir, QFileInfoList files, QString destinationPrefix = "", bool followSymlinks = false)
        : ExportToZipTask(outputPath, QDir(dir), files, destinationPrefix, followSymlinks) {};

    // Let go of while it is packing (Portal closing): the worker stops at the next file, and is waited for.
    virtual ~ExportToZipTask()
    {
        m_stop = true;
        m_buildZipFuture.cancel();
        m_buildZipFuture.waitForFinished();
    }

    void setExcludeFiles(QStringList excludeFiles) { m_excludeFiles = excludeFiles; }
    // Held until the packing is over, for whoever has to know that the files are being read.
    void keepUntilDone(std::shared_ptr<void> held) { m_held = std::move(held); }
    void addExtraFile(QString fileName, QByteArray data) { m_extraFiles.insert(fileName, data); }

   protected:
    virtual void executeTask() override;
    bool abort() override;

    Result<> exportZip();
    void finish();

   private:
    QString m_outputPath;
    // Written under this name, so a file that is there already stays whole until the new one is finished.
    QString m_partPath;
    ArchiveWriter m_output;
    QDir m_dir;
    QFileInfoList m_files;
    QString m_destinationPrefix;
    bool m_followSymlinks;
    QStringList m_excludeFiles;
    QHash<QString, QByteArray> m_extraFiles;

    std::shared_ptr<void> m_held;

    // What the worker asks between two files. Not the future: the worker can be running before the future is put in its
    // place, and an empty one says it was cancelled, which left an empty archive and called it done.
    std::atomic_bool m_stop{ false };

    QFuture<Result<>> m_buildZipFuture;
    QFutureWatcher<Result<>> m_buildZipWatcher;
};
}  // namespace MMCZip
