// SPDX-License-Identifier: GPL-3.0-only
#include "DiskScan.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QStorageInfo>

#include <algorithm>

#include "diskpress/Press.h"

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace PortalSettings {

std::optional<FileIdentity> identityOf(const QString& path)
{
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(path);
    // No access rights asked for: this only reads attributes, so a file the game holds open still answers.
    HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return std::nullopt;
    BY_HANDLE_FILE_INFORMATION info;
    const bool ok = GetFileInformationByHandle(handle, &info) != 0;
    CloseHandle(handle);
    if (!ok)
        return std::nullopt;
    FileIdentity id;
    id.key.volume = info.dwVolumeSerialNumber;
    id.key.index = (static_cast<quint64>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    id.links = info.nNumberOfLinks;
    return id;
#else
    struct stat st;
    if (::stat(path.toLocal8Bit().constData(), &st) != 0)
        return std::nullopt;
    FileIdentity id;
    id.key.volume = static_cast<quint64>(st.st_dev);
    id.key.index = static_cast<quint64>(st.st_ino);
    id.links = static_cast<quint32>(st.st_nlink);
    return id;
#endif
}

DriveInfo driveOf(const QString& folder)
{
    DriveInfo info;
    const QStorageInfo storage(folder);
    if (!storage.isValid() || !storage.isReady())
        return info;
    info.valid = true;
    info.freeBytes = storage.bytesAvailable();
    info.totalBytes = storage.bytesTotal();
    QString root = QDir::toNativeSeparators(storage.rootPath());
    // A drive root reads better without its trailing separator: "C:".
    if (root.size() == 3 && root.at(1) == QLatin1Char(':') && root.at(2) == QDir::separator())
        root.chop(1);
    info.drive = root;
    return info;
}

namespace {

bool cancelled(const ScanOptions& options)
{
    return options.cancel && options.cancel->load();
}

// Calls `visit` with each file the options let through.
template <typename Visit>
void walk(const QString& root, const ScanOptions& options, Visit visit)
{
    const QDir base(root);
    if (!base.exists())
        return;

    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (cancelled(options))
            return;
        it.next();
        const QFileInfo info = it.fileInfo();

        if (!options.skipFolders.isEmpty()) {
            const QString top = base.relativeFilePath(info.absoluteFilePath()).section(QLatin1Char('/'), 0, 0);
            if (options.skipFolders.contains(top))
                continue;
        }
        if (options.olderThan.isValid() && info.lastModified() >= options.olderThan)
            continue;

        if (options.alreadyCounted || options.seen) {
            if (!options.linkedFolders.isEmpty() && options.linkedFolders.contains(info.dir().dirName())) {
                if (const auto id = identityOf(info.absoluteFilePath()); id && id->links > 1) {
                    if (options.alreadyCounted && options.alreadyCounted->contains(id->key))
                        continue;
                    if (options.seen) {
                        if (options.seen->contains(id->key))
                            continue;
                        options.seen->insert(id->key);
                    }
                }
            }
        }
        visit(info);
    }
}

}  // namespace

namespace {
std::atomic_bool s_onDisk{ false };
}

void measureOnDisk(bool on)
{
    s_onDisk = on;
}

bool measuresOnDisk()
{
    return s_onDisk;
}

qint64 countedSize(const QFileInfo& info)
{
    // Never more than its length: the few bytes to the end of a block are not what anybody means by a file's size.
    return s_onDisk ? std::min(info.size(), DiskPress::takenBy(info.filePath())) : info.size();
}

qint64 sizeOf(const QString& root, const ScanOptions& options)
{
    qint64 total = 0;
    walk(root, options, [&total](const QFileInfo& info) { total += countedSize(info); });
    return total;
}

QStringList filesOf(const QString& root, const ScanOptions& options)
{
    QStringList files;
    walk(root, options, [&files](const QFileInfo& info) { files.append(info.absoluteFilePath()); });
    return files;
}

}  // namespace PortalSettings
