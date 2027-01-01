// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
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
 */

#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QHash>
#include "BaseInstance.h"
#include "MMCZip.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/ModSides.h"
#include "modplatform/ModIndex.h"
#include "modplatform/modrinth/ModrinthAPI.h"
#include "tasks/Task.h"

class ModrinthPackExportTask : public Task {
    Q_OBJECT
   public:
    ModrinthPackExportTask(const QString& name,
                           const QString& version,
                           const QString& summary,
                           bool optionalFiles,
                           MinecraftInstance* instance,
                           const QString& output,
                           MMCZip::FilterFileFunction filter);

    // Files of the game folder that go in with other bytes than their own. The filter leaves the files themselves out.
    void setInstead(const QHash<QString, QByteArray>& contents) { m_instead = contents; }

    // Only the list is wanted, not the archive: nothing is written, and index() and leftOut() hold the result.
    void setIndexOnly(bool on) { m_indexOnly = on; }
    // Only these folders of the game folder are looked through; the filter still has its say.
    void setFolders(const QStringList& folders) { m_folders = folders; }
    QByteArray index() const { return m_index; }
    // The names of the files no site hosts, which an archive would have carried itself.
    QStringList leftOut() const { return m_leftOut; }

   protected:
    void executeTask() override;
    bool abort() override;

   private:
    struct ResolvedFile {
        QString sha1, sha512, url;
        qint64 size;
        ModPlatform::SideType side;
    };

    static const QStringList PREFIXES;
    static const QStringList FILE_EXTENSIONS;

    // inputs
    const QString name, version, summary;
    const bool optionalFiles;
    MinecraftInstance* instance;
    // An update of the instance waits until this is packed.
    std::unique_ptr<FolderSwap::Reading> m_reading;
    const QDir gameRoot;
    const QString output;
    const MMCZip::FilterFileFunction filter;

    QFileInfoList files;
    QHash<QString, QByteArray> m_instead;
    bool m_indexOnly = false;
    QStringList m_folders;
    QByteArray m_index;
    QStringList m_leftOut;
    QMap<QString, QString> pendingHashes;
    QMap<QString, ResolvedFile> resolvedFiles;
    // where each mod says itself that it is for
    QHash<QString, Runtime::Side> m_sides;
    Task::Ptr task;

    void collectFiles();
    void collectHashes();
    void makeApiRequest();
    void parseApiResponse(QByteArray* response);
    void buildZip();

    QByteArray generateIndex();
};
