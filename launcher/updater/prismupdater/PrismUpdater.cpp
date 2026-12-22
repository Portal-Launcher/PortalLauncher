// SPDX-FileCopyrightText: 2022 Rachel Powers <508861+Ryex@users.noreply.github.com>
//
// SPDX-License-Identifier: GPL-3.0-only

/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Rachel Powers <508861+Ryex@users.noreply.github.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

#include "PrismUpdater.h"
#include "updater/UpdateManifest.h"
#include "updater/ReleaseChecksum.h"
#include "updater/UpdateTagFilter.h"
#include "BuildConfig.h"
#include "ui/dialogs/ProgressDialog.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>

#include <QDebug>

#include <QAccessible>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <memory>

#include <filesystem>
namespace fs = std::filesystem;

#include "DesktopServices.h"

#include "updater/prismupdater/UpdaterDialogs.h"

#include "FileSystem.h"
#include "Json.h"
#include "StringUtils.h"

#include "net/Request.h"
#include "net/RawHeaderProxy.h"

#include "MMCZip.h"

#ifdef Q_OS_WIN
#include <array>

#if __has_include(<portal/update.h>)
#include <portal/update.h>
#endif
#endif

/** output to the log file */
void appDebugOutput(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    static std::mutex loggerMutex;
    const std::lock_guard<std::mutex> lock(loggerMutex);  // synchronized, QFile logFile is not thread-safe

    QString out = qFormatLogMessage(type, context, msg);
    out += QChar::LineFeed;

    PrismUpdaterApp* app = static_cast<PrismUpdaterApp*>(QCoreApplication::instance());
    app->logFile->write(out.toUtf8());
    app->logFile->flush();
    if (app->logToConsole) {
        QTextStream(stderr) << out.toLocal8Bit();
        fflush(stderr);
    }
}

PrismUpdaterApp::PrismUpdaterApp(int& argc, char** argv) : QApplication(argc, argv)
{
    setOrganizationName(BuildConfig.LAUNCHER_NAME);
    setOrganizationDomain(BuildConfig.LAUNCHER_DOMAIN);
    setApplicationName(BuildConfig.LAUNCHER_NAME + "Updater");
    setApplicationVersion(BuildConfig.printableVersionString() + "\n" + BuildConfig.GIT_COMMIT);

    // Command line parsing
    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("An auto-updater for %1").arg(BuildConfig.LAUNCHER_DISPLAYNAME));

    parser.addOptions(
        { { { "d", "dir" }, tr("Use a custom path as application root (use '.' for current directory)."), tr("directory") },
          { { "V", "prism-version" },
            tr("Use this version as the installed launcher version. (provided because stdout can not be reliably captured on windows)"),
            tr("installed launcher version") },
          { { "I", "install-version" }, "Install a specific version.", tr("version name") },
          { { "U", "update-url" }, tr("Update from the specified repo."), tr("github repo url") },
          { { "c", "check-only" },
            tr("Only check if an update is needed. Exit status 100 if true, 0 if false (or non 0 if there was an error).") },
          { { "p", "pre-release" }, tr("Allow updating to pre-release releases") },
          { { "F", "force" }, tr("Force an update, even if one is not needed.") },
          { { "l", "list" }, tr("List available releases.") },
          { "debug", tr("Log debug to console.") },
          { { "S", "select-ui" }, tr("Select the version to install with a GUI.") },
          { { "D", "allow-downgrade" }, tr("Allow the updater to downgrade to previous versions.") } });

    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(arguments());

    logToConsole = parser.isSet("debug");

    QString origCwdPath = QDir::currentPath();
    QString binPath = applicationDirPath();

    {  // find data director
       // Root path is used for updates and portable data
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD) || defined(Q_OS_OPENBSD)
        QDir foo(FS::PathCombine(binPath, ".."));  // typically portable-root or /usr
        m_rootPath = foo.absolutePath();
#elif defined(Q_OS_WIN32)
        m_rootPath = binPath;
#elif defined(Q_OS_MACOS)
        QDir foo(FS::PathCombine(binPath, "../.."));
        m_rootPath = foo.absolutePath();
        // on macOS, touch the root to force Finder to reload the .app metadata (and fix any icon change issues)
        FS::updateTimestamp(m_rootPath);
#endif
    }

    QString adjustedBy;
    // change folder
    QString dirParam = parser.value("dir");
    if (!dirParam.isEmpty()) {
        // the dir param. it makes prism launcher data path point to whatever the user specified
        // on command line
        adjustedBy = "Command line";
        m_dataPath = dirParam;
#ifndef Q_OS_MACOS
        if (QDir(FS::PathCombine(m_rootPath, "UserData")).exists()) {
            m_isPortable = true;
        }
        if (QFile::exists(FS::PathCombine(m_rootPath, "portable.txt"))) {
            m_isPortable = true;
        }
#endif
    } else if (auto dataDirEnv =
                   QProcessEnvironment::systemEnvironment().value(QString("%1_DATA_DIR").arg(BuildConfig.LAUNCHER_NAME.toUpper()));
               !dataDirEnv.isEmpty()) {
        adjustedBy = "System environment";
        m_dataPath = dataDirEnv;
#ifndef Q_OS_MACOS
        if (QFile::exists(FS::PathCombine(m_rootPath, "portable.txt"))) {
            m_isPortable = true;
        }
#endif
    } else {
        QDir foo(FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), ".."));
        m_dataPath = foo.absolutePath();
        adjustedBy = "Persistent data path";

#ifndef Q_OS_MACOS
        if (auto portableUserData = FS::PathCombine(m_rootPath, "UserData"); QDir(portableUserData).exists()) {
            m_dataPath = portableUserData;
            adjustedBy = "Portable user data path";
            m_isPortable = true;
        } else if (QFile::exists(FS::PathCombine(m_rootPath, "portable.txt"))) {
            m_dataPath = m_rootPath;
            adjustedBy = "Portable data path";
            m_isPortable = true;
        }
#endif
    }

    m_updateLogPath = FS::PathCombine(m_dataPath, "logs", "prism_launcher_update.log");

    {  // setup logging
        FS::ensureFolderPathExists(FS::PathCombine(m_dataPath, "logs"));
        static const QString baseLogFile = BuildConfig.LAUNCHER_NAME + "Updater" + (m_checkOnly ? "-CheckOnly" : "") + "-%0.log";
        static const QString logBase = FS::PathCombine(m_dataPath, "logs", baseLogFile);

        if (FS::ensureFolderPathExists("logs")) {  // enough history to track both launches of the updater during a portable install
            FS::move(logBase.arg(1), logBase.arg(2));
            FS::move(logBase.arg(0), logBase.arg(1));
        }

        logFile = std::unique_ptr<QFile>(new QFile(logBase.arg(0)));
        if (!logFile->open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            showFatalErrorMessage(tr("The launcher data folder is not writable!"),
                                  tr("The updater couldn't create a log file - %1.\n"
                                     "\n"
                                     "Make sure you have write permissions to the data folder.\n"
                                     "(%2)\n"
                                     "\n"
                                     "The updater cannot continue until you fix this problem.")
                                      .arg(logFile->errorString())
                                      .arg(m_dataPath));
            return;
        }
        qInstallMessageHandler(appDebugOutput);

        qSetMessagePattern(
            "%{time process}"
            " "
            "%{if-debug}D%{endif}"
            "%{if-info}I%{endif}"
            "%{if-warning}W%{endif}"
            "%{if-critical}C%{endif}"
            "%{if-fatal}F%{endif}"
            " "
            "|"
            " "
            "%{if-category}[%{category}]: %{endif}"
            "%{message}");

        bool foundLoggingRules = false;

        auto logRulesFile = QStringLiteral("qtlogging.ini");
        auto logRulesPath = FS::PathCombine(m_dataPath, logRulesFile);

        qDebug() << "Testing" << logRulesPath << "...";
        foundLoggingRules = QFile::exists(logRulesPath);

        // search the dataPath()
        // seach app data standard path
        if (!foundLoggingRules && !isPortable() && dirParam.isEmpty()) {
            logRulesPath = QStandardPaths::locate(QStandardPaths::AppDataLocation, FS::PathCombine("..", logRulesFile));
            if (!logRulesPath.isEmpty()) {
                qDebug() << "Found" << logRulesPath << "...";
                foundLoggingRules = true;
            }
        }
        // seach root path
        if (!foundLoggingRules) {
            logRulesPath = FS::PathCombine(m_rootPath, logRulesFile);
            qDebug() << "Testing" << logRulesPath << "...";
            foundLoggingRules = QFile::exists(logRulesPath);
        }

        if (foundLoggingRules) {
            // load and set logging rules
            qDebug() << "Loading logging rules from:" << logRulesPath;
            QSettings loggingRules(logRulesPath, QSettings::IniFormat);
            loggingRules.beginGroup("Rules");
            QStringList rule_names = loggingRules.childKeys();
            QStringList rules;
            qDebug() << "Setting log rules:";
            for (auto rule_name : rule_names) {
                auto rule = QString("%1=%2").arg(rule_name).arg(loggingRules.value(rule_name).toString());
                rules.append(rule);
                qDebug() << "    " << rule;
            }
            auto rules_str = rules.join("\n");
            QLoggingCategory::setFilterRules(rules_str);
        }

        qDebug() << "<> Log initialized.";
    }

    {  // log debug program info
        qDebug() << qPrintable(BuildConfig.LAUNCHER_DISPLAYNAME + " Updater, " +
                               QString(BuildConfig.LAUNCHER_COPYRIGHT).replace("\n", ", "));
        qDebug() << "Version                    :" << BuildConfig.printableVersionString();
        qDebug() << "Git commit                 :" << BuildConfig.GIT_COMMIT;
        qDebug() << "Git refspec                :" << BuildConfig.GIT_REFSPEC;
        qDebug() << "Compiled for               :" << BuildConfig.systemID();
        qDebug() << "Compiled by                :" << BuildConfig.compilerID();
        qDebug() << "Build Artifact             :" << BuildConfig.BUILD_ARTIFACT;
        if (adjustedBy.size()) {
            qDebug() << "Data dir before adjustment :" << origCwdPath;
            qDebug() << "Data dir after adjustment  :" << m_dataPath;
            qDebug() << "Adjusted by                :" << adjustedBy;
        } else {
            qDebug() << "Data dir                   :" << QDir::currentPath();
        }
        qDebug() << "Work dir                   :" << QDir::currentPath();
        qDebug() << "Binary path                :" << binPath;
        qDebug() << "Application root path      :" << m_rootPath;
        qDebug() << "Portable install           :" << m_isPortable;
        qDebug() << "<> Paths set.";
    }

    {  // network
        // The proxy Windows or the desktop is set to, the way a browser would go out.
        QNetworkProxyFactory::setUseSystemConfiguration(true);
        m_network = std::make_unique<QNetworkAccessManager>();
    }

