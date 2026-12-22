// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSharedSyncTask.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QStorageInfo>
#include <QtConcurrent>

#include <algorithm>
#include <optional>

#include "Application.h"
#include "icons/IconList.h"
#include "FileSystem.h"
#include "MMCZip.h"
#include "ModrinthSharedApi.h"
#include "ModrinthSharedTurn.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/WorldBackup.h"
#include "settings/SettingsObject.h"
#include "modplatform/helpers/HashUtils.h"
#include "net/ChecksumValidator.h"
#include "net/ContentCache.h"
#include "net/Request.h"

namespace {

QString folderForType(const QString& type)
{
    if (type == QLatin1String("resourcepack"))
        return "resourcepacks";
    if (type == QLatin1String("shader"))
        return "shaderpacks";
    if (type == QLatin1String("datapack"))
        return "datapacks";
    return "mods";
}

struct Kept {
    int target;
    QString sha1;
    QString staged;
};

// The name a jar gets when it is switched off, which must not be one an older copy already has.
QString freeOffName(const QString& root, const QString& rel)
{
    const qsizetype dot = rel.lastIndexOf('.');
    QString name = rel + ".disabled";
    for (int i = 2; QFile::exists(FS::PathCombine(root, name)); i++)
        name = QString("%1 (%2)%3.disabled").arg(rel.left(dot)).arg(i).arg(rel.mid(dot));
    return name;
}

bool isSafeFileName(const QString& name)
{
    return !name.isEmpty() && !name.contains('/') && !name.contains('\\') && !name.startsWith('.') && !name.contains("..");
}

}  // namespace

ModrinthSharedSyncTask::ModrinthSharedSyncTask(BaseInstance* instance, bool softFail) : Task(), m_soft(softFail)
{
    m_instance = dynamic_cast<MinecraftInstance*>(instance);
}

bool ModrinthSharedSyncTask::abort()
{
    // No emission here: during the resolution phase API callbacks are still
    // in flight and bound to this task, so emitting aborted() now would let a
    // later callback emit succeeded/failed on an already finished task. The
    // flag makes the next continuation emit aborted() instead, exactly once.
    m_aborted = true;
    if (m_downloadJob)
        m_downloadJob->abort();
    // Nothing is in flight while the question is open or another update is waited for, so nothing else would notice.
    if (m_askPending || m_waitingTurn) {
        m_askPending = false;
        bailIfAborted();
    }
    return true;
}

bool ModrinthSharedSyncTask::bailIfAborted()
{
    if (!m_aborted)
        return false;
    if (!m_abortEmitted) {
        m_abortEmitted = true;
        if (m_swap)
            m_swap->discard();
        emitAborted();
    }
    return true;
}

void ModrinthSharedSyncTask::softOrFail(const QString& message, bool quiet)
{
    if (bailIfAborted())
        return;
    // Nothing of the player's was touched yet; what was gathered goes.
    if (m_swap)
        m_swap->discard();
    if (m_newer && !quiet)
        m_trouble = m_swapped ? message : tr("%1 You still have the version from before, all of it.").arg(message);
    if (m_soft) {
        setStatus(message);
        emitSucceeded();
    } else {
        emitFailed(message);
    }
}

void ModrinthSharedSyncTask::executeTask()
{
    setAbortable(true);
    if (!m_instance) {
        softOrFail(tr("Not a Minecraft instance."));
        return;
    }
    auto* turn = ModrinthShared::PackTurn::get();
    connect(this, &Task::finished, turn, [this, turn] { turn->done(this); });
    m_waitingTurn = true;
    if (turn->take(m_instance->instanceRoot(), this, [this] {
            m_waitingTurn = false;
            begin();
        }))
        setStatus(tr("Waiting for the update that is running already…"));
}

void ModrinthSharedSyncTask::begin()
{
    if (bailIfAborted())
        return;
    auto att = ModrinthShared::Attachment::load(m_instance->instanceRoot());
    if (!att || !att->isMember()) {
        softOrFail(tr("This instance is not attached to a shared instance."));
        return;
    }
    m_attachment = *att;
    // An update the PC went off in the middle of is undone first, signed in or not.
    ContentSwap::recover(m_instance->gameRoot());

    // Read now, because everything below depends on it: an unread list looks like vanilla, which would put
    // the mods in the wrong folders and record a game version that was never saved.
    if (QString error; !m_instance->loadedPackProfile(&error)) {
        softOrFail(tr("The instance's components could not be read, so the shared pack was not updated: %1").arg(error));
        return;
    }

    if (!ModrinthShared::isSignedIn()) {
        softOrFail(tr("Not signed in to Modrinth - skipping shared-pack update check."));
        return;
    }
    setStatus(tr("Checking for shared pack updates…"));
    // The question waits for a renewal that is due: asked with the token it ends, it would be turned away.
    ModrinthShared::refreshSessionIfNeeded(this, [this] {
        if (!bailIfAborted())
            askLatest();
    });
}

void ModrinthSharedSyncTask::askLatest()
{
    ModrinthShared::getLatestVersion(this, m_attachment.id, [this](const ModrinthShared::Response& res) {
        if (bailIfAborted())
            return;
        if (!res.ok) {
            if (res.status == 404)
                softOrFail(tr("The shared instance was deleted by its owner."));
            else if (res.status == 401)
                softOrFail(tr("Your access to this shared instance was revoked (or the session expired)."));
            else
                softOrFail(res.error);
            return;
        }
        onLatestVersion(res.json.object());
    });
}

