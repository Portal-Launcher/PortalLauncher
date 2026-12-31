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
#include <numbers>
#include <utility>

#include "Application.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceWorlds.h"
#include "ShellBin.h"
#include "ShellNotice.h"
#include "SystemWords.h"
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

// The worlds being packed right now, by path, and how far each is. It goes on without the page, and whichever page
// shows that world next goes on showing it.
QHash<QString, double>& packing()
{
    static QHash<QString, double> all;
    return all;
}

// The pages that are open.
QList<WorldSpaceView*>& pages()
{
    static QList<WorldSpaceView*> all;
    return all;
}

// "minecraft:chest" as a word: "chest"
QString plain(const QByteArray& id)
{
    return QString::fromUtf8(id).section(QLatin1Char(':'), -1).section(QLatin1Char('/'), -1).replace(QLatin1Char('_'), QLatin1Char(' '));
}

// "1,064 chests". What people build the most of has a word for many; the rest is counted by its name.
QString manyOf(int count, const QByteArray& id)
{
    static const QHash<QString, const char*> many{
        { "chest", QT_TRANSLATE_NOOP("WorldSpace", "%1 chests") },
        { "trapped chest", QT_TRANSLATE_NOOP("WorldSpace", "%1 trapped chests") },
        { "barrel", QT_TRANSLATE_NOOP("WorldSpace", "%1 barrels") },
        { "shulker box", QT_TRANSLATE_NOOP("WorldSpace", "%1 shulker boxes") },
        { "hopper", QT_TRANSLATE_NOOP("WorldSpace", "%1 hoppers") },
        { "furnace", QT_TRANSLATE_NOOP("WorldSpace", "%1 furnaces") },
        { "blast furnace", QT_TRANSLATE_NOOP("WorldSpace", "%1 blast furnaces") },
        { "smoker", QT_TRANSLATE_NOOP("WorldSpace", "%1 smokers") },
        { "dropper", QT_TRANSLATE_NOOP("WorldSpace", "%1 droppers") },
        { "dispenser", QT_TRANSLATE_NOOP("WorldSpace", "%1 dispensers") },
        { "comparator", QT_TRANSLATE_NOOP("WorldSpace", "%1 comparators") },
        { "brewing stand", QT_TRANSLATE_NOOP("WorldSpace", "%1 brewing stands") },
        { "sign", QT_TRANSLATE_NOOP("WorldSpace", "%1 signs") },
        { "hanging sign", QT_TRANSLATE_NOOP("WorldSpace", "%1 hanging signs") },
        { "banner", QT_TRANSLATE_NOOP("WorldSpace", "%1 banners") },
        { "skull", QT_TRANSLATE_NOOP("WorldSpace", "%1 heads") },
        { "bed", QT_TRANSLATE_NOOP("WorldSpace", "%1 beds") },
        { "beehive", QT_TRANSLATE_NOOP("WorldSpace", "%1 beehives") },
        { "campfire", QT_TRANSLATE_NOOP("WorldSpace", "%1 campfires") },
        { "decorated pot", QT_TRANSLATE_NOOP("WorldSpace", "%1 decorated pots") },
        { "chiseled bookshelf", QT_TRANSLATE_NOOP("WorldSpace", "%1 chiseled bookshelves") },
        { "mob spawner", QT_TRANSLATE_NOOP("WorldSpace", "%1 spawners") },
    };
    const QString number = QLocale().toString(count);
    QString name = plain(id);
    if (const auto known = many.constFind(name); known != many.constEnd())
        return QCoreApplication::translate("WorldSpace", known.value()).arg(number);
    if (!name.isEmpty())
        name[0] = name.at(0).toUpper();
    return QStringLiteral("%1 × %2").arg(number, name);
}

