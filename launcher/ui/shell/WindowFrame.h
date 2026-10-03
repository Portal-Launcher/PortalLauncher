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

   private:
    QPointer<QWindow> m_window;
    bool m_active = false;
};

}  // namespace Portal
