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

#include "LauncherPartLaunch.h"

#include <QRegularExpression>
#include <QStandardPaths>

#include "Application.h"
#include "FileSystem.h"
#include "Json.h"
#include "crashfix/ModHold.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/JvmFlags.h"
#include "sandbox/BoxSession.h"

#if defined(Q_OS_LINUX) && defined(ENABLE_GAMEMODE)
#include "gamemode_client.h"
#endif

LauncherPartLaunch::LauncherPartLaunch(LaunchTask* parent)
    : LaunchStep(parent)
    , m_process(parent->instance()->getJavaVersion().defaultsToUtf8() ? QStringConverter::Utf8 : QStringConverter::System)
{
    // Not for a test of the search for a broken mod: the search needs its window to say how the test went.
    if (parent->instance()->settings()->get("CloseAfterLaunch").toBool() && !ModHold::live(parent->instance()->instanceRoot())) {
        static const QRegularExpression s_settingUser(".*Setting user.+", QRegularExpression::CaseInsensitiveOption);
        std::shared_ptr<QMetaObject::Connection> connection{ new QMetaObject::Connection };
        *connection =
            connect(&m_process, &LoggedProcess::log, this, [this, connection](const QStringList& lines, [[maybe_unused]] MessageLevel level) {
                qDebug().noquote() << m_parent->censorPrivateInfo(lines.join(QLatin1Char('\n')));
                if (lines.filter(s_settingUser).length() != 0) {
                    APPLICATION->closeInterface();
                    disconnect(*connection);
                }
            });
    }

    connect(&m_process, &LoggedProcess::log, this, &LauncherPartLaunch::logLines);
    connect(&m_process, &LoggedProcess::stateChanged, this, &LauncherPartLaunch::on_state);

    // Portal Runtime reads the launch markers out of the game's output and says what it did in the console
    if (auto runtime = parent->instance()->runtimeLaunch()) {
        connect(&m_process, &LoggedProcess::log, runtime.get(), &RuntimeLaunch::onGameLog);
        connect(runtime.get(), &RuntimeLaunch::log, this, &LauncherPartLaunch::logLine);
    }
}

void LauncherPartLaunch::portalFinished()
{
    if (m_portalFinished)
        return;
    m_portalFinished = true;
    if (auto runtime = m_parent->instance()->runtimeLaunch()) {
        for (const auto& line : runtime->processEnded()) {
            qInfo().noquote() << line;
            emit logLine(line, MessageLevel::Launcher);
        }
    }
}

void LauncherPartLaunch::executeTask()
{
    QString jarPath = APPLICATION->getJarPath("NewLaunch.jar");
    if (jarPath.isEmpty()) {
        const char* reason = QT_TR_NOOP("Launcher library could not be found. Please check your installation.");
        emit logLine(tr(reason), MessageLevel::Fatal);
        emitFailed(tr(reason));
        return;
    }

    auto* instance = m_parent->instance();

    QString legacyJarPath;
    if (instance->getLauncher() == "legacy" || instance->shouldApplyOnlineFixes()) {
        legacyJarPath = APPLICATION->getJarPath("NewLaunchLegacy.jar");
        if (legacyJarPath.isEmpty()) {
            const char* reason = QT_TR_NOOP("Legacy launcher library could not be found. Please check your installation.");
            emit logLine(tr(reason), MessageLevel::Fatal);
            emitFailed(tr(reason));
            return;
        }
    }

    m_launchScript = instance->createLaunchScript(m_session, m_targetToJoin);
    bool heapLowered = false;
    QStringList args = instance->javaArguments(&heapLowered);
    if (heapLowered) {
        emit logLine(tr("This Java is 32-bit and cannot take as much memory as it was given, so the game gets %1 MB. A 64-bit Java can take all of it.")
                             .arg(Runtime::heapLimitMiB(args)) +
                         QLatin1Char('\n'),
                     MessageLevel::Warning);
    }
    const auto box = instance->boxSession();
    if (box)
        args = box->arguments() + args;
    QString allArgs = args.join(" ");
    emit logLine("Java arguments:\n  " + m_parent->censorPrivateInfo(allArgs) + "\n", MessageLevel::Launcher);

    auto javaPath = FS::ResolveExecutable(instance->settings()->get("JavaPath").toString());

    QProcessEnvironment environment = instance->createLaunchEnvironment();
    if (box) {
        QStringList own = instance->getVariables().keys();
        for (const QVariantMap given = Json::toMap(instance->settings()->get("Env").toString()); const QString& name : given.keys())
            own.append(name);
        environment = Sandbox::environmentFor(environment, own, box->box().home(), box->box().temp());
    }
    m_process.setProcessEnvironment(environment);

    // make detachable - this will keep the process running even if the object is destroyed
    m_process.setDetachable(true);

    auto classPath = box ? box->classPath(instance->getClassPath()) : instance->getClassPath();
    classPath.prepend(jarPath);

    if (!legacyJarPath.isEmpty()) {
        classPath.prepend(legacyJarPath);
    }

    auto natPath = instance->getNativePath();
#ifdef Q_OS_WIN
    natPath = FS::getPathNameInLocal8bit(natPath);
#endif
    args << "-Djava.library.path=" + natPath;

    args << "-cp";
#ifdef Q_OS_WIN
    QStringList processed;
    for (auto& item : classPath) {
        processed << FS::getPathNameInLocal8bit(item);
    }
    args << processed.join(';');
#else
    args << classPath.join(':');
#endif
    args << "org.prismlauncher.EntryPoint";

    qDebug().noquote() << m_parent->censorPrivateInfo(args.join(' '));

    QString wrapperCommandStr = instance->getWrapperCommand().trimmed();
    if (!wrapperCommandStr.isEmpty()) {
        auto wrapperArgs = m_parent->substituteVariables(wrapperCommandStr);
        auto wrapperCommand = wrapperArgs.takeFirst();
        auto realWrapperCommand = QStandardPaths::findExecutable(wrapperCommand);
        if (realWrapperCommand.isEmpty()) {
            const char* reason = QT_TR_NOOP("The wrapper command \"%1\" couldn't be found.");
            emit logLine(tr(reason).arg(wrapperCommand), MessageLevel::Fatal);
            emitFailed(tr(reason).arg(wrapperCommand));
            return;
        }
        emit logLine("Wrapper command is:\n" + wrapperCommandStr + "\n\n", MessageLevel::Launcher);
        args.prepend(javaPath);
#ifdef Q_OS_WIN
        if (box)
            args = Sandbox::wordsForWrapper(box->ticket(), args.takeFirst(), args);
#endif
        // A script that starts the game and waits for it: Stop is about the game, not the script alone.
        m_process.setKillsChildren();
        m_process.start(wrapperCommand, wrapperArgs + args);
    } else {
#ifdef Q_OS_WIN
        if (QString why; box && !m_process.setBox(box->ticket(), &why)) {
            // Never without it: that is for the player to say.
            const QString words = Sandbox::Outcome{ .trouble = Sandbox::Trouble::System, .where = {}, .detail = why }.words();
            emit logLine(words, MessageLevel::Fatal);
            m_failFix = QStringLiteral("sandbox");
            emitFailed(words);
            return;
        }
#endif
        m_process.start(javaPath, args);
    }

#if defined(Q_OS_LINUX) && defined(ENABLE_GAMEMODE)
    if (instance->settings()->get("EnableFeralGamemode").toBool() && APPLICATION->capabilities() & Application::SupportsGameMode) {
        auto pid = m_process.processId();
        if (pid != 0) {
            gamemode_request_start_for(static_cast<pid_t>(pid));
        }
    }
#endif
}

