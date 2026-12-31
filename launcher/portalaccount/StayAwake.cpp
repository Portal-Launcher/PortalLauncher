// SPDX-License-Identifier: GPL-3.0-only
#include "StayAwake.h"

#include <QLoggingCategory>

#include <iterator>
#include <utility>

#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <IOKit/pwr_mgt/IOPMLib.h>
#elif defined(WITH_QTDBUS)
#define AWAKE_BY_BUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QGuiApplication>
#include <QList>
#endif

Q_LOGGING_CATEGORY(awakeLog, "portal.awake")

namespace PortalAccount {

#if defined(Q_OS_WIN)

struct StayAwake::Held {};

// It holds for the thread that asked, which is the window's: both calls come from there.
void StayAwake::hold(const QString&)
{
    if (SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) == 0)
        qCWarning(awakeLog) << "Windows did not take the request to stay awake";
}

void StayAwake::release()
{
    SetThreadExecutionState(ES_CONTINUOUS);
}

#elif defined(Q_OS_MACOS)

struct StayAwake::Held {
    IOPMAssertionID id = kIOPMNullAssertionID;
};

void StayAwake::hold(const QString& why)
{
    const CFStringRef name = why.toCFString();
    m_held = std::make_unique<Held>();
    if (IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleSystemSleep, kIOPMAssertionLevelOn, name, &m_held->id) != kIOReturnSuccess) {
        qCWarning(awakeLog) << "macOS did not take the request to stay awake";
        m_held.reset();
    }
    CFRelease(name);
}

void StayAwake::release()
{
    if (m_held)
        IOPMAssertionRelease(m_held->id);
    m_held.reset();
}

#elif defined(AWAKE_BY_BUS)

namespace {

// A desktop has its own timer for sleep, and each keeps its own list of who asks it not to. Whichever is there is asked.
struct Place {
    bool system;
    const char* service;
    const char* path;
    const char* face;
    const char* undo;  // empty: letting go of the handle that came back
};
constexpr Place kPlaces[] = {
    { false, "org.gnome.SessionManager", "/org/gnome/SessionManager", "org.gnome.SessionManager", "Uninhibit" },
    { false, "org.freedesktop.PowerManagement", "/org/freedesktop/PowerManagement/Inhibit", "org.freedesktop.PowerManagement.Inhibit", "UnInhibit" },
    { true, "org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager", "" },
};
// GNOME: no going to sleep by itself.
constexpr uint kNoSuspend = 4;

QDBusConnection busOf(const Place& place)
{
    return place.system ? QDBusConnection::systemBus() : QDBusConnection::sessionBus();
}

void undo(const Place& place, uint cookie)
{
    QDBusMessage ask = QDBusMessage::createMethodCall(QString::fromLatin1(place.service), QString::fromLatin1(place.path), QString::fromLatin1(place.face),
                                                      QString::fromLatin1(place.undo));
    ask.setArguments({ cookie });
    busOf(place).send(ask);
}

}  // namespace

struct StayAwake::Held {
    QList<std::pair<int, uint>> cookies;
    // Closing it is what ends it, and that happens with the last copy.
    QList<QDBusUnixFileDescriptor> handles;
};

void StayAwake::hold(const QString& why)
{
    m_held = std::make_unique<Held>();
    const Held* round = m_held.get();
    const QString app = QGuiApplication::desktopFileName();
    for (int i = 0; i < static_cast<int>(std::size(kPlaces)); i++) {
        const Place& place = kPlaces[i];
        const QDBusConnection bus = busOf(place);
        if (!bus.isConnected())
            continue;
        QDBusMessage ask = QDBusMessage::createMethodCall(QString::fromLatin1(place.service), QString::fromLatin1(place.path), QString::fromLatin1(place.face),
                                                          QStringLiteral("Inhibit"));
        // Nobody has to start one that isn't running.
        ask.setAutoStartService(false);
        if (place.system)
            ask.setArguments({ QStringLiteral("idle"), QGuiApplication::applicationDisplayName(), why, QStringLiteral("block") });
        else if (i == 0)
            ask.setArguments({ app, 0U, why, kNoSuspend });
        else
            ask.setArguments({ app, why });
        auto* answer = new QDBusPendingCallWatcher(bus.asyncCall(ask), this);
        connect(answer, &QDBusPendingCallWatcher::finished, this, [this, i, round](QDBusPendingCallWatcher* done) {
            done->deleteLater();
            const Place& asked = kPlaces[i];
            // Over before it answered: what it gave is given back.
            const bool still = m_held && m_held.get() == round;
            if (asked.system) {
                const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *done;
                if (!reply.isError() && still)
                    m_held->handles.append(reply.value());
                return;
            }
            const QDBusPendingReply<uint> reply = *done;
            if (reply.isError())
                return;
            if (still)
                m_held->cookies.append({ i, reply.value() });
            else
                undo(asked, reply.value());
        });
    }
}

void StayAwake::release()
{
    if (!m_held)
        return;
    for (const auto& [place, cookie] : std::as_const(m_held->cookies))
        undo(kPlaces[place], cookie);
    m_held.reset();
}

#else

struct StayAwake::Held {};
void StayAwake::hold(const QString&) {}
void StayAwake::release() {}

#endif

StayAwake::StayAwake(QObject* parent) : QObject(parent) {}

StayAwake::~StayAwake()
{
    if (m_on)
        release();
}

void StayAwake::set(bool on, const QString& why)
{
    if (std::exchange(m_on, on) == on)
        return;
    qCDebug(awakeLog) << (on ? "this PC stays awake" : "this PC may sleep again");
    if (on)
        hold(why);
    else
        release();
}

}  // namespace PortalAccount
