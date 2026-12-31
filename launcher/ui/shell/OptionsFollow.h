// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFutureWatcher>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include "minecraft/sync/SyncService.h"

namespace Portal {

// Minecraft's own settings on the player's other PCs: keys, sound, language and chat, and the server list when they ask
// for it. "Settings the same in every instance" keeps one set of them on this PC (Sync::Service); this carries that set to
// the account and back, field by field, the later change winning.
//
// The first time two PCs meet nothing is written over: what the other one has is offered, looked through in the list the
// Sync page has for a first copy, and can be undone there. From then on changes follow by themselves and reach a game's
// files the way sync always does it, at the next start, with a line in the history.
//
// One for the launcher, whatever windows are open.
class OptionsFollow : public QObject {
    Q_OBJECT
    // "none": no account, or nothing is kept with it. "waiting": nothing heard of another PC yet. "elsewhere": sync is off
    // here and on on another PC. "offer": the other PC has different ones. "looking": what it would change is worked out.
    // "chosen": they are being looked through. "source": one instance is the source here, so nothing comes in.
    // "other": this PC's settings go with another Minecraft account. "same": they follow.
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // For "offer" and "elsewhere": how many settings would change here, in how many instances.
    Q_PROPERTY(int changes READ changes NOTIFY changed)
    Q_PROPERTY(int instances READ instances NOTIFY changed)
    // Not connected right now; what changes meanwhile goes later.
    Q_PROPERTY(bool offline READ offline NOTIFY changed)
    Q_PROPERTY(bool servers READ servers WRITE setServers NOTIFY changed)
    // The offer was put aside in setup; the page keeps it.
    Q_PROPERTY(bool aside READ aside NOTIFY changed)

   public:
    static OptionsFollow* get();
    // Once at start, after the sync service is there. Nothing in a build without accounts.
    static void start();
    ~OptionsFollow() override;

    QString state() const { return m_state; }
    int changes() const { return m_changes; }
    int instances() const { return m_instances; }
    bool offline() const;
    bool servers() const;
    void setServers(bool on);
    bool aside() const;

    // Hands what the account has to the sync service, for a first copy from there. False when there is nothing.
    bool prepare();
    // This PC and the others keep what they have. What is changed from now on, anywhere, goes everywhere.
    Q_INVOKABLE void keepMine();
    Q_INVOKABLE void putAside();
    // With "other": from now on these settings go with the account that is signed in.
    Q_INVOKABLE void useThisAccount();

   signals:
    void changed();

   private:
    explicit OptionsFollow(QObject* parent);

    QString account() const;
    bool joined() const;
    void join();
    void leave();
    bool ownedByOther() const;
    // The account was asked, and has no settings yet.
    bool emptyThere() const;
    QJsonObject there() const;
    QJsonObject note(const QString& name) const;
    void setNote(const QString& name, const QJsonObject& value);

    QJsonObject read() const;
    void apply(const QJsonObject& changed);
    void takeIn(const QStringList& names);
    QList<Sync::SharedValue> valuesThere(const QStringList& names) const;
    void look();
    void setState(const QString& state);
    void lookAt(const QStringList& names, bool alone);
    void lookedAt();

    void keepServers();
    QJsonObject readServers() const;
    void noteServers();
    void emptyServers();

    Sync::Service* m_sync;
    QString m_state = QStringLiteral("none");
    int m_changes = 0;
    int m_instances = 0;
    // The account whose copy was read since the last sign-in and turned out empty.
    QString m_emptyFor;
    QTimer m_soon;
    QFutureWatcher<Sync::Review> m_watcher;
    // What was asked of the worker, and the last question it answered.
    QString m_asked;
    QString m_answered;
    QStringList m_askedNames;
    bool m_serversKept = false;
    bool m_emptying = false;
};

}  // namespace Portal
