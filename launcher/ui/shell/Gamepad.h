// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QString>

class QQuickItem;
class QQuickWindow;
class QTimer;

namespace Portal {

class Window;

// Game controllers, read for the interface and never for the game: which buttons were
// pressed, which way the left stick or the pad points, and how far the right stick leans.
// On Windows they come through XInput, which is also how a Steam Deck running Portal under
// Proton, Steam Input in Big Picture and any Xbox pad arrive. While the window is not the
// one in front nothing is read, so a game started from Portal never steers it.
//
// It also says where Portal is running: on a Steam Deck, or started from Steam's
// controller interface (Big Picture or the Deck's Game Mode), where a television or a
// handheld is the likely screen.
class Gamepad : public QObject {
    Q_OBJECT
    // A controller is plugged in or paired.
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    // The last thing anybody touched was a controller (not the mouse or the keyboard).
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool steamDeck READ steamDeck CONSTANT)
    Q_PROPERTY(bool bigScreen READ bigScreen CONSTANT)
    // Whether controllers can be read on this system at all.
    Q_PROPERTY(bool supported READ supported CONSTANT)
    // Off, Portal leaves controllers alone (Settings, Controller).
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)

   public:
    explicit Gamepad(QObject* parent = nullptr);
    ~Gamepad() override;

    static Gamepad* of(Window* window);

    bool connected() const { return m_connected; }
    bool active() const { return m_active; }
    void setActive(bool active);
    bool steamDeck() const { return m_steamDeck; }
    bool bigScreen() const { return m_bigScreen; }
    bool supported() const;
    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);

    // Portal was started on a Steam Deck, or from Steam's controller interface (Big Picture,
    // or the Deck's Game Mode). Read from what Steam tells the programs it starts.
    static bool onSteamDeck();
    static bool startedBigScreen();

    // A key as if it were typed. Given to the item alone (it is not passed on to the items
    // around it), or with `whole` to the window the way a real key goes, shortcuts included.
    // True when something took it.
    Q_INVOKABLE bool sendKey(QQuickItem* item, int key, int modifiers = 0, bool whole = false);
    // Text typed into the item as if from a keyboard, so it hears it the way it hears typing.
    Q_INVOKABLE void typeText(QQuickItem* item, const QString& text);
    // What the item does when pressed, the way a screen reader presses it. False when it has
    // no such action.
    Q_INVOKABLE bool press(QQuickItem* item);
    // A right click in the middle of the item, for what it offers in a menu.
    Q_INVOKABLE void contextClick(QQuickItem* item);
    // As if a button were pressed or the pad pushed, for scripted runs.
    Q_INVOKABLE void simulate(const QString& name);

   signals:
    void connectedChanged();
    void enabledChanged();
    void activeChanged();
    // a, b, x, y, lb, rb, lt, rt, start, back, ls, rs. lt and rt repeat while held.
    void button(const QString& name, bool repeat);
    // up, down, left or right: once, then again while held.
    void move(const QString& direction, bool repeat);
    // The right stick, -1 to 1 each way after the dead zone, every frame it leans.
    void scroll(qreal x, qreal y);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    struct Held {
        bool down = false;
        qint64 since = 0;
        qint64 next = 0;
    };

    void poll();
    void scan();
    // How often to look: every frame while it is used, less at rest, hardly at all from behind a game.
    void pace();
    // Portal's own window has the keyboard: no Windows dialog (a file picker) is over it.
    bool steering() const;
    void apply(quint32 buttons, qreal lx, qreal ly, qreal rx, qreal ry, qreal lt, qreal rt);
    void edge(const QString& name, bool down, Held& held, bool repeats, bool isMove);
    void hideCursor(bool hide);

    QTimer* m_timer = nullptr;
    QElapsedTimer m_clock;
    bool m_connected = false;
    bool m_active = false;
    bool m_cursorHidden = false;
    bool m_steamDeck = false;
    bool m_bigScreen = false;
    QPoint m_cursor;
    // A key this sends is on its way: the keyboard is not being used.
    bool m_sending = false;
    bool m_enabled = true;
    qint64 m_lastScan = -1;
    // When the controller was last held or leaned on.
    qint64 m_lastInput = -1;
    // The right stick was pushed well past its middle and is scrolling until it comes back.
    bool m_scrolling = false;
    quint32 m_pads = 0;  // which of the four slots have a controller
    QHash<QString, Held> m_held;

    struct Api;
    Api* m_api = nullptr;
};

}  // namespace Portal
