// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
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

#include "LaunchController.h"
#include "Application.h"
#include "launch/steps/PrintServers.h"
#include "minecraft/InstanceReady.h"
#include "minecraft/auth/AccountData.h"
#include "minecraft/auth/AccountList.h"

#include "net/NetUtils.h"
#include "net/Online.h"
#include "ui/InstanceWindow.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/MSALoginDialog.h"
#include "ui/dialogs/ProfileSelectDialog.h"
#include "ui/dialogs/ProfileSetupDialog.h"
#include "ui/dialogs/ProgressDialog.h"

#include <QCheckBox>
#include <QInputDialog>
#include <QList>
#include <QPointer>
#include <QPushButton>
#include <utility>

#include "BuildConfig.h"
#include "JavaCommon.h"
#include "launch/steps/TextPrint.h"
#include "tasks/Task.h"
#include "ui/dialogs/ChooseOfflineNameDialog.h"

LaunchController::LaunchController() = default;

void LaunchController::executeTask()
{
    // Stopped while it was still waiting for its turn.
    if (m_quiet && m_abortAsked) {
        emitAborted();
        return;
    }
    if (!m_instance) {
        emitFailed(tr("No instance specified!"));
        return;
    }

    m_stoppedAt = QStringLiteral("java");
    if (m_quiet) {
        const QString problem = JavaCommon::jvmArgsProblem(m_instance->settings()->get("JvmArgs").toString());
        if (!problem.isEmpty()) {
            emitFailed(problem);
            return;
        }
    } else if (!JavaCommon::checkJVMArgs(m_instance->settings()->get("JvmArgs").toString(), m_parentWidget)) {
        emitFailed(tr("Invalid Java arguments specified. Please fix this first."));
        return;
    }

    login();
}

void LaunchController::decideAccount()
{
    if (m_accountToUse) {
        return;
    }

    // Select the account to use. If the instance has a specific account set, that will be used. Otherwise, the default account will be used
    auto* accounts = APPLICATION->accounts();
    const bool ownAccount = m_instance->settings()->get("UseAccountForInstance").toBool();
    const QString instanceAccountId = ownAccount ? m_instance->settings()->get("InstanceAccountId").toString() : QString();
    const auto instanceAccountIndex = accounts->findAccountByProfileId(instanceAccountId);
    if (instanceAccountIndex == -1 || instanceAccountId.isEmpty()) {
        m_accountToUse = accounts->defaultAccount();
    } else {
        m_accountToUse = accounts->at(instanceAccountIndex);
    }

    // The window picked the account, or there is none to pick; it never asks here.
    if (m_quiet)
        return;

    if (!accounts->anyAccountIsValid()) {
        // Tell the user they need to log in at least one account in order to play.
        auto reply = CustomMessageBox::selectable(m_parentWidget, tr("No Accounts"),
                                                  tr("In order to play Minecraft, you must have at least one Microsoft "
                                                     "account which owns Minecraft logged in. "
                                                     "Would you like to open the account manager to add an account now?"),
                                                  QMessageBox::Information, QMessageBox::Yes | QMessageBox::No)
                         ->exec();

        if (reply == QMessageBox::Yes) {
            // Open the account manager.
            APPLICATION->ShowGlobalSettings(m_parentWidget, "accounts");
        } else if (reply == QMessageBox::No) {
            // Do not open "profile select" dialog.
            return;
        }
    }

    if (!m_accountToUse && accounts->anyAccountIsValid()) {
        // If no default account is set, ask the user which one to use.
        ProfileSelectDialog selectDialog(tr("Which account would you like to use?"), ProfileSelectDialog::GlobalDefaultCheckbox,
                                         m_parentWidget);

        selectDialog.exec();

        // Launch the instance with the selected account.
        m_accountToUse = selectDialog.selectedAccount();

        // If the user said to use the account as default, do that.
        if (selectDialog.useAsGlobalDefault() && m_accountToUse) {
            accounts->setDefaultAccount(m_accountToUse);
        }
    }
}

