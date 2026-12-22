// SPDX-License-Identifier: GPL-3.0-only
#include "ContentSwap.h"

#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>

#include <optional>

#include "SafeNames.h"

namespace {

QString swapFolder(const QString& root)
{
    return root + QStringLiteral("/.portal-swap");
}
QString inFolder(const QString& root)
{
    return swapFolder(root) + QStringLiteral("/in/");
}
QString wasFolder(const QString& root)
{
    return swapFolder(root) + QStringLiteral("/was/");
}
QString besideFolder(const QString& root)
{
    return swapFolder(root) + QStringLiteral("/beside/");
}
QString planFile(const QString& root)
{
    return swapFolder(root) + QStringLiteral("/plan.json");
}

// The same note once more. A drive that damages one file seldom damages both, and without a note nobody knows which of
// the files that are there are new.
QString spareFile(const QString& root)
{
    return swapFolder(root) + QStringLiteral("/plan-2.json");
}

// A virus scanner or the search index can hold a new file for a moment. A game holds it for as long as it runs.
bool move(const QString& from, const QString& to)
{
    if (ContentSwap::s_cutAfter == 0)
        return false;
    if (ContentSwap::s_cutAfter > 0)
        ContentSwap::s_cutAfter--;
    QDir().mkpath(QFileInfo(to).path());
    for (int attempt = 0; attempt < 4; attempt++) {
        if (attempt > 0)
            QThread::msleep(60 * attempt);
        if (QFile::rename(from, to))
            return true;
        if (!QFile::exists(from) || QFile::exists(to))
            return false;
    }
    return false;
}

// What had the name a file was given, while the swap runs.
constexpr char kOlder[] = ".older";

struct Plan {
    QStringList in;
    QStringList out;
    QList<QPair<QString, QString>> renames;
    // Those of `in` that take the place of a file.
    QStringList over;
    // Files beside the game folder, and those of them that were there.
    QStringList beside;
    QStringList had;
};

bool readAll(const QString& path, QByteArray* bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    *bytes = file.readAll();
    return file.error() == QFileDevice::NoError;
}

bool writeAll(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

bool removeFile(const QString& path)
{
    for (int attempt = 0; attempt < 4; attempt++) {
        if (attempt > 0)
            QThread::msleep(60 * attempt);
        if (!QFile::exists(path) || QFile::remove(path))
            return true;
    }
    return false;
}

// The note itself last: as long as it is there, what it says is not done with.
bool removeNote(const QString& root)
{
    return removeFile(spareFile(root)) && removeFile(planFile(root));
}

// What a note says, or nothing when it is damaged. One that names nothing at all was never written by a swap.
std::optional<QJsonObject> noteIn(const QByteArray& bytes)
{
    const QJsonObject said = QJsonDocument::fromJson(bytes).object();
    if (!said.value(QStringLiteral("in")).isArray() || !said.value(QStringLiteral("out")).isArray())
        return {};
    return said;
}

// Works from what is on the disk, not from how far the swap thought it was. A file still in `in` was never
// moved in, so whatever has its place is the player's own. A file no longer there was, and leaves again
// before the old one comes back.
bool undo(const QString& root, const Plan& plan)
{
    bool all = true;
    const auto back = [&](const QString& rel) {
        const QString was = wasFolder(root) + rel;
        if (QFile::exists(was) && !move(was, root + QLatin1Char('/') + rel))
            all = false;
    };
    for (const QString& rel : plan.in) {
        const QString place = root + QLatin1Char('/') + rel;
        const QString waiting = inFolder(root) + rel;
        // Neither the new file nor the old one was set aside: the new one is lost, and this is still the old one.
        if (!QFile::exists(waiting) && plan.over.contains(rel) && !QFile::exists(wasFolder(root) + rel))
            continue;
        if (!QFile::exists(waiting) && QFile::exists(place) && !move(place, waiting)) {
            all = false;
            continue;
        }
        back(rel);
    }
    for (const auto& [from, to] : plan.renames) {
        // It travels through `was`: gone from there and under its new name, it is taken back from that.
        const QString old = root + QLatin1Char('/') + from;
        const QString now = root + QLatin1Char('/') + to;
        if (!QFile::exists(wasFolder(root) + from) && !QFile::exists(old) && QFile::exists(now) && !plan.in.contains(to)) {
            if (!move(now, old))
                all = false;
        } else {
            back(from);
        }
        const QString older = wasFolder(root) + to + QLatin1String(kOlder);
        if (QFile::exists(older) && !QFile::exists(now) && !move(older, now))
            all = false;
    }
    for (const QString& rel : plan.out)
        back(rel);
    for (const QString& name : plan.beside) {
        const QString place = QFileInfo(root).path() + QLatin1Char('/') + name;
        QByteArray before;
        QByteArray now;
        if (!plan.had.contains(name)) {
            if (!removeFile(place))
                all = false;
        } else if (!readAll(besideFolder(root) + name, &before)) {
            all = false;
        } else if ((!readAll(place, &now) || now != before) && !writeAll(place, before)) {
            all = false;
        }
    }
    return all;
}

// Both notes are there and say nothing. What stepped aside is all that is known for certain, and it is the player's: each
// file gets its place again, and what has that place meanwhile waits in `in`, as an undo leaves it.
bool undoWithoutPlan(const QString& root, const QStringList& beside)
{
    bool all = true;
    const QDir was(wasFolder(root));
    QStringList left;
    QDirIterator it(was.path(), QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext())
        left.append(was.relativeFilePath(it.next()));
    for (const QString& rel : std::as_const(left)) {
        if (ContentSwap::clean(rel).isEmpty())
            continue;
        const QString place = root + QLatin1Char('/') + rel;
        if (QFile::exists(place)) {
            QFile::remove(inFolder(root) + rel);
            if (!move(place, inFolder(root) + rel)) {
                all = false;
                continue;
            }
        }
        if (!move(was.filePath(rel), place))
            all = false;
    }
    for (const QString& name : beside) {
        QByteArray before;
        if (QFile::exists(besideFolder(root) + name) && (!readAll(besideFolder(root) + name, &before) || !writeAll(QFileInfo(root).path() + QLatin1Char('/') + name, before)))
            all = false;
    }
    return all;
}

}  // namespace

int ContentSwap::s_cutAfter = -1;
const QStringList ContentSwap::kBeside{ QStringLiteral("mmc-pack.json"), QStringLiteral("shared-instance.json") };

QString ContentSwap::clean(const QString& rel)
{
    if (rel.contains(QLatin1Char('\\')) || rel.contains(QLatin1Char(':')) || rel.contains(QChar(0)) || QDir::isAbsolutePath(rel))
        return {};
    const QString path = QDir::cleanPath(rel);
    if (path.isEmpty() || path == QLatin1String(".") || path == QLatin1String("..") || path.startsWith(QLatin1String("../")) ||
        path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1String(".portal-swap"), Qt::CaseInsensitive))
        return {};
    return SafeNames::isPlainPath(path) ? path : QString();
}

