// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Modrinth Shared Instances support
 *
 *  Brings a joined ("member") instance up to the latest version of its
 *  shared instance: downloads added/changed content, removes content the
 *  owner removed, applies shared configs, and updates the Minecraft/loader
 *  versions if the owner changed them.
 */
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QPair>
#include <QSet>
#include <QTemporaryDir>
#include <atomic>
#include <functional>
#include <memory>

#include "ModrinthSharedAttachment.h"
#include "ModrinthSharedSettle.h"
#include "minecraft/ServersDat.h"
#include "net/NetJob.h"
#include "store/ContentSwap.h"
#include "tasks/Task.h"

class MinecraftInstance;
class BaseInstance;

class ModrinthSharedSyncTask : public Task {
    Q_OBJECT
   public:
    /** softFail: never report failure (used before launch, where playing the
     *  previous version beats blocking the game). */
    ModrinthSharedSyncTask(BaseInstance* instance, bool softFail);
    ~ModrinthSharedSyncTask() override = default;

    bool updated() const { return m_updated; }
    /** Why a newer version that is there did not go in. Empty when it did, when there is none, and when the
     *  player said no. Says what the player has now, which is the version from before unless only the very
     *  last step failed. */
    QString trouble() const { return m_trouble; }
    int appliedVersion() const { return m_attachment.appliedVersion; }
    /** The caller already showed what this version adds and the user agreed, so the task does not ask again.
     *  When the owner has pushed another one meanwhile, the task fails instead of putting that in unseen. */
    void setConfirmedVersion(int version) { m_confirmedVersion = version; }
    /** The player was asked about files Modrinth cannot vouch for and said no. */
    bool declined() const { return m_declined; }
    /** The new window asks about files Modrinth cannot vouch for itself: with an asker set the
     *  task hands it the file names and the change list and waits for the answer instead of
     *  opening a message box. */
    using Asker = std::function<void(const QStringList& files, const QStringList& changes, std::function<void(bool)> answer)>;
    void setAsker(Asker asker) { m_asker = std::move(asker); }
    QStringList changeLog() const { return m_changeLog; }
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    struct TargetFile {
        QString rel;   // relative to game root
        QString url;
        QString sha1;  // empty for external files
        qint64 size = -1;
        QString source;
        QString fileName;
        QString projectId;    // Modrinth-hosted files only
        QString optionalKey;  // non-empty when the owner marked this optional
        QString link;         // external files: the address without what changes from one request to the next
        QString staged;       // where the new bytes are; empty when the file that is there is the right one
        bool switchedOff = false;
    };

    // Once nobody else works on this pack.
    void begin();
    void askLatest();
    void onLatestVersion(const QJsonObject& version);
    void resolveNextVersionChunk();
    void resolveProjects();
    void fetchShareMeta();
    void buildTargetsAndDownload();
    // The files, by place in m_targets, that this PC does not have a copy of.
    void download(const QList<int>& wanted);
    void afterDownloads();
    // Looks at what came and what is there, off the GUI thread, and then settled().
    void settle();
    void settled(const ModrinthShared::SettleAnswer& answer);
    void askAboutUnverified(const QStringList& files, std::function<void()> yes);
    void adoptOwnerIcon(std::function<void()> next);
    // Copies the worlds first when Minecraft itself changes, which a world does not come back from.
    void keepWorlds(std::function<void()> next);
    // The one moment anything of the player's instance changes.
    void swapIn();
    void finish();

    /** `quiet`: nothing went wrong, there is just no update to have. */
    void softOrFail(const QString& message, bool quiet = false);
    /** True when the user aborted; emits aborted() exactly once. Call at the
     *  top of every async continuation so a task that was aborted during the
     *  resolution phase never emits succeeded or failed afterwards. */
    bool bailIfAborted();

    MinecraftInstance* m_instance = nullptr;
    bool m_soft = false;
    int m_confirmedVersion = -1;
    bool m_externalConfirmed = false;
    bool m_declined = false;
    bool m_swapped = false;
    Asker m_asker;
    // Waiting for the asker's answer; an abort meanwhile ends the task at once.
    bool m_askPending = false;
    bool m_waitingTurn = false;
    bool m_updated = false;
    // The owner has a version this instance does not.
    bool m_newer = false;
    QString m_trouble;
    std::atomic_bool m_aborted{ false };
    bool m_abortEmitted = false;

    ModrinthShared::Attachment m_attachment;
    QJsonObject m_remoteVersion;
    QStringList m_versionIdsPending;
    int m_versionChunkIndex = 0;
    QJsonArray m_resolvedVersions;
    QJsonArray m_resolvedProjects;

    QList<TargetFile> m_targets;
    std::unique_ptr<ContentSwap> m_swap;
    QHash<QString, QString> m_leaving;  // files this version no longer has -> the hash they came with
    QStringList m_otherNames;           // the other name (with or without .disabled) of a file that comes in
    ModrinthShared::SettleAnswer m_settled;
    QList<QPair<QString, QString>> m_downloadedFiles;  // (path, sha1) fetched this run
    QString m_configBundleUrl;
    QString m_shareMetaUrl;
    QSet<QString> m_optionalProjects;
    QSet<QString> m_optionalFiles;
    QList<ServersDat::Entry> m_metaServers;  // the owner's shared server list
    QStringList m_changeLog;
    QTemporaryDir m_tempDir;

    NetJob::Ptr m_downloadJob;
};
