// SPDX-License-Identifier: GPL-3.0-only
#include "StoreTakeIn.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMutexLocker>
#include <QSaveFile>
#include <QtEndian>

#include <algorithm>

#include "FileSystem.h"
#include "archive/ArchiveReader.h"
#include "modplatform/helpers/HashUtils.h"
#include "net/ContentCache.h"
#include "store/StoreFiles.h"
#include "store/StoreGuard.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace StoreTakeIn {

namespace {

using PortalSettings::FileKey;

const QStringList kGameFolders = { QStringLiteral("minecraft"), QStringLiteral(".minecraft") };
const QStringList kContentFolders = { QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("texturepacks"),
                                      QStringLiteral("shaderpacks") };

QString keyText(const FileKey& key)
{
    return QString::number(key.volume, 16) + QLatin1Char(':') + QString::number(key.index, 16);
}

bool keyFromText(const QString& text, FileKey* key)
{
    const qsizetype colon = text.indexOf(QLatin1Char(':'));
    if (colon <= 0)
        return false;
    bool a = false;
    bool b = false;
    key->volume = text.left(colon).toULongLong(&a, 16);
    key->index = text.mid(colon + 1).toULongLong(&b, 16);
    return a && b;
}

QString cleanKey(const QString& path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
}

// The thread steps back a little on the processor while the guard lives. Windows' own background
// mode was tried first: it also puts reads at the very back of the disk queue, and with a build
// writing at the same time a pass stood still for minutes; the lowest priority starved it as well.
// The disk is shared by taking turns instead: a pass stops while a game runs (Options::yield).
class Background {
   public:
    explicit Background(bool on) : m_on(on)
    {
#ifdef Q_OS_WIN
        if (m_on) {
            m_was = GetThreadPriority(GetCurrentThread());
            m_on = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL) != 0;
        }
#endif
    }
    ~Background()
    {
#ifdef Q_OS_WIN
        if (m_on)
            SetThreadPriority(GetCurrentThread(), m_was);
#endif
    }
    Background(const Background&) = delete;
    Background& operator=(const Background&) = delete;

   private:
    // only Windows has a use for these
    [[maybe_unused]] bool m_on;
    [[maybe_unused]] int m_was = 0;
};

bool stopped(const std::atomic_bool* stop)
{
    return stop && stop->load();
}

struct Entry {
    QString path;
    QString kind;
    QString hash;
    qint64 size = 0;
    qint64 modified = 0;
    PortalSettings::FileIdentity id;

    // Still the file that was listed, and nobody wrote into it since.
    bool still() const
    {
        const QFileInfo now(path);
        const auto again = StoreFiles::identity(path);
        return again && again->key == id.key && now.size() == size && now.lastModified().toMSecsSinceEpoch() == modified;
    }
};

// Every entry of every store folder, with who it is on disk.
QList<Entry> listEntries(const std::atomic_bool* stop)
{
    QList<Entry> out;
    for (const QString& folder : ContentCache::folders()) {
        const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files | QDir::Hidden | QDir::System);
        for (const QFileInfo& info : files) {
            if (stopped(stop))
                return out;
            Entry entry;
            if (!ContentCache::parseEntryName(info.fileName(), &entry.kind, &entry.hash))
                continue;
            const auto id = StoreFiles::identity(info.absoluteFilePath());
            if (!id)
                continue;
            entry.path = info.absoluteFilePath();
            // Windows keeps the listing up to date only for the name a file was written through, so it is asked by itself.
            const QFileInfo now(entry.path);
            entry.size = now.size();
            entry.modified = now.lastModified().toMSecsSinceEpoch();
            entry.id = *id;
            out.append(entry);
        }
    }
    return out;
}

// A file written into this long after it was made was not just downloaded.
constexpr qint64 WRITTEN_LATER_MS = 10 * 60 * 1000;