ContentSwap::ContentSwap(const QString& gameRoot) : m_root(QDir::cleanPath(gameRoot))
{
    m_blocked = recover(m_root) == Recovered::Stuck;
}

QString ContentSwap::incoming(const QString& rel)
{
    const QString path = clean(rel);
    if (path.isEmpty() || m_blocked)
        return {};
    const QString file = inFolder(m_root) + path;
    if (!QDir().mkpath(QFileInfo(file).path()))
        return {};
    if (!m_in.contains(path, Qt::CaseInsensitive))
        m_in.append(path);
    m_out.removeIf([&](const QString& one) { return one.compare(path, Qt::CaseInsensitive) == 0; });
    return file;
}

void ContentSwap::drop(const QString& rel)
{
    const QString path = clean(rel);
    if (!path.isEmpty() && m_in.removeAll(path) > 0)
        QFile::remove(inFolder(m_root) + path);
}

void ContentSwap::remove(const QString& rel)
{
    const QString path = clean(rel);
    // what comes in replaces what is there by itself
    if (!path.isEmpty() && !m_in.contains(path, Qt::CaseInsensitive) && !m_out.contains(path, Qt::CaseInsensitive))
        m_out.append(path);
}

void ContentSwap::rename(const QString& from, const QString& to)
{
    const QString a = clean(from);
    const QString b = clean(to);
    if (!a.isEmpty() && !b.isEmpty() && a != b)
        m_renames.append({ a, b });
}

