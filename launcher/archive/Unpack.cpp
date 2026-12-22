// SPDX-License-Identifier: GPL-3.0-only
#include "Unpack.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSet>
#include <QStorageInfo>

#include <filesystem>
#include <memory>
#include <system_error>
#include <utility>

#include "archive/ArchiveReader.h"
#include "archive/Staging.h"

namespace MMCZip {

namespace {

using ArchiveRules::Kind;
using ArchiveRules::Place;

// How much is written between two looks at the free room.
constexpr qint64 kMeasureEvery = 64 * 1024 * 1024;

qint64 freeAt(const QString& folder)
{
    const QStorageInfo disk(folder);
    return disk.isValid() ? disk.bytesAvailable() : -1;
}

std::unexpected<QString> stopped()
{
    return std::unexpected{ QObject::tr("Stopped.") };
}

std::unexpected<QString> notWritten(const QString& path, const QString& why)
{
    return std::unexpected{ QObject::tr("%1 could not be written: %2").arg(QFileInfo(path).fileName(), why) };
}

class Writer {
   public:
    Writer(ArchiveRules::Source source, const QString& folder) : m_folder(folder), m_room(source, freeAt(folder)) {}

    Result<> fits(qint64 stated) const { return m_room.fits(stated); }

    Result<> folder(const QString& path)
    {
        if (m_folders.contains(path))
            return {};
        if (!QDir().mkpath(m_folder + QLatin1Char('/') + path))
            return notWritten(path, QObject::tr("the folder could not be made."));
        m_folders.insert(path);
        return {};
    }

    Result<> file(ArchiveReader::File* from, const QString& path)
    {
        TRY(above(path))
        // NewOnly: on a disk with short names a second name can lead to a file that is there.
        QFile out(m_folder + QLatin1Char('/') + path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Unbuffered))
            return notWritten(path, out.errorString());

        const qint64 stated = from->entry().size;
        qint64 end = 0;
        const auto contents = from->read([&](const char* data, qint64 size, qint64 offset) -> Result<> {
            if (size <= 0)
                return {};
            // More than it said it was, or going back over what was written.
            if (offset < end || (stated >= 0 && (offset > stated || size > stated - offset)))
                return std::unexpected{ ArchiveRules::damaged(path) };
            // A hole counts as well: Windows fills it.
            TRY(take(offset - end + size))
            if (offset != end && !out.seek(offset))
                return notWritten(path, out.errorString());
            if (out.write(data, size) != size)
                return notWritten(path, out.errorString());
            end = offset + size;
            return {};
        });
        TRY(contents)
        if (stated > end) {
            if (!from->isSparse())
                return std::unexpected{ ArchiveRules::damaged(path) };
            TRY(take(stated - end))
            if (!out.resize(stated))
                return notWritten(path, out.errorString());
        }
#ifndef Q_OS_WIN
        if (from->isExecutable())
            out.setPermissions(out.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser | QFileDevice::ExeGroup | QFileDevice::ExeOther);
#endif
        if (from->hasDateTime())
            out.setFileTime(from->dateTime(), QFileDevice::FileModificationTime);
        out.close();
        return {};
    }

    Result<> link(const QString& target, const QString& path)
    {
        TRY(above(path))
        std::error_code error;
        std::filesystem::create_symlink(std::filesystem::path(target.toStdU16String()),
                                        std::filesystem::path((m_folder + QLatin1Char('/') + path).toStdU16String()), error);
        if (error)
            return notWritten(path, QString::fromLocal8Bit(error.message().c_str()));
        return {};
    }

    // Another name of a file that was written before. A copy is the same to whoever reads it, and nothing is tied together.
    Result<> again(const QString& written, const QString& path)
    {
        TRY(above(path))
        QFile file(m_folder + QLatin1Char('/') + written);
        TRY(take(file.size()))
        if (!file.copy(m_folder + QLatin1Char('/') + path))
            return notWritten(path, file.errorString());
        return {};
    }

   private:
    Result<> above(const QString& path)
    {
        const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
        return slash < 0 ? Result<>() : folder(path.left(slash));
    }

    Result<> take(qint64 bytes)
    {
        TRY(m_room.take(bytes))
        if (m_room.taken() - m_measured < kMeasureEvery)
            return {};
        m_measured = m_room.taken();
        return m_room.measured(freeAt(m_folder));
    }

    QString m_folder;
    ArchiveRules::Room m_room;
    qint64 m_measured = 0;
    QSet<QString> m_folders;
};

}  // namespace

Result<Unpacked> unpackInto(const UnpackJob& job, const QString& folder)
{
    ArchiveReader reader(job.archive);

    ArchiveRules::Listing listing(job.source, job.subfolder, job.rename);
    const auto listed = reader.readThrough([&](ArchiveReader::File* file) -> Result<> {
        if (job.step && !job.step(0, 0, {}))
            return stopped();
        return listing.add(file->entry());
    });
    TRY(listed)
    TRY(listing.finish())

    Writer writer(job.source, folder);
    TRY(writer.fits(listing.statedSize()))

    Unpacked done;
    done.leftOut = listing.leftOut();
    const QList<Place>& places = listing.places();
    QList<Place> copies;
    qsizetype next = 0;
    const auto written = reader.readThrough([&](ArchiveReader::File* file) -> Result<> {
        // What was checked is what is unpacked, also when somebody writes to the archive meanwhile.
        if (next >= places.size() || places.at(next).name != file->filename())
            return std::unexpected{ ArchiveRules::damaged({}) };
        const Place& place = places.at(next++);
        if (job.step && !job.step(next, places.size(), place.path))
            return stopped();
        if (place.path.isEmpty())
            return {};
        switch (place.kind) {
            case Kind::Folder:
                return writer.folder(place.path);
            case Kind::File:
                // whatever the entry has become since, it is written as a plain file
                TRY(writer.file(file, place.path))
                break;
            case Kind::Link:
                TRY(writer.link(place.target, place.path))
                break;
            case Kind::HardLink:
                copies.append(place);
                break;
            case Kind::Other:
                return {};
        }
        done.files.append(place.path);
        return {};
    });
    TRY(written)
    if (next != places.size())
        return std::unexpected{ ArchiveRules::damaged({}) };
    for (const Place& place : std::as_const(copies)) {
        TRY(writer.again(place.target, place.path))
    }
    if (job.step && !job.step(places.size(), places.size(), {}))
        return stopped();
    return done;
}

Result<Unpacked> unpack(const UnpackJob& job)
{
    auto work = std::make_unique<Staging>(Staging::folderOf(job.target));
    // Beside it is not always ours to write in; the folder itself is.
    if (!work->isValid())
        work = std::make_unique<Staging>(job.target);
    if (!work->isValid())
        return std::unexpected{ Staging::noFolder() };
    auto done = unpackInto(job, work->fresh());
    if (!done)
        return done;
    const auto moved = work->moveInto(job.target);
    if (!moved)
        return std::unexpected{ moved.error() };
    return done;
}

}  // namespace MMCZip
