// SPDX-License-Identifier: GPL-3.0-only
#include "FolderMove.h"
#include "SystemWords.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <system_error>
#include <utility>

#include "CloudFolders.h"

namespace FolderMove {

namespace {

constexpr qint64 Chunk = 1024 * 1024;
// Left free on the new drive, so the PC can still breathe when the copy is done.
constexpr qint64 Margin = 256LL * 1024 * 1024;
// Some drives only remember even seconds.
constexpr qint64 ClockSlack = 2000;
constexpr int Rounds = 5;

#ifdef Q_OS_LINUX
constexpr Qt::CaseSensitivity PathCase = Qt::CaseSensitive;
#else
constexpr Qt::CaseSensitivity PathCase = Qt::CaseInsensitive;
#endif

std::atomic_bool s_underWay = false;

QString say(const char* text)
{
    return QCoreApplication::translate("FolderMove", text);
}

std::filesystem::path native(const QString& path)
{
#ifdef Q_OS_WIN
    return std::filesystem::path(QDir::toNativeSeparators(path).toStdWString());
#else
    return std::filesystem::path(path.toStdString());
#endif
}

QString shown(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

QString join(const QString& root, const QString& path)
{
    return path.isEmpty() ? root : root + QLatin1Char('/') + path;
}

// The real path of a folder that may not exist yet: that of the nearest one that does, and the rest.
QString settled(const QString& path)
{
    QString probe = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QString rest;
    while (!QFileInfo::exists(probe)) {
        const QFileInfo info(probe);
        if (info.path() == probe)
            return probe + rest;
        rest = QLatin1Char('/') + info.fileName() + rest;
        probe = info.path();
    }
    QString real = QFileInfo(probe).canonicalFilePath();
    if (real.endsWith(QLatin1Char('/')) && !rest.isEmpty())
        real.chop(1);
    return real + rest;
}

bool within(const QString& path, const QString& folder)
{
    return path.compare(folder, PathCase) == 0 || path.startsWith(folder + QLatin1Char('/'), PathCase);
}

bool isLink(const QFileInfo& info)
{
    return info.isSymbolicLink() || info.isJunction();
}

// Something is there under this name, even a link that leads nowhere.
bool present(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() || isLink(info);
}

bool looksCopied(const QString& path, const Entry& entry)
{
    const QFileInfo info(path);
    if (!info.exists() || info.isDir() || info.size() != entry.size)
        return false;
    return entry.modified == 0 || qAbs(info.lastModified().toMSecsSinceEpoch() - entry.modified) <= ClockSlack;
}

// Read-only files cannot be removed or written over on Windows.
void makeWritable(const QString& path)
{
    const QFile::Permissions now = QFile::permissions(path);
    if (!(now & QFile::WriteUser))
        QFile::setPermissions(path, now | QFile::WriteUser | QFile::WriteOwner);
}

bool removeOne(const QString& path)
{
    if (!isLink(QFileInfo(path)))
        makeWritable(path);
    std::error_code error;
    std::filesystem::remove(native(path), error);
    return !error;
}

bool giveName(const QString& from, const QString& to)
{
    // Files that were just written are looked through by a virus scanner, and their folder cannot move meanwhile.
    for (int attempt = 0; attempt < 7; attempt++) {
        if (QDir().rename(from, to))
            return true;
        QThread::msleep(50u << attempt);
    }
    return false;
}

QString journalFile(const QString& notes)
{
    return notes + QStringLiteral("/instance-move.json");
}

QString manifestFile(const QString& notes)
{
    return notes + QStringLiteral("/instance-move.files");
}

bool writeManifest(const QString& notes, const QList<Entry>& entries)
{
    QSaveFile file(manifestFile(notes));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_6_0);
    out << qint32(1) << qint64(entries.size());
    for (const Entry& entry : entries)
        out << entry.path << qint32(entry.kind) << entry.size << entry.modified;
    return out.status() == QDataStream::Ok && file.commit();
}

bool readManifest(const QString& notes, QList<Entry>& entries)
{
    QFile file(manifestFile(notes));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_6_0);
    qint32 version = 0;
    qint64 count = 0;
    in >> version >> count;
    if (version != 1)
        return false;
    for (qint64 i = 0; i < count && in.status() == QDataStream::Ok; i++) {
        Entry entry;
        qint32 kind = 0;
        in >> entry.path >> kind >> entry.size >> entry.modified;
        entry.kind = static_cast<Entry::Kind>(kind);
        entries.append(entry);
    }
    return in.status() == QDataStream::Ok && entries.size() == count;
}

enum class Did {
    Yes,
    No,
    Stopped,
    Gone,  // the original is not there any more; the next look at the folder sees that too
};

// What the steps of one move share.
struct Work {
    QString from;
    QString to;
    QString part;
    Report report;
    QString error;

