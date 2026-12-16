// ==WindhawkMod==
// @id              minimize-animation-fix
// @name            Minimize Animation Fix
// @description     Fixes window minimize animations on Windows 11 so they animate toward the correct taskbar button position even after icons are moved or reordered.
// @version         1.0.7
// @author          Mimi Kagari
// @include         explorer.exe
// @compilerOptions -luser32 -lcomctl32 -luiautomationcore -lole32 -loleaut32 -lpsapi
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Minimize Animation Fix

Fixes window minimize animations on Windows 11 so they always animate toward
the live taskbar button position (including after dragging/reordering icons).
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- show_desktop_to_buttons: true
  $name: Animate Show Desktop toward each app's taskbar button
  $description: >
    When enabled, Win+D / Show Desktop animates each window into its own
    taskbar button (falling back to the Show Desktop button if unmatched).
    When disabled, unmatched/empty rects fall back to the Show Desktop button.
- debug_logging: false
  $name: Debug logging
  $description: >
    Print diagnostic messages to the Windhawk log. Disable when not debugging.
*/
// ==/WindhawkModSettings==

#include <windhawk_api.h>
#include <windhawk_utils.h>

#include <windows.h>
#include <commctrl.h>
#include <psapi.h>
#include <uiautomation.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <string>
#include <vector>

// ─── Settings & Logging ──────────────────────────────────────────────────────

struct Settings {
    bool showDesktopToButtons = true;
    bool debugLogging         = false;
};

static Settings g_settings;

