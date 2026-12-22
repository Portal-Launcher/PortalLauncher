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
 */

#pragma once

#include <QJsonObject>
#include <QList>
#include <QUrl>
#include "minecraft/update/GameFiles.h"
#include "tasks/Task.h"

namespace Java {

// Downloads a Java file by file, the way Mojang publishes it. The files are put together beside the finished
// ones; the next try after an interruption keeps every file that is already right and gets the rest. The
// folder only gets its name once everything in it is what was published.
class ManifestDownloadTask : public Task {
    Q_OBJECT
   public:
    ManifestDownloadTask(QUrl url, QString final_path, QString checksumType = "", QString checksumHash = "");
    virtual ~ManifestDownloadTask() = default;

    // The first entry of a build's file list that would be put outside the build's own folder, or empty.
    static QString strayEntry(const QJsonObject& files);

    bool canAbort() const override { return true; }
    void executeTask() override;
    virtual bool abort() override;

   private slots:
    void downloadJava(const QJsonDocument& doc);

   private:
    struct File {
        GameFiles::Wanted wanted;
        QString url;
        bool isExec = false;
    };

    void check(const QList<GameFiles::Wanted>& files, bool tidy);
    void fetch(const QList<GameFiles::Finding>& findings);
    void place();

   protected:
    QUrl m_url;
    QString m_final_path;
    QString m_checksum_type;
    QString m_checksum_hash;
    Task::Ptr m_task;

   private:
    QString m_staging;
    QList<File> m_files;
    int m_rounds = 0;
};
}  // namespace Java
