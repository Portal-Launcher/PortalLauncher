// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

#include "FriendsManifest.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "portalsocial/PackChanges.h"
#include "portalsocial/PackState.h"
#include "portalsocial/ShareNotes.h"
#include "portalsocial/SocialApi.h"
#include "portalsocial/SocialJson.h"
#include "tasks/Task.h"

class ModrinthSharedPublishTask;

namespace Portal {

class App;
class Friends;
class InstanceItem;
class Library;
class Sharing;
class Window;

// One shared instance, seen from your side: you either own it or joined it. What is here comes
// from the attachment next to the instance, from what the launcher wrote down when it pushed, and
// from Modrinth's member list and newest version. What Modrinth does not keep (which version a
// member is on, when they last played, crash reports, a note with an update) is not made up:
// Sharing.capabilities says so and the page leaves those parts out.
class SharedPack : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString packId READ packId CONSTANT)
    Q_PROPERTY(QString instanceId READ instanceId CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString role READ role NOTIFY changed)
    Q_PROPERTY(QString ownerId READ ownerId NOTIFY changed)
    Q_PROPERTY(QString ownerName READ ownerName NOTIFY changed)
    Q_PROPERTY(QUrl ownerAvatar READ ownerAvatar NOTIFY changed)
    // [{ userId, name, avatar, role, you, via, version, lastPlayed, shares, crash, friendId }]; from `via` to `crash` they
    // are always empty. friendId: the Portal friend who came in with an invite from here, as Modrinth does not say who that is.
    Q_PROPERTY(QVariantList members READ members NOTIFY changed)
    // False until Modrinth has answered with the member list.
    Q_PROPERTY(bool membersKnown READ membersKnown NOTIFY changed)
    // People invited from this window who have not shown up in the member list yet:
    // [{ userId, name, avatar, sentAt, inviteId, accepted }]; the last two for an invite through Portal.
    Q_PROPERTY(QVariantList pending READ pending NOTIFY changed)
    Q_PROPERTY(QString link READ link NOTIFY changed)
    // 0 when the link was made somewhere that did not write down its limits.
    Q_PROPERTY(double linkExpires READ linkExpires NOTIFY changed)
    Q_PROPERTY(int linkDays READ linkDays NOTIFY changed)
    Q_PROPERTY(int linkUses READ linkUses CONSTANT)
    Q_PROPERTY(int linkMaxUses READ linkMaxUses NOTIFY changed)
    Q_PROPERTY(bool linkBusy READ linkBusy NOTIFY changed)
    Q_PROPERTY(int version READ version NOTIFY changed)
    // ms since epoch, 0 when the push was not made from this window.
    Q_PROPERTY(double lastPush READ lastPush NOTIFY changed)
    Q_PROPERTY(QString lastChangelog READ lastChangelog NOTIFY changed)
    // Owner: what changed since the last push. `changesKnown` is false when the launcher can tell
    // that something changed but has no list from the last push to compare with.
    Q_PROPERTY(QVariantMap changes READ changes NOTIFY changed)
    Q_PROPERTY(int changeCount READ changeCount NOTIFY changed)
    Q_PROPERTY(bool changesKnown READ changesKnown NOTIFY changed)
    // Owner: config files the last push left here because they look like they hold a secret. [{ path, why }]
    Q_PROPERTY(QVariantList held READ held NOTIFY changed)
    // Member: an update the owner pushed that you have not applied yet, or null.
    Q_PROPERTY(QVariant update READ update NOTIFY changed)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
    // The player said no to the version that is waiting.
    Q_PROPERTY(bool declined READ declined NOTIFY changed)
    // Member: the owner's newest push is still uploading.
    Q_PROPERTY(bool ownerUploading READ ownerUploading NOTIFY changed)
    // Member: the pack is gone, or not shared with this account any more
    Q_PROPERTY(bool ended READ ended NOTIFY changed)
    // Member: whether there is a newer version could not be found out
    Q_PROPERTY(bool unchecked READ unchecked NOTIFY changed)
    // Member: mods the owner marked optional. [{ modId, name, detail, enabled, fresh }]
    Q_PROPERTY(QVariantList optionalMods READ optionalMods NOTIFY changed)
    Q_PROPERTY(bool shareCrashes READ shareCrashes CONSTANT)
    Q_PROPERTY(QVariantMap health READ health NOTIFY changed)
    // "", "pushing", "updating", "stopping"
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    // Member: everything of the update is here and it waits for a yes: { title, detail, yes, rows: [{ name, what }] }.
    // Empty when nothing is asked. Sharing.answerUpdate() is the answer.
    Q_PROPERTY(QVariantMap question READ question NOTIFY questionChanged)

   public:
    SharedPack(const QString& packId, const QString& instanceId, QObject* parent = nullptr);

    QString packId() const { return m_packId; }
    QString instanceId() const { return m_instanceId; }
    QString name() const { return m_name; }
    // What everybody who has the pack knows it by, whatever it is called on this PC.
    QString sharedName() const { return m_remoteName.isEmpty() ? m_name : m_remoteName; }
    QString role() const { return m_attachment.role; }
    // The list of who looks after it, as the pack itself names it.
    QString crew() const { return m_attachment.crew; }
    QString ownerId() const { return m_ownerId; }
    QString ownerName() const { return m_ownerName; }
    QUrl ownerAvatar() const { return m_ownerAvatar; }
    QVariantList members() const { return m_members; }
    bool membersKnown() const { return m_membersKnown; }
    QVariantList pending() const { return m_pending; }
    QString link() const;
    double linkExpires() const { return m_notes.link == link() ? m_notes.linkExpires() : 0; }
    int linkDays() const { return m_notes.linkDays > 0 ? m_notes.linkDays : 7; }
    int linkUses() const { return 0; }
    int linkMaxUses() const { return m_notes.linkMaxUses > 0 ? m_notes.linkMaxUses : 10; }
    bool linkBusy() const { return m_linkBusy; }
    int version() const { return m_attachment.appliedVersion; }
    double lastPush() const { return m_attachment.isOwner() ? m_notes.lastPushAt : 0; }
    QString lastChangelog() const;
    QVariantMap changes() const { return m_changes; }
    int changeCount() const;
    bool changesKnown() const { return m_changesKnown; }
    QVariantList held() const;
    QVariant update() const;
    bool updateAvailable() const { return !m_update.isEmpty(); }
    bool declined() const { return updateAvailable() && m_attachment.declinedVersion >= 0 && m_attachment.declinedVersion == m_update.value(QStringLiteral("version"), -1).toInt() && m_attachment.declinedLive == m_update.value(QStringLiteral("live")).toString(); }
    bool ownerUploading() const { return m_ownerUploading; }
    bool ended() const { return m_ended || m_attachment.ended; }
    bool unchecked() const { return m_unchecked; }
    QVariantList optionalMods() const { return m_optionalMods; }
    bool shareCrashes() const { return false; }
    QVariantMap health() const;
    QString busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    QVariantMap question() const { return m_question; }

   signals:
    void changed();
    void busyChanged();
    void progressChanged();
    void questionChanged();

   private:
    friend class Sharing;

    QString m_packId;
    QString m_instanceId;
    QString m_name;
    // What the pack is called on Modrinth, once asked.
    QString m_remoteName;
    QString m_root;
    QString m_gameRoot;
    ModrinthShared::Attachment m_attachment;
    PortalSocial::ShareNotes m_notes;
    QString m_ownerId;
    QString m_ownerName;
    QUrl m_ownerAvatar;
    QStringList m_memberIds;
    bool m_membersKnown = false;
    QVariantList m_members;
    QVariantList m_pending;
    // Modrinth's id of a member to their id at Portal, for those who came in with an invite from here.
    QHash<QString, QString> m_friendOf;
    bool m_linkBusy = false;
    // Owner
    bool m_unpushed = false;
    bool m_changesKnown = false;
    QVariantMap m_changes;
    // The files as they are now, kept so a push can write down what it sent.
    QList<PortalSocial::SnapshotFile> m_current;
    bool m_currentKnown = false;
    QString m_scannedFingerprint;
    QString m_fingerprint;
    // Member
    QVariantMap m_update;
    bool m_ownerUploading = false;
    bool m_ended = false;
    bool m_unchecked = false;
    int m_remoteAsked = -1;
    QString m_liveAsked;
    QVariantList m_optionalMods;
    QString m_busy;
    double m_progress = 0;
    QString m_stage;
    QPointer<Task> m_task;
    QVariantMap m_question;
    std::function<void(bool)> m_answer;
    bool m_saidNo = false;
};

