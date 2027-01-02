// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022,2023 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (c) 2023 flowln <flowlnlnln@gmail.com>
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

#include "LoggedProcess.h"
#include <QDebug>
#include <QStringDecoder>
#include "MessageLevel.h"

#ifdef Q_OS_UNIX
#include <signal.h>
#endif

#ifdef Q_OS_WIN
#include <windows.h>

#include <tlhelp32.h>
#endif

LoggedProcess::LoggedProcess(const QStringConverter::Encoding output_codec, QObject* parent)
    : QProcess(parent), m_err_decoder(output_codec), m_out_decoder(output_codec)
{
    // QProcess has a strange interface... let's map a lot of those into a few.
    connect(this, &QProcess::readyReadStandardOutput, this, &LoggedProcess::on_stdOut);
    connect(this, &QProcess::readyReadStandardError, this, &LoggedProcess::on_stdErr);
    connect(this, &QProcess::finished, this, &LoggedProcess::on_exit);
    connect(this, &QProcess::errorOccurred, this, &LoggedProcess::on_error);
    connect(this, &QProcess::stateChanged, this, &LoggedProcess::on_stateChange);
}

LoggedProcess::~LoggedProcess()
{
    if (m_is_detachable) {
        setProcessState(QProcess::NotRunning);
    }
#ifdef Q_OS_WIN
    // The job does not end what is in it: what still runs in it goes on without it.
    if (m_job)
        CloseHandle(m_job);
#endif
}

QStringList LoggedProcess::reprocess(const QByteArray& data, QStringDecoder& decoder)
{
    QString str = decoder(data);

    if (!m_leftover_line.isEmpty()) {
        str.prepend(m_leftover_line);
        m_leftover_line = "";
    }

    auto lines = str.remove(QChar::CarriageReturn).split(QChar::LineFeed);

    m_leftover_line = lines.takeLast();
    return lines;
}

void LoggedProcess::on_stdErr()
{
    auto lines = reprocess(readAllStandardError(), m_err_decoder);
    emit log(lines, MessageLevel::StdErr);
}

void LoggedProcess::on_stdOut()
{
    auto lines = reprocess(readAllStandardOutput(), m_out_decoder);
    emit log(lines, MessageLevel::StdOut);
}

void LoggedProcess::on_exit(int exit_code, QProcess::ExitStatus status)
{
    // save the exit code
    m_exit_code = exit_code;

    // based on state, send signals
    if (!m_is_aborting) {
        if (status == QProcess::NormalExit) {
            //: Message displayed on instance exit
            emit log({ tr("Process exited with code %1.").arg(exit_code) }, MessageLevel::Launcher);
            changeState(LoggedProcess::Finished);
        } else {
            //: Message displayed on instance crashed
            if (exit_code == -1)
                emit log({ tr("Process crashed.") }, MessageLevel::Launcher);
            else
                emit log({ tr("Process crashed with exitcode %1.").arg(exit_code) }, MessageLevel::Launcher);
            changeState(LoggedProcess::Crashed);
        }
    } else {
        //: Message displayed after the instance exits due to kill request
        emit log({ tr("Process was killed by user.") }, MessageLevel::Error);
        changeState(LoggedProcess::Aborted);
    }
}

void LoggedProcess::on_error(QProcess::ProcessError error)
{
    switch (error) {
        case QProcess::FailedToStart: {
            emit log({ tr("The process failed to start: %1").arg(errorString()) }, MessageLevel::Fatal);
            changeState(LoggedProcess::FailedToStart);
            break;
        }
        // we'll just ignore those... never needed them
        case QProcess::Crashed:
        case QProcess::ReadError:
        case QProcess::Timedout:
        case QProcess::UnknownError:
        case QProcess::WriteError:
            break;
    }
}

