// SPDX-License-Identifier: GPL-3.0-only
#include "ShutdownWait.h"

#include <QLoggingCategory>
#include <QWindow>

#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#if defined(Q_OS_LINUX) && defined(WITH_QTDBUS)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#endif

Q_LOGGING_CATEGORY(shutdownLog, "portal.shutdown")

namespace Portal {

namespace {

constexpr int kLongest = 10 * 60 * 1000;
// Between a session that is kept and its upload there are moments with nothing to see.
constexpr int kSettle = 3000;

#ifdef Q_OS_WIN
class WindowsPort : public ShutdownPort {
   public:
    explicit WindowsPort(QWindow* window) : m_window(window) {}
    ~WindowsPort() override { letGo(); }
    void hold(const QString& why) override
    {
        // Only a window that is there already: asking for the handle would make one.
        if (!m_window || !m_window->handle())
            return;
        letGo();
        const HWND window = reinterpret_cast<HWND>(m_window->winId());
        // Windows takes 256 letters, the last of them the end.
        const std::wstring text = why.left(255).toStdWString();
        if (ShutdownBlockReasonCreate(window, text.c_str()))
            m_said = window;
        else
            qCWarning(shutdownLog) << "Windows didn't take the reason:" << GetLastError();
    }
    void letGo() override
    {
        if (m_said)
            ShutdownBlockReasonDestroy(std::exchange(m_said, nullptr));
    }
    bool goingDown() const override { return GetSystemMetrics(SM_SHUTTINGDOWN) != 0; }
    bool waits() const override { return true; }

   private:
    QPointer<QWindow> m_window;
    HWND m_said = nullptr;
};
#endif

#if defined(Q_OS_LINUX) && defined(WITH_QTDBUS)
// logind hands out a file, and turns the PC off once everybody has closed theirs, or after its few seconds.
class LogindPort : public ShutdownPort {
   public:
    ~LogindPort() override { letGo(); }
    void hold(const QString& why) override
    {
        if (std::exchange(m_asked, true))
            return;
        auto bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return;
        auto ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
        ask << QStringLiteral("shutdown") << QStringLiteral("Portal Launcher") << why << QStringLiteral("delay");
        m_call = std::make_unique<QDBusPendingCallWatcher>(bus.asyncCall(ask, 10 * 1000));
        QObject::connect(m_call.get(), &QDBusPendingCallWatcher::finished, m_call.get(), [this](QDBusPendingCallWatcher* call) {
            const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *call;
            if (reply.isError())
                qCInfo(shutdownLog) << "logind:" << reply.error().message();
            else
                m_lock = reply.value();
        });
    }
    void letGo() override
    {
        m_asked = false;
        m_call.reset();
        m_lock = QDBusUnixFileDescriptor();
    }
    bool goingDown() const override { return false; }
    bool waits() const override { return false; }

   private:
    bool m_asked = false;
    std::unique_ptr<QDBusPendingCallWatcher> m_call;
    QDBusUnixFileDescriptor m_lock;
};
#endif

}  // namespace

std::unique_ptr<ShutdownPort> ShutdownPort::make(QWindow* window)
{
#if defined(Q_OS_WIN)
    return std::make_unique<WindowsPort>(window);
#elif defined(Q_OS_LINUX) && defined(WITH_QTDBUS)
    Q_UNUSED(window)
    return std::make_unique<LogindPort>();
#else
    Q_UNUSED(window)
    return nullptr;
#endif
}

ShutdownWait::ShutdownWait(std::unique_ptr<ShutdownPort> port, QObject* parent) : QObject(parent), m_port(std::move(port))
{
    m_settle.setSingleShot(true);
    m_longest.setSingleShot(true);
    setTimes(kLongest, kSettle);
    connect(&m_settle, &QTimer::timeout, this, &ShutdownWait::letGo);
    connect(&m_longest, &QTimer::timeout, this, &ShutdownWait::giveUp);
}

ShutdownWait::~ShutdownWait()
{
    if (m_port && m_holding)
        m_port->letGo();
}

void ShutdownWait::setTimes(int longest, int settle)
{
    m_longest.setInterval(longest);
    m_settle.setInterval(settle);
}

void ShutdownWait::setUploading(const QStringList& worlds)
{
    if (!m_port)
        return;
    const int count = static_cast<int>(worlds.size());
    if (count == 0) {
        if ((m_holding || m_gaveUp) && !m_settle.isActive())
            m_settle.start();
        return;
    }
    m_settle.stop();
    if (m_gaveUp || (m_holding && m_count == count))
        return;
    m_count = count;
    m_holding = true;
    m_port->hold(count == 1 ? tr("Saving your world to Google Drive") : tr("Saving %n worlds to Google Drive", "", count));
}

bool ShutdownWait::mayEnd()
{
    if (!m_holding || !m_port->waits())
        return true;
    m_refused = true;
    // From the first time it was asked. When the player turned it off again after all, the next time counts anew.
    if (!m_longest.isActive())
        m_longest.start();
    return false;
}

void ShutdownWait::letGo()
{
    m_gaveUp = false;
    m_longest.stop();
    if (!std::exchange(m_holding, false))
        return;
    m_count = 0;
    m_port->letGo();
    if (std::exchange(m_refused, false) && m_port->goingDown())
        emit done();
}

void ShutdownWait::giveUp()
{
    // Nobody is waiting any more: the player went on using the PC.
    if (!m_port->goingDown()) {
        m_refused = false;
        return;
    }
    letGo();
    m_gaveUp = true;
}

}  // namespace Portal