#define LOG(fmt, ...) \
    do { if (g_settings.debugLogging) Wh_Log(L"[MinAnimFix] " fmt, ##__VA_ARGS__); } while(0)

// ─── 16-bit SHELLHOOKINFO ABI Structs ────────────────────────────────────────

struct RECT16 {
    SHORT left;
    SHORT top;
    SHORT right;
    SHORT bottom;
};

struct SHELLHOOKINFO16 {
    HWND   hwnd;
    RECT16 rc;
};

static inline SHORT ClampToShort(LONG v)
{
    if (v < SHRT_MIN) return SHRT_MIN;
    if (v > SHRT_MAX) return SHRT_MAX;
    return static_cast<SHORT>(v);
}

// ─── COM Helpers ─────────────────────────────────────────────────────────────

template<typename T>
struct ComPtr {
    T* p = nullptr;
    ~ComPtr() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() { return p; }
    explicit operator bool() const { return p != nullptr; }
};

static const GUID local_CLSID_CUIAutomation =
    {0xff48dba4, 0x60ef, 0x4201, {0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e}};
static const GUID local_IID_IUIAutomation =
    {0x30cbe57d, 0xd9d0, 0x452a, {0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee}};

// ─── Async MTA UIA Button Cache ──────────────────────────────────────────────

struct CachedButton {
    HMONITOR     hMon;
    std::wstring name;
    std::wstring automationId;
    RECT         rc;
    bool         isShowDesktop;
};

static SRWLOCK                   g_cacheLock = SRWLOCK_INIT;
static std::vector<CachedButton> g_cachedButtons;

static HANDLE            g_hRefreshThread = nullptr;
static HANDLE            g_hRefreshEvent  = nullptr;
static std::atomic<bool> g_bStopping{false};

static void TriggerCacheRefresh()
{
    if (g_hRefreshEvent && !g_bStopping.load(std::memory_order_relaxed)) {
        SetEvent(g_hRefreshEvent);
    }
}

static void CollectTaskbarButtons(IUIAutomation* pAuto,
                                  IUIAutomationCondition* pCond,
                                  IUIAutomationCacheRequest* pCacheReq,
                                  HWND hTaskbar,
                                  std::vector<CachedButton>& out)
{
    if (!hTaskbar || !IsWindow(hTaskbar)) return;

    HMONITOR hMon = MonitorFromWindow(hTaskbar, MONITOR_DEFAULTTONEAREST);

    ComPtr<IUIAutomationElement> pRootEl;
    if (FAILED(pAuto->ElementFromHandle(hTaskbar, &pRootEl)) || !pRootEl) {
        return;
    }

    ComPtr<IUIAutomationElementArray> pElements;
    HRESULT hrFind = pCacheReq
        ? pRootEl->FindAllBuildCache(TreeScope_Descendants, pCond, pCacheReq, &pElements)
        : pRootEl->FindAll(TreeScope_Descendants, pCond, &pElements);
    if (FAILED(hrFind) || !pElements) {
        return;
    }

    int count = 0;
    pElements->get_Length(&count);

    for (int i = 0; i < count; i++) {
        ComPtr<IUIAutomationElement> pEl;
        if (FAILED(pElements->GetElement(i, &pEl)) || !pEl) continue;

        BSTR elAutoId = nullptr;
        if (pCacheReq) pEl->get_CachedAutomationId(&elAutoId);
        else           pEl->get_CurrentAutomationId(&elAutoId);
        std::wstring autoId = elAutoId ? elAutoId : L"";
        SysFreeString(elAutoId);

        BSTR elCls = nullptr;
        if (pCacheReq) pEl->get_CachedClassName(&elCls);
        else           pEl->get_CurrentClassName(&elCls);
        std::wstring cls = elCls ? elCls : L"";
        SysFreeString(elCls);

        bool isAppBtn = (autoId.rfind(L"Appid:", 0) == 0);
        bool isShowDesktopBtn = (cls == L"SystemTray.ShowDesktopButton");
        if (!isAppBtn && !isShowDesktopBtn) continue;

        RECT rc = {};
        HRESULT hrRc = pCacheReq
            ? pEl->get_CachedBoundingRectangle(&rc)
            : pEl->get_CurrentBoundingRectangle(&rc);
        if (FAILED(hrRc)) continue;
        if (rc.right <= rc.left || rc.bottom <= rc.top) continue;

        BSTR elName = nullptr;
        if (pCacheReq) pEl->get_CachedName(&elName);
        else           pEl->get_CurrentName(&elName);
        std::wstring name = elName ? elName : L"";
        SysFreeString(elName);

        size_t dashPos = name.rfind(L" - ");
        if (dashPos != std::wstring::npos) {
            name.erase(dashPos);
        }

        out.push_back({hMon, std::move(name), std::move(autoId), rc, isShowDesktopBtn});
    }
}

static DWORD WINAPI RefreshThreadProc(LPVOID)
{
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    ComPtr<IUIAutomation> pAuto;
    HRESULT hr = CoCreateInstance(local_CLSID_CUIAutomation, nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  local_IID_IUIAutomation,
                                  reinterpret_cast<void**>(&pAuto.p));
    if (FAILED(hr) || !pAuto) {
        Wh_Log(L"[MinAnimFix] CoCreateInstance(IUIAutomation) failed: 0x%08X", hr);
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return 1;
    }

    ComPtr<IUIAutomationCondition> pBtnCond;
    VARIANT vtBtn = {};
    vtBtn.vt   = VT_I4;
    vtBtn.lVal = UIA_ButtonControlTypeId;
    pAuto->CreatePropertyCondition(UIA_ControlTypePropertyId, vtBtn, &pBtnCond);

    ComPtr<IUIAutomationCacheRequest> pCacheReq;
    if (SUCCEEDED(pAuto->CreateCacheRequest(&pCacheReq)) && pCacheReq) {
        pCacheReq->AddProperty(UIA_AutomationIdPropertyId);
        pCacheReq->AddProperty(UIA_ClassNamePropertyId);
        pCacheReq->AddProperty(UIA_BoundingRectanglePropertyId);
        pCacheReq->AddProperty(UIA_NamePropertyId);
    }

    while (!g_bStopping.load(std::memory_order_relaxed)) {
        // Purely event-driven: zero wakeups / 0% CPU while idle.
        DWORD waitRes = WaitForSingleObject(g_hRefreshEvent, INFINITE);
        if (g_bStopping.load(std::memory_order_relaxed)) break;
        if (waitRes != WAIT_OBJECT_0) continue;

        // Debounce bursts (e.g. Win+D, opening/closing multiple windows, icon drags).
        Sleep(250);
        if (g_bStopping.load(std::memory_order_relaxed)) break;
        ResetEvent(g_hRefreshEvent);

        std::vector<CachedButton> fresh;
        if (pBtnCond) {
            HWND hPrimary = FindWindowW(L"Shell_TrayWnd", nullptr);
            if (hPrimary) {
                CollectTaskbarButtons(pAuto.p, pBtnCond.p, pCacheReq.p, hPrimary, fresh);
            }
            for (HWND h = FindWindowExW(nullptr, nullptr, L"Shell_SecondaryTrayWnd", nullptr); h;
                 h = FindWindowExW(nullptr, h, L"Shell_SecondaryTrayWnd", nullptr))
            {
                CollectTaskbarButtons(pAuto.p, pBtnCond.p, pCacheReq.p, h, fresh);
            }
        }

        AcquireSRWLockExclusive(&g_cacheLock);
        g_cachedButtons.swap(fresh);
        ReleaseSRWLockExclusive(&g_cacheLock);

        // Cooldown so rapid window churn can't hammer UIA back-to-back.
        Sleep(500);
    }

    if (SUCCEEDED(hrCom)) CoUninitialize();
    return 0;
}

static std::wstring GetProcessBaseName(DWORD pid)
{
    if (pid == GetCurrentProcessId()) {
        return L"explorer";
    }

    std::wstring result;
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProc) {
        WCHAR path[MAX_PATH] = {};
        DWORD size = ARRAYSIZE(path);
        if (QueryFullProcessImageNameW(hProc, 0, path, &size)) {
            const WCHAR* slash = wcsrchr(path, L'\\');
            const WCHAR* file = slash ? (slash + 1) : path;
            result = file;
            size_t dot = result.rfind(L'.');
            if (dot != std::wstring::npos) {
                result.erase(dot);
            }
        }
        CloseHandle(hProc);
    }
    return result;
}

static bool ContainsCaseInsensitive(const std::wstring& haystack, const std::wstring& needle)
{
    if (needle.empty() || haystack.empty()) return false;
    auto it = std::search(
        haystack.begin(), haystack.end(),
        needle.begin(), needle.end(),
        [](wchar_t ch1, wchar_t ch2) { return towlower(ch1) == towlower(ch2); });
    return it != haystack.end();
}

static bool IsTaskbarEligibleWindow(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd)) return false;
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_APPWINDOW) return true;
    if (exStyle & WS_EX_TOOLWINDOW) return false;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return false;
    return true;
}

