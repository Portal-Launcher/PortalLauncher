// SPDX-License-Identifier: GPL-3.0-only
#include "CliOutput.h"

#include <QByteArray>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#include <cstdio>
#endif

namespace Cli::Output {

#ifdef Q_OS_WIN

namespace {

enum class Kind { Nothing, Console, File };

Kind kindOf(HANDLE handle)
{
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE)
        return Kind::Nothing;
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode))
        return Kind::Console;
    const DWORD type = GetFileType(handle);
    // A character device that is no console is where the output was sent on purpose, NUL for one.
    return type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE || type == FILE_TYPE_CHAR ? Kind::File : Kind::Nothing;
}

bool toConsole(HANDLE console, const QString& text)
{
    // The prompt of cmd is back on the line already, since it does not wait for a program with windows.
    static bool first = true;
    QString all = text;
    if (first) {
        first = false;
        all.prepend(QLatin1Char('\n'));
    }
    const wchar_t* at = reinterpret_cast<const wchar_t*>(all.utf16());
    DWORD left = static_cast<DWORD>(all.size());
    while (left > 0) {
        DWORD written = 0;
        if (!WriteConsoleW(console, at, left, &written, nullptr) || written == 0)
            return false;
        at += written;
        left -= written;
    }
    return true;
}

bool toFile(HANDLE file, const QString& text)
{
    const QByteArray bytes = text.toUtf8();
    const char* at = bytes.constData();
    DWORD left = static_cast<DWORD>(bytes.size());
    while (left > 0) {
        DWORD written = 0;
        if (!WriteFile(file, at, left, &written, nullptr) || written == 0)
            return false;
        at += written;
        left -= written;
    }
    return true;
}

void write(DWORD which, const QString& text)
{
    const HANDLE handle = GetStdHandle(which);
    const Kind kind = kindOf(handle);
    if (kind == Kind::File && toFile(handle, text))
        return;
    if (kind == Kind::Console && toConsole(handle, text))
        return;
    // Attached to the console of whoever started this, without a handle that leads to it.
    const HANDLE console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                       0, nullptr);
    if (console == INVALID_HANDLE_VALUE)
        return;
    toConsole(console, text);
    CloseHandle(console);
}

}  // namespace

bool listening()
{
    if (kindOf(GetStdHandle(STD_OUTPUT_HANDLE)) != Kind::Nothing)
        return true;
    return GetConsoleWindow() != nullptr;
}

void out(const QString& text)
{
    write(STD_OUTPUT_HANDLE, text);
}

void error(const QString& text)
{
    write(STD_ERROR_HANDLE, text);
}

#else

bool listening()
{
    // A start from a desktop menu has its output in a log nobody reads while it happens.
    return isatty(STDOUT_FILENO) != 0 || isatty(STDERR_FILENO) != 0;
}

void out(const QString& text)
{
    const QByteArray bytes = text.toLocal8Bit();
    fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
    fflush(stdout);
}

void error(const QString& text)
{
    const QByteArray bytes = text.toLocal8Bit();
    fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stderr);
    fflush(stderr);
}

#endif

}  // namespace Cli::Output
