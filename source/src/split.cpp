// Split screen: 2 to 4 players on one PC, one copy of the game per player (as in Iron Brigade Reborn).
//
// Sunset Overdrive draws one player's view and plays co-op only over its network code, so each extra player runs in a
// copy of the game that player 1's copy starts. Every copy fills its own part of the screen (one above the other or side
// by side for two players, quarters for three or four), reads only its own player's controller, keeps its own saves and
// joins player 1's game through the link on this PC (link.cpp), as a friend over the internet would. Player 1's copy
// plays the sound; the others are muted. Player 1 plays with the keyboard and mouse or the first controller; players
// 2 to 4 with the next controllers, in the order they were plugged in.
//
// The other copies are started with "-sor_player <n> -sor_tile <x>,<y>,<w>,<h> -sor_pad <controller> -sor_link <port>".
#include "common.h"
#include <shlobj.h>

int g_player = 1;            // 1 the copy you started, 2-4 a copy started for another player
RECT g_tile = {};            // this copy's part of the screen while split screen is on (empty: the whole screen)
int g_padOnly = -1;          // -1 every controller, -2 none (keyboard and mouse), else the n-th controller only
static int s_linkPort = 0; static char s_code[16];
static HANDLE s_proc[5]; static HANDLE s_job;
static volatile LONG s_players = 0;

bool SplitGuest() { return g_player > 1; }
int SplitPlayers() { return s_players; }
// Command-line options of a copy started for another player (main.cpp hands them over).
void SplitOption(const wchar_t* name, const wchar_t* value) {
    if (!wcscmp(name, L"-sor_player")) { int n = _wtoi(value); if (n >= 2 && n <= 4) g_player = n; }
    else if (!wcscmp(name, L"-sor_tile")) { int x, y, w, h; if (swscanf(value, L"%d,%d,%d,%d", &x, &y, &w, &h) == 4 && w > 100 && h > 100) g_tile = { x, y, x + w, y + h }; }
    else if (!wcscmp(name, L"-sor_pad")) g_padOnly = _wtoi(value);
    else if (!wcscmp(name, L"-sor_link")) s_linkPort = _wtoi(value);
    else if (!wcscmp(name, L"-sor_code")) WideCharToMultiByte(CP_UTF8, 0, value, -1, s_code, sizeof s_code, nullptr, nullptr);
}
// Settings of another player's copy: player 1's, in its part of the screen, running and silent in the background,
// with only its own controller.
void SplitSettings() {
    if (!SplitGuest()) return;
    cfg.windowMode = 1; cfg.resWidth = g_tile.right - g_tile.left; cfg.resHeight = g_tile.bottom - g_tile.top; cfg.renderScale = 100;
    cfg.runInBackground = 1; cfg.muteInBackground = 0; cfg.clipCursor = 0; cfg.inputMode = 2; cfg.skipIntro = 1;
    Log("Split screen: this copy is player %d's (%ldx%ld at %ld,%ld, controller %d)", g_player, g_tile.right - g_tile.left, g_tile.bottom - g_tile.top, g_tile.left, g_tile.top, g_padOnly + 1);
}

// ------------------------------------------------------------ the parts of the screen
void SplitTiles(int players, int layout, RECT m, RECT* t /* [5] */) {
    memset(t, 0, sizeof(RECT) * 5); LONG w = m.right - m.left, h = m.bottom - m.top, x = m.left, y = m.top;
    if (players <= 1) { t[1] = m; return; }
    if (players == 2) {
        if (layout == 1) { t[1] = { x, y, x + w / 2, y + h }; t[2] = { x + w / 2, y, x + w, y + h }; }
        else { t[1] = { x, y, x + w, y + h / 2 }; t[2] = { x, y + h / 2, x + w, y + h }; }
        return;
    }
    t[1] = { x, y, x + w / 2, y + h / 2 }; t[2] = { x + w / 2, y, x + w, y + h / 2 }; t[3] = { x, y + h / 2, x + w / 2, y + h }; t[4] = { x + w / 2, y + h / 2, x + w, y + h };
}

