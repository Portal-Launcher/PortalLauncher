// SPDX-License-Identifier: GPL-3.0-only
#include "FolderSwap.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QScopeGuard>
#include <QSet>
#include <QThread>

#include <algorithm>

#include "FileSystem.h"
#include "KeptFile.h"
#include "store/StoreFiles.h"

#ifdef Q_OS_WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#include <cerrno>
#include <cstring>
#endif

namespace FolderSwap {

const char* const Folder = ".portal-swap";

namespace {

// How long one swap waits, all files together, for programs that have a file open for a moment.
constexpr qint64 Patience = 8000;

QString own(const QString& live, const char* name)
{
    return QDir(live).filePath(QLatin1String(Folder) + QLatin1Char('/') + QLatin1String(name));
}

QString keptAt(const QString& live, const QString& path)
{
    return own(live, "kept") + QLatin1Char('/') + path;
}

bool there(const QString& path)
{
    // A link that leads nowhere is there too.
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

// A path in a journal is only followed when it stays inside the folder.
bool staysInside(const QString& path)
{
    if (path.isEmpty() || QDir::isAbsolutePath(path) || path.contains(QLatin1Char(':')) || path.contains(QLatin1Char('\\')))
        return false;
    for (const QString& part : path.split(QLatin1Char('/'))) {
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..") || part.compare(QLatin1String(Folder), Qt::CaseInsensitive) == 0)
            return false;
    }
    return true;
}

#ifdef Q_OS_WIN32
std::wstring native(const QString& path)
{
    return FS::pathForSystem(path).toStdWString();
}

QString lastError()
{
    return qt_error_string(int(GetLastError()));
}
#endif

}  // namespace

bool flushToDisk(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite))
        return false;
#ifdef Q_OS_WIN32
    return FlushFileBuffers(HANDLE(_get_osfhandle(file.handle()))) != 0;
#else
    return ::fsync(file.handle()) == 0;
#endif
}