bool ContentSwap::landAs(const QString& rel, const QString& other)
{
    const QString from = clean(rel);
    if (!m_in.contains(from))
        return false;
    const QString to = incoming(other);
    if (to.isEmpty() || !QFile::rename(inFolder(m_root) + from, to))
        return false;
    m_in.removeAll(from);
    return true;
}

void ContentSwap::alongside(const QString& name)
{
    if (kBeside.contains(name) && !m_beside.contains(name))
        m_beside.append(name);
}

ContentSwap::Trouble ContentSwap::apply(QString* stuck)
{
    const auto name = [&](const QString& rel) {
        if (stuck)
            *stuck = rel;
    };
    // What a swap before this one had set aside would be written over, and lost.
    if (m_blocked || QFile::exists(planFile(m_root)))
        return Trouble::HalfWay;
    for (const QString& rel : std::as_const(m_in)) {
        if (!QFile::exists(inFolder(m_root) + rel)) {
            name(rel);
            return Trouble::Gone;
        }
    }

    const auto place = [&](const QString& rel) { return m_root + QLatin1Char('/') + rel; };
    Plan plan{ m_in, m_out, m_renames, {}, m_beside, {} };
    for (const QString& rel : std::as_const(m_in)) {
        if (QFile::exists(place(rel)))
            plan.over.append(rel);
    }
    if (!QDir().mkpath(besideFolder(m_root)))
        return Trouble::CannotWrite;
    for (const QString& one : std::as_const(m_beside)) {
        const QString file = QFileInfo(m_root).path() + QLatin1Char('/') + one;
        if (!QFile::exists(file))
            continue;
        QByteArray bytes;
        if (!readAll(file, &bytes) || !writeAll(besideFolder(m_root) + one, bytes)) {
            name(one);
            return Trouble::CannotWrite;
        }
        plan.had.append(one);
    }
    QJsonArray renames;
    for (const auto& [from, to] : std::as_const(m_renames))
        renames.append(QJsonArray{ from, to });
    const QJsonObject note{ { QStringLiteral("in"), QJsonArray::fromStringList(plan.in) },         { QStringLiteral("out"), QJsonArray::fromStringList(plan.out) },
                            { QStringLiteral("renames"), renames },                                { QStringLiteral("over"), QJsonArray::fromStringList(plan.over) },
                            { QStringLiteral("beside"), QJsonArray::fromStringList(plan.beside) }, { QStringLiteral("had"), QJsonArray::fromStringList(plan.had) } };
    // The spare first: once the note itself is there the swap has begun.
    const QByteArray bytes = QJsonDocument(note).toJson(QJsonDocument::Compact);
    if (!writeAll(spareFile(m_root), bytes) || !writeAll(planFile(m_root), bytes))
        return Trouble::CannotWrite;
    const auto fail = [&](const QString& rel, Trouble why = Trouble::InUse) {
        name(rel);
        // Put back in full, the note has done its work. Otherwise it stays, and recover() finishes the job.
        if (undo(m_root, plan) && removeNote(m_root))
            return why;
        m_blocked = true;
        return Trouble::HalfWay;
    };

    // First everything old steps aside. That is where an open file shows, before anything new is in.
    QStringList leaving = m_out + m_in;
    for (const auto& one : std::as_const(m_renames))
        leaving.append(one.first);
    for (const QString& rel : std::as_const(leaving)) {
        if (QFile::exists(place(rel)) && !move(place(rel), wasFolder(m_root) + rel))
            return fail(rel);
    }
    for (const auto& [from, to] : std::as_const(m_renames)) {
        if (!QFile::exists(wasFolder(m_root) + from))
            continue;
        // the name may be taken by an older copy that was switched off before
        if (QFile::exists(place(to)) && !move(place(to), wasFolder(m_root) + to + QLatin1String(kOlder)))
            return fail(to);
        if (!move(wasFolder(m_root) + from, place(to)))
            return fail(from);
    }
    for (const QString& rel : std::as_const(m_in)) {
        if (!move(inFolder(m_root) + rel, place(rel)))
            return fail(rel, QFile::exists(inFolder(m_root) + rel) ? Trouble::InUse : Trouble::Gone);
    }
    return Trouble::None;
}

