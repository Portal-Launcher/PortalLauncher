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

#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QUrl>
#include "InstanceTask.h"

class InstanceImportTask : public InstanceTask {
    Q_OBJECT
   public:
    explicit InstanceImportTask(QUrl sourceUrl, bool trustedSource, QWidget* parent = nullptr, QMap<QString, QString> extraInfo = {});
    ~InstanceImportTask() override;
    bool abort() override;

   signals:
    //! An update for which only a part of the pack had to be fetched, in bytes.
    void fetchedPart(qint64 received, qint64 whole);

   protected:
    //! Entry point for tasks.
    void executeTask() override;

   private:
    void processMultiMC();
    void processTechnic();
    void processFlame();
    void processModrinth();
    void downloadFromUrl();
    void downloadWhole();
    void extract(const QString& root);
    void extractFinished();
    QString whyNotFromGitHub() const;

   private slots:
    void processZipPack();
    void fixPermissions();

   private: /* data */
    QUrl m_sourceUrl;
    bool m_trustedSource;
    QString m_archivePath;
    // Put together here from an update's parts, and gone again with this task.
    QString m_piecedPath;
    Task::Ptr m_task;
    enum class ModpackType : std::uint8_t {
        Unknown,
        MultiMC,
        Technic,
        Flame,
        Modrinth,
    } m_modpackType = ModpackType::Unknown;

    // Extra info we might need, that's available before, but can't be derived from
    // the source URL / the resource it points to alone: "pack_id", "pack_version_id", "original_instance_id", and
    // "pack_hash" with "pack_hash_type" for what the file has to be. "pack_site" when it is from neither of the two sites
    // the formats are named after.
    QMap<QString, QString> m_extraInfo;

    // FIXME: nuke
    QWidget* m_parent;
};
