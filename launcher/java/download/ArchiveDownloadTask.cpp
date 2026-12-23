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
#include "java/download/ArchiveDownloadTask.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QtConcurrent>
#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "Application.h"
#include "FileSystem.h"
#include "archive/ArchiveReader.h"
#include "archive/ExtractZipTask.h"
#include "java/JavaCare.h"
#include "java/download/PlaceJava.h"
#include "minecraft/update/FileCheckTask.h"
#include "net/HttpMetaCache.h"
#include "net/NetJob.h"
#include "net/ResumableSink.h"
#include "tasks/Task.h"

namespace Java {
namespace {

constexpr qint64 kReadAtOnce = 1024 * 1024;

// The kind of sum a publisher gave, when it is one this can hold a file against, with the length its hex has.
std::optional<std::pair<QCryptographicHash::Algorithm, qsizetype>> sumKind(const QString& type)
{
    const QString kind = type.trimmed().toLower();
    if (kind == QLatin1String("sha256") || kind == QLatin1String("sha-256"))
        return std::pair{ QCryptographicHash::Sha256, qsizetype(64) };
    if (kind == QLatin1String("sha1") || kind == QLatin1String("sha-1"))
        return std::pair{ QCryptographicHash::Sha1, qsizetype(40) };
    return std::nullopt;
}

bool isHex(const QString& text)
{
    return std::all_of(text.cbegin(), text.cend(), [](QChar letter) {
        const char16_t code = letter.unicode();
        return (code >= u'0' && code <= u'9') || (code >= u'a' && code <= u'f') || (code >= u'A' && code <= u'F');
    });
}

// Unlike the check of a game's files, which lets a file another program holds be, a Java that cannot be read
// is not a Java that was checked. Missing: it could not be read. Damaged: it is not what was published.
QList<GameFiles::Finding> checkArchive(const GameFiles::Wanted& wanted, QCryptographicHash::Algorithm algorithm, const QString& expected,
                                       const GameFiles::Step& step)
{
    const QList<GameFiles::Finding> unread{ { wanted, GameFiles::Trouble::Missing } };
    const QList<GameFiles::Finding> wrong{ { wanted, GameFiles::Trouble::Damaged } };
    QFile file(wanted.path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Could not read" << wanted.path << "to check it:" << file.errorString();
        return unread;
    }
    const qint64 total = file.size();
    if (total <= 0)
        return wrong;
    QCryptographicHash hash(algorithm);
    QByteArray buffer(kReadAtOnce, Qt::Uninitialized);
    qint64 done = 0;
    while (true) {
        // stopped: the task says so itself, and nothing found here is used
        if (step && !step(done, total))
            return unread;
        const qint64 got = file.read(buffer.data(), buffer.size());
        if (got < 0)
            return unread;
        if (got == 0)
            break;
        hash.addData(QByteArrayView(buffer.constData(), got));
        done += got;
    }
    if (step)
        step(total, total);
    return QString::fromLatin1(hash.result().toHex()).compare(expected, Qt::CaseInsensitive) == 0 ? QList<GameFiles::Finding>() : wrong;
}

}  // namespace

ArchiveDownloadTask::ArchiveDownloadTask(QUrl url, QString final_path, QString checksumType, QString checksumHash)
    : m_url(url), m_final_path(final_path), m_checksum_type(checksumType), m_checksum_hash(checksumHash)
{}

void ArchiveDownloadTask::executeTask()
{
    setStatus(tr("Downloading Java"));
    m_downloads = 0;
    m_archive = FS::PathCombine(APPLICATION->metacache()->getBasePath("java"), FS::RemoveInvalidFilenameChars(m_url.fileName()));

    // A Java runs with everything the person may do, so one that cannot be proven to be the published one is not
    // installed: not without a sum, not with a sum of a kind nobody can check, and not over a connection anybody
    // on the way could change.
    if (m_url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) {
        emitFailed(tr("This Java build would come over a connection that is not private, so it was not installed. Pick another "
                      "build, or try again after the list of Java builds has been refreshed."));
        return;
    }
    const auto kind = sumKind(m_checksum_type);
    const QString expected = m_checksum_hash.trimmed();
    if (expected.isEmpty() || !kind || expected.size() != kind->second || !isHex(expected)) {
        qWarning() << "Java build" << m_url.toString() << "has no checksum that can be checked:" << m_checksum_type << m_checksum_hash.size();
        emitFailed(tr("This Java build is listed without a checksum Portal can check, so there would be no telling whether it "
                      "arrived whole and unchanged. It was not installed. Pick another build, or try again later."));
        return;
    }
    if (QFileInfo::exists(m_archive))
        verify();
    else
        download();
}

void ArchiveDownloadTask::download()
{
    m_downloads++;
    auto download = makeShared<NetJob>(QString("JRE::DownloadJava"), APPLICATION->network());
    auto action = Net::Request::makeCustomRequest({ .url = m_url, .name = QString("FILE:") + m_url.toString() });
    action->setSink(std::make_unique<Net::ResumableSink>(m_archive));
    download->addNetAction(action);

    connect(download.get(), &Task::failed, this, &ArchiveDownloadTask::emitFailed);
    connect(download.get(), &Task::progress, this, &ArchiveDownloadTask::setProgress);
    connect(download.get(), &Task::stepProgress, this, &ArchiveDownloadTask::propagateStepProgress);
    connect(download.get(), &Task::status, this, &ArchiveDownloadTask::setStatus);
    connect(download.get(), &Task::details, this, &ArchiveDownloadTask::setDetails);
    connect(download.get(), &Task::aborted, this, &ArchiveDownloadTask::emitAborted);
    // Only ever checked before it is unpacked: executeTask lets nothing through without a sum.
    connect(download.get(), &Task::succeeded, this, &ArchiveDownloadTask::verify);
    m_task = download;
    m_task->start();
}

void ArchiveDownloadTask::verify()
{
    const auto kind = sumKind(m_checksum_type);
    if (!kind) {
        // executeTask stops before this; a sum of no known kind proves nothing either way
        emitFailed(tr("This Java build is listed without a checksum Portal can check, so it was not installed."));
        return;
    }
    GameFiles::Wanted wanted;
    wanted.path = m_archive;
    wanted.name = m_url.fileName();
    auto check = makeShared<FileCheckTask>([wanted, algorithm = kind->first, expected = m_checksum_hash.trimmed()](const GameFiles::Step& step) {
        return checkArchive(wanted, algorithm, expected, step);
    });
    auto* task = check.get();
    connect(task, &Task::aborted, this, &ArchiveDownloadTask::emitAborted);
    connect(task, &Task::failed, this, &ArchiveDownloadTask::emitFailed);
    connect(task, &Task::succeeded, this, [this, task] {
        if (task->findings().isEmpty()) {
            extractJava();
            return;
        }
        if (task->findings().first().trouble == GameFiles::Trouble::Missing) {
            emitFailed(tr("The downloaded Java could not be read to check it, so it was not installed. Another program, such as a "
                          "virus scanner, may be holding it: try again in a moment."));
            return;
        }
        // A part left from another version of the file shows up here too, so one fresh start is fair.
        qWarning() << "The Java in" << m_archive << "is not what was published, downloading it again";
        QFile::remove(m_archive);
        Net::ResumableSink::startOver(m_archive);
        if (m_downloads < 2)
            download();
        else
            emitFailed(tr("What arrived is not the Java that was published. Try again later."));
    });
    m_task = check;
    m_task->start();
}

void ArchiveDownloadTask::extractJava()
{
    setStatus(tr("Extracting Java"));

    // Listing a packed folder means reading through all of it.
    QPointer<ArchiveDownloadTask> self(this);
    (void)QtConcurrent::run([self, archive = m_archive, staging = JavaCare::stagingFor(m_final_path)] {
        MMCZip::ArchiveReader zip(archive);
        const auto result = zip.collectFiles();
        const QStringList files = zip.getFiles();
        FS::deletePath(staging);
        const QString error = !result           ? tr("Unable to open supplied zip file: %1").arg(result.error())
                              : files.isEmpty() ? tr("No files were found in the supplied zip file.")
                                                : QString();
        const QString folder = files.isEmpty() ? QString() : files.first().split('/', Qt::SkipEmptyParts).value(0);
        QMetaObject::invokeMethod(
            qApp,
            [self, error, folder] {
                if (!self || !self->isRunning())
                    return;
                if (error.isEmpty())
                    self->unpack(folder);
                else
                    self->emitFailed(error);
            },
            Qt::QueuedConnection);
    });
}

void ArchiveDownloadTask::unpack(const QString& subfolder)
{
    const QString staging = JavaCare::stagingFor(m_final_path);
    m_task = makeShared<MMCZip::ExtractZipTask>(m_archive, QDir(staging), subfolder, ArchiveRules::Source::Java);

    auto progressStep = std::make_shared<TaskStepProgress>();
    connect(m_task.get(), &Task::finished, this, [this, progressStep] {
        progressStep->state = TaskStepState::Succeeded;
        stepProgress(*progressStep);
    });

    connect(m_task.get(), &Task::succeeded, this, [this, staging] {
        placeJava(this, staging, m_final_path, [this](const QString& error) {
            if (!isRunning())
                return;
            if (!error.isEmpty()) {
                emitFailed(error);
                return;
            }
            // It is unpacked; the packed one would only take up room.
            QFile::remove(m_archive);
            emitSucceeded();
        });
    });
    connect(m_task.get(), &Task::aborted, this, &ArchiveDownloadTask::emitAborted);
    connect(m_task.get(), &Task::failed, this, [this, progressStep](QString reason) {
        progressStep->state = TaskStepState::Failed;
        stepProgress(*progressStep);
        emitFailed(reason);
    });
    connect(m_task.get(), &Task::stepProgress, this, &ArchiveDownloadTask::propagateStepProgress);

    connect(m_task.get(), &Task::progress, this, [this, progressStep](qint64 current, qint64 total) {
        progressStep->update(current, total);
        stepProgress(*progressStep);
    });
    connect(m_task.get(), &Task::status, this, [this, progressStep](QString status) {
        progressStep->status = status;
        stepProgress(*progressStep);
    });
    m_task->start();
}

bool ArchiveDownloadTask::abort()
{
    // The step under way says when it has stopped. Between two steps there is nothing to wait for.
    if (m_task && m_task->isRunning())
        return m_task->abort();
    if (isRunning())
        emitAborted();
    return true;
}
}  // namespace Java