static BOOL LookupCachedButtonRect(HWND hwnd, RECT* pOutRect,
                                   bool allowAppMatch,
                                   bool allowShowDesktopFallback)
{
    DWORD targetPid = 0;
    GetWindowThreadProcessId(hwnd, &targetPid);
    if (!targetPid) return FALSE;

    WCHAR targetTitleBuf[512] = {};
    InternalGetWindowText(hwnd, targetTitleBuf, ARRAYSIZE(targetTitleBuf));
    std::wstring targetTitle(targetTitleBuf);
    std::wstring procName = GetProcessBaseName(targetPid);
    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);

    int bestScore = 0;
    RECT bestRc = {};
    RECT showDesktopRc = {};
    bool hasShowDesktopRc = false;

    AcquireSRWLockShared(&g_cacheLock);
    for (const auto& btn : g_cachedButtons) {
        if (btn.isShowDesktop) {
            if (!hasShowDesktopRc || btn.hMon == hMon) {
                showDesktopRc = btn.rc;
                hasShowDesktopRc = true;
            }
            continue;
        }

        if (!allowAppMatch) continue;

        int score = 0;
        if (!targetTitle.empty()) {
            if (_wcsicmp(btn.name.c_str(), targetTitle.c_str()) == 0) {
                score += 20;
            } else if (ContainsCaseInsensitive(btn.name, targetTitle) ||
                       ContainsCaseInsensitive(targetTitle, btn.name))
            {
                score += 12;
            }
        }
        if (!procName.empty() &&
            (ContainsCaseInsensitive(btn.name, procName) ||
             ContainsCaseInsensitive(btn.automationId, procName)))
        {
            score += 8;
        }

        if (score == 0) continue;
        if (btn.hMon == hMon) score += 5;

        if (score > bestScore) {
            bestScore = score;
            bestRc = btn.rc;
        }
    }
    ReleaseSRWLockShared(&g_cacheLock);

    if (bestScore > 0) {
        *pOutRect = bestRc;
        return TRUE;
    }

    if (allowShowDesktopFallback) {
        if (hasShowDesktopRc) {
            *pOutRect = showDesktopRc;
            return TRUE;
        }
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(hMon, &mi)) {
            *pOutRect = { mi.rcMonitor.right - 12, mi.rcWork.bottom, mi.rcMonitor.right, mi.rcMonitor.bottom };
            return TRUE;
        }
    }

    return FALSE;
}

