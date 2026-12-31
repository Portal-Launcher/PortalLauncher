// SPDX-License-Identifier: GPL-3.0-only
#include "Press.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QStorageInfo>

#include <algorithm>
#include <vector>

#include <zstd.h>

#include "portalsettings/DiskScan.h"
#include "store/StoreFiles.h"
#include "store/StoreGuard.h"
#include "worldspace/WorldFiles.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <winioctl.h>
#endif

namespace DiskPress {

namespace {

const QString BESIDE = QStringLiteral(".portal-press");
constexpr qint64 CLUSTER = 4096;
constexpr quint32 TRIED_MARK = 0x50545231;

quint64 keyOf(const QString& path, qint64 size, qint64 modified)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QDir::cleanPath(path).toLower().toUtf8());
    hash.addData(QByteArray::number(size) + ' ' + QByteArray::number(modified));
    quint64 key = 0;
    memcpy(&key, hash.result().constData(), sizeof(key));
    return key;
}

#ifdef Q_OS_WIN
// Held in memory while it is compared. Bigger ones are packed where they are or not at all.
constexpr qint64 MOST = 1024LL * 1024 * 1024;
constexpr qint64 SPARE = 64LL * 1024 * 1024;

// A look at a few places in the file, so that a mod or a picture, which is packed already, is only read and never touched.
bool looksWorthIt(QFile& file, qint64 size)
{
    constexpr qint64 PART = 64 * 1024;
    constexpr int PARTS = 6;
    const int parts = static_cast<int>(std::min<qint64>(PARTS, (size + PART - 1) / PART));
    std::vector<char> to(ZSTD_compressBound(PART));
    qint64 before = 0;
    qint64 after = 0;
    for (int i = 0; i < parts; i++) {
        if (!file.seek(parts == 1 ? 0 : (size - std::min(size, PART)) * i / (parts - 1)))
            return false;
        const QByteArray from = file.read(PART);
        const size_t got = ZSTD_compress(to.data(), to.size(), from.constData(), static_cast<size_t>(from.size()), 3);
        if (from.isEmpty() || ZSTD_isError(got))
            return false;
        before += from.size();
        after += std::min<qint64>(from.size(), static_cast<qint64>(got));
    }
    return file.seek(0) && after * 10 < before * 9;
}

// From wofapi.h and winioctl.h, which leave them out unless the whole build asks for a newer Windows.
constexpr DWORD SET_BACKING = CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 195, METHOD_BUFFERED, FILE_SPECIAL_ACCESS);
constexpr DWORD DELETE_BACKING = CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 197, METHOD_BUFFERED, FILE_SPECIAL_ACCESS);
struct Backing {
    DWORD version = 1;
    DWORD provider = 2;  // files, not a disk image
    DWORD fileVersion = 1;
    DWORD algorithm = 1;  // LZX, the smallest
    DWORD flags = 0;
};

const wchar_t* native(const QString& path, QString& keep)
{
    keep = QDir::toNativeSeparators(QDir::cleanPath(path));
    // Mods put files deeper than the 260 characters old programs were content with.
    if (keep.size() > 240 && !keep.startsWith(QLatin1String("\\\\")))
        keep.prepend(QLatin1String("\\\\?\\"));
    return reinterpret_cast<const wchar_t*>(keep.utf16());
}

class Handle {
   public:
    // Nobody may have it open for writing, now or while this lives.
    explicit Handle(const QString& path)
    {
        QString keep;
        m_file = CreateFileW(native(path, keep), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    }
    ~Handle()
    {
        if (there())
            CloseHandle(m_file);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    bool there() const { return m_file != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return m_file; }

   private:
    HANDLE m_file = INVALID_HANDLE_VALUE;
};

bool pack(HANDLE file)
{
    Backing backing;
    DWORD got = 0;
    return DeviceIoControl(file, SET_BACKING, &backing, sizeof(backing), nullptr, 0, &got, nullptr) != 0;
}

bool unpack(HANDLE file)
{
    DWORD got = 0;
    return DeviceIoControl(file, DELETE_BACKING, nullptr, 0, nullptr, 0, &got, nullptr) != 0;
}

// Nothing but what every file is. A cloud program, a hidden file or one that is packed or scattered some other way is not
// Portal's to change.
bool ordinary(const QString& path)
{
    QString keep;
    const DWORD what = GetFileAttributesW(native(path, keep));
    constexpr DWORD FINE = FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NORMAL | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;
    return what != INVALID_FILE_ATTRIBUTES && (what & ~FINE) == 0;
}

// A download's note of where it came from, and the like. A copy would lose it.
bool hasMoreStreams(const QString& path)
{
    QString keep;
    WIN32_FIND_STREAM_DATA stream;
    HANDLE find = FindFirstStreamW(native(path, keep), FindStreamInfoStandard, &stream, 0);
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() != ERROR_HANDLE_EOF;
    const bool more = FindNextStreamW(find, &stream) != 0;
    FindClose(find);
    return more;
}

QByteArray sumOf(HANDLE file)
{
    LARGE_INTEGER start{};
    if (!SetFilePointerEx(file, start, nullptr, FILE_BEGIN))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray part(1 << 20, Qt::Uninitialized);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(file, part.data(), static_cast<DWORD>(part.size()), &got, nullptr))
            return {};
        if (got == 0)
            return hash.result();
        hash.addData(QByteArrayView(part.constData(), static_cast<qsizetype>(got)));
    }
}

