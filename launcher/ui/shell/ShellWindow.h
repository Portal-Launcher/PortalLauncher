// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>

class QQmlApplicationEngine;
class QQuickWindow;

namespace Portal {

class App;
class Library;
class Store;
class UiDriver;
class WindowFrame;

// The main window of the new interface: a Qt Quick scene plus the objects
// that feed it. Created once by Application; the older widget main window
// only exists behind it for the flows that have not been rebuilt.
class Window : public QObject {
    Q_OBJECT

   public:
    explicit Window(QObject* parent = nullptr);
    ~Window() override;

    // False when the scene could not be loaded (a broken graphics stack, for
    // example); the caller then falls back to the classic window.
    bool load();

    void show(bool minimized = false);
    void raise();
    QQuickWindow* window() const { return m_window; }
    App* app() const { return m_app; }

   signals:
    void closing();

   private:
    void restoreGeometry();
    void saveGeometry();

    QQmlApplicationEngine* m_engine = nullptr;
    QQuickWindow* m_window = nullptr;
    Store* m_store = nullptr;
    Library* m_library = nullptr;
    App* m_app = nullptr;
    WindowFrame* m_frame = nullptr;
    UiDriver* m_driver = nullptr;  // only with Launcher_UI_DRIVER
};

}  // namespace Portal
