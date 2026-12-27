// SPDX-License-Identifier: GPL-3.0-only
#include "PackChangeTask.h"

#include <QCoreApplication>
#include <QDir>
#include <QFutureWatcher>
#include <QLocale>
#include <QtConcurrentRun>

#include <utility>

#include "minecraft/FolderSwap.h"
#include "minecraft/InstanceReady.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/sync/SyncService.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"

namespace Updates {

PackChangeTask::PackChangeTask(MinecraftInstance* instance, PackChange::Want want) : m_instance(instance), m_want(std::move(want))
{
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &PackChangeTask::goIn);
}

PackChangeTask::PackChangeTask(MinecraftInstance* instance, Do what, const QString& id) : PackChangeTask(instance, PackChange::Want())
{
    if (what == Do::Undo) {
        m_undo = id;
    } else {
        m_answer.id = id;
        m_ready = true;
    }
}

PackChange::Grounds PackChangeTask::groundsOf(MinecraftInstance* instance)
{
    return PackChange::Grounds::of(instance->instanceRoot(), instance->gameRoot(), instance->dataPacksDir());
}

QString PackChangeTask::sentence(const PackChange::Answer& answer)
{
    const QString file = answer.file.mid(answer.file.lastIndexOf(QLatin1Char('/')) + 1);
    switch (answer.trouble) {
        case PackChange::Trouble::None:
        case PackChange::Trouble::Nothing:
        case PackChange::Trouble::Stopped:
            break;
        case PackChange::Trouble::NotOurs:
            return QCoreApplication::translate("FlameCreationTask",
                                               "The modpack is trying to download a file outside of the instance folder (%1). This is a security risk and "
                                               "isn't allowed.")
                .arg(QDir::toNativeSeparators(answer.file));
        case PackChange::Trouble::Changed:
            return tr("%1 was changed while the new version was being prepared, so nothing was changed. Try again.").arg(file);
        case PackChange::Trouble::Missing:
            return QCoreApplication::translate("ModrinthSharedSyncTask", "%1 was fetched and is not there any more. A virus scanner may have taken it.").arg(file);
        case PackChange::Trouble::InUse:
            return QCoreApplication::translate("ModrinthSharedSyncTask", "%1 is in use by another program, so nothing was changed.").arg(file);
        case PackChange::Trouble::NoRoom:
            return QCoreApplication::translate("Discovery::FilesTask", "This needs %1, and %2 has only %3 left. Free some space, then try again. Nothing was changed.")
                .arg(QLocale().formattedDataSize(answer.needs), QDir::toNativeSeparators(answer.file), QLocale().formattedDataSize(answer.left));
        case PackChange::Trouble::CannotWrite:
            return QCoreApplication::translate("ModrinthSharedSyncTask", "The folder of this instance cannot be written to. The drive may be full.");
        case PackChange::Trouble::NotLast:
            return tr("Undo the newer update first.");
        case PackChange::Trouble::NotPlaced:
            return QCoreApplication::translate("InstanceStaging", "The new version could not be put in place, so the instance stays as it was. %1").arg(answer.why);
        case PackChange::Trouble::HalfWay:
            return answer.why;
    }
    return {};
}

void PackChangeTask::executeTask()
{
    if (!m_instance) {
        end({ .trouble = PackChange::Trouble::Stopped });
        return;
    }
    m_grounds = groundsOf(m_instance);
    m_stop->store(false);
    if (m_ready) {
        goIn();
        return;
    }
    // Written now, so what is compared and kept is the list of parts as it stands.
    m_instance->saveNow();
    setStatus(QCoreApplication::translate("ModrinthSharedSyncTask", "Checking the new files…"));
    m_gathering = true;
    auto* gathering = new QFutureWatcher<PackChange::Answer>(this);
    connect(gathering, &QFutureWatcher<PackChange::Answer>::finished, this, [this, gathering] {
        gathering->deleteLater();
        m_gathering = false;
        const PackChange::Answer answer = gathering->result();
        if (!isRunning())
            return;
        if (m_stop->load()) {
            // Stopped just as it was finished.
            if (answer.ok())
                PackChange::drop(m_grounds.root, answer.id);
            end({ .trouble = PackChange::Trouble::Stopped });
            return;
        }
        if (!answer.ok() || m_onlyPrepare) {
            end(answer);
            return;
        }
        m_answer = answer;
        m_ready = true;
        goIn();
    });
    gathering->setFuture(QtConcurrent::run([grounds = m_grounds, want = m_want, undo = m_undo, stop = m_stop] {
        const auto stopped = [stop] { return stop->load(); };
        return undo.isEmpty() ? PackChange::prepare(grounds, want, stopped) : PackChange::prepareUndo(grounds, undo, stopped);
    }));
}

void PackChangeTask::wait(const QString& status)
{
    if (!m_waits) {
        end({ .trouble = PackChange::Trouble::Stopped, .id = m_answer.id });
        return;
    }
    setStatus(status);
    m_again.start(1000);
}

