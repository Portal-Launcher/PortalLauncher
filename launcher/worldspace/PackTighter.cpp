// SPDX-License-Identifier: GPL-3.0-only
#include "PackTighter.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QSet>
#include <QStorageInfo>
#include <QtEndian>

#include <algorithm>
#include <optional>

#include "WorldFiles.h"
#include "diskpress/Press.h"
#include "portalsettings/DiskScan.h"
#include "store/StoreFiles.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace WorldSpace {

namespace {

// Beside the region it is made from. Minecraft only looks at names that end in .mca.
const QString BESIDE = QStringLiteral(".portal-pack");
// A region is a few MB; one this big is something else.
constexpr qint64 MOST = 1024LL * 1024 * 1024;

QMutex s_lock;
QSet<QString> s_held;

QString keyOf(const QString& world)
{
    const QString real = QFileInfo(world).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(world) : real;
}

struct Piece {
    int index = 0;
    RegionHead::Slot slot;
};

// The chunks in the order they are in the file. Nothing when the list and the file do not agree in every point.
std::optional<QList<Piece>> pieces(const QByteArray& region)
{
    const auto head = RegionHead::from(region, region.size());
    if (!head)
        return std::nullopt;
    QList<Piece> out;
    for (int i = 0; i < CHUNKS; i++) {
        const RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
        const auto listed = qFromBigEndian<quint32>(region.constData() + i * 4);
        if (listed == 0)
            continue;
        // Listed and not there, or there and not readable: whoever repairs worlds may still get something out of it.
        if (!slot.there() || storedChunk(region, slot).isEmpty())
            return std::nullopt;
        out.append({ i, slot });
    }
    std::sort(out.begin(), out.end(), [](const Piece& a, const Piece& b) { return a.slot.first < b.slot.first; });
    for (qsizetype i = 1; i < out.size(); i++) {
        // Two chunks in the same place: one of them is wrong, and which one is not for Portal to say.
        if (out.at(i - 1).slot.first + out.at(i - 1).slot.sectors > out.at(i).slot.first)
            return std::nullopt;
    }
    return out;
}

QByteArray regionIn(const QString& path)
{
    QFile file(path);
    if (file.size() > MOST || !file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

// What a run that was cut short left beside a region. False when it has to stay: something in it is nowhere else.
bool tidyUp(const QString& path)
{
    const QString beside = path + BESIDE;
    if (!QFileInfo::exists(beside))
        return true;
    const auto left = pieces(regionIn(beside));
    // Cut off while it was written, and then the region had not been touched yet.
    if (QFileInfo::exists(path) && !left)
        return QFile::remove(beside);
    // The drive lost the region between its two names, and this is it.
    if (!QFileInfo::exists(path))
        return left && QFile::rename(beside, path);
    const auto head = RegionHead::from(regionIn(path), QFileInfo(path).size());
    // The same chunks are there, as they were then or played on since. Fewer, and the game may have begun the land anew.
    if (!head || !std::all_of(left->begin(), left->end(), [&head](const Piece& piece) { return head->table[static_cast<size_t>(piece.index)].there(); }))
        return false;
    return QFile::remove(beside);
}

}  // namespace

bool changesNamesInOneStep(const QString& path)
{
    static const QSet<QByteArray> known{ "ntfs", "ntfs3", "refs", "ext3", "ext4", "btrfs", "xfs", "zfs", "f2fs", "bcachefs", "apfs", "hfs" };
    return known.contains(QStorageInfo(path).fileSystemType().toLower());
}

bool toDisk(QFile& file)
{
    if (!file.flush())
        return false;
#ifdef Q_OS_WIN
    return FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()))) != 0;
#else
#ifdef F_FULLFSYNC
    // On a Mac fsync only hands it to the drive, which may still write the new name before the bytes.
    if (::fcntl(file.handle(), F_FULLFSYNC) != -1)
        return true;
#endif
    return ::fsync(file.handle()) == 0;
#endif
}

bool heldByPortal(const QString& world)
{
    const QString key = keyOf(world);
    const QMutexLocker locker(&s_lock);
    return s_held.contains(key);
}

