// The mod's menu: F10 or Back + Start on a controller. Mouse, keyboard and controller all work in it, and while it is
// open the game gets no input. Everything applies at once and is saved when the menu closes; the few options the engine
// only reads at launch say so, and the menu offers a restart.
#include "common.h"
#include <d3d11.h>
#include <shellapi.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_dx11.h"

void RequestScreenshot();
void DevDumpNow();
static bool s_init = false;
static volatile LONG s_open = 0, s_toggle = 0;
static bool s_wasOpen = false, s_dirty = false;
static HWND s_hwnd; static ID3D11Device* s_dev; static ID3D11DeviceContext* s_ctx;
static DWORD s_startTick;
static int s_page = 0;
static char s_nameDraft[32]; static bool s_nameInit = false;      // the name editor (page 6)
static bool s_nameEnter = false;          // the name editor: ENTER on the keyboard (there it means "done", not "press the key in focus")
static bool s_menuShown = false;     // the menu was drawn last frame
static bool s_vkFellBack = false;
void VulkanFellBack() { s_vkFellBack = true; }
static Settings s_launch;     // the settings the game was started with (for "needs a restart")
bool OverlayOpen() { return s_open != 0; }
static bool InputLastWasPadForOverlay() { extern bool InputLastWasPad(); return InputLastWasPad(); }
// The mod's own screens that take the game's input (the menu, an open teleport panel): the mouse and keys stay away from the game.
bool InputTaken() { extern bool TpFocused(); return s_open != 0 || TpFocused(); }
void OverlaySetPage(int p) { s_page = p; }
void OverlayToggle() { InterlockedExchange(&s_toggle, 1); }
void OverlayShowPage(int p) { s_page = p; if (!OverlayOpen()) OverlayToggle(); }

// ------------------------------------------------------------ input from the window thread
#include <windowsx.h>
static unsigned s_frameW = 0, s_frameH = 0;      // the picture the overlay drew on last
void OverlaySize(unsigned* w, unsigned* h) { *w = s_frameW; *h = s_frameH; }
struct Ev { UINT m; WPARAM w; LPARAM l; };
static Ev s_q[256]; static volatile LONG s_qn = 0; static SRWLOCK s_qLock = SRWLOCK_INIT;
static void Push(UINT m, WPARAM w, LPARAM l) { AcquireSRWLockExclusive(&s_qLock); if (s_qn < 256) s_q[s_qn++] = { m, w, l }; ReleaseSRWLockExclusive(&s_qLock); }
LRESULT OverlayWndProc(HWND h, UINT m, WPARAM w, LPARAM l, bool* eaten) {
    *eaten = false;
    bool down = m == WM_KEYDOWN || m == WM_SYSKEYDOWN, up = m == WM_KEYUP || m == WM_SYSKEYUP;
    extern bool SplitJoinOpen(); extern bool SplitJoinKey(UINT);
    if (SplitJoinOpen() && !OverlayOpen()) {          // split screen's join screen: ENTER joins with the keyboard, ESC leaves, SPACE starts
        if (down && (!(l & 0x40000000) || w == VK_BACK)) SplitJoinKey((UINT)w);
        if (m == WM_CHAR) { extern void SplitJoinChar(wchar_t); SplitJoinChar((wchar_t)w); }
        if (down || up || m == WM_CHAR || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_LBUTTONUP && m != WM_RBUTTONUP)) { *eaten = !up; return 0; }
        return 0;
    }
    extern bool StoryPickOpen(); extern void StoryPickKey(UINT);
    if (StoryPickOpen() && !OverlayOpen()) {          // the story mission picker: arrows, SPACE ticks, ENTER starts, ESC cancels
        if (down && !(l & 0x40000000)) StoryPickKey((UINT)w);
        if (down || up || m == WM_CHAR || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_LBUTTONUP && m != WM_RBUTTONUP)) { *eaten = !up; return 0; }
        return 0;
    }
    extern bool UpdatePromptOpen(); extern void UpdatePromptKey(UINT); extern void UpdatePromptMouse(float, float, bool);
    if (UpdatePromptOpen() && !OverlayOpen()) {      // the update question: arrows, ENTER, ESC, or the mouse
        if (down && !(l & 0x40000000)) UpdatePromptKey((UINT)w);
        if (m == WM_LBUTTONDOWN) { RECT cr; GetClientRect(h, &cr); extern void OverlaySize(unsigned*, unsigned*); unsigned bw = 0, bh = 0; OverlaySize(&bw, &bh);
            float sx = cr.right > 0 && bw ? bw / (float)cr.right : 1, sy = cr.bottom > 0 && bh ? bh / (float)cr.bottom : 1;
            UpdatePromptMouse(GET_X_LPARAM(l) * sx, GET_Y_LPARAM(l) * sy, true); }
        if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT) { SetCursor(nullptr); *eaten = true; return TRUE; }
        if (down || up || m == WM_CHAR || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_LBUTTONUP && m != WM_RBUTTONUP)) { *eaten = !up; return 0; }
        return 0;
    }
    extern bool MpOpen(); extern void MpKey(UINT); extern void MpChar(wchar_t); extern void MpMouse(float, float, bool);
    if (MpOpen() && !OverlayOpen()) {                // the Multiplayer screen: arrows, ENTER, ESC, typing, or the mouse
        bool rep = l & 0x40000000;
        if (down && (!rep || w == VK_BACK || w == VK_UP || w == VK_DOWN || w == VK_LEFT || w == VK_RIGHT)) MpKey((UINT)w);
        if (m == WM_CHAR) MpChar((wchar_t)w);
        if (m == WM_LBUTTONDOWN || m == WM_MOUSEMOVE) { RECT cr; GetClientRect(h, &cr); unsigned bw = 0, bh = 0; OverlaySize(&bw, &bh);
            float sx = cr.right > 0 && bw ? bw / (float)cr.right : 1, sy = cr.bottom > 0 && bh ? bh / (float)cr.bottom : 1;
            MpMouse(GET_X_LPARAM(l) * sx, GET_Y_LPARAM(l) * sy, m == WM_LBUTTONDOWN); }
        if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT) { SetCursor(nullptr); *eaten = true; return TRUE; }
        if ((down || up) && (int)w == cfg.menuKey) { if (down && !rep) OverlayToggle(); *eaten = true; return 0; }
        if (down || up || m == WM_CHAR || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_LBUTTONUP && m != WM_RBUTTONUP)) { *eaten = !up; return 0; }
        return 0;
    }
    extern bool TpPanelShown(); extern bool TpFocused(); extern bool TpKey(UINT); extern void TpMouse(float, float, bool);
    if (!OverlayOpen() && TpPanelShown()) {           // a teleport request: F6 opens the panel; open, it takes the keys and the mouse
        if ((down || up) && (int)w == cfg.tpKey) { if (down && !(l & 0x40000000)) TpKey((UINT)w); *eaten = true; return 0; }
        if (TpFocused()) {
            if (down && (!(l & 0x40000000) || w == VK_LEFT || w == VK_RIGHT)) TpKey((UINT)w);
            if (m == WM_LBUTTONDOWN || m == WM_MOUSEMOVE) { RECT cr; GetClientRect(h, &cr); unsigned bw = 0, bh = 0; OverlaySize(&bw, &bh);
                float sx = cr.right > 0 && bw ? bw / (float)cr.right : 1, sy = cr.bottom > 0 && bh ? bh / (float)cr.bottom : 1;
                TpMouse(GET_X_LPARAM(l) * sx, GET_Y_LPARAM(l) * sy, m == WM_LBUTTONDOWN); }
            if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT) { SetCursor(nullptr); *eaten = true; return TRUE; }
            if ((down || up) && (int)w == cfg.menuKey) { if (down && !(l & 0x40000000)) OverlayToggle(); *eaten = true; return 0; }
            if (down || up || m == WM_CHAR || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_LBUTTONUP && m != WM_RBUTTONUP)) { *eaten = !up; return 0; }
            return 0;
        }
    }
    if ((down || up) && (int)w == cfg.menuKey) { if (down && !(l & 0x40000000)) OverlayToggle(); *eaten = true; return 0; }
    if ((down || up) && cfg.screenshotKey && (int)w == cfg.screenshotKey) { if (down && !(l & 0x40000000)) RequestScreenshot(); *eaten = true; return 0; }
#ifdef SOR_DEV
    if (down && w == VK_F11 && (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000)) { DevDumpNow(); *eaten = true; return 0; }
#endif
    if (!OverlayOpen()) return 0;
    if (down && w == VK_ESCAPE) { OverlayToggle(); *eaten = true; return 0; }
    if (m == WM_KEYDOWN || m == WM_KEYUP || m == WM_SYSKEYDOWN || m == WM_SYSKEYUP || m == WM_CHAR || m == WM_MOUSEWHEEL) {
        Push(m, w, l); *eaten = !(m == WM_KEYUP || m == WM_SYSKEYUP); return 0;     // releases still reach the game
    }
    if (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) { *eaten = !(m == WM_LBUTTONUP || m == WM_RBUTTONUP || m == WM_MBUTTONUP); return 0; }
    if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT) { SetCursor(nullptr); *eaten = true; return TRUE; }
    return 0;
}
static volatile LONG64 s_padWord = 0;
void OverlayPadInput(WORD b, SHORT lx, SHORT ly, BYTE lt, BYTE rt) {
    LONG64 v = (LONG64)b | ((LONG64)(uint16_t)lx << 16) | ((LONG64)(uint16_t)ly << 32) | ((LONG64)lt << 48) | ((LONG64)rt << 56);
    InterlockedExchange64(&s_padWord, v);
}
static ImGuiKey MapKey(WPARAM w) {
    switch (w) {
    case VK_TAB: return ImGuiKey_Tab; case VK_LEFT: return ImGuiKey_LeftArrow; case VK_RIGHT: return ImGuiKey_RightArrow; case VK_UP: return ImGuiKey_UpArrow;
    case VK_DOWN: return ImGuiKey_DownArrow; case VK_PRIOR: return ImGuiKey_PageUp; case VK_NEXT: return ImGuiKey_PageDown; case VK_HOME: return ImGuiKey_Home;
    case VK_END: return ImGuiKey_End; case VK_INSERT: return ImGuiKey_Insert; case VK_DELETE: return ImGuiKey_Delete; case VK_BACK: return ImGuiKey_Backspace;
    case VK_SPACE: return ImGuiKey_Space; case VK_RETURN: return ImGuiKey_Enter; case VK_ESCAPE: return ImGuiKey_Escape;
    case VK_CONTROL: return ImGuiKey_LeftCtrl; case VK_SHIFT: return ImGuiKey_LeftShift; case VK_MENU: return ImGuiKey_LeftAlt;
    case 'A': return ImGuiKey_A; case 'C': return ImGuiKey_C; case 'V': return ImGuiKey_V; case 'X': return ImGuiKey_X; case 'Z': return ImGuiKey_Z; case 'Y': return ImGuiKey_Y;
    } return ImGuiKey_None;
}
static void FeedInput(unsigned w, unsigned h) {
    ImGuiIO& io = ImGui::GetIO();
    Ev q[256]; int n; AcquireSRWLockExclusive(&s_qLock); n = s_qn; memcpy(q, s_q, n * sizeof(Ev)); s_qn = 0; ReleaseSRWLockExclusive(&s_qLock);
    for (int i = 0; i < n; i++) {
        const Ev& e = q[i];
        if (e.m == WM_CHAR) { if (e.w > 0 && e.w < 0x10000) io.AddInputCharacterUTF16((unsigned short)e.w); }
        else if (e.m == WM_MOUSEWHEEL) io.AddMouseWheelEvent(0, (float)GET_WHEEL_DELTA_WPARAM(e.w) / WHEEL_DELTA);
        else if (s_page == 6 && (e.w == VK_RETURN || e.w == VK_SPACE)) { if (e.w == VK_RETURN && e.m == WM_KEYDOWN) s_nameEnter = true; }   // typed, not pressing the key in focus
        else { bool d = e.m == WM_KEYDOWN || e.m == WM_SYSKEYDOWN; ImGuiKey k = MapKey(e.w); if (k != ImGuiKey_None) io.AddKeyEvent(k, d);
            if (e.w == VK_CONTROL) io.AddKeyEvent(ImGuiMod_Ctrl, d); if (e.w == VK_SHIFT) io.AddKeyEvent(ImGuiMod_Shift, d); }
    }
    // mouse: read directly (the cursor the game hides is drawn by the menu)
    POINT p; GetCursorPos(&p); RECT r = { 0, 0, (LONG)w, (LONG)h };
    if (s_hwnd) { ScreenToClient(s_hwnd, &p); GetClientRect(s_hwnd, &r); }
    float sx = r.right > 0 ? (float)w / r.right : 1, sy = r.bottom > 0 ? (float)h / r.bottom : 1;
    bool fg = GetForegroundWindow() == s_hwnd;
    io.AddMousePosEvent(fg ? p.x * sx : -FLT_MAX, fg ? p.y * sy : -FLT_MAX);
    io.AddMouseButtonEvent(0, fg && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)); io.AddMouseButtonEvent(1, fg && (GetAsyncKeyState(VK_RBUTTON) & 0x8000));
    // controller
    LONG64 v = s_padWord; WORD b = (WORD)v; SHORT lx = (SHORT)(v >> 16), ly = (SHORT)(v >> 32);
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, b & 0x1000); io.AddKeyEvent(ImGuiKey_GamepadFaceRight, b & 0x2000); io.AddKeyEvent(ImGuiKey_GamepadFaceLeft, b & 0x4000); io.AddKeyEvent(ImGuiKey_GamepadFaceUp, b & 0x8000);
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, b & 1); io.AddKeyEvent(ImGuiKey_GamepadDpadDown, b & 2); io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, b & 4); io.AddKeyEvent(ImGuiKey_GamepadDpadRight, b & 8);
    io.AddKeyEvent(ImGuiKey_GamepadL1, b & 0x100); io.AddKeyEvent(ImGuiKey_GamepadR1, b & 0x200);
    auto ax = [&](ImGuiKey k, float val) { val = val < 0.25f ? 0 : (val - 0.25f) / 0.75f; io.AddKeyAnalogEvent(k, val > 0.1f, val); };
    ax(ImGuiKey_GamepadLStickLeft, -lx / 32767.f); ax(ImGuiKey_GamepadLStickRight, lx / 32767.f); ax(ImGuiKey_GamepadLStickUp, ly / 32767.f); ax(ImGuiKey_GamepadLStickDown, -ly / 32767.f);
}

