// SPDX-License-Identifier: GPL-3.0-only
#include "SetAside.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <memory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <psapi.h>
#endif

namespace PlayFlow {

#ifdef Q_OS_WIN
namespace {

using Process = std::unique_ptr<void, decltype(&CloseHandle)>;

Process openProcess(qint64 pid, DWORD rights)
{
    // 0 to 4 are the system's own.
    const bool fine = pid > 4 && static_cast<DWORD>(pid) != GetCurrentProcessId();
    return { fine ? OpenProcess(rights, FALSE, static_cast<DWORD>(pid)) : nullptr, &CloseHandle };
}

quint64 startedAt(HANDLE process)
{
    FILETIME made{}, gone{}, kernel{}, user{};
    if (!GetProcessTimes(process, &made, &gone, &kernel, &user))
        return 0;
    return (static_cast<quint64>(made.dwHighDateTime) << 32) | made.dwLowDateTime;
}

qint64 heldBy(HANDLE process)
{
    PROCESS_MEMORY_COUNTERS memory{};
    return GetProcessMemoryInfo(process, &memory, sizeof(memory)) ? static_cast<qint64>(memory.WorkingSetSize) : 0;
}

QList<HWND> windowsOf(qint64 pid)
{
    struct Search {
        DWORD pid;
        QList<HWND> found;
    } search{ static_cast<DWORD>(pid), {} };
    if (pid > 4) {
        EnumWindows(
            [](HWND window, LPARAM data) -> BOOL {
                auto* of = reinterpret_cast<Search*>(data);
                DWORD owner = 0;
                GetWindowThreadProcessId(window, &owner);
                if (owner == of->pid && IsWindowVisible(window) && !GetWindow(window, GW_OWNER))
                    of->found.append(window);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&search));
    }
    return search.found;
}

// The whole process at once. Windows has had both since XP and uses them itself, but never wrote them into its headers.
bool standStill(HANDLE process, bool still)
{
    using Call = LONG(NTAPI*)(HANDLE);
    static const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    static const auto suspend = ntdll ? reinterpret_cast<Call>(reinterpret_cast<void*>(GetProcAddress(ntdll, "NtSuspendProcess"))) : nullptr;
    static const auto resume = ntdll ? reinterpret_cast<Call>(reinterpret_cast<void*>(GetProcAddress(ntdll, "NtResumeProcess"))) : nullptr;
    if (!suspend || !resume)
        return false;
    return (still ? suspend : resume)(process) >= 0;
}

// Only asks: the call itself would wait for a game that is busy.
void showAll(const QList<HWND>& windows, int how)
{
    for (HWND window : windows)
        ShowWindowAsync(window, how);
}

}  // namespace

bool canSetAside(qint64 pid)
{
    return !windowsOf(pid).isEmpty();
}

bool pressEscape(qint64 pid, bool front)
{
    const QList<HWND> windows = windowsOf(pid);
    for (HWND window : windows) {
        if (front)
            PostMessageW(window, WM_SETFOCUS, 0, 0);
        constexpr LPARAM key = 1 | (0x01 << 16);
        PostMessageW(window, WM_KEYDOWN, VK_ESCAPE, key);
        PostMessageW(window, WM_KEYUP, VK_ESCAPE, key | (static_cast<LPARAM>(3) << 30));
    }
    return !windows.isEmpty();
}

void lookAway(qint64 pid)
{
    for (HWND window : windowsOf(pid)) {
        // Gone back to in the meantime: then it really is in front.
        if (GetForegroundWindow() != window)
            PostMessageW(window, WM_KILLFOCUS, 0, 0);
    }
}

qint64 writtenBy(qint64 pid)
{
    const Process process = openProcess(pid, PROCESS_QUERY_LIMITED_INFORMATION);
    IO_COUNTERS counted{};
    return process && GetProcessIoCounters(process.get(), &counted) ? static_cast<qint64>(counted.WriteTransferCount) : -1;
}

std::optional<AsideGame> setAside(qint64 pid)
{
    const Process process = openProcess(pid, PROCESS_SUSPEND_RESUME | PROCESS_QUERY_INFORMATION | PROCESS_SET_QUOTA | PROCESS_VM_READ);
    const QList<HWND> windows = windowsOf(pid);
    if (!process || windows.isEmpty())
        return std::nullopt;
    AsideGame game;
    game.pid = pid;
    game.started = startedAt(process.get());
    if (game.started == 0)
        return std::nullopt;
    for (HWND window : windows)
        game.windows.append(static_cast<quint64>(reinterpret_cast<quintptr>(window)));

    // Hidden while it can still do so by itself: a window of a program that stands still cannot be moved out of the way.
    showAll(windows, SW_HIDE);
    for (int i = 0; i < 40 && !windowsOf(pid).isEmpty(); i++)
        Sleep(25);
    if (!windowsOf(pid).isEmpty() || !standStill(process.get(), true)) {
        showAll(windows, SW_SHOWNA);
        return std::nullopt;
    }
    game.before = heldBy(process.get());
    EmptyWorkingSet(process.get());
    game.after = heldBy(process.get());
    return game;
}

bool wake(const AsideGame& game, bool show)
{
    const Process process = openProcess(game.pid, PROCESS_SUSPEND_RESUME | PROCESS_QUERY_INFORMATION);
    if (!process || game.started == 0 || startedAt(process.get()) != game.started)
        return false;
    const bool up = standStill(process.get(), false);
    if (up && show) {
        QList<HWND> windows;
        for (const quint64 one : game.windows) {
            HWND window = reinterpret_cast<HWND>(static_cast<quintptr>(one));
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner == static_cast<DWORD>(game.pid))
                windows.append(window);
        }
        showAll(windows, SW_SHOW);
        if (!windows.isEmpty())
            SetForegroundWindow(windows.constFirst());
    }
    return up;
}
#else
bool canSetAside(qint64)
{
    return false;
}