bool ContentSwap::keep()
{
    // Without the note it is done: from here on nothing is put back.
    if (!removeNote(m_root)) {
        m_blocked = recover(m_root) == Recovered::Stuck;
        return false;
    }
    discard();
    return true;
}

void ContentSwap::discard()
{
    // Never while a note is there: `was` then holds the player's only copy.
    if (!QFile::exists(planFile(m_root)))
        QDir(swapFolder(m_root)).removeRecursively();
    m_in.clear();
    m_out.clear();
    m_renames.clear();
    m_beside.clear();
}

ContentSwap::Recovered ContentSwap::recover(const QString& gameRoot)
{
    const QString root = QDir::cleanPath(gameRoot);
    if (!QFileInfo::exists(swapFolder(root)))
        return Recovered::Nothing;
    const bool planned = QFile::exists(planFile(root));
    if (planned) {
        QByteArray bytes;
        if (!readAll(planFile(root), &bytes))
            return Recovered::Stuck;
        std::optional<QJsonObject> note = noteIn(bytes);
        if (!note && readAll(spareFile(root), &bytes)) {
            qWarning() << "The note of a change to" << root << "is damaged; its copy is used";
            note = noteIn(bytes);
        }
        if (!note) {
            qWarning() << "The note of a change to" << root << "and its copy are damaged; the old files are put back without them";
            if (!undoWithoutPlan(root, kBeside) || !removeNote(root))
                return Recovered::Stuck;
            QDir(swapFolder(root)).removeRecursively();
            return Recovered::Done;
        }
        const QJsonObject said = *note;
        // The note lies in a folder anything on this PC can write to, so its paths are checked like any other.
        const auto paths = [&](const char* key) {
            QStringList out;
            for (const auto& value : said.value(QLatin1String(key)).toArray()) {
                if (const QString path = clean(value.toString()); !path.isEmpty())
                    out.append(path);
            }
            return out;
        };
        const auto known = [&](const char* key) {
            QStringList out = paths(key);
            out.removeIf([](const QString& one) { return !kBeside.contains(one); });
            return out;
        };
        Plan plan{ paths("in"), paths("out"), {}, paths("over"), known("beside"), known("had") };
        for (const auto& value : said.value(QStringLiteral("renames")).toArray()) {
            const QString from = clean(value.toArray().at(0).toString());
            const QString to = clean(value.toArray().at(1).toString());
            if (!from.isEmpty() && !to.isEmpty())
                plan.renames.append({ from, to });
        }
        // Something is still held open: the note stays, and the next try carries on from here.
        if (!undo(root, plan) || !removeNote(root))
            return Recovered::Stuck;
    }
    QDir(swapFolder(root)).removeRecursively();
    // Only gathered and never begun: there was nothing to put back.
    return planned ? Recovered::Done : Recovered::Nothing;
}
