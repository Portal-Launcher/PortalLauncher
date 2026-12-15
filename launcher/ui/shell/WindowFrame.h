// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractNativeEventFilter>
#include <QColor>
#include <QObject>
#include <QPointer>

class QWindow;

namespace Portal {

// Lets the interface draw into the title bar area while the window keeps
// everything else Windows gives a normal window: resize borders, shadow,
// rounded corners, snapping, maximize and minimize animations.
// On other platforms this does nothing and the system frame stays.
//
// It never makes the system window itself. It hears every message the process
// gets, and asking the window for its handle from there (winId) re-creates the
// system window once it has been closed: the launcher did that for every message
// after its window closed, about 500 a second, each try failing and leaking
// window manager objects until Windows refused the process any more.
class WindowFrame : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT

   public:
    explicit WindowFrame(QWindow* window, QObject* parent = nullptr);
    ~WindowFrame() override;

    // True when the title bar was taken over and the interface should draw
    // its own window buttons.
    bool active() const { return m_active; }

    void setBorderColor(const QColor& color, bool dark);

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    // The system window was made (again): take it over and give it the border colour.
    void adopt();
    void paintBorder();

    QPointer<QWindow> m_window;
    // The system window while it exists, null once it is gone. Never asked of Qt from the filter.
    void* m_hwnd = nullptr;
    QColor m_border;
    bool m_dark = false;
    bool m_hasBorder = false;
    bool m_active = false;
};

}  // namespace Portal