// ------------------------------------------------------------ look
static ImFont *s_body, *s_head, *s_big, *s_btn;   // s_btn: Windows' own Impact, condensed and heavy like the title menu's lettering
// The menu's colours, measured from the game's title menu: near-black, white text, and the gold of the title menu's
// highlight paint for everything that is chosen, ticked or pointed at.
static const ImVec4 kOrange = ImVec4(1.000f, 0.600f, 0.086f, 1);   // the frame-rate counter's middle colour and the start-up toast
static const ImVec4 kGold = ImVec4(0.878f, 0.627f, 0.000f, 1);      // the title menu's highlight paint (#E0A000)
static const ImVec4 kGoldDark = ImVec4(0.722f, 0.533f, 0.000f, 1);  // its darker streaks (#B88800)
static float s_scale = 1;
static const ImVec4 kText = ImVec4(0.97f, 0.97f, 0.97f, 1), kDim = ImVec4(0.64f, 0.64f, 0.64f, 1), kInk = ImVec4(0.04f, 0.04f, 0.04f, 1);
static const ImVec4 kBg = ImVec4(0.035f, 0.035f, 0.035f, 0.97f), kPanel = ImVec4(0.078f, 0.078f, 0.078f, 1), kRaised = ImVec4(0.145f, 0.145f, 0.145f, 1), kHover = ImVec4(0.200f, 0.200f, 0.200f, 1);
static const ImVec4 kBad = ImVec4(1.0f, 0.42f, 0.38f, 1), kGood = ImVec4(0.45f, 0.95f, 0.55f, 1);
static void Style() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 16; s.ChildRounding = 14; s.FrameRounding = 10; s.GrabRounding = 10; s.PopupRounding = 12; s.TabRounding = 10; s.ScrollbarRounding = 10;
    s.WindowPadding = ImVec2(0, 0); s.FramePadding = ImVec2(14, 8); s.ItemSpacing = ImVec2(10, 9); s.ScrollbarSize = 10; s.GrabMinSize = 16; s.WindowBorderSize = 0; s.FrameBorderSize = 0;
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = kText; c[ImGuiCol_TextDisabled] = kDim;
    c[ImGuiCol_WindowBg] = kBg; c[ImGuiCol_ChildBg] = kPanel; c[ImGuiCol_PopupBg] = ImVec4(0.11f, 0.11f, 0.11f, 0.99f);
    c[ImGuiCol_FrameBg] = kRaised; c[ImGuiCol_FrameBgHovered] = kHover; c[ImGuiCol_FrameBgActive] = ImVec4(0.26f, 0.26f, 0.26f, 1);
    c[ImGuiCol_Button] = kRaised; c[ImGuiCol_ButtonHovered] = kHover; c[ImGuiCol_ButtonActive] = kGoldDark;
    c[ImGuiCol_Header] = ImVec4(0.878f, 0.627f, 0.000f, 0.30f); c[ImGuiCol_HeaderHovered] = ImVec4(0.878f, 0.627f, 0.000f, 0.50f); c[ImGuiCol_HeaderActive] = kGoldDark;
    c[ImGuiCol_CheckMark] = kGold; c[ImGuiCol_SliderGrab] = kGold; c[ImGuiCol_SliderGrabActive] = kGoldDark;
    c[ImGuiCol_Separator] = ImVec4(0.22f, 0.22f, 0.22f, 1); c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.27f, 0.27f, 0.27f, 1); c[ImGuiCol_ScrollbarGrabHovered] = kGold; c[ImGuiCol_ScrollbarGrabActive] = kGoldDark;
    c[ImGuiCol_NavHighlight] = kText; c[ImGuiCol_Border] = ImVec4(0.22f, 0.22f, 0.22f, 1); c[ImGuiCol_TextSelectedBg] = ImVec4(0.878f, 0.627f, 0.000f, 0.35f);
}
// ---- buttons painted like the title menu's highlight: a gold brush stroke that climbs a little to the right, with a
// rough start and dry bristle streaks at the end. Drawn here from shapes (no game art), the same for a button every frame.
static float Rnd(unsigned a, unsigned b) {
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return (h & 0xFFFFFF) / 16777216.f;
}
static float BrushTail(float W, float H) { return fminf(W * 0.3f, H * 1.6f); }   // the dry end, kept clear of the text
static void DrawBrush(ImDrawList* dl, ImVec2 a, ImVec2 b, ImVec4 col, unsigned seed) {
    float W = b.x - a.x, H = b.y - a.y; if (W < 8 || H < 6) return;
    float t = H * 0.80f, cy = (a.y + b.y) * 0.5f, rise = fminf(W * 0.03f, H * 0.14f), amp = t * 0.06f;
    auto Tilt = [&](float x) { return -rise * ((x - a.x) / W - 0.5f); };
    float ph[4]; for (int i = 0; i < 4; i++) ph[i] = Rnd(seed, i + 1) * 6.2832f;
    auto Wave = [&](float x, int side, int i) {        // a gentle wobble plus fine grain along the top or bottom edge
        float f = (x - a.x) / W; return sinf(f * 8.2f + ph[side * 2]) * 0.45f + sinf(f * 19.5f + ph[side * 2 + 1]) * 0.25f + (Rnd(seed + 11 + side, i) - 0.5f) * 0.5f; };
    float xs = a.x + W * 0.008f, xe = b.x - W * 0.015f, tail = BrushTail(W, H), xd = xe - tail;   // xd: where it starts running dry
    ImVector<ImVec2> pts;
    int n = (int)((xd - xs) / (3 * s_scale)); if (n < 10) n = 10;
    for (int i = 0; i <= n; i++) { float x = xs + (xd - xs) * i / n; pts.push_back(ImVec2(x, cy - t * 0.5f + Tilt(x) + Wave(x, 0, i) * amp)); }
    const int K = 6;                                     // the dry end: clumps of bristles, the middle ones reaching furthest
    float reachK[K], y0K[K], y1K[K];
    for (int k = 0; k < K; k++) {
        float y0 = cy - t * 0.5f + t * k / K, y1 = y0 + t / K, ym = (y0 + y1) * 0.5f, e = fabsf((k + 0.5f) / K - 0.5f) * 2;
        float base = xd + tail * 0.12f * Rnd(seed, 30 + k), reach = xd + tail * (0.35f + 0.65f * (1 - 0.7f * e * e) * (0.5f + 0.5f * Rnd(seed, 20 + k)));
        if (reach < base + tail * 0.1f) reach = base + tail * 0.1f;
        reachK[k] = reach; y0K[k] = y0; y1K[k] = y1;
        pts.push_back(ImVec2(base, y0 + Tilt(base)));
        pts.push_back(ImVec2(base + (reach - base) * 0.75f, y0 + (ym - y0) * 0.30f + Tilt(reach)));
        pts.push_back(ImVec2(reach, ym + Tilt(reach)));
        pts.push_back(ImVec2(base + (reach - base) * 0.70f, y1 - (y1 - ym) * 0.30f + Tilt(reach)));
    }
    for (int i = n; i >= 0; i--) { float x = xs + (xd - xs) * i / n; pts.push_back(ImVec2(x, cy + t * 0.5f + Tilt(x) + Wave(x, 1, i) * amp)); }
    for (int i = 1; i <= 3; i++) {                       // a rough start
        float y = cy + t * 0.5f - t * i / 4; pts.push_back(ImVec2(xs - W * 0.008f * Rnd(seed, 40 + i), y + Tilt(xs))); }
    ImU32 c = ImGui::GetColorU32(col);
    dl->AddConcavePolyFilled(pts.Data, pts.Size, c);
    ImGuiWindow* win = GImGui->CurrentWindow;          // (read only: the mod's full-screen screens draw outside any window, and writing would show ImGui's "Debug" window)
    ImU32 bg = ImGui::GetColorU32((win && (win->Flags & ImGuiWindowFlags_ChildWindow)) ? ImGuiCol_ChildBg : ImGuiCol_WindowBg);
    for (int k = 0; k < K; k++) {
        float bh = (y1K[k] - y0K[k]), ym = (y0K[k] + y1K[k]) * 0.5f;
        if (Rnd(seed, 50 + k) < 0.55f) {                 // a loose bristle running on past its clump
            float x0 = reachK[k] - tail * 0.1f, x1 = fminf(reachK[k] + tail * (0.1f + 0.25f * Rnd(seed, 60 + k)), b.x - 1);
            float yy = ym + (Rnd(seed, 65 + k) - 0.5f) * bh * 0.5f;
            dl->AddLine(ImVec2(x0, yy + Tilt(x0)), ImVec2(x1, yy + Tilt(x1)), c, fmaxf(1.0f, bh * 0.28f));
        }
        for (int j = 0; j < 2; j++) if (Rnd(seed, 70 + k * 3 + j) < 0.6f) {   // dry gaps where the brush ran out of paint
            float x0 = xd - tail * (0.35f - 0.5f * Rnd(seed, 75 + k * 3 + j)), x1 = fminf(x0 + tail * (0.2f + 0.45f * Rnd(seed, 80 + k * 3 + j)), reachK[k]);
            float yy = y0K[k] + bh * (0.2f + 0.6f * Rnd(seed, 85 + k * 3 + j));
            if (x1 > x0) dl->AddLine(ImVec2(x0, yy + Tilt(x0)), ImVec2(x1, yy + Tilt(x1)), bg, fmaxf(1.0f, bh * (0.15f + 0.35f * Rnd(seed, 88 + k * 3 + j))));
        }
    }
    // a few darker drags of paint, kept to the upper and lower edges so they never sit under the text
    ImU32 cd = ImGui::GetColorU32(ImVec4(col.x * 0.80f, col.y * 0.78f, col.z * 0.7f, col.w * 0.75f));
    for (int k = 0; k < 2; k++) {
        float fy = k == 0 ? 0.10f + 0.06f * Rnd(seed, 90) : 0.84f + 0.06f * Rnd(seed, 91);
        float x0 = a.x + W * (0.30f + 0.3f * Rnd(seed, 92 + k)), x1 = fminf(x0 + W * (0.12f + 0.2f * Rnd(seed, 94 + k)), xd);
        if (x1 > x0) { float y = cy - t * 0.5f + t * fy; dl->AddLine(ImVec2(x0, y + Tilt(x0)), ImVec2(x1, y + Tilt(x1)), cd, fmaxf(1.0f, t * 0.045f)); }
    }
    for (int k = 0; k < 2; k++)                          // flecks past the end
        dl->AddCircleFilled(ImVec2(fminf(xe + tail * 0.08f * Rnd(seed, 96 + k), b.x - 2), cy - t * 0.3f + t * 0.6f * Rnd(seed, 98 + k) + Tilt(b.x)), fmaxf(1.0f, H * (0.02f + 0.02f * Rnd(seed, 99 + k))), c);
}
// the title menu's lettering: condensed capitals in light grey, a black outline and a heavy black shadow down and right
static void BrushText(ImDrawList* dl, ImFont* f, float fs, ImVec2 p, const char* s, const char* e) {
    ImU32 sh = ImGui::GetColorU32(ImVec4(0, 0, 0, 1));
    float k = fmaxf(1.0f, fs * 0.045f); static const float dx[8] = { -1, 0, 1, -1, 1, -1, 0, 1 }, dy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
    float o = fmaxf(1.5f, fs * 0.09f);
    for (int i = 0; i < 8; i++) dl->AddText(f, fs, ImVec2(p.x + o + dx[i] * k, p.y + o + dy[i] * k), sh, s, e);   // the shadow, outlined too
    for (int i = 0; i < 8; i++) dl->AddText(f, fs, ImVec2(p.x + dx[i] * k, p.y + dy[i] * k), sh, s, e);
    dl->AddText(f, fs, p, ImGui::GetColorU32(ImVec4(0.90f, 0.90f, 0.90f, 1)), s, e);
}
// Like the title menu: plain lettering, painted gold when highlighted. kBtnAction: gold under the pointer or pad focus.
// kBtnChoice: one of a set, gold when chosen, a dark stroke under the pointer. kBtnTab: a page on the left, the same.
enum { kBtnAction, kBtnChoice, kBtnTab };
static bool Btn(const char* label, bool sel = false, ImVec2 size = ImVec2(0, 0), int kind = kBtnAction);
static bool BtnSmall(const char* label) { return Btn(label, false, ImVec2(0, ImGui::GetFontSize() + 8 * s_scale)); }
static bool Btn(const char* label, bool sel, ImVec2 size, int kind) {
    const char* end = strstr(label, "##"); if (!end) end = label + strlen(label);
    char up[128]; int n = 0; for (const char* c = label; c < end && n < 127; c++) up[n++] = (char)toupper((unsigned char)*c); up[n] = 0;
    ImFont* f = s_btn; float fs = ImGui::GetFontSize() * (kind == kBtnTab ? 1.12f : 1.08f);
    ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, up); float padX = 16 * s_scale;
    if (size.y == 0) size.y = fs + ImGui::GetStyle().FramePadding.y * 2 + 4 * s_scale;
    if (size.x == 0) size.x = ts.x + padX * 2 + size.y * 1.6f; else if (size.x < 0) size.x = ImGui::GetContentRegionAvail().x;
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
    bool pressed = ImGui::InvisibleButton(label, size);
    ImGuiID id = ImGui::GetItemID(); ImGuiContext& g = *GImGui;
    bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive(), nav = g.NavId == id && g.NavCursorVisible && ImGui::IsWindowFocused();
    ImVec4 paint(0, 0, 0, 0);
    if (held) paint = kGoldDark;
    else if (sel || (kind == kBtnAction && hov)) paint = kGold;
    else if (hov) paint = ImVec4(0.24f, 0.24f, 0.24f, 1);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (paint.w > 0) DrawBrush(dl, a, b, paint, id);
    if (nav && paint.w > 0 && (sel || kind == kBtnAction))   // pad/keyboard focus on a gold stroke: a white mark at its start
        dl->AddRectFilled(ImVec2(a.x + 3 * s_scale, a.y + size.y * 0.25f), ImVec2(a.x + 6 * s_scale, b.y - size.y * 0.25f), ImGui::GetColorU32(kText), 2 * s_scale);
    BrushText(dl, f, fs, ImVec2(a.x + padX, a.y + (size.y - ts.y) * 0.5f), up, nullptr);
    return pressed;
}
static void LoadFonts() {
    ImGuiIO& io = ImGui::GetIO(); char win[MAX_PATH]; GetWindowsDirectoryA(win, sizeof win); char p[MAX_PATH];
    ImFontConfig fc; fc.OversampleH = 2; fc.OversampleV = 2;
    auto load = [&](const char* file, float px) -> ImFont* { snprintf(p, sizeof p, "%s\\Fonts\\%s", win, file); return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES ? io.Fonts->AddFontFromFileTTF(p, px, &fc) : nullptr; };
    s_body = load("segoeui.ttf", 30); if (!s_body) s_body = io.Fonts->AddFontDefault();
    s_head = load("seguisb.ttf", 34); if (!s_head) s_head = load("segoeuib.ttf", 34); if (!s_head) s_head = s_body;
    s_big = load("segoeuib.ttf", 52); if (!s_big) s_big = s_head;
    s_btn = load("impact.ttf", 48); if (!s_btn) s_btn = s_head;
}

