// SPDX-License-Identifier: GPL-3.0-only
#include "WorldScan.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "BlockTextures.h"
#include "PackTighter.h"

namespace WorldSpace {

namespace {

constexpr int HEAVIEST = 96;
// Room for the maps of all worlds together.
constexpr qint64 MOST_ON_DISK = 256LL * 1024 * 1024;

QString folderFor(const QString& cache, const QString& world)
{
    const QFileInfo info(world);
    const QString real = info.canonicalFilePath().isEmpty() ? info.absoluteFilePath() : info.canonicalFilePath();
    return QDir(cache).filePath(QString::fromLatin1(QCryptographicHash::hash(real.toUtf8(), QCryptographicHash::Sha1).toHex().first(20)));
}

// What somebody looks at right now is not done out of everybody's way: on a busy PC the lowest rank hardly gets a turn.
class InFront {
   public:
    InFront() { QThread::currentThread()->setPriority(QThread::NormalPriority); }
    ~InFront() { QThread::currentThread()->setPriority(QThread::LowestPriority); }
    Q_DISABLE_COPY_MOVE(InFront)
};

}  // namespace

WorldScan::WorldScan(QString world, QStringList jars, const QString& cache, QObject* parent)
    : QObject(parent)
    , m_world(std::move(world))
    , m_jars(std::move(jars))
    , m_cache(cache)
    , m_book(std::make_shared<MapBook>(folderFor(cache, m_world)))
    , m_shared(std::make_shared<Shared>())
    , m_pool(new QThreadPool)
{
    m_pool->setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2 - 1, 1, 3));
    m_pool->setThreadPriority(QThread::LowestPriority);
    m_wait.setSingleShot(true);
    m_wait.setInterval(20);
    connect(&m_wait, &QTimer::timeout, this, &WorldScan::go);
}

WorldScan::~WorldScan()
{
    m_shared->stop = true;
    // The threads end by themselves, and the pool goes after them.
    if (m_pool->activeThreadCount() == 0) {
        delete m_pool;
        return;
    }
    QThreadPool::globalInstance()->start([pool = m_pool] {
        pool->waitForDone();
        pool->deleteLater();
    });
}

WorldScan::Totals WorldScan::totals(int dimension) const
{
    const QMutexLocker locked(&m_shared->lock);
    return m_shared->totals.value(dimension);
}

void WorldScan::pause()
{
    m_shared->stop = true;
    m_running = false;
}

void WorldScan::start()
{
    if (m_running || m_finished)
        return;
    m_running = true;
    go();
}

void WorldScan::go()
{
    if (!m_running || m_wait.isActive())
        return;
    // Those that were told to stop finish their chunk first, or two would count the same region.
    if (m_pool->activeThreadCount() > 0) {
        m_wait.start();
        return;
    }
    m_shared->stop = false;
    if (m_listed) {
        work();
        return;
    }
    const QPointer<WorldScan> self(this);
    const auto shared = m_shared;
    m_pool->start([self, shared, world = m_world, book = m_book, cache = m_cache] {
        std::optional<InFront> front(std::in_place);
        const Lock state = lockOf(world);
        Content content = contentOf(world, &shared->stop);
        const LevelFacts facts = readLevel(world);
        if (shared->stop)
            return;
        // Says that this world's map was looked at, so it is not among the first to go.
        QDir().mkpath(book->folder());
        if (QFile used(QDir(book->folder()).filePath(QStringLiteral("used"))); used.open(QIODevice::WriteOnly))
            used.write(world.toUtf8());
        // Without a seed nothing is said about which world it is.
        if (facts.valid && facts.seed != 0)
            book->belongsTo(facts.seed);
        QMetaObject::invokeMethod(
            qApp,
            [self, state, content = std::move(content), facts] {
                if (!self || self->m_listed)
                    return;
                self->m_state = state;
                self->m_content = content;
                self->m_facts = facts;
                self->m_listed = true;
                self->begin();
            },
            Qt::QueuedConnection);
        // Nobody waits for this one.
        front.reset();
        MapBook::trim(cache, MOST_ON_DISK, book->folder());
    });
}

