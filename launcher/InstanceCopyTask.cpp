#include "InstanceCopyTask.h"
#include <QDebug>
#include <memory>
#include "FileSystem.h"
#include "Filter.h"
#include "NullInstance.h"
#include "crashfix/ModHold.h"
#include "minecraft/InstanceReady.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "settings/INISettingsObject.h"
#include "tasks/Task.h"
#include "tasks/WorkerTask.h"

InstanceCopyTask::InstanceCopyTask(BaseInstance* origInstance, const InstanceCopyPrefs& prefs)
    : m_origInstance(origInstance)
    , m_keepPlaytime(prefs.keepPlaytime)
    , m_useLinks(prefs.useSymLinks)
    , m_useHardLinks(prefs.linkRecursively && prefs.useHardLinks)
    , m_copySaves(prefs.linkRecursively && prefs.dontLinkSaves && prefs.copySaves)
    , m_linkRecursively(prefs.linkRecursively)
    , m_useClone(prefs.useClone)
{
    QString filters = prefs.getSelectedFiltersAsRegex();
    if (m_useLinks || m_useHardLinks) {
        if (!filters.isEmpty())
            filters += "|";
        filters += "instance.cfg";
    }

    qDebug() << "CopyFilters:" << filters;

    if (!filters.isEmpty()) {
        // Set regex filter:
        // FIXME: get this from the original instance type...
        QRegularExpression regexp(filters, QRegularExpression::CaseInsensitiveOption);
        m_matcher = Filters::regexp(regexp);
    }
}

void InstanceCopyTask::executeTask()
{
    if (const QString held = InstanceReady::unsettled(m_origInstance); !held.isEmpty()) {
        emitFailed(held);
        return;
    }
    setStatus(tr("Copying instance %1").arg(m_origInstance->name()));

    m_origId = m_origInstance->id();
    m_origGameRoot = m_origInstance->gameRoot();
    // Everything the copy needs, by value: the original can be removed and Portal closed while it is under way.
    m_copy.reset(new WorkerTask([from = m_origInstance->instanceRoot(), game = m_origGameRoot, to = m_stagingPath,
                                 matcher = m_matcher, useClone = m_useClone, useLinks = m_useLinks, useHardLinks = m_useHardLinks,
                                 copySaves = m_copySaves, linkRecursively = m_linkRecursively](WorkerTask::Job& job) -> Result<> {
        const bool whole = [&] {
            const auto stop = [&job] { return job.stopped(); };
            qint64 done = 0;
            qint64 total = 0;
            const auto oneMore = [&job, &done, &total] { job.progress(++done, total); };

            if (useClone) {
                FS::clone folderClone(from, to);
                folderClone.matcher(matcher).stopWhen(stop);
                folderClone(true);
                total = folderClone.totalCloned();
                QObject::connect(&folderClone, &FS::clone::fileCloned, &folderClone, oneMore);
                return folderClone();
            }
            if (useLinks || useHardLinks) {
                std::unique_ptr<FS::copy> savesCopy;
                if (copySaves) {
                    const QFileInfo mcDir(FS::PathCombine(to, "minecraft"));
                    const QFileInfo dotMCDir(FS::PathCombine(to, ".minecraft"));
                    const QString stagingGame = dotMCDir.exists() && !mcDir.exists() ? dotMCDir.filePath() : mcDir.filePath();

                    savesCopy = std::make_unique<FS::copy>(FS::PathCombine(game, "saves"), FS::PathCombine(stagingGame, "saves"));
                    savesCopy->stopWhen(stop);
                    (*savesCopy)(true);
                    total = savesCopy->totalCopied();
                }
                FS::create_link folderLink(from, to);
                const int depth = linkRecursively ? -1 : 0;  // we need to at least link the top level instead of the instance folder
                folderLink.linkRecursively(true).setMaxDepth(depth).useHardLinks(useHardLinks).matcher(matcher).stopWhen(stop);
                folderLink(true);
                total += folderLink.totalToLink();
                if (savesCopy) {
                    QObject::connect(savesCopy.get(), &FS::copy::fileCopied, savesCopy.get(), oneMore);
                }
                QObject::connect(&folderLink, &FS::create_link::fileLinked, &folderLink, oneMore);

                if (!folderLink()) {
                    if (job.stopped()) {
                        return false;
                    }
#if defined Q_OS_WIN32
                    if (useHardLinks) {
                        return false;
                    }
                    qDebug() << "EXPECTED: Link failure, Windows requires permissions for symlinks";
                    qDebug() << "attempting to run with privelage";
                    if (!folderLink.runPrivilegedAndWait()) {
                        return false;
                    }
#else
                    qDebug() << "Link Failed!" << folderLink.getOSError().value() << folderLink.getOSError().message().c_str();
                    return false;
#endif
                }
                return !savesCopy || (*savesCopy)();
            }
            FS::copy folderCopy(from, to);
            folderCopy.matcher(matcher).stopWhen(stop);
            folderCopy(true);
            total = folderCopy.totalCopied();
            QObject::connect(&folderCopy, &FS::copy::fileCopied, &folderCopy, oneMore);
            return folderCopy();
        }();
        if (!whole) {
            return std::unexpected(InstanceCopyTask::tr("Instance folder copy failed."));
        }
        return {};
    }));
    connect(m_copy.get(), &Task::succeeded, this, &InstanceCopyTask::copyFinished);
    connect(m_copy.get(), &Task::failed, this, &InstanceCopyTask::emitFailed);
    connect(m_copy.get(), &Task::aborted, this, &InstanceCopyTask::emitAborted);
    connect(m_copy.get(), &Task::progress, this, &InstanceCopyTask::setProgress);
    setAbortable(true);
    m_copy->start();
}

