// ==WindhawkMod==
// @id              hotkey-osd-mica
// @name            Hotkey OSD Driver - Live Windows 11 Mica UI
// @description     Transforms Hotkey OSD Driver (HotKeyOSD.exe) into a live Windows 11 translucent Acrylic/Mica overlay with rounded corners, system accent tinting, and zero keyboard latency.
// @version         1.1.0
// @author          Mimi Kagari
// @include         HotKeyOSD.exe
// @architecture    x86
// @compilerOptions -ldwmapi -lgdi32 -luser32 -ladvapi32
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Hotkey OSD Driver - Live Windows 11 Mica UI

Transforms `HotKeyOSD.exe` (`OSDUTL2.DLL`) into a **live Windows 11 translucent Acrylic / Mica overlay**
with rounded corners and automatic Windows 11 Dark/Light theme + system accent color support.

## v1.1.0 Improvements
- **Zero Keyboard Latency**: Removed per-frame registry/DWM calls and `WM_PAINT` subclassing so `HotKeyOSD.exe`'s hotkey thread never stalls.
- **Reliable Popup Backdrop**: Uses `SetWindowCompositionAttribute` (`ACCENT_ENABLE_ACRYLICBLURBEHIND`) directly on the layered OSD window so unfocused `WS_POPUP` overlays render live blur instead of a solid white fallback.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- backdropType: acrylic
  $name: Backdrop Material
  $description: Live blur style behind the OSD.
  $options:
  - acrylic: Acrylic Blur (Mica-like Tint)
  - acrylicClear: Clear Acrylic Blur (More Transparent)
- theme: auto
  $name: Theme Mode
  $description: Follow Windows Dark/Light mode or force one.
  $options:
  - auto: Auto (Follow Windows)
  - dark: Dark
  - light: Light
- tintOpacity: 195
  $name: Backdrop Tint Opacity (0-255)
  $description: Higher values look more like Mica; lower values show more background blur.
- useSystemAccent: true
  $name: Use Windows System Accent Color
  $description: Automatically tint progress bars using your current Windows 11 accent color.
- customAccentColor: "#60CDFF"
  $name: Custom Accent Color (Hex)
  $description: Used when "Use Windows System Accent Color" is disabled.
- stripOriginalBackground: true
  $name: Strip Original Grey Card Background
  $description: Keys out the flat grey background from the stock OSDRC PNGs so live blur shows through.
- tintProgressBars: true
  $name: Tint Volume & Brightness Bars
  $description: Applies the accent color to active progress bar segments.
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <mutex>
#include <unordered_map>

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

enum WH_DWMWCP {
    WH_DWMWCP_ROUND = 2
};

enum ACCENT_STATE {
    ACCENT_DISABLED = 0,
    ACCENT_ENABLE_GRADIENT = 1,
    ACCENT_ENABLE_TRANSPARENTGRADIENT = 2,
    ACCENT_ENABLE_BLURBEHIND = 3,
    ACCENT_ENABLE_ACRYLICBLURBEHIND = 4,
    ACCENT_INVALID_STATE = 5
};

struct ACCENT_POLICY {
    int AccentState;
    int AccentFlags;
    DWORD GradientColor; // AABBGGRR
    int AnimationId;
};

struct WINDOWCOMPOSITIONATTRIBDATA {
    int Attrib;
    PVOID pvData;
    SIZE_T cbData;
};

using SetWindowCompositionAttribute_t = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);
static SetWindowCompositionAttribute_t pSetWindowCompositionAttribute = nullptr;

struct ModSettings {
    int accentState = ACCENT_ENABLE_ACRYLICBLURBEHIND;
    int themeMode = 0; // 0=auto, 1=dark, 2=light
    BYTE tintOpacity = 195;
    bool useSystemAccent = true;
    COLORREF customAccent = RGB(0x60, 0xCD, 0xFF);
    bool stripOriginalBackground = true;
    bool tintProgressBars = true;
};

struct CachedState {
    bool initialized = false;
    int width = 0;
    int height = 0;
    HBITMAP dib = nullptr;
    void* bits = nullptr;
};