void OverlayInit(HWND hwnd, void* device, void* context) {
    if (s_init) return;
    s_hwnd = hwnd; s_dev = (ID3D11Device*)device; s_ctx = (ID3D11DeviceContext*)context; s_launch = cfg; s_startTick = GetTickCount();
    IMGUI_CHECKVERSION(); ImGui::CreateContext(); ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; io.LogFilename = nullptr; io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NoMouseCursorChange;
    Style(); LoadFonts();
    s_init = ImGui_ImplDX11_Init(s_dev, s_ctx);
    Log(s_init ? "Menu ready" : "Menu could not start");
}
void OverlayShutdown() {}

// ------------------------------------------------------------ widgets
static void Note(const char* t) { ImGui::PushStyleColor(ImGuiCol_Text, kDim); ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(t); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); }
static void Section(const char* t) {     // a white heading, like the game's, over a stripe of the buttons' gold that fades out
    ImGui::Dummy(ImVec2(0, 6 * s_scale)); ImGui::PushFont(s_head); ImGui::TextUnformatted(t); ImGui::PopFont();
    ImDrawList* dl = ImGui::GetWindowDrawList(); ImVec2 a = ImGui::GetCursorScreenPos(); float w = ImGui::GetContentRegionAvail().x, h = 3 * s_scale, half = w * 0.35f;
    ImU32 o = ImGui::GetColorU32(kGold), z = ImGui::GetColorU32(ImVec4(0.878f, 0.627f, 0.000f, 0));
    dl->AddRectFilled(a, ImVec2(a.x + half, a.y + h), o);
    dl->AddRectFilledMultiColor(ImVec2(a.x + half, a.y), ImVec2(a.x + w, a.y + h), o, z, z, o);
    ImGui::Dummy(ImVec2(0, h + 4 * s_scale));
}
static bool Toggle(const char* label, int* v, const char* help, bool restart = false) {
    bool b = *v != 0; ImGui::PushID(label);
    bool ch = ImGui::Checkbox(label, &b); if (ch) { *v = b; s_dirty = true; }
    if (restart) { ImGui::SameLine(); ImGui::TextColored(kGold, "(restart)"); }
    if (help) { ImGui::Indent(34 * s_scale); Note(help); ImGui::Unindent(34 * s_scale); }
    ImGui::PopID(); return ch;
}
static bool Choice(const char* label, int* v, const char* const* items, int n, const char* help, bool restart = false) {
    ImGui::PushID(label); ImGui::TextUnformatted(label); if (restart) { ImGui::SameLine(); ImGui::TextColored(kGold, "(restart)"); }
    bool ch = false;
    for (int i = 0; i < n; i++) { if (i) ImGui::SameLine();
        if (Btn(items[i], *v == i, ImVec2(0, 0), kBtnChoice)) { *v = i; ch = true; s_dirty = true; } }
    if (help) Note(help);
    ImGui::PopID(); return ch;
}
static bool SliderI(const char* label, int* v, int lo, int hi, const char* fmt, const char* help) {
    ImGui::PushID(label); ImGui::TextUnformatted(label); ImGui::SetNextItemWidth(-1);
    bool ch = ImGui::SliderInt("##s", v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp); if (ch) s_dirty = true;
    if (help) Note(help); ImGui::PopID(); return ch;
}
// A setting kept in hundredths, shown as a plain number (250 shows as 2.50). The slider starts at 0 so that a controller's
// or the keyboard's steps (1% of the slider) land on round numbers: 0.10 at a time for a slider up to 10.00 (0.01 holding
// the slow button); lo is the least it takes. Ctrl+click types a value.
static bool SliderHundredths(const char* label, int* v, int lo, int hi, const char* fmt, const char* help) {
    ImGui::PushID(label); ImGui::TextUnformatted(label); ImGui::SetNextItemWidth(-1);
    float f = *v / 100.0f; bool ch = false;
    if (ImGui::SliderFloat("##s", &f, 0.0f, hi / 100.0f, fmt, ImGuiSliderFlags_AlwaysClamp)) {
        int n = (int)(f * 100.0f + 0.5f); n = n < lo ? lo : n > hi ? hi : n;
        if (n != *v) { *v = n; ch = true; s_dirty = true; }
    }
    if (help) Note(help); ImGui::PopID(); return ch;
}
static bool NeedsRestart() {
    char now[1024], then[1024]; Settings keep = cfg; BuildMultiplayerArgs(now, sizeof now); cfg = s_launch; BuildMultiplayerArgs(then, sizeof then); cfg = keep;
    return strcmp(now, then) || cfg.vulkan != s_launch.vulkan || cfg.noMotionBlur != s_launch.noMotionBlur || strcmp(cfg.extraArgs, s_launch.extraArgs) || (cfg.morePads && !s_launch.morePads) ||
           (cfg.windowMode == 0) != (s_launch.windowMode == 0) || cfg.highPriority != s_launch.highPriority || cfg.stutterFix != s_launch.stutterFix;
}

