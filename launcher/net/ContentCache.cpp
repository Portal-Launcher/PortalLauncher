// SPDX-License-Identifier: GPL-3.0-only
#include "ContentCache.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutexLocker>
#include <QSaveFile>

#include "FileSystem.h"
#include "modplatform/helpers/HashUtils.h"
#include "store/StoreGuard.h"

namespace ContentCache {

namespace {

QMutex g_stateLock;  // guards everything below
QString g_folder;
QStringList g_instanceFolders;
QHash<QString, quint64> g_volumes;
QHash<QString, qint64> g_remembered;

QString mainFolder()
{
    QMutexLocker locker(&g_stateLock);
    // The launcher runs with the data folder as its working directory, the same
    // convention the HTTP meta cache relies on.
    return g_folder.isEmpty() ? QDir("cache/content").absolutePath() : g_folder;
}

quint64 cachedVolume(const QString& folder)
{
    {
        QMutexLocker locker(&g_stateLock);
        const auto it = g_volumes.constFind(folder);
        if (it != g_volumes.constEnd() && it.value() != 0)
            return it.value();
    }
    const quint64 volume = StoreFiles::volumeOf(folder);
    QMutexLocker locker(&g_stateLock);
    g_volumes.insert(folder, volume);
    return volume;
}

bool validHash(const QString& hash)
{
    if (hash.size() < 8)
        return false;
    for (const QChar& c : hash) {
        if (!c.isLetterOrNumber() || c.unicode() > 127)
            return false;
    }
    return true;
}

QString sha1EntryName(const QString& sha1)
{
    return QStringLiteral("sha1-") + sha1.toLower();
}

// The twin of a full entry, made when an entry already has as many names as the drive allows.
QString twinOf(const QString& entry, int n)
{
    return n <= 1 ? entry : entry + QLatin1Char('~') + QString::number(n);
}

bool isHashKind(const QString& kind)
{
    return kind == QLatin1String("sha1") || kind == QLatin1String("sha256") || kind == QLatin1String("sha512") || kind == QLatin1String("md5");
}

// A name for `target` from the entry or, when that entry has as many names as the drive
// allows (1023 on NTFS), from a twin: a second stored copy that takes the names after that.
StoreFiles::Link placeFromEntry(const QString& entry, const QString& target, bool copyIfNot, bool* copied)
{
    if (copied)
        *copied = false;
    if (!QFileInfo::exists(entry))
        return StoreFiles::Link::Missing;
    StoreFiles::Link result = StoreFiles::Link::TooManyLinks;
    for (int n = 1; n < 64 && result == StoreFiles::Link::TooManyLinks; n++) {
        const QString twin = twinOf(entry, n);
        if (n > 1 && !QFileInfo::exists(twin) && !StoreFiles::copyInto(entry, twin))
            return StoreFiles::Link::Failed;
        result = StoreFiles::placeLinked(twin, target, false);
    }
    if (result == StoreFiles::Link::Made || result == StoreFiles::Link::Busy || result == StoreFiles::Link::Missing || !copyIfNot)
        return result;
    // The drive cannot link (or the file is somewhere else): a plain copy keeps the install whole.
    if (StoreFiles::copyInto(entry, target) && copied)
        *copied = true;
    return result;
}

}  // namespace

// ---- Where it lives

QString folder()
{
    return mainFolder();
}

void setFolder(const QString& path)
{
    QMutexLocker locker(&g_stateLock);
    g_folder = path.isEmpty() ? QString() : QDir(path).absolutePath();
    g_volumes.clear();
}

void setInstanceFolders(const QStringList& folders)
{
    QStringList clean;
    for (const QString& folder : folders) {
        if (!folder.isEmpty())
            clean.append(QDir::cleanPath(QDir(folder).absolutePath()));
    }
    QMutexLocker locker(&g_stateLock);
    g_instanceFolders = clean;
}

QStringList instanceFolders()
{
    QMutexLocker locker(&g_stateLock);
    return g_instanceFolders;
}

QStringList folders()
{
    QStringList out{ mainFolder() };
    for (const QString& folder : instanceFolders()) {
        const QString extra = QDir(folder).filePath(QStringLiteral(".portal-store"));
        if (QFileInfo(extra).isDir() && !out.contains(extra, Qt::CaseInsensitive))
            out.append(extra);
    }
    return out;
}

QString folderFor(const QString& path)
{
    if (StoreFiles::inCloudFolder(path))
        return {};
    const QString main = mainFolder();
    // Asked once per folder: a pass asks for every file, and the folder answers for all of them.
    const quint64 here = cachedVolume(QFileInfo(path).absolutePath());
    if (here == 0 || here == cachedVolume(main))
        return StoreFiles::inCloudFolder(main) ? QString() : main;
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    for (const QString& folder : instanceFolders()) {
        if (!clean.startsWith(folder + QLatin1Char('/'), Qt::CaseInsensitive))
            continue;
        if (cachedVolume(folder) == here)
            return QDir(folder).filePath(QStringLiteral(".portal-store"));
    }
    // Nowhere on that drive to keep an entry: the file stays a copy of its own.
    return main;
}

QString aliasFolder()
{
    return QDir(mainFolder()).filePath(QStringLiteral("alias"));
}

// ---- Entries

bool parseEntryName(const QString& fileName, QString* kind, QString* hash)
{
    const qsizetype dash = fileName.indexOf(QLatin1Char('-'));
    if (dash <= 0)
        return false;
    QString h = fileName.mid(dash + 1);
    const qsizetype tilde = h.indexOf(QLatin1Char('~'));
    if (tilde >= 0)
        h.truncate(tilde);
    if (!validHash(h))
        return false;
    if (kind)
        *kind = fileName.left(dash);
    if (hash)
        *hash = h;
    return true;
}

bool isContentName(const QString& fileName)
{
    QString name = fileName.toLower();
    if (name.endsWith(QLatin1String(".disabled")))
        name.chop(9);
    return name.endsWith(QLatin1String(".jar")) || name.endsWith(QLatin1String(".zip")) || name.endsWith(QLatin1String(".litemod"));
}

QString entryFor(const QString& sha1, const QString& near)
{
    if (!validHash(sha1))
        return {};
    const QString folder = near.isEmpty() ? mainFolder() : folderFor(near);
    if (folder.isEmpty())
        return {};
    const QString entry = QDir(folder).filePath(sha1EntryName(sha1));
    if (QFileInfo(entry).size() > 0)
        return entry;
    // The first name went and a twin is left.
    for (int n = 2; n < 64; n++) {
        const QString twin = twinOf(entry, n);
        if (!QFileInfo::exists(twin))
            break;
        if (QFileInfo(twin).size() > 0)
            return twin;
    }
    return {};
}

QString readAlias(const QString& hashType, const QString& hash)
{
    if (!validHash(hash))
        return {};
    QFile file(QDir(aliasFolder()).filePath(hashType.toLower() + QLatin1Char('-') + hash.toLower()));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QString sha1 = QString::fromLatin1(file.read(64)).trimmed().toLower();
    return validHash(sha1) ? sha1 : QString();
}

void writeAlias(const QString& hashType, const QString& hash, const QString& sha1)
{
    const QString kind = hashType.toLower();
    if (kind == QLatin1String("sha1") || !validHash(hash) || !validHash(sha1))
        return;
    if (!FS::ensureFolderPathExists(aliasFolder()))
        return;
    QSaveFile file(QDir(aliasFolder()).filePath(kind + QLatin1Char('-') + hash.toLower()));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(sha1.toLower().toLatin1());
    file.commit();
}

// ---- Install pipelines

QString find(const QString& hashType, const QString& hash)
{
    const QString kind = hashType.toLower();
    if (kind.isEmpty() || !validHash(hash))
        return {};
    const QString sha1 = kind == QLatin1String("sha1") ? hash.toLower() : readAlias(kind, hash);
    if (!sha1.isEmpty()) {
        for (const QString& folder : folders()) {
            const QString base = QDir(folder).filePath(sha1EntryName(sha1));
            for (int n = 1; n < 64; n++) {
                const QString entry = twinOf(base, n);
                const QFileInfo info(entry);
                if (!info.exists())
                    break;
                if (info.size() > 0) {
                    // Deliberately not touched: the entry shares its times with every instance
                    // file linked to it, so a new date would make all of them look modified.
                    remember(entry);
                    return entry;
                }
            }
        }
    }
    // An entry from before every file was named by SHA-1. The take-in renames these.
    if (kind != QLatin1String("sha1")) {
        const QString legacy = QDir(mainFolder()).filePath(kind + QLatin1Char('-') + hash.toLower());
        if (QFileInfo(legacy).size() > 0) {
            remember(legacy);
            return legacy;
        }
    }
    return {};
}

void store(const QString& hashType, const QString& hash, const QString& filePath)
{
    const QString kind = hashType.toLower();
    if (!isHashKind(kind) || !validHash(hash) || !QFileInfo(filePath).isFile())
        return;
    // The download was checked against this hash on its way in. A file handed over under
    // another hash is read once for its SHA-1, the one name every entry goes by; it was just
    // written, so that read comes from memory. Whatever goes in under a wrong name is caught
    // when it is handed out: deploy reads it again.
    QString sha1 = hash.toLower();
    if (kind != QLatin1String("sha1")) {
        sha1 = StoreFiles::sha1Of(filePath);
        if (sha1.isEmpty())
            return;
        writeAlias(kind, hash, sha1);
    }
    const Adoption result = adopt(filePath, sha1);
    if (result.what == Adoption::Kept || result.what == Adoption::Busy)
        qDebug() << "Shared store: kept" << filePath << "as a copy of its own:" << StoreFiles::describe(result.why);
}

bool deploy(const QString& cachedPath, const QString& destPath, const QString& hashType, const QString& hash)
{
    QString entryKind;
    QString entryHash;
    if (!parseEntryName(QFileInfo(cachedPath).fileName(), &entryKind, &entryHash))
        return false;
    // Checked against the hash the caller asked for, read once: one bad entry would be bad in
    // every instance. Asked for by its own name, a mismatch means the entry went bad and it goes;
    // asked for through an alias, it means the alias was wrong and only the alias goes.
    const QString kind = hashType.toLower();
    const bool ownName = kind == entryKind;
    if (ownName && entryHash.compare(hash, Qt::CaseInsensitive) != 0)
        return false;
    const QString computed = Hashing::hash(cachedPath, Hashing::algorithmFromString(kind));
    if (computed.isEmpty() || computed.compare(hash, Qt::CaseInsensitive) != 0) {
        QMutexLocker locker(&lock());
        if (ownName) {
            qWarning() << "Shared store: entry failed verification, dropping:" << cachedPath;
            QFile::remove(cachedPath);
        } else {
            qWarning() << "Shared store:" << kind << hash << "does not belong to" << cachedPath << "after all";
            QFile::remove(QDir(aliasFolder()).filePath(kind + QLatin1Char('-') + hash.toLower()));
        }
        return false;
    }

    if (!FS::ensureFilePathExists(destPath))
        return false;
    QString entry = cachedPath;
    const QString here = folderFor(destPath);
    if (!here.isEmpty() && entryKind == QLatin1String("sha1") && QDir::cleanPath(QFileInfo(entry).absolutePath()).compare(QDir::cleanPath(here), Qt::CaseInsensitive) != 0) {
        // The instance is on another drive: the store there gets its own copy, once.
        const QString local = QDir(here).filePath(sha1EntryName(entryHash));
        if (!QFileInfo::exists(local) && FS::ensureFolderPathExists(here))
            StoreFiles::copyInto(entry, local);
        if (QFileInfo::exists(local))
            entry = local;
    }

    QMutexLocker locker(&lock());
    bool copied = false;
    StoreFiles::Link result = StoreFiles::Link::Unsupported;
    if (here.isEmpty()) {
        // A folder the store keeps out of gets a plain copy.
        copied = StoreFiles::copyInto(entry, destPath);
        if (!copied)
            result = StoreFiles::Link::Failed;
    } else {
        result = placeFromEntry(entry, destPath, true, &copied);
    }
    remember(entry);
    if (result == StoreFiles::Link::Made)
        return true;
    if (copied) {
        qDebug() << "Shared store: copied" << destPath << "instead of linking:" << StoreFiles::describe(result);
        return true;
    }
    qWarning() << "Shared store: could not put" << destPath << "in place:" << StoreFiles::describe(result);
    return false;
}

CopyTask::CopyTask(const QString& cachedPath, const QString& destPath, const QString& hashType, const QString& hash)
    : WorkerTask([cachedPath, destPath, hashType, hash](Job&) -> Result<> {
        if (!deploy(cachedPath, destPath, hashType, hash))
            return std::unexpected(tr("The stored copy could not be installed to %1. Try the download again.").arg(destPath));
        return {};
    })
{
    setStatus(tr("Installing from the shared store\u2026"));
}

TakeTask::TakeTask(const QList<Wanted>& files, const std::shared_ptr<QSet<QString>>& taken)
    : WorkerTask([files, taken](Job& job) -> Result<> {
        for (qsizetype i = 0; i < files.size() && !job.stopped(); i++) {
            const Wanted& file = files.at(i);
            const QString cached = find(file.hashType, file.hash);
            if (!cached.isEmpty() && deploy(cached, file.path, file.hashType, file.hash))
                taken->insert(file.path);
            job.progress(i + 1, files.size());
        }
        return {};
    })
    , m_taken(taken)
{}

KeepTask::KeepTask(const QList<Wanted>& files)
    : WorkerTask([files](Job& job) -> Result<> {
        for (qsizetype i = 0; i < files.size() && !job.stopped(); i++) {
            store(files.at(i).hashType, files.at(i).hash, files.at(i).path);
            job.progress(i + 1, files.size());
        }
        return {};
    })
{}

// ---- Taking files in

Adoption adopt(const QString& path, const QString& knownSha1)
{
    Adoption out;
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size() <= 0 || StoreFiles::isSwapName(info.fileName()))
        return out;
    out.bytes = info.size();
    const auto id = StoreFiles::identity(path);
    if (!id)
        return out;
    // Something else may write the file while it is read here (an update, a copy by hand). Looked at
    // again, under the lock, right before anything is linked or replaced.
    const QDateTime modified = info.lastModified();
    auto unchanged = [&path, &id, &modified, size = info.size()] {
        const QFileInfo now(path);
        const auto again = StoreFiles::identity(path);
        return again && again->key == id->key && now.size() == size && now.lastModified() == modified;
    };
    const QString folder = folderFor(path);
    if (folder.isEmpty()) {
        out.what = Adoption::Kept;
        out.why = StoreFiles::Link::Unsupported;
        return out;
    }
    out.sha1 = knownSha1.isEmpty() ? StoreFiles::sha1Of(path) : knownSha1.toLower();
    if (out.sha1.isEmpty())
        return out;
    if (!FS::ensureFolderPathExists(folder)) {
        out.what = Adoption::Kept;
        out.why = StoreFiles::Link::ReadOnly;
        return out;
    }
    const QString entry = QDir(folder).filePath(sha1EntryName(out.sha1));
    out.entry = entry;