namespace {

bool copyFile(const QString& from, const QString& to, QString* why)
{
    // Somewhere aside first, so the name never stands for half a file.
    const QString part = to + QStringLiteral(".portal-part");
    QFile::remove(part);
    QFile source(from);
    if (!source.copy(part)) {
        *why = source.errorString();
        return false;
    }
    QFile::setPermissions(part, QFile::permissions(part) | QFile::WriteOwner | QFile::WriteUser);
    QFile copy(part);
    if (copy.open(QIODevice::ReadWrite))
        copy.setFileTime(QFileInfo(from).lastModified(), QFileDevice::FileModificationTime);
    copy.close();
    if (!flushToDisk(part) || !QFile::rename(part, to)) {
        *why = QCoreApplication::translate("FolderSwap", "The copy could not be finished.");
        QFile::remove(part);
        return false;
    }
    return true;
}

// One rename, never over something that is there. Another drive (a folder of the instance can be a link) gets a copy.
bool moveFile(const QString& from, const QString& to, QString* why)
{
    if (!QDir().mkpath(QFileInfo(to).absolutePath())) {
        *why = QCoreApplication::translate("FolderSwap", "The folder for it could not be made.");
        return false;
    }
#ifdef Q_OS_WIN32
    if (MoveFileExW(native(from).c_str(), native(to).c_str(), 0))
        return true;
    if (GetLastError() != ERROR_NOT_SAME_DEVICE) {
        *why = lastError();
        return false;
    }
#else
    if (there(to)) {
        *why = QString::fromLocal8Bit(strerror(EEXIST));
        return false;
    }
    if (::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0)
        return true;
    if (errno != EXDEV) {
        *why = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
#endif
    if (!copyFile(from, to, why))
        return false;
    QFile old(from);
    if (old.remove())
        return true;
    *why = old.errorString();
    QFile::remove(to);
    return false;
}

// A second name for the new file: no room, no time, and a mod in the shared store stays shared.
bool placeFile(const QString& from, const QString& to, QString* why)
{
    if (!QDir().mkpath(QFileInfo(to).absolutePath())) {
        *why = QCoreApplication::translate("FolderSwap", "The folder for it could not be made.");
        return false;
    }
#ifdef Q_OS_WIN32
    if (CreateHardLinkW(native(to).c_str(), native(from).c_str(), nullptr))
        return true;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        *why = lastError();
        return false;
    }
#else
    if (::link(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0)
        return true;
    if (errno == EEXIST) {
        *why = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
#endif
    return copyFile(from, to, why);
}

bool removeFile(const QString& path, QString* why)
{
    QFile file(path);
    if (file.remove() || !there(path))
        return true;
    file.setPermissions(file.permissions() | QFile::WriteOwner | QFile::WriteUser);
    if (file.remove() || !there(path))
        return true;
    *why = file.errorString();
    return false;
}

// A virus scanner, the search index or a program that is just closing lets go after a moment.
class Patiently {
   public:
    explicit Patiently(qint64 patience) : m_patience(patience) {}

    template <typename Step>
    bool operator()(Step step)
    {
        if (step())
            return true;
        while (m_waited < m_patience) {
            QThread::msleep(100);
            m_waited += 100;
            if (step())
                return true;
        }
        return false;
    }

   private:
    qint64 m_patience;
    qint64 m_waited = 0;
};

struct Incoming {
    QString path;
    qint64 size = 0;
    qint64 time = 0;
    bool fresh = false;  // there was no file of this name before
};

struct Journal {
    QList<Incoming> put;
    QStringList gone;
    QStringList folders;  // made for the new files, outermost first
    QJsonObject after;
};

QByteArray toJson(const Journal& journal)
{
    QJsonArray put;
    for (const Incoming& file : journal.put)
        put.append(QJsonArray{ file.path, file.size, file.time, file.fresh });
    return QJsonDocument(QJsonObject{ { QStringLiteral("formatVersion"), 1 },
                                      { QStringLiteral("put"), put },
                                      { QStringLiteral("gone"), QJsonArray::fromStringList(journal.gone) },
                                      { QStringLiteral("folders"), QJsonArray::fromStringList(journal.folders) },
                                      { QStringLiteral("after"), journal.after } })
        .toJson(QJsonDocument::Compact);
}

bool fromJson(const QByteArray& data, Journal* journal)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    for (const QJsonValue& value : root.value(QLatin1String("put")).toArray()) {
        const QJsonArray file = value.toArray();
        const QString path = file.at(0).toString();
        if (staysInside(path))
            journal->put.append({ path, file.at(1).toInteger(), file.at(2).toInteger(), file.at(3).toBool() });
    }
    for (const QJsonValue& value : root.value(QLatin1String("gone")).toArray()) {
        if (staysInside(value.toString()))
            journal->gone.append(value.toString());
    }
    for (const QJsonValue& value : root.value(QLatin1String("folders")).toArray()) {
        if (staysInside(value.toString()))
            journal->folders.append(value.toString());
    }
    journal->after = root.value(QLatin1String("after")).toObject();
    return true;
}

// Every file under a folder, relative to it.
QStringList filesUnder(const QString& folder)
{
    QStringList files;
    const QDir base(folder);
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        files.append(base.relativeFilePath(it.next()));
    return files;
}

qint64 stamp(const QFileInfo& info)
{
    return info.lastModified().toMSecsSinceEpoch();
}

QString heldBack(const QString& path, const QString& why)
{
    return QCoreApplication::translate("FolderSwap", "%1 could not be moved: %2").arg(QDir::toNativeSeparators(path), why);
}

// Gives the old files their places again. What is still in kept/ was not put back yet, so it can start over anywhere.
QString putBack(const QString& live, const Journal& journal, qint64 patience)
{
    const QDir root(live);
    Patiently patiently(patience);
    QString why;
    QString problem;

    // The new file at `path` goes. One that was changed since is somebody's work, and is kept beside it.
    const auto clear = [&](const QString& path, const Incoming* known) {
        const QString at = root.filePath(path);
        const QFileInfo info(at);
        if (!there(at))
            return true;
        const bool ours = known && info.size() == known->size && qAbs(stamp(info) - known->time) < 2000;
        if (ours)
            return patiently([&] { return removeFile(at, &why); });
        QString aside = at + QStringLiteral(".changed");
        for (int i = 2; there(aside); i++)
            aside = at + QStringLiteral(".changed%1").arg(i);
        return patiently([&] { return moveFile(at, aside, &why); });
    };

    QHash<QString, const Incoming*> known;
    for (const Incoming& file : journal.put)
        known.insert(file.path, &file);

    // By what is in kept/, not by what the journal says should be: that is what there is to put back.
    QSet<QString> restored;
    for (const QString& path : filesUnder(own(live, "kept"))) {
        if (path.endsWith(QLatin1String(".portal-part")))
            continue;
        const QString old = keptAt(live, path);
        // Between two drives a move is a copy and a delete, and the PC can go off between them: then it is here and there,
        // and nobody has changed anything.
        if (StoreFiles::sameBytes(old, root.filePath(path))) {
            if (!patiently([&] { return removeFile(old, &why); }))
                problem = heldBack(path, why);
            restored.insert(path);
            continue;
        }
        if (!clear(path, known.value(path)) || !patiently([&] { return moveFile(old, root.filePath(path), &why); }))
            problem = heldBack(path, why);
        restored.insert(path);
    }
    for (const Incoming& file : journal.put) {
        if (file.fresh && !restored.contains(file.path) && !clear(file.path, &file))
            problem = heldBack(file.path, why);
    }
    if (!problem.isEmpty())
        return problem;
    for (auto it = journal.folders.crbegin(); it != journal.folders.crend(); ++it)
        root.rmdir(*it);  // only when it is empty
    return {};
}

// From here on there is nothing to put back, whatever is still lying around.
bool closeJournal(const QString& live)
{
    const QString undone = own(live, "undone.json");
    QFile::remove(undone);
    return FS::replaceFile(own(live, "swap.json"), undone).has_value();
}

QMutex s_lock;
// Every folder somebody is at work on, and what is said about it.
QHash<QString, QString>& swaps()
{
    static QHash<QString, QString> folders;
    return folders;
}

QHash<QString, int>& readers()
{
    static QHash<QString, int> folders;
    return folders;
}

QString key(const QString& live)
{
    const QString path = QDir::cleanPath(QFileInfo(live).absoluteFilePath());
#ifdef Q_OS_WIN32
    return path.toLower();
#else
    return path;
#endif
}

QString putBackFrom(const QString& live, bool* moved)
{
    KeptFile::State state = KeptFile::State::NotRead;
    const auto data = KeptFile::bytesOf(own(live, "swap.json"), &state);
    if (!data)
        return heldBack(QStringLiteral("%1/swap.json").arg(QLatin1String(Folder)), QCoreApplication::translate("FolderSwap", "Another program has it open."));
    // Even without the list the old files are known: they are in kept/.
    Journal journal;
    if (!fromJson(*data, &journal))
        qWarning() << "The journal of an interrupted update in" << live << "is damaged. The old files are put back without it.";
    if (moved)
        *moved = true;
    if (const QString why = putBack(live, journal, QThread::isMainThread() ? 250 : 3000); !why.isEmpty())
        return why;
    if (!closeJournal(live))
        return heldBack(QStringLiteral("%1/swap.json").arg(QLatin1String(Folder)), QCoreApplication::translate("FolderSwap", "Another program has it open."));
    qInfo() << "Put the files of" << live << "back as they were before an update that did not finish.";
    QDir(QDir(live).filePath(QLatin1String(Folder))).removeRecursively();
    return {};
}

}  // namespace

bool underWay(const QString& live)
{
    QMutexLocker lock(&s_lock);
    return swaps().contains(key(live));
}

bool claim(const QString& live, const QString& why)
{
    QMutexLocker lock(&s_lock);
    if (swaps().contains(key(live)))
        return false;
    swaps().insert(key(live), why.isEmpty() ? QCoreApplication::translate("FolderSwap", "It is being updated right now. That takes a moment.") : why);
    return true;
}

void release(const QString& live)
{
    QMutexLocker lock(&s_lock);
    swaps().remove(key(live));
}

Reading::Reading(const QString& live) : m_key(key(live))
{
    QMutexLocker lock(&s_lock);
    readers()[m_key]++;
}

Reading::~Reading()
{
    QMutexLocker lock(&s_lock);
    if (--readers()[m_key] <= 0)
        readers().remove(m_key);
}

bool beingRead(const QString& live)
{
    QMutexLocker lock(&s_lock);
    return readers().contains(key(live));
}

QString settle(const QString& live, bool* moved)
{
    if (const QString why = claimedBy(live); !why.isEmpty())
        return why;
    const QString folder = QDir(live).filePath(QLatin1String(Folder));
    if (!QFileInfo::exists(folder))
        return {};
    // Two of these at once, or an update that starts meanwhile, would each move the other's files.
    if (!claim(live))
        return claimedBy(live);
    const auto freed = qScopeGuard([&live] { release(live); });
    if (QFileInfo::exists(own(live, "swap.json"))) {
        const QString why = putBackFrom(live, moved);
        if (why.isEmpty())
            return {};
        return QCoreApplication::translate("FolderSwap",
                                           "An update of it was interrupted, and its old files could not all be put back. %1 Close whatever has the "
                                           "file open, then try again.")
            .arg(why);
    }
    if (QFileInfo::exists(own(live, "done.json")))
        return {};  // whole; after() and finish() are for whoever has its settings
    QDir(folder).removeRecursively();
    return {};
}

bool unfinished(const QString& live)
{
    return QFileInfo::exists(own(live, "swap.json"));
}

QString claimedBy(const QString& live)
{
    QMutexLocker lock(&s_lock);
    return swaps().value(key(live));
}

std::optional<QJsonObject> after(const QString& live)
{
    // A swap.json wins: then the last word is that it has to be put back.
    if (!QFileInfo::exists(own(live, "done.json")) || QFileInfo::exists(own(live, "swap.json")))
        return {};
    KeptFile::State state = KeptFile::State::NotRead;
    const auto data = KeptFile::bytesOf(own(live, "done.json"), &state);
    if (!data)
        return {};
    Journal journal;
    if (!fromJson(*data, &journal))
        qWarning() << "What an update of" << live << "still had to say is damaged. Its files are in place.";
    return journal.after;
}

void finish(const QString& live)
{
    QFile::remove(own(live, "done.json"));
    QDir(QDir(live).filePath(QLatin1String(Folder))).removeRecursively();
}

QString swap(const Plan& plan)
{
    const QDir root(plan.live);
    const QDir from(plan.staged);
    const QString folder = root.filePath(QLatin1String(Folder));
    const QString busy = QCoreApplication::translate("FolderSwap", "An earlier update of it is not finished yet.");

    // An earlier one first, to its end: two journals would each undo the other's files.
    if (QFileInfo::exists(own(plan.live, "swap.json"))) {
        if (const QString why = putBackFrom(plan.live, nullptr); !why.isEmpty())
            return busy + QLatin1Char(' ') + why;
    }
    if (QFileInfo::exists(own(plan.live, "done.json")))
        return busy;
    if (QFileInfo::exists(folder) && !QDir(folder).removeRecursively())
        return busy;
    if (!QFileInfo::exists(root.filePath(QStringLiteral("instance.cfg"))))
        return QCoreApplication::translate("FolderSwap", "Its folder is not there anymore.");

    // ---- what is going to happen
    Journal journal;
    journal.after = plan.after;
    QSet<QString> folders;
    for (const QString& path : filesUnder(plan.staged)) {
        if (path.startsWith(QLatin1String(Folder) + QLatin1Char('/'), Qt::CaseInsensitive) || (plan.leaveOut && plan.leaveOut(path)))
            continue;
        const QFileInfo source(from.filePath(path));
        const QFileInfo target(root.filePath(path));
        // A folder where a file has to go, or the other way around, is no name to rename.
        if (target.isDir() && !target.isSymLink())
            return QCoreApplication::translate("FolderSwap", "%1 is a folder here, and a file in the new version.").arg(QDir::toNativeSeparators(path));
        for (int slash = path.indexOf(QLatin1Char('/')); slash > 0; slash = path.indexOf(QLatin1Char('/'), slash + 1)) {
            const QString parent = path.left(slash);
            if (folders.contains(parent))
                continue;
            folders.insert(parent);
            const QFileInfo at(root.filePath(parent));
            if (at.exists() && !at.isDir())
                return QCoreApplication::translate("FolderSwap", "%1 is a file here, and a folder in the new version.")
                    .arg(QDir::toNativeSeparators(parent));
            if (!at.exists())
                journal.folders.append(parent);
        }
        journal.put.append({ path, source.size(), stamp(source), !there(target.filePath()) });
    }
    QSet<QString> listed;
    for (const QString& path : plan.gone) {
        const QString clean = QDir::cleanPath(path);
        if (!staysInside(clean)) {
            qWarning() << "Not taking away" << path << "with the old version: it is not in the instance.";
            continue;
        }
        const QFileInfo at(root.filePath(clean));
        if (listed.contains(clean) || !there(at.filePath()) || (at.isDir() && !at.isSymLink()))
            continue;
        listed.insert(clean);
        journal.gone.append(clean);
    }

    int step = 0;
    const int total = int(journal.put.size()) * 2 + int(journal.gone.size()) + 2;
    bool powerCut = false;
    const auto next = [&] {
        if (step == plan.stopBefore)
            powerCut = true;
        step++;
        if (plan.progress && step % 16 == 0)
            plan.progress(step, total);
        return !powerCut;
    };

    if (!QDir().mkpath(folder))
        return QCoreApplication::translate("FolderSwap", "Nothing can be written into its folder.");
#ifdef Q_OS_WIN32
    SetFileAttributesW(native(folder).c_str(), FILE_ATTRIBUTE_HIDDEN);
#endif
    if (!next())
        return QStringLiteral("stopped");
    if (const QString why = KeptFile::save(own(plan.live, "swap.json"), toJson(journal)); !why.isEmpty()) {
        QDir(folder).removeRecursively();
        return why;
    }

    // ---- and now it does
    Patiently patiently(Patience);
    QString why;
    const auto keep = [&](const QString& path) {
        return patiently([&] {
            const QString at = root.filePath(path);
            return !there(at) || moveFile(at, keptAt(plan.live, path), &why);
        });
    };
    QString failed;
    const auto run = [&] {
        for (const QString& path : std::as_const(journal.gone)) {
            if (!next())
                return;
            if (!keep(path)) {
                failed = path;
                return;
            }
        }
        for (const Incoming& file : std::as_const(journal.put)) {
            if (!next())
                return;
            if (!keep(file.path)) {
                failed = file.path;
                return;
            }
        }
        for (const Incoming& file : std::as_const(journal.put)) {
            if (!next())
                return;
            if (!patiently([&] { return placeFile(from.filePath(file.path), root.filePath(file.path), &why); })) {
                failed = file.path;
                return;
            }
        }
    };
    run();
    // This rename is the moment the instance is the new version.
    if (!powerCut && failed.isEmpty() && next()) {
        if (FS::replaceFile(own(plan.live, "swap.json"), own(plan.live, "done.json")))
            return {};
        failed = QStringLiteral("%1/swap.json").arg(QLatin1String(Folder));
        why = QCoreApplication::translate("FolderSwap", "Another program has it open.");
    }
    if (powerCut)
        return QStringLiteral("stopped");

    const QString problem = heldBack(failed, why);
    qWarning() << "The new version could not be put in place:" << problem << "Putting the old one back.";
    if (const QString stuck = putBack(plan.live, journal, Patience); !stuck.isEmpty() || !closeJournal(plan.live)) {
        return problem + QLatin1Char(' ') +
               QCoreApplication::translate("FolderSwap", "Some old files are still set aside; they go back as soon as they can be moved.");
    }
    QDir(folder).removeRecursively();
    return problem;
}

}  // namespace FolderSwap
