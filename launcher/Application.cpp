// SPDX-FileCopyrightText: 2022 Sefa Eyeoglu <contact@scrumplex.net>
//
// SPDX-License-Identifier: GPL-3.0-only AND Apache-2.0

/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2022 Lenny McLennington <lenny@sneed.church>
 *  Copyright (C) 2022 Tayou <git@tayou.org>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
 *  Copyright (C) 2023 Rachel Powers <508861+Ryex@users.noreply.github.com>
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
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "Application.h"
#include "BuildConfig.h"
#include "Restart.h"

#include "DesktopIntegration.h"
#include "DataMigrationTask.h"
#include "StartupGuard.h"

#include <chrono>
#include <cstdlib>
#include <thread>
#include "Json.h"
#include "Leaving.h"
#include "crashfix/ModHold.h"
#include "minecraft/InstanceReady.h"
#include "java/JavaInstallList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "net/NetworkAccess.h"
#include "net/Online.h"
#include "net/PasteUpload.h"
#include "tasks/Task.h"
#include "tools/GenericProfiler.h"
#include "ui/InstanceWindow.h"
#include "ui/MainWindow.h"
#include <QQuickWindow>
#include "ui/shell/CrashWatch.h"
#include "ui/shell/FreezeWatch.h"
#include "ui/shell/ShellSandbox.h"
#include "ui/shell/ShellWindow.h"
#include "ui/shell/SettingsBackend.h"
#include "ui/shell/TogetherBackend.h"
#include "ui/shell/FriendsLinks.h"
#include "ui/shell/ShellGraphicsWarm.h"
#include "ui/shell/PlayWayIn.h"
#ifdef LAUNCHER_UI_DRIVER
#include "ui/shell/UiDriver.h"
#endif
#include "ui/ToolTipFilter.h"
#include "ui/ViewLogWindow.h"

#include "modplatform/modrinth/shared/ModrinthFriends.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "DiscordPresence.h"
#include "lifetime/LifeKeeper.h"
#include "portalaccount/Keeper.h"
#include "portalaccount/Service.h"
#include "playflow/SetAside.h"
#include "portalaccount/PlayStats.h"
#include "portalaccount/Worlds.h"
#include "portalsocial/PackState.h"
#include "modplatform/ManagedPackUpdateTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedPublishTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedSyncTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "ui/dialogs/ProgressDialog.h"
#include "ui/instanceview/AccessibleInstanceView.h"

#include "ui/pages/BasePageProvider.h"
#include "ui/pages/global/APIPage.h"
#include "ui/classic/PortalPage.h"
#include "ui/classic/StoragePage.h"
#include "ui/pages/global/AccountListPage.h"
#include "ui/pages/global/AppearancePage.h"
#include "ui/pages/global/ExternalToolsPage.h"
#include "ui/pages/global/JavaPage.h"
#include "ui/pages/global/LanguagePage.h"
#include "ui/pages/global/LauncherPage.h"
#include "ui/pages/global/MinecraftPage.h"
#include "ui/pages/global/ProxyPage.h"

#include "onboarding/FirstRun.h"
#include "onboarding/FirstRunDefaults.h"
#include "onboarding/MemoryAdvice.h"
#include "portalsettings/SettingsChecks.h"
#include "ui/setupwizard/AutoJavaWizardPage.h"
#include "ui/setupwizard/JavaWizardPage.h"
#include "ui/setupwizard/LoginWizardPage.h"
#include "ui/setupwizard/PasteWizardPage.h"
#include "ui/setupwizard/SetupWizard.h"
#include "ui/setupwizard/ThemeWizardPage.h"

#include "ui/dialogs/CustomMessageBox.h"

#include "ui/pagedialog/PageDialog.h"

#include "ui/themes/ThemeManager.h"

#include "ApplicationMessage.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>

#include <QAccessible>
#include <QCommandLineParser>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileOpenEvent>
#include <QIcon>
#include <QPixmapCache>
#include <QLibraryInfo>
#include <QList>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QPushButton>
#include <QScopeGuard>
#include <QStringList>
#include <QStringLiteral>
#include <QStyle>
#include <QStyleFactory>
#include <QTimer>
#include <QStyleHints>
#include <QTranslator>
#include <QWindow>
#include <utility>

#include "InstanceList.h"

#include <minecraft/auth/AccountList.h>
#include "evenings/EveningKeeper.h"
#include "home/HomeRecorder.h"
#include "icons/IconList.h"
#include "net/HttpMetaCache.h"

#include "updater/ExternalUpdater.h"

#include "tools/JProfiler.h"
#include "tools/JVisualVM.h"

#include "SetAside.h"
#include "settings/INISettingsObject.h"
#include "cli/CliLibrary.h"
#include "cli/CliOutput.h"
#include "cli/CliTalk.h"
#include "cli/CliWork.h"
#include "settings/InstanceDirList.h"
#include "store/FolderMove.h"
#include "SealedStore.h"
#include "settings/Setting.h"

#include "meta/Index.h"
#include "translations/TranslationsModel.h"

#include <DesktopServices.h>
#include <FileSystem.h>
#include <LocalPeer.h>

#include <stdlib.h>
#include "SysInfo.h"
#ifdef Q_OS_LINUX
#include "LinuxDesktop.h"
#endif
#include "HardwareInfo.h"
#include "crashfix/LogScrub.h"
#include "diag/CrashGuard.h"
#include "diag/CrashReport.h"

#include <QGuiApplication>
#include <QLocale>
#include <QScreen>
#include <QSysInfo>
#include <QTime>
#include <QtConcurrentRun>
#include <optional>

#ifdef Q_OS_LINUX
#include <dlfcn.h>
#endif
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#include "LibraryUtils.h"
#endif

#if defined(Q_OS_LINUX) && defined(ENABLE_GAMEMODE)
#include "gamemode_client.h"
#endif

#if defined(Q_OS_LINUX)
#include <sys/statvfs.h>
#endif

#if defined(Q_OS_FREEBSD) || defined(Q_OS_OPENBSD)
#include <sys/mount.h>
#include <sys/types.h>
#endif

#if defined(Q_OS_MACOS)
#if defined(SPARKLE_ENABLED)
#include "updater/MacSparkleUpdater.h"
#endif
#else
#include "updater/PrismExternalUpdater.h"
#endif

#if defined Q_OS_WIN32
#include <windows.h>
#endif

#include "console/Console.h"

static const QLatin1String g_liveCheckFile("live.check");

static bool isANSIColorConsole;

static const QString g_defaultLogFormat = QStringLiteral(
    "%{time process}"
    " "
    "%{if-debug}Debug:%{endif}"
    "%{if-info}Info:%{endif}"
    "%{if-warning}Warning:%{endif}"
    "%{if-critical}Critical:%{endif}"
    "%{if-fatal}Fatal:%{endif}"
    " "
    "%{if-category}[%{category}] %{endif}"
    "%{message}"
    " "
    "(%{function}:%{line})");

#define ansi_reset "\x1b[0m"
#define ansi_bold "\x1b[1m"
#define ansi_reset_bold "\x1b[22m"
#define ansi_faint "\x1b[2m"
#define ansi_italic "\x1b[3m"
#define ansi_red_fg "\x1b[31m"
#define ansi_green_fg "\x1b[32m"
#define ansi_yellow_fg "\x1b[33m"
#define ansi_blue_fg "\x1b[34m"
#define ansi_purple_fg "\x1b[35m"
#define ansi_inverse "\x1b[7m"

// clang-format off
static const QString g_ansiLogFormat = QStringLiteral(
    ansi_faint "%{time process}" ansi_reset
    " "
    "%{if-debug}" ansi_bold ansi_green_fg "D:" ansi_reset "%{endif}"
    "%{if-info}" ansi_bold ansi_blue_fg "I:" ansi_reset "%{endif}"
    "%{if-warning}" ansi_bold ansi_yellow_fg "W:" ansi_reset_bold "%{endif}"
    "%{if-critical}" ansi_bold ansi_red_fg "C:" ansi_reset_bold "%{endif}"
    "%{if-fatal}" ansi_bold ansi_inverse ansi_red_fg "F:" ansi_reset_bold "%{endif}"
    " "
    "%{if-category}" ansi_bold "[%{category}]" ansi_reset_bold " %{endif}"
    "%{message}"
    " "
    ansi_reset ansi_faint "(%{function}:%{line})" ansi_reset
);
// clang-format on

#undef ansi_inverse
#undef ansi_purple_fg
#undef ansi_blue_fg
#undef ansi_yellow_fg
#undef ansi_green_fg
#undef ansi_red_fg
#undef ansi_italic
#undef ansi_faint
#undef ansi_bold
#undef ansi_reset_bold
#undef ansi_reset

namespace {

// One line of Portal's own log, as a person helping reads it:
//   21:04:33.481 WARN  [launcher.net] what happened  (Updater::check:120)
// The clock is the wall clock; the log's first lines say the day. Where in the code a line came from is
// only known to builds that record it, and is left out where it is not, rather than printed as "(:0)".
QString logLine(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    static const char* const levels[] = { "DEBUG", "WARN ", "ERROR", "FATAL", "INFO " };
    const int level = static_cast<int>(type);
    QString line = QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    line += QLatin1Char(' ');
    line += QLatin1String(level >= 0 && level < 5 ? levels[level] : "     ");
    line += QLatin1Char(' ');
    if (context.category && qstrcmp(context.category, "default") != 0 && qstrcmp(context.category, "qml") != 0) {
        line += QLatin1Char('[');
        line += QLatin1String(context.category);
        line += QStringLiteral("] ");
    }
    line += message;
    if (context.function && context.line > 0) {
        // "void Portal::Updater::check(bool)" says it as "Portal::Updater::check".
        QString function = QString::fromLatin1(context.function);
        const int open = function.indexOf(QLatin1Char('('));
        if (open > 0)
            function.truncate(open);
        function = function.mid(function.lastIndexOf(QLatin1Char(' ')) + 1);
        line += QStringLiteral("  (%1:%2)").arg(function).arg(context.line);
    }
    return line;
}

// QFile is not made for several threads at once.
static std::mutex s_loggerMutex;
static bool s_logClosed = false;
static std::vector<std::pair<MessageLevel, QString>> s_forTheList;

static void fillLogList()
{
    std::vector<std::pair<MessageLevel, QString>> lines;
    {
        const std::lock_guard<std::mutex> lock(s_loggerMutex);
        lines.swap(s_forTheList);
    }
    if (!APPLICATION->logModel)
        return;
    for (const auto& [level, line] : lines)
        APPLICATION->logModel->append(level, line);
}

// The settings are there but cannot be read. True: try again (or go on, with the old file under another name). False: close.
static bool askAboutUnreadableSettings(const QString& folder)
{
    const QString file = QDir(folder).filePath(BuildConfig.LAUNCHER_CONFIGFILE);
    QMessageBox box(QMessageBox::Warning, BuildConfig.LAUNCHER_DISPLAYNAME,
                    Application::tr("%1 cannot read its settings right now.").arg(BuildConfig.LAUNCHER_DISPLAYNAME) + "\n\n" +
                        Application::tr("Another program may have the file open. Close it and try again. Nothing has been changed.") + "\n\n" +
                        QDir::toNativeSeparators(file));
    QPushButton* again = box.addButton(Application::tr("Try again"), QMessageBox::AcceptRole);
    QPushButton* fresh = QFileInfo::exists(file) ? box.addButton(Application::tr("Start with new settings"), QMessageBox::DestructiveRole) : nullptr;
    if (fresh)
        fresh->setToolTip(Application::tr("The old file is kept next to the new one."));
    QPushButton* close = box.addButton(Application::tr("Close"), QMessageBox::RejectRole);
    box.setDefaultButton(again);
    box.setEscapeButton(close);
    box.setWindowFlag(Qt::WindowStaysOnTopHint, true);
    box.exec();
    if (fresh && box.clickedButton() == fresh)
        SetAside::moveAside(file, Application::tr("It could not be read, so Portal started with new settings."));
    return box.clickedButton() != close;
}

}  // namespace

// The lock LocalPeer holds is per version, so an installed Portal and a portable or older one did not see each other. This
// one is in the folder itself. False: the player chose to close.
bool Application::holdDataFolder()
{
    m_dataLock = std::make_unique<QLockFile>(QDir::current().absoluteFilePath("portal.lock"));
    // Only a holder that has ended gives it up, however long it has been open.
    m_dataLock->setStaleLockTime(0);
    // On a shared drive it can be on another PC, and nobody here can tell whether that one is still open.
    const auto elsewhere = [this] {
        qint64 process = 0;
        QString host, program;
        return m_dataLock->getLockInfo(&process, &host, &program) && !host.isEmpty() && host != QSysInfo::machineHostName() ? host : QString();
    };
    // An update or a restart starts the next one while the last is still putting things away.
    for (int tries = 0; tries < 40; tries++) {
        if (m_dataLock->tryLock(250))
            return true;
        if (m_dataLock->error() != QLockFile::LockFailedError) {
            qWarning() << "This folder cannot be locked, so another Portal in it would go unseen:" << m_dataLock->fileName();
            return true;
        }
        if (!elsewhere().isEmpty())
            break;
    }
    StartupGuard::settled();
    for (;;) {
        const QString host = elsewhere();
        QMessageBox box(QMessageBox::Warning, BuildConfig.LAUNCHER_DISPLAYNAME,
                        (host.isEmpty() ? tr("Another %1 is using this folder.").arg(BuildConfig.LAUNCHER_DISPLAYNAME)
                                        : tr("%1 on %2 is using this folder.").arg(BuildConfig.LAUNCHER_DISPLAYNAME, host)) +
                            "\n\n" +
                            (host.isEmpty()
                                 ? tr("Two at once can overwrite each other's settings, accounts and instances. Close the other one, then try again.")
                                 : tr("Two at once can overwrite each other's settings, accounts and instances. Close the other one, then try again. "
                                      "If that PC was switched off with it open, open it anyway.")) +
                            "\n\n" + QDir::toNativeSeparators(QDir::currentPath()));
        QPushButton* again = box.addButton(tr("Try again"), QMessageBox::AcceptRole);
        QPushButton* anyway = box.addButton(tr("Open anyway"), QMessageBox::DestructiveRole);
        QPushButton* close = box.addButton(tr("Close"), QMessageBox::RejectRole);
        box.setDefaultButton(again);
        box.setEscapeButton(close);
        box.setWindowFlag(Qt::WindowStaysOnTopHint, true);
        box.exec();
        if (box.clickedButton() == close)
            return false;
        if (box.clickedButton() == anyway) {
            m_dataLock->removeStaleLockFile();
            m_dataLock->tryLock(0);
            return true;
        }
        if (m_dataLock->tryLock(1000))
            return true;
    }
}

namespace {

// The copy of an older launcher's data was not finished, and the player chose to close (handleDataMigration).
static bool s_leaveAfterMigration = false;

/** This is used so that we can output to the log file in addition to the CLI. */
void appDebugOutput(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    const std::lock_guard<std::mutex> lock(s_loggerMutex);
    if (s_logClosed) {
        if (type == QtFatalMsg)
            CrashGuard::reportFatal(LogScrub::secrets(msg).toUtf8());
        return;
    }

    // Qt says this each time something asks for a window Windows will not make. See windowsKeepFailing.
    if (type == QtWarningMsg && msg.startsWith(QLatin1String("Failed to create platform window"))) {
        static qint64 since = 0;
        static int failures = 0;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - since > 5000) {
            since = now;
            failures = 0;
        }
        if (++failures == 40)
            QMetaObject::invokeMethod(APPLICATION, "windowsKeepFailing", Qt::QueuedConnection);
    }

    // Tokens, keys and cookies never reach the disk, the screen or a crash report, whoever logged them.
    const QString message = LogScrub::secrets(msg);
    QString out = logLine(type, context, message);
    if (APPLICATION->logModel) {
        // Lines come from every thread, and the list is one a window may be showing. One turn of the event loop takes
        // all that came in since the last.
        if (s_forTheList.empty())
            QMetaObject::invokeMethod(APPLICATION, fillLogList, Qt::QueuedConnection);
        if (s_forTheList.size() < 20000)
            s_forTheList.emplace_back(MessageLevel::fromQtMsgType(type), out);
    }

    const QByteArray bytes = out.toUtf8();
    CrashGuard::remember(bytes);
    APPLICATION->logFile->write(bytes);
    APPLICATION->logFile->write("\n", 1);
    // Flushing every line costs a syscall per message, and startup logs
    // hundreds of them. Push warnings out immediately, batch the rest:
    // should Portal crash in between, the report repeats the last lines.
    static qint64 lastFlushMs = 0;
    const bool important = type != QtDebugMsg && type != QtInfoMsg;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (important || nowMs - lastFlushMs >= 250) {
        APPLICATION->logFile->flush();
        lastFlushMs = nowMs;
    }

    if (isANSIColorConsole) {
        // format ansi for console;
        qSetMessagePattern(g_ansiLogFormat);
        out = qFormatLogMessage(type, context, message);
    }
    out += QChar::LineFeed;

    QTextStream(stderr) << out.toLocal8Bit();
    fflush(stderr);

    // Qt ends the process right after this, on Windows in a way no crash handler sees.
    if (type == QtFatalMsg)
        CrashGuard::reportFatal(message.toUtf8());
}

// While a question from a terminal is answered the launcher's own log has not started, and Qt's
// notes would land between the lines of the answer.
void quietOutput(QtMsgType type, const QMessageLogContext& /*context*/, const QString& message)
{
    if (type == QtFatalMsg) {
        fprintf(stderr, "%s\n", qPrintable(message));
        abort();
    }
}

