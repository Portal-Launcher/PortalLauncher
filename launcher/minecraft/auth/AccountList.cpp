// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "AccountList.h"
#include "AccountData.h"
#include "tasks/Task.h"

#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include "SealedStore.h"
#include "SetAside.h"
#include <QTextStream>
#include <QTimer>
#include <QUuid>
#include "Json.h"

#include <QDebug>
#include <algorithm>

#include <FileSystem.h>

#include <utility>

enum AccountListVersion { MojangMSA = 3 };

namespace {

// Everything of an account that proves who it is. The rest (name, skin, what it owns) stays readable in the list.
const QStringList kSignInFields = { QStringLiteral("msa"), QStringLiteral("utoken"), QStringLiteral("xrp-mc"), QStringLiteral("ygg") };

QJsonObject takeSignIn(QJsonObject& account)
{
    QJsonObject out;
    for (const QString& field : kSignInFields) {
        const QJsonValue value = account.take(field);
        if (!value.isUndefined())
            out.insert(field, value);
    }
    return out;
}

void putSignIn(QJsonObject& account, const QJsonObject& signIn)
{
    for (auto field = signIn.constBegin(); field != signIn.constEnd(); ++field)
        account.insert(field.key(), field.value());
}

bool canRenew(const QJsonObject& signIn)
{
    return !signIn.value(QLatin1String("msa")).toObject().value(QLatin1String("refresh_token")).toString().isEmpty();
}

// Both can be there: Portal stopped while it was moving one, or an older Portal signed in since. Any that can still be
// renewed beats one that cannot, and then the newer one counts.
bool plainCounts(const QJsonObject& plain, const QJsonObject& sealed)
{
    if (canRenew(plain) != canRenew(sealed))
        return canRenew(plain);
    const auto issued = [](const QJsonObject& signIn) { return signIn.value(QLatin1String("msa")).toObject().value(QLatin1String("iat")).toDouble(); };
    return !plain.isEmpty() && issued(plain) >= issued(sealed);
}

QString entryName(const QString& profileId, const QString& sealedAs)
{
    const QString name = profileId.isEmpty() ? sealedAs : profileId;
    return name.isEmpty() ? QString() : QStringLiteral("account:") + name;
}

QString entryName(const AccountData* data)
{
    return data->type == AccountType::MSA ? entryName(data->profileId(), data->sealedAs) : QString();
}

// What tells an account apart from the others, also one that has no Minecraft profile.
QString keyOf(const AccountData* data)
{
    return data->profileId().isEmpty() ? data->sealedAs : data->profileId();
}

}  // namespace

AccountList::AccountList(QObject* parent) : QAbstractListModel(parent)
{
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    connect(m_refreshTimer, &QTimer::timeout, this, &AccountList::fillQueue);
    m_nextTimer = new QTimer(this);
    m_nextTimer->setSingleShot(true);
    connect(m_nextTimer, &QTimer::timeout, this, &AccountList::tryNext);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, [this] {
        m_tries++;
        if (m_file.state() == KeptFile::State::Unreadable && m_tries >= 3)
            SetAside::waiting(m_listFilePath, tr("Your accounts are safe in it, and Portal keeps trying. Until it opens, a new sign-in "
                                                 "lasts only while Portal is open. Another program may be using it, or your PC "
                                                 "does not let Portal read it."));
        if (!m_unsaved && !readLate())
            retryLater();
        else if (m_unsaved || (m_settled && m_toMove))
            saveList();
    });
}

AccountList::~AccountList() noexcept
{
    // The last chance for a sign-in that could not be saved so far. Whoever listens may be half gone.
    blockSignals(true);
    if (m_unsaved)
        saveList();
}

int AccountList::findAccountByProfileId(const QString& profileId) const
{
    for (int i = 0; i < count(); i++) {
        MinecraftAccountPtr account = at(i);
        if (account->profileId() == profileId) {
            return i;
        }
    }
    return -1;
}

MinecraftAccountPtr AccountList::getAccountByProfileName(const QString& profileName) const
{
    for (int i = 0; i < count(); i++) {
        MinecraftAccountPtr account = at(i);
        if (account->profileName() == profileName) {
            return account;
        }
    }
    return nullptr;
}

const MinecraftAccountPtr AccountList::at(int i) const
{
    return MinecraftAccountPtr(m_accounts.at(i));
}

