// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023-2024 Trial97 <alexandru.tripon97@gmail.com>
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

#include <launch/LaunchStep.h>
#include <launch/LaunchTask.h>

#include <functional>

#include "java/JavaCare.h"
#include "java/JavaMetadata.h"
#include "minecraft/MinecraftInstance.h"
#include "tasks/Task.h"

// Finds the Java an instance starts with, and downloads one when there is none: the game's own publisher
// first, then the others when that does not work out. A build with the heap bug of early Java 25 is never
// downloaded, and one the launcher downloaded before the bug was known is replaced on the way. When nothing
// can be downloaded, a fitting Java that is on the PC already is used before the start is given up. With
// automatic Java updates on, the game's own Java that the launcher downloaded is brought up to its
// publisher's latest build before the game starts.
class AutoInstallJava : public LaunchStep {
    Q_OBJECT

   public:
    // Without a connection the Java that is here is used as it is, and one that is on the PC already comes
    // before a download.
    explicit AutoInstallJava(LaunchTask* parent, bool online = true);
    ~AutoInstallJava() override = default;

    void executeTask() override;
    bool canAbort() const override { return m_current_task ? m_current_task->canAbort() : false; }
    bool abort() override;

   protected:
    void setJavaPath(QString path);

   private:
    void chooseInstalled();
    void tryNextJava();
    // Takes a fitting Java that is on this PC already: the launcher's own, then the ones found on the system.
    // Goes on with tryNextJava() when there is none.
    void lookOnThisPc();
    void giveUp();
    // Goes on with `then` once this Java is one to start a game with. A replacement that does not work out
    // never keeps the game from starting: the old one has run it so far.
    void replaceIfBuggy(const QString& program, const std::function<void()>& then);
    void tryNextReplacement();
    // Goes on with `then` once the game's own Java in this folder is its publisher's latest build, downloading
    // that when it is not. Not being able to look, or to download it, never keeps the game from starting.
    void updateIfOutdated(const QString& folder, const std::function<void()>& then);
    void tryNextUpdateSource(const QString& folder, QList<int> majors, const std::function<void()>& then);
    // Remembers which build a folder holds, for the next look for an update.
    static void rememberBuild(const QString& folderName, const QString& checksum);
    // A game that runs on a Java keeps its files open; the next start after that one replaces it.
    bool otherGameRunning() const;

    void findBuilds(const JavaCare::Attempt& attempt, const std::function<void(const QList<Java::MetadataPtr>& builds)>& found);
    // `done` gets what went wrong, "" when the Java is in place.
    void download(const Java::MetadataPtr& build, const QString& finalPath, const std::function<void(const QString& problem)>& done);
    void follow(Task* task);

    MinecraftInstance* m_instance;
    Task::Ptr m_current_task;
    const QString m_supported_arch;
    const bool m_online;
    // Automatic Java updates are on, and this instance's Java is one the launcher chose for it.
    bool m_shouldCheckForUpdate = false;

    QList<JavaCare::Attempt> m_attempts;
    qsizetype m_next = 0;
    bool m_lookedAround = false;
    bool m_lookedOnPc = false;
    // Why the last attempt failed.
    QString m_problem;
    // The Java version of which a publisher only had builds with the heap bug, 0 when that did not happen.
    int m_buggyMajor = 0;

    struct Replacement {
        QString folder;
        QString program;
        QStringList sources;
        int major = 0;
        std::function<void()> then;
    };
    Replacement m_replacement;
};
