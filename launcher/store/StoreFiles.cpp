// SPDX-License-Identifier: GPL-3.0-only
#include "StoreFiles.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>

#include <cstring>
#include <filesystem>
#include <system_error>

#include "CloudFolders.h"
#include "StoreGuard.h"
#include "net/ContentCache.h"

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <unistd.h>
#endif

namespace StoreFiles {

namespace {

std::filesystem::path native(const QString& path)
{
#ifdef Q_OS_WIN
    return std::filesystem::path(QDir::toNativeSeparators(path).toStdWString());
#else
    return std::filesystem::path(path.toStdString());
#endif
}

Link fromError(int code)
{
#ifdef Q_OS_WIN
    switch (code) {
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            return Link::Exists;
        case ERROR_NOT_SAME_DEVICE:
            return Link::OtherDrive;
        case ERROR_TOO_MANY_LINKS:
            return Link::TooManyLinks;
        case ERROR_INVALID_FUNCTION:
        case ERROR_NOT_SUPPORTED:
        case ERROR_INVALID_PARAMETER:
            return Link::Unsupported;
        case ERROR_ACCESS_DENIED:
        case ERROR_WRITE_PROTECT:
            return Link::ReadOnly;
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
            return Link::DiskFull;
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
            return Link::Busy;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return Link::Missing;
        default:
            return Link::Failed;
    }
#else
    switch (code) {
        case EEXIST:
            return Link::Exists;
        case EXDEV:
            return Link::OtherDrive;
        case EMLINK:
            return Link::TooManyLinks;
        case EPERM:
        case ENOTSUP:
            return Link::Unsupported;
        case EROFS:
        case EACCES:
            return Link::ReadOnly;
        case ENOSPC:
            return Link::DiskFull;
        case ENOENT:
            return Link::Missing;
        default:
            return Link::Failed;
    }
#endif
}

}  // namespace

QString describe(Link why)
{
    switch (why) {
        case Link::Made:
            return QStringLiteral("linked");
        case Link::Exists:
            return QStringLiteral("the name is taken");
        case Link::OtherDrive:
            return QStringLiteral("on another drive");
        case Link::TooManyLinks:
            return QStringLiteral("the file has as many names as the drive allows");
        case Link::Unsupported:
            return QStringLiteral("the drive cannot give a file two names");
        case Link::ReadOnly:
            return QStringLiteral("the drive or file is read-only");
        case Link::DiskFull:
            return QStringLiteral("the drive is full");
        case Link::Busy:
            return QStringLiteral("the file is in use");
        case Link::Missing:
            return QStringLiteral("the file is gone");
        case Link::Unguarded:
            return QStringLiteral("the drive cannot keep a file from being written to");
        case Link::Failed:
            break;
    }
    return QStringLiteral("it failed");
}

QString code(Link why)
{
    switch (why) {
        case Link::OtherDrive:
            return QStringLiteral("drive");
        case Link::Unsupported:
            return QStringLiteral("unsupported");
        case Link::ReadOnly:
            return QStringLiteral("readonly");
        case Link::DiskFull:
            return QStringLiteral("full");
        case Link::Busy:
            return QStringLiteral("busy");
        case Link::Unguarded:
            return QStringLiteral("unguarded");
        default:
            return QStringLiteral("failed");
    }
}

Link link(const QString& existing, const QString& name)
{
    std::error_code error;
    std::filesystem::create_hard_link(native(existing), native(name), error);
    if (!error)
        return Link::Made;
    return fromError(error.value());
}

bool replace(const QString& from, const QString& to)
{
    // An antivirus scanner opens a new file for a moment; a running game keeps its
    // jars open for good. A few short waits tell the two apart.
    for (int attempt = 0; attempt < 4; attempt++) {
#ifdef Q_OS_WIN
        const QString a = QDir::toNativeSeparators(from);
        const QString b = QDir::toNativeSeparators(to);
        if (MoveFileExW(reinterpret_cast<LPCWSTR>(a.utf16()), reinterpret_cast<LPCWSTR>(b.utf16()), MOVEFILE_REPLACE_EXISTING))
            return true;
        const DWORD code = GetLastError();
        if (code != ERROR_SHARING_VIOLATION && code != ERROR_LOCK_VIOLATION && code != ERROR_ACCESS_DENIED)
            return false;
#else
        if (::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0)
            return true;
        if (errno != EBUSY)
            return false;
#endif
        QThread::msleep(25u << attempt);
    }
    return false;
}

QString swapName(const QString& target)
{
    return target + QStringLiteral(".store-swap");
}

bool isSwapName(const QString& fileName)
{
    return fileName.endsWith(QLatin1String(".store-swap"));
}

bool copyInto(const QString& source, const QString& target)
{
    const QString temp = swapName(target);
    QFile::remove(temp);
    if (!QFile::copy(source, temp))
        return false;
    // A copy made from a read-only file is read-only too, and could not be renamed over later.
    QFile::setPermissions(temp, QFile::permissions(temp) | QFileDevice::WriteOwner | QFileDevice::WriteUser);
    if (!replace(temp, target)) {
        QFile::remove(temp);
        return false;
    }
    return true;
}

Link placeLinked(const QString& entry, const QString& target, bool copyIfNot, bool* copied)
{
    if (copied)
        *copied = false;
    if (!QFileInfo::exists(entry))
        return Link::Missing;
    const QString temp = swapName(target);
    QFile::remove(temp);
    Link made = link(entry, temp);
    // The store's own name and one user: that user may do with it what they like. With another, writing into it is refused
    // before the new name is there, so there is no moment in which two share a file one of them could change.
    if (made == Link::Made && !StoreGuard::settle(temp, ContentCache::parseEntryName(QFileInfo(entry).fileName()) ? 2 : 1)) {
        QFile::remove(temp);
        StoreGuard::settle(entry);
        made = Link::Unguarded;
    }
    if (made == Link::Made) {
        if (replace(temp, target))
            return Link::Made;
        QFile::remove(temp);
        StoreGuard::settle(entry);
        return Link::Busy;
    }
    if (!copyIfNot || made == Link::Busy || made == Link::Missing)
        return made;
    if (!copyInto(entry, target))
        return made;
    if (copied)
        *copied = true;
    return made;
}

bool sameBytes(const QString& a, const QString& b)
{
    QFile x(a);
    QFile y(b);
    if (!x.open(QIODevice::ReadOnly) || !y.open(QIODevice::ReadOnly))
        return false;
    if (x.size() != y.size())
        return false;
    constexpr qint64 chunk = 256 * 1024;
    QByteArray bx(chunk, Qt::Uninitialized);
    QByteArray by(chunk, Qt::Uninitialized);
    while (true) {
        const qint64 nx = x.read(bx.data(), chunk);
        const qint64 ny = y.read(by.data(), chunk);
        if (nx != ny || nx < 0)
            return false;
        if (nx == 0)
            return true;
        if (memcmp(bx.constData(), by.constData(), static_cast<size_t>(nx)) != 0)
            return false;
    }
}

QString sha1Of(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

std::optional<Identity> identity(const QString& path)
{
    return PortalSettings::identityOf(path);
}

quint64 volumeOf(const QString& path)
{
    // The folder answers for files that do not exist yet.
    QString probe = path;
    while (!probe.isEmpty() && !QFileInfo::exists(probe)) {
        const QString up = QFileInfo(probe).absolutePath();
        if (up == probe)
            break;
        probe = up;
    }
    const auto id = PortalSettings::identityOf(probe);
    return id ? id->key.volume : 0;
}

bool inCloudFolder(const QString& path)
{
    return !CloudFolders::serviceOf(path).isEmpty();
}

QMutex& lock()
{
    static QMutex mutex;
    return mutex;
}

bool isReadOnly(const QString& path)
{
#ifdef Q_OS_WIN
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()));
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY);
#else
    return !QFileInfo(path).isWritable();
#endif
}

}  // namespace StoreFiles