// ------------------------------------------------------------ each player's saves
// The game keeps its saves under the local application data folder (SHGetFolderPath, CSIDL_LOCAL_APPDATA). Another
// player's copy is given a folder of its own instead: SunsetOverdriveReborn\SplitScreen\Player <n>. The first time, it
// starts as a copy of player 1's saves, so every player has a character and their unlocks.
static wchar_t s_appData[MAX_PATH];
const wchar_t* SplitAppData() { return *s_appData ? s_appData : nullptr; }
typedef HRESULT (WINAPI *SHGetFolderPathW_t)(HWND, int, HANDLE, DWORD, LPWSTR); static SHGetFolderPathW_t o_SHGFP;
static HRESULT WINAPI Hook_SHGFP(HWND h, int csidl, HANDLE t, DWORD fl, LPWSTR out) {
    if (*s_appData && out && (csidl & 0xff) == CSIDL_LOCAL_APPDATA && FromGame(__builtin_return_address(0))) { wcsncpy(out, s_appData, MAX_PATH - 1); out[MAX_PATH - 1] = 0; return S_OK; }
    return o_SHGFP(h, csidl, t, fl, out);
}
static void MakeDirsW(const wchar_t* path) {
    wchar_t p[MAX_PATH]; wcsncpy(p, path, MAX_PATH - 1); p[MAX_PATH - 1] = 0;
    for (wchar_t* s = p + 3; *s; s++) if (*s == L'\\') { *s = 0; CreateDirectoryW(p, nullptr); *s = L'\\'; }
    CreateDirectoryW(p, nullptr);
}
static int CopySaves(const wchar_t* from, const wchar_t* to) {     // Saves\<id>\*.save, one level of folders
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls\\*", from); WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); int n = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (fd.cFileName[0] == L'.') continue;
        wchar_t a[MAX_PATH], b[MAX_PATH]; _snwprintf(a, MAX_PATH, L"%ls\\%ls", from, fd.cFileName); _snwprintf(b, MAX_PATH, L"%ls\\%ls", to, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { MakeDirsW(b); n += CopySaves(a, b); }
        else { size_t l = wcslen(fd.cFileName); if (l > 5 && !_wcsicmp(fd.cFileName + l - 5, L".save") && CopyFileW(a, b, TRUE)) n++; }
    } while (FindNextFileW(h, &fd));
    FindClose(h); return n;
}
static void PrepareSaves() {
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    _snwprintf(s_appData, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\SplitScreen\\Player %d", mod, g_player);
    wchar_t mine[MAX_PATH]; _snwprintf(mine, MAX_PATH, L"%ls\\Sunset\\Saves", s_appData);
    if (GetFileAttributesW(mine) == INVALID_FILE_ATTRIBUTES) {
        wchar_t la[MAX_PATH], theirs[MAX_PATH]; GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH); _snwprintf(theirs, MAX_PATH, L"%ls\\Sunset\\Saves", la);
        MakeDirsW(mine); int n = CopySaves(theirs, mine);
        Log("Split screen: player %d's saves start as a copy of player 1's (%d file(s))", g_player, n);
    }
}