std::tuple<QDateTime, QString, QString, QString, QString> readLockFile(const QString& path)
{
    auto res = FS::read(path);
    if (!res) {
        // Unreadable, it says nothing about an update: what follows treats it as one that tells nothing.
        qWarning() << "Failed to read update lock file" << path << ":" << res.error();
        return {};
    }
    auto contents = QString(res.value());
    auto lines = contents.split('\n');

    QDateTime timestamp;
    QString from;
    QString to;
    QString target;
    QString dataPath;
    for (const auto& line : lines) {
        auto index = line.indexOf("=");
        if (index < 0) {
            continue;
        }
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
            dataPath = right;
        }
    }
    return std::make_tuple(timestamp, from, to, target, dataPath);
}
}  // namespace

Application::Application(int& argc, char** argv) : QApplication(argc, argv)
{
    if (console::isConsole()) {
        isANSIColorConsole = true;
    }

    // The PC's language goes in first, so every word from here on is in it (the model below takes it over).
    TranslationsModel::installEarly();

    setOrganizationName(BuildConfig.LAUNCHER_NAME);
    setOrganizationDomain(BuildConfig.LAUNCHER_DOMAIN);
    setApplicationName(BuildConfig.LAUNCHER_NAME);
    setApplicationDisplayName(QString("%1 %2").arg(BuildConfig.LAUNCHER_DISPLAYNAME, BuildConfig.printableVersionString()) +
                              (StartupGuard::safeMode() ? tr(" (safe mode)") : QString()));
    setApplicationVersion(BuildConfig.printableVersionString() + "\n" + BuildConfig.GIT_COMMIT);
    setDesktopFileName(BuildConfig.LAUNCHER_APPID);
#ifdef Q_OS_LINUX
    LinuxDesktop::checkFileChooser();
#endif

#ifdef LAUNCHER_UI_DRIVER
    // A scripted run must not put anything on the screen, wizards included.
    if (Portal::UiDriver::requested())
        Portal::UiDriver::guardWidgets(this);
#endif

    // Don't quit on hiding the last window
    Application::setQuitOnLastWindowClosed(false);
    Application::setQuitLockEnabled(false);

    // The default 10 MB pixmap cache thrashes with a big instance grid plus
    // mod icons and gallery thumbnails; give it room so icons render once.
    QPixmapCache::setCacheLimit(64 * 1024);

    // Commandline parsing
    QCommandLineParser parser;
    parser.setApplicationDescription(BuildConfig.LAUNCHER_DISPLAYNAME);

    parser.addOptions(
        { { { "d", "dir" }, "Use a custom path as application root (use '.' for current directory)", "directory" },
          { { "l", "launch" }, "Launch the specified instance (by instance ID)", "instance" },
          { "warm", "Start the specified instance (by instance ID) with the game held at its window, see --release", "instance" },
          { "release", "Let a game started with --warm open its window (needs a running launcher)", "instance" },
          { { "s", "server" }, "Join the specified server on launch (only valid in combination with --launch)", "address" },
          { { "w", "world" }, "Join the specified world on launch (only valid in combination with --launch)", "world" },
          { { "a", "profile" }, "Use the account specified by its profile name (only valid in combination with --launch)", "profile" },
          { { "o", "offline" }, "Launch offline, with given player name (only valid in combination with --launch)", "offline" },
          { "alive", "Write a small '" + g_liveCheckFile + "' file after the launcher starts" },
          { "show-window", "Show the main launcher window (useful in combination with --launch)" },
          { "classic", "Use the classic main window for this run" },
          { "safe-mode", "Open with simpler graphics and without friends, play statistics and Discord, for a start that would not open" },
          { "after-crash", "Started again by a start that went down while opening (it offers safe mode)" },
          { Restart::kOption, "Started again by a Portal that is closing; waits until that process has ended", "process" },
          { { "I", "import" }, "Import instance or resource from specified local path or URL", "url" },
          { "show", "Opens the window for the specified instance (by instance ID)", "show" } });
    // Has to be positional for some OS to handle that properly
    parser.addPositionalArgument("URL", "Import the resource(s) at the given URL(s) (same as -I / --import)", "[URL...]");

    parser.addOptions(Cli::options());

    parser.addHelpOption();
    parser.addVersionOption();

    // Somebody at a terminal gets words and an exit code. A start from a shortcut has nobody
    // reading, and keeps the box Qt shows.
    m_cli.json = arguments().contains(QStringLiteral("--json"));
    const bool talks = m_cli.json || Cli::Output::listening();
    if (talks && !parser.parse(arguments())) {
        finishCli(Cli::Answer::failed(Cli::WrongUse, parser.errorText() + QStringLiteral(" --help shows what there is.")));
        return;
    }
    if (talks && parser.isSet(QStringLiteral("help"))) {
        Cli::Output::out(Cli::help(QFileInfo(applicationFilePath()).completeBaseName()));
        m_status = Application::Succeeded;
        return;
    }
    parser.process(arguments());

    m_cli = Cli::read(parser, QDir::currentPath());
    m_cliTalks = talks && m_cli.kind != Cli::Command::Kind::None;
    // A shortcut made by an older version may carry options that no longer go together; it still starts.
    if (!m_cli.problem.isEmpty() && (talks || m_cli.isQuery())) {
        finishCli(Cli::Answer::failed(Cli::WrongUse, m_cli.problem));
        return;
    }
    if (m_cliTalks || m_cli.isQuery())
        qInstallMessageHandler(quietOutput);

    m_instanceIdToLaunch = parser.value("launch");
    m_instanceIdToRelease = parser.value("release");
    if (const QString warm = parser.value("warm"); !warm.isEmpty()) {
        m_instanceIdToLaunch = warm;
        m_warmLaunch = true;
    }
    m_serverToJoin = parser.value("server");
    m_worldToJoin = parser.value("world");
    m_profileToUse = parser.value("profile");
    if (parser.isSet("offline")) {
        m_launchOffline = true;
        m_offlineName = parser.value("offline");
    }
    m_liveCheck = parser.isSet("alive");

    m_instanceIdToShowWindowOf = parser.value("show");
    m_showMainWindow = parser.isSet("show-window");
    m_shellUnavailable = parser.isSet("classic");

    for (const auto& url : parser.values("import")) {
        m_urlsToImport.append(normalizeImportUrl(url));
    }

    // treat unspecified positional arguments as import urls
    for (const auto& url : parser.positionalArguments()) {
        m_urlsToImport.append(normalizeImportUrl(url));
    }

    // error if --launch is missing with --server or --profile
    if ((!m_serverToJoin.isEmpty() || !m_worldToJoin.isEmpty() || !m_profileToUse.isEmpty() || m_launchOffline) &&
        m_instanceIdToLaunch.isEmpty()) {
        std::cerr << "--server, --profile and --offline can only be used in combination with --launch!" << std::endl;
        m_status = Application::Failed;
        return;
    }

    QString origcwdPath = QDir::currentPath();
    QString binPath = applicationDirPath();

    {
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
    QString dataPath;
    // change folder
    QString dataDirEnv;
    QString dirParam = parser.value("dir");
    if (!dirParam.isEmpty()) {
        // the dir param. it makes multimc data path point to whatever the user specified
        // on command line
        adjustedBy = "Command line";
        dataPath = QDir(dirParam).absolutePath();
    } else if (dataDirEnv = QProcessEnvironment::systemEnvironment().value(QString("%1_DATA_DIR").arg(BuildConfig.LAUNCHER_NAME.toUpper()));
               !dataDirEnv.isEmpty()) {
        adjustedBy = "System environment";
        dataPath = QDir(dataDirEnv).absolutePath();
    } else {
        QDir foo;
        if (DesktopServices::isSnap()) {
            foo = QDir(qEnvironmentVariable("SNAP_USER_COMMON"));
        } else {
            foo = QDir(FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), ".."));
        }

        dataPath = foo.absolutePath();
        adjustedBy = "Persistent data path";

#ifndef Q_OS_MACOS
        if (auto portableUserData = FS::PathCombine(m_rootPath, "UserData"); QDir(portableUserData).exists()) {
            dataPath = portableUserData;
            adjustedBy = "Portable user data path";
            m_portable = true;
        } else if (QFile::exists(FS::PathCombine(m_rootPath, "portable.txt"))) {
            dataPath = m_rootPath;
            adjustedBy = "Portable data path";
            m_portable = true;
        }
#endif
    }

    if (!FS::ensureFolderPathExists(dataPath)) {
        showFatalErrorMessage(
            "The launcher data folder could not be created.",
            QString("The launcher data folder could not be created.\n"
                    "\n"
                    "Make sure you have the right permissions to the launcher data folder and any folder needed to access it.\n"
                    "(%1)\n"
                    "\n"
                    "The launcher cannot continue until you fix this problem.")
                .arg(dataPath));
        return;
    }
    if (!QDir::setCurrent(dataPath)) {
        showFatalErrorMessage("The launcher data folder could not be opened.",
                              QString("The launcher data folder could not be opened.\n"
                                      "\n"
                                      "Make sure you have the right permissions to the launcher data folder.\n"
                                      "(%1)\n"
                                      "\n"
                                      "The launcher cannot continue until you fix this problem.")
                                  .arg(dataPath));
        return;
    }
    m_dataPath = dataPath;
    INIFile::workIn(dataPath);

    // Asked from a terminal, a launch says at once when it cannot be: no window is needed for that.
    Cli::Answer launching;
    if (m_cliTalks && m_cli.kind == Cli::Command::Kind::Launch) {
        launching = Cli::checkLaunch(Cli::Places::fromDisk(dataPath, Cli::configNames()), m_cli);
        if (launching.exit != Cli::Ok) {
            finishCli(launching);
            return;
        }
        // It may have been given by its name.
        m_instanceIdToLaunch = launching.data.value(QLatin1String("instance")).toObject().value(QLatin1String("id")).toString();
    }

    /*
     * Establish the mechanism for communication with an already running PrismLauncher that uses the same data path.
     * If there is one, tell it what the user actually wanted to do and exit.
     * We want to initialize this before logging to avoid messing with the log of a potential already running copy.
     */
    auto appID = ApplicationId::fromPathAndVersion(QDir::currentPath(), BuildConfig.printableVersionString());
    {
        // FIXME: you can run the same binaries with multiple data dirs and they won't clash. This could cause issues for updates.
        m_peerInstance = new LocalPeer(this, appID);
        connect(m_peerInstance, &LocalPeer::messageReceived, this, &Application::messageReceived);
        if (m_peerInstance->isClient()) {
            bool sentMessage = false;
            int timeout = 2000;
#if defined Q_OS_WIN32
            // This start was the user's own: let the running Portal bring its window to the front, which Windows
            // otherwise refuses to a program the user did not just click.
            AllowSetForegroundWindow(ASFW_ANY);
#endif

            if (m_cli.isQuery()) {
                // The running launcher does it and says how it went; this one only prints that.
                finishCli(Cli::ask([this, timeout](const QString& replyName) {
                    ApplicationMessage question;
                    question.command = "cli";
                    question.args["reply"] = replyName;
                    question.args["request"] = QString::fromUtf8(QJsonDocument(m_cli.toJson()).toJson(QJsonDocument::Compact));
                    return m_peerInstance->sendMessage(question.serialize(), timeout);
                }));
                return;
            }

            if (!m_instanceIdToRelease.isEmpty()) {
                ApplicationMessage release;
                release.command = "release";
                release.args["id"] = m_instanceIdToRelease;
                sentMessage = m_peerInstance->sendMessage(release.serialize(), timeout);
            } else if (m_instanceIdToLaunch.isEmpty()) {
                ApplicationMessage activate;
                activate.command = "activate";
                sentMessage = m_peerInstance->sendMessage(activate.serialize(), timeout);

                if (!m_urlsToImport.isEmpty()) {
                    for (const auto& url : m_urlsToImport) {
                        ApplicationMessage import;
                        import.command = "import";
                        import.args.insert("url", url.toString());
                        sentMessage = m_peerInstance->sendMessage(import.serialize(), timeout);
                    }
                }
            } else {
                ApplicationMessage launch;
                launch.command = "launch";
                launch.args["id"] = m_instanceIdToLaunch;

                if (!m_serverToJoin.isEmpty()) {
                    launch.args["server"] = m_serverToJoin;
                } else if (!m_worldToJoin.isEmpty()) {
                    launch.args["world"] = m_worldToJoin;
                }
                if (!m_profileToUse.isEmpty()) {
                    launch.args["profile"] = m_profileToUse;
                }
                if (m_launchOffline) {
                    launch.args["offline_enabled"] = "true";
                    launch.args["offline_name"] = m_offlineName;
                }
                if (m_warmLaunch) {
                    launch.args["warm"] = "true";
                }
                if (m_cliTalks) {
                    finishCli(Cli::ask([this, timeout, &launch](const QString& replyName) {
                        launch.args["reply"] = replyName;
                        return m_peerInstance->sendMessage(launch.serialize(), timeout);
                    }));
                    return;
                }
                sentMessage = m_peerInstance->sendMessage(launch.serialize(), timeout);
            }
            if (sentMessage) {
                m_status = Application::Succeeded;
                return;
            }
            std::cerr << "Unable to redirect command to already running instance\n";
#if defined Q_OS_WIN32
            // Leaving here without a word once left a user with a Portal that never opened. Either the other one is
            // gone (a lock nobody holds any more) or it hangs: this start goes on as the launcher, or says why not.
            if (StartupGuard::handOverFailed() == StartupGuard::HandOver::Quit) {
                m_status = Application::Succeeded;
                return;
            }
            m_peerInstance->isClient();  // take the lock the other one held, if it can be had now
#else
            // C function not Qt function - event loop not started yet
            ::exit(1);
#endif
        }
    }
    // This start is the launcher: until its window is up, it is watched (see StartupGuard).
    StartupGuard::primary();
    if (m_cli.kind != Cli::Command::Kind::None)
        StartupGuard::settled();
    StartupGuard::stage("reading its settings");

    if (m_cli.kind == Cli::Command::Kind::List || m_cli.kind == Cli::Command::Kind::Info || m_cli.kind == Cli::Command::Kind::Export) {
        // No launcher is running, and none is needed: the answer is on disk. The single-instance
        // lock goes first, so a launcher started in this moment does not take this for one.
        delete m_peerInstance;
        m_peerInstance = nullptr;
        const Cli::Places places = Cli::Places::fromDisk(dataPath, Cli::configNames());
        if (m_cli.kind == Cli::Command::Kind::List) {
            finishCli(Cli::list(places));
        } else if (m_cli.kind == Cli::Command::Kind::Info) {
            finishCli(Cli::info(places, m_cli.target));
        } else {
            QEventLoop loop;
            Cli::Answer result;
            bool done = false;
            Cli::runExport(Cli::planExport(places, m_cli), this, [&](const Cli::Answer& answer) {
                result = answer;
                done = true;
                loop.quit();
            });
            if (!done)
                loop.exec();
            finishCli(result);
        }
        return;
    }
    if (!holdDataFolder()) {
        m_status = Application::Succeeded;
        return;
    }
    if (m_cliTalks && m_cli.kind == Cli::Command::Kind::Launch)
        sayCli(launching);

    if (!m_instanceIdToRelease.isEmpty()) {
        // there is no other launcher to answer, so there is no game that was started held
        std::cerr << "--release needs a launcher that is already running and has a game started with --warm\n";
        m_status = Application::Failed;
        return;
    }

    // init the logger
    {
        // Whether the last session ended the way a session ends: its mark is read before this one writes its own,
        // and before its log is moved along.
        const std::optional<CrashReport::Session> unfinished = CrashReport::unfinished("logs");
        static const QString s_baseLogFile = BuildConfig.LAUNCHER_NAME + "-%0.log";
        static const QString s_logBase = FS::PathCombine("logs", s_baseLogFile);
        if (FS::ensureFolderPathExists("logs")) {  // if this did not fail
            for (auto i = 0; i <= 4; i++) {
                if (auto oldName = s_baseLogFile.arg(i);
                    QFile::exists(oldName)) {  // do not pointlessly delete new files if the old ones are not there
                    FS::move(oldName, s_logBase.arg(i));
                }
            }
        }

        for (auto i = 4; i > 0; i--) {
            FS::move(s_logBase.arg(i - 1), s_logBase.arg(i));
        }

        logFile = std::make_unique<QFile>(s_logBase.arg(0));
        if (!logFile->open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            showFatalErrorMessage("The launcher data folder is not writable!",
                                  QString("The launcher couldn't create a log file - %1.\n"
                                          "\n"
                                          "Make sure you have write permissions to the data folder.\n"
                                          "(%2)\n"
                                          "\n"
                                          "The launcher cannot continue until you fix this problem.")
                                      .arg(logFile->errorString())
                                      .arg(dataPath));
            return;
        }
        qInstallMessageHandler(appDebugOutput);
        qSetMessagePattern(g_defaultLogFormat);

        // Crash reports from now on go into the data folder, with what an earlier crash left elsewhere.
        {
            FS::ensureFolderPathExists("crashes");
            const QString crashes = QDir(QStringLiteral("crashes")).absolutePath();
            CrashGuard::setFolder(crashes);
            CrashGuard::setFacts(QStringLiteral("version: %1\ncommit: %2\nplatform: %3\n")
                                     .arg(BuildConfig.printableVersionString(), BuildConfig.GIT_COMMIT, BuildConfig.BUILD_PLATFORM));
            const int early = CrashReport::collect(CrashGuard::earlyFolder(), crashes);
            CrashReport::begin(QStringLiteral("logs"), BuildConfig.printableVersionString());

            qInfo().noquote() << "Session started" << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss t"));
            if (unfinished || early > 0) {
                // The newest report written while that session ran is its own; it keeps the session's whole log,
                // which would otherwise be pushed out by the next few starts.
                const QList<CrashReport::Report> reports = CrashReport::list(crashes);
                const bool ours = !reports.isEmpty() && (early > 0 || !unfinished->started.isValid() ||
                                                         reports.first().when >= unfinished->started.addSecs(-5));
                if (ours) {
                    const CrashReport::Report& last = reports.first();
                    if (last.logPath.isEmpty())
                        QFile::copy(s_logBase.arg(1), QDir(crashes).filePath(last.id + QStringLiteral(".log")));
                    qWarning().noquote() << "The last session crashed:" << last.what << "in" << (last.module.isEmpty() ? QStringLiteral("?") : last.module)
                                         << "- report" << last.id;
                } else if (unfinished) {
                    qWarning().noquote() << "The last session (started" << unfinished->started.toString(Qt::ISODate) << "with"
                                         << unfinished->version
                                         << ") did not close normally and left no crash report: it was ended from outside, or the PC lost power.";
                }
            }
            CrashReport::prune(crashes);
        }

        logModel = std::make_unique<LogModel>(this);

        bool foundLoggingRules = false;

        auto logRulesFile = QStringLiteral("qtlogging.ini");
        auto logRulesPath = FS::PathCombine(dataPath, logRulesFile);

        qInfo() << "Testing" << logRulesPath << "...";
        foundLoggingRules = QFile::exists(logRulesPath);

        // search the dataPath()
        // seach app data standard path
        if (!foundLoggingRules && !isPortable() && dirParam.isEmpty() && dataDirEnv.isEmpty()) {
            logRulesPath = QStandardPaths::locate(QStandardPaths::AppDataLocation, FS::PathCombine("..", logRulesFile));
            if (!logRulesPath.isEmpty()) {
                qInfo() << "Found" << logRulesPath << "...";
                foundLoggingRules = true;
            }
        }
        // seach root path
        if (!foundLoggingRules) {
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD) || defined(Q_OS_OPENBSD)
            logRulesPath = FS::PathCombine(m_rootPath, "share", BuildConfig.LAUNCHER_NAME, logRulesFile);
#else
            logRulesPath = FS::PathCombine(m_rootPath, logRulesFile);
#endif
            qInfo() << "Testing" << logRulesPath << "...";
            foundLoggingRules = QFile::exists(logRulesPath);
        }

        if (foundLoggingRules) {
            // load and set logging rules
            qInfo() << "Loading logging rules from:" << logRulesPath;
            QSettings loggingRules(logRulesPath, QSettings::IniFormat);
            loggingRules.beginGroup("Rules");
            QStringList ruleNames = loggingRules.childKeys();
            QStringList rules;
            qInfo() << "Setting log rules:";
            for (const auto& ruleName : ruleNames) {
                auto rule = QString("%1=%2").arg(ruleName).arg(loggingRules.value(ruleName).toString());
                rules.append(rule);
                qInfo() << "    " << rule;
            }
            auto rulesStr = rules.join("\n");
            QLoggingCategory::setFilterRules(rulesStr);
        }

        qInfo() << "<> Log initialized.";
    }

    {
        bool migrated = false;
        // Up to 2.0.1 Portal kept its data in Prism Launcher's folder. Offer to copy
        // it into Portal's own folder; the old folder is left as it is, so a Prism
        // Launcher that shares it keeps working. Only for the default data folder:
        // a portable or -d data folder is one the user picked on purpose.
        if (adjustedBy == "Persistent data path") {
            const auto oldPortal =
                FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), "../../PrismLauncher");
            const bool wasPortal = QFileInfo::exists(FS::PathCombine(oldPortal, "portal-library.json")) ||
                                   QFileInfo::exists(FS::PathCombine(oldPortal, "portal-sessions.json")) ||
                                   QFileInfo::exists(FS::PathCombine(oldPortal, "portal"));
            const auto oldName = wasPortal ? tr("an earlier version of %1").arg(BuildConfig.LAUNCHER_DISPLAYNAME) : tr("Prism Launcher");
            // Everything only for an old Portal's folder. A real Prism Launcher's folder is Prism's: copy what a launcher
            // of the family keeps (instances, accounts, icons and the like), not its Java, caches and the rest.
            migrated = handleDataMigration(dataPath, oldPortal, "PrismLauncher", "prismlauncher.cfg", oldName, wasPortal);
        }
        if (!migrated) {
            migrated = handleDataMigration(
                dataPath, FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), "../../PolyMC"), "PolyMC",
                "polymc.cfg");
        }
        if (!migrated) {
            handleDataMigration(dataPath,
                                FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), "../../multimc"),
                                "MultiMC", "multimc.cfg");
        }
        if (s_leaveAfterMigration) {
            m_status = Application::Succeeded;
            return;
        }
    }

    {
        qInfo() << qPrintable(BuildConfig.LAUNCHER_DISPLAYNAME + ", " + QString(BuildConfig.LAUNCHER_COPYRIGHT).replace("\n", ", "));
        qInfo() << "Version                    :" << BuildConfig.printableVersionString();
        qInfo() << "Platform                   :" << BuildConfig.BUILD_PLATFORM;
        qInfo() << "Git commit                 :" << BuildConfig.GIT_COMMIT;
        qInfo() << "Git refspec                :" << BuildConfig.GIT_REFSPEC;
        qInfo() << "Compiled for               :" << BuildConfig.systemID();
        qInfo() << "Compiled by                :" << BuildConfig.compilerID();
        qInfo() << "Build Artifact             :" << BuildConfig.BUILD_ARTIFACT;
        qInfo() << "Updates Enabled            :" << (updaterEnabled() ? "Yes" : "No");
        if (!adjustedBy.isEmpty()) {
            qInfo() << "Work dir before adjustment :" << origcwdPath;
            qInfo() << "Work dir after adjustment  :" << QDir::currentPath();
            qInfo() << "Adjusted by                :" << adjustedBy;
        } else {
            qInfo() << "Work dir                   :" << QDir::currentPath();
        }
        qInfo() << "Binary path                :" << binPath;
        qInfo() << "Application root path      :" << m_rootPath;
        if (!m_instanceIdToLaunch.isEmpty()) {
            qInfo() << "ID of instance to launch   :" << m_instanceIdToLaunch;
        }
        if (!m_serverToJoin.isEmpty()) {
            qInfo() << "Address of server to join  :" << m_serverToJoin;
        } else if (!m_worldToJoin.isEmpty()) {
            qInfo() << "Name of the world to join  :" << m_worldToJoin;
        }
        qInfo() << "<> Paths set.";
    }

    // A Linux AppImage has no installer: it puts itself in the applications menu and keeps that entry pointing
    // at this file, as the Windows installer does with the Start menu (DesktopIntegration.h).
    DesktopIntegration::keepForThisRun(m_dataPath);

    {
        // What this session runs on, for whoever reads the log or a crash report later. Nothing here names the
        // person. Asking for the graphics cards loads a driver part and takes a moment, so it is done on the side.
        const QString base = QStringLiteral("version: %1\ncommit: %2\nplatform: %3\n")
                                 .arg(BuildConfig.printableVersionString(), BuildConfig.GIT_COMMIT, BuildConfig.BUILD_PLATFORM);
        QStringList screens;
        for (const QScreen* screen : QGuiApplication::screens())
            screens << QStringLiteral("%1x%2 at %3%").arg(screen->size().width()).arg(screen->size().height()).arg(qRound(screen->devicePixelRatio() * 100));
        (void)QtConcurrent::run([base, screens, portable = isPortable()] {
            const QString os = QStringLiteral("%1 (%2, %3)").arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion(), QSysInfo::currentCpuArchitecture());
            const QString cpu = HardwareInfo::cpuInfo();
            const QString memory = QStringLiteral("%1 MiB, %2 MiB free").arg(HardwareInfo::totalRamMiB()).arg(HardwareInfo::availableRamMiB());
            const QStringList gpus = HardwareInfo::gpuInfo();
            qInfo() << "Operating system           :" << os;
            qInfo() << "Qt                         :" << qVersion();
            qInfo() << "Processor                  :" << cpu;
            qInfo() << "Memory                     :" << memory;
            for (const QString& gpu : gpus)
                qInfo() << "Graphics                   :" << gpu;
            qInfo() << "Screens                    :" << screens.join(QStringLiteral(", "));
            qInfo() << "Language                   :" << QLocale::system().name();
            qInfo() << "Portable                   :" << (portable ? "Yes" : "No");
            CrashGuard::setFacts(base + QStringLiteral("os: %1\nqt: %2\ncpu: %3\nmemory: %4\ngraphics: %5\nscreens: %6\n")
                                            .arg(os, QString::fromLatin1(qVersion()), cpu, memory, gpus.join(QStringLiteral("; ")),
                                                 screens.join(QStringLiteral(", "))));
        });
    }

    if (m_liveCheck) {
        QFile check(g_liveCheckFile);
        if (check.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            auto payload = appID.toString().toUtf8();
            if (check.write(payload) == payload.size()) {
                check.close();
            } else {
                qWarning() << "Could not write into" << g_liveCheckFile << "error:" << check.errorString();
                check.remove();  // also closes file!
            }
        } else {
            qWarning() << "Could not open" << g_liveCheckFile << "for writing:" << check.errorString();
        }
    }

    // Initialize application settings
    {
        // Fallbacks are copied to the new name on first start: prismlauncher.cfg
        // is what Portal 2.0.1 and earlier wrote, the others are for PolyMC/MultiMC.
        for (;;) {
            m_settings.reset(
                new INISettingsObject({ BuildConfig.LAUNCHER_CONFIGFILE, "prismlauncher.cfg", "polymc.cfg", "multimc.cfg" }, this));
            if (m_settings->isRead())
                break;
            // Where the instances are is in there. Without it Portal would open on an empty library.
            if (!askAboutUnreadableSettings(m_dataPath)) {
                m_status = Application::Succeeded;
                return;
            }
        }
        // Sign-ins and keys go in a sealed file beside the settings, where Windows can seal them. A portable copy is
        // meant for other PCs, so it keeps them in its own files, and only opens what an installed Portal sealed.
        if (const QString sealed = SealedStore::fileName(); !sealed.isEmpty()) {
            m_sealed = std::make_unique<SealedStore>(
                QDir::current().absoluteFilePath(sealed),
                SealedStore::Sealer{ .seal = isPortable() ? SealedStore::Turn() : SealedStore::Turn(&Sealing::seal), .open = &Sealing::open });
            static_cast<INISettingsObject*>(m_settings.get())->setSealed(m_sealed.get(), { "ModrinthToken", "FlameKeyOverride", "ProxyPass", "GoogleDrive" });
        }
        // The updater's own settings were renamed along with the binary
        if (!QFileInfo::exists("portallauncher_update.cfg") && QFileInfo::exists("prismlauncher_update.cfg")) {
            QFile::copy("prismlauncher_update.cfg", "portallauncher_update.cfg");
        }

        // Theming
        m_settings->registerSetting("IconTheme", QString());
        m_settings->registerSetting("ApplicationTheme", QString());
        m_settings->registerSetting("BackgroundCat", QString("kitteh"));

        // Remembered state
        m_settings->registerSetting("LastUsedGroupForNewInstance", QString());

        m_settings->registerSetting("MenuBarInsteadOfToolBar", false);

        m_settings->registerSetting("NumberOfConcurrentTasks", 10);
        m_settings->registerSetting("NumberOfConcurrentDownloads", 6);
        m_settings->registerSetting("NetworkRetryLimit", 2);
        m_settings->registerSetting("RequestTimeout", 15);
        // KiB a second for all downloads together, 0 for none; and when it holds: "always" or "playing".
        m_settings->registerSetting("DownloadLimit", 0);
        m_settings->registerSetting("DownloadLimitWhen", "always");

        QString defaultMonospace;
        int defaultSize = 11;
#ifdef Q_OS_WIN32
        defaultMonospace = "Courier";
        defaultSize = 10;
#elif defined(Q_OS_MACOS)
        defaultMonospace = "Menlo";
#else
        defaultMonospace = "Monospace";
#endif

        // resolve the font so the default actually matches
        QFont consoleFont;
        consoleFont.setFamily(defaultMonospace);
        consoleFont.setStyleHint(QFont::Monospace);
        consoleFont.setFixedPitch(true);
        QFontInfo consoleFontInfo(consoleFont);
        QString resolvedDefaultMonospace = consoleFontInfo.family();
        QFont resolvedFont(resolvedDefaultMonospace);
        qDebug().nospace() << "Detected default console font: " << resolvedDefaultMonospace
                           << ", substitutions: " << QFont::substitutions().join(',');

        m_settings->registerSetting("ConsoleFont", resolvedDefaultMonospace);
        m_settings->registerSetting("ConsoleFontSize", defaultSize);
        m_settings->registerSetting("ConsoleMaxLines", 100000);
        m_settings->registerSetting("ConsoleOverflowStop", true);

        logModel->setMaxLines(getConsoleMaxLines(settings()));
        logModel->setStopOnOverflow(shouldStopOnConsoleOverflow(settings()));
        logModel->setOverflowMessage(tr("Cannot display this log since the log length surpassed %1 lines.").arg(logModel->getMaxLines()));

        // Folders
        m_settings->registerSetting("InstanceDir", "instances");
        m_settings->registerSetting("AdditionalInstanceDirs", "[]");
        m_settings->registerSetting("LastUsedInstDirForNewInstance", "");
        m_settings->registerSetting({ "CentralModsDir", "ModsDir" }, "mods");
        m_settings->registerSetting("IconsDir", "icons");
        m_settings->registerSetting("DownloadsDir", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
        m_settings->registerSetting("DownloadsDirWatchRecursive", false);
        m_settings->registerSetting("MoveModsFromDownloadsDir", false);
        m_settings->registerSetting("SkinsDir", "skins");
        m_settings->registerSetting("JavaDir", "java");
        m_settings->registerSetting("TemplateDir", "instance-template");

#ifdef Q_OS_MACOS
        // Folder security-scoped bookmarks
        m_settings->registerSetting("InstanceDirBookmark", "");
        m_settings->registerSetting("CentralModsDirBookmark", "");
        m_settings->registerSetting("IconsDirBookmark", "");
        m_settings->registerSetting("DownloadsDirBookmark", "");
        m_settings->registerSetting("SkinsDirBookmark", "");
        m_settings->registerSetting("JavaDirBookmark", "");
        m_settings->registerSetting("TemplateDirBookmark", "");
#endif

        // Editors
        m_settings->registerSetting("JsonEditor", QString());

        // Language
        m_settings->registerSetting("Language", QString());
        m_settings->registerSetting("UseSystemLocale", false);

        // Console
        m_settings->registerSetting("ShowConsole", false);
        m_settings->registerSetting("AutoCloseConsole", false);
        m_settings->registerSetting("ShowConsoleOnError", true);
        m_settings->registerSetting("LogPrePostOutput", true);

        // Window Size
        m_settings->registerSetting({ "LaunchMaximized", "MCWindowMaximize" }, false);
        m_settings->registerSetting({ "MinecraftWinWidth", "MCWindowWidth" }, 854);
        m_settings->registerSetting({ "MinecraftWinHeight", "MCWindowHeight" }, 480);

        // Proxy Settings
        m_settings->registerSetting("ProxyType", "None");
        m_settings->registerSetting({ "ProxyAddr", "ProxyHostName" }, "127.0.0.1");
        m_settings->registerSetting("ProxyPort", 8080);
        m_settings->registerSetting({ "ProxyUser", "ProxyUsername" }, "");
        m_settings->registerSetting({ "ProxyPass", "ProxyPassword" }, "");

        // Memory
        m_settings->registerSetting({ "MinMemAlloc", "MinMemoryAlloc" }, 512);
        m_settings->registerSetting({ "MaxMemAlloc", "MaxMemoryAlloc" }, SysInfo::defaultMaxJvmMem());
        m_settings->registerSetting("MemoryByPortal", Onboarding::NotNoted);
        m_settings->registerSetting("LowMemWarning", true);

        // Java Settings
        m_settings->registerSetting("JavaPath", "");
        m_settings->registerSetting("JavaSignature", "");
        m_settings->registerSetting("JavaArchitecture", "");
        m_settings->registerSetting("JavaRealArchitecture", "");
        m_settings->registerSetting("JavaVersion", "");
        m_settings->registerSetting("JavaVendor", "");
        m_settings->registerSetting("LastHostname", "");
        m_settings->registerSetting("PinnedJavaPaths", "{}");
        m_settings->registerSetting("JvmArgs", "");
        m_settings->registerSetting("OptimizedGcArgs", false);
        m_settings->registerSetting("OptimizedGcPreset", "g1");

        // Discord Rich Presence
        m_settings->registerSetting("DiscordPresenceEnabled", false);
        m_settings->registerSetting("DiscordClientId", "");
        // "pack": what the switches below say. "minecraft": only that Minecraft is being played.
        m_settings->registerSetting("DiscordDetail", "pack");
        m_settings->registerSetting("DiscordShowLauncher", true);
        m_settings->registerSetting("DiscordShowName", true);
        m_settings->registerSetting("DiscordShowVersion", true);
        m_settings->registerSetting("DiscordShowLoader", true);
        m_settings->registerSetting("DiscordShowElapsed", true);
        m_settings->registerSetting("DiscordShowPlaytime", false);
        m_settings->registerSetting("DiscordShowIcon", true);
        m_settings->registerSetting("DiscordShowButton", true);
        m_settings->registerSetting("DiscordShowGetPortal", true);
        // The two lines in the person's own words. Empty: Portal's.
        m_settings->registerSetting("DiscordLine1", "");
        m_settings->registerSetting("DiscordLine2", "");

        // Whether friends see what you are playing, on Portal and on Modrinth. It was first only for Modrinth,
        // and its old name is still read, so the choice made then stays.
        m_settings->registerSetting(QStringList{ "ShowWhatIPlay", "ModrinthPresenceEnabled" }, true);
        // Whether the player's own account page on the website may show the messages that are kept on this PC
        m_settings->registerSetting("MessagesOnWebsite", true);

        // The Portal account: the chosen Minecraft account, on Portal's own service. It is the Microsoft account,
        // one to one, so it is on from the first sign-in; setup and a one-time note say so, and Settings switches it off.
        m_settings->registerSetting("PortalAccountEnabled", true);
        // The account has been switched on here at least once; and, separately, its existence was mentioned once.
        m_settings->registerSetting("PortalAccountIntroduced", false);
        m_settings->registerSetting("PortalAccountTold", false);
        // Portal accounts whose Modrinth link was undone on purpose: never linked again by themselves.
        m_settings->registerSetting("PortalModrinthDeclined", QStringList());
        // Launcher settings that are about you rather than about this PC follow the account.
        m_settings->registerSetting("PortalKeepSettings", true);
        // The player asked to follow the worlds in Minecraft's own folder too (lifetime/LifeKeeper).
        m_settings->registerSetting("LifetimeOwnFolder", false);
        // Instances the player left out of their statistics (stats/HiddenStats).
        m_settings->registerSetting("StatsHiddenInstances", "");
        // The person was told once that playing in each other's worlds connects the two PCs directly.
        m_settings->registerSetting("PortalDirectTold", false);
        // Who may come into a singleplayer world: off, ask (each time) or friends.
        m_settings->registerSetting("WorldHosting", "ask");
        // Friends who were let into it are told which mods it runs, by file name, so their launcher can get the same ones.
        m_settings->registerSetting("TellFriendsMods", true);
        // Friends see the public server being played on and can go there too.
        m_settings->registerSetting("FriendsFollowServers", false);

        // Update channel: also offer GitHub pre-releases when set
        m_settings->registerSetting("UpdaterBetaChannel", false);
        // The account has the tester badge, and the one test that is followed (empty: every early version)
        m_settings->registerSetting("PortalTester", false);
        m_settings->registerSetting("PortalTest", "");

        // Shrink resource packs before uploading them to a shared instance
        m_settings->registerSetting("OptimizeSharedPacks", true);
        m_settings->registerSetting("IgnoreJavaCompatibility", false);
        m_settings->registerSetting("IgnoreJavaWizard", false);
        PortalSettings::registerAutomaticJava(*m_settings);
        // Used to reliably determine the true version of Java currently installed via the options above
        m_settings->registerSetting("AutomaticJavaHashes", "{}");
        m_settings->registerSetting("UserAskedAboutAutomaticJavaDownload", false);

        // Legacy settings
        m_settings->registerSetting("OnlineFixes", false);

        // Native library workarounds
        m_settings->registerSetting("UseNativeOpenAL", false);
        m_settings->registerSetting("CustomOpenALPath", "");
        m_settings->registerSetting("UseNativeGLFW", false);
        m_settings->registerSetting("CustomGLFWPath", "");
        m_settings->registerSetting("UseNativeSDL", false);
        m_settings->registerSetting("CustomSDLPath", "");

        // Performance related options
        m_settings->registerSetting("EnableFeralGamemode", false);
        m_settings->registerSetting("EnableMangoHud", false);
        m_settings->registerSetting("UseDiscreteGpu", false);
        m_settings->registerSetting("UseZink", false);

        // Portal Runtime, the performance layer. Nothing changes until the master switch is on.
        m_settings->registerSetting("RuntimeBoost", false);
        m_settings->registerSetting("RuntimeTunedJava", true);
        m_settings->registerSetting("RuntimeLaunchTiming", true);
        m_settings->registerSetting("RuntimeHighPerformanceGpu", true);
        m_settings->registerSetting("RuntimeProcessTuning", true);
        m_settings->registerSetting("RuntimeManagedMods", true);
        m_settings->registerSetting("RuntimeModTier", "safe");
        m_settings->registerSetting("RuntimeKeepReady", false);

        // Games run in a sandbox, see sandbox/GameBox.h. Mods may start other programs in there only when that is said.
        m_settings->registerSetting("Sandbox", false);
        m_settings->registerSetting("SandboxHelpers", false);
        // Asked once whether to turn it on
        m_settings->registerSetting("SandboxOffered", false);

        // Game time
        m_settings->registerSetting("ShowGameTime", true);
        m_settings->registerSetting("ShowGlobalGameTime", true);
        m_settings->registerSetting("RecordGameTime", true);
        // Portal removes what it fetched and nothing needs any more, see care/Housekeeper.h
        m_settings->registerSetting("AutoHousekeeping", true);
        // Experimental: older world backups lose what they have in common, see worldshrink/BackupVault.h
        m_settings->registerSetting("ShrinkOldBackups", false);
        // Experimental: everything else is kept packed by the drive, see diskpress/Smaller.h
        m_settings->registerSetting("KeepFilesSmall", false);
        m_settings->registerSetting("ShowGameTimeWithoutDays", false);

        // Minecraft mods
        m_settings->registerSetting("ModMetadataDisabled", false);
        m_settings->registerSetting("ModDependenciesDisabled", false);
        m_settings->registerSetting("SkipModpackUpdatePrompt", false);
        m_settings->registerSetting("ShowModIncompat", false);
        m_settings->registerSetting("DownloadGameFilesDuringInstanceCreation", true);
        m_settings->registerSetting("ModUpdateReleaseTypes", "[]");

        // Minecraft offline player name
        m_settings->registerSetting("LastOfflinePlayerName", "");

        // Wrapper command for launch
        m_settings->registerSetting("WrapperCommand", "");

        // Custom Commands
        m_settings->registerSetting({ "PreLoadCommand", "PreLoadCmd" }, "");
        m_settings->registerSetting({ "PreLaunchCommand", "PreLaunchCmd" }, "");
        m_settings->registerSetting({ "PostExitCommand", "PostExitCmd" }, "");

        // The cat
        m_settings->registerSetting("EnableCat", true);
        m_settings->registerSetting("TheCat", false);
        m_settings->registerSetting("CatOpacity", 100);
        m_settings->registerSetting("CatFit", "fit");

        m_settings->registerSetting("StatusBarVisible", true);

        m_settings->registerSetting("ToolbarsLocked", false);

        // Instance
        m_settings->registerSetting("InstSortMode", "Name");
        m_settings->registerSetting("InstRenamingMode", "AskEverytime");
        m_settings->registerSetting("EditInstanceOnDoubleClick", false);
        m_settings->registerSetting("SelectedInstance", QString());

        // Window state and geometry
        m_settings->registerSetting("MainWindowState", "");
    // The new interface: where its window was, whether it draws its own title bar, and the way back to the old window
    m_settings->registerSetting("ShellWindowGeometry", "");
    m_settings->registerSetting("ChatWindowGeometry", "");
    m_settings->registerSetting("ShellCustomTitleBar", true);
    m_settings->registerSetting("ClassicInterface", false);
    // A change counts from the next start.
    m_shellUnavailable = m_shellUnavailable || m_settings->get("ClassicInterface").toBool();
        m_settings->registerSetting("MainWindowGeometry", "");

        m_settings->registerSetting("ConsoleWindowState", "");
        m_settings->registerSetting("ConsoleWindowGeometry", "");

        m_settings->registerSetting("SettingsGeometry", "");

        m_settings->registerSetting("PagedGeometry", "");

        m_settings->registerSetting("NewInstanceGeometry", "");

        m_settings->registerSetting("UpdateDialogGeometry", "");

        m_settings->registerSetting("NewsGeometry", "");

        m_settings->registerSetting("ModDownloadGeometry", "");
        m_settings->registerSetting("RPDownloadGeometry", "");
        m_settings->registerSetting("TPDownloadGeometry", "");
        m_settings->registerSetting("ShaderDownloadGeometry", "");
        m_settings->registerSetting("DataPackDownloadGeometry", "");

        // data pack window
        // in future, more pages may be added - so this name is chosen to avoid needing migration
        m_settings->registerSetting("WorldManagementGeometry", "");

        // HACK: This code feels so stupid is there a less stupid way of doing this?
        {
            m_settings->registerSetting("PastebinURL", "");
            m_settings->registerSetting("PastebinType", static_cast<int>(PasteUpload::Type::Mclogs));
            m_settings->registerSetting("PastebinCustomAPIBase", "");

            QString pastebinURL = m_settings->get("PastebinURL").toString();

            bool userHadDefaultPastebin = pastebinURL == "https://0x0.st";
            if (!pastebinURL.isEmpty() && !userHadDefaultPastebin) {
                m_settings->set("PastebinType", static_cast<int>(PasteUpload::Type::NullPointer));
                m_settings->set("PastebinCustomAPIBase", pastebinURL);
                m_settings->reset("PastebinURL");
            }

            bool ok = false;
            int pasteType = m_settings->get("PastebinType").toInt(&ok);
            // If PastebinType is invalid then reset the related settings.
            if (!ok || !PasteUpload::Type(pasteType).isValid()) {
                m_settings->reset("PastebinType");
                m_settings->reset("PastebinCustomAPIBase");
            }
        }
        {
            auto resetIfInvalid = [this](const Setting* setting) {
                if (const auto value = setting->get().toString(); !value.isEmpty()) {
                    if (const QUrl url(value); !url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
                        m_settings->reset(setting->id());
                    }
                }
            };

            // Meta URL
            resetIfInvalid(m_settings->registerSetting("MetaURLOverride", "").get());

            // Resource URL
            resetIfInvalid(m_settings->registerSetting({ "ResourceURLOverride", "ResourceURL" }, "").get());

            // Legacy FML libs URL
            resetIfInvalid(m_settings->registerSetting("LegacyFMLLibsURLOverride", "").get());
        }

        m_settings->registerSetting("MetaRefreshOnLaunch", true);
        m_settings->registerSetting("CloseAfterLaunch", false);
        m_settings->registerSetting("QuitAfterGameStop", false);

        m_settings->registerSetting("Env", "{}");

        m_settings->registerSetting("WorldTools", "{}");

        // Custom Microsoft Authentication Client ID
        m_settings->registerSetting("MSAClientIDOverride", "");

        // Custom Flame API Key
        m_settings->registerSetting({ "FlameKeyOverride", "CFKeyOverride" }, "");

        m_settings->registerSetting("FallbackMRBlockedMods", true);
        m_settings->registerSetting("ModrinthToken", "");
        // Which Google Drive each Portal account on this PC put its shared worlds in, and the permission for it.
        m_settings->registerSetting("GoogleDrive", "");
        m_settings->registerSetting("CheckPackUpdates", true);
        m_settings->registerSetting("UserAgentOverride", "");

        // FTBApp instances
        m_settings->registerSetting("FTBAppInstancesPath", "");

        // Extra folders the "Other Launchers" import page looks in (';' separated)
        m_settings->registerSetting("ImportLauncherPaths", "");

        // Custom Technic Client ID
        m_settings->registerSetting("TechnicClientID", "");

        m_settings->registerSetting("DisclosureFilter", "[]");
        // Init page provider
        {
            m_globalSettingsProvider = std::make_unique<GenericPageProvider>("");
            m_globalSettingsProvider->addPage<LauncherPage>();
            m_globalSettingsProvider->addPage<LanguagePage>();
            m_globalSettingsProvider->addPage<AppearancePage>();
            m_globalSettingsProvider->addPage<MinecraftPage>();
            m_globalSettingsProvider->addPage<JavaPage>();
            m_globalSettingsProvider->addPage<AccountListPage>();
            m_globalSettingsProvider->addPage<PortalPage>();
            m_globalSettingsProvider->addPage<StoragePage>();
            m_globalSettingsProvider->addPage<APIPage>();
            m_globalSettingsProvider->addPage<ExternalToolsPage>();
            m_globalSettingsProvider->addPage<ProxyPage>();
        }

        qInfo() << "<> Settings loaded.";

        // The graphics driver is woken beside the rest of start-up when the new window is coming.
        if (!m_shellUnavailable && m_instanceIdToLaunch.isEmpty())
            Portal::warmGraphics();
    }

#ifndef QT_NO_ACCESSIBILITY
    QAccessible::installFactory(groupViewAccessibleFactory);
#endif /* !QT_NO_ACCESSIBILITY */

    StartupGuard::stage("setting up its network");
    // initialize network access and proxy setup
    {
        m_network.reset(new Net::NetworkAccess());
        QString proxyTypeStr = settings()->get("ProxyType").toString();
        QString addr = settings()->get("ProxyAddr").toString();
        int port = settings()->get("ProxyPort").value<qint16>();
        QString user = settings()->get("ProxyUser").toString();
        QString pass = settings()->get("ProxyPass").toString();
        updateProxySettings(proxyTypeStr, addr, port, user, pass);
        qInfo() << "<> Network done.";
    }

    // Instance icons
    {
        auto setting = APPLICATION->settings()->getSetting("IconsDir");
        QStringList instFolders = { ":/icons/multimc/32x32/instances/", ":/icons/multimc/50x50/instances/",
                                    ":/icons/multimc/128x128/instances/", ":/icons/multimc/scalable/instances/" };
        m_icons.reset(new IconList(instFolders, setting->get().toString()));
        connect(setting.get(), &Setting::SettingChanged, this,
                [this](const Setting&, const QVariant& value) { m_icons->directoryChanged(value.toString()); });
        qInfo() << "<> Instance icons initialized.";
    }

    // Themes
    m_themeManager = std::make_unique<ThemeManager>();

#ifdef Q_OS_MACOS
    // for macOS: getting directory settings will generate URL security-scoped bookmarks if needed and not present
    // this facilitates a smooth transition from a non-sandboxed version of the launcher, that likely can access the directory,
    // and a sandboxed version that can't access the directory without a bookmark
    // this section can likely be removed once the sandboxed version has been released for a while and migrations aren't done anymore
    {
        m_settings->get("InstanceDir");
        m_settings->get("CentralModsDir");
        m_settings->get("IconsDir");
        m_settings->get("DownloadsDir");
        m_settings->get("SkinsDir");
        m_settings->get("JavaDir");
        m_settings->get("TemplateDir");
    }
#endif

    StartupGuard::stage("loading your instances");
#if defined Q_OS_WIN32
    // For checking the startup guard on a test machine: a start that hangs here, or goes down here. Safe mode skips both.
    if (!StartupGuard::safeMode()) {
        if (const int hold = qEnvironmentVariableIntValue("PORTAL_TEST_STALL_START"); hold > 0)
            std::this_thread::sleep_for(std::chrono::seconds(hold));
        if (qEnvironmentVariable("PORTAL_TEST_CRASH_START") == QLatin1String("crash"))
            RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        if (qEnvironmentVariable("PORTAL_TEST_CRASH_START") == QLatin1String("abort"))
            std::abort();
        if (qEnvironmentVariable("PORTAL_TEST_CRASH_START") == QLatin1String("terminate"))
            std::terminate();
    }
#endif
    // initialize and load all instances
    {
        auto instDirSetting = m_settings->getSetting("InstanceDir");
        auto additionalInstanceDirsSetting = m_settings->getSetting("AdditionalInstanceDirs");
        // instance path: check for problems with '!' in instance path and warn the user in the log
        // and remember that we have to show him a dialog when the gui starts (if it does so)
        QString instDir = m_settings->get("InstanceDir").toString();
        qInfo() << "Instance path              :" << instDir;
        if (FS::checkProblemticPathJava(QDir(instDir))) {
            qWarning() << "Your instance path contains \'!\' and this is known to cause java problems!";
        }
        QStringList additionalDirs = InstanceDirList::read(m_settings->get("AdditionalInstanceDirs"));
        QStringList allInstDirs;
        allInstDirs << instDir;
        for (const auto& dir : additionalDirs) {
            if (!dir.isEmpty() && !allInstDirs.contains(dir)) {
                allInstDirs << dir;
            }
        }

        m_instances.reset(new InstanceList(m_settings.get(), allInstDirs, this));
        connect(instDirSetting.get(), &Setting::SettingChanged, m_instances.get(), &InstanceList::on_InstFolderChanged);
        connect(additionalInstanceDirsSetting.get(), &Setting::SettingChanged, m_instances.get(), &InstanceList::on_InstFolderChanged);
        // The new window comes up first and its library fills in after. Whatever needs the
        // instances at once still gets them here: one named on the command line, something to
        // import, the classic window, and the first run (which asks how many there are).
        const QString firstRun = m_settings->getOrRegisterSetting(Onboarding::kSeenKey, QString())->get().toString();
        const bool later = !m_shellUnavailable && m_instanceIdToLaunch.isEmpty() && m_instanceIdToShowWindowOf.isEmpty() &&
                           m_urlsToImport.isEmpty() && !m_cli.isQuery() && !firstRun.isEmpty() &&
                           firstRun != QLatin1String(Onboarding::kStarted);
        if (later) {
            qInfo() << "Loading instances once the window is up.";
            m_instances->loadListLater();
        } else {
            qInfo() << "Loading Instances...";
            m_instances->loadList();
            qInfo() << "<> Instances loaded.";
        }
    }

    StartupGuard::stage("loading your accounts");
    // and accounts
    {
        m_accounts.reset(new AccountList(this));
        qInfo() << "Loading accounts...";
        m_accounts->setListFilePath("accounts.json", true);
        m_accounts->setSealed(m_sealed.get());
        connect(m_accounts.get(), &AccountList::listReadLate, m_accounts.get(), &AccountList::fillQueue);
        m_accounts->loadList();
        m_accounts->fillQueue();
        qInfo() << "<> Accounts loaded.";
    }

    // init the http meta cache
    {
        m_metacache.reset(new HttpMetaCache("metacache"));
        m_metacache->addBase("asset_indexes", QDir("assets/indexes").absolutePath());
        m_metacache->addBase("libraries", QDir("libraries").absolutePath());
        m_metacache->addBase("fmllibs", QDir("mods/minecraftforge/libs").absolutePath());
        m_metacache->addBase("general", QDir("cache").absolutePath());
        m_metacache->addBase("ATLauncherPacks", QDir("cache/ATLauncherPacks").absolutePath());
        m_metacache->addBase("FTBPacks", QDir("cache/FTBPacks").absolutePath());
        m_metacache->addBase("TechnicPacks", QDir("cache/TechnicPacks").absolutePath());
        m_metacache->addBase("FlamePacks", QDir("cache/FlamePacks").absolutePath());
        m_metacache->addBase("FlameMods", QDir("cache/FlameMods").absolutePath());
        m_metacache->addBase("ModrinthPacks", QDir("cache/ModrinthPacks").absolutePath());
        m_metacache->addBase("ModrinthModpacks", QDir("cache/ModrinthModpacks").absolutePath());
        m_metacache->addBase("translations", QDir("translations").absolutePath());
        m_metacache->addBase("meta", QDir("meta").absolutePath());
        m_metacache->addBase("java", QDir("cache/java").absolutePath());
        m_metacache->addBase("feed", QDir("cache/feed").absolutePath());
        m_metacache->Load();
        qInfo() << "<> Cache initialized.";
    }

    StartupGuard::stage("loading its translations");
    // load translations
    {
        m_translations.reset(new TranslationsModel("translations"));
        qInfo() << "Your language is" << m_translations->selectedLanguage();
        qInfo() << "<> Translations loaded.";
    }

    // FIXME: what to do with these?
    m_profilers.insert("jprofiler", std::shared_ptr<BaseProfilerFactory>(new JProfilerFactory()));
    m_profilers.insert("jvisualvm", std::shared_ptr<BaseProfilerFactory>(new JVisualVMFactory()));
    m_profilers.insert("generic", std::shared_ptr<BaseProfilerFactory>(new GenericProfilerFactory()));
    for (const auto& profiler : m_profilers.values()) {
        profiler->registerSettings(m_settings.get());
    }

#ifdef Q_OS_MACOS
    connect(this, &Application::clickedOnDock, this, [this]() { this->showMainWindow(); });
#endif

    connect(this, &Application::aboutToQuit, this, [this]() {
        Leaving::begin();
        StartupGuard::closing();
        // First, while the pack pictures it may ask about are still there.
        DiscordPresence::get()->shutdown();
        // The new interface has to be torn down while Qt can still deliver
        // events. Left for the destructor, its image loading thread never
        // stops and the process hangs after the window is gone.
        if (m_shell) {
            delete m_shell;
            m_shell = nullptr;
        }
        if (m_closingShell) {
            delete m_closingShell;
            m_closingShell = nullptr;
        }
        delete std::exchange(m_classicBackend, nullptr);
        if (m_instances) {
            // save any remaining instance state
            m_instances->saveNow();
        }
        // The log stays open: what goes wrong from here on has to be in it too.
        if (logFile)
            logFile->flush();
    });

    StartupGuard::stage("looking for Java and the game's libraries");
    updateCapabilities();

    detectLibraries();

    // check update locks
    {
        auto updateLogPath = FS::PathCombine(m_dataPath, "logs", "prism_launcher_update.log");

        auto updateLock = QFileInfo(FS::PathCombine(m_dataPath, ".prism_launcher_update.lock"));
        if (updateLock.exists()) {
            auto [timestamp, from, to, target, lockDataPath] = readLockFile(updateLock.absoluteFilePath());
            auto infoMsg = tr("This installation has a update lock file present at: %1\n"
                              "\n"
                              "Timestamp: %2\n"
                              "Updating from version %3 to %4\n"
                              "Target install path: %5\n"
                              "Data Path: %6"
                              "\n"
                              "This likely means that a update attempt failed. Please ensure your installation is in working order before "
                              "proceeding.\n"
                              "Check the launcher updater log at: \n"
                              "%7\n"
                              "for details on the last update attempt.\n"
                              "\n"
                              "To delete this lock and proceed select \"Ignore\" below.")
                               .arg(updateLock.absoluteFilePath())
                               .arg(timestamp.toString(Qt::ISODate), from, to, target, lockDataPath)
                               .arg(updateLogPath);
            auto msgBox = QMessageBox(QMessageBox::Warning, tr("Update In Progress"), infoMsg, QMessageBox::Ignore | QMessageBox::Abort);
            // Enter carries on: quitting is a choice, never what a stray key does.
            msgBox.setDefaultButton(QMessageBox::Ignore);
            msgBox.setModal(true);
            // The updater's log may not be there (a data folder copied from another launcher brings its markers but not
            // its logs): the question is asked all the same, and Portal never stops over it.
            auto maybeRes = FS::read(updateLogPath);
            if (maybeRes)
                msgBox.setDetailedText(maybeRes.value());
            else
                qWarning() << "Failed to read update log:" << maybeRes.error();
            msgBox.setMinimumWidth(460);
            msgBox.adjustSize();
            auto res = msgBox.exec();
            switch (res) {
                case QMessageBox::Ignore: {
                    FS::deletePath(updateLock.absoluteFilePath());
                    break;
                }
                case QMessageBox::Abort:
                    [[fallthrough]];
                default: {
                    qDebug() << "Exiting because update lockfile is present";
                    QMetaObject::invokeMethod(this, []() { exit(1); }, Qt::QueuedConnection);
                    return;
                }
            }
        }

        auto updateFailMarker = QFileInfo(FS::PathCombine(m_dataPath, ".prism_launcher_update.fail"));
        if (updateFailMarker.exists()) {
            auto infoMsg = tr("An update attempt failed\n"
                              "\n"
                              "Please ensure your installation is in working order before "
                              "proceeding.\n"
                              "Check the launcher updater log at: \n"
                              "%1\n"
                              "for details on the last update attempt.")
                               .arg(updateLogPath);
            auto msgBox = QMessageBox(QMessageBox::Warning, tr("Update Failed"), infoMsg, QMessageBox::Ignore | QMessageBox::Abort);
            // Enter carries on: quitting is a choice, never what a stray key does.
            msgBox.setDefaultButton(QMessageBox::Ignore);
            msgBox.setModal(true);
            // The updater's log may not be there (a data folder copied from another launcher brings its markers but not
            // its logs): the question is asked all the same, and Portal never stops over it.
            auto maybeRes = FS::read(updateLogPath);
            if (maybeRes)
                msgBox.setDetailedText(maybeRes.value());
            else
                qWarning() << "Failed to read update log:" << maybeRes.error();
            msgBox.setMinimumWidth(460);
            msgBox.adjustSize();
            auto res = msgBox.exec();
            switch (res) {
                case QMessageBox::Ignore: {
                    FS::deletePath(updateFailMarker.absoluteFilePath());
                    break;
                }
                case QMessageBox::Abort:
                    [[fallthrough]];
                default: {
                    qDebug() << "Exiting because update lockfile is present";
                    QMetaObject::invokeMethod(this, []() { exit(1); }, Qt::QueuedConnection);
                    return;
                }
            }
        }

        auto updateSuccessMarker = QFileInfo(FS::PathCombine(m_dataPath, ".prism_launcher_update.success"));
        if (updateSuccessMarker.exists()) {
            auto infoMsg = tr("Update succeeded\n"
                              "\n"
                              "You are now running %1 .\n"
                              "Check the launcher updater log at: \n"
                              "%2\n"
                              "for details.")
                               .arg(BuildConfig.printableVersionString())
                               .arg(updateLogPath);
            auto res = FS::read(updateLogPath);
            if (res) {
                auto* msgBox = new QMessageBox(QMessageBox::Information, tr("Update Succeeded"), infoMsg, QMessageBox::Ok);
                msgBox->setDefaultButton(QMessageBox::Ok);
                msgBox->setDetailedText(res.value());
                msgBox->setAttribute(Qt::WA_DeleteOnClose);
                msgBox->setMinimumWidth(460);
                msgBox->adjustSize();
                msgBox->open();
            } else {
                // A marker without its log came with data copied from an older Portal: it was about that install, not this one.
                // Until 2.1.2 this stopped Portal on every start, before its window.
                qWarning() << "Dropping an update marker whose log is not there:" << res.error();
            }
            FS::deletePath(updateSuccessMarker.absoluteFilePath());
        }
    }

    // notify user if /tmp is mounted with `noexec` (#1693)
    QString jvmArgs = m_settings->get("JvmArgs").toString();
    if (jvmArgs.indexOf("java.io.tmpdir") == -1) { /* java.io.tmpdir is a valid workaround, so don't annoy */
        bool isTmpNoexec = false;

#if defined(Q_OS_LINUX)

        struct statvfs tmpStat{};
        statvfs("/tmp", &tmpStat);
        isTmpNoexec = ((tmpStat.f_flag & ST_NOEXEC) != 0U);

#elif defined(Q_OS_FREEBSD) || defined(Q_OS_OPENBSD)

        struct statfs tmp_stat;
        statfs("/tmp", &tmp_stat);
        isTmpNoexec = ((tmp_stat.f_flags & MNT_NOEXEC) != 0U);

#endif

        if (isTmpNoexec) {
            auto infoMsg =
                tr("Your /tmp directory is currently mounted with the 'noexec' flag enabled.\n"
                   "Some versions of Minecraft may not launch.\n"
                   "\n"
                   "You may solve this issue by remounting /tmp as 'exec' or setting "
                   "the java.io.tmpdir JVM argument to a writeable directory in a "
                   "filesystem where the 'exec' flag is set (e.g., /home/user/.local/tmp)\n");
            auto* msgBox = new QMessageBox(QMessageBox::Information, tr("Incompatible system configuration"), infoMsg, QMessageBox::Ok);
            msgBox->setDefaultButton(QMessageBox::Ok);
            msgBox->setAttribute(Qt::WA_DeleteOnClose);
            msgBox->setMinimumWidth(460);
            msgBox->adjustSize();
            msgBox->open();
        }
    }

    if (qgetenv("XDG_CURRENT_DESKTOP") == "gamescope") {
        installEventFilter(new ToolTipFilter);
    }

    // the setup wizard applies the selected theme itself before it is shown
    if (!createSetupWizard()) {
        m_themeManager->applyCurrentlySelectedTheme(true);
    }
    if (StartupGuard::safeMode()) {
        qInfo() << "Safe mode: software drawing, and no Discord, friends or play statistics for this start.";
    } else {
        StartupGuard::stage("connecting to Discord");
        DiscordPresence::get()->start();
        if (PortalAccount::Service::available()) {
            StartupGuard::stage("starting friends and play statistics");
            PortalAccount::Worlds::get();
            // A game the last run went down with is kept, and what waited is sent, without waiting for the next game.
            PortalAccount::PlayStats::get();
            Portal::Together::startKeeping();
        }
        StartupGuard::stage("reading the play time record");
        Portal::Lifetime::LifeKeeper::get()->begin();
    }
    // Before any game can start, and with or without a window: it counts the time played.
    Portal::Home::SessionRecorder::ensure();
    // Games that stood still when Portal went down without a goodbye: only it knows how to get them back.
    if (const int woken = PlayFlow::wakeLeftBehind(QDir(dataRoot()).filePath(QStringLiteral("portal-aside.json"))); woken > 0)
        qInfo() << "Woke" << woken << "games that were set aside when Portal last ended.";
    // Beside it: where each of those evenings was, and with whom.
    Portal::Evenings::EveningKeeper::get()->begin();
    StartupGuard::stage("opening its window");
    performMainStartupAction();
}