End inPlace(const QString& path, qint64 size, qint64* saved)
{
    // Refused for a stored mod that several instances share: nobody may write into it. This does not write, but the drive
    // cannot tell, so it is let go for that moment.
    const bool closed = StoreGuard::isClosed(path);
    if (closed && !StoreGuard::open(path))
        return End::Guarded;
    End end = End::Failed;
    {
        const Handle file(path);
        if (!file.there()) {
            end = End::Busy;
        } else if (const QByteArray before = sumOf(file.get()); !before.isEmpty()) {
            if (!pack(file.get())) {
                end = GetLastError() == ERROR_DISK_FULL ? End::NoRoom : GetLastError() == ERROR_ACCESS_DENIED ? End::Guarded : End::NothingToGain;
            } else if (sumOf(file.get()) != before) {
                unpack(file.get());
                qWarning() << "Smaller files:" << path << "did not read the same once packed, and was unpacked again";
            } else if (const qint64 now = takenBy(path); !worthIt(plainSize(size), now)) {
                unpack(file.get());
                end = End::NothingToGain;
            } else {
                *saved = plainSize(size) - now;
                end = End::Done;
            }
        }
    }
    if (closed && !StoreGuard::close(path))
        qWarning() << "Smaller files: could not protect" << path << "again";
    return end;
}

End beside(const QString& path, const QFileInfo& before, qint64* saved)
{
    if (before.size() > MOST || hasMoreStreams(path))
        return End::Guarded;
    const auto identity = PortalSettings::identityOf(path);
    if (!identity || identity->links != 1 || !before.isWritable())
        return End::Guarded;
    if (const QStorageInfo drive(before.absolutePath()); drive.isValid() && drive.bytesAvailable() < before.size() + SPARE)
        return End::NoRoom;
    QByteArray bytes;
    FILETIME created{};
    FILETIME written{};
    {
        const Handle open(path);
        if (!open.there())
            return End::Busy;
        QFile file(path);
        if (!GetFileTime(open.get(), &created, nullptr, &written) || !file.open(QIODevice::ReadOnly))
            return End::Failed;
        bytes = file.readAll();
        if (bytes.size() != before.size())
            return End::Busy;
    }
    const QString copy = path + BESIDE;
    const auto drop = [&copy](End why) {
        QFile::remove(copy);
        return why;
    };
    {
        QFile made(copy);
        if (!made.open(QIODevice::ReadWrite | QIODevice::Truncate))
            return End::Failed;
        if (made.write(bytes) != bytes.size() || !made.flush()) {
            const bool full = made.error() == QFileDevice::ResourceError;
            made.close();
            return drop(full ? End::NoRoom : End::Failed);
        }
        const HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(made.handle()));
        const bool packed = pack(handle);
        const bool kept = packed && FlushFileBuffers(handle) && SetFileTime(handle, &created, nullptr, &written);
        made.close();
        if (!packed)
            return drop(End::NothingToGain);
        if (!kept)
            return drop(End::Failed);
    }
    const qint64 now = takenBy(copy);
    if (!worthIt(plainSize(before.size()), now))
        return drop(End::NothingToGain);
    {
        QFile made(copy);
        if (!made.open(QIODevice::ReadOnly) || made.readAll() != bytes)
            return drop(End::Failed);
    }
    QFileInfo after(path);
    if (after.size() != before.size() || after.lastModified() != before.lastModified())
        return drop(End::Busy);
    if (!StoreFiles::replace(copy, path))
        return drop(End::Busy);
    *saved = plainSize(before.size()) - now;
    return End::Done;
}
#endif

}  // namespace

bool possible(const QString& path)
{
#ifdef Q_OS_WIN
    const QStorageInfo drive(path);
    if (!drive.isValid() || drive.isReadOnly() || drive.fileSystemType().toLower() != "ntfs")
        return false;
    // Another computer's drive says NTFS as well.
    const QString root = QDir::toNativeSeparators(drive.rootPath());
    return GetDriveTypeW(reinterpret_cast<const wchar_t*>(root.utf16())) == DRIVE_FIXED;
#else
    Q_UNUSED(path)
    return false;
#endif
}

