// Split screen: 2 to 4 players on one PC, one copy of the game per player (as in Iron Brigade Reborn).
//
// Sunset Overdrive draws one player's view and plays co-op only over its network code, so each extra player runs in a
// copy of the game that player 1's copy starts. Every copy fills its own part of the screen (one above the other for
// two players; for three, two side by side on top and one across the bottom; quarters for four), reads only its own player's controller (or the keyboard and mouse), keeps
// its own saves and joins player 1's game through the link on this PC (link.cpp), as a friend over the internet would.
// Player 1's copy plays the sound; the others are muted.
//
// Who plays with what is chosen on the join screen, as in Iron Brigade Reborn: each player presses A on their own
// controller (or ENTER for the keyboard and mouse) and gets the next seat; START (or SPACE) begins. The controller is
// handed to its player's copy by its device path, which is the same in every copy of the game. The keyboard and mouse
// go to the window in front, so the copy of the player who has them is the one that takes the focus.
//
// Cutscenes: when player 1's hero is in a cutscene, player 1's copy covers the whole screen until it ends, so the
// cutscene shows once, full screen, instead of in every player's part.
//
// The other copies are started with "-sor_player <n> -sor_tile <x>,<y>,<w>,<h> -sor_padkey <hex> | -sor_seatkbm
// -sor_name <hex> -sor_link <port> -sor_code <code>".
#include "common.h"
#include "MinHook.h"
#include <shlobj.h>
#include <math.h>

int g_player = 1;            // 1 the copy you started, 2-4 a copy started for another player
RECT g_tile = {};            // this copy's part of the screen while split screen is on (empty: the whole screen)
int g_padOnly = -1;          // -1 every controller, -2 none (keyboard and mouse), else the n-th controller only
char g_padKey[200] = "";     // this player's controller (its device path), when set
bool g_seatKbm = false;      // this copy's player plays with the keyboard and mouse
bool g_splitOnTop = false;   // player 1's copy covers the screen (a cutscene)
char g_splitName[32] = "";   // another player's copy: that player's name
static int s_linkPort = 0; static char s_code[16];
static HANDLE s_proc[9]; static HANDLE s_job;
static volatile LONG s_players = 0;
static bool s_kbmElsewhere = false;      // player 1's copy: another player has the keyboard and mouse
static RECT s_tiles[9];

bool SplitGuest() { return g_player > 1; }
int SplitPlayers() { return s_players; }
// This copy never takes the focus (another player's copy has the keyboard and mouse, or this one is a controller player's).
bool SplitNoFocus() { return SplitGuest() ? !g_seatKbm : (s_players && s_kbmElsewhere); }
static void FromHex(const wchar_t* h, char* out, size_t n) {
    size_t k = 0; for (; h[0] && h[1] && k + 1 < n; h += 2) { unsigned v; if (swscanf(h, L"%2x", &v) != 1) break; out[k++] = (char)v; } out[k] = 0;
}
static void ToHex(const char* s, wchar_t* out, size_t n) { size_t k = 0; for (; *s && k + 3 < n; s++) k += _snwprintf(out + k, n - k, L"%02x", (unsigned char)*s); out[k] = 0; }
// Command-line options of a copy started for another player (main.cpp hands them over).
void SplitOption(const wchar_t* name, const wchar_t* value) {
    if (!wcscmp(name, L"-sor_player")) { int n = _wtoi(value); if (n >= 2 && n <= 8) g_player = n; }
    else if (!wcscmp(name, L"-sor_tile")) { int x, y, w, h; if (swscanf(value, L"%d,%d,%d,%d", &x, &y, &w, &h) == 4 && w > 100 && h > 100) g_tile = { x, y, x + w, y + h }; }
    else if (!wcscmp(name, L"-sor_pad")) g_padOnly = _wtoi(value);
    else if (!wcscmp(name, L"-sor_padkey")) FromHex(value, g_padKey, sizeof g_padKey);
    else if (!wcscmp(name, L"-sor_seatkbm")) { g_seatKbm = true; g_padOnly = -2; }
    else if (!wcscmp(name, L"-sor_name")) FromHex(value, g_splitName, sizeof g_splitName);
    else if (!wcscmp(name, L"-sor_link")) s_linkPort = _wtoi(value);
    else if (!wcscmp(name, L"-sor_code")) WideCharToMultiByte(CP_UTF8, 0, value, -1, s_code, sizeof s_code, nullptr, nullptr);
}
// Settings of another player's copy: player 1's, in its part of the screen, running and silent in the background,
// with only its own controller (or only the keyboard and mouse).
void SplitSettings() {
    if (!SplitGuest()) return;
    cfg.windowMode = 1; cfg.resWidth = g_tile.right - g_tile.left; cfg.resHeight = g_tile.bottom - g_tile.top; cfg.renderScale = 100;
    cfg.runInBackground = 1; cfg.muteInBackground = 0; cfg.clipCursor = g_seatKbm ? 1 : 0; cfg.inputMode = g_seatKbm ? 3 : 2; cfg.skipIntro = 1;
    if (*g_splitName) snprintf(cfg.playerName, sizeof cfg.playerName, "%s", g_splitName);
    Log("Split screen: this copy is player %d's (%ldx%ld at %ld,%ld, %s)", g_player, g_tile.right - g_tile.left, g_tile.bottom - g_tile.top, g_tile.left, g_tile.top,
        g_seatKbm ? "keyboard and mouse" : *g_padKey ? "its own controller" : "a controller");
}