bool Application::createSetupWizard()
{
    // The new window has a first run of its own; this wizard belongs to the classic one.
    if (!m_shellUnavailable) {
        Onboarding::applyDefaultsInsteadOfWizard();
        return false;
    }
    bool javaRequired = [this]() {
        if (BuildConfig.JAVA_DOWNLOADER_ENABLED && settings()->get("AutomaticJavaDownload").toBool()) {
            return false;
        }
        bool ignoreJavaWizard = settings()->get("IgnoreJavaWizard").toBool();
        if (ignoreJavaWizard) {
            return false;
        }
        QString currentHostName = QHostInfo::localHostName();
        QString oldHostName = settings()->get("LastHostname").toString();
        if (currentHostName != oldHostName) {
            settings()->set("LastHostname", currentHostName);
            return true;
        }
        QString currentJavaPath = settings()->get("JavaPath").toString();
        QString actualPath = FS::ResolveExecutable(currentJavaPath);
        return actualPath.isNull();
    }();
    bool askjava = BuildConfig.JAVA_DOWNLOADER_ENABLED && !javaRequired && !settings()->get("AutomaticJavaDownload").toBool() &&
                   !settings()->get("AutomaticJavaSwitch").toBool() && !settings()->get("UserAskedAboutAutomaticJavaDownload").toBool();
    bool pasteInterventionRequired = settings()->get("PastebinURL") != "";
    bool validWidgets = m_themeManager->isValidApplicationTheme(settings()->get("ApplicationTheme").toString());
    bool validIcons = m_themeManager->isValidIconTheme(settings()->get("IconTheme").toString());
    bool login = !m_accounts->anyAccountIsValid() && (capabilities().testAnyFlags(Application::SupportsMSA));
    bool themeInterventionRequired = !validWidgets || !validIcons;
    bool wizardRequired = javaRequired || pasteInterventionRequired || themeInterventionRequired || askjava || login;
    if (wizardRequired) {
        const bool darkMode = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
        // set default theme after going into theme wizard
        if (!validIcons) {
            QString defaultIconTheme;
            if (QApplication::style()->name() == "breeze") {
                defaultIconTheme = darkMode ? "breeze_dark" : "breeze_light";
            } else {
                defaultIconTheme = darkMode ? "flat_white" : "flat";
            }

            settings()->set("IconTheme", defaultIconTheme);
        }
        if (!validWidgets) {
#if defined(Q_OS_LINUX)
            const QString style = "system";
#else
            const QString style = darkMode ? QStringLiteral("dark") : QStringLiteral("bright");

#endif

            settings()->set("ApplicationTheme", style);
        }

        m_themeManager->applyCurrentlySelectedTheme(true);

        SetupWizard setupWizard;
        if (javaRequired) {
            setupWizard.addPage(new JavaWizardPage(&setupWizard));
        } else if (askjava) {
            setupWizard.addPage(new AutoJavaWizardPage(&setupWizard));
        }

        if (pasteInterventionRequired) {
            setupWizard.addPage(new PasteWizardPage(&setupWizard));
        }

        if (themeInterventionRequired) {
            setupWizard.addPage(new ThemeWizardPage(&setupWizard));
        }

        if (login) {
            setupWizard.addPage(new LoginWizardPage(&setupWizard));
        }
        if (setupWizard.exec() != QDialog::Accepted) {
            qWarning() << "Setup wizard was not completed; continuing with the current settings";
        }
    }

    return wizardRequired;
}

