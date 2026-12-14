// The game window: borderless fullscreen, a framed window that follows the resolution, the monitor, the mouse kept inside
// the window, Alt+Enter, and muting the game while it is in the background.
#include "common.h"
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <dxgi.h>

static HWND s_hwnd; static WNDPROC o_WndProc; static DWORD s_wndThread;
static UINT s_bufW, s_bufH; static bool s_swapWindowed = true;
static volatile LONG s_applyPending = 0;
static const UINT WM_SOR_PLACE = WM_APP + 0x5A0;    // window changes are made on the window's own thread
HWND GameWindow() { return s_hwnd; }
bool DisplayForceWindowed() { return cfg.windowMode != 0; }

static RECT MonitorRect(HWND w) {
    struct Ctx { int want, n; RECT r; bool found; } c = { cfg.monitor, 0, {}, false };
    if (cfg.monitor > 0) EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
        Ctx* c = (Ctx*)p; if (++c->n == c->want) { MONITORINFO mi = { sizeof mi }; GetMonitorInfoW(m, &mi); c->r = mi.rcMonitor; c->found = true; return FALSE; } return TRUE; }, (LPARAM)&c);
    if (c.found) return c.r;
    MONITORINFO mi = { sizeof mi }; GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi); return mi.rcMonitor;
}
static void Place() {
    HWND w = s_hwnd; if (!w || !IsWindow(w)) return;
    UINT async = GetCurrentThreadId() == s_wndThread ? 0 : SWP_ASYNCWINDOWPOS;   // never wait on the window's thread from the render thread
    RECT m = MonitorRect(w);
    if (cfg.windowMode == 1) {
        SetWindowLongPtrW(w, GWL_STYLE, (GetWindowLongPtrW(w, GWL_STYLE) & ~(WS_OVERLAPPEDWINDOW | WS_DLGFRAME)) | WS_POPUP | WS_VISIBLE);
        SetWindowLongPtrW(w, GWL_EXSTYLE, GetWindowLongPtrW(w, GWL_EXSTYLE) & ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_TOPMOST));
        SetWindowPos(w, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW | async);
    } else if (cfg.windowMode == 2 && s_bufW && s_bufH) {
        // a framed window whose inside is exactly the game's resolution (PCGamingWiki: the window size did not follow it)
        LONG st = (LONG)((GetWindowLongPtrW(w, GWL_STYLE) & ~WS_POPUP) | WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowLongPtrW(w, GWL_STYLE, st);
        RECT r = { 0, 0, (LONG)s_bufW, (LONG)s_bufH }; AdjustWindowRectEx(&r, st, FALSE, (DWORD)GetWindowLongPtrW(w, GWL_EXSTYLE));
        int ww = r.right - r.left, wh = r.bottom - r.top, x = m.left + ((m.right - m.left) - ww) / 2, y = m.top + ((m.bottom - m.top) - wh) / 2;
        if (y < m.top) y = m.top; if (x < m.left) x = m.left;
        SetWindowPos(w, HWND_NOTOPMOST, x, y, ww, wh, SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW | async);
    }
}
void DisplayApply() { InterlockedExchange(&s_applyPending, 1); }

// ------------------------------------------------------------ background mute (Windows' own volume mixer switch for this game)
static volatile LONG s_muteWant = -1;
static DWORD WINAPI MuteThread(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); LONG done = -1;
    for (;;) {
        Sleep(100); LONG want = s_muteWant; if (want == done || want < 0) continue;
        IMMDeviceEnumerator* en = nullptr; IMMDevice* dev = nullptr; IAudioSessionManager2* mgr = nullptr; IAudioSessionEnumerator* se = nullptr; int n = 0, hit = 0;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) &&
            SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) &&
            SUCCEEDED(mgr->GetSessionEnumerator(&se)) && SUCCEEDED(se->GetCount(&n))) {
            for (int i = 0; i < n; i++) { IAudioSessionControl* c = nullptr; IAudioSessionControl2* c2 = nullptr; ISimpleAudioVolume* v = nullptr; DWORD pid = 0;
                if (SUCCEEDED(se->GetSession(i, &c)) && SUCCEEDED(c->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&c2)) && SUCCEEDED(c2->GetProcessId(&pid)) &&
                    pid == GetCurrentProcessId() && SUCCEEDED(c->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&v))) { v->SetMute(want != 0, nullptr); hit++; }
                if (v) v->Release(); if (c2) c2->Release(); if (c) c->Release(); }
        }
        if (se) se->Release(); if (mgr) mgr->Release(); if (dev) dev->Release(); if (en) en->Release();
        if (hit) done = want; else if (want == 0) done = 0;    // nothing playing yet: try again later when muting
    }
}
void MuteProcess(bool mute) {
    static bool started = false; if (!started) { started = true; CloseHandle(CreateThread(nullptr, 0, MuteThread, nullptr, 0, nullptr)); }
    InterlockedExchange(&s_muteWant, mute ? 1 : 0);
}

