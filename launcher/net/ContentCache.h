// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 */

#pragma once

#include <QSet>
#include <QMutex>
#include <QString>
#include <QStringList>

#include "store/StoreFiles.h"
#include <memory>

#include "tasks/WorkerTask.h"

/** The shared mod store: every mod, resource pack and shader pack file is kept
 *  once, and an instance's mods folder holds ordinary names that are second
 *  names (hard links) of that one copy. The game, the loaders and every mod see
 *  a normal folder.
 *
 *  One identity per file: entries are named by SHA-1 whatever hash a platform
 *  hands over, and other hashes are remembered as aliases. An entry is in use
 *  while anything else has a name for it (an instance, a good set backup, the
 *  recycle bin); the sweep removes an entry once the store's own name is the
 *  last one, so nothing unused is kept and an undo never loses its file.
 *
 *  Files are re-verified against their hash every time they leave the store,
 *  and a damaged entry is dropped so the next attempt downloads fresh.
 *
 *  Install pipelines call find, then deploy, then store after a download.
 */
namespace ContentCache {

/** Absolute path of the stored file for this hash, or empty when absent.
 *  Never modifies the entry. */
QString find(const QString& hashType, const QString& hash);

/** Take a verified file into the store. A file whose bytes are stored already
 *  becomes another name of the stored copy; a new one becomes the entry. */
void store(const QString& hashType, const QString& hash, const QString& filePath);

/** Put a stored file at destPath: re-verify the hash, then link it there in one
 *  step (copy where the drive cannot link). Returns false and drops the entry
 *  when it no longer matches its hash, so callers fall back to a fresh
 *  download. */
bool deploy(const QString& cachedPath, const QString& destPath, const QString& hashType, const QString& hash);

/** Every file is read whole on its way in and out, so an install hands the store its list and goes on when it is done.
 *  These three do it on another thread. */

/** One file the store is known to have. Fails when it could not be put in place after all. */
class CopyTask : public WorkerTask {
    Q_OBJECT

   public:
    CopyTask(const QString& cachedPath, const QString& destPath, const QString& hashType, const QString& hash);
};

/** A file as an install knows it: where it goes, and what is in it. */
struct Wanted {
    QString path;
    QString hashType;
    QString hash;
};

/** Puts in place every one of these the store has. Never fails: taken() says which are there, the rest are to be downloaded. */
class TakeTask : public WorkerTask {
    Q_OBJECT

   public:
    explicit TakeTask(const QList<Wanted>& files) : TakeTask(files, std::make_shared<QSet<QString>>()) {}
    /** Paths as they were given. Complete once the task has succeeded. */
    const QSet<QString>& taken() const { return *m_taken; }

   private:
    TakeTask(const QList<Wanted>& files, const std::shared_ptr<QSet<QString>>& taken);
    std::shared_ptr<QSet<QString>> m_taken;
};

/** Takes these downloaded and checked files into the store. Never fails: a file it cannot keep stays what it is. */
class KeepTask : public WorkerTask {
    Q_OBJECT

   public:
    explicit KeepTask(const QList<Wanted>& files);
};

// ---- Where it lives

/** The main store, cache/content under the data folder. */
QString folder();
/** For tests, and for a data folder that is not the working directory. */
void setFolder(const QString& path);
/** Folders that hold instances. An instance folder on another drive than the
 *  data folder gets a store of its own in `.portal-store`, since a file can only
 *  have names on one drive. */
void setInstanceFolders(const QStringList& folders);
QStringList instanceFolders();
/** Every store folder that exists, the main one first. */
QStringList folders();
/** The store on the same drive as `path`. Empty when the store keeps out of
 *  that place (a folder a cloud client keeps in step). */
QString folderFor(const QString& path);
/** The folder of aliases: other hashes of a stored file, each naming its SHA-1. */
QString aliasFolder();

// ---- Entries

/** Splits "sha1-0123..." (or a twin "sha1-0123...~2") into kind and hash. */
bool parseEntryName(const QString& fileName, QString* kind = nullptr, QString* hash = nullptr);
/** The files the store takes: jars and zips, switched on or off. Configs,
 *  worlds and anything else that changes never go in. */
bool isContentName(const QString& fileName);
/** The entry for these bytes on the drive of `near`, or empty. */
QString entryFor(const QString& sha1, const QString& near);
QString readAlias(const QString& hashType, const QString& hash);
void writeAlias(const QString& hashType, const QString& hash, const QString& sha1);

struct Adoption {
    enum What {
        Shared,   // already a name of the stored copy
        Linked,   // the same bytes were stored: the file is now a name of that copy
        Added,    // new bytes: the file itself became the entry
        Kept,     // stays a copy of its own (the drive cannot link, or the store keeps out)
        Busy,     // held open by something; tried again later
        Damaged,  // the entry with this hash had other bytes and was replaced by this file
        Skipped,  // not a file the store takes, or unreadable
    };
    What what = Skipped;
    QString sha1;
    QString entry;
    qint64 bytes = 0;
    // What the drive really gave back.
    qint64 freed = 0;
    StoreFiles::Link why = StoreFiles::Link::Made;
};

/** Takes a file that is already in an instance into the store, comparing bytes
 *  before anything is replaced. `sha1` saves reading the file when known. */
Adoption adopt(const QString& path, const QString& sha1 = {});

// ---- Living alongside the sweep

/** Held while a name is made or an entry removed, so the sweep never removes
 *  an entry in the moment between being found and being linked. */
QMutex& lock();
/** Entries handed out lately are left alone by the sweep for a while. */
void remember(const QString& entryPath);
bool rememberedWithin(const QString& entryPath, qint64 ms);

}  // namespace ContentCache
