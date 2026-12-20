// SPDX-License-Identifier: GPL-3.0-only
#include "worker.h"

#include <objbase.h>

#include <memory>

namespace installer {

void runOnWindow(HWND hwnd, std::function<void()> fn)
{
    auto* boxed = new std::function<void()>(std::move(fn));
    if (!hwnd || !PostMessageW(hwnd, WM_APP_RUN, 0, reinterpret_cast<LPARAM>(boxed)))
        delete boxed;
}

void runPosted(LPARAM lp)
{
    std::unique_ptr<std::function<void()>> fn(reinterpret_cast<std::function<void()>*>(lp));
    if (fn && *fn)
        (*fn)();
}

Worker::Worker() : m_thread([this](std::stop_token stop) { loop(stop); }) {}

Worker::~Worker()
{
    m_thread.request_stop();
    m_wake.notify_all();
}

void Worker::post(std::function<void()> job)
{
    {
        std::lock_guard lock(m_lock);
        m_jobs.push_back(std::move(job));
    }
    m_wake.notify_one();
}

bool Worker::idle() const
{
    std::lock_guard lock(m_lock);
    return m_jobs.empty() && !m_running;
}

void Worker::loop(std::stop_token stop)
{
    // Shell links and the folder dialog's helpers are COM.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetThreadDescription(GetCurrentThread(), L"installer worker");
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock lock(m_lock);
            m_wake.wait(lock, stop, [this] { return !m_jobs.empty(); });
            if (stop.stop_requested())
                break;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_running = true;
        }
        job();
        std::lock_guard lock(m_lock);
        m_running = false;
    }
    CoUninitialize();
}

}  // namespace installer
