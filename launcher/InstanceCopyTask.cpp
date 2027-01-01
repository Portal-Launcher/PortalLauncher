#include "InstanceCopyTask.h"
#include <QDebug>
#include <QDir>
#include <memory>
#include "FileSystem.h"
#include "Filter.h"
#include "NullInstance.h"
#include "crashfix/CrashBook.h"
#include "crashfix/ModHold.h"
#include "minecraft/InstanceReady.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "settings/INISettingsObject.h"
#include "tasks/Task.h"
#include "tasks/WorkerTask.h"
#include "portalsocial/HelpNotes.h"
#include "portalsocial/RunNotes.h"

// The lock belongs to the game that has the world open, and cannot be read meanwhile.
static const QString OpenWorldLock = QStringLiteral("[\\\\/]session\\.lock$");
// Worlds kept going with friends belong to the instance they were shared from. A copy of one would only be dead weight:
// Portal tells it apart by its key, and nobody could play it.
static const QString SharedWorlds = QStringLiteral("^shared-worlds(?:[\\\\/]|$)");

InstanceCopyTask::InstanceCopyTask(BaseInstance* origInstance, const InstanceCopyPrefs& prefs)
    : m_origInstance(origInstance)
    , m_keepPlaytime(prefs.keepPlaytime)
    , m_useLinks(prefs.useSymLinks)
    , m_useHardLinks(prefs.linkRecursively && prefs.useHardLinks)
    , m_copySaves(prefs.linkRecursively && prefs.dontLinkSaves && prefs.copySaves)
    , m_linkRecursively(prefs.linkRecursively)
    , m_useClone(prefs.useClone)
{
    QString filters = OpenWorldLock + QLatin1Char('|') + SharedWorlds;
    if (const QString chosen = prefs.getSelectedFiltersAsRegex(); !chosen.isEmpty())
        filters += "|" + chosen;
    if (m_useLinks || m_useHardLinks)
        filters += "|instance.cfg";
    // These are copied by themselves: linked as well, each world would stand in the way of its own copy.
    if (m_copySaves && (m_useLinks || m_useHardLinks))
        filters += "|^[.]?minecraft/saves/";

    qDebug() << "CopyFilters:" << filters;

    // FIXME: get this from the original instance type...
    m_matcher = Filters::regexp(QRegularExpression(filters, QRegularExpression::CaseInsensitiveOption));
}

// A test of a pack never has a world of it, so it doesn't get the backups of those either.
void InstanceCopyTask::setTestNote(const QByteArray& note)
{
    m_testNote = note;
    if (!note.isEmpty())
        m_matcher = [chosen = m_matcher, worlds = Filters::regexp(QRegularExpression(QStringLiteral("^backups[\\\\/]worlds(?:[\\\\/]|$)"), QRegularExpression::CaseInsensitiveOption))](const QString& path) { return chosen(path) || worlds(path); };
}

void InstanceCopyTask::leaveOut(const QStringList& paths)
{
    QStringList ways;
    for (const QString& path : paths) {
        QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (QString& part : parts)
            part = QRegularExpression::escape(part);
        ways.append(parts.join(QStringLiteral("[\\\\/]")));
    }
    if (ways.isEmpty())
        return;
    m_matcher = [chosen = m_matcher, more = Filters::regexp(QRegularExpression(QStringLiteral("^(?:%1)(?:[\\\\/]|$)").arg(ways.join(QLatin1Char('|'))), QRegularExpression::CaseInsensitiveOption))](const QString& path) { return chosen(path) || more(path); };
}

