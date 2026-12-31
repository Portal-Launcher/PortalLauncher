// SPDX-License-Identifier: GPL-3.0-only
#include "ShellAccounts.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <memory>

#include "Application.h"
#include "InstanceList.h"
#include "ShellApp.h"
#include "minecraft/MinecraftInstance.h"
#include "ShellWindow.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSignInTask.h"
#include "net/Online.h"
#include "portalaccount/AccountStore.h"
#include "portalaccount/PlayLedger.h"
#include "portalaccount/Service.h"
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

QVariantMap describe(const MinecraftAccountPtr& account, bool active, bool checking)
{
    const AccountState state = account->accountState();
    // Anything that needs the person to sign in again, or that cannot be used, reads as expired. A check that came to
    // nothing (too many questions at once, an answer nobody can read) says nothing about the sign-in.
    const bool broken = state == AccountState::Expired || state == AccountState::Disabled || state == AccountState::Gone;
    return QVariantMap{ { "accountId", account->internalId() },
                        { "name", account->profileName() },
                        { "profileId", account->profileId() },
                        // The face from the account's skin, drawn by the image provider; empty until there is one.
                        { "head", hasFace(account) ? QStringLiteral("image://face/") + account->profileId() : QString() },
                        { "kind", account->accountType() == AccountType::MSA ? QObject::tr("Microsoft") : QObject::tr("Offline") },
                        { "active", active },
                        { "online", state == AccountState::Online },
                        { "checking", checking },
                        { "microsoft", account->accountType() == AccountType::MSA },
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
    connect(list, &AccountList::signInsSealedChanged, this, &Accounts::signInKeepingChanged);
    connect(ModrinthShared::SessionNotifier::get(), &ModrinthShared::SessionNotifier::sessionChanged, this, &Accounts::signInKeepingChanged);
    if (m_app) {
        connect(m_app, &App::toastActionTriggered, this, [this](const QString& key) {
            if (key == QLatin1String("accounts.modrinthSignOut"))
                modrinthSignOut();
        });
    }
}

Accounts::~Accounts()
{
    dropFlow();
}

QVariantList Accounts::all() const
{
    AccountList* list = APPLICATION->accounts();
    const MinecraftAccountPtr preferred = list->defaultAccount();
    QVariantList out;
    for (int i = 0; i < list->count(); i++)
        out.append(describe(list->at(i), list->at(i) == preferred, m_checking.contains(list->at(i)->internalId())));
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
    return describe(account, true, m_checking.contains(account->internalId()));
}

QString Accounts::signInKeeping() const
{
    return APPLICATION->signInKeeping();
}

bool Accounts::hasDefault() const
{
    return APPLICATION->accounts()->defaultAccount() != nullptr;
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

void Accounts::clearDefault()
{
    APPLICATION->accounts()->setDefaultAccount(nullptr);
}

void Accounts::move(const QString& accountId, int delta)
{
    const MinecraftAccountPtr account = byId(accountId);
    if (!account || delta == 0)
        return;
    AccountList* list = APPLICATION->accounts();
    const int row = rowOf(account);
    const int to = qBound(0, row + (delta < 0 ? -1 : 1), list->count() - 1);
    if (to != row)
        list->moveAccount(list->index(row), to - row);
}

// ---- Checking a sign-in now

void Accounts::refresh(const QString& accountId)
{
    const MinecraftAccountPtr account = byId(accountId);
    if (!account || account->accountType() != AccountType::MSA || m_checking.contains(accountId))
        return;
    m_checking.insert(accountId);
    emit changed();

    if (scripted()) {
        // Nothing is asked of Microsoft in a scripted run; the answer is whatever the account already says.
        QTimer::singleShot(900, this, [this, accountId] { refreshEnded(accountId); });
        return;
    }
    // The account says when its sign-in task is over, however it went. It may not start
    // at once (another account can be ahead of it), so only the end counts.
    auto link = std::make_shared<QMetaObject::Connection>();
    *link = connect(account.get(), &MinecraftAccount::activityChanged, this, [this, accountId, link](bool active) {
        if (active)
            return;
        disconnect(*link);
        refreshEnded(accountId);
    });
    APPLICATION->accounts()->requestRefresh(accountId);
}

void Accounts::refreshEnded(const QString& accountId)
{
    if (!m_checking.remove(accountId))
        return;
    emit changed();
    const MinecraftAccountPtr account = byId(accountId);
    if (!account)
        return;
    const QString name = account->profileName();
    switch (account->accountState()) {
        case AccountState::Online:
            m_app->toast(QStringLiteral("success"), tr("%1 is signed in").arg(name), tr("Microsoft confirmed the account just now."));
            break;
        case AccountState::Offline:
            m_app->toast(QStringLiteral("warning"), tr("Microsoft could not be reached"),
                         tr("%1 can still play offline. Check your connection and try again.").arg(name));
            break;
        case AccountState::Errored:
            m_app->toast(QStringLiteral("warning"), tr("%1 could not be checked just now").arg(name),
                         tr("Something went wrong at Microsoft. Your saved sign-in is kept. Try again in a few minutes."));
            break;
        case AccountState::Unchecked:
        case AccountState::Working:
            break;
        default:
            m_app->toast(QStringLiteral("warning"), tr("%1 needs to sign in again").arg(name), tr("Microsoft no longer accepts the saved sign-in."));
            break;
    }
}

// ---- Signing out

namespace {
QString portalId(const MinecraftAccountPtr& account)
{
    return account->profileId().remove(QLatin1Char('-')).toLower();
}
}  // namespace

int Accounts::instancesOf(const QString& accountId) const
{
    const MinecraftAccountPtr account = byId(accountId);
    if (!account || account->profileId().isEmpty() || !APPLICATION->instances())
        return 0;
    int out = 0;
    for (int i = 0; i < APPLICATION->instances()->count(); ++i) {
        auto* instance = APPLICATION->instances()->at(i);
        if (instance && instance->settings()->get("InstanceAccountId").toString() == account->profileId())
            out++;
    }
    return out;
}

void Accounts::signOut(const QString& accountId)
{
    const MinecraftAccountPtr account = byId(accountId);
    if (!account)
        return;
    AccountList* list = APPLICATION->accounts();
    // Kept in memory so Undo can give it back with its sign-in intact.
    SignedOut kept;
    kept.account = account;
    kept.wasDefault = list->defaultAccount() == account;
    kept.portal = PortalAccount::Service::get()->box().notes(portalId(account));
    m_signedOut.insert(accountId, kept);
    // A check that only waited for its turn does not come any more. After Undo it can be asked for again.
    m_checking.remove(accountId);
    list->removeAccount(list->index(rowOf(account)));
    // With the default gone the first account that is left takes over.
    if (kept.wasDefault && list->count() > 0 && !list->defaultAccount())
        list->setDefaultAccount(list->at(0));
}

void Accounts::restore(const QVariantMap& account, int index)
{
    const auto it = m_signedOut.find(account.value("accountId").toString());
    if (it == m_signedOut.end())
        return;
    AccountList* list = APPLICATION->accounts();
    const SignedOut kept = it.value();
    m_signedOut.erase(it);
    PortalAccount::Service::get()->box().giveBack(portalId(kept.account), kept.portal);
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

QString Accounts::signInLink() const
{
    // Microsoft's own page takes the code in its address, which saves the typing.
    if (m_signInUrl == QLatin1String("https://www.microsoft.com/link") && !m_signInCode.isEmpty())
        return m_signInUrl + QStringLiteral("?otc=") + m_signInCode;
    return m_signInUrl;
}

void Accounts::setSignIn(const QString& state, const QString& error)
{
    m_signInState = state;
    m_signInError = error;
    emit signInChanged();
}

void Accounts::dropFlow()
{
    if (m_flow) {
        m_flow->disconnect(this);
        if (m_flow->isRunning())
            m_flow->abort();
    }
    m_flow.reset();
    m_signingIn.reset();
}

void Accounts::beginSignIn(const QString& accountId)
{
    if (m_signInState == QLatin1String("waiting"))
        return;
    dropFlow();
    m_signInAccount = accountId;
    m_signInCode.clear();
    m_signInUrl.clear();
    const int run = ++m_signInRun;
    setSignIn(QStringLiteral("waiting"));

    if (scripted()) {
        // The one step that talks to Microsoft is stood in for: a made-up code arrives the way a real
        // one would, or the request fails, and everything after that is the code that ships.
        const bool fails = qEnvironmentVariable("PORTAL_UI_SIGNIN") == QLatin1String("fail");
        QTimer::singleShot(700, this, [this, run, fails] {
            if (run != m_signInRun || m_signInState != QLatin1String("waiting"))
                return;
            if (fails)
                setSignIn(QStringLiteral("failed"), tr("Microsoft could not be reached. Check your connection and try again."));
            else
                codeArrived(QStringLiteral("https://www.microsoft.com/link"), QStringLiteral("TESTONLY"));
        });
        return;
    }

    // A fresh sign-in also renews an account that expired: the list replaces the old entry
    // with the new one when both are the same Minecraft profile.
    m_signingIn = MinecraftAccount::createBlankMSA();
    m_flow = m_signingIn->login(true);
    connect(m_flow.get(), &AuthFlow::authorizeWithBrowserWithExtra, this, [this](const QString& url, const QString& code, int) { codeArrived(url, code); });
    connect(m_flow.get(), &Task::succeeded, this, [this] { finishSignIn(true); });
    connect(m_flow.get(), &Task::aborted, this, [this] { finishSignIn(false); });
    connect(m_flow.get(), &Task::failed, this, [this](const QString& reason) {
        // The code ran out, Microsoft said no, or the account does not own the game: the reason says which.
        switch (m_flow->taskState()) {
            case AccountTaskState::STATE_OFFLINE:
                PortalAccount::PlayLedger::failed(QStringLiteral("signin"), QStringLiteral("offline"));
                break;
            // Microsoft's page: no connection, an error of theirs, a no, or a code that ran out, and it does not say which.
            case AccountTaskState::STATE_FAILED_HARD:
                PortalAccount::PlayLedger::failed(QStringLiteral("signin"), Net::Online::silent() ? QStringLiteral("offline") : QString());
                break;
            case AccountTaskState::STATE_FAILED_SOFT:
            case AccountTaskState::STATE_FAILED_GONE:
                PortalAccount::PlayLedger::failed(QStringLiteral("signin"), QStringLiteral("refused"));
                break;
            default:
                PortalAccount::PlayLedger::failed(QStringLiteral("signin"));
        }
        m_flow->disconnect(this);
        m_flow.reset();
        m_signingIn.reset();
        m_signInCode.clear();
        m_signInUrl.clear();
        setSignIn(QStringLiteral("failed"), reason.trimmed());
    });
    QMetaObject::invokeMethod(m_flow.get(), &Task::start, Qt::QueuedConnection);
}

void Accounts::codeArrived(const QString& url, const QString& code)
{
    if (m_signInState != QLatin1String("waiting"))
        return;
    m_signInUrl = url;
    m_signInCode = code;
    emit signInChanged();
    // Straight to Microsoft's page, with the code filled in where the page allows it.
    openSignInPage();
}

void Accounts::openSignInPage()
{
    if (!m_signInUrl.isEmpty())
        m_app->openExternal(signInLink());
}

void Accounts::copySignInCode()
{
    if (!m_signInCode.isEmpty())
        QGuiApplication::clipboard()->setText(m_signInCode);
}

void Accounts::finishSignIn(bool succeeded)
{
    if (m_signInState != QLatin1String("waiting"))
        return;
    const MinecraftAccountPtr account = m_signingIn;
    if (m_flow)
        m_flow->disconnect(this);
    m_flow.reset();
    m_signingIn.reset();
    m_signInCode.clear();
    m_signInUrl.clear();
    m_signInAccount.clear();
    setSignIn(QStringLiteral("idle"));
    if (!succeeded || !account)
        return;

    AccountList* list = APPLICATION->accounts();
    list->addAccount(account);
    if (list->count() == 1)
        list->setDefaultAccount(account);
    emit signedIn(account->internalId());
}

void Accounts::cancelSignIn()
{
    if (m_signInState == QLatin1String("idle"))
        return;
    m_signInRun++;
    dropFlow();
    m_signInAccount.clear();
    m_signInCode.clear();
    m_signInUrl.clear();
    setSignIn(QStringLiteral("idle"));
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
    connect(task, &Task::succeeded, this, [this, done] {
        done(QString());
        sayModrinthName(m_app);
    });
    connect(task, &Task::aborted, this, [done] { done(QString()); });
    connect(task, &Task::failed, this, [done](const QString& reason) { done(reason); });
    emit modrinthChanged();
    task->start();
}

void Accounts::sayModrinthName(App* app)
{
    // The session came from the browser, so whose it is gets said, with a way out when it is somebody else's.
    if (!app || !ModrinthShared::isSignedIn())
        return;
    // The browser is in front, on a page that names the Modrinth App: this is where it went on.
    if (Window* window = Window::active())
        window->raise();
    app->toastAction(QStringLiteral("success"), tr("Signed in to Modrinth as %1").arg(ModrinthShared::username()), QString(), tr("Sign out"),
                         QStringLiteral("accounts.modrinthSignOut"));
}

bool Accounts::copyModrinthLink()
{
    return m_modrinthTask && m_modrinthTask->copyLink();
}

void Accounts::modrinthCancelSignIn()
{
    // Aborting makes the task say so, which clears it.
    if (m_modrinthTask)
        m_modrinthTask->abort();
}

void Accounts::modrinthSignOut()
{
    ModrinthShared::clearSession();
}

}  // namespace Portal