void ModrinthSharedSyncTask::onLatestVersion(const QJsonObject& version)
{
    m_remoteVersion = version;
    const int remote = version.value("version").toInt(-1);
    if (remote < 0) {
        softOrFail(tr("The shared-instances service returned an invalid version."));
        return;
    }
    if (!version.value("ready").toBool(true)) {
        softOrFail(tr("The owner's latest push is still uploading - keeping the current version."), true);
        return;
    }
    if (remote == m_attachment.appliedVersion) {
        // Content unchanged - still mirror an owner icon change, but only
        // once a day. The icon is cosmetic and not worth two extra network
        // round-trips on every single launch.
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (m_attachment.iconCheckedAt > 0 && now - m_attachment.iconCheckedAt < 24 * 3600) {
            setStatus(tr("Shared pack is up to date."));
            emitSucceeded();
            return;
        }
        adoptOwnerIcon([this]() {
            m_attachment.save(m_instance->instanceRoot());
            setStatus(tr("Shared pack is up to date."));
            emitSucceeded();
        });
        return;
    }

    m_newer = true;
    // What was agreed to is the version that was on screen. The owner may have pushed another one since.
    m_externalConfirmed = m_confirmedVersion == remote;
    if (m_confirmedVersion >= 0 && !m_externalConfirmed) {
        softOrFail(tr("The owner sent version %1 while you were looking at version %2. Have a look at the new one first.").arg(remote).arg(m_confirmedVersion), true);
        return;
    }
    setStatus(tr("Updating shared pack to version %1…").arg(remote));
    m_versionIdsPending.clear();
    for (const auto& value : version.value("modrinth_ids").toArray())
        m_versionIdsPending.append(value.toString());
    m_versionChunkIndex = 0;
    m_resolvedVersions = QJsonArray();
    resolveNextVersionChunk();
}

void ModrinthSharedSyncTask::resolveNextVersionChunk()
{
    constexpr int CHUNK = 100;
    if (m_versionChunkIndex * CHUNK >= m_versionIdsPending.size()) {
        resolveProjects();
        return;
    }
    const QStringList chunk = m_versionIdsPending.mid(m_versionChunkIndex * CHUNK, CHUNK);
    m_versionChunkIndex++;
    ModrinthShared::getVersionsBulk(this, chunk, [this](const ModrinthShared::Response& res) {
        if (bailIfAborted())
            return;
        if (!res.ok) {
            softOrFail(res.error);
            return;
        }
        for (const auto& value : res.json.array())
            m_resolvedVersions.append(value);
        resolveNextVersionChunk();
    });
}

void ModrinthSharedSyncTask::resolveProjects()
{
    QStringList projectIds;
    QSet<QString> seenProjects;
    for (const auto& value : m_resolvedVersions) {
        const QString id = value.toObject().value("project_id").toString();
        if (!id.isEmpty() && !seenProjects.contains(id)) {
            seenProjects.insert(id);
            projectIds.append(id);
        }
    }
    ModrinthShared::getProjectsBulk(this, projectIds, [this](const ModrinthShared::Response& res) {
        if (bailIfAborted())
            return;
        if (!res.ok) {
            softOrFail(res.error);
            return;
        }
        m_resolvedProjects = res.json.array();
        fetchShareMeta();
    });
}

void ModrinthSharedSyncTask::fetchShareMeta()
{
    // Fork clients attach an extra metadata file to the share (optional-mods
    // lists, the owner's server list). Absent or unreadable metadata just
    // means "everything required, no shared servers".
    m_shareMetaUrl.clear();
    m_optionalProjects.clear();
    m_optionalFiles.clear();
    m_metaServers.clear();
    for (const auto& value : m_remoteVersion.value("external_files").toArray()) {
        const auto ext = value.toObject();
        if (ext.value("file_name").toString() == QLatin1String(ModrinthShared::SHARE_META_FILE_NAME))
            m_shareMetaUrl = ext.value("url").toString();
    }
    if (m_shareMetaUrl.isEmpty() || !ModrinthShared::isTrustedDownloadUrl(QUrl(m_shareMetaUrl))) {
        buildTargetsAndDownload();
        return;
    }
    ModrinthShared::fetchBytes(this, QUrl(m_shareMetaUrl), [this](const ModrinthShared::Response& res) {
        if (bailIfAborted())
            return;
        // Without the list every mod the player switched off would come back on. Only a list that is not there
        // means there is none.
        if (!res.ok && res.status != 404) {
            softOrFail(res.error);
            return;
        }
        if (res.ok && !res.body.isEmpty()) {
            const auto root = QJsonDocument::fromJson(res.body).object();
            const auto optional = root.value("optional").toObject();
            for (const auto& value : optional.value("projects").toArray())
                m_optionalProjects.insert(value.toString());
            for (const auto& value : optional.value("files").toArray())
                m_optionalFiles.insert(value.toString());
            for (const auto& value : root.value("servers").toArray()) {
                const auto serverObj = value.toObject();
                ServersDat::Entry entry;
                entry.name = serverObj.value("name").toString();
                entry.address = serverObj.value("ip").toString();
                if (!entry.address.trimmed().isEmpty())
                    m_metaServers.append(entry);
            }
        }
        buildTargetsAndDownload();
    });
}