    bool go(Step step, qint64 done, qint64 total) const { return !report || report(step, done, total); }

    Did copyFile(const Entry& entry, qint64 before, qint64 total)
    {
        const QString source = join(from, entry.path);
        const QString target = join(part, entry.path);
        QFile in(source);
        if (!in.open(QIODevice::ReadOnly)) {
            if (!QFileInfo::exists(source))
                return Did::Gone;
            error = say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be read: %2")).arg(shown(source), in.errorString());
            return Did::No;
        }
        if (present(target) && !removeOne(target)) {
            error = say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be replaced")).arg(shown(target));
            return Did::No;
        }
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly)) {
            error = say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be written: %2")).arg(shown(target), out.errorString());
            return Did::No;
        }
        qint64 done = 0;
        while (true) {
            const QByteArray data = in.read(Chunk);
            if (data.isEmpty())
                break;
            if (out.write(data) != data.size()) {
                error = say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be written: %2")).arg(shown(target), out.errorString());
                return Did::No;
            }
            done += data.size();
            if (!go(Step::Copying, before + qMin(done, entry.size), total))
                return Did::Stopped;
        }
        // A file that only exists in the cloud is fetched as it is read, which fails without a connection.
        if (in.error() != QFileDevice::NoError) {
            error = say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be read: %2")).arg(shown(source), in.errorString());
            return Did::No;
        }
        if (!out.flush()) {
            error = say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be written: %2")).arg(shown(target), out.errorString());
            return Did::No;
        }
        if (entry.modified > 0)
            out.setFileTime(QDateTime::fromMSecsSinceEpoch(entry.modified), QFileDevice::FileModificationTime);
        out.close();
        QFile::setPermissions(target, in.permissions());
        return Did::Yes;
    }

    Did copyLink(const Entry& entry, qint64 before, qint64 total)
    {
        const QString target = join(part, entry.path);
        if (present(target))
            return Did::Yes;
        // One that leads to somewhere in the old folder leads to the same thing in the new one.
        const QString leads = within(entry.target, from) ? to + entry.target.mid(from.size()) : entry.target;
        const QFileInfo there(entry.target);
        std::error_code failed;
        if (there.isDir())
            std::filesystem::create_directory_symlink(native(leads), native(target), failed);
        else
            std::filesystem::create_symlink(native(leads), native(target), failed);
        if (!failed)
            return Did::Yes;
        // Windows only lets some people make links. A file can be there in full instead; a folder elsewhere
        // is somebody's own arrangement.
        if (there.isFile()) {
            Entry whole = entry;
            whole.size = there.size();
            whole.modified = there.lastModified().toMSecsSinceEpoch();
            return copyFile(whole, before, total);
        }
        error = (OnWindows ? say(QT_TRANSLATE_NOOP("FolderMove", "%1 is a link to another folder, and Windows does not let Portal make it again in the new place"))
                           : say(QT_TRANSLATE_NOOP("FolderMove", "%1 is a link to another folder, and it could not be made again in the new place")))
                    .arg(shown(join(from, entry.path)));
        return Did::No;
    }

    // Byte for byte, read side by side.
    Did same(const Entry& entry, qint64 before, qint64 total) const
    {
        QFile a(join(from, entry.path));
        QFile b(join(part, entry.path));
        if (!a.open(QIODevice::ReadOnly))
            return QFileInfo::exists(a.fileName()) ? Did::No : Did::Gone;
        if (!b.open(QIODevice::ReadOnly) || a.size() != b.size())
            return Did::No;
        qint64 done = 0;
        while (true) {
            const QByteArray one = a.read(Chunk);
            const QByteArray two = b.read(Chunk);
            if (one != two || a.error() != QFileDevice::NoError || b.error() != QFileDevice::NoError)
                return Did::No;
            if (one.isEmpty())
                return Did::Yes;
            done += one.size();
            if (!go(Step::Checking, before + qMin(done, entry.size), total))
                return Did::Stopped;
        }
    }
};

