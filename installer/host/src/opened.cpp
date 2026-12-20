// SPDX-License-Identifier: GPL-3.0-only
#include "opened.h"

#include "places.h"
#include "processes.h"

#include <sstream>

namespace installer {

namespace {

constexpr ULONGLONG kPatienceMs = 60000;  // the contract's minute
constexpr ULONGLONG kGoneMs = 2000;       // no Portal process this long: it closed

struct Note {
    std::string state, doing, code;
};

// The note, when Portal wrote it after `since`: one from an earlier start says nothing about this one.
std::optional<Note> readNote(const fs::path& file, const FILETIME& since)
{
    Handle f(CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!f)
        return std::nullopt;
    FILETIME written{};
    if (!GetFileTime(f.get(), nullptr, nullptr, &written) || CompareFileTime(&written, &since) < 0)
        return std::nullopt;
    char buf[1024];
    DWORD n = 0;
    if (!ReadFile(f.get(), buf, sizeof(buf), &n, nullptr) || n == 0)
        return std::nullopt;
    std::istringstream in(std::string(buf, n));
    Note note;
    std::string pid;
    std::getline(in, note.state);
    std::getline(in, note.doing);
    std::getline(in, pid);
    std::getline(in, note.code);
    for (std::string* s : { &note.state, &note.doing, &note.code })
        while (!s->empty() && (s->back() == '\r' || s->back() == ' '))
            s->pop_back();
    // Only a code that says something: Portal writes 00000000 when there is none.
    if (note.code.find_first_not_of('0') == std::string::npos)
        note.code.clear();
    return note;
}

}  // namespace

void OpenWatch::begin(const fs::path& dir)
{
    m_dir = dir;
    m_file = places().localAppData / L"PortalLauncher" / L"startup.txt";
    GetSystemTimeAsFileTime(&m_since);
    // A second of slack for file systems that round write times.
    ULARGE_INTEGER t{ { m_since.dwLowDateTime, m_since.dwHighDateTime } };
    t.QuadPart -= 10'000'000ULL;
    m_since = { t.LowPart, t.HighPart };
    m_started = GetTickCount64();
    m_goneSince = 0;
    m_doing.clear();
    m_watching = true;
}

std::optional<Opened> OpenWatch::finish(Opened o)
{
    m_watching = false;
    logLine("Portal " + (o.state == "open" ? std::string("opened") : "did not open: " + o.state + " while " + o.doing + " " + o.code));
    return o;
}

std::optional<Opened> OpenWatch::poll()
{
    if (!m_watching)
        return std::nullopt;
    ULONGLONG now = GetTickCount64();
    if (auto note = readNote(m_file, m_since)) {
        if (note->state == "open")
            return finish({ "open", {}, {} });
        if (note->state == "stuck" || note->state == "crashed")
            return finish({ note->state, note->doing, note->code });
        m_doing = note->doing;
    }
    // A version that writes no note, or one that handed over to a Portal already open: its window tells.
    if (portalWindowUp(m_dir))
        return finish({ "open", {}, {} });
    if (portalRunning(m_dir)) {
        m_goneSince = 0;
    } else if (!m_goneSince) {
        m_goneSince = now;
    } else if (now - m_goneSince >= kGoneMs) {
        // It closed without saying so (older versions), or before its window came: it did not open.
        return finish({ "crashed", m_doing, {} });
    }
    if (now - m_started >= kPatienceMs)
        return finish({ "starting", m_doing, {} });
    return std::nullopt;
}

}  // namespace installer
