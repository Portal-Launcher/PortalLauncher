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

#include "ModrinthPackExportTask.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QMessageBox>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>
#include "Json.h"
#include "MMCZip.h"
#include "archive/ExportToZipTask.h"
#include "minecraft/InstanceReady.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/ModFolderModel.h"
#include "modplatform/ModIndex.h"
#include "modplatform/helpers/HashUtils.h"
#include "tasks/Task.h"

const QStringList ModrinthPackExportTask::PREFIXES({ "mods/", "coremods/", "resourcepacks/", "texturepacks/", "shaderpacks/" });
const QStringList ModrinthPackExportTask::FILE_EXTENSIONS({ "jar", "litemod", "zip" });

ModrinthPackExportTask::ModrinthPackExportTask(const QString& name,
                                               const QString& version,
                                               const QString& summary,
                                               bool optionalFiles,
                                               MinecraftInstance* instance,
                                               const QString& output,
                                               MMCZip::FilterFileFunction filter)
    : name(name)
    , version(version)
    , summary(summary)
    , optionalFiles(optionalFiles)
    , instance(instance)
    , gameRoot(instance->gameRoot())
    , output(output)
    , filter(std::move(filter))
{}

void ModrinthPackExportTask::executeTask()
{
    if (const QString held = InstanceReady::unsettled(instance); !held.isEmpty()) {
        emitFailed(held);
        return;
    }
    m_reading = std::make_unique<FolderSwap::Reading>(instance->instanceRoot());
    connect(this, &Task::finished, this, [this] { m_reading.reset(); });
    setStatus(tr("Searching for files..."));
    setProgress(0, 0);
    // The index's game version and loader come from the component list, which nothing may have read yet.
    if (QString error; !instance->loadedPackProfile(&error)) {
        emitFailed(tr("The instance's components could not be read: %1").arg(error));
        return;
    }
    // An instance that was never started has no game folder yet; it is a pack with nothing in it.
    QDir().mkpath(instance->gameRoot());
    collectFiles();
}

bool ModrinthPackExportTask::abort()
{
    if (task) {
        task->abort();
        return true;
    }
    return false;
}

void ModrinthPackExportTask::collectFiles()
{
    setAbortable(false);
    QCoreApplication::processEvents();

    files.clear();
    bool found = true;
    for (const QString& folder : std::as_const(m_folders)) {
        if (gameRoot.exists(folder))
            found = found && MMCZip::collectFileListRecursively(instance->gameRoot(), gameRoot.filePath(folder), &files, filter);
    }
    if (m_folders.isEmpty())
        found = MMCZip::collectFileListRecursively(instance->gameRoot(), nullptr, &files, filter);
    if (!found) {
        emitFailed(tr("Could not search for files"));
        return;
    }

    pendingHashes.clear();
    resolvedFiles.clear();

    instance->loaderModList()->update();
    connect(instance->loaderModList(), &ModFolderModel::updateFinished, this, &ModrinthPackExportTask::collectHashes);
}

