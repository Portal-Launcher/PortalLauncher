// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include "discord/PresenceCard.h"

namespace Portal {

class Library;

// The example on the settings page of what friends see on Discord, and how the connection to
// Discord stands. The example goes through the function the real status goes through, with the
// game played last in it, so it cannot promise something else than what is sent.
class SettingsDiscord : public QObject {
    Q_OBJECT
    // Which moment is shown: "game", "launcher" or "away".
    Q_PROPERTY(QString scene READ scene WRITE setScene NOTIFY changed)
    // { empty, details, state, elapsed, picture, pictureText, badge, badgeText, button, listed }.
    // A picture is "portal", "idle", or a source for an Image; `listed` is what the member list says after "Playing".
    Q_PROPERTY(QVariantMap card READ card NOTIFY changed)
    // What Portal writes on the two lines when the person leaves them empty.
    Q_PROPERTY(QString plainLine1 READ plainLine1 NOTIFY changed)
    Q_PROPERTY(QString plainLine2 READ plainLine2 NOTIFY changed)
    // off, noId, quiet, waiting, live or refused. See DiscordPresence::Status.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // This build carries an application ID of its own.
    Q_PROPERTY(bool builtInId READ builtInId CONSTANT)
    // The status appears under Portal's own application, with its name and its pictures.
    Q_PROPERTY(bool portalApplication READ portalApplication NOTIFY changed)

   public:
    explicit SettingsDiscord(Library* library, QObject* parent = nullptr);

    QString scene() const { return m_scene; }
    void setScene(const QString& scene);
    QVariantMap card() const;
    QString plainLine1() const;
    QString plainLine2() const;
    QString status() const;
    bool builtInId() const;
    bool portalApplication() const;

   signals:
    void changed();
    void statusChanged();

   private:
    PortalDiscord::Game example() const;

    Library* m_library;
    QString m_scene = QStringLiteral("game");
};

}  // namespace Portal