// ------------------------------------------------------------ pages
static void PageDisplay() {
    Section("Screen");
    static const char* modes[] = { "Game's choice", "Borderless fullscreen", "Window" };
    if (Choice("Window mode", &cfg.windowMode, modes, 3, "Borderless fills the screen without changing its resolution, so switching windows is instant. Window gets a frame whose inside always matches the game's resolution. Alt+Enter switches between the two.", false)) DisplayApply();
    struct Ctx { char names[8][64]; int n; } mc = {}; EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT r, LPARAM p) -> BOOL { auto* c = (Ctx*)p; if (c->n < 8) { snprintf(c->names[c->n], 64, "%d  (%ldx%ld)", c->n + 1, r->right - r->left, r->bottom - r->top); c->n++; } return TRUE; }, (LPARAM)&mc);
    if (mc.n > 1) { ImGui::TextUnformatted("Monitor"); const char* cur = cfg.monitor == 0 ? "The one the game opens on" : mc.names[cfg.monitor - 1 < mc.n ? cfg.monitor - 1 : 0];
        if (ImGui::BeginCombo("##mon", cur)) { if (ImGui::Selectable("The one the game opens on", cfg.monitor == 0)) { cfg.monitor = 0; s_dirty = true; DisplayApply(); }
            for (int i = 0; i < mc.n; i++) if (ImGui::Selectable(mc.names[i], cfg.monitor == i + 1)) { cfg.monitor = i + 1; s_dirty = true; DisplayApply(); } ImGui::EndCombo(); } }
    Toggle("Keep the mouse inside the game", &cfg.clipCursor, "While playing, the pointer cannot leave the window (useful with two monitors). Menus and this panel let it go.");
    Section("Field of view");
    if (D3DReady() && !GameBuildKnown()) ImGui::TextColored(kBad, "This copy of Sunset.exe is not the build the mod knows: field of view and ultrawide are off.");
    { int v = cfg.fov ? cfg.fov : kGameFovDeg; char fmt[48]; snprintf(fmt, sizeof fmt, v == kGameFovDeg ? "%%d degrees (game's own)" : "%%d degrees");
      if (SliderI("Field of view", &v, 60, 120, fmt, "Horizontal, measured on a 16:9 screen. The game's own is 69. The camera still widens when you sprint and grind and narrows when you aim, in the same proportion. 90 to 100 suits a monitor close to you.")) { cfg.fov = v == kGameFovDeg ? 0 : v; UpdateGameHooks(); }
      if (cfg.fov) { ImGui::SameLine(); if (BtnSmall("Reset")) { cfg.fov = 0; s_dirty = true; UpdateGameHooks(); } } }
    if (Toggle("Ultrawide: keep the full picture", &cfg.ultrawide, "On screens wider than 16:9 (21:9, 32:9) the game draws a 16:9 picture with black bars at the sides. This fills the screen's width and shows more at the sides, with the same height as at 16:9.")) { UpdateGameHooks(); DisplayApply(); ApplyResolution(); }
    extern volatile LONG g_hudGen;
    if (Toggle("Ultrawide: HUD at the sides", &cfg.hudEdges, "On screens wider than 16:9, and in wide split screen parts, the health bar, weapon gauge, minimap and the other side parts of the HUD sit at the screen's sides instead of the middle 16:9.")) InterlockedIncrement(&g_hudGen);
    if (Toggle("HUD screen cracks", &cfg.hudCracks, "The cracked-glass art at the screen's corners (around the health bar, the minimap and the style meter). Off hides only the cracks: the health bar, weapon gauge and minimap stay.")) InterlockedIncrement(&g_hudGen);
    if (FovActive() && g_lastAspect > 0) ImGui::TextColored(kGood, "   Camera: %.1f degrees across at %.2f:1", g_lastFov * 57.2958f, g_lastAspect);
    Section("Frame rate");
    static const int caps[] = { 0, 30, 60, 90, 120, 144, 165, 240 }; static const char* capNames[] = { "Off", "30", "60", "90", "120", "144", "165", "240" };
    int ci = 0; for (int i = 0; i < 8; i++) if (caps[i] == cfg.fpsCap) ci = i;
    ImGui::TextUnformatted("Frame rate limit");
    for (int i = 0; i < 8; i++) { if (i) ImGui::SameLine(); if (Btn(capNames[i], ci == i, ImVec2(0, 0), kBtnChoice)) { cfg.fpsCap = caps[i]; s_dirty = true; } }
    Note("A steady cap of your choice. For anything above 60, set the game's own Frame Rate option to Unlimited. Off leaves the game's own 30 / 60 / unlimited.");
    static const char* fpsShow[] = { "Off", "Frame rate", "Frame rate + frame time" };
    Choice("Frame rate counter", &cfg.showFps, fpsShow, 3, nullptr);
    Section("Renderer");
    static const char* apis[] = { "DirectX 11 (the game's own)", "Vulkan (DXVK)" };
    Choice("Graphics API", &cfg.vulkan, apis, 2, "Vulkan runs the game's DirectX 11 through DXVK. It usually stutters less while you travel fast, keeps frame pacing steady, and avoids the green glow and flicker some drivers show. If Vulkan ever fails to start, the game falls back to DirectX 11 by itself.", true);
    { const char* gpu = nullptr; bool vk = RendererIsVulkan(&gpu);
      if (D3DReady()) { if (vk) ImGui::TextColored(kGood, "   Running on Vulkan (DXVK " DXVK_VERSION ") - %s", gpu); else ImGui::TextColored(kDim, "   Running on DirectX 11"); }
      if (s_vkFellBack) ImGui::TextColored(kBad, "   Vulkan did not start last time, so it was switched off. Turn it back on to try again."); }
    static const char* stutter[] = { "Off", "With DirectX 11", "Always" };
    Choice("SSD stutter fix", &cfg.stutterFix, stutter, 3, "Smooths the hitches the game has on DirectX 11 with a fast drive while you travel: its reads of the city's data are paced like a hard drive's, new textures are spread over a few frames, the GPU's small read-backs never stall a frame, and the game's shaders are made ahead at start-up. Based on Vevo999's SunsetIOFix. Vulkan does not have these hitches, so by default it is on with DirectX 11 only.", true);
    Section("Sharp on high-DPI screens");
    Note("Always on: the game is told it handles display scaling itself, so it is no longer blurry or the wrong size with Windows scaling above 100% (no compatibility settings needed).");
}
static void PageGraphics() {
    EffectStat st[8]; int n = EffectStats(st, 8);
    auto found = [&](int i) { return i < n && st[i].shaders > 0; };
    auto status = [&](int i) { if (!D3DReady()) return; if (found(i)) ImGui::TextColored(kGood, "   found in this game"); else ImGui::TextColored(kDim, "   not seen yet (it appears once the game draws it)"); };
    Section("Post-processing");
    Note("Motion blur, depth of field, film grain, bloom and SSAO are in the game's own Options > Video > Advanced. These are the ones it never offered:");
    if (Toggle("Vignette", &cfg.vignette, "The darkened corners of the screen.")) D3DSettingsChanged(); status(0);
    if (Toggle("Color grading", &cfg.colorGrading, "The game's color filter per area and time of day. Off shows the scene's plain colors.")) D3DSettingsChanged(); status(0);
    if (Toggle("Lens dirt", &cfg.lensDirt, "The smudges that light up on the 'lens' around bright lights.")) D3DSettingsChanged(); status(1);
    if (Toggle("Lens flare", &cfg.lensFlare, "The ghosts, rings and starburst around the sun, and the flare from bright lights.")) D3DSettingsChanged(); status(2);
    if (Toggle("Enemy outlines", &cfg.outlines, "The colored outline drawn around enemies and objectives.")) D3DSettingsChanged(); status(3);
    Section("Anti-aliasing");
    static const char* aas[] = { "Off", "FXAA", "SMAA", "SMAA T2x", "TAA" };
    if (Choice("Anti-aliasing", &cfg.antiAliasing, aas, 5, "TAA (the default): the mod's own temporal anti-aliasing. The camera visits sixteen places inside each pixel and the mod keeps its own picture of the past frames, so every pixel holds up to sixteen samples: the smoothest edges, no shimmer on wires, railings and leaves, a little softer (TAA Sharpness brings the detail back). "
                "SMAA T2x: the game's own temporal anti-aliasing: SMAA on every frame, blended with the frame before from a second camera place (two samples a pixel): sharper than TAA, less smooth. "
                "SMAA: the mod's own, the reference SMAA at its highest quality (Ultra): smooths the stair steps on edges without blurring textures, some shimmer in motion. FXAA: the mod's own, at its highest quality, the lightest on the GPU. This replaces the game's own Anti-Aliasing option.")) D3DSettingsChanged();
    if (cfg.antiAliasing == 3) Toggle("Improved SMAA T2x", &cfg.betterTaa, "SMAA T2x with the mod's resolve: the frame before is checked against the current one (no ghost trails) and read sharper, and it stays on while the camera moves (the game's own switches itself off then, so edges went jagged and smooth again). Off: the game's own resolve.");
    if (cfg.antiAliasing == 4) SliderI("TAA sharpness", &cfg.taaSharpen, 0, 100, cfg.taaSharpen ? "%d" : "Off", "Brings back the detail TAA softens. 30 to 60 suits most screens.");
    if (cfg.antiAliasing == 4 && Toggle("SMAA fallback", &cfg.taaSmaa, "Runs SMAA (plain SMAA, one frame) on every frame before TAA blends the frames: edges stay smooth where TAA has nothing to blend with (fast motion, things coming into view, the first frames after a cut). Costs a little more GPU time.")) D3DSettingsChanged();
    if (cfg.antiAliasing >= 3) {
        { extern bool TaaActive(); const char* nm = cfg.antiAliasing == 4 ? "TAA" : "SMAA T2x"; if (D3DReady()) { if (TaaActive()) ImGui::TextColored(kGood, "   %s is on now", nm); else ImGui::TextColored(kDim, "   %s starts when the game draws the world", nm); } }
    }
    Toggle("Motion blur off everywhere", &cfg.noMotionBlur, "The game's own Motion Blur option leaves it on in some scenes; this is the engine's launch option that turns it off for everything.", true);
    Toggle("Radial blur", &cfg.radialBlur, "The streaks that rush out from the middle of the screen when you boost on rails, and the game's other radial blurs. Motion blur off does not cover it (it is a separate effect).");
    Section("Presets");
    if (Btn("Clean image")) { cfg.vignette = cfg.lensDirt = cfg.lensFlare = 0; cfg.colorGrading = 1; cfg.taaSharpen = 50; s_dirty = true; D3DSettingsChanged(); }
    ImGui::SameLine(); if (Btn("Original look")) { cfg.vignette = cfg.lensDirt = cfg.lensFlare = cfg.colorGrading = cfg.outlines = 1; cfg.taaSharpen = 0; s_dirty = true; D3DSettingsChanged(); }
    Note("Clean image: no vignette, lens dirt or lens flare, TAA sharpness 50. Pair it with Film Grain off in the game's own menu.");
}
static void PageControls() {
    Section("Controllers");
    Toggle("More controllers", &cfg.morePads, "PlayStation (DualSense, DualShock 4 and 3), Switch Pro and Joy-Cons, 8BitDo, Stadia and hundreds more, by cable or Bluetooth, shown to the game as an Xbox pad. Off: Xbox pads only.", !s_launch.morePads);
    PadInfo pads[8]; int n = PadList(pads, 8);
    if (n) for (int i = 0; i < n; i++) ImGui::TextColored(kGold, "   %s%s", pads[i].name, pads[i].mapped ? "" : "  (unknown layout: guessed)");
    else if (cfg.morePads) ImGui::TextColored(kDim, "   No controller connected.");
    SliderI("Extra stick deadzone", &cfg.deadzone, 0, 40, cfg.deadzone ? "%d%%" : "Game's own", "For worn sticks that drift. Added on top of the game's own deadzone.");
    Section("Keyboard, mouse and controller together");
    static const char* modes[] = { "Both at once", "Last used wins", "Controller only", "Keyboard + mouse only" };
    Choice("Input", &cfg.inputMode, modes, 4, "Last used wins fixes the weapon wheel, camera and button prompts fighting when both are connected: whichever you touch last is in charge, and small mouse bumps don't count. Controller only takes over once you press something on a connected controller; with no controller, the keyboard and mouse keep working.");
    Section("Gyro aiming");
    { extern bool GyroPresent(); extern const char* GyroControllerName(); extern void GyroCalibrate();
      if (GyroPresent()) ImGui::TextColored(kGold, "   Gyro: %s", GyroControllerName()); else ImGui::TextColored(kDim, "   No controller with a gyro seen yet (DualSense, DualShock 4, Switch Pro, Joy-Cons, Steam Deck...)");
      static const char* gm[] = { "Off", "Always on", "While aiming (left trigger)" };
      Choice("Gyro aiming", &cfg.gyroMode, gm, 3, "Turn the controller to aim, as precise as a mouse. The sticks still work as usual.");
      if (cfg.gyroMode) {
        SliderHundredths("Sensitivity", &cfg.gyroSens, 10, 1000, "%.2f", "Real world sensitivity: 1.00 turns the camera as far as the controller turned, 2.00 twice as far. 2.00 to 3.00 suits most people.");
        SliderHundredths("Vertical sensitivity", &cfg.gyroVertical, 10, 200, "%.2fx horizontal", "1.00 turns up and down as much as left and right.");
        static const char* sp[] = { "Player space", "World space", "Local yaw", "Local roll", "Local yaw + roll" };
        Choice("Turn with", &cfg.gyroSpace, sp, 5, "Player space (recommended) works however you hold the controller: turn it or tilt it sideways. Local yaw is turning only, local roll is tilting only.");
        Toggle("Invert left / right", &cfg.gyroInvertX, nullptr); Toggle("Invert up / down", &cfg.gyroInvertY, nullptr);
        SliderI("Tightening", &cfg.gyroTighten, 0, 30, cfg.gyroTighten ? "%d deg/s" : "Off", "Very small, slow movements fade out: hides hand tremble. 5 or lower.");
        SliderI("Smoothing", &cfg.gyroSmooth, 0, 30, cfg.gyroSmooth ? "%d deg/s" : "Off", "Smooths slow movements only; fast turns stay sharp.");
        Toggle("Lower sensitivity when zoomed in", &cfg.gyroZoomScale, "Aiming down a narrower view turns in proportion, so targets stay as easy to follow.");
        if (Btn("Calibrate the gyro")) GyroCalibrate();
        Note("Calibration is automatic while the controller rests; use the button if the camera drifts.");
      } }
    Section("Keys");
    ImGui::Text("Mod menu: F10, or Back + Start on a controller");
    ImGui::Text("Screenshot: F12  (saved as PNG in the game's Screenshots folder)");
    ImGui::Text("Alt+Enter: borderless / window");
}
static void PageGeneral() {
    Section("Start-up");
    Toggle("Skip intro videos", &cfg.skipIntro, "Straight to the main menu: the logo video and the auto-save notice after it are skipped. Story cutscenes are not affected.", true);
    Toggle("Full speed", &cfg.highPriority, "Above-normal priority, and Windows 11 is told never to put the game on power-saving cores. Helps with the stutter some people get while moving through the city.", true);
    Section("Gameplay");
    Toggle("Screen shake", &cfg.screenShake, "The camera shaking from explosions, landings, hits and heavy weapons. Off keeps the camera steady.");
    Section("Updates");
    Toggle("Tell me about new versions", &cfg.updateNotices, "At start, the mod checks GitHub for a newer Sunset Overdrive Reborn and asks whether to update.");
    Section("Background");
    Toggle("Mute when in the background", &cfg.muteInBackground, "Silence when you switch to another window; sound comes back when you return.");
    Toggle("Keep running in the background", &cfg.runInBackground, "The game does not pause when you switch to another window. Useful when hosting for friends.");
    if (!cfg.muteInBackground) MuteProcess(false);
    Section("Screenshots");
    if (Btn("Take one now")) RequestScreenshot();
    ImGui::SameLine(); if (Btn("Open the folder")) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\Screenshots", GameDir()); CreateDirectoryA(p, nullptr); ShellExecuteA(nullptr, "open", p, nullptr, nullptr, SW_SHOWNORMAL); }
}
static void CopyText(const char* t) {
    if (!OpenClipboard(nullptr)) return; EmptyClipboard(); size_t n = strlen(t) + 1;
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n)) { memcpy(GlobalLock(h), t, n); GlobalUnlock(h); if (!SetClipboardData(CF_TEXT, h)) GlobalFree(h); }
    CloseClipboard();
}
void CopyTextToClipboard(const char* t) { CopyText(t); }
static void PageMultiplayer() {
    OnlineInfo o = OnlineGetInfo(); WorldListStart();
    Section("Single player or multiplayer");
    Note("Continue Game, New Game and Load Game on the title screen are single player. Multiplayer (on the title screen, "
         "or this page) is co-op in one player's world: the host plays their own story with every cutscene, and friends who "
         "join come along. Experimental: this is the game's unused network code, brought back by the mod.");
    if (!o.ready) { ImGui::TextColored(kBad, "Not available: this copy of the game is not the 2018 Steam build the mod knows."); return; }
    static const char* phases[] = { "Offline (single player)", "Hosting", "Looking for a game...", "Joining...", "In a friend's game" };
    ImGui::TextColored(o.phase == 0 ? kDim : kGood, "%s", phases[o.phase < 5 ? o.phase : 0]);
    if (o.phase == 1 || o.phase == 4) { ImGui::SameLine(); ImGui::TextColored(kDim, "  %d player(s) in the game", o.members); }
    if (*OnlineStatus()) { ImGui::PushTextWrapPos(0); ImGui::TextColored(kDim, "%s", OnlineStatus()); ImGui::PopTextWrapPos(); }
    { extern const char* OnlineNotListed(); const char* nl = OnlineNotListed(); if (nl && o.phase == 1) { ImGui::PushTextWrapPos(0); ImGui::TextColored(kBad, "Friends can't find your game on the internet right now. %s", nl); ImGui::PopTextWrapPos(); } }
    Section("Your name");
    {
        extern bool SplitGuest();
        ImGui::BeginDisabled(SplitGuest());
        ImGui::SetNextItemWidth(360 * s_scale);
        if (ImGui::InputTextWithHint("##name", "your Steam name", cfg.playerName, sizeof cfg.playerName)) { s_dirty = true; cfg.nameChosen = 1; extern void NameChanged(); NameChanged(); }
        ImGui::SameLine(); if (BtnSmall("On-screen keyboard")) { s_nameInit = false; s_page = 6; }
        ImGui::EndDisabled();
        ImGui::SameLine(); Note(SplitGuest() ? "Split screen: player 1 names this player (F10 in player 1's game)." :
            "What other players see over your character and in the list of games, in every kind of multiplayer. Empty: your Steam name. Takes effect from the next game you host or join.");
    }
    if (o.phase == 0) {
        Section("How players connect");
        static const char* modes[] = { "Internet (your game is the server; P2P when your router won't open the port)", "P2P (through both routers, or a relay)", "Your own network only (LAN)" };
        ImGui::SetNextItemWidth(560 * s_scale);
        if (ImGui::Combo("##net", &cfg.netMode, modes, 3)) s_dirty = true;
        Note(cfg.netMode == 0 ? "No VPN needed. The host's router is asked to open one port (UPnP); if it can't, players still get in through P2P." :
             cfg.netMode == 1 ? "No VPN and no router setup: players connect through both routers, or through a relay behind strict firewalls." :
             "Only players on this network (or on a VPN such as Tailscale, ZeroTier or Radmin VPN, which also still works with the other two).");
        if (cfg.netMode <= 1) Toggle("Show my game on the world list", &cfg.mpPublic, "Anyone can see and join it. Off: friends join with your invite code.");
        Section("Host a game");
        static const char* types[] = { "Story co-op: up to 4 players", "Free roam: up to 8 players", "Chaos Squad: up to 8 players" };
        ImGui::SetNextItemWidth(560 * s_scale);
        if (ImGui::Combo("##type", &cfg.gameType, types, 3)) { s_dirty = true; extern void MpGameTypeChosen(); MpGameTypeChosen(); }
        Note(cfg.gameType == 0 ? "You play your story with every cutscene; up to 3 friends tag along." :
             cfg.gameType == 1 ? "Up to 7 friends in your world for free roam. A story mission takes 4: with more players, you pick the 3 who come along." :
             "Host, then Continue or Load Game: your world becomes a Chaos Squad match, and your friends join it. What you earn stays with your character.");
        ImGui::BeginDisabled(o.inWorld);
        if (Btn("Host a game", false, ImVec2(260 * s_scale, 0))) OnlineHost();
        ImGui::EndDisabled();
        ImGui::SameLine();
        Note(o.inWorld ? "Hosting starts from the title screen: quit to the title screen first." : "Then press Continue Game or Load Game. Friends can join while you play.");
        Section("Join a game");
        WorldListItem g[40]; int n = OnlineList(g, 40);
        if (cfg.netMode <= 1) { if (Btn("Refresh the world list")) OnlineRefreshList(); ImGui::SameLine(); }
        if (!n) Note(cfg.netMode <= 1 ? "No games found yet. Games on your network show up by themselves; press Refresh for public games on the internet." : "No games found on this network yet. A game shows here a few seconds after someone hosts it.");
        else ImGui::NewLine();
        for (int i = 0; i < n; i++) {
            ImGui::PushID(i);
            if (Btn("Join", false, ImVec2(110 * s_scale, 0))) OnlineJoinListed(g[i]);
            ImGui::SameLine(); ImGui::Text("%s", g[i].name); ImGui::SameLine();
            ImGui::TextColored(kDim, "%s  %d of %d players  %s%s", g[i].lan ? "your network" : "internet", g[i].players, g[i].maxPlayers == 8 ? 8 : 4, g[i].inWorld ? (g[i].maxPlayers == 8 ? "free roam" : "story") : "at the title screen",
                               strcmp(g[i].version, SOR_VERSION) ? "  (a different mod version)" : "");
            ImGui::PopID();
        }
        static char addr[96] = "";
        ImGui::TextUnformatted("Join by invite code or address");
        ImGui::SetNextItemWidth(300 * s_scale); bool enter = ImGui::InputTextWithHint("##join", "invite code, or 192.168.1.20", addr, sizeof addr, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((Btn("Join") || enter) && *addr) OnlineJoin(addr);
    } else {
        if (o.phase == 1) {
            if (*OnlineCode()) {
                ImGui::Text("Invite code: "); ImGui::SameLine(); ImGui::TextColored(kGold, "%s", OnlineCode()); ImGui::SameLine();
                if (BtnSmall("Copy")) CopyText(OnlineCode());
            }
            if (*OnlineHowReached()) Note(OnlineHowReached());
            ImGui::TextColored(kDim, "This PC on your network: %s", NetLocalIp());
        }
        if (o.phase == 4) {
            extern void CoopGotoHost();
            if (Btn("Go to the host", false, ImVec2(260 * s_scale, 0))) CoopGotoHost();
            ImGui::SameLine(); Note("Puts you next to the host's character.");
        }
        if (Btn(o.phase == 1 ? "Stop hosting" : "Leave", false, ImVec2(260 * s_scale, 0))) OnlineLeave();
        ImGui::SameLine(); Note("Goes back to the title screen.");
    }
    Section("Split screen (one PC)");
    {
        extern bool SplitGuest(); extern int SplitPlayers(); extern int SplitRunning(); extern void SplitStop(); extern void SplitJoinShow();
        if (SplitGuest()) Note("This copy of the game is another player's: split screen is run from player 1's game.");
        else if (SplitPlayers()) {
            ImGui::TextColored(kGood, "Split screen on: %d players (%d other game(s) running)", SplitPlayers(), SplitRunning());
            if (Btn("End split screen", false, ImVec2(260 * s_scale, 0))) SplitStop();
            ImGui::SameLine(); Note("Closes the other players' games and gives you the whole screen back.");
        } else {
            bool locked = o.inWorld && o.phase != 1;      // a single-player game: hosting needs the title screen (a hosted one can add players)
            ImGui::BeginDisabled(locked || o.phase == 4);
            if (Btn("Choose players", false, ImVec2(260 * s_scale, 0))) { SplitJoinShow(); OverlayToggle(); }
            ImGui::EndDisabled();
            ImGui::SameLine();
            Note(locked ? "Starts from the title screen (or while you host): quit to the title screen first." :
                 "Also SPLIT SCREEN on the title screen. Each player presses A on their controller, or ENTER for the keyboard and mouse. "
                 "2 players: one above the other; 3: two on top and one across the bottom; 4: quarters. Each extra player gets their own copy of the game and their own saves.");
            for (int p = 2; p <= 4; p++) {
                char id[16], hint[16]; snprintf(id, sizeof id, "##sn%d", p); snprintf(hint, sizeof hint, "Player %d", p);
                ImGui::TextUnformatted(hint); ImGui::SameLine(130 * s_scale); ImGui::SetNextItemWidth(300 * s_scale);
                if (ImGui::InputTextWithHint(id, hint, cfg.splitName[p], sizeof cfg.splitName[p])) s_dirty = true;
            }
            Note("Player 1's name is Your name above.");
        }
    }
    Section("Chaos Squad");
    {
        extern bool ChaosMatch();
        if (ChaosMatch()) ImGui::TextColored(kGood, "A Chaos Squad match is on: what you earn stays with your character");
        { extern bool MmOn(); extern void MmFind(); OnlineInfo oi = OnlineGetInfo();
          if (!MmOn()) {
              ImGui::BeginDisabled(oi.inWorld);
              if (Btn("Find a Chaos Squad match", false, ImVec2(360 * s_scale, 0))) { s_dirty = false; SaveSettings(); MmFind(); }
              ImGui::EndDisabled(); ImGui::SameLine();
              Note(oi.inWorld ? "In a game: the pause menu's MULTIPLAYER tab > Find a Chaos Squad Match." : "Joins whoever else is looking, or starts a lobby the others join (with your character, below).");
          } }
        Note("To play a match: Game type Chaos Squad above, host, then Continue Game or Load Game with a save out in the city. "
             "Stand on a mission's marker and press Y to start it for everyone; after each mission the game shows the score and the vote for the next one. "
             "Friends join the usual way, or with split screen, and appear next to the host. What you earn in the match stays with your character.");
    }
    Section("Your character");
    Note("Your character comes with you into every online game, whoever hosts: story co-op, free roam and Chaos Squad. "
         "It keeps everything it earns there (weapons, amps, outfits, money, levels and the rest), and the host's story stays the host's.");
    extern volatile LONG g_mpCharPending;       // a new choice is asked about when this menu closes (mp.cpp)
    {   int v = g_mpCharPending >= 0 ? (int)g_mpCharPending : cfg.mpCharacter; const char* ch[] = { "Story", "Separate" };
        if (Choice("Online character", &v, ch, 2, "Story: the hero from your own saves; what it earns online is saved in your own saves, so it carries over to single player and back. "
                   "Separate: one character for every online game, kept apart from your story in SunsetOverdriveReborn\\MultiplayerCharacter (single player still plays your story saves). "
                   "A change is asked about when this menu closes.")) InterlockedExchange(&g_mpCharPending, v == cfg.mpCharacter ? -1 : v); }
    if ((g_mpCharPending >= 0 ? (int)g_mpCharPending : cfg.mpCharacter) == 1) {
        int v = cfg.guestOwnChar; const char* ch[] = { "Make a new character", "A copy of my story save" };
        if (Choice("Separate character starts as", &v, ch, 2, "The first time you play online with it: make a new character (the game's character creator), or start with a copy of your newest story save (your look, weapons, amps and the rest). After that you always continue it.")) { cfg.guestOwnChar = v; s_dirty = true; } }
    Section("While playing together");
    Toggle("Follow the host", &cfg.coopFollow, "When you have joined a friend's game and are more than 75 m behind the host for a few seconds (a cutscene, a mission start or fast travel moved them), you are brought next to them.");
    Toggle("Keep running in the background", &cfg.runInBackground, "The game does not pause when you switch to another window, so friends are not left waiting.");
    if (ImGui::CollapsingHeader("For testers")) {
        Note("Engine launch options for multiplayer tests (added at the next start).");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##mpargs", cfg.mpArgs, sizeof cfg.mpArgs)) s_dirty = true;
        extern int LinkRole(); extern int LinkPlayers(); extern void LinkTraffic(long*, long*); extern uint16_t LinkPort();
        long in = 0, out = 0; LinkTraffic(&in, &out);
        static const char* roles[] = { "off", "hosting", "connecting", "in the host's game" };
        ImGui::Text("Link: %s, %d player(s), port %d, %ld KB in / %ld KB out", roles[LinkRole() & 3], LinkPlayers(), LinkPort(), in / 1024, out / 1024);
    }
}
// The name editor: the first time the game starts (and from Your Name in the game's Options menu, or F10 > Multiplayer).
// A controller types on the on-screen keyboard. The name is kept in the mod's settings only, never in a save.
extern const char* const kOskRows[4];
const char* PlayerDisplayName(); const char* PlayerDisplayNameDefault(); void NameChanged();
static void NameDone(const char* nm) {
    char t[32]; snprintf(t, sizeof t, "%s", nm); char* a = t; while (*a == ' ') a++; size_t l = strlen(a); while (l && a[l - 1] == ' ') a[--l] = 0;
    if (!*a || !strcmp(a, PlayerDisplayNameDefault())) *cfg.playerName = 0; else snprintf(cfg.playerName, sizeof cfg.playerName, "%s", a);
    cfg.nameChosen = 1; s_dirty = true; SaveSettings(); NameChanged(); s_nameInit = false;
    Log("Names: chosen \"%s\"%s", PlayerDisplayName(), *cfg.playerName ? "" : " (the default)");
    char note[96]; snprintf(note, sizeof note, "Your name: %s", PlayerDisplayName()); OverlayNotify(note);
    s_page = 4; OverlayToggle();
}
static void PageName() {
    bool first = !s_nameInit;
    if (!s_nameInit) { snprintf(s_nameDraft, sizeof s_nameDraft, "%s", PlayerDisplayName()); s_nameInit = true; }
    Section(cfg.nameChosen ? "Your name" : "Welcome! Choose your name");
    Note("Other players see it over your character, in the list of games and in split screen, in every kind of game: single player, multiplayer, "
         "split screen, free roam and Chaos Squad. It is kept in the mod's settings, never in your saves, so it never changes a save. "
         "Two players with the same name are shown as Name (1) and Name (2).");
    ImGui::Dummy(ImVec2(0, 6 * s_scale));
    // The name as it is typed: no text field, so a controller moves straight over the keys below and the keyboard
    // types straight in (letters, Backspace, ENTER when done).
    size_t l = strlen(s_nameDraft);
    {   ImGuiIO& io = ImGui::GetIO();
        for (int i = 0; i < io.InputQueueCharacters.Size; i++) { ImWchar c = io.InputQueueCharacters[i]; if (c >= 32 && c < 127 && l < sizeof s_nameDraft - 1 && !(c == ' ' && !l)) { s_nameDraft[l++] = (char)c; s_nameDraft[l] = 0; } }
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && l) s_nameDraft[--l] = 0; }
    bool enter = s_nameEnter; s_nameEnter = false;
    {   ImVec2 p = ImGui::GetCursorScreenPos(), sz(520 * s_scale, 46 * s_scale); ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), IM_COL32(10, 10, 10, 255), 6 * s_scale);
        dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::GetColorU32(kGold), 6 * s_scale, 0, 2 * s_scale);
        char shown[40]; snprintf(shown, sizeof shown, "%s%s", s_nameDraft, (GetTickCount() / 500) & 1 ? "_" : "");
        ImGui::PushFont(s_head); dl->AddText(ImVec2(p.x + 14 * s_scale, p.y + 8 * s_scale), IM_COL32(255, 255, 255, 255), shown); ImGui::PopFont();
        ImGui::Dummy(sz); }
    ImGui::Dummy(ImVec2(0, 4 * s_scale));
    static bool caps = true; ImVec2 key(54 * s_scale, 46 * s_scale);
    for (int r = 0; r < 4; r++) for (int c = 0; c < 10; c++) {
        char k[2] = { kOskRows[r][c], 0 }; if (!caps && k[0] >= 'A' && k[0] <= 'Z') k[0] += 32;
        if (c) ImGui::SameLine(); ImGui::PushID(r * 10 + c);
        if (first && !r && !c) ImGui::SetKeyboardFocusHere();     // a controller starts on the A key
        if (ImGui::Button(k, key) && l < sizeof s_nameDraft - 1) { s_nameDraft[l] = k[0]; s_nameDraft[++l] = 0; }
        ImGui::PopID();
    }
    if (ImGui::Button(caps ? "abc" : "ABC", ImVec2(key.x * 2 + ImGui::GetStyle().ItemSpacing.x, key.y))) caps = !caps;
    ImGui::SameLine(); if (ImGui::Button("Space", ImVec2(key.x * 3 + ImGui::GetStyle().ItemSpacing.x * 2, key.y)) && l && l < sizeof s_nameDraft - 1) { s_nameDraft[l] = ' '; s_nameDraft[++l] = 0; }
    ImGui::SameLine(); if (ImGui::Button("Delete", ImVec2(key.x * 2 + ImGui::GetStyle().ItemSpacing.x, key.y)) && l) s_nameDraft[--l] = 0;
    ImGui::SameLine(); if (ImGui::Button("Clear", ImVec2(key.x * 3 + ImGui::GetStyle().ItemSpacing.x * 2, key.y))) *s_nameDraft = 0;
    ImGui::Dummy(ImVec2(0, 10 * s_scale));
    if (Btn("Use this name", false, ImVec2(300 * s_scale, 0)) || enter) NameDone(s_nameDraft);
    ImGui::SameLine(); char def[80]; snprintf(def, sizeof def, "Use the default: %s", PlayerDisplayNameDefault());
    if (Btn(def, false, ImVec2(0, 0))) NameDone("");
    Note("Controller: D-pad and A on the keys. Keyboard: just type, ENTER when done.");
}
static void PageAbout() {
    Section("Sunset Overdrive Reborn " SOR_VERSION);
    Note("One file next to Sunset.exe. No game file is changed. Settings are in SunsetOverdriveReborn.ini, and SunsetOverdriveReborn.log says what the mod found and did.");
    Section("This run");
    ImGui::Text("Launch options added: %s", *g_cmdline ? g_cmdline : "(none)");
    ImGui::Text("Frame rate: %.0f  (%.2f ms)", g_fps, g_frameMs);
    ImGui::Text("Shaders seen: %ld, with names: %ld", (long)g_shaderCount, (long)g_shaderReflected);
    EffectStat st[8]; int n = EffectStats(st, 8);
    for (int i = 0; i < n; i++) ImGui::TextColored(st[i].shaders ? kGood : kDim, "   %s: %d shader(s)", st[i].name, st[i].shaders);
    if (Btn("Open the mod folder")) ShellExecuteA(nullptr, "open", ModDir(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::SameLine(); if (Btn("Open the log")) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\SunsetOverdriveReborn.log", ModDir()); ShellExecuteA(nullptr, "open", p, nullptr, nullptr, SW_SHOWNORMAL); }
    Section("Advanced");
    ImGui::TextUnformatted("Engine launch options (every launch)"); ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##extra", cfg.extraArgs, sizeof cfg.extraArgs)) s_dirty = true;
    Note("Added after the game's own. Example: -no_critters");
}

static void Menu(unsigned w, unsigned h) {
    s_scale = h / 1080.0f; if (s_scale < 0.75f) s_scale = 0.75f;
    ImGui::GetIO().FontGlobalScale = s_scale * 0.62f;
    ImGuiStyle& st = ImGui::GetStyle(); static float lastScale = 0; if (lastScale != s_scale) { Style(); st.ScaleAllSizes(s_scale); lastScale = s_scale; }
    ImVec2 size(w * 0.62f < 980 * s_scale ? 980 * s_scale : w * 0.62f, h * 0.78f); if (size.x > w * 0.96f) size.x = w * 0.96f;
    ImGui::SetNextWindowPos(ImVec2(w * 0.5f, h * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f)); ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    static bool focusOnce = false; if (!s_menuShown) focusOnce = true; if (focusOnce) { ImGui::SetNextWindowFocus(); focusOnce = false; }
    ImGui::Begin("##sor", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    ImDrawList* dl = ImGui::GetWindowDrawList(); ImVec2 p0 = ImGui::GetWindowPos(); float headH = 92 * s_scale, u = s_scale;
    // header: black, the title in white and the version on a slanted gold stripe, both centred on the same line as the
    // close hint, and a gold stripe along the bottom
    dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + headH), ImGui::GetColorU32(ImVec4(0.020f, 0.020f, 0.020f, 1)), 16 * u, ImDrawFlags_RoundCornersTop);
    dl->AddRectFilled(ImVec2(p0.x, p0.y + headH - 5 * u), ImVec2(p0.x + size.x, p0.y + headH), ImGui::GetColorU32(kGold));
    {   auto SizeOf = [](ImFont* f) { ImGui::PushFont(f); float z = ImGui::GetFontSize(); ImGui::PopFont(); return z; };
        auto CapMid = [](ImFont* f, float z) {          // how far below a line's top the middle of its capital letters sits
            const ImFontGlyph* g = f->FindGlyph('H'); return g ? (g->Y0 + g->Y1) * 0.5f * z / f->FontSize : z * 0.5f; };
        float cy = p0.y + (headH - 5 * u) * 0.5f;       // the middle of the header, above the stripe
        const char* title = "SUNSET OVERDRIVE"; float zt = SizeOf(s_big); ImVec2 tt = s_big->CalcTextSizeA(zt, FLT_MAX, 0, title);
        ImVec2 tp(p0.x + 30 * u, cy - CapMid(s_big, zt));
        dl->AddText(s_big, zt, tp, ImGui::GetColorU32(kText), title);
        char ver[32] = "REBORN " SOR_VERSION; float zv = SizeOf(s_head); ImVec2 tv = s_head->CalcTextSizeA(zv, FLT_MAX, 0, ver);
        float x0 = tp.x + tt.x + 24 * u, x1 = x0 + tv.x + 34 * u, bh = tv.y + 10 * u, y0 = cy - bh * 0.5f, y1 = cy + bh * 0.5f, k = 10 * u;
        dl->AddQuadFilled(ImVec2(x0 + k, y0), ImVec2(x1 + k, y0 - 2 * u), ImVec2(x1 - k, y1), ImVec2(x0 - k, y1 + 2 * u), ImGui::GetColorU32(kGold));
        dl->AddText(s_head, zv, ImVec2(x0 + 17 * u, cy - CapMid(s_head, zv)), ImGui::GetColorU32(kInk), ver);
        const char* hint = "F10 / Back+Start to close"; float zh = SizeOf(s_body); ImVec2 th = s_body->CalcTextSizeA(zh, FLT_MAX, 0, hint);
        dl->AddText(s_body, zh, ImVec2(p0.x + size.x - th.x - 32 * u, cy - CapMid(s_body, zh)), ImGui::GetColorU32(kDim), hint); }
    // sidebar
    static const char* pages[] = { "Display", "Graphics", "Controls", "General", "Multiplayer", "About" };
    // the pages: the open one painted gold like the title menu's highlight
    ImGui::SetCursorPos(ImVec2(18 * u, headH + 18 * u));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10 * u, 10 * u));
    ImGui::BeginChild("##side", ImVec2(200 * u, size.y - headH - 90 * u), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushFont(s_head);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 6 * u));
    for (int i = 0; i < 6; i++) {
        bool sel = s_page == i || (s_page == 6 && i == 4);       // the name editor belongs to Multiplayer
        if (Btn(pages[i], sel, ImVec2(-1, 48 * u), kBtnTab)) s_page = i;
    }
    ImGui::PopStyleVar(); ImGui::PopFont();
    ImGui::EndChild(); ImGui::PopStyleVar();
    // page
    ImGui::SetCursorPos(ImVec2(236 * s_scale, headH + 14 * s_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * s_scale, 14 * s_scale));
    ImGui::BeginChild("##page", ImVec2(size.x - 254 * s_scale, size.y - headH - 86 * s_scale), ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (s_page) { case 0: PageDisplay(); break; case 1: PageGraphics(); break; case 2: PageControls(); break; case 3: PageGeneral(); break; case 4: PageMultiplayer(); break; case 6: PageName(); break; default: PageAbout(); }
    ImGui::Dummy(ImVec2(0, 10 * s_scale));
    ImGui::EndChild(); ImGui::PopStyleVar();
    // footer
    ImGui::SetCursorPos(ImVec2(28 * s_scale, size.y - 62 * s_scale));
    if (NeedsRestart()) {
        ImGui::TextColored(kGold, "Some changes take effect after a restart."); ImGui::SameLine();
        ImGui::SetCursorPosX(size.x - 330 * s_scale);
        if (Btn("Restart the game now", true, ImVec2(300 * s_scale, 0))) { SaveSettings(); RestartGame(); }
    } else ImGui::TextColored(kDim, "Changes apply at once and are saved when this menu closes.");
    ImGui::End();
}
static void FpsCounter(unsigned w) {
    char t[64]; if (cfg.showFps == 2) snprintf(t, sizeof t, "%.0f fps  %.1f ms", g_fps, g_frameMs); else snprintf(t, sizeof t, "%.0f", g_fps);
    ImDrawList* dl = ImGui::GetForegroundDrawList(); ImGui::PushFont(s_head); float fs = ImGui::GetFontSize();
    ImVec2 ts = ImGui::CalcTextSize(t); ImVec2 p(w - ts.x - 22 * s_scale, 14 * s_scale);
    dl->AddRectFilled(ImVec2(p.x - 8 * s_scale, p.y - 4 * s_scale), ImVec2(p.x + ts.x + 8 * s_scale, p.y + fs + 4 * s_scale), IM_COL32(0, 0, 0, 140), 6 * s_scale);
    dl->AddText(p, ImGui::GetColorU32(g_fps >= 55 ? kGood : g_fps >= 28 ? kOrange : kBad), t); ImGui::PopFont();
}
// A short message from elsewhere in the mod (the rows in the game's own Options menu): shown for a few seconds.
static char s_note[280]; static DWORD s_noteFor = 5000; static volatile LONG s_noteTick = 0; static CRITICAL_SECTION* s_noteCs;
void OverlayNotify(const char* text) {
    static CRITICAL_SECTION cs; static LONG init = 0; if (!InterlockedExchange(&init, 1)) InitializeCriticalSection(&cs); s_noteCs = &cs;
    EnterCriticalSection(&cs); snprintf(s_note, sizeof s_note, "%s", text); { size_t l = strlen(s_note); s_noteFor = 5000 + (l > 50 ? (DWORD)(l - 50) * 45 : 0); if (s_noteFor > 12000) s_noteFor = 12000; } s_noteTick = (LONG)GetTickCount(); if (!s_noteTick) s_noteTick = 1; LeaveCriticalSection(&cs);
}
static bool NoteShown() { return s_noteTick && GetTickCount() - (DWORD)s_noteTick < s_noteFor; }
static void Toast(unsigned w, unsigned h) {
    char note[280] = ""; DWORD age;
    extern const char* SplitGuestStatus(); extern const char* MmStatus(); const char* wait = NoteShown() ? nullptr : SplitGuestStatus();
    if (!wait && !NoteShown()) wait = MmStatus(); if (!wait && !NoteShown()) { extern const char* GuestStatus(); wait = GuestStatus(); }
    if (wait) { snprintf(note, sizeof note, "%s", wait); age = 4000; }
    else if (NoteShown()) { EnterCriticalSection(s_noteCs); memcpy(note, s_note, sizeof note); LeaveCriticalSection(s_noteCs); age = GetTickCount() - (DWORD)s_noteTick + 9000 - s_noteFor; if ((int)age < 0) age = 4000; if (s_noteFor > 5000 && age < 4000) age = 4000; }
    else age = GetTickCount() - s_startTick;
    if (age > 9000) return;
    float a = age < 400 ? age / 400.f : age > 8000 ? (9000 - age) / 1000.f : 1;
    if (*note) a = age > 8000 ? (9000 - age) / 1000.f : 1;
    const char* t = *note ? note : s_vkFellBack ? "Vulkan did not start last time: running on DirectX 11  -  F10 for options" : "Sunset Overdrive Reborn " SOR_VERSION;
    ImDrawList* dl = ImGui::GetForegroundDrawList(); ImGui::PushFont(s_head); const float ww = w * 0.72f; ImVec2 ts = ImGui::CalcTextSize(t, nullptr, false, ww);      // (long ones on more lines)
    ImVec2 p((w - ts.x) * 0.5f, h - ts.y - 60 * s_scale);
    dl->AddRectFilled(ImVec2(p.x - 18 * s_scale, p.y - 10 * s_scale), ImVec2(p.x + ts.x + 18 * s_scale, p.y + ts.y + 10 * s_scale), IM_COL32(8, 8, 8, (int)(220 * a)), 10 * s_scale);
    dl->AddRectFilled(ImVec2(p.x - 18 * s_scale, p.y + ts.y + 7 * s_scale), ImVec2(p.x + ts.x + 18 * s_scale, p.y + ts.y + 10 * s_scale), ImGui::GetColorU32(ImVec4(kGold.x, kGold.y, kGold.z, a)));
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), p, ImGui::GetColorU32(ImVec4(1, 1, 1, a)), t, nullptr, ww); ImGui::PopFont();
}

