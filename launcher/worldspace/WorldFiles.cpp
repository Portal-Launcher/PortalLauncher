// SPDX-License-Identifier: GPL-3.0-only
#include "WorldFiles.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>

#include <algorithm>
#include <map>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace WorldSpace {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("WorldSpace", text);
}

// The dimension whose folder this is, and what is left of the path in it: "DIM-1/region/r.0.0.mca" is the Nether's.
struct Where {
    QString id;
    QString folder;  // from the world folder, "" for the world folder itself
    QString rest;
    bool older = false;  // the layout before 26.1
};

const QStringList& parts()
{
    static const QStringList names{ QStringLiteral("region"), QStringLiteral("entities"), QStringLiteral("poi") };
    return names;
}

std::optional<Where> dimensionOf(const QString& path)
{
    const QStringList steps = path.split(QLatin1Char('/'));
    for (qsizetype i = 0; i + 1 < steps.size(); i++) {
        if (!parts().contains(steps.at(i)))
            continue;
        const QString folder = steps.first(i).join(QLatin1Char('/'));
        const QString rest = steps.sliced(i).join(QLatin1Char('/'));
        if (i == 0)
            return Where{ QStringLiteral("minecraft:overworld"), folder, rest, true };
        if (folder == QLatin1String("DIM-1"))
            return Where{ QStringLiteral("minecraft:the_nether"), folder, rest, true };
        if (folder == QLatin1String("DIM1"))
            return Where{ QStringLiteral("minecraft:the_end"), folder, rest, true };
        // A mod's dimension: dimensions/<mod>/<path, which can have steps of its own>.
        if (steps.first() == QLatin1String("dimensions") && i >= 3)
            return Where{ steps.at(1) + QLatin1Char(':') + steps.sliced(2, i - 2).join(QLatin1Char('/')), folder, rest, false };
        // Before 1.16 a mod's dimension was a number, or a folder of its own: DIM7, DIM_MYST10.
        if (i == 1)
            return Where{ QStringLiteral("dim:") + folder, folder, rest, true };
        return std::nullopt;
    }
    return std::nullopt;
}

bool isFarView(const QString& path)
{
    // A data pack about it is something the player put there.
    if (path.startsWith(QLatin1String("datapacks/"), Qt::CaseInsensitive))
        return false;
    const QString name = path.section(QLatin1Char('/'), -1).toLower();
    return name.startsWith(QLatin1String("distanthorizons.sqlite")) || path.contains(QLatin1String("Distant_Horizons"), Qt::CaseInsensitive) ||
           path.startsWith(QLatin1String("voxy/"));
}

Kind kindOf(const QString& path)
{
    const QString first = path.section(QLatin1Char('/'), 0, 0);
    const QString name = path.section(QLatin1Char('/'), -1);
    if (isFarView(path))
        return Kind::FarView;
    if (first == QLatin1String("playerdata") || first == QLatin1String("stats") || first == QLatin1String("advancements") || first == QLatin1String("players") ||
        first == QLatin1String("playerdata_backup"))
        return Kind::Players;
    if (first == QLatin1String("datapacks"))
        return Kind::DataPacks;
    if (name.startsWith(QLatin1String("map_")) || name == QLatin1String("idcounts.dat") || path.contains(QLatin1String("/maps/")) ||
        path.contains(QLatin1String("xaero"), Qt::CaseInsensitive) || path.contains(QLatin1String("journeymap"), Qt::CaseInsensitive))
        return Kind::Maps;
    if (first == QLatin1String("level.dat") || first == QLatin1String("level.dat_old") || first == QLatin1String("icon.png") || first == QLatin1String("session.lock") ||
        first == QLatin1String("generated"))
        return Kind::Rest;
    if (first == QLatin1String("data") || first == QLatin1String("dimensions") || first.startsWith(QLatin1String("DIM")))
        return Kind::ModData;
    return path.contains(QLatin1Char('/')) ? Kind::ModData : Kind::Rest;
}

}  // namespace

