// SPDX-License-Identifier: GPL-3.0-only
#include "Staging.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMutex>
#include <QObject>
#include <QStorageInfo>
#include <QThread>
#include <QUuid>

#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

#include "FileSystem.h"
#include "SafeNames.h"

namespace MMCZip {

namespace {

const QString kPrefix = QStringLiteral(".portal-unpack-");
const QDir::Filters kEverything = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

// Making a work folder and looking for left ones happen one at a time, or a new one that is not locked yet looks left.
QMutex& lookingLock()
{
    static QMutex mutex;
    return mutex;
}

QString freshIn(const QString& root)
{
    return root + QStringLiteral("/new");
}

QString oldIn(const QString& root)
{
    return root + QStringLiteral("/old");
}

QString planIn(const QString& root)
{
    return root + QStringLiteral("/plan.json");
}

QString lockIn(const QString& root)
{
    return root + QStringLiteral("/lock");
}

bool isLink(const QFileInfo& info)
{
    return info.isSymbolicLink() || info.isJunction();
}

// Qt answers for what a link or a shortcut (.lnk) leads to, not for itself.
bool isFolder(const QFileInfo& info)
{
    return info.isDir() && !isLink(info) && !info.isShortcut();
}

std::filesystem::path native(const QString& path)
{
    return std::filesystem::path(path.toStdU16String());
}

// A link that leads nowhere is there as well. So is what cannot be looked at: nothing is put on top of it.
bool isThere(const QString& path)
{
    const QFileInfo info(path);
    if (info.exists() || isLink(info))
        return true;
    std::error_code error;
    return std::filesystem::symlink_status(native(path), error).type() != std::filesystem::file_type::not_found;
}

bool isEmptyFolder(const QString& path)
{
    return isFolder(QFileInfo(path)) && QDir(path).entryList(kEverything).isEmpty();
}

// Never through a link: what it leads to is somebody else's.
bool removeTree(const QString& path)
{
    const QFileInfo info(path);
    if (isLink(info))
        return QFile::remove(path) || QDir().rmdir(path);
    if (!isThere(path))
        return true;
    if (!isFolder(info)) {
        if (QFile::remove(path))
            return true;
        QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::WriteOwner | QFileDevice::WriteUser);
        return QFile::remove(path);
    }
    bool ok = true;
    for (const QFileInfo& entry : QDir(path).entryInfoList(kEverything))
        ok = removeTree(entry.absoluteFilePath()) && ok;
    return QDir().rmdir(path) && ok;
}

// Nothing is ever replaced by this: the place has to be free.
bool moveTo(const QString& from, const QString& to)
{
    // A virus scanner looks into files that have just been written, and they cannot be moved meanwhile.
    for (int attempt = 0; attempt < 6; attempt++) {
        if (isThere(to))
            return false;
        // Qt looks at what a link or a shortcut leads to, which may not be there
        const QFileInfo info(from);
        if (isLink(info) || info.isShortcut()) {
            std::error_code error;
            std::filesystem::rename(native(from), native(to), error);
            if (!error)
                return true;
        } else if (QDir().rename(from, to)) {
            return true;
        }
        QThread::msleep(50u << attempt);
    }
    return false;
}

// The files and links in a folder, and with `folders` the folders in it, by their paths within it.
QStringList within(const QString& folder, bool folders = false)
{
    QStringList found;
    const QDir top(folder);
    QStringList pending{ folder };
    while (!pending.isEmpty()) {
        for (const QFileInfo& entry : QDir(pending.takeLast()).entryInfoList(kEverything)) {
            const bool inside = isFolder(entry);
            if (inside)
                pending.append(entry.absoluteFilePath());
            if (inside == folders)
                found.append(top.relativeFilePath(entry.absoluteFilePath()));
        }
    }
    found.sort();
    return found;
}

// What goes where. It lies on the disk where somebody's zip could have put one as well, so it only ever names things
// in the folder it lies in.
struct Plan {
    // A whole folder in the place of another: `from` in new/ becomes `name`. Without it, `files` go into the folder `name`.
    QString from;
    QString name;  // empty for files: the folder the work folder is in
    QStringList files;

