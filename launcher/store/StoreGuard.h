// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// One copy of a file under several names has one danger: whoever writes into it through one name changes it for all.
// So while a stored file is used in more than one place, writing into it is refused by the drive itself, whichever
// program tries. Reading, renaming, replacing, switching off, deleting and copying stay as they are, and so does a mod
// updater that brings a new file, which is how all of them work.
//
// On Windows it is one entry in the file's own access list, on other systems the file's write bits.
namespace StoreGuard {

// Refuses writing into the file. False where that cannot be done; the file must not be shared then.
bool close(const QString& path);
// Takes back exactly what close() did.
bool open(const QString& path);
bool isClosed(const QString& path);

// Closed while the file has more names than `alone`, open otherwise. False when it should be closed and cannot be.
bool settle(const QString& path, quint32 alone = 2);

// For something of Portal's own that has to write to this name: gives it a file of its own first if it shares a closed
// one. The others keep theirs.
bool letGo(const QString& path);

// For tests: no file can be closed, like on a drive that keeps no access rights.
void setRefusing(bool refuse);

}  // namespace StoreGuard