#ifdef Q_OS_MACOS
    showFatalErrorMessage(tr("MacOS Not Supported"), tr("The updater does not support installations on MacOS"));
#endif

    // Inside an AppImage: its runtime sets APPIMAGE (the file) and APPDIR (where it is mounted, or unpacked with
    // --appimage-extract-and-run or on a system without FUSE), and the updater runs from under APPDIR. Mounts are
    // under /tmp/.mount_ unless TMPDIR says otherwise.
    const QString appDir = QProcessEnvironment::systemEnvironment().value(QStringLiteral("APPDIR"));
    const bool underAppDir =
        !appDir.isEmpty() && QDir(binPath).canonicalPath().startsWith(QDir(appDir).canonicalPath() + QLatin1Char('/'));
    if (binPath.startsWith("/tmp/.mount_") ||
        (underAppDir && !QProcessEnvironment::systemEnvironment().value(QStringLiteral("APPIMAGE")).isEmpty())) {
        m_isAppimage = true;
        m_appimagePath = QProcessEnvironment::systemEnvironment().value(QStringLiteral("APPIMAGE"));
        if (m_appimagePath.isEmpty()) {
            showFatalErrorMessage(tr("Unsupported Installation"),
                                  tr("Updater is running as misconfigured AppImage? ($APPIMAGE environment variable is missing)"));
        }
    }

    m_isFlatpak = DesktopServices::isFlatpak();

    QString prism_executable = FS::PathCombine(binPath, BuildConfig.LAUNCHER_APP_BINARY_NAME);
#if defined Q_OS_WIN32
    prism_executable.append(".exe");
#endif

    if (!QFileInfo(prism_executable).isFile()) {
        showFatalErrorMessage(tr("Unsupported Installation"), tr("The updater can not find the main executable."));
    }

    m_prismExecutable = prism_executable;

    auto prism_update_url = parser.value("update-url");
    if (prism_update_url.isEmpty())
        prism_update_url = BuildConfig.UPDATER_GITHUB_REPO;

    m_prismRepoUrl = QUrl::fromUserInput(prism_update_url);

    m_checkOnly = parser.isSet("check-only");
    m_forceUpdate = parser.isSet("force");
    m_printOnly = parser.isSet("list");
    auto user_version = parser.value("install-version");
    if (!user_version.isEmpty()) {
        m_userSelectedVersion = Version(user_version);
    }
    m_selectUI = parser.isSet("select-ui");
    m_allowDowngrade = parser.isSet("allow-downgrade");

    auto version = parser.value("prism-version");
    if (!version.isEmpty()) {
        if (version.contains('-')) {
            auto index = version.indexOf('-');
            m_prsimVersionChannel = version.mid(index + 1);
            version = version.left(index);
        } else {
            m_prsimVersionChannel = "stable";
        }
        auto version_parts = version.split('.');
        m_prismVersionMajor = version_parts.takeFirst().toInt();
        m_prismVersionMinor = version_parts.takeFirst().toInt();
        if (!version_parts.isEmpty())
            m_prismVersionPatch = version_parts.takeFirst().toInt();
        else
            m_prismVersionPatch = 0;
    }

    m_allowPreRelease = parser.isSet("pre-release");

    auto marker_file_path = QDir(m_rootPath).absoluteFilePath(".prism_launcher_updater_unpack.marker");
    auto marker_file = QFileInfo(marker_file_path);
    if (marker_file.exists()) {
        auto target_dir = QString::fromUtf8(FS::read(marker_file_path).value_or(QByteArray())).trimmed();
        if (target_dir.isEmpty()) {
            qWarning() << "Empty updater marker file contains no install target. making best guess of parent dir";
            target_dir = QDir(m_rootPath).absoluteFilePath("..");
        }

        QMetaObject::invokeMethod(this, [this, target_dir]() { moveAndFinishUpdate(target_dir); }, Qt::QueuedConnection);

    } else {
        QMetaObject::invokeMethod(this, &PrismUpdaterApp::loadReleaseList, Qt::QueuedConnection);
    }
}

PrismUpdaterApp::~PrismUpdaterApp()
{
    qDebug() << "updater shutting down";
    // Shut down logger by setting the logger function to nothing
    qInstallMessageHandler(nullptr);
}

void PrismUpdaterApp::fail(const QString& reason)
{
    qCritical() << qPrintable(reason);
    m_status = Failed;
    exit(1);
}

void PrismUpdaterApp::abort(const QString& reason)
{
    qCritical() << qPrintable(reason);
    m_status = Aborted;
    exit(2);
}

void PrismUpdaterApp::showFatalErrorMessage(const QString& title, const QString& content)
{
    m_status = Failed;
    auto msgBox = new QMessageBox();
    msgBox->setWindowTitle(title);
    msgBox->setText(content);
    msgBox->setStandardButtons(QMessageBox::Ok);
    msgBox->setDefaultButton(QMessageBox::Ok);
    msgBox->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextBrowserInteraction);
    msgBox->setIcon(QMessageBox::Critical);
    msgBox->setMinimumWidth(460);
    msgBox->adjustSize();
    msgBox->exec();
    exit(1);
}

