// SPDX-License-Identifier: GPL-3.0-only
#include "Hands.h"

#include <QElapsedTimer>
#include <QString>

#include <algorithm>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <tlhelp32.h>
#include <xinput.h>
#elif defined(Q_OS_MACOS)
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/hid/IOHIDUsageTables.h>
#include <IOKit/IOKitLib.h>
#include <sys/sysctl.h>
#endif

namespace Portal::Lifetime {

void Hands::look(qint64 now, qint64 since, bool front, qint64 untouched, bool blind)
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
    m_blind |= blind;
    if (untouched >= since)
        return;
    // Touched since the last look: what lay before the touch is judged now.
    const qint64 before = m_quiet - untouched;
    judge(now, before);
    m_quiet = untouched;
    m_blind = blind;
}

void Hands::settle(qint64 now)
{
    judge(now, m_quiet);
    m_quiet = 0;
    m_blind = false;
}

void Hands::judge(qint64 now, qint64 quiet)
{
    if (quiet <= 0)
        return;
    if (quiet <= kHandsOffAfter * 1000)
        m_pieces.append({ now, quiet, 0 });
    else if (!m_blind)
        m_pieces.append({ now, 0, quiet });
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

    bool blind() override
    {
        // Looked up once a minute: controllers come and go.
        if (m_lookPads-- > 0)
            return m_blind;
        m_lookPads = 3;
        m_blind = false;
        UINT count = 0;
        if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0)
            return false;
        QList<RAWINPUTDEVICELIST> all(count);
        const UINT got = GetRawInputDeviceList(all.data(), &count, sizeof(RAWINPUTDEVICELIST));
        if (got == static_cast<UINT>(-1))
            return false;
        for (UINT i = 0; i < got && !m_blind; ++i) {
            if (all[i].dwType != RIM_TYPEHID)
                continue;
            RID_DEVICE_INFO about{};
            about.cbSize = sizeof(about);
            UINT size = sizeof(about);
            // Joysticks and gamepads.
            if (GetRawInputDeviceInfoW(all[i].hDevice, RIDI_DEVICEINFO, &about, &size) == static_cast<UINT>(-1) || about.hid.usUsagePage != 1 ||
                (about.hid.usUsage != 4 && about.hid.usUsage != 5))
                continue;
            wchar_t name[512]{};
            UINT length = 511;
            // Windows marks the ones XInput speaks for in their name.
            const bool named = GetRawInputDeviceInfoW(all[i].hDevice, RIDI_DEVICENAME, name, &length) != static_cast<UINT>(-1);
            m_blind = !m_state || !named || !QString::fromWCharArray(name).contains(QLatin1String("IG_"), Qt::CaseInsensitive);
        }
        return m_blind;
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
    int m_lookPads = 0;
    bool m_blind = false;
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
            // The game may run under a wrapper: any of its children is the game too. Looked up again only when another
            // program comes to the front.
            if (owner != m_front || pid != m_pid) {
                m_front = owner;
                m_pid = pid;
                m_ours = comesFrom(owner, pid);
            }
            out = m_ours;
            break;
        }
        CFRelease(windows);
        return out;
    }

    bool blind() override
    {
        // The Mac does not count a controller among the things that were touched, so any of them says too little.
        // Looked up once a minute.
        if (m_lookPads-- > 0)
            return m_blind;
        m_lookPads = 3;
        m_blind = connected(kHIDUsage_GD_GamePad) || connected(kHIDUsage_GD_Joystick);
        return m_blind;
    }

   private:
    static bool comesFrom(qint64 child, qint64 parent)
    {
        for (int up = 0; up < 6 && child > 1; ++up) {
            if (child == parent)
                return true;
            int query[] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(child) };
            kinfo_proc about{};
            size_t size = sizeof(about);
            if (sysctl(query, 4, &about, &size, nullptr, 0) != 0 || size == 0)
                return false;
            child = about.kp_eproc.e_ppid;
        }
        return false;
    }

    // Whether a device of this kind is there. It is only counted, never opened, so this asks for no permission.
    static bool connected(int usage)
    {
        const CFMutableDictionaryRef kind = IOServiceMatching(kIOHIDDeviceKey);
        if (!kind)
            return false;
        const int page = kHIDPage_GenericDesktop;
        const CFNumberRef pageNumber = CFNumberCreate(nullptr, kCFNumberIntType, &page);
        const CFNumberRef usageNumber = CFNumberCreate(nullptr, kCFNumberIntType, &usage);
        CFDictionarySetValue(kind, CFSTR(kIOHIDPrimaryUsagePageKey), pageNumber);
        CFDictionarySetValue(kind, CFSTR(kIOHIDPrimaryUsageKey), usageNumber);
        CFRelease(pageNumber);
        CFRelease(usageNumber);
        // Takes `kind` with it. Port 0 is the usual one, whatever this version of the system calls it.
        const io_service_t found = IOServiceGetMatchingService(0, kind);
        if (found == 0)
            return false;
        IOObjectRelease(found);
        return true;
    }

    qint64 m_front = 0;
    qint64 m_pid = 0;
    bool m_ours = false;
    int m_lookPads = 0;
    bool m_blind = false;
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