// ------------------------------------------------------------ the parts of the screen
// Two players: one above the other (the picture fills each half, and the ultrawide fix widens the view to it). Three:
// players 1 and 2 side by side on the top half, player 3 across the whole bottom half. Four: quarters.
void SplitTiles(int players, RECT m, RECT* t /* [9] */) {
    memset(t, 0, sizeof(RECT) * 9); LONG w = m.right - m.left, h = m.bottom - m.top, x = m.left, y = m.top;
    if (players <= 1) { t[1] = m; return; }
    if (players > 4) {           // up to 8 (developer tests of an 8-player game on one PC): 4 across, 2 down
        for (int p = 1; p <= players && p <= 8; p++) { int c = (p - 1) % 4, rw = (p - 1) / 4; t[p] = { x + w * c / 4, y + h * rw / 2, x + w * (c + 1) / 4, y + h * (rw + 1) / 2 }; }
        return;
    }
    if (players == 2) { t[1] = { x, y, x + w, y + h / 2 }; t[2] = { x, y + h / 2, x + w, y + h }; return; }
    t[1] = { x, y, x + w / 2, y + h / 2 }; t[2] = { x + w / 2, y, x + w, y + h / 2 };
    if (players == 3) { t[3] = { x, y + h / 2, x + w, y + h }; return; }
    t[3] = { x, y + h / 2, x + w / 2, y + h }; t[4] = { x + w / 2, y + h / 2, x + w, y + h };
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

// ------------------------------------------------------------ the join screen (player 1's copy)
// Each seat names its player: a player who has never chosen a name (or player 1 before the first-time question) starts
// in the name editor with the default filled in. A controller types on the on-screen keyboard (D-pad to move, A to
// type, X to delete, Y when done); the keyboard player types (Backspace, ENTER when done; TAB edits again).
struct Seat { int kind; char key[200]; char dev[80]; char name[32]; bool editing; int row, col, caps; };        // kind: 1 keyboard and mouse, 2 a controller
static Seat s_seat[9]; static int s_nSeats = 0;                // in the order they joined: seat 1 is player 1
static volatile LONG s_join = 0;                               // the join screen is open
static char s_joinNote[160];
static SRWLOCK s_seatLock = SRWLOCK_INIT;
static volatile LONG s_startReq = 0;
// Player 1 picks how the game starts (left / right on player 1's controller, or the arrows): continue (each player's
// own game) or a new game (every player makes a character). No saves yet: a new game only.
static volatile LONG s_p1New = 0; static int s_saves = -1;
int SavesCount();
bool SplitJoinOpen() { return s_join != 0; }
int SplitStartChoice(int* saves) { *saves = s_saves; return s_saves == 0 ? 1 : (int)s_p1New; }
static void ChoiceMove() { if (s_saves != 0) InterlockedExchange(&s_p1New, !s_p1New); }
const char* PlayerDisplayName(); const char* PlayerDisplayNameDefault();
const char* SplitNameOf(int p) {
    static char b[9][32]; if (p < 1 || p > 8) return "";
    if (p == 1) snprintf(b[1], sizeof b[1], "%s", PlayerDisplayName());   // your name, else your Steam name
    else if (p <= 4 && *cfg.splitName[p]) snprintf(b[p], sizeof b[p], "%s", cfg.splitName[p]);
    else snprintf(b[p], sizeof b[p], "Player %d", p);
    return b[p];
}
// The names the join screen shows: the seat's name, numbered when two seats have the same one ("Tommy (1)", "Tommy (2)").
const char* SplitSeatName(int p) {
    static char b[9][48]; char nm[9][32] = {}; int n;
    AcquireSRWLockShared(&s_seatLock); n = s_nSeats; for (int i = 1; i <= n && i < 9; i++) snprintf(nm[i], 32, "%s", s_seat[i].name); ReleaseSRWLockShared(&s_seatLock);
    if (p < 1 || p > n) return "";
    int same = 0, k = 0; for (int i = 1; i <= n; i++) if (!_stricmp(nm[i], nm[p])) { same++; if (i <= p) k++; }
    if (same > 1) snprintf(b[p], sizeof b[p], "%s (%d)", nm[p], k); else snprintf(b[p], sizeof b[p], "%s", nm[p]);
    return b[p];
}
static int SeatOf(int kind, const char* key) { for (int i = 1; i <= s_nSeats; i++) if (s_seat[i].kind == kind && (kind == 1 || !strcmp(s_seat[i].key, key))) return i; return 0; }
static void Leave(int i) { if (i < 1 || i > s_nSeats) return; memmove(&s_seat[i], &s_seat[i + 1], sizeof(Seat) * (s_nSeats - i)); s_nSeats--; }
static void Join(int kind, const char* key, const char* dev) {
    if (SeatOf(kind, key) || s_nSeats >= 4) return;
    int p = ++s_nSeats; Seat& s = s_seat[p]; s.kind = kind; snprintf(s.key, sizeof s.key, "%s", key ? key : ""); snprintf(s.dev, sizeof s.dev, "%s", dev ? dev : "");
    s.row = s.col = 0; s.caps = 1;
    bool named = p == 1 ? cfg.nameChosen != 0 : *cfg.splitName[p] != 0;
    snprintf(s.name, sizeof s.name, "%s", SplitNameOf(p)); s.editing = !named;
    *s_joinNote = 0;
}
// The on-screen keyboard: 4 rows of 10 keys, then the row of actions (ABC/abc, SPACE, DELETE, DONE).
extern const char* const kOskRows[4] = { "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789-_.!" };
static void SeatDone(int p) {
    Seat& s = s_seat[p]; s.editing = false;
    char* t = s.name; while (*t == ' ') memmove(t, t + 1, strlen(t)); size_t l = strlen(t); while (l && t[l - 1] == ' ') t[--l] = 0;
    if (!*t) snprintf(s.name, sizeof s.name, "%s", p == 1 ? PlayerDisplayNameDefault() : (p == 2 ? "Player 2" : p == 3 ? "Player 3" : "Player 4"));
    if (p == 1) { if (strcmp(s.name, PlayerDisplayNameDefault())) snprintf(cfg.playerName, sizeof cfg.playerName, "%s", s.name); else *cfg.playerName = 0; cfg.nameChosen = 1; }
    else snprintf(cfg.splitName[p], sizeof cfg.splitName[p], "%s", s.name);
    SaveSettings(); Log("Split screen: player %d is \"%s\"", p, s.name);
}
static void OskPress(int p, WORD b) {
    Seat& s = s_seat[p]; size_t l = strlen(s.name);
    if (b & 1) s.row = (s.row + 4) % 5; if (b & 2) s.row = (s.row + 1) % 5;
    if (b & 4) s.col = (s.col + 9) % 10; if (b & 8) s.col = (s.col + 1) % 10;
    if (b & 0x6000) { if (l) s.name[l - 1] = 0; }                                   // X or B: delete
    if (b & 0x8000) { SeatDone(p); return; }                                       // Y: done
    if (b & 0x1000) {                                                              // A: the key under the cursor
        if (s.row < 4) { char c = kOskRows[s.row][s.col]; if (!s.caps && c >= 'A' && c <= 'Z') c += 32; if (l < sizeof s.name - 1) { s.name[l] = c; s.name[l + 1] = 0; } }
        else if (s.col < 2) s.caps = !s.caps;
        else if (s.col < 5) { if (l < sizeof s.name - 1 && l) { s.name[l] = ' '; s.name[l + 1] = 0; } }
        else if (s.col < 7) { if (l) s.name[l - 1] = 0; }
        else SeatDone(p);
    }
}
bool SplitSeatEditing(int p, char* name, int* row, int* col, int* caps) {
    AcquireSRWLockShared(&s_seatLock); bool e = p >= 1 && p <= s_nSeats && s_seat[p].editing;
    if (p >= 1 && p <= s_nSeats) { snprintf(name, 32, "%s", s_seat[p].name); *row = s_seat[p].row; *col = s_seat[p].col; *caps = s_seat[p].caps; }
    ReleaseSRWLockShared(&s_seatLock); return e;
}
static bool AnyEditing() { for (int i = 1; i <= s_nSeats; i++) if (s_seat[i].editing) return true; return false; }
// What the join screen shows.
int SplitSeats(int* kind, char (*dev)[80]) {
    AcquireSRWLockShared(&s_seatLock); int n = s_nSeats;
    for (int i = 1; i <= n; i++) { kind[i] = s_seat[i].kind; snprintf(dev[i], 80, "%s", s_seat[i].dev); }
    ReleaseSRWLockShared(&s_seatLock); return n;
}
const char* SplitJoinNote() { return s_joinNote; }
bool InWorld(); int LinkRole();
static bool CanStartHere() { return !InWorld() || LinkRole() == 1; }
void SplitJoinShow() {
    if (SplitGuest()) return;
    if (s_players) { OverlayNotify("Split screen is on: End split screen is on F10's Multiplayer page"); return; }
    AcquireSRWLockExclusive(&s_seatLock); s_nSeats = 0; *s_joinNote = 0; ReleaseSRWLockExclusive(&s_seatLock);
    s_saves = SavesCount(); InterlockedExchange(&s_p1New, 0);
    if (!CanStartHere()) snprintf(s_joinNote, sizeof s_joinNote, "Split screen starts from the title screen: quit to the title screen first.");
    InterlockedExchange(&s_join, 1); Log("Split screen: join screen open");
}
static void CloseJoin() { InterlockedExchange(&s_join, 0); }
// A controller pressed something while the join screen is open (pad.cpp's thread).
void SplitJoinPad(const char* key, const char* name, int kind, WORD pressed) {
    (void)kind;
    AcquireSRWLockExclusive(&s_seatLock);
    int at = SeatOf(2, key);
    if (at && s_seat[at].editing) OskPress(at, pressed);                                     // typing a name
    else if ((pressed & 0xc) && at == 1) ChoiceMove();                                      // player 1, left / right: continue or new game
    else if (pressed & 0x1000) { if (!at) Join(2, key, name); }                             // A: join
    else if (pressed & 0x8000) { if (at) { s_seat[at].editing = true; s_seat[at].row = s_seat[at].col = 0; } }   // Y: change the name
    else if (pressed & 0x2000) { if (at) Leave(at); else if (!s_nSeats) CloseJoin(); }      // B: leave (or back, with nobody in)
    else if (pressed & 0x10) { if (at && s_nSeats >= 2) { if (AnyEditing()) snprintf(s_joinNote, sizeof s_joinNote, "Waiting for every player to finish their name."); else InterlockedExchange(&s_startReq, 1); } }   // START: play
    ReleaseSRWLockExclusive(&s_seatLock);
}
// A key while the join screen is open (the window thread, from the overlay). True: the key was the join screen's.
bool SplitJoinKey(UINT vk) {
    if (!s_join) return false;
    AcquireSRWLockExclusive(&s_seatLock);
    int at = SeatOf(1, nullptr);
    if (at && s_seat[at].editing) {                                                          // the keyboard player types a name
        size_t l = strlen(s_seat[at].name);
        if (vk == VK_RETURN) SeatDone(at); else if (vk == VK_BACK && l) s_seat[at].name[l - 1] = 0;
    }
    else if ((vk == VK_LEFT || vk == VK_RIGHT) && at == 1) ChoiceMove();
    else if (vk == VK_RETURN) { if (!at) Join(1, "", "Keyboard and mouse"); }
    else if (vk == VK_TAB) { if (at) s_seat[at].editing = true; }
    else if (vk == VK_ESCAPE) { if (at) Leave(at); else CloseJoin(); }
    else if (vk == VK_SPACE) { if (s_nSeats >= 2) { if (AnyEditing()) snprintf(s_joinNote, sizeof s_joinNote, "Waiting for every player to finish their name."); else InterlockedExchange(&s_startReq, 1); } }
    ReleaseSRWLockExclusive(&s_seatLock);
    return true;
}
void SplitJoinChar(wchar_t c) {
    if (!s_join || c < 32 || c > 126) return;
    AcquireSRWLockExclusive(&s_seatLock);
    int at = SeatOf(1, nullptr);
    if (at && s_seat[at].editing) { size_t l = strlen(s_seat[at].name); if (l < sizeof s_seat[at].name - 1) { s_seat[at].name[l] = (char)c; s_seat[at].name[l + 1] = 0; } }
    ReleaseSRWLockExclusive(&s_seatLock);
}

// ------------------------------------------------------------ player 1: start and end split screen
static Settings s_before; static bool s_held = false;
bool SplitHeld(Settings* out) { if (!s_held) return false; *out = s_before; return true; }
void SplitHold(bool on) { static bool saved; if (!on) { saved = s_held; s_held = false; } else s_held = saved; }
static RECT ScreenOf() { HWND w = GameWindow(); MONITORINFO mi = { sizeof mi }; GetMonitorInfoW(MonitorFromWindow(w ? w : GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY), &mi); return mi.rcMonitor; }
int PadCount();
uint16_t LinkPort();
static void UseTile(const RECT& r) { g_tile = r; cfg.resWidth = r.right - r.left; cfg.resHeight = r.bottom - r.top; DisplayApply(); ApplyResolution(); }
static bool StartSeats() {
    Seat seats[9]; int n;
    AcquireSRWLockShared(&s_seatLock); n = s_nSeats; memcpy(seats, s_seat, sizeof seats); ReleaseSRWLockShared(&s_seatLock);
    if (SplitGuest() || n < 2 || n > 8) return false;
    if (!CanStartHere()) { snprintf(s_joinNote, sizeof s_joinNote, "Split screen starts from the title screen: quit to the title screen first."); return false; }
    if (LinkRole() != 1) {        // split screen is a co-op game for up to 4: story co-op
        int want = cfg.gameType == 2 ? 2 : n > 4 ? 1 : 0;     // a Chaos Squad match as chosen; more than 4 (developer tests): free roam for up to 8
        if (cfg.gameType != want) { cfg.gameType = want; Log("Split screen: hosting %s", want ? "a free roam game (up to 8 players)" : "a story co-op game (up to 4 players)"); }
        if (want == 2) Log("Split screen: hosting a Chaos Squad match");
        extern bool g_splitHosting; g_splitHosting = true; OnlineHost(); g_splitHosting = false; for (int t = 0; t < 40 && LinkRole() != 1; t++) Sleep(50);
    }
    if (LinkRole() != 1) { snprintf(s_joinNote, sizeof s_joinNote, "Could not start: the game other players join could not be hosted (see the log)."); Log("Split screen: could not host the game the other players join"); return false; }
    RECT scr = ScreenOf(); SplitTiles(n, scr, s_tiles);
    if (!s_job) { s_job = CreateJobObjectA(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {}; li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (s_job) SetInformationJobObject(s_job, JobObjectExtendedLimitInformation, &li, sizeof li); }
    s_kbmElsewhere = false;
    AllowSetForegroundWindow(ASFW_ANY);        // the copy of the player with the keyboard and mouse takes the focus
    for (int p = 2; p <= n; p++) {
        DWORD code; if (s_proc[p] && GetExitCodeProcess(s_proc[p], &code) && code == STILL_ACTIVE) continue;
        if (s_proc[p]) { CloseHandle(s_proc[p]); s_proc[p] = nullptr; }
        wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); wchar_t dir[MAX_PATH]; wcscpy(dir, exe); if (wchar_t* s = wcsrchr(dir, L'\\')) *s = 0;
        extern const char* OnlineCode(); wchar_t wcode[16] = L""; MultiByteToWideChar(CP_UTF8, 0, OnlineCode(), -1, wcode, 16);
        wchar_t dev[420] = L"", name[80] = L"", hk[410];
        if (seats[p].kind == 1) { wcscpy(dev, L" -sor_seatkbm"); s_kbmElsewhere = true; }
        if (cfg.splitRenderer == 1) wcscat(dev, L" -sor_dx11");
        else { ToHex(seats[p].key, hk, 410); _snwprintf(dev, 420, L" -sor_padkey %ls", hk); }
        ToHex(SplitNameOf(p), name, 80);
        wchar_t cmd[1400];
        _snwprintf(cmd, 1400, L"\"%ls\" -sor_player %d -sor_tile %ld,%ld,%ld,%ld%ls -sor_name %ls -sor_link %d%ls%ls", exe, p, s_tiles[p].left, s_tiles[p].top,
                   s_tiles[p].right - s_tiles[p].left, s_tiles[p].bottom - s_tiles[p].top, dev, name, LinkPort(), *wcode ? L" -sor_code " : L"", wcode);
        STARTUPINFOW si = { sizeof si }; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_SHOWNOACTIVATE; PROCESS_INFORMATION pi = {};
        if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, dir, &si, &pi)) { Log("Split screen: player %d's copy could not start (error %lu)", p, GetLastError()); continue; }
        if (s_job) AssignProcessToJobObject(s_job, pi.hProcess);
        ResumeThread(pi.hThread); CloseHandle(pi.hThread); s_proc[p] = pi.hProcess;
        Log("Split screen: player %d's copy started (%s)", p, seats[p].kind == 1 ? "keyboard and mouse" : seats[p].dev);
    }
    // Player 1's own device: only its controller, or only the keyboard and mouse.
    if (seats[1].kind == 1) { g_padOnly = -2; *g_padKey = 0; } else { snprintf(g_padKey, sizeof g_padKey, "%s", seats[1].key); g_padOnly = 0; }
    InterlockedExchange(&s_players, n);
    if (!s_held) { s_before = cfg; s_held = true; }
    // Player 1's copy also becomes a borderless window on its part of the screen, drawn at that part's size, keeps going
    // and keeps the sound while another copy's window has the focus. Ending split screen puts these back (and the INI
    // keeps them meanwhile).
    cfg.windowMode = 1; cfg.renderScale = 100; cfg.runInBackground = 1; cfg.muteInBackground = 0;
    if (s_kbmElsewhere) cfg.inputMode = 2;
    UseTile(s_tiles[1]);
    Log("Split screen started: %d players, %s; player 1 plays with %s", n, n == 2 ? "one above the other" : n == 3 ? "two on top, one across the bottom" : "quarters", seats[1].kind == 1 ? "the keyboard and mouse" : seats[1].dev);
    OverlayNotify(n == 2 ? "Split screen: player 2's game is starting" : "Split screen: the other players' games are starting");
    return true;
}
void SplitStop() {
    for (int n = 2; n <= 8; n++) if (s_proc[n]) { TerminateProcess(s_proc[n], 0); CloseHandle(s_proc[n]); s_proc[n] = nullptr; Log("Split screen: player %d's copy closed", n); }
    if (s_players) { InterlockedExchange(&s_players, 0); g_tile = {}; g_padOnly = -1; *g_padKey = 0; s_kbmElsewhere = false; g_splitOnTop = false;
        if (s_held) { cfg.windowMode = s_before.windowMode; cfg.resWidth = s_before.resWidth; cfg.resHeight = s_before.resHeight; cfg.renderScale = s_before.renderScale;
            cfg.runInBackground = s_before.runInBackground; cfg.muteInBackground = s_before.muteInBackground; cfg.inputMode = s_before.inputMode; s_held = false; }
        DisplayApply(); ApplyResolution(); Log("Split screen ended"); }
}
int SplitRunning() { int k = 0; for (int n = 2; n <= 8; n++) { DWORD c; if (s_proc[n] && GetExitCodeProcess(s_proc[n], &c) && c == STILL_ACTIVE) k++; } return k; }
// Developer test: seats without pressing anything ("kbm" or "pad<n>" for the n-th controller, in order), then start.
bool SplitStart(int players, int layout, bool p1Keyboard) {
    (void)layout; AcquireSRWLockExclusive(&s_seatLock); s_nSeats = 0;
    for (int p = 1; p <= players && p <= 8; p++) { Seat& s = s_seat[++s_nSeats]; memset(&s, 0, sizeof s);
        if (p == 1 && p1Keyboard) { s.kind = 1; snprintf(s.dev, sizeof s.dev, "Keyboard and mouse"); } else { s.kind = 2; snprintf(s.key, sizeof s.key, "none#%d", p); snprintf(s.dev, sizeof s.dev, "no controller"); } }
    ReleaseSRWLockExclusive(&s_seatLock);
    return StartSeats();
}