// ---- the mod's own screens, drawn like the menu (F10): a near-black panel with rounded corners, a black header with the
// title in white over a gold stripe, choices painted gold when chosen (the title menu's brush) in the menu's lettering,
// the rest on dark grey plates; notes in grey, warnings in red, "ready" in green.
static ImU32 C32(ImVec4 c, float a = 1) { c.w *= a; return ImGui::GetColorU32(c); }
static float ScreenPanel(ImDrawList* dl, ImVec2 a, ImVec2 b, const char* title, float u) {
    float headH = 92 * u;
    dl->AddRectFilled(a, b, C32(kBg), 16 * u);
    dl->AddRectFilled(a, ImVec2(b.x, a.y + headH), C32(ImVec4(0.020f, 0.020f, 0.020f, 1)), 16 * u, ImDrawFlags_RoundCornersTop);
    dl->AddRectFilled(ImVec2(a.x, a.y + headH - 5 * u), ImVec2(b.x, a.y + headH), C32(kGold));
    float zt = 52 * u; ImVec2 ts = s_big->CalcTextSizeA(zt, FLT_MAX, 0, title);
    dl->AddText(s_big, zt, ImVec2(a.x + 30 * u, a.y + (headH - 5 * u - ts.y) * 0.5f), C32(kText), title);
    return a.y + headH;
}
static void ScreenButton(ImDrawList* dl, ImVec2 a, ImVec2 b, const char* label, bool sel, float u, unsigned seed, float fs, bool centre = true, bool off = false) {
    if (sel) DrawBrush(dl, a, b, kGold, seed); else dl->AddRectFilled(a, b, C32(kRaised), 8 * u);
    ImVec2 ts = s_btn->CalcTextSizeA(fs, FLT_MAX, 0, label);
    ImVec2 p(centre ? (a.x + b.x - ts.x) * 0.5f : a.x + 26 * u, (a.y + b.y - ts.y) * 0.5f);
    if (off) dl->AddText(s_btn, fs, p, C32(kDim, 0.6f), label); else BrushText(dl, s_btn, fs, p, label, nullptr);
}
static void ScreenText(ImDrawList* dl, ImFont* f, float size, float x, float y, ImU32 c, const char* t, float align) {
    ImVec2 sz = f->CalcTextSizeA(size, FLT_MAX, 0, t); dl->AddText(f, size, ImVec2(x - sz.x * align, y), c, t); }
