// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

namespace Portal {

class InstanceItem;
class SharedPack;

// What the instance page shows about sharing. Whether the instance is shared,
// which side you are on and which version you have come from the attachment
// next to it. Who else has the pack, when it was last pushed and what is
// waiting to go out or come in come from the Friends backend, which asks
// Modrinth; until it has answered `membersKnown` is false and the page shows
// the short form. Sharing, inviting, pushing and updating all happen in the
// share flow of the Friends area; nothing here sends anything.
class InstanceSharing : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(bool shared READ shared NOTIFY changed)
    Q_PROPERTY(QString role READ role NOTIFY changed)
    // [{ name, role, avatar, you, upToDate }], the owner first. upToDate is only meaningful when memberVersionsKnown.
    Q_PROPERTY(QVariantList members READ members NOTIFY changed)
    Q_PROPERTY(bool membersKnown READ membersKnown NOTIFY changed)
    // The service does not say which version each member is on, so nobody is shown as behind.
    Q_PROPERTY(bool memberVersionsKnown READ memberVersionsKnown CONSTANT)
    // 0 when the last push was not made from this window.
    Q_PROPERTY(double lastPushed READ lastPushed NOTIFY changed)
    Q_PROPERTY(int pendingChanges READ pendingChanges NOTIFY changed)
    Q_PROPERTY(QString pendingDetail READ pendingDetail NOTIFY changed)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(int appliedVersion READ appliedVersion NOTIFY changed)
    Q_PROPERTY(QStringList lastChange READ lastChange NOTIFY changed)
    Q_PROPERTY(QString ownerName READ ownerName NOTIFY changed)
    // The signed in account: the one that owns the pack, or joined it.
    Q_PROPERTY(QString ownName READ ownName NOTIFY changed)
    Q_PROPERTY(QUrl ownFace READ ownFace NOTIFY changed)
    // Nothing carries a crash report to the owner, so nobody has been told.
    Q_PROPERTY(bool ownerTold READ ownerTold CONSTANT)

   public:
    explicit InstanceSharing(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    bool shared() const { return !m_role.isEmpty(); }
    QString role() const { return m_role; }
    QVariantList members() const;
    bool membersKnown() const;
    bool memberVersionsKnown() const { return false; }
    double lastPushed() const;
    int pendingChanges() const;
    QString pendingDetail() const;
    bool updateAvailable() const;
    bool busy() const;
    double progress() const;
    int appliedVersion() const { return m_version; }
    QStringList lastChange() const { return m_lastChange; }
    QString ownerName() const;
    QString ownName() const;
    QUrl ownFace() const;
    bool ownerTold() const { return false; }

    // The picture of a member: what Modrinth has for them, or the head of your own skin.
    Q_INVOKABLE QUrl faceOf(const QString& name) const;
    Q_INVOKABLE void tellOwner() {}

    // "3 mods updated, 1 added", from what a pack says changed since its last push. Empty when the
    // launcher only knows that something changed.
    static QString describeChanges(const QVariantMap& changes);

   signals:
    void instanceChanged();
    void changed();

   private:
    void refresh();
    void findPack();

    QPointer<InstanceItem> m_item;
    QPointer<SharedPack> m_pack;
    QString m_role;
    int m_version = -1;
    QStringList m_lastChange;
    bool m_pending = false;
    int m_generation = 0;
    bool m_listening = false;
};

}  // namespace Portal
