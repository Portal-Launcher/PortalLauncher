// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2026 Octol1ttle <l1ttleofficial@outlook.com>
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

#include "EnsureOfflineLibraries.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>

#include "minecraft/AssetsUtils.h"
#include "minecraft/PackProfile.h"
#include "minecraft/update/AssetUpdateTask.h"
#include "minecraft/update/LibrariesTask.h"

EnsureOfflineLibraries::EnsureOfflineLibraries(LaunchTask* parent, MinecraftInstance* instance) : LaunchStep(parent), m_instance(instance)
{}

void EnsureOfflineLibraries::executeTask()
{
    const auto assets = m_instance->getPackProfile()->getProfile()->getMinecraftAssets();
    const QString id = assets ? assets->id : QString();
    const GameFiles::Depth depth = m_instance->fileCheckDepth();
    m_assets = std::make_shared<qsizetype>(0);

    setStatus(tr("Checking the game files..."));
    m_check.reset(new FileCheckTask(
        [files = LibrariesTask::wantedFiles(m_instance), id, depth, count = m_assets](const GameFiles::Step& step) mutable {
            AssetsIndex index;
            GameFiles::Wanted list;
            list.kind = GameFiles::Kind::AssetIndex;
            list.name = QCoreApplication::translate("GameFiles", "the list of sounds and languages");
            list.path = AssetUpdateTask::indexPath(id);
            // One that is there but cannot be read counts as damaged.
            QList<GameFiles::Finding> out;
            if (!QFileInfo::exists(list.path))
                out.append({ list, GameFiles::Trouble::Missing });
            else if (!AssetsUtils::loadAssetsIndexJson(id, list.path, index))
                out.append({ list, GameFiles::Trouble::Damaged });
            const QList<GameFiles::Wanted> sounds = AssetUpdateTask::wantedFiles(index);
            *count = sounds.size();
            files.append(sounds);
            return GameFiles::check(files, depth, step) + out;
        }));
    connect(m_check.get(), &Task::succeeded, this, &EnsureOfflineLibraries::checked);
    connect(m_check.get(), &Task::aborted, this, &EnsureOfflineLibraries::emitAborted);
    connect(m_check.get(), &Task::progress, this, &EnsureOfflineLibraries::setProgress);
    m_check->start();
    // Only a check that reads everything takes long enough to be worth showing. Last, because the older
    // window does not come back from this until the step is over.
    if (depth == GameFiles::Depth::Full)
        emit progressReportingRequest();
}

void EnsureOfflineLibraries::checked()
{
    const QList<GameFiles::Finding> findings = m_check->findings();
    if (findings.isEmpty()) {
        m_instance->filesChecked();
        emitSucceeded();
        return;
    }

    const bool stop = GameFiles::keepsFromStarting(findings, *m_assets);
    const MessageLevel level = stop ? MessageLevel::Error : MessageLevel::Warning;
    emit logLine(tr("These files are missing or damaged:"), level);
    for (const GameFiles::Finding& finding : findings) {
        const QString file = finding.file.kind == GameFiles::Kind::Asset ? finding.file.name : finding.file.path;
        emit logLine(QStringLiteral("  %1 (%2)").arg(file, finding.trouble == GameFiles::Trouble::Missing ? tr("missing") : tr("damaged")), level);
    }
    if (!stop) {
        // Only sounds and languages get here. A damaged one is taken away, so from now on it is simply missing: the
        // quick look of every start sees that without reading anything, and the first start with a connection
        // downloads it. Nothing of the player's is in these files.
        const QStringList stuck = GameFiles::removeDamaged(findings);
        for (const QString& path : stuck)
            qWarning() << "Could not take away the damaged file" << path << "because something is using it";
        // What is wrong is known now. Without this every start without a connection would read every file again;
        // the next full check comes when GameFiles::depthFor says, as after any check. A damaged file that would
        // not go cannot be seen without reading, so the reason for the next full check is kept for it.
        const bool suspected = m_instance->settings()->get("CheckGameFiles").toBool();
        m_instance->filesChecked();
        if (suspected && !stuck.isEmpty())
            m_instance->suspectFiles();
        emit logLine(tr("The game starts without them. Play once with a connection and they are downloaded."), MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    const QString reason = GameFiles::offlineReason(findings);
    emit logLine(reason, MessageLevel::Fatal);
    m_failFix = QStringLiteral("files");
    emitFailed(reason);
}

bool EnsureOfflineLibraries::abort()
{
    return m_check ? m_check->abort() : true;
}