// The upload that turns an instance into a shared pack. There is one at a time; Sharing.job is
// the one running, or the last one that ran. The launcher's push reports how many files are up,
// not how many bytes, so progress is by file and there is no speed or time left to show.
class ShareJob : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString instanceId READ instanceId NOTIFY changed)
    // idle, packing, uploading, linking, done, failed, cancelled
    Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(bool active READ active NOTIFY phaseChanged)
    // file: { name, size, sent, status: "waiting" | "done" }
    Q_PROPERTY(QAbstractItemModel* files READ files CONSTANT)
    Q_PROPERTY(int fileCount READ fileCount NOTIFY changed)
    Q_PROPERTY(int doneCount READ doneCount NOTIFY changed)
    Q_PROPERTY(int fileIndex READ doneCount NOTIFY fileIndexChanged)
    Q_PROPERTY(double sent READ sent CONSTANT)
    Q_PROPERTY(double total READ total NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(double speed READ sent CONSTANT)
    Q_PROPERTY(int secondsLeft READ secondsLeft CONSTANT)
    // What the launcher's push says it is doing right now.
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString failedFile READ failedFile CONSTANT)
    // Mods that are switched off in the instance and were left out.
    Q_PROPERTY(int skippedDisabled READ skippedDisabled NOTIFY changed)

   public:
    explicit ShareJob(QObject* parent = nullptr);

    QString instanceId() const { return m_instanceId; }
    QString phase() const { return m_phase; }
    bool active() const { return m_phase == QLatin1String("packing") || m_phase == QLatin1String("uploading") || m_phase == QLatin1String("linking"); }
    QAbstractItemModel* files() { return m_files; }
    int fileCount() const { return m_fileCount; }
    int doneCount() const { return m_doneCount; }
    double sent() const { return 0; }
    double total() const { return m_total; }
    double progress() const;
    int secondsLeft() const { return 0; }
    QString stage() const { return m_stage; }
    QString error() const { return m_error; }
    QString failedFile() const { return {}; }
    int skippedDisabled() const { return m_skippedDisabled; }

   signals:
    void changed();
    void phaseChanged();
    void fileIndexChanged();

   private:
    friend class Sharing;

    void setPhase(const QString& phase);

    QString m_instanceId;
    QString m_phase = QStringLiteral("idle");
    ShareRows* m_files;
    int m_fileCount = 0;
    int m_doneCount = 0;
    double m_total = 0;
    QString m_stage;
    QString m_error;
    int m_skippedDisabled = 0;
    // The file count the push announced when its uploads began; 0 before that.
    int m_announced = 0;
    QPointer<Task> m_task;
};