static ModSettings g_settings;
static bool g_cachedIsDark = true;
static COLORREF g_cachedAccent = RGB(0x60, 0xCD, 0xFF);
static std::mutex g_mutex;
static std::unordered_map<HWND, CachedState> g_windows;

using UpdateLayeredWindow_t = BOOL(WINAPI*)(
    HWND hWnd, HDC hdcDst, POINT* pptDst, SIZE* psize,
    HDC hdcSrc, POINT* pptSrc, COLORREF crKey, BLENDFUNCTION* pblend, DWORD dwFlags);
static UpdateLayeredWindow_t pOriginalUpdateLayeredWindow = nullptr;

static COLORREF ParseHexColor(PCWSTR hex, COLORREF fallback) {
    if (!hex) return fallback;
    if (hex[0] == L'#') hex++;
    if (wcslen(hex) != 6) return fallback;
    wchar_t* end = nullptr;
    unsigned long val = wcstoul(hex, &end, 16);
    if (!end || *end != L'\0') return fallback;
    return RGB((val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF);
}

static void RefreshThemeAndAccentCache() {
    bool isDark = true;
    if (g_settings.themeMode == 1) {
        isDark = true;
    } else if (g_settings.themeMode == 2) {
        isDark = false;
    } else {
        DWORD val = 0;
        DWORD size = sizeof(val);
        if (RegGetValueW(
                HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                L"AppsUseLightTheme",
                RRF_RT_REG_DWORD,
                nullptr,
                &val,
                &size) == ERROR_SUCCESS) {
            isDark = (val == 0);
        }
    }
    g_cachedIsDark = isDark;

    if (!g_settings.useSystemAccent) {
        g_cachedAccent = g_settings.customAccent;
        return;
    }

    BYTE palette[32] = {};
    DWORD size = sizeof(palette);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
            L"AccentPalette",
            RRF_RT_REG_BINARY,
            nullptr,
            palette,
            &size) == ERROR_SUCCESS && size >= 16) {
        int offset = isDark ? 8 : 12;
        g_cachedAccent = RGB(palette[offset], palette[offset + 1], palette[offset + 2]);
        return;
    }

    DWORD dwmColor = 0;
    size = sizeof(dwmColor);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\DWM",
            L"AccentColor",
            RRF_RT_REG_DWORD,
            nullptr,
            &dwmColor,
            &size) == ERROR_SUCCESS) {
        g_cachedAccent = RGB(dwmColor & 0xFF, (dwmColor >> 8) & 0xFF, (dwmColor >> 16) & 0xFF);
        return;
    }

    g_cachedAccent = g_settings.customAccent;
}

static void LoadSettings() {
    bool isClearAcrylic = false;
    PCWSTR backdrop = Wh_GetStringSetting(L"backdropType");
    if (backdrop) {
        isClearAcrylic = (wcscmp(backdrop, L"acrylicClear") == 0);
        Wh_FreeStringSetting(backdrop);
    }
    g_settings.accentState = ACCENT_ENABLE_ACRYLICBLURBEHIND;

    PCWSTR theme = Wh_GetStringSetting(L"theme");
    if (theme) {
        if (wcscmp(theme, L"dark") == 0) g_settings.themeMode = 1;
        else if (wcscmp(theme, L"light") == 0) g_settings.themeMode = 2;
        else g_settings.themeMode = 0;
        Wh_FreeStringSetting(theme);
    }

    int opacity = Wh_GetIntSetting(L"tintOpacity");
    if (opacity < 0) opacity = 0;
    if (opacity > 255) opacity = 255;
    if (isClearAcrylic && opacity == 195) {
        opacity = 110;
    }
    g_settings.tintOpacity = static_cast<BYTE>(opacity);

    g_settings.useSystemAccent = Wh_GetIntSetting(L"useSystemAccent") != 0;

    PCWSTR customHex = Wh_GetStringSetting(L"customAccentColor");
    g_settings.customAccent = ParseHexColor(customHex, RGB(0x60, 0xCD, 0xFF));
    if (customHex) Wh_FreeStringSetting(customHex);

    g_settings.stripOriginalBackground = Wh_GetIntSetting(L"stripOriginalBackground") != 0;
    g_settings.tintProgressBars = Wh_GetIntSetting(L"tintProgressBars") != 0;

    RefreshThemeAndAccentCache();
}

