// SPDX-License-Identifier: GPL-3.0-only
#include "ShellAccounts.h"

#include <QUrl>
#include <QVariantMap>

#include "Application.h"
#include "ShellApp.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSignInTask.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// A scripted run asks nothing of Microsoft or Modrinth and opens no browser.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

// The face comes from the skin, which a new or offline account may not have yet.
bool hasFace(const MinecraftAccountPtr& account)
{
    return !account->profileId().isEmpty() && !account->getFace(8, 8).isNull();
}

QVariantMap describe(const MinecraftAccountPtr& account, bool active)
{
    const AccountState state = account->accountState();
    // Anything that needs the person to sign in again, or that cannot be used, reads as expired.
    const bool broken =
        state == AccountState::Expired || state == AccountState::Errored || state == AccountState::Disabled || state == AccountState::Gone;
    return QVariantMap{ { "accountId", account->internalId() },
                        { "name", account->profileName() },
                        { "profileId", account->profileId() },
                        // The face from the account's skin, drawn by the image provider; empty until there is one.
                        { "head", hasFace(account) ? QStringLiteral("image://face/") + account->profileId() : QString() },
                        { "kind", account->accountType() == AccountType::MSA ? QObject::tr("Microsoft") : QObject::tr("Offline") },
                        { "active", active },
                        { "online", state == AccountState::Online },
                        { "status", broken ? QStringLiteral("expired") : QStringLiteral("ok") } };
}

MinecraftAccountPtr byId(const QString& accountId)
{
    AccountList* list = APPLICATION->accounts();
    for (int i = 0; i < list->count(); i++) {
        if (list->at(i)->internalId() == accountId)
            return list->at(i);
    }
    return nullptr;
}

int rowOf(const MinecraftAccountPtr& account)
{
    AccountList* list = APPLICATION->accounts();
    for (int i = 0; i < list->count(); i++) {
        if (list->at(i) == account)
            return i;
    }
    return -1;
}

}  // namespace

Accounts::Accounts(App* app, QObject* parent) : QObject(parent), m_app(app)
{
    AccountList* list = APPLICATION->accounts();
    connect(list, &AccountList::listChanged, this, &Accounts::changed);
    connect(list, &AccountList::defaultAccountChanged, this, &Accounts::changed);
    connect(list, &QAbstractItemModel::modelReset, this, &Accounts::changed);
    // An account refreshes in the background and can end up expired, or fine again.
    connect(list, &AccountList::listActivityChanged, this, &Accounts::changed);
    connect(ModrinthShared::SessionNotifier::get(), &ModrinthShared::SessionNotifier::sessionChanged, this, &Accounts::modrinthChanged);
}

QVariantList Accounts::all() const
{
    AccountList* list = APPLICATION->accounts();
    const MinecraftAccountPtr preferred = list->defaultAccount();
    QVariantList out;
    for (int i = 0; i < list->count(); i++)
        out.append(describe(list->at(i), list->at(i) == preferred));
    return out;
}

QVariant Accounts::active() const
{
    AccountList* list = APPLICATION->accounts();
    // With no default set the first account is the one a launch would use.
    MinecraftAccountPtr account = list->defaultAccount();
    if (!account && list->count() > 0)
        account = list->at(0);
    if (!account)
        return {};
    return describe(account, true);
}

int Accounts::count() const
{
    return APPLICATION->accounts()->count();
}

void Accounts::setDefault(const QString& accountId)
{
    if (const MinecraftAccountPtr account = byId(accountId))
        APPLICATION->accounts()->setDefaultAccount(account);
}

// ---- Signing out

void Accounts::signOut(const QString& accountId)
{
    const MinecraftAccountPtr account = byId(accountId);
    if (!account)
        return;
    AccountList* list = APPLICATION->accounts();
    const int row = rowOf(account);
    // Kept in memory so Undo can give it back with its sign-in intact.
    SignedOut kept;
    kept.account = account;
    kept.wasDefault = list->defaultAccount() == account;
    m_signedOut.insert(accountId, kept);
    list->removeAccount(list->index(row));
    // With the default gone the first account that is left takes over.
    if (kept.wasDefault && list->count() > 0 && !list->defaultAccount())
        list->setDefaultAccount(list->at(0));
}

void Accounts::restore(const QVariantMap& account, int index)
{
    const QString id = account.value("accountId").toString();
    const auto it = m_signedOut.find(id);
    if (it == m_signedOut.end())
        return;
    AccountList* list = APPLICATION->accounts();
    const SignedOut kept = it.value();
    m_signedOut.erase(it);
    list->addAccount(kept.account);
    // It is added last; move it up to where it was.
    int row = rowOf(kept.account);
    const int want = qBound(0, index, list->count() - 1);
    while (row > want) {
        list->moveAccount(list->index(row), -1);
        row--;
    }
    if (kept.wasDefault)
        list->setDefaultAccount(kept.account);
}

// ---- Signing in

void Accounts::setSignIn(const QString& state, const QString& error)
{
    m_signInState = state;
    m_signInError = error;
    emit signInChanged();
}