void ModrinthSharedSyncTask::buildTargetsAndDownload()
{
    if (bailIfAborted())
        return;
    QHash<QString, QString> projectTypeById;
    for (const auto& value : m_resolvedProjects) {
        const auto obj = value.toObject();
        projectTypeById[obj.value("id").toString()] = obj.value("project_type").toString();
    }

    auto* profile = m_instance->loadedPackProfile();
    if (!profile) {
        softOrFail(tr("The instance's components could not be read, so the shared pack was not updated."));
        return;
    }
    // The new version's loader, which is not the one that is there when the owner moved the pack to another.
    static const QStringList loaderNames{ "fabric", "quilt", "forge", "neoforge", "vanilla" };
    const QString theirLoader = m_remoteVersion.value("loader").toString();
    const QString instanceLoader = loaderNames.contains(theirLoader) ? theirLoader : [profile]() {
        if (profile->getComponent("net.fabricmc.fabric-loader"))
            return QStringLiteral("fabric");
        if (profile->getComponent("org.quiltmc.quilt-loader"))
            return QStringLiteral("quilt");
        if (profile->getComponent("net.minecraftforge"))
            return QStringLiteral("forge");
        if (profile->getComponent("net.neoforged"))
            return QStringLiteral("neoforge");
        return QStringLiteral("vanilla");
    }();

    m_targets.clear();
    QSet<QString> resolved;
    for (const auto& value : m_resolvedVersions) {
        const auto version = value.toObject();
        const auto files = version.value("files").toArray();
        if (files.isEmpty())
            continue;
        QJsonObject file = files[0].toObject();
        for (const auto& fv : files) {
            if (fv.toObject().value("primary").toBool()) {
                file = fv.toObject();
                break;
            }
        }
        const QString fileName = file.value("filename").toString();
        if (!isSafeFileName(fileName))
            continue;

        bool hasDatapackLoader = false;
        bool hasInstanceLoader = false;
        const auto loaders = version.value("loaders").toArray();
        for (const auto& lv : loaders) {
            if (lv.toString() == QLatin1String("datapack"))
                hasDatapackLoader = true;
            if (lv.toString() == instanceLoader)
                hasInstanceLoader = true;
        }
        const bool isDatapackOnly = hasDatapackLoader && !hasInstanceLoader;
        const QString projectType = projectTypeById.value(version.value("project_id").toString());
        const QString folder = isDatapackOnly ? QStringLiteral("datapacks") : folderForType(projectType);

        TargetFile target;
        target.rel = folder + '/' + fileName;
        target.url = file.value("url").toString();
        target.sha1 = file.value("hashes").toObject().value("sha1").toString();
        target.size = static_cast<qint64>(file.value("size").toDouble(-1));
        target.source = "modrinth:" + version.value("id").toString();
        target.fileName = fileName;
        target.projectId = version.value("project_id").toString();
        if (m_optionalProjects.contains(target.projectId))
            target.optionalKey = target.projectId;
        else if (m_optionalFiles.contains(fileName))
            target.optionalKey = fileName;
        m_targets.append(target);
        resolved.insert(version.value("id").toString());
    }
    // A mod its author took off Modrinth is still in the owner's list and still on this PC: it stays. It is
    // only gone when the owner takes it out.
    int missing = 0;
    for (const QString& id : std::as_const(m_versionIdsPending)) {
        if (resolved.contains(id))
            continue;
        const QString source = "modrinth:" + id;
        const auto had = std::find_if(m_attachment.managedFiles.cbegin(), m_attachment.managedFiles.cend(),
                                      [&source](const ModrinthShared::ManagedFile& one) { return one.source == source; });
        const QString there = had == m_attachment.managedFiles.cend() ? QString() : FS::PathCombine(m_instance->gameRoot(), had->rel);
        if (there.isEmpty() || (!QFile::exists(there) && !QFile::exists(there + ".disabled"))) {
            missing++;
            continue;
        }
        TargetFile target;
        target.rel = had->rel;
        target.sha1 = had->sha1;
        target.size = had->size;
        target.source = source;
        target.fileName = QFileInfo(had->rel).fileName();
        target.optionalKey = had->optionalKey;
        m_targets.append(target);
    }

    m_configBundleUrl.clear();
    for (const auto& value : m_remoteVersion.value("external_files").toArray()) {
        const auto ext = value.toObject();
        const QString fileType = ext.value("file_type").toString();
        const QString fileName = ext.value("file_name").toString();
        if (fileType == QLatin1String("configs")) {
            m_configBundleUrl = ext.value("url").toString();
            continue;
        }
        if (fileName == QLatin1String(ModrinthShared::SHARE_META_FILE_NAME))
            continue;  // fork metadata, consumed in fetchShareMeta, never written to disk
        if (!isSafeFileName(fileName))
            continue;
        TargetFile target;
        target.rel = folderForType(fileType) + '/' + fileName;
        target.url = ext.value("url").toString();
        target.size = static_cast<qint64>(ext.value("file_size").toDouble(-1));
        target.source = "external";
        target.fileName = fileName;
        target.link = ModrinthShared::uploadLink(target.url);
        if (m_optionalFiles.contains(fileName))
            target.optionalKey = fileName;
        m_targets.append(target);
    }

    // Validate every download URL before touching any local file.
    for (const auto& target : m_targets) {
        // kept as it is, nothing is fetched for it
        if (target.url.isEmpty() && target.source != QLatin1String("external"))
            continue;
        if (!ModrinthShared::isTrustedDownloadUrl(QUrl(target.url))) {
            softOrFail(tr("Refusing to download %1 from an untrusted address (%2).").arg(target.rel, target.url));
            return;
        }
    }
    if (!m_configBundleUrl.isEmpty() && !ModrinthShared::isTrustedDownloadUrl(QUrl(m_configBundleUrl))) {
        softOrFail(tr("Refusing to download the shared config bundle from an untrusted address (%1).").arg(m_configBundleUrl));
        return;
    }

    // Human-readable changelog for this update (shown before playing and kept
    // on the Sharing page). Pretty names come from the resolved version data.
    QHash<QString, QString> titleByProject;
    for (const auto& value : m_resolvedProjects) {
        const auto obj = value.toObject();
        titleByProject[obj.value("id").toString()] = obj.value("title").toString();
    }
    QHash<QString, QString> prettyBySource;
    for (const auto& value : m_resolvedVersions) {
        const auto version = value.toObject();
        QString pretty = titleByProject.value(version.value("project_id").toString());
        const QString number = version.value("version_number").toString();
        if (pretty.isEmpty())
            pretty = version.value("name").toString();
        if (!number.isEmpty())
            pretty += ' ' + number;
        prettyBySource["modrinth:" + version.value("id").toString()] = pretty.trimmed();
    }

    const QString gameRoot = m_instance->gameRoot();
    QSet<QString> targetRels;
    for (const auto& target : m_targets)
        targetRels.insert(target.rel);

    QHash<QString, ModrinthShared::ManagedFile> oldByRel;
    for (const auto& old : m_attachment.managedFiles)
        oldByRel[old.rel] = old;

    // Reconcile this user's optional-mod choices from what is on disk: a
    // .disabled marker on an optional mod means "keep this off", re-enabling
    // it means "give me updates again". Tracked by key (project id or file
    // name) so the choice survives file renames across versions.
    QSet<QString> disabledOptional(m_attachment.disabledOptional.begin(), m_attachment.disabledOptional.end());
    for (const auto& old : m_attachment.managedFiles) {
        if (old.optionalKey.isEmpty())
            continue;
        if (QFile::exists(FS::PathCombine(gameRoot, old.rel)))
            disabledOptional.remove(old.optionalKey);
        else if (QFile::exists(FS::PathCombine(gameRoot, old.rel + ".disabled")))
            disabledOptional.insert(old.optionalKey);
    }
    // Only keys the share still marks optional are honored.
    QSet<QString> validKeys = m_optionalProjects;
    validKeys.unite(m_optionalFiles);
    disabledOptional.intersect(validKeys);
    m_attachment.disabledOptional = QStringList(disabledOptional.begin(), disabledOptional.end());
    m_attachment.disabledOptional.sort();

    m_changeLog.clear();
    const bool firstInstall = m_attachment.appliedVersion < 0;
    if (!firstInstall) {
        for (const auto& target : m_targets) {
            const QString pretty = prettyBySource.value(target.source, QFileInfo(target.rel).fileName());
            if (!oldByRel.contains(target.rel))
                m_changeLog.append(tr("Added: %1").arg(pretty));
            else if (!target.sha1.isEmpty() && oldByRel.value(target.rel).sha1 != target.sha1)
                m_changeLog.append(tr("Updated: %1").arg(pretty));
            else if (target.sha1.isEmpty() && !ModrinthShared::sameUpload(oldByRel.value(target.rel), target.size, target.link))
                m_changeLog.append(tr("Updated: %1").arg(pretty));
        }
        for (const auto& old : m_attachment.managedFiles) {
            if (!targetRels.contains(old.rel))
                m_changeLog.append(tr("Removed: %1").arg(QFileInfo(old.rel).fileName()));
        }
    }
    if (missing > 0)
        m_changeLog.append(missing == 1 ? tr("Not there: 1 mod of this pack is not on Modrinth any more")
                                        : tr("Not there: %1 mods of this pack are not on Modrinth any more").arg(missing));

    // What is gone from the share leaves with the swap, at the very end.
    m_leaving.clear();
    for (const auto& old : m_attachment.managedFiles) {
        if (!targetRels.contains(old.rel))
            m_leaving.insert(old.rel, old.sha1);
    }

    // Everything new is fetched to one side and checked there. Until swapIn() the instance is the version the
    // player has, complete, whatever goes wrong on the way.
    m_swap = std::make_unique<ContentSwap>(gameRoot);
    m_otherNames.clear();
    m_downloadedFiles.clear();
    // No explicit limit: NetJob uses the NumberOfConcurrentDownloads setting.
    m_downloadJob = makeShared<NetJob>(tr("Shared pack update"), APPLICATION->network());
    QList<Kept> kept;
    for (int i = 0; i < m_targets.size(); i++) {
        TargetFile& target = m_targets[i];
        const QString abs = FS::PathCombine(gameRoot, target.rel);
        const QString absDisabled = abs + ".disabled";
        const bool haveOld = oldByRel.contains(target.rel);
        const auto old = oldByRel.value(target.rel);
        const bool keepDisabled = !target.optionalKey.isEmpty() && disabledOptional.contains(target.optionalKey);
        target.switchedOff = keepDisabled;

        const bool exists = QFile::exists(abs);
        const bool existsDisabled = !exists && QFile::exists(absDisabled);
        if (exists || existsDisabled) {
            const bool sameByHash = !target.sha1.isEmpty() && haveOld && old.sha1 == target.sha1;
            const bool sameByExternal = target.sha1.isEmpty() && haveOld && ModrinthShared::sameUpload(old, target.size, target.link);
            if (sameByHash || sameByExternal) {
                target.switchedOff = existsDisabled;
                continue;
            }
            // Updates to an optional mod this user turned off land as .disabled,
            // so the mod stays off without falling behind the pack.
            if (existsDisabled != keepDisabled)
                m_otherNames.append(existsDisabled ? target.rel + ".disabled" : target.rel);
        }

        target.staged = m_swap->incoming(keepDisabled ? target.rel + ".disabled" : target.rel);
        if (target.staged.isEmpty()) {
            softOrFail(tr("The folder of this instance cannot be written to."));
            return;
        }

        kept.append({ i, target.sha1, target.staged });
    }

    // Friends install the same mods; serve repeat downloads from the local content pool when the hash
    // matches. deploy() reads every file again to be sure of it, so not on the GUI thread.
    setStatus(tr("Looking for mods you have already…"));
    auto* watcher = new QFutureWatcher<QList<int>>(this);
    connect(watcher, &QFutureWatcher<QList<int>>::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (!bailIfAborted())
            download(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([kept] {
        QList<int> wanted;
        for (const Kept& one : kept) {
            const QString cached = one.sha1.isEmpty() ? QString() : ContentCache::find("sha1", one.sha1);
            if (cached.isEmpty() || !ContentCache::deploy(cached, one.staged, "sha1", one.sha1))
                wanted.append(one.target);
        }
        return wanted;
    }));
}

void ModrinthSharedSyncTask::download(const QList<int>& wanted)
{
    int queued = 0;
    qint64 room = 0;
    for (const int i : wanted) {
        const TargetFile& target = m_targets.at(i);
        auto download = Net::Request::makeFile(QUrl(target.url), target.staged);
        if (!target.sha1.isEmpty()) {
            download->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, target.sha1));
            m_downloadedFiles.append({ target.staged, target.sha1 });
        }
        m_downloadJob->addNetAction(download);
        room += std::max<qint64>(target.size, 0);
        queued++;
    }
    if (!m_configBundleUrl.isEmpty()) {
        if (!m_tempDir.isValid()) {
            // Skipping the configs but recording the version as applied would
            // mean they never arrive; fail so the update runs again.
            softOrFail(tr("Could not create a temporary folder for the shared config files."));
            return;
        }
        m_downloadJob->addNetAction(
            Net::Request::makeFile(QUrl(m_configBundleUrl), FS::PathCombine(m_tempDir.path(), "configs.zip")));
        queued++;
    }
    const QStorageInfo drive(m_instance->gameRoot());
    if (room > 0 && drive.isValid() && drive.bytesAvailable() >= 0 && drive.bytesAvailable() < room + 64 * 1024 * 1024) {
        const QLocale locale;
        softOrFail(tr("The update needs %1 and the drive has %2 left.").arg(locale.formattedDataSize(room), locale.formattedDataSize(drive.bytesAvailable())));
        return;
    }

    if (queued == 0) {
        afterDownloads();
        return;
    }
    setStatus(queued == 1 ? tr("Downloading 1 file…") : tr("Downloading %1 files…").arg(queued));
    connect(m_downloadJob.get(), &Task::succeeded, this, &ModrinthSharedSyncTask::afterDownloads);
    connect(m_downloadJob.get(), &Task::failed, this, [this](QString reason) { softOrFail(reason); });
    connect(m_downloadJob.get(), &Task::aborted, this, [this]() {
        m_aborted = true;
        bailIfAborted();
    });
    connect(m_downloadJob.get(), &Task::progress, this,
            [this](qint64 current, qint64 total) { setProgress(current, total); });
    m_downloadJob->start();
}

