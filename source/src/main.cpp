#include "common.h"
#include <stdarg.h>
#include <tlhelp32.h>
#include <timeapi.h>

Settings cfg;
HMODULE g_self, g_exe;
int g_instance = 1;
char g_cmdline[2048];
static char s_dir[MAX_PATH], s_gameDir[MAX_PATH], s_ini[MAX_PATH], s_log[MAX_PATH];
static uintptr_t s_exeLo, s_exeHi, s_modLo, s_modHi;
static CRITICAL_SECTION s_logCs;
const char* ModDir() { return s_dir; }
const char* GameDir() { return s_gameDir; }

void Log(const char* fmt, ...) {
    EnterCriticalSection(&s_logCs);
    if (FILE* f = fopen(s_log, "a")) {
        SYSTEMTIME t; GetLocalTime(&t); fprintf(f, "%02d:%02d:%02d.%03d  ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
    }
    LeaveCriticalSection(&s_logCs);
}
bool FromGame(void* r) { return (uintptr_t)r >= s_exeLo && (uintptr_t)r < s_exeHi; }
bool FromMod(void* r) { return (uintptr_t)r >= s_modLo && (uintptr_t)r < s_modHi; }

// ------------------------------------------------------------ settings file
struct Field { const char* sec; const char* key; int* i; char* s; int len; int lo, hi; };
#define I(sec, key, f, lo, hi) { sec, key, &cfg.f, nullptr, 0, lo, hi }
#define S(sec, key, f) { sec, key, nullptr, cfg.f, (int)sizeof cfg.f, 0, 0 }
static const Field kFields[] = {
    I("Display", "WindowMode", windowMode, 0, 2), I("Display", "Width", resWidth, 0, 16384), I("Display", "Height", resHeight, 0, 16384),
    I("Display", "RenderScale", renderScale, 25, 200), I("Display", "Monitor", monitor, 0, 16), I("Display", "FrameRateCap", fpsCap, 0, 500),
    I("Display", "ShowFrameRate", showFps, 0, 2), I("Display", "KeepCursorInWindow", clipCursor, 0, 1),
    I("Display", "FieldOfView", fov, -10, 120), I("Display", "Vulkan", vulkan, 0, 1), I("SplitScreen", "OthersRenderer", splitRenderer, 0, 1), I("General", "FixKeybinds", fixKeybinds, 0, 1), I("Display", "UltrawideFix", ultrawide, 0, 1), I("Display", "HudAtEdges", hudEdges, 0, 1), I("Graphics", "TaaSharpening", taaSharpen, 0, 100), I("Graphics", "HudCracks", hudCracks, 0, 1),
    I("General", "FixSaveList", fixSaveList, 0, 1), I("Graphics", "FixDepthOfFieldGreen", fixDofGreen, 0, 3),
    I("Graphics", "Vignette", vignette, 0, 1), I("Graphics", "LensDirt", lensDirt, 0, 1), I("Graphics", "LensFlare", lensFlare, 0, 1),
    I("Graphics", "ColorGrading", colorGrading, 0, 1), I("Graphics", "EnemyOutlines", outlines, 0, 1), I("Graphics", "FilmGrain", filmGrain, 0, 1),
    I("Graphics", "MotionBlurOffEverywhere", noMotionBlur, 0, 1), I("Graphics", "RadialBlur", radialBlur, 0, 1), I("Graphics", "AntiAliasingMode", antiAliasing, 0, 4), I("Graphics", "ImprovedSmaaT2x", betterTaa, 0, 1), I("Graphics", "TaaSmaaFallback", taaSmaa, 0, 1), I("Advanced", "StutterFix", stutterFix, 0, 2), I("Advanced", "StutterMaxMBps", stutterMBps, 50, 4000), I("Advanced", "StutterBurstMB", stutterBurstMB, 1, 64), I("Advanced", "StutterLoaderBudgetMs", stutterLoaderMs, 0, 16), I("Advanced", "StutterReadbackWaitMs", stutterReadbackMs, 0, 50), I("Advanced", "StutterShaderCache", stutterShaders, 0, 1), I("Advanced", "SharperMenuText", sharperText, 0, 1),
    I("General", "ScreenShake", screenShake, 0, 1), I("General", "UpdateNotices", updateNotices, 0, 1),

    I("General", "SkipIntroVideos", skipIntro, 0, 1), I("General", "MuteInBackground", muteInBackground, 0, 1), I("General", "KeepRunningInBackground", runInBackground, 0, 1),
    I("General", "HighPriority", highPriority, 0, 1), I("General", "ScreenshotKey", screenshotKey, 0, 254),
    I("Controls", "MorePads", morePads, 0, 1), I("Controls", "InputMode", inputMode, 0, 3), I("Controls", "ExtraDeadzone", deadzone, 0, 50),
    I("Graphics", "DrawDistance", drawDistance, 0, 3), I("Graphics", "LevelOfDetail", lodDetail, 0, 3),
    I("Controls", "GyroAiming", gyroMode, 0, 2), I("Controls", "GyroSensitivity", gyroSens, 10, 1000), I("Controls", "GyroVerticalPercent", gyroVertical, 10, 200),
    I("Controls", "GyroSpace", gyroSpace, 0, 4), I("Controls", "GyroInvertX", gyroInvertX, 0, 1), I("Controls", "GyroInvertY", gyroInvertY, 0, 1),
    I("Controls", "GyroTightening", gyroTighten, 0, 30), I("Controls", "GyroSmoothing", gyroSmooth, 0, 30), I("Controls", "GyroZoomScale", gyroZoomScale, 0, 1),
    I("Controls", "MenuKey", menuKey, 1, 254), I("Controls", "ButtonPrompts", buttonPrompts, 0, 3),
    I("Multiplayer", "FollowHost", coopFollow, 0, 1), I("Multiplayer", "TeleportCooldown", tpCooldown, 0, 120), I("Controls", "TeleportKey", tpKey, 1, 254), S("Multiplayer", "TestLaunchOptions", mpArgs),
    I("Multiplayer", "Network", netMode, 0, 2), I("Multiplayer", "PublicGame", mpPublic, 0, 1), I("Multiplayer", "UPnP", upnp, 0, 1),
    S("Multiplayer", "Name", playerName), I("Multiplayer", "GameType", gameType, 0, 2),
    S("Multiplayer", "PlayerId", playerId), I("Multiplayer", "Character", mpCharacter, 0, 1), I("Multiplayer", "GuestOwnCharacter", guestOwnChar, 0, 1),
    S("SplitScreen", "Player2Name", splitName[2]), S("SplitScreen", "Player3Name", splitName[3]), S("SplitScreen", "Player4Name", splitName[4]), I("SplitScreen", "GuestsLoadOwnSave", splitOwnSave, 0, 1), I("Multiplayer", "NameChosen", nameChosen, 0, 1),
    S("Advanced", "LaunchOptions", extraArgs), I("Advanced", "VerboseLog", verbose, 0, 1),
};
#undef I
#undef S
#ifdef SOR_DEV
// Developer: "set" changes a setting for this run only. A later save of the settings (the mod saves them after some
// changes of its own) writes the file's own value back for those keys (2.13: a test's "set Character 1" ended up in the
// file and changed the next start).
static char s_devSetKey[16][48]; static char s_devSetWas[16][600]; static bool s_devSetHad[16]; static int s_devSetN = 0;
#endif
bool SetSettingByName(const char* key, const char* val) {
    for (auto& f : kFields) if (IEquals(f.key, key)) {
#ifdef SOR_DEV
        { int k = 0; while (k < s_devSetN && !IEquals(s_devSetKey[k], f.key)) k++;
          if (k == s_devSetN && k < 16) { snprintf(s_devSetKey[k], 48, "%s", f.key); s_devSetHad[k] = GetPrivateProfileStringA(f.sec, f.key, "\x01", s_devSetWas[k], 600, s_ini) && strcmp(s_devSetWas[k], "\x01"); s_devSetN++; } }
#endif
        if (f.i) { int v = atoi(val); *f.i = v < f.lo ? f.lo : v > f.hi ? f.hi : v; } else { strncpy(f.s, val, f.len - 1); f.s[f.len - 1] = 0; }
        return true; }
    return false;
}
void LoadSettings() {
    for (auto& f : kFields) {
        if (f.i) { int v = (int)GetPrivateProfileIntA(f.sec, f.key, *f.i, s_ini); *f.i = v < f.lo ? f.lo : v > f.hi ? f.hi : v; }
        else { char d[512]; strncpy(d, f.s, sizeof d - 1); d[sizeof d - 1] = 0; GetPrivateProfileStringA(f.sec, f.key, d, f.s, f.len, s_ini); }
    }
    if (cfg.fov && cfg.fov < 50) cfg.fov = kGameFovDeg + cfg.fov;      // version 1.0 stored an offset (-10..+40)
    {   // this PC's id (16 hex digits), made once: guests keep a character for each host they play with by it
        bool ok = strlen(cfg.playerId) == 16; for (const char* c = cfg.playerId; ok && *c; c++) ok = isxdigit((unsigned char)*c) != 0;
        if (!ok) { LARGE_INTEGER t; QueryPerformanceCounter(&t); uint64_t v = (uint64_t)t.QuadPart * 0x9E3779B97F4A7C15ull ^ ((uint64_t)GetCurrentProcessId() << 32) ^ GetTickCount64() ^ (uint64_t)(uintptr_t)&t;
            v ^= v >> 29; v *= 0xBF58476D1CE4E5B9ull; v ^= v >> 32; snprintf(cfg.playerId, sizeof cfg.playerId, "%016llX", (unsigned long long)v); }
    }
    // Anti-aliasing until 2.11 (AntiAliasing): 0 off, 1 FXAA, 2 SMAA, 3 "TAA" (the game's SMAA T2x, by default with the
    // mod's eight-sample resolve). From 2.12 (AntiAliasingMode) 3 is SMAA T2x and 4 the mod's TAA, the default: what was
    // TAA is the mod's TAA now.
    if (GetPrivateProfileIntA("Graphics", "AntiAliasingMode", -1, s_ini) < 0) {
        int old = (int)GetPrivateProfileIntA("Graphics", "AntiAliasing", -1, s_ini);
        if (old >= 0) cfg.antiAliasing = old >= 3 ? 4 : old;
    }
    // Improved SMAA T2x was saved as ImprovedTaa until 2.13
    if (GetPrivateProfileIntA("Graphics", "ImprovedSmaaT2x", -1, s_ini) < 0) { int old = (int)GetPrivateProfileIntA("Graphics", "ImprovedTaa", -1, s_ini); if (old >= 0) cfg.betterTaa = old ? 1 : 0; }
    if (cfg.fov > 120) cfg.fov = 120;
}
void SaveOneSetting(const char* sec, const char* key, int v) { char b[16]; snprintf(b, sizeof b, "%d", v); WritePrivateProfileStringA(sec, key, b, s_ini); }
// Launch options for the mod itself (-sor_window, -sor_kbm) change this run only:
// these fields keep their saved values in the file.
static Settings s_saved; static bool s_overridden = false;
#ifdef SOR_DEV
bool g_testGuest = false;
#endif
void SaveSettings() {
    { extern bool SplitGuest(); if (SplitGuest()) return; }
#ifdef SOR_DEV
    if (g_testGuest) return;
#endif    // another player's split-screen copy: player 1's settings stay as they are
    { extern bool SplitHeld(Settings*); Settings held; if (SplitHeld(&held)) {    // player 1 during split screen: the window settings split screen changed keep their own values in the file
        Settings keep = cfg; cfg.windowMode = held.windowMode; cfg.resWidth = held.resWidth; cfg.resHeight = held.resHeight; cfg.runInBackground = held.runInBackground; cfg.renderScale = held.renderScale;
        extern void SplitHold(bool); SplitHold(false); SaveSettings(); SplitHold(true);
        cfg.windowMode = keep.windowMode; cfg.resWidth = keep.resWidth; cfg.resHeight = keep.resHeight; cfg.runInBackground = keep.runInBackground; cfg.renderScale = keep.renderScale; return; } }
    if (s_overridden) { Settings keep = cfg; cfg.mpMode = s_saved.mpMode; memcpy(cfg.mpJoin, s_saved.mpJoin, sizeof cfg.mpJoin); cfg.windowMode = s_saved.windowMode; cfg.inputMode = s_saved.inputMode; cfg.vulkan = s_saved.vulkan;
        bool o = s_overridden; s_overridden = false; SaveSettings(); s_overridden = o;
        cfg.mpMode = keep.mpMode; memcpy(cfg.mpJoin, keep.mpJoin, sizeof cfg.mpJoin); cfg.windowMode = keep.windowMode; cfg.inputMode = keep.inputMode; cfg.vulkan = keep.vulkan; return; }
    // a Chaos Squad match started from the pause menu hosts Chaos Squad only for that match: the file keeps the kind of
    // game the player chose (quitting during the match left "Chaos Squad" as the title screen's choice for good)
    extern int MpChosenGameType(); int playing = cfg.gameType; cfg.gameType = MpChosenGameType();
    for (auto& f : kFields) {
        char b[600];
        if (f.i) snprintf(b, sizeof b, "%d", *f.i); else snprintf(b, sizeof b, "%s", f.s);
        WritePrivateProfileStringA(f.sec, f.key, b, s_ini);
    }
    WritePrivateProfileStringA("Graphics", "AntiAliasing", nullptr, s_ini);     // 2.11 and before (AntiAliasingMode now)
    WritePrivateProfileStringA("Graphics", "ImprovedTaa", nullptr, s_ini);     // 2.13 and before (ImprovedSmaaT2x now)
#ifdef SOR_DEV
    for (int k = 0; k < s_devSetN; k++) for (auto& f : kFields) if (IEquals(f.key, s_devSetKey[k])) WritePrivateProfileStringA(f.sec, f.key, s_devSetHad[k] ? s_devSetWas[k] : nullptr, s_ini);
#endif
    cfg.gameType = playing;
}

// ------------------------------------------------------------ engine launch options
// The engine reads its options from the command line and from commandline.txt next to the game (it ships with
// "-archive assets_archive\toc -warn review -fullscreen"). The mod adds its own at the end of the command line: the C runtime
// keeps its copy of the command line in _wcmdln / _acmdln, which Sunset.exe's start-up code reads after this DLL is loaded.
static wchar_t* s_wcmd; static char* s_acmd;
typedef LPWSTR (WINAPI *GetCmdW_t)(); typedef LPSTR (WINAPI *GetCmdA_t)();
static GetCmdW_t o_GetCmdW; static GetCmdA_t o_GetCmdA;
static LPWSTR WINAPI Hook_GetCmdW() { return s_wcmd ? s_wcmd : o_GetCmdW(); }
static LPSTR WINAPI Hook_GetCmdA() { return s_acmd ? s_acmd : o_GetCmdA(); }
static void Append(char* out, size_t n, const char* add) {
    if (!add || !*add) return; size_t k = strlen(out);
    snprintf(out + k, n - k, "%s%s", k ? " " : "", add);
}
static void TakeToken(wchar_t* cmd, wchar_t* at, int words) {   // remove " -sor_x [value]" from the command line
    (void)cmd; wchar_t* e = at;
    for (int w = 0; w < words; w++) { while (*e == L' ') e++; while (*e && *e != L' ') e++; }
    memmove(at, e, (wcslen(e) + 1) * sizeof(wchar_t));
}
static void PrepareCommandLine() {
    const wchar_t* orig = GetCommandLineW();
    wchar_t* copy = (wchar_t*)calloc(wcslen(orig) + 2, sizeof(wchar_t)); wcscpy(copy, orig);
    s_saved = cfg;
    for (wchar_t* m; (m = wcsstr(copy, L" -sor_")) != nullptr;) {
        wchar_t* v = m + 1; wchar_t arg[600] = L""; const wchar_t* sp = wcschr(v, L' ');
        if (sp) { const wchar_t* a = sp; while (*a == L' ') a++; int k = 0; while (a[k] && a[k] != L' ' && k < 599) { arg[k] = a[k]; k++; } arg[k] = 0; }
        if (!wcsncmp(v, L"-sor_wait ", 10)) { TakeToken(copy, m, 2); }
        else if (!wcsncmp(v, L"-sor_window", 11)) { cfg.windowMode = 2; s_overridden = true; TakeToken(copy, m, 1); }
        else if (!wcsncmp(v, L"-sor_guestjoin", 14)) { extern bool g_guestJoinStart; g_guestJoinStart = true; TakeToken(copy, m, 1); }   // guest.cpp
#ifdef SOR_DEV
        // developer: a second copy that plays an online guest on this PC (a small window, its own name, never saves the settings)
        else if (!wcsncmp(v, L"-sor_testguest", 14)) { g_testGuest = true; cfg.windowMode = 2; cfg.resWidth = 1280; cfg.resHeight = 720; cfg.renderScale = 100; cfg.runInBackground = 1;
            snprintf(cfg.playerName, sizeof cfg.playerName, "TestGuest"); TakeToken(copy, m, 1); }
#endif
        else if (!wcsncmp(v, L"-sor_kbm", 8)) { cfg.inputMode = 3; s_overridden = true; TakeToken(copy, m, 1); }
        else if (!wcsncmp(v, L"-sor_dx11", 9)) { cfg.vulkan = 0; s_overridden = true; TakeToken(copy, m, 1); }
        else if (!wcsncmp(v, L"-sor_vulkan", 11)) { cfg.vulkan = 1; s_overridden = true; TakeToken(copy, m, 1); }
        else if (!wcsncmp(v, L"-sor_seatkbm", 12)) { extern void SplitOption(const wchar_t*, const wchar_t*); SplitOption(L"-sor_seatkbm", L""); s_overridden = true; TakeToken(copy, m, 1); }
        else if (!wcsncmp(v, L"-sor_player ", 12) || !wcsncmp(v, L"-sor_tile ", 10) || !wcsncmp(v, L"-sor_pad ", 9) || !wcsncmp(v, L"-sor_link ", 10) || !wcsncmp(v, L"-sor_code ", 10) ||
                 !wcsncmp(v, L"-sor_padkey ", 12) || !wcsncmp(v, L"-sor_name ", 10)) {
            wchar_t nm[16] = L""; int k = 0; while (v[k] && v[k] != L' ' && k < 15) { nm[k] = v[k]; k++; } nm[k] = 0;
            extern void SplitOption(const wchar_t*, const wchar_t*); SplitOption(nm, arg); s_overridden = true; TakeToken(copy, m, 2); }
        else { Log("Unknown mod option ignored"); TakeToken(copy, m, 1); }
    }
    { extern void SplitSettings(); SplitSettings(); }
    char add[2048] = "";
    if (cfg.noMotionBlur) Append(add, sizeof add, "-no_motion_blur");
    // The game encrypts every multiplayer message with a key that came from Xbox Live; on PC there is no key, so each
    // message came out empty and no player could join. Without encryption ("-cryptography none") the messages go through.
    if (!wcsstr(copy, L"-cryptography") && !strstr(cfg.extraArgs, "-cryptography")) Append(add, sizeof add, "-cryptography none");
    // The game's own idle check (5 minutes without either stick moving: "No player activity detected", 10 seconds later
    // out of the game) is for its online play: a player waiting in a Chaos Squad lobby, or a host whose game is in the
    // background, was warned, and the warning stayed on screen after leaving the match until Cancel. The game's own
    // option turns it off (unless the player set one of the afk_disconnect options themselves).
    if (!wcsstr(copy, L"afk_disconnect") && !strstr(cfg.extraArgs, "afk_disconnect") && !strstr(cfg.mpArgs, "afk_disconnect")) Append(add, sizeof add, "-disable_afk_disconnect");
    char mp[1024] = ""; BuildMultiplayerArgs(mp, sizeof mp); Append(add, sizeof add, mp);
    Append(add, sizeof add, cfg.extraArgs);
    snprintf(g_cmdline, sizeof g_cmdline, "%s", add);
    size_t wl = wcslen(copy) + strlen(add) + 4;
    s_wcmd = (wchar_t*)calloc(wl, sizeof(wchar_t)); wcscpy(s_wcmd, copy); free(copy);
    if (*add) { wcscat(s_wcmd, L" "); size_t k = wcslen(s_wcmd); MultiByteToWideChar(CP_UTF8, 0, add, -1, s_wcmd + k, (int)(wl - k)); }
    int an = WideCharToMultiByte(CP_ACP, 0, s_wcmd, -1, nullptr, 0, nullptr, nullptr); s_acmd = (char*)calloc(an + 1, 1);
    WideCharToMultiByte(CP_ACP, 0, s_wcmd, -1, s_acmd, an, nullptr, nullptr);
    HMODULE crt = GetModuleHandleA("ucrtbase.dll");
    auto pw = crt ? (wchar_t** (__cdecl*)())GetProcAddress(crt, "__p__wcmdln") : nullptr;
    auto pa = crt ? (char** (__cdecl*)())GetProcAddress(crt, "__p__acmdln") : nullptr;
    if (pw) *pw() = s_wcmd; if (pa) *pa() = s_acmd;
    HookExport("kernelbase.dll", "GetCommandLineW", (void*)Hook_GetCmdW, (void**)&o_GetCmdW);
    HookExport("kernelbase.dll", "GetCommandLineA", (void*)Hook_GetCmdA, (void**)&o_GetCmdA);
    Log("Launch options added by the mod: %s%s%s", *add ? add : "(none)", s_overridden ? "  [this run's own mod options]" : "", pw ? "" : "  [C runtime not found: only GetCommandLine carries them]");
}

bool SettingsOverridden() { return s_overridden; }
void RestartGameWith(const wchar_t* extra);
void RestartGame() { RestartGameWith(L""); }
void RestartGameWith(const wchar_t* extra) {
    SaveSettings();
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    // the original command line, without what the mod added (the new process adds it again from the settings)
    const wchar_t* orig = o_GetCmdW ? o_GetCmdW() : GetCommandLineW();
    wchar_t base[4096]; wcsncpy(base, orig, 4095); base[4095] = 0;
    for (wchar_t* w; (w = wcsstr(base, L" -sor_wait ")) != nullptr;) {   // from an earlier restart: only this process is waited for
        wchar_t* e = w + 11; while (*e && *e != L' ') e++; memmove(w, e, (wcslen(e) + 1) * sizeof(wchar_t)); }
    for (wchar_t* w; *extra && (w = wcsstr(base, extra)) != nullptr;) memmove(w, w + wcslen(extra), (wcslen(w + wcslen(extra)) + 1) * sizeof(wchar_t));   // added once only
    wchar_t cmd[4096]; _snwprintf(cmd, 4096, L"%ls%ls -sor_wait %lu", base, extra, GetCurrentProcessId());
    STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi = {};
    wchar_t dir[MAX_PATH]; wcscpy(dir, exe); if (wchar_t* s = wcsrchr(dir, L'\\')) *s = 0;
    if (CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, 0, nullptr, dir, &si, &pi)) {
        Log("Restarting the game"); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        TerminateProcess(GetCurrentProcess(), 0);
    } else Log("Restart failed (error %lu)", GetLastError());
}

