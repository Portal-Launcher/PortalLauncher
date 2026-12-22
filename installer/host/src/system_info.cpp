// SPDX-License-Identifier: GPL-3.0-only
#include "system_info.h"

#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <cstdio>
#include <cwchar>

namespace installer {

SystemLook readSystemLook(HWND hwnd)
{
    SystemLook s;
    RegKey personalize = RegKey::open(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize");
    s.dark = personalize.dword(L"AppsUseLightTheme").value_or(0) == 0;
    // AccentColor is 0xAABBGGRR, which is a COLORREF with alpha on top.
    if (auto accent = RegKey::open(L"Software\\Microsoft\\Windows\\DWM").dword(L"AccentColor"))
        s.accent = *accent & 0x00FFFFFF;
    // "#rrggbb", as the page writes colours.
    if (auto own = RegKey::open(L"Software\\PortalLauncher").string(L"Accent"); own && own->size() == 7 && (*own)[0] == L'#') {
        wchar_t* end = nullptr;
        unsigned long rgb = std::wcstoul(own->c_str() + 1, &end, 16);
        if (end && *end == 0)
            s.portalAccent = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    }
    BOOL animate = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0))
        s.reducedMotion = !animate;
    HIGHCONTRASTW hc{ sizeof(hc) };
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0))
        s.highContrast = (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
    UINT dpi = hwnd ? GetDpiForWindow(hwnd) : GetDpiForSystem();
    s.scale = dpi ? dpi / 96.0 : 1.0;
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH))
        s.lang = narrow(name);
    // A list of names, each ending in a NUL, the whole ending in a second one.
    ULONG count = 0, size = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size > 0) {
        std::wstring names(size, L'\0');
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &size))
            for (const wchar_t* one = names.c_str(); *one; one += wcslen(one) + 1)
                s.ui.push_back(narrow(one));
    }
    return s;
}

json::Value toJson(const SystemLook& s)
{
    auto hex = [](COLORREF c) {
        char out[8];
        snprintf(out, sizeof(out), "#%02x%02x%02x", GetRValue(c), GetGValue(c), GetBValue(c));
        return std::string(out);
    };
    json::Value v = json::Value::object();
    v.set("theme", s.dark ? "dark" : "light");
    if (s.portalAccent)
        v.set("accent", hex(*s.portalAccent));
    v.set("systemAccent", hex(s.accent));
    v.set("reducedMotion", s.reducedMotion);
    v.set("highContrast", s.highContrast);
    v.set("scale", s.scale);
    v.set("lang", s.lang);
    json::Value::Array ui;
    for (const std::string& tag : s.ui)
        ui.emplace_back(tag);
    v.set("ui", json::Value(std::move(ui)));
    return v;
}

COLORREF backdropColor(bool dark)
{
    HIGHCONTRASTW hc{ sizeof(hc) };
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON))
        return GetSysColor(COLOR_WINDOW);
    return dark ? RGB(0x0B, 0x09, 0x11) : RGB(0xF3, 0xF0, 0xF8);
}

COLORREF portalAccent(const SystemLook& s)
{
    return s.portalAccent.value_or(RGB(0xB4, 0x6C, 0xFF));
}

bool soundsOn()
{
    // The scheme Windows' Sound settings call No Sounds.
    if (auto scheme = RegKey::open(L"AppEvents\\Schemes").string(L""); scheme && *scheme == L".None")
        return false;
    using Microsoft::WRL::ComPtr;
    ComPtr<IMMDeviceEnumerator> devices;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(devices.GetAddressOf()))))
        return true;  // can't tell: the page's default
    ComPtr<IMMDevice> speakers;
    if (FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, speakers.GetAddressOf())))
        return false;  // nothing to play it on
    ComPtr<IAudioEndpointVolume> volume;
    if (FAILED(speakers->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                  reinterpret_cast<void**>(volume.GetAddressOf()))))
        return true;
    BOOL muted = FALSE;
    float level = 1.0f;
    volume->GetMute(&muted);
    volume->GetMasterVolumeLevelScalar(&level);
    return !muted && level > 0.0f;
}

}  // namespace installer