WorldHold::WorldHold(const QString& world) : m_world(keyOf(world))
{
    const QString path = QDir(world).filePath(QStringLiteral("session.lock"));
    const QMutexLocker locker(&s_lock);
    // Without the file there is nothing a game would look at, so there is no being sure.
    if (s_held.contains(m_world) || !QFileInfo(path).isFile())
        return;
#ifdef Q_OS_WIN
    HANDLE file = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    OVERLAPPED at{};
    if (!LockFileEx(file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD, MAXDWORD, &at)) {
        CloseHandle(file);
        return;
    }
    m_file = file;
#else
    const int file = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CLOEXEC);
    if (file < 0)
        return;
    struct flock lock{};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    if (::fcntl(file, F_SETLK, &lock) != 0) {
        ::close(file);
        return;
    }
    m_file = file;
#endif
    m_held = true;
    // lockOf() asks here first. Opening and closing the file again would let go of the lock on Linux and macOS.
    s_held.insert(m_world);
}

WorldHold::~WorldHold()
{
    if (!m_held)
        return;
    const QMutexLocker locker(&s_lock);
#ifdef Q_OS_WIN
    OVERLAPPED at{};
    UnlockFileEx(m_file, 0, MAXDWORD, MAXDWORD, &at);
    CloseHandle(m_file);
#else
    ::close(m_file);
#endif
    s_held.remove(m_world);
}

QByteArray withoutGaps(const QByteArray& region)
{
    const auto all = pieces(region);
    if (!all)
        return {};
    // Both lists as they are; the places are written over below, the times stay.
    QByteArray out = region.first(2 * SECTOR);
    out.reserve(region.size());
    for (const Piece& piece : *all) {
        const QByteArrayView stored = storedChunk(region, piece.slot);
        const qint64 first = out.size() / SECTOR;
        const qint64 sectors = (stored.size() + SECTOR - 1) / SECTOR;
        qToBigEndian<quint32>(static_cast<quint32>((first << 8) | sectors), out.data() + piece.index * 4);
        out.append(stored);
        out.resize((first + sectors) * SECTOR, '\0');
    }
    return out;
}

bool sameChunks(const QByteArray& one, const QByteArray& other)
{
    const auto a = RegionHead::from(one, one.size());
    const auto b = RegionHead::from(other, other.size());
    if (!a || !b || QByteArrayView(one).sliced(SECTOR, SECTOR) != QByteArrayView(other).sliced(SECTOR, SECTOR))
        return false;
    for (size_t i = 0; i < CHUNKS; i++) {
        if (a->table[i].there() != b->table[i].there())
            return false;
        if (a->table[i].there() && storedChunk(one, a->table[i]) != storedChunk(other, b->table[i]))
            return false;
    }
    return true;
}

