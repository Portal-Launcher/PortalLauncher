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

#pragma once

#include "MinecraftAccount.h"
#include "minecraft/auth/AuthFlow.h"

#include <QAbstractListModel>
#include <QObject>
#include <QSet>
#include <QSharedPointer>
#include <QTimer>
#include <QVariant>

#include "KeptFile.h"

/*!
 * List of available Mojang accounts.
 * This should be loaded in the background by Prism Launcher on startup.
 */
class SealedStore;

class AccountList : public QAbstractListModel {
    Q_OBJECT
   public:
    enum ModelRoles { PointerRole = 0x34B1CB48 };

    enum VListColumns {
        // TODO: Add icon column.
        ProfileNameColumn = 0,
        TypeColumn,
        StatusColumn,

        NUM_COLUMNS
    };

    explicit AccountList(QObject* parent = 0);
    virtual ~AccountList() noexcept;

    const MinecraftAccountPtr at(int i) const;
    int count() const;

    //////// List Model Functions ////////
    QVariant data(const QModelIndex& index, int role) const override;
    virtual QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    virtual int rowCount(const QModelIndex& parent) const override;
    virtual int columnCount(const QModelIndex& parent) const override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;
    virtual bool setData(const QModelIndex& index, const QVariant& value, int role) override;

    void addAccount(MinecraftAccountPtr account);
    void removeAccount(QModelIndex index);
    //! Whether the file said who is on the list. False while it cannot be read, and when it was damaged or not there.
    bool wasRead() const { return m_wasRead; }
    void moveAccount(QModelIndex index, int delta);
    int findAccountByProfileId(const QString& profileId) const;
    MinecraftAccountPtr getAccountByProfileName(const QString& profileName) const;

    // requesting a refresh pushes it to the front of the queue
    void requestRefresh(QString accountId);
    // queuing a refresh will let it go to the back of the queue (unless it's somewhere inside the queue already)
    void queueRefresh(QString accountId);

    /*!
     * Sets the path to load/save the list file from/to.
     * If autosave is true, this list will automatically save to the given path whenever it changes.
     * THIS FUNCTION DOES NOT LOAD THE LIST. If you set autosave, be sure to call loadList() immediately
     * after calling this function to ensure an autosaved change doesn't overwrite the list you intended
     * to load.
     */
    void setListFilePath(QString path, bool autosave = false);

    /*!
     * Keeps the sign-ins sealed in `store` instead of in the list file. Set before loadList().
     * A sign-in that is in the list file already stays there until settleSealed(), and one that cannot be
     * sealed stays there for good. To the rest of the program an account is the same either way.
     */
    void setSealed(SealedStore* store) { m_sealed = store; }
    /*!
     * Portal has opened, so nobody goes back to the version before because of this one: what is still in the list
     * file moves over. Sign-ins that could not be opened are tried once more.
     */
    void settleSealed();
    //! Whether the list file is without any sign-in.
    bool signInsSealed() const { return m_sealed && !m_plainSignIns; }

    bool loadList();
    bool loadV3(QJsonObject& root);
    bool saveList();

    MinecraftAccountPtr defaultAccount() const;
    void setDefaultAccount(MinecraftAccountPtr profileId);
    bool anyAccountIsValid();

    bool isActive() const;

   private:
    // Asked of the accounts in the list, not counted: one that leaves the list while it is being checked takes its
    // activity with it.
    void noticeActivity();
    bool m_wasActive = false;

   signals:
    void listChanged();
    void listActivityChanged();
    void defaultAccountChanged();
    void activityChanged(bool active);
    //! This account is about to be taken off the list. Its id is still in use at that moment.
    void accountLeaving(const QString& profileId);
    //! The list file opened after all, by itself: its accounts can be refreshed, as they are after a start.
    void listReadLate();
    //! signInsSealed() says something else now.
    void signInsSealedChanged();

   public slots:
    /**
     * This is called when one of the accounts changes and the list needs to be updated
     */
    void accountChanged();

    /**
     * This is called when a (refresh/login) task involving the account starts or ends
     */
    void accountActivityChanged(bool active);

    /**
     * This is initially to run background account refresh tasks, or on a hourly timer
     */
    void fillQueue();

   private slots:
    void tryNext();

    void authSucceeded();
    void authFailed(QString reason);

   protected:
    QList<QString> m_refreshQueue;
    QSet<QString> m_explicitRefreshes;
    QTimer* m_refreshTimer;
    QTimer* m_nextTimer;
    shared_qobject_ptr<AuthFlow> m_currentTask;
    // Whose check that is. The check writes into the account, so the account stays for as long as it runs, also when
    // it was signed out or replaced meanwhile.
    MinecraftAccountPtr m_currentAccount;

    /*!
     * Called whenever the list changes.
     * This emits the listChanged() signal and autosaves the list (if autosave is enabled).
     */
    void onListChanged();

    /*!
     * Called whenever the active account changes.
     * Emits the defaultAccountChanged() signal and autosaves the list if enabled.
     */
    void onDefaultAccountChanged();

    QList<MinecraftAccountPtr> m_accounts;

    MinecraftAccountPtr m_defaultAccount;

    //! Path to the account list file. Empty string if there isn't one.
    QString m_listFilePath;

    /*!
     * If true, the account list will automatically save to the account list path when it changes.
     * Ignored if m_listFilePath is blank.
     */
    bool m_autosave = false;

   private:
    //! Puts the sign-in that counts into `account`, from its own fields or from the sealed ones. Returns the sealed
    //! bytes when they could not be opened and nothing else is there.
    QByteArray openSignIn(QJsonObject& account);
    //! An account without a sign-in says so from the start, instead of asking Microsoft first.
    static void needsSignIn(AccountData* data);
    void setPlainSignIns(bool plain);
    //! Adds the accounts in `data` to the ones that are here already. False when it is not an account list.
    bool takeIn(const QByteArray& data);
    //! Reads the list if that did not work before, and says so. False while it still does not: then nothing may be
    //! written either.
    bool readLate();
    void retryLater();

    SealedStore* m_sealed = nullptr;
    bool m_settled = false;
    //! Something was read from the other place than the one it is kept in from now on.
    bool m_toMove = false;
    bool m_plainSignIns = false;
    //! Entries whose accounts are gone. They go once the list is saved without them.
    QSet<QString> m_gone;
    //! Accounts taken off while the list could not be read: it still has them, and they do not come back with it.
    QSet<QString> m_removed;
    //! Takes these accounts out of the copies of the list that were set aside.
    void cleanCopies(const QSet<QString>& accounts) const;

    //! The list was read from its file, so who is not on it has no account here.
    bool m_wasRead = false;
    KeptFile m_file;
    //! Reads a list that could not be read and saves one that could not be saved.
    QTimer m_retry;
    int m_tries = 0;
    bool m_unsaved = false;
};