// the on-screen keyboard (a name or an invite code with a controller): keys on dark plates, the chosen one gold
static void ScreenKeys(ImDrawList* dl, float kx, float ky, float kw, float kh, float u, int kr, int kc, int caps, float fs, float gapK) {
    extern const char* const kOskRows[4];
    for (int r = 0; r < 4; r++) for (int c = 0; c < 10; c++) {
        ImVec2 k0(kx + c * kw, ky + r * kh), k1(k0.x + kw - gapK, k0.y + kh - gapK); bool at = r == kr && c == kc;
        dl->AddRectFilled(k0, k1, at ? C32(kGold) : C32(kRaised), 6 * u);
        char ch1[2] = { kOskRows[r][c], 0 }; if (!caps && ch1[0] >= 'A' && ch1[0] <= 'Z') ch1[0] += 32;
        ImVec2 ts = s_head->CalcTextSizeA(fs, FLT_MAX, 0, ch1);
        dl->AddText(s_head, fs, ImVec2((k0.x + k1.x - ts.x) * .5f, (k0.y + k1.y - ts.y) * .5f), at ? C32(kInk) : C32(kText), ch1);
    }
    static const char* acts[] = { "abc", "SPACE", "DELETE", "DONE" }; static const int from[] = { 0, 2, 5, 7 }, to[] = { 2, 5, 7, 10 };
    for (int i = 0; i < 4; i++) {
        ImVec2 k0(kx + from[i] * kw, ky + 4 * kh), k1(kx + to[i] * kw - gapK, k0.y + kh - gapK); bool at = kr == 4 && kc >= from[i] && kc < to[i];
        dl->AddRectFilled(k0, k1, at ? C32(kGold) : i == 3 ? C32(kGoldDark, 0.55f) : C32(kRaised), 6 * u);
        const char* t = i == 0 && !caps ? "ABC" : acts[i]; ImVec2 ts = s_btn->CalcTextSizeA(fs * 0.85f, FLT_MAX, 0, t);
        dl->AddText(s_btn, fs * 0.85f, ImVec2((k0.x + k1.x - ts.x) * .5f, (k0.y + k1.y - ts.y) * .5f), at ? C32(kInk) : C32(kText), t);
    }
}