Packing packRegion(const QString& path, qint64* saved, DiskPress::Tried* press)
{
    *saved = 0;
    const QFileInfo before(path);
    if (!before.isFile() || before.size() > MOST)
        return Packing::LeftAlone;
    if (before.size() < 2 * SECTOR + (press ? SECTOR : WORTH_PACKING))
        return Packing::NothingToGain;
    if (onlyInTheCloud(path))
        return Packing::Guarded;
    const qint64 size = before.size();
    const QDateTime modified = before.lastModified();
    // Packed already, and untouched since: the game would have unpacked it.
    const bool pressing = press && !DiskPress::isPressed(path) && !press->has(path, size, modified.toMSecsSinceEpoch());
    const auto noGain = [&] {
        if (pressing)
            press->add(path, size, modified.toMSecsSinceEpoch());
        return Packing::NothingToGain;
    };

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Packing::Busy;
    // Most files have no gaps worth it, and their list says so.
    const auto head = RegionHead::read(file);
    if (!head)
        return Packing::LeftAlone;
    if (!pressing && size - head->used < WORTH_PACKING)
        return Packing::NothingToGain;
    // With a second name it is somebody's copy as well, and the space would not come back.
    const auto identity = PortalSettings::identityOf(path);
    if (before.isSymLink() || !before.isWritable() || !identity || identity->links != 1)
        return Packing::Guarded;
    if (!file.seek(0))
        return Packing::Failed;
    const QByteArray old = file.readAll();
    file.close();
    if (old.size() != size)
        return Packing::Busy;
    const QByteArray packed = withoutGaps(old);
    if (packed.isEmpty())
        return Packing::LeftAlone;
    const bool tighter = old.size() - packed.size() >= WORTH_PACKING;
    if (!pressing && !tighter)
        return Packing::NothingToGain;
    const QStorageInfo drive(before.absolutePath());
    if (drive.isValid() && drive.bytesAvailable() < packed.size() + 64LL * 1024 * 1024)
        return Packing::NoRoom;

    const QString beside = path + BESIDE;
    if (QFileInfo::exists(beside))
        return Packing::LeftAlone;
    const auto drop = [&beside](Packing why) {
        QFile::remove(beside);
        return why;
    };
    {
        QFile made(beside);
        if (!made.open(QIODevice::ReadWrite | QIODevice::Truncate))
            return Packing::Failed;
        if (made.write(packed) != packed.size() || !made.flush()) {
            const bool full = made.error() == QFileDevice::ResourceError;
            made.close();
            return drop(full ? Packing::NoRoom : Packing::Failed);
        }
        if (press && !DiskPress::pressOpen(made.handle()) && !tighter) {
            made.close();
            QFile::remove(beside);
            return noGain();
        }
        if (!toDisk(made)) {
            made.close();
            return drop(Packing::Failed);
        }
        // The same time as before: the land has not changed.
        static_cast<void>(made.setFileTime(modified, QFileDevice::FileModificationTime));
    }
    static_cast<void>(QFile::setPermissions(beside, before.permissions()));
    const qint64 freed = press ? DiskPress::takenBy(path) - DiskPress::takenBy(beside) : old.size() - packed.size();
    if (!tighter && !DiskPress::worthIt(DiskPress::plainSize(size), DiskPress::takenBy(beside))) {
        QFile::remove(beside);
        return noGain();
    }
    {
        QFile made(beside);
        if (!made.open(QIODevice::ReadOnly) || !sameChunks(old, made.readAll()))
            return drop(Packing::Failed);
    }
    QFileInfo now(path);
    now.refresh();
    if (now.size() != size || now.lastModified() != modified)
        return drop(Packing::Busy);
    if (!StoreFiles::replace(beside, path))
        return drop(Packing::Busy);
    *saved = freed;
    return Packing::Done;
}

Packed packWorld(const QString& world, const std::atomic_bool& stop, const std::function<void(double)>& told, DiskPress::Tried* press)
{
    Packed out;
    const WorldHold hold(world);
    if (!hold.held()) {
        out.end = Packed::End::WorldOpen;
        return out;
    }
    const Content content = contentOf(world, &stop);
    QStringList files;
    for (const Dimension& dimension : content.dimensions) {
        // Never changed, only named.
        if (dimension.leftBehind)
            continue;
        const QDir folder(QDir(world).filePath(dimension.folder));
        for (const QString& part : { QStringLiteral("region"), QStringLiteral("entities"), QStringLiteral("poi") }) {
            const QDir inside(folder.filePath(part));
            // A folder that is a link leads out of this world.
            if (QFileInfo(inside.path()).isSymLink() || QFileInfo(inside.path()).isJunction())
                continue;
            for (const QString& name : inside.entryList({ QString(QStringLiteral("r.*.mca") + BESIDE) }, QDir::Files)) {
                if (!tidyUp(inside.filePath(name.chopped(BESIDE.size()))))
                    qWarning() << "World storage: kept" << inside.filePath(name) << "because not all of it is in the region beside it";
            }
            for (const QString& name : inside.entryList({ QStringLiteral("r.*.mca") }, QDir::Files, QDir::Name)) {
                if (regionPlace(name))
                    files.append(inside.filePath(name));
            }
        }
    }
    for (qsizetype i = 0; i < files.size(); i++) {
        if (stop.load(std::memory_order_relaxed)) {
            out.end = Packed::End::Stopped;
            return out;
        }
        qint64 saved = 0;
        switch (packRegion(files.at(i), &saved, press)) {
            case Packing::Done:
                out.files++;
                out.saved += saved;
                break;
            case Packing::NothingToGain:
                break;
            case Packing::NoRoom:
                out.end = Packed::End::NoRoom;
                return out;
            case Packing::LeftAlone:
                out.leftAlone++;
                break;
            case Packing::Guarded:
                out.guarded++;
                break;
            case Packing::Busy:
            case Packing::Failed:
                out.notNow++;
                break;
        }
        if (told)
            told(static_cast<double>(i + 1) / static_cast<double>(files.size()));
    }
    if (!content.whole)
        out.end = Packed::End::Stopped;
    return out;
}

}  // namespace WorldSpace
