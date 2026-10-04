// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace Onboarding {

// Bringing an instance over from another launcher. Worlds and settings are
// always copied. The folders that are big and that nothing rewrites in place
// (mods, resource packs, shader packs) can instead be hard-linked, which
// stores them once; that only works on the same drive, and a file that cannot
// be linked is copied.

// Is this path (relative to the folder being copied) one of the linkable ones?
// A MultiMC-format instance keeps its game folder one level down.
bool isSharedPath(const QString& relativePath, bool multiMCFormat);

struct TreeSize {
    qint64 bytes = 0;   // everything that would be copied
    qint64 shared = 0;  // the part of it that linking would not store again
    int files = 0;
};

// Sizes what a copy of `root` would take, skipping the same top-level names.
TreeSize measureTree(const QString& root, const QStringList& excludedTopLevel, bool multiMCFormat);

struct CopyOptions {
    QStringList excludedTopLevel;
    bool multiMCFormat = false;
    bool linkShared = false;
};

struct CopyReport {
    bool ok = false;
    bool cancelled = false;
    qint64 copiedBytes = 0;
    qint64 linkedBytes = 0;
    int copiedFiles = 0;
    int linkedFiles = 0;
    QString error;  // one sentence a person can read, empty on success
};

// Copies `from` into `to` (which may not exist yet). `progress` gets the bytes
// handled so far, `cancel` is looked at between files. The source is only read.
CopyReport copyTree(const QString& from, const QString& to, const CopyOptions& options, const std::function<void(qint64)>& progress,
                    const std::atomic<bool>& cancel);

}  // namespace Onboarding
