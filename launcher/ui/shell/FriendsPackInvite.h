// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

namespace Portal {

// An invitation to someone else's shared pack, waiting in Friends.invites. Accepting it
// installs the pack as a new instance; how far that has got is reported here.
//
// Modrinth's invite notification carries the pack's id and name and nothing else, so who
// invited you, the Minecraft version and the size stay empty until the pack is installed.
class PackInvite : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString inviteId MEMBER inviteId NOTIFY changed)
    Q_PROPERTY(QString from MEMBER from NOTIFY changed)
    Q_PROPERTY(QString fromId MEMBER fromId NOTIFY changed)
    Q_PROPERTY(QUrl fromAvatar MEMBER fromAvatar NOTIFY changed)
    Q_PROPERTY(QString pack MEMBER pack NOTIFY changed)
    Q_PROPERTY(QString packId MEMBER packId NOTIFY changed)
    Q_PROPERTY(QString mcVersion MEMBER mcVersion NOTIFY changed)
    Q_PROPERTY(QString loader MEMBER loader NOTIFY changed)
    Q_PROPERTY(int modCount MEMBER modCount NOTIFY changed)
    Q_PROPERTY(double sizeBytes MEMBER sizeBytes NOTIFY changed)
    Q_PROPERTY(double sentAt MEMBER sentAt NOTIFY changed)
    // pending, installing, installed, failed
    Q_PROPERTY(QString state MEMBER state NOTIFY changed)
    Q_PROPERTY(double progress MEMBER progress NOTIFY changed)
    Q_PROPERTY(QString stage MEMBER stage NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    // Set once installed.
    Q_PROPERTY(QString instanceId MEMBER instanceId NOTIFY changed)
    // Launch as soon as the install finishes, onto the friend's server when there is one.
    Q_PROPERTY(bool joinAfter MEMBER joinAfter NOTIFY changed)
    Q_PROPERTY(QString joinServer MEMBER joinServer NOTIFY changed)

   public:
    using QObject::QObject;

    // The service names an invite by the pack it is for, so the two ids are one.
    QString inviteId;
    QString from;
    QString fromId;
    QUrl fromAvatar;
    QString pack;
    QString packId;
    QString mcVersion;
    QString loader;
    int modCount = 0;
    double sizeBytes = 0;
    double sentAt = 0;
    QString state = QStringLiteral("pending");
    double progress = 0;
    QString stage;
    QString error;
    QString instanceId;
    bool joinAfter = false;
    QString joinServer;
    // Set for an invite that came as a link: the link's own id, which is what accepts it.
    QString linkId;

    bool busy() const { return state == QLatin1String("installing"); }

   signals:
    void changed();
};

}  // namespace Portal
