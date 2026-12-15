// The mod's menu: F10 or Back + Start on a controller. Mouse, keyboard and controller all work in it, and while it is
// open the game gets no input. Everything applies at once and is saved when the menu closes; the few options the engine
// only reads at launch say so, and the menu offers a restart.
#include "common.h"
#include <d3d11.h>
#include <shellapi.h>
#include "imgui.h"
#include "imgui_impl_dx11.h"

void RequestScreenshot();
void DevDumpNow();
static bool s_init = false;
static volatile LONG s_open = 0, s_toggle = 0;
static bool s_wasOpen = false, s_dirty = false;
static HWND s_hwnd; static ID3D11Device* s_dev; static ID3D11DeviceContext* s_ctx;
static DWORD s_startTick;
static int s_page = 0;
static bool s_menuShown = false;     // the menu was drawn last frame
static bool s_vkFellBack = false;
void VulkanFellBack() { s_vkFellBack = true; }
static Settings s_launch;     // the settings the game was started with (for "needs a restart")
bool OverlayOpen() { return s_open != 0; }
void OverlaySetPage(int p) { s_page = p; }
void OverlayToggle() { InterlockedExchange(&s_toggle, 1); }
void OverlayShowPage(int p) { s_page = p; if (!OverlayOpen()) OverlayToggle(); }