// ------------------------------------------------------------ cutscenes: full screen on player 1's copy
// CinematicPlayerStateAction (0x453430 on, 0x453690 off) puts an actor into a cutscene; flag 8 hides the HUD (a real
// cutscene). When it is this PC's hero, player 1's copy covers the screen until the cutscene lets go of the hero.
static const uint32_t kCineOn = 0x453430, kCineOff = 0x453690, kOwnedHere = 0x17f0d80;
typedef void (*Cine_t)(void* actor, const uint32_t* flags); static Cine_t o_CineOn, o_CineOff;
static volatile LONG s_cine = 0; static volatile ULONGLONG s_cineAt = 0;
ULONGLONG CutsceneStartedAt() { return s_cineAt; }       // mm.cpp: a mission's cutscene after the press = it started
static bool Mine(void* actor) { return actor && ((bool (*)(void*))((uint8_t*)g_exe + kOwnedHere))(actor); }
static void Hook_CineOn(void* actor, const uint32_t* flags) { if (flags && (*flags & 8) && Mine(actor)) { InterlockedExchange(&s_cine, 1); s_cineAt = GetTickCount64(); Log("Cutscene: started"); } o_CineOn(actor, flags); }
static void Hook_CineOff(void* actor, const uint32_t* flags) { if (flags && (*flags & 8) && Mine(actor)) { InterlockedExchange(&s_cine, 0); Log("Cutscene: ended"); } o_CineOff(actor, flags); }
bool InCutscene() { return s_cine != 0; }
void DevCutscene(bool on) { InterlockedExchange(&s_cine, on ? 1 : 0); Log("dev: cutscene %s (pretend)", on ? "on" : "off"); }
// The game draws its picture in a 16:9 rectangle of the window (0x1890f90 works it out into the viewport at 0x42aeea0:
// full width and height at +0/+4, the rectangle at +8..+0x14), boxed with black bars at any other shape. Split screen's
// parts are 32:9 (two players): there the picture fills the part, and the ultrawide fix widens the view to it.
static const uint32_t kViewportFit = 0x1890f90, kViewportRect = 0x18912f0;
// The window's size changed (0x17e3260): the game sets the rectangle with 0x18912f0(viewport, w, h, centred), a 16:9
// box centred in the window. In a split screen part it gets the whole part instead.
// On a screen wider than 16:9 (21:9, 32:9) with "Ultrawide: keep the full picture" on, the picture fills the whole window
// too (before 2.03 it stayed a 16:9 box with black bars at the sides, so the Hor+ view never got the wider shape): the
// view is then as wide as the window, and gamecode.cpp keeps its vertical angle what it is at 16:9.
typedef void (*Rect_t)(uint8_t* vp, int w, int h, bool centred); static Rect_t o_Rect;
static bool Split() { return g_tile.right > g_tile.left && g_tile.bottom > g_tile.top; }
static bool WideFill(int w, int h) { return !Split() && cfg.ultrawide && GameBuildKnown() && w > 0 && h > 0 && (float)w / (float)h > 16.0f / 9.0f + 0.01f; }
static void Hook_Rect(uint8_t* vp, int w, int h, bool centred) {
    if (centred && Split()) {
        float a = (float)(g_tile.right - g_tile.left) / (float)(g_tile.bottom - g_tile.top);
        if (fabsf(a - 16.0f / 9.0f) > 0.01f) { centred = false; static int told = 0; if (told++ < 3) Log("Split screen: the picture fills this player's part (not boxed to 16:9)"); }
    }
    // w and h are the box's size, the window's own is at vp+0 and vp+4. Only the width grows: the box's height is the
    // game's own (in a framed window the window can be a row or two taller than the picture the game draws, and a box
    // that tall read past the bottom of the game's images: a green glow).
    bool wide = false;
    if (centred && vp && !Split() && WideFill(*(int*)vp, h) && w < *(int*)vp) {
        wide = true; w = *(int*)vp;
        static int lastW, lastH; if (w != lastW || h != lastH) { lastW = w; lastH = h; Log("Ultrawide: the picture fills the window's width (%dx%d, %.2f:1, not boxed to 16:9)", w, h, (float)w / h); }
    }
    o_Rect(vp, w, h, centred);
    if (wide) UpdateGameHooks();      // the view is wider than 16:9 now: the Hor+ field of view goes in (once)
}
typedef bool (*Fit_t)(uint8_t* vp, void* params); static Fit_t o_Fit;
static bool Hook_Fit(uint8_t* vp, void* params) {
    bool r = o_Fit(vp, params);
    if (!vp) return r;
    int w = *(int*)vp, h = *(int*)(vp + 4);
    bool boxed = w > 0 && h > 0 && (*(int*)(vp + 0x10) != w || *(int*)(vp + 0x14) != h);
    if (boxed && Split()) {
        *(int*)(vp + 8) = 0; *(int*)(vp + 0xc) = 0; *(int*)(vp + 0x10) = w; *(int*)(vp + 0x14) = h;
        static int told = 0; if (told++ < 3) Log("Split screen: the picture fills this player's part (%dx%d, not boxed to 16:9)", w, h);
    } else if (boxed && *(int*)(vp + 0x10) < w && WideFill(w, *(int*)(vp + 0x14))) {      // as in Hook_Rect: only the width grows
        int bh = *(int*)(vp + 0x14); *(int*)(vp + 8) = 0; *(int*)(vp + 0x10) = w;
        static int lastW, lastH; if (w != lastW || bh != lastH) { lastW = w; lastH = bh; Log("Ultrawide: the picture fills the window's width (%dx%d, %.2f:1, not boxed to 16:9)", w, bh, (float)w / bh); }
        UpdateGameHooks();      // the view is wider than 16:9 now: the Hor+ field of view goes in (once)
    }
    return r;
}
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = (uint8_t*)g_exe + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
void InstallCutsceneWatch() {
    if (!g_exe) return;
    if (Matches(kCineOn, "40574883ec5048c7442420feffffff") && Matches(kCineOff, "48895c24084889742410574883ec208b") &&
        MH_CreateHook((uint8_t*)g_exe + kCineOn, (void*)Hook_CineOn, (void**)&o_CineOn) == MH_OK && MH_CreateHook((uint8_t*)g_exe + kCineOff, (void*)Hook_CineOff, (void**)&o_CineOff) == MH_OK &&
        MH_EnableHook((uint8_t*)g_exe + kCineOn) == MH_OK && MH_EnableHook((uint8_t*)g_exe + kCineOff) == MH_OK) Log("Cutscenes: watched (split screen shows them full screen)");
    else Log("Cutscenes: code not as expected (split screen keeps them in player 1's part)");
    if (Matches(kViewportFit, "48895c2410574883ec60488bd9488bfa") && MH_CreateHook((uint8_t*)g_exe + kViewportFit, (void*)Hook_Fit, (void**)&o_Fit) == MH_OK && MH_EnableHook((uint8_t*)g_exe + kViewportFit) == MH_OK)
        Log("Split screen: pictures fill each player's part");
    if (Matches(kViewportRect, "4584c974238b012bc2895110") && MH_CreateHook((uint8_t*)g_exe + kViewportRect, (void*)Hook_Rect, (void**)&o_Rect) == MH_OK && MH_EnableHook((uint8_t*)g_exe + kViewportRect) == MH_OK)
        Log("Split screen: resized pictures fill each player's part");
}