void AccountList::addAccount(const MinecraftAccountPtr account)
{
    // NOTE: Do not allow adding something that's already there. We shouldn't let it continue
    // because of the signal / slot connections after this.
    if (m_accounts.contains(account)) {
        qDebug() << "Tried to add account that's already on the accounts list!";
        return;
    }
    m_removed.remove(keyOf(account->accountData()));

    // hook up notifications for changes in the account
    connect(account.get(), &MinecraftAccount::changed, this, &AccountList::accountChanged);
    connect(account.get(), &MinecraftAccount::activityChanged, this, &AccountList::accountActivityChanged);

    // override/replace existing account with the same profileId
    auto profileId = account->profileId();
    if (profileId.size()) {
        auto existingAccount = findAccountByProfileId(profileId);
        if (existingAccount != -1) {
            qDebug() << "Replacing old account with a new one with the same profile ID!";

            MinecraftAccountPtr existingAccountPtr = m_accounts[existingAccount];
            m_accounts[existingAccount] = account;
            if (m_defaultAccount == existingAccountPtr) {
                m_defaultAccount = account;
            }
            // disconnect notifications for changes in the account being replaced
            existingAccountPtr->disconnect(this);
            emit dataChanged(index(existingAccount), index(existingAccount, columnCount(QModelIndex()) - 1));
            onListChanged();
            noticeActivity();
            return;
        }
    }

    // if we don't have this profileId yet, add the account to the end
    int row = m_accounts.count();
    qDebug() << "Inserting account at index" << row;

    beginInsertRows(QModelIndex(), row, row);
    m_accounts.append(account);
    endInsertRows();

    onListChanged();
    noticeActivity();
}

void AccountList::removeAccount(QModelIndex index)
{
    int row = index.row();
    if (index.isValid() && row >= 0 && row < m_accounts.size()) {
        // its own hold on it: saving can read accounts in that were out of reach before
        const MinecraftAccountPtr account = m_accounts[row];
        emit accountLeaving(account->profileId());
        const QString key = keyOf(account->accountData());
        if (!key.isEmpty() && m_file.state() == KeptFile::State::Unreadable)
            m_removed.insert(key);
        if (account == m_defaultAccount) {
            m_defaultAccount = nullptr;
            onDefaultAccountChanged();
        }
        account->disconnect(this);
        if (const QString name = entryName(account->accountData()); m_sealed && !name.isEmpty())
            m_gone.insert(name);

        beginRemoveRows(QModelIndex(), row, row);
        m_accounts.removeAt(index.row());
        endRemoveRows();
        onListChanged();
        if (!key.isEmpty())
            cleanCopies({ key });
        noticeActivity();
    }
}

void AccountList::moveAccount(QModelIndex index, int delta)
{
    const int row = index.row();
    const int newRow = row + delta;
    if (index.isValid() && row < m_accounts.size() && newRow >= 0 && newRow < m_accounts.size()) {
        // Qt is stupid, https://doc.qt.io/qt-6/qabstractitemmodel.html#beginMoveRows
        const int modelDestinationRow = (newRow > row) ? newRow + 1 : newRow;

        if (beginMoveRows(QModelIndex(), row, row, QModelIndex(), modelDestinationRow)) {
            m_accounts.move(row, newRow);
            endMoveRows();

            onListChanged();
        } else {
            qCritical().noquote() << "AccountList: failed to move account from" << row << "to" << newRow
                                  << QString("(%1 accounts in total)").arg(this->count());
        }
    }
}

MinecraftAccountPtr AccountList::defaultAccount() const
{
    return m_defaultAccount;
}