Outcome fail(const QString& why)
{
    Outcome out;
    out.error = why;
    return out;
}

Outcome stop()
{
    Outcome out;
    out.stopped = true;
    return out;
}

}  // namespace

Journal journal(const QString& notes)
{
    QFile file(journalFile(notes));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    const QString stage = o.value(QLatin1String("stage")).toString();
    Journal out;
    out.from = o.value(QLatin1String("from")).toString();
    out.to = o.value(QLatin1String("to")).toString();
    if (out.from.isEmpty() || out.to.isEmpty())
        return {};
    if (stage == QLatin1String("copying"))
        out.stage = Journal::Copying;
    else if (stage == QLatin1String("placed"))
        out.stage = Journal::Placed;
    else if (stage == QLatin1String("switched"))
        out.stage = Journal::Switched;
    return out;
}

bool write(const QString& notes, const Journal& journal)
{
    const QString stage = journal.stage == Journal::Copying  ? QStringLiteral("copying")
                          : journal.stage == Journal::Placed ? QStringLiteral("placed")
                                                             : QStringLiteral("switched");
    QDir().mkpath(notes);
    QSaveFile file(journalFile(notes));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QJsonObject o{ { QStringLiteral("stage"), stage }, { QStringLiteral("from"), journal.from }, { QStringLiteral("to"), journal.to } };
    file.write(QJsonDocument(o).toJson());
    return file.commit();
}

void forget(const QString& notes)
{
    QFile::remove(journalFile(notes));
    QFile::remove(manifestFile(notes));
}

QString partOf(const QString& to)
{
    return to + QStringLiteral(".moving");
}

QString whyNot(const QString& from, const QString& to)
{
    if (!QFileInfo(from).isDir())
        return say(QT_TRANSLATE_NOOP("FolderMove", "Portal cannot reach %1 right now.")).arg(shown(from));
    if (to.trimmed().isEmpty())
        return say(QT_TRANSLATE_NOOP("FolderMove", "Pick a place for your instances."));
    const QString old = settled(from);
    const QString place = settled(to);
    if (place.compare(old, PathCase) == 0)
        return say(QT_TRANSLATE_NOOP("FolderMove", "Your instances are there already."));
    if (within(place, old) || within(old, place))
        return say(QT_TRANSLATE_NOOP("FolderMove", "The new folder cannot be inside the old one, or around it."));
    // Java cannot start a game from a path with a "!" in it.
    if (place.contains(QLatin1Char('!')))
        return say(QT_TRANSLATE_NOOP("FolderMove", "Java cannot start games from a path with a \"!\" in it. Pick another folder."));
    if (const QString service = CloudFolders::look(place); !service.isEmpty())
        return say(QT_TRANSLATE_NOOP("FolderMove", "That folder is in %1. Pick one that stays on this PC.")).arg(service);
    const QFileInfo there(place);
    if (there.exists() && (!there.isDir() || !QDir(place).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)))
        return say(QT_TRANSLATE_NOOP("FolderMove", "There are files in that folder already. Pick an empty one."));
    return {};
}

QString suggest(const QString& from, const QStringList& candidates)
{
    for (const QString& candidate : candidates) {
        for (int i = 1; i < 10; i++) {
            const QString place = i == 1 ? candidate : QStringLiteral("%1 %2").arg(candidate).arg(i);
            if (whyNot(from, place).isEmpty())
                return QDir::cleanPath(place);
            // Another number does not help when the place itself is wrong.
            if (!QFileInfo::exists(place))
                break;
        }
    }
    return {};
}

