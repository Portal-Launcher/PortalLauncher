// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSharedSyncTask.h"

#include <QRegularExpression>
#include <QTimer>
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
#include <utility>

#include "Application.h"
#include "icons/IconList.h"
#include "FileSystem.h"
#include "MMCZip.h"
#include "SafeNames.h"
#include "ModrinthSharedApi.h"
#include "ModrinthSharedTurn.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/WorldBackup.h"
#include "settings/SettingsObject.h"
#include "modplatform/helpers/HashUtils.h"
#include "net/ChecksumValidator.h"
#include "net/ContentCache.h"
#include "net/Request.h"
#include "portalaccount/Service.h"
#include "portalsocial/PackLive.h"
#include "store/StoreFiles.h"

namespace {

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

const QHash<QString, QString>& loaderUids()
{
    static const QHash<QString, QString> uids = {
        { "fabric", "net.fabricmc.fabric-loader" },
        { "quilt", "org.quiltmc.quilt-loader" },
        { "forge", "net.minecraftforge" },
        { "neoforge", "net.neoforged" },
    };
    return uids;
}

bool isSafeFileName(const QString& name)
{
    // A hidden file is never one of a pack's, and the launcher keeps its own under such names.
    return SafeNames::isPlain(name) && !name.startsWith('.');
}

}  // namespace

ModrinthSharedSyncTask::ModrinthSharedSyncTask(BaseInstance* instance, bool softFail) : Task(), m_soft(softFail)
{
    m_instance = dynamic_cast<MinecraftInstance*>(instance);
}

bool ModrinthSharedSyncTask::abort()
{
    m_aborted = true;
    *m_stop = true;
    // The download and the threads end by themselves in a moment, and until then they still write.
    if (m_downloadJob && m_downloadJob->isRunning()) {
        m_downloadJob->abort();
        return true;
    }
    if (m_working)
        return true;
    // Anything else is a question on its way to Modrinth or to the player. Nobody waits for the answer: every
    // continuation looks here first, and aborted() goes out once.
    m_askPending = false;
    bailIfAborted();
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
    if (m_swap && !m_swap->blocked())
        m_swap->discard();
    const bool halfWay = m_swap && m_swap->blocked();
    const bool installed = m_attachment.appliedVersion >= 0;
    // Mods the player put there themselves can be played, whatever the pack is missing.
    const bool empty = !installed && m_attachment.isMember() && !m_attachment.ended && QDir(FS::PathCombine(m_instance->gameRoot(), "mods")).entryList({ "*.jar" }, QDir::Files).isEmpty();
    if (halfWay)
        m_mustNotPlay = message;
    else if (empty && m_mustNotPlay.isEmpty())
        m_mustNotPlay = tr("%1 The files of this pack are not here yet, so there is nothing to play. Press Play to try again.").arg(message);
    else if (m_newer && !quiet)
        m_trouble = installed ? tr("%1 You still have the version from before, all of it.").arg(message) : message;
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
    if (turn->take(m_instance->instanceRoot(), this, [this] {
            begin();
        }))
        setStatus(tr("Waiting for the update that is running already…"));
}

QString ModrinthSharedSyncTask::halfWayText()
{
    return tr("A change to this instance's files stopped half way, and a file that has to go back is held by another program. Close what may be using it and "
              "try again: the files are put right first.");
}

bool ModrinthSharedSyncTask::settleEarlier(MinecraftInstance* instance)
{
    switch (ContentSwap::recover(instance->gameRoot())) {
        case ContentSwap::Recovered::Nothing:
            return true;
        case ContentSwap::Recovered::Stuck:
            return false;
        case ContentSwap::Recovered::Done:
            break;
    }
    // The list of what the instance is made of went back with the files; what was read of it before is not true now.
    if (auto* profile = instance->loadedPackProfile())
        (void)profile->reload(Net::Mode::Offline);
    return true;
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
    if (!settleEarlier(m_instance)) {
        m_mustNotPlay = halfWayText();
        softOrFail(halfWayText(), true);
        return;
    }
    // it may have been part of that
    if (auto back = ModrinthShared::Attachment::load(m_instance->instanceRoot()))
        m_attachment = *back;

    // Read now, because everything below depends on it: an unread list looks like vanilla, which would put
    // the mods in the wrong folders and record a game version that was never saved.
    if (QString error; !m_instance->loadedPackProfile(&error)) {
        softOrFail(tr("The instance's components could not be read, so the shared pack was not updated: %1").arg(error));
        return;
    }

    if (!ModrinthShared::isSignedIn()) {
        softOrFail(tr("You are signed out of Modrinth, which shared packs come through."));
        return;
    }
    setStatus(tr("Checking for shared pack updates…"));
    // The question waits for a renewal that is due: asked with the token it ends, it would be turned away.
    ModrinthShared::refreshSessionIfNeeded(this, [this] {
        if (!bailIfAborted())
            askLatest();
    });
}

