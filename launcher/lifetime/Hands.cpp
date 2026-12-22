// SPDX-License-Identifier: GPL-3.0-only
#include "Hands.h"

#include <QElapsedTimer>

#include <algorithm>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <tlhelp32.h>
#include <xinput.h>
#elif defined(Q_OS_MACOS)
#include <ApplicationServices/ApplicationServices.h>
#endif

namespace Portal::Lifetime {

void Hands::look(qint64 now, qint64 since, bool front, qint64 untouched)
{
    if (since <= 0 || since > 4 * kLookEvery || untouched < 0) {
        settle(now);
        return;
    }
    if (!front) {
        settle(now);
        m_pieces.append({ now, 0, since });
        return;
    }
    m_quiet += since;
    if (untouched >= since)
        return;
    // Touched since the last look: what lay before the touch is judged now.
    const qint64 before = m_quiet - untouched;
    if (before > 0)
        m_pieces.append(before <= kHandsOffAfter * 1000 ? Piece{ now, before, 0 } : Piece{ now, 0, before });
    m_quiet = untouched;
}

void Hands::settle(qint64 now)
{
    if (m_quiet > 0)
        m_pieces.append(m_quiet <= kHandsOffAfter * 1000 ? Piece{ now, m_quiet, 0 } : Piece{ now, 0, m_quiet });
    m_quiet = 0;
}

Hands::Piece Hands::take(qint64 from, qint64 to)
{
    Piece out{ to, 0, 0 };
    // A look falls a little after the end of a session as often as before it.
    const auto inside = [from, to](const Piece& piece) { return piece.at > from && piece.at <= to + kLookEvery; };
    for (const Piece& piece : std::as_const(m_pieces)) {
        if (inside(piece)) {
            out.on += piece.on;
            out.off += piece.off;
        }
    }
    m_pieces.removeIf(inside);
    return out;
}

#if defined(Q_OS_WIN)

namespace {

class WindowsHands : public HandsSource {
   public:
    WindowsHands()
    {
        // The controller library is there from Windows 8 on. Without it a stick is not seen, and nothing breaks.
        m_library = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (m_library)
            m_state = reinterpret_cast<State>(reinterpret_cast<void*>(GetProcAddress(m_library, "XInputGetState")));
        m_pad.start();
    }
    ~WindowsHands() override
    {
        if (m_library)
            FreeLibrary(m_library);
    }

    qint64 untouched() override
    {
        LASTINPUTINFO last{ sizeof(LASTINPUTINFO), 0 };
        if (!GetLastInputInfo(&last))
            return -1;
        const qint64 keys = static_cast<DWORD>(GetTickCount() - last.dwTime);
        return padTouched() ? 0 : std::min(keys, m_touched ? m_pad.elapsed() : keys);
    }

    bool inFront(qint64 pid) override
    {
        DWORD front = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &front);
        if (front == 0 || pid <= 0)
            return false;
        // The game may run under a wrapper or a launcher of its own: any of its children is the game too. Looked up
        // again only when another program comes to the front.
        if (front != m_front || pid != m_pid) {
            m_front = front;
            m_pid = pid;
            m_ours = front == pid || comesFrom(front, static_cast<DWORD>(pid));
        }
        return m_ours;
    }

   private:
    using State = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

    static bool comesFrom(DWORD child, DWORD parent)
    {
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (all == INVALID_HANDLE_VALUE)
            return false;
        QList<QPair<DWORD, DWORD>> tree;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32FirstW(all, &entry); more; more = Process32NextW(all, &entry))
            tree.append({ entry.th32ProcessID, entry.th32ParentProcessID });
        CloseHandle(all);
        for (int up = 0; up < 6 && child != 0; ++up) {
            const auto at = std::find_if(tree.cbegin(), tree.cend(), [child](const auto& one) { return one.first == child; });
            if (at == tree.cend())
                return false;
            child = at->second;
            if (child == parent)
                return true;
        }
        return false;
    }

    // Anything on a controller, its sticks past the launcher's own dead zone: a worn stick that drifts is nobody.
    bool padTouched()
    {
        if (!m_state)
            return false;
        bool touched = false;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            // Asking for a controller that is not there is slow, so each empty place is asked once a minute.
            if (m_missing[i] > 0) {
                m_missing[i]--;
                continue;
            }
            XINPUT_STATE state{};
            if (m_state(i, &state) != ERROR_SUCCESS) {
                m_missing[i] = 4;
                m_packet[i] = 0;
                continue;
            }
            const XINPUT_GAMEPAD& pad = state.Gamepad;
            const auto past = [](SHORT x, SHORT y) { return std::max(std::abs(static_cast<int>(x)), std::abs(static_cast<int>(y))) > 6554; };
            const bool held = pad.wButtons != 0 || pad.bLeftTrigger > 30 || pad.bRightTrigger > 30 || past(pad.sThumbLX, pad.sThumbLY) || past(pad.sThumbRX, pad.sThumbRY);
            // Held down, and not only still held down from the look before by something lying on it.
            touched |= held && state.dwPacketNumber != m_packet[i];
            m_packet[i] = state.dwPacketNumber;
        }
        if (touched) {
            m_touched = true;
            m_pad.restart();
        }
        return touched;
    }

    HMODULE m_library = nullptr;
    State m_state = nullptr;
    DWORD m_packet[XUSER_MAX_COUNT]{};
    int m_missing[XUSER_MAX_COUNT]{};
    QElapsedTimer m_pad;
    bool m_touched = false;
    DWORD m_front = 0;
    qint64 m_pid = 0;
    bool m_ours = false;
};

}  // namespace

std::unique_ptr<HandsSource> HandsSource::make()
{
    return std::make_unique<WindowsHands>();
}

#elif defined(Q_OS_MACOS)

namespace {

class MacHands : public HandsSource {
   public:
    qint64 untouched() override
    {
        // How long ago, and nothing else: this asks for no permission and reads no key.
        const double seconds = CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType);
        return seconds >= 0 ? static_cast<qint64>(seconds * 1000) : -1;
    }

    bool inFront(qint64 pid) override
    {
        // The first window on the normal layer is the one in front.
        const CFArrayRef windows = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
        if (!windows)
            return false;
        bool out = false;
        for (CFIndex i = 0; i < CFArrayGetCount(windows); ++i) {
            const auto window = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(windows, i));
            int layer = -1;
            qint64 owner = 0;
            if (const auto value = static_cast<CFNumberRef>(CFDictionaryGetValue(window, kCGWindowLayer)))
                CFNumberGetValue(value, kCFNumberIntType, &layer);
            if (layer != 0)
                continue;
            if (const auto value = static_cast<CFNumberRef>(CFDictionaryGetValue(window, kCGWindowOwnerPID)))
                CFNumberGetValue(value, kCFNumberSInt64Type, &owner);
            out = owner == pid;
            break;
        }
        CFRelease(windows);
        return out;
    }
};

}  // namespace

std::unique_ptr<HandsSource> HandsSource::make()
{
    return std::make_unique<MacHands>();
}

#else

std::unique_ptr<HandsSource> HandsSource::make()
{
    // No desktop here says for every kind of session: Wayland keeps it to itself, on purpose.
    return nullptr;
}

#endif

}  // namespace Portal::Lifetime