// Everything up to the claim happens in one go on this thread, as every start of a game does, so a start comes before all of
// it or finds the folder claimed.
void PackChangeTask::goIn()
{
    if (!isRunning())
        return;
    if (!m_instance) {
        emitFailed(QCoreApplication::translate("InstanceStaging", "The instance was removed while its update was being prepared."));
        return;
    }
    const QString root = m_instance->instanceRoot();
    auto* turn = ModrinthShared::PackTurn::get();
    // There is a controller from the press on Play until the game is closed.
    if (m_instance->isRunning() || m_instance->launchController()) {
        wait(QCoreApplication::translate("InstanceStaging", "Waiting for the game to close"));
        return;
    }
    if (FolderSwap::beingRead(root)) {
        wait(QCoreApplication::translate("InstanceStaging", "Waiting for a copy of the instance to finish"));
        return;
    }
    const QString another = QCoreApplication::translate("InstanceStaging", "Waiting for another change to this instance");
    if (turn->busy(root) || FolderSwap::underWay(root)) {
        wait(another);
        return;
    }
    // What an earlier change or a search for a broken mod left half done is put right first.
    if (const QString why = InstanceReady::unsettled(m_instance); !why.isEmpty()) {
        emitFailed(QCoreApplication::translate("InstanceStaging", "The update was not put in place, and nothing was changed. %1").arg(why));
        return;
    }
    if (turn->take(root, this, [] {}) || !FolderSwap::claim(root)) {
        turn->done(this);
        wait(another);
        return;
    }
    m_placing = true;
    setAbortable(false);
    setStatus(QCoreApplication::translate("InstanceStaging", "Putting the new version in place"));
    m_instance->saveNow();

    // Whatever becomes of this task and of the window, the folder is given back at the end.
    const QPointer<PackChangeTask> self(this);
    const QPointer<MinecraftInstance> instance(m_instance);
    const auto progress = [self](int now, int total) {
        QMetaObject::invokeMethod(
            qApp,
            [self, now, total] {
                if (self && self->isRunning())
                    self->setProgress(now, total);
            },
            Qt::QueuedConnection);
    };
    auto* placing = new QFutureWatcher<PackChange::Answer>(qApp);
    connect(placing, &QFutureWatcher<PackChange::Answer>::finished, qApp, [placing, self, instance, root] {
        placing->deleteLater();
        const PackChange::Answer answer = placing->result();
        // One that left the list meanwhile is finished when it is loaded the next time.
        if (instance)
            instance->componentsChangedOnDisk();
        const bool settled = answer.ok() && instance && InstanceReady::takeUpdate(instance);
        auto* clearing = new QFutureWatcher<void>(qApp);
        QObject::connect(clearing, &QFutureWatcher<void>::finished, qApp, [clearing, self, root, answer] {
            clearing->deleteLater();
            FolderSwap::release(root);
            if (self)
                self->placed(answer);
        });
        clearing->setFuture(QtConcurrent::run([settled, root] {
            if (settled)
                FolderSwap::finish(root);
        }));
    });
    auto* sync = Sync::Service::instance();
    placing->setFuture(QtConcurrent::run([grounds = m_grounds, id = m_answer.id, progress, sync, facts = Sync::factsOf(m_instance)] {
        if (sync)
            sync->beforeUpdate(facts);
        const PackChange::Answer answer = PackChange::putIn(grounds, id, progress);
        if (sync)
            sync->afterUpdate(facts, answer.ok());
        return answer;
    }));
}

void PackChangeTask::placed(const PackChange::Answer& answer)
{
    ModrinthShared::PackTurn::get()->done(this);
    m_placing = false;
    // These do not get better by waiting: the change has to be thought out anew.
    if (answer.trouble == PackChange::Trouble::Changed || answer.trouble == PackChange::Trouble::Missing || answer.trouble == PackChange::Trouble::NotOurs)
        PackChange::drop(m_grounds.root, m_answer.id);
    if (isRunning())
        end(answer);
}

void PackChangeTask::end(const PackChange::Answer& answer)
{
    const QString id = m_answer.id;
    m_answer = answer;
    if (m_answer.id.isEmpty())
        m_answer.id = id;
    switch (answer.trouble) {
        case PackChange::Trouble::None:
        case PackChange::Trouble::Nothing:
            emitSucceeded();
            return;
        case PackChange::Trouble::Stopped:
            emitAborted();
            return;
        default:
            emitFailed(sentence(answer));
    }
}

bool PackChangeTask::abort()
{
    if (m_placing || !isRunning())
        return false;
    m_stop->store(true);
    // The worker says when it has stopped, and takes away what it had gathered.
    if (m_gathering)
        return true;
    // Whole and waiting: it stays ready only for who asked for that.
    m_again.stop();
    if (!m_want.files.isEmpty() || !m_undo.isEmpty())
        PackChange::drop(m_grounds.root, m_answer.id);
    end({ .trouble = PackChange::Trouble::Stopped });
    return true;
}

}  // namespace Updates
