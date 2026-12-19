#pragma once
#include "minecraft/update/GameFiles.h"
#include "net/NetJob.h"
#include "tasks/Task.h"
class FileCheckTask;
class MinecraftInstance;
struct AssetsIndex;

class AssetUpdateTask : public Task {
    Q_OBJECT
   public:
    AssetUpdateTask(MinecraftInstance* inst);
    virtual ~AssetUpdateTask() = default;

    void executeTask() override;

    bool canAbort() const override;

   public:
    static QString resourceUrl();

    /// Where the list of sounds, languages and icons with this id is kept.
    static QString indexPath(const QString& id);
    /// The files an index names, each once, for GameFiles::check.
    static QList<GameFiles::Wanted> wantedFiles(const AssetsIndex& index);

   private slots:
    void assetIndexFinished();
    void assetsChecked();
    void assetIndexFailed(QString reason);
    void assetsFailed(QString reason);

   public slots:
    bool abort() override;

   private:
    MinecraftInstance* m_inst;
    NetJob::Ptr downloadJob;
    shared_qobject_ptr<FileCheckTask> m_check;
    // Filled in by the check on its worker thread, read once it is done.
    std::shared_ptr<AssetsIndex> m_index;
};
