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
#include <QFuture>
#include <QFutureWatcher>
#include <atomic>

#include "Result.h"
#include "archive/ArchiveRules.h"
#include "archive/Unpack.h"
#include "tasks/Task.h"

namespace MMCZip {

class ExtractZipTask : public Task {
    Q_OBJECT
   public:
    // The output folder gets all of it or stays as it was. Whoever does not say who made the archive gets a stranger's rules.
    ExtractZipTask(QString input,
                   QDir outputDir,
                   QString subdirectory = "",
                   ArchiveRules::Source source = ArchiveRules::Source::Stranger)
        : m_input(input), m_outputDir(outputDir), m_subdirectory(subdirectory), m_source(source)
    {}
    // Let go of while it is unpacking (a Java download that was left): the worker stops at the next file, and is waited for.
    virtual ~ExtractZipTask()
    {
        m_zipFuture.cancel();
        m_zipFuture.waitForFinished();
    }

   protected:
    virtual void executeTask() override;
    bool abort() override;

    Result<Unpacked> extractZip();
    void finish();

   private:
    QString m_input;
    QDir m_outputDir;
    QString m_subdirectory;
    ArchiveRules::Source m_source;

    std::atomic_bool m_stop = false;
    QFuture<Result<Unpacked>> m_zipFuture;
    QFutureWatcher<Result<Unpacked>> m_zipWatcher;
};
}  // namespace MMCZip