    if (id->links <= 1) {
#ifdef Q_OS_WIN
        // One that came from a shared file by a program that copies its rights along is nobody's but this instance's.
        StoreGuard::settle(path);
#else
        // Here Portal's own mark looks like the one a player sets. Theirs stays, and the file with it.
        if (StoreGuard::isClosed(path)) {
            out.what = Adoption::Kept;
            out.why = StoreFiles::Link::ReadOnly;
            return out;
        }
#endif
    }

    {
        QMutexLocker locker(&lock());
        if (!QFileInfo::exists(entry)) {
            if (!unchanged()) {
                out.what = Adoption::Busy;
                return out;
            }
            // New bytes: the file itself becomes the entry, which costs nothing.
            out.why = StoreFiles::link(path, entry);
            if (out.why == StoreFiles::Link::Made) {
                // It may have had another name already, a snapshot for example.
                if (StoreGuard::settle(entry)) {
                    out.what = Adoption::Added;
                    return out;
                }
                QFile::remove(entry);
                out.why = StoreFiles::Link::Unguarded;
            }
            if (out.why != StoreFiles::Link::Exists) {
                out.what = out.why == StoreFiles::Link::Busy ? Adoption::Busy : Adoption::Kept;
                return out;
            }
        }
    }

    // Already a name of the entry, or of one of its twins?
    for (int n = 1; n < 64; n++) {
        const QString twin = twinOf(entry, n);
        const auto there = StoreFiles::identity(twin);
        if (!there)
            break;
        if (there->key == id->key) {
            out.what = Adoption::Shared;
            out.entry = twin;
            return out;
        }
    }