namespace {
// Everything a copy needs, by value: the original can be removed and Portal closed while it is under way.
struct Copying {
    QString from;
    QString game;
    QString to;
    Filter matcher;
    bool useClone = false;
    bool useLinks = false;
    bool useHardLinks = false;
    bool copySaves = false;
    bool linkRecursively = false;
};

bool copyInstance(const Copying& what, WorkerTask::Job& job)
{
    const auto stop = [&job] { return job.stopped(); };
    qint64 done = 0;
    qint64 total = 0;
    const auto oneMore = [&job, &done, &total] { job.progress(++done, total); };

    if (what.useClone) {
        FS::clone folderClone(what.from, what.to);
        folderClone.matcher(what.matcher).stopWhen(stop);
        folderClone(true);
        total = folderClone.totalCloned();
        QObject::connect(&folderClone, &FS::clone::fileCloned, &folderClone, oneMore);
        return folderClone();
    }
    if (what.useLinks || what.useHardLinks) {
        std::unique_ptr<FS::copy> savesCopy;
        const QString saves = FS::PathCombine(what.game, "saves");
        if (what.copySaves && QFileInfo(saves).isDir()) {
            // The game's folder is "minecraft" or ".minecraft". With one of each, only the first would be looked in.
            const QString stagingGame = FS::PathCombine(what.to, QDir(what.from).relativeFilePath(what.game));
            savesCopy = std::make_unique<FS::copy>(saves, FS::PathCombine(stagingGame, "saves"));
            savesCopy->keepFolderLinks(true).matcher(Filters::regexp(QRegularExpression(OpenWorldLock))).stopWhen(stop);
            (*savesCopy)(true);
            total = savesCopy->totalCopied();
        }
        FS::create_link folderLink(what.from, what.to);
        const int depth = what.linkRecursively ? -1 : 0;  // we need to at least link the top level instead of the instance folder
        folderLink.linkRecursively(true).setMaxDepth(depth).useHardLinks(what.useHardLinks).matcher(what.matcher).stopWhen(stop);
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
            if (what.useHardLinks) {
                return false;
            }
            qDebug() << "EXPECTED: Link failure, Windows requires permissions for symlinks";
            qDebug() << "attempting to run with privileges";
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
    FS::copy folderCopy(what.from, what.to);
    folderCopy.keepFolderLinks(true).matcher(what.matcher).stopWhen(stop);
    folderCopy(true);
    total = folderCopy.totalCopied();
    QObject::connect(&folderCopy, &FS::copy::fileCopied, &folderCopy, oneMore);
    return folderCopy();
}
}  // namespace

QStringList InstanceCopyTask::linkedFolders(const QString& gameRoot)
{
    QStringList out;
    const auto look = [&out](const QString& folder, const QString& before) {
        for (const QFileInfo& entry : QDir(folder).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name)) {
            if (entry.isSymLink())
                out.append(before + entry.fileName());
        }
    };
    look(gameRoot, {});
    if (!out.contains(QStringLiteral("saves")))
        look(FS::PathCombine(gameRoot, "saves"), QStringLiteral("saves/"));
    return out;
}

void InstanceCopyTask::executeTask()
{
    if (const QString held = InstanceReady::unsettled(m_origInstance); !held.isEmpty()) {
        emitFailed(held);
        return;
    }
    m_reading = std::make_unique<FolderSwap::Reading>(m_origInstance->instanceRoot());
    connect(this, &Task::finished, this, [this] { m_reading.reset(); });
    setStatus(tr("Copying instance %1").arg(m_origInstance->name()));

    m_origId = m_origInstance->id();
    m_origGameRoot = m_origInstance->gameRoot();
    const Copying what{ .from = m_origInstance->instanceRoot(),
                        .game = m_origGameRoot,
                        .to = m_stagingPath,
                        .matcher = m_matcher,
                        .useClone = m_useClone,
                        .useLinks = m_useLinks,
                        .useHardLinks = m_useHardLinks,
                        .copySaves = m_copySaves,
                        .linkRecursively = m_linkRecursively };
    m_copy.reset(new WorkerTask([what, failed = tr("Instance folder copy failed.")](WorkerTask::Job& job) -> Result<> {
        if (!copyInstance(what, job)) {
            return std::unexpected(failed);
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
    if (!m_testNote.isEmpty()) {
        if (const auto wrote = FS::write(ModrinthShared::testNotePath(m_stagingPath), m_testNote); !wrote) {
            emitFailed(tr("Portal could not write to the new instance. Check that the drive has room, then try again."));
            return;
        }
    }
    // Files that were being fetched for the original stay with it.
    if (const QString game = QDir(m_origInstance->instanceRoot()).relativeFilePath(m_origGameRoot); !game.startsWith(QLatin1String("..")))
        QDir(FS::PathCombine(m_stagingPath, game, ".portal-swap")).removeRecursively();
    // Nor does it go on with the original's half-done search for a broken mod.
    QFile::remove(ModHold::journalOf(m_stagingPath));
    // How the original ran says nothing about the copy.
    PortalSocial::RunNotes::forget(m_stagingPath);
    CrashBook::forget(m_stagingPath);
    // And what a friend changed there is undone there.
    PortalSocial::HelpNotes::forget(m_stagingPath);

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
    // They start the original, and would be deleted together with this one.
    inst->setShortcuts({});
    if (!m_keepPlaytime) {
        inst->resetTimePlayed();
    }
    // Nobody played a test yet, whenever the pack itself was played last.
    if (!m_testNote.isEmpty())
        inst->setLastLaunch(0);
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

    afterCopy();
}

bool InstanceCopyTask::abort()
{
    // Ends once the file it is at has been written: the folder is deleted right after.
    return m_copy && m_copy->abort();
}
