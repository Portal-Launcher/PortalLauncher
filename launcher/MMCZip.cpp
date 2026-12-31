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

#include "MMCZip.h"
#include "FileSystem.h"
#include "SafeNames.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"
#include "archive/Unpack.h"
#include "minecraft/mod/Mod.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <memory>

namespace MMCZip {
// ours
using FilterFunction = std::function<bool(const QString&)>;
#if defined(LAUNCHER_APPLICATION)
Result<> mergeZipFiles(ArchiveWriter& into, QFileInfo from, QSet<QString>& contained, const FilterFunction& filter = nullptr)
{
    ArchiveReader r(from.absoluteFilePath());
    r.takeWhatIsThere();
    return r.parse([&into, &contained, &filter, from](ArchiveReader::File* f) {
        auto filename = f->filename();
        if (filter && !filter(filename)) {
            qDebug() << "Skipping file" << filename << "from" << from.fileName() << "- filtered";
            return f->skip();
        }
        if (contained.contains(filename)) {
            qDebug() << "Skipping already contained file" << filename << "from" << from.fileName();
            return f->skip();
        }
        contained.insert(filename);
        return into.addFile(f);
    });
}

Result<> compressDirFiles(ArchiveWriter& zip, QString dir, QFileInfoList files)
{
    QDir directory(dir);
    if (!directory.exists())
        return std::unexpected{ "Directory does not exist" };

    for (auto e : files) {
        auto filePath = directory.relativeFilePath(e.absoluteFilePath());
        auto srcPath = e.absoluteFilePath();
        TRY(zip.addFile(srcPath, filePath))
    }

    return {};
}

// ours
Result<> createModdedJar(QString sourceJarPath, QString targetJarPath, const QList<Mod*>& mods)
{
    ArchiveWriter zipOut(targetJarPath);
    if (const auto result = zipOut.open(); !result) {
        FS::deletePath(targetJarPath);
        return std::unexpected{ QString("Could not open minecraft.jar for modding: %1").arg(result.error()) };
    }
    // Files already added to the jar.
    // These files will be skipped.
    QSet<QString> addedFiles;

    // Modify the jar
    // This needs to be done in reverse-order to ensure we respect the loading order of components
    for (auto i = mods.crbegin(); i != mods.crend(); i++) {
        const auto* mod = *i;
        // do not merge disabled mods.
        if (!mod->enabled())
            continue;
        if (mod->type() == ResourceType::ZIPFILE) {
            if (const auto result = mergeZipFiles(zipOut, mod->fileinfo(), addedFiles); !result) {
                TRY_OR_LOG(zipOut.close());
                FS::deletePath(targetJarPath);
                return std::unexpected{ QString("Failed to add %1 to the jar: %2").arg(mod->fileinfo().fileName(), result.error()) };
            }
        } else if (mod->type() == ResourceType::SINGLEFILE) {
            // FIXME: buggy - does not work with addedFiles
            auto filename = mod->fileinfo();
            if (const auto result = zipOut.addFile(filename.absoluteFilePath(), filename.fileName()); !result) {
                TRY_OR_LOG(zipOut.close());
                FS::deletePath(targetJarPath);
                return std::unexpected{ QString("Failed to add %1 to the jar: %2").arg(mod->fileinfo().fileName(), result.error()) };
            }
            addedFiles.insert(filename.fileName());
        } else if (mod->type() == ResourceType::FOLDER) {
            // untested, but seems to be unused / not possible to reach
            // FIXME: buggy - does not work with addedFiles
            auto filename = mod->fileinfo();
            QString what_to_zip = filename.absoluteFilePath();
            QDir dir(what_to_zip);
            dir.cdUp();
            QString parent_dir = dir.absolutePath();
            auto files = QFileInfoList();
            collectFileListRecursively(what_to_zip, nullptr, &files, nullptr);

            for (auto e : files) {
                if (addedFiles.contains(e.filePath()))
                    files.removeAll(e);
            }

            if (const auto result = compressDirFiles(zipOut, parent_dir, files); !result) {
                TRY_OR_LOG(zipOut.close());
                FS::deletePath(targetJarPath);
                return std::unexpected{ QString("Failed to add %1 to the jar: %2").arg(mod->fileinfo().fileName(), result.error()) };
            }
            qDebug() << "Adding folder" << filename.fileName() << "from" << filename.absoluteFilePath();
        } else {
            // Make sure we do not continue launching when something is missing or undefined...
            TRY_OR_LOG(zipOut.close());
            FS::deletePath(targetJarPath);
            return std::unexpected{ QString("Failed to add unknown mod type %1 to the jar.").arg(mod->fileinfo().fileName()) };
        }
    }

    if (const auto result =
            mergeZipFiles(zipOut, QFileInfo(sourceJarPath), addedFiles, [](const QString key) { return !key.contains("META-INF"); });
        !result) {
        TRY_OR_LOG(zipOut.close());
        FS::deletePath(targetJarPath);
        return std::unexpected{ QString("Failed to insert minecraft.jar contents: %1").arg(result.error()) };
    }

    // Recompress the jar
    if (const auto result = zipOut.close(); !result) {
        FS::deletePath(targetJarPath);
        return std::unexpected{ QString("Failed to finalize minecraft.jar: %1").arg(result.error()) };
    }
    return {};
}
#endif

namespace {

// An empty zip: only the end of one.
bool isEmptyZip(const QString& archive)
{
    return QFileInfo(archive).size() == 22;
}

}  // namespace

Result<QStringList> extractSubDir(ArchiveReader* zip, const QString& subdir, const QString& target, ArchiveRules::Source source)
{
    UnpackJob job;
    job.archive = zip->getZipName();
    job.target = target;
    job.subfolder = subdir;
    job.source = source;
    qDebug() << "Extracting subdir" << subdir << "from" << job.archive << "to" << target;
    const auto done = unpack(job);
    if (!done) {
        return std::unexpected{ done.error() };
    }
    QStringList paths;
    for (const QString& path : done->files) {
        paths.append(FS::PathCombine(target, path));
    }
    return paths;
}

Result<QStringList> extractDir(QString fileCompressed, QString dir, ArchiveRules::Source source)
{
    return extractDir(fileCompressed, QString(), dir, source);
}

Result<QStringList> extractDir(QString fileCompressed, QString subdir, QString dir, ArchiveRules::Source source)
{
    if (isEmptyZip(fileCompressed)) {
        return QStringList();
    }
    ArchiveReader zip(fileCompressed);
    return extractSubDir(&zip, subdir, dir, source);
}

Result<> extractFile(QString fileCompressed, QString file, QString target, ArchiveRules::Source source)
{
    if (isEmptyZip(fileCompressed)) {
        return {};
    }
    const QFileInfo place(target);
    const QString wanted = SafeNames::inArchive(file).value_or(QString());
    UnpackJob job;
    job.archive = fileCompressed;
    job.target = place.absolutePath();
    job.source = source;
    // Everything else stays in the archive, and the one file gets the name it is wanted under.
    job.rename = [&wanted, &place](const QString& path) { return !wanted.isEmpty() && path == wanted ? place.fileName() : QString(); };
    const auto done = unpack(job);
    if (!done) {
        return std::unexpected{ done.error() };
    }
    if (done->files.isEmpty()) {
        return std::unexpected{ QObject::tr("%1 is not in this archive.").arg(QFileInfo(file).fileName()) };
    }
    return {};
}

bool collectFileListRecursively(const QString& rootDir, const QString& subDir, QFileInfoList* files, FilterFileFunction excludeFilter)
{
    QDir rootDirectory(rootDir);
    if (!rootDirectory.exists())
        return false;

    QDir directory;
    if (subDir == nullptr)
        directory = rootDirectory;
    else
        directory = QDir(subDir);

    if (!directory.exists())
        return false;  // shouldn't ever happen

    // recurse directories
    QFileInfoList entries = directory.entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const auto& e : entries) {
        if (!collectFileListRecursively(rootDir, e.filePath(), files, excludeFilter))
            return false;
    }

    // collect files
    entries = directory.entryInfoList(QDir::Files | QDir::Hidden);
    for (const auto& e : entries) {
        if (excludeFilter && excludeFilter(e)) {
            QString relativeFilePath = rootDirectory.relativeFilePath(e.absoluteFilePath());
            qDebug() << "Skipping file" << relativeFilePath;
            continue;
        }

        files->append(e);  // we want the original paths for compressDirFiles
    }
    return true;
}
}  // namespace MMCZip
