// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <optional>

// Reading what CrashGuard wrote, and saying it in plain words; and the mark a running Portal leaves, so
// the next start can tell a session that ended on its own from one that did not. Plain functions over
// files and text, so the rules are tested without a crash.
namespace CrashReport {

struct Report {
    // The file's name without its ending: "portal-2026-12-19_21-04-33". Also the name of the dump and
    // of the session's log kept beside it.
    QString id;
    QString path;
    QString dumpPath;  // empty when there is none
    QString logPath;   // the whole log of the session, kept with the report; empty when there is none
    QDateTime when;
    qint64 uptimeSeconds = -1;
    QString what;    // EXCEPTION_ACCESS_VIOLATION, FATAL_ERROR, ...
    QString code;    // 0xc0000005
    QString where;   // "Qt6Quick.dll+0x1a2b3c  QQuickItem::update+0x12"
    QString module;  // "Qt6Quick.dll"
    QString access;  // "reading 0x10"
    QString reason;  // what a fatal message or an uncaught exception said
    QString version;
    QString commit;
    // The symbol file the addresses belong to, "portallauncher.pdb 3F2A...1": tools/read-crash.ps1 fetches the
    // release's symbols and checks they are this build's before turning addresses into functions and lines.
    QString symbols;
    bool mainThread = false;
    QStringList stack;
    QStringList modules;  // file names only
    QStringList log;

    // Plain words, worked out from the above (explain()).
    // kind: driver, overlay, memory, outside, fatal, portal
    QString kind;
    QString maker;    // driver: "NVIDIA", "AMD", "Intel", or empty
    QString cause;    // one sentence: what happened
    QString advice;   // one sentence: what to do
    bool valid() const { return !id.isEmpty(); }
};

// A report's text, as CrashGuard writes it. `id` is left to the caller.
Report parse(const QString& text);
Report read(const QString& path);
// Fills in kind, maker, cause and advice.
void explain(Report& report);

// The reports in a folder, newest first.
QList<Report> list(const QString& folder);
// Keeps the newest `keep` reports and none older than `days`; dumps only for the newest `dumps`.
void prune(const QString& folder, int keep = 20, int days = 90, int dumps = 5);
// Moves what a crash before the data folder was known left in `from` into `to`.
int collect(const QString& from, const QString& to);

// The report again, ready to be read by a person helping: the parts that matter first, nothing that names the person
// (the caller scrubs it), the stack and the log in full.
QString summaryText(const Report& report);

// The mark of a running session.
struct Session {
    qint64 pid = 0;
    QDateTime started;
    QString version;
};
// The mark the last session left, when it did not end the way a session ends: read before begin().
std::optional<Session> unfinished(const QString& logsFolder);
void begin(const QString& logsFolder, const QString& version);
void end(const QString& logsFolder);

}  // namespace CrashReport