void PrismUpdaterApp::run()
{
    qDebug() << "found" << m_releases.length() << "releases on github";
    qDebug() << "loading exe at" << m_prismExecutable;

    if (m_printOnly) {
        printReleases();
        m_status = Succeeded;
        return exit(0);
    }

    if (!loadPrismVersionFromExe(m_prismExecutable)) {
        m_prismVersion = BuildConfig.printableVersionString();
        m_prismVersionMajor = BuildConfig.VERSION_MAJOR;
        m_prismVersionMinor = BuildConfig.VERSION_MINOR;
        m_prismVersionPatch = BuildConfig.VERSION_PATCH;
        m_prsimVersionChannel = BuildConfig.VERSION_CHANNEL;
        m_prismGitCommit = BuildConfig.GIT_COMMIT;
    }
    m_status = Succeeded;

    qDebug() << "Executable reports as:" << m_prismBinaryName << "version:" << m_prismVersion;
    qDebug() << "Version major:" << m_prismVersionMajor;
    qDebug() << "Version minor:" << m_prismVersionMinor;
    qDebug() << "Version minor:" << m_prismVersionPatch;
    qDebug() << "Version channel:" << m_prsimVersionChannel;
    qDebug() << "Git Commit:" << m_prismGitCommit;

    auto latest = getLatestRelease();
    qDebug() << "Latest release" << latest.version;
    auto need_update = needUpdate(latest);

    if (m_checkOnly) {
        if (need_update) {
            QTextStream stdOutStream(stdout);
            stdOutStream << "Name: " << latest.name << "\n";
            stdOutStream << "Version: " << latest.tag_name << "\n";
            stdOutStream << "TimeStamp: " << latest.created_at.toString(Qt::ISODate) << "\n";
            stdOutStream << latest.body << "\n";
            stdOutStream.flush();

            return exit(100);
        } else {
            return exit(0);
        }
    }

    if (m_isFlatpak) {
        showFatalErrorMessage(tr("Updating flatpack not supported"), tr("Actions outside of checking if an update is available are not "
                                                                        "supported when running the flatpak version of Prism Launcher."));
        return;
    }
    if (m_isAppimage) {
        // Portal has closed for this, so whatever comes of it, Portal opens again.
        const bool result = !need_update || updateAppImage(latest);
        openAppImage();
        return exit(result ? 0 : 1);
    }

    if (need_update || m_forceUpdate || !m_userSelectedVersion.isEmpty()) {
        GitHubRelease update_release = latest;
        if (!m_userSelectedVersion.isEmpty()) {
            bool found = false;
            for (auto rls : m_releases) {
                if (rls.version == m_userSelectedVersion) {
                    found = true;
                    update_release = rls;
                    break;
                }
            }
            if (!found) {
                showFatalErrorMessage(
                    "No release for version!",
                    QString("Can not find a github release for specified version %1").arg(m_userSelectedVersion.toString()));
                return;
            }
        } else if (m_selectUI) {
            update_release = selectRelease();
            if (!update_release.isValid()) {
                showFatalErrorMessage("No version selected.", "No version was selected.");
                return;
            }
        }

        performUpdate(update_release);
    }

    exit(0);
}

/** Files an update archive must contain, and that an installed copy must end up
 *  with. Kept in one place so the check before installing and the check after
 *  installing can never drift apart.
 */
static QStringList requiredPayloadFiles()
{
    auto app_exe_name = BuildConfig.LAUNCHER_APP_BINARY_NAME;
    auto updater_exe_name = QStringLiteral("%1_updater").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME);
#if defined Q_OS_WIN32
    app_exe_name.append(".exe");
    updater_exe_name.append(".exe");
    return { app_exe_name, updater_exe_name, QStringLiteral("Qt6Core.dll"), QStringLiteral("platforms/qwindows.dll") };
#else
    return { QStringLiteral("bin/") + app_exe_name, QStringLiteral("bin/") + updater_exe_name };
#endif
}

/** Reads a manifest into a list of relative paths, dropping anything that would
 *  point outside the directory it belongs to.
 */
static QStringList readManifest(const QString& manifest_path)
{
    if (!QFileInfo(manifest_path).isFile())
        return {};
    const auto contents = FS::read(manifest_path);
    if (!contents) {
        return {};
    }
    return parseUpdateManifest(QString::fromUtf8(*contents));
}