    bool save(const QString& root) const
    {
        const QJsonObject json{ { "format", 1 }, { "from", from }, { "name", name }, { "files", QJsonArray::fromStringList(files) } };
        const auto written = FS::write(planIn(root), QJsonDocument(json).toJson(QJsonDocument::Compact));
        if (!written)
            qWarning() << "Could not write the plan in" << root << written.error();
        return written.has_value();
    }

    static std::optional<Plan> load(const QString& root)
    {
        QFile file(planIn(root));
        if (!file.open(QIODevice::ReadOnly))
            return std::nullopt;
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        if (json.value("format").toInt() != 1)
            return std::nullopt;
        Plan plan{ json.value("from").toString(), json.value("name").toString(), {} };
        for (const QJsonValue& value : json.value("files").toArray())
            plan.files.append(value.toString());
        if (!plan.name.isEmpty() && !SafeNames::isPlain(plan.name))
            return std::nullopt;
        if (!plan.from.isEmpty() && (plan.name.isEmpty() || !SafeNames::isPlain(plan.from)))
            return std::nullopt;
        for (const QString& path : std::as_const(plan.files)) {
            if (!SafeNames::isPlainPath(path))
                return std::nullopt;
        }
        return plan;
    }
};

QString at(const QString& folder, const QString& path)
{
    return path.isEmpty() ? folder : folder + QLatin1Char('/') + path;
}

// Sets aside what is in the way and moves the new one in. False with everything as it was, or, when `stuck` is set, with
// the old one still in old/.
bool putIn(const QString& from, const QString& to, const QString& aside, bool* stuck)
{
    const bool there = isThere(to);
    if (there && (!QDir().mkpath(QFileInfo(aside).absolutePath()) || !moveTo(to, aside)))
        return false;
    if (moveTo(from, to))
        return true;
    if (there && !moveTo(aside, to))
        *stuck = true;
    return false;
}

// True when nothing is left in the work folder that is needed.
bool finish(const QString& root, const Plan& plan)
{
    const QString folder = QFileInfo(root).absolutePath();
    if (!plan.from.isEmpty()) {
        const QString place = at(folder, plan.name);
        const QString old = at(oldIn(root), plan.name);
        const QString fresh = at(freshIn(root), plan.from);
        // Nothing was moved yet, or everything was.
        if (!isThere(old))
            return true;
        if (isThere(place)) {
            if (!isThere(fresh))
                return true;
            // Something else has the name by now. What was there before goes beside it, where the person sees it.
            for (int i = 2; i < 100; i++) {
                const QString beside = QStringLiteral("%1 (%2)").arg(place).arg(i);
                if (!isThere(beside))
                    return moveTo(old, beside);
            }
            return false;
        }
        return (isThere(fresh) && moveTo(fresh, place)) || moveTo(old, place);
    }

    const QString target = at(folder, plan.name);
    const QDateTime planned = QFileInfo(planIn(root)).lastModified();
    QStringList left;
    bool begun = isThere(oldIn(root));
    for (const QString& path : plan.files) {
        if (isThere(at(freshIn(root), path)))
            left.append(path);
        else
            begun = true;
    }
    if (!begun)
        return true;
    for (const QString& path : std::as_const(left)) {
        const QString to = at(target, path);
        const QString aside = at(oldIn(root), path);
        bool stuck = false;
        // The person has worked on this one since; theirs stays.
        if (isThere(to) && !isThere(aside) && QFileInfo(to).lastModified() > planned)
            continue;
        // One that was set aside already is not set aside again.
        if ((isThere(to) && isThere(aside)) || !QDir().mkpath(QFileInfo(to).absolutePath()) || !putIn(at(freshIn(root), path), to, aside, &stuck))
            return false;
    }
    return true;
}

std::unexpected<QString> inUse(const QString& path)
{
    return std::unexpected{ QObject::tr("%1 could not be replaced, so everything was left as it was. Another program may have it open: close the game "
                                        "and whatever else uses it, then try again.")
                                .arg(QFileInfo(path).fileName()) };
}

std::unexpected<QString> keptIn(const QString& path)
{
    return std::unexpected{ QObject::tr("Something kept files from being moved halfway. Nothing is lost: what was there before is in %1. Portal "
                                        "puts it right the next time it looks at this folder.")
                                .arg(QDir::toNativeSeparators(path)) };
}

}  // namespace

