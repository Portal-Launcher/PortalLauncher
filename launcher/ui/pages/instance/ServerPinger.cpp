// SPDX-License-Identifier: GPL-3.0-only
#include "ServerPinger.h"

#include "minecraft/launch/MinecraftTarget.h"

ServerPinger::~ServerPinger()
{
    for (const auto& task : std::as_const(m_open)) {
        task->disconnect(this);
        if (task->isRunning())
            task->abort();
    }
}

void ServerPinger::ask(const QString& id, const QString& address)
{
    drop(id);
    const MinecraftTarget target = MinecraftTarget::parse(address, false);
    auto task = makeShared<ServerPingTask>(target.address, target.port, m_limitMs);
    connect(task.get(), &Task::finished, this, [this, id, raw = task.get()] {
        // Dropping a question disconnects it, so this is the one that is open.
        const auto done = m_open.take(id);
        if (raw->wasSuccessful())
            emit online(id, raw);
        else
            emit unreachable(id);
        startWaiting();
        tell();
    });
    m_open.insert(id, task);
    m_waiting.append(id);
    tell();
    // Not at once: many rows are asked together, and an answer can come before ask() is over.
    QMetaObject::invokeMethod(this, &ServerPinger::startWaiting, Qt::QueuedConnection);
}

void ServerPinger::forget(const QString& id)
{
    drop(id);
    startWaiting();
    tell();
}

void ServerPinger::clear()
{
    const QList<QString> ids = m_open.keys();
    for (const QString& id : ids)
        drop(id);
    tell();
}

void ServerPinger::drop(const QString& id)
{
    m_waiting.removeAll(id);
    const auto task = m_open.take(id);
    if (!task)
        return;
    task->disconnect(this);
    if (task->isRunning())
        task->abort();
}

void ServerPinger::startWaiting()
{
    while (!m_waiting.isEmpty() && m_open.size() - m_waiting.size() < m_atOnce) {
        const auto task = m_open.value(m_waiting.takeFirst());
        task->start();
    }
}

void ServerPinger::tell()
{
    if (m_told == busy())
        return;
    m_told = busy();
    emit busyChanged();
}