// ------------------------------------------------------------ crash report
// When something goes wrong, the log says where (module and offset), so a problem can be traced to the mod, the game
// or a driver. First-chance access violations are noted too (at most a few), since a crash may end the process
// before Windows' error dialog is reached.
static const char* ModuleOf(void* a, uintptr_t* off) {
    static char name[MAX_PATH]; HMODULE m = nullptr; *off = (uintptr_t)a;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) && m) {
        GetModuleFileNameA(m, name, sizeof name); *off = (uintptr_t)a - (uintptr_t)m; const char* b = strrchr(name, '\\'); return b ? b + 1 : name; }
    return "?";
}
void DescribeAddress(void* a, char* out, size_t n) { uintptr_t off; const char* m = ModuleOf(a, &off); snprintf(out, n, "%s+0x%llx", m, (unsigned long long)off);
}
bool DescribeUnloaded(void* a, char* out, size_t n);
static void LogException(EXCEPTION_POINTERS* e, const char* kind) {
    uintptr_t off; const char* mod = ModuleOf(e->ExceptionRecord->ExceptionAddress, &off);
    ULONG_PTR how = e->ExceptionRecord->ExceptionInformation[0];
    char gone[128] = ""; if (!strcmp(mod, "?") && DescribeUnloaded(e->ExceptionRecord->ExceptionAddress, gone + 2, sizeof gone - 3)) { gone[0] = ' '; gone[1] = '('; strcat(gone, ")"); }
    Log("%s: exception %08lx at %s+0x%llx%s (thread %lu)%s", kind, e->ExceptionRecord->ExceptionCode, mod, (unsigned long long)off, gone, GetCurrentThreadId(),
        e->ExceptionRecord->ExceptionCode == 0xC0000005 ? (how == 8 ? " running code" : how ? " writing" : " reading") : "");
    if (e->ExceptionRecord->ExceptionCode == 0xC0000005) Log("   address %p", (void*)e->ExceptionRecord->ExceptionInformation[1]);
    CONTEXT* r = e->ContextRecord;
    Log("   rax %llx rbx %llx rcx %llx rdx %llx rsi %llx rdi %llx rbp %llx rsp %llx", r->Rax, r->Rbx, r->Rcx, r->Rdx, r->Rsi, r->Rdi, r->Rbp, r->Rsp);
    Log("   r8 %llx r9 %llx r10 %llx r11 %llx r12 %llx r13 %llx r14 %llx r15 %llx", r->R8, r->R9, r->R10, r->R11, r->R12, r->R13, r->R14, r->R15);
    {   // the call chain, unwound with the game's own unwind data
        CONTEXT c = *r; char line[512] = ""; size_t k = 0;
        for (int i = 0; i < 12 && c.Rip; i++) {
            DWORD64 base = 0; PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
            if (i) { uintptr_t o; const char* n = ModuleOf((void*)c.Rip, &o); k += snprintf(line + k, sizeof line - k, " <- %s+0x%llx", n, (unsigned long long)o); if (k >= sizeof line - 1) break; }
            if (f) { void* hd = nullptr; DWORD64 ef[2] = {}; RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &hd, ef, nullptr); }
            else { MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery((void*)c.Rsp, &mi, sizeof mi) || mi.State != MEM_COMMIT) break; c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; }
        }
        Log("   calls:%s", line);
    }
    // a few return addresses from the stack, to see who called
    uintptr_t* sp = (uintptr_t*)e->ContextRecord->Rsp; int shown = 0;
    for (int i = 0; i < 512 && shown < 8; i++) { MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery(sp + i, &mi, sizeof mi) || mi.State != MEM_COMMIT) break;
        uintptr_t v = sp[i]; HMODULE m = nullptr;
        if (v > 0x10000 && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)v, &m) && m) {
            MEMORY_BASIC_INFORMATION cm; if (VirtualQuery((void*)v, &cm, sizeof cm) && (cm.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE))) {
                uintptr_t o2; const char* n2 = ModuleOf((void*)v, &o2); Log("   stack: %s+0x%llx", n2, (unsigned long long)o2); shown++; } } }
}
bool UnloadedCodeRescue(EXCEPTION_POINTERS* e);
static LONG CALLBACK FirstChance(EXCEPTION_POINTERS* e) {
    DWORD c = e->ExceptionRecord->ExceptionCode; static volatile LONG n = 0;
    if (c == 0xC0000005 && e->ExceptionRecord->NumberParameters >= 2 && e->ExceptionRecord->ExceptionInformation[1] == (ULONG_PTR)e->ExceptionRecord->ExceptionAddress) {
        if (InterlockedIncrement(&n) <= 6) LogException(e, "First-chance");
        UnloadedCodeRescue(e);       // a thread of a library that was unloaded: only that thread ends (unload.cpp)
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if ((c == 0xC0000005 || c == 0xC000001D || c == 0xC0000096 || c == 0xC00000FD || c == 0xC0000409 || c == 0xC0000374) && InterlockedIncrement(&n) <= 6) LogException(e, "First-chance");
    return EXCEPTION_CONTINUE_SEARCH;
}
static LPTOP_LEVEL_EXCEPTION_FILTER o_Filter;
static LONG WINAPI Crash(EXCEPTION_POINTERS* e) { LogException(e, "CRASH"); return o_Filter ? o_Filter(e) : EXCEPTION_CONTINUE_SEARCH; }
typedef LPTOP_LEVEL_EXCEPTION_FILTER (WINAPI *SUEF_t)(LPTOP_LEVEL_EXCEPTION_FILTER);
static SUEF_t o_SUEF;
static LPTOP_LEVEL_EXCEPTION_FILTER WINAPI Hook_SUEF(LPTOP_LEVEL_EXCEPTION_FILTER f) { LPTOP_LEVEL_EXCEPTION_FILTER old = o_Filter; o_Filter = f; return old; }   // ours stays in front

// ------------------------------------------------------------ start-up
static void SystemTweaks() {
    // Sharp output on scaled desktops (PCGamingWiki: the game is blurry or the wrong size with DPI scaling above 100%).
    if (HMODULE u = GetModuleHandleA("user32.dll")) {
        auto ctx = (BOOL(WINAPI*)(HANDLE))GetProcAddress(u, "SetProcessDpiAwarenessContext");
        if (!ctx || !ctx((HANDLE)-4 /* per monitor v2 */)) if (auto old = (BOOL(WINAPI*)())GetProcAddress(u, "SetProcessDPIAware")) old();
    }
    if (cfg.highPriority) {
        SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
        // Windows 11 may run background-ish processes on efficiency cores: tell it this one wants full speed.
        struct { ULONG Version, ControlMask, StateMask; } p = { 1, 1 /* execution speed */, 0 };
        auto spi = (BOOL(WINAPI*)(HANDLE, int, void*, DWORD))GetProcAddress(GetModuleHandleA("kernel32.dll"), "SetProcessInformation");
        if (spi) spi(GetCurrentProcess(), 4 /* ProcessPowerThrottling */, &p, sizeof p);
    }
    timeBeginPeriod(1);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self); g_self = self; g_exe = GetModuleHandleA(nullptr);
    InitializeCriticalSection(&s_logCs);
    auto range = [](HMODULE m, uintptr_t& lo, uintptr_t& hi) { auto* b = (uint8_t*)m; auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew); lo = (uintptr_t)b; hi = lo + nt->OptionalHeader.SizeOfImage; };
    range(g_exe, s_exeLo, s_exeHi); range(self, s_modLo, s_modHi);
    GetModuleFileNameA(self, s_dir, sizeof s_dir); if (char* s = strrchr(s_dir, '\\')) *s = 0;
    GetModuleFileNameA(nullptr, s_gameDir, sizeof s_gameDir); if (char* s = strrchr(s_gameDir, '\\')) *s = 0;
    // restarted by the mod: let the old process finish closing first (it holds the save files, the sockets and copy 1's name)
    const wchar_t* w = nullptr; for (const wchar_t* f = GetCommandLineW(); (f = wcsstr(f, L" -sor_wait ")) != nullptr; f += 11) w = f;   // the last one
    if (w) if (DWORD pid = wcstoul(w + 11, nullptr, 10))
        if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid)) { WaitForSingleObject(h, 15000); CloseHandle(h); }
    // more than one copy of the game (local multiplayer tests): each gets its own log
    for (g_instance = 1; g_instance < 9; g_instance++) { char n[64]; snprintf(n, sizeof n, "Local\\SunsetOverdriveReborn_%d", g_instance);
        HANDLE mx = CreateMutexA(nullptr, FALSE, n); if (mx && GetLastError() != ERROR_ALREADY_EXISTS) break; if (mx) CloseHandle(mx); }
    snprintf(s_ini, sizeof s_ini, "%s\\SunsetOverdriveReborn.ini", s_dir);
    if (g_instance == 1) snprintf(s_log, sizeof s_log, "%s\\SunsetOverdriveReborn.log", s_dir); else snprintf(s_log, sizeof s_log, "%s\\SunsetOverdriveReborn_%d.log", s_dir, g_instance);
    {   char prev[MAX_PATH]; snprintf(prev, sizeof prev, "%.*s.previous.log", (int)(strlen(s_log) - 4), s_log); MoveFileExA(s_log, prev, MOVEFILE_REPLACE_EXISTING); }
    char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, sizeof exe); const char* base = strrchr(exe, '\\'); base = base ? base + 1 : exe;
    Log("Sunset Overdrive Reborn %s%s  (%s, copy %d)", SOR_VERSION,
#ifdef SOR_DEV
        " developer build",
#else
        "",
#endif
        base, g_instance);
    if (!IEquals(base, "Sunset.exe")) { Log("Not Sunset.exe: the mod stays out of the way (controllers only)"); LoadSettings(); InstallPads(); return TRUE; }
    {   auto* b = (uint8_t*)g_exe; auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
        Log("Sunset.exe link stamp %lu, image %lu MB", (unsigned long)nt->FileHeader.TimeDateStamp, (unsigned long)(nt->OptionalHeader.SizeOfImage >> 20)); }
    LoadSettings(); SaveSettings();   // a new file, or keys added by newer versions
    PrepareCommandLine();
    AddVectoredExceptionHandler(0, FirstChance);
    { extern void InstallUnloadGuard(); InstallUnloadGuard(); }
    SetUnhandledExceptionFilter(Crash); HookExport("kernelbase.dll", "SetUnhandledExceptionFilter", (void*)Hook_SUEF, (void**)&o_SUEF);
    SystemTweaks();
    InstallDisplay();
    InstallInput();
    InstallD3D();
    InstallNet();
    extern void InstallLink(); InstallLink();
    { extern void InstallSplit(); InstallSplit(); extern void InstallNames(); InstallNames(); }
    extern void InstallSaves(); InstallSaves();
    { extern void StutterInit(); StutterInit(); }
    extern void InstallIo(); InstallIo();
    extern void InstallStory(); InstallStory();
    InstallMovies();
    InstallPads();
    HooksEnable();
    extern void UpdateStart(); UpdateStart();
#ifdef SOR_DEV
    extern void StartDevCommands(); StartDevCommands();
#endif
    Log("Ready. %s opens the mod menu.", cfg.menuKey == VK_F10 ? "F10" : "The menu key");
    return TRUE;
}