void PrismUpdaterApp::moveAndFinishUpdate(QDir target)
{
    logUpdate("Finishing update process");

    logUpdate("Waiting 2 seconds for resources to free");
    this->thread()->sleep(2);

    auto manifest_path = FS::PathCombine(m_rootPath, "manifest.txt");

    auto app_dir = QDir(m_rootPath);

    // Read before anything is overwritten: what the old install shipped, so
    // files the new version no longer ships can be cleaned up afterwards.
    const QStringList previous_file_list = readManifest(target.absoluteFilePath("manifest.txt"));

    if (QFileInfo(manifest_path).isFile())
        logUpdate(tr("Reading manifest from %1").arg(manifest_path));
    QStringList file_list = readManifest(manifest_path);

    if (file_list.isEmpty()) {
        logUpdate(tr("Manifest empty, making best guess of the directory contents of %1").arg(m_rootPath));
        // Enumerate the extracted replacement, not the target: the target is
        // the thing being replaced, and listing it would install whatever the
        // old version happened to have rather than what the new one ships.
        auto entries = app_dir.entryInfoList(QDir::NoDotAndDotDot | QDir::Files | QDir::Dirs);
        for (auto entry : entries) {
            if (entry.fileName() == ".prism_launcher_updater_unpack.marker")
                continue;
            file_list.append(entry.fileName());
        }
    }
    logUpdate(tr("Installing the following to %1 :\n %2").arg(target.absolutePath()).arg(file_list.join(",\n  ")));

    bool error = false;

    QProgressDialog progress(tr("Installing from %1").arg(m_rootPath), "", 0, file_list.length());
    progress.setCancelButton(nullptr);
    progress.setMinimumWidth(400);
    progress.adjustSize();
    progress.show();
    QCoreApplication::processEvents();

    logUpdate(tr("Installing from %1").arg(m_rootPath));

    auto copy = [this, app_dir, target](QString to_install_file) {
        auto rel_path = app_dir.relativeFilePath(to_install_file);
        auto install_path = FS::PathCombine(target.absolutePath(), rel_path);
        logUpdate(tr("Installing %1 from %2").arg(install_path).arg(to_install_file));
        FS::ensureFilePathExists(install_path);
        auto result = FS::copy(to_install_file, install_path).overwrite(true)();
        if (!result) {
            logUpdate(tr("Failed copy %1 to %2").arg(to_install_file).arg(install_path));
            return true;
        }
        return false;
    };

    int i = 0;
    for (auto glob : file_list) {
        QDirIterator iter(m_rootPath, QStringList({ glob }), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
        progress.setValue(i);
        QCoreApplication::processEvents();
        if (!iter.hasNext() && !glob.isEmpty()) {
            if (auto file_info = QFileInfo(FS::PathCombine(m_rootPath, glob)); file_info.exists()) {
                error |= copy(file_info.absoluteFilePath());
            } else {
                logUpdate(tr("File doesn't exist, ignoring: %1").arg(FS::PathCombine(m_rootPath, glob)));
            }
        } else {
            while (iter.hasNext()) {
                error |= copy(iter.next());
            }
        }
        i++;
    }
    progress.setValue(i);
    QCoreApplication::processEvents();

    QProcess proc;
    auto app_exe_name = BuildConfig.LAUNCHER_APP_BINARY_NAME;
#if defined Q_OS_WIN32
    app_exe_name.append(".exe");

    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("__COMPAT_LAYER", "RUNASINVOKER");
    proc.setProcessEnvironment(env);
#else
    app_exe_name.prepend("bin/");
#endif

    auto app_exe_path = target.absoluteFilePath(app_exe_name);

    // The install is overwritten in place and never emptied first, so even a
    // half finished copy leaves a launcher that starts. Check anyway: a file
    // missing here means the archive was wrong, and what is sitting in its
    // place is the previous version's copy.
    for (const auto& required_file : requiredPayloadFiles()) {
        if (!QFileInfo(target.absoluteFilePath(required_file)).isFile()) {
            logUpdate(tr("The update did not install required file %1.").arg(required_file));
            error = true;
        }
    }

    if (!error) {
        // Drop files the previous version shipped and this one does not.
        for (const auto& stale_entry : previous_file_list) {
            if (file_list.contains(stale_entry))
                continue;
            const auto stale_path = target.absoluteFilePath(stale_entry);
            if (!QFileInfo(stale_path).isFile())
                continue;
            logUpdate(tr("Removing %1, which the new version no longer ships").arg(stale_path));
            FS::deletePath(stale_path);
        }
    }

    // The relaunched app reads these immediately, so settle them before it starts.
    if (error) {
        // Some of the new files landed and some did not. Put the backup back so
        // the user ends up on the version they already had, not a mixture.
        logUpdate(tr("There were errors installing the update. Restoring the previous version."));
        if (!restoreAppDirFromBackup(target.absolutePath()))
            logUpdate(tr("Failed to restore the previous version from backup."));
        FS::copy(m_updateLogPath, FS::PathCombine(m_dataPath, ".prism_launcher_update.fail")).overwrite(true)();
    } else {
        logUpdate(tr("Update succeeded."));
        FS::copy(m_updateLogPath, FS::PathCombine(m_dataPath, ".prism_launcher_update.success")).overwrite(true)();
    }
    FS::deletePath(FS::PathCombine(m_dataPath, ".prism_launcher_update.lock"));

    if (QFileInfo(app_exe_path).isFile()) {
        proc.setProgram(app_exe_path);
        if (!proc.startDetached())
            logUpdate(tr("Failed to relaunch %1: %2").arg(app_exe_path, proc.errorString()));
    } else {
        // Nothing left to start, which should be impossible now that the
        // install is never emptied. Tell the user where the pieces are.
        showFatalErrorMessage(tr("Update failed"),
                              tr("The launcher is missing from %1 after the update. A copy of the previous version is in a backup folder "
                                 "inside it, and the update log is at %2.")
                                  .arg(target.absolutePath(), m_updateLogPath));
    }

    exit(error ? 1 : 0);
}

void PrismUpdaterApp::printReleases()
{
    for (auto release : m_releases) {
        std::cout << release.name.toStdString() << " Version: " << release.tag_name.toStdString() << std::endl;
    }
}

// Portal releases are tagged with plain dotted versions like 1.0.1. The repo
// also carries the legacy "11.0.3-shared" release from before the fork got its
// own versioning; its tag would win every version comparison forever, so only
// purely numeric tags count as update candidates.
QList<GitHubRelease> PrismUpdaterApp::nonDraftReleases()
{
    QList<GitHubRelease> nonDraft;
    for (auto rls : m_releases) {
        if (rls.isValid() && !rls.draft && isUpdateCandidateTag(rls.tag_name))
            nonDraft.append(rls);
    }
    return nonDraft;
}

QList<GitHubRelease> PrismUpdaterApp::newerReleases()
{
    QList<GitHubRelease> newer;
    for (auto rls : nonDraftReleases()) {
        if (rls.version > m_prismVersion)
            newer.append(rls);
    }
    return newer;
}

GitHubRelease PrismUpdaterApp::selectRelease()
{
    QList<GitHubRelease> releases;

    if (m_allowDowngrade) {
        releases = nonDraftReleases();
    } else {
        releases = newerReleases();
    }

    if (releases.isEmpty())
        return {};

    SelectReleaseDialog dlg(Version(m_prismVersion), releases);
    auto result = dlg.exec();

    if (result == QDialog::Rejected) {
        return {};
    }
    GitHubRelease release = dlg.selectedRelease();

    return release;
}

QList<GitHubReleaseAsset> PrismUpdaterApp::validReleaseArtifacts(const GitHubRelease& release)
{
    QList<GitHubReleaseAsset> valid;

    qDebug() << "Selecting best asset from" << release.tag_name << "for platform" << BuildConfig.BUILD_ARTIFACT
             << "portable:" << m_isPortable;
    if (BuildConfig.BUILD_ARTIFACT.isEmpty())
        qWarning() << "Build platform is not set!";
    for (auto asset : release.assets) {
        if (asset.name.endsWith(".zsync")) {
            qDebug() << "Rejecting zsync file" << asset.name;
            continue;
        }
        if (asset.name.endsWith(".sha256") || asset.name.endsWith(".minisig") || asset.name.endsWith(".sig")) {
            qDebug() << "Rejecting checksum/signature file" << asset.name;
            continue;
        }
        if (!m_isAppimage && asset.name.toLower().endsWith("appimage")) {
            qDebug() << "Rejecting" << asset.name << "because it is an AppImage";
            continue;
        } else if (m_isAppimage && !asset.name.toLower().endsWith("appimage")) {
            qDebug() << "Rejecting" << asset.name << "because it is not an AppImage";
            continue;
        }
        auto asset_name = asset.name.toLower();
        auto [platform, platform_qt_ver] = StringUtils::splitFirst(BuildConfig.BUILD_ARTIFACT.toLower(), "-qt");
        auto system_is_arm = QSysInfo::buildCpuArchitecture().contains("arm64");
        auto asset_is_arm = asset_name.contains("arm64");

        bool for_platform = !platform.isEmpty() && asset_name.contains(platform);
        if (!for_platform) {
            qDebug() << "Rejecting" << asset.name << "because platforms do not match";
        }
        bool for_portable = asset_name.contains("portable");
        if (for_platform && asset_name.contains("legacy") && !platform.contains("legacy")) {
            qDebug() << "Rejecting" << asset.name << "because platforms do not match";
            for_platform = false;
        }
        if (for_platform && ((asset_is_arm && !system_is_arm) || (!asset_is_arm && system_is_arm))) {
            qDebug() << "Rejecting" << asset.name << "because architecture does not match";
            for_platform = false;
        }
        // Portal updates from the zip archive even on non-portable installs;
        // the generic archive install path handles it the same way it does on
        // other platforms. The Setup.exe published alongside is for first-time
        // installs only, and is skipped here because its name deliberately
        // leaves out the build artifact.

        static const QRegularExpression s_qtPattern("-qt(\\d+)");
        auto qt_match = s_qtPattern.match(asset_name);
        if (for_platform && qt_match.hasMatch()) {
            if (platform_qt_ver.isEmpty() || platform_qt_ver.toInt() != qt_match.captured(1).toInt()) {
                qDebug() << "Rejecting" << asset.name << "because it is not for the correct qt version" << platform_qt_ver.toInt() << "vs"
                         << qt_match.captured(1).toInt();
                for_platform = false;
            }
        }

        if (((m_isPortable && for_portable) || (!m_isPortable && !for_portable)) && for_platform) {
            qDebug() << "Accepting" << asset.name;
            valid.append(asset);
        }
    }
    return valid;
}

GitHubReleaseAsset PrismUpdaterApp::selectAsset(const QList<GitHubReleaseAsset>& assets)
{
    SelectReleaseAssetDialog dlg(assets);
    auto result = dlg.exec();

    if (result == QDialog::Rejected) {
        return {};
    }

    GitHubReleaseAsset asset = dlg.selectedAsset();
    return asset;
}

void PrismUpdaterApp::performUpdate(const GitHubRelease& release)
{
    m_install_release = release;
    qDebug() << "Updating to" << release.tag_name;
    auto valid_assets = validReleaseArtifacts(release);
    qDebug() << "valid release assets:" << valid_assets;

    GitHubReleaseAsset selected_asset;
    if (valid_assets.isEmpty()) {
        return showFatalErrorMessage(
            tr("No Valid Release Assets"),
            tr("Github release %1 has no valid assets for this platform: %2")
                .arg(release.tag_name)
                .arg(tr("%1 portable: %2").arg(BuildConfig.BUILD_ARTIFACT).arg(m_isPortable ? tr("yes") : tr("no"))));
    } else if (valid_assets.length() > 1) {
        selected_asset = selectAsset(valid_assets);
    } else {
        selected_asset = valid_assets.takeFirst();
    }

    if (!selected_asset.isValid()) {
        return showFatalErrorMessage(tr("No version selected."), tr("No version was selected."));
    }

    qDebug() << "will install" << selected_asset;
    auto file = downloadAsset(selected_asset);
    if (file.filePath().isEmpty())
        return;  // what went wrong is already on screen
    if (!file.exists()) {
        return showFatalErrorMessage(tr("Download Failed"), tr("The update download failed, so nothing was installed. Your launcher is "
                                                               "unchanged. Check your connection and try again."));
    }

    if (!verifyAssetChecksum(release, selected_asset, file))
        return;  // a fatal error message is already up

    performInstall(file);
}

bool PrismUpdaterApp::verifyAssetChecksum(const GitHubRelease& release, const GitHubReleaseAsset& asset, const QFileInfo& file)
{
    // Since 1.0.8 the release description carries the sha256 of every
    // download in a hidden comment, and after 2.2.0 in a visible list too
    // (see ReleaseChecksum.h). Older releases
    // published a "<asset>.sha256" file beside each download instead. Either
    // way the downloaded file has to match before anything is installed.
    QString expected = releaseBodyChecksum(release.body, asset.name);
    if (expected.isEmpty()) {
        GitHubReleaseAsset checksum_asset;
        for (const auto& candidate : release.assets) {
            if (candidate.name.compare(asset.name + ".sha256", Qt::CaseInsensitive) == 0) {
                checksum_asset = candidate;
                break;
            }
        }
        if (!checksum_asset.isValid()) {
            logUpdate(tr("Release publishes no checksum for %1; not installing it.").arg(asset.name));
            showFatalErrorMessage(tr("Update Not Installed"),
                                  tr("This release does not say what %1 should contain, so there is no way to check the download. "
                                     "Nothing was installed and your launcher is unchanged.\n\n"
                                     "Download the update from the releases page instead.")
                                      .arg(asset.name));
            return false;
        }

        auto checksum_file = downloadAsset(checksum_asset);
        if (checksum_file.filePath().isEmpty())
            return false;  // what went wrong is already on screen
        if (!checksum_file.exists()) {
            showFatalErrorMessage(tr("Download Failed"), tr("The checksum of the update could not be downloaded, so nothing was installed. "
                                                             "Check your connection and try again."));
            return false;
        }
        // Accept both bare-hash files and the "hash  filename" sha256sum format.
        expected = QString::fromUtf8(FS::read(checksum_file.absoluteFilePath()).value_or(QByteArray())).trimmed().section(' ', 0, 0).toLower();
        if (expected.isEmpty()) {
            showFatalErrorMessage(tr("Download Failed"), tr("The checksum of the update came down empty, so nothing was installed. "
                                                             "Check your connection and try again."));
            return false;
        }
    }

    QFile payload(file.absoluteFilePath());
    if (!payload.open(QIODevice::ReadOnly)) {
        showFatalErrorMessage(tr("Update Failed"), tr("Could not open the downloaded update for verification."));
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&payload);
    const QString actual = QString::fromLatin1(hash.result().toHex()).toLower();

    if (expected.isEmpty() || actual != expected) {
        showFatalErrorMessage(tr("Update Rejected"),
                              tr("The downloaded update does not match the checksum published with the release.\n\n"
                                 "Expected: %1\n"
                                 "Got: %2\n\n"
                                 "Nothing was installed. This can mean a corrupted download or a tampered release.")
                                  .arg(expected, actual));
        return false;
    }
    logUpdate(tr("Checksum verified for %1.").arg(asset.name));
#ifdef Q_OS_WIN
    return verifySignature(release, asset, file.size(), actual);
#else
    return true;  // only Portal's Windows releases are signed
#endif
}

#ifdef Q_OS_WIN
bool PrismUpdaterApp::verifySignature(const GitHubRelease& release, const GitHubReleaseAsset& asset, qint64 size, const QString& sha256)
{
    // The checksum above is from the same page as the download, so it says no more than that it arrived whole.
    // That it is Portal's is said by the signed list of its files, or by the engine's own list of the zips from
    // before there were signatures.
    const QString page = QStringLiteral("https://github.com/Portal-Launcher/PortalLauncher/releases");
#if __has_include(<portal/update.h>)
    std::array<QByteArray, 2> parts;  // the list, and its signatures
    const std::array<QString, 2> names = { QStringLiteral("portal-files.json"), QStringLiteral("portal-files.json.sig") };
    for (size_t i = 0; i < names.size(); i++) {
        const auto found = std::ranges::find_if(release.assets, [&](const GitHubReleaseAsset& one) { return one.name == names.at(i); });
        if (found == release.assets.end())
            continue;
        const QFileInfo fetched = downloadAsset(*found);
        if (fetched.filePath().isEmpty())
            return false;  // what went wrong is already on screen
        parts.at(i) = FS::read(fetched.absoluteFilePath()).value_or(QByteArray());
        QFile::remove(fetched.absoluteFilePath());
        if (parts.at(i).isEmpty()) {
            showFatalErrorMessage(tr("Download Failed"), tr("Part of the update could not be read, so nothing was installed. Your launcher is "
                                                            "unchanged. Check your connection and try again."));
            return false;
        }
    }
    const auto word = portal::update::vouchedFor({ .version = release.tag_name.toStdString(),
                                                   .name = asset.name.toStdString(),
                                                   .size = static_cast<uint64_t>(size),
                                                   .sha256 = sha256.toStdString() },
                                                 parts.at(0).toStdString(), parts.at(1).toStdString());
    if (word) {
        logUpdate(tr("%1 is signed by Portal.").arg(asset.name));
        return true;
    }
    logUpdate(tr("Not installing %1: %2").arg(asset.name, QString::fromStdString(word.error().code + ' ' + word.error().detail)));
    showFatalErrorMessage(tr("Update Not Installed"),
                          tr("%1 Your launcher is unchanged.\n\nYou can get Portal from its releases page: %2")
                              .arg(QString::fromStdString(word.error().message), page));
#else
    Q_UNUSED(release)
    Q_UNUSED(size)
    Q_UNUSED(sha256)
    logUpdate(tr("This build cannot check who made %1; not installing it.").arg(asset.name));
    showFatalErrorMessage(tr("Update Not Installed"), tr("This build of Portal cannot check who made the download, so nothing was installed and your launcher is "
                                                         "unchanged.\n\nYou can get Portal from its releases page: %1")
                                                          .arg(page));
#endif
    return false;
}
#endif

QFileInfo PrismUpdaterApp::downloadAsset(const GitHubReleaseAsset& asset)
{
    auto temp_dir = QDir::tempPath();
    auto file_url = QUrl(asset.browser_download_url);
    auto out_file_path = FS::PathCombine(temp_dir, file_url.fileName());

    // A file left by an earlier attempt must never pass for this download.
    if (QFileInfo::exists(out_file_path) && !QFile::remove(out_file_path)) {
        logUpdate(tr("Could not remove the earlier download at %1").arg(out_file_path));
        showFatalErrorMessage(tr("Download Failed"), tr("An earlier download of the update at %1 could not be removed, so nothing was "
                                                         "installed. Delete it, then try again.")
                                                          .arg(QDir::toNativeSeparators(out_file_path)));
        return {};
    }

    qDebug() << "downloading" << file_url << "to" << out_file_path;
    auto download = Net::Request::makeFile(file_url, out_file_path);
    download->setNetwork(m_network.get());
    auto progress_dialog = ProgressDialog();
    progress_dialog.adjustSize();

    progress_dialog.execWithTask(download.get());

    if (!download->wasSuccessful()) {
        const QString reason = download->failReason();
        logUpdate(tr("Download of %1 failed: %2").arg(file_url.toString(), reason));
        QFile::remove(out_file_path);
        showFatalErrorMessage(tr("Download Failed"), tr("The update download failed, so nothing was installed. Your launcher is unchanged.\n\n%1")
                                                         .arg(reason.isEmpty() ? tr("Check your connection and try again.") : reason));
        return {};
    }
    qDebug() << "download complete";

    QFileInfo out_file(out_file_path);
    return out_file;
}

bool PrismUpdaterApp::updateAppImage(const GitHubRelease& release)
{
    const auto notUpdated = [this](const QString& text) {
        logUpdate(text);
        QMessageBox box(QMessageBox::Warning, tr("Portal was not updated"), text, QMessageBox::Ok);
        box.setTextInteractionFlags(Qt::TextSelectableByMouse);
        box.exec();
        return false;
    };
    const QFileInfo image(m_appimagePath);
    // The new version is made beside this file and then takes its name.
    if (!QFileInfo(image.absolutePath()).isWritable()) {
        return notUpdated(tr("Portal has no permission to change files in %1, so it could not be updated there. Move Portal's file to a "
                             "folder of your own and update it again.")
                              .arg(QDir::toNativeSeparators(image.absolutePath())));
    }

    // The files of exactly this release, so a beta or a chosen version works too.
    const QString kind = QStringLiteral("-%1.appimage").arg(QSysInfo::buildCpuArchitecture().contains("arm64") ? "aarch64" : "x86_64");
    GitHubReleaseAsset whole;
    GitHubReleaseAsset parts;
    for (const auto& asset : release.assets) {
        if (asset.name.endsWith(kind, Qt::CaseInsensitive))
            whole = asset;
        else if (asset.name.endsWith(kind + QStringLiteral(".zsync"), Qt::CaseInsensitive))
            parts = asset;
    }
    if (!whole.isValid() || !parts.isValid())
        return notUpdated(tr("Portal %1 has no download for this computer yet. Try again later.").arg(release.tag_name));
    const QString expected = releaseBodyChecksum(release.body, whole.name);
    if (expected.isEmpty())
        return notUpdated(tr("Portal %1 does not say what its download should contain, so there is no way to check it. Nothing was changed.")
                              .arg(release.tag_name));

    // The AppImage carries the update tool (package/linux), beside the launcher
    QString tool = FS::PathCombine(m_rootPath, "bin", "appimageupdatetool.AppImage");
    if (const QString appDir = qEnvironmentVariable("APPDIR"); !QFileInfo(tool).isFile() && !appDir.isEmpty())
        tool = FS::PathCombine(appDir, "bin", "appimageupdatetool.AppImage");
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const char* const mine : { "APPDIR", "APPIMAGE", "ARGV0", "OWD", "LD_LIBRARY_PATH", "LD_PRELOAD" })
        environment.remove(QString::fromLatin1(mine));
    auto toolEnvironment = environment;
    // An AppImage inside an AppImage: unpacked, it needs nothing from the system.
    toolEnvironment.insert(QStringLiteral("APPIMAGE_EXTRACT_AND_RUN"), QStringLiteral("1"));

    QProgressDialog dialog(tr("Getting Portal %1").arg(release.tag_name), tr("Cancel"), 0, 100);
    dialog.setWindowTitle(tr("Updating Portal"));
    dialog.setMinimumWidth(420);
    dialog.setMinimumDuration(0);
    dialog.setAutoClose(false);
    dialog.setAutoReset(false);
    dialog.setValue(0);

    QProcess process;
    process.setProcessEnvironment(toolEnvironment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    QByteArray said;
    connect(&process, &QProcess::readyRead, &dialog, [&process, &dialog, &said] {
        said += process.readAll();
        static const QRegularExpression s_percent(QStringLiteral("([0-9]+)(?:\\.[0-9]+)?% done"));
        auto all = s_percent.globalMatch(QString::fromUtf8(said.right(400)));
        while (all.hasNext())
            dialog.setValue(std::min(all.next().captured(1).toInt(), 99));
    });
    QEventLoop waiting;
    connect(&process, &QProcess::finished, &waiting, &QEventLoop::quit);
    connect(&process, &QProcess::errorOccurred, &waiting, [&waiting](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            waiting.quit();
    });
    bool cancelled = false;
    connect(&dialog, &QProgressDialog::canceled, &process, [&process, &cancelled] {
        cancelled = true;
        process.kill();
    });
    process.start(tool, { QStringLiteral("--overwrite"), QStringLiteral("--update-info"),
                          QStringLiteral("zsync|") + parts.browser_download_url, image.absoluteFilePath() });
    waiting.exec();
    dialog.hide();
    logUpdate(QString::fromUtf8(said.right(4000)));

    // The tool keeps the file it replaced under this name.
    const QString before = image.absoluteFilePath() + QStringLiteral(".zs-old");
    const auto putBack = [&] {
        if (QFileInfo(before).isFile()) {
            QFile::remove(image.absoluteFilePath());
            QFile::rename(before, image.absoluteFilePath());
        }
    };
    if (cancelled) {
        putBack();
        return false;
    }
    if (process.error() == QProcess::FailedToStart || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        putBack();
        return notUpdated(tr("The new version could not be downloaded, so Portal is unchanged. Check your connection and try again."));
    }
    QFile made(image.absoluteFilePath());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const bool same = made.open(QIODevice::ReadOnly) && hash.addData(&made) && QString::fromLatin1(hash.result().toHex()) == expected;
    made.close();
    if (!same) {
        putBack();
        return notUpdated(tr("The download does not match what Portal %1 should contain, so it was not used. Portal is unchanged.")
                              .arg(release.tag_name));
    }
    made.setPermissions(made.permissions() | QFileDevice::ExeOwner | QFileDevice::ReadOwner);
    QFile::remove(before);
    logUpdate(tr("Portal %1 is in place.").arg(release.tag_name));
    return true;
}

void PrismUpdaterApp::openAppImage()
{
    QProcess portal;
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const char* const mine : { "APPDIR", "APPIMAGE", "ARGV0", "OWD", "LD_LIBRARY_PATH", "LD_PRELOAD" })
        environment.remove(QString::fromLatin1(mine));
    portal.setProcessEnvironment(environment);
    portal.setProgram(m_appimagePath);
    const QString usual = QDir(FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), "..")).absolutePath();
    if (QDir(m_dataPath).absolutePath() != usual)
        portal.setArguments({ QStringLiteral("--dir"), QDir(m_dataPath).absolutePath() });
    // Not from inside the file that is being left.
    portal.setWorkingDirectory(QDir::homePath());
    if (!portal.startDetached())
        logUpdate(tr("Portal could not be opened again: %1").arg(portal.errorString()));
}