void ModrinthSharedSyncTask::askLatest(bool again)
{
    ModrinthShared::getLatestVersion(this, m_attachment.id, [this, again, asked = ModrinthShared::token()](const ModrinthShared::Response& res) {
        if (bailIfAborted())
            return;
        if (res.ok) {
            if (std::exchange(m_attachment.ended, false))
                (void)m_attachment.save(m_instance->instanceRoot());
            PortalSocial::withLive(this, m_attachment, res.json.object(), [this](const QJsonObject& version, const QString& problem) {
                if (bailIfAborted())
                    return;
                if (version.isEmpty())
                    return softOrFail(problem);
                // On Play a world opened next would be missing what friends put in. Updated by hand, the window has shown
                // that they go.
                if (m_soft && version.value("portal_unsure").toBool()) {
                    m_newer = true;
                    softOrFail(PortalAccount::Service::available() && !PortalAccount::Service::get()->signedIn()
                                   ? tr("There is a newer version of this pack. Friends changed mods in the one you have, and only somebody signed in to Portal finds out whether those stay. Sign in, or update by hand.")
                                   : tr("There is a newer version of this pack, but Portal did not say in time whether the mods friends changed stay in it. It is tried again the next time you play."));
                    return;
                }
                onLatestVersion(version);
            });
            return;
        }
        if (res.status == 403 || res.status == 404 || res.status == 410) {
            accessOver();
            return;
        }
        if (res.status != 401) {
            softOrFail(res.error);
            return;
        }
        const auto over = [this, asked, error = res.error] {
            // Once for each sign-in that ends; the Friends page has the button for it all along.
            static QString s_said;
            if (std::exchange(s_said, asked) != asked)
                m_trouble = error;
            softOrFail(error, true);
        };
        if (again) {
            over();
            return;
        }
        ModrinthShared::sessionRefused(this, [this, over, error = res.error](ModrinthShared::Session session) {
            if (bailIfAborted())
                return;
            if (session == ModrinthShared::Session::Usable)
                askLatest(true);
            else if (session == ModrinthShared::Session::Over)
                over();
            else
                softOrFail(error);
        });
    });
}

