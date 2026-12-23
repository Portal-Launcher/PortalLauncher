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
#include "java/download/ManifestDownloadTask.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include "Application.h"
#include "FileSystem.h"
#include "Json.h"
#include "java/JavaCare.h"
#include "java/download/PlaceJava.h"
#include "minecraft/update/FileCheckTask.h"
#include "net/ChecksumValidator.h"
#include "net/NetJob.h"
#include "net/ResumableSink.h"
#include "SafeNames.h"

namespace {
// Smaller files are quicker to get again than to ask for the rest of.
constexpr qint64 ResumeFrom = 4 * 1024 * 1024;
}  // namespace

namespace Java {
ManifestDownloadTask::ManifestDownloadTask(QUrl url, QString final_path, QString checksumType, QString checksumHash)
    : m_url(url), m_final_path(final_path), m_checksum_type(checksumType), m_checksum_hash(checksumHash)
{}

void ManifestDownloadTask::executeTask()
{
    setStatus(tr("Downloading Java"));
    auto download = makeShared<NetJob>(QString("JRE::DownloadJava"), APPLICATION->network());

    auto [action, files] = Net::Request::makeByteArray(m_url);
    if (!m_checksum_hash.isEmpty() && !m_checksum_type.isEmpty()) {
        auto hashType = QCryptographicHash::Algorithm::Sha1;
        if (m_checksum_type == "sha256") {
            hashType = QCryptographicHash::Algorithm::Sha256;
        }
        action->addValidator(new Net::ChecksumValidator(hashType, QByteArray::fromHex(m_checksum_hash.toUtf8())));
    }
    download->addNetAction(action);

    connect(download.get(), &Task::failed, this, &ManifestDownloadTask::emitFailed);
    connect(download.get(), &Task::aborted, this, &ManifestDownloadTask::emitAborted);
    connect(download.get(), &Task::progress, this, &ManifestDownloadTask::setProgress);
    connect(download.get(), &Task::stepProgress, this, &ManifestDownloadTask::propagateStepProgress);
    connect(download.get(), &Task::status, this, &ManifestDownloadTask::setStatus);
    connect(download.get(), &Task::details, this, &ManifestDownloadTask::setDetails);

    connect(download.get(), &Task::succeeded, this, [files, this] {
        auto doc = Json::requireDocument(*files, "Java manifest");
        if (!doc) {
            qWarning() << "Error while parsing JSON response:" << doc.error();
            qWarning() << *files;
            emitFailed(doc.error());
            return;
        }
        downloadJava(doc.value());
    });
    m_task = download;
    m_task->start();
}

QString ManifestDownloadTask::strayEntry(const QJsonObject& files)
{
    for (auto it = files.begin(); it != files.end(); ++it) {
        if (!SafeNames::isPlainPath(it.key()))
            return it.key();
        const QJsonObject entry = it.value().toObject();
        if (entry["type"].toString() != QLatin1String("link"))
            continue;
        // Read from the folder the link is in, as the system does.
        const QString target = entry["target"].toString();
        if (!target.isEmpty() &&
            (QDir::isAbsolutePath(target) || !SafeNames::isPlainPath(QDir::cleanPath(QFileInfo(it.key()).path() + QLatin1Char('/') + target))))
            return it.key();
    }
    return {};
}

void ManifestDownloadTask::downloadJava(const QJsonDocument& doc)
{
    if (const QString stray = strayEntry(doc.object()["files"].toObject()); !stray.isEmpty()) {
        qWarning() << "The Java file list has an entry outside its folder:" << stray;
        emitFailed(tr("The list of files for this Java is damaged, so nothing was installed. Try again later, or pick another Java in the settings."));
        return;
    }
    // valid json doc, begin making jre spot
    m_staging = JavaCare::stagingFor(m_final_path);
    m_files.clear();
    m_rounds = 0;
    FS::ensureFolderPathExists(m_staging);
    auto list = doc.object()["files"].toObject();
    for (const auto& paths : list.keys()) {
        auto file = FS::PathCombine(m_staging, paths);

        const QJsonObject& meta = list[paths].toObject();
        auto type = meta["type"].toString();
        if (type == "directory") {
            FS::ensureFolderPathExists(file);
        } else if (type == "link") {
            // this is *nix only !
            auto path = meta["target"].toString();
            if (!path.isEmpty()) {
                QFile::link(path, file);
            }
        } else if (type == "file") {
            // TODO download compressed version if it exists ?
            auto raw = meta["downloads"].toObject()["raw"].toObject();
            auto url = raw["url"].toString();
            if (!url.isEmpty() && QUrl(url).isValid()) {
                File one;
                one.url = url;
                one.isExec = meta["executable"].toBool();
                one.wanted.path = file;
                one.wanted.name = paths;
                one.wanted.sha1 = raw["sha1"].toString();
                one.wanted.size = raw["size"].toInteger(-1);
                m_files.append(one);
            }
        }
    }
    QList<GameFiles::Wanted> all;
    for (const File& file : std::as_const(m_files))
        all.append(file.wanted);
    check(all, true);
}

void ManifestDownloadTask::check(const QList<GameFiles::Wanted>& files, bool tidy)
{
    auto check = makeShared<FileCheckTask>([files, tidy, staging = m_staging](const GameFiles::Step& step) {
        if (tidy) {
            // What an older build left when it was cut off must not end up in this one.
            QSet<QString> known;
            for (const GameFiles::Wanted& file : files) {
                known.insert(QFileInfo(file.path).absoluteFilePath());
                known.insert(QFileInfo(Net::ResumableSink::partOf(file.path)).absoluteFilePath());
            }
            QDirIterator it(staging, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = QFileInfo(it.next()).absoluteFilePath();
                if (!known.contains(path))
                    QFile::remove(path);
            }
        }
        const auto findings = GameFiles::check(files, GameFiles::Depth::Full, step);
        GameFiles::removeDamaged(findings, staging);
        return findings;
    });
    auto* task = check.get();
    connect(task, &Task::aborted, this, &ManifestDownloadTask::emitAborted);
    connect(task, &Task::succeeded, this, [this, task] { fetch(task->findings()); });
    m_task = check;
    m_task->start();
}

void ManifestDownloadTask::fetch(const QList<GameFiles::Finding>& findings)
{
    if (findings.isEmpty()) {
        place();
        return;
    }
    if (++m_rounds > 2) {
        emitFailed(tr("What arrived is not the Java that was published. Try again later."));
        return;
    }
    QHash<QString, QString> urls;
    for (const File& file : std::as_const(m_files))
        urls.insert(file.wanted.path, file.url);

    auto elementDownload = makeShared<NetJob>("JRE::FileDownload", APPLICATION->network());
    // The few big files hold most of the bytes: those go on where they stopped, and are read back when they are whole.
    QList<GameFiles::Wanted> resumed;
    for (const GameFiles::Finding& finding : findings) {
        const GameFiles::Wanted& file = finding.file;
        const QUrl url(urls.value(file.path));
        if (file.size >= ResumeFrom && !file.sha1.isEmpty()) {
            auto dl = Net::Request::makeCustomRequest({ .url = url, .name = QString("FILE:") + url.toString() });
            dl->setSink(std::make_unique<Net::ResumableSink>(file.path));
            elementDownload->addNetAction(dl);
            resumed.append(file);
            continue;
        }
        auto dl = Net::Request::makeFile(url, file.path);
        if (!file.sha1.isEmpty()) {
            dl->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, file.sha1));
        }
        elementDownload->addNetAction(dl);
    }

    connect(elementDownload.get(), &Task::failed, this, &ManifestDownloadTask::emitFailed);
    connect(elementDownload.get(), &Task::aborted, this, &ManifestDownloadTask::emitAborted);
    connect(elementDownload.get(), &Task::progress, this, &ManifestDownloadTask::setProgress);
    connect(elementDownload.get(), &Task::stepProgress, this, &ManifestDownloadTask::propagateStepProgress);
    connect(elementDownload.get(), &Task::status, this, &ManifestDownloadTask::setStatus);
    connect(elementDownload.get(), &Task::details, this, &ManifestDownloadTask::setDetails);

    connect(elementDownload.get(), &Task::succeeded, this, [this, resumed] {
        if (resumed.isEmpty())
            place();
        else
            check(resumed, false);
    });
    m_task = elementDownload;
    m_task->start();
}

void ManifestDownloadTask::place()
{
    for (const File& file : std::as_const(m_files)) {
        if (file.isExec)
            QFile(file.wanted.path).setPermissions(QFile(file.wanted.path).permissions() | QFileDevice::Permissions(0x1111));
    }
    placeJava(this, m_staging, m_final_path, [this](const QString& error) {
        if (!isRunning())
            return;
        if (error.isEmpty())
            emitSucceeded();
        else
            emitFailed(error);
    });
}

bool ManifestDownloadTask::abort()
{
    // The step under way says when it has stopped. Between two steps there is nothing to wait for.
    if (m_task && m_task->isRunning())
        return m_task->abort();
    if (isRunning())
        emitAborted();
    return true;
}
}  // namespace Java
