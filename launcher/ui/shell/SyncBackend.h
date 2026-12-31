// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "minecraft/sync/SyncService.h"

namespace Portal {

class App;
class InstanceItem;
class Library;

// Settings sync as the Settings page and the instance page see it. The switches and the
// choices are the launcher's own settings; looking, copying and undoing run on a worker
// thread over Sync::Service, and the answers come back here as plain lists for the page.
class SettingsSyncBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY optionsChanged)
    // What can be synced: [{ key, id, icon, title, detail, words, defaultOn }]
    Q_PROPERTY(QVariantList categories READ categories CONSTANT)
    Q_PROPERTY(QStringList categoryKeys READ categoryKeys CONSTANT)
    // One switch per category, named after its key
    Q_PROPERTY(bool controls READ controls WRITE setControls NOTIFY switchesChanged)
    Q_PROPERTY(bool video READ video WRITE setVideo NOTIFY switchesChanged)
    Q_PROPERTY(bool audio READ audio WRITE setAudio NOTIFY switchesChanged)
    Q_PROPERTY(bool accessibility READ accessibility WRITE setAccessibility NOTIFY switchesChanged)
    Q_PROPERTY(bool chat READ chat WRITE setChat NOTIFY switchesChanged)
    Q_PROPERTY(bool skin READ skin WRITE setSkin NOTIFY switchesChanged)
    Q_PROPERTY(bool resourcePacks READ resourcePacks WRITE setResourcePacks NOTIFY switchesChanged)
    Q_PROPERTY(bool modSettings READ modSettings WRITE setModSettings NOTIFY switchesChanged)
    Q_PROPERTY(bool serverList READ serverList WRITE setServerList NOTIFY switchesChanged)

    Q_PROPERTY(QString scope READ scope NOTIFY optionsChanged)
    Q_PROPERTY(QStringList chosen READ chosen WRITE setChosen NOTIFY optionsChanged)
    Q_PROPERTY(int memberCount READ memberCount NOTIFY memberCountChanged)

    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY optionsChanged)
    Q_PROPERTY(QString rule READ rule WRITE setRule NOTIFY optionsChanged)
    Q_PROPERTY(QString fixedSource READ fixedSource WRITE setFixedSource NOTIFY optionsChanged)
    Q_PROPERTY(QString firstSource READ firstSource NOTIFY optionsChanged)
    Q_PROPERTY(QObject* source READ source NOTIFY sourceChanged)
    // The names of the kinds switched on lately that are not copied by themselves yet, as of the last look
    Q_PROPERTY(QStringList unseen READ unseen NOTIFY unseenChanged)
    // The first copy comes from another PC of the account, and `source` is null.
    Q_PROPERTY(bool fromOtherPc READ fromOtherPc NOTIFY optionsChanged)

    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double lastSyncAt READ lastSyncAt NOTIFY historyChanged)
    Q_PROPERTY(QString lastSyncSource READ lastSyncSource NOTIFY historyChanged)
    Q_PROPERTY(int lastSyncChanges READ lastSyncChanges NOTIFY historyChanged)
    Q_PROPERTY(int lastSyncInstances READ lastSyncInstances NOTIFY historyChanged)

    // [{ instanceId, name, icon, mcVersion, loader, changes: [{ changeId, category, key, label, from, to }],
    //    unsupported: [label], left: [sentence] }]
    Q_PROPERTY(QVariantList pending READ pending NOTIFY pendingChanged)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY pendingChanged)
    Q_PROPERTY(QVariantMap skipped READ skipped NOTIFY skippedChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(QStringList problems READ problems NOTIFY pendingChanged)
    // [{ syncId, at, source, changes, instances, automatic, first, undone, canUndo }], newest first
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)

   public:
    SettingsSyncBackend(Library* library, App* app, Sync::Service* service, QObject* parent = nullptr);
    ~SettingsSyncBackend() override;

    bool enabled() const;
    void setEnabled(bool on);
    QVariantList categories() const { return m_categories; }
    QStringList categoryKeys() const;

    bool controls() const { return switchOn(0); }
    void setControls(bool on) { setSwitch(0, on); }
    bool video() const { return switchOn(1); }
    void setVideo(bool on) { setSwitch(1, on); }
    bool audio() const { return switchOn(2); }
    void setAudio(bool on) { setSwitch(2, on); }
    bool accessibility() const { return switchOn(3); }
    void setAccessibility(bool on) { setSwitch(3, on); }
    bool chat() const { return switchOn(4); }
    void setChat(bool on) { setSwitch(4, on); }
    bool skin() const { return switchOn(5); }
    void setSkin(bool on) { setSwitch(5, on); }
    bool resourcePacks() const { return switchOn(6); }
    void setResourcePacks(bool on) { setSwitch(6, on); }
    bool modSettings() const { return switchOn(7); }
    void setModSettings(bool on) { setSwitch(7, on); }
    bool serverList() const { return switchOn(8); }
    void setServerList(bool on) { setSwitch(8, on); }

    QString scope() const;
    QStringList chosen() const;
    void setChosen(const QStringList& ids);
    int memberCount() const;
    bool automatic() const;
    void setAutomatic(bool on);
    QString rule() const;
    void setRule(const QString& rule);
    QString fixedSource() const;
    void setFixedSource(const QString& id);
    QString firstSource() const;
    QObject* source() const;
    QStringList unseen() const { return m_unseen; }
    bool fromOtherPc() const;

    QString state() const { return m_state; }
    double progress() const { return m_progress; }
    double lastSyncAt() const;
    QString lastSyncSource() const;
    int lastSyncChanges() const;
    int lastSyncInstances() const;

    QVariantList pending() const { return m_pending; }
    int pendingCount() const { return static_cast<int>(m_pendingIds.size()); }
    QVariantMap skipped() const { return m_skipped; }
    int selectedCount() const;
    QStringList problems() const { return m_problems; }
    QVariantList history() const { return m_history; }

    // Looks a category up by its key.
    Q_INVOKABLE QVariantMap category(const QString& key) const;
    // The global switch for one category. Instances opt out of it on their own page.
    Q_INVOKABLE bool isOn(const QString& key) const;
    Q_INVOKABLE void setOn(const QString& key, bool on);
    Q_INVOKABLE bool isMember(const QString& instanceId) const;
    Q_INVOKABLE void setMember(const QString& instanceId, bool on);
    Q_INVOKABLE void setScope(const QString& scope);
    // This instance only: whoever takes part besides it goes on doing so. Written from the instance page.
    Q_INVOKABLE void leaveOut(const QString& instanceId);
    Q_INVOKABLE void setSkipped(const QStringList& changeIds, bool on);

    // The categories an instance sits out of: { key: true }. Written from the instance page.
    Q_INVOKABLE QVariantMap optOutsFor(const QString& instanceId) const;
    Q_INVOKABLE void setOptOut(const QString& instanceId, const QString& key, bool out);

    // Turns sync on. Nothing is copied yet; `pending` fills in with what a first copy from this instance would change.
    Q_INVOKABLE void enable(const QString& sourceInstanceId);
    // The same, with what another PC of the account has (OptionsFollow) in the place of an instance.
    Q_INVOKABLE bool enableFromAccount();
    Q_INVOKABLE void disable();
    // Looks at the files again and rebuilds `pending`.
    Q_INVOKABLE void check();
    // Copies everything in `pending` that is not skipped.
    Q_INVOKABLE void syncNow();
    // Puts back the files a copy replaced.
    Q_INVOKABLE void undo(const QString& syncId);

    // Which categories a key names; the engine's own ids are understood too.
    static Sync::Category categoryOfKey(const QString& key);
    static QString keyOfCategory(Sync::Category category);

   signals:
    void optionsChanged();
    void memberCountChanged();
    void switchesChanged();
    void sourceChanged();
    void unseenChanged();
    void stateChanged();
    void progressChanged();
    void pendingChanged();
    void skippedChanged();
    void selectionChanged();
    void historyChanged();
    void synced(int changes, int instances);
    void undone(const QString& syncId);
    void optOutsChanged(const QString& instanceId);

   private:
    bool switchOn(int index) const;
    void setSwitch(int index, bool on);
    void switchKind(Sync::Category category, bool on);
    InstanceItem* giverOf(Sync::Category category) const;
    void changeOptions(const std::function<void(Sync::Options&)>& edit);
    QList<Sync::Facts> collectFacts() const;
    Sync::Facts factsFor(InstanceItem* item) const;
    void scheduleCheck();
    void setState(const QString& state);
    void setProgress(double progress);
    void applyReview(const Sync::Review& review);
    void refreshHistory();
    void startSync(bool quiet, const QStringList& leaveOut = {});
    void finishCheck();
    void refreshUnseen();
    void finishSync();
    void finishUndo();
    void tellProblems(const QString& title, const QStringList& problems, const QString& kind = QStringLiteral("warning"));
    QVariantMap groupMap(const Sync::ReviewGroup& group) const;
    QString idsSignature() const;

    Library* m_library;
    App* m_app;
    Sync::Service* m_service;
    QVariantList m_categories;

    QString m_state = QStringLiteral("idle");
    double m_progress = 0;
    QVariantList m_pending;
    QStringList m_pendingIds;
    QVariantMap m_skipped;
    QStringList m_problems;
    QStringList m_unseen;
    QVariantList m_history;
    QTimer m_checkTimer;
    bool m_recheck = false;
    QString m_idsSeen;
    // The source the page was last told about; a library change that leaves it alone says nothing.
    QPointer<QObject> m_sourceSeen;
    QSet<QString> m_ticked;  // declined changes the person ticked again, so a new look does not untick them
    bool m_fromOtherPc = false;
    bool m_quietPartly = false;  // and some instances could not be looked at before it
    bool m_quiet = false;    // the copy is the empty first one: no list to look through, no undo to offer

    QFutureWatcher<Sync::Review> m_checkWatcher;
    QFutureWatcher<Sync::SyncOutcome> m_syncWatcher;
    QFutureWatcher<Sync::UndoOutcome> m_undoWatcher;
    QString m_undoing;
};

}  // namespace Portal
