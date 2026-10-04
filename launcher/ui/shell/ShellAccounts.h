// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantList>

namespace Portal {

class App;

// The Minecraft accounts as the interface sees them. Reading them and picking
// the default is done here; signing in and out is still the older dialog.
class Accounts : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QVariant active READ active NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)

   public:
    explicit Accounts(App* app, QObject* parent = nullptr);

    // [{ accountId, name, profileId, head, kind, active, online, status }], status is "ok" or "expired"; head is an image url
    QVariantList all() const;
    // The default account, or null when there is none.
    QVariant active() const;
    int count() const;

    Q_INVOKABLE void setDefault(const QString& accountId);
    Q_INVOKABLE void beginSignIn(const QString& accountId = QString());

   signals:
    void changed();

   private:
    App* m_app;
};

}  // namespace Portal