// The packs you share or joined, the upload that creates one, invite links, members, and updates
// going out (owner) or coming in (member). Wraps the launcher's shared-instance tasks and the
// attachment they keep next to each instance.
class Sharing : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList packs READ packs NOTIFY changed)
    // Instances whose note of the pack they belong to is damaged: [{ instanceId, name }]
    Q_PROPERTY(QVariantList damaged READ damaged NOTIFY changed)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY changed)
    Q_PROPERTY(int unpushedCount READ unpushedCount NOTIFY changed)
    Q_PROPERTY(Portal::ShareJob* job READ job CONSTANT)
    // What the service and the launcher can tell, so the page shows nothing it would have to make up:
    // { memberVersions, crashReports, pendingInvites, changelog, linkUses, uploadBytes, shrinkEstimate }
    Q_PROPERTY(QVariantMap capabilities READ capabilities CONSTANT)

   public:
    Sharing(Friends* friends, Library* library, App* app, QObject* parent = nullptr);
    ~Sharing() override;

    // The one for a window; made the first time it is asked for.
    static Sharing* forWindow(Window* window);

    QVariantList packs() const;
    QVariantList damaged() const { return m_damaged; }
    int updateCount() const;
    int unpushedCount() const;
    ShareJob* job() { return m_job; }
    QVariantMap capabilities() const;

    Q_INVOKABLE QObject* packFor(QObject* instance) const;
    Q_INVOKABLE QObject* byId(const QString& packId) const;
    // What sharing this instance would send. Kept per instance.
    Q_INVOKABLE QObject* manifest(QObject* instance);
    // Owner: the same list for a pack that is shared already, with the choices it has now.
    Q_INVOKABLE QObject* choices(QObject* instance);

    // Owner: share an instance for the first time. Follow job for progress; when job.phase is
    // "done" the pack is in packs with a fresh link.
    Q_INVOKABLE void start(QObject* instance);
    // Stops the upload and takes back what was made on Modrinth. Nothing is shared.
    Q_INVOKABLE void cancel();
    // After a failure: runs the upload again.
    Q_INVOKABLE void retry();

    // Owner: a new invite link with these limits.
    Q_INVOKABLE void setLink(QObject* pack, int days, int maxUses);
    // Puts the link on the clipboard: the web address, which also works for friends on the Modrinth App.
    Q_INVOKABLE void copyLink(QObject* pack);
    // The same invite as a portal:// address, which opens this launcher straight away.
    Q_INVOKABLE QString portalLink(QObject* pack) const;
    // Says how it went once it is known: a toast, and invitesFailed for the ones it did not reach.
    Q_INVOKABLE void invite(QObject* pack, const QStringList& userIds);
    // Owner: a server you keep private that the pack, as friends get it now, may still list: it was in the pack's server
    // list when you last sent it, and made private since. By name; empty when there is none.
    Q_INVOKABLE QString privateServerIn(QObject* pack) const;
    Q_INVOKABLE void cancelInvite(QObject* pack, const QString& userId);
    Q_INVOKABLE void removeMember(QObject* pack, const QString& userId);
    // Owner: send what changed since the last push. Follow pack.busy, pack.progress and pack.stage.
    Q_INVOKABLE void push(QObject* pack, const QString& changelog = QString());
    // Owner: the same, with what was chosen in the list from choices().
    Q_INVOKABLE void pushChoices(QObject* pack);
    // The files that were left here may go with the next push, and with every one after it.
    Q_INVOKABLE void letHeldGo(QObject* pack);
    // Says once that a file stayed here. For every way a push is started.
    static void tellHeld(const ModrinthSharedPublishTask* task, const QString& name);
    // Owner: members keep their copy as a normal instance. Cannot be undone.
    Q_INVOKABLE void stop(QObject* pack);
    // Member: apply the waiting update. What has to be agreed to is asked once all of it is here (`asked`).
    Q_INVOKABLE void update(QObject* pack);
    Q_INVOKABLE void answerUpdate(QObject* pack, bool take);
    // A pack whose update waits for an answer, or null.
    Q_INVOKABLE QObject* waitingPack() const;
    // Member: Play leaves the waiting version alone. It can still be brought in by hand.
    Q_INVOKABLE void declineUpdate(QObject* pack);
    // Member: the version from before stays, all of it.
    Q_INVOKABLE void cancelUpdate(QObject* pack);
    // Lets go of a damaged note, so the instance can be shared or joined again.
    Q_INVOKABLE void forget(const QString& instanceId);
    // Member: turn one of the owner's optional mods on or off for yourself.
    Q_INVOKABLE void setOptional(QObject* pack, const QString& modId, bool enabled);
    // Member: keep the instance, stop getting updates.
    Q_INVOKABLE void leave(QObject* pack);
    // Nothing collects crash summaries, so there is nothing to switch.
    Q_INVOKABLE void setShareCrashes(QObject*, bool) {}

    // Reads the attachments again and asks Modrinth about every pack.
    Q_INVOKABLE void refresh();

    // The shared ids of every pack that is in the library, joined or owned.
    QSet<QString> joinedIds() const;
    // What a friend who is playing something can be matched against.
    QList<PortalSocial::PackRef> packRefs() const;
    QString serverOf(const QString& instanceId) const;