void ModrinthSharedSyncTask::afterDownloads()
{
    if (bailIfAborted())
        return;
    // Every download was hash-validated by the job; remember them for other
    // instances and future joins.
    for (const auto& downloaded : m_downloadedFiles)
        ContentCache::store("sha1", downloaded.second, downloaded.first);
    m_downloadedFiles.clear();

    settle();
}

void ModrinthSharedSyncTask::settle()
{
    ModrinthShared::SettleQuestion question;
    question.gameRoot = m_instance->gameRoot();
    question.leaving = m_leaving;
    question.configBefore = m_attachment.configHashes;
    QHash<QString, QString> knownIds;
    for (const auto& old : std::as_const(m_attachment.managedFiles))
        knownIds.insert(old.rel, old.modId);
    for (const auto& target : std::as_const(m_targets)) {
        ModrinthShared::PackMod mod;
        mod.rel = target.rel;
        mod.arriving = !target.staged.isEmpty();
        mod.switchedOff = target.switchedOff;
        mod.external = target.source == QLatin1String("external");
        mod.path = mod.arriving ? target.staged : FS::PathCombine(question.gameRoot, target.rel) + (target.switchedOff ? ".disabled" : "");
        mod.modId = knownIds.value(target.rel);
        question.mods.append(mod);
    }
    QString zip;
    if (!m_configBundleUrl.isEmpty()) {
        zip = FS::PathCombine(m_tempDir.path(), "configs.zip");
        question.configFolder = FS::PathCombine(m_tempDir.path(), "config");
    }
    setStatus(tr("Checking the new files…"));

    using Answer = std::optional<ModrinthShared::SettleAnswer>;
    auto* watcher = new QFutureWatcher<Answer>(this);
    connect(watcher, &QFutureWatcher<Answer>::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (bailIfAborted())
            return;
        const Answer answer = watcher->result();
        if (answer)
            settled(*answer);
        else
            // Recording the version as applied anyway would mean the configs
            // silently never arrive; fail so the whole update runs again.
            softOrFail(tr("The shared config files could not be read."));
    });
    watcher->setFuture(QtConcurrent::run([question, zip]() -> Answer {
        if (!zip.isEmpty()) {
            FS::ensureFolderPathExists(question.configFolder);
            if (!MMCZip::extractDir(zip, question.configFolder))
                return std::nullopt;
        }
        return ModrinthShared::settle(question);
    }));
}

