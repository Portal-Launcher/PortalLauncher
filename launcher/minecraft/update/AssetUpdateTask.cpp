#include "AssetUpdateTask.h"

#include <QFileInfo>
#include <QHash>
#include <QSet>

#include "BuildConfig.h"
#include "launch/LaunchStep.h"
#include "minecraft/AssetsUtils.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/update/FileCheckTask.h"
#include "minecraft/update/LibrariesTask.h"
#include "net/ChecksumValidator.h"
#include "store/StoreFiles.h"

#include "Application.h"

#include "net/ApiRequest.h"

AssetUpdateTask::AssetUpdateTask(MinecraftInstance* inst)
{
    m_inst = inst;
}

QString AssetUpdateTask::indexPath(const QString& id)
{
    return "assets/indexes/" + id + ".json";
}

QList<GameFiles::Wanted> AssetUpdateTask::wantedFiles(const AssetsIndex& index)
{
    QList<GameFiles::Wanted> out;
    out.reserve(index.objects.size());
    // Many names share one file.
    QSet<QString> seen;
    for (auto it = index.objects.cbegin(); it != index.objects.cend(); ++it) {
        if (seen.contains(it->hash))
            continue;
        seen.insert(it->hash);
        GameFiles::Wanted wanted;
        wanted.kind = GameFiles::Kind::Asset;
        wanted.name = it.key();
        wanted.path = it->getLocalPath();
        wanted.size = it->size;
        wanted.sha1 = it->hash;
        out.append(wanted);
    }
    return out;
}

void AssetUpdateTask::executeTask()
{
    setStatus(tr("Updating assets index..."));
    auto components = m_inst->getPackProfile();
    auto profile = components->getProfile();
    auto assets = profile->getMinecraftAssets();
    QUrl indexUrl = assets->url;
    QString localPath = assets->id + ".json";

    // The version says what the index has to be. When that is what is on the disk there is nothing to ask anyone.
    const QString onDisk = QFileInfo::exists(indexPath(assets->id)) ? StoreFiles::sha1Of(indexPath(assets->id)) : QString();
    if (!assets->sha1.isEmpty() && onDisk.compare(assets->sha1, Qt::CaseInsensitive) == 0) {
        assetIndexFinished();
        return;
    }
    auto job = makeShared<NetJob>(tr("Asset index for %1").arg(m_inst->name()), APPLICATION->network());

    auto metacache = APPLICATION->metacache();
    auto entry = metacache->resolveEntry("asset_indexes", localPath);
    entry->setStale(true);
    if (!assets->sha1.isEmpty()) {
        // It is not the one that is needed, so being told that it has not changed would not help.
        entry->setETag({});
        entry->setRemoteChangedTimestamp({});
    }
    auto hexSha1 = assets->sha1.toLatin1();
    qDebug() << "Asset index SHA1:" << hexSha1;
    auto dl = Net::ApiRequest::makeCached(indexUrl, entry);
    dl->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, assets->sha1));
    job->addNetAction(dl);

    downloadJob.reset(job);

    connect(downloadJob.get(), &NetJob::succeeded, this, &AssetUpdateTask::assetIndexFinished);
    connect(downloadJob.get(), &NetJob::failed, this, &AssetUpdateTask::assetIndexFailed);
    connect(downloadJob.get(), &NetJob::aborted, this, &AssetUpdateTask::emitAborted);
    connect(downloadJob.get(), &NetJob::progress, this, &AssetUpdateTask::progress);
    connect(downloadJob.get(), &NetJob::stepProgress, this, &AssetUpdateTask::propagateStepProgress);

    qDebug() << "Starting asset index download for" << m_inst->name();
    downloadJob->start();
}

bool AssetUpdateTask::canAbort() const
{
    return true;
}

void AssetUpdateTask::assetIndexFinished()
{
    qDebug() << "Finished asset index download for" << m_inst->name();
    downloadJob.reset();

    const QString id = m_inst->getPackProfile()->getProfile()->getMinecraftAssets()->id;
    const GameFiles::Depth depth = m_inst->fileCheckDepth();
    if (depth == GameFiles::Depth::Full)
        setStatus(tr("Checking the sounds and languages..."));
    m_index = std::make_shared<AssetsIndex>();
    m_check.reset(new FileCheckTask([index = m_index, id, depth](const GameFiles::Step& step) -> QList<GameFiles::Finding> {
        if (!AssetsUtils::loadAssetsIndexJson(id, indexPath(id), *index)) {
            GameFiles::Wanted wanted;
            wanted.kind = GameFiles::Kind::AssetIndex;
            return { { wanted, GameFiles::Trouble::Damaged } };
        }
        return GameFiles::check(wantedFiles(*index), depth, step);
    }));
    connect(m_check.get(), &Task::succeeded, this, &AssetUpdateTask::assetsChecked);
    connect(m_check.get(), &Task::aborted, this, &AssetUpdateTask::emitAborted);
    connect(m_check.get(), &Task::progress, this, &AssetUpdateTask::progress);
    m_check->start();
}

