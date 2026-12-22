// SPDX-License-Identifier: GPL-3.0-only
#include "Gamepad.h"

#include "StartupGuard.h"

#include <QAccessible>
#include <QAccessibleActionInterface>
#include <QCursor>
#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopedValueRollback>
#include <QTimer>
#include <qpa/qwindowsysteminterface.h>

#include <algorithm>
#include <cmath>

#include "ShellWindow.h"

#ifdef Q_OS_LINUX
#include "LinuxJoysticks.h"
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Portal {

namespace {

// How long a direction is held before it repeats, how fast it then repeats, and how fast
// once it has been held a while (a long list goes by quicker the longer it is held).
constexpr qint64 kRepeatAfter = 360;
constexpr qint64 kRepeatEvery = 90;
constexpr qint64 kRepeatFast = 50;
constexpr qint64 kFastAfter = 1400;
// While a controller is there the pad is read once a frame; while none is, every so often
// only to notice one arriving.
constexpr int kFrame = 16;
constexpr int kLook = 1500;
// A controller left alone for this long is looked at less often.
constexpr int kAwake = 3000;
constexpr int kIdle = 33;
// A stick counts as pointing once it is more than this far over, and stops below the second.
constexpr qreal kStickOn = 0.55;
constexpr qreal kStickOff = 0.4;
// The right stick's dead zone, and the trigger's travel that counts as a press.
constexpr qreal kScrollDead = 0.22;
// A stick starts scrolling only when pushed this far: one that drifts a little at rest never does.
constexpr qreal kScrollStart = 0.5;
constexpr qreal kTrigger = 0.45;

// XInput's buttons.
constexpr quint32 kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020,
                  kLs = 0x0040, kRs = 0x0080, kLb = 0x0100, kRb = 0x0200, kA = 0x1000, kB = 0x2000, kX = 0x4000,
                  kY = 0x8000;

QString keyText(int key)
{
    switch (key) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            return QStringLiteral("\r");
        case Qt::Key_Space:
            return QStringLiteral(" ");
        case Qt::Key_Escape:
            return QString(QChar(0x1b));
        case Qt::Key_Tab:
            return QStringLiteral("\t");
        default:
            return {};
    }
}

bool readsTrue(const char* name)
{
    const QString value = qEnvironmentVariable(name).trimmed();
    return value == QLatin1String("1") || value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
}

}  // namespace

// The system's way of reading controllers: XInput on Windows, loaded when Portal starts so
// a system without it still runs, and the kernel's joysticks on Linux. Nothing yet on a Mac.
struct Gamepad::Api {
#ifdef Q_OS_WIN
    struct State {
        DWORD packet;
        WORD buttons;
        BYTE leftTrigger;
        BYTE rightTrigger;
        SHORT lx;
        SHORT ly;
        SHORT rx;
        SHORT ry;
    };
    using GetState = DWORD(WINAPI*)(DWORD, State*);
    HMODULE library = nullptr;
    GetState getState = nullptr;

    Api()
    {
        // Safe mode, or PORTAL_NO_CONTROLLER set, leaves controllers out: a broken or virtual pad driver cannot hold up Portal.
        if (StartupGuard::safeMode() || qEnvironmentVariableIsSet("PORTAL_NO_CONTROLLER"))
            return;
        for (const wchar_t* name : { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" }) {
            // Windows' own copy, never one another program left in a folder that is searched first
            library = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (library)
                break;
        }
        if (library)
            getState = reinterpret_cast<GetState>(reinterpret_cast<void*>(GetProcAddress(library, "XInputGetState")));
    }
    ~Api()
    {
        if (library)
            FreeLibrary(library);
    }
    bool ok() const { return getState != nullptr; }
#elif defined(Q_OS_LINUX)
    LinuxJoysticks pads;
    const bool wanted = !StartupGuard::safeMode() && !qEnvironmentVariableIsSet("PORTAL_NO_CONTROLLER");
    bool ok() const { return wanted; }
#else
    bool ok() const { return false; }
#endif
};

Gamepad::Gamepad(QObject* parent) : QObject(parent), m_api(new Api)
{
    m_clock.start();
    m_steamDeck = onSteamDeck();
    m_bigScreen = startedBigScreen();

    m_timer = new QTimer(this);
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &Gamepad::poll);
    if (m_api->ok()) {
        m_timer->start(kLook);
        // The first look a moment after the window is up, so nothing about controllers stands between a click and the window
        QTimer::singleShot(2000, this, &Gamepad::poll);
    }
    // A game started from Portal has the controller now: let go of whatever was held.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            apply(0, 0, 0, 0, 0, 0, 0);
        pace();
    });
    // A Windows dialog opening over Portal, or closing again.
    connect(qApp, &QGuiApplication::focusWindowChanged, this, [this] { pace(); });
    qApp->installEventFilter(this);
}