// ------------------------------------------------------------ every game tick
// Player 1: the join screen's START, and the cutscene cover. Another player's copy: connect the link to player 1's
// copy, then, once player 1 is playing in the world, the game's own join (the way a friend joins), again every
// 15 seconds until it worked.
bool LinkJoin(const char* host, uint16_t port, const char* secret); bool LinkHostInWorld();
static volatile bool s_guestInSession = false;
static volatile LONG s_autoContinued = 0;      // this player's own game was continued (own-save mode)
static volatile ULONGLONG s_lastPoll = 0;      // the title screen last asked for player 1's choice
static volatile LONG s_titleChoice = 0;        // another player's copy: player 1 chose 'c' (continue) or 'n' (new game)
void SplitTick(bool inSession) {
    if (!SplitGuest()) {
        if (InterlockedExchange(&s_startReq, 0) && s_join) { if (StartSeats()) { CloseJoin();
            // once every player's copy is connected, player 1's title screen goes on by itself (the others follow it)
            extern void MpAfterSplit(char, int); int sv; MpAfterSplit(SplitStartChoice(&sv) ? 'N' : 'C', s_players); } }
        if (s_players) {
            static ULONGLONG outSince = 0;          // a cutscene that never let go (the world was unloaded): not after 5 s out of the world
            if (InWorld()) outSince = 0; else if (!outSince) outSince = GetTickCount64(); else if (s_cine && GetTickCount64() - outSince > 5000) InterlockedExchange(&s_cine, 0);
            bool cover = s_cine != 0;
            if (cover != g_splitOnTop) { g_splitOnTop = cover; UseTile(cover ? ScreenOf() : s_tiles[1]); Log("Split screen: %s", cover ? "cutscene, full screen" : "back to player 1's part"); }
            if (SplitRunning() == 0) { static ULONGLONG gone = 0; if (!gone) gone = GetTickCount64(); else if (GetTickCount64() - gone > 5000) { gone = 0; Log("Split screen: the other players' games have all closed"); SplitStop(); } }
        }
        return;
    }
    if (!s_linkPort) return;
    s_guestInSession = inSession;
    static bool focused = false;
    if (g_seatKbm && !focused) { HWND w = GameWindow(); if (w && IsWindowVisible(w)) { focused = true; SetForegroundWindow(w); Log("Split screen: this player has the keyboard and mouse: window in front (%s)", GetForegroundWindow() == w ? "yes" : "Windows refused"); } }
    static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (now < next) return;
    int role = LinkRole();
    // Turned away (the host's story mission holds the game at 4 players): ask again every 15 seconds, and join the
    // host's game only once the link takes this player again (a split screen copy reaches the host's game directly).
    extern const char* LinkRefused(); extern bool LinkKickedRecently();
    if (role == 0) { next = now + (*LinkRefused() ? 15000 : 3000); LinkJoin("127.0.0.1", (uint16_t)s_linkPort, s_code); return; }
    if (role != 3 || inSession || !LinkHostInWorld() || LinkKickedRecently()) { next = now + 1000; return; }
    // own save: join from this player's own world once it is loaded. A player with no save of their own (the title
    // screen never continued one within 40 seconds) joins from the title screen instead, as without the setting.
    // A player the host sent back to the title screen (a story mission for 4) joins again from there.
    static ULONGLONG since = 0; if (!since) since = now;
    extern bool LinkWasKicked();
    bool own = cfg.splitOwnSave && !LinkWasKicked() && (s_autoContinued || now - s_lastPoll < 3000 || now - since < 40000);
    if (InWorld() != own) { next = now + 1000; return; }
    next = now + 15000; Log("Split screen: player 1 is playing; joining their game%s", cfg.splitOwnSave ? " from this player's own game" : ""); OnlineFind();
}

