// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

/*
 * Puts a finished new version of an instance's files in the place of the old one: all of it or none of it.
 *
 * An update used to take the old files away, download for minutes and then copy the new ones in one by one. Anything
 * that stopped it in between left an instance that was neither version. Here nothing is touched before everything is
 * ready, and what happens then is written down first, in `.portal-swap` in the instance folder:
 *
 *   swap.json   what comes in and what goes. While this is there the instance is between two versions.
 *   kept/...    the old files, moved here under their own names.
 *   done.json   swap.json, renamed once the last file is in place. From then on it is the new version.
 *
 * Whoever finds a swap.json puts the old files back, and whoever finds a done.json finishes. Both can be stopped and
 * started again any number of times.
 */
namespace FolderSwap {

// The folder's name in the instance folder.
extern const char* const Folder;

struct Plan {
    // The instance folder, and the folder with the new files in the same places.
    QString live;
    QString staged;
    // Files of the old version that the new one does not have, relative to `live`.
    QStringList gone;
    // Asked with the path of every new file, relative to `live`: true leaves it out.
    std::function<bool(const QString& path)> leaveOut;
    // Written down with the rest, for finish().
    QJsonObject after;
    std::function<void(int done, int total)> progress;
    // For the tests: the power goes out before the nth step.
    int stopBefore = -1;
};

// Empty when the new version is in place, and finish() is due. Else why it is not, and everything is as it was.
// Takes as long as it takes to rename the files; made for a worker thread.
QString swap(const Plan& plan);

// Whether a swap of this folder is under way in this run of the launcher.
bool underWay(const QString& live);
// For whoever calls swap(), from before it looks at the folder until finish() is through. Also for whoever else needs
// all files of the folder to stay as they are for a while; `why` is what settle() then says, a sentence for the player.
// False when somebody has it already: then nothing may be started, nor released.
[[nodiscard]] bool claim(const QString& live, const QString& why = {});
void release(const QString& live);

// Held by whoever copies or packs the folder for a while: an update waits until all of these are gone, so no copy is half
// the one version and half the other. Ask settle() first.
class Reading {
   public:
    explicit Reading(const QString& live);
    ~Reading();
    Reading(const Reading&) = delete;
    Reading& operator=(const Reading&) = delete;

   private:
    QString m_key;
};
bool beingRead(const QString& live);

// Before anything reads or uses the folder: puts back what an interrupted swap had moved. Empty when the folder is
// whole and nobody is at work on it, else why not. One look for a folder when there is nothing to do.
// `putBack` is set when files were moved, so what was read from them before is out of date.
// A file another program has open is waited for, on the thread the window draws on only for a moment.
QString settle(const QString& live, bool* putBack = nullptr);
// Only looks, for who must not touch the folder: a swap was cut off or another Portal is at it. Whether somebody here has
// the folder, and why, is what claimedBy() says.
bool unfinished(const QString& live);
QString claimedBy(const QString& live);

// What a finished swap still has to say (Plan::after). Nothing when there is none, or it cannot be read right now.
std::optional<QJsonObject> after(const QString& live);
// That has been taken care of: the old files go.
void finish(const QString& live);

// On to the disk, before an original goes: a file that is only copied may be empty after a power cut.
bool flushToDisk(const QString& path);

}  // namespace FolderSwap