Gamepad::~Gamepad()
{
    hideCursor(false);
    delete m_api;
}

bool Gamepad::onSteamDeck()
{
    if (readsTrue("SteamDeck"))
        return true;
#ifdef Q_OS_LINUX
    QFile vendor(QStringLiteral("/sys/devices/virtual/dmi/id/board_vendor"));
    if (vendor.open(QIODevice::ReadOnly))
        return vendor.readAll().trimmed() == "Valve";
#endif
    return false;
}

bool Gamepad::startedBigScreen()
{
    // Big Picture sets these for what it starts, and so does Game Mode on a Deck.
    return readsTrue("SteamGamepadUI") || readsTrue("SteamTenfoot") || !qEnvironmentVariableIsEmpty("GAMESCOPE_WAYLAND_DISPLAY");
}

Gamepad* Gamepad::of(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<Gamepad*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new Gamepad(window);
}

bool Gamepad::supported() const
{
    return m_api->ok();
}

void Gamepad::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    hideCursor(active);
    emit activeChanged();
}

void Gamepad::scan()
{
#ifdef Q_OS_WIN
    quint32 pads = 0;
    for (DWORD slot = 0; slot < 4; slot++) {
        Api::State state{};
        if (m_api->getState(slot, &state) == ERROR_SUCCESS)
            pads |= 1u << slot;
    }
    m_pads = pads;
#elif defined(Q_OS_LINUX)
    m_pads = m_api->pads.scan() > 0 ? 1u : 0u;
#endif
    m_lastScan = m_clock.elapsed();
    const bool now = m_pads != 0;
    if (now != m_connected) {
        m_connected = now;
        m_lastInput = m_clock.elapsed();
        pace();
        if (!now)
            apply(0, 0, 0, 0, 0, 0, 0);
        emit connectedChanged();
    }
}

void Gamepad::poll()
{
    // An empty slot is slow to ask about, so they are looked at now and then, not every frame.
    if (m_lastScan < 0 || m_clock.elapsed() - m_lastScan >= kLook || !m_connected)
        scan();
    if (!m_connected)
        return;
    if (!steering()) {
        apply(0, 0, 0, 0, 0, 0, 0);
        pace();
        return;
    }
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    // Every controller at once: whichever leans furthest steers.
    quint32 buttons = 0;
    qreal lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
#ifdef Q_OS_WIN
    const auto stick = [](SHORT v) { return std::clamp(v / 32767.0, -1.0, 1.0); };
    const auto further = [](qreal a, qreal b) { return std::abs(b) > std::abs(a) ? b : a; };
    for (DWORD slot = 0; slot < 4; slot++) {
        if (!(m_pads & (1u << slot)))
            continue;
        Api::State state{};
        if (m_api->getState(slot, &state) != ERROR_SUCCESS) {
            m_pads &= ~(1u << slot);
            continue;
        }
        buttons |= state.buttons;
        lx = further(lx, stick(state.lx));
        ly = further(ly, stick(state.ly));
        rx = further(rx, stick(state.rx));
        ry = further(ry, stick(state.ry));
        lt = std::max(lt, state.leftTrigger / 255.0);
        rt = std::max(rt, state.rightTrigger / 255.0);
    }
#else
    const LinuxJoysticks::State state = m_api->pads.read();
    buttons = state.buttons;
    lx = state.lx;
    ly = state.ly;
    rx = state.rx;
    ry = state.ry;
    lt = state.lt;
    rt = state.rt;
#endif
    const bool held = buttons != 0 || std::abs(lx) > 0.2 || std::abs(ly) > 0.2 || std::abs(rx) > 0.2 || std::abs(ry) > 0.2 || lt > 0.1 || rt > 0.1;
    if (held)
        m_lastInput = m_clock.elapsed();
    apply(buttons, lx, ly, rx, ry, lt, rt);
    pace();
#endif
}

