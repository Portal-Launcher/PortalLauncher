// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include "ExportSift.h"
#include "tasks/Task.h"

class MinecraftInstance;

namespace Portal {

class ExportSecrets;
class InstanceExportFiles;
class InstanceItem;
class Library;

// Making a copy of an instance and writing one out as a file, without the
// classic dialogs: the page asks the questions, this runs the launcher's own
// copy and export tasks and reports how far they are.
class InstanceTransfer : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // "", "copy" or "export"
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    // What the export dialog starts with: { name, version, summary, author }, as the instance last used them.
    Q_PROPERTY(QVariantMap exportDefaults READ exportDefaults NOTIFY instanceChanged)
    // CurseForge takes no snapshots.
    Q_PROPERTY(bool curseForgeAllowed READ curseForgeAllowed NOTIFY instanceChanged)
    // The files an export would take, to tick one by one. Empty until lookAtFiles().
    Q_PROPERTY(QObject* files READ files CONSTANT)
    // What of it may hold something private (ExportSecrets). Empty until lookForSecrets().
    Q_PROPERTY(QObject* secrets READ secrets CONSTANT)

   public:
    explicit InstanceTransfer(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QString busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    QVariantMap exportDefaults() const;
    bool curseForgeAllowed() const;
    QObject* files() const;
    QObject* secrets() const;

    // A name no instance has yet: "Name (copy)", "Name (copy 2)", ...
    Q_INVOKABLE QString copyName() const;
    // options: { worlds, playtime, settings, resourcePacks, shaderPacks, servers, mods, screenshots } (all true when left out).
    // Ends in `copied` with the new instance, or `failed`.
    Q_INVOKABLE void duplicate(const QString& name, const QVariantMap& options);

    // Asks where to save, with the system's own file dialog. Ends in `fileChosen`; nothing when the person backs out.
    Q_INVOKABLE void chooseFile(const QString& format);
    // format: "zip" (the whole instance, for another PC), "mrpack" (Modrinth), "curseforge".
    // options: { name, version, summary, author, worlds, screenshots, settings, playtime, optionalFiles }.
    // What was unticked in `files` stays out too, when they were looked at for this format, and so does what `secrets`
    // names and was not included there.
    // Ends in `exported` with the file and a sentence about what stayed here, in `failed`, or in `undecided` with
    // nothing written: something private turned up that the page has not shown yet.
    Q_INVOKABLE void exportTo(const QString& format, const QString& file, const QVariantMap& options);
    Q_INVOKABLE void lookAtFiles(const QString& format);
    // Looks for something private in what an export with these choices would take.
    Q_INVOKABLE void lookForSecrets(const QString& format, const QVariantMap& options);
    // Forgets the files and what was ticked.
    Q_INVOKABLE void forgetFiles();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reveal(const QString& file);

    // The file name an export starts with, and the ending a format needs.
    static QString suggestedFile(const QString& name, const QString& version, const QString& format);
    static QString withEnding(const QString& file, const QString& format);
    // Whether a path (relative to the game folder, forward slashes) is left out of an export.
    // Logs, crash reports and caches always are; worlds, screenshots and the player's own settings by choice.
    static bool leftOut(const QString& relativePath, bool worlds, bool screenshots, bool settings);
    // Whether that path is one of the player's own settings, or a copy of them: servers.dat_old, or one that was damaged.
    static bool isSettings(const QString& relativePath);
    // The same as leftOut for a whole instance, with the path relative to the instance folder and `game` the game folder in it.
    static bool leftOutOfZip(const QString& relativePath, const QString& game, bool worlds, bool screenshots, bool settings);
    // The same for a pack, with the path relative to the game folder.
    static bool leftOutOfPack(const QString& relativePath, bool worlds, bool screenshots, bool settings);
    // The first name of the form "base (copy)", "base (copy 2)" that is not taken.
    static QString freeCopyName(const QString& base, const QStringList& taken);

   signals:
    void instanceChanged();
    void busyChanged();
    void progressChanged();
    void fileChosen(const QString& format, const QString& file);
    void copied(QObject* instance);
    void exported(const QString& file, const QString& stayed);
    void undecided();
    void failed(const QString& reason);

   private:
    ExportSift::Ask askFor(MinecraftInstance* instance, const QString& format, const QVariantMap& options) const;
    // The last look before writing. `then` runs when there is nothing left to ask.
    void sift(const ExportSift::Ask& ask, std::function<void(const ExportSift::Answer& answer)> then);
    void run(const QString& what, Task* task, std::function<void(bool ok, const QString& reason)> then);
    void handOverCopy(QPointer<Library> library, const QString& id, int tries);
    void setBusy(const QString& busy);

    QPointer<InstanceItem> m_item;
    InstanceExportFiles* m_files;
    ExportSecrets* m_secrets;
    QString m_filesFormat;
    QPointer<Task> m_task;
    QString m_busy;
    double m_progress = 0;
    QString m_stage;
};

}  // namespace Portal
