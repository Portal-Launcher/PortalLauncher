// SPDX-License-Identifier: GPL-3.0-only
#include "system_info.h"

#include <cstdio>

namespace installer {

SystemLook readSystemLook(HWND hwnd)
{
    SystemLook s;
    RegKey personalize = RegKey::open(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize");
    s.dark = personalize.dword(L"AppsUseLightTheme").value_or(0) == 0;
    // AccentColor is 0xAABBGGRR, which is a COLORREF with alpha on top.
    if (auto accent = RegKey::open(L"Software\\Microsoft\\Windows\\DWM").dword(L"AccentColor"))
        s.accent = *accent & 0x00FFFFFF;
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
    return s;
}

json::Value toJson(const SystemLook& s)
{
    char accent[8];
    snprintf(accent, sizeof(accent), "#%02x%02x%02x", GetRValue(s.accent), GetGValue(s.accent), GetBValue(s.accent));
    json::Value v = json::Value::object();
    v.set("theme", s.dark ? "dark" : "light");
    v.set("accent", std::string(accent));
    v.set("reducedMotion", s.reducedMotion);
    v.set("highContrast", s.highContrast);
    v.set("scale", s.scale);
    v.set("lang", s.lang);
    return v;
}

COLORREF backdropColor(bool dark)
{
    return dark ? RGB(0x20, 0x20, 0x20) : RGB(0xF3, 0xF3, 0xF3);
}

}  // namespace installer
