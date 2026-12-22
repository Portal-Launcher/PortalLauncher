// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync tests
 *
 *  Shared helpers. Every test works inside a QTemporaryDir and nothing else:
 *  no windows, no registry, no elevation, no writes to the fixtures.
 */
#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSet>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <functional>
#include <initializer_list>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <stdlib.h>
#endif

#include "minecraft/sync/OptionsDocument.h"
#include "minecraft/sync/SyncRules.h"
#include "minecraft/sync/SyncTypes.h"

namespace Testing {

/** A crash should end the run with an exit code, never with a dialog on somebody's screen. */
inline void keepQuiet()
{
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
}

inline QString dataPath(const QString& name)
{
    // looked up from this header's folder, like the other tests' testdata
    return QFINDTESTDATA(QStringLiteral("testdata/SettingsSync/") + name);
}

inline QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

inline bool writeFile(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

inline QByteArray fixture(const QString& name)
{
    return readFile(dataPath(name));
}

inline QByteArray toCrlf(QByteArray bytes)
{
    bytes.replace("\r\n", "\n");
    bytes.replace("\n", "\r\n");
    return bytes;
}

inline QByteArray toLf(QByteArray bytes)
{
    bytes.replace("\r\n", "\n");
    return bytes;
}

/** Lines joined with `eol`, the last one ended too, like the game writes them. */
inline QByteArray linesOf(std::initializer_list<const char*> lines, const char* eol = "\n")
{
    QByteArray out;
    for (const char* line : lines)
        out += QByteArray(line) + eol;
    return out;
}

/**
 * Sets the value on the last line that starts with `key` and a separator,
 * touching nothing else. Written on its own, without the code under test, so
 * that the tests can say what a player's edit looks like.
 */
inline QByteArray setLine(QByteArray bytes, const QByteArray& key, const QByteArray& value, char separator = ':')
{
    const QByteArray needle = key + separator;
    qsizetype found = -1;
    for (qsizetype i = bytes.indexOf(needle); i >= 0; i = bytes.indexOf(needle, i + 1)) {
        if (i == 0 || bytes[i - 1] == '\n' || bytes[i - 1] == '\r')
            found = i;
    }
    if (found < 0)
        return bytes;
    const qsizetype start = found + needle.size();
    qsizetype end = start;
    while (end < bytes.size() && bytes[end] != '\r' && bytes[end] != '\n')
        ++end;
    bytes.replace(start, end - start, value);
    return bytes;
}

/** Every line with its own terminator attached, so line endings take part in comparisons. */
inline QList<QByteArray> splitKeepingEnds(const QByteArray& bytes)
{
    QList<QByteArray> out;
    qsizetype start = 0;
    for (qsizetype i = 0; i < bytes.size(); ++i) {
        if (bytes[i] == '\n' || (bytes[i] == '\r' && !(i + 1 < bytes.size() && bytes[i + 1] == '\n'))) {
            out.append(bytes.mid(start, i + 1 - start));
            start = i + 1;
        }
    }
    if (start < bytes.size())
        out.append(bytes.mid(start));
    return out;
}

/** The keys of the lines that differ. A different number of lines is reported as "*". */
inline QStringList changedKeys(const QByteArray& before, const QByteArray& after, char separator = ':')
{
    QStringList keys;
    const QList<QByteArray> a = splitKeepingEnds(before);
    const QList<QByteArray> b = splitKeepingEnds(after);
    if (a.size() != b.size())
        return { QStringLiteral("*") };
    for (qsizetype i = 0; i < a.size(); ++i) {
        if (a.at(i) != b.at(i))
            keys.append(QString::fromUtf8(a.at(i).left(qMax<qsizetype>(0, a.at(i).indexOf(separator)))));
    }
    return keys;
}

inline QString valueOf(const QByteArray& bytes,
                       const QString& key,
                       Sync::OptionsDocument::Syntax syntax = Sync::OptionsDocument::Syntax::ColonLines)
{
    return Sync::OptionsDocument::parse(bytes, syntax).value(key);
}

/** Time that only moves when the test says so. */
struct Clock {
    QDateTime now = QDateTime(QDate(2026, 3, 1), QTime(12, 0, 0), QTimeZone::UTC);

    std::function<QDateTime()> fn()
    {
        return [this] { return now; };
    }
    void advance(qint64 seconds) { now = now.addSecs(seconds); }
};

/**
 * Stands in for the launcher's servers.dat helper. A "server list" here is a
 * file with one name per line: enough to count what is missing and to add it.
 */
class FakeMerger : public Sync::WholeFileMerger {
   public:
    int missingCalls = 0;
    int mergeCalls = 0;
    bool failMerge = false;
    bool unreadable = false;

    bool readable(const QString&) override { return !unreadable; }

    int missingCount(const QString& from, const QString& into) override
    {
        ++missingCalls;
        if (unreadable || !QFileInfo::exists(from))
            return -1;
        const QSet<QByteArray> have = namesIn(into);
        int missing = 0;
        for (const QByteArray& name : orderedNamesIn(from)) {
            if (!have.contains(name))
                ++missing;
        }
        return missing;
    }

    bool merge(const QString& from, const QString& into, QString* error) override
    {
        ++mergeCalls;
        if (failMerge) {
            *error = QStringLiteral("the merge failed on purpose");
            return false;
        }
        QByteArray out = readFile(into);
        const QSet<QByteArray> have = namesIn(into);
        for (const QByteArray& name : orderedNamesIn(from)) {
            if (!have.contains(name))
                out += name + "\n";
        }
        return writeFile(into, out);
    }

   private:
    static QList<QByteArray> orderedNamesIn(const QString& path)
    {
        QList<QByteArray> names;
        for (const QByteArray& line : readFile(path).split('\n')) {
            if (!line.trimmed().isEmpty())
                names.append(line.trimmed());
        }
        return names;
    }
    static QSet<QByteArray> namesIn(const QString& path)
    {
        const QList<QByteArray> names = orderedNamesIn(path);
        return QSet<QByteArray>(names.cbegin(), names.cend());
    }
};

/** A little world in a temporary folder: a store, a backup root and any number of instances. */
struct Rig {
    QTemporaryDir dir;

    bool isValid() const { return dir.isValid(); }
    QString storeDir() const { return dir.filePath(QStringLiteral("store")); }
    QString backupRoot() const { return dir.filePath(QStringLiteral("backups")); }

    Sync::Participant instance(const QString& id, const QString& version) const
    {
        Sync::Participant p;
        p.id = id;
        p.name = id + QStringLiteral(" (name)");
        p.minecraftVersion = version;
        p.gameDir = dir.filePath(QStringLiteral("instances/%1/minecraft").arg(id));
        return p;
    }

    /** An instance whose options.txt is a copy of a fixture. */
    Sync::Participant instanceFrom(const QString& id, const QString& version, const QString& fixtureName) const
    {
        const Sync::Participant p = instance(id, version);
        writeFile(path(p, QStringLiteral("options.txt")), fixture(fixtureName));
        return p;
    }

    static QString path(const Sync::Participant& p, const QString& file) { return QDir(p.gameDir).filePath(file); }
    static QByteArray read(const Sync::Participant& p, const QString& file) { return readFile(path(p, file)); }
    static bool write(const Sync::Participant& p, const QString& file, const QByteArray& bytes) { return writeFile(path(p, file), bytes); }
    static bool exists(const Sync::Participant& p, const QString& file) { return QFileInfo::exists(path(p, file)); }
};

/** Everything under a folder, as relative path -> bytes, to compare whole trees. */
inline QMap<QString, QByteArray> treeOf(const QString& root)
{
    QMap<QString, QByteArray> out;
    QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    const QDir base(root);
    while (it.hasNext()) {
        const QString file = it.next();
        out.insert(base.relativeFilePath(file), readFile(file));
    }
    return out;
}

}  // namespace Testing

// Qt's own guiless main does everything but silence the crash dialogs.
#define PORTAL_TEST_MAIN(TestClass)             \
    int main(int argc, char** argv)             \
    {                                           \
        Testing::keepQuiet();                   \
        QCoreApplication app(argc, argv);       \
        TestClass test;                         \
        return QTest::qExec(&test, argc, argv); \
    }
