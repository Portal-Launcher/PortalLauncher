// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncLaunchStep.h"

#include <launch/LaunchTask.h>

#include "minecraft/MinecraftInstance.h"

SyncLaunchStep::SyncLaunchStep(LaunchTask* parent) : LaunchStep(parent) {}

void SyncLaunchStep::print(const Sync::HookReport& report)
{
    for (const Sync::HookLine& line : report.lines)
        emit logLine(line.text + QLatin1Char('\n'), line.warning ? MessageLevel::Warning : MessageLevel::Launcher);
}

void SyncLaunchStep::executeTask()
{
    // Whatever happens in here, the launch goes on: sync is a convenience, never a gate.
    if (Sync::Service* sync = Sync::Service::instance()) {
        m_facts = Sync::factsOf(m_parent->instance());
        // the instance counts as running while it is being launched, but its files are not in use yet
        m_facts.busy = false;
        m_started = true;
        print(sync->beforeLaunch(m_facts));
    }
    emitSucceeded();
}

void SyncLaunchStep::finalize()
{
    // Called when the launch is over, whether the game ended well, crashed or was stopped.
    if (!m_started)
        return;
    m_started = false;
    if (Sync::Service* sync = Sync::Service::instance())
        print(sync->afterExit(m_facts));
}