void ModrinthSharedSyncTask::accessOver()
{
    const QString message = tr("This pack is not shared with you any more, or its owner took it down. It gets no more updates. You keep the instance and your worlds.");
    if (!std::exchange(m_attachment.ended, true)) {
        (void)m_attachment.save(m_instance->instanceRoot());
        m_trouble = message;
    }
    softOrFail(message, true);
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
    const QString live = version.value("portal_live").toString();
    if (remote == m_attachment.appliedVersion && live == PortalSocial::liveMark(m_attachment.live)) {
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
    if (m_confirmedVersion >= 0 && m_confirmedVersion != remote) {
        softOrFail(tr("The owner sent version %1 while you were looking at version %2. Have a look at the new one first.").arg(remote).arg(m_confirmedVersion), true);
        return;
    }
    if (m_confirmedLive && *m_confirmedLive != live) {
        softOrFail(tr("The pack changed again while you were looking. Have a look at what is new first."), true);
        return;
    }
    // Asked by hand it is offered again; Play leaves a version alone that was already turned down.
    if (m_soft && m_attachment.appliedVersion >= 0 && m_attachment.declinedVersion == remote && m_attachment.declinedLive == live) {
        m_declined = true;
        softOrFail(tr("Version %1 was left out, as you chose.").arg(remote), true);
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
        // Anything but a list would read as "none of these mods exist any more".
        if (!res.json.isArray()) {
            softOrFail(tr("Modrinth's answer about the mods of this pack made no sense."));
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
        if (!res.json.isArray()) {
            softOrFail(tr("Modrinth's answer about the mods of this pack made no sense."));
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
    m_uploadHashes.clear();
    m_metaServers.clear();
    m_crew.clear();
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
        if (res.ok) {
            const auto root = QJsonDocument::fromJson(res.body).object();
            if (root.isEmpty()) {
                softOrFail(tr("The owner's list of optional mods arrived damaged."));
                return;
            }
            m_uploadHashes = ModrinthShared::uploadHashes(res.body);
            static const QRegularExpression list(QStringLiteral("^[A-Za-z0-9_-]{16,64}$"));
            const QString crew = root.value("crew").toString();
            m_crew = list.match(crew).hasMatch() ? crew : QString();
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
        const QString folder = isDatapackOnly ? QStringLiteral("datapacks") : ModrinthShared::folderForType(projectType);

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
        target.rel = ModrinthShared::folderForType(fileType) + '/' + fileName;
        target.url = ext.value("url").toString();
        target.size = static_cast<qint64>(ext.value("file_size").toDouble(-1));
        target.source = "external";
        target.fileName = fileName;
        target.link = ModrinthShared::uploadLink(target.url);
        // The owner's Portal says what the bytes are, so a file that is here already is known although it was
        // uploaded anew. That is all it is used for: what arrives is hashed here, and asked about when it is new.
        target.said = m_uploadHashes.value(fileType + '/' + fileName);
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
    m_yours.clear();
    const bool firstInstall = m_attachment.appliedVersion < 0;
    if (!firstInstall) {
        for (const auto& target : m_targets) {
            const QString pretty = prettyBySource.value(target.source, QFileInfo(target.rel).fileName());
            if (!oldByRel.contains(target.rel))
                m_changeLog.append(tr("Added: %1").arg(pretty));
            else if (!target.sha1.isEmpty() && oldByRel.value(target.rel).sha1 != target.sha1)
                m_changeLog.append(tr("Updated: %1").arg(pretty));
        }
        for (const auto& old : m_attachment.managedFiles) {
            if (!targetRels.contains(old.rel))
                m_changeLog.append(tr("Removed: %1").arg(QFileInfo(old.rel).fileName()));
        }
    }
    if (missing > 0)
        m_yours.append(missing == 1 ? tr("Not there: 1 mod of this pack is not on Modrinth any more")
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
    if (m_swap->blocked()) {
        softOrFail(halfWayText(), true);
        return;
    }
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
            const bool sameByExternal = target.sha1.isEmpty() && haveOld &&
                                        (target.said.isEmpty() ? ModrinthShared::sameUpload(old, target.size, target.link) : old.sha1 == target.said);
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
    m_working = true;
    auto* watcher = new QFutureWatcher<QList<int>>(this);
    connect(watcher, &QFutureWatcher<QList<int>>::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_working = false;
        if (!bailIfAborted())
            download(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([kept, stop = m_stop] {
        QList<int> wanted;
        for (const Kept& one : kept) {
            if (*stop)
                break;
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
    connect(m_downloadJob.get(), &Task::failed, this, [this](const QString& reason) {
        qWarning().noquote() << "Shared pack update:" << reason;
        softOrFail(tr("Not every file arrived. Your connection or Modrinth stopped answering."));
    });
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
    m_looks++;
    for (const auto& old : std::as_const(m_attachment.managedFiles)) {
        question.idsBefore.insert(old.rel, old.modId);
        question.sha1Before.insert(old.rel, old.sha1);
    }
    for (const auto& target : std::as_const(m_targets)) {
        ModrinthShared::PackMod mod;
        mod.rel = target.rel;
        mod.arriving = !target.staged.isEmpty();
        mod.switchedOff = target.switchedOff;
        mod.external = target.source == QLatin1String("external");
        mod.path = mod.arriving ? target.staged : FS::PathCombine(question.gameRoot, target.rel) + (target.switchedOff ? ".disabled" : "");
        mod.modId = question.idsBefore.value(target.rel);
        question.mods.append(mod);
    }
    QString zip;
    if (!m_configBundleUrl.isEmpty()) {
        if (!m_unpacked)
            zip = FS::PathCombine(m_tempDir.path(), "configs.zip");
        question.configFolder = FS::PathCombine(m_tempDir.path(), "config");
    }
    setStatus(tr("Checking the new files…"));
    setProgress(0, 0);
    m_working = true;

    using Answer = std::optional<ModrinthShared::SettleAnswer>;
    auto* watcher = new QFutureWatcher<Answer>(this);
    connect(watcher, &QFutureWatcher<Answer>::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_working = false;
        if (bailIfAborted())
            return;
        const Answer answer = watcher->result();
        if (answer) {
            m_unpacked = true;
            settled(*answer);
        } else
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
    // What the player had switched off stays off, whatever its file is called now.
    for (const QString& rel : answer.keepOff) {
        const auto target = std::find_if(m_targets.begin(), m_targets.end(), [&rel](const TargetFile& one) { return one.rel == rel; });
        if (target == m_targets.end() || !m_swap->landAs(rel, rel + ".disabled")) {
            softOrFail(tr("The folder of this instance cannot be written to."));
            return;
        }
        target->switchedOff = true;
        target->staged += ".disabled";
        m_yours.append(tr("Still off: %1, which you switched off").arg(target->fileName));
    }
    // The owner's own files have no version to compare, so it is only known now which of them are different.
    if (m_attachment.appliedVersion >= 0) {
        for (const auto& old : std::as_const(m_attachment.managedFiles)) {
            const auto target = std::find_if(m_targets.cbegin(), m_targets.cend(), [&old](const TargetFile& one) { return one.rel == old.rel; });
            if (target != m_targets.cend() && target->sha1.isEmpty() && answer.unverified.contains(old.rel)) {
                if (const QString line = tr("Updated: %1").arg(target->fileName); !m_changeLog.contains(line))
                    m_changeLog.append(line);
            }
        }
    }
    // A file the owner uploaded is the one thing in a pack Modrinth cannot vouch for: no project page, no hash anybody
    // could look up. It is asked about whenever its content is new here, also under a name that was there before, and so
    // are the owner's settings. And nothing of the player's own makes room without them knowing beforehand.
    ModrinthShared::PackQuestion question;
    question.changes = m_changeLog;
    QSet<QString> asks;
    for (const QString& rel : answer.unverified) {
        question.files.append(QFileInfo(rel).fileName());
        asks.insert("file:" + rel + ':' + answer.sha1s.value(rel));
    }
    for (const auto& config : answer.configs) {
        const bool over = config.choice == ModrinthShared::ConfigChoice::PackOverOwn;
        if (!over && config.choice != ModrinthShared::ConfigChoice::Pack)
            continue;
        question.settings++;
        question.ownSettings += over ? 1 : 0;
        asks.insert((over ? "over:" : "settings:") + config.rel + ':' + config.sha1);
    }
    for (const QString& rel : answer.own) {
        question.own.append(QFileInfo(rel).fileName());
        asks.insert("own:" + rel);
    }
    for (const auto& own : answer.doubles) {
        question.doubles.append(own.name);
        asks.insert("double:" + own.rel);
    }
    const auto goOn = [this] { adoptOwnerIcon([this] { keepWorlds([this] { swapIn(); }); }); };
    if (m_agreed.contains(asks)) {
        goOn();
        return;
    }
    askFirst(question, [this, asks, goOn] {
        m_agreed.unite(asks);
        goOn();
    });
}

// Everything has been fetched by now, but only to one side, where nothing runs it.
void ModrinthSharedSyncTask::askFirst(const ModrinthShared::PackQuestion& question, std::function<void()> yes)
{
    const auto declined = [this] {
        m_declined = true;
        m_attachment.declinedVersion = m_remoteVersion.value("version").toInt(-1);
        m_attachment.declinedLive = m_remoteVersion.value("portal_live").toString();
        (void)m_attachment.save(m_instance->instanceRoot());
        softOrFail(m_attachment.appliedVersion < 0 ? tr("The pack was not installed.") : tr("Update skipped - the shared pack was left at version %1.").arg(m_attachment.appliedVersion),
                   true);
    };
    if (m_asker) {
        m_askPending = true;
        QPointer<ModrinthSharedSyncTask> self(this);
        m_asker(question, [self, yes = std::move(yes), declined](bool take) {
            if (!self || !self->m_askPending)
                return;
            self->m_askPending = false;
            if (self->bailIfAborted())
                return;
            take ? yes() : declined();
        });
        return;
    }
    QString text = question.title() + "\n\n" + question.detail();
    if (const QStringList lines = question.lines(); !lines.isEmpty())
        text += "\n\n" + lines.join('\n');
    if (!question.changes.isEmpty())
        text += "\n\n" + tr("Full change list:\n%1").arg(question.changes.join('\n'));
    QMessageBox confirm(QMessageBox::Question, m_instance->name(), text, QMessageBox::Yes | QMessageBox::No,
                        QApplication::activeWindow());
    confirm.setTextFormat(Qt::PlainText);
    // Cancelled from elsewhere while this is open: it ends once the box is closed, not under it.
    m_working = true;
    const int said = confirm.exec();
    m_working = false;
    if (bailIfAborted())
        return;
    if (said == QMessageBox::Yes)
        yes();
    else
        declined();
}

void ModrinthSharedSyncTask::keepWorlds(std::function<void()> next)
{
    const QString wanted = m_remoteVersion.value("game_version").toString();
    auto* profile = m_instance->loadedPackProfile();
    const QString saves = FS::PathCombine(m_instance->gameRoot(), "saves");
    // Another Minecraft, another loader, or a mod that goes for good: a world opened without what it is made of
    // loses that part of itself, and the old version of the pack does not bring it back.
    const QString loader = m_remoteVersion.value("loader").toString();
    const bool otherGame = profile && !wanted.isEmpty() && profile->getComponentVersion("net.minecraft") != wanted;
    const bool otherLoader = profile && (loaderUids().contains(loader) ? !profile->getComponent(loaderUids().value(loader))
                                                                       : loader == QLatin1String("vanilla") && std::any_of(loaderUids().cbegin(), loaderUids().cend(), [profile](const QString& uid) {
                                                                             return profile->getComponent(uid) != nullptr;
                                                                         }));
    if (m_attachment.appliedVersion < 0 || !(otherGame || otherLoader || !m_settled.gone.isEmpty()) || !QDir(saves).exists()) {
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
            softOrFail(tr("This update changes what your worlds are made of, and they could not be copied first: %1").arg(result.errors.first()));
            return;
        }
        const QString line = result.backedUp == 1 ? tr("Copied your world first") : tr("Copied your %1 worlds first").arg(result.backedUp);
        if (result.backedUp > 0 && !m_yours.contains(line))
            m_yours.append(line);
        next();
    });
    watcher->setFuture(QtConcurrent::run([root = m_instance->instanceRoot(), saves, keep = m_instance->settings()->get("WorldBackupKeep").toInt()] {
        return WorldBackup::backupChangedWorlds(root, saves, keep);
    }));
}

void ModrinthSharedSyncTask::swapIn()
{
    // Whoever copies or packs this instance right now gets the version it began with, whole.
    if (FolderSwap::beingRead(m_instance->instanceRoot())) {
        setStatus(tr("Waiting for a copy of the instance to finish"));
        QTimer::singleShot(1000, this, [this] {
            if (!bailIfAborted())
                swapIn();
        });
        return;
    }
    if (bailIfAborted())
        return;
    if (m_instance->isRunning()) {
        softOrFail(tr("The game is running. The update goes in the next time you start it."), true);
        return;
    }
    // The player was at their files while they were being asked, or while the worlds were copied: looked at again.
    if (!ModrinthShared::stillSo(m_instance->gameRoot(), m_settled)) {
        if (m_looks < 6)
            settle();
        else
            softOrFail(tr("The files of this instance keep changing. Close the program that has them open, then update again."));
        return;
    }
    // Something of the player's that the owner's takes the place of is put away, not lost.
    const auto putAway = [this](const QString& rel, const QString& kept) {
        const QString place = FS::PathCombine(m_instance->gameRoot(), rel);
        const QString file = QFile::exists(place) ? place : place + ".disabled";
        const QString copy = FS::PathCombine(m_instance->instanceRoot(), "backups/shared-configs", QString::number(std::max(0, m_attachment.appliedVersion)), kept);
        if (StoreFiles::sameBytes(file, copy))
            return true;
        QFile::remove(copy);
        return FS::ensureFilePathExists(copy) && QFile::copy(file, copy);
    };
    for (const QString& rel : std::as_const(m_settled.own)) {
        if (!putAway(rel, rel)) {
            softOrFail(tr("Your own version of %1 could not be put away first.").arg(QFileInfo(rel).fileName()));
            return;
        }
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
        if (config.choice == ModrinthShared::ConfigChoice::PackOverOwn && !putAway(rel, config.rel)) {
            softOrFail(tr("Your own version of %1 could not be put away first.").arg(config.rel));
            return;
        }
    }
    for (auto it = m_leaving.cbegin(); it != m_leaving.cend(); ++it) {
        if (m_settled.keep.contains(it.key()))
            continue;
        // Both names there: the one that is off is a copy the player put aside.
        m_swap->remove(QFile::exists(FS::PathCombine(m_instance->gameRoot(), it.key())) ? it.key() : it.key() + ".disabled");
    }
    for (const QString& rel : std::as_const(m_otherNames))
        m_swap->remove(rel);
    for (const auto& own : std::as_const(m_settled.doubles))
        m_swap->rename(own.rel, freeOffName(m_instance->gameRoot(), own.rel));

    // Which version this is goes in with its files, and back with them.
    m_swap->alongside(QStringLiteral("mmc-pack.json"));
    m_swap->alongside(QFileInfo(ModrinthShared::Attachment::filePath(m_instance->instanceRoot())).fileName());

    QString file;
    const auto trouble = m_swap->apply(&file);
    file = QFileInfo(file).fileName();
    switch (trouble) {
        case ContentSwap::Trouble::None:
            break;
        case ContentSwap::Trouble::InUse:
            softOrFail(tr("%1 is in use by another program, so nothing was changed.").arg(file));
            return;
        case ContentSwap::Trouble::Gone:
            softOrFail(tr("%1 was fetched and is not there any more. A virus scanner may have taken it.").arg(file));
            return;
        case ContentSwap::Trouble::CannotWrite:
            softOrFail(tr("The folder of this instance cannot be written to. The drive may be full."));
            return;
        case ContentSwap::Trouble::HalfWay:
            softOrFail(halfWayText(), true);
            return;
    }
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
            m_yours.append(own == 1 ? tr("Kept: 1 config file you changed yourself") : tr("Kept: %1 config files you changed yourself").arg(own));
        // From before Portal noted what the pack wrote, these can be all of them.
        if (over.size() > 3)
            m_yours.append(tr("%1 config files now have the owner's settings; what you had is in this instance's backups folder").arg(over.size()));
        else
            for (const QString& rel : std::as_const(over))
                m_yours.append(tr("%1 now has the owner's settings; yours is in this instance's backups folder").arg(rel));
        for (const QString& rel : std::as_const(m_settled.keep))
            m_yours.append(tr("Kept: %1, which you changed yourself").arg(QFileInfo(rel).fileName()));
    }
    for (const QString& rel : std::as_const(m_settled.own))
        m_yours.append(tr("%1 is the owner's now; yours is in this instance's backups folder").arg(QFileInfo(rel).fileName()));
    if (!m_settled.refused.isEmpty())
        m_yours.append(m_settled.refused.size() == 1 ? tr("Left out: %1, which is not a settings file").arg(m_settled.refused.first())
                                                     : tr("Left out: %1 files among the settings that are not settings").arg(m_settled.refused.size()));
    for (const auto& own : std::as_const(m_settled.doubles))
        m_yours.append(tr("Switched off your own copy of %1, because the pack has it too").arg(own.name));
    finish();
}

void ModrinthSharedSyncTask::adoptOwnerIcon(std::function<void()> next)
{
    if (std::exchange(m_iconAsked, true)) {
        next();
        return;
    }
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

    m_attachment.crew = m_crew;
    m_attachment.packLoader = m_remoteVersion.value("loader").toString() + '/' + m_remoteVersion.value("loader_version").toString();

    // Update Minecraft / loader versions if the owner changed them.
    const QString gameVersion = m_remoteVersion.value("game_version").toString();
    const QString loader = m_remoteVersion.value("loader").toString();
    const QString loaderVersion = m_remoteVersion.value("loader_version").toString();
    auto profile = m_instance->loadedPackProfile();
    if (!profile) {
        goBack(tr("The instance's components could not be read."));
        return;
    }
    if (!gameVersion.isEmpty() && profile->getComponentVersion("net.minecraft") != gameVersion) {
        m_changeLog.append(tr("Minecraft: %1 to %2").arg(profile->getComponentVersion("net.minecraft"), gameVersion));
        profile->setComponentVersion("net.minecraft", gameVersion, true);
    }
    if (loaderUids().contains(loader) && !loaderVersion.isEmpty()) {
        const QString uid = loaderUids().value(loader);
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
            for (auto it = loaderUids().constBegin(); it != loaderUids().constEnd(); ++it) {
                if (it.value() != uid && profile->getComponent(it.value()))
                    profile->remove(it.value());
            }
            profile->setComponentVersion(uid, loaderVersion, true);
            m_changeLog.append(tr("Loader switched to %1 %2").arg(loader, loaderVersion));
        }
    } else if (loader == QLatin1String("vanilla")) {
        for (const QString& uid : loaderUids()) {
            if (profile->getComponent(uid) && profile->remove(uid))
                m_changeLog.append(tr("Mod loader removed: the pack has no mods any more"));
        }
    }
    profile->saveNow();
    if (!recorded()) {
        // Tries the write once more, and otherwise reads what is there.
        (void)profile->reload(Net::Mode::Offline);
        if (!recorded()) {
            goBack(tr("The new version could not be written down."));
            return;
        }
    }

    m_changeLog = m_yours + m_changeLog;
    m_attachment.appliedVersion = m_remoteVersion.value("version").toInt(-1);
    m_attachment.declinedVersion = -1;
    m_attachment.declinedLive.clear();
    m_attachment.live = m_remoteVersion.value("portal_live_items").toArray();
    if (!m_changeLog.isEmpty()) {
        m_attachment.lastChangeLog = m_changeLog;
        m_attachment.lastChangeVersion = m_attachment.appliedVersion;
    }
    if (!m_attachment.save(m_instance->instanceRoot()) || !m_swap->keep()) {
        goBack(tr("The new version could not be written down."));
        return;
    }
    m_updated = true;
    setStatus(tr("Shared pack updated to version %1.").arg(m_attachment.appliedVersion));
    emitSucceeded();
}

bool ModrinthSharedSyncTask::recorded() const
{
    QFile file(FS::PathCombine(m_instance->instanceRoot(), "mmc-pack.json"));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QHash<QString, QString> versions;
    for (const auto& value : QJsonDocument::fromJson(file.readAll()).object().value("components").toArray())
        versions.insert(value.toObject().value("uid").toString(), value.toObject().value("version").toString());
    const QString game = m_remoteVersion.value("game_version").toString();
    const QString uid = loaderUids().value(m_remoteVersion.value("loader").toString());
    const QString loader = m_remoteVersion.value("loader_version").toString();
    return (game.isEmpty() || versions.value("net.minecraft") == game) && (uid.isEmpty() || loader.isEmpty() || versions.value(uid) == loader);
}

void ModrinthSharedSyncTask::goBack(const QString& message)
{
    const bool back = settleEarlier(m_instance);
    // keep() may have put the files back itself, and then nobody has read the list again
    if (auto* profile = back ? m_instance->loadedPackProfile() : nullptr)
        (void)profile->reload(Net::Mode::Offline);
    if (auto before = ModrinthShared::Attachment::load(m_instance->instanceRoot()))
        m_attachment = *before;
    m_changeLog.clear();
    if (!back)
        m_mustNotPlay = halfWayText();
    softOrFail(back ? message : halfWayText(), !back);
}
