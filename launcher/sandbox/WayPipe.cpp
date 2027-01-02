// SPDX-License-Identifier: GPL-3.0-only
#include "WayPipe.h"

#include <QUuid>

#include <chrono>
#include <utility>

#ifdef Q_OS_WIN
#include "BoxRights.h"

#include <windows.h>

#include <sddl.h>
#endif

namespace Sandbox {

WayPipe::WayPipe(std::function<void(const QByteArray&)> heard) : m_heard(std::move(heard)) {}

#ifndef Q_OS_WIN

WayPipe::~WayPipe() = default;
bool WayPipe::open(const QString&, QString*)
{
    return false;
}
void WayPipe::send(const QByteArray&) {}
void WayPipe::read() {}
void WayPipe::write() {}

#else

namespace {

QString userSid()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return {};
    alignas(8) BYTE room[256];
    DWORD size = 0;
    QString out;
    if (GetTokenInformation(token, TokenUser, room, sizeof(room), &size)) {
        const PSID sid = reinterpret_cast<TOKEN_USER*>(room)->User.Sid;
        out = Rights::asText(QByteArray(static_cast<const char*>(sid), static_cast<qsizetype>(GetLengthSid(sid))));
    }
    CloseHandle(token);
    return out;
}

}  // namespace

bool WayPipe::open(const QString& box, QString* why)
{
    const QString user = userSid();
    const QString inside = Rights::asText(Rights::sidOfBox(box));
    PSECURITY_DESCRIPTOR rights = nullptr;
    // The last part is the box's level of trust, under which everything in it runs.
    const QString text = QStringLiteral("D:P(A;;GA;;;%1)(A;;GRGW;;;%2)S:(ML;;NW;;;LW)").arg(user, inside);
    if (user.isEmpty() || inside.isEmpty() || !ConvertStringSecurityDescriptorToSecurityDescriptorW(text.toStdWString().c_str(), SDDL_REVISION_1, &rights, nullptr)) {
        if (why)
            *why = qt_error_string();
        return false;
    }
    SECURITY_ATTRIBUTES attributes{ sizeof(attributes), rights, FALSE };
    m_name = QStringLiteral("portal-way-") + QUuid::createUuid().toString(QUuid::Id128);
    const auto make = [&](const QString& tail, DWORD access) {
        return CreateNamedPipeW((QStringLiteral("\\\\.\\pipe\\") + m_name + tail).toStdWString().c_str(), access | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 128 * 1024, 128 * 1024, 0, &attributes);
    };
    // Named as the game sees them.
    const HANDLE in = make(QStringLiteral(".out"), PIPE_ACCESS_INBOUND);
    const HANDLE out = make(QStringLiteral(".in"), PIPE_ACCESS_OUTBOUND);
    if (in == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE) {
        if (why)
            *why = qt_error_string();
        for (const HANDLE one : { in, out }) {
            if (one != INVALID_HANDLE_VALUE)
                CloseHandle(one);
        }
        LocalFree(rights);
        return false;
    }
    LocalFree(rights);
    m_in = in;
    m_out = out;
    m_threads = 2;
    m_reader = std::thread([this] { read(); });
    m_writer = std::thread([this] { write(); });
    return true;
}

WayPipe::~WayPipe()
{
    {
        const std::scoped_lock lock(m_lock);
        m_over = true;
        m_wake.notify_all();
    }
    // Each may be waiting for the other end. One that only just begins to is caught on the next round.
    for (;;) {
        {
            const std::scoped_lock lock(m_lock);
            if (m_threads == 0)
                break;
        }
        if (m_reader.joinable())
            CancelSynchronousIo(m_reader.native_handle());
        if (m_writer.joinable())
            CancelSynchronousIo(m_writer.native_handle());
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (m_reader.joinable())
        m_reader.join();
    if (m_writer.joinable())
        m_writer.join();
    for (void* one : { m_in, m_out }) {
        if (one)
            CloseHandle(one);
    }
}

void WayPipe::read()
{
    const auto over = [this] {
        const std::scoped_lock lock(m_lock);
        return m_over;
    };
    if (!over() && (ConnectNamedPipe(m_in, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED)) {
        QByteArray room(64 * 1024, Qt::Uninitialized);
        while (!over()) {
            DWORD size = 0;
            if (!ReadFile(m_in, room.data(), static_cast<DWORD>(room.size()), &size, nullptr) || size == 0)
                break;
            m_heard(QByteArray(room.constData(), static_cast<qsizetype>(size)));
        }
    }
    if (!over())
        m_heard({});
    const std::scoped_lock lock(m_lock);
    m_threads--;
}

void WayPipe::write()
{
    bool there = false;
    {
        const std::unique_lock lock(m_lock);
        there = !m_over;
    }
    there = there && (ConnectNamedPipe(m_out, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED);
    for (;;) {
        QByteArray next;
        {
            std::unique_lock lock(m_lock);
            m_wake.wait(lock, [this] { return m_over || !m_waiting.empty(); });
            if (m_over || !there)
                break;
            next = std::move(m_waiting.front());
            m_waiting.pop_front();
        }
        DWORD done = 0;
        for (qsizetype at = 0; there && at < next.size(); at += done)
            there = WriteFile(m_out, next.constData() + at, static_cast<DWORD>(next.size() - at), &done, nullptr) != 0;
    }
    const std::scoped_lock lock(m_lock);
    m_over = m_over || !there;
    m_waiting.clear();
    m_threads--;
}

void WayPipe::send(const QByteArray& bytes)
{
    const std::scoped_lock lock(m_lock);
    if (m_over || m_threads == 0)
        return;
    m_waiting.push_back(bytes);
    m_wake.notify_one();
}

#endif

}  // namespace Sandbox
