// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QtGlobal>

// Makes single files take less room without changing them. Windows can keep a file packed on the drive and hand every
// program the bytes it always had: the same content, size, date and name. When a program opens such a file to write
// into it, Windows unpacks it first, so nothing has to know about this, and nothing can be stuck with it.
//
// On other systems nothing here does anything, and possible() says so.
namespace DiskPress {

// Whether the drive this is on can do it: Windows, NTFS.
bool possible(const QString& path);

// What the file really takes on the drive.
qint64 takenBy(const QString& path);
// What a file of this size takes when it is not packed.
qint64 plainSize(qint64 size);
bool isPressed(const QString& path);

// Packs a file that was just written through this handle, which stays open. The file is unchanged when it is false.
bool pressOpen(int handle);

// Files that were tried and hardly got smaller, so nobody tries them again until they change. Any thread.
class Tried {
   public:
    // An empty name keeps it in memory only.
    explicit Tried(const QString& file = {});
    bool has(const QString& path, qint64 size, qint64 modified) const;
    void add(const QString& path, qint64 size, qint64 modified);
    void save();

   private:
    QString m_file;
    mutable QMutex m_lock;
    QSet<quint64> m_known;
    bool m_changed = false;
};

enum class End {
    Done,
    NothingToGain,
    Guarded,  // write-protected, a link, only in the cloud, or something hangs on this very file
    Busy,
    NoRoom,
    Failed,
};

enum class Way {
    // The file itself. For what was downloaded and can be again, and for files with several names, which all gain.
    InPlace,
    // A packed copy is written beside it, flushed, read back and compared, and takes its place in one step. For what is
    // nowhere else: at any moment, also when the power goes, a whole file is there.
    Beside,
};

// Reading a packed file costs the processor something. Less gain than an eighth is not worth that.
bool worthIt(qint64 plain, qint64 packed);

End press(const QString& path, Way way, Tried& tried, qint64* saved);
// As it was before. True as well when it was not packed.
bool unpress(const QString& path);

// What press() writes next to a file. One that is left over never was the only copy.
bool isLeftover(const QString& fileName);

}  // namespace DiskPress
