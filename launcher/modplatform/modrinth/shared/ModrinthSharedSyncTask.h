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
#include <QHash>
#include <QPair>
#include <QSet>
#include <QTemporaryDir>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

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
    /** The caller already showed what this version adds, with these files Modrinth cannot vouch for, and the user
     *  agreed, so the task does not ask about them again. When the owner has pushed another one meanwhile, the
     *  task fails instead of putting that in unseen. */
    void setConfirmed(int version, const QStringList& files)
    {
        m_confirmedVersion = version;
        m_confirmedFiles = files;
    }
    /** The changes of friends that were on screen with it (PortalSocial::liveMark). More of them since is another
     *  update, too. */
    void setConfirmedLive(const QString& mark) { m_confirmedLive = mark; }
    /** Why this instance must not be started as it is now: its files are part one version and part another, or
     *  none of them has ever arrived. Empty when it can be. */
    QString mustNotPlay() const { return m_mustNotPlay; }
    /** Puts back an update the PC went off in the middle of. False when that is not possible yet: the instance
     *  is neither version then, and halfWayText() says so. Not while an update of it is running. */
    static bool settleEarlier(MinecraftInstance* instance);
    static QString halfWayText();
    /** The player was asked about files Modrinth cannot vouch for and said no. */
    bool declined() const { return m_declined; }
    /** The new window asks about files Modrinth cannot vouch for itself: with an asker set the
     *  task hands it the file names and the change list and waits for the answer instead of
     *  opening a message box. */
    using Asker = std::function<void(const QStringList& files, int settings, const QStringList& changes, std::function<void(bool)> answer)>;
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
        QString said;  // external files: what the owner's Portal says the hash is; nothing is trusted on the strength of it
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
    void askLatest(bool again = false);
    // The pack is gone, or this account is not in it any more. Said once.
    void accessOver();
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
    // Copies the worlds first when something a world is made of changes or goes, which it does not come back from.
    void keepWorlds(std::function<void()> next);
    // The one moment anything of the player's instance changes.
    void swapIn();
    void finish();
    // Whether the instance's files say the versions this update brought.
    bool recorded() const;
    // After the files went in, something else could not be written: all of it goes back.
    void goBack(const QString& message);

    /** `quiet`: nothing went wrong, there is just no update to have. */
    void softOrFail(const QString& message, bool quiet = false);
    /** True when the user aborted; emits aborted() exactly once. Call at the
     *  top of every async continuation so a task that was aborted during the
     *  resolution phase never emits succeeded or failed afterwards. */
    bool bailIfAborted();

    MinecraftInstance* m_instance = nullptr;
    bool m_soft = false;
    int m_confirmedVersion = -1;
    QStringList m_confirmedFiles;
    std::optional<QString> m_confirmedLive;
    bool m_declined = false;
    Asker m_asker;
    // Waiting for the asker's answer; an abort meanwhile ends the task at once.
    bool m_askPending = false;
    bool m_updated = false;
    // The owner has a version this instance does not.
    bool m_newer = false;
    QString m_trouble;
    QString m_mustNotPlay;
    std::atomic_bool m_aborted{ false };
    // Seen by the threads that work for this task, which can outlive it by a file.
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
    // One of them is writing where discard() would clear up.
    bool m_working = false;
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
    QHash<QString, QString> m_uploadHashes;  // "type/name" of the owner's own files -> what the owner says their hash is
    QList<ServersDat::Entry> m_metaServers;  // the owner's shared server list
    QString m_crew;                          // where the changes friends suggest are kept, as the pack says
    QStringList m_changeLog;
    // What happened to things of the player's own; comes before what the owner changed.
    QStringList m_yours;
    QTemporaryDir m_tempDir;

    NetJob::Ptr m_downloadJob;
};