Lock lockOf(const QString& world)
{
    if (heldByPortal(world))
        return Lock::Held;
    const QString path = QDir(world).filePath(QStringLiteral("session.lock"));
    if (!QFileInfo::exists(path))
        return Lock::Free;
#ifdef Q_OS_WIN
    HANDLE file = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_SHARING_VIOLATION ? Lock::Held : Lock::Unknown;
    // Java locks the whole file, however long it says it is. A shared lock asks without being in anybody's way.
    OVERLAPPED at{};
    Lock out = Lock::Unknown;
    if (LockFileEx(file, LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD, MAXDWORD, &at)) {
        UnlockFileEx(file, 0, MAXDWORD, MAXDWORD, &at);
        out = Lock::Free;
    } else if (const DWORD why = GetLastError(); why == ERROR_LOCK_VIOLATION || why == ERROR_IO_PENDING) {
        out = Lock::Held;
    }
    CloseHandle(file);
    return out;
#else
    const int file = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return Lock::Unknown;
    // Only asks. Taking the lock and letting it go would also let go of one this process holds elsewhere.
    struct flock lock{};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    const bool asked = ::fcntl(file, F_GETLK, &lock) == 0;
    ::close(file);
    if (!asked)
        return Lock::Unknown;
    return lock.l_type == F_UNLCK ? Lock::Free : Lock::Held;
#endif
}

QString sizeWord(qint64 bytes)
{
    const auto number = [](double value) { return QLocale().toString(value, 'f', value < 10 ? 1 : 0); };
    const double size = static_cast<double>(bytes);
    if (size >= 999.5e6)
        return tr("%1 GB").arg(number(size / 1e9));
    if (size >= 999.5e3)
        return tr("%1 MB").arg(number(size / 1e6));
    return tr("%1 KB").arg(QLocale().toString(std::max<qint64>(bytes > 0 ? 1 : 0, (bytes + 500) / 1000)));
}

bool onlyInTheCloud(const QString& path)
{
#if defined(Q_OS_WIN)
    // The newer two are not in every SDK.
    constexpr DWORD ON_OPEN = 0x00040000;
    constexpr DWORD ON_READ = 0x00400000;
    const DWORD what = GetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()));
    return what != INVALID_FILE_ATTRIBUTES && (what & (FILE_ATTRIBUTE_OFFLINE | ON_OPEN | ON_READ)) != 0;
#elif defined(Q_OS_DARWIN)
    constexpr unsigned int DATALESS = 0x40000000;
    struct stat what{};
    return ::lstat(QFile::encodeName(path).constData(), &what) == 0 && (what.st_flags & DATALESS) != 0;
#else
    Q_UNUSED(path)
    return false;
#endif
}