#ifdef LAUNCHER_UI_DRIVER
    // Hooks for scripted runs; see ui-lab/GUIDE.md. The launcher itself never calls this.
    Q_INVOKABLE void lab(const QVariantMap& command);
#endif

   signals:
    void changed();
    void linkCopied(QObject* pack);
    void invitesFailed(QObject* pack, const QStringList& userIds);
    void memberJoined(QObject* pack, const QString& name);
    void pushEnded(const QString& packId, bool went);
    // What friends get now, once it is known for sure. It can come a moment after the push. `before` is what the last one held, when that was written down.
    void sentOut(const QString& packId, int version, bool beforeKnown, const PortalSocial::PackNow& before, const PortalSocial::PackNow& after);
    // Its update waits for a yes; see SharedPack::question.
    void asked(QObject* pack);

   private:
    void endQuestion(SharedPack* pack);
    struct Local {
        QString instanceId;
        QString name;
        QString root;
        QString gameRoot;
        ModrinthShared::Attachment attachment;
        PortalSocial::ShareNotes notes;
        QString fingerprint;
    };

    SharedPack* cast(QObject* pack) const;
    InstanceItem* itemOf(const QString& instanceId) const;
    PortalSocial::SocialApi* api() const;
    void reload(bool askModrinth);
    void apply(const QList<Local>& locals, const QVariantList& damaged, bool askModrinth);
    void askAbout(SharedPack* pack);
    void askMembers(SharedPack* pack);
    void inviteThroughPortal(SharedPack* pack, const QString& friendId, const std::function<void(bool)>& then);
    void invitesAnswered(SharedPack* pack, const QStringList& out, const QStringList& failed);
    // What a friend said to an invite that was sent through Portal.
    void inviteHeard(const QJsonObject& message);
    static void addPending(SharedPack* pack, const QVariantMap& row);
    void applyMembers(SharedPack* pack, const QStringList& ids, const QString& ownerId);
    void askVersion(SharedPack* pack);
    void tellVersion(SharedPack* pack, bool ended, const std::optional<PortalSocial::RemoteVersion>& remote);
    void describeUpdate(SharedPack* pack, const PortalSocial::RemoteVersion& remote);
    void describeUpdate(SharedPack* pack, const PortalSocial::RemoteVersion& remote, const QHash<QString, QString>& hashes);
    void describeOptional(SharedPack* pack);
    void send(SharedPack* pack, const PortalSocial::PushOptions& options);
    void scanChanges(SharedPack* pack);
    void writeDown(SharedPack* pack, const ModrinthShared::Attachment& attachment, bool beforeKnown, const PortalSocial::PackNow& before, const PortalSocial::PackNow& after);
    void finishShare(const QString& instanceId);
    void mintLink(const QString& instanceId, int days, int maxUses, std::function<void(bool)> done);
    void abandonShare(const QString& instanceId);
    void runJob();
    void setBusy(SharedPack* pack, const QString& busy, double progress, const QString& stage);
    QStringList twins(const SharedPack* pack) const;
    void detach(SharedPack* pack);
    void nudge(const QString& instanceId);
    void toast(const QString& kind, const QString& title, const QString& detail = QString());

    Friends* m_friends;
    Library* m_library;
    App* m_app;
    ShareJob* m_job;
    QList<SharedPack*> m_packs;
    QVariantList m_damaged;
    QHash<QString, ShareManifest*> m_manifests;
    QTimer m_reloadTimer;
    QTimer m_pollTimer;
    int m_generation = 0;
    bool m_loadedOnce = false;
};

}  // namespace Portal