// Where it is from where everybody comes in, the way one would tell somebody. North is towards smaller z.
QString fromSpawn(double x, double z)
{
    const double away = std::hypot(x, z);
    if (away < 200)
        return WorldSpaceView::tr("Near spawn");
    const int step = away < 1000 ? 50 : away < 10000 ? 100 : 1000;
    const int blocks = static_cast<int>(std::round(away / step)) * step;
    // The nearest of the eight directions, from north and on with the sun.
    const int which = (static_cast<int>(std::round(std::atan2(x, -z) / (std::numbers::pi / 4))) + 8) % 8;
    switch (which) {
        case 0:
            return WorldSpaceView::tr("%Ln blocks north of spawn", "", blocks);
        case 1:
            return WorldSpaceView::tr("%Ln blocks northeast of spawn", "", blocks);
        case 2:
            return WorldSpaceView::tr("%Ln blocks east of spawn", "", blocks);
        case 3:
            return WorldSpaceView::tr("%Ln blocks southeast of spawn", "", blocks);
        case 4:
            return WorldSpaceView::tr("%Ln blocks south of spawn", "", blocks);
        case 5:
            return WorldSpaceView::tr("%Ln blocks southwest of spawn", "", blocks);
        case 6:
            return WorldSpaceView::tr("%Ln blocks west of spawn", "", blocks);
        default:
            return WorldSpaceView::tr("%Ln blocks northwest of spawn", "", blocks);
    }
}

// Whose far view it is, for a player who has never heard the word.
QString farViewMod(const QStringList& files)
{
    const bool voxy = std::any_of(files.cbegin(), files.cend(), [](const QString& file) { return file.startsWith(QLatin1String("voxy/")); });
    const bool distant = std::any_of(files.cbegin(), files.cend(), [](const QString& file) { return !file.startsWith(QLatin1String("voxy/")); });
    return voxy == distant ? QString() : voxy ? QStringLiteral("Voxy") : QStringLiteral("Distant Horizons");
}

QString farViewName(const QStringList& files)
{
    const QString mod = farViewMod(files);
    return mod.isEmpty() ? WorldSpaceView::tr("Far view of your mods") : WorldSpaceView::tr("Far view of %1").arg(mod);
}

}  // namespace

WorldSpaceView::WorldSpaceView(QObject* parent) : QObject(parent)
{
    pages().append(this);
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

WorldSpaceView::~WorldSpaceView()
{
    pages().removeAll(this);
}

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
    m_lately.clear();
    emit targetChanged();
    m_begin.start();
}

void WorldSpaceView::setWorldName(const QString& name)
{
    if (name == m_name)
        return;
    m_name = name;
    emit targetChanged();
}

QString WorldSpaceView::busy() const
{
    const QString world = worldPath();
    if (world.isEmpty())
        return {};
    return packing().contains(world) ? QStringLiteral("tighten") : m_binning == world ? QStringLiteral("bin") : QString();
}