void PrismUpdaterApp::clearUpdateLog()
{
    FS::deletePath(m_updateLogPath);
}

void PrismUpdaterApp::logUpdate(const QString& msg)
{
    qDebug() << qUtf8Printable(msg);
    TRY_OR_LOG(FS::append(m_updateLogPath, QStringLiteral("%1\n").arg(msg).toUtf8()))
}

std::tuple<QDateTime, QString, QString, QString, QString> read_lock_File(const QString& path)
{
    auto contents = QString::fromUtf8(FS::read(path).value_or(QByteArray()));
    auto lines = contents.split('\n');

    QDateTime timestamp;
    QString from, to, target, data_path;
    for (auto line : lines) {
        auto index = line.indexOf("=");
        if (index < 0)
            continue;
        auto left = line.left(index);
        auto right = line.mid(index + 1);
        if (left.toLower() == "timestamp") {
            timestamp = QDateTime::fromString(right, Qt::ISODate);
        } else if (left.toLower() == "from") {
            from = right;
        } else if (left.toLower() == "to") {
            to = right;
        } else if (left.toLower() == "target") {
            target = right;
        } else if (left.toLower() == "data_path") {
            data_path = right;
        }
    }
    return std::make_tuple(timestamp, from, to, target, data_path);
}

bool write_lock_file(const QString& path, QDateTime timestamp, QString from, QString to, QString target, QString data_path)
{
    auto res = FS::write(path, QStringLiteral("TIMESTAMP=%1\nFROM=%2\nTO=%3\nTARGET=%4\nDATA_PATH=%5\n")
                                   .arg(timestamp.toString(Qt::ISODate))
                                   .arg(from)
                                   .arg(to)
                                   .arg(target)
                                   .arg(data_path)
                                   .toUtf8());
    if (!res) {
        qWarning() << "Error writing lockfile:" << res.error();
        return false;
    }
    return true;
}