static void ApplyBackdropToWindow(HWND hwnd) {
    DWORD cornerPref = WH_DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

    if (!pSetWindowCompositionAttribute) return;

    // Subtle Mica-like tint blended with system accent
    BYTE baseR = g_cachedIsDark ? 28 : 244;
    BYTE baseG = g_cachedIsDark ? 30 : 246;
    BYTE baseB = g_cachedIsDark ? 36 : 250;

    BYTE accR = GetRValue(g_cachedAccent);
    BYTE accG = GetGValue(g_cachedAccent);
    BYTE accB = GetBValue(g_cachedAccent);

    BYTE r = static_cast<BYTE>((baseR * 92 + accR * 8) / 100);
    BYTE g = static_cast<BYTE>((baseG * 92 + accG * 8) / 100);
    BYTE b = static_cast<BYTE>((baseB * 92 + accB * 8) / 100);
    BYTE a = g_settings.tintOpacity;

    ACCENT_POLICY policy{};
    policy.AccentState = g_settings.accentState;
    policy.AccentFlags = 2;
    policy.GradientColor = (static_cast<DWORD>(a) << 24) |
                           (static_cast<DWORD>(b) << 16) |
                           (static_cast<DWORD>(g) << 8) |
                           static_cast<DWORD>(r);
    policy.AnimationId = 0;

    WINDOWCOMPOSITIONATTRIBDATA data{};
    data.Attrib = 19; // WCA_ACCENT_POLICY
    data.pvData = &policy;
    data.cbData = sizeof(policy);
    pSetWindowCompositionAttribute(hwnd, &data);
}

static void ProcessOsdPixelsFast(BYTE* bits, int w, int h) {
    if (!bits || w <= 0 || h <= 0) return;

    bool hasGreyCardBg = false;
    int bgR = 0, bgG = 0, bgB = 0;

    if (g_settings.stripOriginalBackground && w > 24 && h > 24) {
        BYTE* sp = bits + (10 * w + 14) * 4;
        if (sp[3] > 240) {
            int b = sp[0], g = sp[1], r = sp[2];
            int maxDiff = std::max(std::abs(r - g), std::abs(g - b));
            if (maxDiff <= 12 && r >= 130 && r <= 195) {
                hasGreyCardBg = true;
                bgR = r;
                bgG = g;
                bgB = b;
            }
        }
    }

    if (!hasGreyCardBg && g_cachedIsDark && !g_settings.tintProgressBars) {
        return;
    }

    int accR = GetRValue(g_cachedAccent);
    int accG = GetGValue(g_cachedAccent);
    int accB = GetBValue(g_cachedAccent);
    int barYThreshold = (h * 65) / 100;
    int total = w * h;

    for (int i = 0; i < total; i++) {
        BYTE* p = bits + i * 4;
        int a = p[3];
        if (a == 0) continue;

        int b = p[0], g = p[1], r = p[2];

        // Approximate un-premultiplied values using integer math
        int ur = (a == 255) ? r : std::min(255, (r * 255) / a);
        int ug = (a == 255) ? g : std::min(255, (g * 255) / a);
        int ub = (a == 255) ? b : std::min(255, (b * 255) / a);

        if (hasGreyCardBg) {
            int dist = std::max({std::abs(ur - bgR), std::abs(ug - bgG), std::abs(ub - bgB)});
            if (dist <= 14) {
                p[0] = p[1] = p[2] = p[3] = 0;
                continue;
            } else if (dist < 32) {
                a = (a * (dist - 14)) / 18;
            }
        }

        int y = i / w;
        if (hasGreyCardBg && g_settings.tintProgressBars && y > barYThreshold && ur > 215 && ug > 215 && ub > 215) {
            ur = accR;
            ug = accG;
            ub = accB;
        } else if (!hasGreyCardBg && g_settings.tintProgressBars && (ur - ug > 35) && (ug >= ub)) {
            // Remap baked #E73D2E accent elements in OSDRC-Transparent to the active Windhawk accent color
            int scale = std::min(256, (ur * 256) / 231);
            ur = std::min(255, (accR * scale) / 256);
            ug = std::min(255, (accG * scale) / 256);
            ub = std::min(255, (accB * scale) / 256);
        } else if (hasGreyCardBg && !g_cachedIsDark && ur > 215 && ug > 215 && ub > 215) {
            ur = 28;
            ug = 30;
            ub = 34;
        }

        p[0] = static_cast<BYTE>((ub * a) / 255);
        p[1] = static_cast<BYTE>((ug * a) / 255);
        p[2] = static_cast<BYTE>((ur * a) / 255);
        p[3] = static_cast<BYTE>(a);
    }
}

