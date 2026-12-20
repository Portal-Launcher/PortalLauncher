// SPDX-License-Identifier: GPL-3.0-only
#include "CrashReport.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <iterator>

namespace CrashReport {

namespace {

const QString kMark = QStringLiteral("running.json");

QString tr(const char* text)
{
    return QCoreApplication::translate("CrashReport", text);
}

struct Known {
    const char* file;  // lower case, without ".dll"
    const char* maker;
};

// Graphics drivers, by the files they load into every program that draws.
const Known kDrivers[] = {
    { "nvoglv64", "NVIDIA" },  { "nvoglv32", "NVIDIA" },   { "nvwgf2umx", "NVIDIA" }, { "nvwgf2um", "NVIDIA" },   { "nvd3dumx", "NVIDIA" },
    { "nvldumdx", "NVIDIA" },  { "nvgpucomp64", "NVIDIA" }, { "nvwgf2umx_cfg", "NVIDIA" }, { "atio6axx", "AMD" },  { "atioglxx", "AMD" },
    { "atiumd64", "AMD" },     { "atiumdag", "AMD" },      { "atidxx64", "AMD" },     { "amdxx64", "AMD" },       { "amdvlk64", "AMD" },
    { "amdihk64", "AMD" },     { "igxelpicd64", "Intel" }, { "ig9icd64", "Intel" },   { "ig75icd64", "Intel" },   { "ig7icd64", "Intel" },
    { "igd10iumd64", "Intel" }, { "igd12umd64", "Intel" }, { "igdumdim64", "Intel" }, { "igc64", "Intel" },       { "igvk64", "Intel" },
    { "d3d11", "" },           { "d3d12", "" },            { "d3d12core", "" },       { "dxgi", "" },             { "opengl32", "" },
    { "vulkan-1", "" },        { "libgl", "" },            { "libvulkan", "" },
};

// Programs that put themselves into other programs to draw over them or to record them.
const Known kOverlays[] = {
    { "rtsshooks64", "RivaTuner" },     { "rtsshooks", "RivaTuner" },  { "discordhook64", "Discord" },     { "gameoverlayrenderer64", "Steam" },
    { "graphics-hook64", "OBS" },       { "obs-vulkan64", "OBS" },     { "nvspcap64", "NVIDIA overlay" }, { "nvcamera64", "NVIDIA overlay" },
    { "overwolf", "Overwolf" },        { "owclient", "Overwolf" },    { "medal-hook64", "Medal" },        { "action_x64", "Mirillis Action" },
    { "fraps64", "Fraps" },            { "reshade64", "ReShade" },    { "mirillis", "Mirillis" },        { "bdcamvk64", "Bandicam" },
    { "eossdk-win64-shipping", "Epic" }, { "xsplit", "XSplit" },     { "razer", "Razer" },              { "logioverlay", "Logitech" },
};

QString stemOf(const QString& file)
{
    QString name = file.toLower();
    for (const char* ending : { ".dll", ".so", ".dylib", ".exe" }) {
        if (name.endsWith(QLatin1String(ending)))
            name.chop(static_cast<int>(qstrlen(ending)));
    }
    // libGL.so.1, libvulkan.so.1
    const int dot = name.indexOf(QLatin1Char('.'));
    if (dot > 0 && name.startsWith(QLatin1String("lib")))
        name = name.left(dot);
    return name;
}

const Known* find(const Known* list, size_t count, const QString& stem)
{
    for (size_t i = 0; i < count; i++) {
        if (stem == QLatin1String(list[i].file))
            return &list[i];
    }
    return nullptr;
}

const Known* overlayIn(const QString& stem)
{
    for (const Known& known : kOverlays) {
        if (stem.startsWith(QLatin1String(known.file)))
            return &known;
    }
    return nullptr;
}

bool isPortal(const QString& stem)
{
    // Portal itself and the parts of Qt it is built on.
    return stem == QLatin1String("portallauncher") || stem.startsWith(QLatin1String("qt6")) || stem.startsWith(QLatin1String("libqt6")) ||
           stem.startsWith(QLatin1String("qt5")) || stem == QLatin1String("qtcore") || stem == QLatin1String("qtgui");
}

bool isSystem(const QString& stem)
{
    static const QStringList system = { QStringLiteral("ntdll"),    QStringLiteral("kernelbase"), QStringLiteral("kernel32"),
                                        QStringLiteral("ucrtbase"), QStringLiteral("msvcp140"),   QStringLiteral("vcruntime140"),
                                        QStringLiteral("vcruntime140_1"), QStringLiteral("libc"), QStringLiteral("libstdc++"),
                                        QStringLiteral("libsystem_kernel"), QStringLiteral("libsystem_c"), QStringLiteral("user32"),
                                        QStringLiteral("combase"),  QStringLiteral("win32u"),     QStringLiteral("gdi32") };
    return system.contains(stem);
}

// The module a stack line ("  Qt6Quick.dll+0x1a2b  Name+0x3") is in.
QString moduleOf(const QString& line)
{
    const QString trimmed = line.trimmed();
    const int plus = trimmed.indexOf(QLatin1Char('+'));
    if (plus <= 0)
        return {};
    // A POSIX frame: "/path/libfoo.so(func+0x1) [0x...]": the file's own name.
    QString file = trimmed.left(plus);
    const int paren = file.indexOf(QLatin1Char('('));
    if (paren >= 0)
        file = file.left(paren);
    return QFileInfo(file).fileName();
}

}  // namespace

Report parse(const QString& text)
{
    Report report;
    QStringList* section = nullptr;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        if (line.isEmpty())
            continue;
        if (line == QLatin1String("stack:")) {
            section = &report.stack;
            continue;
        }
        if (line == QLatin1String("modules:")) {
            section = &report.modules;
            continue;
        }
        if (line == QLatin1String("log:")) {
            section = &report.log;
            continue;
        }
        if (section) {
            QString item = line.startsWith(QLatin1String("  ")) ? line.mid(2) : line;
            if (section == &report.modules)
                item = item.section(QStringLiteral("  "), 0, 0);
            section->append(item);
            continue;
        }
        const int colon = line.indexOf(QLatin1String(": "));
        if (colon <= 0)
            continue;
        const QString key = line.left(colon);
        const QString value = line.mid(colon + 2).trimmed();
        if (key == QLatin1String("when"))
            report.when = QDateTime::fromString(value, Qt::ISODate);
        else if (key == QLatin1String("uptime"))
            report.uptimeSeconds = value.toLongLong();
        else if (key == QLatin1String("what")) {
            report.what = value.section(QLatin1Char(' '), 0, 0);
            const int open = value.indexOf(QLatin1Char('('));
            const int close = value.indexOf(QLatin1Char(')'), open);
            if (open > 0 && close > open)
                report.code = value.mid(open + 1, close - open - 1);
        } else if (key == QLatin1String("where")) {
            report.where = value;
            report.module = value.section(QLatin1Char('+'), 0, 0);
        } else if (key == QLatin1String("access"))
            report.access = value;
        else if (key == QLatin1String("reason"))
            report.reason = value;
        else if (key == QLatin1String("version"))
            report.version = value;
        else if (key == QLatin1String("commit"))
            report.commit = value;
        else if (key == QLatin1String("symbols"))
            report.symbols = value;
        else if (key == QLatin1String("thread"))
            report.mainThread = value == QLatin1String("main");
    }
    // POSIX reports carry no "where": the first frame that is not the handler's own is.
    if (report.module.isEmpty()) {
        for (const QString& frame : report.stack) {
            const QString module = moduleOf(frame);
            if (module.isEmpty() || frame.contains(QLatin1String("CrashGuard")) || frame.contains(QLatin1String("_sigtramp")) ||
                isSystem(stemOf(module)))
                continue;
            report.module = module;
            if (report.where.isEmpty())
                report.where = frame.trimmed();
            break;
        }
    }
    explain(report);
    return report;
}