// Every part of the archive can be unpacked and is what its own checksum says, and there are as many as its list has.
bool wholeArchive(const QString& path)
{
    int listed = -1;
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        // The list's end: 22 bytes and a comment of up to 64 KB.
        file.seek(std::max<qint64>(0, file.size() - 22 - 65535));
        const QByteArray tail = file.readAll();
        const qsizetype at = tail.lastIndexOf("PK\x05\x06");
        if (at >= 0 && at + 22 <= tail.size())
            listed = qFromLittleEndian<quint16>(tail.constData() + at + 10);
    }
    int parts = 0;
    MMCZip::ArchiveReader reader(path);
    const auto read = reader.parse([&parts](MMCZip::ArchiveReader::File* file) -> Result<bool> {
        if (const auto bytes = file->readAll(); !bytes)
            return std::unexpected{ bytes.error() };
        parts++;
        return false;
    });
    return read && parts > 0 && parts == listed;
}

// A copy that is on the disk, whole, under a name nothing had yet. Empty when there is none.
QString keepCopy(const QString& path, const QString& folder, const QString& name)
{
    if (!FS::ensureFolderPathExists(folder))
        return {};
    const QFileInfo parts(name);
    QString target;
    for (int n = 1; n < 1000; n++) {
        target = QDir(folder).filePath(n == 1 ? name : QStringLiteral("%1 (%2).%3").arg(parts.completeBaseName()).arg(n).arg(parts.suffix()));
        if (!QFileInfo::exists(target))
            break;
        if (StoreFiles::sameBytes(path, target))
            return target;
    }
    if (QFileInfo::exists(target) || !StoreFiles::copyInto(path, target) || !StoreFiles::sameBytes(path, target))
        return {};
    return target;
}

// A name an undo keeps: a last working set, a snapshot from before a mod update, or the file an
// update run set aside.
bool isBackupPath(const QString& path)
{
    return path.contains(QLatin1String("/backups/good-sets/"), Qt::CaseInsensitive) || path.contains(QLatin1String("/backups/mod-updates/"), Qt::CaseInsensitive) ||
           path.contains(QLatin1String("/.portal-updates/"), Qt::CaseInsensitive);
}

// A copy put aside under backups/, by an undo or by hand. No game runs from there.
bool isKeptCopy(const QString& instanceRoot, const QString& path)
{
    const QString clean = QDir::fromNativeSeparators(path);
    return isBackupPath(clean) || clean.startsWith(QDir::cleanPath(QDir::fromNativeSeparators(instanceRoot)) + QLatin1String("/backups/"), Qt::CaseInsensitive);
}

}  // namespace

QStringList besideFolders(const QString& instanceRoot)
{
    // server-pack/upload/mods and backups/before-repair/minecraft/mods are as deep as these get.
    constexpr int kDeepest = 4;
    // Nothing of the kind is in these, and some hold thousands of folders.
    static const QSet<QString> passed = { QStringLiteral("libraries"), QStringLiteral("versions"), QStringLiteral("saves"),     QStringLiteral("world"),
                                          QStringLiteral("config"),    QStringLiteral("kubejs"),   QStringLiteral("scripts"),   QStringLiteral("logs"),
                                          QStringLiteral("cache"),     QStringLiteral("assets"),   QStringLiteral("good-sets"), QStringLiteral("mod-updates"),
                                          QStringLiteral("worlds") };
    QStringList out;
    struct At {
        QString path;
        int depth;
    };
    QList<At> pending{ { QDir::cleanPath(QDir::fromNativeSeparators(instanceRoot)), 0 } };
    while (!pending.isEmpty()) {
        const At at = pending.takeLast();
        for (const QFileInfo& info : QDir(at.path).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
            const QString name = info.fileName().toLower();
            const int depth = at.depth + 1;
            if (name.startsWith(QLatin1Char('.')) || info.isJunction() || passed.contains(name) || (depth == 1 && kGameFolders.contains(name)))
                continue;
            if (depth > 1 && kContentFolders.contains(name))
                out.append(info.absoluteFilePath());
            else if (depth < kDeepest)
                pending.append({ info.absoluteFilePath(), depth });
        }
    }
    return out;
}

