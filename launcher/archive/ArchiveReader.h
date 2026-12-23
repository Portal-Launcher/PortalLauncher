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

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QStringList>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "Handle.h"
#include "Result.h"
#include "archive/ArchiveRules.h"

struct archive;
struct archive_entry;

extern "C" {
int archive_read_free(archive*);
}

namespace MMCZip {
class ArchiveReader {
   public:
    // What is read whole into memory is a description, a picture or a level.dat. Who expects more asks for it.
    static constexpr qint64 ReadAtMost = 64 * 1024 * 1024;

    explicit ArchiveReader(QString fileName) : m_archivePath(std::move(fileName)) {}
    virtual ~ArchiveReader() = default;

    // For looking into a file somebody already has (a mod, a world to list): reads as far as it goes and calls that
    // enough. Without this, an archive that is damaged or cut off is an error and never looks like a finished one.
    ArchiveReader& takeWhatIsThere()
    {
        m_partIsEnough = true;
        return *this;
    }

    QStringList getFiles();
    QString getZipName();
    Result<> collectFiles(bool onlyFiles = true);
    bool exists(const QString& filePath) const;

    class File {
       public:
        File();
        virtual ~File() = default;

        QString filename();
        bool isFile();
        QDateTime dateTime();
        const char* error();

        // Contents of more than `most` bytes are an error.
        Result<QByteArray> readAll(qint64 most = ReadAtMost);
        Result<> skip();
        // Into another archive. What goes to the disk goes through archive/Unpack.
        Result<> writeFile(archive* out);

        // What the archive says about it.
        ArchiveRules::Entry entry();
        bool isExecutable();
        // A file with holes in it, whose last one is only in the stated size.
        bool isSparse();
        bool hasDateTime();
        // All of the contents, piece by piece with where each goes. Unlike readAll(), contents that are cut off or do not
        // match their sum are an error.
        Result<> read(const std::function<Result<>(const char* data, qint64 size, qint64 offset)>& take);

       private:
        int readNextHeader();

       private:
        friend ArchiveReader;
        Handle<struct archive, archive_read_free> m_archive;
        archive_entry* m_entry;
    };

    Result<std::unique_ptr<File>> goToFile(const QString& filename);
    Result<QByteArray> readFile(const QString& fileName, qint64 most = ReadAtMost);
    // Only the kinds of archive that packs, mods, worlds and Java come in are read, and only by code in Portal.
    Result<> parse(const std::function<Result<>(File*)>&);
    Result<> parse(const std::function<Result<bool>(File*)>&);
    // Every entry to the very end, for unpacking: an archive that breaks off halfway is an error, where parse() takes it
    // for the end.
    Result<> readThrough(const std::function<Result<>(File*)>&);

   private:
    Result<> openFor(File& file);

    QString m_archivePath;
    bool m_partIsEnough = false;
    size_t m_blockSize = 10240;

    QStringList m_fileNames;
};
}  // namespace MMCZip