void Accounts::beginSignIn(const QString& accountId)
{
    if (m_signInState == QLatin1String("waiting"))
        return;
    m_signInAccount = accountId;
    m_signInCode.clear();
    m_signInUrl.clear();
    m_browserFailed = false;
    m_deviceFailed = false;
    m_browserOpened = false;
    if (scripted()) {
        qInfo() << "Scripted run, not signing in" << accountId;
        setSignIn(QStringLiteral("waiting"));
        return;
    }

    // The same two flows as the sign-in dialog, started side by side: the browser one finishes by
    // itself when the person allows it, the code one for when the browser cannot reach this PC.
    m_signingIn = accountId.isEmpty() ? MinecraftAccount::createBlankMSA() : byId(accountId);
    if (!m_signingIn) {
        setSignIn(QStringLiteral("failed"), tr("That account is not here any more."));
        return;
    }
    m_browserFlow = m_signingIn->login(false);
    m_deviceFlow.reset(new AuthFlow(m_signingIn->accountData(), AuthFlow::Action::DeviceCode));

    connect(m_browserFlow.get(), &AuthFlow::authorizeWithBrowser, this, [this](const QUrl& url) {
        if (m_browserOpened)
            return;
        m_browserOpened = true;
        m_app->openExternal(url.toString());
    });
    connect(m_deviceFlow.get(), &AuthFlow::authorizeWithBrowserWithExtra, this, [this](const QString& url, const QString& code, int) {
        m_signInCode = code;
        m_signInUrl = url;
        emit signInChanged();
    });
    for (const auto& flow : { m_browserFlow, m_deviceFlow }) {
        const bool browser = flow == m_browserFlow;
        connect(flow.get(), &Task::succeeded, this, [this] { finishSignIn(true); });
        connect(flow.get(), &Task::aborted, this, [this] { finishSignIn(false); });
        connect(flow.get(), &Task::failed, this, [this, browser](const QString& reason) {
            (browser ? m_browserFailed : m_deviceFailed) = true;
            // One flow giving up is not the end while the other can still finish.
            if (m_browserFailed && m_deviceFailed)
                setSignIn(QStringLiteral("failed"), reason);
        });
    }
    setSignIn(QStringLiteral("waiting"));
    QMetaObject::invokeMethod(m_browserFlow.get(), &Task::start, Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_deviceFlow.get(), &Task::start, Qt::QueuedConnection);
}

void Accounts::finishSignIn(bool succeeded)
{
    if (m_signInState != QLatin1String("waiting"))
        return;
    const MinecraftAccountPtr account = m_signingIn;
    // Whichever flow got there first ends the other.
    for (const auto& flow : { m_browserFlow, m_deviceFlow }) {
        if (flow) {
            flow->disconnect(this);
            if (flow->isRunning())
                flow->abort();
        }
    }
    m_browserFlow.reset();
    m_deviceFlow.reset();
    m_signingIn.reset();
    m_signInCode.clear();
    m_signInUrl.clear();
    const QString renewed = m_signInAccount;
    m_signInAccount.clear();
    setSignIn(QStringLiteral("idle"));
    if (!succeeded || !account)
        return;

    AccountList* list = APPLICATION->accounts();
    if (renewed.isEmpty()) {
        list->addAccount(account);
        if (list->count() == 1)
            list->setDefaultAccount(account);
    } else {
        list->requestRefresh(renewed);
    }
    emit signedIn(account->internalId());
}

void Accounts::cancelSignIn()
{
    if (m_signInState == QLatin1String("idle"))
        return;
    if (scripted()) {
        m_signInAccount.clear();
        setSignIn(QStringLiteral("idle"));
        return;
    }
    if (m_signInState == QLatin1String("failed") || (!m_browserFlow && !m_deviceFlow)) {
        for (const auto& flow : { m_browserFlow, m_deviceFlow })
            if (flow)
                flow->disconnect(this);
        m_browserFlow.reset();
        m_deviceFlow.reset();
        m_signingIn.reset();
        m_signInAccount.clear();
        m_signInCode.clear();
        m_signInUrl.clear();
        setSignIn(QStringLiteral("idle"));
        return;
    }
    // Aborting makes each flow say so, which ends the sign-in.
    for (const auto& flow : { m_browserFlow, m_deviceFlow }) {
        if (flow && flow->isRunning())
            flow->abort();
    }
    finishSignIn(false);
}

// ---- Modrinth

bool Accounts::modrinthSignedIn() const
{
    return ModrinthShared::isSignedIn();
}

QString Accounts::modrinthName() const
{
    return ModrinthShared::username();
}

void Accounts::modrinthSignIn()
{
    if (m_modrinthTask || ModrinthShared::isSignedIn())
        return;
    if (scripted()) {
        qInfo() << "Scripted run, not signing in to Modrinth";
        return;
    }
    // The launcher's own browser flow: a short-lived local server catches the answer.
    auto* task = new ModrinthSignInTask(this);
    m_modrinthTask = task;
    auto done = [this, task](const QString& problem) {
        m_modrinthTask = nullptr;
        emit modrinthChanged();
        if (!problem.isEmpty())
            m_app->toast(QStringLiteral("error"), tr("Could not sign in to Modrinth"), problem);
        task->deleteLater();
    };
    connect(task, &Task::succeeded, this, [done] { done(QString()); });
    connect(task, &Task::aborted, this, [done] { done(QString()); });
    connect(task, &Task::failed, this, [done](const QString& reason) { done(reason); });
    emit modrinthChanged();
    task->start();
}

void Accounts::modrinthSignOut()
{
    ModrinthShared::clearSession();
}

}  // namespace Portal
