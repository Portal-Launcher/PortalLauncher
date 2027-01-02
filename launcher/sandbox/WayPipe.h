// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace Sandbox {

// Two pipes that one box can open and nobody else: a program in a box reaches nothing on 127.0.0.1 outside of it, and a pipe is
// what Windows lets through when its owner says so. One for each direction, because Java can only wait for one thing at a time
// on a file. Each has a thread of its own here.
class WayPipe {
   public:
    // `heard` is called on the reading thread with whatever came, and with nothing once the other end is gone.
    explicit WayPipe(std::function<void(const QByteArray&)> heard);
    ~WayPipe();
    WayPipe(const WayPipe&) = delete;
    WayPipe& operator=(const WayPipe&) = delete;

    bool open(const QString& box, QString* why);
    // What the other end is told; the two pipes are called that with .in and .out behind it.
    QString name() const { return m_name; }
    void send(const QByteArray& bytes);

   private:
    void read();
    void write();

    std::function<void(const QByteArray&)> m_heard;
    QString m_name;
    [[maybe_unused]] void* m_in = nullptr;
    [[maybe_unused]] void* m_out = nullptr;
    std::thread m_reader;
    std::thread m_writer;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::deque<QByteArray> m_waiting;
    [[maybe_unused]] bool m_over = false;
    [[maybe_unused]] int m_threads = 0;
};

}  // namespace Sandbox
