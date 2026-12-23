// SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-PublicDomain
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
 *
 *  Additional note: Portions of this file are released into the public domain
 *  under LicenseRef-PublicDomain.
 */
#include "ArchiveReader.h"

#include <archive.h>
#include <archive_entry.h>
#include <QDir>
#include <QFile>
#include <QtEndian>
#include <algorithm>
#include <functional>
#include <memory>

#include "Handle.h"

namespace MMCZip {
namespace {

// A zip ends with a record that says where its list of files is. Without a whole one the reader falls back to walking the
// file from the start and guessing, which comes out as empty files and no error at all.
bool zipIsCutOff(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.read(4) != QByteArray("PK\x03\x04", 4))
        return false;
    constexpr qint64 RecordSize = 22;
    constexpr qint64 LongestComment = 65535;
    const qint64 tailSize = std::min(file.size(), RecordSize + LongestComment);
    const qint64 tailStart = file.size() - tailSize;
    if (!file.seek(tailStart))
        return true;
    const QByteArray tail = file.read(tailSize);
    if (tail.size() != tailSize)
        return true;
    for (qsizetype at = tail.lastIndexOf("PK\x05\x06"); at >= 0; at = at == 0 ? -1 : tail.lastIndexOf("PK\x05\x06", at - 1)) {
        if (at + RecordSize > tailSize)
            continue;
        const char* record = tail.constData() + at;
        if (at + RecordSize + qFromLittleEndian<quint16>(record + 20) > tailSize)
            continue;
        const auto listSize = qFromLittleEndian<quint32>(record + 12);
        const auto listStart = qFromLittleEndian<quint32>(record + 16);
        // Bigger than this record can say: the numbers are in another one.
        if (listSize == 0xFFFFFFFF || listStart == 0xFFFFFFFF)
            return false;
        return qint64(listStart) + listSize > tailStart + at;
    }
    return true;
}

void supportOurKinds(archive* a)
{
    // Not every kind libarchive knows: one of them is a text file naming files elsewhere on the disk, and a few packings
    // are undone by starting another program.
    archive_read_support_format_zip(a);
    archive_read_support_format_tar(a);
    archive_read_support_format_7zip(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    archive_read_support_filter_gzip(a);
    archive_read_support_filter_bzip2(a);
    archive_read_support_filter_xz(a);
    archive_read_support_filter_lzma(a);
    archive_read_support_filter_zstd(a);
}

}  // namespace

QStringList ArchiveReader::getFiles()
{
    return m_fileNames;
}

Result<> ArchiveReader::collectFiles(bool onlyFiles)
{
    return parse([this, onlyFiles](File* f) {
        if (!onlyFiles || f->isFile()) {
            m_fileNames << f->filename();
        }
        return f->skip();
    });
}

using getPathFunc = std::function<const char*(archive_entry*)>;
static QString decodeLibArchivePath(archive_entry* entry, const getPathFunc& getUtf8Path, const getPathFunc& getPath)
{
    auto fileName = QString::fromUtf8(getUtf8Path(entry));
    if (fileName.isEmpty()) {
        fileName = QString::fromLocal8Bit(getPath(entry));
    }
    return fileName;
}

QString ArchiveReader::File::filename()
{
    return decodeLibArchivePath(m_entry, archive_entry_pathname_utf8, archive_entry_pathname);
}

Result<QByteArray> ArchiveReader::File::readAll(qint64 most)
{
    QByteArray data;
    const void* buff = nullptr;
    size_t size = 0;
    la_int64_t offset = 0;

    int status = 0;
    while ((status = archive_read_data_block(m_archive.get(), &buff, &size, &offset)) == ARCHIVE_OK) {
        if (static_cast<qint64>(size) > most - data.size()) {
            return std::unexpected{ QString("%1 is bigger than anything that is read whole").arg(filename()) };
        }
        data.append(static_cast<const char*>(buff), static_cast<qsizetype>(size));
    }
    if (status != ARCHIVE_EOF && status != ARCHIVE_OK) {
        return std::unexpected{ QString("Could not read data block: %1").arg(error()) };
    }
    return data;
}

QDateTime ArchiveReader::File::dateTime()
{
    auto mtime = archive_entry_mtime(m_entry);
    auto mtime_nsec = archive_entry_mtime_nsec(m_entry);
    auto dt = QDateTime::fromSecsSinceEpoch(mtime);
    return dt.addMSecs(mtime_nsec / 1e6);
}

int ArchiveReader::File::readNextHeader()
{
    return archive_read_next_header(m_archive.get(), &m_entry);
}

Result<> ArchiveReader::openFor(File& file)
{
    if (!m_partIsEnough && zipIsCutOff(m_archivePath)) {
        return std::unexpected{ QString("%1 is damaged: its end is missing").arg(m_archivePath) };
    }
    auto* a = file.m_archive.get();
    supportOurKinds(a);
    auto fileName = m_archivePath.toStdWString();
    if (archive_read_open_filename_w(a, fileName.data(), m_blockSize) != ARCHIVE_OK) {
        return std::unexpected{ QString("Failed to open archive file %1: %2").arg(m_archivePath, file.error()) };
    }
    return {};
}

auto ArchiveReader::goToFile(const QString& filename) -> Result<std::unique_ptr<File>>
{
    auto f = std::make_unique<File>();
    TRY(openFor(*f))

    // A warning is about one name or date; the entry is there all the same.
    int status = 0;
    while ((status = f->readNextHeader()) == ARCHIVE_OK || status == ARCHIVE_WARN) {
        if (f->filename() == filename) {
            return f;
        }
        TRY(f->skip())
    }
    if (status != ARCHIVE_EOF && !m_partIsEnough) {
        return std::unexpected{ QString("%1 is damaged: %2").arg(m_archivePath, f->error()) };
    }

    archive_read_close(f->m_archive.get());
    return std::unexpected{ "File not found" };
}

Result<QByteArray> ArchiveReader::readFile(const QString& fileName, qint64 most)
{
    return goToFile(fileName).and_then([most](const auto& v) -> Result<QByteArray> { return v->readAll(most); });
}

static int copy_data(struct archive* ar, struct archive* aw)
{
    int r = 0;
    const void* buff = nullptr;
    size_t size = 0;
    la_int64_t offset = 0;

    for (;;) {
        r = archive_read_data_block(ar, &buff, &size, &offset);
        if (r == ARCHIVE_EOF) {
            return ARCHIVE_OK;
        }
        if (r < ARCHIVE_OK) {
            qCritical() << "Failed reading data block:" << archive_error_string(ar);
            return (r);
        }
        r = archive_write_data(aw, buff, size);
        if (r < ARCHIVE_OK) {
            qCritical() << "Failed writing data block:" << archive_error_string(aw);
            return (r);
        }
    }
}

Result<> ArchiveReader::File::writeFile(archive* out)
{
    if (archive_write_header(out, m_entry) < ARCHIVE_OK) {
        return std::unexpected{ QString("Failed to write header: %1").arg(archive_error_string(out)) };
    }
    // Some archives do not say how big an entry is before it has been read.
    if (!archive_entry_size_is_set(m_entry) || archive_entry_size(m_entry) > 0) {
        auto r = copy_data(m_archive.get(), out);
        if (r < ARCHIVE_OK) {
            qCritical() << "Failed reading data block:" << archive_error_string(out);
        }
        if (r < ARCHIVE_WARN) {
            return std::unexpected{ QString("Failed reading data block: %1").arg(archive_error_string(out)) };
        }
    }
    auto r = archive_write_finish_entry(out);
    if (r < ARCHIVE_OK) {
        qCritical() << "Failed to finish writing entry:" << archive_error_string(out);
    }
    if (r < ARCHIVE_WARN) {
        return std::unexpected{ QString("Failed to finish writing entry: %1").arg(archive_error_string(out)) };
    }
    return {};
}

ArchiveRules::Entry ArchiveReader::File::entry()
{
    ArchiveRules::Entry said;
    said.name = filename();
    if (archive_entry_size_is_set(m_entry)) {
        said.size = archive_entry_size(m_entry);
    }
    // A hard link carries the type of the file it is another name of, so it is asked about first.
    said.target = decodeLibArchivePath(m_entry, archive_entry_hardlink_utf8, archive_entry_hardlink);
    if (!said.target.isEmpty()) {
        said.kind = ArchiveRules::Kind::HardLink;
        return said;
    }
    switch (archive_entry_filetype(m_entry) & AE_IFMT) {
        case AE_IFREG:
        case 0:  // some programs leave the type out; a name with a slash at the end is a folder all the same
            said.kind = ArchiveRules::Kind::File;
            break;
        case AE_IFDIR:
            said.kind = ArchiveRules::Kind::Folder;
            break;
        case AE_IFLNK:
            said.kind = ArchiveRules::Kind::Link;
            said.target = decodeLibArchivePath(m_entry, archive_entry_symlink_utf8, archive_entry_symlink);
            break;
        default:
            said.kind = ArchiveRules::Kind::Other;
            break;
    }
    return said;
}

bool ArchiveReader::File::isExecutable()
{
    return (archive_entry_perm(m_entry) & 0100) != 0;
}

bool ArchiveReader::File::isSparse()
{
    return archive_entry_sparse_count(m_entry) > 0;
}

bool ArchiveReader::File::hasDateTime()
{
    return archive_entry_mtime_is_set(m_entry) != 0;
}

Result<> ArchiveReader::File::read(const std::function<Result<>(const char* data, qint64 size, qint64 offset)>& take)
{
    const void* buff = nullptr;
    size_t size = 0;
    la_int64_t offset = 0;

    for (;;) {
        const int status = archive_read_data_block(m_archive.get(), &buff, &size, &offset);
        if (status == ARCHIVE_EOF) {
            return {};
        }
        if (status != ARCHIVE_OK) {
            qWarning() << "Could not read" << filename() << "from its archive:" << error();
            return std::unexpected{ ArchiveRules::damaged(filename()) };
        }
        TRY(take(static_cast<const char*>(buff), static_cast<qint64>(size), offset))
    }
}

Result<> ArchiveReader::readThrough(const std::function<Result<>(File*)>& doStuff)
{
    if (zipIsCutOff(m_archivePath)) {
        qWarning() << m_archivePath << "is damaged: its end is missing";
        return std::unexpected{ ArchiveRules::damaged({}) };
    }
    auto f = std::make_unique<File>();
    auto* a = f->m_archive.get();
    supportOurKinds(a);
    const auto fileName = m_archivePath.toStdWString();
    if (archive_read_open_filename_w(a, fileName.data(), m_blockSize) != ARCHIVE_OK) {
        qWarning() << "Could not open" << m_archivePath << "to unpack it:" << f->error();
        return std::unexpected{ ArchiveRules::damaged({}) };
    }
    for (;;) {
        const int status = f->readNextHeader();
        if (status == ARCHIVE_EOF) {
            return {};
        }
        // a warning is about a name or a date in an odd form, and the entry is there
        if (status != ARCHIVE_OK && status != ARCHIVE_WARN) {
            qWarning() << "Could not read" << m_archivePath << "to its end:" << f->error();
            return std::unexpected{ ArchiveRules::damaged({}) };
        }
        TRY(doStuff(f.get()))
    }
}

Result<> ArchiveReader::parse(const std::function<Result<bool>(File*)>& doStuff)
{
    auto f = std::make_unique<File>();
    TRY(openFor(*f))

    int status = 0;
    while ((status = f->readNextHeader()) == ARCHIVE_OK || status == ARCHIVE_WARN) {
        TRY_INTO(const bool shouldStop, doStuff(f.get()))
        if (shouldStop) {
            return {};
        }
    }
    // Only the end is the end. Anything else is an archive that stops part way.
    if (status != ARCHIVE_EOF && !m_partIsEnough) {
        return std::unexpected{ QString("%1 is damaged: %2").arg(m_archivePath, f->error()) };
    }
    return {};
}

Result<> ArchiveReader::parse(const std::function<Result<>(File*)>& doStuff)
{
    return parse([doStuff](File* f) -> Result<bool> {
        TRY(doStuff(f));
        return false;
    });
}

bool ArchiveReader::File::isFile()
{
    return (archive_entry_filetype(m_entry) & AE_IFMT) == AE_IFREG;
}
Result<> ArchiveReader::File::skip()
{
    if (archive_read_data_skip(m_archive.get()) < ARCHIVE_WARN) {
        return std::unexpected{ QString("Could not skip entry: %1").arg(error()) };
    }
    return {};
}
const char* ArchiveReader::File::error()
{
    return archive_error_string(m_archive.get());
}
QString ArchiveReader::getZipName()
{
    return m_archivePath;
}

bool ArchiveReader::exists(const QString& filePath) const
{
    if (filePath == QLatin1String("/") || filePath.isEmpty()) {
        return true;
    }
    // Normalize input path (remove trailing slash, if any)
    QString normalizedPath = QDir::cleanPath(filePath);
    if (normalizedPath.startsWith('/')) {
        normalizedPath.remove(0, 1);
    }
    if (normalizedPath == QLatin1String(".")) {
        return true;
    }
    if (normalizedPath == QLatin1String("..")) {
        return false;  // root only
    }

    // Check for exact file match
    if (m_fileNames.contains(normalizedPath, Qt::CaseInsensitive)) {
        return true;
    }

    // Check for directory existence by seeing if any file starts with that path
    QString dirPath = normalizedPath + QLatin1Char('/');
    for (const QString& f : m_fileNames) {
        if (f.startsWith(dirPath, Qt::CaseInsensitive)) {
            return true;
        }
    }

    return false;
}

ArchiveReader::File::File() : m_archive(archive_read_new()) {}
}  // namespace MMCZip
