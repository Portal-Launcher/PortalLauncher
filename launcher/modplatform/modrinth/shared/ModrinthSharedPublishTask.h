// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Modrinth Shared Instances support
 *
 *  Publishes ("pushes") the current content of an instance to its shared
 *  instance on the Modrinth service, creating the share on first use.
 */
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

#include "ModrinthSharedAttachment.h"
#include "minecraft/ServersDat.h"
#include "tasks/Task.h"

class MinecraftInstance;
class BaseInstance;

class ModrinthSharedPublishTask : public Task {
    Q_OBJECT
   public:
    ModrinthSharedPublishTask(BaseInstance* instance, bool force, std::optional<QString> configSpecOverride = std::nullopt);
    ~ModrinthSharedPublishTask() override = default;

    bool pushed() const { return m_pushed; }
    int pushedVersion() const { return m_pushedVersion; }
    int skippedDisabled() const { return m_skippedDisabled; }
    /** What is in the instance's folders and does not travel with a shared pack, in words. */
    QStringList leftOut() const;
    /** The optional-mods lists to push with, for a first share that has no attachment to read them from yet. */
    void setOptional(const QStringList& projects, const QStringList& files)
    {
        m_optionalOverride = true;
        m_optionalProjects = projects;
        m_optionalFiles = files;
    }

    bool abort() override;

   protected:
    void executeTask() override;

   private:
    struct ContentFile {
        QString fileName;
        QString absPath;
        QString type;  // mod / resourcepack / shader / datapack
        QString sha1;
        qint64 size = 0;
        QString versionId;  // set when the file is hosted on Modrinth
    };

    struct ScanResult {
        QList<ContentFile> files;
        QStringList configPaths;      // relative to <gameRoot>/config
        QStringList configHashLines;  // "rel:sha1" per selected config file
        QList<ServersDat::Entry> servers;  // the owner's multiplayer server list
        int skippedDisabled = 0;
        int unpacked = 0;     // resource packs and shaders that are folders
        int nested = 0;       // mods in folders inside the mods folder
        int configsLeft = 0;  // chosen, and too big, too many or no settings
        QString fingerprint;  // of the folders as they were before the first file was read
        QString unreadable;   // a file that is there and could not be read
    };

    /** True when the user aborted; emits aborted() exactly once. Call at the
     *  top of every async continuation. */
    bool bailIfAborted();
    /** Worker-thread body: everything it needs arrives as value copies. */
    ScanResult scanContent(const QString& gameRoot, const QString& instanceRoot, const QString& configSpec);
    // Once nobody else works on this pack.
    void begin();
    void afterScan(const ScanResult& scan);
    void classifyNextChunk();
    void afterClassify();
    void ensureRemoteInstance(std::function<void()> next);
    void createRemoteVersion();
    void pumpUploads();
    void startOneUpload(const QJsonObject& upload);
    void uploadIconIfChanged(std::function<void()> next);
    void finish(int version);
    bool save();

    QString computeSignature() const;
    QString buildConfigBundleFile();
    QByteArray buildShareMetaBytes() const;
    QString optionalListsFingerprint() const;

    MinecraftInstance* m_instance = nullptr;
    bool m_force = false;
    std::optional<QString> m_configSpecOverride;
    bool m_optionalOverride = false;
    QStringList m_optionalProjects;
    QStringList m_optionalFiles;

    ModrinthShared::Attachment m_attachment;
    bool m_hasAttachment = false;

    QList<ContentFile> m_files;
    QStringList m_pendingHashes;
    int m_hashChunkIndex = 0;
    QStringList m_modrinthIds;
    QList<ContentFile> m_externalFiles;
    QStringList m_configPaths;  // relative to <gameRoot>/config

    QString m_gameVersion;
    QString m_loader;
    QString m_loaderVersion;
    QString m_environment;  // gameVersion/loader/loaderVersion|configSpec
    QString m_signature;    // full content signature, computed once per run
    QStringList m_configHashLines;  // from the scan; feeds computeSignature
    QList<ServersDat::Entry> m_sharedServers;  // from the scan; rides the share metadata

    std::atomic_bool m_aborted{ false };
    bool m_abortEmitted = false;
    bool m_waitingTurn = false;
    QString m_fingerprint;
    std::unique_ptr<QTemporaryDir> m_configTempDir;  // holds the config bundle during upload

    QJsonArray m_uploads;  // external_files from the createVersion response
    int m_uploadIndex = 0;
    int m_activeUploads = 0;
    int m_uploadedCount = 0;
    bool m_uploadFailed = false;
    int m_newVersion = -1;

    bool m_pushed = false;
    int m_pushedVersion = -1;
    int m_skippedDisabled = 0;
    int m_unpacked = 0;
    int m_nested = 0;
    int m_configsLeft = 0;
};
