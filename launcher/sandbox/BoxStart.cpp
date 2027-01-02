// SPDX-License-Identifier: GPL-3.0-only
#include "BoxStart.h"

#include <QCoreApplication>
#include <QDir>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "BoxRights.h"

#include <windows.h>

namespace Sandbox {

namespace {

const char* const kWord = "--in-the-box";
const char* const kWordHelpers = "--in-the-box-with-helpers";

// Everything CreateProcess is pointed at has to stay where it is until it returns.
struct Papers {
    QByteArray sid;
    QList<QByteArray> capabilities;
    std::vector<SID_AND_ATTRIBUTES> listed;
    SECURITY_CAPABILITIES security{};
    DWORD children = PROCESS_CREATION_CHILD_PROCESS_RESTRICTED;
    HANDLE handles[3]{};
    DWORD handleCount = 0;
    std::vector<BYTE> room;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    STARTUPINFOEXW start{};
    bool helpers = false;

    Papers() = default;
    Papers(const Papers&) = delete;
    Papers& operator=(const Papers&) = delete;
    ~Papers()
    {
        if (list)
            DeleteProcThreadAttributeList(list);
    }

    bool write(const Ticket& ticket)
    {
        helpers = ticket.helpers;
        sid = Rights::sidOfBox(ticket.box);
        capabilities = Rights::capabilities();
        if (sid.isEmpty())
            return false;
        for (QByteArray& one : capabilities)
            listed.push_back({ one.data(), SE_GROUP_ENABLED });
        security.AppContainerSid = sid.data();
        security.Capabilities = listed.data();
        security.CapabilityCount = static_cast<DWORD>(listed.size());

        const DWORD count = helpers ? 2 : 3;
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, count, 0, &size);
        room.resize(size);
        auto* made = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
        if (!InitializeProcThreadAttributeList(made, count, 0, &size))
            return false;
        list = made;
        if (!UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &security, sizeof(security), nullptr, nullptr))
            return false;
        return helpers || UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &children, sizeof(children), nullptr, nullptr);
    }

    // Everything the launcher has open and did not mark would go along otherwise.
    void onlyThese(const STARTUPINFOW& usual)
    {
        for (const HANDLE handle : { usual.hStdInput, usual.hStdOutput, usual.hStdError }) {
            const bool there = std::find(handles, handles + handleCount, handle) != handles + handleCount;
            DWORD flags = 0;
            if (handle && handle != INVALID_HANDLE_VALUE && !there && GetHandleInformation(handle, &flags) && (flags & HANDLE_FLAG_INHERIT) != 0)
                handles[handleCount++] = handle;
        }
        if (handleCount > 0)
            UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, handleCount * sizeof(HANDLE), nullptr, nullptr);
    }
};

}  // namespace

bool putInBox(QProcess* process, const Ticket& ticket, bool suspended, QString* why)
{
    auto papers = std::make_shared<Papers>();
    if (!papers->write(ticket)) {
        if (why)
            *why = qt_error_string();
        return false;
    }
    Rights::allowPointer();
    process->setCreateProcessArgumentsModifier([papers, suspended](QProcess::CreateProcessArguments* arguments) {
        papers->start.StartupInfo = *arguments->startupInfo;
        papers->start.StartupInfo.cb = sizeof(papers->start);
        papers->onlyThese(*arguments->startupInfo);
        papers->start.lpAttributeList = papers->list;
        arguments->startupInfo = &papers->start.StartupInfo;
        arguments->flags |= EXTENDED_STARTUPINFO_PRESENT;
        if (suspended)
            arguments->flags |= CREATE_SUSPENDED;
        // A hidden console is a program of its own, which one that may start none cannot have: java.exe would not even begin.
        if (!papers->helpers) {
            arguments->flags &= ~static_cast<DWORD>(CREATE_NO_WINDOW);
            arguments->flags |= DETACHED_PROCESS;
        }
    });
    return true;
}

QStringList wordsForWrapper(const Ticket& ticket, const QString& java, const QStringList& arguments)
{
    return QStringList{ QDir::toNativeSeparators(QCoreApplication::applicationFilePath()), QLatin1String(ticket.helpers ? kWordHelpers : kWord), ticket.box, java } + arguments;
}

int runForWrapper(int argc, char* argv[])
{
    if (argc < 4 || (qstrcmp(argv[1], kWord) != 0 && qstrcmp(argv[1], kWordHelpers) != 0))
        return -1;
    const QCoreApplication app(argc, argv);
    const QStringList words = QCoreApplication::arguments();
    Ticket ticket;
    ticket.helpers = words.at(1) == QLatin1String(kWordHelpers);
    ticket.box = words.at(2);
    QProcess game;
    game.setInputChannelMode(QProcess::ForwardedInputChannel);
    game.setProcessChannelMode(QProcess::ForwardedChannels);
    if (!ticket.box.startsWith(QLatin1String("PortalBox.")) || !putInBox(&game, ticket, false))
        return 1;
    game.start(words.at(3), words.mid(4));
    if (!game.waitForStarted(-1))
        return 1;
    game.waitForFinished(-1);
    return game.exitStatus() == QProcess::NormalExit ? game.exitCode() : 1;
}

}  // namespace Sandbox