void AssetUpdateTask::assetsChecked()
{
    const QList<GameFiles::Finding> findings = m_check->findings();
    if (!findings.isEmpty() && findings.first().file.kind == GameFiles::Kind::AssetIndex) {
        auto metacache = APPLICATION->metacache();
        auto entry = metacache->resolveEntry("asset_indexes", m_inst->getPackProfile()->getProfile()->getMinecraftAssets()->id + ".json");
        metacache->evictEntry(entry);
        m_failFix = QStringLiteral("files");
        emitFailed(tr("Failed to read the assets index!"));
        return;
    }
    if (findings.isEmpty()) {
        m_inst->filesChecked();
        emitSucceeded();
        return;
    }

    // One that will not go is still there and still damaged. Nothing downloads over it, so going on would call
    // the game repaired with the broken file still in it.
    const QStringList stuck = GameFiles::removeDamaged(findings);
    if (!stuck.isEmpty()) {
        for (const QString& path : stuck)
            qWarning() << "Could not replace the damaged file" << path << "because something is using it";
        m_failFix = QStringLiteral("files");
        emitFailed(LibrariesTask::stuckReason(stuck));
        return;
    }
    m_inst->filesReplaced(static_cast<int>(findings.size()));

    QHash<QString, const AssetObject*> byHash;
    for (const AssetObject& object : std::as_const(m_index->objects))
        byHash.insert(object.hash, &object);
    auto job = makeShared<NetJob>(tr("Assets for %1").arg(m_index->id), APPLICATION->network());
    for (const GameFiles::Finding& finding : findings) {
        const AssetObject* object = byHash.value(finding.file.sha1);
        if (auto download = object ? object->getDownloadAction() : nullptr)
            job->addNetAction(download);
    }
    if (job->size() == 0) {
        m_inst->filesChecked();
        emitSucceeded();
        return;
    }

    QString resourceURL = resourceUrl();
    QString source = tr("Mojang");
    if (resourceURL != BuildConfig.DEFAULT_RESOURCE_BASE) {
        source = QUrl(resourceURL).host();
    }
    setStatus(tr("Getting the asset files from %1...").arg(source));
    downloadJob = job;
    connect(downloadJob.get(), &NetJob::succeeded, this, [this] {
        m_inst->filesChecked();
        emitSucceeded();
    });
    connect(downloadJob.get(), &NetJob::failed, this, &AssetUpdateTask::assetsFailed);
    connect(downloadJob.get(), &NetJob::aborted, this, &AssetUpdateTask::emitAborted);
    connect(downloadJob.get(), &NetJob::progress, this, &AssetUpdateTask::progress);
    connect(downloadJob.get(), &NetJob::stepProgress, this, &AssetUpdateTask::propagateStepProgress);
    downloadJob->start();
}

void AssetUpdateTask::assetIndexFailed(QString reason)
{
    qDebug() << m_inst->name() << ": Failed asset index download";
    // An index that was good enough yesterday starts the game today. Whatever it names is checked next.
    AssetsIndex index;
    const QString id = m_inst->getPackProfile()->getProfile()->getMinecraftAssets()->id;
    if (QFileInfo::exists(indexPath(id)) && AssetsUtils::loadAssetsIndexJson(id, indexPath(id), index) && !index.objects.isEmpty()) {
        qWarning() << "The asset index could not be downloaded, so the one on the disk is used:" << reason;
        assetIndexFinished();
        return;
    }
    m_failFix = QStringLiteral("files");
    emitFailed(tr("Failed to download the assets index:\n%1").arg(reason));
}

void AssetUpdateTask::assetsFailed(QString reason)
{
    m_failFix = QStringLiteral("files");
    emitFailed(tr("Failed to download assets:\n%1").arg(reason));
}

bool AssetUpdateTask::abort()
{
    if (downloadJob) {
        return downloadJob->abort();
    } else if (m_check) {
        return m_check->abort();
    } else {
        qWarning() << "Prematurely aborted AssetUpdateTask";
    }
    return true;
}

QString AssetUpdateTask::resourceUrl()
{
    if (const QString urlOverride = APPLICATION->settings()->get("ResourceURLOverride").toString(); !urlOverride.isEmpty()) {
        return urlOverride;
    }

    return BuildConfig.DEFAULT_RESOURCE_BASE;
}
