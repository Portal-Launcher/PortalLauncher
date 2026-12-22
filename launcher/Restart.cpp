// SPDX-License-Identifier: GPL-3.0-only
#include "Restart.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>

#include <cstdlib>
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <signal.h>

#include <chrono>
#include <thread>
#endif

namespace Restart {

namespace {

// Longer than closing down takes. A Portal that hangs on its way out does not keep the next one from opening: that one
// finds it running and says so.
constexpr int kLongest = 20 * 1000;

}  // namespace

QString programFor(const QString& appImage, const QString& appDir, const QString& running)
{
    if (appImage.isEmpty() || appDir.isEmpty() || !QFileInfo(appImage).isFile())
        return running;
    // Set by another AppImage that started this Portal, which is not in one itself.
    const QString inside = QFileInfo(appDir).canonicalFilePath();
    const QString here = QFileInfo(running).canonicalFilePath();
    return !inside.isEmpty() && here.startsWith(inside + QLatin1Char('/')) ? QFileInfo(appImage).absoluteFilePath() : running;
}

QString program()
{
    const QString running = QCoreApplication::applicationFilePath();
#ifdef Q_OS_LINUX
    return programFor(qEnvironmentVariable("APPIMAGE"), qEnvironmentVariable("APPDIR"), running);
#else
    return running;
#endif
}

QStringList arguments(const QStringList& given, const QString& dataFolder, qint64 thisProcess)
{
    QCommandLineParser parser;
    parser.addOptions({ { { "d", "dir" }, {}, "directory" },
                        { "classic", {} },
                        { "safe-mode", {} },
                        { "show-window", {} },
                        // not kept, but known, so that what follows them is taken for theirs
                        { { "l", "launch" }, {}, "instance" },
                        { "warm", {}, "instance" },
                        { "release", {}, "instance" },
                        { { "s", "server" }, {}, "address" },
                        { { "w", "world" }, {}, "world" },
                        { { "a", "profile" }, {}, "profile" },
                        { { "o", "offline" }, {}, "offline" },
                        { { "I", "import" }, {}, "url" },
                        { "show", {}, "show" },
                        { kOption, {}, "process" } });
    parser.parse(given);
    QStringList out;
    // By its full path: a relative one was meant from where the first start was made.
    if (parser.isSet("dir"))
        out << QStringLiteral("--dir") << dataFolder;
    for (const char* flag : { "classic", "safe-mode", "show-window" }) {
        if (parser.isSet(flag))
            out << QStringLiteral("--") + QLatin1String(flag);
    }
    out << QStringLiteral("--") + QLatin1String(kOption) << QString::number(thisProcess);
    return out;
}

void waitFor(qint64 process, int ms)
{
#ifdef Q_OS_WIN
    if (HANDLE before = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(process))) {
        WaitForSingleObject(before, static_cast<DWORD>(ms));
        CloseHandle(before);
    }
#else
    for (int waited = 0; waited < ms && kill(static_cast<pid_t>(process), 0) == 0; waited += 50)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
#endif
}

void waitForTheOneBefore(int argc, char** argv)
{
    for (int i = 1; i + 1 < argc; i++) {
        if (std::strncmp(argv[i], "--", 2) != 0 || std::strcmp(argv[i] + 2, kOption) != 0)
            continue;
        if (const qint64 before = std::atoll(argv[i + 1]); before > 0)
            waitFor(before, kLongest);
        return;
    }
}

}  // namespace Restart
