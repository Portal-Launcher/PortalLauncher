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
// first, then the others when that does not work out. A Java the launcher downloaded earlier and that
// turned out to have a serious bug is replaced on the way.
class AutoInstallJava : public LaunchStep {
    Q_OBJECT

   public:
    // Without a connection the Java that is here is used as it is.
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
    void giveUp();
    // Goes on with `then` once this Java is one to start a game with. A replacement that does not work out
    // never keeps the game from starting: the old one has run it so far.
    void replaceIfBuggy(const QString& program, const std::function<void()>& then);
    void tryNextReplacement();

    void findBuilds(const JavaCare::Attempt& attempt, const std::function<void(const QList<Java::MetadataPtr>& builds)>& found);
    // `done` gets what went wrong, "" when the Java is in place.
    void download(const Java::MetadataPtr& build, const QString& finalPath, const std::function<void(const QString& problem)>& done);
    void follow(Task* task);

    MinecraftInstance* m_instance;
    Task::Ptr m_current_task;
    const QString m_supported_arch;
    const bool m_online;

    QList<JavaCare::Attempt> m_attempts;
    qsizetype m_next = 0;
    bool m_lookedAround = false;
    // Why the last attempt failed.
    QString m_problem;

    struct Replacement {
        QString folder;
        QString program;
        QStringList sources;
        int major = 0;
        std::function<void()> then;
    };
    Replacement m_replacement;
};
