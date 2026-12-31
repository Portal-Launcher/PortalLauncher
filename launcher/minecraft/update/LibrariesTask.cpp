#include "LibrariesTask.h"

#include <QDir>
#include <QFileInfo>

#include "FileSystem.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/update/FileCheckTask.h"
#include "net/HttpMetaCache.h"

#include "Application.h"

namespace {

QList<LibraryPtr> sharedLibraries(const LaunchProfile& profile)
{
    QList<LibraryPtr> pool;
    pool.append(profile.getLibraries());
    pool.append(profile.getNativeLibraries());
    pool.append(profile.getMavenFiles());
    for (const auto& agent : profile.getAgents()) {
        pool.append(agent.library);
    }
    pool.append(profile.getMainJar());
    return pool;
}

}  // namespace

LibrariesTask::LibrariesTask(MinecraftInstance* inst)
{
    m_inst = inst;
}

QList<GameFiles::Wanted> LibrariesTask::wantedFiles(MinecraftInstance* inst)
{
    const auto profile = inst->getPackProfile()->getProfile();
    auto* metacache = APPLICATION->metacache();
    const LibraryPtr mainJar = profile->getMainJar();

    QList<GameFiles::Wanted> out;
    auto addPool = [&](const QList<LibraryPtr>& pool, const QString& localPath) {
        for (const LibraryPtr& lib : pool) {
            if (!lib)
                continue;
            for (const Library::RemoteFile& file : lib->getFiles(inst->runtimeContext())) {
                GameFiles::Wanted wanted;
                wanted.kind = lib == mainJar ? GameFiles::Kind::Game : GameFiles::Kind::Library;
                const QString storage = FS::RemoveInvalidPathChars(file.storage);
                const QString fileName = QFileInfo(storage).fileName();
                wanted.name = lib == mainJar ? tr("Minecraft %1").arg(profile->getMinecraftVersion()) : fileName;
                if (lib->isLocal()) {
                    // Put there by hand, so there is nothing to compare it with.
                    wanted.path = FS::PathCombine(localPath, fileName);
                    out.append(wanted);
                    continue;
                }
                wanted.record = storage;
                wanted.url = file.url;
                wanted.path = FS::PathCombine(metacache->getBasePath("libraries"), storage);
                // One that is asked for anew on every start may differ from its description.
                if (!lib->isAlwaysStale()) {
                    wanted.sha1 = file.sha1;
                    if (file.size > 0)
                        wanted.size = file.size;
                    if (wanted.sha1.isEmpty()) {
                        if (const auto entry = metacache->getEntry("libraries", storage))
                            wanted.md5 = entry->getMD5Sum();
                    }
                }
                out.append(wanted);
            }
        }
    };
    addPool(sharedLibraries(*profile), inst->getLocalLibraryPath());
    addPool(profile->getJarMods(), inst->jarModsDir());
    return out;
}

QString LibrariesTask::stuckReason(const QStringList& paths)
{
    if (paths.isEmpty())
        return {};
    // Where it is, in full: that is what finds the program that holds it.
    QStringList shown;
    for (const QString& path : paths.mid(0, 3))
        shown.append(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()));
    if (paths.size() == 1) {
        return tr("A damaged game file could not be replaced: %1. Most often another program has it open. Close any other game or "
                  "program that may be using it, then try again.")
            .arg(shown.first());
    }
    QString list = shown.join(QStringLiteral(", "));
    if (paths.size() > shown.size())
        list = tr("%1 and %2 more").arg(list, QString::number(paths.size() - shown.size()));
    return tr("%1 damaged game files could not be replaced: %2. Most often another program has them open. Close any other game or "
              "program that may be using them, then try again.")
        .arg(QString::number(paths.size()), list);
}

void LibrariesTask::executeTask()
{
    const GameFiles::Depth depth = m_inst->fileCheckDepth();
    setStatus(depth == GameFiles::Depth::Full ? tr("Checking the game files...") : tr("Downloading required library files..."));
    m_check.reset(new FileCheckTask(
        [files = wantedFiles(m_inst), depth](const GameFiles::Step& step) { return GameFiles::check(files, depth, step); }));
    connect(m_check.get(), &Task::succeeded, this, &LibrariesTask::filesChecked);
    connect(m_check.get(), &Task::aborted, this, &LibrariesTask::emitAborted);
    connect(m_check.get(), &Task::progress, this, &LibrariesTask::progress);
    m_check->start();
}