// ─── Taskman & Tray Subclassing ──────────────────────────────────────────────

static UINT              g_wmShellHook = 0;
static SRWLOCK           g_subclassedLock = SRWLOCK_INIT;
static std::vector<HWND> g_subclassedHwnds;
static ULONGLONG         g_lastShowDesktopTick = 0;

static bool IsCursorOnShowDesktopArea()
{
    POINT pt = {};
    if (!GetCursorPos(&pt)) return false;

    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    bool onShowDesktop = false;

    AcquireSRWLockShared(&g_cacheLock);
    for (const auto& btn : g_cachedButtons) {
        if (btn.isShowDesktop && btn.hMon == hMon) {
            RECT rc = btn.rc;
            InflateRect(&rc, 8, 8);
            if (PtInRect(&rc, pt)) {
                onShowDesktop = true;
                break;
            }
        }
    }
    ReleaseSRWLockShared(&g_cacheLock);

    if (onShowDesktop) return true;

    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfoW(hMon, &mi)) {
        if (pt.x >= mi.rcMonitor.right - 24 && pt.y >= mi.rcWork.bottom) {
            return true;
        }
    }
    return false;
}

static bool IsShowDesktopInProgress()
{
    ULONGLONG now = GetTickCount64();

    bool winDown = ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                   ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0);
    bool dmDown  = ((GetAsyncKeyState('D') & 0x8000) != 0) ||
                   ((GetAsyncKeyState('M') & 0x8000) != 0);

    if ((winDown && dmDown) || IsCursorOnShowDesktopArea()) {
        g_lastShowDesktopTick = now;
        return true;
    }

    return (g_lastShowDesktopTick != 0 && (now - g_lastShowDesktopTick) < 600);
}