// ------------------------------------------------------------ input from the window thread
struct Ev { UINT m; WPARAM w; LPARAM l; };
static Ev s_q[256]; static volatile LONG s_qn = 0; static SRWLOCK s_qLock = SRWLOCK_INIT;
static void Push(UINT m, WPARAM w, LPARAM l) { AcquireSRWLockExclusive(&s_qLock); if (s_qn < 256) s_q[s_qn++] = { m, w, l }; ReleaseSRWLockExclusive(&s_qLock); }
LRESULT OverlayWndProc(HWND h, UINT m, WPARAM w, LPARAM l, bool* eaten) {
    *eaten = false;
    bool down = m == WM_KEYDOWN || m == WM_SYSKEYDOWN, up = m == WM_KEYUP || m == WM_SYSKEYUP;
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
static ImFont *s_body, *s_head, *s_big;
static const ImVec4 kPink = ImVec4(1.00f, 0.18f, 0.53f, 1), kOrange = ImVec4(1.00f, 0.69f, 0.00f, 1), kTeal = ImVec4(0.00f, 0.90f, 0.78f, 1);
static const ImVec4 kText = ImVec4(0.96f, 0.95f, 0.98f, 1), kDim = ImVec4(0.66f, 0.63f, 0.74f, 1), kBad = ImVec4(1.0f, 0.42f, 0.38f, 1), kGood = ImVec4(0.45f, 0.95f, 0.55f, 1);
static void Style() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 14; s.ChildRounding = 10; s.FrameRounding = 8; s.GrabRounding = 8; s.PopupRounding = 10; s.TabRounding = 8; s.ScrollbarRounding = 8;
    s.WindowPadding = ImVec2(0, 0); s.FramePadding = ImVec2(12, 7); s.ItemSpacing = ImVec2(10, 9); s.ScrollbarSize = 12; s.GrabMinSize = 14; s.WindowBorderSize = 0; s.FrameBorderSize = 0;
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = kText; c[ImGuiCol_TextDisabled] = kDim;
    c[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.05f, 0.11f, 0.97f); c[ImGuiCol_ChildBg] = ImVec4(0.11f, 0.08f, 0.17f, 1); c[ImGuiCol_PopupBg] = ImVec4(0.10f, 0.07f, 0.16f, 0.99f);
    c[ImGuiCol_FrameBg] = ImVec4(0.18f, 0.13f, 0.27f, 1); c[ImGuiCol_FrameBgHovered] = ImVec4(0.26f, 0.17f, 0.38f, 1); c[ImGuiCol_FrameBgActive] = ImVec4(0.32f, 0.19f, 0.45f, 1);
    c[ImGuiCol_Button] = ImVec4(0.22f, 0.14f, 0.33f, 1); c[ImGuiCol_ButtonHovered] = ImVec4(0.85f, 0.15f, 0.47f, 1); c[ImGuiCol_ButtonActive] = kPink;
    c[ImGuiCol_Header] = ImVec4(0.85f, 0.15f, 0.47f, 0.55f); c[ImGuiCol_HeaderHovered] = ImVec4(0.85f, 0.15f, 0.47f, 0.8f); c[ImGuiCol_HeaderActive] = kPink;
    c[ImGuiCol_CheckMark] = kOrange; c[ImGuiCol_SliderGrab] = kOrange; c[ImGuiCol_SliderGrabActive] = ImVec4(1, 0.8f, 0.3f, 1);
    c[ImGuiCol_Separator] = ImVec4(0.30f, 0.22f, 0.42f, 1); c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_ScrollbarGrab] = ImVec4(0.35f, 0.25f, 0.5f, 1);
    c[ImGuiCol_NavHighlight] = kTeal; c[ImGuiCol_Border] = ImVec4(0.3f, 0.2f, 0.45f, 1);
}
static void LoadFonts() {
    ImGuiIO& io = ImGui::GetIO(); char win[MAX_PATH]; GetWindowsDirectoryA(win, sizeof win); char p[MAX_PATH];
    ImFontConfig fc; fc.OversampleH = 2; fc.OversampleV = 2;
    auto load = [&](const char* file, float px) -> ImFont* { snprintf(p, sizeof p, "%s\\Fonts\\%s", win, file); return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES ? io.Fonts->AddFontFromFileTTF(p, px, &fc) : nullptr; };
    s_body = load("segoeui.ttf", 30); if (!s_body) s_body = io.Fonts->AddFontDefault();
    s_head = load("seguisb.ttf", 34); if (!s_head) s_head = load("segoeuib.ttf", 34); if (!s_head) s_head = s_body;
    s_big = load("segoeuib.ttf", 52); if (!s_big) s_big = s_head;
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
static float s_scale = 1;
static void Note(const char* t) { ImGui::PushStyleColor(ImGuiCol_Text, kDim); ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(t); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); }
static void Section(const char* t) { ImGui::Dummy(ImVec2(0, 4 * s_scale)); ImGui::PushFont(s_head); ImGui::PushStyleColor(ImGuiCol_Text, kOrange); ImGui::TextUnformatted(t); ImGui::PopStyleColor(); ImGui::PopFont(); ImGui::Separator(); }
static bool Toggle(const char* label, int* v, const char* help, bool restart = false) {
    bool b = *v != 0; ImGui::PushID(label);
    bool ch = ImGui::Checkbox(label, &b); if (ch) { *v = b; s_dirty = true; }
    if (restart) { ImGui::SameLine(); ImGui::TextColored(kTeal, "(restart)"); }
    if (help) { ImGui::Indent(34 * s_scale); Note(help); ImGui::Unindent(34 * s_scale); }
    ImGui::PopID(); return ch;
}
static bool Choice(const char* label, int* v, const char* const* items, int n, const char* help, bool restart = false) {
    ImGui::PushID(label); ImGui::TextUnformatted(label); if (restart) { ImGui::SameLine(); ImGui::TextColored(kTeal, "(restart)"); }
    bool ch = false;
    for (int i = 0; i < n; i++) { if (i) ImGui::SameLine(); bool sel = *v == i;
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.15f, 0.47f, 1));
        if (ImGui::Button(items[i])) { *v = i; ch = true; s_dirty = true; }
        if (sel) ImGui::PopStyleColor(); }
    if (help) Note(help);
    ImGui::PopID(); return ch;
}
static bool SliderI(const char* label, int* v, int lo, int hi, const char* fmt, const char* help) {
    ImGui::PushID(label); ImGui::TextUnformatted(label); ImGui::SetNextItemWidth(-1);
    bool ch = ImGui::SliderInt("##s", v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp); if (ch) s_dirty = true;
    if (help) Note(help); ImGui::PopID(); return ch;
}
static bool NeedsRestart() {
    char now[1024], then[1024]; Settings keep = cfg; BuildMultiplayerArgs(now, sizeof now); cfg = s_launch; BuildMultiplayerArgs(then, sizeof then); cfg = keep;
    return strcmp(now, then) || cfg.vulkan != s_launch.vulkan || cfg.noMotionBlur != s_launch.noMotionBlur || strcmp(cfg.extraArgs, s_launch.extraArgs) || (cfg.morePads && !s_launch.morePads) ||
           (cfg.windowMode == 0) != (s_launch.windowMode == 0) || cfg.highPriority != s_launch.highPriority;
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
      if (cfg.fov) { ImGui::SameLine(); if (ImGui::SmallButton("Reset")) { cfg.fov = 0; s_dirty = true; UpdateGameHooks(); } } }
    if (Toggle("Ultrawide: keep the full picture", &cfg.ultrawide, "On screens wider than 16:9 (21:9, 32:9) the game crops the top and bottom of the view. This keeps the 16:9 height and shows more at the sides instead.")) UpdateGameHooks();
    if (FovActive() && g_lastAspect > 0) ImGui::TextColored(kGood, "   Camera: %.1f degrees across at %.2f:1", g_lastFov * 57.2958f, g_lastAspect);
    Section("Frame rate");
    static const int caps[] = { 0, 30, 60, 90, 120, 144, 165, 240 }; static const char* capNames[] = { "Off", "30", "60", "90", "120", "144", "165", "240" };
    int ci = 0; for (int i = 0; i < 8; i++) if (caps[i] == cfg.fpsCap) ci = i;
    ImGui::TextUnformatted("Frame rate limit");
    for (int i = 0; i < 8; i++) { if (i) ImGui::SameLine(); bool sel = ci == i; if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.15f, 0.47f, 1)); if (ImGui::Button(capNames[i])) { cfg.fpsCap = caps[i]; s_dirty = true; } if (sel) ImGui::PopStyleColor(); }
    Note("A steady cap of your choice. For anything above 60, set the game's own Frame Rate option to Unlimited. Off leaves the game's own 30 / 60 / unlimited.");
    static const char* fpsShow[] = { "Off", "Frame rate", "Frame rate + frame time" };
    Choice("Frame rate counter", &cfg.showFps, fpsShow, 3, nullptr);
    Section("Renderer");
    static const char* apis[] = { "DirectX 11 (the game's own)", "Vulkan (DXVK)" };
    Choice("Graphics API", &cfg.vulkan, apis, 2, "Vulkan runs the game's DirectX 11 through DXVK. It usually stutters less while you travel fast, keeps frame pacing steady, and avoids the green glow and flicker some drivers show. If Vulkan ever fails to start, the game falls back to DirectX 11 by itself.", true);
    { const char* gpu = nullptr; bool vk = RendererIsVulkan(&gpu);
      if (D3DReady()) { if (vk) ImGui::TextColored(kGood, "   Running on Vulkan (DXVK " DXVK_VERSION ") - %s", gpu); else ImGui::TextColored(kDim, "   Running on DirectX 11"); }
      if (s_vkFellBack) ImGui::TextColored(kBad, "   Vulkan did not start last time, so it was switched off. Turn it back on to try again."); }
    Section("Sharp on high-DPI screens");
    Note("Always on: the game is told it handles display scaling itself, so it is no longer blurry or the wrong size with Windows scaling above 100% (no compatibility settings needed).");
}
static void PageGraphics() {
    EffectStat st[8]; int n = EffectStats(st, 8);
    auto found = [&](int i) { return i < n && st[i].shaders > 0; };
    auto status = [&](int i) { if (!D3DReady()) return; if (found(i)) ImGui::TextColored(kGood, "   found in this game"); else ImGui::TextColored(kDim, "   not seen yet (it appears once the game draws it)"); };
    Section("Post-processing");
    Note("Motion blur, depth of field, film grain, bloom, SSAO, anti-aliasing and texture filtering are in the game's own Options > Video > Advanced. These are the ones it never offered:");
    if (Toggle("Vignette", &cfg.vignette, "The darkened corners of the screen.")) D3DSettingsChanged(); status(0);
    if (Toggle("Color grading", &cfg.colorGrading, "The game's color filter per area and time of day. Off shows the scene's plain colors.")) D3DSettingsChanged(); status(0);
    if (Toggle("Lens dirt", &cfg.lensDirt, "The smudges that light up on the 'lens' around bright lights.")) D3DSettingsChanged(); status(1);
    if (Toggle("Lens flare", &cfg.lensFlare, "Streaks and ghosts from the sun and bright lights.")) D3DSettingsChanged(); status(2);
    if (Toggle("Enemy outlines", &cfg.outlines, "The colored outline drawn around enemies and objectives.")) D3DSettingsChanged(); status(3);
    SliderI("Sharpening", &cfg.sharpen, 0, 100, cfg.sharpen ? "%d" : "Off", "Contrast-adaptive sharpening on the final image: brings back detail the game's anti-aliasing softens. 30 to 50 suits most screens.");
    Toggle("Motion blur off everywhere", &cfg.noMotionBlur, "The game's own Motion Blur option leaves it on in some scenes; this is the engine's launch option that turns it off for everything.", true);
    Section("Presets");
    if (ImGui::Button("Clean image")) { cfg.vignette = cfg.lensDirt = cfg.lensFlare = 0; cfg.colorGrading = 1; cfg.sharpen = 35; s_dirty = true; D3DSettingsChanged(); }
    ImGui::SameLine(); if (ImGui::Button("Original look")) { cfg.vignette = cfg.lensDirt = cfg.lensFlare = cfg.colorGrading = cfg.outlines = 1; cfg.sharpen = 0; s_dirty = true; D3DSettingsChanged(); }
    Note("Clean image: no vignette, lens dirt or lens flare, light sharpening. Pair it with Film Grain off in the game's own menu.");
}
static void PageControls() {
    Section("Controllers");
    Toggle("More controllers", &cfg.morePads, "PlayStation (DualSense, DualShock 4 and 3), Switch Pro and Joy-Cons, 8BitDo, Stadia and hundreds more, by cable or Bluetooth, shown to the game as an Xbox pad. Off: Xbox pads only.", !s_launch.morePads);
    PadInfo pads[8]; int n = PadList(pads, 8);
    if (n) for (int i = 0; i < n; i++) ImGui::TextColored(kTeal, "   %s%s", pads[i].name, pads[i].mapped ? "" : "  (unknown layout: guessed)");
    else if (cfg.morePads) ImGui::TextColored(kDim, "   No controller connected.");
    SliderI("Extra stick deadzone", &cfg.deadzone, 0, 40, cfg.deadzone ? "%d%%" : "Game's own", "For worn sticks that drift. Added on top of the game's own deadzone.");
    Section("Keyboard, mouse and controller together");
    static const char* modes[] = { "Both at once", "Last used wins", "Controller only", "Keyboard + mouse only" };
    Choice("Input", &cfg.inputMode, modes, 4, "Last used wins fixes the weapon wheel, camera and button prompts fighting when both are connected: whichever you touch last is in charge, and small mouse bumps don't count. Controller only takes over once you press something on a connected controller; with no controller, the keyboard and mouse keep working.");
    Section("Keys");
    ImGui::Text("Mod menu: F10, or Back + Start on a controller");
    ImGui::Text("Screenshot: F12  (saved as PNG in the game's Screenshots folder)");
    ImGui::Text("Alt+Enter: borderless / window");
}
static void PageGeneral() {
    Section("Start-up");
    Toggle("Skip intro videos", &cfg.skipIntro, "Straight to the title screen. Story cutscenes are not affected.", true);
    Toggle("Full speed", &cfg.highPriority, "Above-normal priority, and Windows 11 is told never to put the game on power-saving cores. Helps with the stutter some people get while moving through the city.", true);
    Section("Background");
    Toggle("Mute when in the background", &cfg.muteInBackground, "Silence when you switch to another window; sound comes back when you return.");
    Toggle("Keep running in the background", &cfg.runInBackground, "The game does not pause when you switch to another window. Useful when hosting for friends.");
    if (!cfg.muteInBackground) MuteProcess(false);
    Section("Screenshots");
    if (ImGui::Button("Take one now")) RequestScreenshot();
    ImGui::SameLine(); if (ImGui::Button("Open the folder")) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\Screenshots", GameDir()); CreateDirectoryA(p, nullptr); ShellExecuteA(nullptr, "open", p, nullptr, nullptr, SW_SHOWNORMAL); }
}
static void CopyText(const char* t) {
    if (!OpenClipboard(nullptr)) return; EmptyClipboard(); size_t n = strlen(t) + 1;
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n)) { memcpy(GlobalLock(h), t, n); GlobalUnlock(h); if (!SetClipboardData(CF_TEXT, h)) GlobalFree(h); }
    CloseClipboard();
}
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
    if (*OnlineStatus()) ImGui::TextColored(kDim, "%s", OnlineStatus());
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
        ImGui::BeginDisabled(o.inWorld);
        if (ImGui::Button("Host a game", ImVec2(260 * s_scale, 0))) OnlineHost();
        ImGui::EndDisabled();
        ImGui::SameLine();
        Note(o.inWorld ? "Hosting starts from the title screen: quit to the title screen first." : "Then press Continue Game or Load Game. Up to 4 players: you and 3 friends. Friends can join while you play.");
        Section("Join a game");
        WorldListItem g[40]; int n = OnlineList(g, 40);
        if (cfg.netMode <= 1) { if (ImGui::Button("Refresh the world list")) OnlineRefreshList(); ImGui::SameLine(); }
        if (!n) Note(cfg.netMode <= 1 ? "No games found yet. Games on your network show up by themselves; press Refresh for public games on the internet." : "No games found on this network yet. A game shows here a few seconds after someone hosts it.");
        else ImGui::NewLine();
        for (int i = 0; i < n; i++) {
            ImGui::PushID(i);
            if (ImGui::Button("Join", ImVec2(110 * s_scale, 0))) OnlineJoinListed(g[i]);
            ImGui::SameLine(); ImGui::Text("%s", g[i].name); ImGui::SameLine();
            ImGui::TextColored(kDim, "%s  %d of 4 players  %s%s", g[i].lan ? "your network" : "internet", g[i].players, g[i].inWorld ? "playing" : "at the title screen",
                               strcmp(g[i].version, SOR_VERSION) ? "  (a different mod version)" : "");
            ImGui::PopID();
        }
        static char addr[96] = "";
        ImGui::TextUnformatted("Join by invite code or address");
        ImGui::SetNextItemWidth(300 * s_scale); bool enter = ImGui::InputTextWithHint("##join", "invite code, or 192.168.1.20", addr, sizeof addr, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((ImGui::Button("Join") || enter) && *addr) OnlineJoin(addr);
    } else {
        if (o.phase == 1) {
            if (*OnlineCode()) {
                ImGui::Text("Invite code: "); ImGui::SameLine(); ImGui::TextColored(kOrange, "%s", OnlineCode()); ImGui::SameLine();
                if (ImGui::SmallButton("Copy")) CopyText(OnlineCode());
            }
            if (*OnlineHowReached()) Note(OnlineHowReached());
            ImGui::TextColored(kDim, "This PC on your network: %s", NetLocalIp());
        }
        if (o.phase == 4) {
            extern void CoopGotoHost();
            if (ImGui::Button("Go to the host", ImVec2(260 * s_scale, 0))) CoopGotoHost();
            ImGui::SameLine(); Note("Puts you next to the host's character.");
        }
        if (ImGui::Button(o.phase == 1 ? "Stop hosting" : "Leave", ImVec2(260 * s_scale, 0))) OnlineLeave();
        ImGui::SameLine(); Note("Goes back to the title screen.");
    }
    Section("Split screen (one PC)");
    {
        extern bool SplitGuest(); extern int SplitPlayers(); extern int SplitRunning(); extern bool SplitStart(int, int, bool); extern void SplitStop(); extern int PadCount();
        if (SplitGuest()) Note("This copy of the game is another player's: split screen is run from player 1's game.");
        else if (SplitPlayers()) {
            ImGui::TextColored(kGood, "Split screen on: %d players (%d other game(s) running)", SplitPlayers(), SplitRunning());
            if (ImGui::Button("End split screen", ImVec2(260 * s_scale, 0))) SplitStop();
            ImGui::SameLine(); Note("Closes the other players' games.");
        } else {
            static int players = 2, layout = 0; static bool kbm = true;
            ImGui::SetNextItemWidth(160 * s_scale); ImGui::SliderInt("Players##split", &players, 2, 4);
            if (players == 2) { ImGui::SameLine(); ImGui::SetNextItemWidth(220 * s_scale); static const char* lay[] = { "One above the other", "Side by side (bars above and below)" }; ImGui::Combo("##layout", &layout, lay, 2); }
            ImGui::Checkbox("Player 1 uses the keyboard and mouse", &kbm);
            int need = players - (kbm ? 1 : 0), have = PadCount();
            ImGui::TextColored(have >= need ? kDim : kBad, "%d controller(s) plugged in, %d needed (players %s use them in the order they were plugged in).", have, need, kbm ? "2 and up" : "1 and up");
            bool locked = o.inWorld && o.phase != 1;      // a single-player game: hosting needs the title screen (a hosted one can add players)
            ImGui::BeginDisabled(locked || o.phase == 4);
            if (ImGui::Button("Start split screen", ImVec2(260 * s_scale, 0))) SplitStart(players, layout, kbm);
            ImGui::EndDisabled();
            ImGui::SameLine();
            Note(locked ? "Starts from the title screen (or while you host): quit to the title screen first." :
                 "Each extra player gets a copy of the game in their part of the screen, with their own saves (a copy of yours the first time). "
                 "They join your game as soon as you press Continue Game or Load Game. Every copy uses memory and graphics power of its own.");
        }
    }
    Section("Chaos Squad");
    Note("Not playable yet. The Chaos Squad missions are still in the game's files, and the mod can already switch the game into "
         "Chaos Squad mode in a developer build; its menus and matches come next.");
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
static void PageAbout() {
    Section("Sunset Overdrive Reborn " SOR_VERSION);
    Note("One file next to Sunset.exe. No game file is changed. Settings are in SunsetOverdriveReborn.ini, and SunsetOverdriveReborn.log says what the mod found and did.");
    Section("This run");
    ImGui::Text("Launch options added: %s", *g_cmdline ? g_cmdline : "(none)");
    ImGui::Text("Frame rate: %.0f  (%.2f ms)", g_fps, g_frameMs);
    ImGui::Text("Shaders seen: %ld, with names: %ld", (long)g_shaderCount, (long)g_shaderReflected);
    EffectStat st[8]; int n = EffectStats(st, 8);
    for (int i = 0; i < n; i++) ImGui::TextColored(st[i].shaders ? kGood : kDim, "   %s: %d shader(s)", st[i].name, st[i].shaders);
    if (ImGui::Button("Open the mod folder")) ShellExecuteA(nullptr, "open", ModDir(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::SameLine(); if (ImGui::Button("Open the log")) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\SunsetOverdriveReborn.log", ModDir()); ShellExecuteA(nullptr, "open", p, nullptr, nullptr, SW_SHOWNORMAL); }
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
    ImDrawList* dl = ImGui::GetWindowDrawList(); ImVec2 p0 = ImGui::GetWindowPos(); float headH = 92 * s_scale;
    // header: a sunset stripe
    dl->AddRectFilledMultiColor(p0, ImVec2(p0.x + size.x, p0.y + headH), ImGui::GetColorU32(ImVec4(0.55f, 0.08f, 0.42f, 1)), ImGui::GetColorU32(ImVec4(0.95f, 0.35f, 0.20f, 1)), ImGui::GetColorU32(ImVec4(0.95f, 0.35f, 0.20f, 1)), ImGui::GetColorU32(ImVec4(0.55f, 0.08f, 0.42f, 1)));
    dl->AddRectFilled(ImVec2(p0.x, p0.y + headH - 4 * s_scale), ImVec2(p0.x + size.x, p0.y + headH), ImGui::GetColorU32(kOrange));
    ImGui::SetCursorPos(ImVec2(28 * s_scale, 14 * s_scale)); ImGui::PushFont(s_big); ImGui::TextUnformatted("SUNSET OVERDRIVE"); ImGui::PopFont();
    ImGui::SameLine(); ImGui::SetCursorPosY(24 * s_scale); ImGui::PushFont(s_head); ImGui::TextColored(ImVec4(1, 0.92f, 0.55f, 1), "REBORN " SOR_VERSION); ImGui::PopFont();
    ImGui::SetCursorPos(ImVec2(size.x - 260 * s_scale, 34 * s_scale)); ImGui::TextColored(ImVec4(1, 1, 1, 0.85f), "F10 / Back+Start to close");
    // sidebar
    static const char* pages[] = { "Display", "Graphics", "Controls", "General", "Multiplayer", "About" };
    ImGui::SetCursorPos(ImVec2(18 * s_scale, headH + 18 * s_scale));
    ImGui::BeginChild("##side", ImVec2(200 * s_scale, size.y - headH - 90 * s_scale), false);
    ImGui::PushFont(s_head);
    for (int i = 0; i < 6; i++) { bool sel = s_page == i; if (sel) ImGui::PushStyleColor(ImGuiCol_Text, kOrange);
        if (ImGui::Selectable(pages[i], sel, 0, ImVec2(0, 44 * s_scale))) s_page = i; if (sel) ImGui::PopStyleColor(); }
    ImGui::PopFont();
    ImGui::EndChild();
    // page
    ImGui::SetCursorPos(ImVec2(236 * s_scale, headH + 14 * s_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * s_scale, 14 * s_scale));
    ImGui::BeginChild("##page", ImVec2(size.x - 254 * s_scale, size.y - headH - 86 * s_scale), ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (s_page) { case 0: PageDisplay(); break; case 1: PageGraphics(); break; case 2: PageControls(); break; case 3: PageGeneral(); break; case 4: PageMultiplayer(); break; default: PageAbout(); }
    ImGui::Dummy(ImVec2(0, 10 * s_scale));
    ImGui::EndChild(); ImGui::PopStyleVar();
    // footer
    ImGui::SetCursorPos(ImVec2(28 * s_scale, size.y - 62 * s_scale));
    if (NeedsRestart()) {
        ImGui::TextColored(kTeal, "Some changes take effect after a restart."); ImGui::SameLine();
        ImGui::SetCursorPosX(size.x - 330 * s_scale);
        if (ImGui::Button("Restart the game now", ImVec2(300 * s_scale, 0))) { SaveSettings(); RestartGame(); }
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
static char s_note[160]; static volatile LONG s_noteTick = 0; static CRITICAL_SECTION* s_noteCs;
void OverlayNotify(const char* text) {
    static CRITICAL_SECTION cs; static LONG init = 0; if (!InterlockedExchange(&init, 1)) InitializeCriticalSection(&cs); s_noteCs = &cs;
    EnterCriticalSection(&cs); snprintf(s_note, sizeof s_note, "%s", text); s_noteTick = (LONG)GetTickCount(); if (!s_noteTick) s_noteTick = 1; LeaveCriticalSection(&cs);
}
static bool NoteShown() { return s_noteTick && GetTickCount() - (DWORD)s_noteTick < 5000; }
static void Toast(unsigned w, unsigned h) {
    char note[160] = ""; DWORD age;
    if (NoteShown()) { EnterCriticalSection(s_noteCs); memcpy(note, s_note, sizeof note); LeaveCriticalSection(s_noteCs); age = GetTickCount() - (DWORD)s_noteTick + 4000; }
    else age = GetTickCount() - s_startTick;
    if (age > 9000) return;
    float a = age < 400 ? age / 400.f : age > 8000 ? (9000 - age) / 1000.f : 1;
    if (*note) a = age > 8000 ? (9000 - age) / 1000.f : 1;
    const char* t = *note ? note : s_vkFellBack ? "Vulkan did not start last time: running on DirectX 11  -  F10 for options" : "Sunset Overdrive Reborn " SOR_VERSION "  -  F10 or Back + Start for options";
    ImDrawList* dl = ImGui::GetForegroundDrawList(); ImGui::PushFont(s_head); ImVec2 ts = ImGui::CalcTextSize(t);
    ImVec2 p((w - ts.x) * 0.5f, h - ts.y - 60 * s_scale);
    dl->AddRectFilled(ImVec2(p.x - 18 * s_scale, p.y - 10 * s_scale), ImVec2(p.x + ts.x + 18 * s_scale, p.y + ts.y + 10 * s_scale), IM_COL32(20, 10, 30, (int)(220 * a)), 10 * s_scale);
    dl->AddRectFilled(ImVec2(p.x - 18 * s_scale, p.y + ts.y + 7 * s_scale), ImVec2(p.x + ts.x + 18 * s_scale, p.y + ts.y + 10 * s_scale), ImGui::GetColorU32(ImVec4(1, 0.18f, 0.53f, a)));
    dl->AddText(p, ImGui::GetColorU32(ImVec4(1, 1, 1, a)), t); ImGui::PopFont();
}

void OverlayFrame(void* rtvp, unsigned w, unsigned h) {
    if (!s_init) return;
    if (InterlockedExchange(&s_toggle, 0)) InterlockedExchange(&s_open, !s_open);
    bool open = s_open != 0;
    if (open != s_wasOpen) { s_wasOpen = open;
        if (open) { ClipCursor(nullptr); }
        else { if (s_dirty) { SaveSettings(); s_dirty = false; } D3DSettingsChanged(); } }
    bool toast = GetTickCount() - s_startTick < 9000 || NoteShown();
    if (!open && !cfg.showFps && !toast) return;
    ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)w, (float)h);
    static LARGE_INTEGER f, last; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER now; QueryPerformanceCounter(&now);
    io.DeltaTime = last.QuadPart ? (float)((now.QuadPart - last.QuadPart) / (double)f.QuadPart) : 1 / 60.f; if (io.DeltaTime <= 0 || io.DeltaTime > 1) io.DeltaTime = 1 / 60.f; last = now;
    s_scale = h / 1080.0f; if (s_scale < 0.75f) s_scale = 0.75f; io.FontGlobalScale = s_scale * 0.62f;
    if (open) FeedInput(w, h); else { io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); }
    io.MouseDrawCursor = open;
    ImGui_ImplDX11_NewFrame(); ImGui::NewFrame();
    if (open) Menu(w, h);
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