void LibrariesTask::filesChecked()
{
    // Missing files are noticed below as they always were; damaged ones have to go first, or they count as there.
    QList<GameFiles::Finding> bad;
    for (const GameFiles::Finding& finding : m_check->findings()) {
        if (finding.file.record.isEmpty())
            continue;
        qInfo() << m_inst->name() << (finding.trouble == GameFiles::Trouble::Missing ? "is missing" : "has a damaged") << finding.file.path;
        bad.append(finding);
    }
    // One that will not go is still there and still damaged. Nothing downloads over it, so going on would call
    // the game repaired and start it on the very file that is broken.
    const QStringList stuck = GameFiles::removeDamaged(bad);
    if (!stuck.isEmpty()) {
        for (const QString& path : stuck)
            qWarning() << "Could not replace the damaged file" << path << "because something is using it";
        m_failFix = QStringLiteral("files");
        emitFailed(stuckReason(stuck));
        return;
    }
    m_inst->filesReplaced(static_cast<int>(bad.size()));

    setStatus(tr("Downloading required library files..."));
    qDebug() << m_inst->name() << ": downloading libraries";
    MinecraftInstance* inst = (MinecraftInstance*)m_inst;

    // Build a list of URLs that will need to be downloaded.
    auto components = inst->getPackProfile();
    auto profile = components->getProfile();

    NetJob::Ptr job{ new NetJob(tr("Libraries for instance %1").arg(inst->name()), APPLICATION->network()) };
    downloadJob.reset(job);

    auto metacache = APPLICATION->metacache();

    auto processArtifactPool = [this, inst, metacache](const QList<LibraryPtr>& pool, QStringList& errors, const QString& localPath) {
        for (auto lib : pool) {
            if (!lib) {
                emitFailed(tr("Null jar is specified in the metadata, aborting."));
                return false;
            }
            auto dls = lib->getDownloads(inst->runtimeContext(), metacache, errors, localPath);
            for (auto dl : dls) {
                downloadJob->addNetAction(dl);
            }
        }
        return true;
    };

    QStringList failedLocalLibraries;
    if (!processArtifactPool(sharedLibraries(*profile), failedLocalLibraries, inst->getLocalLibraryPath()))
        return;

    QStringList failedLocalJarMods;
    if (!processArtifactPool(profile->getJarMods(), failedLocalJarMods, inst->jarModsDir()))
        return;

    if (!failedLocalJarMods.empty() || !failedLocalLibraries.empty()) {
        downloadJob.reset();
        QString failed_all = (failedLocalLibraries + failedLocalJarMods).join("\n");
        emitFailed(tr("Some artifacts marked as 'local' are missing their files:\n%1\n\nYou need to either add the files, or removed the "
                      "packages that require them.\nYou'll have to correct this problem manually.")
                       .arg(failed_all));
        return;
    }

    connect(downloadJob.get(), &NetJob::succeeded, this, &LibrariesTask::emitSucceeded);
    connect(downloadJob.get(), &NetJob::failed, this, &LibrariesTask::jarlibFailed);
    connect(downloadJob.get(), &NetJob::aborted, this, &LibrariesTask::emitAborted);
    connect(downloadJob.get(), &NetJob::progress, this, &LibrariesTask::progress);
    connect(downloadJob.get(), &NetJob::stepProgress, this, &LibrariesTask::propagateStepProgress);

    downloadJob->start();
}

bool LibrariesTask::canAbort() const
{
    return true;
}

void LibrariesTask::jarlibFailed(QString reason)
{
    m_failFix = QStringLiteral("files");
    emitFailed(tr("Game update failed: it was impossible to fetch the required libraries.\nReason:\n%1").arg(reason));
}

bool LibrariesTask::abort()
{
    if (downloadJob) {
        return downloadJob->abort();
    } else if (m_check) {
        return m_check->abort();
    } else {
        qWarning() << "Prematurely aborted LibrariesTask";
    }
    return true;
}
