// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (c) 2022 flowln <flowlnlnln@gmail.com>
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

#include "InstanceImportTask.h"

#include "Application.h"
#include "FileSystem.h"
#include "ForeignPicture.h"
#include "InstanceCfgRules.h"
#include "NullInstance.h"
#include "PlayStats.h"
#include "lifetime/Ledger.h"

#include "QObjectPtr.h"
#include "SafeNames.h"
#include "archive/ArchiveReader.h"
#include "archive/ExtractZipTask.h"
#include "icons/IconList.h"
#include "icons/IconUtils.h"

#include "modplatform/flame/FlameInstanceCreationTask.h"
#include "modplatform/flame/PackManifest.h"
#include "modplatform/helpers/PackFolder.h"
#include "modplatform/modrinth/ModrinthInstanceCreationTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "modplatform/technic/TechnicPackProcessor.h"

#include "settings/INISettingsObject.h"
#include "tasks/Task.h"
#include "tasks/WorkerTask.h"
#include "ui/shell/ShellCovers.h"

#include "net/ApiRequest.h"

#include <QDateTime>
#include <QDirListing>
#include <QFileInfo>
#include <memory>
#include <utility>

InstanceImportTask::InstanceImportTask(QUrl sourceUrl, bool trustedSource, QWidget* parent, QMap<QString, QString> extraInfo)
    : m_sourceUrl(std::move(sourceUrl)), m_trustedSource(trustedSource), m_extraInfo(std::move(extraInfo)), m_parent(parent)
{}

bool InstanceImportTask::abort()
{
    if (!canAbort()) {
        return false;
    }

    bool wasAborted = false;
    if (m_task) {
        wasAborted = m_task->abort();
    }
    return wasAborted;
}

void InstanceImportTask::executeTask()
{
    setAbortable(true);

    if (m_sourceUrl.isLocalFile()) {
        m_archivePath = m_sourceUrl.toLocalFile();
        processZipPack();
    } else {
        setStatus(tr("Downloading modpack:\n%1").arg(m_sourceUrl.toString()));

        downloadFromUrl();
    }
}

void InstanceImportTask::downloadFromUrl()
{
    const QString path(m_sourceUrl.host() + '/' + m_sourceUrl.path());

    auto entry = APPLICATION->metacache()->resolveEntry("general", path);
    entry->setStale(true);
    m_archivePath = entry->getFullPath();

    auto filesNetJob = makeShared<NetJob>(tr("Modpack download"), APPLICATION->network());
    filesNetJob->addNetAction(Net::ApiRequest::makeCached(m_sourceUrl, entry));

    connect(filesNetJob.get(), &NetJob::succeeded, this, &InstanceImportTask::processZipPack);
    connect(filesNetJob.get(), &NetJob::progress, this, &InstanceImportTask::setProgress);
    connect(filesNetJob.get(), &NetJob::stepProgress, this, &InstanceImportTask::propagateStepProgress);
    connect(filesNetJob.get(), &NetJob::failed, this, &InstanceImportTask::emitFailed);
    connect(filesNetJob.get(), &NetJob::aborted, this, &InstanceImportTask::emitAborted);
    m_task.reset(filesNetJob);
    filesNetJob->start();
}
namespace {

QString cleanPath(const QString& path)
{
    if (path == ".") {
        return QString();
    }
    QString result = path;
    if (result.startsWith("./")) {
        result = result.mid(2);
    }
    return result;
}
}  // namespace

