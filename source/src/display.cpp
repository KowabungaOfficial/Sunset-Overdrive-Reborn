// The game window: borderless fullscreen, a framed window that follows the resolution, the monitor, the mouse kept inside
// the window, Alt+Enter, and muting the game while it is in the background.
#include "common.h"
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <dxgi.h>
#include <windowsx.h>
#include <math.h>

static HWND s_hwnd; static WNDPROC o_WndProc; static DWORD s_wndThread;
static UINT s_bufW, s_bufH; static bool s_swapWindowed = true;
static volatile LONG s_applyPending = 0;
static const UINT WM_SOR_PLACE = WM_APP + 0x5A0;    // window changes are made on the window's own thread
HWND GameWindow() { return s_hwnd; }
bool DisplayForceWindowed() { return cfg.windowMode != 0; }

bool WindowedBufferSize(UINT reqW, UINT reqH, UINT* w, UINT* h);
// While the picture is smaller or larger than the window (render scale, or a resolution unlike the screen's), the game is
// told the window's inside is the picture's size, so its menus and mouse are laid out for the picture; Windows scales
// the picture to the window, and mouse positions are scaled the same way.
static bool VirtualClient(int* w, int* h, int* realW = nullptr, int* realH = nullptr);
extern RECT g_tile; bool SplitGuest(); bool SplitNoFocus(); extern bool g_splitOnTop; int SplitPlayers();
static RECT MonitorRect(HWND w) {
    if (g_tile.right > g_tile.left && g_tile.bottom > g_tile.top) return g_tile;      // split screen: this player's part of the screen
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
    static int s_placed = 0;     // the window mode last put in place
    int was = s_placed; s_placed = cfg.windowMode;
    if (cfg.windowMode == 0) {
        // Back to the game's own mode after Borderless or Window: the frame the mod added stays unless it is taken off
        // again, leaving the game a title bar shorter (seen: 3840x2120 instead of 3840x2160). The game's own window is a
        // popup covering the screen.
        if (was == 0) return;
        SetWindowLongPtrW(w, GWL_STYLE, (GetWindowLongPtrW(w, GWL_STYLE) & ~(WS_OVERLAPPEDWINDOW | WS_DLGFRAME)) | WS_POPUP | WS_VISIBLE);
        SetWindowPos(w, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW | async);
        Log("Window mode: back to the game's own (full screen window %ldx%ld)", m.right - m.left, m.bottom - m.top);
        return;
    }
    if (cfg.windowMode == 1) {
        SetWindowLongPtrW(w, GWL_STYLE, (GetWindowLongPtrW(w, GWL_STYLE) & ~(WS_OVERLAPPEDWINDOW | WS_DLGFRAME)) | WS_POPUP | WS_VISIBLE);
        LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE) & ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_TOPMOST);
        ex &= ~(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);
        if (SplitNoFocus()) ex |= WS_EX_NOACTIVATE;                 // split screen: the keyboard and mouse are another player's
        if (SplitGuest()) ex |= WS_EX_TOOLWINDOW;                   // (and other players' copies stay out of the taskbar)
        if (g_splitOnTop) ex |= WS_EX_TOPMOST;                      // player 1's cutscene covers every other player's part
        SetWindowLongPtrW(w, GWL_EXSTYLE, ex);
        HWND after = g_splitOnTop ? HWND_TOPMOST : SplitPlayers() || SplitGuest() ? HWND_NOTOPMOST : HWND_TOP;
        SetWindowPos(w, after, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW | async | (SplitNoFocus() || g_splitOnTop ? SWP_NOACTIVATE : 0));
    } else if (cfg.windowMode == 2 && s_bufW && s_bufH) {
        // a framed window whose inside is exactly the game's resolution (PCGamingWiki: the window size did not follow it)
        LONG st = (LONG)((GetWindowLongPtrW(w, GWL_STYLE) & ~WS_POPUP) | WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowLongPtrW(w, GWL_STYLE, st);
        // The inside is the Resolution row's choice when there is one. Worked out from the picture's size (which is the
        // resolution times the render scale), a render scale change made the window from the old picture and the new
        // scale, the picture followed the window, and the two chased each other down to a tiny window (seen: 208x136).
        int sc = cfg.renderScale < 25 ? 25 : cfg.renderScale > 200 ? 200 : cfg.renderScale;   // the window shows the picture at 100%
        LONG cw = (LONG)(s_bufW * 100 / sc), ch = (LONG)(s_bufH * 100 / sc);
        if (cfg.resWidth >= 640 && cfg.resHeight >= 360) { cw = cfg.resWidth; ch = cfg.resHeight; }
        RECT r = { 0, 0, cw, ch }; AdjustWindowRectEx(&r, st, FALSE, (DWORD)GetWindowLongPtrW(w, GWL_EXSTYLE));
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
// Tells the game its window is the active one (WM_ACTIVATEAPP and WM_SETFOCUS, posted so they arrive on the window's
// thread) without taking the focus from any other window.
void GameTellActive() { if (s_hwnd) { PostMessageW(s_hwnd, WM_ACTIVATEAPP, TRUE, 0); PostMessageW(s_hwnd, WM_SETFOCUS, 0, 0); } }
static LRESULT CALLBACK Hook_WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    bool eaten = false; LRESULT r = OverlayWndProc(h, m, w, l, &eaten);
    if (eaten) return r;
    switch (m) {
    case WM_SOR_PLACE: Place();
        // split screen: another player's copy never takes the focus, so tell the game it is active once (it then reads
        // its controller like a game in front)
        if (SplitGuest()) { static bool told = false; if (!told) { told = true; GameTellActive(); Log("Split screen: this copy told it is the active game"); } }
        return 0;
    case WM_MOUSEACTIVATE: if (SplitNoFocus()) return MA_NOACTIVATE; break;    // split screen: only the keyboard player's copy takes the focus
    case WM_ACTIVATEAPP:
        s_focus = w != 0; if (!s_focus) ClipCursor(nullptr);
        if (SplitGuest()) MuteProcess(true);         // split screen: player 1's copy plays the sound
        else if (cfg.muteInBackground) MuteProcess(!s_focus); else MuteProcess(false);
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
        if (w != SIZE_MINIMIZED) { int vw, vh; if (VirtualClient(&vw, &vh)) l = MAKELPARAM(vw, vh); }
        break;
    }
    if ((m >= WM_MOUSEMOVE && m <= WM_MBUTTONDBLCLK) || (m >= WM_XBUTTONDOWN && m <= WM_XBUTTONDBLCLK)) {
        int vw, vh, rw, rh;
        if (VirtualClient(&vw, &vh, &rw, &rh) && rw > 0 && rh > 0)
            l = MAKELPARAM((short)GET_X_LPARAM(l) * vw / rw, (short)GET_Y_LPARAM(l) * vh / rh);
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
#ifdef SOR_DEV
    Log("dev: the game's window procedure is at +0x%llx", (unsigned long long)((uintptr_t)o_WndProc - (uintptr_t)g_exe));
#endif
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
    extern bool InputTaken(); int want = cfg.clipCursor && fg && hidden && !InputTaken() ? 1 : 0;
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
#ifdef SOR_DEV
    { static int n = 0; static DWORD last = 0; if (n < 12 && GetTickCount() - last > 2000) { n++; last = GetTickCount();
        Log("dev: GetFocus from +0x%llx: %p (game window %p, background %d)", (unsigned long long)((uintptr_t)__builtin_return_address(0) - (uintptr_t)g_exe), (void*)r, (void*)s_hwnd, cfg.runInBackground); } }
#endif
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
typedef BOOL (WINAPI *GetClientRect_t)(HWND, LPRECT); typedef BOOL (WINAPI *PtConv_t)(HWND, LPPOINT);
static GetClientRect_t o_GetClientRect; static PtConv_t o_ScreenToClient, o_ClientToScreen;
static bool VirtualClient(int* w, int* h, int* realW, int* realH) {
    HWND hw = s_hwnd; if (!hw || !cfg.windowMode || !o_GetClientRect) return false;
    RECT r; if (!o_GetClientRect(hw, &r)) return false;
    int cw = r.right - r.left, ch = r.bottom - r.top; if (cw <= 0 || ch <= 0) return false;
    if (realW) *realW = cw; if (realH) *realH = ch;
    UINT pw, ph; if (!WindowedBufferSize((UINT)cw, (UINT)ch, &pw, &ph)) return false;
    if ((int)pw == cw && (int)ph == ch) return false;
    *w = (int)pw; *h = (int)ph; return true;
}
static BOOL WINAPI Hook_GetClientRect(HWND hw, LPRECT r) {
    BOOL ok = o_GetClientRect(hw, r); int vw, vh;
    if (ok && r && hw == s_hwnd && FromGame(__builtin_return_address(0)) && VirtualClient(&vw, &vh)) { r->left = r->top = 0; r->right = vw; r->bottom = vh; }
    return ok;
}
static BOOL WINAPI Hook_ScreenToClient(HWND hw, LPPOINT p) {
    BOOL ok = o_ScreenToClient(hw, p); int vw, vh, rw, rh;
    if (ok && p && hw == s_hwnd && FromGame(__builtin_return_address(0)) && VirtualClient(&vw, &vh, &rw, &rh)) { p->x = p->x * vw / rw; p->y = p->y * vh / rh; }
    return ok;
}
static BOOL WINAPI Hook_ClientToScreen(HWND hw, LPPOINT p) {
    int vw, vh, rw, rh;
    if (p && hw == s_hwnd && FromGame(__builtin_return_address(0)) && VirtualClient(&vw, &vh, &rw, &rh)) { p->x = p->x * rw / vw; p->y = p->y * rh / vh; }
    return o_ClientToScreen(hw, p);
}

void InstallDisplay() {
    HookExport("user32.dll", "CreateWindowExW", (void*)Hook_CreateWindowExW, (void**)&o_CreateWindowExW);
    HookExport("user32.dll", "ChangeDisplaySettingsExW", (void*)Hook_CDS, (void**)&o_CDS);
    HookExport("user32.dll", "SetWindowPos", (void*)Hook_SetWindowPos, (void**)&o_SetWindowPos);
    HookExport("user32.dll", "SetWindowLongPtrW", (void*)Hook_SetWLP, (void**)&o_SetWLP);
    HookExport("user32.dll", "GetFocus", (void*)Hook_GetFocus, (void**)&o_GetFocus);
    HookExport("user32.dll", "GetClientRect", (void*)Hook_GetClientRect, (void**)&o_GetClientRect);
    HookExport("user32.dll", "ScreenToClient", (void*)Hook_ScreenToClient, (void**)&o_ScreenToClient);
    HookExport("user32.dll", "ClientToScreen", (void*)Hook_ClientToScreen, (void**)&o_ClientToScreen);
}

// ------------------------------------------------------------ resolution
// The game offers only 16:9 heights (900p, 1080p, 1440p, 2160p) and makes the width from the height, so on a 21:9 or
// 16:10 screen the picture is letterboxed or stretched. Its display code takes the width and height in one function
// (0x1e3c2e0, called whenever the video settings are applied); the mod passes its own choice there instead: any
// resolution the monitor offers, times the render scale. The window keeps filling the screen and the picture is
// scaled to it.
#include "MinHook.h"
static const uint32_t kSetResolution = 0x1e3c2e0;
typedef void (*SetRes_t)(void* display, bool fullscreen, int w, int h);
static SetRes_t o_SetRes; static void* s_display; static bool s_full; static int s_gameW, s_gameH;
static RECT MonitorRect(HWND w);
static int Scaled(int v) { int sc = cfg.renderScale < 25 ? 25 : cfg.renderScale > 200 ? 200 : cfg.renderScale; return ((v * sc + 50) / 100 + 1) & ~1; }
// The size the game's picture is drawn at while it runs in a window (borderless or framed): the Resolution row's choice,
// else the game's own Display Resolution (in borderless, with the monitor's shape so a 21:9 screen stays 21:9), times
// the render scale. The window keeps its size and Windows scales the picture to it.
bool WindowedBufferSize(UINT reqW, UINT reqH, UINT* w, UINT* h) {
    if (!cfg.windowMode) return false;                       // the game decides: exclusive fullscreen sizes stay its own
    int bw, bh;
    if (cfg.resWidth >= 640 && cfg.resHeight >= 360) { bw = cfg.resWidth; bh = cfg.resHeight; }
    else if (s_gameW > 0 && s_gameH > 0) {
        bh = s_gameH; bw = s_gameW;
        if (cfg.windowMode == 1 && s_hwnd) { RECT m = MonitorRect(s_hwnd); int mw = m.right - m.left, mh = m.bottom - m.top;
            if (mw > 0 && mh > 0) { if (bh > mh) bh = mh; bw = (int)((long long)bh * mw / mh) & ~1; } }
    } else if (cfg.renderScale != 100) {
        RECT r; if (s_hwnd && o_GetClientRect && o_GetClientRect(s_hwnd, &r) && r.right > r.left) { bw = r.right - r.left; bh = r.bottom - r.top; } else { bw = (int)reqW; bh = (int)reqH; } }
    else return false;
    if (bw < 640 || bh < 360) return false;
    *w = (UINT)Scaled(bw); *h = (UINT)Scaled(bh);
    return *w != reqW || *h != reqH;
}
int ResolutionList(int (*out)[2], int max);
static void Hook_SetRes(void* d, bool full, int w, int h) {
    s_display = d; s_full = full; s_gameW = w; s_gameH = h;
    int nw = w, nh = h; UINT pw, ph;
    if (!cfg.windowMode) {        // exclusive fullscreen: a real screen mode (Automatic: the screen's largest, its native one)
        if (cfg.resWidth >= 640 && cfg.resHeight >= 360) { nw = cfg.resWidth; nh = cfg.resHeight; }
        else { int m[48][2]; if (ResolutionList(m, 48) > 0) { nw = m[0][0]; nh = m[0][1]; } } }
    else if (WindowedBufferSize((UINT)w, (UINT)h, &pw, &ph)) { nw = (int)pw; nh = (int)ph; }   // in a window: the picture's size, so menus are laid out for it
    if (nw != w || nh != h) Log("Resolution: the game asked for %dx%d, the mod's choice is %dx%d", w, h, nw, nh);
    o_SetRes(d, full, nw, nh);
#ifdef SOR_DEV
    { const int* dd = (const int*)((uint8_t*)d + 0xc); Log("dev: SetResolution(%p, %d, %d, %d) -> display %dx%d", d, full, nw, nh, dd[0], dd[1]); }
#endif
}
static void ApplyJob(void*) {
    if (!cfg.windowMode) { if (s_display) Hook_SetRes(s_display, s_full, s_gameW, s_gameH); return; }   // exclusive fullscreen: a new screen mode
    // In a window: the game's own size fields (its menus are laid out from them) take the picture's size, then the
    // game is told the window's size again, which makes it resize its picture (to the size the mod picks).
    HWND w = s_hwnd; RECT r; if (!w || !GetClientRect(w, &r)) return;
    UINT pw = (UINT)(r.right - r.left), ph = (UINT)(r.bottom - r.top), nw, nh;
    if (s_display && (WindowedBufferSize(pw, ph, &nw, &nh) || (nw = pw, nh = ph, true))) { ((int*)((uint8_t*)s_display + 0xc))[0] = (int)nw; ((int*)((uint8_t*)s_display + 0xc))[1] = (int)nh; }
    PostMessageW(w, WM_SIZE, SIZE_RESTORED, MAKELPARAM(pw, ph));
}
void ApplyResolution() { if (!RunOnGameThread(ApplyJob, nullptr)) ApplyJob(nullptr); }
int ResolutionList(int (*out)[2], int max) {
    HWND w = GameWindow(); HMONITOR mon = MonitorFromWindow(w ? w : GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi; mi.cbSize = sizeof mi; if (!GetMonitorInfoW(mon, &mi)) return 0;
    int n = 0; DEVMODEW dm; dm.dmSize = sizeof dm;
    for (DWORD i = 0; EnumDisplaySettingsW(mi.szDevice, i, &dm) && n < max; i++) {
        int x = (int)dm.dmPelsWidth, y = (int)dm.dmPelsHeight; if (x < 1024 || y < 600) continue;
        bool dup = false; for (int k = 0; k < n; k++) if (out[k][0] == x && out[k][1] == y) dup = true;
        if (!dup) { out[n][0] = x; out[n][1] = y; n++; }
    }
    for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++)
        if ((long long)out[b][0] * out[b][1] > (long long)out[a][0] * out[a][1] || ((long long)out[b][0] * out[b][1] == (long long)out[a][0] * out[a][1] && out[b][0] > out[a][0])) {
            int t0 = out[a][0], t1 = out[a][1]; out[a][0] = out[b][0]; out[a][1] = out[b][1]; out[b][0] = t0; out[b][1] = t1; }
    return n;
}
void InstallResolution() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    uint8_t* p = (uint8_t*)g_exe + kSetResolution;
    static const uint8_t sig[] = { 0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x81,0xec,0x90,0x01,0x00,0x00 };
    if (memcmp(p, sig, sizeof sig)) { Log("Resolution: code not as expected, the game's own resolutions only"); return; }
    if (MH_CreateHook(p, (void*)Hook_SetRes, (void**)&o_SetRes) == MH_OK && MH_EnableHook(p) == MH_OK) Log("Resolution: any resolution and render scale available");
}