void PrismUpdaterApp::performInstall(QFileInfo file)
{
    qDebug() << "starting install";
    auto update_lock_path = FS::PathCombine(m_dataPath, ".prism_launcher_update.lock");
    QFileInfo update_lock(update_lock_path);
    if (update_lock.exists()) {
        auto [timestamp, from, to, target, data_path] = read_lock_File(update_lock_path);
        auto msg = tr("Update already in progress\n");
        auto infoMsg =
            tr("This installation has a update lock file present at: %1\n"
               "\n"
               "Timestamp: %2\n"
               "Updating from version %3 to %4\n"
               "Target install path: %5\n"
               "Data Path: %6"
               "\n"
               "This likely means that a previous update attempt failed. Please ensure your installation is in working order before "
               "proceeding.\n"
               "Check the Prism Launcher updater log at: \n"
               "%7\n"
               "for details on the last update attempt.\n"
               "\n"
               "To overwrite this lock and proceed with this update anyway, select \"Ignore\" below.")
                .arg(update_lock_path)
                .arg(timestamp.toString(Qt::ISODate), from, to, target, data_path)
                .arg(m_updateLogPath);
        QMessageBox msgBox;
        msgBox.setText(msg);
        msgBox.setInformativeText(infoMsg);
        msgBox.setStandardButtons(QMessageBox::Ignore | QMessageBox::Cancel);
        msgBox.setDefaultButton(QMessageBox::Cancel);
        msgBox.setMinimumWidth(460);
        msgBox.adjustSize();
        switch (msgBox.exec()) {
            case QMessageBox::AcceptRole:
                break;
            case QMessageBox::RejectRole:
                [[fallthrough]];
            default:
                return showFatalErrorMessage(tr("Update Aborted"), tr("The update attempt was aborted"));
        }
    }
    clearUpdateLog();

    auto changelog_path = FS::PathCombine(m_dataPath, ".prism_launcher_update.changelog");
    TRY_OR_LOG(FS::write(changelog_path, m_install_release.body.toUtf8()))

    logUpdate(tr("Updating from %1 to %2").arg(m_prismVersion).arg(m_install_release.tag_name));
    if (m_isPortable || file.fileName().endsWith(".zip") || file.fileName().endsWith(".tar.gz")) {
        write_lock_file(update_lock_path, QDateTime::currentDateTime(), m_prismVersion, m_install_release.tag_name, m_rootPath, m_dataPath);
        logUpdate(tr("Updating portable install at %1").arg(m_rootPath));
        unpackAndInstall(file);
    } else {
        logUpdate(tr("Running installer file at %1").arg(file.absoluteFilePath()));
        QProcess proc = QProcess();
#if defined Q_OS_WIN
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("__COMPAT_LAYER", "RUNASINVOKER");
        proc.setProcessEnvironment(env);
#endif
        proc.setProgram(file.absoluteFilePath());
        bool result = proc.startDetached();
        logUpdate(tr("Process start result: %1").arg(result ? tr("yes") : tr("no")));
        exit(result ? 0 : 1);
    }
}

