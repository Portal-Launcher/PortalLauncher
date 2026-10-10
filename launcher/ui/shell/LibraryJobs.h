// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include "tasks/Task.h"

class BaseInstance;

namespace Portal {

class App;
class Library;

// Exporting an instance from the new window: as a whole (a zip this launcher and
// its relatives can import), or as a Modrinth or CurseForge pack. The same tasks
// the classic dialogs run, with the questions asked in the window instead.
class LibraryJobs : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportChanged)
    // 0 to 1, or -1 while there is nothing to measure yet.
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportProgressChanged)
    Q_PROPERTY(QString exportStage READ exportStage NOTIFY exportProgressChanged)

   public:
    LibraryJobs(Library* library, App* app, QObject* parent = nullptr);

    bool exporting() const { return m_exporting; }
    double exportProgress() const { return m_progress; }
    QString exportStage() const { return m_stage; }

    // What the export dialog starts from: { name, version, summary, author, optionalFiles,
    // formats: [{ key, label, available, why }] }
    Q_INVOKABLE QVariantMap exportDefaults(QObject* instance) const;
    // The system's "save as". Empty when the person backed out.
    Q_INVOKABLE QString chooseExportFile(QObject* instance, const QString& format, const QString& name);
    // spec: { format, output, name, version, summary, author, optionalFiles, worlds, screenshots, backups }
    // Ends in `exported` or `exportFailed`.
    Q_INVOKABLE void exportInstance(QObject* instance, const QVariantMap& spec);
    Q_INVOKABLE void cancelExport();
    // The system's "open file" for a pack to start a new instance from. Empty when the person backed out.
    Q_INVOKABLE QString choosePackFile();
    // Opens the folder a file is in.
    Q_INVOKABLE void reveal(const QString& path);

   signals:
    void exportChanged();
    void exportProgressChanged();
    void exported(const QString& name, const QString& path);
    void exportFailed(const QString& name, const QString& reason);

   private:
    void run(Task* task, const QString& name, const QString& output);
    void finish();
    void setStage(const QString& stage, double progress);

    Library* m_library;
    App* m_app;
    bool m_exporting = false;
    bool m_cancelled = false;
    double m_progress = -1;
    QString m_stage;
    QPointer<Task> m_task;
};

}  // namespace Portal
