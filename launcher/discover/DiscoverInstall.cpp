// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverInstall.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "Application.h"
#include "FileSystem.h"
#include "minecraft/mod/MetadataHandler.h"
#include "modplatform/helpers/HashUtils.h"
#include "net/ApiRequest.h"
#include "net/ChecksumValidator.h"
#include "net/ContentCache.h"

#ifdef Q_OS_WIN32
#include <windows.h>
#endif

namespace Discovery {

namespace {

QString say(const char* text)
{
    return QCoreApplication::translate("Discover", text);
}

bool hasHash(const ModPlatform::IndexedVersion& version)
{
    return !version.hashType.isEmpty() && !version.hash.isEmpty();
}

void addValidator(Net::Request* action, const ModPlatform::IndexedVersion& version)
{
    if (!hasHash(version))
        return;
    switch (Hashing::algorithmFromString(version.hashType)) {
        case Hashing::Algorithm::Md5:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Md5, version.hash));
            break;
        case Hashing::Algorithm::Sha1:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, version.hash));
            break;
        case Hashing::Algorithm::Sha256:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha256, version.hash));
            break;
        case Hashing::Algorithm::Sha512:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha512, version.hash));
            break;
        default:
            break;
    }
}

}  // namespace

QString downloadProblem(const QString& title, int status, const QString& raw)
{
    if (status == 403 || status == 404)
        return say(QT_TRANSLATE_NOOP("Discover", "%1 is not available for download from here (error %2).")).arg(title).arg(status);
    if (status == 429)
        return say(QT_TRANSLATE_NOOP("Discover", "The download of %1 was refused because of too many requests. Try again in a minute.")).arg(title);
    if (status >= 500)
        return say(QT_TRANSLATE_NOOP("Discover", "The server holding %1 had an error (%2). It usually clears up within minutes.")).arg(title).arg(status);
    if (raw.contains(QLatin1String("checksum"), Qt::CaseInsensitive) || raw.contains(QLatin1String("hash"), Qt::CaseInsensitive))
        return say(QT_TRANSLATE_NOOP("Discover", "The download of %1 did not match its checksum, so it was thrown away.")).arg(title);
    if (status == 0)
        return say(QT_TRANSLATE_NOOP("Discover", "%1 could not be downloaded. Check your connection.")).arg(title);
    return say(QT_TRANSLATE_NOOP("Discover", "%1 could not be downloaded (error %2).")).arg(title).arg(status);
}

QString freeInstanceName(const QString& wanted, const QStringList& taken)
{
    auto used = [&taken](const QString& name) { return taken.contains(name, Qt::CaseInsensitive); };
    if (!used(wanted))
        return wanted;
    for (int n = 2;; n++) {
        const QString next = QStringLiteral("%1 (%2)").arg(wanted).arg(n);
        if (!used(next))
            return next;
    }
}

QString updatedInstanceName(const QString& name, const QString& oldVersion, const QString& newVersion)
{
    // QString::replace with an empty needle puts the new text between every letter.
    if (oldVersion.isEmpty() || newVersion.isEmpty() || !name.contains(oldVersion))
        return name;
    return QString(name).replace(oldVersion, newVersion);
}

FilesTask::FilesTask(QList<InstallStep> steps, const QString& gameVersion, const QString& loader)
    : m_steps(std::move(steps)), m_gameVersion(gameVersion), m_loader(loader)
{}

bool FilesTask::abort()
{
    if (m_job)
        m_job->abort();
    emitAborted();
    return true;
}

