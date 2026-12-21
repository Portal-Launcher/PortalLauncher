// SPDX-License-Identifier: GPL-3.0-only
#include "args.h"

#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cwctype>

#include <vector>

namespace installer {

namespace {

bool plainVersion(const std::wstring& v)
{
    if (v.empty() || v.size() > 32)
        return false;
    for (wchar_t c : v)
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'.' || c == L'-' || c == L'+'))
            return false;
    return v.front() >= L'0' && v.front() <= L'9';
}

}  // namespace

Args parseArgs(const wchar_t* commandLine)
{
    Args a;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(commandLine, &argc);
    if (!argv)
        return a;
    std::vector<std::wstring> words(argv + 1, argv + argc);
    LocalFree(argv);

    auto refuse = [&](std::wstring why) {
        if (a.error.empty())
            a.error = std::move(why);
    };
    bool repair = false, uninstall = false, cleanup = false, notOpened = false, hasDoing = false;
    std::vector<std::wstring> unknown;  // not this program's: passed over in the window, refused in a quiet run
    for (size_t i = 0; i < words.size(); ++i) {
        std::wstring w = lower(words[i]);
        // Only an option is read as one: a word with no - or / before it ("s", "uninstall") is never taken for
        // --quiet or --uninstall, whatever it spells. Values are taken by the option they follow, below.
        if (w.size() > 2 && w.starts_with(L"--"))
            w = w.substr(2);
        else if (w.size() > 1 && (w[0] == L'/' || w[0] == L'-'))
            w = w.substr(1);
        else {
            unknown.push_back(words[i]);
            a.ignored.push_back(words[i]);
            continue;
        }
        auto next = [&](const wchar_t* what) -> std::wstring {
            if (i + 1 >= words.size()) {
                refuse(std::wstring(L"--") + what + L" needs a value.");
                return {};
            }
            return words[++i];
        };
        if (w == L"version") {
            std::wstring v = next(L"version");
            if (!v.empty() && v[0] == L'v')
                v.erase(0, 1);
            if (!plainVersion(v))
                refuse(L"--version takes a version such as 2.2.0.");
            a.version = narrow(v);
        } else if (w == L"dir") {
            std::wstring d = next(L"dir");
            if (!d.empty()) {
                fs::path p(d);
                if (!p.is_absolute())
                    refuse(L"--dir takes a full path, such as D:\\Games\\PortalLauncher.");
                a.dir = p.lexically_normal();
            }
        } else if (w == L"quiet" || w == L"silent" || w == L"s") {
            a.quiet = true;
        } else if (w == L"repair") {
            repair = true;
        } else if (w == L"uninstall") {
            uninstall = true;
        } else if (w == L"cleanup") {
            cleanup = true;
            std::wstring t = next(L"cleanup");
            if (!t.empty())
                a.target = fs::path(t).lexically_normal();
        } else if (w == L"pid") {
            std::wstring p = next(L"pid");
            wchar_t* end = nullptr;
            unsigned long v = wcstoul(p.c_str(), &end, 10);
            if (p.empty() || !end || *end || v == 0)
                refuse(L"--pid takes a process id.");
            a.pid = static_cast<DWORD>(v);
        } else if (w == L"relaunch") {
            a.relaunch = true;
        } else if (w == L"no-statistics") {
            a.noStatistics = true;
        } else if (w == L"not-opened") {
            notOpened = true;
            // Its state, when PortalUpdate.exe says it: stuck, crashed or starting. A state a later Portal may add is
            // a start that did not come up all the same: crashed.
            if (i + 1 < words.size() && !words[i + 1].empty() && words[i + 1][0] != L'-' && words[i + 1][0] != L'/') {
                std::string s = narrow(lower(words[++i]));
                if (s != "stuck" && s != "crashed" && s != "starting") {
                    a.ignored.push_back(L"--not-opened " + words[i] + L" (read as crashed)");
                    s = "crashed";
                }
                a.openedState = s;
            }
        } else if (w == L"code") {
            std::wstring c = next(L"code");
            if (c.starts_with(L"0x") || c.starts_with(L"0X"))
                c = c.substr(2);
            if (c.size() > 8) {
                a.ignored.push_back(L"--code " + c + L" (cut to 8 digits)");
                c.resize(8);
            }
            bool hex = std::all_of(c.begin(), c.end(), [](wchar_t ch) { return iswxdigit(ch) != 0; });
            if (!hex) {
                a.ignored.push_back(L"--code " + c);
                c.clear();
            }
            std::string upper = narrow(c);
            for (char& ch : upper)
                ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            a.openedCode = upper;
        } else if (w == L"doing") {
            std::wstring d = next(L"doing");
            if (d.size() > 200)
                d.resize(200);
            a.openedDoing = narrow(d);
            hasDoing = true;
        } else if (w == L"apply") {
            // Known, and no longer this program's: an old launcher that passes it must not install instead.
            refuse(L"--apply is PortalUpdate.exe's now.");
        } else if (w == L"help" || w == L"h" || w == L"?") {
            a.action = Action::Help;
            return a;
        } else {
            // Something a later Portal or PortalUpdate.exe passes: said in the log, never a reason not to open the
            // window. A quiet run refuses it below: a typo there (--uninstal) must not quietly install instead.
            unknown.push_back(words[i]);
            a.ignored.push_back(words[i]);
        }
    }
    if (a.quiet && !unknown.empty()) {
        std::wstring list;
        for (const std::wstring& u : unknown)
            list += (list.empty() ? L"" : L" ") + u;
        refuse(L"Not an option of this program, in a quiet run: " + list);
    }

    int actions = int(repair) + int(uninstall) + int(cleanup) + int(notOpened);
    if (actions > 1)
        refuse(L"Use one of --repair, --uninstall and --not-opened at a time.");
    if (notOpened) {
        // A screen for the person, about the install that is there: nothing to choose, nothing quiet.
        a.action = Action::NotOpened;
        if (a.quiet || !a.version.empty() || !a.dir.empty())
            refuse(L"--not-opened goes alone.");
    }
    if ((!a.openedCode.empty() || hasDoing) && (!notOpened || a.openedState.empty()))
        refuse(L"--code and --doing go with --not-opened and its state.");
    if (repair)
        a.action = Action::Repair;
    if (uninstall)
        a.action = Action::Uninstall;
    if (cleanup) {
        a.action = Action::Cleanup;
        if (a.target.empty() || !a.pid)
            refuse(L"--cleanup needs a file and --pid.");
    }
    // The launcher's Repair Portal starts a repair as it quits, and wants Portal back afterwards.
    if (a.relaunch && !repair)
        refuse(L"--relaunch goes with --repair.");
    if (a.relaunch && !a.pid)
        refuse(L"--relaunch needs --pid, the process id of the launcher to wait for.");
    if (a.pid && !repair && !cleanup)
        refuse(L"--pid goes with --repair.");
    if (a.action == Action::Uninstall && !a.version.empty())
        refuse(L"--version does not go with --uninstall.");
    return a;
}

const wchar_t* usage()
{
    return L"PortalLauncherInstaller.exe                       the window\r\n"
           L"  --version 2.1.0                                 that version instead of the newest\r\n"
           L"  --dir <folder>                                  install there\r\n"
           L"  --quiet                                         no window; the exit code says how it went\r\n"
           L"  --repair [--pid <launcher pid> [--relaunch]]     waits for the launcher to close first\r\n"
           L"  --no-statistics                                 a first install starts with play statistics off\r\n"
           L"  --uninstall\r\n"
           L"  --not-opened [stuck|crashed|starting] [--code <hex>] [--doing <what>]\r\n"
           L"                                                  \"Portal didn't open\", else from startup.txt\r\n"
           L"\r\n"
           L"Exit codes: 0 done, 1 failed, 2 bad arguments, 3 cancelled, 4 another installer is at work,\r\n"
           L"5 offline, 6 not enough space, 7 Portal Launcher stayed open, 8 a download did not match its\r\n"
           L"fingerprint, 9 nothing is installed, 10 no such version, 11 the folder cannot be used,\r\n"
           L"13 it failed half way and was undone, 14 it failed and could not be undone (repair puts it right).\r\n";
}

}  // namespace installer
