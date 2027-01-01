// SPDX-License-Identifier: GPL-3.0-only
#include "KeepWorlds.h"

#include <QCoreApplication>
#include <QPointer>
#include <QtConcurrentRun>

#include "crashfix/ModHold.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "playflow/ProvedMods.h"
#include "ui/shell/ShellNotice.h"

KeepWorlds::KeepWorlds(LaunchTask* parent) : LaunchStep(parent)
{
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &KeepWorlds::done);
}

KeepWorlds::~KeepWorlds()
{
    m_stop->store(true);
}

void KeepWorlds::executeTask()
{
    MinecraftInstance* instance = m_parent->instance();
    // While a search for a broken mod is on, mods are off for a few minutes and come back by themselves.
    if (ModHold::live(instance->instanceRoot()) || ModHold::held(instance->instanceRoot())) {
        emitSucceeded();
        return;
    }
    const auto told = [self = QPointer<KeepWorlds>(this)](const QString& world, double share) {
        QMetaObject::invokeMethod(
            qApp,
            [self, world, share] {
                if (!self || !self->isRunning())
                    return;
                self->setStatus(tr("Keeping what removed mods left in %1").arg(world));
                self->setProgress(static_cast<qint64>(share * 100), 100);
            },
            Qt::QueuedConnection);
    };
    m_watcher.setFuture(QtConcurrent::run([root = instance->instanceRoot(), game = instance->gameRoot(), mods = instance->modsRoot(), stop = m_stop, told] {
        // The loader does not matter here, only which files there are.
        return ModKeep::lookAfter(root, game, mods, PlayFlow::modsMark(mods, {}), stop.get(), told);
    }));
}

bool KeepWorlds::abort()
{
    m_stop->store(true);
    return true;
}

void KeepWorlds::done()
{
    if (m_stop->load()) {
        emitAborted();
        return;
    }
    const ModKeep::Looked looked = m_watcher.result();
    for (const ModKeep::Report& report : looked.reports)
        emit logLine(report.text, report.warning ? MessageLevel::Warning : MessageLevel::Launcher);
    if (!looked.headline.isEmpty())
        Portal::say(QStringLiteral("info"), looked.headline, looked.detail);
    emitSucceeded();
}