void FilesTask::executeTask()
{
    setStatus(tr("Downloading"));
    m_job.reset(new NetJob(QStringLiteral("Discover files"), APPLICATION->network()));
    // The page reports a failure itself; the older retry window must not open.
    m_job->setAskRetry(false);

    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!FS::ensureFolderPathExists(step.folder)) {
            emitFailed(tr("The folder %1 could not be created.").arg(step.folder));
            return;
        }
        const QString path = QDir(step.folder).filePath(step.version.fileName);
        m_pooled.append(false);
        // Another instance may already hold this exact file.
        if (hasHash(step.version)) {
            const QString cached = ContentCache::find(step.version.hashType, step.version.hash);
            if (!cached.isEmpty() && ContentCache::deploy(cached, path, step.version.hashType, step.version.hash)) {
                m_pooled[i] = true;
                continue;
            }
        }
        Net::ModrinthDownloadMeta meta{ .reason = step.dependency ? QStringLiteral("dependency") : QStringLiteral("standalone"),
                                        .gameVersion = m_gameVersion,
                                        .loader = m_loader,
                                        .dependentOn = step.dependentOn };
        auto action = Net::ApiRequest::makeFile(step.version.downloadUrl, path, Net::Request::Option::NoOptions, meta);
        addValidator(action.get(), step.version);
        m_stepOf.insert(action.get(), i);
        m_job->addNetAction(action);
    }

    connect(m_job.get(), &NetJob::progress, this, [this](qint64 current, qint64 total) { setProgress(current, total); });
    connect(m_job.get(), &NetJob::succeeded, this, &FilesTask::finishFiles);
    connect(m_job.get(), &NetJob::failed, this, [this](const QString& reason) {
        for (Net::Request* request : m_job->getFailedActions()) {
            Failure failure;
            failure.step = m_stepOf.value(request, -1);
            failure.status = request ? request->replyStatusCode() : 0;
            m_failures.append(failure);
        }
        const int first = m_failures.isEmpty() ? -1 : m_failures.constFirst().step;
        const QString title = first >= 0 ? m_steps.at(first).title : tr("A file");
        emitFailed(downloadProblem(title, m_failures.isEmpty() ? 0 : m_failures.constFirst().status, reason));
    });

    if (m_job->size() == 0) {
        finishFiles();
        return;
    }
    m_job->start();
}

void FilesTask::finishFiles()
{
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!m_pooled.value(i) && hasHash(step.version))
            ContentCache::store(step.version.hashType, step.version.hash, QDir(step.folder).filePath(step.version.fileName));
        writeIndexEntry(step);
    }
    emitSucceeded();
}

void writeIndexEntry(const InstallStep& step)
{
    const QDir indexDir(step.indexDir);
    if (!FS::ensureFolderPathExists(indexDir.path()))
        return;
#ifdef Q_OS_WIN32
    if (indexDir.dirName().startsWith(QLatin1Char('.'))) {
        const std::wstring wide = indexDir.path().toStdWString();
        SetFileAttributesW(wide.c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED);
    }
#endif
    ModPlatform::IndexedPack pack = step.pack;
    ModPlatform::IndexedVersion version = step.version;
    const Metadata::ModStruct old = Metadata::get(indexDir, pack.addonId);
    if (pack.slug.isEmpty())
        pack.slug = old.isValid() ? old.slug : pack.addonId.toString();
    Metadata::ModStruct previous = old;
    if (!previous.isValid() && !step.previousFile.isEmpty())
        previous = Metadata::forFile(indexDir, step.previousFile);
    Metadata::ModStruct created = Metadata::create(indexDir, pack, version);
    created.packOrigin = previous.packOrigin.isEmpty() ? step.packOrigin : previous.packOrigin;
    created.userUpdated = step.userUpdated || previous.userUpdated || (previous.isValid() && previous.fileId != version.fileId);
    if (!created.isValid())
        return;
    Metadata::update(indexDir, created);
    const auto saved = Metadata::get(indexDir, created.slug);
    if (!saved.isValid() || saved.fileId != created.fileId || saved.filename != created.filename)
        return;
    if (previous.isValid() || !step.previousFile.isEmpty()) {
        const QString before = previous.isValid() ? previous.filename : step.previousFile;
        const QDir folder(step.folder);
        const bool disabled = QFileInfo::exists(folder.filePath(before + QStringLiteral(".disabled"))) && !QFileInfo::exists(folder.filePath(before));
        if (before != version.fileName) {
            QFile::remove(folder.filePath(before));
            QFile::remove(folder.filePath(before + QStringLiteral(".disabled")));
        }
        if (disabled)
            QFile::rename(folder.filePath(version.fileName), folder.filePath(version.fileName + QStringLiteral(".disabled")));
        if (previous.isValid() && previous.slug != pack.slug && previous.slug != pack.slug + QLatin1String(".pw.toml")) {
            Metadata::remove(indexDir, previous.slug);
        }
    }
}

}  // namespace Discovery