void WorldScan::begin()
{
    // The place people know is where they came into the world, so the map grows from there.
    QList<Work> todo;
    for (qsizetype d = 0; d < m_content.dimensions.size(); d++) {
        const Dimension& dimension = m_content.dimensions.at(d);
        const double scale = dimension.id == QLatin1String("minecraft:the_nether") ? 8.0 : 1.0;
        const double midX = dimension.id == QLatin1String("minecraft:the_end") ? 0 : m_facts.spawnX / scale / 512.0 - 0.5;
        const double midZ = dimension.id == QLatin1String("minecraft:the_end") ? 0 : m_facts.spawnZ / scale / 512.0 - 0.5;
        QList<RegionFile> land = dimension.land;
        std::sort(land.begin(), land.end(), [midX, midZ](const RegionFile& a, const RegionFile& b) {
            return std::hypot(a.place.x - midX, a.place.z - midZ) < std::hypot(b.place.x - midX, b.place.z - midZ);
        });
        for (const RegionFile& file : std::as_const(land))
            todo.append({ static_cast<int>(d), file });
    }
    QStringList names;
    for (const Dimension& dimension : std::as_const(m_content.dimensions))
        names.append(dimension.folder);
    m_book->setNames(names);
    QList<QList<RegionPlace>> there;
    if (m_content.whole) {
        for (const Dimension& dimension : std::as_const(m_content.dimensions)) {
            QList<RegionPlace> places;
            for (const RegionFile& file : dimension.land)
                places.append(file.place);
            there.append(places);
        }
    }
    // Taken from the end.
    std::reverse(todo.begin(), todo.end());
    {
        const QMutexLocker locked(&m_shared->lock);
        m_shared->todo = todo;
        m_shared->there = there;
        m_shared->totals = QList<Totals>(m_content.dimensions.size());
        for (qsizetype d = 0; d < m_content.dimensions.size(); d++)
            m_shared->totals[d].all = static_cast<int>(m_content.dimensions.at(d).land.size());
    }
    emit listed();
    if (m_running)
        work();
}

