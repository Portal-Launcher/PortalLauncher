// SPDX-License-Identifier: GPL-3.0-only
#include "ShellSleep.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEvent>
#include <QImage>
#include <QQuickWindow>

#ifdef Q_OS_WIN
#include <private/qwindow_p.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
// The project leaves the drawing functions out of windows.h, and the picture is drawn with them.
#undef NOGDI
#include <windows.h>

#include <dwmapi.h>
#endif

#include "ShellApp.h"
#include "ShellGraphicsWarm.h"

namespace Portal {

namespace {
constexpr int s_wait = 10000;
}

#ifdef Q_OS_WIN

// The picture of the window that stands in for it. A window of its own inside the real one: once a window has been drawn
// with Direct3D, nothing else can draw in it. The mouse goes through to what is under it.
class SleepCover {
   public:
    SleepCover(HWND parent, const QImage& image) : m_parent(parent), m_size(image.size())
    {
        QBuffer out(&m_packed);
        out.open(QIODevice::WriteOnly);
        image.convertToFormat(QImage::Format_RGB32).save(&out, "PNG", 80);
        static const ATOM known = [] {
            WNDCLASSW kind{};
            kind.lpfnWndProc = &SleepCover::proc;
            kind.hInstance = GetModuleHandleW(nullptr);
            kind.lpszClassName = L"PortalSleepCover";
            return RegisterClassW(&kind);
        }();
        m_hwnd = CreateWindowExW(WS_EX_NOPARENTNOTIFY | WS_EX_NOACTIVATE, MAKEINTATOM(known), L"", WS_CHILD, 0, 0, m_size.width(), m_size.height(), parent,
                                 nullptr, GetModuleHandleW(nullptr), nullptr);
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }

    ~SleepCover()
    {
        if (IsWindow(m_hwnd))
            DestroyWindow(m_hwnd);
    }

    // Up and drawn when this returns.
    void show()
    {
        SetWindowPos(m_hwnd, HWND_TOP, 0, 0, m_size.width(), m_size.height(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        RedrawWindow(m_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        GdiFlush();
    }

   private:
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wide, LPARAM low)
    {
        switch (message) {
            case WM_NCHITTEST:
                return HTTRANSPARENT;
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT paint;
                HDC dc = BeginPaint(hwnd, &paint);
                if (const auto* self = reinterpret_cast<SleepCover*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA)))
                    self->draw(dc);
                EndPaint(hwnd, &paint);
                return 0;
            }
        }
        return DefWindowProcW(hwnd, message, wide, low);
    }

    void draw(HDC dc) const
    {
        const QImage image = QImage::fromData(m_packed, "PNG").convertToFormat(QImage::Format_RGB32);
        if (image.isNull())
            return;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = image.width();
        info.bmiHeader.biHeight = -image.height();
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        SetDIBitsToDevice(dc, 0, 0, static_cast<DWORD>(image.width()), static_cast<DWORD>(image.height()), 0, 0, 0, static_cast<UINT>(image.height()),
                          image.constBits(), &info, DIB_RGB_COLORS);
    }

    HWND m_parent;
    HWND m_hwnd = nullptr;
    QSize m_size;
    QByteArray m_packed;
};

namespace {

QList<Sleeper*>& sleepers()
{
    static QList<Sleeper*> all;
    return all;
}

// Qt only takes the word of Windows for whether a window can be seen, and Windows goes by minimized, not by covered.
void tellExposed(QWindow* window, bool exposed)
{
    QWindowPrivate::get(window)->exposed = exposed;
    QExposeEvent event(exposed ? QRegion(QRect(QPoint(), window->size())) : QRegion());
    QCoreApplication::sendEvent(window, &event);
}

// Another window came to the front, or one was moved or minimized: what covered ours may not any more.
void CALLBACK somethingMoved(HWINEVENTHOOK, DWORD what, HWND, LONG, LONG, DWORD, DWORD)
{
    if (what != EVENT_SYSTEM_FOREGROUND && what != EVENT_SYSTEM_MOVESIZEEND && what != EVENT_SYSTEM_MINIMIZESTART && what != EVENT_SYSTEM_MINIMIZEEND)
        return;
    for (Sleeper* sleeper : std::as_const(sleepers()))
        QMetaObject::invokeMethod(sleeper, [sleeper] { sleeper->look(); }, Qt::QueuedConnection);
}

// Whether `over` hides all of `rect`. A window that lets through what is behind it, or has no picture yet, hides nothing.
bool hides(HWND over, const RECT& rect)
{
    if (!IsWindowVisible(over) || IsIconic(over))
        return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(over, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0)
        return false;
    if (GetWindowLongPtrW(over, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT))
        return false;
    RECT at{};
    if (FAILED(DwmGetWindowAttribute(over, DWMWA_EXTENDED_FRAME_BOUNDS, &at, sizeof(at))) && !GetWindowRect(over, &at))
        return false;
    return at.left <= rect.left && at.top <= rect.top && at.right >= rect.right && at.bottom >= rect.bottom;
}

}  // namespace

#else

class SleepCover {};

#endif

Sleeper::Sleeper(QQuickWindow* window, App* app, QObject* parent) : QObject(parent), m_window(window), m_app(app)
{
    m_wait.setSingleShot(true);
    m_wait.setInterval(s_wait);
    m_wait.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_wait, &QTimer::timeout, this, &Sleeper::sink);
    m_sweep.setSingleShot(true);
    connect(&m_sweep, &QTimer::timeout, this, &Sleeper::clean);
    connect(app, &App::asideChanged, this, [this] { look(); });
    window->installEventFilter(this);
#ifdef Q_OS_WIN
    sleepers().append(this);
#endif
}