void ModrinthSharedSyncTask::settled(const ModrinthShared::SettleAnswer& answer)
{
    m_settled = answer;
    QStringList files;
    for (const QString& rel : answer.unverified)
        files.append(QFileInfo(rel).fileName());
    askAboutUnverified(files, [this] { adoptOwnerIcon([this] { keepWorlds([this] { swapIn(); }); }); });
}

// A file the owner uploaded is the one thing in a pack Modrinth cannot vouch for: no project page, no hash
// anybody could look up. It is asked about whenever its content is new here, also under a name that was
// there before. It has been fetched by now, but only to one side, where nothing runs it.
void ModrinthSharedSyncTask::askAboutUnverified(const QStringList& files, std::function<void()> yes)
{
    if (files.isEmpty() || m_externalConfirmed) {
        yes();
        return;
    }
    const auto declined = [this] {
        m_declined = true;
        softOrFail(m_attachment.appliedVersion < 0 ? tr("The pack was not installed.") : tr("Update skipped - the shared pack was left at version %1.").arg(m_attachment.appliedVersion),
                   true);
    };
    if (m_asker) {
        m_askPending = true;
        QPointer<ModrinthSharedSyncTask> self(this);
        m_asker(files, m_changeLog, [self, yes = std::move(yes), declined](bool take) {
            if (!self || !self->m_askPending)
                return;
            self->m_askPending = false;
            if (self->bailIfAborted())
                return;
            take ? yes() : declined();
        });
        return;
    }
    QString text = tr("The owner's version of \"%1\" has files that are not verified by Modrinth:\n\n%2\n\n").arg(m_instance->name(), files.join('\n'));
    if (!m_changeLog.isEmpty())
        text += tr("Full change list:\n%1\n\n").arg(m_changeLog.join('\n'));
    text += tr("Only add them if you trust whoever shares this pack. Add them?");
    QMessageBox confirm(QMessageBox::Question, tr("Files that are not from Modrinth"), text, QMessageBox::Yes | QMessageBox::No,
                        QApplication::activeWindow());
    confirm.setTextFormat(Qt::PlainText);
    if (confirm.exec() == QMessageBox::Yes)
        yes();
    else
        declined();
}