Report read(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // A report is small; one far larger than any CrashGuard writes is not one.
    Report report = parse(QString::fromUtf8(file.read(4 * 1024 * 1024)));
    if (!file.atEnd() && report.what.isEmpty())
        return {};
    const QFileInfo info(path);
    report.id = info.completeBaseName();
    report.path = info.absoluteFilePath();
    const QString dump = info.absolutePath() + QLatin1Char('/') + report.id + QStringLiteral(".dmp");
    if (QFileInfo::exists(dump))
        report.dumpPath = dump;
    const QString log = info.absolutePath() + QLatin1Char('/') + report.id + QStringLiteral(".log");
    if (QFileInfo::exists(log))
        report.logPath = log;
    if (!report.when.isValid())
        report.when = info.lastModified();
    return report;
}

void explain(Report& report)
{
    const QString stem = stemOf(report.module);
    // The modules the stack went through, so an overlay or a driver anywhere on it is seen, not only at the top.
    QStringList onStack;
    for (const QString& frame : report.stack)
        onStack.append(stemOf(moduleOf(frame)));

    const QString reason = report.reason.toLower();
    if (report.what == QLatin1String("STATUS_NO_MEMORY") || reason.contains(QLatin1String("bad_alloc")) ||
        reason.contains(QLatin1String("out of memory"))) {
        report.kind = QStringLiteral("memory");
        report.cause = tr("Portal ran out of memory.");
        report.advice = tr("Closing other programs, or giving the game less memory in its settings, leaves Portal more room.");
        return;
    }

    const Known* driver = find(kDrivers, std::size(kDrivers), stem);
    if (!driver) {
        // The top of the stack in Windows itself, called from a driver: the driver's.
        for (const QString& module : onStack.mid(0, 6)) {
            if ((driver = find(kDrivers, std::size(kDrivers), module)))
                break;
        }
        if (driver && !isSystem(stem))
            driver = nullptr;
    }
    if (driver) {
        report.kind = QStringLiteral("driver");
        report.maker = QString::fromLatin1(driver->maker);
        report.cause = report.maker.isEmpty() ? tr("The graphics driver stopped while drawing Portal's window.")
                                              : tr("The %1 graphics driver stopped while drawing Portal's window.").arg(report.maker);
        report.advice = report.maker.isEmpty() ? tr("Updating the graphics driver usually fixes this.")
                                               : tr("Updating the %1 graphics driver usually fixes this.").arg(report.maker);
        return;
    }

    const Known* overlay = overlayIn(stem);
    if (!overlay) {
        for (const QString& module : onStack) {
            if ((overlay = overlayIn(module)))
                break;
        }
    }
    if (overlay) {
        report.kind = QStringLiteral("overlay");
        report.maker = QString::fromLatin1(overlay->maker);
        report.cause = tr("%1, which draws over other programs, was inside Portal when it stopped.").arg(report.maker);
        report.advice = tr("Turning its overlay off for Portal, or updating it, usually fixes this.");
        return;
    }

    if (report.what == QLatin1String("FATAL_ERROR")) {
        report.kind = QStringLiteral("fatal");
        report.cause = report.reason.isEmpty() ? tr("Portal found something it could not go on from and stopped.")
                                               : tr("Portal stopped on purpose: %1").arg(report.reason);
        report.advice = tr("Sharing the report helps get this fixed.");
        return;
    }

    if (!stem.isEmpty() && !isPortal(stem) && !isSystem(stem)) {
        report.kind = QStringLiteral("outside");
        report.maker = report.module;
        report.cause = tr("It stopped inside %1, a file that is not part of Portal.").arg(report.module);
        report.advice = tr("Programs that watch or change other programs (antivirus, overlays, recorders) put such files in. Updating or pausing the one it belongs to may help.");
        return;
    }

    report.kind = QStringLiteral("portal");
    report.cause = report.what == QLatin1String("EXCEPTION_STACK_OVERFLOW") ? tr("Portal went in circles until it had no room left.")
                   : report.what == QLatin1String("STATUS_HEAP_CORRUPTION") ? tr("Portal's memory got into a state it could not go on from.")
                   : report.what == QLatin1String("UNCAUGHT_EXCEPTION")     ? tr("A problem inside Portal went unhandled.")
                                                                             : tr("A problem inside Portal made it stop.");
    report.advice = tr("This is Portal's to fix, not yours. Sharing the report helps get it fixed.");
}

