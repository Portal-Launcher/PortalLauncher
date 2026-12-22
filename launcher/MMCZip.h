// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#pragma once

#include <QDir>
#include <QFileInfo>
#include <QFuture>
#include <QFutureWatcher>
#include <QHash>
#include <QSet>
#include <QString>
#include <functional>
#include <optional>

#include "Result.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveRules.h"

class Mod;

namespace MMCZip {
using FilterFileFunction = std::function<bool(const QFileInfo&)>;

#if defined(LAUNCHER_APPLICATION)
/**
 * take a source jar, add mods to it, resulting in target jar
 */
Result<> createModdedJar(QString sourceJarPath, QString targetJarPath, const QList<Mod*>& mods);
#endif

// These three go through archive/Unpack: nothing lands in the target before all of it could be unpacked, files of the same
// name are replaced and the others stay, and a failure leaves the target as it was. Who made the archive decides what may
// be in it (ArchiveRules::Source); without saying, it is a stranger's.

/**
 * Extract a subdirectory from an archive
 */
Result<QStringList> extractSubDir(ArchiveReader* zip,
                                  const QString& subdir,
                                  const QString& target,
                                  ArchiveRules::Source source = ArchiveRules::Source::Stranger);

/**
 * Extract a whole archive.
 *
 * \param fileCompressed The name of the archive.
 * \param dir The directory to extract to, the current directory if left empty.
 * \return On success, the list of the full paths of the files extracted
 */
Result<QStringList> extractDir(QString fileCompressed, QString dir, ArchiveRules::Source source = ArchiveRules::Source::Stranger);

/**
 * Extract a subdirectory from an archive
 *
 * \param fileCompressed The name of the archive.
 * \param subdir The directory within the archive to extract
 * \param dir The directory to extract to, the current directory if left empty.
 * \return On success, the list of the full paths of the files extracted
 */
Result<QStringList> extractDir(QString fileCompressed,
                               QString subdir,
                               QString dir,
                               ArchiveRules::Source source = ArchiveRules::Source::Stranger);

/**
 * Extract a single file from an archive
 *
 * \param fileCompressed The name of the archive.
 * \param file The file within the archive to extract
 * \param target The path of the file to write
 * \return the result of the operation
 */
Result<> extractFile(QString fileCompressed,
                     QString file,
                     QString target,
                     ArchiveRules::Source source = ArchiveRules::Source::Stranger);

/**
 * Populate a QFileInfoList with a directory tree recursively, while allowing to excludeFilter what shouldn't be included.
 * \param rootDir directory to start off
 * \param subDir subdirectory, should be nullptr for first invocation
 * \param files resulting list of QFileInfo
 * \param excludeFilter function to excludeFilter which files shouldn't be included (returning true means to excude)
 * \return true for success or false for failure
 */
bool collectFileListRecursively(const QString& rootDir, const QString& subDir, QFileInfoList* files, FilterFileFunction excludeFilter);
}  // namespace MMCZip
