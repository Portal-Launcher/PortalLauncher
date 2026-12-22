// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QMutex>
#include <QString>

#include <optional>

#include "portalsettings/DiskScan.h"

// The few things the shared mod store does to files, done so that a file
// never goes missing on the way: a new name is made beside the old one and
// renamed over it, which the file system does in one step.
namespace StoreFiles {

// Why a second name could not be made. The store reacts to each differently:
// another drive gets a store of its own, a full entry gets a twin, a drive
// that cannot link at all keeps plain copies and says so.
enum class Link {
    Made,
    Exists,
    OtherDrive,
    TooManyLinks,
    Unsupported,
    ReadOnly,
    DiskFull,
    Busy,
    Missing,
    Failed,
    // It could be linked, but not kept from being written into through one of its names.
    Unguarded,
};

QString describe(Link why);
// One word for the page: drive, unsupported, readonly, full, busy, failed.
QString code(Link why);

// Gives `existing` the second name `name`. `name` must not exist yet.
Link link(const QString& existing, const QString& name);

// Renames `from` over `to` in one step, so `to` always exists, old or new.
// A file held open (a running game, an antivirus scan) is tried a few times
// before giving up. On failure `from` is left where it was.
bool replace(const QString& from, const QString& to);

// The name a swap is prepared under, beside the file it replaces. The mod
// loaders only read .jar and .zip names, so this is never picked up.
QString swapName(const QString& target);
bool isSwapName(const QString& fileName);

// `target` becomes another name of `entry`, and from its second use on nobody can write
// into it through any of them (see StoreGuard): made beside it, then renamed over
// it. When the drive cannot link and `copyIfNot` is set, a copy goes in the
// same way. Returns Made for a link, otherwise why there is none; `copied`
// then says whether a copy went in instead.
Link placeLinked(const QString& entry, const QString& target, bool copyIfNot, bool* copied = nullptr);

// A plain copy made under a temporary name and renamed into place.
bool copyInto(const QString& source, const QString& target);

// Byte for byte, read side by side.
bool sameBytes(const QString& a, const QString& b);

// Lower case hex SHA-1 of the file, empty when it cannot be read.
QString sha1Of(const QString& path);

using Identity = PortalSettings::FileIdentity;
std::optional<Identity> identity(const QString& path);

// The volume a path is on, as a number the file system gives it; 0 when unknown.
quint64 volumeOf(const QString& path);

// True for a folder that a cloud client keeps in step with the internet
// (OneDrive, Dropbox and the like, see CloudFolders). Each name of a linked file would upload as a file of its own,
// and the client is free to replace a file with a fresh copy, so the store
// keeps out of such folders.
bool inCloudFolder(const QString& path);

// Read-only files cannot be renamed over on Windows; the store leaves them be.
bool isReadOnly(const QString& path);

// Held while a swap is under way or an entry is removed. A swap name seen while
// holding it is a leftover of a run that was stopped, never one in progress.
QMutex& lock();

}  // namespace StoreFiles