void ModrinthSharedSyncTask::keepWorlds(std::function<void()> next)
{
    const QString wanted = m_remoteVersion.value("game_version").toString();
    auto* profile = m_instance->loadedPackProfile();
    const QString saves = FS::PathCombine(m_instance->gameRoot(), "saves");
    if (m_attachment.appliedVersion < 0 || wanted.isEmpty() || !profile || profile->getComponentVersion("net.minecraft") == wanted || !QDir(saves).exists()) {
        next();
        return;
    }
    setStatus(tr("Copying your worlds first…"));
    auto* watcher = new QFutureWatcher<WorldBackup::Result>(this);
    connect(watcher, &QFutureWatcher<WorldBackup::Result>::finished, this, [this, watcher, next = std::move(next)] {
        watcher->deleteLater();
        if (bailIfAborted())
            return;
        const WorldBackup::Result result = watcher->result();
        if (!result.errors.isEmpty()) {
            softOrFail(tr("The update moves the pack to another Minecraft version, and your worlds could not be copied first: %1").arg(result.errors.first()));
            return;
        }
        if (result.backedUp > 0)
            m_changeLog.append(result.backedUp == 1 ? tr("Copied: 1 world, before Minecraft changed") : tr("Copied: %1 worlds, before Minecraft changed").arg(result.backedUp));
        next();
    });
    watcher->setFuture(QtConcurrent::run([root = m_instance->instanceRoot(), saves, keep = m_instance->settings()->get("WorldBackupKeep").toInt()] {
        return WorldBackup::backupChangedWorlds(root, saves, keep);
    }));
}