static LRESULT CALLBACK TaskmanSubclassProc(HWND hWnd, UINT uMsg,
                                            WPARAM wParam, LPARAM lParam,
                                            DWORD_PTR dwRefData)
{
    if (uMsg == WM_COMMAND) {
        WORD cmd = LOWORD(wParam);
        if (cmd == 407 || cmd == 419) { // ToggleDesktop / MinimizeAll
            g_lastShowDesktopTick = GetTickCount64();
        }
    }

    if (g_wmShellHook && uMsg == g_wmShellHook) {
        if (wParam == HSHELL_GETMINRECT && lParam) {
            LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);

            auto* pInfo = reinterpret_cast<SHELLHOOKINFO16*>(lParam);
            if (pInfo && pInfo->hwnd && IsTaskbarEligibleWindow(pInfo->hwnd)) {
                bool showDesktop = IsShowDesktopInProgress();

                // During Show Desktop (Win+D / Win+M / Show Desktop button):
                // - If show_desktop_to_buttons is enabled: match each app's button
                //   (falling back to Show Desktop button if unmatched).
                // - If show_desktop_to_buttons is disabled: animate straight to the
                //   Show Desktop button.
                // Outside Show Desktop (normal minimize/restore & tray-opened apps):
                // - Only override when a real taskbar button matches; never fall
                //   back to the Show Desktop button.
                bool allowFallback = showDesktop;
                bool allowAppMatch = (!showDesktop || g_settings.showDesktopToButtons);

                LOG(L"HSHELL_GETMINRECT HWND %p: res=%lld origRc=[%d,%d,%d,%d] showDesktop=%d allowAppMatch=%d",
                    (void*)pInfo->hwnd, (long long)res,
                    pInfo->rc.left, pInfo->rc.top, pInfo->rc.right, pInfo->rc.bottom,
                    showDesktop ? 1 : 0, allowAppMatch ? 1 : 0);

                RECT rcFixed = {};
                if (LookupCachedButtonRect(pInfo->hwnd, &rcFixed, allowAppMatch, allowFallback)) {
                    pInfo->rc.left   = ClampToShort(rcFixed.left);
                    pInfo->rc.top    = ClampToShort(rcFixed.top);
                    pInfo->rc.right  = ClampToShort(rcFixed.right);
                    pInfo->rc.bottom = ClampToShort(rcFixed.bottom);

                    LOG(L"  -> Overwrote rc16=[%d,%d,%d,%d]",
                        pInfo->rc.left, pInfo->rc.top, pInfo->rc.right, pInfo->rc.bottom);
                    TriggerCacheRefresh();
                    return TRUE;
                }
            }
            return res;
        }

        if (wParam == HSHELL_WINDOWCREATED || wParam == HSHELL_WINDOWDESTROYED) {
            TriggerCacheRefresh();
        }
    } else if (uMsg == WM_DISPLAYCHANGE || uMsg == WM_LBUTTONUP ||
               uMsg == WM_CAPTURECHANGED)
    {
        TriggerCacheRefresh();
    }

    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

static void EnsureWindowSubclassed(HWND hwnd, bool moveToTop = false)
{
    if (!hwnd || !IsWindow(hwnd)) return;

    AcquireSRWLockExclusive(&g_subclassedLock);
    auto it = std::find(g_subclassedHwnds.begin(), g_subclassedHwnds.end(), hwnd);
    bool alreadyTracked = (it != g_subclassedHwnds.end());
    if (!alreadyTracked) {
        g_subclassedHwnds.push_back(hwnd);
    }
    ReleaseSRWLockExclusive(&g_subclassedLock);

    if (alreadyTracked && moveToTop) {
        WindhawkUtils::RemoveWindowSubclassFromAnyThread(hwnd, TaskmanSubclassProc);
    } else if (alreadyTracked) {
        return;
    }

    if (WindhawkUtils::SetWindowSubclassFromAnyThread(hwnd, TaskmanSubclassProc, 0)) {
        WCHAR cls[128] = {};
        GetClassNameW(hwnd, cls, ARRAYSIZE(cls));
        LOG(L"Subclassed HWND %p (%s) moveToTop=%d", (void*)hwnd, cls, moveToTop ? 1 : 0);
    }
}

static HWND ResolveTaskmanWindow()
{
    using GetTaskmanWindow_t = HWND(WINAPI*)();
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        auto pGetTaskmanWindow = reinterpret_cast<GetTaskmanWindow_t>(
            GetProcAddress(hUser32, "GetTaskmanWindow"));
        if (pGetTaskmanWindow) {
            HWND hTaskman = pGetTaskmanWindow();
            if (hTaskman && IsWindow(hTaskman)) {
                return hTaskman;
            }
        }
    }

    HWND hTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (hTray) {
        HWND hTaskSw = FindWindowExW(hTray, nullptr, L"MSTaskSwWClass", nullptr);
        if (hTaskSw) return hTaskSw;
    }
    return hTray;
}