QList<Report> list(const QString& folder)
{
    QList<Report> out;
    const QFileInfoList files = QDir(folder).entryInfoList({ QStringLiteral("portal-*.txt") }, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QFileInfo& info : files) {
        Report report = read(info.absoluteFilePath());
        if (report.valid())
            out.append(report);
    }
    std::stable_sort(out.begin(), out.end(), [](const Report& a, const Report& b) { return a.when > b.when; });
    return out;
}

void prune(const QString& folder, int keep, int days, int dumps)
{
    const QDir dir(folder);
    // A report's parts share its name; the names sort by when they were written.
    const QStringList reports = dir.entryList({ QStringLiteral("portal-*.txt") }, QDir::Files, QDir::Name | QDir::Reversed);
    const QDateTime oldest = QDateTime::currentDateTime().addDays(-days);
    for (int i = 0; i < reports.size(); i++) {
        const QString id = QFileInfo(reports[i]).completeBaseName();
        const bool tooOld = QFileInfo(dir.filePath(reports[i])).lastModified() < oldest;
        if (i >= keep || tooOld) {
            for (const char* ending : { ".txt", ".dmp", ".log" })
                QFile::remove(dir.filePath(id + QLatin1String(ending)));
        } else if (i >= dumps) {
            QFile::remove(dir.filePath(id + QStringLiteral(".dmp")));
        }
    }
    // A report the handler never finished.
    for (const QString& part : dir.entryList({ QStringLiteral("portal-*.part") }, QDir::Files)) {
        if (QFileInfo(dir.filePath(part)).lastModified() < QDateTime::currentDateTime().addSecs(-3600))
            QFile::remove(dir.filePath(part));
    }
}

