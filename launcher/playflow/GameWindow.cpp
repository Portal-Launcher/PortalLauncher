// SPDX-License-Identifier: GPL-3.0-only
#include "GameWindow.h"

#include <QDir>

#include "portalaccount/PlaySession.h"
#include "worldspace/WorldFiles.h"

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <csignal>
#endif

namespace PlayFlow {

#ifdef Q_OS_WIN
namespace {

bool eachWindow(qint64 pid, bool close)
{
    if (pid <= 0)
        return false;
    struct Search {
        DWORD pid;
        bool close;
        bool found;
    } search{ static_cast<DWORD>(pid), close, false };
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto* of = reinterpret_cast<Search*>(data);
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner == of->pid && IsWindowVisible(window) && !GetWindow(window, GW_OWNER))
                of->found = !of->close || PostMessageW(window, WM_CLOSE, 0, 0) != 0 || of->found;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

}  // namespace

bool canAskToClose(qint64 pid)
{
    return eachWindow(pid, false);
}

bool askToClose(qint64 pid)
{
    return eachWindow(pid, true);
}
#else
bool canAskToClose(qint64 pid)
{
    return pid > 0;
}

bool askToClose(qint64 pid)
{
    // Minecraft saves the world on its way out of this one.
    return pid > 0 && ::kill(static_cast<pid_t>(pid), SIGTERM) == 0;
}
#endif

void LastServer::hear(const QString& line)
{
    using Says = PortalAccount::LogLine::Says;
    const PortalAccount::LogLine said = PortalAccount::readLogLine(line);
    switch (said.says) {
        case Says::Window:
        case Says::OwnWorld:
            m_address.clear();
            m_realms = false;
            break;
        case Says::Realms:
            m_address.clear();
            m_realms = said.what.isEmpty();
            break;
        case Says::Connecting: {
            QString host = said.what;
            while (host.endsWith(QLatin1Char('.')))
                host.chop(1);
            const bool through = host == QLatin1String("127.0.0.1");
            m_address = m_realms || through || host.isEmpty() ? QString() : host;
            // The usual port is left out: with it, the game does not look up where a server's name leads.
            if (!m_address.isEmpty() && said.port != 25565)
                m_address += QLatin1Char(':') + QString::number(said.port);
            m_realms = false;
            break;
        }
        default:
            break;
    }
}

QString openWorldIn(const QString& saves)
{
    const QDir dir(saves);
    for (const QString& folder : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
        if (WorldSpace::lockOf(dir.filePath(folder)) == WorldSpace::Lock::Held)
            return folder;
    }
    return {};
}

}  // namespace PlayFlow
