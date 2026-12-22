// SPDX-License-Identifier: GPL-3.0-only
#include "DesktopIntegration.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <QtConcurrentRun>
#include <QtGlobal>

#include "BuildConfig.h"

namespace DesktopIntegration {

namespace {

const QString kId = QStringLiteral("io.github.portal_launcher.PortalLauncher");

// The program of an Exec line, quoted as the Desktop Entry spec asks ("Exec key"), then escaped as any string
// value is. A path with nothing unusual in it goes as it is.
QByteArray execProgram(const QString& path)
{
    static const QString reserved = QStringLiteral(" \t\n\"'\\><~|&;$*?#()`");
    bool plain = true;
    for (const QChar c : path)
        if (reserved.contains(c))
            plain = false;
    QString out = path;
    if (!plain) {
        QString quoted;
        for (const QChar c : path) {
            if (c == QLatin1Char('"') || c == QLatin1Char('`') || c == QLatin1Char('$') || c == QLatin1Char('\\'))
                quoted += QLatin1Char('\\');
            quoted += c;
        }
        out = QLatin1Char('"') + quoted + QLatin1Char('"');
        out.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    }
    out.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return out.toUtf8();
}

QByteArray read(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool write(const QString& path, const QByteArray& data)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(data);
    return f.commit();
}

// Copies `from` to `to` when they differ. True when it copied.
bool copyIfChanged(const QString& from, const QString& to, bool& failed)
{
    const QByteArray data = read(from);
    if (data.isEmpty() || read(to) == data)
        return false;
    if (!write(to, data))
        failed = true;
    return !failed;
}

// Whether another .desktop file in `apps` already starts this AppImage: an AppImage integration tool made it.
bool anotherEntryStarts(const QString& apps, const QString& mine, const QString& appImage)
{
    QDirIterator it(apps, { QStringLiteral("*.desktop") }, QDir::Files);
    while (it.hasNext()) {
        const QString path = it.next();
        if (QFileInfo(path).fileName() == QFileInfo(mine).fileName())
            continue;
        for (const QByteArray& line : read(path).split('\n'))
            if ((line.startsWith("Exec=") || line.startsWith("TryExec=")) && line.contains(appImage.toUtf8()))
                return true;
    }
    return false;
}

void run(const QString& program, const QStringList& args, QByteArray* output = nullptr)
{
    const QString exe = QStandardPaths::findExecutable(program);
    if (exe.isEmpty())
        return;
    QProcess p;
    p.start(exe, args);
    if (!p.waitForFinished(10000)) {
        p.kill();
        p.waitForFinished(1000);
        return;
    }
    if (output)
        *output = p.readAllStandardOutput().trimmed();
}

}  // namespace

QByteArray entryFor(const QByteArray& bundled, const QString& appImage)
{
    const QByteArray program = execProgram(appImage);
    const QByteArray bundledProgram = BuildConfig.LAUNCHER_APP_BINARY_NAME.toUtf8();
    QList<QByteArray> out;
    bool inMain = false, marked = false;
    const auto mark = [&] {
        if (inMain && !marked) {
            // before any blank lines that end the group
            int at = out.size();
            while (at > 0 && out[at - 1].trimmed().isEmpty())
                at--;
            out.insert(at, QByteArray(KeyMarker) + "=true");
            marked = true;
        }
    };
    for (QByteArray line : bundled.split('\n')) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.startsWith('[')) {
            mark();
            inMain = line == "[Desktop Entry]";
        } else if (line.startsWith("Exec=")) {
            QByteArray rest = line.mid(5);
            if (rest == bundledProgram || rest.startsWith(bundledProgram + ' '))
                rest = program + rest.mid(bundledProgram.size());
            line = "Exec=" + rest;
        } else if (line.startsWith("TryExec=") || line.startsWith(QByteArray(KeyMarker) + '=')) {
            continue;
        }
        out.append(line);
    }
    mark();
    QByteArray joined = out.join('\n');
    if (!joined.endsWith('\n'))
        joined += '\n';
    return joined;
}

bool isOurs(const QByteArray& entry)
{
    for (const QByteArray& line : entry.split('\n'))
        if (line.trimmed() == QByteArray(KeyMarker) + "=true")
            return true;
    return false;
}