bool Application::updaterEnabled()
{
#if defined(Q_OS_MACOS)
#if defined(SPARKLE_ENABLED)
    return BuildConfig.UPDATER_ENABLED;
#else
    // Sparkle is the only way a Mac build installs updates, and it is only built with an appcast
    // and its key (see MACOSX_SPARKLE_UPDATE_FEED_URL). BuildConfig.UPDATER_ENABLED is still true
    // there because the GitHub repository is set, but there is no updater to check with or
    // install from: the settings page offers the download instead (SourceUpdate).
    return false;
#endif
#else
    return BuildConfig.UPDATER_ENABLED && QFileInfo(FS::PathCombine(m_rootPath, updaterBinaryName())).isFile();
#endif
}

QString Application::updaterBinaryName()
{
    auto exeName = QStringLiteral("%1_updater").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME);
#if defined Q_OS_WIN32
    exeName.append(".exe");
#else
    exeName.prepend("bin/");
#endif
    return exeName;
}

bool Application::event(QEvent* event)
{
#ifdef Q_OS_MACOS
    if (event->type() == QEvent::ApplicationStateChange) {
        auto ev = static_cast<QApplicationStateChangeEvent*>(event);

        if (m_prevAppState == Qt::ApplicationActive && ev->applicationState() == Qt::ApplicationActive) {
            emit clickedOnDock();
        }
        m_prevAppState = ev->applicationState();
    }
#endif

    if (event->type() == QEvent::FileOpen) {
        // How macOS hands over a link or a file, also the one Portal was started with: that one can come before there is
        // a launcher to open it, and waits with those from the command line.
        const QUrl url = static_cast<QFileOpenEvent*>(event)->url();
        if (status() == Initialized)
            openUrls({ url });
        else
            m_urlsToImport.append(url);
    }

    return QApplication::event(event);
}

