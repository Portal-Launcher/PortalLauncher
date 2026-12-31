// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>

#include "MapBook.h"
#include "Nbt.h"
#include "WorldFiles.h"

namespace WorldSpace {

// Reads one world for its map, from the middle outwards and out of everybody's way: on one to three threads of the lowest
// rank, and not at all while a game runs or the world is open. It can be stopped between any two chunks. Only reads.
class WorldScan : public QObject {
    Q_OBJECT

   public:
    struct Totals {
        int chunks = 0;
        int damaged = 0;
        qint64 used = 0;
        qint64 spare = 0;
        int regions = 0;  // read so far
        int all = 0;
        int failed = 0;  // files that could not be read
        int away = 0;    // files that are not on this PC but in somebody's cloud
        QList<Heavy> heavy;
    };

    // `jars` teach the colours. `cache` is the folder all worlds' maps are in.
    WorldScan(QString world, QStringList jars, const QString& cache, QObject* parent = nullptr);
    // Waits for nothing: a slow disk holds up what reads it, not whoever closes the map.
    ~WorldScan() override;

    void start();
    // Stops at the next chunk; start() goes on where it was.
    void pause();
    bool running() const { return m_running; }
    bool finished() const { return m_finished; }

    const std::shared_ptr<MapBook>& book() const { return m_book; }
    // Only good on this object's thread, after listed().
    const Content& content() const { return m_content; }
    const LevelFacts& facts() const { return m_facts; }
    Lock lock() const { return m_state; }
    Totals totals(int dimension) const;

   signals:
    // What there is and how big it is. Comes within a moment, also for a big world.
    void listed();
    // There is something new to draw of it: its outline, or all of it.
    void regionReady(int dimension, int x, int z);
    // As often as is worth looking at.
    void progressed();
    void ended();

   private:
    struct Work {
        int dimension = 0;
        RegionFile file;
    };
    // Shared with the threads, which can outlive this object by a chunk.
    struct Shared {
        std::atomic_bool stop{ false };
        std::atomic_int left{ 0 };
        QMutex lock;
        QList<Work> todo;
        // Every region of each dimension, until the book has been held against it. Empty when not all could be listed.
        QList<QList<RegionPlace>> there;
        QList<Totals> totals;
        Colours colours;
        QHash<int, QByteArray> numbers;
    };

    void go();
    void begin();
    void work();

    QString m_world;
    QStringList m_jars;
    QString m_cache;
    std::shared_ptr<MapBook> m_book;
    std::shared_ptr<Shared> m_shared;
    QThreadPool* m_pool;
    QTimer m_wait;
    Content m_content;
    LevelFacts m_facts;
    Lock m_state = Lock::Free;
    bool m_listed = false;
    bool m_running = false;
    bool m_finished = false;
};

}  // namespace WorldSpace