void ModrinthPackExportTask::collectHashes()
{
    setStatus(tr("Finding file hashes..."));
    // What the launcher already knows about each mod is read here. The files themselves are read and summed on a
    // worker, a piece at a time: a pack is easily a gigabyte, and none of that belongs on the thread the window draws on.
    struct Known {
        QString url;
        ModPlatform::SideType side;
    };
    const auto keyOf = [](const QFileInfo& file) {
#ifdef Q_OS_WIN
        return file.absoluteFilePath().toLower();
#else
        return file.absoluteFilePath();
#endif
    };
    QHash<QString, Known> known;
    for (const Mod* mod : instance->loaderModList()->allMods()) {
        if (mod->metadata() == nullptr)
            continue;
        const QUrl& url = mod->metadata()->url;
        // ensure the url is permitted on modrinth.com
        if (!url.isEmpty() && BuildConfig.MODRINTH_MRPACK_HOSTS.contains(url.host()))
            known.insert(keyOf(mod->fileinfo()), { QString::fromUtf8(url.toEncoded()), mod->metadata()->side });
    }
    struct Wanted {
        QString path;
        QString relative;
        bool known;
    };
    struct Summed {
        QString sha1, sha512;
        qint64 size = -1;
        Runtime::Side side = Runtime::Side::Unknown;
    };
    QList<Wanted> wanted;
    for (const QFileInfo& file : files) {
        const QString relative = gameRoot.relativeFilePath(file.absoluteFilePath());
        // require sensible file types
        if (!std::ranges::any_of(PREFIXES, [&relative](const QString& prefix) { return relative.startsWith(prefix); })) {
            continue;
        }
        if (!std::ranges::any_of(FILE_EXTENSIONS, [&relative](const QString& extension) {
                return relative.endsWith('.' + extension) || relative.endsWith('.' + extension + ".disabled");
            })) {
            continue;
        }
        wanted.append({ file.absoluteFilePath(), relative, known.contains(keyOf(file)) });
    }

    auto* summing = new QFutureWatcher<QList<Summed>>(this);
    connect(summing, &QFutureWatcher<QList<Summed>>::finished, this, [this, summing, wanted, known, keyOf] {
        summing->deleteLater();
        const QList<Summed> sums = summing->result();
        for (qsizetype i = 0; i < wanted.size() && i < sums.size(); i++) {
            const Summed& sum = sums.at(i);
            // could not be opened or read: left for the archive to carry, as before
            if (sum.size < 0)
                continue;
            const QString& relative = wanted.at(i).relative;
            if (const auto at = known.constFind(keyOf(QFileInfo(wanted.at(i).path))); at != known.constEnd()) {
                // resolved from what the launcher already knows; no need to ask
                resolvedFiles[relative] = ResolvedFile{ sum.sha1, sum.sha512, at->url, sum.size, at->side };
                m_sides.insert(relative, sum.side);
                continue;
            }
            m_sides.insert(relative, sum.side);
            pendingHashes[relative] = sum.sha512;
        }
        setAbortable(true);
        makeApiRequest();
    });
    const QString loader = Runtime::loaderId(RuntimeLaunch::loaderOf(instance));
    summing->setFuture(QtConcurrent::run([wanted, loader] {
        QList<Summed> out;
        out.reserve(wanted.size());
        QByteArray piece(1024 * 1024, Qt::Uninitialized);
        for (const Wanted& one : wanted) {
            Summed sum;
            QFile file(one.path);
            if (!file.open(QFile::ReadOnly)) {
                qWarning() << "Could not open" << one.path << "for hashing:" << file.errorString();
                out.append(sum);
                continue;
            }
            QCryptographicHash sha512(QCryptographicHash::Sha512);
            QCryptographicHash sha1(QCryptographicHash::Sha1);
            qint64 size = 0;
            qint64 got = 0;
            while ((got = file.read(piece.data(), piece.size())) > 0) {
                const QByteArrayView view(piece.constData(), got);
                sha512.addData(view);
                if (one.known)
                    sha1.addData(view);
                size += got;
            }
            if (got < 0 || file.error() != QFileDevice::NoError) {
                qWarning() << "Could not read" << one.path << "error:" << file.errorString();
                out.append(sum);
                continue;
            }
            sum.sha512 = QString::fromLatin1(sha512.result().toHex());
            if (one.known)
                sum.sha1 = QString::fromLatin1(sha1.result().toHex());
            sum.size = size;
            out.append(sum);
        }
        return out;
    }));
}

void ModrinthPackExportTask::makeApiRequest()
{
    if (pendingHashes.isEmpty()) {
        buildZip();
    } else {
        setStatus(tr("Finding versions for hashes..."));
        auto [versionsTask, response] = ModrinthAPI::currentVersions(pendingHashes.values(), "sha512");
        task = versionsTask;
        connect(task.get(), &Task::succeeded, this, [this, response]() { parseApiResponse(response); });
        connect(task.get(), &Task::failed, this, &ModrinthPackExportTask::emitFailed);
        connect(task.get(), &Task::aborted, this, &ModrinthPackExportTask::emitAborted);
        task->start();
    }
}

void ModrinthPackExportTask::parseApiResponse(QByteArray* response)
{
    task = nullptr;

    auto doc = Json::requireDocument(*response);
    if (!doc) {
        emitFailed(tr("Failed to parse versions response: %1").arg(doc.error()));
        return;
    }
    QMapIterator<QString, QString> iterator(pendingHashes);
    while (iterator.hasNext()) {
        iterator.next();

        const QJsonObject obj = doc.value()[iterator.value()].toObject();
        if (obj.isEmpty()) {
            continue;
        }

        const QJsonArray filesArray = obj["files"].toArray();
        if (auto fileIter = std::ranges::find_if(
                filesArray, [&iterator](const QJsonValue& file) { return file["hashes"]["sha512"] == iterator.value(); });
            fileIter != filesArray.end()) {
            // map the file to the url
            resolvedFiles[iterator.key()] = ResolvedFile{ .sha1 = fileIter->toObject()["hashes"].toObject()["sha1"].toString(),
                                                          .sha512 = iterator.value(),
                                                          .url = fileIter->toObject()["url"].toString(),
                                                          .size = fileIter->toObject()["size"].toInt() };
        }
    }
    pendingHashes.clear();
    buildZip();
}