bool pressEscape(qint64, bool)
{
    return false;
}

void lookAway(qint64) {}

qint64 writtenBy(qint64)
{
    return -1;
}

std::optional<AsideGame> setAside(qint64)
{
    return std::nullopt;
}

bool wake(const AsideGame&, bool)
{
    return false;
}
#endif

bool saysItSaves(const QString& line)
{
    // Somebody can write the same into the chat.
    return line.trimmed().endsWith(QLatin1String("Saving and pausing game...")) && !line.contains(QLatin1String("[CHAT]"));
}

bool writeAside(const QString& path, const QList<AsideGame>& games)
{
    if (games.isEmpty())
        return !QFile::exists(path) || QFile::remove(path);
    QJsonArray all;
    for (const AsideGame& game : games) {
        QJsonArray windows;
        for (const quint64 window : game.windows)
            windows.append(QString::number(window));
        // As text: a number in there is only exact up to 53 bits.
        all.append(QJsonObject{ { QStringLiteral("pid"), game.pid }, { QStringLiteral("started"), QString::number(game.started) }, { QStringLiteral("windows"), windows } });
    }
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(all).toJson(QJsonDocument::Compact)) > 0 && file.commit();
}

QList<AsideGame> readAside(const QString& path)
{
    QList<AsideGame> out;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QJsonArray all = QJsonDocument::fromJson(file.readAll()).array();
    for (const auto& one : all) {
        const QJsonObject object = one.toObject();
        AsideGame game;
        game.pid = object.value(QStringLiteral("pid")).toInteger();
        game.started = object.value(QStringLiteral("started")).toString().toULongLong();
        const QJsonArray windows = object.value(QStringLiteral("windows")).toArray();
        for (const auto& window : windows)
            game.windows.append(window.toString().toULongLong());
        if (game.pid > 4 && game.started > 0)
            out.append(game);
    }
    return out;
}

int wakeLeftBehind(const QString& path)
{
    int woken = 0;
    const QList<AsideGame> games = readAside(path);
    for (const AsideGame& game : games)
        woken += wake(game) ? 1 : 0;
    QFile::remove(path);
    return woken;
}

}  // namespace PlayFlow
