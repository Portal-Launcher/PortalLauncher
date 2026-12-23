// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 dada513 <dada513@protonmail.com>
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
 */

#include "QuitAfterGameStop.h"
#include <launch/LaunchTask.h>
#include "Application.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTimer>

#include <memory>

#include "portalaccount/Keeper.h"
#include "portalaccount/Service.h"

void QuitAfterGameStop::executeTask()
{
    if (!APPLICATION_DYN || !PortalAccount::Service::available() || PortalAccount::Keeper::get()->worlds().isEmpty()) {
        // The launch ends first, so what the steps put back at the end is put back and the game counts as over. This step
        // may be gone after it.
        emitSucceeded();
        // Then Portal is asked to go, which it may refuse while it is busy. Whoever has another game open wants it to stay.
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [] {
                if (APPLICATION_DYN && APPLICATION->updatesAreAllowed())
                    APPLICATION->quit();
            },
            Qt::QueuedConnection);
        return;
    }
    // A world friends keep going together is put away after the game, and the friends who are there get it. Quitting in
    // between would leave them without this evening until Portal is opened here again.
    auto* wait = new QTimer(APPLICATION);
    auto quiet = std::make_shared<QElapsedTimer>();
    auto whole = std::make_shared<QElapsedTimer>();
    whole->start();
    QObject::connect(wait, &QTimer::timeout, APPLICATION, [wait, quiet, whole] {
        constexpr qint64 LongestMs = 15 * 60 * 1000;
        // Somebody started a game meanwhile: whoever plays wants Portal to stay.
        if (!APPLICATION->updatesAreAllowed() && whole->elapsed() > 3000) {
            wait->deleteLater();
            return;
        }
        if (!PortalAccount::Keeper::get()->settled() && whole->elapsed() < LongestMs) {
            quiet->invalidate();
            return;
        }
        // The others need a moment to hear of it and to ask.
        if (!quiet->isValid())
            quiet->start();
        if (quiet->elapsed() < 4000 && whole->elapsed() < LongestMs)
            return;
        wait->stop();
        wait->deleteLater();
        APPLICATION->quit();
    });
    wait->start(500);
    // The launch is over with this; only then is the game called stopped.
    emitSucceeded();
}
