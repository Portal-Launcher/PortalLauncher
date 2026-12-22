// SPDX-License-Identifier: GPL-3.0-only
#include "WorldSpaceBackend.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QPointer>
#include <QThreadPool>
#include <QtQml>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

#include "Application.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellBin.h"
#include "ShellNotice.h"
#include "WorldMapImages.h"
#include "minecraft/Library.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "worldspace/HeavyPlaces.h"
#include "worldspace/PackTighter.h"

namespace Portal {

using namespace WorldSpace;

namespace {

// The jars whose textures say what the blocks of this instance look like: the mods first, then the game.
QStringList jarsOf(MinecraftInstance* instance)
{
    QStringList out;
    const QFileInfoList mods = QDir(instance->modsRoot()).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name);
    for (const QFileInfo& mod : mods)
        out.append(mod.absoluteFilePath());
    if (const auto profile = instance->getPackProfile() ? instance->getPackProfile()->getProfile() : nullptr) {
        if (const auto jar = profile->getMainJar()) {
            QStringList files, native, native32, native64;
            jar->getApplicableFiles(instance->runtimeContext(), files, native, native32, native64, instance->getLocalLibraryPath());
            out.append(files);
        }
    }
    return out;
}

// Gaps are worth closing from here on, both at once.
constexpr qint64 GAPS_MIN = 64LL * 1024 * 1024;
constexpr int GAPS_PART = 20;  // one in twenty
// 1.16: from there on a game says with a real lock that it has a world open.
constexpr int LOCKS_SINCE = 2566;

// The worlds being packed right now, by path. It goes on without the page.
QHash<QString, std::shared_ptr<std::atomic_bool>>& packing()
{
    static QHash<QString, std::shared_ptr<std::atomic_bool>> all;
    return all;
}

// "minecraft:chest" as a word: "chest"
QString plain(const QByteArray& id)
{
    return QString::fromUtf8(id).section(QLatin1Char(':'), -1).section(QLatin1Char('/'), -1).replace(QLatin1Char('_'), QLatin1Char(' '));
}

}  // namespace

WorldSpaceView::WorldSpaceView(QObject* parent) : QObject(parent)
{
    // Both the instance and the folder are set before anything starts.
    m_begin.setSingleShot(true);
    m_begin.setInterval(0);
    connect(&m_begin, &QTimer::timeout, this, &WorldSpaceView::begin);
    // The numbers beside the map move a few times a second, not with every region.
    m_tell.setSingleShot(true);
    m_tell.setInterval(250);
    connect(&m_tell, &QTimer::timeout, this, [this] {
        find();
        emit progressed();
    });
    connect(APPLICATION, &Application::updateAllowedChanged, this, [this](bool idle) {
        if (m_scan) {
            if (!idle)
                m_scan->pause();
            else if (m_scan->lock() != Lock::Free)
                refresh();  // the game that had it open may be the one that ended
            else
                m_scan->start();
        }
        emit progressed();
    });
}

WorldSpaceView::~WorldSpaceView() = default;

void WorldSpaceView::registerTypes(const char* uri)
{
    qmlRegisterType<WorldSpaceView>(uri, 1, 0, "WorldSpaceView");
}

QObject* WorldSpaceView::instance() const
{
    return m_item;
}

void WorldSpaceView::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    emit targetChanged();
    m_begin.start();
}

void WorldSpaceView::setFolder(const QString& folder)
{
    if (folder == m_folder)
        return;
    m_folder = folder;
    emit targetChanged();
    m_begin.start();
}

QString WorldSpaceView::worldPath() const
{
    if (!m_item || !m_item->instance() || m_folder.isEmpty())
        return {};
    return QDir(m_item->instance()->worldDir()).filePath(m_folder);
}