// The HUD (HUD.gfx, patched in menu_patch_data.h) is a 1920x1080 stage shown whole and centred, so on a window wider
// than 16:9 the window reaches past the stage on both sides. The HUD asks this to move its side elements out there:
// how far, in stage pixels (0 when the setting is off or the window is not wider than 16:9).
#ifdef SOR_DEV
int g_devHudW = 0, g_devHudH = 0;      // dev "hudsize w h": the HUD lays itself out as if the window had this size
#endif
const char* HudWide() {
    static char b[32]; static float last = -1; float w = 0, h = 0;
    RECT r; HWND hw = GameWindow(); if (hw && GetClientRect(hw, &r)) { w = (float)r.right; h = (float)r.bottom; }
#ifdef SOR_DEV
    if (g_devHudW > 0 && g_devHudH > 0) { w = (float)g_devHudW; h = (float)g_devHudH; }
#endif
    if ((w <= 0 || h <= 0) && g_exe) { int* vp = (int*)((uint8_t*)g_exe + 0x42aeea0); if (vp[0] > 0 && vp[1] > 0) { w = (float)vp[0]; h = (float)vp[1]; } }
    float d = 0; if (cfg.hudEdges && w > 0 && h > 0) { d = (1080.f * w / h - 1920.f) * 0.5f; if (d < 1) d = 0; }
    if (d != last) { last = d; Log("HUD: %s (window %.0fx%.0f)", d > 0 ? "side elements moved out to the screen's sides" : "the 16:9 layout", w, h); if (d > 0) Log("HUD: %.0f stage pixels each side", d); }
    snprintf(b, sizeof b, "%.1f", d); return b;
}