void ModrinthPackExportTask::buildZip()
{
    if (m_indexOnly) {
        m_index = generateIndex();
        m_leftOut.clear();
        for (const QFileInfo& file : std::as_const(files)) {
            if (!file.isDir() && !resolvedFiles.contains(gameRoot.relativeFilePath(file.absoluteFilePath())))
                m_leftOut.append(file.fileName());
        }
        emitSucceeded();
        return;
    }
    setStatus(tr("Adding files..."));

    auto zipTask = makeShared<MMCZip::ExportToZipTask>(output, gameRoot, files, "overrides/", true);
    zipTask->addExtraFile("modrinth.index.json", generateIndex());
    for (auto it = m_instead.cbegin(); it != m_instead.cend(); ++it)
        zipTask->addExtraFile("overrides/" + it.key(), it.value());

    zipTask->setExcludeFiles(resolvedFiles.keys());

    auto progressStep = std::make_shared<TaskStepProgress>();
    connect(zipTask.get(), &Task::finished, this, [this, progressStep] {
        progressStep->state = TaskStepState::Succeeded;
        stepProgress(*progressStep);
    });

    connect(zipTask.get(), &Task::succeeded, this, &ModrinthPackExportTask::emitSucceeded);
    connect(zipTask.get(), &Task::aborted, this, &ModrinthPackExportTask::emitAborted);
    connect(zipTask.get(), &Task::failed, this, [this, progressStep](QString reason) {
        progressStep->state = TaskStepState::Failed;
        stepProgress(*progressStep);
        emitFailed(std::move(reason));
    });
    connect(zipTask.get(), &Task::stepProgress, this, &ModrinthPackExportTask::propagateStepProgress);

    connect(zipTask.get(), &Task::progress, this, [this, progressStep](qint64 current, qint64 total) {
        progressStep->update(current, total);
        stepProgress(*progressStep);
    });
    connect(zipTask.get(), &Task::status, this, [this, progressStep](QString status) {
        progressStep->status = std::move(status);
        stepProgress(*progressStep);
    });
    task.reset(zipTask);
    zipTask->start();
}

QByteArray ModrinthPackExportTask::generateIndex()
{
    QJsonObject out;
    out["formatVersion"] = 1;
    out["game"] = "minecraft";
    out["name"] = name;
    out["versionId"] = version;
    if (!summary.isEmpty()) {
        out["summary"] = summary;
    }

    if (instance) {
        auto* profile = instance->getPackProfile();
        // collect all supported components
        const ComponentPtr minecraft = profile->getComponent("net.minecraft");

        // convert all available components to mrpack dependencies
        QJsonObject dependencies;
        if (minecraft != nullptr) {
            dependencies["minecraft"] = minecraft->m_version;
        }

        const auto modLoaders = profile->getModLoaders();
        for (const auto loader : ModLoaderType::all()) {
            if (!modLoaders.contains(loader)) {
                continue;
            }

            QString id;
            switch (loader.value()) {
                case ModLoaderType::Quilt:
                    id = "quilt-loader";
                    break;
                case ModLoaderType::Fabric:
                    id = "fabric-loader";
                    break;
                case ModLoaderType::Forge:
                    id = "forge";
                    break;
                case ModLoaderType::NeoForge:
                    id = "neoforge";
                    break;
                default:
                    logWarning(tr("Modrinth packs do not support %1").arg(loader.displayName()));
                    continue;
            }

            const auto loaderVersion = profile->getComponentVersion(loader.componentId().value());
            dependencies[id] = loaderVersion;
        }

        out["dependencies"] = dependencies;
    }

    QJsonArray filesOut;
    for (auto iterator = resolvedFiles.constBegin(); iterator != resolvedFiles.constEnd(); iterator++) {
        QJsonObject fileOut;

        QString path = iterator.key();
        const ResolvedFile& value = iterator.value();

        QJsonObject env;

        // detect disabled mod
        const QFileInfo pathInfo(path);
        if (optionalFiles && pathInfo.suffix() == "disabled") {
            // rename it
            path = pathInfo.dir().filePath(pathInfo.completeBaseName());
            env["client"] = "optional";
            env["server"] = "optional";
        } else {
            env["client"] = "required";
            env["server"] = "required";
        }

        // a server side mod does not imply that the mod does not work on the client
        // however, if a mrpack mod is marked as server-only it will not install on the client
        // what the mod says itself goes before what its page says
        if (ModSides::settle(m_sides.value(iterator.key()), iterator->side) == Runtime::Side::Players) {
            env["server"] = "unsupported";
        }

        fileOut["env"] = env;

        fileOut["path"] = path;
        fileOut["downloads"] = QJsonArray{ iterator->url };

        QJsonObject hashes;
        hashes["sha1"] = value.sha1;
        hashes["sha512"] = value.sha512;
        fileOut["hashes"] = hashes;

        fileOut["fileSize"] = value.size;
        filesOut << fileOut;
    }
    out["files"] = filesOut;

    return QJsonDocument(out).toJson(QJsonDocument::Compact);
}
