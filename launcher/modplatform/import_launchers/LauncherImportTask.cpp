// SPDX-License-Identifier: GPL-3.0-only
#include "LauncherImportTask.h"

#include <QDir>
#include <QThreadPool>
#include <QtConcurrentRun>

#include "FileSystem.h"
#include "NullInstance.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "modplatform/PackRecord.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "modplatform/technic/TechnicPackProcessor.h"
#include "onboarding/ImportCopy.h"
#include "settings/INISettingsObject.h"

namespace {

/** Files and folders no launcher's game directory needs carried across: they
 *  are either rebuilt by the launcher (versions, libraries, assets, natives)
 *  or private to the old one. Applied on top of the scanner's own excludes. */
const QStringList COMMON_EXCLUDES = {
    "versions", "libraries", "assets", "natives", "runtime", "logs", "crash-reports", "webcache", "webcache2",
    "launcher_profiles.json", "launcher_accounts.json", "launcher_settings.json", "launcher_ui_state.json",
    "launcher_msa_credentials.bin", "launcher_log.txt", "launcher_cef_log.txt", "launcher.log", "clientId.txt",
    "usercache.json", "usernamecache.json", "realms_persistence.json", ".mixin.out", ".fabric",
};

}  // namespace

QStringList LauncherImportTask::excludesFor(const LauncherImport::FoundInstance& found)
{
    if (found.isMultiMCFormat())
        return {};
    return COMMON_EXCLUDES + found.excludes;
}

bool LauncherImportTask::abort()
{
    if (!canAbort())
        return false;
    // The copy notices at the next file and the task ends then; ending it here
    // would let the staging folder be removed under a copy still writing to it.
    m_cancel = true;
    return true;
}

void LauncherImportTask::executeTask()
{
    setStatus(tr("Copying files from %1…").arg(m_found.launcherName()));
    setAbortable(true);

    m_copyFuture = QtConcurrent::run(QThreadPool::globalInstance(), [this] {
        Onboarding::CopyOptions options;
        options.excludedTopLevel = excludesFor(m_found);
        options.multiMCFormat = m_found.isMultiMCFormat();
        options.linkShared = m_linkShared;
        const QString from = m_found.isMultiMCFormat() ? m_found.instanceDir : m_found.gameDir;
        const QString to = m_found.isMultiMCFormat() ? m_stagingPath : FS::PathCombine(m_stagingPath, "minecraft");

        const qint64 total = Onboarding::measureTree(from, options.excludedTopLevel, options.multiMCFormat).bytes;
        QMetaObject::invokeMethod(this, [this, total] { setProgress(0, total); }, Qt::QueuedConnection);
        const Onboarding::CopyReport report = Onboarding::copyTree(
            from, to, options,
            // a progress step is posted for every half percent, not for every file
            [this, total, last = qint64(0)](qint64 done) mutable {
                if (done < total && done - last < total / 200)
                    return;
                last = done;
                QMetaObject::invokeMethod(this, [this, done, total] { setProgress(done, total); }, Qt::QueuedConnection);
            },
            m_cancel);
        m_storedBytes = report.copiedBytes;
        m_linkedBytes = report.linkedBytes;
        if (!report.ok && !report.cancelled)
            m_copyError = report.error;
        return report.ok;
    });
    connect(&m_copyFutureWatcher, &QFutureWatcher<bool>::finished, this, &LauncherImportTask::copyFinished);
    m_copyFutureWatcher.setFuture(m_copyFuture);
}

void LauncherImportTask::copyFinished()
{
    if (m_cancel) {
        emitAborted();
        return;
    }
    if (!m_copyFuture.result()) {
        emitFailed(m_copyError.isEmpty() ? tr("Some files could not be copied from %1.").arg(m_found.location()) : m_copyError);
        return;
    }
    setStatus(tr("Setting up the instance…"));
    setAbortable(false);
    if (m_found.isMultiMCFormat())
        finishMultiMC();
    else if (m_found.source == LauncherImport::Source::Technic)
        finishTechnic();
    else
        finishGeneric();
}

void LauncherImportTask::finishTechnic()
{
    // Technic packs carry their own version.json (and often a modpack.jar);
    // the same processor the Technic zip import uses turns that into
    // components, so an imported pack is set up exactly like a fresh one.
    m_technicProcessor.reset(new Technic::TechnicPackProcessor());
    connect(m_technicProcessor.get(), &Technic::TechnicPackProcessor::succeeded, this, &LauncherImportTask::emitSucceeded);
    connect(m_technicProcessor.get(), &Technic::TechnicPackProcessor::failed, this, &LauncherImportTask::emitFailed);
    m_technicProcessor->run(m_globalSettings, name(), m_instIcon, m_stagingPath);
}

void LauncherImportTask::finishMultiMC()
{
    // A copied share attachment would make this instance claim membership of
    // the original's shared pack; it has to start unshared.
    ModrinthShared::Attachment::remove(m_stagingPath);

    auto instanceSettings = std::make_unique<INISettingsObject>(FS::PathCombine(m_stagingPath, "instance.cfg"));
    NullInstance instance(m_globalSettings, std::move(instanceSettings), m_stagingPath);
    instance.setName(name());
    // The one it was copied from is still there, with its own shortcuts. They are not this one's to delete.
    instance.regenerateUuid();
    instance.setShortcuts({});
    if (m_instIcon != "default")
        instance.setIconKey(m_instIcon);
    emitSucceeded();
}

void LauncherImportTask::finishGeneric()
{
    auto instanceSettings = std::make_unique<INISettingsObject>(FS::PathCombine(m_stagingPath, "instance.cfg"));
    MinecraftInstance instance(m_globalSettings, std::move(instanceSettings), m_stagingPath);
    {
        SettingsObject::Lock lock(instance.settings());
        instance.settings()->set("InstanceType", "OneSix");

        auto components = instance.getPackProfile();
        components->buildingFromScratch();
        components->setComponentVersion("net.minecraft", m_found.mcVersion, true);
        if (!m_found.loaderUid.isEmpty() && !m_found.loaderVersion.isEmpty())
            components->setComponentVersion(m_found.loaderUid, m_found.loaderVersion, true);
        components->saveNow();

        instance.setName(name());
        if (m_instIcon != "default")
            instance.setIconKey(m_instIcon);

        // Still the pack it was: it is offered its updates, and what the player added is told from what came with it.
        if (m_found.hasPack()) {
            instance.setManagedPack(m_found.packType, m_found.packId, m_found.packName.isEmpty() ? m_found.name : m_found.packName,
                                    m_found.packVersionId, m_found.packVersion);
            if (!m_found.packManifest.isEmpty())
                PackRecord::takeManifest(m_found.packManifest, m_stagingPath);
        }
        // Hours from before Portal count, and what was played last is still what was played last.
        if (m_found.playedSeconds > 0)
            instance.settings()->set("totalTimePlayed", m_found.playedSeconds);
        if (m_found.lastPlayed > 0)
            instance.settings()->set("lastLaunchTime", m_found.lastPlayed);
    }
    emitSucceeded();
}