bool list(const QString& root, QList<Entry>& out, const Report& report)
{
    qint64 bytes = 0;
    // Folders still to be read, below the root.
    QStringList open = { QString() };
    while (!open.isEmpty()) {
        const QString at = open.takeLast();
        if (report && !report(Step::Counting, bytes, 0))
            return false;
        const QDir dir(join(root, at));
        const QFileInfoList found =
            dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::NoSort);
        for (const QFileInfo& info : found) {
            Entry entry;
            entry.path = at.isEmpty() ? info.fileName() : at + QLatin1Char('/') + info.fileName();
            if (isLink(info)) {
                entry.kind = Entry::Link;
                entry.target = QDir::cleanPath(info.isJunction() ? info.junctionTarget() : info.symLinkTarget());
            } else if (info.isShortcut()) {
                // Qt looks through a shortcut at what it opens; the file itself is what moves.
                std::error_code error;
                const auto size = std::filesystem::file_size(native(info.absoluteFilePath()), error);
                entry.size = error ? 0 : static_cast<qint64>(size);
            } else if (info.isDir()) {
                entry.kind = Entry::Folder;
                open.append(entry.path);
            } else if (info.isFile()) {
                entry.size = info.size();
                entry.modified = info.lastModified().toMSecsSinceEpoch();
            } else {
                // A socket or a pipe of something that runs: it is nothing to keep.
                continue;
            }
            bytes += entry.size;
            out.append(entry);
        }
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });
    return true;
}