void Gamepad::setEnabled(bool on)
{
    if (m_enabled == on)
        return;
    m_enabled = on;
    if (!on) {
        apply(0, 0, 0, 0, 0, 0, 0);
        setActive(false);
    }
    pace();
    emit enabledChanged();
}

bool Gamepad::steering() const
{
    if (!m_enabled || QGuiApplication::applicationState() != Qt::ApplicationActive || QGuiApplication::modalWindow())
        return false;
    // A Windows file picker or one of the older dialogs has the keyboard: they are not Portal's
    // window and the controller leaves them to the mouse and keyboard.
    return qobject_cast<QQuickWindow*>(QGuiApplication::focusWindow()) != nullptr;
}

void Gamepad::pace()
{
    int every = kLook;
    if (m_connected && steering())
        every = m_clock.elapsed() - m_lastInput < kAwake ? kFrame : kIdle;
    if (m_timer->interval() == every)
        return;
    // Fine timing only while it is used: a coarse timer lets Windows keep the processor asleep.
    m_timer->setTimerType(every == kFrame ? Qt::PreciseTimer : Qt::CoarseTimer);
    m_timer->setInterval(every);
}

void Gamepad::apply(quint32 buttons, qreal lx, qreal ly, qreal rx, qreal ry, qreal lt, qreal rt)
{
    // The left stick points the way it leans most, with a little give so it does not flicker
    // between two directions on a diagonal or right at the edge.
    const auto pointing = [this](const QString& name, qreal along, qreal across) {
        const bool was = m_held.value(name).down;
        return along > (was ? kStickOff : kStickOn) && along >= std::abs(across);
    };
    const bool up = (buttons & kUp) || pointing(QStringLiteral("up"), ly, lx);
    const bool down = (buttons & kDown) || pointing(QStringLiteral("down"), -ly, lx);
    const bool left = (buttons & kLeft) || pointing(QStringLiteral("left"), -lx, ly);
    const bool right = (buttons & kRight) || pointing(QStringLiteral("right"), lx, ly);
    edge(QStringLiteral("up"), up && !down, m_held[QStringLiteral("up")], true, true);
    edge(QStringLiteral("down"), down && !up, m_held[QStringLiteral("down")], true, true);
    edge(QStringLiteral("left"), left && !right, m_held[QStringLiteral("left")], true, true);
    edge(QStringLiteral("right"), right && !left, m_held[QStringLiteral("right")], true, true);

    const struct {
        const char* name;
        quint32 mask;
    } plain[] = { { "a", kA },       { "b", kB },        { "x", kX },   { "y", kY },  { "lb", kLb },
                  { "rb", kRb },     { "start", kStart }, { "back", kBack }, { "ls", kLs }, { "rs", kRs } };
    for (const auto& p : plain) {
        const QString name = QString::fromLatin1(p.name);
        edge(name, buttons & p.mask, m_held[name], false, false);
    }
    const auto pulled = [this](const QString& name, qreal travel) {
        return travel > (m_held.value(name).down ? kTrigger - 0.1 : kTrigger);
    };
    edge(QStringLiteral("lt"), pulled(QStringLiteral("lt"), lt), m_held[QStringLiteral("lt")], true, false);
    edge(QStringLiteral("rt"), pulled(QStringLiteral("rt"), rt), m_held[QStringLiteral("rt")], true, false);

    // The right stick scrolls, gently near the middle and quickly at the edge.
    const qreal lean = std::hypot(rx, ry);
    if (lean > kScrollStart)
        m_scrolling = true;
    else if (lean <= kScrollDead)
        m_scrolling = false;
    if (m_scrolling) {
        const qreal amount = std::pow((std::min(1.0, lean) - kScrollDead) / (1 - kScrollDead), 2.0);
        setActive(true);
        emit scroll(rx / lean * amount, -ry / lean * amount);
    }
}

void Gamepad::edge(const QString& name, bool down, Held& held, bool repeats, bool isMove)
{
    const qint64 now = m_clock.elapsed();
    if (!down) {
        held.down = false;
        return;
    }
    bool fire = false;
    bool repeat = false;
    if (!held.down) {
        held.down = true;
        held.since = now;
        held.next = now + kRepeatAfter;
        fire = true;
    } else if (repeats && now >= held.next) {
        held.next = now + (now - held.since > kFastAfter ? kRepeatFast : kRepeatEvery);
        fire = true;
        repeat = true;
    }
    if (!fire)
        return;
    setActive(true);
    if (isMove)
        emit move(name, repeat);
    else
        emit button(name, repeat);
}