void InstanceImportTask::processZipPack()
{
    setStatus(tr("Attempting to determine instance type"));
    qDebug() << "Attempting to create instance from" << m_archivePath;

    // Looking through a big zip takes a while, so it is not done here.
    struct Found {
        ModpackType type = ModpackType::Unknown;
        QString root;
    };
    auto found = std::make_shared<Found>();
    auto look = makeShared<WorkerTask>([found, archive = m_archivePath](WorkerTask::Job& job) -> Result<> {
        // NOTE: Prioritize modpack platforms that aren't searched for recursively.
        // Especially Flame has a very common filename for its manifest, which may appear inside overrides for example
        // https://docs.modrinth.com/docs/modpacks/format_definition/#storage
        auto detectInstance = [found, &job](MMCZip::ArchiveReader::File* f) -> Result<bool> {
            if (job.stopped()) {
                return true;
            }
            auto fileName = f->filename();
            if (fileName == "modrinth.index.json") {
                found->type = ModpackType::Modrinth;
                return true;
            }
            if (fileName == "bin/modpack.jar" || fileName == "bin/version.json") {
                found->type = ModpackType::Technic;
                return true;
            }
            if (fileName == "manifest.json") {
                found->type = ModpackType::Flame;
                return true;
            }
            if (QFileInfo fileInfo(fileName); fileInfo.fileName() == "instance.cfg") {
                found->type = ModpackType::MultiMC;
                found->root = cleanPath(fileInfo.path());
                return true;
            }
            return false;
        };
        MMCZip::ArchiveReader packZip(archive);
        if (!packZip.parse(detectInstance)) {
            return std::unexpected(InstanceImportTask::tr("Unable to open supplied modpack zip file."));
        }
        if (found->type == ModpackType::Unknown) {
            return std::unexpected(InstanceImportTask::tr("Archive does not contain a recognized modpack type."));
        }
        return {};
    });
    connect(look.get(), &Task::failed, this, &InstanceImportTask::emitFailed);
    connect(look.get(), &Task::aborted, this, &InstanceImportTask::emitAborted);
    connect(look.get(), &Task::succeeded, this, [this, found] {
        m_modpackType = found->type;
        extract(found->root);
    });
    m_task.reset(look);
    look->start();
}

void InstanceImportTask::extract(const QString& root)
{
    QDir extractDir(m_stagingPath);
    qDebug() << "Kind of pack:" << static_cast<int>(m_modpackType);
    if (m_modpackType == ModpackType::Technic) {
        extractDir.mkpath("minecraft");
        extractDir.cd("minecraft");
    }
    setStatus(tr("Extracting modpack"));

    // make sure we extract just the pack
    auto zipTask = makeShared<MMCZip::ExtractZipTask>(m_archivePath, extractDir, root, ArchiveRules::Source::Stranger);

    auto progressStep = std::make_shared<TaskStepProgress>();
    connect(zipTask.get(), &Task::finished, this, [this, progressStep] {
        progressStep->state = TaskStepState::Succeeded;
        stepProgress(*progressStep);
    });

    connect(zipTask.get(), &Task::succeeded, this, &InstanceImportTask::fixPermissions, Qt::QueuedConnection);
    connect(zipTask.get(), &Task::aborted, this, &InstanceImportTask::emitAborted);
    connect(zipTask.get(), &Task::failed, this, [this, progressStep](QString reason) {
        progressStep->state = TaskStepState::Failed;
        stepProgress(*progressStep);
        emitFailed(std::move(reason));
    });
    connect(zipTask.get(), &Task::stepProgress, this, &InstanceImportTask::propagateStepProgress);

    connect(zipTask.get(), &Task::progress, this, [this, progressStep](qint64 current, qint64 total) {
        progressStep->update(current, total);
        stepProgress(*progressStep);
    });
    connect(zipTask.get(), &Task::status, this, [this, progressStep](QString status) {
        progressStep->status = std::move(status);
        stepProgress(*progressStep);
    });
    connect(zipTask.get(), &Task::warningLogged, this, [this](const QString& line) { m_Warnings.append(line); });
    m_task.reset(zipTask);
    zipTask->start();
}

