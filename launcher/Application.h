// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2022 Tayou <git@tayou.org>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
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

#pragma once

#include <memory>

#include <QApplication>
#include <QDateTime>
#include <QDebug>
#include <QFlag>
#include <QIcon>
#include <QMutex>
#include <QSet>
#include <QUrl>

#include "QObjectPtr.h"

#include "cli/CliCommand.h"
#include "minecraft/auth/MinecraftAccount.h"

class LaunchController;
class LocalPeer;
class QLockFile;
class InstanceWindow;
class MainWindow;
class ViewLogWindow;
class GenericPageProvider;
class QFile;
class HttpMetaCache;
class SealedStore;
class SettingsObject;
class InstanceList;
class AccountList;
class IconList;
class QNetworkAccessManager;
class JavaInstallList;
class ExternalUpdater;
class BaseProfilerFactory;
class BaseDetachedToolFactory;
class TranslationsModel;
class ITheme;
class ThemeManager;
class IconTheme;
class BaseInstance;
class MinecraftInstance;

class LogModel;

namespace Portal {
class Window;
}

struct MinecraftTarget;
class MinecraftAccount;

namespace Meta {
class Index;
}

#if defined(APPLICATION)
#undef APPLICATION
#endif
#define APPLICATION (static_cast<Application*>(QCoreApplication::instance()))

// Used for checking if is a test
#if defined(APPLICATION_DYN)
#undef APPLICATION_DYN
#endif
#define APPLICATION_DYN (dynamic_cast<Application*>(QCoreApplication::instance()))

class Application : public QApplication {
    Q_OBJECT
   public:
    enum Status : std::uint8_t { StartingUp, Failed, Succeeded, Initialized };

    enum Capability : std::uint8_t {
        None = 0U,

        SupportsMSA = 1U << 0U,
        SupportsFlame = 1U << 1U,
        SupportsGameMode = 1U << 2U,
        SupportsMangoHud = 1U << 3U,
    };
    Q_DECLARE_FLAGS(Capabilities, Capability)

   public:
    Application(int& argc, char** argv);
    ~Application() override;

    bool event(QEvent* event) override;

    SettingsObject* settings() const { return m_settings.get(); }

    static QIcon logo();

    ThemeManager* themeManager() { return m_themeManager.get(); }

    ExternalUpdater* updater() { return m_updater.get(); }

    void triggerUpdateCheck();

    TranslationsModel* translations();

    JavaInstallList* javalist();

    InstanceList* instances() const { return m_instances.get(); }

    IconList* icons() const { return m_icons.get(); }

    AccountList* accounts() const { return m_accounts.get(); }

    Status status() const { return m_status; }
    // What the process ends with when it never got as far as opening: see Cli::Exit.
    int exitCode() const { return m_exitCode; }

    const QMap<QString, std::shared_ptr<BaseProfilerFactory>>& profilers() const { return m_profilers; }

    void updateProxySettings(const QString& proxyTypeStr, const QString& addr, int port, const QString& user, const QString& password);

    QNetworkAccessManager* network();

    HttpMetaCache* metacache();

    Meta::Index* metadataIndex();

    void updateCapabilities();

    void detectLibraries();

    /*!
     * Finds and returns the full path to a jar file.
     * Returns a null-string if it could not be found.
     */
    QString getJarPath(const QString& jarFile);

    QString getMSAClientID();
    QString getFlameAPIKey();
    QString getModrinthAPIToken();
    QString getUserAgent();

    /// this is the root of the 'installation'. Used for automatic updates
    const QString& root() { return m_rootPath; }

    /// the data path the application is using
    const QString& dataRoot() { return m_dataPath; }

    /// the java installed path the application is using
    QString javaPath();

    bool isPortable() const { return m_portable; }

    /// How the sign-ins and keys on this PC are kept: "sealed", "unopened" (sealed, but something did not open),
    /// "unsealed" (Windows has not sealed all of them), "portable" or "file".
    QString signInKeeping() const;

    Capabilities capabilities() const { return m_capabilities; }

    /*!
     * Opens a json file using either a system default editor, or, if not empty, the editor
     * specified in the settings
     */
    bool openJsonEditor(const QString& filename);

