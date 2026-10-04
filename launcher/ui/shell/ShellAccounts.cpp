// SPDX-License-Identifier: GPL-3.0-only
#include "ShellAccounts.h"

#include <QVariantMap>

#include "Application.h"
#include "ShellApp.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"

namespace Portal {

namespace {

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

}  // namespace

Accounts::Accounts(App* app, QObject* parent) : QObject(parent), m_app(app)
{
    AccountList* list = APPLICATION->accounts();
    connect(list, &AccountList::listChanged, this, &Accounts::changed);
    connect(list, &AccountList::defaultAccountChanged, this, &Accounts::changed);
    connect(list, &QAbstractItemModel::modelReset, this, &Accounts::changed);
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

void Accounts::beginSignIn(const QString&)
{
    m_app->openLegacy(QStringLiteral("accounts"));
}

}  // namespace Portal