// ------------------------------------------------------------ the window procedure (on the window's own thread)
static bool s_focus = true;
static LRESULT CALLBACK Hook_WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    bool eaten = false; LRESULT r = OverlayWndProc(h, m, w, l, &eaten);
    if (eaten) return r;
    switch (m) {
    case WM_SOR_PLACE: Place(); return 0;
    case WM_ACTIVATEAPP:
        s_focus = w != 0; if (!s_focus) ClipCursor(nullptr);
        if (cfg.muteInBackground) MuteProcess(!s_focus); else MuteProcess(false);
        if (!s_focus && cfg.runInBackground) return 0;     // the game never hears it lost the focus, so it does not pause
        break;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE && cfg.runInBackground) return 0;
        break;
    case WM_KILLFOCUS:
        if (cfg.runInBackground) return 0;
        break;
    case WM_SYSKEYDOWN:
        if (w == VK_RETURN && (l & (1 << 29)) && cfg.windowMode != 0) {     // Alt+Enter: borderless <-> framed window
            cfg.windowMode = cfg.windowMode == 1 ? 2 : 1; SaveSettings(); Place(); return 0; }
        break;
    case WM_SIZE:
        break;
    }
    // keyboard / mouse ownership (see input.cpp)
    bool kbm = (m >= WM_KEYFIRST && m <= WM_KEYLAST) || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || m == WM_INPUT;
    if (kbm) {
        extern bool InputFilterMessage(UINT m, WPARAM w, LPARAM l);
        if (!InputFilterMessage(m, w, l)) return m == WM_MOUSEMOVE ? 0 : DefWindowProcW(h, m, w, l);
    }
    return CallWindowProcW(o_WndProc, h, m, w, l);
}
static void Subclass(HWND w) {
    if (!w || s_hwnd == w || s_hwnd) return;     // one window: the one the game draws in
    s_hwnd = w; s_wndThread = GetWindowThreadProcessId(w, nullptr);
    o_WndProc = (WNDPROC)SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)Hook_WndProc);
    Log("Game window %p found", (void*)w);
    if (cfg.windowMode != 0) {   // DXGI's own Alt+Enter would go to exclusive fullscreen behind our back
        IDXGIFactory1* f = nullptr; typedef HRESULT (WINAPI *CF)(REFIID, void**);
        if (HMODULE d = GetModuleHandleA("dxgi.dll")) if (CF cf = (CF)GetProcAddress(d, "CreateDXGIFactory1")) if (SUCCEEDED(cf(__uuidof(IDXGIFactory1), (void**)&f)) && f) { f->MakeWindowAssociation(w, DXGI_MWA_NO_ALT_ENTER); f->Release(); }
    }
}
void DisplayOnSwapChain(HWND hwnd, unsigned w, unsigned h, bool windowed) {
    s_bufW = w; s_bufH = h; s_swapWindowed = windowed; Subclass(hwnd); DisplayApply();
}

// Called once per frame (render thread).
void DisplayPump() {
    HWND w = s_hwnd; if (!w) return;
    if (InterlockedExchange(&s_applyPending, 0)) PostMessageW(w, WM_SOR_PLACE, 0, 0);
    // Keep the mouse inside the window while the game hides the pointer (playing), not in menus or the overlay.
    static int was = -1; CURSORINFO ci = { sizeof ci }; GetCursorInfo(&ci);
    bool fg = GetForegroundWindow() == w, hidden = !(ci.flags & CURSOR_SHOWING);
    int want = cfg.clipCursor && fg && hidden && !OverlayOpen() ? 1 : 0;
    if (want) { RECT r; GetClientRect(w, &r); POINT a = { r.left, r.top }, b = { r.right, r.bottom }; ClientToScreen(w, &a); ClientToScreen(w, &b); RECT s = { a.x, a.y, b.x, b.y }; ClipCursor(&s); }
    else if (was == 1) ClipCursor(nullptr);
    was = want;
}

