// SPDX-License-Identifier: GPL-3.0-only
#include "CrashCase.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

#include "crashfix/CrashTrace.h"
#include "logs/GameLogText.h"

namespace CrashCase {

namespace {

constexpr qint64 kLogTail = 1536 * 1024;

QString tailOf(const QString& path, qint64 bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    if (file.size() > bytes)
        file.seek(file.size() - bytes);
    return gameLogText(file.readAll());
}

double changedAt(const QFileInfo& file)
{
    return static_cast<double>(file.lastModified().toMSecsSinceEpoch());
}

}  // namespace

Run lastRun(const QString& gameRoot, double launchedAt, double quietFrom, double quietTo)
{
    Run run;
    if (launchedAt <= 0)
        return run;
    run.launched = launchedAt;
    // The stamp is made before the game does anything, so nothing older is of this run: a report from a minute ago is the
    // run before. Two seconds, because some drives keep the time of a file no finer than that.
    const double since = launchedAt - 2000;
    const auto quiet = [quietFrom, quietTo](const QFileInfo& file) {
        const double at = changedAt(file);
        return quietFrom > 0 && at >= quietFrom && (quietTo <= 0 || at <= quietTo + 5000);
    };

    const QDir reports(QDir(gameRoot).filePath(QStringLiteral("crash-reports")));
    const QFileInfoList list = reports.entryInfoList({ QStringLiteral("crash-*.txt") }, QDir::Files, QDir::Time);
    // The newest report that is not one a search's test left behind.
    QFileInfo report;
    for (const QFileInfo& file : list) {
        if (changedAt(file) < since)
            break;
        if (!quiet(file)) {
            report = file;
            break;
        }
    }

    const QFileInfo log(QDir(gameRoot).filePath(QStringLiteral("logs/latest.log")));
    const bool logIsFromTheRun = log.exists() && changedAt(log) >= since && !quiet(log);

    // Java writes its fatal error file where the game runs: the newest one is the one that counts.
    const QFileInfoList fatals = QDir(gameRoot).entryInfoList({ QStringLiteral("hs_err_pid*.log") }, QDir::Files, QDir::Time);
    if (!fatals.isEmpty()) {
        const QFileInfo& file = fatals.first();
        if (changedAt(file) >= since && !quiet(file)) {
            run.fatal = tailOf(file.absoluteFilePath(), 256 * 1024);
            run.file = file.absoluteFilePath();
            run.when = changedAt(file);
            run.found = true;
        }
    }
    if (report.exists() && !run.found) {
        if (report.size() < 2 * 1024 * 1024)
            run.report = tailOf(report.absoluteFilePath(), 2 * 1024 * 1024);
        run.file = report.absoluteFilePath();
        run.when = changedAt(report);
        run.found = true;
    }
    if (logIsFromTheRun) {
        run.log = tailOf(log.absoluteFilePath(), kLogTail);
        if (QFile whole(log.absoluteFilePath()); whole.open(QIODevice::ReadOnly))
            run.how = RunStage::read(whole);
        if (!run.found) {
            run.file = log.absoluteFilePath();
            run.when = changedAt(log);
        }
    }
    return run;
}

bool closedCleanly(const QString& log)
{
    return log.right(4000).contains(QLatin1String("Stopping!")) && !CrashAnalyzer::endsInError(log);
}

QString descriptionIn(const QString& report)
{
    static const QRegularExpression line(QStringLiteral("^Description: (.+)$"), QRegularExpression::MultilineOption);
    QString said = line.match(report).captured(1).trimmed();
    while (said.endsWith(QLatin1Char('.')))
        said.chop(1);
    return said;
}

Read read(const Run& run, const QList<::Runtime::ModFile>& mods)
{
    Read out;
    out.file = run.file;
    out.when = run.when;
    out.identity = run.file + QLatin1Char('|') + QString::number(static_cast<qint64>(run.when));
    out.stage = run.how.stage;
    out.worldSeconds = run.how.worldSeconds;
    if (run.launched > 0 && run.when >= run.launched)
        out.seconds = static_cast<int>(std::min((run.when - run.launched) / 1000, 30.0 * 24 * 3600));

    const QString text = run.log + QLatin1Char('\n') + run.report;
    out.reportAt = run.log.size() + 1;
    if (!run.fatal.isEmpty()) {
        out.crashed = true;
        out.findings = CrashAnalyzer::analyzeFatalError(run.fatal);
    } else if (run.found) {
        out.crashed = true;
        out.findings = CrashAnalyzer::analyze(text, mods);
        out.description = descriptionIn(run.report);
    } else if (!run.log.isEmpty() && !closedCleanly(run.log)) {
        // No report: only a log that stops in an error, or in which the loader or Java says why it stopped, counts. A game
        // that was ended from outside leaves a log that just breaks off.
        out.findings = CrashAnalyzer::analyze(run.log, mods);
        out.crashed = CrashAnalyzer::endsInError(run.log) || (!out.findings.isEmpty() && CrashAnalyzer::saysWhy(out.findings.first()));
    }
    if (!out.crashed) {
        out.findings.clear();
        return out;
    }

    QString kind;
    if (!out.findings.isEmpty()) {
        const CrashAnalyzer::Finding& best = out.findings.first();
        kind = best.kind;
        const CrashTrace::Owners owners(mods);
        out.modFile = best.culpritFile;
        // A file the log names and this folder does not have is no file to do something about.
        if (!out.modFile.isEmpty() && owners.idOf(out.modFile).isEmpty() && owners.ofName(out.modFile).isEmpty())
            out.modFile.clear();
        out.modId = out.modFile.isEmpty() ? best.culprits.value(0) : owners.idOf(out.modFile);
        out.mod = out.modFile.isEmpty() ? best.culprits.value(0) : owners.nameOf(out.modFile);
        out.modVersion = out.modFile.isEmpty() ? QString() : owners.versionOf(out.modFile);
        out.sure = best.namedCause && !out.mod.isEmpty();
    }
    // Missing mods are the same trouble as long as the same ones are missing; no error behind it says more.
    QString about = out.modId.isEmpty() ? out.modFile : out.modId;
    if (kind == QLatin1String("dependency") && !out.findings.first().requirements.isEmpty()) {
        QStringList wanted;
        for (const CrashAnalyzer::Requirement& need : out.findings.first().requirements)
            wanted.append(need.id);
        wanted.removeDuplicates();
        wanted.sort();
        about = wanted.join(QLatin1Char('+'));
    }
    if (!run.fatal.isEmpty()) {
        // What Java itself fell over in: "# C  [atio6axx.dll+0x1a2b3c]"
        static const QRegularExpression frame(QStringLiteral("Problematic frame:\\s*\\n#\\s*[CVJj]\\s+\\[?([^\\]+\\s]+)"));
        about = frame.match(run.fatal).captured(1);
    }
    static const QStringList plain{ QStringLiteral("memory"), QStringLiteral("nativeMemory"), QStringLiteral("java"), QStringLiteral("dependency"),
                                    QStringLiteral("duplicate"), QStringLiteral("driver") };
    out.signature = CrashTrace::signature(kind, about, plain.contains(kind) ? QList<CrashTrace::Trace>() : CrashTrace::crashIn(text));
    // Without any of that, Minecraft's own word for it is all there is to tell it by.
    if (out.signature == QLatin1String("|"))
        out.signature = QStringLiteral("said|") + out.description.toLower();
    return out;
}

}  // namespace CrashCase
