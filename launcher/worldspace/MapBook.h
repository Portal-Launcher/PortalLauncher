// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCache>
#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QStringList>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>

#include "Blocks.h"
#include "Region.h"
#include "WorldFiles.h"

// The map of a world: what each region looks like and weighs, kept on disk so a world is read once and after that only
// where it changed; and the pictures of it at any distance. Any thread.
namespace WorldSpace {

struct ChunkFact {
    enum Flag : quint8 {
        There = 1,
        Finished = 2,
        Damaged = 4,  // it is there and cannot be read
        Strange = 8,  // stored in a way Portal does not know, which is no damage
    };
    quint32 bytes = 0;
    qint32 lived = -1;  // seconds somebody was near; -1 when it does not say
    quint8 flags = 0;
};

// Why a chunk is as big as it is.
struct Heavy {
    int chunkX = 0;
    int chunkZ = 0;
    qint64 bytes = 0;
    int things = 0;  // chests, furnaces, signs and machines in it
    QByteArray most;
    int mostCount = 0;
};

struct RegionLook {
    QImage land;  // 512 by 512, a dot for each block; clear where there is nothing
    std::array<ChunkFact, CHUNKS> facts{};
    QList<Heavy> heavy;  // the biggest few
    bool good = false;
    bool away = false;  // not read, because that would download it
    // For the shares of the whole world.
    qint64 used = 0;
    qint64 spare = 0;  // room in the file no chunk uses
    int chunks = 0;
    int damaged = 0;
    int newest = 0;  // data versions
    int oldest = 0;
};

// Reads one region file from start to end, and the .mcc files that belong to it.
RegionLook lookAt(const RegionFile& file, Blocks& blocks, const std::atomic_bool* stop);

enum class Layer { Land, Size, Lived };
// The colours a layer goes through from little to much, for the map and for its legend.
QList<QRgb> rampOf(Layer layer);
double shareOfSize(quint32 bytes);
double shareOfLived(qint32 seconds);

class MapBook {
   public:
    // `folder` is where the pictures of this world are kept.
    explicit MapBook(QString folder);

    // What the dimensions are called, so what is kept of one is never taken for another when their order changes. Before
    // anything else; without it they go by their number.
    void setNames(const QStringList& names);

    // Another world can get the folder of one that is gone, and its map with it. When what is kept here is of a world with
    // another seed, it goes. Before anything is read from the book.
    void belongsTo(qint64 seed);
    // Forgets the regions of a dimension that are not in `there`: an older state of the world has fewer of them.
    void only(int dimension, const QList<RegionPlace>& there);

    // Uses what is kept of a region when the file is still the same. False when it has to be read; until then the map
    // shows it as it was last time.
    bool recall(int dimension, const RegionFile& file, RegionLook* look = nullptr);
    void put(int dimension, const RegionFile& file, const RegionLook& look);
    // Whether the map already shows a region as it was last time, without a file of its own being opened.
    bool known(int dimension, RegionPlace place);
    // What the whole world looks like from afar goes into one file, so it is there at once the next time: a file for each
    // region is a thousand files to open. Without it, or when it is older, the regions' own files say the same.
    void save();
    // The list of files alone gives a world its shape: a square for each region, as heavy as its file. Nothing is opened,
    // which on a PC that looks into every file it opens takes longer than all the rest. False when more is known already.
    bool sketch(int dimension, const RegionFile& file);
    // The first bytes of a region file say which chunks it has and how big each is. That is a thousandth of the work of
    // reading it, so a world of any size has its shape and its sizes on the map in a moment. False when there is more
    // known about it already, or nothing to show.
    bool outline(int dimension, const RegionFile& file);

    // One picture of 512 by 512. At level 0 a dot is a block and the picture a region; each level up halves it.
    // Null when nothing in it has been read.
    QImage tile(int dimension, Layer layer, int level, int x, int z);

    // One chunk, for the pointer over it. Nothing when it is not there or not read.
    std::optional<ChunkFact> factAt(int dimension, int chunkX, int chunkZ);

    // The chunk somebody was near for longest, and for about how many seconds. Nothing when it is not said anywhere.
    struct Longest {
        int chunkX = 0;
        int chunkZ = 0;
        qint64 seconds = 0;
    };
    std::optional<Longest> longest(int dimension);

    static constexpr int TILE = 512;

    const QString& folder() const { return m_folder; }
    // Keeps what is on disk under `most` bytes: the worlds not looked at for longest go first. `keep` stays.
    static void trim(const QString& root, qint64 most, const QString& keep);

   private:
    struct Small {
        QImage land;                       // 32 by 32, a dot for each chunk
        std::array<quint8, CHUNKS> size{};   // 0 is nothing there
        std::array<quint8, CHUNKS> lived{};  // 255 is not said
        bool sketched = false;               // only from the list of files
    };
    // What the counts of a world need of a region that has been read, and which state of its file that was.
    struct Brief {
        qint64 size = 0;
        qint64 modified = 0;
        qint64 used = 0;
        qint64 spare = 0;
        int chunks = 0;
        int damaged = 0;
        int newest = 0;
        int oldest = 0;
        QList<Heavy> heavy;
    };
    struct Loaded {
        QImage land;    // 512
        QImage middle;  // 128
        std::array<ChunkFact, CHUNKS> facts{};
    };
    using Key = QPair<int, quint64>;
    static Key keyOf(int dimension, int x, int z);
    QString nameOf(int dimension) const;
    int numberOf(const QString& name) const;
    QString fileOf(int dimension, RegionPlace place) const;
    std::shared_ptr<Loaded> loaded(int dimension, RegionPlace place, bool whole);
    void remember(int dimension, RegionPlace place, const RegionLook& look, const QImage& middle);
    void brief(int dimension, RegionPlace place, qint64 size, qint64 modified, const RegionLook& look);
    // Reads the overview, once.
    void open();
    QString overview() const;

    QString m_folder;
    QStringList m_names;
    QMutex m_lock;
    QHash<Key, Small> m_small;
    std::once_flag m_opened;
    QHash<Key, Brief> m_brief;  // of those in m_small that have been read
    QSet<Key> m_files;          // regions with a file of their own, as it was when the book was opened
    bool m_changed = false;     // since the overview was written
    QCache<Key, std::shared_ptr<Loaded>> m_loaded;
};

}  // namespace WorldSpace