    // Same hash, another file. Nothing is replaced until the bytes are seen to be the same.
    if (!StoreFiles::sameBytes(entry, path)) {
        // Either the entry went bad or the hash it was handed was wrong; the bytes decide.
        if (StoreFiles::sha1Of(entry) != out.sha1 && StoreFiles::sha1Of(path) == out.sha1) {
            QMutexLocker locker(&lock());
            qWarning() << "Shared store: entry" << entry << "was damaged; replacing it with" << path;
            const QString aside = entry + QStringLiteral(".damaged");
            QFile::remove(aside);
            if (QFile::rename(entry, aside)) {
                QFile::remove(aside);
                if (StoreFiles::link(path, entry) == StoreFiles::Link::Made) {
                    StoreGuard::settle(entry);
                    out.what = Adoption::Damaged;
                    return out;
                }
            }
        }
        out.what = Adoption::Skipped;
        return out;
    }
    if (StoreFiles::isReadOnly(path)) {
        out.what = Adoption::Kept;
        out.why = StoreFiles::Link::ReadOnly;
        return out;
    }
    QMutexLocker locker(&lock());
    if (!unchanged()) {
        out.what = Adoption::Busy;
        return out;
    }
    bool copied = false;
    out.why = placeFromEntry(entry, path, false, &copied);
    if (out.why == StoreFiles::Link::Made) {
        out.what = Adoption::Linked;
        // The drive only gives the room back when that was the last name of the old file.
        if (id->links <= 1)
            out.freed = out.bytes;
    } else {
        out.what = out.why == StoreFiles::Link::Busy ? Adoption::Busy : Adoption::Kept;
    }
    return out;
}

// ---- Living alongside the sweep

QMutex& lock()
{
    return StoreFiles::lock();
}

void remember(const QString& entryPath)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QMutexLocker locker(&g_stateLock);
    g_remembered.insert(QDir::cleanPath(entryPath).toLower(), now);
    if (g_remembered.size() > 4096) {
        for (auto it = g_remembered.begin(); it != g_remembered.end();) {
            if (now - it.value() > 60 * 60 * 1000)
                it = g_remembered.erase(it);
            else
                ++it;
        }
    }
}

bool rememberedWithin(const QString& entryPath, qint64 ms)
{
    QMutexLocker locker(&g_stateLock);
    const auto it = g_remembered.constFind(QDir::cleanPath(entryPath).toLower());
    return it != g_remembered.constEnd() && QDateTime::currentMSecsSinceEpoch() - it.value() < ms;
}

}  // namespace ContentCache