// The HUD asks this all the time (HUDManager.UpdateList): "1" once after a HUD setting or the window's shape changed,
// so it moves its elements and shows or hides the cracks again.
volatile LONG g_hudGen = 0;
const char* HudDirty() {
    static LONG seen = -1; static LONG lastW = 0, lastH = 0;
    RECT r = {}; HWND hw = GameWindow(); if (hw) GetClientRect(hw, &r);
#ifdef SOR_DEV
    if (g_devHudW > 0 && g_devHudH > 0) { r.right = g_devHudW; r.bottom = g_devHudH; }
#endif
    LONG g = g_hudGen; bool changed = g != seen || r.right != lastW || r.bottom != lastH;
    seen = g; lastW = r.right; lastH = r.bottom;
    return changed ? "1" : "0";
}

// Split screen with each player's own save (GuestsLoadOwnSave): the other players' copies wait on their title screen
// for player 1's choice (the title screen asks each frame, SOR_TITLE_POLL): Continue or Load Game on player 1's
// title screen (or player 1 already playing) and they continue their own game; New Game and they each make a new one,
// with their own character. Then they join player 1 from their own game.
// New Game: every player makes their character; the creator's last step waits until every player is done (the
// mod's ready board at the top: "PLAYER 1  READY    PLAYER 2  NOT READY"), then A goes on.
void LinkShare(int kind, const void* d, size_t n); bool LinkHostInWorld();
static volatile LONG s_newGame = 0;            // a new game for every player is being made (the ready board)
static volatile LONG s_ready = 0;              // bit p: player p finished their character
static volatile LONG s_total = 0;              // players in split screen
static int Me() { return SplitGuest() ? g_player : 1; }
const char* SplitTitlePoll() {
    static LONG done = 0;
    if (!SplitGuest() || !cfg.splitOwnSave || done) return "";
    s_lastPoll = GetTickCount64();
    LONG c = s_titleChoice;
    if (!c && LinkHostInWorld()) c = 'c';
    if (!c) return "";
    InterlockedExchange(&done, 1); InterlockedExchange(&s_autoContinued, 1);
    Log("Split screen: player 1 chose %s: %s", c == 'n' ? "New Game" : "Continue", c == 'n' ? "this player makes a new game with their own character" : "continuing this player's own game (their own hero, weapons and gear)");
    return c == 'n' ? "n" : "c";
}
void SplitTitleChose(char c) {
    if (SplitGuest() || s_players < 2) return;
    InterlockedExchange(&s_newGame, c == 'n'); InterlockedExchange(&s_ready, 0); InterlockedExchange(&s_total, s_players);
    char b[2] = { c, (char)s_players }; LinkShare(2, b, 2);
    Log("Split screen: player 1 chose %s; told the other players", c == 'n' ? "New Game (every player makes their character)" : "Continue / Load Game");
}
void SplitShared(int kind, const char* d, size_t n) {
    if (kind == 2 && n >= 2 && SplitGuest()) {
        InterlockedExchange(&s_total, (uint8_t)d[1]); InterlockedExchange(&s_newGame, d[0] == 'n'); InterlockedExchange(&s_ready, 0);
        InterlockedExchange(&s_titleChoice, d[0]);
    } else if (kind == 3 && n >= 1) {
        int p = (uint8_t)d[0]; if (p >= 1 && p <= 8) { InterlockedOr(&s_ready, 1 << p); Log("Split screen: player %d has made their character", p); }
    }
}
static bool AllReady() { int t = s_total; if (t < 2) return true; for (int p = 1; p <= t; p++) if (!(s_ready & (1 << p))) return false; return true; }
const char* SplitCreatorDone() {
    if (!s_newGame) return "1";
    int me = Me();
    if (!(s_ready & (1 << me))) { InterlockedOr(&s_ready, 1 << me); char b = (char)me; LinkShare(3, &b, 1); Log("Split screen: this player (%d) has made their character", me); }
    if (!AllReady()) return "0";
    Log("Split screen: every player has made their character: starting");
    InterlockedExchange(&s_newGame, 0); return "1";
}
// The ready board (the overlay draws it at the top while a new game's characters are being made).
bool SplitReadyBoard(int* total, int* readyMask, int* me) {
    if (!s_newGame || s_total < 2) return false;
    *total = s_total; *readyMask = s_ready; *me = Me(); return true;
}