// ------------------------------------------------------------ Windows calls the game makes
typedef HWND (WINAPI *CreateWindowExW_t)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
typedef LONG (WINAPI *ChangeDisplaySettingsExW_t)(LPCWSTR, DEVMODEW*, HWND, DWORD, LPVOID);
typedef BOOL (WINAPI *SetWindowPos_t)(HWND, HWND, int, int, int, int, UINT);
typedef LONG_PTR (WINAPI *SetWindowLongPtrW_t)(HWND, int, LONG_PTR);
static CreateWindowExW_t o_CreateWindowExW; static ChangeDisplaySettingsExW_t o_CDS; static SetWindowPos_t o_SetWindowPos; static SetWindowLongPtrW_t o_SetWLP;
static HWND WINAPI Hook_CreateWindowExW(DWORD ex, LPCWSTR cls, LPCWSTR name, DWORD st, int x, int y, int w, int h, HWND p, HMENU m, HINSTANCE i, LPVOID lp) {
    bool game = FromGame(__builtin_return_address(0));
    HWND r = o_CreateWindowExW(ex, cls, name, st, x, y, w, h, p, m, i, lp); DWORD err = GetLastError();
    if (game) { char nm[128] = ""; if (name && !IS_INTRESOURCE(name)) WideCharToMultiByte(CP_UTF8, 0, name, -1, nm, sizeof nm, nullptr, nullptr);
        Log("Game made a window \"%s\" %dx%d at %d,%d style %08lx ex %08lx -> %p", nm, w, h, x, y, st, ex, (void*)r); }
    SetLastError(err); return r;     // the window the game draws in is taken over when its swap chain is made (DisplayOnSwapChain)
}
static LONG WINAPI Hook_CDS(LPCWSTR dev, DEVMODEW* dm, HWND h, DWORD fl, LPVOID lp) {
    if (FromGame(__builtin_return_address(0))) {
        if (dm) Log("Game asked to change the screen mode to %lux%lu @ %lu Hz (flags %lx)%s", dm->dmPelsWidth, dm->dmPelsHeight, dm->dmDisplayFrequency, fl, cfg.windowMode ? ": left alone (borderless window)" : "");
        if (dm && cfg.windowMode != 0 && !(fl & CDS_TEST)) return DISP_CHANGE_SUCCESSFUL;
    }
    return o_CDS(dev, dm, h, fl, lp);
}
static BOOL WINAPI Hook_SetWindowPos(HWND w, HWND after, int x, int y, int cx, int cy, UINT fl) {
    if (w == s_hwnd && cfg.windowMode == 1 && FromGame(__builtin_return_address(0)) && !(fl & SWP_NOSIZE)) {
        RECT m = MonitorRect(w); x = m.left; y = m.top; cx = m.right - m.left; cy = m.bottom - m.top; fl &= ~SWP_NOMOVE; if (after == HWND_TOPMOST) after = HWND_TOP;
    }
    return o_SetWindowPos(w, after, x, y, cx, cy, fl);
}
// The game asks GetFocus() whether its window has the focus (and pauses when it does not): "Keep running in the
// background" answers yes for the game's own window.
typedef HWND (WINAPI *GetFocus_t)(); static GetFocus_t o_GetFocus;
static HWND WINAPI Hook_GetFocus() {
    HWND r = o_GetFocus();
    if (cfg.runInBackground && s_hwnd && r != s_hwnd && FromGame(__builtin_return_address(0))) return s_hwnd;
    return r;
}
static LONG_PTR WINAPI Hook_SetWLP(HWND w, int idx, LONG_PTR v) {
    if (w == s_hwnd && s_hwnd && FromGame(__builtin_return_address(0))) {
        if (idx == GWLP_WNDPROC) { LONG_PTR old = (LONG_PTR)o_WndProc; o_WndProc = (WNDPROC)v; return old; }   // stay in front of the game's own
        if (idx == GWL_STYLE && cfg.windowMode == 1) v = (v & ~(WS_OVERLAPPEDWINDOW | WS_DLGFRAME)) | WS_POPUP;
        if (idx == GWL_STYLE && cfg.windowMode == 2) v = (v & ~WS_POPUP) | WS_OVERLAPPEDWINDOW;
        if (idx == GWL_EXSTYLE && cfg.windowMode != 0) v &= ~WS_EX_TOPMOST;
    }
    return o_SetWLP(w, idx, v);
}
void InstallDisplay() {
    HookExport("user32.dll", "CreateWindowExW", (void*)Hook_CreateWindowExW, (void**)&o_CreateWindowExW);
    HookExport("user32.dll", "ChangeDisplaySettingsExW", (void*)Hook_CDS, (void**)&o_CDS);
    HookExport("user32.dll", "SetWindowPos", (void*)Hook_SetWindowPos, (void**)&o_SetWindowPos);
    HookExport("user32.dll", "SetWindowLongPtrW", (void*)Hook_SetWLP, (void**)&o_SetWLP);
    HookExport("user32.dll", "GetFocus", (void*)Hook_GetFocus, (void**)&o_GetFocus);
}
