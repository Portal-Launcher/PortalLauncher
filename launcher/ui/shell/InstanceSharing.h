// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

namespace Portal {

class InstanceItem;

// What the instance's shared-pack attachment says: whether it is shared, which
// side you are on, which version you have, and whether the owner has changes
// not pushed yet. The member list lives on Modrinth's servers and is not read
// here; has("members") on the detail says so.
class InstanceSharing : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(bool shared READ shared NOTIFY changed)
    Q_PROPERTY(QString role READ role NOTIFY changed)
    Q_PROPERTY(QVariantList members READ members NOTIFY changed)
    Q_PROPERTY(double lastPushed READ lastPushed NOTIFY changed)
    Q_PROPERTY(int pendingChanges READ pendingChanges NOTIFY changed)
    Q_PROPERTY(QString pendingDetail READ pendingDetail NOTIFY changed)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(int appliedVersion READ appliedVersion NOTIFY changed)
    Q_PROPERTY(QStringList lastChange READ lastChange NOTIFY changed)
    Q_PROPERTY(QString ownerName READ ownerName CONSTANT)
    // The signed in account: the one that owns the pack, or joined it.
    Q_PROPERTY(QString ownName READ ownName NOTIFY changed)
    Q_PROPERTY(QUrl ownFace READ ownFace NOTIFY changed)
    Q_PROPERTY(bool ownerTold READ ownerTold CONSTANT)

   public:
    explicit InstanceSharing(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    bool shared() const { return !m_role.isEmpty(); }
    QString role() const { return m_role; }
    QVariantList members() const { return {}; }
    double lastPushed() const { return 0; }
    int pendingChanges() const { return m_pending ? 1 : 0; }
    QString pendingDetail() const;
    bool updateAvailable() const { return false; }
    bool busy() const { return false; }
    double progress() const { return 0; }
    int appliedVersion() const { return m_version; }
    QStringList lastChange() const { return m_lastChange; }
    QString ownerName() const { return {}; }
    QString ownName() const;
    QUrl ownFace() const;
    bool ownerTold() const { return false; }

    // The head of the skin of the signed in account when the name is theirs, nothing for anyone else.
    Q_INVOKABLE QUrl faceOf(const QString& name) const;
    // Pushing and pulling need the Modrinth sign-in and its dialogs; they open in the classic window.
    Q_INVOKABLE void push();
    Q_INVOKABLE void pull();
    Q_INVOKABLE void tellOwner() {}

   signals:
    void instanceChanged();
    void changed();

   private:
    void refresh();

    QPointer<InstanceItem> m_item;
    QString m_role;
    int m_version = -1;
    QStringList m_lastChange;
    bool m_pending = false;
    int m_generation = 0;
};

}  // namespace Portal