void Application::sayCli(const Cli::Answer& answer)
{
    if (m_cli.json)
        Cli::Output::out(QString::fromUtf8(answer.json()));
    else if (answer.exit == Cli::Ok)
        Cli::Output::out(answer.text(m_cli.kind));
    else
        Cli::Output::error(answer.problem + QLatin1Char('\n'));
}

void Application::finishCli(const Cli::Answer& answer)
{
    sayCli(answer);
    m_exitCode = answer.exit;
    m_status = answer.exit == Cli::Ok ? Application::Succeeded : Application::Failed;
}

namespace {

QString noAccountNamed(const QString& profile)
{
    return Application::tr("The shortcut plays as %1, and no account here has that name. Sign in with it, or make the shortcut again.").arg(profile);
}

}  // namespace

void Application::performMainStartupAction()
{
    m_status = Application::Initialized;
    if (m_cli.kind == Cli::Command::Kind::Import) {
        // Asked for from a terminal: the instance is added and the launcher goes again, without a window.
        Cli::runImport(m_cli, this, [this](const Cli::Answer& answer) {
            sayCli(answer);
            const int code = answer.exit;
            // Queued, so it also ends a run whose event loop has not started yet.
            QMetaObject::invokeMethod(this, [code] { QCoreApplication::exit(code); }, Qt::QueuedConnection);
        });
        return;
    }
    QString notStarted;
    if (!m_instanceIdToLaunch.isEmpty()) {
        auto* inst = instances()->getInstanceById(m_instanceIdToLaunch);
        if (!inst) {
            notStarted = tr("There is no instance \"%1\" here any more. It may have been removed or renamed.").arg(m_instanceIdToLaunch);
        } else {
            MinecraftTarget::Ptr targetToJoin = nullptr;
            MinecraftAccountPtr accountToUse = nullptr;
            Net::Online::get()->listen();

            qDebug() << "<> Instance" << m_instanceIdToLaunch << "launching";
            if (!m_serverToJoin.isEmpty()) {
                // FIXME: validate the server string
                targetToJoin.reset(new MinecraftTarget(MinecraftTarget::parse(m_serverToJoin, false)));
                qDebug() << "   Launching with server" << m_serverToJoin;
            } else if (!m_worldToJoin.isEmpty()) {
                targetToJoin.reset(new MinecraftTarget(MinecraftTarget::parse(m_worldToJoin, true)));
                qDebug() << "   Launching with world" << m_worldToJoin;
            }

            if (!m_profileToUse.isEmpty()) {
                accountToUse = accounts()->getAccountByProfileName(m_profileToUse);
                if (accountToUse)
                    qDebug() << "   Launching with account" << m_profileToUse;
                else
                    notStarted = noAccountNamed(m_profileToUse);
            }

            const bool started = notStarted.isEmpty() && launch(inst, m_launchOffline ? LaunchMode::Offline : LaunchMode::Normal, targetToJoin, accountToUse,
                                                                m_offlineName, m_warmLaunch, &notStarted);

            // A link that came meanwhile needs the window it opens in.
            if (started && !m_showMainWindow && m_urlsToImport.isEmpty()) {
                reachedOpen();  // a game started from a shortcut: no window is wanted
                return;
            }
        }
    }
    if (!m_instanceIdToShowWindowOf.isEmpty()) {
        auto* inst = instances()->getInstanceById(m_instanceIdToShowWindowOf);
        if (inst) {
            qDebug() << "<> Showing window of instance " << m_instanceIdToShowWindowOf;
            showInstanceWindow(inst);
            reachedOpen();
            if (m_urlsToImport.isEmpty())
                return;
        }
    }
    if (!m_mainWindow && !m_shell) {
        // normal main window
        showMainWindow(false);
        qDebug() << "<> Main window shown.";
    }
    if (!notStarted.isEmpty())
        sayNotStarted(notStarted);

    // initialize the updater
    if (updaterEnabled()) {
        qDebug() << "Initializing updater";
#ifdef Q_OS_MACOS
#if defined(SPARKLE_ENABLED)
        m_updater.reset(new MacSparkleUpdater());
#endif
#else
        // Portal looks for updates itself, in either style, without holding the window still for the
        // updater's answer.
        auto lookInShell = [this] {
            const Portal::Window* backend = m_shell ? m_shell : m_classicBackend;
            Portal::Settings* shellSettings = backend ? backend->settings() : nullptr;
            if (!shellSettings)
                return false;
            shellSettings->checkForUpdatesInBackground();
            return true;
        };
        m_updater.reset(new PrismExternalUpdater(m_mainWindow, m_rootPath, m_dataPath, lookInShell));
#endif
        qDebug() << "<> Updater started.";
    }

    // Invite, friend and instance links belong to the new window; what it does not take goes on to the import code.
    Portal::FriendsLinks::deliver(m_urlsToImport);
    if (!m_urlsToImport.isEmpty()) {
        qDebug() << "<> Importing from url:" << m_urlsToImport;
        legacyMainWindow()->processURLs(m_urlsToImport);
    }
}

