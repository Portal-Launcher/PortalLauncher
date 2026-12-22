// SPDX-License-Identifier: GPL-3.0-only
#include "Leaving.h"

#include <QDebug>
#include <QThreadPool>

#include <atomic>
#include <utility>

namespace Leaving {

namespace {
std::atomic<bool> s_begun{ false };
}

bool begun()
{
    return s_begun.load(std::memory_order_relaxed);
}

void begin()
{
    s_begun = true;
}

void finishWork()
{
    QThreadPool::globalInstance()->waitForDone();
}

Thread::Thread(const QString& name, QThread::Priority priority) : m_thread(new QThread)
{
    m_thread->setObjectName(name);
    m_thread->start(priority);
}

bool Thread::stop(int ms)
{
    QThread* thread = std::exchange(m_thread, nullptr);
    if (!thread)
        return m_ended;
    thread->quit();
    m_ended = thread->wait(ms);
    if (m_ended)
        delete thread;
    else
        qWarning() << "The thread" << thread->objectName() << "did not end in" << ms << "ms and is left to the system.";
    return m_ended;
}

}  // namespace Leaving
