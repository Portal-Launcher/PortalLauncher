// SPDX-License-Identifier: GPL-3.0-only
// One thread that does the engine's work, one job at a time, off the window's thread; and a way to hand
// results back to the window's thread.
#pragma once

#include "util.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace installer {

inline constexpr UINT WM_APP_RUN = WM_APP + 1;  // lParam: a std::function<void()>* to run on the window's thread

// Runs `fn` on the thread that owns `hwnd`. Dropped when the window is gone.
void runOnWindow(HWND hwnd, std::function<void()> fn);
// For the window procedure: runs what runOnWindow sent.
void runPosted(LPARAM lp);

class Worker {
   public:
    Worker();
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void post(std::function<void()> job);
    bool idle() const;

   private:
    void loop(std::stop_token stop);

    mutable std::mutex m_lock;
    std::condition_variable_any m_wake;
    std::deque<std::function<void()>> m_jobs;
    bool m_running = false;
    std::jthread m_thread;
};

}  // namespace installer