LaunchDecision LaunchController::decideLaunchMode()
{
    if (!m_accountToUse || m_wantedLaunchMode == LaunchMode::Demo) {
        m_actualLaunchMode = LaunchMode::Demo;
        return LaunchDecision::Continue;
    }
    if (m_quiet)
        return decideQuietly();

    const auto* accounts = APPLICATION->accounts();
    MinecraftAccountPtr accountToCheck = nullptr;
    // Without the game as far as is known, which Minecraft may not have said itself.
    bool unsure = false;

    if (m_accountToUse->accountType() != AccountType::Offline) {
        unsure = !m_accountToUse->ownsMinecraft() && m_accountToUse->shouldRefresh();
        accountToCheck = m_accountToUse->ownsMinecraft() || unsure ? m_accountToUse : nullptr;
    } else if (const auto defaultAccount = accounts->defaultAccount(); defaultAccount && defaultAccount->ownsMinecraft()) {
        accountToCheck = defaultAccount;
    } else {
        for (int i = 0; i < accounts->count(); i++) {
            if (const auto account = accounts->at(i); account->ownsMinecraft()) {
                accountToCheck = account;
                break;
            }
        }
    }

    if (!accountToCheck) {
        m_actualLaunchMode = LaunchMode::Demo;
        return LaunchDecision::Continue;
    }

    auto state = accountToCheck->accountState();
    const bool needsRefresh =
        m_wantedLaunchMode == LaunchMode::Normal && (state == AccountState::Offline || accountToCheck->shouldRefresh());
    if (state == AccountState::Unchecked || state == AccountState::Errored || needsRefresh) {
        accountToCheck->refresh();
        state = AccountState::Working;
    }

    if (state == AccountState::Working) {
        // refresh is in progress, we need to wait for it to finish to proceed.
        ProgressDialog progDialog(m_parentWidget);
        progDialog.showSkipButton();

        // TODO: this relies on tasks' synchronous signal dispatching nature
        // TODO: meaning currentTask can't complete and become null while this code is running
        // TODO: this code will produce a race condition when tasks become fully async
        auto task = accountToCheck->currentTask();
        progDialog.execWithTask(task.get());

        if (task->getState() == State::AbortedByUser) {
            return LaunchDecision::Abort;
        }

        state = accountToCheck->accountState();
    }

    if (unsure && !accountToCheck->ownsMinecraft()) {
        m_actualLaunchMode = LaunchMode::Demo;
        return LaunchDecision::Continue;
    }

    QString reauthReason;
    switch (state) {
        case AccountState::Errored:
            reauthReason = tr("The sign-in for %1 could not be checked.").arg(accountToCheck->profileName());
            break;
        case AccountState::Expired:
            reauthReason = tr("The sign-in for %1 has run out.").arg(accountToCheck->profileName());
            break;
        case AccountState::Disabled:
            reauthReason = tr("The sign-in for %1 was made for another launcher.").arg(accountToCheck->profileName());
            break;
        case AccountState::Gone:
            reauthReason = tr("Microsoft does not know %1 any more.").arg(accountToCheck->profileName());
            break;
        default:
            m_actualLaunchMode =
                state == AccountState::Online && m_wantedLaunchMode == LaunchMode::Normal ? LaunchMode::Normal : LaunchMode::Offline;
            return LaunchDecision::Continue;  // All good to go
    }

    if (reauthenticateAccount(accountToCheck, reauthReason)) {
        return LaunchDecision::Undecided;
    }

    return LaunchDecision::Abort;
}