Content contentOf(const QString& world, const std::atomic_bool* stop)
{
    Content out;
    const QDir root(world);
    if (!root.exists())
        return out;
    std::map<QString, Dimension> dimensions;  // by folder
    QHash<QString, qint64> newest;            // by folder: when the game last wrote its land
    QHash<QString, bool> older;

    // By hand, because the iterator walks through a Windows folder link into whatever is behind it.
    QStringList folders{ world };
    QFileInfoList files;
    while (!folders.isEmpty() || !files.isEmpty()) {
        if (stop && stop->load(std::memory_order_relaxed))
            return out;
        if (files.isEmpty()) {
            files = QDir(folders.takeLast()).entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::NoSort);
            continue;
        }
        const QFileInfo info = files.takeLast();
        if (info.isSymLink())
            continue;
        if (info.isDir()) {
            // Asked of folders only: it can mean opening the thing, and a world has thousands of files.
            if (info.isJunction())
                continue;
            folders.append(info.filePath());
            continue;
        }
        const QString path = root.relativeFilePath(info.filePath());
        const qint64 size = info.size();
        out.files++;
        out.bytes += size;

        const auto where = dimensionOf(path);
        if (!where) {
            const Kind kind = kindOf(path);
            out.kinds[static_cast<size_t>(kind)] += size;
            if (kind == Kind::FarView)
                out.farView.append(path);
            continue;
        }
        Dimension& dimension = dimensions[where->folder];
        dimension.id = where->id;
        dimension.folder = where->folder;
        older.insert(where->folder, where->older);
        const QString part = where->rest.section(QLatin1Char('/'), 0, 0);
        const qint64 modified = info.lastModified().toMSecsSinceEpoch();
        if (part == QLatin1String("region")) {
            out.kinds[static_cast<size_t>(Kind::Land)] += size;
            if (const auto place = regionPlace(info.fileName())) {
                dimension.land.append({ *place, info.filePath(), size, modified });
                dimension.landBytes += size;
                qint64& last = newest[where->folder];
                last = std::max(last, modified);
            } else {
                dimension.otherBytes += size;
            }
        } else {
            out.kinds[static_cast<size_t>(part == QLatin1String("entities") ? Kind::Creatures : Kind::Places)] += size;
            dimension.otherBytes += size;
        }
    }

    // The same dimension in two places: the game reads the new one, once it is there with land in it.
    for (auto& [folder, dimension] : dimensions) {
        if (!older.value(folder) || dimension.id.startsWith(QLatin1String("dim:")))
            continue;
        for (const auto& [otherFolder, other] : dimensions) {
            if (otherFolder != folder && other.id == dimension.id && !older.value(otherFolder) && !other.land.isEmpty() &&
                newest.value(otherFolder) >= newest.value(folder))
                dimension.leftBehind = true;
        }
    }
    for (auto& [folder, dimension] : dimensions)
        out.dimensions.append(std::move(dimension));
    const auto rank = [](const Dimension& d) {
        return d.leftBehind ? 4 : d.id == QLatin1String("minecraft:overworld") ? 0 : d.id == QLatin1String("minecraft:the_nether") ? 1 : d.id == QLatin1String("minecraft:the_end") ? 2 : 3;
    };
    std::sort(out.dimensions.begin(), out.dimensions.end(), [&rank](const Dimension& a, const Dimension& b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a.bytes() != b.bytes() ? a.bytes() > b.bytes() : a.id < b.id;
    });
    out.whole = true;
    return out;
}

QString nameOfDimension(const QString& id)
{
    if (id == QLatin1String("minecraft:overworld"))
        return tr("Overworld");
    if (id == QLatin1String("minecraft:the_nether"))
        return tr("The Nether");
    if (id == QLatin1String("minecraft:the_end"))
        return tr("The End");
    QString name = id.section(QLatin1Char(':'), 1);
    if (id.startsWith(QLatin1String("dim:")))
        return name.startsWith(QLatin1String("DIM")) ? tr("Dimension %1").arg(name.mid(3).remove(QLatin1Char('_'))) : name;
    name = name.section(QLatin1Char('/'), -1).replace(QLatin1Char('_'), QLatin1Char(' '));
    bool start = true;
    for (QChar& c : name) {
        if (start)
            c = c.toUpper();
        start = c == QLatin1Char(' ');
    }
    return name;
}

QString nameOfKind(Kind kind)
{
    switch (kind) {
        case Kind::Land:
            return tr("Land and buildings");
        case Kind::Creatures:
            return tr("Animals, monsters and items");
        case Kind::Places:
            return tr("Beds, bells and portals");
        case Kind::Players:
            return tr("Players");
        case Kind::FarView:
            return tr("Far view of your mods");
        case Kind::Maps:
            return tr("Maps");
        case Kind::DataPacks:
            return tr("Data packs");
        case Kind::ModData:
            return tr("Kept by mods");
        case Kind::Rest:
            break;
    }
    return tr("Everything else");
}

QString wordOfKind(Kind kind)
{
    static const std::array<const char*, KINDS> words{ "land", "creatures", "places", "players", "farView", "maps", "dataPacks", "modData", "rest" };
    return QLatin1String(words[static_cast<size_t>(kind)]);
}

}  // namespace WorldSpace