Staging::Staging(const QString& folder)
{
    if (folder.isEmpty() || !QDir().mkpath(folder))
        return;
    settle(folder);

    const QString real = QFileInfo(folder).canonicalFilePath();
    m_folder = real.isEmpty() ? QFileInfo(folder).absoluteFilePath() : real;
    const QMutexLocker looking(&lookingLock());
    for (int tries = 0; tries < 20 && m_root.isEmpty(); tries++) {
        const QString root = QDir(m_folder).filePath(kPrefix + QUuid::createUuid().toString(QUuid::Id128).left(6));
        if (QDir().mkdir(root))
            m_root = root;
    }
    if (m_root.isEmpty())
        return;
    m_lock = std::make_unique<QLockFile>(lockIn(m_root));
    // held for as long as this program runs, however long unpacking takes
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0) || !QDir().mkdir(freshIn(m_root))) {
        m_lock.reset();
        removeTree(m_root);
        m_root.clear();
    }
}

Staging::~Staging()
{
    if (m_root.isEmpty())
        return;
    // The plan goes first: without it, what is left of this folder is only ever cleared away.
    if (!m_keep)
        QFile::remove(planIn(m_root));
    if (m_lock)
        m_lock->unlock();
    if (!m_keep && !removeTree(m_root))
        qWarning() << "Could not take away all of" << m_root << "- it goes the next time";
}

QString Staging::noFolder()
{
    return QObject::tr("Portal could not make a folder to unpack into, so nothing was changed. Look whether the disk is full, or whether you may "
                       "write there.");
}

QString Staging::fresh() const
{
    return freshIn(m_root);
}