qint64 plainSize(qint64 size)
{
    return (size + CLUSTER - 1) / CLUSTER * CLUSTER;
}

qint64 takenBy(const QString& path)
{
#ifdef Q_OS_WIN
    QString keep;
    DWORD high = 0;
    const DWORD low = GetCompressedFileSizeW(native(path, keep), &high);
    if (low != INVALID_FILE_SIZE || GetLastError() == NO_ERROR)
        return plainSize((static_cast<qint64>(high) << 32) | low);
#endif
    return plainSize(QFileInfo(path).size());
}

bool isPressed(const QString& path)
{
#ifdef Q_OS_WIN
    return takenBy(path) < plainSize(QFileInfo(path).size()) && ordinary(path);
#else
    Q_UNUSED(path)
    return false;
#endif
}

bool pressOpen(int handle)
{
#ifdef Q_OS_WIN
    return pack(reinterpret_cast<HANDLE>(_get_osfhandle(handle)));
#else
    Q_UNUSED(handle)
    return false;
#endif
}

bool worthIt(qint64 plain, qint64 packed)
{
    return plain - packed >= CLUSTER && (plain - packed) * 8 >= plain;
}

End press(const QString& path, Way way, Tried& tried, qint64* saved)
{
    *saved = 0;
#ifdef Q_OS_WIN
    const QFileInfo before(path);
    const qint64 size = before.size();
    if (!before.isFile() || !ordinary(path) || WorldSpace::onlyInTheCloud(path))
        return End::Guarded;
    // The smallest a file can be on the drive is one piece of it.
    if (size <= CLUSTER || takenBy(path) < plainSize(size))
        return End::NothingToGain;
    const qint64 modified = before.lastModified().toMSecsSinceEpoch();
    if (tried.has(path, size, modified))
        return End::NothingToGain;
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return End::Busy;
        if (!looksWorthIt(file, size)) {
            tried.add(path, size, modified);
            return End::NothingToGain;
        }
    }
    const End end = way == Way::InPlace ? inPlace(path, size, saved) : beside(path, before, saved);
    if (end == End::NothingToGain)
        tried.add(path, size, modified);
    return end;
#else
    Q_UNUSED(path)
    Q_UNUSED(way)
    Q_UNUSED(tried)
    return End::NothingToGain;
#endif
}

bool unpress(const QString& path)
{
#ifdef Q_OS_WIN
    if (!isPressed(path))
        return true;
    const bool closed = StoreGuard::isClosed(path);
    if (closed && !StoreGuard::open(path))
        return false;
    bool done = false;
    {
        const Handle file(path);
        done = file.there() && unpack(file.get());
    }
    if (closed && !StoreGuard::close(path))
        qWarning() << "Smaller files: could not protect" << path << "again";
    return done;
#else
    Q_UNUSED(path)
    return true;
#endif
}

bool isLeftover(const QString& fileName)
{
    return fileName.endsWith(BESIDE);
}

Tried::Tried(const QString& file) : m_file(file)
{
    QFile from(m_file);
    if (m_file.isEmpty() || !from.open(QIODevice::ReadOnly))
        return;
    QDataStream in(&from);
    quint32 mark = 0;
    in >> mark;
    // Anything wrong with it only means that files are tried once more.
    if (mark != TRIED_MARK)
        return;
    while (!in.atEnd()) {
        quint64 key = 0;
        in >> key;
        if (in.status() != QDataStream::Ok)
            break;
        m_known.insert(key);
    }
}

bool Tried::has(const QString& path, qint64 size, qint64 modified) const
{
    const quint64 key = keyOf(path, size, modified);
    const QMutexLocker locked(&m_lock);
    return m_known.contains(key);
}

void Tried::add(const QString& path, qint64 size, qint64 modified)
{
    const quint64 key = keyOf(path, size, modified);
    const QMutexLocker locked(&m_lock);
    m_known.insert(key);
    m_changed = true;
}

void Tried::save()
{
    const QMutexLocker locked(&m_lock);
    if (m_file.isEmpty() || !m_changed)
        return;
    // Files come and go, and nobody says which. Starting over now and then is cheaper than finding out.
    constexpr qsizetype ENOUGH = 1000000;
    if (m_known.size() > ENOUGH)
        m_known.clear();
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile to(m_file);
    if (!to.open(QIODevice::WriteOnly))
        return;
    QDataStream out(&to);
    out << TRIED_MARK;
    for (const quint64 key : std::as_const(m_known))
        out << key;
    if (to.commit())
        m_changed = false;
}

}  // namespace DiskPress