void InstanceImportTask::fixPermissions()
{
    qDebug() << "Fixing permissions for extracted pack files...";
    auto unfixed = std::make_shared<QStringList>();
    auto fix = makeShared<WorkerTask>([unfixed, folder = m_stagingPath](WorkerTask::Job& job) -> Result<> {
        for (const auto& file : QDirListing(folder, QDirListing::IteratorFlag::ResolveSymlinks | QDirListing::IteratorFlag::Recursive)) {
            if (job.stopped()) {
                break;
            }
            auto permissions = QFile::permissions(file.absoluteFilePath());
            auto origPermissions = permissions;
            if (file.isDir()) {
                // Folder +rwx for current user
                permissions |= QFileDevice::Permission::ReadUser | QFileDevice::Permission::WriteUser | QFileDevice::Permission::ExeUser;
            } else {
                // File +rw for current user
                permissions |= QFileDevice::Permission::ReadUser | QFileDevice::Permission::WriteUser;
            }
            if (origPermissions != permissions) {
                if (!QFile::setPermissions(file.absoluteFilePath(), permissions)) {
                    unfixed->append(file.absoluteFilePath());
                } else {
                    qDebug() << "Fixed" << file.absoluteFilePath();
                }
            }
        }
        return {};
    });
    connect(fix.get(), &Task::aborted, this, &InstanceImportTask::emitAborted);
    connect(fix.get(), &Task::succeeded, this, [this, unfixed] {
        for (const QString& path : std::as_const(*unfixed)) {
            logWarning(tr("Could not fix permissions for %1").arg(path));
        }
        extractFinished();
    });
    m_task.reset(fix);
    fix->start();
}

QStringList InstanceImportTask::partsOfFormat() const
{
    if (m_modpackType == ModpackType::Technic) {
        return PackFolder::technicParts();
    }
    if (m_modpackType == ModpackType::Modrinth) {
        return PackFolder::modrinthParts();
    }
    Flame::Manifest manifest;
    // One that cannot be read ends the import with the reason a little later.
    if (!Flame::loadManifest(manifest, FS::PathCombine(m_stagingPath, "manifest.json"))) {
        return PackFolder::flameParts({});
    }
    return PackFolder::flameParts(manifest.overrides);
}

void InstanceImportTask::extractFinished()
{
    setAbortable(false);

    // An exported instance can carry the exporter's share attachment, and any zip can hold one. Joining a shared pack is
    // its own flow, so an imported pack always starts unshared.
    ModrinthShared::Attachment::remove(m_stagingPath);

    // The launcher's own notes of something half done in an instance name files to move and to delete. They mean nothing
    // in a new one, and nobody's zip gets to say it.
    for (const char* note : { ".portal-swap", ".portal-hunt.json", "portal-runs.json", "portal-frames.txt", "portal-help-undo.json" }) {
        const QString path = FS::PathCombine(m_stagingPath, QLatin1String(note));
        if (const QFileInfo info(path); (info.exists() || info.isSymLink()) && !FS::deletePath(path)) {
            emitFailed(tr("This pack carries notes of another launcher that could not be taken out, so nothing was imported."));
            return;
        }
    }

    // An instance.cfg out of somebody's zip can name a command to run, a Java to start and a server to join.
    // So before anything reads it, it keeps what describes the game and loses the rest: InstanceCfgRules.
    // The pack formats have no such file; one that is in the zip all the same is not used.
    const QString unpackedCfg = FS::PathCombine(m_stagingPath, "instance.cfg");
    if (m_modpackType == ModpackType::MultiMC) {
        // a link would have the file written somewhere outside the instance
        if (QFileInfo(unpackedCfg).isSymLink() || !InstanceCfgRules::clearImported(unpackedCfg).ok) {
            emitFailed(tr("The settings in this zip (instance.cfg) could not be read, so nothing was imported."));
            return;
        }
    } else if (const QFileInfo stray(unpackedCfg); stray.exists() || stray.isSymLink()) {
        if (!QFile::remove(unpackedCfg)) {
            emitFailed(tr("This pack carries launcher settings of its own (instance.cfg) that could not be taken out, so nothing was imported."));
            return;
        }
        logWarning(tr("This pack carried launcher settings of its own (instance.cfg). They were left out."));
    }

    // Only somebody's exported instance has more to say about the instance than what its format is made of.
    if (m_modpackType != ModpackType::MultiMC) {
        QStringList leftOut;
        const bool cleared = PackFolder::keepOnly(m_stagingPath, partsOfFormat(), &leftOut);
        if (!leftOut.isEmpty()) {
            qWarning() << "Left out of the pack, because its format has no such files:" << leftOut;
        }
        if (!cleared) {
            emitFailed(tr("This pack carries notes of another launcher that could not be taken out, so nothing was imported."));
            return;
        }
    }

    switch (m_modpackType) {
        case ModpackType::MultiMC:
            processMultiMC();
            return;
        case ModpackType::Technic:
            processTechnic();
            return;
        case ModpackType::Flame:
            processFlame();
            return;
        case ModpackType::Modrinth:
            processModrinth();
            return;
        case ModpackType::Unknown:
            emitFailed(tr("Archive does not contain a recognized modpack type."));
            return;
    }
}

