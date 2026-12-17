#pragma once
#include "minecraft/update/GameFiles.h"
#include "net/NetJob.h"
#include "tasks/Task.h"
class FileCheckTask;
class MinecraftInstance;

class LibrariesTask : public Task {
    Q_OBJECT
   public:
    LibrariesTask(MinecraftInstance* inst);
    virtual ~LibrariesTask() = default;

    void executeTask() override;

    bool canAbort() const override;

    /// The client jar and every library this instance starts with, for GameFiles::check.
    static QList<GameFiles::Wanted> wantedFiles(MinecraftInstance* inst);

   private slots:
    void filesChecked();
    void jarlibFailed(QString reason);

   public slots:
    bool abort() override;

   private:
    MinecraftInstance* m_inst;
    shared_qobject_ptr<FileCheckTask> m_check;
    NetJob::Ptr downloadJob;
};