void AccountList::setDefaultAccount(MinecraftAccountPtr newAccount)
{
    if (!newAccount && m_defaultAccount) {
        int idx = 0;
        auto previousDefaultAccount = m_defaultAccount;
        m_defaultAccount = nullptr;
        for (MinecraftAccountPtr account : m_accounts) {
            if (account == previousDefaultAccount) {
                emit dataChanged(index(idx), index(idx, columnCount(QModelIndex()) - 1));
            }
            idx++;
        }
        onDefaultAccountChanged();
    } else {
        auto currentDefaultAccount = m_defaultAccount;
        int currentDefaultAccountIdx = -1;
        auto newDefaultAccount = m_defaultAccount;
        int newDefaultAccountIdx = -1;
        int idx = 0;
        for (MinecraftAccountPtr account : m_accounts) {
            if (account == newAccount) {
                newDefaultAccount = account;
                newDefaultAccountIdx = idx;
            }
            if (currentDefaultAccount == account) {
                currentDefaultAccountIdx = idx;
            }
            idx++;
        }
        if (currentDefaultAccount != newDefaultAccount) {
            emit dataChanged(index(currentDefaultAccountIdx), index(currentDefaultAccountIdx, columnCount(QModelIndex()) - 1));
            emit dataChanged(index(newDefaultAccountIdx), index(newDefaultAccountIdx, columnCount(QModelIndex()) - 1));
            m_defaultAccount = newDefaultAccount;
            onDefaultAccountChanged();
        }
    }
}

void AccountList::accountChanged()
{
    // the list changed. there is no doubt.
    onListChanged();
}

void AccountList::accountActivityChanged(bool)
{
    MinecraftAccount* account = qobject_cast<MinecraftAccount*>(sender());
    bool found = false;
    for (int i = 0; i < count(); i++) {
        if (at(i).get() == account) {
            emit dataChanged(index(i), index(i, columnCount(QModelIndex()) - 1));
            found = true;
            break;
        }
    }
    if (found) {
        emit listActivityChanged();
        noticeActivity();
    }
}

void AccountList::onListChanged()
{
    if (m_autosave)
        // TODO: Alert the user if this fails.
        saveList();

    emit listChanged();
}

void AccountList::onDefaultAccountChanged()
{
    if (m_autosave)
        saveList();

    emit defaultAccountChanged();
}

int AccountList::count() const
{
    return m_accounts.count();
}

QString getAccountStatus(AccountState status)
{
    switch (status) {
        case AccountState::Unchecked:
            return QObject::tr("Unchecked", "Account status");
        case AccountState::Offline:
            return QObject::tr("Offline", "Account status");
        case AccountState::Online:
            return QObject::tr("Ready", "Account status");
        case AccountState::Working:
            return QObject::tr("Working", "Account status");
        case AccountState::Errored:
            return QObject::tr("Errored", "Account status");
        case AccountState::Expired:
            return QObject::tr("Expired", "Account status");
        case AccountState::Disabled:
            return QObject::tr("Disabled", "Account status");
        case AccountState::Gone:
            return QObject::tr("Gone", "Account status");
        default:
            return QObject::tr("Unknown", "Account status");
    }
}

QVariant AccountList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return QVariant();

    if (index.row() > count())
        return QVariant();

    MinecraftAccountPtr account = at(index.row());

    switch (role) {
        case Qt::SizeHintRole:
            if (index.column() == ProfileNameColumn) {
                return QSize(0, 30);
            }

            return QVariant();
        case Qt::DecorationRole:
            if (index.column() == ProfileNameColumn) {
                auto face = account->getFace(24, 24);

                if (!face.isNull()) {
                    return face;
                } else {
                    return QIcon::fromTheme("noaccount").pixmap(24, 24);
                }
            }

            return QVariant();
        case Qt::DisplayRole:
            switch (index.column()) {
                case ProfileNameColumn:
                    return account->profileName();
                case TypeColumn: {
                    switch (account->accountType()) {
                        case AccountType::MSA: {
                            return tr("MSA", "Account type");
                        }
                        case AccountType::Offline: {
                            return tr("Offline", "Account type");
                        }
                    }
                    return tr("Unknown", "Account type");
                }
                case StatusColumn:
                    return getAccountStatus(account->accountState());
                default:
                    return QVariant();
            }

        case PointerRole:
            return QVariant::fromValue(account);

        case Qt::CheckStateRole:
            if (index.column() == ProfileNameColumn)
                return account == m_defaultAccount ? Qt::Checked : Qt::Unchecked;
            return QVariant();

        default:
            return QVariant();
    }
}

QVariant AccountList::headerData(int section, [[maybe_unused]] Qt::Orientation orientation, int role) const
{
    switch (role) {
        case Qt::DisplayRole:
            switch (section) {
                case ProfileNameColumn:
                    return tr("Username");
                case TypeColumn:
                    return tr("Type");
                case StatusColumn:
                    return tr("Status");
                default:
                    return QVariant();
            }

        case Qt::ToolTipRole:
            switch (section) {
                case ProfileNameColumn:
                    return tr("Minecraft username associated with the account.");
                case TypeColumn:
                    return tr("Type of the account (MSA or Offline)");
                case StatusColumn:
                    return tr("Current status of the account.");
                default:
                    return QVariant();
            }

        default:
            return QVariant();
    }
}

