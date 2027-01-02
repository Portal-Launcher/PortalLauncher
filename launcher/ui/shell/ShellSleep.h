// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QObject>
#include <QTimer>
#include <memory>

class QQuickWindow;

namespace Portal {

class App;
class SleepCover;

// Lets go of most of the window while nobody can see it, and has it back before anybody notices.
//
// Ten seconds after it was minimized, or covered whole by the game that runs, a picture of it is kept and everything
// it is drawn with goes: the scene graph, the graphics device and with it the driver, and the pages that are not open
// (putAway in Main.qml). The open page, every dialog and what is typed in them stay as they are, and so does all that
// works behind the window. Only beside a game, with a part of the window still showing, the pages go and the drawing stays.
//
// Coming back, the picture is up at once, and the window is drawn under it before it goes.
class Sleeper : public QObject {
    Q_OBJECT

   public:
    Sleeper(QQuickWindow* window, App* app, QObject* parent);
    ~Sleeper() override;

    // Asks again how much of the window can go. `now` leaves out the wait (scripted runs).
    void look(bool now = false);
    bool sleeping() const { return m_depth == Depth::Dark; }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    // Awake; its other pages away; nothing drawn at all.
    enum class Depth { Awake, Light, Dark };

    bool hidden() const;
    bool covered() const;
    Depth wanted() const;
    void sink();
    void darken();
    void wake();
    void clean();
    void listen(bool on);

    QQuickWindow* m_window;
    App* m_app;
    QTimer m_wait;
    QTimer m_sweep;
    Depth m_depth = Depth::Awake;
    bool m_away = false;
    // The window can be seen as far as Qt was told by Windows, and was told otherwise by us.
    [[maybe_unused]] bool m_veiled = false;
    bool m_waking = false;
    std::unique_ptr<SleepCover> m_cover;
    [[maybe_unused]] void* m_hook = nullptr;
};

}  // namespace Portal