// What another player's copy shows until it is in player 1's game (the overlay draws it at the bottom of its part).
const char* SplitGuestStatus() {
    static char t[128];
    if (!SplitGuest() || !s_linkPort || s_guestInSession) return nullptr;
    bool own = cfg.splitOwnSave && s_autoContinued, world = InWorld();
    if (!own && world) return nullptr;
    int role = LinkRole();
    if (role != 3) snprintf(t, sizeof t, "Player %d: connecting to player 1's game...", g_player);
    else if (cfg.splitOwnSave && !s_autoContinued && !world) snprintf(t, sizeof t, "Player %d: waiting for player 1 to choose Continue or New Game on the title screen.", g_player);
    else if (own && !world && s_titleChoice == 'n') snprintf(t, sizeof t, "Player %d: your new game: choose an empty slot, then make your character. You then join player 1 by yourself.", g_player);
    else if (own && !world) snprintf(t, sizeof t, "Player %d: loading your own game (your hero, weapons and gear). You then join player 1 by yourself.", g_player);
    else if (!LinkHostInWorld()) snprintf(t, sizeof t, "Player %d: waiting for player 1 to start playing. You join by yourself.", g_player);
    else snprintf(t, sizeof t, "Player %d: joining player 1's game...", g_player);
    return t;
}