Outcome copy(const QString& from, const QString& to, const QString& notes, const Report& report)
{
    const QString old = settled(from);
    const QString place = settled(to);
    const QString part = partOf(place);
    // One that had its name already, but was never switched to: the old folder may have changed since.
    if (const Journal last = journal(notes); last.stage == Journal::Placed && settled(last.to).compare(place, PathCase) == 0 &&
                                             !QFileInfo::exists(part) && QFileInfo::exists(place) && QFileInfo(old).isDir())
        giveName(place, part);
    if (const QString why = whyNot(old, place); !why.isEmpty())
        return fail(why);
    if (!write(notes, { Journal::Copying, old, place }))
        return fail(say(QT_TRANSLATE_NOOP("FolderMove", "Portal could not write to its own folder, %1")).arg(shown(notes)));
    if (!QDir().mkpath(part))
        return fail(say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be made")).arg(shown(part)));

    Work work{ old, place, part, report, {} };
    // What was compared, and what it was then.
    QHash<QString, Entry> compared;
    QList<Entry> before;
    for (int round = 0;; round++) {
        QList<Entry> now;
        if (!list(old, now, report))
            return stop();
        // Unplugged, not emptied.
        if (!QFileInfo(old).isDir())
            return fail(say(QT_TRANSLATE_NOOP("FolderMove", "Portal cannot reach %1 any more.")).arg(shown(old)));
        // Nothing has changed since everything was compared: this is it.
        if (round > 0 && now == before)
            break;
        if (round >= Rounds)
            return fail(say(QT_TRANSLATE_NOOP("FolderMove", "Something keeps changing files in %1. Close programs that use it and try again.")).arg(shown(old)));

        QSet<QString> names;
        names.reserve(now.size());
        qint64 total = 0;
        qint64 missing = 0;
        for (const Entry& entry : std::as_const(now)) {
            names.insert(entry.path);
            total += entry.size;
            if (entry.kind == Entry::File && !looksCopied(join(part, entry.path), entry))
                missing += entry.size;
        }
        const qint64 room = QStorageInfo(part).bytesAvailable();
        if (room >= 0 && room < missing + Margin) {
            return fail(say(QT_TRANSLATE_NOOP("FolderMove", "There is not enough room on that drive. The copy needs %1 more and %2 is free."))
                            .arg(QLocale().formattedDataSize(missing), QLocale().formattedDataSize(room)));
        }

        // What an earlier round or try copied and the old folder has no more.
        QList<Entry> there;
        if (!list(part, there, report))
            return stop();
        for (auto it = there.crbegin(); it != there.crend(); ++it) {
            if (!names.contains(it->path) && !removeOne(join(part, it->path)))
                return fail(say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be removed")).arg(shown(join(part, it->path))));
        }

        qint64 done = 0;
        for (const Entry& entry : std::as_const(now)) {
            if (!work.go(Step::Copying, done, total))
                return stop();
            const QString target = join(part, entry.path);
            Did did = Did::Yes;
            if (entry.kind == Entry::Folder) {
                if (!QFileInfo(target).isDir() && present(target))
                    removeOne(target);
                if (!QDir().mkpath(target))
                    return fail(say(QT_TRANSLATE_NOOP("FolderMove", "%1 could not be made")).arg(shown(target)));
            } else if (entry.kind == Entry::Link) {
                did = work.copyLink(entry, done, total);
            } else if (!looksCopied(target, entry)) {
                did = work.copyFile(entry, done, total);
            }
            if (did == Did::Stopped)
                return stop();
            if (did == Did::No)
                return fail(work.error);
            done += entry.size;
        }

        done = 0;
        for (const Entry& entry : std::as_const(now)) {
            if (!work.go(Step::Checking, done, total))
                return stop();
            if (entry.kind != Entry::File || compared.value(entry.path) == entry) {
                done += entry.size;
                continue;
            }
            Did did = work.same(entry, done, total);
            if (did == Did::No) {
                // Once more, from the start: what was there may be left from an earlier try.
                did = work.copyFile(entry, done, total);
                if (did == Did::No)
                    return fail(work.error);
                if (did == Did::Yes)
                    did = work.same(entry, done, total);
            }
            if (did == Did::Stopped)
                return stop();
            if (did == Did::Yes) {
                compared.insert(entry.path, entry);
            } else if (did == Did::No && looksCopied(join(old, entry.path), entry)) {
                // The original did not change in the meantime, so the copy itself is at fault.
                return fail(say(QT_TRANSLATE_NOOP("FolderMove", "The copy of %1 is not the same as the original. The drive may be failing.")).arg(shown(join(old, entry.path))));
            }
            done += entry.size;
        }
        before = now;
    }

    if (!writeManifest(notes, before) || !write(notes, { Journal::Placed, old, place }))
        return fail(say(QT_TRANSLATE_NOOP("FolderMove", "Portal could not write to its own folder, %1")).arg(shown(notes)));
    if (QFileInfo::exists(place))
        QDir().rmdir(place);
    if (!giveName(part, place)) {
        write(notes, { Journal::Copying, old, place });
        return fail(say(QT_TRANSLATE_NOOP("FolderMove", "The copy could not be given its name, %1")).arg(shown(place)));
    }
    Outcome out;
    out.ok = true;
    return out;
}

bool undo(const QString& notes)
{
    const Journal was = journal(notes);
    if (was.stage == Journal::None)
        return true;
    if (was.stage == Journal::Switched)
        return false;
    // The copy is only spare while the original is there.
    if (!QFileInfo(was.from).isDir())
        return false;
    const QString part = partOf(was.to);
    if (was.stage == Journal::Placed && !QFileInfo::exists(part) && QFileInfo::exists(was.to) && !giveName(was.to, part))
        return false;
    if (QFileInfo::exists(part)) {
        QList<Entry> entries;
        list(part, entries);
        for (auto it = entries.crbegin(); it != entries.crend(); ++it)
            removeOne(join(part, it->path));
        if (!QDir().rmdir(part))
            return false;
    }
    forget(notes);
    return true;
}

Outcome removeOld(const QString& notes, const Report& report)
{
    const Journal was = journal(notes);
    QList<Entry> entries;
    if (was.stage != Journal::Switched || !readManifest(notes, entries))
        return fail(say(QT_TRANSLATE_NOOP("FolderMove", "Portal no longer knows which files it copied, so it removed nothing.")));
    if (!QFileInfo(was.to).isDir() || (QDir(was.to).isEmpty() && !entries.isEmpty()))
        return fail(say(QT_TRANSLATE_NOOP("FolderMove", "Portal cannot reach the new folder, so it removed nothing.")));

    Outcome out;
    qint64 total = 0;
    for (const Entry& entry : std::as_const(entries))
        total += entry.size;
    qint64 done = 0;
    // From the bottom up, so a folder is empty by the time it is its turn.
    for (auto it = entries.crbegin(); it != entries.crend(); ++it) {
        if (report && !report(Step::Removing, done, total))
            return stop();
        const QString path = join(was.from, it->path);
        done += it->size;
        if (!present(path))
            continue;
        const bool link = isLink(QFileInfo(path));
        if (it->kind == Entry::Folder) {
            if (!link)
                QDir().rmdir(path);
            continue;
        }
        const bool untouched = it->kind == Entry::Link ? link : !link && (it->modified == 0 || looksCopied(path, *it));
        if (!untouched || !removeOne(path))
            out.left++;
    }
    QDir().rmdir(was.from);
    forget(notes);
    out.ok = true;
    return out;
}

bool underWay()
{
    return s_underWay;
}

void setUnderWay(bool on)
{
    s_underWay = on;
}

}  // namespace FolderMove