// The same choice as below, made without asking anybody and without signing in here: the new
// window has checked the account with Microsoft already, so what it finds now is the answer.
LaunchDecision LaunchController::decideQuietly()
{
    if (m_accountToUse->accountType() == AccountType::Offline) {
        m_actualLaunchMode = LaunchMode::Offline;
        return LaunchDecision::Continue;
    }
    if (!m_accountToUse->ownsMinecraft()) {
        m_quietReason = tr("%1 does not own Minecraft.").arg(m_accountToUse->profileName());
        return LaunchDecision::Abort;
    }
    const auto state = m_accountToUse->accountState();
    // Offline play needs no sign-in, whatever state it is in. Neither does a start nobody could sign in for.
    if (m_wantedLaunchMode == LaunchMode::Offline || Net::Online::silent()) {
        m_actualLaunchMode = LaunchMode::Offline;
        return LaunchDecision::Continue;
    }
    switch (state) {
        case AccountState::Online:
            m_actualLaunchMode = LaunchMode::Normal;
            return LaunchDecision::Continue;
        case AccountState::Offline:
        case AccountState::Errored:
            // Microsoft could not be reached, or said nothing that makes sense: the game starts offline. The account has
            // it, and it will be looked at again with the next start.
            m_actualLaunchMode = LaunchMode::Offline;
            return LaunchDecision::Continue;
        case AccountState::Expired:
            m_quietReason = tr("The sign-in for %1 has run out. Sign in again to play.").arg(m_accountToUse->profileName());
            return LaunchDecision::Abort;
        case AccountState::Disabled:
            m_quietReason = tr("The sign-in for %1 was made for another launcher. Sign in again to play.").arg(m_accountToUse->profileName());
            return LaunchDecision::Abort;
        case AccountState::Gone:
            m_quietReason = tr("'%1' no longer exists on the servers; sign in with another account").arg(m_accountToUse->profileName());
            return LaunchDecision::Abort;
        default:
            m_quietReason = tr("The sign-in for '%1' could not be checked. Press Play to try again.").arg(m_accountToUse->profileName());
            return LaunchDecision::Abort;
    }
}

bool LaunchController::askPlayDemo() const
{
    QMessageBox box(m_parentWidget);
    box.setWindowTitle(tr("Play demo?"));
    QString text = m_accountToUse
                       ? tr("This account does not own Minecraft.\nYou need to purchase the game first to play the full version.")
                       : tr("No account was selected for launch.");
    text += tr("\n\nDo you want to play the demo?");
    box.setText(text);
    box.setIcon(QMessageBox::Warning);
    const auto* demoButton = box.addButton(tr("Play Demo"), QMessageBox::ButtonRole::YesRole);
    auto* cancelButton = box.addButton(tr("Cancel"), QMessageBox::ButtonRole::NoRole);
    box.setDefaultButton(cancelButton);

    box.exec();
    return box.clickedButton() == demoButton;
}

QString LaunchController::askOfflineName(const QString& playerName, bool* ok)
{
    if (ok != nullptr) {
        *ok = false;
    }

    if (m_quiet) {
        // No question: the name asked for, or the account's own. The last one typed in the classic window's
        // question may belong to another account, so it only stands in when there is no other.
        const QString last = APPLICATION->settings()->get("LastOfflinePlayerName").toString();
        if (ok != nullptr)
            *ok = true;
        return !m_offlineName.isEmpty() ? m_offlineName : !playerName.isEmpty() ? playerName : last;
    }

    QString title, message;
    title = tr("Player name");
    switch (m_actualLaunchMode) {
        case LaunchMode::Normal:
            Q_ASSERT(false);
            return "";
        case LaunchMode::Demo:
            message = tr("Choose your demo mode player name");
            break;
        case LaunchMode::Offline:
            if (m_wantedLaunchMode == LaunchMode::Normal) {
                auto netErr = m_accountToUse->accountData()->networkError;
                if (Net::isServerError(netErr)) {
                    title = tr("Auth servers offline");
                    message = tr("The Minecraft authentication servers are currently unavailable, launching in offline mode.\n\n");
                } else {
                    title = tr("No internet connection");
                    message = tr("You are not connected to the Internet, launching in offline mode.\n\n");
                }
            }
            message += tr("Choose your offline mode player name");
            break;
    }

    const QString lastOfflinePlayerName = APPLICATION->settings()->get("LastOfflinePlayerName").toString();
    QString usedname = lastOfflinePlayerName.isEmpty() ? playerName : lastOfflinePlayerName;

    ChooseOfflineNameDialog dialog(message, m_parentWidget);
    dialog.setWindowTitle(title);
    dialog.setUsername(usedname);
    if (dialog.exec() != QDialog::Accepted) {
        return {};
    }

    usedname = dialog.getUsername();
    APPLICATION->settings()->set("LastOfflinePlayerName", usedname);

    if (ok != nullptr) {
        *ok = true;
    }
    return usedname;
}

