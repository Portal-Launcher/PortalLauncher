#include "CreateGameFolders.h"

#include <QFutureWatcher>
#include <QtConcurrent>

#include "FileSystem.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/WorldBackup.h"

CreateGameFolders::CreateGameFolders(LaunchTask* parent) : LaunchStep(parent) {}

void CreateGameFolders::executeTask()
{
    auto instance = m_parent->instance();

    if (!FS::ensureFolderPathExists(instance->gameRoot())) {
        emit logLine("Couldn't create the main game folder", MessageLevel::Error);
        emitFailed(tr("Couldn't create the main game folder"));
        return;
    }

    // HACK: this is a workaround for MCL-3732 - 'server-resource-packs' folder is created.
    if (!FS::ensureFolderPathExists(FS::PathCombine(instance->gameRoot(), "server-resource-packs"))) {
        emit logLine("Couldn't create the 'server-resource-packs' folder", MessageLevel::Error);
    }

    // A world restore that was cut off is finished before the game could make a new world in its place, and one that is
    // still going on before anybody could play in the world it replaces.
    const QString worlds = FS::PathCombine(instance->gameRoot(), "saves");
    if (!WorldBackup::restoring(worlds) && !WorldBackup::needsSettling(worlds)) {
        emitSucceeded();
        return;
    }
    setStatus(tr("Finishing a world restore…"));
    auto* watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher] {
        watcher->deleteLater();
        emitSucceeded();
    });
    watcher->setFuture(QtConcurrent::run([worlds] {
        WorldBackup::waitForRestore(worlds);
        WorldBackup::settle(worlds);
    }));
}