// ------------------------------------------------------------ set-up
// The game claims each controller slot with a system-wide mutex ("Global\{987F1146-...}Pad<n>", 0x195eac0) so that a
// second copy of the game cannot read a controller the first one uses: with it, the other players' copies never heard
// their controllers. Each other player's copy gets slots of its own name (it only ever sees its own controller).
typedef HANDLE (WINAPI *CreateMutexW_t)(LPSECURITY_ATTRIBUTES, BOOL, LPCWSTR); static CreateMutexW_t o_CreateMutexW;
static HANDLE WINAPI Hook_CreateMutexW(LPSECURITY_ATTRIBUTES sa, BOOL own, LPCWSTR name) {
    if (name && wcsstr(name, L"{987F1146-E960-11E0-81E8-FB744824019B}Pad")) {
        wchar_t mine[200]; _snwprintf(mine, 199, L"%s-SorPlayer%d", name, g_player); mine[199] = 0;
        static int told = 0; if (!told++) Log("Split screen: this player's controller is this copy's own (not taken by player 1's copy)");
        return o_CreateMutexW(sa, own, mine);
    }
    return o_CreateMutexW(sa, own, name);
}
#ifdef SOR_DEV
// Developer: with SunsetOverdriveReborn_testsaves.txt next to the game saying 1, every copy keeps its saves in
// SunsetOverdriveReborn\TestSaves\Copy <n> (n: the copy's instance), first a copy of the player's own saves: tests that
// play with "your own saves" never touch the real ones.
static bool s_testSaves = false;
bool TestSavesOn() { return s_testSaves; }
static bool TestSavesWanted() {
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\SunsetOverdriveReborn_testsaves.txt", ModDir());
    FILE* f = fopen(p, "rb"); if (!f) return false; int c = fgetc(f); fclose(f); return c == '1';
}
#else
bool TestSavesOn() { return false; }
#endif
void InstallSplit() {
#ifdef SOR_DEV
    if (!SplitGuest() && TestSavesWanted()) {
        wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
        _snwprintf(s_appData, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\TestSaves\\Copy %d", mod, g_instance);
        wchar_t mine[MAX_PATH]; _snwprintf(mine, MAX_PATH, L"%ls\\Sunset\\Saves", s_appData);
        if (GetFileAttributesW(mine) == INVALID_FILE_ATTRIBUTES) {
            wchar_t la[MAX_PATH], theirs[MAX_PATH]; GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH); _snwprintf(theirs, MAX_PATH, L"%ls\\Sunset\\Saves", la);
            MakeDirsW(mine); int n = CopySaves(theirs, mine); Log("dev: test saves: copy %d starts with a copy of the player's saves (%d file(s))", g_instance, n);
        }
        s_testSaves = true; Log("dev: test saves: this copy's saves are in %ls", mine);
        HookExport("shell32.dll", "SHGetFolderPathW", (void*)Hook_SHGFP, (void**)&o_SHGFP);
        return;
    }
#endif
    if (!SplitGuest()) return;
    PrepareSaves();
    MuteProcess(true);
    HookExport("shell32.dll", "SHGetFolderPathW", (void*)Hook_SHGFP, (void**)&o_SHGFP);
    HookExport("kernel32.dll", "CreateMutexW", (void*)Hook_CreateMutexW, (void**)&o_CreateMutexW);
}
