// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

#include <functional>

#include "Result.h"
#include "archive/ArchiveRules.h"

// The one way an archive gets onto the disk. The list of contents is read first and checked against ArchiveRules; then
// the files are written to a folder of their own, and only a finished one goes to its place (Staging). Contents, names,
// dates and whether a file can be run are taken over; owners, access lists and other marks never are.
// Errors are sentences for the person.
namespace MMCZip {

struct UnpackJob {
    QString archive;
    // Made when it is not there. Files in it are replaced by ones of the same name, the others stay.
    QString target;
    // Only what lies in this folder of the archive, without the folder.
    QString subfolder;
    ArchiveRules::Source source = ArchiveRules::Source::Stranger;
    // Another path for an entry, or an empty one to leave it out.
    ArchiveRules::Listing::Rename rename;
    // Called for every entry. False stops, and nothing was changed.
    std::function<bool(qint64 done, qint64 total, const QString& path)> step;
};

struct Unpacked {
    // Paths within the target.
    QStringList files;
    // Links in an own backup of an older Portal, which are not made again.
    QStringList leftOut;
};

Result<Unpacked> unpack(const UnpackJob& job);

// The same into `folder`, a new one that is nobody's yet, for who looks at it before it goes anywhere. `target` is not
// used. After a failure there may be something in it.
Result<Unpacked> unpackInto(const UnpackJob& job, const QString& folder);

}  // namespace MMCZip