void Application::openUrls(QList<QUrl> urls)
{
    // A game started from a shortcut runs without a window, and a link needs one to open in.
    if (!m_shell && !m_mainWindow)
        showMainWindow(false);
    // Invite, friend and instance links belong to the new window; what it does not take goes on to the import code.
    Portal::FriendsLinks::deliver(urls);
    if (!urls.isEmpty())
        legacyMainWindow()->processURLs(urls);
}

void Application::showFatalErrorMessage(const QString& title, const QString& content)
{
    m_status = Application::Failed;
    // The user is told what is wrong: not a start that stopped without a word.
    StartupGuard::settled();
    auto* dialog = CustomMessageBox::selectable(nullptr, title, content, QMessageBox::Critical);
    dialog->exec();
}

void Application::reachedOpen()
{
    StartupGuard::settled();
    if (std::exchange(m_opened, true))
        return;
    // Not in the first moments of the window, which has enough to do.
    QTimer::singleShot(3000, this, &Application::settleSignIns);
}

void Application::settleSignIns()
{
    if (!m_sealed)
        return;
    m_sealed->tryAgain();
    static_cast<INISettingsObject*>(m_settings.get())->settleSealed();
    m_accounts->settleSealed();
    emit m_accounts->signInsSealedChanged();
}

QString Application::signInKeeping() const
{
    if (isPortable())
        return QStringLiteral("portable");
    if (!Sealing::works())
        return QStringLiteral("file");
    const auto* settings = static_cast<const INISettingsObject*>(m_settings.get());
    if (settings->anyClosed())
        return QStringLiteral("unopened");
    return m_sealed && settings->allSealed() && m_accounts->signInsSealed() ? QStringLiteral("sealed") : QStringLiteral("unsealed");
}

Application::~Application()
{
    // Background work uses the instances, the settings, the network and the log, so it ends before any of them goes.
    Leaving::finishWork();
    // A start that had nothing to show (a command it answered itself) went well too.
    if (m_status == Application::Succeeded)
        StartupGuard::settled();
    // The session ended the way a session ends: the next start has nothing to tell.
    if (logFile && !m_dataPath.isEmpty())
        CrashReport::end(FS::PathCombine(m_dataPath, "logs"));
    // Shut down logger by setting the logger function to nothing. A thread can be inside it, or wait to get in.
    qInstallMessageHandler(nullptr);
    const std::lock_guard<std::mutex> lock(s_loggerMutex);
    s_logClosed = true;
}

namespace {
// The question or the copy of data from an older launcher while it is up (Application::handleDataMigration), else null.
QWidget* s_migrationWindow = nullptr;
}  // namespace

void Application::messageReceived(const QByteArray& message)
{
    ApplicationMessage received;
    auto res = received.parse(message);
    if (!res) {
        qWarning() << "Received invalid message:" << res.error();
        return;
    }

    auto& command = received.command;

    // Portal is still asking about, or copying, data from an older launcher, before any window of its own: bring that to the front
    if (s_migrationWindow) {
        s_migrationWindow->showNormal();
        s_migrationWindow->raise();
        s_migrationWindow->activateWindow();
        if (command == "activate")
            return;
    }

    // A launcher asked from a terminal waits for an answer under this name.
    const QString replyName = received.args.value("reply");
    auto tell = [this, replyName](int code, const QString& problem, const MinecraftInstance* about = nullptr) {
        if (replyName.isEmpty())
            return;
        Cli::Answer answer = Cli::Answer::failed(code, problem);
        if (about)
            answer.data.insert(QStringLiteral("instance"),
                               QJsonObject{ { QStringLiteral("id"), about->id() }, { QStringLiteral("name"), about->name() } });
        Cli::Reply::send(replyName, answer, this);
    };
    auto tellBusy = [this, replyName] {
        if (replyName.isEmpty())
            return;
        Cli::Answer busy = Cli::Answer::failed(Cli::NoAnswer, QStringLiteral("The launcher is still starting. Try again in a moment."));
        busy.busy = true;
        Cli::Reply::send(replyName, busy, this);
    };

    if (command == "cli") {
        const Cli::Command asked = Cli::Command::fromJson(QJsonDocument::fromJson(received.args.value("request").toUtf8()).object());
        // The library is read from disk, which needs the settings only; an import needs the launcher whole.
        if (!m_settings || !m_instances || (asked.kind == Cli::Command::Kind::Import && status() != Initialized)) {
            tellBusy();
            return;
        }
        Cli::serve(asked, replyName, this);
        return;
    }

    // A message can name an instance, so they are all here before it is acted on.
    if (m_instances)
        m_instances->finishLoading();

    if (status() != Initialized) {
        bool isLoginAtempt = false;
        if (command == "import" && !received.args["url"].isEmpty()) {
            const QUrl url = normalizeImportUrl(received.args["url"]);
            // The browser's answer to a sign-in in the setup, which waits for it. The links of Portal share its scheme.
            isLoginAtempt = m_settings && m_accounts && url.scheme() == BuildConfig.LAUNCHER_APP_BINARY_NAME && url.host() == QLatin1String("oauth");
            if (!isLoginAtempt) {
                // Opened with those from the command line, once there is a window for them (performMainStartupAction).
                qDebug() << "Received a link while still initializing. It is opened once Portal is.";
                m_urlsToImport.append(url);
                return;
            }
        }
        if (!isLoginAtempt) {
            qDebug() << "Received message" << message << "while still initializing. It will be ignored.";
            tellBusy();
            return;
        }
    }

    if (command == "activate") {
        showMainWindow();
    } else if (command == "import") {
        QString url = received.args["url"];
        if (url.isEmpty()) {
            qWarning() << "Received" << command << "message without a zip path/URL.";
            return;
        }
        openUrls({ normalizeImportUrl(url) });
    } else if (command == "launch") {
        QString id = received.args["id"];
        QString server = received.args["server"];
        QString world = received.args["world"];
        QString profile = received.args["profile"];
        bool offline = received.args["offline_enabled"] == "true";
        QString offlineName = received.args["offline_name"];
        bool warm = received.args["warm"] == "true";

        MinecraftInstance* instance = nullptr;
        if (!id.isEmpty()) {
            instance = instances()->getInstanceById(id);
            if (!instance) {
                qWarning() << "Launch command requires an valid instance ID. " << id << "resolves to nothing.";
                if (replyName.isEmpty())
                    sayNotStarted(tr("There is no instance \"%1\" here any more. It may have been removed or renamed.").arg(id));
                tell(Cli::NotFound, QStringLiteral("There is no instance with the ID %1.").arg(id));
                return;
            }
        } else {
            qWarning() << "Launch command called without an instance ID...";
            return;
        }

        MinecraftTarget::Ptr serverObject = nullptr;
        if (!server.isEmpty()) {
            serverObject = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(server, false));
        } else if (!world.isEmpty()) {
            serverObject = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(world, true));
        }
        MinecraftAccountPtr accountObject;
        if (!profile.isEmpty()) {
            accountObject = accounts()->getAccountByProfileName(profile);
            if (!accountObject) {
                qWarning() << "Launch command requires the specified profile to be valid. " << profile
                           << "does not resolve to any account.";
                if (replyName.isEmpty())
                    sayNotStarted(noAccountNamed(profile));
                tell(Cli::NotFound, QStringLiteral("No account plays as %1. Add it in the launcher first.").arg(profile));
                return;
            }
        }

        // With the new window up, a shortcut's start is a press of its Play. A warm start stays with the runtime.
        if (!warm && Portal::WayIn::play(id, QVariantMap{ { "server", server },
                                                          { "world", server.isEmpty() ? world : QString() },
                                                          { "accountId", accountObject ? accountObject->internalId() : QString() },
                                                          { "offline", offline },
                                                          { "offlineName", offlineName } })) {
            tell(Cli::Ok, {}, instance);
            return;
        }
        QString why;
        const bool started = launch(instance, offline ? LaunchMode::Offline : LaunchMode::Normal, serverObject, accountObject, offlineName, warm, &why);
        if (!started && replyName.isEmpty())
            sayNotStarted(why);
        if (started)
            tell(Cli::Ok, {}, instance);
        else
            tell(Cli::Failed, QStringLiteral("%1 cannot be started right now.").arg(instance->name()) + (why.isEmpty() ? QString() : QLatin1Char(' ') + why), instance);
    } else if (command == "release") {
        QString reply;
        const bool released = releaseWarm(received.args["id"], &reply);
        qInfo() << "Release of" << received.args["id"] << (released ? "accepted:" : "refused:") << reply;
    } else {
        qWarning() << "Received invalid message" << message;
    }
}

TranslationsModel* Application::translations()
{
    return m_translations.get();
}

JavaInstallList* Application::javalist()
{
    if (!m_javalist) {
        m_javalist.reset(new JavaInstallList());
    }
    return m_javalist.get();
}

QIcon Application::logo()
{
    return QIcon(":/" + BuildConfig.LAUNCHER_SVGFILENAME);
}

bool Application::openJsonEditor(const QString& filename)
{
    const QString file = QDir::current().absoluteFilePath(filename);
    if (m_settings->get("JsonEditor").toString().isEmpty()) {
        return DesktopServices::openUrl(QUrl::fromLocalFile(file));
    }
    // return DesktopServices::openFile(m_settings->get("JsonEditor").toString(), file);
    return DesktopServices::run(m_settings->get("JsonEditor").toString(), { file });
}

bool Application::releaseWarm(const QString& instanceId, QString* message)
{
    auto* instance = instances()->getInstanceById(instanceId);
    if (!instance) {
        if (message)
            *message = tr("there is no instance with the id %1").arg(instanceId);
        return false;
    }
    auto runtime = instance->runtimeLaunch();
    if (!runtime) {
        if (message)
            *message = tr("no launch of this instance is waiting");
        return false;
    }
    return runtime->release(message);
}

void Application::sayNotStarted(const QString& why)
{
    qWarning() << "A game asked for from outside did not start:" << why;
    showMainWindow();
    const QString title = tr("The game did not start");
    if (m_shell) {
        m_shell->say(QStringLiteral("error"), title, why);
        return;
    }
    auto* box = CustomMessageBox::selectable(m_mainWindow, title, why, QMessageBox::Warning);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->show();
}

bool Application::launch(MinecraftInstance* instance,
                         LaunchMode mode,
                         MinecraftTarget::Ptr targetToJoin,
                         MinecraftAccountPtr accountToUse,
                         const QString& offlineName,
                         bool warm,
                         QString* why)
{
    QString ignored;
    // Whoever asks for the reason says it. Nobody else would, so it is said here then.
    const bool asked = why != nullptr;
    if (!why)
        why = &ignored;
    const auto refuse = [this, instance, asked, why](const QString& reason) {
        *why = reason;
        if (!asked)
            QMessageBox::warning(m_mainWindow, tr("%1 can't be started yet").arg(instance->name()), reason);
        return false;
    };
    if (m_updateRunning) {
        qDebug() << "Cannot launch instances while an update is running. Please try again when updates are completed.";
        return refuse(tr("Portal is updating itself. Play once that is done."));
    } else if (FolderMove::underWay()) {
        // The game would write to a folder that is being copied.
        qWarning() << "Not starting" << instance->name() << "while the instance folder is being moved.";
        return refuse(tr("Your instances are being moved. Play once that is done."));
    } else if (m_beingStarted.contains(instance->id()) || (instance->launchController() && !instance->isRunning())) {
        // A second press while the first is still on its way, or asking something. That one goes on, and this one has
        // nothing to add: a start in its place would take away the one that is at work.
        qDebug() << "Not starting" << instance->name() << "again, it is already starting.";
        return true;
    } else if (instance->canLaunch()) {
        // The questions below let other events in, and with them another press for the same instance.
        const QString beingStarted = instance->id();
        m_beingStarted.insert(beingStarted);
        const auto begun = qScopeGuard([this, beingStarted] { m_beingStarted.remove(beingStarted); });
        // While a search for a broken mod is open, any start is a test of the half that is on: that half is never
        // updated, pulled over or pushed to friends. A search left behind has its mods switched back on here.
        const bool test = ModHold::live(instance->instanceRoot());
        if (!test) {
            if (const QString left = InstanceReady::unsettled(instance); !left.isEmpty())
                return refuse(left);
        }
        // Managed packs: when the instance opted in, offer the already-detected
        // pack update right before playing. Declining or failing never blocks
        // the game; rollback stays available from the Mods page afterwards.
        if (!test && instance->isManagedPack() && instance->settings()->get("ManagedPackUpdateOnLaunch").toBool() &&
            instance->hasUpdateAvailable() && !instance->updateAvailableVersion().isEmpty()) {
            QMessageBox updateBox(m_mainWindow);
            updateBox.setIcon(QMessageBox::Question);
            updateBox.setWindowTitle(tr("Pack update available"));
            updateBox.setText(tr("%1 has a pack update: version %2.").arg(instance->name(), instance->updateAvailableVersion()));
            updateBox.setInformativeText(tr("Update before playing?"));
            auto* updateButton = updateBox.addButton(tr("Update and play"), QMessageBox::AcceptRole);
            updateBox.addButton(tr("Play current version"), QMessageBox::RejectRole);
            updateBox.exec();
            if (updateBox.clickedButton() == updateButton) {
                const QString instanceId = instance->id();
                ManagedPackUpdateTask updateTask(instance, m_mainWindow);
                ProgressDialog updateDialog(m_mainWindow);
                updateDialog.showSkipButton(tr("Skip update"));
                updateDialog.execWithTask(&updateTask);
                if (updateTask.wasSuccessful()) {
                    // The update rebuilds the instance object; launch the fresh
                    // one and let this call end here.
                    if (auto* fresh = m_instances->getInstanceById(instanceId); fresh && fresh != instance) {
                        m_beingStarted.remove(beingStarted);
                        return launch(fresh, mode, targetToJoin, accountToUse, offlineName, warm, asked ? why : nullptr);
                    }
                }
            }
        }

        // Shared instances: joined packs pull the owner's latest changes right
        // before launch; owners with auto-push publish their changes. Failures
        // never block playing what is whole, and nothing runs when signed out.
        if (const QString half = InstanceReady::whole(instance); !half.isEmpty())
            return refuse(half);
        if (!test && ModrinthShared::isSignedIn()) {
            if (auto attachment = ModrinthShared::Attachment::load(instance->instanceRoot())) {
                if (attachment->isMember()) {
                    ModrinthSharedSyncTask syncTask(instance, /*softFail*/ true);
                    ProgressDialog syncDialog(m_mainWindow);
                    syncDialog.showSkipButton(tr("Skip update"));
                    syncDialog.execWithTask(&syncTask);
                    if (!syncTask.mustNotPlay().isEmpty())
                        return refuse(syncTask.mustNotPlay());
                    if (syncTask.updated() && !syncTask.changeLog().isEmpty()) {
                        // Show what the owner changed before the game starts.
                        QMessageBox changesBox(m_mainWindow);
                        changesBox.setIcon(QMessageBox::Information);
                        changesBox.setWindowTitle(tr("Shared pack updated"));
                        changesBox.setText(tr("\"%1\" was updated to the owner's latest version.").arg(instance->name()));
                        const QStringList log = syncTask.changeLog();
                        if (log.size() <= 12)
                            changesBox.setInformativeText(log.join('\n'));
                        else
                            changesBox.setInformativeText(
                                tr("%1 changes were applied. Click \"Show Details\" for the full list.").arg(log.size()));
                        changesBox.setDetailedText(log.join('\n'));
                        changesBox.exec();
                    }
                } else if (attachment->isOwner() && attachment->autoPush) {
                    ModrinthSharedPublishTask pushTask(instance, /*force*/ false);
                    ProgressDialog pushDialog(m_mainWindow);
                    pushDialog.showSkipButton(tr("Skip push"));
                    pushDialog.execWithTask(&pushTask);
                }
            }
        }
        QString reason;
        if (startController(instance, mode, std::move(targetToJoin), std::move(accountToUse), offlineName, warm, false, &reason))
            return true;
        return refuse(reason);
    } else if (instance->isRunning()) {
        showInstanceWindow(instance, "console");
        return true;
    } else if (instance->canEdit()) {
        showInstanceWindow(instance);
        return true;
    }
    return refuse(tr("Its version files need repairing first."));
}

