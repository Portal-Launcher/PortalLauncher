#include "WorldTasks.h"

#include "FileSystem.h"
#include "World.h"
#include "WorldList.h"
#include "archive/ExtractZipTask.h"

#include <QCoreApplication>
#include <QDir>
#include <QMetaObject>
#include <QThreadPool>

#include <utility>

namespace {

template <typename Func>
void invokeOnMainThread(Func&& func)
{
    auto app = QCoreApplication::instance();
    if (!app) {
        return;
    }

    QMetaObject::invokeMethod(app, std::forward<Func>(func), Qt::QueuedConnection);
}

}  // namespace

InstallWorldTask::InstallWorldTask(Args args) : m_args(std::move(args)) {}

void InstallWorldTask::executeTask()
{
    setStatus(tr("Importing world..."));
    setDetails(m_args.sourceFile.fileName());
    setProgress(0, 0);

    QPointer<InstallWorldTask> self(this);
    auto args = m_args;

    QThreadPool::globalInstance()->start([self, args]() mutable {
        const QList<World> worlds = World::worldsIn(args.sourceFile);

        invokeOnMainThread([self, worlds]() {
            if (!self) {
                return;
            }

            if (worlds.isEmpty()) {
                self->emitFailed(tr("Failed to import world."));
                return;
            }
            self->m_left = worlds;
            self->m_several = worlds.size() > 1;
            self->installNext();
        });
    });
}

void InstallWorldTask::installNext()
{
    if (m_left.isEmpty()) {
        if (m_args.worlds) {
            m_args.worlds->update();
        }
        if (m_problems.isEmpty()) {
            emitSucceeded();
        } else {
            emitFailed(m_problems.join('\n'));
        }
        return;
    }

    const World world = m_left.takeFirst();
    const auto failed = [this, name = world.name()](const QString& reason) {
        m_problems.append(m_several ? QString("%1: %2").arg(name, reason) : reason);
        installNext();
    };
    const auto finalPath = FS::PathCombine(m_args.targetDir, FS::DirNameFromString(world.name(), { m_args.targetDir }));
    if (!FS::ensureFolderPathExists(finalPath)) {
        failed(tr("Failed to import world."));
        return;
    }

    m_extractTask = makeShared<MMCZip::ExtractZipTask>(m_args.sourceFile.absoluteFilePath(), QDir(finalPath), world.containerOffsetPath(),
                                                       ArchiveRules::Source::Stranger);
    connect(m_extractTask.get(), &Task::progress, this, &InstallWorldTask::setProgress);
    // Queued, because the next one takes the place of the task that is telling this.
    connect(
        m_extractTask.get(), &Task::failed, this,
        [finalPath, failed](const QString& reason) {
            // only the empty folder that kept the name
            QDir().rmdir(finalPath);
            failed(reason);
        },
        Qt::QueuedConnection);
    connect(m_extractTask.get(), &Task::succeeded, this, &InstallWorldTask::installNext, Qt::QueuedConnection);
    m_extractTask->start();
}

CopyWorldTask::CopyWorldTask(Args args) : m_args(std::move(args)) {}

void CopyWorldTask::executeTask()
{
    setStatus(tr("Copying world..."));
    setDetails(m_args.targetName);
    setProgress(0, 0);

    QPointer<CopyWorldTask> self(this);
    auto args = m_args;

    QThreadPool::globalInstance()->start([self, args]() mutable {
        World world(args.sourceFile);
        QString why;
        const bool ok = world.isValid() && world.install(args.targetDir, args.targetName, &why);

        invokeOnMainThread([self, worlds = args.worlds, ok, why]() {
            if (!self) {
                return;
            }

            if (!ok) {
                self->emitFailed(why.isEmpty() ? tr("Failed to copy world.") : why);
                return;
            }

            if (worlds) {
                worlds->update();
            }

            self->setProgress(1, 1);
            self->emitSucceeded();
        });
    });
}

DeleteWorldTask::DeleteWorldTask(Args args) : m_args(std::move(args)) {}

void DeleteWorldTask::executeTask()
{
    setStatus(tr("Deleting world..."));
    setDetails(m_args.displayName);
    setProgress(0, 0);

    QPointer<DeleteWorldTask> self(this);
    auto args = m_args;

    QThreadPool::globalInstance()->start([self, args]() mutable {
        World world(args.sourceFile);
        const bool ok = world.destroy();

        invokeOnMainThread([self, worlds = args.worlds, sourceFile = args.sourceFile, ok]() {
            if (!self) {
                return;
            }

            if (!ok) {
                self->emitFailed(tr("Failed to delete world."));
                return;
            }

            if (worlds) {
                worlds->removeWorldFromModel(sourceFile);
            }

            self->setProgress(1, 1);
            self->emitSucceeded();
        });
    });
}