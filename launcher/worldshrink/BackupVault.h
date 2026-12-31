// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

#include "portalsettings/WorldBackups.h"

// World backups without what they have in common.
//
// Two backups of a world are nearly the same, but as zips they share nothing: each packs every chunk again. Here a zip is
// taken apart down to the chunks. What an older backup already has is not kept again, a chunk that changed is kept as the
// difference to how it was first, and all of it is packed with zstd. A run of ten backups takes about as much as two.
//
// It is the zip that comes back, not something like it: every byte, with the same SHA-256. That is tried from what is on
// the drive before the zip goes, and one that does not come back the same stays a zip. No world is ever touched.
//
// In <instance>/backups/shrunk: a .pack holds the pieces a backup brought, a .list says how its zip is made of the pieces
// in all packs. All of it is for a worker thread.
namespace WorldShrink {

struct Watch {
    std::function<bool()> stop;
    std::function<void(double)> told;  // 0 to 1
    // Somebody waits for it. Otherwise it only takes what nothing else on the PC wants.
    bool awaited = false;
    bool stopped() const { return stop && stop(); }
    void say(double done) const
    {
        if (told)
            told(done);
    }
};

struct Shrunk {
    QString list;    // the file that describes it
    QString origin;  // where the zip was and comes back to
    QString world;
    PortalSettings::BackupFile::Maker maker = PortalSettings::BackupFile::Maker::Portal;
    qint64 zipBytes = 0;
    qint64 madeMs = 0;
    QByteArray sum;      // SHA-256 of the zip
    QJsonArray ftbLine;  // what the FTB mod's list said about it
    QStringList packs;
    // The zip is still there as well: it was cut off before the last step, and the next run finishes it.
    bool both = false;
};

QString folderOf(const QString& instanceRoot);
// Newest first. `unread` is how many lists are there and cannot be read.
QList<Shrunk> shrunkOf(const QString& instanceRoot, int* unread = nullptr);
// What all of them take on the drive together.
qint64 bytesOf(const QString& instanceRoot);

// Which backups may be shrunk, oldest first. The newest whole one of each world stays a zip that any program opens, so
// there is always one that depends on nothing.
QList<PortalSettings::BackupFile> shrinkable(const QList<PortalSettings::BackupFile>& files);

enum class End {
    Done,
    Stopped,
    NothingToGain,
    NotTheSame,  // it would not come back to the byte
    Busy,        // it changed meanwhile, or something has it open
    NoRoom,
    Unreadable,
    Failed,
};
// Not one that was tried before, as it is now, and gained nothing or did not come back the same.
bool worthTrying(const QString& instanceRoot, const PortalSettings::BackupFile& backup);
// One backup. The zip is removed as the last step, after what is on the drive has made the same zip again.
End shrink(const QString& instanceRoot, const PortalSettings::BackupFile& backup, const Watch& watch = {});

// Makes the zip again at this place, which must be free. It has its name only once it is complete and the same.
End writeZip(const QString& instanceRoot, const Shrunk& shrunk, const QString& path, const Watch& watch = {});
// Makes it a zip again where it was, and takes it out of here.
End putBack(const QString& instanceRoot, const Shrunk& shrunk, const Watch& watch = {});

struct Tally {
    int count = 0;
    qint64 were = 0;   // bytes as zips
    qint64 bytes = 0;  // that they take now, for all of the instance
    int more = 0;      // zips that can be shrunk
    qint64 moreBytes = 0;
};
Tally tallyOf(const QString& instanceRoot, const QList<PortalSettings::BackupFile>& files);

// All that can be shrunk in one instance, one after the other. `end` is why it stopped early, Done when it did not.
struct Run {
    int count = 0;
    qint64 saved = 0;
    int kept = 0;  // stay zips: nothing to gain, or they would not come back the same
    End end = End::Done;
};
Run shrinkAll(const QString& instanceRoot, const Watch& watch = {});
// All of them are zips again.
Run putAllBack(const QString& instanceRoot, const Watch& watch = {});

// Removes what a run that was cut off left half written.
void clearUnfinished(const QString& instanceRoot);

}  // namespace WorldShrink
