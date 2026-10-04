// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariant>
#include <QVariantList>

#include "QObjectPtr.h"
#include "minecraft/auth/AuthFlow.h"
#include "minecraft/auth/MinecraftAccount.h"

class ModrinthSignInTask;

namespace Portal {

class App;

// The Minecraft accounts as the interface sees them: reading them, picking the
// default, signing out, and adding one with Microsoft's device code flow, which
// needs no window of its own. The Modrinth session is read from the launcher's
// settings; its sign-in is the browser flow the launcher already has.
class Accounts : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QVariant active READ active NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)

    // Adding or renewing an account. signInState: idle, waiting, failed. signInAccount is the
    // account being renewed, or empty when a new one is being added. While waiting, the
    // browser has been opened, and signInCode is what Microsoft's page asks for when the
    // browser flow cannot finish (signInUrl is where to enter it).
    Q_PROPERTY(QString signInState READ signInState NOTIFY signInChanged)
    Q_PROPERTY(QString signInAccount READ signInAccount NOTIFY signInChanged)
    Q_PROPERTY(QString signInCode READ signInCode NOTIFY signInChanged)
    Q_PROPERTY(QString signInUrl READ signInUrl NOTIFY signInChanged)
    Q_PROPERTY(QString signInError READ signInError NOTIFY signInChanged)

    Q_PROPERTY(bool modrinthSignedIn READ modrinthSignedIn NOTIFY modrinthChanged)
    Q_PROPERTY(QString modrinthName READ modrinthName NOTIFY modrinthChanged)
    Q_PROPERTY(bool modrinthSigningIn READ modrinthSigningIn NOTIFY modrinthChanged)

   public:
    explicit Accounts(App* app, QObject* parent = nullptr);

    // [{ accountId, name, profileId, head, kind, active, online, status }], status is "ok" or "expired"; head is an image url
    QVariantList all() const;
    // The default account, or null when there is none.
    QVariant active() const;
    int count() const;

    QString signInState() const { return m_signInState; }
    QString signInAccount() const { return m_signInAccount; }
    QString signInCode() const { return m_signInCode; }
    QString signInUrl() const { return m_signInUrl; }
    QString signInError() const { return m_signInError; }

    bool modrinthSignedIn() const;
    QString modrinthName() const;
    bool modrinthSigningIn() const { return m_modrinthTask != nullptr; }

    Q_INVOKABLE void setDefault(const QString& accountId);
    // Opens Microsoft's sign-in in the browser and waits; renews accountId when one is given.
    Q_INVOKABLE void beginSignIn(const QString& accountId = QString());
    Q_INVOKABLE void cancelSignIn();
    // Forgets the account on this PC. If it was the default, the next one takes over.
    Q_INVOKABLE void signOut(const QString& accountId);
    // Puts back an account signOut removed, while its sign-in is still valid in this run.
    Q_INVOKABLE void restore(const QVariantMap& account, int index);

    Q_INVOKABLE void modrinthSignIn();
    Q_INVOKABLE void modrinthSignOut();

   signals:
    void changed();
    void signInChanged();
    void modrinthChanged();
    void signedIn(const QString& accountId);

   private:
    struct SignedOut {
        MinecraftAccountPtr account;
        bool wasDefault = false;
    };

    void finishSignIn(bool succeeded);
    void setSignIn(const QString& state, const QString& error = QString());

    App* m_app;

    QString m_signInState = QStringLiteral("idle");
    QString m_signInAccount;
    QString m_signInCode;
    QString m_signInUrl;
    QString m_signInError;
    MinecraftAccountPtr m_signingIn;
    shared_qobject_ptr<AuthFlow> m_browserFlow;
    shared_qobject_ptr<AuthFlow> m_deviceFlow;
    bool m_browserFailed = false;
    bool m_deviceFailed = false;
    bool m_browserOpened = false;

    QHash<QString, SignedOut> m_signedOut;
    QPointer<ModrinthSignInTask> m_modrinthTask;
};

}  // namespace Portal
