// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "ExportSift.h"
#include "minecraft/ModSides.h"
#include "tasks/Task.h"

class BaseInstance;

namespace Portal {

class App;
class ExportSecrets;
class InstanceExportFiles;
class InstanceTransfer;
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
    // The files an export would take, to tick one by one. Empty until lookAtFiles().
    Q_PROPERTY(QObject* files READ files CONSTANT)
    // Makes a copy of an instance (an InstanceTransfer).
    Q_PROPERTY(QObject* copier READ copier CONSTANT)
    // What of it may hold something private (ExportSecrets). Empty until lookForSecrets().
    Q_PROPERTY(QObject* secrets READ secrets CONSTANT)

    // For files that go to a server: { state: "", "reading" or "done", left: [name], unsure: [name] }. `left` is what only
    // players need, which is the group "players" of `files`.
    Q_PROPERTY(QVariantMap serverMods READ serverMods NOTIFY serverModsChanged)

   public:
    LibraryJobs(Library* library, App* app, QObject* parent = nullptr);

    bool exporting() const { return m_exporting; }
    double exportProgress() const { return m_progress; }
    QString exportStage() const { return m_stage; }
    QObject* files() const;
    QObject* copier() const;
    QObject* secrets() const;
    QVariantMap serverMods() const;

    // What the export dialog starts from: { name, version, summary, author, optionalFiles,
    // formats: [{ key, label, available, why }] }
    Q_INVOKABLE QVariantMap exportDefaults(QObject* instance) const;
    // The system's "save as". Empty when the person backed out.
    Q_INVOKABLE QString chooseExportFile(QObject* instance, const QString& format, const QString& name);
    // spec: { format, output, name, version, summary, author, optionalFiles, worlds, screenshots, backups, settings,
    // playtime }
    // What was unticked in `files` stays out too, when they were looked at for this instance and format, and
    // so does what `secrets` names and was not included there.
    // Ends in `exported`, in `exportFailed`, or in `exportUndecided` with nothing written: something private turned up
    // that the dialog has not shown yet.
    Q_INVOKABLE void exportInstance(QObject* instance, const QVariantMap& spec);
    Q_INVOKABLE void lookAtFiles(QObject* instance, const QString& format);
    // Looks for something private in what an export with this spec would take.
    Q_INVOKABLE void lookForSecrets(QObject* instance, const QVariantMap& spec);
    // Forgets the files and what was ticked.
    Q_INVOKABLE void forgetFiles();
    Q_INVOKABLE void lookAtMods(QObject* instance);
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
    void exportUndecided();
    void serverModsChanged();

   private:
    void run(Task* task, const QString& name, const QString& output, const QString& stayed);
    ExportSift::Ask askFor(const BaseInstance* instance, const QVariantMap& spec) const;
    // The last look before writing. `then` runs when there is nothing left to ask.
    void sift(const ExportSift::Ask& ask, BaseInstance* instance, const QString& name, std::function<void(const ExportSift::Answer& answer)> then);
    // What was unticked, relative to the instance folder.
    QSet<QString> unticked(const BaseInstance* instance, const QString& format) const;
    void finish();
    void setStage(const QString& stage, double progress);

    InstanceExportFiles* m_files;
    InstanceTransfer* m_copier;
    ExportSecrets* m_secrets;
    QString m_filesFor;
    QString m_modsFor;
    QString m_modsState;
    QList<ModSides::Mod> m_mods;
    Library* m_library;
    App* m_app;
    bool m_exporting = false;
    double m_progress = -1;
    QString m_stage;
    QPointer<Task> m_task;
};

}  // namespace Portal