    InstanceWindow* showInstanceWindow(MinecraftInstance* instance, const QString& page = QString());
    MainWindow* showMainWindow(bool minimized = false);
    /// The classic main window, created without being shown when the new interface is in use.
    /// It still runs the dialogs and flows the new interface has not replaced.
    MainWindow* legacyMainWindow();
    bool usingShell() const { return m_shell != nullptr; }
    /// What feeds the new window's pages, kept running beside the classic window so it has the same features.
    /// Null while the new window is the main one.
    Portal::Window* classicBackend() const { return m_classicBackend; }
    size_t openWindows() const { return m_openWindows; }
    // The new window is the one this run shows, open or not. False once the classic one took its place.
    bool wantsShell() const { return !m_shellUnavailable; }
    /// Closes every window the launcher has, the new main window included. Used by
    /// "close the launcher after the game starts"; what is running keeps going.
    void closeInterface();
    ViewLogWindow* showLogWindow();

    void updateIsRunning(bool running);
    bool updatesAreAllowed() const;

    void ShowGlobalSettings(class QWidget* parent, QString openPage = QString());

    bool updaterEnabled();
    static QString updaterBinaryName();

    static QUrl normalizeImportUrl(const QString& url);

   signals:
    void updateAllowedChanged(bool status);
    void globalSettingsAboutToOpen();
    void globalSettingsApplied();
    int currentCatChanged(int index);

    void oauthReplyRecieved(QVariantMap);

#ifdef Q_OS_MACOS
    void clickedOnDock();
#endif

   public slots:
    bool launch(MinecraftInstance* instance,
                LaunchMode mode = LaunchMode::Normal,
                std::shared_ptr<MinecraftTarget> targetToJoin = nullptr,
                shared_qobject_ptr<MinecraftAccount> accountToUse = nullptr,
                const QString& offlineName = QString(),
                bool warm = false,
                QString* why = nullptr);
    /// Lets a game started with warm = true open its window (Portal Runtime, keep the game ready)
    bool releaseWarm(const QString& instanceId, QString* message = nullptr);
    bool kill(BaseInstance* instance);
    static void closeCurrentWindow();
    // The new window's start: it asked every question itself, so nothing here opens a widget.
    // The start is on its way when this returns it; null, with the reason, when it could not begin.
    LaunchController* launchQuietly(MinecraftInstance* instance,
                                    LaunchMode mode,
                                    std::shared_ptr<MinecraftTarget> targetToJoin,
                                    shared_qobject_ptr<MinecraftAccount> accountToUse,
                                    const QString& offlineName,
                                    QString* why);
    // Stops a start or a game without asking first; the window asked already.
    bool stopQuietly(BaseInstance* instance);

   private slots:
    void on_windowClose();
    void shellClosed();
    void shellFailed(const QString& reason);
    void startClassicBackend();
    void windowsKeepFailing();
    void messageReceived(const QByteArray& message);
    void controllerFinished();

   private:
    /** Opens links and files somebody clicked outside Portal, the same way on every system. */
    void openUrls(QList<QUrl> urls);
    LaunchController* startController(MinecraftInstance* instance,
                                      LaunchMode mode,
                                      std::shared_ptr<MinecraftTarget> targetToJoin,
                                      shared_qobject_ptr<MinecraftAccount> accountToUse,
                                      const QString& offlineName,
                                      bool warm,
                                      bool quiet,
                                      QString* why);
    // Shows the window and says there why the game asked for from outside (a shortcut, a link) did not start.
    void sayNotStarted(const QString& why);

   private:
    // displayName is what the question calls the old launcher (name when empty).
    // copyAll copies the whole old folder except logs and caches, for launchers
    // that keep more than the usual MultiMC-family files there.
    static bool handleDataMigration(const QString& currentData,
                                    const QString& oldData,
                                    const QString& name,
                                    const QString& configFile,
                                    const QString& displayName = {},
                                    bool copyAll = false);
    bool createSetupWizard();
    void performMainStartupAction();

