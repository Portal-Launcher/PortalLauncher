// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>

#include "store/FolderMove.h"

namespace Portal {

class App;
class Library;
class Store;

// Instance folders that a cloud client keeps in sync, and the way out of that: says once why it is trouble
// and moves the folder to a place on this PC. The copying is FolderMove's; this decides when to ask, keeps
// games from starting meanwhile, points the launcher at the new folder, and asks about the old one.
class SyncedFolders : public QObject {
    Q_OBJECT
    // "": nothing to say. ask: a synced folder was found. interrupted: a move was cut off. working: copying or
    // checking. moved: done, the old copy waits for an answer. removing: the old copy goes. failed: see error.
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    // OneDrive, Dropbox, ...
    Q_PROPERTY(QString service READ service NOTIFY changed)
    Q_PROPERTY(QString from READ shownFrom NOTIFY changed)
    // Where it would go, "" while a place is being looked for.
    Q_PROPERTY(QString to READ shownTo NOTIFY changed)
    // Why `to` cannot take it.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Taking a stopped move back.
    Q_PROPERTY(bool undoing READ undoing NOTIFY changed)
    // counting, copying, checking, removing
    Q_PROPERTY(QString step READ step NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double doneBytes READ doneBytes NOTIFY progressChanged)
    Q_PROPERTY(double totalBytes READ totalBytes NOTIFY progressChanged)

   public:
    SyncedFolders(App* app, Library* library, Store* store, QObject* parent);
    ~SyncedFolders() override;

    static SyncedFolders* of(QObject* window);

    QString stage() const { return m_stage; }
    QString service() const { return m_service; }
    QString shownFrom() const;
    QString shownTo() const;
    QString problem() const { return m_problem; }
    bool looking() const { return m_looking; }
    QString error() const { return m_error; }
    bool undoing() const { return m_undoing; }
    QString step() const { return m_step; }
    double progress() const { return m_total > 0 ? static_cast<double>(m_done) / static_cast<double>(m_total) : 0; }
    double doneBytes() const { return static_cast<double>(m_done); }
    double totalBytes() const { return static_cast<double>(m_total); }

    // Looks at the instance folders on a worker thread and asks about the first one that is synced and was
    // not said to be fine.
    Q_INVOKABLE void look();
    // Asks about this folder, whatever was answered before.
    Q_INVOKABLE void offer(const QString& path, const QString& service = QString());

    Q_INVOKABLE void chooseTarget();
    // Copies, or goes on with a copy that was cut off.
    Q_INVOKABLE void start();
    // Not now. With `never`, not for this folder again.
    Q_INVOKABLE void dismiss(bool never);
    // Stops the copy and takes it back, so everything is as it was.
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void keepOld();
    Q_INVOKABLE void removeOld();

   signals:
    void changed();
    void progressChanged();
    // The dialog should be up.
    void wanted();

   private:
    void set(const QString& stage, const QString& error = QString());
    void pickUp();
    void findPlace(const QString& chosen = QString());
    bool switchOver();
    void copied(const FolderMove::Outcome& outcome);
    void onWorker(std::function<FolderMove::Outcome(const FolderMove::Report&)> work, std::function<void(const FolderMove::Outcome&)> then);
    bool blocked();
    QString notes() const;
    static QString okKey(const QString& path);

    App* m_app;
    Library* m_library;
    Store* m_store;
    QString m_stage;
    QString m_service;
    QString m_from;
    QString m_to;
    QString m_problem;
    QString m_error;
    QString m_step;
    QString m_job;
    qint64 m_done = 0;
    qint64 m_total = 0;
    bool m_looking = false;
    bool m_undoing = false;
    // The latest search for a place; the answer of an earlier one is dropped.
    int m_search = 0;
    // Outlives this object: the worker may still be looking at it.
    std::shared_ptr<std::atomic_bool> m_stop;
};

}  // namespace Portal