static BOOL WINAPI HookedUpdateLayeredWindow(
    HWND hWnd, HDC hdcDst, POINT* pptDst, SIZE* psize,
    HDC hdcSrc, POINT* pptSrc, COLORREF crKey, BLENDFUNCTION* pblend, DWORD dwFlags)
{
    if (!hWnd || !psize || !hdcSrc || psize->cx <= 0 || psize->cy <= 0) {
        return pOriginalUpdateLayeredWindow(hWnd, hdcDst, pptDst, psize, hdcSrc, pptSrc, crKey, pblend, dwFlags);
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    CachedState& state = g_windows[hWnd];

    if (!state.initialized) {
        state.initialized = true;
        ApplyBackdropToWindow(hWnd);
    }

    if (state.width != psize->cx || state.height != psize->cy || !state.dib) {
        if (state.dib) DeleteObject(state.dib);
        state.width = psize->cx;
        state.height = psize->cy;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = state.width;
        bmi.bmiHeader.biHeight = -state.height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        HDC screenDc = GetDC(nullptr);
        state.dib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &state.bits, nullptr, 0);
        ReleaseDC(nullptr, screenDc);
    }

    if (state.dib && state.bits) {
        HDC memDc = CreateCompatibleDC(hdcSrc);
        HGDIOBJ oldBmp = SelectObject(memDc, state.dib);
        int sx = pptSrc ? pptSrc->x : 0;
        int sy = pptSrc ? pptSrc->y : 0;
        BitBlt(memDc, 0, 0, state.width, state.height, hdcSrc, sx, sy, SRCCOPY);

        ProcessOsdPixelsFast(static_cast<BYTE*>(state.bits), state.width, state.height);

        POINT zeroPt{0, 0};
        BOOL res = pOriginalUpdateLayeredWindow(hWnd, hdcDst, pptDst, psize, memDc, &zeroPt, crKey, pblend, dwFlags);

        SelectObject(memDc, oldBmp);
        DeleteDC(memDc);
        return res;
    }

    return pOriginalUpdateLayeredWindow(hWnd, hdcDst, pptDst, psize, hdcSrc, pptSrc, crKey, pblend, dwFlags);
}

BOOL Wh_ModInit() {
    LoadSettings();

    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (!hUser32) return FALSE;

    pSetWindowCompositionAttribute = reinterpret_cast<SetWindowCompositionAttribute_t>(
        GetProcAddress(hUser32, "SetWindowCompositionAttribute"));

    void* pTarget = reinterpret_cast<void*>(GetProcAddress(hUser32, "UpdateLayeredWindow"));
    if (!pTarget) return FALSE;

    return Wh_SetFunctionHook(
        pTarget,
        reinterpret_cast<void*>(HookedUpdateLayeredWindow),
        reinterpret_cast<void**>(&pOriginalUpdateLayeredWindow));
}

void Wh_ModUninit() {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (auto& kv : g_windows) {
        if (kv.second.dib) DeleteObject(kv.second.dib);
    }
    g_windows.clear();
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    std::lock_guard<std::mutex> lock(g_mutex);
    for (auto& kv : g_windows) {
        if (IsWindow(kv.first)) {
            ApplyBackdropToWindow(kv.first);
        }
    }
}
