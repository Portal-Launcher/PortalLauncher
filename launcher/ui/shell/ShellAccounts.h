// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include "QObjectPtr.h"
#include "minecraft/auth/AuthFlow.h"
#include "minecraft/auth/MinecraftAccount.h"

class ModrinthSignInTask;

namespace Portal {

class App;

// The Minecraft accounts as the interface sees them: reading them, picking the
// default, signing out, and adding one with Microsoft's device code flow, which
// needs no window of its own: Microsoft hands out a short code, the person
// types it on Microsoft's page in their browser, and the launcher is told when
// that is done. The Modrinth session is read from the launcher's settings; its
// sign-in is the browser flow the launcher already has.
class Accounts : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QVariant active READ active NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    // False when no account is the default: the launcher then asks who is playing at each start.
    Q_PROPERTY(bool hasDefault READ hasDefault NOTIFY changed)

    // Adding an account, or signing in again to one that expired.
    // signInState: idle, waiting, failed. signInAccount is the account being renewed, or
    // empty when a new one is being added. signInCode is empty until Microsoft has
    // answered; then it is what to type at signInUrl, and signInLink is that page with
    // the code already filled in.
    Q_PROPERTY(QString signInState READ signInState NOTIFY signInChanged)
    Q_PROPERTY(QString signInAccount READ signInAccount NOTIFY signInChanged)
    Q_PROPERTY(QString signInCode READ signInCode NOTIFY signInChanged)
    Q_PROPERTY(QString signInUrl READ signInUrl NOTIFY signInChanged)
    Q_PROPERTY(QString signInLink READ signInLink NOTIFY signInChanged)
    Q_PROPERTY(QString signInError READ signInError NOTIFY signInChanged)

    // How sign-ins and keys are kept on this PC (Application::signInKeeping).
    Q_PROPERTY(QString signInKeeping READ signInKeeping NOTIFY signInKeepingChanged)

    Q_PROPERTY(bool modrinthSignedIn READ modrinthSignedIn NOTIFY modrinthChanged)
    Q_PROPERTY(QString modrinthName READ modrinthName NOTIFY modrinthChanged)
    Q_PROPERTY(bool modrinthSigningIn READ modrinthSigningIn NOTIFY modrinthChanged)

   public:
    explicit Accounts(App* app, QObject* parent = nullptr);
    ~Accounts() override;

    // [{ accountId, name, profileId, head, kind, active, online, status, checking, microsoft }], status is "ok" or
    // "expired"; head is an image url; checking is true while the account's sign-in is being renewed
    QVariantList all() const;
    // The default account, or null when there is none.
    QVariant active() const;
    int count() const;
    bool hasDefault() const;

    QString signInState() const { return m_signInState; }
    QString signInAccount() const { return m_signInAccount; }
    QString signInCode() const { return m_signInCode; }
    QString signInUrl() const { return m_signInUrl; }
    QString signInLink() const;
    QString signInError() const { return m_signInError; }
    QString signInKeeping() const;

    bool modrinthSignedIn() const;
    QString modrinthName() const;
    bool modrinthSigningIn() const { return m_modrinthTask != nullptr; }

    Q_INVOKABLE void setDefault(const QString& accountId);
    // How many instances always start with this account, whichever is the default.
    Q_INVOKABLE int instancesOf(const QString& accountId) const;
    // No default account: every start asks which one to use.
    Q_INVOKABLE void clearDefault();
    // One place up (-1) or down (1) in the list. The order is the order they are offered in.
    Q_INVOKABLE void move(const QString& accountId, int delta);
    // Renews the account's sign-in with Microsoft now, ahead of the launcher's own schedule,
    // and says in a message how it went.
    Q_INVOKABLE void refresh(const QString& accountId);
    // Asks Microsoft for a code and waits for the person to enter it in their browser.
    // With an accountId the row of that account shows the waiting; the sign-in itself is the same.
    Q_INVOKABLE void beginSignIn(const QString& accountId = QString());
    Q_INVOKABLE void cancelSignIn();
    // Opens Microsoft's page again, for when the browser tab was closed.
    Q_INVOKABLE void openSignInPage();
    Q_INVOKABLE void copySignInCode();
    // Forgets the account on this PC. If it was the default, the next one takes over.
    Q_INVOKABLE void signOut(const QString& accountId);
    // Puts back an account signOut removed, while its sign-in is still valid in this run.
    Q_INVOKABLE void restore(const QVariantMap& account, int index);

    Q_INVOKABLE void modrinthSignIn();
    Q_INVOKABLE bool copyModrinthLink();
    Q_INVOKABLE void modrinthCancelSignIn();
    Q_INVOKABLE void modrinthSignOut();
    // Says which Modrinth account a sign-in in the browser brought, with a button to leave it again.
    static void sayModrinthName(App* app);

   signals:
    void changed();
    void signInChanged();
    void signInKeepingChanged();
    void modrinthChanged();
    void signedIn(const QString& accountId);

   private:
    struct SignedOut {
        MinecraftAccountPtr account;
        bool wasDefault = false;
        // What Portal had noted about them, without the sign-in: that is over, and is made again by itself.
        QJsonObject portal;
    };

    void codeArrived(const QString& url, const QString& code);
    void finishSignIn(bool succeeded);
    void dropFlow();
    void setSignIn(const QString& state, const QString& error = QString());
    void refreshEnded(const QString& accountId);

    App* m_app;

    QString m_signInState = QStringLiteral("idle");
    QString m_signInAccount;
    QString m_signInCode;
    QString m_signInUrl;
    QString m_signInError;
    // Counts the sign-ins, so an answer that comes in for one that was cancelled is dropped.
    int m_signInRun = 0;
    MinecraftAccountPtr m_signingIn;
    shared_qobject_ptr<AuthFlow> m_flow;

    QHash<QString, SignedOut> m_signedOut;
    // Accounts somebody asked to have checked, until the answer is in.
    QSet<QString> m_checking;
    QPointer<ModrinthSignInTask> m_modrinthTask;
};

}  // namespace Portal