double WorldSpaceView::busyProgress() const
{
    return packing().value(worldPath());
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
    return m_scan && m_state == QLatin1String("ready") && m_scan->lock() == Lock::Held && !packing().contains(worldPath());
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
                                         { "spawnZ", end ? 0 : nether ? facts.spawnZ / 8 : facts.spawnZ },
                                         { "player", !facts.playerDimension.isEmpty() && facts.playerDimension == one.id },
                                         { "playerX", facts.playerX },
                                         { "playerZ", facts.playerZ } });
    }
    for (int k = 0; k < KINDS; k++) {
        const qint64 size = content.kinds[static_cast<size_t>(k)];
        if (size > 0)
            m_kinds.append(QVariantMap{ { "kind", wordOfKind(static_cast<Kind>(k)) }, { "name", static_cast<Kind>(k) == Kind::FarView ? farViewName(content.farView) : nameOfKind(static_cast<Kind>(k)) }, { "bytes", static_cast<double>(size) } });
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
    int away = 0;
    qint64 gaps = 0;
    for (int d = 0; d < content.dimensions.size(); d++) {
        const WorldScan::Totals totals = m_scan->totals(d);
        damaged += totals.damaged;
        unread += totals.failed;
        away += totals.away;
        if (!content.dimensions.at(d).leftBehind)
            gaps += totals.spare;
    }
    if (damaged > 0) {
        out.append(QVariantMap{ { "kind", "damaged" },
                                { "title", tr("%Ln chunks cannot be read", "", damaged) },
                                { "detail", tr("Minecraft will generate these areas from scratch. An older backup may still have them.") },
                                { "bytes", 0 } });
    }
    if (unread > 0) {
        out.append(QVariantMap{ { "kind", "unread" },
                                { "title", tr("%Ln region files could not be opened", "", unread) },
                                { "detail", tr("They are missing on the map. Another program may have them open.") },
                                { "bytes", 0 } });
    }
    if (away > 0) {
        out.append(QVariantMap{ { "kind", "away" },
                                { "title", tr("%Ln region files are not on this PC", "", away) },
                                { "detail", tr("They're only in the cloud, for example in OneDrive, so they're missing on the map.") },
                                { "bytes", 0 } });
    }
    const qint64 farBytes = content.kinds[static_cast<size_t>(Kind::FarView)];
    if (!content.farView.isEmpty() && farBytes > 0) {
        const QString mod = farViewMod(content.farView);
        out.append(QVariantMap{ { "kind", "farView" },
                                { "title", farViewName(content.farView) },
                                { "detail", mod.isEmpty() ? tr("Saved views of distant land, so you can see further. Your mods make them again as you travel.")
                                                          : tr("Saved views of distant land, so you can see further. %1 makes them again as you travel.").arg(mod) },
                                { "bytes", static_cast<double>(farBytes) },
                                { "action", "farView" },
                                { "button", OnWindows ? tr("Move to recycle bin") : tr("Move to the trash") } });
    }
    // Said once the whole world has been read, or the number would run up under the pointer.
    if (packing().contains(worldPath()) || (m_scan->finished() && gaps >= GAPS_MIN && gaps * GAPS_PART >= content.bytes && m_scan->facts().dataVersion >= LOCKS_SINCE &&
                                             changesNamesInOneStep(worldPath()))) {
        out.append(QVariantMap{ { "kind", "gaps" },
                                { "title", tr("Empty space in the region files") },
                                { "detail", tr("Minecraft leaves empty space when a chunk moves. Removing it doesn't change any blocks. Every chunk is checked before the old file is deleted.") },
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
        const QString why = one.mostCount >= 16 ? manyOf(one.mostCount, one.most)
                            : one.things == 1   ? tr("1 chest, sign or machine")
                            : one.things > 0    ? tr("%1 chests, signs and machines").arg(one.things)
                                                : tr("Many different blocks");
        const int x = (2 * one.chunkX + one.wide) * 8;
        const int z = (2 * one.chunkZ + one.deep) * 8;
        out.append(QVariantMap{ { "x", x },
                                { "z", z },
                                { "wide", one.wide * 16 },
                                { "deep", one.deep * 16 },
                                { "bytes", static_cast<double>(one.bytes) },
                                { "why", why },
                                { "where", whereIs(dimension, x, z) } });
    }
    return out;
}

QString WorldSpaceView::whereIs(int dimension, int x, int z) const
{
    const QString at = tr("%1, %2").arg(x).arg(z);
    const QVariantMap here = m_dimensions.value(dimension).toMap();
    // Only in the Overworld is spawn a place people know.
    if (here.value(QStringLiteral("id")) != QLatin1String("minecraft:overworld"))
        return tr("At %1").arg(at);
    return tr("%1 (%2)").arg(fromSpawn(x - here.value(QStringLiteral("spawnX")).toDouble(), z - here.value(QStringLiteral("spawnZ")).toDouble()), at);
}

QVariantMap WorldSpaceView::longest(int dimension) const
{
    if (!m_scan || dimension < 0 || dimension >= m_dimensions.size())
        return {};
    const auto most = m_scan->book()->longest(dimension);
    // Under a quarter of an hour it is where somebody walked by.
    if (!most || most->seconds < 15 * 60)
        return {};
    const int x = most->chunkX * 16 + 8;
    const int z = most->chunkZ * 16 + 8;
    return { { "x", x }, { "z", z }, { "seconds", static_cast<double>(most->seconds) }, { "where", whereIs(dimension, x, z) } };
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
    if (!m_scan || world.isEmpty() || !busy().isEmpty())
        return;
    if (!APPLICATION->updatesAreAllowed()) {
        say(QStringLiteral("info"), tr("Close the game first"), tr("Worlds can only be packed while no game is running."));
        return;
    }
    const QString saves = m_item->instance()->worldDir();
    const QString folder = m_folder;
    if (!InstanceWorlds::busyWith(saves, folder).isEmpty()) {
        say(QStringLiteral("info"), tr("Portal is still busy"), tr("This world is busy. Try again in a moment."));
        return;
    }
    InstanceWorlds::setBusy(saves, folder, QStringLiteral("tighten"));
    // Two at the same files would only be in each other's way.
    m_scan->pause();
    const auto stop = std::make_shared<std::atomic_bool>(false);
    packing().insert(world, 0);
    find();
    emit changed();
    emit findingsChanged();
    emit busyMoved();
    // A game that starts, or Portal closing, waits for one file at most.
    auto* watch = new QObject(qApp);
    connect(APPLICATION, &Application::updateAllowedChanged, watch, [stop](bool idle) {
        if (!idle)
            *stop = true;
    });
    connect(qApp, &QCoreApplication::aboutToQuit, watch, [stop] { *stop = true; });
    const QString name = worldName();
    QThreadPool::globalInstance()->start([world, saves, folder, stop, watch, name] {
        int last = -1;
        const Packed done = packWorld(world, *stop, [&world, &last](double part) {
            const int now = static_cast<int>(part * 100);
            if (now == last)
                return;
            last = now;
            QMetaObject::invokeMethod(
                qApp,
                [world, part] {
                    if (!packing().contains(world))
                        return;
                    packing()[world] = part;
                    for (WorldSpaceView* page : std::as_const(pages()))
                        emit page->busyMoved();
                },
                Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(
            qApp,
            [world, saves, folder, watch, done, name] {
                packing().remove(world);
                InstanceWorlds::setBusy(saves, folder, QString());
                watch->deleteLater();
                const QString size = WorldSpace::sizeWord(done.saved);
                switch (done.end) {
                    case Packed::End::WorldOpen:
                        say(QStringLiteral("warning"), tr("Close the world first"), tr("Minecraft has it open. Nothing was changed."));
                        break;
                    case Packed::End::NoRoom:
                        say(QStringLiteral("warning"), tr("Not enough room on the drive"),
                            done.saved > 0 ? tr("%1 is %2 smaller so far. Portal needs room for a copy of each file, and there isn't enough for the next one.").arg(name, size)
                                           : tr("Portal needs room for a copy of each file. Nothing was changed."));
                        break;
                    case Packed::End::Stopped:
                        say(QStringLiteral("info"), tr("Stopped for the game"),
                            done.saved > 0 ? tr("%1 is %2 smaller so far. The rest can be done later.").arg(name, size) : tr("Nothing was changed yet. It can be done later."));
                        break;
                    case Packed::End::Whole: {
                        QStringList rest;
                        if (done.leftAlone > 0)
                            rest.append(tr("%Ln files were skipped, because something in them could not be read.", "", done.leftAlone));
                        if (done.guarded > 0)
                            rest.append(tr("%Ln files were skipped, because they're write-protected, linked or only in the cloud.", "", done.guarded));
                        if (done.notNow > 0)
                            rest.append(tr("%Ln files could not be written and were not changed.", "", done.notNow));
                        if (done.saved > 0)
                            say(QStringLiteral("success"), tr("%1 is %2 smaller").arg(name, size),
                                rest.isEmpty() ? tr("Nothing in your world changed.") : rest.join(QLatin1Char(' ')));
                        else
                            say(QStringLiteral("info"), tr("Nothing was changed"), rest.isEmpty() ? tr("There was no empty space to remove.") : rest.join(QLatin1Char(' ')));
                        break;
                    }
                }
                for (WorldSpaceView* page : std::as_const(pages())) {
                    if (page->worldPath() != world)
                        continue;
                    if (done.saved > 0)
                        page->m_lately = tr("%1 freed. Nothing in your world changed.").arg(size);
                    page->refresh();
                }
            },
            Qt::QueuedConnection);
    });
}

void WorldSpaceView::farViewToBin()
{
    const QString world = worldPath();
    if (!m_scan || world.isEmpty() || !busy().isEmpty())
        return;
    m_binning = world;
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
            [self, world, out] {
                if (out.open)
                    say(QStringLiteral("warning"), tr("Close the world first"), tr("Minecraft has it open. Nothing more was moved."));
                else if (out.refused)
                    say(QStringLiteral("warning"), OnWindows ? tr("It could not be moved to the recycle bin") : tr("It could not be moved to the trash"), out.bytes > 0 ? (OnWindows ? tr("%1 of it was moved. The rest is where it was: the bin may be too small for it.") : tr("%1 of it was moved. The rest is where it was.")).arg(WorldSpace::sizeWord(out.bytes))
                                                                                                             : OnWindows ? tr("It is still where it was. The bin may be too small for it.") : tr("It is still where it was."));
                else
                    say(QStringLiteral("success"), OnWindows ? tr("Moved to the recycle bin") : tr("Moved to the trash"), OnWindows ? tr("Empty the bin to get the space back.") : tr("Empty the trash to get the space back."));
                if (!self)
                    return;
                self->m_binning.clear();
                if (self->worldPath() == world)
                    self->refresh();
                else
                    emit self->findingsChanged();
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
