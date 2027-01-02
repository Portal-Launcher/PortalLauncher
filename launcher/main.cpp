// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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

#include <QPixmapCache>
#include <iostream>
#include <QtGlobal>
#ifdef PORTAL_WEB_DESCRIPTIONS
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#endif

#include "Application.h"
#ifdef Q_OS_LINUX
#include "LinuxDesktop.h"
#endif
#include "Restart.h"
#include "StartupGuard.h"
#include "diag/CrashGuard.h"
#ifdef PORTAL_SIGN_IN
#include <openssl/crypto.h>
#endif

#if defined Q_OS_WIN32
#include "console/WindowsConsole.h"
#include "sandbox/BoxKeeper.h"
#include "sandbox/BoxStart.h"
#endif

#ifdef LAUNCHER_UI_DRIVER
#include "ui/shell/UiHeap.h"
#endif

int main(int argc, char* argv[])
{
#ifdef LAUNCHER_UI_DRIVER
    Portal::UiHeap::begin();
#endif
    // Before anything else, so a crash while Portal starts leaves a report too.
    CrashGuard::install();
    // Started by a Portal that is closing: nothing below looks for another one before that one is gone.
    Restart::waitForTheOneBefore(argc, argv);
#ifdef Q_OS_WIN
    // Not the launcher at all: a wrapper command puts its game in the sandbox with it, and the uninstaller takes sandboxes back.
    if (const int code = Sandbox::runForWrapper(argc, argv); code >= 0)
        return code;
    if (const int code = Sandbox::Keeper::runForUninstaller(argc, argv); code >= 0)
        return code;
#endif
    // Then the start-up guard, which hands every crash on to the report above: Portal says so when it cannot open, and offers safe mode.
    StartupGuard::begin(argc, argv);
#ifdef PORTAL_SIGN_IN
    // Portal's own OpenSSL never reads a config file or loads modules other programs point it to (OPENSSL_CONF and the like).
    OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, nullptr);
#endif
#if QT_VERSION == QT_VERSION_CHECK(6, 10, 2)
    // Incremental GC in this runtime can lose property storage while pages
    // are created asynchronously. Complete passes keep those objects alive.
    if (qEnvironmentVariableIsEmpty("QV4_GC_TIMELIMIT"))
        qputenv("QV4_GC_TIMELIMIT", "0");
#endif
    // The scene's stock animation clock moves one display refresh per drawn frame.
    // When the driver is told not to wait for the display (vsync forced off in the
    // graphics panel) frames come faster than that and every animation runs fast.
    // This one follows the wall clock instead.
    // PORTAL_STOCK_ANIMATION_CLOCK leaves the stock one in, for measuring the difference.
    if (qEnvironmentVariableIsEmpty("QSG_USE_SIMPLE_ANIMATION_DRIVER") && !qEnvironmentVariableIsSet("PORTAL_STOCK_ANIMATION_CLOCK"))
        qputenv("QSG_USE_SIMPLE_ANIMATION_DRIVER", "1");
#if defined Q_OS_WIN32
    // used on Windows to attach the standard IO streams
    console::WindowsConsoleGuard _consoleGuard;
#endif

#ifdef PORTAL_WEB_DESCRIPTIONS
    // The browser only shows Discover's descriptions: text, pictures and the odd video, which it
    // draws as well without a graphics card of its own. With one it opened a second device on the
    // card, about 50 more threads and 40 MB the launcher kept for good after the first project
    // page. Anyone who sets Chromium's flags themselves is left alone.
    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS"))
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--disable-gpu");
#ifdef Q_OS_LINUX
    // What an earlier Portal found out and handed on in a restart is asked again: the system may let one since.
    if (qgetenv("PORTAL_PLAIN_DESCRIPTIONS") == "here")
        qunsetenv("PORTAL_PLAIN_DESCRIPTIONS");
    // Settings::has() passes it on to the page. QTWEBENGINE_DISABLE_SANDBOX is somebody's own choice, and stands.
    if (!qEnvironmentVariableIsSet("QTWEBENGINE_DISABLE_SANDBOX") && !LinuxDesktop::canShutPagesIn())
        qputenv("PORTAL_PLAIN_DESCRIPTIONS", "here");
#endif
    // PORTAL_NO_WEB_INIT leaves it out, for measuring what it costs at start.
    if (!qEnvironmentVariableIsSet("PORTAL_NO_WEB_INIT") && !qEnvironmentVariableIsSet("PORTAL_PLAIN_DESCRIPTIONS"))
        QtWebEngineQuick::initialize();
#endif
    // initialize Qt
    Application app(argc, argv);
    switch (app.status()) {
        case Application::StartingUp:
        case Application::Initialized: {
            Q_INIT_RESOURCE(multimc);
            Q_INIT_RESOURCE(backgrounds);
            Q_INIT_RESOURCE(documents);
            Q_INIT_RESOURCE(portallauncher);

            Q_INIT_RESOURCE(pe_dark);
            Q_INIT_RESOURCE(pe_light);
            Q_INIT_RESOURCE(pe_blue);
            Q_INIT_RESOURCE(pe_colored);
            Q_INIT_RESOURCE(breeze_dark);
            Q_INIT_RESOURCE(breeze_light);
            Q_INIT_RESOURCE(flat);
            Q_INIT_RESOURCE(flat_white);

            Q_INIT_RESOURCE(shaders);
            Q_INIT_RESOURCE(portal);
            Q_INIT_RESOURCE(portal_qml);
            Q_INIT_RESOURCE(portal_i18n);
            return app.exec();
        }
        case Application::Failed:
            return app.exitCode();
        case Application::Succeeded:
            return 0;
        default:
            return -1;
    }
}