void Gamepad::simulate(const QString& name)
{
    setActive(true);
    if (name == QLatin1String("up") || name == QLatin1String("down") || name == QLatin1String("left") || name == QLatin1String("right"))
        emit move(name, false);
    else if (name.startsWith(QLatin1String("scroll:"))) {
        const QStringList parts = name.mid(7).split(QLatin1Char(','));
        if (parts.size() == 2)
            emit scroll(parts[0].toDouble(), parts[1].toDouble());
    } else
        emit button(name, false);
}

bool Gamepad::sendKey(QQuickItem* item, int key, int modifiers, bool whole)
{
    QQuickWindow* window = item ? item->window() : nullptr;
    if (!window)
        return false;
    const auto mods = Qt::KeyboardModifiers(modifiers);
    const QString text = keyText(key);
    const QScopedValueRollback<bool> sending(m_sending, true);
    if (whole) {
        // Through the window system's own way in, so shortcuts and popups hear it as they would a real key.
        const bool took = QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::SynchronousDelivery>(window, QEvent::KeyPress, key, mods, text);
        QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::SynchronousDelivery>(window, QEvent::KeyRelease, key, mods, text);
        return took;
    }
    QKeyEvent press(QEvent::KeyPress, key, mods, text);
    press.setAccepted(false);
    QCoreApplication::sendEvent(item, &press);
    QKeyEvent release(QEvent::KeyRelease, key, mods, text);
    QCoreApplication::sendEvent(item, &release);
    return press.isAccepted();
}

bool Gamepad::press(QQuickItem* item)
{
    if (!item)
        return false;
    QAccessibleInterface* face = QAccessible::queryAccessibleInterface(item);
    QAccessibleActionInterface* actions = face ? face->actionInterface() : nullptr;
    if (!actions)
        return false;
    const QStringList names = actions->actionNames();
    for (const QString& wanted : { QAccessibleActionInterface::pressAction(), QAccessibleActionInterface::toggleAction() }) {
        if (names.contains(wanted)) {
            actions->doAction(wanted);
            return true;
        }
    }
    return false;
}

void Gamepad::typeText(QQuickItem* item, const QString& text)
{
    if (!item || text.isEmpty())
        return;
    const QScopedValueRollback<bool> sending(m_sending, true);
    QKeyEvent press(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, text);
    QCoreApplication::sendEvent(item, &press);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_unknown, Qt::NoModifier, text);
    QCoreApplication::sendEvent(item, &release);
}

void Gamepad::contextClick(QQuickItem* item)
{
    QQuickWindow* window = item ? item->window() : nullptr;
    if (!window)
        return;
    // In the window's own units, straight to it: the window system's way in takes device
    // pixels, and at any scale but 100% the click would land somewhere else.
    const QPointF local = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    const QPointF global = window->mapToGlobal(local);
    QMouseEvent press(QEvent::MouseButtonPress, local, local, global, Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, local, local, global, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &release);
}

void Gamepad::hideCursor(bool hide)
{
    if (hide == m_cursorHidden)
        return;
    m_cursorHidden = hide;
    if (hide) {
        m_cursor = QCursor::pos();
        QGuiApplication::setOverrideCursor(QCursor(Qt::BlankCursor));
        // Whatever sat under the pointer stops looking hovered: the controller says where things are now.
        for (QWindow* window : QGuiApplication::topLevelWindows()) {
            if (window->isVisible())
                QWindowSystemInterface::handleLeaveEvent(window);
        }
    } else {
        QGuiApplication::restoreOverrideCursor();
    }
}

bool Gamepad::eventFilter(QObject* watched, QEvent* event)
{
    // The mouse moved for real (a click the controller made moves nothing): the pointer is back.
    if (m_active) {
        const QEvent::Type type = event->type();
        if (type == QEvent::MouseMove || type == QEvent::Wheel || type == QEvent::TouchBegin) {
            if (type != QEvent::MouseMove || (QCursor::pos() - m_cursor).manhattanLength() > 4)
                setActive(false);
        }
        // A key pressed on the keyboard: what the keyboard does is what happens from here.
        if (type == QEvent::KeyPress && !m_sending && event->spontaneous())
            setActive(false);
    }
    return QObject::eventFilter(watched, event);
}

}  // namespace Portal