void ModrinthSharedSyncTask::swapIn()
{
    if (bailIfAborted())
        return;
    if (m_instance->isRunning()) {
        softOrFail(tr("The game is running. The update goes in the next time you start it."), true);
        return;
    }
    for (const auto& config : std::as_const(m_settled.configs)) {
        if (config.choice == ModrinthShared::ConfigChoice::Same || config.choice == ModrinthShared::ConfigChoice::Player)
            continue;
        const QString rel = "config/" + config.rel;
        const QString place = m_swap->incoming(rel);
        if (place.isEmpty() || !QFile::copy(FS::PathCombine(m_tempDir.path(), rel), place)) {
            softOrFail(tr("The shared config files could not be written."));
            return;
        }
        // Both changed this one. The owner's has to be played, so the player's is put away, not lost.
        if (config.choice == ModrinthShared::ConfigChoice::PackOverOwn) {
            const QString kept = FS::PathCombine(m_instance->instanceRoot(), "backups/shared-configs", QString::number(m_attachment.appliedVersion), config.rel);
            QFile::remove(kept);
            if (!FS::ensureFilePathExists(kept) || !QFile::copy(FS::PathCombine(m_instance->gameRoot(), rel), kept)) {
                softOrFail(tr("Your own version of %1 could not be put away first.").arg(config.rel));
                return;
            }
        }
    }
    for (auto it = m_leaving.cbegin(); it != m_leaving.cend(); ++it) {
        if (m_settled.keep.contains(it.key()))
            continue;
        m_swap->remove(it.key());
        m_swap->remove(it.key() + ".disabled");
    }
    for (const QString& rel : std::as_const(m_otherNames))
        m_swap->remove(rel);
    for (const auto& own : std::as_const(m_settled.doubles))
        m_swap->rename(own.rel, freeOffName(m_instance->gameRoot(), own.rel));

    QString stuck;
    if (!m_swap->apply(&stuck)) {
        softOrFail(tr("%1 is in use by another program, so nothing was changed.").arg(QFileInfo(stuck).fileName()));
        return;
    }
    m_swapped = true;
    if (m_attachment.appliedVersion >= 0) {
        int brought = 0;
        int own = 0;
        QStringList over;
        for (const auto& config : std::as_const(m_settled.configs)) {
            brought += config.choice == ModrinthShared::ConfigChoice::Pack ? 1 : 0;
            own += config.choice == ModrinthShared::ConfigChoice::Player ? 1 : 0;
            if (config.choice == ModrinthShared::ConfigChoice::PackOverOwn)
                over.append(config.rel);
        }
        if (brought > 0)
            m_changeLog.append(brought == 1 ? tr("Updated: 1 config file") : tr("Updated: %1 config files").arg(brought));
        if (own > 0)
            m_changeLog.append(own == 1 ? tr("Kept: 1 config file you changed yourself") : tr("Kept: %1 config files you changed yourself").arg(own));
        for (const QString& rel : std::as_const(over))
            m_changeLog.append(tr("%1 now has the owner's settings; yours is in this instance's backups folder").arg(rel));
        for (const QString& rel : std::as_const(m_settled.keep))
            m_changeLog.append(tr("Kept: %1, which you changed yourself").arg(QFileInfo(rel).fileName()));
    }
    for (const auto& own : std::as_const(m_settled.doubles))
        m_changeLog.append(tr("Switched off your own copy of %1, because the pack has it too").arg(own.name));
    finish();
}

void ModrinthSharedSyncTask::adoptOwnerIcon(std::function<void()> next)
{
    // Mirror the owner's instance icon locally (best-effort, never fatal).
    ModrinthShared::getInstanceInfo(this, m_attachment.id, [this, next](const ModrinthShared::Response& res) {
        if (bailIfAborted())
            return;
        m_attachment.iconCheckedAt = QDateTime::currentSecsSinceEpoch();
        const QString iconUrl = res.ok && res.json.isObject() ? res.json.object().value("icon").toString() : QString();
        if (iconUrl.isEmpty() || !ModrinthShared::isTrustedDownloadUrl(QUrl(iconUrl))) {
            next();
            return;
        }
        ModrinthShared::fetchBytes(this, QUrl(iconUrl), [this, next](const ModrinthShared::Response& iconRes) {
            if (bailIfAborted())
                return;
            if (!iconRes.ok || iconRes.body.isEmpty()) {
                next();
                return;
            }
            const QString sha1 = QString::fromLatin1(
                QCryptographicHash::hash(iconRes.body, QCryptographicHash::Sha1).toHex());
            if (sha1 == m_attachment.iconSha1) {
                next();
                return;
            }
            // Write straight into the icon folder: IconList::installIcon uses
            // QFile::copy, which refuses to overwrite, so icon *changes* would
            // silently never land after the first adoption.
            const QString iconName = "shared-" + m_attachment.id;
            const QString target = FS::PathCombine(APPLICATION->icons()->getDirectory(), iconName + ".png");
            QFile out(target);
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(iconRes.body) == iconRes.body.size()) {
                out.close();
                m_instance->setIconKey(iconName);
                m_attachment.iconSha1 = sha1;
            }
            next();
        });
    });
}