static void SubclassAllTargets(bool moveToTop)
{
    HWND hTaskman = ResolveTaskmanWindow();
    if (hTaskman) {
        EnsureWindowSubclassed(hTaskman, moveToTop);
    }

    HWND hTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (hTray) {
        EnsureWindowSubclassed(hTray, moveToTop);
        HWND hTaskSw = FindWindowExW(hTray, nullptr, L"MSTaskSwWClass", nullptr);
        if (hTaskSw && hTaskSw != hTaskman) {
            EnsureWindowSubclassed(hTaskSw, moveToTop);
        }
    }
}

using SetTaskmanWindow_t = BOOL(WINAPI*)(HWND);
static SetTaskmanWindow_t g_origSetTaskmanWindow = nullptr;

BOOL WINAPI SetTaskmanWindow_Hook(HWND hwnd)
{
    BOOL ok = g_origSetTaskmanWindow(hwnd);
    if (ok && hwnd) {
        EnsureWindowSubclassed(hwnd, true);
    }
    return ok;
}

// ─── Mod Lifecycle ───────────────────────────────────────────────────────────

BOOL Wh_ModInit()
{
    // Only run in the explorer.exe instance that owns the taskbar.
    HWND hExistingTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (hExistingTray) {
        DWORD trayPid = 0;
        GetWindowThreadProcessId(hExistingTray, &trayPid);
        if (trayPid && trayPid != GetCurrentProcessId()) {
            return FALSE;
        }
    }

    Wh_Log(L"[MinAnimFix] Initializing in explorer.exe");

    g_settings.showDesktopToButtons = Wh_GetIntSetting(L"show_desktop_to_buttons") != 0;
    g_settings.debugLogging         = Wh_GetIntSetting(L"debug_logging")           != 0;

    g_wmShellHook = RegisterWindowMessageW(L"SHELLHOOK");
    if (!g_wmShellHook) {
        Wh_Log(L"[MinAnimFix] Failed to register SHELLHOOK message");
        return FALSE;
    }

    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        void* pSetTaskman = reinterpret_cast<void*>(GetProcAddress(hUser32, "SetTaskmanWindow"));
        if (pSetTaskman) {
            Wh_SetFunctionHook(pSetTaskman,
                               reinterpret_cast<void*>(SetTaskmanWindow_Hook),
                               reinterpret_cast<void**>(&g_origSetTaskmanWindow));
        }
    }

    g_hRefreshEvent = CreateEventW(nullptr, FALSE, TRUE, nullptr);
    g_bStopping = false;
    g_hRefreshThread = CreateThread(nullptr, 0, RefreshThreadProc, nullptr, 0, nullptr);

    SubclassAllTargets(false);
    return TRUE;
}

void Wh_ModAfterInit()
{
    SubclassAllTargets(true);
}

void Wh_ModUninit()
{
    Wh_Log(L"[MinAnimFix] Uninitializing");

    g_bStopping = true;
    if (g_hRefreshEvent) SetEvent(g_hRefreshEvent);
    if (g_hRefreshThread) {
        WaitForSingleObject(g_hRefreshThread, 1000);
        CloseHandle(g_hRefreshThread);
        g_hRefreshThread = nullptr;
    }
    if (g_hRefreshEvent) {
        CloseHandle(g_hRefreshEvent);
        g_hRefreshEvent = nullptr;
    }

    AcquireSRWLockExclusive(&g_subclassedLock);
    for (HWND hwnd : g_subclassedHwnds) {
        if (IsWindow(hwnd)) {
            WindhawkUtils::RemoveWindowSubclassFromAnyThread(hwnd, TaskmanSubclassProc);
        }
    }
    g_subclassedHwnds.clear();
    ReleaseSRWLockExclusive(&g_subclassedLock);
}

void Wh_ModSettingsChanged()
{
    g_settings.showDesktopToButtons = Wh_GetIntSetting(L"show_desktop_to_buttons") != 0;
    g_settings.debugLogging         = Wh_GetIntSetting(L"debug_logging")           != 0;
    Wh_Log(L"[MinAnimFix] Settings reloaded");
}