void PrismUpdaterApp::unpackAndInstall(QFileInfo archive)
{
    // performInstall left the lock for this attempt. Every way out that leaves the install as it was
    // takes it away again, or the next update would be told one is still going on.
    const auto releaseLock = [this] { FS::deletePath(FS::PathCombine(m_dataPath, ".prism_launcher_update.lock")); };
    if (auto loc = unpackArchive(archive)) {
        QStringList missing_payload;
        for (const auto& required_file : requiredPayloadFiles()) {
            if (!QFileInfo(loc->absoluteFilePath(required_file)).isFile())
                missing_payload.append(required_file);
        }
        if (!missing_payload.isEmpty()) {
            logUpdate(tr("Downloaded archive is missing required files (%1); existing install was not changed.")
                          .arg(missing_payload.join(", ")));
            releaseLock();
            showFatalErrorMessage(tr("Invalid update archive"),
                                  tr("The downloaded update is missing required launcher files. Your existing installation was left untouched."));
            return;
        }

        logUpdate(tr("Backing up install"));
        backupAppDir();

        auto marker_file_path = loc.value().absoluteFilePath(".prism_launcher_updater_unpack.marker");
        TRY_OR_LOG(FS::write(marker_file_path, m_rootPath.toUtf8()))

        QProcess proc = QProcess();

        auto exe_name = QStringLiteral("%1_updater").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME);
#if defined Q_OS_WIN32
        exe_name.append(".exe");

        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("__COMPAT_LAYER", "RUNASINVOKER");
        proc.setProcessEnvironment(env);
#else
        exe_name.prepend("bin/");
#endif

        auto new_updater_path = loc.value().absoluteFilePath(exe_name);
        logUpdate(tr("Starting new updater at '%1'").arg(new_updater_path));
        if (!proc.startDetached(new_updater_path, { "-d", m_dataPath }, loc.value().absolutePath())) {
            logUpdate(tr("Failed to launch '%1' %2").arg(new_updater_path).arg(proc.errorString()));
            releaseLock();
            showFatalErrorMessage(tr("Update failed"),
                                  tr("The updater could not hand over to the downloaded copy, so nothing was installed. Your launcher is "
                                     "unchanged; try again or reinstall from the releases page."));
            return exit(10);
        }
        return exit();  // up to the new updater now
    }
    releaseLock();  // unpackArchive has already said what went wrong
    return exit(1);  // unpack failure
}