QString LaunchController::stoppedAt() const
{
    if (wasSuccessful())
        return {};
    return m_abortAsked || getState() == State::AbortedByUser ? QStringLiteral("cancelled") : m_stoppedAt;
}

void LaunchController::login()
{
    m_stoppedAt = QStringLiteral("account");
    decideAccount();

    LaunchDecision decision = decideLaunchMode();
    while (decision == LaunchDecision::Undecided) {
        decision = decideLaunchMode();
    }
    if (decision == LaunchDecision::Abort) {
        if (m_quiet && !m_quietReason.isEmpty())
            emitFailed(m_quietReason);
        else
            emitAborted();
        return;
    }

    if (m_actualLaunchMode == LaunchMode::Demo) {
        if (m_quiet && m_wantedLaunchMode != LaunchMode::Demo) {
            emitFailed(m_accountToUse ? tr("This account does not own Minecraft.") : tr("No account to play with. Sign in first."));
            return;
        }
        if (m_wantedLaunchMode == LaunchMode::Demo || askPlayDemo()) {
            bool ok = false;
            auto name = askOfflineName("Player", &ok);
            if (ok) {
                m_session = std::make_shared<AuthSession>();
                m_session->MakeDemo(name, MinecraftAccount::uuidFromUsername(name).toString(QUuid::Id128));
                launchInstance();
                return;
            }
        }

        emitFailed(tr("No account selected for launch"));
        return;
    }

    m_session = std::make_shared<AuthSession>();
    m_session->launchMode = m_actualLaunchMode;
    m_accountToUse->fillSession(m_session);

    if (m_accountToUse->accountType() != AccountType::Offline) {
        if (m_actualLaunchMode == LaunchMode::Normal && !m_accountToUse->hasProfile()) {
            // Now handle setting up a profile name here...
            if (m_quiet) {
                emitFailed(tr("This Microsoft account has no Minecraft profile yet. Make one at minecraft.net, then press Play again."));
                return;
            }
            if (ProfileSetupDialog dialog(m_accountToUse, m_parentWidget); dialog.exec() != QDialog::Accepted) {
                emitAborted();
                return;
            }
        }

        if (m_actualLaunchMode == LaunchMode::Offline && m_accountToUse->accountType() != AccountType::Offline) {
            bool ok = false;
            QString name = m_offlineName;
            if (name.isEmpty()) {
                name = askOfflineName(m_session->player_name, &ok);
                if (!ok) {
                    emitAborted();
                    return;
                }
            }
            m_session->MakeOffline(name);
        }
    }

    launchInstance();
}

bool LaunchController::reauthenticateAccount(const MinecraftAccountPtr& account, const QString& reason)
{
    QMessageBox box(QMessageBox::Warning, tr("Sign in again"), tr("%1 Sign in again to play.").arg(reason), QMessageBox::Cancel, m_parentWidget);
    auto* signIn = box.addButton(tr("Sign in again"), QMessageBox::AcceptRole);
    box.setDefaultButton(signIn);
    box.exec();
    if (box.clickedButton() == signIn) {
        auto* accounts = APPLICATION->accounts();
        const bool isDefault = accounts->defaultAccount() == account;
        if (account->accountType() == AccountType::MSA) {
            auto newAccount = MSALoginDialog::newAccount(m_parentWidget);

            if (newAccount != nullptr) {
                // The same person again takes the old one's place by itself; nobody has signed out then.
                if (newAccount->profileId() != account->profileId())
                    accounts->removeAccount(accounts->index(accounts->findAccountByProfileId(account->profileId())));
                accounts->addAccount(newAccount);

                if (isDefault) {
                    accounts->setDefaultAccount(newAccount);
                }

                if (m_accountToUse == account) {
                    m_accountToUse = nullptr;
                    decideAccount();
                }
                return true;
            }
        }
    }

    return false;
}

