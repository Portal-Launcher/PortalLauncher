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

#include <QUrl>
#include "tasks/Task.h"

namespace Java {
// Downloads a packed Java, checks it and unpacks it to `final_path`. A download that was cut off goes on where
// it stopped, the sum is checked away from the interface thread, and the folder only gets its name once it is
// whole: a Java that was there before stays until then, and stays for good when anything goes wrong.
class ArchiveDownloadTask : public Task {
    Q_OBJECT
   public:
    ArchiveDownloadTask(QUrl url, QString final_path, QString checksumType = "", QString checksumHash = "");
    virtual ~ArchiveDownloadTask() = default;

    bool canAbort() const override { return true; }
    void executeTask() override;
    virtual bool abort() override;

   private:
    void verify();
    void download();
    void extractJava();
    void unpack(const QString& subfolder);

   protected:
    QUrl m_url;
    QString m_final_path;
    QString m_checksum_type;
    QString m_checksum_hash;
    Task::Ptr m_task;

   private:
    QString m_archive;
    int m_downloads = 0;
};
}  // namespace Java