void PrismUpdaterApp::backupAppDir()
{
    auto manifest_path = FS::PathCombine(m_rootPath, "manifest.txt");
    QFileInfo manifest(manifest_path);

    QStringList file_list;
    if (manifest.isFile()) {
        // load manifest from file

        logUpdate(tr("Reading manifest from %1").arg(manifest.absoluteFilePath()));
        if (const auto contents = FS::read(manifest.absoluteFilePath())) {
            for (const auto& file : QString::fromUtf8(*contents).split('\n')) {
                file_list.append(file.trimmed());
            }
        }
    }

    if (file_list.isEmpty()) {
        // best guess
        if (BuildConfig.BUILD_ARTIFACT.toLower().contains("linux")) {
            file_list.append({ BuildConfig.LAUNCHER_NAME,
                               // the name up to 2.0.1
                               "PrismLauncher", "bin", "share", "lib" });
        } else {  // windows by process of elimination
            file_list.append({
                "jars",
                QString("%1.exe").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME),
                QString("%1_filelink.exe").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME),
                QString("%1_updater.exe").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME),
                // names up to 2.0.1
                "prismlauncher.exe",
                "prismlauncher_filelink.exe",
                "prismlauncher_updater.exe",
                "qtlogging.ini",
                "imageformats",
                "iconengines",
                "platforms",
                "styles",
                "tls",
                "qt.conf",
                "Qt*.dll",
            });
        }
        logUpdate("manifest.txt empty or missing. making best guess at files to back up.");
    }
    logUpdate(tr("Backing up:\n  %1").arg(file_list.join(",\n  ")));
    static const QRegularExpression s_replaceRegex("[" + QRegularExpression::escape("\\/:*?\"<>|") + "]");
    auto app_dir = QDir(m_rootPath);
    auto backup_dir =
        FS::PathCombine(app_dir.absolutePath(),
                        QStringLiteral("backup_") + QString(m_prismVersion).replace(s_replaceRegex, QString("_")) + "-" + m_prismGitCommit);
    // Backups are full copies of the install and nothing else prunes them.
    for (const auto& stale_backup : app_dir.entryInfoList({ QStringLiteral("backup_*") }, QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (stale_backup.absoluteFilePath() == backup_dir)
            continue;
        logUpdate(tr("Removing older backup %1").arg(stale_backup.absoluteFilePath()));
        FS::deletePath(stale_backup.absoluteFilePath());
    }
    FS::ensureFolderPathExists(backup_dir);
    auto backup_marker_path = FS::PathCombine(m_dataPath, ".prism_launcher_update_backup_path.txt");
    TRY_OR_LOG(FS::write(backup_marker_path, backup_dir.toUtf8()))

    QProgressDialog progress(tr("Backing up install at %1").arg(m_rootPath), "", 0, file_list.length());
    progress.setCancelButton(nullptr);
    progress.setMinimumWidth(400);
    progress.adjustSize();
    progress.show();
    QCoreApplication::processEvents();

    logUpdate(tr("Backing up install at %1").arg(m_rootPath));

    // Copy only. The old install stays exactly where it is and gets overwritten
    // file by file later, so there is never a moment where the launcher is gone.
    auto copy = [this, app_dir, backup_dir](QString to_bak_file) {
        auto rel_path = app_dir.relativeFilePath(to_bak_file);
        auto bak_path = FS::PathCombine(backup_dir, rel_path);
        logUpdate(tr("Backing up %1").arg(to_bak_file));
        FS::ensureFilePathExists(bak_path);
        if (!FS::copy(to_bak_file, bak_path).overwrite(true)())
            logUpdate(tr("Failed to backup %1 to %2").arg(to_bak_file).arg(bak_path));
    };

    int i = 0;
    for (auto glob : file_list) {
        QDirIterator iter(app_dir.absolutePath(), QStringList({ glob }), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
        progress.setValue(i);
        QCoreApplication::processEvents();
        if (!iter.hasNext() && !glob.isEmpty()) {
            if (auto file_info = QFileInfo(FS::PathCombine(app_dir.absolutePath(), glob)); file_info.exists()) {
                copy(file_info.absoluteFilePath());
            } else {
                logUpdate(tr("File doesn't exist, ignoring: %1").arg(FS::PathCombine(app_dir.absolutePath(), glob)));
            }
        } else {
            while (iter.hasNext()) {
                copy(iter.next());
            }
        }
        i++;
    }
    progress.setValue(i);
    QCoreApplication::processEvents();
}

bool PrismUpdaterApp::restoreAppDirFromBackup(const QString& targetPath)
{
    const auto backup_marker_path = FS::PathCombine(m_dataPath, ".prism_launcher_update_backup_path.txt");
    QFileInfo backup_marker(backup_marker_path);
    if (!backup_marker.isFile()) {
        logUpdate(tr("No update backup marker exists at %1").arg(backup_marker_path));
        return false;
    }

    QString backup_dir;
    if (const auto marker = FS::read(backup_marker_path)) {
        backup_dir = QString::fromUtf8(*marker).trimmed();
    } else {
        logUpdate(tr("Could not read update backup marker: %1").arg(marker.error()));
        return false;
    }
    if (!QDir(backup_dir).exists()) {
        logUpdate(tr("Update backup directory does not exist: %1").arg(backup_dir));
        return false;
    }

    const auto restore_target = targetPath.isEmpty() ? m_rootPath : targetPath;
    logUpdate(tr("Restoring previous install from %1 to %2").arg(backup_dir, restore_target));
    return FS::copy(backup_dir, restore_target).overwrite(true)();
}

std::optional<QDir> PrismUpdaterApp::unpackArchive(QFileInfo archive)
{
    auto temp_extract_path = FS::PathCombine(m_dataPath, "prism_launcher_update_release");
    // Leftovers from an earlier attempt would otherwise be handed to the next
    // updater as if they were part of this release. Failing to clear them is not
    // fatal on its own: the extraction below overwrites them and the payload
    // check afterwards catches anything that is actually broken.
    if (QDir(temp_extract_path).exists() && !FS::deleteContents(temp_extract_path))
        logUpdate(tr("Could not fully clear the previous update extraction at %1, continuing anyway").arg(temp_extract_path));
    FS::ensureFolderPathExists(temp_extract_path);
    auto tmp_extract_dir = QDir(temp_extract_path);

    auto result = MMCZip::extractDir(archive.absoluteFilePath(), tmp_extract_dir.absolutePath(), ArchiveRules::Source::OwnUpdate);
    if (result) {
        logUpdate(tr("Extracted the following to \"%1\":\n  %2").arg(tmp_extract_dir.absolutePath()).arg(result->join("\n  ")));
    } else {
        logUpdate(tr("Failed to extract %1 to %2").arg(archive.absoluteFilePath()).arg(tmp_extract_dir.absolutePath()));
        logUpdate(result.error());
        showFatalErrorMessage("Failed to extract archive",
                              tr("Failed to extract %1 to %2").arg(archive.absoluteFilePath()).arg(tmp_extract_dir.absolutePath()));
        return std::nullopt;
    }

    return tmp_extract_dir;
}

bool PrismUpdaterApp::loadPrismVersionFromExe(const QString& exe_path)
{
    QProcess proc = QProcess();
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.setReadChannel(QProcess::StandardOutput);
    proc.start(exe_path, { "--version" });
    if (!proc.waitForStarted(5000)) {
        showFatalErrorMessage(tr("Failed to Check Version"), tr("Failed to launch child process to read version."));
        return false;
    }  // wait 5 seconds to start
    if (!proc.waitForFinished(5000)) {
        showFatalErrorMessage(tr("Failed to Check Version"), tr("Child launcher process failed."));
        return false;
    }
    auto out = proc.readAllStandardOutput();
    auto lines = out.split('\n');
    lines.removeAll("");
    if (lines.length() < 2)
        return false;
    else if (lines.length() > 2) {
        auto line1 = lines.takeLast();
        auto line2 = lines.takeLast();
        lines = { line2, line1 };
    }
    auto first = lines.takeFirst();
    auto first_parts = first.split(' ');
    if (first_parts.length() < 2)
        return false;
    m_prismBinaryName = first_parts.takeFirst();
    auto version = first_parts.takeFirst().trimmed();
    m_prismVersion = version;
    if (version.contains('-')) {
        auto index = version.indexOf('-');
        m_prsimVersionChannel = version.mid(index + 1);
        version = version.left(index);
    } else {
        m_prsimVersionChannel = "stable";
    }
    auto version_parts = version.split('.');
    if (version_parts.length() < 2)
        return false;
    m_prismVersionMajor = version_parts.takeFirst().toInt();
    m_prismVersionMinor = version_parts.takeFirst().toInt();
    if (!version_parts.isEmpty())
        m_prismVersionPatch = version_parts.takeFirst().toInt();
    else
        m_prismVersionPatch = 0;
    m_prismGitCommit = lines.takeFirst().simplified();
    return true;
}

void PrismUpdaterApp::loadReleaseList()
{
    auto github_repo = m_prismRepoUrl;
    if (github_repo.host() != "github.com")
        return fail("updating from a non github url is not supported");

    auto path_parts = github_repo.path().split('/');
    path_parts.removeFirst();  // empty segment from leading /
    auto repo_owner = path_parts.takeFirst();
    auto repo_name = path_parts.takeFirst();
    auto api_url = QString("https://api.github.com/repos/%1/%2/releases").arg(repo_owner, repo_name);

    qDebug() << "Fetching release list from" << api_url;

    downloadReleasePage(api_url, 1);
}

void PrismUpdaterApp::downloadReleasePage(const QString& api_url, int page, int attempt)
{
    // GitHub hands out the odd 5xx from its edge; one bad second should not turn
    // into "update check failed" in the user's face.
    constexpr int max_attempts = 3;
    int per_page = 30;
    auto page_url = QString("%1?per_page=%2&page=%3").arg(api_url).arg(QString::number(per_page)).arg(QString::number(page));
    auto [download, response] = Net::Request::makeByteArray(page_url);
    download->setNetwork(m_network.get());
    m_current_url = page_url;

    auto github_api_headers = std::make_unique<Net::RawHeaderProxy>();
    github_api_headers->addHeaders({
        { "Accept", "application/vnd.github+json" },
        { "X-GitHub-Api-Version", "2022-11-28" },
    });
    download->addHeaderProxy(std::move(github_api_headers));

    connect(download.get(), &Net::Request::succeeded, this, [this, response, per_page, api_url, page]() {
        auto num_found = parseReleasePage(response);
        if (!num_found) {
            fail(QString("Failed to parse releases from github: %1\n%2").arg(num_found.error(), QString::fromUtf8(*response)));
        } else if (!(num_found.value() < per_page)) {  // there may be more, fetch next page
            downloadReleasePage(api_url, page + 1);
        } else {
            run();
        }
    });
    connect(download.get(), &Net::Request::failed, this, [this, api_url, page, attempt](QString reason) {
        if (attempt + 1 >= max_attempts)
            return downloadError(reason);
        const int delay_ms = 1500 * (attempt + 1);
        qWarning() << "Release list request failed:" << qPrintable(reason) << "- retrying in" << delay_ms << "ms";
        QTimer::singleShot(delay_ms, this, [this, api_url, page, attempt]() { downloadReleasePage(api_url, page, attempt + 1); });
    });

    m_current_task.reset(download);
    connect(download.get(), &Net::Request::finished, this, [this]() {
        qDebug() << "Download" << m_current_task->getUid().toString() << "finished";
    });

    QCoreApplication::processEvents();

    QMetaObject::invokeMethod(download.get(), &Task::start, Qt::QueuedConnection);
}

Result<int> PrismUpdaterApp::parseReleasePage(const QByteArray* response)
{
    if (response->isEmpty()) {  // empty page
        return 0;
    }
    int numReleases = 0;
    TRY_INTO(const auto& doc, Json::requireArray(*response))
    auto toDate = [](const QString& v) -> Result<QDateTime> { return QDateTime::fromString(v, Qt::ISODate); };
    for (auto releaseJson : doc) {
        TRY_INTO(const auto& obj, Json::requireObject(releaseJson))

        GitHubRelease release = {};
        TRY_INTO(release.id, Json::requireInteger(obj, "id"))
        release.name = obj["name"].toString();
        TRY_INTO(release.tag_name, Json::requireString(obj, "tag_name"))
        TRY_INTO(release.created_at, Json::requireString(obj, "created_at").and_then(toDate))
        release.published_at = QDateTime::fromString(obj["published_at"].toString(), Qt::ISODate);
        TRY_INTO(release.draft, Json::requireBoolean(obj, "draft"))
        TRY_INTO(release.prerelease, Json::requireBoolean(obj, "prerelease"))
        release.body = obj["body"].toString();
        release.version = Version(release.tag_name);

        TRY_INTO(const auto& assets, Json::requireArray(obj, "assets"))
        for (auto assetJson : assets) {
            TRY_INTO(const auto& assetObj, Json::requireObject(assetJson))
            GitHubReleaseAsset asset = {};
            TRY_INTO(asset.id, Json::requireInteger(assetObj, "id"))
            TRY_INTO(asset.name, Json::requireString(assetObj, "name"))
            asset.label = assetObj["label"].toString();
            TRY_INTO(asset.content_type, Json::requireString(assetObj, "content_type"))
            TRY_INTO(asset.size, Json::requireInteger(assetObj, "size"))
            TRY_INTO(asset.created_at, Json::requireString(assetObj, "created_at").and_then(toDate))
            TRY_INTO(asset.updated_at, Json::requireString(assetObj, "updated_at").and_then(toDate))
            TRY_INTO(asset.browser_download_url, Json::requireString(assetObj, "browser_download_url"))
            release.assets.append(asset);
        }
        m_releases.append(release);
        numReleases++;
    }
    return numReleases;
}
GitHubRelease PrismUpdaterApp::getLatestRelease()
{
    GitHubRelease latest;
    for (auto release : m_releases) {
        if (release.draft)
            continue;
        if (release.prerelease && !m_allowPreRelease)
            continue;
        if (!isUpdateCandidateTag(release.tag_name))
            continue;
        if (!latest.isValid() || (release.version > latest.version)) {
            latest = release;
        }
    }
    return latest;
}

bool PrismUpdaterApp::needUpdate(const GitHubRelease& release)
{
    auto current_ver = Version(QString("%1.%2.%3").arg(m_prismVersionMajor).arg(m_prismVersionMinor).arg(m_prismVersionPatch));
    return current_ver < release.version;
}

void PrismUpdaterApp::downloadError(QString reason)
{
    fail(tr("Could not reach GitHub to check for updates. This is usually temporary - check your connection and try again in a few minutes."
            " (request: %1, reason: %2)")
             .arg(m_current_url, reason));
}