// Split screen, a new game: who has made their character (each player's own part of the screen, at the top).
static void ReadyBoard(unsigned w, unsigned h) {
    extern bool SplitReadyBoard(int*, int*, int*); int total, mask, me;
    if (!SplitReadyBoard(&total, &mask, &me)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList(); float u = h / 1080.f; if (u < .5f) u = .5f;
    bool all = true; for (int p = 1; p <= total; p++) if (!(mask & (1 << p))) all = false;
    char line[160]; int k = 0;
    for (int p = 1; p <= total; p++) k += snprintf(line + k, sizeof line - k, "%sPLAYER %d  %s", p > 1 ? "      " : "", p, (mask & (1 << p)) ? "READY" : "NOT READY");
    const char* sub = all ? "Everyone is ready: press A to start" : (mask & (1 << me)) ? "Waiting for the other players to finish their character" : "Make your character: the game starts when every player is ready";
    ImVec2 t1 = s_head->CalcTextSizeA(30 * u, FLT_MAX, 0, line), t2 = s_body->CalcTextSizeA(24 * u, FLT_MAX, 0, sub);
    float bw = (t1.x > t2.x ? t1.x : t2.x) + 48 * u, x = (w - bw) * .5f, y = 18 * u;
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + bw, y + 92 * u), C32(kBg), 10 * u);
    dl->AddRectFilled(ImVec2(x, y + 88 * u), ImVec2(x + bw, y + 92 * u), all ? C32(kGood) : C32(kGold));
    float lx = (w - t1.x) * .5f;
    for (int p = 1; p <= total; p++) {      // each player's part of the line in its own colour
        char part[48]; snprintf(part, sizeof part, "%sPLAYER %d  %s", p > 1 ? "      " : "", p, (mask & (1 << p)) ? "READY" : "NOT READY");
        dl->AddText(s_head, 30 * u, ImVec2(lx, y + 12 * u), (mask & (1 << p)) ? C32(kGood) : C32(kBad), part);
        lx += s_head->CalcTextSizeA(30 * u, FLT_MAX, 0, part).x;
    }
    dl->AddText(s_body, 24 * u, ImVec2((w - t2.x) * .5f, y + 54 * u), C32(kText), sub);
}
// Split screen's join screen (player 1's copy), as in Iron Brigade Reborn: each player presses A on their controller,
// or ENTER for the keyboard and mouse, and takes the next seat.
static void JoinScreen(float w, float h) {
    extern int SplitSeats(int*, char (*)[80]); extern const char* SplitJoinNote(); extern const char* SplitNameOf(int);
    int kind[5] = {}; char dev[5][80] = {}; int n = SplitSeats(kind, dev);
    ImDrawList* dl = ImGui::GetForegroundDrawList(); float u = h / 1080.f; if (u < .5f) u = .5f;
    const ImU32 kT = C32(kText), kD = C32(kDim), kO = C32(kGold);
    auto text = [&](ImFont* f, float size, float x, float y, ImU32 c, const char* t, float align) { ScreenText(dl, f, size, x, y, c, t, align); };
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), IM_COL32(0, 0, 0, 200));
    float cx = w * .5f, pw = 1760 * u; if (pw > w - 40 * u) pw = w - 40 * u;
    float top = ScreenPanel(dl, ImVec2(cx - pw / 2, h * .04f), ImVec2(cx + pw / 2, h * .96f), "SPLIT SCREEN", u) + 24 * u;
    text(s_body, 30 * u, cx, top, kT, "Each player: press A on your controller, or ENTER on the keyboard for the keyboard and mouse.", .5f);
    extern bool SplitSeatEditing(int, char*, int*, int*, int*); extern const char* SplitSeatName(int);
    float cw = 380 * u, ch = 380 * u, gap = 30 * u, x0 = cx - (4 * cw + 3 * gap) * .5f, y0 = top + 60 * u;
    for (int p = 1; p <= 4; p++) {
        ImVec2 a(x0 + (p - 1) * (cw + gap), y0), b(a.x + cw, a.y + ch); bool on = p <= n;
        dl->AddRectFilled(a, b, on ? C32(kPanel) : C32(kPanel, 0.6f), 14 * u);
        dl->AddRect(a, b, on ? kO : C32(kRaised), 14 * u, 0, (on ? 3 : 2) * u);
        char hd[16]; snprintf(hd, sizeof hd, "PLAYER %d", p);
        { ImVec2 ts = s_btn->CalcTextSizeA(40 * u, FLT_MAX, 0, hd); if (on) BrushText(dl, s_btn, 40 * u, ImVec2(a.x + (cw - ts.x) * .5f, a.y + 18 * u), hd, nullptr);
          else dl->AddText(s_btn, 40 * u, ImVec2(a.x + (cw - ts.x) * .5f, a.y + 18 * u), kD, hd); }
        char nm[32]; int kr = 0, kc = 0, caps = 1;
        if (on && SplitSeatEditing(p, nm, &kr, &kc, &caps)) {          // naming this player
            char shown[40]; snprintf(shown, sizeof shown, "%s%s", nm, (GetTickCount() / 500) & 1 ? "_" : " ");
            text(s_body, 22 * u, a.x + cw * .5f, a.y + 66 * u, kD, "Your name:", .5f);
            dl->AddRectFilled(ImVec2(a.x + 20 * u, a.y + 94 * u), ImVec2(b.x - 20 * u, a.y + 134 * u), C32(kRaised), 6 * u);
            dl->AddRect(ImVec2(a.x + 20 * u, a.y + 94 * u), ImVec2(b.x - 20 * u, a.y + 134 * u), kO, 6 * u, 0, 2 * u);
            text(s_body, 28 * u, a.x + cw * .5f, a.y + 99 * u, kT, shown, .5f);
            if (kind[p] == 2) {
                float kw = (cw - 40 * u) / 10, kh = 34 * u;
                ScreenKeys(dl, a.x + 20 * u, a.y + 146 * u, kw, kh, u, kr, kc, caps, 22 * u, 3 * u);
                text(s_body, 20 * u, a.x + cw * .5f, a.y + ch - 34 * u, kD, "A type   X delete   Y done", .5f);
            } else text(s_body, 22 * u, a.x + cw * .5f, a.y + 160 * u, kD, "Type your name, ENTER when done", .5f);
            text(s_head, 24 * u, a.x + cw * .5f, a.y + ch + 10 * u, C32(kBad), "NOT READY", .5f);
        } else if (on) {
            text(s_body, 30 * u, a.x + cw * .5f, a.y + 90 * u, kT, SplitSeatName(p), .5f);
            text(s_head, 30 * u, a.x + cw * .5f, a.y + 140 * u, kO, kind[p] == 1 ? "Keyboard and mouse" : "Controller", .5f);
            if (kind[p] == 2) { char d2[48]; snprintf(d2, sizeof d2, "%.40s", dev[p]); text(s_body, 24 * u, a.x + cw * .5f, a.y + 180 * u, kD, d2, .5f); }
            text(s_body, 22 * u, a.x + cw * .5f, a.y + ch - 80 * u, kD, kind[p] == 1 ? "TAB: change name" : "Y: change name", .5f);
            text(s_body, 22 * u, a.x + cw * .5f, a.y + ch - 50 * u, kD, kind[p] == 1 ? "ESC to leave" : "B to leave", .5f);
            text(s_head, 24 * u, a.x + cw * .5f, a.y + ch + 10 * u, C32(kGood), "READY", .5f);
        } else if (p == n + 1) {
            text(s_head, 32 * u, a.x + cw * .5f, a.y + 115 * u, kT, "Press A", .5f);
            text(s_body, 26 * u, a.x + cw * .5f, a.y + 160 * u, kD, "or ENTER for the keyboard", .5f);
        }
    }
    float yl = y0 + ch + 56 * u;
    {   // player 1: continue or a new game
        extern int SplitStartChoice(int*); int saves = -1; int ch2 = SplitStartChoice(&saves);
        const char* opts[2] = { "CONTINUE", "NEW GAME" }; float ow = 300 * u, ox = cx - ow - 10 * u, oy = yl;
        text(s_head, 28 * u, ox - 30 * u, oy + 14 * u, kD, "PLAYER 1 STARTS:", 1);
        for (int i = 0; i < 2; i++) {
            bool sel = ch2 == i, off = i == 0 && saves == 0;
            ImVec2 a(ox + i * (ow + 20 * u), oy), b(a.x + ow, oy + 60 * u);
            ScreenButton(dl, a, b, opts[i], sel, u, 0x5c1e0u + i, 32 * u, true, off);
        }
        text(s_body, 22 * u, cx + ow + 50 * u, oy + 18 * u, kD, n >= 1 && kind[1] == 1 ? "LEFT / RIGHT" : "D-pad left / right", 0);
        yl += 90 * u;
    }
    text(s_body, 28 * u, cx, yl, kT, n >= 4 ? "Four players: the screen in quarters" : n == 3 ? "Three players: two on top, one across the bottom" : "Two players: one above the other", .5f);
    text(s_body, 24 * u, cx, yl + 44 * u, kD, "Player 1 plays on your own save. Players 2 to 4 each get their own copy of the game and their own saves (a copy of yours the first time).", .5f);
    text(s_body, 24 * u, cx, yl + 78 * u, kD, "Y on your controller (TAB on the keyboard) changes your name. Cutscenes play full screen on player 1's game.", .5f);
    if (*SplitJoinNote()) text(s_head, 28 * u, cx, yl + 126 * u, C32(kBad), SplitJoinNote(), .5f);
    text(s_head, 28 * u, cx, h * .96f - 56 * u, kD, n >= 2 ? "START or SPACE: play        A or ENTER: join        B or ESC: leave" : "A or ENTER: join        B or ESC: back", .5f);
}

// The host of a free roam game with more than 4 players stepped into a story mission: pick the 3 who come along.
static void StoryPicker(float w, float h) {
    extern int StoryPickRows(char (*)[40], bool*, int*, char*);
    char names[8][40] = {}; bool on[8] = {}; int cur = 0; char note[96] = ""; int n = StoryPickRows(names, on, &cur, note);
    ImDrawList* dl = ImGui::GetForegroundDrawList(); float u = h / 1080.f; if (u < .5f) u = .5f;
    const ImU32 kT = C32(kText), kD = C32(kDim), kG = C32(kGood);
    auto text = [&](ImFont* f, float size, float x, float y, ImU32 c, const char* t, float align) { ScreenText(dl, f, size, x, y, c, t, align); };
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), IM_COL32(0, 0, 0, 200));
    float cx = w * .5f, pw = 1240 * u; if (pw > w - 40 * u) pw = w - 40 * u; int k = 0; for (int i = 0; i < n; i++) k += on[i];
    float top = ScreenPanel(dl, ImVec2(cx - pw / 2, h * .08f), ImVec2(cx + pw / 2, h * .93f), "STORY MISSION", u) + 26 * u;
    text(s_body, 30 * u, cx, top, kT, "A story mission takes 4 players: you and 3 who come along.", .5f);
    text(s_body, 26 * u, cx, top + 42 * u, kD, "The others go back to the title screen (their own games are untouched) and can join again when it is over.", .5f);
    float y = top + 110 * u;
    for (int i = 0; i < n; i++) {
        float rx = cx - 300 * u, ry = y + i * 58 * u;
        if (i == cur) DrawBrush(dl, ImVec2(rx - 16 * u, ry - 4 * u), ImVec2(cx + 320 * u, ry + 46 * u), ImVec4(0.878f, 0.627f, 0.000f, 0.35f), 0x57a4u + i);
        dl->AddRect(ImVec2(rx, ry + 6 * u), ImVec2(rx + 30 * u, ry + 36 * u), on[i] ? kG : kD, 4 * u, 0, 3 * u);
        if (on[i]) dl->AddRectFilled(ImVec2(rx + 7 * u, ry + 13 * u), ImVec2(rx + 23 * u, ry + 29 * u), kG, 2 * u);
        text(s_head, 34 * u, rx + 50 * u, ry + 2 * u, kT, names[i], 0);
        text(s_body, 24 * u, cx + 290 * u, ry + 10 * u, on[i] ? kG : kD, on[i] ? "comes along" : "goes to the title screen", 1);
    }
    char line[64]; snprintf(line, sizeof line, "%d of 3 picked", k);
    text(s_head, 30 * u, cx, y + n * 58 * u + 20 * u, k > 3 ? C32(kBad) : C32(kGold), line, .5f);
    if (*note) text(s_head, 28 * u, cx, y + n * 58 * u + 64 * u, C32(kBad), note, .5f);
    text(s_head, 28 * u, cx, h * .93f - 56 * u, kD, "D-pad or arrows: move     A or SPACE: tick     START or ENTER: start     B or ESC: cancel", .5f);
}

// A newer release on GitHub (update.cpp): YES / NO / NEVER SHOW AGAIN, then the download's progress.
struct UpdateView { const char* title; char line[96]; const char* note; const char* btn[3]; int nbtn, sel, progress; };
void UpdatePromptView(UpdateView*); void UpdatePromptButtons(const float (*)[4], int); void UpdatePromptMouse(float, float, bool);
static void UpdateBox(float w, float h) {
    UpdateView v; UpdatePromptView(&v);
    ImDrawList* dl = ImGui::GetForegroundDrawList(); float u = h / 1080.f; if (u < .5f) u = .5f;
    const ImU32 kT = C32(kText), kD = C32(kDim);
    auto text = [&](ImFont* f, float size, float x, float y, ImU32 c, const char* t, float align) { ScreenText(dl, f, size, x, y, c, t, align); };
    float cx = w * .5f, bw = 1000 * u, bh = 520 * u, x0 = cx - bw / 2, y0 = h * .5f - bh / 2;
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), IM_COL32(0, 0, 0, 200));
    float top = ScreenPanel(dl, ImVec2(x0, y0), ImVec2(x0 + bw, y0 + bh), v.title, u);
    text(s_big, 64 * u, cx, top + 24 * u, C32(kGold), v.line, .5f);
    if (v.note) { ImVec2 sz = s_body->CalcTextSizeA(26 * u, FLT_MAX, bw - 80 * u, v.note); dl->AddText(s_body, 26 * u, ImVec2(cx - sz.x / 2, top + 112 * u), kD, v.note, nullptr, bw - 80 * u); }
    if (v.progress >= 0) {
        float px0 = x0 + 80 * u, px1 = x0 + bw - 80 * u, py = top + 200 * u;
        dl->AddRectFilled(ImVec2(px0, py), ImVec2(px1, py + 22 * u), C32(kRaised), 6 * u);
        dl->AddRectFilled(ImVec2(px0, py), ImVec2(px0 + (px1 - px0) * v.progress / 100.f, py + 22 * u), C32(kGold), 6 * u);
        char pc[16]; snprintf(pc, sizeof pc, "%d%%", v.progress); text(s_head, 26 * u, cx, py + 32 * u, kT, pc, .5f);
    }
    float r[3][4] = {}; float gap = 30 * u, by = y0 + bh - 140 * u, tot = 0, bwid[3];
    for (int i = 0; i < v.nbtn; i++) { bwid[i] = s_btn->CalcTextSizeA(32 * u, FLT_MAX, 0, v.btn[i]).x + 90 * u; tot += bwid[i] + (i ? gap : 0); }
    float bx = cx - tot / 2;
    for (int i = 0; i < v.nbtn; i++) {
        r[i][0] = bx; r[i][1] = by; r[i][2] = bx + bwid[i]; r[i][3] = by + 62 * u;
        ScreenButton(dl, ImVec2(r[i][0], r[i][1]), ImVec2(r[i][2], r[i][3]), v.btn[i], i == v.sel, u, 0x0b7a1u + i, 32 * u);
        bx += bwid[i] + gap;
    }
    UpdatePromptButtons(r, v.nbtn);
    if (v.nbtn) text(s_body, 22 * u, cx, y0 + bh - 52 * u, kD, v.nbtn > 1 ? "D-pad / arrows: choose     A / Enter: OK     B / Esc: not now" : "A / Enter: OK", .5f);
    // the mouse: hover picks, a click chooses (ImGui draws the pointer: OverlayFrame)
    POINT pt; HWND gw = GameWindow(); if (gw && GetCursorPos(&pt) && ScreenToClient(gw, &pt)) {
        RECT cr; GetClientRect(gw, &cr); float mx = cr.right > 0 ? pt.x * w / (float)cr.right : (float)pt.x, my = cr.bottom > 0 ? pt.y * h / (float)cr.bottom : (float)pt.y;
        static POINT lastPt = { -1, -1 }; if (pt.x != lastPt.x || pt.y != lastPt.y) { lastPt = pt; UpdatePromptMouse(mx, my, false); } }
}


