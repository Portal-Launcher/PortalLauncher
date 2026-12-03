// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVariantMap>

namespace Portal {

// Skins to draw a person's bust from: the accounts on this PC, and any player by UUID.
// A bust is drawn once by the wardrobe's renderer (SkinStills, `bust: true`) and kept as a
// picture, so all this hands out is a skin file and its arm width.
//
// Account skins are already on the account; they are written out once per skin. A player's
// skin is asked of Mojang's profile service the first time it is wanted (two plain reads, no
// account needed) and kept under cache\busts in the data folder, refreshed after a few days.
class Busts : public QObject {
    Q_OBJECT
    // Goes up whenever a skin arrived or changed, so a binding that reads it asks again.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

   public:
    static Busts* instance();

    int revision() const { return m_revision; }

    // { file, slim } for the account with this Minecraft profile id, or an empty map while it has no skin.
    Q_INVOKABLE QVariantMap account(const QString& profileId);
    // The same for any player. Empty until the skin is here; asking starts the fetch.
    Q_INVOKABLE QVariantMap player(const QString& uuid);

    // What the profile service says about a skin: where it is and whether the arms are slim.
    struct Textures {
        QString url;
        bool slim = false;
        bool ok = false;
    };
    static Textures parseProfile(const QByteArray& json);
    // "0f3a..." without dashes, lower case; empty for anything that is not a UUID.
    static QString plainUuid(const QString& uuid);
    // True when a kept skin is old enough to ask for again.
    static bool stale(const QDateTime& written, const QDateTime& now);

   signals:
    void changed();

   private:
    explicit Busts(QObject* parent = nullptr);

    QString folder() const;
    void fetch(const QString& plain);
    void bump();

    int m_revision = 0;
    QSet<QString> m_asked;
    QHash<QString, QVariantMap> m_players;
};

}  // namespace Portal