Sleeper::~Sleeper()
{
#ifdef Q_OS_WIN
    sleepers().removeOne(this);
#endif
    listen(false);
}

bool Sleeper::hidden() const
{
    return m_window->isVisible() && !m_window->isExposed() && !m_veiled;
}

bool Sleeper::covered() const
{
#ifdef Q_OS_WIN
    if (!m_app->aside() || !m_window->isVisible())
        return false;
    const HWND own = reinterpret_cast<HWND>(m_window->winId());
    RECT rect{};
    if (FAILED(DwmGetWindowAttribute(own, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))))
        return false;
    for (HWND over = GetWindow(own, GW_HWNDPREV); over; over = GetWindow(over, GW_HWNDPREV)) {
        if (hides(over, rect))
            return true;
    }
#endif
    return false;
}

Sleeper::Depth Sleeper::wanted() const
{
#ifdef Q_OS_WIN
    if (hidden() || covered())
        return Depth::Dark;
#else
    if (hidden())
        return Depth::Light;
#endif
    return m_app->aside() ? Depth::Light : Depth::Awake;
}

void Sleeper::look(bool now)
{
    if (m_waking)
        return;
    const Depth next = wanted();
    listen(m_app->aside());
    if (next < m_depth) {
        m_wait.stop();
        wake();
        // Beside a game still, only not covered: the pages go again when it stays like that.
        if (next != Depth::Awake)
            m_wait.start();
        return;
    }
    if (next == m_depth) {
        m_wait.stop();
    } else if (now) {
        sink();
    } else if (!m_wait.isActive()) {
        m_wait.start();
    }
}

void Sleeper::sink()
{
    m_wait.stop();
    const Depth next = wanted();
    if (next <= m_depth)
        return;
    if (next == Depth::Dark)
        darken();
    m_depth = next;
    if (!m_away) {
        m_away = true;
        QMetaObject::invokeMethod(m_window, "putAway");
    }
    // The pages are deleted once this turn is over.
    m_sweep.start(50);
}

void Sleeper::darken()
{
#ifdef Q_OS_WIN
    const QImage image = m_window->grabWindow();
    if (!image.isNull())
        m_cover = std::make_unique<SleepCover>(reinterpret_cast<HWND>(m_window->winId()), image);
    m_window->setPersistentSceneGraph(false);
    m_window->setPersistentGraphics(false);
    if (m_window->isExposed()) {
        // Behind the game, and for Windows still on screen. The picture stays over it, so whatever of it is seen after all
        // looks as it was left.
        if (m_cover)
            m_cover->show();
        m_veiled = true;
        tellExposed(m_window, false);
    }
#endif
}

void Sleeper::clean()
{
    if (m_depth == Depth::Awake)
        return;
    const bool dark = m_depth == Depth::Dark;
    // The scene graph goes here. It is let go of on the thread that drew it, and the device after that.
    m_app->rest(m_app->aside());
    if (dark && m_sweep.interval() < 300) {
        m_sweep.start(300);
        return;
    }
    if (dark) {
        dropGraphics();
        m_app->rest(m_app->aside());
    }
}

void Sleeper::wake()
{
    if (m_depth == Depth::Awake)
        return;
    [[maybe_unused]] const bool dark = m_depth == Depth::Dark;
    m_depth = Depth::Awake;
    m_waking = true;
    QElapsedTimer clock;
    clock.start();
    m_sweep.stop();
#ifdef Q_OS_WIN
    if (dark) {
        warmGraphics();
        if (m_cover)
            m_cover->show();
        qDebug() << "<> Shell: picture up after" << clock.elapsed() << "ms.";
    }
#endif
    if (m_away) {
        m_away = false;
        QMetaObject::invokeMethod(m_window, "takeOut");
    }
#ifdef Q_OS_WIN
    if (dark) {
        handGraphics(m_window);
        m_window->setPersistentSceneGraph(true);
        m_window->setPersistentGraphics(true);
        // The picture goes once the window has been drawn under it.
        connect(
            m_window, &QQuickWindow::frameSwapped, this,
            [this, clock] {
                m_cover.reset();
                qDebug() << "<> Shell: back after" << clock.elapsed() << "ms.";
            },
            static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
        if (m_veiled) {
            m_veiled = false;
            tellExposed(m_window, true);
        }
    }
#endif
    m_waking = false;
}

// Only while a game runs beside the window: nothing else needs to know what the other windows do.
void Sleeper::listen(bool on)
{
#ifdef Q_OS_WIN
    if (on == (m_hook != nullptr))
        return;
    if (on) {
        m_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, nullptr, somethingMoved, 0, 0,
                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    } else {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(m_hook));
        m_hook = nullptr;
    }
#else
    Q_UNUSED(on)
#endif
}

bool Sleeper::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
        case QEvent::Expose:
            if (m_waking)
                break;
#ifdef Q_OS_WIN
            // Windows had it painted, still behind the game. The window does not hear of it: for what draws it, it
            // stays out of sight until it is shown again in wake().
            if (m_veiled && m_window->isExposed() && covered()) {
                QWindowPrivate::get(m_window)->exposed = false;
                return true;
            }
#endif
            // Before the window itself hears of it, so what it draws with is there when it does.
            if (m_window->isExposed()) {
                m_veiled = false;
                if (m_depth == Depth::Dark)
                    wake();
            }
            QMetaObject::invokeMethod(this, [this] { look(); }, Qt::QueuedConnection);
            break;
        // Asked to close from the taskbar: it may have a question of its own about that.
        case QEvent::Close:
            if (m_veiled)
                wake();
            break;
        default:
            break;
    }
    return QObject::eventFilter(watched, event);
}

}  // namespace Portal