// ------------------------------------------------------------ player 1: start and end split screen
static Settings s_before; static bool s_held = false;
bool SplitHeld(Settings* out) { if (!s_held) return false; *out = s_before; return true; }
void SplitHold(bool on) { static bool saved; if (!on) { saved = s_held; s_held = false; } else s_held = saved; }
static RECT ScreenOf() { HWND w = GameWindow(); MONITORINFO mi = { sizeof mi }; GetMonitorInfoW(MonitorFromWindow(w ? w : GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY), &mi); return mi.rcMonitor; }
int PadCount();
uint16_t LinkPort(); int LinkRole();
bool SplitStart(int players, int layout, bool p1Keyboard) {
    if (SplitGuest() || players < 2 || players > 4) return false;
    if (LinkRole() != 1) { OnlineHost(); for (int t = 0; t < 40 && LinkRole() != 1; t++) Sleep(50); }
    if (LinkRole() != 1) { Log("Split screen: could not host the game the other players join"); return false; }
    RECT scr = ScreenOf(), t[5]; SplitTiles(players, layout, scr, t);
    if (!s_job) { s_job = CreateJobObjectA(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {}; li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (s_job) SetInformationJobObject(s_job, JobObjectExtendedLimitInformation, &li, sizeof li); }
    int pads = PadCount(); int firstPad = p1Keyboard ? 0 : 1;      // which controller each other player gets
    for (int n = 2; n <= players; n++) {
        DWORD code; if (s_proc[n] && GetExitCodeProcess(s_proc[n], &code) && code == STILL_ACTIVE) continue;
        if (s_proc[n]) { CloseHandle(s_proc[n]); s_proc[n] = nullptr; }
        wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); wchar_t dir[MAX_PATH]; wcscpy(dir, exe); if (wchar_t* s = wcsrchr(dir, L'\\')) *s = 0;
        wchar_t cmd[1024]; extern const char* OnlineCode(); wchar_t wcode[16] = L""; MultiByteToWideChar(CP_UTF8, 0, OnlineCode(), -1, wcode, 16);
        _snwprintf(cmd, 1024, L"\"%ls\" -sor_player %d -sor_tile %ld,%ld,%ld,%ld -sor_pad %d -sor_link %d%ls%ls", exe, n, t[n].left, t[n].top, t[n].right - t[n].left, t[n].bottom - t[n].top,
                   firstPad + n - 2, LinkPort(), *wcode ? L" -sor_code " : L"", wcode);
        STARTUPINFOW si = { sizeof si }; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_SHOWNOACTIVATE; PROCESS_INFORMATION pi = {};
        if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, dir, &si, &pi)) { Log("Split screen: player %d's copy could not start (error %lu)", n, GetLastError()); continue; }
        if (s_job) AssignProcessToJobObject(s_job, pi.hProcess);
        ResumeThread(pi.hThread); CloseHandle(pi.hThread); s_proc[n] = pi.hProcess;
        Log("Split screen: player %d's copy started (controller %d%s)", n, firstPad + n - 1, firstPad + n - 1 > pads ? ", not plugged in yet" : "");
    }
    g_tile = t[1]; g_padOnly = p1Keyboard ? -2 : 0; InterlockedExchange(&s_players, players);
    if (!s_held) { s_before = cfg; s_held = true; }
    // Player 1's copy also becomes a borderless window on its part of the screen, drawn at that part's size, and keeps
    // going while another copy's window is clicked. Ending split screen puts these back (and the INI keeps them).
    cfg.windowMode = 1; cfg.resWidth = t[1].right - t[1].left; cfg.resHeight = t[1].bottom - t[1].top; cfg.renderScale = 100; cfg.runInBackground = 1;
    DisplayApply(); ApplyResolution();
    Log("Split screen started: %d players, %s", players, players == 2 ? (layout ? "side by side" : "one above the other") : "quarters");
    OverlayNotify(players == 2 ? "Split screen: player 2's game is starting" : "Split screen: the other players' games are starting");
    return true;
}
void SplitStop() {
    for (int n = 2; n <= 4; n++) if (s_proc[n]) { TerminateProcess(s_proc[n], 0); CloseHandle(s_proc[n]); s_proc[n] = nullptr; Log("Split screen: player %d's copy closed", n); }
    if (s_players) { InterlockedExchange(&s_players, 0); g_tile = {}; g_padOnly = -1;
        if (s_held) { cfg.windowMode = s_before.windowMode; cfg.resWidth = s_before.resWidth; cfg.resHeight = s_before.resHeight; cfg.renderScale = s_before.renderScale; cfg.runInBackground = s_before.runInBackground; s_held = false; }
        DisplayApply(); ApplyResolution(); Log("Split screen ended"); }
}
int SplitRunning() { int k = 0; for (int n = 2; n <= 4; n++) { DWORD c; if (s_proc[n] && GetExitCodeProcess(s_proc[n], &c) && c == STILL_ACTIVE) k++; } return k; }

// ------------------------------------------------------------ the other copies: join player 1's game
// Every game tick (OnlineTick): connect the link to player 1's copy, then, once player 1 is playing in the world, the
// game's own join (the same way a friend joins). Tried again every 15 seconds until it worked.
bool LinkJoin(const char* host, uint16_t port, const char* secret); bool LinkHostInWorld();
bool InWorld();
void SplitTick(bool inSession) {
    if (!SplitGuest() || !s_linkPort) return;
    static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (now < next) return;
    int role = LinkRole();
    if (role == 0) { next = now + 3000; LinkJoin("127.0.0.1", (uint16_t)s_linkPort, s_code); return; }
    if (role != 3 || inSession || InWorld() || !LinkHostInWorld()) { next = now + 1000; return; }
    next = now + 15000; Log("Split screen: player 1 is playing; joining their game"); OnlineFind();
}

// ------------------------------------------------------------ set-up
void InstallSplit() {
    if (!SplitGuest()) return;
    PrepareSaves();
    MuteProcess(true);
    HookExport("shell32.dll", "SHGetFolderPathW", (void*)Hook_SHGFP, (void**)&o_SHGFP);
}
