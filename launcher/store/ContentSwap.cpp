// SPDX-License-Identifier: GPL-3.0-only
#include "ContentSwap.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>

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
QString planFile(const QString& root)
{
    return swapFolder(root) + QStringLiteral("/plan.json");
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
};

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
    return all;
}

}  // namespace

int ContentSwap::s_cutAfter = -1;

QString ContentSwap::clean(const QString& rel)
{
    if (rel.contains(QLatin1Char('\\')) || rel.contains(QLatin1Char(':')) || rel.contains(QChar(0)) || QDir::isAbsolutePath(rel))
        return {};
    const QString path = QDir::cleanPath(rel);
    if (path.isEmpty() || path == QLatin1String(".") || path == QLatin1String("..") || path.startsWith(QLatin1String("../")) ||
        path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1String(".portal-swap"), Qt::CaseInsensitive))
        return {};
    return path;
}

ContentSwap::ContentSwap(const QString& gameRoot) : m_root(QDir::cleanPath(gameRoot))
{
    recover(m_root);
}

QString ContentSwap::incoming(const QString& rel)
{
    const QString path = clean(rel);
    if (path.isEmpty())
        return {};
    const QString file = inFolder(m_root) + path;
    if (!QDir().mkpath(QFileInfo(file).path()))
        return {};
    if (!m_in.contains(path, Qt::CaseInsensitive))
        m_in.append(path);
    m_out.removeIf([&](const QString& one) { return one.compare(path, Qt::CaseInsensitive) == 0; });
    return file;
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

bool ContentSwap::apply(QString* stuck)
{
    const auto fail = [&](const QString& rel) {
        if (stuck)
            *stuck = rel;
        // Put back in full, the note has done its work. Otherwise it stays, and recover() finishes the job.
        if (undo(m_root, { m_in, m_out, m_renames }))
            QFile::remove(planFile(m_root));
        return false;
    };
    for (const QString& rel : std::as_const(m_in)) {
        if (!QFile::exists(inFolder(m_root) + rel)) {
            if (stuck)
                *stuck = rel;
            return false;
        }
    }
    if (isEmpty())
        return true;

    QJsonArray renames;
    for (const auto& [from, to] : std::as_const(m_renames))
        renames.append(QJsonArray{ from, to });
    const QJsonObject plan{ { QStringLiteral("in"), QJsonArray::fromStringList(m_in) },
                            { QStringLiteral("out"), QJsonArray::fromStringList(m_out) },
                            { QStringLiteral("renames"), renames } };
    QDir().mkpath(swapFolder(m_root));
    QSaveFile note(planFile(m_root));
    if (!note.open(QIODevice::WriteOnly) || note.write(QJsonDocument(plan).toJson(QJsonDocument::Compact)) < 0 || !note.commit()) {
        if (stuck)
            *stuck = QStringLiteral(".portal-swap");
        return false;
    }

    const auto place = [&](const QString& rel) { return m_root + QLatin1Char('/') + rel; };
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
            return fail(rel);
    }
    // Without the note it is done: from here on nothing is put back.
    if (!QFile::remove(planFile(m_root)))
        return fail(QStringLiteral(".portal-swap"));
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
}

bool ContentSwap::recover(const QString& gameRoot)
{
    const QString root = QDir::cleanPath(gameRoot);
    if (!QFileInfo::exists(swapFolder(root)))
        return false;
    QFile note(planFile(root));
    if (note.exists()) {
        if (!note.open(QIODevice::ReadOnly))
            return false;
        const QJsonObject said = QJsonDocument::fromJson(note.readAll()).object();
        note.close();
        // The note lies in a folder anything on this PC can write to, so its paths are checked like any other.
        const auto paths = [&](const char* key) {
            QStringList out;
            for (const auto& value : said.value(QLatin1String(key)).toArray()) {
                if (const QString path = clean(value.toString()); !path.isEmpty())
                    out.append(path);
            }
            return out;
        };
        Plan plan{ paths("in"), paths("out"), {} };
        for (const auto& value : said.value(QStringLiteral("renames")).toArray()) {
            const QString from = clean(value.toArray().at(0).toString());
            const QString to = clean(value.toArray().at(1).toString());
            if (!from.isEmpty() && !to.isEmpty())
                plan.renames.append({ from, to });
        }
        // Something is still held open: the note stays, and the next try carries on from here.
        if (!undo(root, plan) || !QFile::remove(planFile(root)))
            return false;
    }
    QDir(swapFolder(root)).removeRecursively();
    return true;
}