namespace {

// The picture that came with a pack goes into the icons under `wanted`, unless another picture has that name: other
// instances show that one. Then it gets a name of its own. Returns the name, or nothing when there is no picture.
QString takeIcon(const QString& root, const QString& wanted)
{
    QString picture = IconUtils::findBestIconIn(root, wanted);
    if (picture.isNull() || !QFile::exists(picture))
        picture = IconUtils::findBestIconIn(root, "icon.png");
    if (picture.isNull() || !QFile::exists(picture))
        picture = IconUtils::findBestIconIn(FS::PathCombine(root, "overrides"), "icon.png");
    const auto bytes = picture.isNull() ? Result<QByteArray>() : FS::read(picture);
    if (!bytes || !ForeignPicture::accepts(*bytes))
        return {};

    auto* icons = APPLICATION->icons();
    const QString own = Portal::iconCopyKey(wanted, *bytes);
    for (const QString& key : { wanted, own }) {
        const QString there = IconUtils::findBestIconIn(icons->getDirectory(), key);
        if (!there.isNull() && QFile::exists(there)) {
            if (const auto known = FS::read(there); known && *known == *bytes)
                return key;
            continue;
        }
        // One that comes with the launcher.
        if (key == wanted && icons->icon(key))
            continue;
        icons->installIcon(picture, key + "." + QFileInfo(picture).suffix());
        return key;
    }
    return {};
}
}  // namespace