int AccountList::rowCount(const QModelIndex& parent) const
{
    // Return count
    return parent.isValid() ? 0 : count();
}

int AccountList::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : NUM_COLUMNS;
}

Qt::ItemFlags AccountList::flags(const QModelIndex& index) const
{
    if (index.row() < 0 || index.row() >= rowCount(index.parent()) || !index.isValid()) {
        return Qt::NoItemFlags;
    }

    return Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

bool AccountList::setData(const QModelIndex& idx, const QVariant& value, int role)
{
    if (idx.row() < 0 || idx.row() >= rowCount(idx.parent()) || !idx.isValid()) {
        return false;
    }

    if (role == Qt::CheckStateRole) {
        if (value == Qt::Checked) {
            MinecraftAccountPtr account = at(idx.row());
            setDefaultAccount(account);
        } else if (m_defaultAccount == at(idx.row()))
            setDefaultAccount(nullptr);
    }

    emit dataChanged(idx, index(idx.row(), columnCount(QModelIndex()) - 1));
    return true;
}

bool AccountList::loadList()
{
    if (m_listFilePath.isEmpty()) {
        qCritical() << "Can't load Mojang account list. No file path given and no default set.";
        return false;
    }

    const auto jsonData = m_file.read();
    if (!jsonData) {
        if (m_file.state() == KeptFile::State::Unreadable) {
            qCritical() << "The account list" << m_listFilePath << "is there but cannot be read. It is tried again.";
            retryLater();
        }
        return false;
    }
    if (takeIn(*jsonData)) {
        m_wasRead = true;
        return true;
    }
    // Signing in again rewrites this file, so the damaged one is kept first and the window says so.
    m_file.damaged();
    return false;
}

bool AccountList::takeIn(const QByteArray& data)
{
    auto jsonDoc = Json::requireObject(data, "account list file");

    // Fail if the JSON is invalid or the root is not an object.
    if (!jsonDoc) {
        qCritical() << "Failed to parse account list file:" << jsonDoc.error();
        return false;
    }

    QJsonObject root = jsonDoc.value();

    // Make sure the format version matches.
    auto listVersion = root.value("formatVersion").toVariant().toInt();
    if (listVersion == AccountListVersion::MojangMSA) {
        return loadV3(root);
    }

    qWarning() << "Unknown format version when loading account list:" << listVersion;
    return false;
}

bool AccountList::loadV3(QJsonObject& root)
{
    beginResetModel();
    QJsonArray accounts = root.value("accounts").toArray();
    for (QJsonValue accountVal : accounts) {
        QJsonObject accountObj = accountVal.toObject();
        const QByteArray unopened = openSignIn(accountObj);
        MinecraftAccountPtr account = MinecraftAccount::loadFromJsonV3(accountObj);
        if (account.get() != nullptr) {
            account->accountData()->unopened = unopened;
            if (m_removed.contains(keyOf(account->accountData()))) {
                if (const QString name = entryName(account->accountData()); m_sealed && !name.isEmpty())
                    m_gone.insert(name);
                continue;
            }
            needsSignIn(account->accountData());
            auto profileId = account->profileId();
            if (profileId.size()) {
                if (findAccountByProfileId(profileId) != -1) {
                    continue;
                }
            }
            connect(account.get(), &MinecraftAccount::changed, this, &AccountList::accountChanged);
            connect(account.get(), &MinecraftAccount::activityChanged, this, &AccountList::accountActivityChanged);
            m_accounts.append(account);
            // Somebody who signed in while the file could not be read chose that account.
            if (!m_defaultAccount && accountObj.value("active").toBool(false)) {
                m_defaultAccount = account;
            }
        } else {
            qWarning() << "Failed to load an account.";
        }
    }
    endResetModel();
    return true;
}

bool AccountList::readLate()
{
    const bool late = m_file.state() == KeptFile::State::Unreadable;
    bool read = false;
    // Never renamed aside, however long it takes: everybody is in there.
    if (!m_file.tryAgain([this, &read](const QByteArray& data) { return read = takeIn(data); }))
        return false;
    m_wasRead = m_wasRead || read;
    if (!m_removed.isEmpty()) {
        // It may have turned out damaged, and then a copy of it was just made.
        cleanCopies(std::exchange(m_removed, {}));
    }
    if (late) {
        m_tries = 0;
        emit listChanged();
        emit defaultAccountChanged();
        emit listReadLate();
    }
    return true;
}

void AccountList::cleanCopies(const QSet<QString>& accounts) const
{
    KeptFile::cleanCopies(m_listFilePath, [&accounts](const QByteArray& bytes) -> std::optional<QByteArray> {
        QJsonObject root = QJsonDocument::fromJson(bytes).object();
        const QJsonValue list = root.value(QLatin1String("accounts"));
        // One that says nothing any more could still be searched for a sign-in.
        if (!list.isArray())
            return std::nullopt;
        QJsonArray left;
        for (const QJsonValue& one : list.toArray()) {
            const QString id = one.toObject().value(QLatin1String("profile")).toObject().value(QLatin1String("id")).toString();
            if (!accounts.contains(id) && !accounts.contains(one.toObject().value(QLatin1String("sealed-as")).toString()))
                left.append(one);
        }
        if (left.isEmpty())
            return std::nullopt;
        if (left.size() == list.toArray().size())
            return bytes;
        root.insert(QStringLiteral("accounts"), left);
        return QJsonDocument(root).toJson();
    });
}

// A scanner is done in seconds; what takes longer is not asked every few of them.
void AccountList::retryLater()
{
    m_retry.start(m_tries < 20 ? 3000 : 60000);
}

QByteArray AccountList::openSignIn(QJsonObject& account)
{
    if (!m_sealed || account.value(QLatin1String("type")).toString() != QLatin1String("MSA"))
        return {};
    const QJsonObject plain = takeSignIn(account);
    QJsonObject signIn = plain;
    QByteArray unopened;
    const QString name = entryName(account.value(QLatin1String("profile")).toObject().value(QLatin1String("id")).toString(),
                                   account.value(QLatin1String("sealed-as")).toString());
    const SealedStore::Entry entry = m_sealed->find(name);
    if (entry.state == SealedStore::State::Open) {
        const QJsonObject sealed = QJsonDocument::fromJson(entry.value).object();
        if (!plainCounts(plain, sealed)) {
            signIn = sealed;
            m_toMove = m_toMove || !m_sealed->seals();
        }
    } else if (entry.state == SealedStore::State::Closed && !canRenew(plain)) {
        unopened = m_sealed->sealedBytes(name);
    }
    if (!plain.isEmpty()) {
        m_plainSignIns = true;
        m_toMove = m_toMove || m_sealed->seals();
    }
    putSignIn(account, signIn);
    return unopened;
}

void AccountList::needsSignIn(AccountData* data)
{
    if (data->type != AccountType::MSA || !data->msaToken.refresh_token.isEmpty() || AuthFlow::labPlayer(data))
        return;
    data->validity_ = Validity::None;
    data->accountState = AccountState::Expired;
    data->errorString = tr("There is no sign-in saved for this account. Sign in again to use it.");
}

void AccountList::setPlainSignIns(bool plain)
{
    if (std::exchange(m_plainSignIns, plain) != plain)
        emit signInsSealedChanged();
}

void AccountList::settleSealed()
{
    if (!m_sealed || m_settled)
        return;
    m_settled = true;
    bool found = false;
    for (const MinecraftAccountPtr& account : std::as_const(m_accounts)) {
        AccountData* data = account->accountData();
        if (data->type != AccountType::MSA || data->accountState != AccountState::Expired || !data->msaToken.refresh_token.isEmpty())
            continue;
        const SealedStore::Entry entry = m_sealed->find(entryName(data));
        const QJsonObject signIn = QJsonDocument::fromJson(entry.value).object();
        if (entry.state != SealedStore::State::Open || !canRenew(signIn))
            continue;
        QJsonObject whole = data->saveState();
        putSignIn(whole, signIn);
        data->resumeStateFromV3(whole);
        data->unopened.clear();
        data->errorString.clear();
        data->accountState = AccountState::Unchecked;
        queueRefresh(account->internalId());
        m_toMove = m_toMove || !m_sealed->seals();
        found = true;
    }
    if (m_toMove)
        saveList();
    if (found) {
        emit listChanged();
        if (!m_currentTask)
            tryNext();
    }
}

bool AccountList::saveList()
{
    if (m_listFilePath.isEmpty()) {
        qCritical() << "Can't save Mojang account list. No file path given and no default set.";
        return false;
    }

    // make sure the parent folder exists
    if (!FS::ensureFilePathExists(m_listFilePath))
        return false;

    // make sure the file wasn't overwritten with a folder before (fixes a bug)
    QFileInfo finfo(m_listFilePath);
    if (finfo.isDir()) {
        QDir badDir(m_listFilePath);
        badDir.removeRecursively();
    }

    if (!readLate()) {
        qWarning() << "The account list" << m_listFilePath << "cannot be read yet, so it is not written over.";
        m_unsaved = true;
        retryLater();
        return false;
    }

    qDebug() << "Writing account list to" << m_listFilePath;

    qDebug() << "Building JSON data structure.";
    // Build the JSON document to write to the list file.
    QJsonObject root;

    root.insert("formatVersion", AccountListVersion::MojangMSA);

    // Build a list of accounts.
    qDebug() << "Building account array.";
    struct Row {
        QJsonObject account;
        QJsonObject signIn;
        QString name;
    };
    QList<Row> rows;
    QList<SealedStore::Item> items;
    QSet<QString> used;
    for (const MinecraftAccountPtr& account : std::as_const(m_accounts)) {
        AccountData* data = account->accountData();
        if (m_sealed && data->type == AccountType::MSA) {
            if (data->profileId().isEmpty() && data->sealedAs.isEmpty()) {
                data->sealedAs = QStringLiteral("new-") + QUuid::createUuid().toString(QUuid::Id128);
            } else if (!data->profileId().isEmpty() && !data->sealedAs.isEmpty()) {
                // It has a Minecraft profile by now, and is kept under that.
                m_gone.insert(entryName(QString(), data->sealedAs));
                data->sealedAs.clear();
            }
        }
        Row row;
        row.account = account->saveToJson();
        if (m_defaultAccount == account) {
            row.account["active"] = true;
        }
        if (m_sealed && data->type == AccountType::MSA) {
            row.name = entryName(data);
            row.signIn = takeSignIn(row.account);
            used.insert(row.name);
            if (!data->unopened.isEmpty() && !canRenew(row.signIn)) {
                items.append(SealedStore::Item{ .name = row.name, .value = {}, .replaces = {}, .sealed = data->unopened });
            } else if (!row.signIn.isEmpty() && (m_settled || m_sealed->find(row.name).state == SealedStore::State::Open)) {
                items.append(SealedStore::Item{ .name = row.name, .value = QJsonDocument(row.signIn).toJson(QJsonDocument::Compact) });
            }
        }
        rows.append(row);
    }

    // First the sealed file, then the list without what is safely in there. Whatever is not stays in the list.
    const QSet<QString> sealed = m_sealed ? m_sealed->keep(items) : QSet<QString>();
    bool plain = false;
    QJsonArray accounts;
    for (Row& row : rows) {
        if (!row.signIn.isEmpty() && !sealed.contains(row.name)) {
            putSignIn(row.account, row.signIn);
            plain = true;
        }
        accounts.append(row.account);
    }

    // Insert the account list into the root object.
    root.insert("accounts", accounts);

    // Create a JSON document object to convert our JSON to bytes.
    QJsonDocument doc(root);

    // Now that we're done building the JSON object, we can write it to the file.
    const QString why = m_file.write(doc.toJson(), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    if (why.isEmpty()) {
        qDebug() << "Saved account list to" << m_listFilePath;
        m_unsaved = false;
        m_tries = 0;
        if (m_sealed) {
            m_toMove = plain && m_sealed->seals();
            m_gone.subtract(used);
            m_sealed->forget(QStringList(m_gone.cbegin(), m_gone.cend()));
            m_gone.clear();
            setPlainSignIns(plain);
        }
        return true;
    }
    // A sign-in that is only in memory is gone with the next start.
    qCritical() << "Failed to save accounts to" << m_listFilePath << "error:" << why << "- trying again later";
    m_unsaved = true;
    retryLater();
    return false;
}

void AccountList::setListFilePath(QString path, bool autosave)
{
    m_listFilePath = path;
    m_file = KeptFile(path, tr("It could not be read, so you are signed out. Sign in again to carry on."));
    m_autosave = autosave;
}

bool AccountList::anyAccountIsValid()
{
    for (auto account : m_accounts) {
        if (account->ownsMinecraft()) {
            return true;
        }
    }
    return false;
}

void AccountList::fillQueue()
{
    if (m_defaultAccount && m_defaultAccount->shouldRefresh()) {
        auto idToRefresh = m_defaultAccount->internalId();
        m_refreshQueue.push_back(idToRefresh);
        qDebug() << "AccountList: Queued default account with internal ID" << idToRefresh << "to refresh first";
    }

    for (int i = 0; i < count(); i++) {
        auto account = at(i);
        if (account == m_defaultAccount) {
            continue;
        }

        if (account->shouldRefresh()) {
            auto idToRefresh = account->internalId();
            queueRefresh(idToRefresh);
        }
    }
    tryNext();
}

void AccountList::requestRefresh(QString accountId)
{
    auto index = m_refreshQueue.indexOf(accountId);
    if (index != -1) {
        m_refreshQueue.removeAt(index);
    }
    m_refreshQueue.push_front(accountId);
    m_explicitRefreshes.insert(accountId);
    qDebug() << "AccountList: Pushed account with internal ID" << accountId << "to the front of the queue";
    if (!isActive()) {
        tryNext();
    }
}

void AccountList::queueRefresh(QString accountId)
{
    if (m_refreshQueue.indexOf(accountId) != -1) {
        return;
    }
    m_refreshQueue.push_back(accountId);
    qDebug() << "AccountList: Queued account with internal ID" << accountId << "to refresh";
}

void AccountList::tryNext()
{
    while (m_refreshQueue.length()) {
        auto accountId = m_refreshQueue.front();
        m_refreshQueue.pop_front();
        bool found = false;
        for (int i = 0; i < count(); i++) {
            auto account = at(i);
            if (account->internalId() == accountId) {
                found = true;
                bool wasRequested = m_explicitRefreshes.remove(accountId);
                if (!wasRequested && !account->shouldRefresh()) {
                    // Account no longer needs refreshing, skip it.
                    qDebug() << "RefreshSchedule: Skipping account" << account->profileName() << "with internal ID" << accountId
                             << "(no longer needs refresh)";
                    break;
                }
                m_currentTask = account->refresh();
                if (m_currentTask) {
                    m_currentAccount = account;
                    connect(m_currentTask.get(), &Task::succeeded, this, &AccountList::authSucceeded);
                    connect(m_currentTask.get(), &Task::failed, this, &AccountList::authFailed);
                    // Stopped by somebody who waited for the same check: the next ones still get their turn.
                    connect(m_currentTask.get(), &Task::aborted, this, [this] { authFailed(tr("Aborted")); });
                    m_currentTask->start();
                    qDebug() << "RefreshSchedule: Processing account" << account->profileName() << "with internal ID" << accountId;
                    return;
                }
                break;
            }
        }
        if (!found) {
            m_explicitRefreshes.remove(accountId);
            qDebug() << "RefreshSchedule: Account with internal ID" << accountId << "not found.";
        }
    }
    // if we get here, no account needed refreshing. Schedule refresh in an hour.
    m_refreshTimer->start(1000 * 3600);
}

void AccountList::authSucceeded()
{
    qDebug() << "RefreshSchedule: Background account refresh succeeded";
    m_currentTask.reset();
    m_currentAccount.reset();
    m_nextTimer->start(1000 * 20);
}

void AccountList::authFailed(QString reason)
{
    qDebug() << "RefreshSchedule: Background account refresh failed:" << reason;
    m_currentTask.reset();
    m_currentAccount.reset();
    m_nextTimer->start(1000 * 20);
}

bool AccountList::isActive() const
{
    return std::any_of(m_accounts.begin(), m_accounts.end(), [](const MinecraftAccountPtr& account) { return account->isActive(); });
}

void AccountList::noticeActivity()
{
    const bool active = isActive();
    if (active == m_wasActive)
        return;
    m_wasActive = active;
    emit activityChanged(active);
    // One that was asked for while somebody else's check ran waits for nobody any more.
    if (!active && !m_currentTask && !m_nextTimer->isActive() && !m_explicitRefreshes.isEmpty())
        m_nextTimer->start(0);
}