void WorldScan::work()
{
    const QPointer<WorldScan> self(this);
    const auto shared = m_shared;
    const auto end = [self] {
        if (!self || !self->m_running)
            return;
        self->m_running = false;
        {
            const QMutexLocker locked(&self->m_shared->lock);
            self->m_finished = self->m_shared->todo.isEmpty();
        }
        emit self->ended();
    };
    // While the world is open what is kept can be shown, and nothing of it is read.
    const bool open = m_state != Lock::Free;

    m_pool->start([self, shared, book = m_book, jars = m_jars, colours = QDir(m_cache).filePath(QStringLiteral("../block-colours")), world = m_world, open, end,
                  pool = m_pool] {
        std::optional<InFront> front(std::in_place);
        // What is kept comes first and all at once: a world looked at before is there in a moment.
        QList<Work> todo;
        QList<QList<RegionPlace>> there;
        {
            const QMutexLocker locked(&shared->lock);
            todo = shared->todo;
            there = std::exchange(shared->there, {});
        }
        const auto count = [shared](int dimension, const RegionLook& look) {
            const QMutexLocker locked(&shared->lock);
            Totals& all = shared->totals[dimension];
            all.regions++;
            all.failed += look.good || look.away ? 0 : 1;
            all.away += look.away ? 1 : 0;
            all.chunks += look.chunks;
            all.damaged += look.damaged;
            all.used += look.used;
            // What is too little to pack is no promise.
            all.spare += look.spare >= WORTH_PACKING ? look.spare : 0;
            all.heavy.append(look.heavy);
            std::sort(all.heavy.begin(), all.heavy.end(), [](const Heavy& a, const Heavy& b) { return a.bytes > b.bytes; });
            if (all.heavy.size() > HEAVIEST)
                all.heavy.resize(HEAVIEST);
        };
        const auto say = [self](int dimension, RegionPlace place) {
            QMetaObject::invokeMethod(
                qApp,
                [self, dimension, place] {
                    if (!self)
                        return;
                    emit self->regionReady(dimension, place.x, place.z);
                    emit self->progressed();
                },
                Qt::QueuedConnection);
        };
        // The shape of all of it goes before everything: as it was last time, or from the list of files alone. So a world of
        // any size is on the map before the first file of it is opened.
        for (qsizetype d = 0; d < there.size(); d++)
            book->only(static_cast<int>(d), there.at(d));
        for (const Work& one : std::as_const(todo))
            book->sketch(one.dimension, one.file);
        QMetaObject::invokeMethod(
            qApp,
            [self, todo] {
                for (const Work& one : todo) {
                    if (!self)
                        return;
                    emit self->regionReady(one.dimension, one.file.place.x, one.file.place.z);
                }
            },
            Qt::QueuedConnection);
        QList<Work> left;
        for (qsizetype i = todo.size() - 1; i >= 0; i--) {
            if (shared->stop) {
                left.append(todo.at(i));
                continue;
            }
            RegionLook look;
            const bool shown = book->known(todo.at(i).dimension, todo.at(i).file.place);
            if (book->recall(todo.at(i).dimension, todo.at(i).file, &look)) {
                count(todo.at(i).dimension, look);
                if (!shown || i == 0)
                    say(todo.at(i).dimension, todo.at(i).file.place);
            } else {
                left.append(todo.at(i));
            }
        }
        std::reverse(left.begin(), left.end());
        {
            const QMutexLocker locked(&shared->lock);
            shared->todo = left;
        }
        if (shared->stop)
            return;
        // From here on it is work nobody waits for.
        front.reset();
        book->save();
        if (left.isEmpty() || open) {
            QMetaObject::invokeMethod(qApp, end, Qt::QueuedConnection);
            return;
        }
        const auto outlines = [shared, book, left, say] {
            QElapsedTimer clock;
            clock.start();
            int seen = 0;
            for (qsizetype i = left.size() - 1; i >= 0 && !shared->stop; i--, seen++) {
                // Where every file that is opened gets looked into first, this only holds the reading up.
                if (clock.elapsed() > 1000 && seen < clock.elapsed() / 10)
                    return;
                if (book->outline(left.at(i).dimension, left.at(i).file))
                    say(left.at(i).dimension, left.at(i).file.place);
            }
        };
        // Its true edges and what each chunk weighs come while the first of it is drawn. With one thread they go first.
        const bool beside = pool->maxThreadCount() > 1;
        if (beside)
            pool->start(outlines);
        else
            outlines();
        if (shared->colours.isEmpty()) {
            Colours learned = coloursFrom(jars, colours, &shared->stop);
            QHash<int, QByteArray> numbers = numbersOf(world);
            const QMutexLocker locked(&shared->lock);
            shared->colours = std::move(learned);
            shared->numbers = std::move(numbers);
        }
        if (shared->stop)
            return;

        const auto reader = [self, shared, book, end, count, say] {
            Colours learned;
            QHash<int, QByteArray> numbers;
            {
                const QMutexLocker locked(&shared->lock);
                learned = shared->colours;
                numbers = shared->numbers;
            }
            Blocks blocks(learned, numbers);
            while (!shared->stop) {
                Work next;
                {
                    const QMutexLocker locked(&shared->lock);
                    if (shared->todo.isEmpty())
                        break;
                    next = shared->todo.takeLast();
                }
                const RegionLook look = lookAt(next.file, blocks, &shared->stop);
                if (shared->stop && !look.good) {
                    // Half read is not read: it is the first one next time.
                    const QMutexLocker locked(&shared->lock);
                    shared->todo.append(next);
                    break;
                }
                if (look.good)
                    book->put(next.dimension, next.file, look);
                count(next.dimension, look);
                say(next.dimension, next.file.place);
            }
            if (--shared->left > 0)
                return;
            // Whoever closes the map does not wait for this.
            if (shared->stop) {
                QThreadPool::globalInstance()->start([book] { book->save(); });
                return;
            }
            book->save();
            QMetaObject::invokeMethod(qApp, end, Qt::QueuedConnection);
        };
        const int readers = static_cast<int>(std::min<qsizetype>(pool->maxThreadCount(), left.size()));
        shared->left = readers;
        for (int i = 1; i < readers; i++)
            pool->start(reader);
        reader();
    });
}

}  // namespace WorldSpace
