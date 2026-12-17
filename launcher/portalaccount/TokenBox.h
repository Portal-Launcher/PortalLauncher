// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QString>

// Where the sign-ins to Portal are kept, one for each Minecraft account on this PC. On Windows the
// tokens are sealed for the Windows user, so a copied launcher folder signs nobody in elsewhere.
// On the other systems only the file's owner can read it.
namespace PortalAccount {

class TokenBox {
   public:
    explicit TokenBox(const QString& path);

    QString token(const QString& profileId) const;
    // An empty token forgets the sign-in.
    void setToken(const QString& profileId, const QString& token);

    // Small things kept beside it: when this account last checked in, whether something was asked once.
    QJsonValue note(const QString& profileId, const QString& key) const;
    void setNote(const QString& profileId, const QString& key, const QJsonValue& value);

   private:
    void save() const;

    QString m_path;
    QJsonObject m_all;
};

}  // namespace PortalAccount