void LaunchController::launchInstance()
{
    Q_ASSERT(m_instance != nullptr);
    Q_ASSERT(m_session.get() != nullptr);
    m_stoppedAt = QStringLiteral("other");

    if (!m_instance->reloadSettings()) {
        if (!m_quiet)
            QMessageBox::critical(m_parentWidget, tr("Error!"), tr("Couldn't load the instance profile."));
        emitFailed(tr("Couldn't load the instance profile."));
        return;
    }

    // An update can have started while the account was being checked.
    if (const QString why = InstanceReady::whole(m_instance); !why.isEmpty()) {
        if (!m_quiet)
            QMessageBox::critical(m_parentWidget, tr("Error!"), why);
        emitFailed(why);
        return;
    }

    m_launcher = m_instance->createLaunchTask(m_session, m_targetToJoin);
    if (!m_launcher) {
        emitFailed(tr("Couldn't instantiate a launcher."));
        return;
    }

    m_launcher->setQuiet(m_quiet);
    const auto* console = qobject_cast<InstanceWindow*>(m_parentWidget);
    // The new window has the log on the instance's own page; the classic console is not opened from it.
    const auto showConsole = m_instance->settings()->get("ShowConsole").toBool() && !m_quiet;
    if (!console && showConsole) {
        APPLICATION->showInstanceWindow(m_instance);
    }
    connect(m_launcher, &LaunchTask::readyForLaunch, this, &LaunchController::readyForLaunch);
    connect(m_launcher, &LaunchTask::succeeded, this, &LaunchController::onSucceeded);
    connect(m_launcher, &LaunchTask::failed, this, &LaunchController::onFailed);
    connect(m_launcher, &LaunchTask::requestProgress, this, &LaunchController::onProgressRequested);
    // A launch task stopped before its first step says so with aborted, and nothing else.
    connect(m_launcher, &Task::aborted, this, [this] {
        if (isRunning())
            emitAborted();
    });

    // Prepend Online and Auth Status
    QString online_mode;
    if (m_actualLaunchMode == LaunchMode::Normal) {
        online_mode = "online";

        // Prepend Server Status
        const QStringList servers = { "login.microsoftonline.com", "session.minecraft.net", "textures.minecraft.net", "api.mojang.com" };

        m_launcher->prependStep(makeShared<PrintServers>(m_launcher, servers));
    } else {
        online_mode = m_actualLaunchMode == LaunchMode::Demo ? "demo" : "offline";
    }

    m_launcher->prependStep(makeShared<TextPrint>(m_launcher, "Launched instance in " + online_mode + " mode\n", MessageLevel::Launcher));

    // Prepend Version
    {
        auto versionString = QString("%1 version: %2 (%3)")
                                 .arg(BuildConfig.LAUNCHER_DISPLAYNAME, BuildConfig.printableVersionString(), BuildConfig.BUILD_PLATFORM);
        m_launcher->prependStep(makeShared<TextPrint>(m_launcher, versionString + "\n", MessageLevel::Launcher));
    }
    m_launcher->start();
}