// A teleport request (tp.cpp): a small panel at the right, in the menu's colours, that leaves the game playing. F6 (or
// Back + Y) opens it for the keyboard, mouse or controller; Back + A and Back + B answer at once.
void TpButtons(const float (*r)[4], int n);
static void TpPanel(float w, float h) {
    TpView v; TpGetView(&v); if (!v.ask && !v.out) return;
    float u = h / 1080.f; if (u < .5f) u = .5f;
    float pw = 520 * u, x0 = w - pw - 36 * u, y0 = h * .26f, pad = 22 * u;
    bool kbm = !InputLastWasPadForOverlay();
    char line[200], hint[160]; const char* title; const char* b0 = nullptr; const char* b1 = nullptr; int secs; float frac;
    if (v.ask) {
        title = "TELEPORT REQUEST"; snprintf(line, sizeof line, "%s wants to teleport to your location. Allow?", v.name);
        b0 = "ACCEPT"; b1 = "DECLINE"; secs = v.secs; frac = v.secs / 15.f;
        if (v.focus) snprintf(hint, sizeof hint, "%s", kbm ? "Arrows or click: choose    ENTER: OK    Y / N    ESC: close" : "D-pad: choose    A: OK    B: close");
        else snprintf(hint, sizeof hint, "%s", kbm ? "F6: answer        Back+A: accept    Back+B: decline" : "Back+A: accept    Back+B: decline    Back+Y: more");
    } else {
        title = v.outState == 2 ? "TELEPORTING" : "TELEPORT REQUEST SENT";
        if (v.outState == 2) snprintf(line, sizeof line, "%s said yes: on your way.", v.outName); else snprintf(line, sizeof line, "Waiting for %s to answer...", v.outName);
        b0 = v.outState == 1 ? "CANCEL REQUEST" : nullptr; secs = v.outSecs; frac = v.outSecs / 15.f;
        snprintf(hint, sizeof hint, "%s", v.outState != 1 ? "" : v.focus ? (kbm ? "ENTER or click: cancel    ESC: close" : "A: cancel    B: close") : (kbm ? "F6: cancel" : "Back+B: cancel"));
    }
    ImVec2 lt = s_body->CalcTextSizeA(26 * u, FLT_MAX, pw - pad * 2, line);
    float headH = 54 * u, ph = headH + 18 * u + lt.y + 20 * u + (b0 ? 62 * u : 0) + 34 * u + (v.waiting ? 30 * u : 0) + 30 * u;
    ImGui::SetNextWindowPos(ImVec2(x0, y0)); ImGui::SetNextWindowSize(ImVec2(pw, ph));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, kBg); ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12 * u);
    ImGui::Begin("##tp", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + pw, y0 + headH), ImGui::GetColorU32(ImVec4(0.020f, 0.020f, 0.020f, 1)), 12 * u, ImDrawFlags_RoundCornersTop);
    dl->AddRectFilled(ImVec2(x0, y0 + headH - 4 * u), ImVec2(x0 + pw, y0 + headH), ImGui::GetColorU32(kGold));
    { float fs = 34 * u; ImVec2 ts = s_btn->CalcTextSizeA(fs, FLT_MAX, 0, title); BrushText(dl, s_btn, fs, ImVec2(x0 + pad, y0 + (headH - 4 * u - ts.y) * .5f), title, nullptr); }
    if (v.focus) dl->AddRect(ImVec2(x0, y0), ImVec2(x0 + pw, y0 + ph), ImGui::GetColorU32(kGold), 12 * u, 0, 3 * u);
    float y = y0 + headH + 18 * u;
    dl->AddText(s_body, 26 * u, ImVec2(x0 + pad, y), ImGui::GetColorU32(kText), line, nullptr, pw - pad * 2); y += lt.y + 20 * u;
    float r[2][4] = {}; int nb = 0;
    if (b0) {
        float bw = b1 ? (pw - pad * 2 - 16 * u) / 2 : pw - pad * 2, bh = 50 * u;
        const char* lab[2] = { b0, b1 };
        for (int i = 0; i < (b1 ? 2 : 1); i++) {
            ImVec2 a(x0 + pad + i * (bw + 16 * u), y), b(a.x + bw, y + bh); r[i][0] = a.x; r[i][1] = a.y; r[i][2] = b.x; r[i][3] = b.y; nb++;
            bool sel = v.focus && v.choice == i;
            if (sel) DrawBrush(dl, a, b, kGold, 0x7e1e90u + i);
            else dl->AddRectFilled(a, b, ImGui::GetColorU32(kRaised), 8 * u);
            float fs = 30 * u; ImVec2 ts = s_btn->CalcTextSizeA(fs, FLT_MAX, 0, lab[i]);
            BrushText(dl, s_btn, fs, ImVec2(a.x + (bw - ts.x) * .5f, a.y + (bh - ts.y) * .5f), lab[i], nullptr);
        }
        y += bh + 12 * u;
    }
    TpButtons(r, nb);
    if (secs > 0 && v.outState != 2) {      // the time left: a gold bar that runs down
        float bx0 = x0 + pad, bx1 = x0 + pw - pad - 56 * u, by = y + 8 * u; if (frac > 1) frac = 1;
        dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx1, by + 8 * u), ImGui::GetColorU32(kRaised), 4 * u);
        dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx0 + (bx1 - bx0) * frac, by + 8 * u), ImGui::GetColorU32(kGold), 4 * u);
        char st[16]; snprintf(st, sizeof st, "%d s", secs); dl->AddText(s_head, 24 * u, ImVec2(bx1 + 12 * u, y - 2 * u), ImGui::GetColorU32(kDim), st);
    }
    y += 30 * u;
    if (v.waiting) { char wt[64]; snprintf(wt, sizeof wt, "%d more request%s waiting", v.waiting, v.waiting == 1 ? "" : "s"); dl->AddText(s_body, 22 * u, ImVec2(x0 + pad, y), ImGui::GetColorU32(kGold), wt); y += 30 * u; }
    if (*hint) dl->AddText(s_body, 21 * u, ImVec2(x0 + pad, y), ImGui::GetColorU32(kDim), hint);
    ImGui::End(); ImGui::PopStyleVar(); ImGui::PopStyleColor();
}

// The Multiplayer screen (mp.cpp): a panel like the menu's (F10); rows to pick, or a name / invite code to type (the
// on-screen keyboard only with a controller).
static void MpScreen(float w, float h) {
    MpViewData v; MpView(&v);
    ImDrawList* dl = ImGui::GetForegroundDrawList(); float u = h / 1080.f; if (u < .5f) u = .5f;
    const ImU32 kT = C32(kText), kD = C32(kDim);
    auto text = [&](ImFont* f, float size, float x, float y, ImU32 c, const char* t, float align) { ScreenText(dl, f, size, x, y, c, t, align); };
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), IM_COL32(0, 0, 0, 210));
    float cx = w * .5f, bw = 1100 * u, pw = 1240 * u;
    if (v.popup) { pw = 1000 * u; bw = 900 * u; }   // a question: a smaller panel sized to what it holds, in the middle
    if (pw > w - 40 * u) pw = w - 40 * u; if (bw > pw - 80 * u) bw = pw - 80 * u;
    float py0 = h * .05f, py1 = h * .95f;
    if (v.popup) {
        float sh = s_body->CalcTextSizeA(30 * u, FLT_MAX, bw, v.sub).y; if (sh < 40 * u) sh = 40 * u;
        float ph = 92 * u + 24 * u + sh + 36 * u + v.n * 70 * u - 8 * u + 128 * u;
        py0 = (h - ph) * .5f; py1 = py0 + ph;
    }
    float top = ScreenPanel(dl, ImVec2(cx - pw / 2, py0), ImVec2(cx + pw / 2, py1), v.title ? v.title : "MULTIPLAYER", u) + 24 * u;
    ImVec2 ssz = s_body->CalcTextSizeA(30 * u, FLT_MAX, bw, v.sub); dl->AddText(s_body, 30 * u, ImVec2(cx - ssz.x / 2, top), kT, v.sub, nullptr, bw);
    float y = top + (ssz.y > 40 * u ? ssz.y : 40 * u) + 36 * u;
    float rects[10][4] = {}; int nr = 0;
    if (v.entry) {
        char shown[48]; snprintf(shown, sizeof shown, "%s%s", v.text, (GetTickCount() / 500) & 1 ? "_" : " ");
        text(s_head, 28 * u, cx, y, kD, v.entryLabel, .5f);
        float ew = 700 * u; dl->AddRectFilled(ImVec2(cx - ew / 2, y + 44 * u), ImVec2(cx + ew / 2, y + 108 * u), C32(kRaised), 8 * u);
        dl->AddRect(ImVec2(cx - ew / 2, y + 44 * u), ImVec2(cx + ew / 2, y + 108 * u), C32(kGold), 8 * u, 0, 2 * u);
        text(s_body, 40 * u, cx, y + 52 * u, kT, shown, .5f);
        if (v.osk) { float kw = 78 * u, kh = 64 * u; ScreenKeys(dl, cx - 5 * kw, y + 140 * u, kw, kh, u, v.kr, v.kc, v.caps, 34 * u, 6 * u); }
    } else {
        float rh = 62 * u, x0 = cx - bw / 2, x1 = cx + bw / 2;
        for (int i = 0; i < v.n; i++) {
            const MpRowView& r = v.rows[i]; float ry = y + i * (rh + 8 * u);
            rects[nr][0] = x0; rects[nr][1] = ry; rects[nr][2] = x1; rects[nr][3] = ry + rh; nr++;
            if (r.sel) DrawBrush(dl, ImVec2(x0, ry), ImVec2(x1, ry + rh), kGold, 0x3b9e0u + i * 7);
            else dl->AddRectFilled(ImVec2(x0, ry), ImVec2(x1, ry + rh), C32(kPanel), 8 * u);
            float fs = 32 * u; ImVec2 ts = s_btn->CalcTextSizeA(fs, FLT_MAX, 0, r.label); ImVec2 lp(x0 + 28 * u, ry + (rh - ts.y) * .5f);
            if (r.on) BrushText(dl, s_btn, fs, lp, r.label, nullptr); else dl->AddText(s_btn, fs, lp, C32(kDim, 0.6f), r.label);
            if (r.value[0] || r.arrows) {
                char val[96]; snprintf(val, sizeof val, r.arrows && r.on ? "<   %s   >" : "%s", r.value);
                ImVec2 vs = s_head->CalcTextSizeA(28 * u, FLT_MAX, 0, val); ImVec2 vp(x1 - 28 * u - vs.x - (r.sel ? BrushTail(x1 - x0, rh) * 0.6f : 0), ry + (rh - vs.y) * .5f);
                if (r.sel) BrushText(dl, s_head, 28 * u, vp, val, nullptr); else dl->AddText(s_head, 28 * u, vp, C32(kGold), val);
            }
        }
        if (v.more) text(s_head, 30 * u, cx, y + v.n * (rh + 8 * u), kD, "...", .5f);
    }
    MpRowRects(rects, nr);
    if (v.status[0]) { ImVec2 sz = s_body->CalcTextSizeA(26 * u, FLT_MAX, bw, v.status); dl->AddText(s_body, 26 * u, ImVec2(cx - sz.x / 2, h * .95f - 132 * u - (sz.y > 34 * u ? sz.y - 34 * u : 0)), kD, v.status, nullptr, bw); }
    if (v.hint) text(s_body, 26 * u, cx, py1 - 58 * u, kD, v.hint, .5f);
}

void OverlayFrame(void* rtvp, unsigned w, unsigned h) {
    if (!s_init) return;
    s_frameW = w; s_frameH = h;
    if (InterlockedExchange(&s_toggle, 0)) InterlockedExchange(&s_open, !s_open);
    bool open = s_open != 0;
    if (open != s_wasOpen) { s_wasOpen = open;
        if (open) { ClipCursor(nullptr); }
        else { if (s_dirty) { SaveSettings(); s_dirty = false; } D3DSettingsChanged();
               extern volatile LONG g_mpCharPending; int to = (int)InterlockedExchange(&g_mpCharPending, -1);       // Online Character: asked now
               if (to >= 0 && to != cfg.mpCharacter) { extern void MpAskCharacter(int, bool); MpAskCharacter(to, InputLastWasPadForOverlay()); } } }
    extern const char* SplitGuestStatus(); extern const char* MmStatus(); bool toast = GetTickCount() - s_startTick < 9000 || NoteShown() || SplitGuestStatus() || MmStatus(); { extern const char* GuestStatus(); if (!toast && GuestStatus()) toast = true; }
    extern bool SplitJoinOpen(); bool join = SplitJoinOpen() && !open;
    extern bool StoryPickOpen(); bool pick = StoryPickOpen() && !open && !join;
    extern bool SplitReadyBoard(int*, int*, int*); int rt, rm, rme; bool board = SplitReadyBoard(&rt, &rm, &rme);
    extern bool UpdatePromptOpen(); bool upd = UpdatePromptOpen() && !open && !join && !pick;
    bool mp = MpOpen() && !open && !join && !pick && !upd;
    extern bool TpPanelShown(); extern bool TpFocused(); bool tp = TpPanelShown() && !open && !join && !pick && !upd && !mp;
    if (!open && !cfg.showFps && !toast && !join && !board && !pick && !upd && !mp && !tp) return;
    ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)w, (float)h);
    static LARGE_INTEGER f, last; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER now; QueryPerformanceCounter(&now);
    io.DeltaTime = last.QuadPart ? (float)((now.QuadPart - last.QuadPart) / (double)f.QuadPart) : 1 / 60.f; if (io.DeltaTime <= 0 || io.DeltaTime > 1) io.DeltaTime = 1 / 60.f; last = now;
    s_scale = h / 1080.0f; if (s_scale < 0.75f) s_scale = 0.75f; io.FontGlobalScale = s_scale * 0.62f;
    ImGui::GetStyle().MouseCursorScale = s_scale > 1.0f ? s_scale : 1.0f;      // the pointer ImGui draws, as big at 4K as at 1080p
    extern bool MpUsingPad();
    io.MouseDrawCursor = open || upd || (mp && !MpUsingPad()) || (tp && TpFocused() && !InputLastWasPadForOverlay());
    // The pointer is given to ImGui before the frame starts (a position given after it counts only from the next frame,
    // and the "no pointer" given here every frame came after it: the update question and the Multiplayer screen hid the
    // pointer they meant to draw).
    if (open) FeedInput(w, h);
    else if (io.MouseDrawCursor) { POINT pt; HWND gw = GameWindow(); RECT cr;
        if (gw && GetCursorPos(&pt) && ScreenToClient(gw, &pt) && GetClientRect(gw, &cr) && cr.right > 0 && cr.bottom > 0)
            io.AddMousePosEvent(pt.x * (float)w / cr.right, pt.y * (float)h / cr.bottom);
        else io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); }
    else io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    ImGui_ImplDX11_NewFrame(); ImGui::NewFrame();
    if (open) Menu(w, h);
    if (join) JoinScreen((float)w, (float)h);
    if (pick) StoryPicker((float)w, (float)h);
    if (upd) UpdateBox((float)w, (float)h);
    if (mp) { MpScreen((float)w, (float)h); }
    if (tp) TpPanel((float)w, (float)h);
    if (board && !open) ReadyBoard(w, h);
    s_menuShown = open;
    if (cfg.showFps) FpsCounter(w);
    if (toast && !open) Toast(w, h);
    ImGui::Render();
    auto* rtv = (ID3D11RenderTargetView*)rtvp;
    ID3D11RenderTargetView* oldRt[8] = {}; ID3D11DepthStencilView* oldDs = nullptr; s_ctx->OMGetRenderTargets(8, oldRt, &oldDs);
    s_ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    s_ctx->OMSetRenderTargets(8, oldRt, oldDs); for (auto* r : oldRt) if (r) r->Release(); if (oldDs) oldDs->Release();
}