LaunchController* Application::startController(MinecraftInstance* instance,
                                               LaunchMode mode,
                                               MinecraftTarget::Ptr targetToJoin,
                                               MinecraftAccountPtr accountToUse,
                                               const QString& offlineName,
                                               bool warm,
                                               bool quiet,
                                               QString* why)
{
    // The game would write to a folder that is being copied.
    if (FolderMove::underWay()) {
        qWarning() << "Not starting" << instance->name() << "while the instance folder is being moved.";
        *why = tr("Your instances are being moved. Play once that is done.");
        return nullptr;
    }
    // Its controller is the start that is on its way. A new one would take its place and end it halfway.
    if (instance->launchController()) {
        qWarning() << "Not starting" << instance->name() << "again, it is already starting.";
        *why = tr("It is already starting.");
        return nullptr;
    }
    // Every start comes through here, so no game ever loads half an update, or half its mods because of a search nobody is
    // watching.
    if (*why = InstanceReady::whole(instance); !why->isEmpty())
        return nullptr;
    if (!ModHold::live(instance->instanceRoot())) {
        if (*why = InstanceReady::unsettled(instance); !why->isEmpty())
            return nullptr;
    }
    if (warm) {
        // Portal Runtime reads this when the launch task is built
        instance->requestWarmLaunch();
    }
    auto* window = instance->window();
    if (window != nullptr && !window->saveAll()) {
        *why = tr("An open settings window for this instance could not save its changes.");
        return nullptr;
    }
    instance->setLaunchController(std::make_unique<LaunchController>());
    auto* controller = instance->launchController();
    controller->setInstance(instance);
    controller->setLaunchMode(mode);
    controller->setProfiler(profilers().value(instance->settings()->get("Profiler").toString(), nullptr).get());
    controller->setTargetToJoin(std::move(targetToJoin));
    controller->setAccountToUse(std::move(accountToUse));
    controller->setOfflineName(offlineName);
    controller->setQuiet(quiet);
    if (quiet) {
        // No widget is its parent: nothing it does may open one.
    } else if (window) {
        controller->setParentWidget(window);
    } else if (m_mainWindow) {
        controller->setParentWidget(m_mainWindow);
    }
    connect(controller, &LaunchController::finished, this, &Application::controllerFinished);
    addRunningInstance();
    if (instance->isTrial()) {
        QMetaObject::invokeMethod(controller, &Task::start, Qt::QueuedConnection);
        return controller;
    }
    // Let Modrinth friends see what we are playing.
    if (ModrinthShared::isSignedIn()) {
        ModrinthFriends::get()->ensureConnected();
        ModrinthFriends::get()->setPlaying(instance->name());
    }
    if (PortalAccount::Service::available()) {
        PortalAccount::Worlds::get()->gameStarting(instance);
        PortalAccount::Game seen = PortalAccount::gameOf(instance);
        if (const auto shared = ModrinthShared::Attachment::load(instance->instanceRoot()))
            seen.mark = PortalSocial::sharedMark(shared->id, PortalAccount::Service::get()->id());
        PortalAccount::Service::get()->startedPlaying(instance->id(), seen);
        // The controller lasts as long as the game.
        connect(instance, &BaseInstance::asideChanged, controller, [id = instance->id(), seen](bool aside) {
            if (aside)
                PortalAccount::Service::get()->stoppedPlaying(id);
            else
                PortalAccount::Service::get()->startedPlaying(id, seen);
        });
        connect(PortalAccount::PlayStats::get(), &PortalAccount::PlayStats::onServer, PortalAccount::Service::get(), &PortalAccount::Service::onServer,
                Qt::UniqueConnection);
        PortalAccount::PlayStats::get()->started(instance->id(), PortalAccount::gameOf(instance), instance->gameRoot());
        // The session counts from when the game itself is up, not from the downloads before it.
        connect(instance, &BaseInstance::minecraftRunningChanged, PortalAccount::PlayStats::get(), &PortalAccount::PlayStats::gameChanged, Qt::UniqueConnection);
        connect(instance, &BaseInstance::asideChanged, PortalAccount::PlayStats::get(), &PortalAccount::PlayStats::asideChanged, Qt::UniqueConnection);
    }
    // Discord hears of it once the game itself is up.
    DiscordPresence::get()->watch(instance);
    QMetaObject::invokeMethod(controller, &Task::start, Qt::QueuedConnection);
    return controller;
}

LaunchController* Application::launchQuietly(MinecraftInstance* instance,
                                             LaunchMode mode,
                                             MinecraftTarget::Ptr targetToJoin,
                                             MinecraftAccountPtr accountToUse,
                                             const QString& offlineName,
                                             QString* why)
{
    QString reason;
    LaunchController* controller = nullptr;
    if (m_updateRunning)
        reason = tr("Portal is updating itself. Play once that is done.");
    else if (FolderMove::underWay())
        reason = tr("Your instances are being moved. Play once that is done.");
    else if (instance->isRunning())
        reason = tr("It is already running.");
    else if (m_beingStarted.contains(instance->id()))
        reason = tr("It is already starting.");
    else if (!instance->canLaunch())
        reason = tr("Its version files need repairing first.");
    else
        controller = startController(instance, mode, std::move(targetToJoin), std::move(accountToUse), offlineName, false, true, &reason);
    if (why)
        *why = reason;
    return controller;
}

bool Application::stopQuietly(BaseInstance* instance)
{
    LaunchController* controller = instance->launchController();
    if (!controller)
        return false;
    controller->setQuiet(true);
    return controller->abort();
}

bool Application::kill(BaseInstance* instance)
{
    if (!instance->isRunning()) {
        qWarning() << "Attempted to kill instance" << instance->id() << ", which isn't running.";
        return false;
    }
    if (instance->launchController() != nullptr) {
        return instance->launchController()->abort();
    }
    return true;
}

void Application::closeCurrentWindow()
{
    if (focusWindow()) {
        focusWindow()->close();
    }
}

void Application::addRunningInstance()
{
    m_runningInstances++;
    if (m_runningInstances == 1) {
        emit updateAllowedChanged(false);
    }
}

void Application::subRunningInstance(const QString& stoppedId, const QString& stoppedAt)
{
    if (m_runningInstances == 0) {
        qCritical() << "Something went really wrong and we now have less than 0 running instances... WTF";
        return;
    }
    m_runningInstances--;
    DiscordPresence::get()->gameOver(stoppedId);
    if (PortalAccount::Service::available()) {
        const BaseInstance* stopped = m_instances ? m_instances->getInstanceById(stoppedId) : nullptr;
        PortalAccount::Keeper::get()->gameStopped(stoppedId, stopped && stopped->hasCrashed());
        PortalAccount::Worlds::get()->gameStopped(stoppedId, stopped && stopped->hasCrashed());
        PortalAccount::Service::get()->stoppedPlaying(stoppedId);
        PortalAccount::PlayStats::get()->stopped(stoppedId, stopped && stopped->hasCrashed(), stoppedAt);
    }
    // How it went is read here and not on the instance's page: nobody has to have that open.
    if (m_instances)
        Portal::CrashWatch::get()->gameOver(m_instances->getInstanceById(stoppedId));
    Portal::FreezeWatch::get()->over(stoppedId);
    Portal::GameSandbox::get()->over(stoppedId);
    if (m_runningInstances == 0) {
        emit updateAllowedChanged(true);
        // This can run during shutdown; do not resurrect the friends
        // singleton just to say we stopped playing.
        if (ModrinthShared::isSignedIn())
            ModrinthFriends::get()->setPlaying(QString());
    } else {
        // Something is still running; presence should name a pack that is
        // actually up, not the one that just closed.
        QString stillPlaying;
        for (int i = 0; i < m_instances->count(); i++) {
            auto* inst = m_instances->at(i);
            if (inst && inst->isRunning() && inst->id() != stoppedId) {
                stillPlaying = inst->name();
                break;
            }
        }
        if (!stillPlaying.isEmpty()) {
            if (ModrinthShared::isSignedIn())
                ModrinthFriends::get()->setPlaying(stillPlaying);
        }
    }
}

bool Application::shouldExitNow() const
{
    return m_runningInstances == 0 && m_openWindows == 0;
}

bool Application::updatesAreAllowed() const
{
    return m_runningInstances == 0;
}

void Application::updateIsRunning(bool running)
{
    m_updateRunning = running;
}

void Application::controllerFinished()
{
    auto* controller = qobject_cast<LaunchController*>(sender());
    if (!controller) {
        return;
    }
    auto id = controller->id();

    auto* instance = controller->instance();

    const bool wasSuccessful = controller->wasSuccessful();
    // Read now: the controller is gone a few lines further on.
    const QString stoppedAt = controller->stoppedAt();
    // on success, do...
    if (wasSuccessful && instance->settings()->get("AutoCloseConsole").toBool()) {
        if (instance->window() != nullptr) {
            QMetaObject::invokeMethod(instance->window(), &QWidget::close, Qt::QueuedConnection);
        }
    }
    instance->setLaunchController(nullptr);
    subRunningInstance(id, stoppedAt);
    // A test game that outlived its search (the page went to another instance, or the window was closed): nobody
    // else is left to switch its mods back on.
    if (!ModHold::live(instance->instanceRoot()))
        InstanceReady::unsettled(instance);

    // quit when there are no more windows.
    if (shouldExitNow()) {
        m_status = wasSuccessful ? Succeeded : Failed;
        exit(wasSuccessful ? 0 : 1);
    }
}

void Application::ShowGlobalSettings(class QWidget* parent, QString openPage)
{
    if (!m_globalSettingsProvider) {
        return;
    }
    m_globalSettingsProvider->setDialogTitle(tr("Settings"));
    emit globalSettingsAboutToOpen();
    {
        SettingsObject::Lock lock(APPLICATION->settings());
        PageDialog dlg(m_globalSettingsProvider.get(), std::move(openPage), parent);
        connect(&dlg, &PageDialog::applied, this, &Application::globalSettingsApplied);
        dlg.exec();
    }
}

MainWindow* Application::legacyMainWindow()
{
    if (!m_mainWindow) {
        m_mainWindow = new MainWindow();
        connect(this, &Application::updateAllowedChanged, m_mainWindow, &MainWindow::updatesAllowedChanged);
        connect(m_mainWindow, &MainWindow::isClosing, this, &Application::on_windowClose);
    }
    return m_mainWindow;
}

void Application::closeInterface()
{
    if (m_shell && m_shell->window())
        m_shell->window()->close();
    closeAllWindows();
}

void Application::shellClosed()
{
    m_openWindows--;
    // The game may still be running, and the window can be opened again, so it
    // is only torn down, not remembered.
    m_closingShell = m_shell;
    m_shell = nullptr;
    if (m_closingShell) {
        connect(m_closingShell, &QObject::destroyed, this, [this] { m_closingShell = nullptr; });
        m_closingShell->deleteLater();
    }
    // Not from here. This runs inside the window's own close, which its QML often asked for, and
    // leaving tears the scene down at once (see aboutToQuit): under a call still running in it.
    QMetaObject::invokeMethod(
        this,
        [this] {
            if (shouldExitNow())
                exit(0);
        },
        Qt::QueuedConnection);
}

// Something kept asking for a window that Windows would not make. The launcher once did that
// for every message it got after its window closed, about 500 times a second, and each try
// leaked window manager objects until Windows refused the process any more, a minute later.
// Whatever the cause, it stops here: the new window goes for good, and the launcher leaves,
// or stays without a window until the game it started is over.
void Application::windowsKeepFailing()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    qCritical() << "Windows keeps refusing to make a window; the launcher's window is closed for good.";
    if (m_shell) {
        m_openWindows--;
        m_closingShell = m_shell;
        m_shell = nullptr;
    }
    m_shellUnavailable = true;
    if (m_closingShell) {
        Portal::Window* shell = m_closingShell;
        m_closingShell = nullptr;
        shell->deleteLater();
    }
    if (m_runningInstances == 0)
        exit(1);
}

// The scene loaded but cannot draw. Whatever was learned stays, the new window is
// dropped for the rest of the run and the classic one opens in its place.
void Application::shellFailed(const QString& reason)
{
    if (!m_shell)
        return;
    qWarning() << "The new interface could not draw (" << reason << "), using the classic window.";
    Portal::Window* failed = m_shell;
    m_shell = nullptr;
    m_openWindows--;
    m_shellUnavailable = true;
    m_instances->finishLoading();
    failed->deleteLater();
    if (PortalAccount::Service::available() && !StartupGuard::safeMode())
        PortalAccount::Service::get()->windowChanged();
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run has nothing more to do once it is known which window opens. This is
    // said first: the classic window can stop to ask something before it is up.
    if (Portal::UiDriver::requested())
        Portal::UiDriver::finishAfterFallback(reason);
#endif
    showMainWindow(m_shellMinimized);
}

// Everything behind the new window runs beside the classic one too: friends and their worlds, messages, the bell,
// and updates. The classic window shows them in windows of its own.
void Application::startClassicBackend()
{
    if (m_classicBackend)
        return;
    if (m_closingShell) {
        delete m_closingShell;
        m_closingShell = nullptr;
    }
    m_classicBackend = new Portal::Window(this);
    m_classicBackend->loadBehindClassic();
    // There is somewhere to show messages now, so Portal may be told.
    if (PortalAccount::Service::available() && !StartupGuard::safeMode())
        PortalAccount::Service::get()->windowChanged();
}

MainWindow* Application::showMainWindow(bool minimized)
{
    if (!m_shellUnavailable) {
        if (m_closingShell) {
            delete m_closingShell;
            m_closingShell = nullptr;
        }
        if (m_shell) {
            m_shell->raise();
            return m_mainWindow;
        }
        m_shell = new Portal::Window(this);
        if (m_shell->load()) {
            m_shellMinimized = minimized;
            connect(m_shell, &Portal::Window::closing, this, &Application::shellClosed);
            connect(m_shell, &Portal::Window::failed, this, &Application::shellFailed);
            // Instances that wait for the window (see loadListLater) start coming in after its first
            // frame, or a moment later when no frame is drawn (the window started minimized).
            connect(m_shell, &Portal::Window::ready, m_instances.get(), &InstanceList::releaseLoading);
            // The first frame drawn is what says Portal opened.
            connect(m_shell, &Portal::Window::ready, this, &Application::reachedOpen);
            StartupGuard::stage("drawing its window");
            QTimer::singleShot(1200, m_instances.get(), &InstanceList::releaseLoading);
            m_shell->show(minimized);
            // Started minimized, it draws no frame until it is brought up: it opened all the same.
            if (minimized)
                reachedOpen();
            m_openWindows++;
            return m_mainWindow;
        }
        // The scene could not start (no usable graphics, missing files). Fall back for good.
        qWarning() << "The new interface failed to load, using the classic window.";
        delete m_shell;
        m_shell = nullptr;
        m_shellUnavailable = true;
        m_instances->finishLoading();
#ifdef LAUNCHER_UI_DRIVER
        if (Portal::UiDriver::requested())
            Portal::UiDriver::finishAfterFallback(QStringLiteral("the scene could not load"));
#endif
    }

    startClassicBackend();
    if (m_mainWindow && !m_mainWindow->isVisible()) {
        // It was created hidden for the new interface; from here on it is the real main window.
        m_mainWindow->useBackend(m_classicBackend);
        m_mainWindow->restoreState(QByteArray::fromBase64(APPLICATION->settings()->get("MainWindowState").toString().toUtf8()));
        m_mainWindow->restoreGeometry(QByteArray::fromBase64(APPLICATION->settings()->get("MainWindowGeometry").toString().toUtf8()));
        m_mainWindow->show();
        reachedOpen();
        m_mainWindow->checkInstancePathForProblems();
        m_openWindows++;
        return m_mainWindow;
    }
    if (m_mainWindow) {
        m_mainWindow->setWindowState(m_mainWindow->windowState() & ~Qt::WindowMinimized);
        m_mainWindow->raise();
        m_mainWindow->activateWindow();
    } else {
        m_mainWindow = new MainWindow();
        m_mainWindow->useBackend(m_classicBackend);
        m_mainWindow->restoreState(QByteArray::fromBase64(APPLICATION->settings()->get("MainWindowState").toString().toUtf8()));
        m_mainWindow->restoreGeometry(QByteArray::fromBase64(APPLICATION->settings()->get("MainWindowGeometry").toString().toUtf8()));

        if (minimized) {
            m_mainWindow->showMinimized();
        } else {
            m_mainWindow->show();
        }
        reachedOpen();

        m_mainWindow->checkInstancePathForProblems();
        // That may have asked something, and Portal was closed before the answer.
        if (!m_mainWindow || !m_classicBackend)
            return m_mainWindow;
        connect(this, &Application::updateAllowedChanged, m_mainWindow, &MainWindow::updatesAllowedChanged);
        connect(m_mainWindow, &MainWindow::isClosing, this, [this] {
            m_mainWindow = nullptr;
            on_windowClose();
        });
        m_openWindows++;
        m_classicBackend->waitForUploads(m_mainWindow->windowHandle());
        m_classicBackend->runScript();
    }
    return m_mainWindow;
}