QString Staging::folderFor(const QString& wanted) const
{
    const QStringList folders = QDir(fresh()).entryList(QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    if (folders.contains(wanted))
        return wanted;
    return folders.size() == 1 ? folders.first() : QString();
}

QString Staging::folderOf(const QString& target)
{
    const QFileInfo info(target);
    const QString real = info.exists() ? info.canonicalFilePath() : QString();
    const QFileInfo place(real.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : real);
    // The top of a disk has nothing beside it, and neither has a folder that is another disk.
    if (place.isRoot() || (!real.isEmpty() && QStorageInfo(real).rootPath() != QStorageInfo(place.absolutePath()).rootPath()))
        return place.absoluteFilePath();
    return place.absolutePath();
}

Result<QStringList> Staging::moveInto(const QString& target)
{
    const QString place = QFileInfo::exists(target) ? QFileInfo(target).canonicalFilePath() : QDir::cleanPath(QFileInfo(target).absoluteFilePath());
    Plan plan;
    if (!SafeNames::sameFolder(place, m_folder)) {
        // The plan only knows names in this folder, see folderOf().
        if (!SafeNames::sameFolder(QFileInfo(place).absolutePath(), m_folder))
            return std::unexpected{ noFolder() };
        plan.name = QFileInfo(place).fileName();
    }
    plan.files = within(fresh());

    // Nothing of anybody's in there: the folder goes in as it is, in one step.
    if (!plan.name.isEmpty() && (!isThere(place) || isEmptyFolder(place))) {
        const bool stood = isThere(place);
        if ((!stood || QDir().rmdir(place)) && moveTo(fresh(), place))
            return plan.files;
        if (stood || isThere(place))
            QDir().mkpath(place);
    }

    // Looked at before anything is moved: a folder where a file should go, or the other way round, never works.
    const QStringList folders = within(fresh(), true);
    for (const QString& path : folders) {
        if (isThere(at(place, path)) && !QFileInfo(at(place, path)).isDir())
            return inUse(at(place, path));
    }
    for (const QString& path : std::as_const(plan.files)) {
        if (isFolder(QFileInfo(at(place, path))))
            return inUse(at(place, path));
    }
    if (!plan.save(m_root))
        return std::unexpected{ noFolder() };

    // Out again in the opposite order.
    QStringList madeFolders;
    QStringList movedIn;
    auto back = [&] {
        bool ok = true;
        for (auto path = movedIn.crbegin(); path != movedIn.crend(); ++path) {
            const QString old = at(oldIn(m_root), *path);
            // the new one goes back to where it was, so nothing is deleted before the old one is in place
            ok = moveTo(at(place, *path), at(fresh(), *path)) && (!isThere(old) || moveTo(old, at(place, *path))) && ok;
        }
        for (auto path = madeFolders.crbegin(); path != madeFolders.crend(); ++path)
            QDir().rmdir(*path);
        return ok;
    };
    auto failed = [&](const QString& path, bool stuck) -> std::unexpected<QString> {
        if (back() && !stuck)
            return inUse(path);
        m_keep = true;
        return keptIn(oldIn(m_root));
    };

    if (!isThere(place)) {
        if (!QDir().mkpath(place))
            return std::unexpected{ noFolder() };
        madeFolders.append(place);
    }
    for (const QString& path : folders) {
        const QString folder = at(place, path);
        if (QFileInfo(folder).isDir())
            continue;
        if (!QDir().mkdir(folder))
            return failed(folder, false);
        madeFolders.append(folder);
    }
    for (const QString& path : std::as_const(plan.files)) {
        bool stuck = false;
        if (!putIn(at(fresh(), path), at(place, path), at(oldIn(m_root), path), &stuck))
            return failed(at(place, path), stuck);
        movedIn.append(path);
    }
    return plan.files;
}

Result<> Staging::swapFolder(const QString& from, const QString& name)
{
    const QString place = at(m_folder, name);
    if (!SafeNames::isPlain(name) || !SafeNames::isPlain(from) || !QFileInfo(at(fresh(), from)).isDir())
        return std::unexpected{ noFolder() };
    const Plan plan{ from, name, {} };
    if (!plan.save(m_root))
        return std::unexpected{ noFolder() };
    bool stuck = false;
    if (putIn(at(fresh(), from), place, at(oldIn(m_root), name), &stuck))
        return {};
    if (!stuck)
        return inUse(place);
    m_keep = true;
    return keptIn(oldIn(m_root));
}

bool Staging::hasLeftovers(const QString& folder)
{
    return !QDir(folder).entryList({ kPrefix + QLatin1Char('*') }, QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty();
}

void Staging::settle(const QString& folder)
{
    const QFileInfoList left =
        QDir(folder).entryInfoList({ kPrefix + QLatin1Char('*') }, QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    if (left.isEmpty())
        return;
    const QMutexLocker looking(&lookingLock());
    for (const QFileInfo& entry : left) {
        const QString root = entry.absoluteFilePath();
        if (isLink(entry) || !entry.exists())
            continue;
        // Another Portal may be making it this very moment.
        if (!QFileInfo::exists(lockIn(root)) && entry.lastModified().secsTo(QDateTime::currentDateTime()) < 60)
            continue;
        QLockFile lock(lockIn(root));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0))
            continue;
        const std::optional<Plan> plan = Plan::load(root);
        // A plan that cannot be read says nothing about what is in old/, which may be the only copy.
        const bool done = plan ? finish(root, *plan) : !(QFileInfo::exists(planIn(root)) && isThere(oldIn(root)));
        if (done)
            QFile::remove(planIn(root));
        else
            qWarning() << "Work that was cut off could not be finished yet, it stays in" << root;
        lock.unlock();
        if (done)
            removeTree(root);
    }
}

}  // namespace MMCZip