void InstanceImportTask::processFlame()
{
    shared_qobject_ptr<FlameCreationTask> instCreationTask = nullptr;
    if (!m_extraInfo.isEmpty()) {
        auto packIdIt = m_extraInfo.constFind("pack_id");
        Q_ASSERT(packIdIt != m_extraInfo.constEnd());
        const auto& packId = packIdIt.value();

        auto packVersionIdIt = m_extraInfo.constFind("pack_version_id");
        Q_ASSERT(packVersionIdIt != m_extraInfo.constEnd());
        const auto& packVersionId = packVersionIdIt.value();

        QString originalInstanceId;
        auto originalInstanceIdIt = m_extraInfo.constFind("original_instance_id");
        if (originalInstanceIdIt != m_extraInfo.constEnd()) {
            originalInstanceId = originalInstanceIdIt.value();
        }

        instCreationTask = makeShared<FlameCreationTask>(m_stagingPath, m_trustedSource, m_globalSettings, m_parent, packId, packVersionId,
                                                         originalInstanceId);
    } else {
        // FIXME: Find a way to get IDs in directly imported ZIPs
        instCreationTask = makeShared<FlameCreationTask>(m_stagingPath, m_trustedSource, m_globalSettings, m_parent, QString(), QString());
    }

    instCreationTask->setName(modifiedName());
    instCreationTask->setOriginalName(originalName(), version());
    // if the icon was specified by user, use that. otherwise pull icon from the pack
    if (m_instIcon == "default") {
        if (const QString key = takeIcon(m_stagingPath, SafeNames::plain(QString("Flame_%1_Icon").arg(name()))); !key.isEmpty()) {
            m_instIcon = key;
        }
    }
    instCreationTask->setIcon(m_instIcon);
    instCreationTask->setGroup(m_instGroup);
    instCreationTask->setConfirmUpdate(shouldConfirmUpdate());

    auto weak = instCreationTask.toWeakRef();
    connect(instCreationTask.get(), &Task::succeeded, this, [this, weak] {
        if (auto sp = weak.lock()) {
            takeOverrideFrom(*sp);
        }
        emitSucceeded();
    });
    connect(instCreationTask.get(), &Task::failed, this, &InstanceImportTask::emitFailed);
    connect(instCreationTask.get(), &Task::progress, this, &InstanceImportTask::setProgress);
    connect(instCreationTask.get(), &Task::stepProgress, this, &InstanceImportTask::propagateStepProgress);
    connect(instCreationTask.get(), &Task::status, this, &InstanceImportTask::setStatus);
    connect(instCreationTask.get(), &Task::details, this, &InstanceImportTask::setDetails);

    connect(instCreationTask.get(), &Task::aborted, this, &InstanceImportTask::emitAborted);
    connect(instCreationTask.get(), &Task::abortStatusChanged, this, &Task::setAbortable);
    connect(instCreationTask.get(), &Task::abortButtonTextChanged, this, &Task::setAbortButtonText);

    connect(instCreationTask.get(), &Task::warningLogged, this, [this](const QString& line) { m_Warnings.append(line); });

    m_task.reset(instCreationTask);
    setAbortable(true);
    m_task->start();
}

void InstanceImportTask::processTechnic()
{
    shared_qobject_ptr<Technic::TechnicPackProcessor> packProcessor{ new Technic::TechnicPackProcessor };
    connect(packProcessor.get(), &Technic::TechnicPackProcessor::succeeded, this, &InstanceImportTask::emitSucceeded);
    connect(packProcessor.get(), &Technic::TechnicPackProcessor::failed, this, &InstanceImportTask::emitFailed);
    packProcessor->run(m_globalSettings, name(), m_instIcon, m_stagingPath);
}

void InstanceImportTask::processMultiMC()
{
    QString configPath = FS::PathCombine(m_stagingPath, "instance.cfg");
    auto instanceSettings = std::make_unique<INISettingsObject>(configPath);

    NullInstance instance(m_globalSettings, std::move(instanceSettings), m_stagingPath);

    // reset time played on import... because packs.
    instance.resetTimePlayed();
    // Nor is it anybody's past because a file says so.
    for (const char* key : { "LifetimeOrigin", "LifetimeUndated", "LifetimeOwner" })
        instance.settings()->reset(key);
    // Unless it was exported with its play time on purpose: that is somebody's own instance on the move.
    if (const auto stats = PlayStats::take(m_stagingPath, QDateTime::currentMSecsSinceEpoch())) {
        instance.settings()->set("totalTimePlayed", stats->totalSeconds);
        instance.settings()->set("lastTimePlayed", stats->lastSeconds);
        if (stats->lastLaunch > 0)
            instance.settings()->set("lastLaunchTime", stats->lastLaunch);
        instance.settings()->set("LifetimeOrigin", stats->origin.isEmpty() ? Portal::Lifetime::kUnknownOrigin : stats->origin);
        if (!stats->origin.isEmpty()) {
            instance.settings()->set("LifetimeUndated", stats->undated);
            instance.settings()->set("LifetimeOwner", stats->owner);
        }
    }

    // UUID is carried over on export, but this is a distinct instance, so give it its own
    instance.regenerateUuid();
    // Nor are the shortcuts of the one it was made from its own; deleting it would delete them.
    instance.setShortcuts({});

    // set a new nice name
    instance.setName(name());

    // if the icon was specified by user, use that. otherwise pull icon from the pack
    if (m_instIcon != "default") {
        instance.setIconKey(m_instIcon);
    } else {
        m_instIcon = instance.iconKey();
        if (const QString key = takeIcon(instance.instanceRoot(), m_instIcon); !key.isEmpty() && key != m_instIcon) {
            m_instIcon = key;
            instance.setIconKey(key);
        }
    }
    emitSucceeded();
}