    // sets the fatal error message and m_status to Failed.
    void showFatalErrorMessage(const QString& title, const QString& content);

    // Portal is on the screen, or was asked to do something without a window. The sign-ins move to the sealed file only
    // now: after a start that fails, somebody may go back to the version before, which reads them where they were.
    void reachedOpen();
    void settleSignIns();

   private:
    void addRunningInstance();
    /** stoppedId: instance that just stopped, excluded when re-deriving what
     *  presence should now say is playing. */
    void subRunningInstance(const QString& stoppedId = QString(), const QString& stoppedAt = QString());
    bool shouldExitNow() const;

   private:
    QHash<QString, int> m_qsaveResources;
    mutable QMutex m_qsaveResourcesMutex;

   private:
    // Outlives the accounts and the settings, which keep what they know in it until the end.
    std::unique_ptr<SealedStore> m_sealed;
    bool m_opened = false;

    std::unique_ptr<QNetworkAccessManager> m_network;

    std::unique_ptr<ExternalUpdater> m_updater;
    std::unique_ptr<AccountList> m_accounts;

    std::unique_ptr<HttpMetaCache> m_metacache;
    std::unique_ptr<Meta::Index> m_metadataIndex;

    std::unique_ptr<SettingsObject> m_settings;
    std::unique_ptr<InstanceList> m_instances;
    std::unique_ptr<IconList> m_icons;
    std::unique_ptr<JavaInstallList> m_javalist;
    std::unique_ptr<TranslationsModel> m_translations;
    std::unique_ptr<GenericPageProvider> m_globalSettingsProvider;
    std::unique_ptr<ThemeManager> m_themeManager;

    QMap<QString, std::shared_ptr<BaseProfilerFactory>> m_profilers;

    QString m_rootPath;
    QString m_dataPath;
    Status m_status = Application::StartingUp;
    int m_exitCode = 1;
    // What was asked for from a terminal, if anything, and whether anybody reads the answer.
    Cli::Command m_cli;
    bool m_cliTalks = false;
    void sayCli(const Cli::Answer& answer);
    void finishCli(const Cli::Answer& answer);
    Capabilities m_capabilities;
    bool m_portable = false;

#ifdef Q_OS_MACOS
    Qt::ApplicationState m_prevAppState = Qt::ApplicationInactive;
#endif

    // main state variables
    size_t m_openWindows = 0;
    size_t m_runningInstances = 0;
    // The ids of the instances whose start is still asking something (launch), before there is a controller for it.
    QSet<QString> m_beingStarted;
    bool m_updateRunning = false;

    // main window, if any
    MainWindow* m_mainWindow = nullptr;
    Portal::Window* m_shell = nullptr;
    // A window that was closed and is waiting to be deleted; opening the launcher
    // again before then deletes it first so there is only ever one.
    Portal::Window* m_closingShell = nullptr;
    Portal::Window* m_classicBackend = nullptr;
    bool m_shellUnavailable = false;
    bool m_shellMinimized = false;

    // log window, if any
    ViewLogWindow* m_viewLogWindow = nullptr;

    // peer launcher instance connector - used to implement single instance launcher and signalling
    LocalPeer* m_peerInstance = nullptr;
    // Held for as long as Portal runs, by whichever version has the data folder open.
    std::unique_ptr<QLockFile> m_dataLock;
    bool holdDataFolder();

   public:
    QString m_detectedGLFWPath;
    QString m_detectedOpenALPath;
    QString m_detectedSDLPath;
    QString m_instanceIdToLaunch;
    bool m_warmLaunch = false;
    QString m_instanceIdToRelease;
    QString m_serverToJoin;
    QString m_worldToJoin;
    QString m_profileToUse;
    bool m_launchOffline = false;
    QString m_offlineName;
    bool m_liveCheck = false;
    QList<QUrl> m_urlsToImport;
    QString m_instanceIdToShowWindowOf;
    bool m_showMainWindow = false;
    std::unique_ptr<QFile> logFile;
    std::unique_ptr<LogModel> logModel;

   public:
    void addQSavePath(const QString&);
    void removeQSavePath(const QString&);
    bool checkQSavePath(const QString&);
};
