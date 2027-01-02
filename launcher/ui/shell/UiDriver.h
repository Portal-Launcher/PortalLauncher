// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QWindow>
#include <memory>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

class QQmlEngine;
class QQuickItem;
class QQuickWindow;

namespace Portal {

// Runs the real window from a script, without anything appearing on the
// screen: the window is parked at the bottom-right corner, nearly
// transparent and never focused, and it takes its input from the script.
// Only built with Launcher_UI_DRIVER, and only active when PORTAL_UI_SCRIPT
// (a JSON list of steps) and PORTAL_UI_OUT (a folder) are set. Writes
// screenshots and results.json there, then quits the application. A run that
// does not finish in PORTAL_UI_TIMEOUT seconds (a dialog nobody can answer, a
// window that never loads) is ended with exit code 2, and one that had to use
// the classic window with 3.
// The steps are listed in tools/dev/LAB.md.
class UiDriver : public QObject {
    Q_OBJECT

   public:
    static bool requested();
    // Stray widget windows (a wizard, a message box) must not reach the
    // screen either, so they are rendered off screen while a script runs.
    static void guardWidgets(QObject* application);
    // The window fell back to the classic one, so there is no script to run. Writes
    // what happened and ends the process with a code of its own (3).
    static void finishAfterFallback(const QString& reason);
    // A window of a scripted run goes where nobody sees it.
    static void park(QQuickWindow* window);

    explicit UiDriver(QQmlEngine* engine, QObject* parent = nullptr);
    ~UiDriver() override;

    // Called once the scene is loaded; `show` then starts the script.
    void attach(QQuickWindow* window);
    void show();
    // Draws the interface again from its files, for a run that stays open: the folder that holds "Portal" (empty: the
    // one it came from). Returns the new window, or nothing when it could not load.
    void setReloader(std::function<QQuickWindow*(const QString& dir)> reload) { m_reload = std::move(reload); }
    // The window really closed (a "close" step that was let through): the run ends there.
    void windowClosed();

   private:
    struct FrameLog {
        QMutex mutex;
        QElapsedTimer clock;
        std::vector<qint64> stamps;  // nanoseconds
        bool recording = false;
        // When the recording began; with `edges` it and the moment it ends count as frames,
        // so a stall that is still going on when the step ends is seen too.
        qint64 began = 0;
        bool edges = false;

        void begin(bool withEdges = false);
        int count();
        QJsonObject end(double refreshHz);
    };

    // What the process has spent so far, in figures a busy machine does not bend much:
    // objects made and let go, and processor time (all threads, and the window's own).
    struct Cost {
        qint64 made = 0;
        qint64 gone = 0;
        double cpuMs = 0;
        double guiCpuMs = 0;
    };
    Cost cost() const;
    // What was spent since `before`, added to a step's row.
    QJsonObject spentSince(const Cost& before) const;
    // Memory, threads and objects right now; with `census` the window's objects by type.
    QJsonObject stats(const QJsonObject& step) const;
    // Something done a moment into a frames step: a key, a call, a click, or wheel turns.
    void act(const QJsonObject& then);

    void run();
    void next();
    // With PORTAL_UI_FOLLOW the end of a list of steps is not the end of the run: what they found is written down, and
    // the next list is waited for.
    void follow();
    void finish(bool timedOut = false, bool leave = true);
    void shot(const QString& name);
    // Waits until nothing on screen is loading, or the limit; says what was still on its way then.
    void whenSettled(int limitMs, const std::function<void(const QString& still)>& then);
    void note(const QJsonObject& step, const QJsonObject& data);
    void drag(const QJsonObject& step, const std::function<void()>& proceed);
    void animate(const QJsonObject& step, const std::function<void()>& proceed);
    double refresh() const;
    qint64 sinceProcessStart() const;
    QQuickItem* find(QQuickItem* root, const QString& name) const;
    QPoint target(const QJsonObject& step) const;

    QQuickWindow* m_window = nullptr;
    QJsonArray m_steps;
    QString m_out;
    FrameLog m_frames;
    QJsonArray m_results;
    QStringList m_warnings;
    int m_index = 0;
    std::function<QQuickWindow*(const QString& dir)> m_reload;
    // The folder new lists of steps arrive in, one file "next.json" at a time.
    QString m_follow;
    // The last close step asked to leave the ending to the launcher.
    bool m_natural = false;
    // What the process had spent when a traceBegin step ran.
    Cost m_traceFrom;

    // Time since the process was created, measured when the driver started.
    QElapsedTimer m_clock;
    qint64 m_startedAt = 0;
    qint64 m_loadedAt = 0;
    qint64 m_firstFrameAt = -1;
    // The window's thread, for its share of the processor (a HANDLE on Windows).
    void* m_guiThread = nullptr;
    bool m_reallyHidden = false;
    std::unique_ptr<QWindow> m_over;
};

}  // namespace Portal