void LoggedProcess::setKillsChildren()
{
#ifdef Q_OS_UNIX
    // A session of its own is also a process group of its own, and a group can be ended as one.
    auto how = unixProcessParameters();
    how.flags |= QProcess::UnixProcessFlag::CreateNewSession;
    setUnixProcessParameters(how);
    m_kills_children = true;
#elif defined(Q_OS_WIN)
    // It waits until it is in its job (letRunInJob). Put there later, it could have started something outside of it.
    setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) { arguments->flags |= CREATE_SUSPENDED; });
    m_kills_children = true;
#endif
}

#ifdef Q_OS_WIN
bool LoggedProcess::setBox(const Sandbox::Ticket& ticket, QString* why)
{
    // One that may start others is ended with them.
    if (!Sandbox::putInBox(this, ticket, ticket.helpers, why))
        return false;
    m_kills_children = ticket.helpers;
    return true;
}

void LoggedProcess::letRunInJob()
{
    const auto pid = static_cast<DWORD>(processId());
    if (m_job)
        CloseHandle(m_job);
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        // A program that asks for it may still start another outside of the job. Without this Windows refuses to start that one.
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_BREAKAWAY_OK;
        if (!SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            qWarning() << "What process" << pid << "starts may not leave its job, error" << GetLastError();
        // What a program in a job starts is in that job too.
        const HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pid);
        if (!process || !AssignProcessToJobObject(m_job, process)) {
            qWarning() << "Stopping process" << pid << "will not stop what it starts, error" << GetLastError();
            CloseHandle(m_job);
            m_job = nullptr;
        }
        if (process)
            CloseHandle(process);
    }

    bool goes = false;
    const HANDLE threads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (threads != INVALID_HANDLE_VALUE) {
        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Thread32First(threads, &entry); more; more = Thread32Next(threads, &entry)) {
            if (entry.th32OwnerProcessID != pid)
                continue;
            if (const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, entry.th32ThreadID)) {
                if (ResumeThread(thread) != static_cast<DWORD>(-1))
                    goes = true;
                CloseHandle(thread);
            }
        }
        CloseHandle(threads);
    }
    if (!goes) {
        // It would wait for ever.
        qCritical() << "Process" << pid << "could not be let go, error" << GetLastError();
        QProcess::kill();
    }
}
#endif

void LoggedProcess::kill()
{
    m_is_aborting = true;
#ifdef Q_OS_UNIX
    if (m_kills_children && processId() > 0)
        ::killpg(static_cast<pid_t>(processId()), SIGKILL);
#elif defined(Q_OS_WIN)
    // The same exit code QProcess gives a process it kills.
    if (m_job)
        TerminateJobObject(m_job, 0xf291);
#endif
    QProcess::kill();
}

int LoggedProcess::exitCode() const
{
    return m_exit_code;
}

void LoggedProcess::changeState(LoggedProcess::State state)
{
    if (state == m_state)
        return;
    m_state = state;
    emit stateChanged(m_state);
}

LoggedProcess::State LoggedProcess::state() const
{
    return m_state;
}

void LoggedProcess::on_stateChange(QProcess::ProcessState state)
{
    switch (state) {
        case QProcess::NotRunning:
            break;  // let's not - there are too many that handle this already.
        case QProcess::Starting: {
            if (m_state != LoggedProcess::NotRunning) {
                qWarning() << "Wrong state change for process from state" << m_state << "to" << (int)LoggedProcess::Starting;
            }
            changeState(LoggedProcess::Starting);
            return;
        }
        case QProcess::Running: {
            if (m_state != LoggedProcess::Starting) {
                qWarning() << "Wrong state change for process from state" << m_state << "to" << (int)LoggedProcess::Running;
            }
#ifdef Q_OS_WIN
            if (m_kills_children)
                letRunInJob();
#endif
            changeState(LoggedProcess::Running);
            return;
        }
    }
}

void LoggedProcess::setDetachable(bool detachable)
{
    m_is_detachable = detachable;
}