void LaunchController::readyForLaunch()
{
    if (!m_profiler) {
        m_launcher->proceed();
        return;
    }

    QString error;
    if (!m_profiler->check(&error)) {
        m_launcher->abort();
        if (m_quiet) {
            emitFailed(tr("Profiler check for %1 failed: %2").arg(m_profiler->name(), error));
            return;
        }
        // Failing clears this start away, so what the box needs is taken along first.
        const QString problem = tr("Profiler check for %1 failed: %2").arg(m_profiler->name(), error);
        const QPointer<QWidget> parent = m_parentWidget;
        emitFailed(tr("Profiler startup failed!"));
        QMessageBox::critical(parent, tr("Error!"), problem);
        return;
    }
    BaseProfiler* profilerInstance = m_profiler->createProfiler(m_launcher->instance(), this);
    if (m_quiet) {
        // No pause to set the profiler up: what it says goes to the log, and the game starts.
        connect(profilerInstance, &BaseProfiler::readyToLaunch, this, [this](const QString& message) {
            qInfo() << "Profiler ready:" << message;
            m_launcher->proceed();
        });
        connect(profilerInstance, &BaseProfiler::abortLaunch, this, [this](const QString& message) {
            m_launcher->abort();
            if (isRunning())
                emitFailed(tr("Couldn't start the profiler: %1").arg(message));
        });
        profilerInstance->beginProfiling(m_launcher);
        return;
    }

    connect(profilerInstance, &BaseProfiler::readyToLaunch, this, [this](const QString& message) {
        QMessageBox msg(m_parentWidget);
        msg.setText(tr("The game launch is delayed until you press the "
                       "button. This is the right time to setup the profiler, as the "
                       "profiler server is running now.\n\n%1")
                        .arg(message));
        msg.setWindowTitle(tr("Waiting."));
        msg.setIcon(QMessageBox::Information);
        msg.setCheckBox(new QCheckBox(tr("Disable profiler on next launch"), &msg));
        msg.addButton(tr("&Launch"), QMessageBox::AcceptRole);
        msg.exec();

        if (msg.checkBox()->isChecked()) {
            m_launcher->instance()->settings()->set("Profiler", "");
        }

        m_launcher->proceed();
    });
    connect(profilerInstance, &BaseProfiler::abortLaunch, this, [this](const QString& message) {
        QMessageBox msg;
        msg.setText(tr("Couldn't start the profiler: %1").arg(message));
        msg.setWindowTitle(tr("Error"));
        msg.setIcon(QMessageBox::Critical);
        msg.addButton(QMessageBox::Ok);
        msg.setModal(true);
        msg.exec();
        m_launcher->abort();
        emitFailed(tr("Profiler startup failed!"));
    });
    profilerInstance->beginProfiling(m_launcher);
}

void LaunchController::onSucceeded()
{
    emitSucceeded();
}

void LaunchController::onFailed(QString reason)
{
    if (!isRunning())
        return;
    if (m_launcher && !m_launcher->stoppedAt().isEmpty())
        m_stoppedAt = m_launcher->stoppedAt();
    if (m_launcher)
        m_failFix = m_launcher->failFix();
    if (m_quiet) {
        // A stop that was asked for ends the steps as a failure; it is a stop.
        if (m_abortAsked)
            emitAborted();
        else
            emitFailed(std::move(reason));
        return;
    }
    if (m_instance->settings()->get("ShowConsoleOnError").toBool()) {
        APPLICATION->showInstanceWindow(m_instance, "console");
    }
    emitFailed(std::move(reason));
}

void LaunchController::onProgressRequested(Task* task) const
{
    // The new window follows the step's own progress on Play.
    if (m_quiet) {
        m_launcher->proceed();
        return;
    }
    ProgressDialog progDialog(m_parentWidget);
    progDialog.showSkipButton();
    m_launcher->proceed();
    progDialog.execWithTask(task);
}

bool LaunchController::abort()
{
    if (m_quiet) {
        m_abortAsked = true;
        // Not started yet: it ends as soon as its turn comes.
        if (!m_launcher)
            return true;
        if (m_launcher->abort())
            return true;
        // The step under way cannot be cut off; the start ends when it is done.
        m_launcher->stopAtNextStep();
        return true;
    }
    if (!m_launcher) {
        return true;
    }
    if (!m_launcher->canAbort()) {
        return false;
    }
    auto response = CustomMessageBox::selectable(m_parentWidget, tr("Kill Minecraft?"),
                                                 tr("This can cause the instance to get corrupted and should only be used if Minecraft "
                                                    "is frozen for some reason"),
                                                 QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
                        ->exec();
    if (response == QMessageBox::Yes) {
        return m_launcher->abort();
    }
    return false;
}