int collect(const QString& from, const QString& to)
{
    if (from.isEmpty() || QDir::cleanPath(from) == QDir::cleanPath(to))
        return 0;
    const QDir source(from);
    int moved = 0;
    for (const QString& name : source.entryList({ QStringLiteral("portal-*.txt"), QStringLiteral("portal-*.dmp") }, QDir::Files)) {
        const QString target = QDir(to).filePath(name);
        QFile::remove(target);
        if (QFile::rename(source.filePath(name), target) || (QFile::copy(source.filePath(name), target) && QFile::remove(source.filePath(name)))) {
            if (name.endsWith(QLatin1String(".txt")))
                moved++;
        }
    }
    return moved;
}

QString summaryText(const Report& report)
{
    QStringList out;
    out << QStringLiteral("Portal Launcher crash report");
    out << QStringLiteral("When:     %1").arg(report.when.toString(Qt::ISODate));
    if (report.uptimeSeconds >= 0)
        out << QStringLiteral("Running:  %1 s").arg(report.uptimeSeconds);
    out << QStringLiteral("Version:  %1%2").arg(report.version, report.commit.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(report.commit.left(12)));
    if (!report.symbols.isEmpty())
        out << QStringLiteral("Symbols:  %1").arg(report.symbols);
    out << QStringLiteral("What:     %1 %2").arg(report.what, report.code).trimmed();
    if (!report.where.isEmpty())
        out << QStringLiteral("Where:    %1").arg(report.where);
    if (!report.access.isEmpty())
        out << QStringLiteral("Access:   %1").arg(report.access);
    if (!report.reason.isEmpty())
        out << QStringLiteral("Reason:   %1").arg(report.reason);
    out << QStringLiteral("Thread:   %1").arg(report.mainThread ? QStringLiteral("main") : QStringLiteral("other"));
    out << QStringLiteral("Reading:  %1 %2").arg(report.cause, report.advice);
    out << QString() << QStringLiteral("Stack:");
    for (const QString& frame : report.stack)
        out << QStringLiteral("  ") + frame;
    out << QString() << QStringLiteral("Modules:");
    out << QStringLiteral("  ") + report.modules.join(QStringLiteral(", "));
    out << QString() << QStringLiteral("Last log lines:");
    for (const QString& line : report.log)
        out << QStringLiteral("  ") + line;
    return out.join(QLatin1Char('\n'));
}

std::optional<Session> unfinished(const QString& logsFolder)
{
    QFile file(QDir(logsFolder).filePath(kMark));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonObject mark = QJsonDocument::fromJson(file.readAll()).object();
    Session session;
    session.pid = mark.value(QStringLiteral("pid")).toInteger();
    session.started = QDateTime::fromString(mark.value(QStringLiteral("started")).toString(), Qt::ISODate);
    session.version = mark.value(QStringLiteral("version")).toString();
    if (!session.started.isValid())
        session.started = QFileInfo(file).lastModified();
    return session;
}

void begin(const QString& logsFolder, const QString& version)
{
    QSaveFile file(QDir(logsFolder).filePath(kMark));
    if (!file.open(QIODevice::WriteOnly))
        return;
    const QJsonObject mark{ { QStringLiteral("pid"), QCoreApplication::applicationPid() },
                            { QStringLiteral("started"), QDateTime::currentDateTime().toString(Qt::ISODate) },
                            { QStringLiteral("version"), version } };
    file.write(QJsonDocument(mark).toJson(QJsonDocument::Compact));
    file.commit();
}

void end(const QString& logsFolder)
{
    QFile::remove(QDir(logsFolder).filePath(kMark));
}

}  // namespace CrashReport