Outcome keep(const Places& places, bool registerHandlers)
{
    if (places.appImage.isEmpty() || !QFileInfo(places.appImage).isFile() || places.appDir.isEmpty() || places.dataHome.isEmpty())
        return Outcome::NotAnAppImage;
    const QString apps = places.dataHome + QStringLiteral("/applications");
    const QString entryPath = apps + QLatin1Char('/') + kId + QStringLiteral(".desktop");

    QByteArray bundled = read(places.appDir + QStringLiteral("/share/applications/") + kId + QStringLiteral(".desktop"));
    if (bundled.isEmpty())
        bundled = read(places.appDir + QLatin1Char('/') + kId + QStringLiteral(".desktop"));
    if (bundled.isEmpty())
        return Outcome::Failed;

    const bool exists = QFileInfo::exists(entryPath);
    const QByteArray existing = exists ? read(entryPath) : QByteArray();
    if (exists && !isOurs(existing))
        return Outcome::OthersEntry;
    if (!exists && !places.stateFile.isEmpty() && QFileInfo::exists(places.stateFile))
        return Outcome::Removed;
    if (anotherEntryStarts(apps, entryPath, places.appImage))
        return Outcome::OthersEntry;

    bool failed = false, changed = false;
    // The icon at each size the AppImage has, under the entry's Icon name
    QDirIterator icons(places.appDir + QStringLiteral("/share/icons/hicolor"),
                       { kId + QStringLiteral(".png"), kId + QStringLiteral(".svg") }, QDir::Files, QDirIterator::Subdirectories);
    while (icons.hasNext()) {
        const QString from = icons.next();
        const QString relative = QDir(places.appDir + QStringLiteral("/share/icons")).relativeFilePath(from);
        changed |= copyIfChanged(from, places.dataHome + QStringLiteral("/icons/") + relative, failed);
    }
    // What a .mrpack is, so a file manager offers Portal for it
    const bool mime = copyIfChanged(places.appDir + QStringLiteral("/share/mime/packages/") + kId + QStringLiteral(".xml"),
                                    places.dataHome + QStringLiteral("/mime/packages/") + kId + QStringLiteral(".xml"), failed);

    const QByteArray want = entryFor(bundled, places.appImage);
    if (existing != want) {
        if (!write(entryPath, want))
            return Outcome::Failed;
        changed = true;
    }
    if (!places.stateFile.isEmpty() && !QFileInfo::exists(places.stateFile))
        write(places.stateFile, entryPath.toUtf8() + '\n');
    if (failed)
        return Outcome::Failed;
    if (!changed && !mime)
        return Outcome::AlreadyRight;

    if (registerHandlers) {
        run(QStringLiteral("update-desktop-database"), { QStringLiteral("-q"), apps });
        if (mime)
            run(QStringLiteral("update-mime-database"), { places.dataHome + QStringLiteral("/mime") });
        // Portal opens these links and pack files, as the Windows installer makes it, unless another app already does
        const QString desktop = kId + QStringLiteral(".desktop");
        for (const QString& type : { QStringLiteral("x-scheme-handler/modrinth"), QStringLiteral("x-scheme-handler/curseforge"),
                                     QStringLiteral("x-scheme-handler/") + BuildConfig.LAUNCHER_APP_BINARY_NAME,
                                     QStringLiteral("x-scheme-handler/portal"),
                                     QStringLiteral("application/x-modrinth-modpack+zip") }) {
            QByteArray current;
            run(QStringLiteral("xdg-mime"), { QStringLiteral("query"), QStringLiteral("default"), type }, &current);
            if (current.isEmpty())
                run(QStringLiteral("xdg-mime"), { QStringLiteral("default"), desktop, type });
        }
    }
    return Outcome::Written;
}

void keepForThisRun([[maybe_unused]] const QString& dataPath)
{
#ifdef Q_OS_LINUX
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (env.value(QStringLiteral("APPIMAGE")).isEmpty() || !env.value(QStringLiteral("PORTAL_NO_DESKTOP_ENTRY")).isEmpty())
        return;
    Places places{ env.value(QStringLiteral("APPIMAGE")), env.value(QStringLiteral("APPDIR")),
                   QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation),
                   dataPath + QStringLiteral("/appimage-menu-entry") };
    (void)QtConcurrent::run([places] {
        const Outcome outcome = keep(places, true);
        static const char* const names[] = {
            "not an AppImage", "written", "already right", "left to another tool", "deleted, so not made again", "failed"
        };
        qInfo() << "Applications menu entry for this AppImage:" << names[int(outcome)];
    });
#endif
}

}  // namespace DesktopIntegration