void WorldSpaceView::begin()
{
    m_scan.reset();
    m_map.clear();
    m_dimensions.clear();
    m_kinds.clear();
    m_findings.clear();
    const QString world = worldPath();
    m_state = world.isEmpty() ? QStringLiteral("none") : QFileInfo(world).isDir() ? QStringLiteral("listing") : QStringLiteral("missing");
    if (m_state == QLatin1String("listing")) {
        m_scan = std::make_unique<WorldScan>(world, jarsOf(m_item->instance()), FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache/world-maps")));
        m_map = WorldMapImages::lend(m_scan->book());
        connect(m_scan.get(), &WorldScan::listed, this, &WorldSpaceView::takeList);
        connect(m_scan.get(), &WorldScan::regionReady, this, &WorldSpaceView::regionReady);
        connect(m_scan.get(), &WorldScan::progressed, this, [this] {
            if (!m_tell.isActive())
                m_tell.start();
        });
        connect(m_scan.get(), &WorldScan::ended, this, [this] {
            find();
            emit progressed();
        });
        // Looking at the names and sizes is little work, and done also beside a game.
        m_scan->start();
    }
    emit changed();
    emit progressed();
    emit findingsChanged();
}

void WorldSpaceView::refresh()
{
    begin();
}

bool WorldSpaceView::open() const
{
    return m_scan && m_state == QLatin1String("ready") && m_scan->lock() == Lock::Held;
}

bool WorldSpaceView::waiting() const
{
    return m_scan && !m_scan->finished() && !m_scan->running() && !APPLICATION->updatesAreAllowed();
}

double WorldSpaceView::progress() const
{
    if (!m_scan)
        return 0;
    int all = 0;
    int done = 0;
    for (int d = 0; d < m_dimensions.size(); d++) {
        const WorldScan::Totals totals = m_scan->totals(d);
        all += totals.all;
        done += totals.regions;
    }
    return all == 0 ? 1 : static_cast<double>(done) / all;
}

double WorldSpaceView::bytes() const
{
    return m_scan ? static_cast<double>(m_scan->content().bytes) : 0;
}

QString WorldSpaceView::minecraft() const
{
    return m_scan ? m_scan->facts().minecraft : QString();
}

void WorldSpaceView::takeList()
{
    const Content& content = m_scan->content();
    const LevelFacts& facts = m_scan->facts();
    for (int d = 0; d < content.dimensions.size(); d++) {
        const Dimension& one = content.dimensions.at(d);
        int minX = 0, minZ = 0, maxX = 0, maxZ = 0;
        for (qsizetype i = 0; i < one.land.size(); i++) {
            const RegionPlace& at = one.land.at(i).place;
            minX = i == 0 ? at.x : std::min(minX, at.x);
            minZ = i == 0 ? at.z : std::min(minZ, at.z);
            maxX = i == 0 ? at.x : std::max(maxX, at.x);
            maxZ = i == 0 ? at.z : std::max(maxZ, at.z);
        }
        const bool nether = one.id == QLatin1String("minecraft:the_nether");
        const bool end = one.id == QLatin1String("minecraft:the_end");
        m_dimensions.append(QVariantMap{ { "index", d },
                                         { "id", one.id },
                                         { "name", nameOfDimension(one.id) },
                                         { "bytes", static_cast<double>(one.bytes()) },
                                         { "land", static_cast<double>(one.landBytes) },
                                         { "regions", static_cast<int>(one.land.size()) },
                                         { "left", one.leftBehind },
                                         { "minX", minX },
                                         { "minZ", minZ },
                                         { "maxX", maxX + 1 },
                                         { "maxZ", maxZ + 1 },
                                         { "spawnX", end ? 0 : nether ? facts.spawnX / 8 : facts.spawnX },
                                         { "spawnZ", end ? 0 : nether ? facts.spawnZ / 8 : facts.spawnZ } });
    }
    for (int k = 0; k < KINDS; k++) {
        const qint64 size = content.kinds[static_cast<size_t>(k)];
        if (size > 0)
            m_kinds.append(QVariantMap{ { "kind", wordOfKind(static_cast<Kind>(k)) }, { "name", nameOfKind(static_cast<Kind>(k)) }, { "bytes", static_cast<double>(size) } });
    }
    std::sort(m_kinds.begin(), m_kinds.end(),
              [](const QVariant& a, const QVariant& b) { return a.toMap().value(QStringLiteral("bytes")).toDouble() > b.toMap().value(QStringLiteral("bytes")).toDouble(); });
    m_state = QStringLiteral("ready");
    find();
    // The map itself waits for the game to end.
    if (!APPLICATION->updatesAreAllowed())
        m_scan->pause();
    emit changed();
    emit progressed();
}

void WorldSpaceView::find()
{
    if (!m_scan || m_state != QLatin1String("ready"))
        return;
    const Content& content = m_scan->content();
    QVariantList out;
    int damaged = 0;
    int unread = 0;
    qint64 gaps = 0;
    for (int d = 0; d < content.dimensions.size(); d++) {
        const WorldScan::Totals totals = m_scan->totals(d);
        damaged += totals.damaged;
        unread += totals.failed;
        if (!content.dimensions.at(d).leftBehind)
            gaps += totals.spare;
    }
    if (damaged > 0) {
        out.append(QVariantMap{ { "kind", "damaged" },
                                { "title", damaged == 1 ? tr("1 chunk cannot be read") : tr("%1 chunks cannot be read").arg(damaged) },
                                { "detail", tr("Minecraft makes such land again from nothing. A backup from before may still have it.") },
                                { "bytes", 0 } });
    }
    if (unread > 0) {
        out.append(QVariantMap{ { "kind", "unread" },
                                { "title", unread == 1 ? tr("1 region file could not be opened") : tr("%1 region files could not be opened").arg(unread) },
                                { "detail", tr("They are missing on the map. Another program may have them open.") },
                                { "bytes", 0 } });
    }
    const qint64 farBytes = content.kinds[static_cast<size_t>(Kind::FarView)];
    if (!content.farView.isEmpty() && farBytes > 0) {
        out.append(QVariantMap{ { "kind", "farView" },
                                { "title", tr("View into the distance") },
                                { "detail", tr("A mod draws this again as you travel. Until then far places look empty.") },
                                { "bytes", static_cast<double>(farBytes) },
                                { "action", "farView" },
                                { "button", tr("To the recycle bin") } });
    }
    // Said once the whole world has been read, or the number would run up under the pointer.
    if (m_busy == QLatin1String("tighten") || (m_scan->finished() && gaps >= GAPS_MIN && gaps * GAPS_PART >= content.bytes && m_scan->facts().dataVersion >= LOCKS_SINCE &&
                                             changesNamesInOneStep(worldPath()))) {
        out.append(QVariantMap{ { "kind", "gaps" },
                                { "title", tr("Gaps in the region files") },
                                { "detail", tr("Minecraft leaves a hole when a chunk moves. Closing them changes no block: every chunk is read back and compared before the old file goes.") },
                                { "bytes", static_cast<double>(gaps) },
                                { "action", "tighten" },
                                { "button", tr("Pack tighter") } });
    }
    for (const Dimension& one : content.dimensions) {
        if (one.leftBehind) {
            out.append(QVariantMap{ { "kind", "left" },
                                    { "title", tr("%1 from before an update").arg(nameOfDimension(one.id)) },
                                    { "detail", tr("Minecraft now keeps it in another folder and does not seem to use \"%1\" any more. Portal leaves it alone.")
                                                    .arg(one.folder.isEmpty() ? QStringLiteral("region") : one.folder) },
                                    { "bytes", static_cast<double>(one.bytes()) } });
        }
    }
    if (out != m_findings) {
        m_findings = out;
        emit findingsChanged();
    }
}

QVariantList WorldSpaceView::heavy(int dimension) const
{
    QVariantList out;
    if (!m_scan || dimension < 0 || dimension >= m_dimensions.size())
        return out;
    const WorldScan::Totals totals = m_scan->totals(dimension);
    for (const HeavyPlace& one : placesOf(totals.heavy, totals.used / std::max(1, totals.chunks))) {
        QStringList why;
        if (one.mostCount >= 16) {
            QString name = plain(one.most);
            if (!name.isEmpty())
                name[0] = name.at(0).toUpper();
            why.append(tr("%1 × %2").arg(QLocale().toString(one.mostCount), name));
        } else if (one.things > 0) {
            why.append(one.things == 1 ? tr("1 chest, sign or machine") : tr("%1 chests, signs and machines").arg(one.things));
        } else {
            why.append(tr("Many different blocks"));
        }
        if (one.chunks > 1)
            why.append(tr("%1 chunks").arg(one.chunks));
        out.append(QVariantMap{ { "x", (2 * one.chunkX + one.wide) * 8 },
                                { "z", (2 * one.chunkZ + one.deep) * 8 },
                                { "wide", one.wide * 16 },
                                { "deep", one.deep * 16 },
                                { "bytes", static_cast<double>(one.bytes) },
                                { "why", why.join(QStringLiteral(", ")) } });
    }
    return out;
}

QVariantMap WorldSpaceView::at(int dimension, double blockX, double blockZ) const
{
    if (!m_scan)
        return {};
    const int chunkX = static_cast<int>(std::floor(blockX / 16));
    const int chunkZ = static_cast<int>(std::floor(blockZ / 16));
    const auto fact = m_scan->book()->factAt(dimension, chunkX, chunkZ);
    if (!fact)
        return {};
    return { { "x", chunkX * 16 },
             { "z", chunkZ * 16 },
             { "bytes", static_cast<double>(fact->bytes) },
             { "lived", fact->lived },
             { "damaged", (fact->flags & ChunkFact::Damaged) != 0 } };
}

QStringList WorldSpaceView::ramp(const QString& layer) const
{
    QStringList out;
    if (layer == QLatin1String("land"))
        return out;
    for (const QRgb colour : rampOf(layer == QLatin1String("lived") ? Layer::Lived : Layer::Size))
        out.append(QColor::fromRgb(colour).name());
    return out;
}

void WorldSpaceView::openFolder()
{
    if (const QString world = worldPath(); !world.isEmpty())
        DesktopServices::openPath(world);
}

void WorldSpaceView::tighten()
{
    const QString world = worldPath();
    if (!m_scan || !m_busy.isEmpty() || world.isEmpty() || packing().contains(world))
        return;
    if (!APPLICATION->updatesAreAllowed()) {
        say(QStringLiteral("info"), tr("After the game"), tr("Worlds are only packed while nothing is running."));
        return;
    }
    // Two at the same files would only be in each other's way.
    m_scan->pause();
    m_busy = QStringLiteral("tighten");
    m_busyProgress = 0;
    emit findingsChanged();
    emit busyMoved();
    const auto stop = std::make_shared<std::atomic_bool>(false);
    packing().insert(world, stop);
    // A game that starts, or Portal closing, waits for one file at most.
    auto* watch = new QObject(qApp);
    connect(APPLICATION, &Application::updateAllowedChanged, watch, [stop](bool idle) {
        if (!idle)
            *stop = true;
    });
    connect(qApp, &QCoreApplication::aboutToQuit, watch, [stop] { *stop = true; });
    const QPointer<WorldSpaceView> self(this);
    const QString name = m_folder;
    QThreadPool::globalInstance()->start([self, world, stop, watch, name] {
        int last = -1;
        const Packed done = packWorld(world, *stop, [self, &last](double part) {
            const int now = static_cast<int>(part * 100);
            if (now == last)
                return;
            last = now;
            QMetaObject::invokeMethod(
                qApp,
                [self, part] {
                    if (!self)
                        return;
                    self->m_busyProgress = part;
                    emit self->busyMoved();
                },
                Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(
            qApp,
            [self, world, watch, done, name] {
                packing().remove(world);
                watch->deleteLater();
                const QString size = QLocale().formattedDataSize(done.saved);
                switch (done.end) {
                    case Packed::End::WorldOpen:
                        say(QStringLiteral("warning"), tr("Close the world first"), tr("Minecraft has it open. Nothing was changed."));
                        break;
                    case Packed::End::NoRoom:
                        say(QStringLiteral("warning"), tr("Not enough room on the drive"), tr("A file is written anew before the old one goes. The world is as it was, %1 smaller.").arg(size));
                        break;
                    case Packed::End::Stopped:
                        say(QStringLiteral("info"), tr("Stopped for the game"), tr("%1 is %2 smaller so far. The rest can be done later.").arg(name, size));
                        break;
                    case Packed::End::Whole: {
                        QStringList rest;
                        if (done.leftAlone > 0)
                            rest.append(done.leftAlone == 1 ? tr("1 file was left alone, because something in it could not be read for certain.")
                                                            : tr("%1 files were left alone, because something in them could not be read for certain.").arg(done.leftAlone));
                        if (done.notNow > 0)
                            rest.append(done.notNow == 1 ? tr("1 file could not be written just now and is as it was.")
                                                         : tr("%1 files could not be written just now and are as they were.").arg(done.notNow));
                        if (done.saved > 0)
                            say(QStringLiteral("success"), tr("%1 is %2 smaller").arg(name, size),
                                rest.isEmpty() ? tr("Every chunk is where it was in the world.") : rest.join(QLatin1Char(' ')));
                        else
                            say(QStringLiteral("info"), tr("Nothing was changed"), rest.isEmpty() ? tr("There was nothing left to close.") : rest.join(QLatin1Char(' ')));
                        break;
                    }
                }
                if (!self)
                    return;
                self->m_busy.clear();
                self->refresh();
            },
            Qt::QueuedConnection);
    });
}

void WorldSpaceView::farViewToBin()
{
    const QString world = worldPath();
    if (!m_scan || !m_busy.isEmpty() || world.isEmpty())
        return;
    m_busy = QStringLiteral("bin");
    emit findingsChanged();
    struct Outcome {
        qint64 bytes = 0;
        bool open = false;
        bool refused = false;
    };
    const QStringList files = m_scan->content().farView;
    const QPointer<WorldSpaceView> self(this);
    QThreadPool::globalInstance()->start([self, world, files] {
        Outcome out;
        for (const QString& file : files) {
            // Asked before each one: the game may have been started since.
            if (lockOf(world) != Lock::Free) {
                out.open = true;
                break;
            }
            const QFileInfo info(QDir(world).filePath(file));
            if (!info.isFile())
                continue;
            const qint64 size = info.size();
            // A bin that refuses is the end of it. Nothing is ever deleted instead.
            if (!Bin::toBin(info.absoluteFilePath())) {
                out.refused = true;
                break;
            }
            out.bytes += size;
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, out] {
                if (out.open)
                    say(QStringLiteral("warning"), tr("Close the world first"), tr("Minecraft has it open. Nothing more was moved."));
                else if (out.refused)
                    say(QStringLiteral("warning"), tr("The recycle bin did not take it"), out.bytes > 0 ? tr("%1 of it was moved. The rest is where it was: the bin may be too small for it.").arg(QLocale().formattedDataSize(out.bytes))
                                                                                                             : tr("It is still where it was. The bin may be too small for it."));
                else
                    say(QStringLiteral("success"), tr("Moved to the recycle bin"), tr("Empty the bin to get the space back."));
                if (!self)
                    return;
                self->m_busy.clear();
                self->refresh();
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