void LauncherPartLaunch::on_state(LoggedProcess::State state)
{
    switch (state) {
        case LoggedProcess::FailedToStart: {
            //: Error message displayed if instace can't start
            const char* reason = QT_TR_NOOP("Could not launch Minecraft: %1");
            emit logLine(tr(reason).arg(m_process.errorString()), MessageLevel::Fatal);
            emitFailed(tr(reason).arg(m_process.errorString()));
            return;
        }
        case LoggedProcess::Aborted:
        case LoggedProcess::Crashed: {
            portalFinished();
            m_parent->setPid(-1);
            m_parent->instance()->setLastExit(m_process.exitCode(), state == LoggedProcess::Aborted, state == LoggedProcess::Crashed);
            m_parent->instance()->setMinecraftRunning(false);
            // A game that was stopped on purpose says nothing about its files.
            if (state == LoggedProcess::Crashed) {
                m_parent->instance()->suspectFiles();
                bringBackWindow();
            }
            emitFailed(tr("Game crashed."));
            return;
        }
        case LoggedProcess::Finished: {
            portalFinished();
            auto* instance = m_parent->instance();
            bringBackWindow();

            m_parent->setPid(-1);
            // if the exit code wasn't 0, report this as a crash
            auto exitCode = m_process.exitCode();
            instance->setLastExit(exitCode, m_stopAsked, false);
            m_parent->instance()->setMinecraftRunning(false);
            if (!m_stopAsked && GameFiles::endedBadly(false, exitCode, m_sinceStart.isValid() ? m_sinceStart.elapsed() : -1))
                instance->suspectFiles();
            if (exitCode != 0) {
                emitFailed(tr("Game crashed."));
                return;
            }
            // FIXME: make this work again
            //  m_postlaunchprocess.processEnvironment().insert("INST_EXITCODE", QString(exitCode));
            //  run post-exit
            emitSucceeded();
            break;
        }
        case LoggedProcess::Running:
            emit logLine(QString("Minecraft process ID: %1\n\n").arg(m_process.processId()), MessageLevel::Launcher);
            m_parent->setPid(m_process.processId());
            if (const auto box = m_parent->instance()->boxSession())
                box->running(m_process.processId());
            m_sinceStart.start();
            // send the launch script to the launcher part
            m_process.write(m_launchScript.toUtf8());

            if (auto runtime = m_parent->instance()->runtimeLaunch()) {
                for (const auto& line : runtime->processStarted(m_process.processId())) {
                    qInfo().noquote() << line;
                    emit logLine(line, MessageLevel::Launcher);
                }
            }

            mayProceed = true;
            emit readyForLaunch();
            break;
        default:
            break;
    }
}

// "Close when the game starts" took the window away; the end of the game brings it back. Before the step ends,
// because the launcher leaves as soon as the last game is over and no window is open. Not for a game that was stopped:
// that was asked for from somewhere, and leaves things as they were.
void LauncherPartLaunch::bringBackWindow()
{
    if (!m_stopAsked && m_parent->instance()->settings()->get("CloseAfterLaunch").toBool())
        APPLICATION->showMainWindow();
}

void LauncherPartLaunch::setWorkingDirectory(const QString& wd)
{
    m_process.setWorkingDirectory(wd);
}

void LauncherPartLaunch::proceed()
{
    if (mayProceed) {
        m_parent->instance()->setMinecraftRunning(true);
        QString launchString("launch\n");
        m_process.write(launchString.toUtf8());
        mayProceed = false;
    }
}

bool LauncherPartLaunch::abort()
{
    m_stopAsked = true;
    if (mayProceed) {
        mayProceed = false;
        QString launchString("abort\n");
        m_process.write(launchString.toUtf8());
    } else {
        auto state = m_process.state();
        if (state == LoggedProcess::Running || state == LoggedProcess::Starting) {
            m_process.kill();
        }
    }
    return true;
}
