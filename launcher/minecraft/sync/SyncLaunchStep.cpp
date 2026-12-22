// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncLaunchStep.h"

#include <launch/LaunchTask.h>

#include "minecraft/MinecraftInstance.h"

SyncLaunchStep::SyncLaunchStep(LaunchTask* parent) : LaunchStep(parent) {}

SyncLaunchStep::~SyncLaunchStep()
{
    if (m_started && m_service)
        m_service->setInUse(m_facts.id, false);
}

void SyncLaunchStep::setSubject(Sync::Service* service, const Sync::Facts& facts)
{
    m_service = service;
    m_facts = facts;
    m_given = true;
}

void SyncLaunchStep::print(const Sync::HookReport& report)
{
    for (const Sync::HookLine& line : report.lines)
        emit logLine(line.text + QLatin1Char('\n'), line.warning ? MessageLevel::Warning : MessageLevel::Launcher);
}

void SyncLaunchStep::executeTask()
{
    // Whatever happens in here, the launch goes on: sync is a convenience, never a gate.
    if (!m_given) {
        m_service = Sync::Service::instance();
        m_facts = Sync::factsOf(m_parent->instance());
    }
    // the instance counts as running while it is being launched, but its files are not in use yet
    m_facts.busy = false;
    if (m_service && !m_facts.id.isEmpty() && !m_facts.gameDir.isEmpty()) {
        m_started = true;
        m_service->setInUse(m_facts.id, true);
        print(m_service->beforeLaunch(m_facts));
    }
    emitSucceeded();
}

void SyncLaunchStep::finalize()
{
    // Called when the launch is over, whether the game ended well, crashed or was stopped.
    if (!m_started)
        return;
    m_started = false;
    if (!m_service)
        return;
    m_service->setInUse(m_facts.id, false);
    print(m_service->afterExit(m_facts));
}