void InstanceImportTask::processModrinth()
{
    shared_qobject_ptr<ModrinthCreationTask> instCreationTask = nullptr;
    if (!m_extraInfo.isEmpty()) {
        auto packIdIt = m_extraInfo.constFind("pack_id");
        Q_ASSERT(packIdIt != m_extraInfo.constEnd());
        const auto& packId = packIdIt.value();

        QString packVersionId;
        auto packVersionIdIt = m_extraInfo.constFind("pack_version_id");
        if (packVersionIdIt != m_extraInfo.constEnd()) {
            packVersionId = packVersionIdIt.value();
        }

        QString originalInstanceId;
        auto originalInstanceIdIt = m_extraInfo.constFind("original_instance_id");
        if (originalInstanceIdIt != m_extraInfo.constEnd()) {
            originalInstanceId = originalInstanceIdIt.value();
        }

        instCreationTask = makeShared<ModrinthCreationTask>(m_stagingPath, m_trustedSource, m_globalSettings, m_parent, packId,
                                                            packVersionId, originalInstanceId);
    } else {
        QString packId;
        if (!m_sourceUrl.isEmpty()) {
            static const QRegularExpression s_regex(R"(data\/([^\/]*)\/versions)");
            packId = s_regex.match(m_sourceUrl.toString()).captured(1);
        }

        // FIXME: Find a way to get the ID in directly imported ZIPs
        instCreationTask = makeShared<ModrinthCreationTask>(m_stagingPath, m_trustedSource, m_globalSettings, m_parent, packId);
    }

    instCreationTask->setName(modifiedName());
    instCreationTask->setOriginalName(originalName(), version());
    // if the icon was specified by user, use that. otherwise pull icon from the pack
    if (m_instIcon == "default") {
        if (const QString key = takeIcon(m_stagingPath, SafeNames::plain(QString("Modrinth_%1_Icon").arg(name()))); !key.isEmpty()) {
            m_instIcon = key;
        }
    }
    instCreationTask->setIcon(m_instIcon);
    instCreationTask->setGroup(m_instGroup);
    instCreationTask->setConfirmUpdate(shouldConfirmUpdate());

    auto weak = instCreationTask.toWeakRef();
    connect(instCreationTask.get(), &Task::succeeded, this, [this, weak] {
        if (auto sp = weak.lock()) {
            takeOverrideFrom(*sp);
        }
        emitSucceeded();
    });
    connect(instCreationTask.get(), &Task::failed, this, &InstanceImportTask::emitFailed);
    connect(instCreationTask.get(), &Task::progress, this, &InstanceImportTask::setProgress);
    connect(instCreationTask.get(), &Task::stepProgress, this, &InstanceImportTask::propagateStepProgress);
    connect(instCreationTask.get(), &Task::status, this, &InstanceImportTask::setStatus);
    connect(instCreationTask.get(), &Task::details, this, &InstanceImportTask::setDetails);

    connect(instCreationTask.get(), &Task::aborted, this, &InstanceImportTask::emitAborted);
    connect(instCreationTask.get(), &Task::abortStatusChanged, this, &Task::setAbortable);
    connect(instCreationTask.get(), &Task::abortButtonTextChanged, this, &Task::setAbortButtonText);

    connect(instCreationTask.get(), &Task::warningLogged, this, [this](const QString& line) { m_Warnings.append(line); });

    m_task.reset(instCreationTask);
    setAbortable(true);
    m_task->start();
}