void ModrinthSharedSyncTask::finish()
{
    // Track the new managed set.
    QHash<QString, ModrinthShared::ManagedFile> had;
    for (const auto& old : std::as_const(m_attachment.managedFiles))
        had.insert(old.rel, old);
    m_attachment.managedFiles.clear();
    for (const auto& target : m_targets) {
        ModrinthShared::ManagedFile mf;
        mf.rel = target.rel;
        mf.sha1 = target.sha1;
        mf.size = target.size;
        mf.source = target.source;
        mf.optionalKey = target.optionalKey;
        mf.modId = m_settled.modIds.value(target.rel);
        mf.link = target.link;
        // Modrinth gives no hash for a file the owner uploaded, so the one it had here is kept.
        if (mf.sha1.isEmpty())
            mf.sha1 = m_settled.sha1s.value(target.rel, had.value(target.rel).sha1);
        m_attachment.managedFiles.append(mf);
    }
    if (!m_configBundleUrl.isEmpty()) {
        m_attachment.managedConfigs.clear();
        m_attachment.configHashes.clear();
        for (const auto& config : std::as_const(m_settled.configs)) {
            m_attachment.managedConfigs.append(config.rel);
            m_attachment.configHashes.insert(config.rel, config.sha1);
        }
    }

    // Mirror the owner's optional lists so the Sharing page can describe them.
    m_attachment.optionalProjects = QStringList(m_optionalProjects.begin(), m_optionalProjects.end());
    m_attachment.optionalFiles = QStringList(m_optionalFiles.begin(), m_optionalFiles.end());
    m_attachment.optionalProjects.sort();
    m_attachment.optionalFiles.sort();

    // Merge the owner's server list into this member's servers.dat: only
    // additions, never removals or edits of what the user already has.
    if (!m_metaServers.isEmpty()) {
        const int added = ServersDat::mergeAppend(FS::PathCombine(m_instance->gameRoot(), "servers.dat"), m_metaServers);
        if (added > 0)
            m_changeLog.append(tr("Added %n server(s) to your server list", "", added));
        m_attachment.sharedServers.clear();
        for (const auto& entry : m_metaServers)
            m_attachment.sharedServers.append({ entry.name, entry.address });
    } else {
        m_attachment.sharedServers.clear();
    }

    // Update Minecraft / loader versions if the owner changed them.
    const QString gameVersion = m_remoteVersion.value("game_version").toString();
    const QString loader = m_remoteVersion.value("loader").toString();
    const QString loaderVersion = m_remoteVersion.value("loader_version").toString();
    auto profile = m_instance->loadedPackProfile();
    if (!profile) {
        softOrFail(tr("The instance's components could not be read, so the new game version was not recorded."));
        return;
    }
    if (!gameVersion.isEmpty() && profile->getComponentVersion("net.minecraft") != gameVersion) {
        m_changeLog.append(tr("Minecraft: %1 to %2").arg(profile->getComponentVersion("net.minecraft"), gameVersion));
        profile->setComponentVersion("net.minecraft", gameVersion, true);
    }
    const QHash<QString, QString> loaderUids = {
        { "fabric", "net.fabricmc.fabric-loader" },
        { "quilt", "org.quiltmc.quilt-loader" },
        { "forge", "net.minecraftforge" },
        { "neoforge", "net.neoforged" },
    };
    if (loaderUids.contains(loader) && !loaderVersion.isEmpty()) {
        const QString uid = loaderUids[loader];
        if (profile->getComponent(uid)) {
            if (profile->getComponentVersion(uid) != loaderVersion) {
                m_changeLog.append(tr("%1 loader: %2 to %3").arg(loader, profile->getComponentVersion(uid), loaderVersion));
                profile->setComponentVersion(uid, loaderVersion);
            }
        } else {
            // The owner switched loaders (say Fabric to NeoForge). Keeping the
            // old loader while downloading the new loader's mods would leave a
            // pack where nothing loads; swap the component like a fresh join
            // would have installed it.
            for (auto it = loaderUids.constBegin(); it != loaderUids.constEnd(); ++it) {
                if (it.value() != uid && profile->getComponent(it.value()))
                    profile->remove(it.value());
            }
            profile->setComponentVersion(uid, loaderVersion, true);
            m_changeLog.append(tr("Loader switched to %1 %2").arg(loader, loaderVersion));
        }
    } else if (loader == QLatin1String("vanilla")) {
        for (const QString& uid : loaderUids) {
            if (profile->getComponent(uid) && profile->remove(uid))
                m_changeLog.append(tr("Mod loader removed: the pack has no mods any more"));
        }
    }
    profile->saveNow();

    m_attachment.appliedVersion = m_remoteVersion.value("version").toInt(-1);
    if (!m_changeLog.isEmpty()) {
        m_attachment.lastChangeLog = m_changeLog;
        m_attachment.lastChangeVersion = m_attachment.appliedVersion;
    }
    if (!m_attachment.save(m_instance->instanceRoot())) {
        // The content is on disk but the applied version is not recorded, so
        // the whole update will run again next launch. Saying "updated!"
        // would hide that something is wrong with the instance folder.
        softOrFail(tr("The update was applied, but recording it failed (is the instance folder writable?). "
                      "It will re-apply on the next launch."));
        return;
    }
    m_updated = true;
    setStatus(tr("Shared pack updated to version %1.").arg(m_attachment.appliedVersion));
    emitSucceeded();
}