void InstanceCopyTask::copyFinished()
{
    // A copy is a brand new instance, not a second face of the original's
    // shared pack. Leaving the attachment behind would make the copy claim the
    // original's share: it would show as shared, push or pull the original's
    // files on launch, and "Stop sharing" on it would delete the real share.
    ModrinthShared::Attachment::remove(m_stagingPath);
    // Nor does it go on with the original's half-done search for a broken mod.
    QFile::remove(ModHold::journalOf(m_stagingPath));

    auto instanceSettings = std::make_unique<INISettingsObject>(FS::PathCombine(m_stagingPath, "instance.cfg"));
    if (!instanceSettings->isRead()) {
        // Its name and its own identity would go nowhere, and the copy would be a second face of the original.
        emitFailed(tr("The settings of the copy could not be read. Another program may have them open; try again in a moment."));
        return;
    }

    BaseInstance* inst(new NullInstance(m_globalSettings, std::move(instanceSettings), m_stagingPath));
    inst->setName(name());
    inst->setIconKey(m_instIcon);
    inst->regenerateUuid();
    if (!m_keepPlaytime) {
        inst->resetTimePlayed();
    }
    if (m_useLinks) {
        inst->addLinkedInstanceId(m_origId);
        auto allowedSymlinksFile = QFileInfo(FS::PathCombine(inst->gameRoot(), "allowed_symlinks.txt"));

        QByteArray allowedSymlinks;
        if (allowedSymlinksFile.exists()) {
            auto res = FS::read(allowedSymlinksFile.filePath());
            if (!res) {
                qCritical() << "Failed to read symlink" << res.error();
            } else {
                allowedSymlinks.append(res.value());
                if (allowedSymlinks.right(1) != "\n") {
                    allowedSymlinks.append("\n");  // we want to be on a new line
                }
            }
        }
        allowedSymlinks.append(m_origGameRoot.toUtf8());
        allowedSymlinks.append("\n");
        if (allowedSymlinksFile.isSymLink()) {
            FS::deletePath(
                allowedSymlinksFile
                    .filePath());  // we dont want to modify the original. also make sure the resulting file is not itself a link.
        }

        auto res = FS::write(allowedSymlinksFile.filePath(), allowedSymlinks);
        if (!res) {
            qCritical() << "Failed to write symlink :" << res.error();
        }
    }

    emitSucceeded();
}

bool InstanceCopyTask::abort()
{
    // Ends once the file it is at has been written: the folder is deleted right after.
    return m_copy && m_copy->abort();
}