ViewLogWindow* Application::showLogWindow()
{
    if (m_viewLogWindow) {
        m_viewLogWindow->setWindowState(m_viewLogWindow->windowState() & ~Qt::WindowMinimized);
        m_viewLogWindow->raise();
        m_viewLogWindow->activateWindow();
    } else {
        m_viewLogWindow = new ViewLogWindow();
        connect(m_viewLogWindow, &ViewLogWindow::isClosing, this, [this] {
            m_viewLogWindow = nullptr;
            on_windowClose();
        });
        m_openWindows++;
    }
    return m_viewLogWindow;
}

InstanceWindow* Application::showInstanceWindow(MinecraftInstance* instance, const QString& page)
{
    if (!instance) {
        return nullptr;
    }
    auto id = instance->id();
    auto* window = instance->window();

    if (window != nullptr) {
        // If the window is minimized, activate and bring it up, maximized if it was
        if (window->isMinimized()) {
            window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
        }

        window->raise();
        window->activateWindow();
    } else {
        window = new InstanceWindow(instance);
        m_openWindows++;
        connect(window, &InstanceWindow::isClosing, this, [this, instance] {
            instance->setWindow(nullptr);
            if (instance->launchController() != nullptr) {
                instance->launchController()->setParentWidget(m_mainWindow);
            }
            on_windowClose();
        });
        instance->setWindow(window);
    }

    if (!page.isEmpty()) {
        window->selectPage(page);
    }
    if (instance->launchController() != nullptr) {
        instance->launchController()->setParentWidget(window);
    }
    return window;
}

void Application::on_windowClose()
{
    m_openWindows--;
    // quit when there are no more windows.
    if (shouldExitNow()) {
        exit(0);
    }
}

void Application::updateProxySettings(const QString& proxyTypeStr,
                                      const QString& addr,
                                      int port,
                                      const QString& user,
                                      const QString& password)
{
    // Set the application proxy settings.
    const QNetworkProxy proxy = Net::proxyFor(proxyTypeStr, addr, port, user, password);
    if (proxy.type() == QNetworkProxy::DefaultProxy)
        QNetworkProxyFactory::setUseSystemConfiguration(true);
    else
        QNetworkProxy::setApplicationProxy(proxy);
    // Asked for each request, so a system proxy that comes, goes or has exceptions counts from the next one.
    m_network->setProxy(QNetworkProxy(QNetworkProxy::DefaultProxy));

    switch (proxy.type()) {
        case QNetworkProxy::NoProxy:
            qDebug() << "Proxy: none";
            break;
        case QNetworkProxy::DefaultProxy:
            qDebug() << "Proxy: the system's";
            break;
        default:
            qDebug().noquote() << (proxy.type() == QNetworkProxy::Socks5Proxy ? "Proxy: SOCKS5" : "Proxy: HTTP")
                               << QStringLiteral("%1:%2").arg(proxy.hostName()).arg(proxy.port());
            break;
    }
}

HttpMetaCache* Application::metacache()
{
    return m_metacache.get();
}

QNetworkAccessManager* Application::network()
{
    return m_network.get();
}

Meta::Index* Application::metadataIndex()
{
    if (!m_metadataIndex) {
        m_metadataIndex.reset(new Meta::Index());
    }
    return m_metadataIndex.get();
}

void Application::updateCapabilities()
{
    m_capabilities = None;
    if (!getMSAClientID().isEmpty()) {
        m_capabilities |= SupportsMSA;
    }
    if (!getFlameAPIKey().isEmpty()) {
        m_capabilities |= SupportsFlame;
    }

#ifdef Q_OS_LINUX
#ifdef ENABLE_GAMEMODE
    if (gamemode_query_status() >= 0) {
        m_capabilities |= SupportsGameMode;
    }
#endif

    if (!LibraryUtils::findMangoHud().isEmpty()) {
        m_capabilities |= SupportsMangoHud;
    }
#endif
}

void Application::detectLibraries()
{
#if defined(Q_OS_LINUX)
    // The plain name comes with a distribution's developer package; players have the one with a number.
    m_detectedGLFWPath = LibraryUtils::findFirst({ BuildConfig.GLFW_LIBRARY_NAME, "libglfw.so.3" });
    m_detectedOpenALPath = LibraryUtils::findFirst({ BuildConfig.OPENAL_LIBRARY_NAME, "libopenal.so.1" });
    m_detectedSDLPath = LibraryUtils::findFirst({ BuildConfig.SDL_LIBRARY_NAME, "libSDL3.so.0" });
#elif defined(Q_OS_MACOS)
    // Homebrew's: for Apple silicon, then for Intel. The one for the Mac's own kind, or the game could not load it.
    const QString brew = SysInfo::getSupportedJavaArchitecture() == QLatin1String("mac-os-arm64") ? "/opt/homebrew" : "/usr/local";
    m_detectedGLFWPath = LibraryUtils::firstFile({ brew + "/lib/libglfw.dylib", brew + "/lib/libglfw.3.dylib" });
    m_detectedOpenALPath = LibraryUtils::firstFile({ brew + "/opt/openal-soft/lib/libopenal.dylib", brew + "/lib/libopenal.dylib" });
    m_detectedSDLPath = LibraryUtils::firstFile({ brew + "/lib/libSDL3.dylib", brew + "/lib/libSDL3.0.dylib" });
#endif
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    qDebug() << "Detected native libraries:" << m_detectedGLFWPath << m_detectedOpenALPath << m_detectedSDLPath;
#endif
}

QString Application::getJarPath(const QString& jarFile)
{
    QStringList potentialPaths = {
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD) || defined(Q_OS_OPENBSD)
        FS::PathCombine(m_rootPath, "share", BuildConfig.LAUNCHER_NAME),
#endif
        FS::PathCombine(m_rootPath, "jars"), FS::PathCombine(applicationDirPath(), "jars"),
#if defined(Q_OS_MACOS)
        FS::PathCombine(applicationDirPath(), "../../../..", "jars")  // from inside build dir, for debuging
#else
        FS::PathCombine(applicationDirPath(), "..", "jars")  // from inside build dir, for debuging
#endif
    };
    for (const auto& p : potentialPaths) {
        QString jarPath = FS::PathCombine(p, jarFile);
        if (QFileInfo(jarPath).isFile()) {
            return jarPath;
        }
    }
    return {};
}

QString Application::getMSAClientID()
{
    QString clientIDOverride = m_settings->get("MSAClientIDOverride").toString();
    if (!clientIDOverride.isEmpty()) {
        return clientIDOverride;
    }

    return BuildConfig.MSA_CLIENT_ID;
}

QString Application::getFlameAPIKey()
{
    QString keyOverride = m_settings->get("FlameKeyOverride").toString();
    if (!keyOverride.isEmpty()) {
        return keyOverride;
    }

    return BuildConfig.FLAME_API_KEY;
}

QString Application::getModrinthAPIToken()
{
    QString tokenOverride = m_settings->get("ModrinthToken").toString();
    if (!tokenOverride.isEmpty()) {
        return tokenOverride;
    }

    return {};
}

QString Application::getUserAgent()
{
    QString uaOverride = m_settings->get("UserAgentOverride").toString();
    if (!uaOverride.isEmpty()) {
        return uaOverride.replace("$LAUNCHER_VER", BuildConfig.printableVersionString());
    }

    return BuildConfig.USER_AGENT;
}

bool Application::handleDataMigration(const QString& currentData,
                                      const QString& oldData,
                                      const QString& name,
                                      const QString& configFile,
                                      const QString& displayName,
                                      bool copyAll)
{
    const QString shownName = displayName.isEmpty() ? name : displayName;
    QString nomigratePath = FS::PathCombine(currentData, name + "_nomigrate.txt");
    // There while a copy is under way: a copy that was stopped (Portal closed, the PC turned off, an installer that ended it)
    // is picked up the next time, instead of leaving half a folder that looks like data of Portal's own.
    const QString underwayPath = FS::PathCombine(currentData, name + "_migrating.txt");
    const bool underway = QFileInfo::exists(underwayPath);
    QStringList configPaths = { FS::PathCombine(oldData, configFile), FS::PathCombine(oldData, BuildConfig.LAUNCHER_CONFIGFILE) };

    QLocale locale;

    // Is there a valid config at the old location?
    bool configExists = false;
    for (const auto& configPath : configPaths) {
        configExists |= QFileInfo::exists(configPath);
    }

    if (!configExists || QFileInfo::exists(nomigratePath)) {
        qDebug() << "<> No migration needed from" << name;
        return false;
    }

    QString message;
    const QFileInfo currentConfig(FS::PathCombine(currentData, BuildConfig.LAUNCHER_CONFIGFILE));
    bool currentExists = !underway && currentConfig.exists();
    // Up to 2.2.0 Portal opened on what a stopped copy had brought. Settings written after the copy began are from then,
    // and so is whatever was played since: nothing of the older launcher's goes over it.
    const bool usedSince = underway && currentConfig.exists() &&
                           currentConfig.lastModified() > QFileInfo(underwayPath).lastModified().addSecs(5) &&
                           currentConfig.lastModified() != QFileInfo(FS::PathCombine(oldData, BuildConfig.LAUNCHER_CONFIGFILE)).lastModified();

    if (usedSince) {
        message = tr("%1 was copying your data from %2 when it stopped, and you have used %1 since. Copy the files that are still "
                     "missing? Nothing you have now is replaced, but worlds and mods you deleted since then come back.")
                      .arg(BuildConfig.LAUNCHER_DISPLAYNAME, shownName);
    } else if (underway) {
        message = tr("%1 was copying your data from %2 when it stopped. Pick up where it left off? What was already copied is kept.")
                      .arg(BuildConfig.LAUNCHER_DISPLAYNAME, shownName);
    } else if (currentExists) {
        message = tr("Old data from %1 was found, but you already have existing data for %2. Sadly you will need to migrate yourself. Do "
                     "you want to be reminded of the pending data migration next time you start %2?")
                      .arg(shownName, BuildConfig.LAUNCHER_DISPLAYNAME);
    } else {
        message = tr("It looks like you used %1 before. Do you want to migrate your data to the new location of %2?")
                      .arg(shownName, BuildConfig.LAUNCHER_DISPLAYNAME);

        QFileInfo logInfo(FS::PathCombine(oldData, name + "-0.log"));
        if (logInfo.exists()) {
            QString lastModified = logInfo.lastModified().toString(locale.dateFormat());
            message = tr("It looks like you used %1 on %2 before. Do you want to migrate your data to the new location of %3?")
                          .arg(shownName, lastModified, BuildConfig.LAUNCHER_DISPLAYNAME);
        }
        if (copyAll) {
            message += "\n\n" + tr("Your data is copied, and the old folder stays as it is.");
        }
    }

    // Asked before any window of Portal's own is open, often right after an installer: kept in front, so it is never left
    // waiting unseen behind another window (every later start of Portal would only hand over to it, and seem not to open).
    QMessageBox ask(QMessageBox::Question, BuildConfig.LAUNCHER_DISPLAYNAME, message, QMessageBox::Yes | QMessageBox::No);
    ask.setDefaultButton(usedSince ? QMessageBox::No : QMessageBox::Yes);
    ask.setWindowFlag(Qt::WindowStaysOnTopHint, true);
    s_migrationWindow = &ask;
    QTimer::singleShot(0, &ask, [&ask] {
        ask.raise();
        ask.activateWindow();
    });
    const auto askMoveDialogue = static_cast<QMessageBox::StandardButton>(ask.exec());
    s_migrationWindow = nullptr;

    auto setDoNotMigrate = [&nomigratePath] {
        QFile file(nomigratePath);
        if (!file.open(QIODevice::WriteOnly)) {
            qWarning() << "setDoNotMigrate failed; Failed to open file" << file.fileName() << "for writing:" << file.errorString();
        }
    };

    // create no-migrate file if user doesn't want to migrate
    if (askMoveDialogue != QMessageBox::Yes) {
        qDebug() << "<> Migration declined for" << name;
        QFile::remove(underwayPath);
        setDoNotMigrate();
        return currentExists;  // cancel further migrations, if we already have a data directory
    }

    if (!currentExists) {
        // Migrate!
        using namespace Filters;

        QList<Filter> filters;
        filters.append(equals(configFile));
        filters.append(equals(BuildConfig.LAUNCHER_CONFIGFILE));  // it's possible that we already used that directory before
        filters.append(startsWith("logs/"));
        filters.append(equals("accounts.json"));
        filters.append(startsWith("sealed-"));  // the sign-ins that go with it
        filters.append(startsWith("accounts/"));
        filters.append(startsWith("assets/"));
        filters.append(startsWith("icons/"));
        filters.append(startsWith("instances/"));
        filters.append(startsWith("libraries/"));
        filters.append(startsWith("mods/"));
        filters.append(startsWith("themes/"));

        // Everything but logs and what gets downloaded again anyway
        // The old folder's update markers (.prism_launcher_update.*) are about the old install, and their log stays behind with logs/.
        Filter matcher = copyAll ? inverse(any({ startsWith("logs/"), startsWith("cache/"), equals("metacache"), startsWith(".prism_launcher_update") }))
                                 : any(std::move(filters));

        // Again and again until it is whole or the player says otherwise: Portal does not open on half of somebody's data,
        // where the next try would find the old files and the new ones mixed.
        for (;;) {
            ProgressDialog diag;
            diag.setWindowTitle(tr("Copying your data into %1").arg(BuildConfig.LAUNCHER_DISPLAYNAME));
            DataMigrationTask task(oldData, currentData, matcher);
            if (usedSince)
                task.keepWhatIsThere();
            bool begun = underway;
            task.whenCopyStarts([&begun, &underwayPath, &currentData, &oldData] {
                begun = true;
                if (QFileInfo::exists(underwayPath))
                    return;
                QDir().mkpath(currentData);
                QFile underwayFile(underwayPath);
                if (underwayFile.open(QIODevice::WriteOnly))
                    underwayFile.write(oldData.toUtf8());
            });
            // Nothing else of Portal is open yet: keep this where it can be seen, and bring it back when Portal is started again
            // (that second start only hands over to this one).
            s_migrationWindow = &diag;
            QTimer::singleShot(0, &diag, [&diag] {
                diag.raise();
                diag.activateWindow();
            });
            const int copied = diag.execWithTask(&task);
            s_migrationWindow = nullptr;
            if (copied != 0) {
                qDebug() << "<> Migration succeeded";
                QFile::remove(underwayPath);
                setDoNotMigrate();
                break;
            }
            const QStringList failed = task.failedFiles();
            qWarning() << "<> Migration stopped:" << task.failReason() << failed;
            QMessageBox box(QMessageBox::Warning, BuildConfig.LAUNCHER_DISPLAYNAME,
                            tr("Your data was not copied whole.") + "\n\n" +
                                (task.failReason().isEmpty() ? tr("The copy was stopped.") : task.failReason()) + "\n\n" +
                                tr("The old folder is as it was. If a file is in use, close the program that uses it and try again."));
            QPushButton* again = box.addButton(tr("Try again"), QMessageBox::AcceptRole);
            // A file that can never be read must not lock anybody out of the rest.
            QPushButton* without = begun && failed.isEmpty() ? nullptr : box.addButton(tr("Open without it"), QMessageBox::DestructiveRole);
            QPushButton* close = box.addButton(tr("Close"), QMessageBox::RejectRole);
            box.setDefaultButton(again);
            box.setEscapeButton(close);
            box.setDetailedText(failed.join('\n'));
            box.setWindowFlag(Qt::WindowStaysOnTopHint, true);
            s_migrationWindow = &box;
            box.exec();
            s_migrationWindow = nullptr;
            if (without && box.clickedButton() == without) {
                if (begun) {
                    QFile::remove(underwayPath);
                    setDoNotMigrate();
                }
                break;
            }
            if (box.clickedButton() != again) {
                s_leaveAfterMigration = true;
                break;
            }
        }
    } else {
        qWarning() << "<> Migration was skipped, due to existing data";
    }
    return true;
}

void Application::triggerUpdateCheck()
{
    if (m_updater) {
        qDebug() << "Checking for updates.";
        m_updater->setBetaAllowed(m_settings->get("UpdaterBetaChannel").toBool() && m_settings->get("PortalTester").toBool());
        m_updater->checkForUpdates();
    } else {
        qDebug() << "Updater not available.";
    }
}

QUrl Application::normalizeImportUrl(const QString& url)
{
    auto localFile = QFileInfo(url);
    if (localFile.exists()) {
        return QUrl::fromLocalFile(localFile.absoluteFilePath());
    }
    return QUrl::fromUserInput(url);
}

QString Application::javaPath()
{
    return m_settings->get("JavaDir").toString();
}

void Application::addQSavePath(const QString& path)
{
    QMutexLocker locker(&m_qsaveResourcesMutex);
    m_qsaveResources[path] = m_qsaveResources.value(path, 0) + 1;
}

void Application::removeQSavePath(const QString& path)
{
    QMutexLocker locker(&m_qsaveResourcesMutex);
    auto count = m_qsaveResources.value(path, 0) - 1;
    if (count <= 0) {
        m_qsaveResources.remove(path);
    } else {
        m_qsaveResources[path] = count;
    }
}

bool Application::checkQSavePath(const QString& path)
{
    QMutexLocker locker(&m_qsaveResourcesMutex);
    return std::ranges::any_of(m_qsaveResources.keys(), [&path, this](const auto& partialPath) {
        return path.startsWith(partialPath) && m_qsaveResources.value(partialPath, 0) > 0;
    });
}
