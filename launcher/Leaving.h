// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QThread>

// Closing Portal has one order, and this is what keeps it:
//   1. begin(): everything that can stop early sees begun() and does.
//   2. The window goes, and what is unsaved is saved (Application's aboutToQuit).
//   3. finishWork(): the background jobs still under way are waited for, while everything they use is there.
//   4. Only then the application's own parts are destroyed, the log last.
namespace Leaving {

// Portal is closing. Never unset. Long work on another thread looks now and then and stops where stopping is safe.
bool begun();
void begin();
// Waits for the shared thread pool. Work that must not be cut off (a restore, a delete) is what may take a while.
void finishWork();

// A thread of its own for as long as its owner lives. Qt ends the whole program when a running thread is
// destroyed, and on a busy PC any wait can be too short. This one is then left alone instead: the program is
// ending, and the system ends the thread with it.
class Thread {
   public:
    explicit Thread(const QString& name, QThread::Priority priority = QThread::InheritPriority);
    ~Thread() { stop(); }
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;

    // Null once it has been stopped.
    QThread* get() const { return m_thread; }
    // Whether it has ended. When not, what lives on it must be left alone as well.
    bool stop(int ms = 3000);

   private:
    QThread* m_thread;
    bool m_ended = false;
};

}  // namespace Leaving
