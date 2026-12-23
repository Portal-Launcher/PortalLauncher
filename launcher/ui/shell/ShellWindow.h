// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <atomic>

class QQmlApplicationEngine;
class QQuickWindow;

namespace Portal {

class Accounts;
class Activity;
class App;
class Catalog;
class DiscoverImageProvider;
class Feed;
class Library;
class LibraryJobs;
class WayIn;
class PaletteBackend;
class Runtime;
class Settings;
class Setup;
class Storage;
class SettingsSyncBackend;
class Store;
class UiDriver;
class WardrobeBackend;
class WindowFrame;

// The main window of the new interface: a Qt Quick scene plus the objects
// that feed it. Created by Application; the older widget main window only
// exists behind it for the flows that have not been rebuilt yet. A window can
// be closed and made again in the same run (the game keeps going when the
// window is closed); the backend types are registered once for the process
// and hand out whichever window is current.
class Window : public QObject {
    Q_OBJECT

   public:
    explicit Window(QObject* parent = nullptr);
    ~Window() override;

    // False when the scene could not be loaded (missing files, a QML error); the
    // caller then falls back to the classic window. Loading is not the end of it:
    // drawing the first frame can still fail, which `failed` reports.
    bool load();

    void show(bool minimized = false);
    void raise();
    // A message in the window, once it is up to be read.
    void say(const QString& kind, const QString& title, const QString& detail);
    QQuickWindow* window() const { return m_window; }
    App* app() const { return m_app; }
    Library* library() const { return m_library; }
    Accounts* accounts() const { return m_accounts; }
    Catalog* catalog() const { return m_catalog; }
    Setup* setup() const { return m_setup; }
    Feed* feed() const { return m_feed; }
    // Made the first time something asks, so a launcher that never opens the wardrobe never reads the skins folder.
    WardrobeBackend* wardrobe();
    Settings* settings() const { return m_settings; }
    Storage* storage() const { return m_storage; }
    Activity* activity() const { return m_activity; }
    Runtime* runtime() const { return m_runtime; }
    SettingsSyncBackend* sync() const { return m_sync; }
    // Both made the first time something asks: the palette's index of worlds, servers and mods, and exporting.
    PaletteBackend* palette();
    LibraryJobs* jobs();
    WayIn* wayIn() const { return m_wayIn; }

    // The window the backend objects belong to right now.
    static Window* active() { return s_active; }

   signals:
    void closing();
    // The first frame was drawn, so the interface is really up.
    void ready();
    // The scene cannot draw (no usable graphics). The caller falls back to the classic window.
    void failed(const QString& reason);

   private:
    void restoreGeometry();
    void saveGeometry();
    void handleSceneError(const QString& reason);
    void deliverNotices();
    // A scripted run that stays open (UiDriver): the interface again, from the files in `dir`.
    QQuickWindow* reloadScene(const QString& dir);

    static Window* s_active;

    QQmlApplicationEngine* m_engine = nullptr;
    QQuickWindow* m_window = nullptr;
    Store* m_store = nullptr;
    Library* m_library = nullptr;
    App* m_app = nullptr;
    Accounts* m_accounts = nullptr;
    Catalog* m_catalog = nullptr;
    Setup* m_setup = nullptr;
    Feed* m_feed = nullptr;
    WardrobeBackend* m_wardrobe = nullptr;
    Settings* m_settings = nullptr;
    Storage* m_storage = nullptr;
    Activity* m_activity = nullptr;
    Runtime* m_runtime = nullptr;
    SettingsSyncBackend* m_sync = nullptr;
    PaletteBackend* m_palette = nullptr;
    LibraryJobs* m_jobs = nullptr;
    WayIn* m_wayIn = nullptr;
    WindowFrame* m_frame = nullptr;
    // The folder the interface was loaded from, when that was a disk.
    QString m_sceneDir;
    UiDriver* m_driver = nullptr;  // only with Launcher_UI_DRIVER
    std::atomic<bool> m_framed{ false };
    // The engine owns it.
    QPointer<DiscoverImageProvider> m_discoverImages;
    bool m_failed = false;

};

}  // namespace Portal
