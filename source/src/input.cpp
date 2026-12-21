// Keyboard/mouse and controller at the same time (PCGamingWiki: the weapon wheel, the camera and the button prompts fight
// when both are used). With "last device used wins", whichever you touch last owns the input and the other is hidden from
// the game until you use it again. Small mouse jitters while playing on a controller do not count.
// Also: while the mod's menu is open, the game gets no keyboard, mouse or controller input.
#include "common.h"

volatile LONG g_owner = kOwnerAny;
static volatile DWORD s_pressUntil = 0;     // the mod's own key press is in flight
static POINT s_setPos; static DWORD s_setAt;        // where the game last put the pointer (it re-centres it every frame while playing)
static POINT s_frozen; static bool s_frozenValid;
// "Controller only" hides the keyboard and mouse from the game only once a controller is plugged in and has been used
// since the setting was chosen. Without that, picking it with the keyboard (or with no controller connected) left
// nothing that worked: the menus looked frozen, even after a restart.
static volatile LONG s_padUsedForMode = 0;
extern bool PadConnected();
bool SplitNoFocus();
static bool ControllerOnly() {
    if (SplitNoFocus()) return true;             // split screen: another player's copy has the keyboard and mouse
    if (cfg.inputMode != 2) { if (s_padUsedForMode) InterlockedExchange(&s_padUsedForMode, 0); return false; }
    if (!s_padUsedForMode || !PadConnected()) return false;
    return true;
}
static volatile LONG s_lastPad = 1;        // the last input came from a controller (the mod's on-screen keyboard shows)
bool InputLastWasPad() { return s_lastPad != 0; }
void InputSawKbm() { s_lastPad = 0; if (cfg.inputMode == 1 && g_owner != kOwnerKbm) InterlockedExchange(&g_owner, kOwnerKbm); }
void InputSawPad() { s_lastPad = 1; if (cfg.inputMode == 2 && !s_padUsedForMode) InterlockedExchange(&s_padUsedForMode, 1);
    if (cfg.inputMode == 1 && g_owner != kOwnerPad) InterlockedExchange(&g_owner, kOwnerPad); }
bool PadBlocksKbm() { return ControllerOnly() || (cfg.inputMode == 1 && g_owner == kOwnerPad); }
bool KbmBlocksPad() { return cfg.inputMode == 3 || (cfg.inputMode == 1 && g_owner == kOwnerKbm); }

