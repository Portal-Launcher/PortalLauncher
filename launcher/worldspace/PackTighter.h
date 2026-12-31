// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

#include <atomic>
#include <functional>

class QFile;

namespace DiskPress {
class Tried;
}

// Closes the gaps in region files. Minecraft puts a chunk that has grown at the end and leaves a hole where it was, and
// never makes a file smaller. The chunks themselves stay byte for byte what they were: they only move together.
namespace WorldSpace {

// The world is Portal's for as long as this lives: a game that wants to open it is told that it is in use, the way a
// second game would be. Nothing is written into the lock file.
class WorldHold {
   public:
    explicit WorldHold(const QString& world);
    ~WorldHold();
    WorldHold(const WorldHold&) = delete;
    WorldHold& operator=(const WorldHold&) = delete;
    // False when a game has it, or when that cannot be told.
    bool held() const { return m_held; }

   private:
    QString m_world;
    bool m_held = false;
#ifdef Q_OS_WIN
    void* m_file = nullptr;
#else
    int m_file = -1;
#endif
};

// Everything written to a file that is open for writing is on the disk when this comes back, and not only on its way there.
bool toDisk(QFile& file);

// Less than this is not worth writing a file anew.
constexpr qint64 WORTH_PACKING = 64LL * 1024;

enum class Packing {
    Done,
    NothingToGain,
    LeftAlone,  // something in it is not as it should be
    Guarded,    // write-protected, a link, with a second name, or only in the cloud
    Busy,       // another program has it open or wrote into it meanwhile
    NoRoom,
    Failed,
};

// The same region without its gaps, or nothing when any chunk in it cannot be followed for certain.
QByteArray withoutGaps(const QByteArray& region);
// Whether both hold the same chunks, each byte for byte, saved at the same times.
bool sameChunks(const QByteArray& one, const QByteArray& other);

// Whether this drive puts a file in the place of another in one step that a power cut cannot split. Memory sticks and
// network drives do not, so no world is packed there.
bool changesNamesInOneStep(const QString& path);

// One file: the new one is written beside it, read back and compared, and takes its place in one step. At any moment,
// also when the power goes, the old one or the new one is there whole, on a drive where the above is so.
// `saved` is how much smaller it is.
//
// With `press` the new file is packed by the drive as well, see diskpress/Press.h, and `saved` is what that frees. A region
// without gaps is written anew for that too: what lies behind the end of each chunk is old bytes nobody reads, and they
// are zeros afterwards.
Packing packRegion(const QString& path, qint64* saved, DiskPress::Tried* press = nullptr);

struct Packed {
    enum class End { Whole, Stopped, WorldOpen, NoRoom } end = End::Whole;
    qint64 saved = 0;
    int files = 0;
    int leftAlone = 0;  // cannot be followed for certain
    int guarded = 0;    // not Portal's to write into
    int notNow = 0;     // in use by another program, or not to be written just then
};
// All of a world's region files but those of a dimension that was left behind. `told` hears how far it is, 0 to 1.
Packed packWorld(const QString& world, const std::atomic_bool& stop, const std::function<void(double)>& told = {}, DiskPress::Tried* press = nullptr);

}  // namespace WorldSpace