QStringList contentFolders(const QString& instanceRoot)
{
    QStringList out;
    const QDir root(instanceRoot);
    for (const QString& game : kGameFolders) {
        for (const QString& sub : kContentFolders) {
            const QString folder = root.filePath(game + QLatin1Char('/') + sub);
            if (QFileInfo(folder).isDir())
                out.append(folder);
        }
    }
    // The last working sets, the snapshots taken before mod updates and what an update run set
    // aside: the files an undo puts back.
    const QList<QPair<QString, QString>> kept = { { QStringLiteral("backups/good-sets"), QStringLiteral("files") },
                                                 { QStringLiteral("backups/mod-updates"), QStringLiteral("files") },
                                                 { QStringLiteral(".portal-updates"), QStringLiteral("kept") } };
    for (const auto& [where, inside] : kept) {
        const QDir sets(root.filePath(where));
        for (const QString& set : sets.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
            const QString files = sets.filePath(set + QLatin1Char('/') + inside);
            if (QFileInfo(files).isDir())
                out.append(files);
        }
    }
    out += besideFolders(instanceRoot);
    return out;
}

QStringList contentFiles(const QString& instanceRoot)
{
    QStringList out;
    for (const QString& folder : contentFolders(instanceRoot)) {
        QDirIterator it(folder, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        const qsizetype base = QDir::fromNativeSeparators(folder).size();
        while (it.hasNext()) {
            const QString path = it.next();
            // Folders like .index hold the metadata, which changes; never stored.
            if (QDir::fromNativeSeparators(path).mid(base).contains(QLatin1String("/.")))
                continue;
            if (ContentCache::isContentName(it.fileName()))
                out.append(path);
        }
    }
    return out;
}

// ---- Journal

Journal::Journal(QString path) : m_path(std::move(path)) {}

Journal::~Journal()
{
    close();
}

int Journal::open()
{
    close();
    int removed = 0;
    QSet<QString> started;
    {
        QFile file(m_path);
        if (file.open(QIODevice::ReadOnly)) {
            while (!file.atEnd()) {
                const QString line = QString::fromUtf8(file.readLine()).trimmed();
                const QStringList parts = line.split(QLatin1Char('\t'));
                if (parts.size() == 5 && parts.at(0) == QLatin1String("H")) {
                    FileKey key;
                    if (keyFromText(parts.at(1), &key))
                        m_known.insert(key, { parts.at(2).toLongLong(), parts.at(3).toLongLong(), parts.at(4) });
                } else if (parts.size() == 2 && parts.at(0) == QLatin1String("S")) {
                    started.insert(parts.at(1));
                } else if (parts.size() == 2 && parts.at(0) == QLatin1String("D")) {
                    started.remove(parts.at(1));
                }
            }
        }
    }
    // A swap that was started and never ended: the file it was for is whole (the rename
    // is one step), and the half made name beside it goes.
    {
        QMutexLocker locker(&StoreFiles::lock());
        for (const QString& swap : std::as_const(started)) {
            if (QFileInfo::exists(swap) && QFile::remove(swap))
                removed++;
        }
    }
    FS::ensureFilePathExists(m_path);
    auto* file = new QFile(m_path);
    // Unbuffered, so what is written is with the system the moment it is written and a
    // killed launcher loses none of it.
    if (!file->open(QIODevice::Append | QIODevice::Unbuffered)) {
        delete file;
        return removed;
    }
    m_file = file;
    return removed;
}

QString Journal::knownSha1(const FileKey& key, qint64 size, qint64 modified) const
{
    const auto it = m_known.constFind(key);
    if (it == m_known.constEnd() || it->size != size || it->modified != modified)
        return {};
    return it->sha1;
}

bool Journal::changed(const FileKey& key, qint64 size, qint64 modified) const
{
    const auto it = m_known.constFind(key);
    return it != m_known.constEnd() && (it->size != size || it->modified != modified);
}

void Journal::append(const QByteArray& line)
{
    if (auto* file = static_cast<QFile*>(m_file))
        file->write(line);
}

void Journal::hashed(const FileKey& key, qint64 size, qint64 modified, const QString& sha1)
{
    m_known.insert(key, { size, modified, sha1 });
    append(QStringLiteral("H\t%1\t%2\t%3\t%4\n").arg(keyText(key)).arg(size).arg(modified).arg(sha1).toUtf8());
}

void Journal::swapStarting(const QString& swap)
{
    append(QStringLiteral("S\t%1\n").arg(swap).toUtf8());
}

void Journal::swapDone(const QString& swap)
{
    append(QStringLiteral("D\t%1\n").arg(swap).toUtf8());
}

void Journal::compact(const QSet<FileKey>& keep)
{
    close();
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    for (auto it = m_known.constBegin(); it != m_known.constEnd(); ++it) {
        if (keep.contains(it.key()))
            file.write(QStringLiteral("H\t%1\t%2\t%3\t%4\n").arg(keyText(it.key())).arg(it->size).arg(it->modified).arg(it->sha1).toUtf8());
    }
    file.commit();
}

void Journal::close()
{
    if (auto* file = static_cast<QFile*>(m_file)) {
        file->close();
        delete file;
    }
    m_file = nullptr;
}

// ---- Taking in

int migrate(const std::atomic_bool* stop)
{
    int seen = 0;
    const QDir main(ContentCache::folder());
    for (const QFileInfo& info : main.entryInfoList(QDir::Files | QDir::Hidden | QDir::System)) {
        if (stopped(stop))
            break;
        QString kind;
        QString hash;
        if (!ContentCache::parseEntryName(info.fileName(), &kind, &hash) || kind == QLatin1String("sha1"))
            continue;
        seen++;
        const bool hashKind = kind == QLatin1String("sha512") || kind == QLatin1String("sha256") || kind == QLatin1String("md5");
        if (!hashKind) {
            // Something that is not content (squeezed packs used to be kept here). It has a folder of its own now.
            const auto id = StoreFiles::identity(info.absoluteFilePath());
            if (id && id->links <= 1) {
                QMutexLocker locker(&StoreFiles::lock());
                QFile::remove(info.absoluteFilePath());
            }
            continue;
        }
        const QString computed = Hashing::hash(info.absoluteFilePath(), Hashing::algorithmFromString(kind));
        if (computed.compare(hash, Qt::CaseInsensitive) != 0)
            continue;  // damaged: it is never handed out, and the sweep takes it once nothing uses it
        const QString sha1 = StoreFiles::sha1Of(info.absoluteFilePath());
        if (sha1.isEmpty())
            continue;
        ContentCache::writeAlias(kind, hash, sha1);
        const QString target = main.filePath(QStringLiteral("sha1-") + sha1);
        QMutexLocker locker(&StoreFiles::lock());
        if (!QFileInfo::exists(target))
            QFile::rename(info.absoluteFilePath(), target);
    }
    return seen;
}

Report takeIn(const QList<Instance>& instances, const Options& options)
{
    Background background(options.background);
    QElapsedTimer timer;
    timer.start();
    Report report;
    report.instances = static_cast<int>(instances.size());

    migrate(options.stop);

    Journal journal(options.journal.isEmpty() ? QDir(ContentCache::folder()).filePath(QStringLiteral("store.journal")) : options.journal);
    report.leftovers = journal.open();

    // Who is in the store already. Only SHA-1 entries count: a file that is still a name of an
    // old entry under another hash is moved over to the SHA-1 one.
    QSet<FileKey> stored;
    QSet<FileKey> seenKeys;
    for (const Entry& entry : listEntries(options.stop)) {
        if (entry.kind != QLatin1String("sha1"))
            continue;
        stored.insert(entry.id.key);
        seenKeys.insert(entry.id.key);
        // Written into since it was stored? From the dates alone; whoever finds one reads it to be sure.
        const QFileInfo info(entry.path);
        const qint64 modified = info.lastModified().toMSecsSinceEpoch();
        if (journal.changed(entry.id.key, entry.size, modified)) {
            report.edited.insert(entry.hash.toLower());
        } else if (journal.knownSha1(entry.id.key, entry.size, modified).isEmpty()) {
            const QDateTime born = info.birthTime();
            if (born.isValid() && born.msecsTo(info.lastModified()) > WRITTEN_LATER_MS)
                report.edited.insert(entry.hash.toLower());
            else
                journal.hashed(entry.id.key, entry.size, modified, entry.hash.toLower());
        }
    }

    int done = 0;
    for (const Instance& instance : instances) {
        if (stopped(options.stop)) {
            report.stopped = true;
            break;
        }
        if (options.progress)
            options.progress({ done, static_cast<int>(instances.size()), instance.id });
        done++;
        if (options.running && options.running(instance.id)) {
            report.running.append(instance.id);
            continue;
        }
        const QString root = QDir::cleanPath(instance.root);
        if (ContentCache::folderFor(root).isEmpty())
            report.apart.insert(root, QStringLiteral("cloud"));

        // A swap name in the folder that no journal knows of: a run that stopped before the
        // journal existed. Seen while holding the lock, it cannot be one in progress.
        for (const QString& folder : contentFolders(root)) {
            QDirIterator swaps(folder, { QStringLiteral("*.store-swap") }, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (swaps.hasNext()) {
                const QString swap = swaps.next();
                QMutexLocker locker(&StoreFiles::lock());
                if (QFile::remove(swap))
                    report.leftovers++;
            }
        }

        const QStringList files = contentFiles(root);
        int n = 0;
        for (const QString& path : files) {
            if (stopped(options.stop)) {
                report.stopped = true;
                break;
            }
            if (options.yield && options.yield()) {
                report.stopped = true;
                report.yielded = true;
                break;
            }
            // The game may have been started meanwhile: its jars are open and stay as they are.
            if (++n % 64 == 0 && options.running && options.running(instance.id)) {
                report.running.append(instance.id);
                break;
            }
            const auto id = StoreFiles::identity(path);
            if (!id)
                continue;
            report.files++;
            seenKeys.insert(id->key);
            if (stored.contains(id->key)) {
                // Used in more than one place and not to be kept from being written into: then it is not shared.
                if (id->links > 2 && !StoreGuard::settle(path)) {
                    QMutexLocker locker(&StoreFiles::lock());
                    if (StoreFiles::copyInto(path, path)) {
                        report.kept++;
                        report.apart.insert(root, StoreFiles::code(StoreFiles::Link::Unguarded));
                        continue;
                    }
                }
                report.shared++;
                continue;
            }
            const QFileInfo info(path);
            const qint64 size = info.size();
            const qint64 modified = info.lastModified().toMSecsSinceEpoch();
            QString sha1 = journal.knownSha1(id->key, size, modified);
            if (sha1.isEmpty()) {
                sha1 = StoreFiles::sha1Of(path);
                if (sha1.isEmpty())
                    continue;
                report.hashed++;
                journal.hashed(id->key, size, modified, sha1);
            }
            const QString swap = StoreFiles::swapName(path);
            journal.swapStarting(swap);
            const ContentCache::Adoption result = ContentCache::adopt(path, sha1);
            journal.swapDone(swap);
            switch (result.what) {
                case ContentCache::Adoption::Shared:
                    report.shared++;
                    break;
                case ContentCache::Adoption::Linked:
                    report.linked++;
                    report.bytesFreed += result.freed;
                    break;
                case ContentCache::Adoption::Added:
                    report.added++;
                    report.bytesAdded += result.bytes;
                    break;
                case ContentCache::Adoption::Damaged:
                    report.damaged++;
                    break;
                case ContentCache::Adoption::Busy:
                    report.busy++;
                    break;
                case ContentCache::Adoption::Kept:
                    report.kept++;
                    if (result.why != StoreFiles::Link::Busy && !report.apart.contains(root))
                        report.apart.insert(root, StoreFiles::code(result.why));
                    break;
                case ContentCache::Adoption::Skipped:
                    break;
            }
            if (!result.entry.isEmpty()) {
                if (const auto entryId = StoreFiles::identity(result.entry))
                    stored.insert(entryId->key);
            }
        }
    }
    if (!report.stopped && report.running.isEmpty())
        journal.compact(seenKeys);
    journal.close();
    if (options.progress)
        options.progress({ done, static_cast<int>(instances.size()), QString() });
    report.ms = timer.elapsed();
    return report;
}

// ---- Letting go

Sweep sweep(const std::atomic_bool* stop, qint64 graceMs)
{
    Background background(true);
    Sweep out;
    QSet<QString> present;
    for (const Entry& entry : listEntries(stop)) {
        if (stopped(stop))
            return out;
        if (entry.id.links > 1 || ContentCache::rememberedWithin(entry.path, graceMs)) {
            // Shared since before that was refused, or down to one user again.
            if (entry.id.links > 1)
                StoreGuard::settle(entry.path);
            if (entry.kind == QLatin1String("sha1"))
                present.insert(entry.hash.toLower());
            continue;
        }
        QMutexLocker locker(&StoreFiles::lock());
        // Looked at again under the lock: something may have linked it a moment ago.
        const auto now = StoreFiles::identity(entry.path);
        if (now && now->links > 1) {
            present.insert(entry.hash.toLower());
            continue;
        }
        if (QFile::remove(entry.path)) {
            out.removed++;
            out.bytes += entry.size;
        }
    }
    // Aliases of entries that are gone.
    const QDir aliases(ContentCache::aliasFolder());
    for (const QFileInfo& info : aliases.entryInfoList(QDir::Files)) {
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString sha1 = QString::fromLatin1(file.read(64)).trimmed().toLower();
        file.close();
        if (!present.contains(sha1) && QFile::remove(info.absoluteFilePath()))
            out.aliases++;
    }
    return out;
}

// ---- Who uses what

Usage usage(const QList<Instance>& instances, const std::atomic_bool* stop)
{
    Background background(true);
    Usage out;
    struct Names {
        QSet<QString> users;
        int names = 0;
        int goodSetNames = 0;
        QStringList paths;  // everything but the kept copies
    };
    QHash<FileKey, Names> byKey;
    for (const Instance& instance : instances) {
        for (const QString& path : contentFiles(instance.root)) {
            if (stopped(stop))
                return out;
            const auto id = StoreFiles::identity(path);
            if (!id || id->links <= 1)
                continue;
            Names& names = byKey[id->key];
            names.names++;
            if (isKeptCopy(instance.root, path)) {
                names.goodSetNames++;
            } else {
                names.users.insert(instance.id);
                names.paths.append(cleanKey(path));
            }
        }
    }
    QHash<QString, QSet<QString>> partners;
    for (const Entry& entry : listEntries(stop)) {
        out.entries++;
        out.storeBytes += entry.size;
        const auto it = byKey.constFind(entry.id.key);
        const qsizetype users = it == byKey.constEnd() ? 0 : it->users.size();
        // Every name in a game folder past the first would be a copy of its own without the store,
        // also when one instance has the same file twice (a resource pack under two names).
        if (it != byKey.constEnd() && it->paths.size() >= 2)
            out.savedBytes += (it->paths.size() - 1) * entry.size;
        if (users >= 2) {
            out.sharedEntries++;
            out.sharedBytes += entry.size;
            for (const QString& user : it->users) {
                Usage::PerInstance& per = out.instances[user];
                per.shared += entry.size;
                per.sharedFiles++;
                for (const QString& other : it->users) {
                    if (other != user)
                        partners[user].insert(other);
                }
            }
            for (const QString& path : it->paths)
                out.alsoIn.insert(path, static_cast<int>(users - 1));
        } else if (users == 1) {
            Usage::PerInstance& per = out.instances[*it->users.constBegin()];
            per.own += entry.size;
            per.ownFiles++;
        } else if (entry.id.links > 1) {
            out.heldEntries++;
            if (it != byKey.constEnd() && it->goodSetNames > 0)
                out.heldByBackups += entry.size;
            else
                out.heldElsewhere += entry.size;
        } else {
            out.unusedEntries++;
            out.unusedBytes += entry.size;
        }
    }
    for (auto it = partners.constBegin(); it != partners.constEnd(); ++it)
        out.instances[it.key()].partners = static_cast<int>(it->size());
    return out;
}

DeleteCost deleteCost(const Instance& instance, const QList<Instance>& others, const std::atomic_bool* stop)
{
    Background background(true);
    DeleteCost out;
    struct Inside {
        int names = 0;
        quint32 links = 1;
        qint64 size = 0;
    };
    QHash<FileKey, Inside> linked;
    QDirIterator it(instance.root, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (stopped(stop))
            return out;
        const QString path = it.next();
        const qint64 size = it.fileInfo().size();
        if (ContentCache::isContentName(it.fileName())) {
            if (const auto id = StoreFiles::identity(path); id && id->links > 1) {
                Inside& inside = linked[id->key];
                inside.names++;
                inside.links = id->links;
                inside.size = size;
                continue;
            }
        }
        out.frees += size;
    }
    QSet<FileKey> stored;
    for (const Entry& entry : listEntries(stop))
        stored.insert(entry.id.key);
    QSet<FileKey> staying;
    for (auto at = linked.constBegin(); at != linked.constEnd(); ++at) {
        const qint64 elsewhere = static_cast<qint64>(at->links) - at->names;
        // Only the store's own name would be left, and the sweep takes that.
        if (elsewhere <= 0 || (elsewhere == 1 && stored.contains(at.key()))) {
            out.frees += at->size;
        } else {
            out.sharedBytes += at->size;
            out.sharedFiles++;
            staying.insert(at.key());
        }
    }
    QSet<QString> partners;
    for (const Instance& other : others) {
        if (other.id == instance.id)
            continue;
        for (const QString& path : contentFiles(other.root)) {
            if (stopped(stop))
                return out;
            const auto id = StoreFiles::identity(path);
            if (id && staying.contains(id->key)) {
                partners.insert(other.id);
                break;
            }
        }
    }
    out.otherInstances = static_cast<int>(partners.size());
    return out;
}

// ---- Checking

Check check(const QList<Instance>& instances, const std::atomic_bool* stop, const std::function<void(int, int)>& progress,
            const std::function<bool(const QString& sha1, const QStringList& names, const QString& into)>& fetch, const QString& keepIn,
            const QSet<QString>& only)
{
    Background background(true);
    Check out;
    const QList<Entry> entries = listEntries(stop);
    QHash<FileKey, QString> damagedKeys;  // key -> sha1 it should have
    QHash<QString, Entry> damagedEntries;  // sha1 -> what was read
    int done = 0;
    for (const Entry& entry : entries) {
        if (stopped(stop)) {
            out.stopped = true;
            return out;
        }
        if (progress)
            progress(done++, static_cast<int>(entries.size()));
        if (!only.isEmpty() && !only.contains(entry.hash.toLower()))
            continue;
        out.entries++;
        out.bytes += entry.size;
        const QString computed = Hashing::hash(entry.path, Hashing::algorithmFromString(entry.kind));
        if (computed.compare(entry.hash, Qt::CaseInsensitive) == 0)
            continue;
        if (entry.kind != QLatin1String("sha1"))
            continue;  // an old entry under another hash: never handed out, and the sweep takes it
        // Written into while it was read: somebody is still at it, and what was read says nothing. The next pass sees it.
        if (!entry.still())
            continue;
        out.damaged.append(entry.hash.toLower());
        damagedKeys.insert(entry.id.key, entry.hash.toLower());
        damagedEntries.insert(entry.hash.toLower(), entry);
    }
    if (progress)
        progress(done, static_cast<int>(entries.size()));
    if (damagedKeys.isEmpty())
        return out;

    // Where the damaged copies are named in instances: each of those is bad too.
    QHash<QString, QSet<QString>> users;
    for (const Instance& instance : instances) {
        for (const QString& path : contentFiles(instance.root)) {
            const auto id = StoreFiles::identity(path);
            if (!id || !damagedKeys.contains(id->key))
                continue;
            const QString sha1 = damagedKeys.value(id->key);
            out.where[sha1].append(path);
            users[sha1].insert(instance.id);
        }
    }

    for (const QString& sha1 : std::as_const(out.damaged)) {
        if (stopped(stop))
            break;
        const Entry entry = damagedEntries.value(sha1);
        const QString entryPath = entry.path;
        const QStringList names = out.where.value(sha1);
        // Bytes that go bad by themselves leave the date alone and no longer make a whole archive. With a new date, or
        // still an archive, somebody changed the file.
        const bool changed = !names.isEmpty() && (only.contains(sha1) || wholeArchive(entryPath));
        if (changed && users.value(sha1).size() == 1) {
            // Nobody else has it: it stays exactly as it is and stops being the store's.
            QMutexLocker locker(&StoreFiles::lock());
            if (entry.still() && QFile::remove(entryPath)) {
                StoreGuard::settle(names.first(), 1);
                out.released.append(QFileInfo(names.first()).fileName());
            } else {
                out.lost.append(sha1);
            }
            continue;
        }
        const QString fresh = entryPath + QStringLiteral(".fresh");
        QFile::remove(fresh);
        const bool fetched = fetch && fetch(sha1, out.where.value(sha1), fresh) && StoreFiles::sha1Of(fresh) == sha1;
        if (!fetched) {
            QFile::remove(fresh);
            out.lost.append(sha1);
            continue;
        }
        if (!names.isEmpty()) {
            // What is in a player's folder comes before what was downloaded, whatever is thought to have happened to it:
            // without a copy of it nothing is replaced.
            const QString name = QFileInfo(names.first()).fileName();
            const QString kept = keepIn.isEmpty() ? QString() : keepCopy(entryPath, keepIn, name);
            if (kept.isEmpty()) {
                QFile::remove(fresh);
                out.lost.append(sha1);
                continue;
            }
            (changed ? out.kept : out.spoilt).append({ name, kept });
        }
        QMutexLocker locker(&StoreFiles::lock());
        // The download took its time. Whoever wrote into the file meanwhile is not done with it.
        if (!entry.still()) {
            QFile::remove(fresh);
            out.busy.append(sha1);
            continue;
        }
        // The good bytes take the entry's name, then every instance name of the bad copy moves over.
        if (!StoreFiles::replace(fresh, entryPath)) {
            QFile::remove(fresh);
            out.lost.append(sha1);
            continue;
        }
        bool all = true;
        for (const QString& path : names) {
            // Deleted since, or another file by now: then it is not this one any more.
            const auto id = StoreFiles::identity(path);
            if (!id || !(id->key == entry.id.key))
                continue;
            bool copied = false;
            if (StoreFiles::placeLinked(entryPath, path, true, &copied) != StoreFiles::Link::Made && !copied)
                all = false;
        }
        (all ? out.repaired : out.lost).append(sha1);
    }
    return out;
}

}  // namespace StoreTakeIn