// Window messages: return false to keep one from the game. (Window thread.)
bool InputFilterMessage(UINT m, WPARAM w, LPARAM l) {
    if (OverlayOpen()) return false;
    if (cfg.inputMode == 0 && (((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && w != VK_MENU && w != VK_CONTROL && w != VK_SHIFT && w != VK_LWIN && w != VK_RWIN && w != VK_SNAPSHOT) ||
        m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN)) s_lastPad = 0;      // (the other modes note it below)
    if ((int)(s_pressUntil - GetTickCount()) > 0 && (m == WM_KEYDOWN || m == WM_KEYUP)) return true;   // the mod's own key press
    if (cfg.inputMode == 0) return true;
    bool key = m == WM_KEYDOWN || m == WM_SYSKEYDOWN, click = m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_MBUTTONDOWN || m == WM_XBUTTONDOWN || m == WM_MOUSEWHEEL || m == WM_MOUSEHWHEEL;
    if (m == WM_MOUSEMOVE) {
        POINT p; GetCursorPos(&p);
        bool synthetic = GetTickCount() - s_setAt < 250 && abs(p.x - s_setPos.x) <= 1 && abs(p.y - s_setPos.y) <= 1;
        static POINT last; int dx = p.x - last.x, dy = p.y - last.y; last = p;
        if (!synthetic && (dx * dx + dy * dy) > 64) InputSawKbm();       // a real move, not a twitch
    } else if (key) { if (w != VK_MENU && w != VK_CONTROL && w != VK_SHIFT && w != VK_LWIN && w != VK_RWIN && w != VK_SNAPSHOT) InputSawKbm(); }
    else if (click) InputSawKbm();
    if (cfg.inputMode == 3) return true;
    if (!PadBlocksKbm()) return true;
    bool release = m == WM_KEYUP || m == WM_SYSKEYUP || m == WM_LBUTTONUP || m == WM_RBUTTONUP || m == WM_MBUTTONUP || m == WM_XBUTTONUP;
    return release;       // releases always reach the game, so nothing sticks
}

bool InputTaken();
// The game reads the mouse by putting the pointer in the middle and looking where it went.
typedef BOOL (WINAPI *GetCursorPos_t)(LPPOINT); typedef BOOL (WINAPI *SetCursorPos_t)(int, int);
typedef SHORT (WINAPI *GetAsyncKeyState_t)(int); typedef SHORT (WINAPI *GetKeyState_t)(int);
static GetCursorPos_t o_GetCursorPos; static SetCursorPos_t o_SetCursorPos; static GetAsyncKeyState_t o_GAKS; static GetKeyState_t o_GKS;
static BOOL WINAPI Hook_SetCursorPos(int x, int y) {
    if (FromGame(__builtin_return_address(0))) { s_setPos = { x, y }; s_setAt = GetTickCount(); if (InputTaken()) return TRUE; }
    return o_SetCursorPos(x, y);
}
#ifdef SOR_DEV
static volatile LONG s_gcpN = 0, s_gcpMoved = 0; static POINT s_gcpLast;     // dev: what the game read
#endif
static BOOL WINAPI Hook_GetCursorPos(LPPOINT p) {
    BOOL r = o_GetCursorPos(p);
#ifdef SOR_DEV
    if (r && p && FromGame(__builtin_return_address(0))) { InterlockedIncrement(&s_gcpN); if (GetTickCount() - s_setAt < 500 && (p->x != s_setPos.x || p->y != s_setPos.y)) InterlockedIncrement(&s_gcpMoved); }
#endif
    if (r && p && FromGame(__builtin_return_address(0))) {
        bool hide = InputTaken() || (PadBlocksKbm() && cfg.inputMode != 0);
        if (hide) {
            if (GetTickCount() - s_setAt < 500) *p = s_setPos;        // playing: "the mouse did not move"
            else { if (!s_frozenValid) { s_frozen = *p; s_frozenValid = true; } *p = s_frozen; }
        } else s_frozenValid = false;
#ifdef SOR_DEV
        s_gcpLast = *p;
#endif
    }
    return r;
}
#ifdef SOR_DEV
void DevMouseInfo() {
    POINT p; o_GetCursorPos(&p); RECT c = {}; GetClipCursor(&c); CURSORINFO ci = { sizeof ci }; GetCursorInfo(&ci);
    Log("dev: mouse: clipped to %ld,%ld - %ld,%ld, pointer %s", c.left, c.top, c.right, c.bottom, (ci.flags & CURSOR_SHOWING) ? "shown" : "hidden");
    Log("dev: mouse: owner %ld (pad blocks the mouse %d, menu %d, mode %d), pointer %ld,%ld, the game put it at %ld,%ld %lu ms ago; the game read it %ld times, %ld of them moved, last %ld,%ld",
        (long)g_owner, PadBlocksKbm(), InputTaken(), cfg.inputMode, p.x, p.y, s_setPos.x, s_setPos.y, GetTickCount() - s_setAt, (long)s_gcpN, (long)s_gcpMoved, s_gcpLast.x, s_gcpLast.y);
}
#endif
static volatile LONG s_devKeys[256];
void DevKeyState(int vk, bool down) { if (vk > 0 && vk < 256) InterlockedExchange(&s_devKeys[vk], down); }
// A key press made by the mod (skipping the intro video): the game sees it the way it sees a real one, and it does not
// count as "keyboard used" for the input owner.
void PressKey(int vk, int ms) {
    HWND w = GameWindow(); UINT sc = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC); LPARAM l = 1 | (sc << 16);
    s_pressUntil = GetTickCount() + ms + 500;
    DevKeyState(vk, true); if (w) PostMessageA(w, WM_KEYDOWN, vk, l);
    Sleep(ms); DevKeyState(vk, false); if (w) PostMessageA(w, WM_KEYUP, vk, l | 0xC0000000);
}
static SHORT WINAPI Hook_GAKS(int vk) {
    if (vk > 0 && vk < 256 && s_devKeys[vk] && FromGame(__builtin_return_address(0))) return (SHORT)0x8001;
    if (FromGame(__builtin_return_address(0)) && (InputTaken() || ControllerOnly() || (PadBlocksKbm() && vk >= VK_LBUTTON && vk <= VK_XBUTTON2))) return 0;
    return o_GAKS(vk);
}
static SHORT WINAPI Hook_GKS(int vk) {
    if (vk > 0 && vk < 256 && s_devKeys[vk] && FromGame(__builtin_return_address(0))) return (SHORT)0x8000;
    if (FromGame(__builtin_return_address(0)) && (InputTaken() || ControllerOnly())) return 0;
    return o_GKS(vk);
}
void InstallInput() {
    HookExport("user32.dll", "GetCursorPos", (void*)Hook_GetCursorPos, (void**)&o_GetCursorPos);
    HookExport("user32.dll", "SetCursorPos", (void*)Hook_SetCursorPos, (void**)&o_SetCursorPos);
    HookExport("user32.dll", "GetAsyncKeyState", (void*)Hook_GAKS, (void**)&o_GAKS);
    HookExport("user32.dll", "GetKeyState", (void*)Hook_GKS, (void**)&o_GKS);
}

// Button prompts (Options > Gameplay): which controller's art the game shows.
