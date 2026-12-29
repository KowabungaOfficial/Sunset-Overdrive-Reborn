// The player's character in multiplayer (2.13): every player, host and guests alike, plays their own character in every
// kind of online game, and keeps what it earns.
//
// Multiplayer: Your Character (cfg.mpCharacter):
//   0 your story character (the default): the player's own saves, the same hero as in single player. Joining a friend's
//     game, the title screen continues the player's newest save first, then the game joins the host's game from that
//     world, so the hero comes along with everything it has. What it earns there (and in a Chaos Squad match) is saved
//     in the player's own saves (saves.cpp), so it carries over to single player and back. The host's world and story
//     stay the host's.
//   1 a multiplayer character: one character for every host and every kind of online game, kept apart from the story:
//     SunsetOverdriveReborn\MultiplayerCharacter. Joining or hosting, its folder is put in place of the player's own
//     saves (saves.cpp: the save list, the loads, the saves and the deletes all go there); single player (Back to Single
//     Player, the title screen with no online game) puts it away and the game sees the player's own saves again. A
//     multiplayer character with no save yet starts as a copy of the player's newest story save (GuestOwnCharacter=1:
//     their look, weapons, amps and the rest) or as a new character (the game restarts and the player makes one in the
//     game's character creator, see below).
// A player with no story save yet plays the multiplayer character.
// While a character is in play the mod also saves it every 5 minutes, when the connection to the host ends (the host
// quit or switched to another kind of game), when the host sends the player back to the title screen, and when the
// player leaves with Back to Single Player.
#include "common.h"
#include "MinHook.h"

int LinkRole(); bool LinkHostInWorld(); bool InWorld(); bool SplitGuest(); void OnlineFind();
void LinkHostIdentity(char* id, size_t idn, char* name, size_t nn);
void SavesSetProfile(const wchar_t* dir); bool SavesProfileOn(); int SavesProfileCount(); bool SavesCopyOwnNewest(); int SavesOwnCount();
bool SavesGuest(); bool ChaosMatch(); bool TestSavesOn();
void TitleCommand(char c); const char* PlayerDisplayName(); void OverlayNotify(const char* text);

static volatile LONG s_phase = 0;        // 0 none, 1 loading the character, 2 joining the host from it, 3 in the host's game,
                                         // 4 making a new character (after the restart), 5 joining the host from it
static ULONGLONG s_since = 0, s_lastFind = 0; static int s_finds = 0;
static volatile LONG s_cmd = 0; static ULONGLONG s_cmdAt = 0;   // the title screen's command (continue or a new game), a moment after the folder is in use
static char s_hostName[48];
static ULONGLONG s_lastSave = 0;         // the last time the mod asked the game to save the character
// The game is leaving the host's game (the mod's own leave: kicked, Back to Single Player, the host gone). The character
// was saved just before (the leave comes 1.5 to 2 s after that save) and the game saves it again as it leaves, so the
// mod asks for no save of its own from then on until the title screen (none in the middle of the leave).
static volatile LONG s_leaving = 0;
// The player's character is in a multiplayer game: the multiplayer character's folder is in use, or the story character
// is in a friend's game or a Chaos Squad match (what it earns is saved in the player's own saves then).
bool GuestCharacterInPlay() { return SavesProfileOn() || SavesGuest() || ChaosMatch(); }
void GuestLeaving() { if (GuestCharacterInPlay()) InterlockedExchange(&s_leaving, 1); }
static bool s_devSticky = false;         // developer: a character in use without a host (dev "guest use")
static volatile LONG s_mpHost = 0;       // the multiplayer character was put in place for hosting (kept while the game is hosted)
int GuestPhase() { return s_phase; }
// On the way into the host's game: the host let this player in; the character is loading, or the game joins from it.
bool GuestJoining() { LONG p = s_phase; return p == 1 || p == 2; }
volatile LONG g_worldNotLoading = 0;     // fixes.cpp: the host's city did not load here (the mod joins again; the tries that failed)
bool GuestKeepsCharacter();   // below

// The game's own "save now", as its records and missions ask for it (0x2c503d, 0x330f86): 0x286400(save system
// 0x39ce520, no object, true) asks the save manager for a save of the game as it is, once the world is ready. While a
// multiplayer character is in use the save goes to its folder, else to the player's own saves (saves.cpp).
static const uint32_t kSaveNow = 0x286400, kSaveSystem = 0x39ce520;
static bool SaveNowOk() {
    static int ok = -1;
    if (ok < 0) { static const uint8_t want[] = { 0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x41,0x0f,0xb6,0xf8,0x48,0x8b,0xda };
        ok = GameBuildKnown() && !memcmp((uint8_t*)g_exe + kSaveNow, want, sizeof want); if (!ok) Log("Guest character: the game's save code is not as expected (the mod does not ask for saves)"); }
    return ok == 1;
}
static char s_saveWhy[80];
static void SaveJob(void*) {
    if (!InWorld() || !GuestCharacterInPlay()) return;
    ((void (*)(void*, void*, bool))((uint8_t*)g_exe + kSaveNow))((uint8_t*)g_exe + kSaveSystem, nullptr, true);
    Log("Your character: saved (%s)", s_saveWhy);
}
#ifdef SOR_DEV
// Developer: "savenow [n]": the game saves now, n times one right after another (the saves asked at the same moment).
static void DevSaveJob(void* p) {
    int n = (int)(intptr_t)p; if (!InWorld()) { Log("dev: savenow: not in a world"); return; }
    for (int i = 0; i < n; i++) ((void (*)(void*, void*, bool))((uint8_t*)g_exe + kSaveNow))((uint8_t*)g_exe + kSaveSystem, nullptr, true);
    Log("dev: savenow: %d save(s) asked for", n);
}
void DevSaveNow(int n) { if (SaveNowOk()) RunOnGameThread(DevSaveJob, (void*)(intptr_t)(n < 1 ? 1 : n > 8 ? 8 : n)); }
#endif
// Saves the player's character now (why: for the log). Only while it is in a multiplayer game and in a world.
void GuestSaveNow(const char* why) {
    if (!GuestCharacterInPlay() || !InWorld() || s_leaving || !SaveNowOk()) return;
    snprintf(s_saveWhy, sizeof s_saveWhy, "%s", why ? why : ""); s_lastSave = GetTickCount64();
    RunOnGameThread(SaveJob, nullptr);
}
static void Clean(const char* in, wchar_t* out, size_t n, const wchar_t* dflt) {     // a name as a folder name
    wchar_t w[64]; MultiByteToWideChar(CP_UTF8, 0, in ? in : "", -1, w, 64); w[63] = 0;
    size_t k = 0;
    for (const wchar_t* c = w; *c && k + 1 < n; c++) {
        wchar_t ch = *c;
        if (ch < 32 || wcschr(L"<>:\"/\\|?*", ch)) ch = L'_';
        if (ch == L' ' && (k == 0 || out[k - 1] == L' ')) continue;
        out[k++] = ch;
    }
    while (k && (out[k - 1] == L' ' || out[k - 1] == L'.')) k--;
    out[k] = 0;
    if (!k) _snwprintf(out, n, L"%ls", dflt);
}
// The multiplayer character's folder (with the dev test saves: one for each copy of the game, next to its test saves).
static void MpDir(wchar_t* out) {
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    if (TestSavesOn()) _snwprintf(out, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\TestSaves\\MultiplayerCharacter %d\\", mod, g_instance);
    else _snwprintf(out, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\MultiplayerCharacter\\", mod);
    out[MAX_PATH - 1] = 0;
}
// One copy of the game at a time plays the multiplayer character (a named mutex while its folder is in use).
static HANDLE s_mpLock = nullptr;
static bool LockMp(const wchar_t* dir) {
    if (s_mpLock) return true;
    uint32_t h = 2166136261u; for (const wchar_t* c = dir; *c; c++) { h ^= (uint32_t)towlower(*c); h *= 16777619u; }
    wchar_t nm[96]; _snwprintf(nm, 96, L"Local\\SunsetOverdriveReborn_MpCharacter_%08x", h);
    HANDLE m = CreateMutexW(nullptr, FALSE, nm);
    if (m && GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(m); m = nullptr; }
    if (!m) { Log("Your character: the multiplayer character is in use by another copy of the game: this copy plays your story character"); return false; }
    s_mpLock = m; return true;
}
static void UseMp(const wchar_t* dir) { SavesSetProfile(dir); }
static void PutAway() { SavesSetProfile(nullptr); InterlockedExchange(&s_mpHost, 0); if (s_mpLock) { CloseHandle(s_mpLock); s_mpLock = nullptr; } }
void GuestPutAway() { PutAway(); }
#ifdef SOR_DEV
// Developer: the 2.13 test characters, one for each host (GuestSaves\<host's name> (<host's id>)\<player's name>).
static bool CharacterDir(const char* hostId, const char* hostName, wchar_t* out) {
    if (!hostId || strlen(hostId) != 16) return false;
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    wchar_t root[MAX_PATH]; _snwprintf(root, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\GuestSaves\\", mod);
    wchar_t id[20]; MultiByteToWideChar(CP_UTF8, 0, hostId, -1, id, 20);
    wchar_t host[MAX_PATH] = L"";
    {   wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*(%ls)", root, id);
        WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d);
        if (h != INVALID_HANDLE_VALUE) { do if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { wcsncpy(host, d.cFileName, MAX_PATH - 1); break; } while (FindNextFileW(h, &d)); FindClose(h); }
    }
    if (!*host) { wchar_t hn[48]; Clean(hostName, hn, 48, L"Host"); _snwprintf(host, MAX_PATH, L"%ls (%ls)", hn, id); }
    wchar_t me[48]; Clean(PlayerDisplayName(), me, 48, L"Player");
    _snwprintf(out, MAX_PATH, L"%ls%ls\\%ls\\", root, host, me); out[MAX_PATH - 1] = 0;
    return true;
}
#endif
// A new multiplayer character: the game's character creator only comes in a new game that knows no save of the player's
// (the game keeps the save it played last from its start, and a new game takes the character from it, with no creator).
// So the game restarts with the character's (empty) folder in use from its first moment (-sor_guestjoin, the folder and
// what comes next in GuestJoin.txt): the player makes their hero in the game's own first new game, and once that world
// is in, the game joins the host again from it (or hosts the kind of game the player chose: "#host <kind>").
bool g_guestJoinStart = false;
static char s_joinText[512];
static void JoinFile(wchar_t* out) { wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH); _snwprintf(out, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\GuestJoin.txt", mod); }
static bool RestartForNewCharacter(const wchar_t* dir, const char* hostId, const char* hostName, int hostType = -1, bool noJoin = false) {
    extern bool OnlineLastJoinText(char*, size_t); char join[512] = "";
    if (hostType >= 0) snprintf(join, sizeof join, "#host %d", hostType);
    else if (!noJoin && !OnlineLastJoinText(join, sizeof join)) return false;
    wchar_t f[MAX_PATH]; JoinFile(f); FILE* o = _wfopen(f, L"wb"); if (!o) return false;
    char d8[MAX_PATH * 3]; WideCharToMultiByte(CP_UTF8, 0, dir, -1, d8, sizeof d8, nullptr, nullptr);
    fprintf(o, "%s\n%s\n%s\n%s\n", d8, hostId ? hostId : "", hostName ? hostName : "", join); fclose(o);
    Log("Your character: a new multiplayer character: the game restarts to make it, then %s", hostType >= 0 ? "hosts" : "joins again");
    OverlayNotify(hostType >= 0 ? "Making your separate online character: the game restarts, then hosts your game" : "Making your separate online character: the game restarts, then joins your friend's game");
    extern void RestartGameWith(const wchar_t*); RestartGameWith(L" -sor_guestjoin");
    return true;
}
// At the start (saves.cpp, before the game lists its saves): after a restart for a new character, its folder is in use
// from the first moment.
void GuestStartup() {
    if (!g_guestJoinStart) return;
    wchar_t f[MAX_PATH]; JoinFile(f); FILE* i = _wfopen(f, L"rb"); if (!i) { Log("Your character: no new character to make (GuestJoin.txt is gone)"); return; }
    char d8[MAX_PATH * 3] = "", id[40] = "", name[64] = "";
    auto line = [&](char* b, size_t n) { if (!fgets(b, (int)n, i)) { *b = 0; return; } size_t l = strlen(b); while (l && (b[l - 1] == '\n' || b[l - 1] == '\r')) b[--l] = 0; };
    line(d8, sizeof d8); line(id, sizeof id); line(name, sizeof name); line(s_joinText, sizeof s_joinText); fclose(i); DeleteFileW(f);
    wchar_t dir[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, d8, -1, dir, MAX_PATH);
    if (!*dir) return;
    snprintf(s_hostName, sizeof s_hostName, "%s", *name ? name : "the host");
    LockMp(dir); UseMp(dir);
    s_since = GetTickCount64(); InterlockedExchange(&s_phase, 4);
    Log("Your character: making a new multiplayer character (%s)", !strncmp(s_joinText, "#host", 5) ? "then hosting" : s_hostName);
}
// The multiplayer character's folder in place of the player's own saves. 1: it has a save (or now starts as a copy of
// the player's own); 0: none yet (the caller makes a new one); -1: it can't be used (another copy plays it).
static int PutMpInPlace() {
    wchar_t dir[MAX_PATH]; MpDir(dir);
    if (!LockMp(dir)) return -1;
    UseMp(dir);
    if (SavesProfileCount() > 0) return 1;
    if (cfg.guestOwnChar && SavesCopyOwnNewest()) { Log("Your character: your multiplayer character starts as a copy of your newest story save"); return 1; }
    return 0;
}
// Which character this player brings: the multiplayer character when chosen, or when the player has no story save yet.
static bool WantsMp() { return cfg.mpCharacter == 1 || SavesOwnCount() == 0; }
static void Start(const char* hostId, const char* hostName) {
    snprintf(s_hostName, sizeof s_hostName, "%s", hostName && *hostName ? hostName : "the host");
    int n = 1; const char* how = "your story character (your own saves)";
    if (WantsMp()) {
        int r = PutMpInPlace();
        if (r == 0) { wchar_t dir[MAX_PATH]; MpDir(dir); if (!s_devSticky && RestartForNewCharacter(dir, hostId, hostName)) return; n = 0; how = "a new multiplayer character: make your hero"; }
        else if (r == 1) how = "your multiplayer character";
        else if (!SavesOwnCount()) { n = 0; how = "no character to bring: make your hero"; }
    }
    Log("Your character: %s's game (%s): %s", s_hostName, hostId, how);
    char note[160]; snprintf(note, sizeof note, n ? "Loading your character for %s's game" : "Make your character for %s's game", s_hostName); OverlayNotify(note);
    s_since = GetTickCount64(); s_lastFind = 0; s_finds = 0;
    s_cmdAt = s_since + 500; InterlockedExchange(&s_cmd, n ? 'C' : 'N');
    InterlockedExchange(&s_phase, 1);
}
// Hosting from the title screen (online.cpp, before the player continues or loads): the multiplayer character's folder
// is put in place when it is the one chosen. False: don't host now (the game restarts to make a new character).
bool GuestForHosting() {
    if (!WantsMp() || InWorld() || SplitGuest()) return true;
    int r = PutMpInPlace();
    if (r < 0) return true;
    InterlockedExchange(&s_mpHost, 1);
    if (r == 0) { wchar_t dir[MAX_PATH]; MpDir(dir); if (RestartForNewCharacter(dir, "", "", cfg.gameType)) return false; }
    Log("Your character: hosting with your multiplayer character");
    return true;
}
// CONTINUE on the title screen (0x2ba370) loads the save the game remembers playing last: its id (0x42acb9c), from
// the title's list (0x2ba6f0: the newest save in the game's list of saves, a map at 0x42acba8 keyed by id) or from the
// last save written. After a guest character is put away, that id is the character's last save, and once the game has
// listed the player's own folder again the id is in no list: the save code (0x1881ce0) found nothing to read, and
// CONTINUE started a new story from Horror Night in the player's own folder. So when the remembered id is not in the
// list, CONTINUE goes on from the newest save in it, as the title screen would have picked after the listing.
static const uint32_t kContinue = 0x2ba370, kLastPlayed = 0x42acb9c, kSaveMap = 0x42acba8;
typedef void (*Continue_t)(void*); static Continue_t o_Continue;
static bool Mapped(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi; if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (const uint8_t*)p + n <= (const uint8_t*)mi.BaseAddress + mi.RegionSize;
}
static void Hook_Continue(void* title) {
    uint8_t* B = (uint8_t*)g_exe; uint8_t* head = *(uint8_t**)(B + kSaveMap);
    uint32_t want = *(uint32_t*)(B + kLastPlayed);
    // the map (MSVC std::map): a node is left +0, parent +8, right +0x10, "nil" +0x19, the id +0x20, its time +0x28,
    // its file name (std::wstring) +0x58; the head's parent is the root
    uint8_t* stack[64]; int sp = 0, n = 0; bool found = false; uint8_t* best = nullptr; int64_t bestT = 0;
    uint8_t* root = head && Mapped(head, 0x20) ? *(uint8_t**)(head + 8) : nullptr;
    if (root && Mapped(root, 0x78) && !root[0x19]) stack[sp++] = root;
    while (sp && n < 2000) {
        uint8_t* x = stack[--sp]; n++;
        uint32_t id = *(uint32_t*)(x + 0x20); int64_t t = *(int64_t*)(x + 0x28);
        if (id == want) found = true;
        if (!best || t > bestT) { best = x; bestT = t; }
        for (int k = 0; k < 2; k++) { uint8_t* c = *(uint8_t**)(x + (k ? 0x10 : 0)); if (c && sp < 64 && Mapped(c, 0x78) && !c[0x19]) stack[sp++] = c; }
    }
#ifdef SOR_DEV
    { const wchar_t* bn = L"?"; if (best) { const uint8_t* s = best + 0x58; bn = *(uint64_t*)(s + 0x18) >= 8 ? *(const wchar_t* const*)s : (const wchar_t*)s; }
      Log("dev: CONTINUE: remembered %u (%s in the list of %d), newest %u %ls", want, found ? "found" : "not", n, best ? *(uint32_t*)(best + 0x20) : 0, Mapped(bn, 2) ? bn : L"?"); }
#endif
    if (!found && best) {
        uint32_t id = *(uint32_t*)(best + 0x20);
        const uint8_t* s = best + 0x58; const wchar_t* name = *(uint64_t*)(s + 0x18) >= 8 ? *(const wchar_t* const*)s : (const wchar_t*)s;
        wchar_t nm[64] = L"?"; if (Mapped(name, 2)) { wcsncpy(nm, name, 63); nm[63] = 0; }
        Log("Saves: CONTINUE: the save the game remembered (%u) is not in its list of saves: it continues the newest one there (%ls)", want, nm);
        *(uint32_t*)(B + kLastPlayed) = id;
    }
    o_Continue(title);
}
void InstallContinueFix() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    uint8_t* p = (uint8_t*)g_exe + kContinue;
    static const uint8_t want[] = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x50, 0x48, 0xc7, 0x44, 0x24, 0x20, 0xfe, 0xff, 0xff, 0xff };
    if (memcmp(p, want, sizeof want) || MH_CreateHook(p, (void*)Hook_Continue, (void**)&o_Continue) != MH_OK || MH_EnableHook(p) != MH_OK)
        Log("Saves: the game's CONTINUE code is not as expected: left alone");
}
#ifdef SOR_DEV
static bool s_devPlain = false;              // developer: join the way 2.12 did (from the title screen, no guest character)
#endif
// The link to the host is up and the game is at the title screen: load this player's character first.
// False: not for this copy (a split screen player's copy keeps its own saves; a game already in a world joins from it).
bool GuestBegin() {
    if (SplitGuest() || InWorld()) return false;
#ifdef SOR_DEV
    if (s_devPlain) { Log("dev: guest characters off: a plain join"); return false; }
#endif
    char id[24], name[48]; LinkHostIdentity(id, sizeof id, name, sizeof name);
    if (strlen(id) != 16) snprintf(id, sizeof id, "?");
    Start(id, name);
    return s_phase == 1;
}
// Reconnecting (2.13): the connection to the host's game was lost while playing in it (not sent back, not leaving, and
// the host did not end their game: link.cpp tells). The game goes back to the title screen by itself (link.cpp
// HostGone); once the session's save is written there (saves.cpp), the mod joins the same game again the usual way
// (the character loads, then the join), up to 4 times, 10 seconds apart; then the player's own game goes on (CONTINUE).
// A matchmade Chaos Squad match has its own way back (mm.cpp: the players find each other again).
static bool MigrationStart(const char* oldHost, bool hostLeft);
static volatile LONG s_re = 0; static int s_reTries = 0; static ULONGLONG s_reAt = 0, s_homeAt = 0; static char s_reJoin[512], s_reHost[48], s_reWhy[64];
bool GuestReconnecting() { return s_re != 0; }
static void ReconnectTick(ULONGLONG now) {
    extern bool TitleScreenShown(); extern bool SavesSessionOn(); extern bool OnlineJoinFromText(const char*);
    if (LinkRole() == 3) { if (s_reTries) { Log("Your character: back in %s's game", s_reHost); OverlayNotify("Reconnected"); } InterlockedExchange(&s_re, 0); return; }
    if (LinkRole() != 0 || InWorld() || !TitleScreenShown() || SavesSessionOn() || now - s_reAt < (s_reTries ? 10000u : 3000u)) return;
    if (s_reTries >= 4 && MigrationStart(s_reHost, false)) { InterlockedExchange(&s_re, 0); return; }     // the host's game is gone: it goes on with a new host
    if (s_reTries >= 4) {      // the host's game is gone: back to the player's own game (all they earned is in its save)
        Log("Your character: could not reconnect to %s's game: your own game goes on", s_reHost); char t[120]; snprintf(t, sizeof t, "Could not reconnect to %s's game: back to your own game", s_reHost); OverlayNotify(t);
        InterlockedExchange(&s_re, 0);      // (from here on it is told, not tried)
        char w[420]; if (InterlockedExchange(&g_worldNotLoading, 0)) snprintf(w, sizeof w, "%.40s's city did not load on your PC, also after %d more tries. That is a problem of the mod: please send SunsetOverdriveReborn.log from both PCs (game folder, next to Sunset.exe). It can help if they go somewhere else in the city first.", s_reHost, s_reTries);
        else snprintf(w, sizeof w, "The connection to %.40s's game was lost and did not come back (%s). Ask them whether they are still hosting, then join again.", s_reHost, *s_reWhy ? s_reWhy : "no answer");
        extern void JoinFailed(const char*); JoinFailed(w);
        InterlockedExchange(&s_re, 0); s_cmdAt = now + 1500; InterlockedExchange(&s_cmd, 'C'); return; }
    s_reTries++; s_reAt = now;
    Log("Your character: reconnecting to %s's game (try %d of 4)", s_reHost, s_reTries);
    char t[120]; snprintf(t, sizeof t, "Reconnecting to %s's game...", s_reHost); OverlayNotify(t);
    if (!OnlineJoinFromText(s_reJoin)) Log("Your character: the join did not start");
}
// Host migration (2.13): when the host's game ends (the host quit or went back to single player, or the connection to it
// is lost for good: 4 reconnect tries), no one is sent home. The world was the host's and is gone with them (the game
// cannot carry it on), so the game goes on as a new one: the player still in it with the lowest link address (every
// player's game picks the same one, link.cpp) hosts the same kind of game (story co-op, free roam, Chaos Squad) with
// their own character, with the same invite code and the same public or private setting, and the others join it by
// that code (or find it on the world list by its group), up to a minute. Each player keeps what their character earned.
// A matchmade Chaos Squad match has its own way (mm.cpp: the group finds each other again).
static volatile LONG s_mig = 0;          // 1: this player hosts the game next, 2: joins the next host's game
static ULONGLONG s_migAt = 0, s_migSince = 0; static int s_migTries = 0, s_migType = 0; static bool s_migPub = false;
static char s_migName[48], s_migCode[12], s_migGroup[20], s_migOld[48], s_migOldId[24]; static bool s_migBack = false;
static bool MigrationStart(const char* oldHost, bool hostLeft) {
    extern bool LinkNextHost(bool*, char*, size_t); extern bool LinkLastGame(char*, size_t, char*, size_t, bool*, int*);
    if (!LinkLastGame(s_migCode, sizeof s_migCode, s_migGroup, sizeof s_migGroup, &s_migPub, &s_migType)) { Log("Multiplayer: the game's invite code is not known: your own game goes on"); return false; }
    bool me = false, others = LinkNextHost(&me, s_migName, sizeof s_migName);
    if (!others && !hostLeft) { Log("Multiplayer: no one else was in %s's game: your own game goes on", oldHost); return false; }
    snprintf(s_migOld, sizeof s_migOld, "%s", oldHost); s_migTries = 0; s_migAt = 0; s_migSince = GetTickCount64();
    const char* kind = s_migType == 2 ? "Chaos Squad" : s_migType == 1 ? "free roam" : "story co-op";
    // a host who said they host again right away (another kind of game from the multiplayer screen: online.cpp keeps
    // the invite code for that, link.cpp tells the guests): for 20 seconds everyone looks for that game first
    extern bool LinkHostComingBack(); bool back = hostLeft && LinkHostComingBack(); s_migBack = back;
    if (!others && !back) return false;      // the host left for good and no one else was in the game: back to the player's own game
    if (!others) { InterlockedExchange(&s_mig, 5); Log("Multiplayer: %s's game ended: %s hosts again in a moment", oldHost, oldHost); return true; }
    InterlockedExchange(&s_mig, me ? (back ? 4 : 1) : 2);
    if (back) { Log("Multiplayer: %s's game ended: %s hosts another kind of game: joining it%s", oldHost, oldHost, me ? " (if it is not there in 20 seconds, this player hosts the game on)" : "");
                char t[160]; snprintf(t, sizeof t, "%s is starting another game: joining it...", oldHost); OverlayNotify(t); }
    else if (me) { Log("Multiplayer: %s's game ended: this player hosts the game next (%s, invite code %s)", oldHost, kind, s_migCode);
              char t[160]; snprintf(t, sizeof t, "%s left: you are the host now. The others are joining you", oldHost); OverlayNotify(t); }
    else { Log("Multiplayer: %s's game ended: %s hosts the game next (%s): joining it", oldHost, s_migName, kind);
           char t[160]; snprintf(t, sizeof t, "%s left: %s is the host now. Joining their game...", oldHost, s_migName); OverlayNotify(t); }
    return true;
}
bool GuestMigrating() { return s_mig != 0; }
static void MigrationJoinTry(const char* whose) {
    extern int OnlineList(WorldListItem*, int); extern bool OnlineJoinListed(const WorldListItem&); extern void OnlineRefreshList(); extern bool OnlineJoin(const char*);
    s_migTries++; s_migAt = GetTickCount64();
    static WorldListItem g[48]; int n = OnlineList(g, 48);      // public: the game is on the world list with its group (the old host's entry left out)
    for (int i = 0; i < n; i++) if (*s_migGroup && !strcmp(g[i].group, s_migGroup) && strcmp(g[i].hostId, cfg.playerId) && (s_mig == 4 || s_mig == 5 || s_migBack || strcmp(g[i].hostId, s_migOldId)) && (!g[i].lan || g[i].age < 6000)) {
        Log("Multiplayer: joining %s from the world list (try %d)", g[i].name, s_migTries); if (OnlineJoinListed(g[i])) return; }
    if (s_migTries % 3 == 1) OnlineRefreshList();
    Log("Multiplayer: joining %s with the invite code (try %d)", whose, s_migTries);      // private, or not on the list yet
    if (!OnlineJoin(s_migCode)) Log("Multiplayer: the join did not start");
}
static void MigrationTick(ULONGLONG now) {
    extern bool TitleScreenShown(); extern bool SavesSessionOn(); extern bool OnlineJoinBusy();
    if (LinkRole() == 3) { char id[24], name[48]; LinkHostIdentity(id, sizeof id, name, sizeof name); Log("Multiplayer: in the game again (%s's)", *name ? name : "the host"); InterlockedExchange(&s_mig, 0); return; }
    if (LinkRole() == 1) { InterlockedExchange(&s_mig, 0); return; }          // hosting: done
    if (now - s_migSince > 180000) { Log("Multiplayer: the game did not come together again"); InterlockedExchange(&s_mig, 0); return; }
    if (InWorld() || !TitleScreenShown() || SavesSessionOn() || OnlineJoinBusy()) return;
    if (s_mig == 4 || s_mig == 5) {     // the old host may be hosting again
        if (now - s_migSince < 20000) { if (now - s_migAt >= 6000u) MigrationJoinTry(s_migOld); return; }
        if (s_mig == 5) { Log("Multiplayer: %s did not host again: your own game goes on", s_migOld); char t[120]; snprintf(t, sizeof t, "%s's game is over: back to your own game", s_migOld); OverlayNotify(t);
                          InterlockedExchange(&s_mig, 0); s_cmdAt = now + 1500; InterlockedExchange(&s_cmd, 'C'); return; }
        InterlockedExchange(&s_mig, 1);
    }
    if (s_mig == 1) {
        extern void OnlineHostNext(const char*, const char*, bool); extern void MpHostForMigration(int);
        OnlineHostNext(s_migCode, s_migGroup, s_migPub); MpHostForMigration(s_migType);
        Log("Multiplayer: hosting the game %s left", s_migOld); InterlockedExchange(&s_mig, 3); s_migAt = now; return;
    }
    if (s_mig == 3) { if (now - s_migAt > 60000) InterlockedExchange(&s_mig, 0); return; }
    if (now - s_migAt < (s_migTries ? 6000u : 4000u)) return;
    if (s_migTries >= 12) {        // about a minute: the player's own game goes on
        Log("Multiplayer: %s's game was not found: your own game goes on", s_migName); char t[120]; snprintf(t, sizeof t, "%s's game was not found: back to your own game", s_migName); OverlayNotify(t);
        InterlockedExchange(&s_mig, 0); s_cmdAt = now + 1500; InterlockedExchange(&s_cmd, 'C'); return; }
    MigrationJoinTry(s_migBack ? s_migOld : s_migName);
}
// Each game tick (online.cpp). inSession: in the host's game as a guest.
bool MpHostPending();
void GuestTick(bool inSession) {
    { extern void MpTick(); MpTick(); }
    if (g_worldNotLoading && inSession && InWorld() && LinkRole() == 3) { static ULONGLONG in = 0; static ULONGLONG last = 0; ULONGLONG t = GetTickCount64(); if (t - last > 2000) in = t; last = t; if (t - in > 5000) InterlockedExchange(&g_worldNotLoading, 0); }     // it loaded after all
    { extern void FastForwardTick(); FastForwardTick(); }     // ff.cpp
    ULONGLONG now = GetTickCount64();
    if (s_cmd && now >= s_cmdAt) { char c = (char)InterlockedExchange(&s_cmd, 0); TitleCommand(c); }
    LONG ph = s_phase;
    if (ph == 4) {                                   // a new character: the game's first new game (brightness, the creator), then join or host
        extern bool TitleScreenShown(); static bool asked = false;
        if (!asked && TitleScreenShown()) { asked = true; TitleCommand('N'); }
        if (InWorld()) { extern bool OnlineJoinFromText(const char*); InterlockedExchange(&s_phase, 5); s_since = now;
            if (!strncmp(s_joinText, "#host ", 6)) {
                int t = atoi(s_joinText + 6); if (t >= 0 && t <= 2) cfg.gameType = t;
                Log("Your character: your new multiplayer character is in: hosting"); InterlockedExchange(&s_mpHost, 1); InterlockedExchange(&s_phase, 0);
                extern void OnlineHost(); OnlineHost(); return; }
            if (!*s_joinText) { Log("Your character: your new character is in (no game to join)"); InterlockedExchange(&s_phase, 0); return; }
            Log("Your character: your new character is in: joining %s's game", s_hostName); if (!OnlineJoinFromText(s_joinText)) InterlockedExchange(&s_phase, 0); }
        return;
    }
    if (ph == 5) {
        if (inSession) { InterlockedExchange(&s_phase, 3); s_lastSave = now; Log("Your character: in %s's game", s_hostName); { extern void OnlineIn(const char*); OnlineIn(s_hostName); } }
        else if (now - s_since > 120000) { Log("Your character: could not join %s's game (you keep playing your new character on your own)", s_hostName); InterlockedExchange(&s_phase, 0);
            extern bool OnlineJoinBusy(); extern void JoinFailed(const char*); char w[300]; snprintf(w, sizeof w, "Your new character is ready, but %.40s's game did not answer. Ask them whether they are still hosting, then join again.", s_hostName); if (!OnlineJoinBusy()) JoinFailed(w); }
        return;
    }
    if (ph == 1 || ph == 2) {
        if (LinkRole() != 3) {
            Log("Your character: the link to the host is gone (you keep playing your character on your own)"); InterlockedExchange(&s_phase, 0);
            extern bool LinkHostLeft(); extern bool LinkKickedRecently(); extern const char* LinkEndWhy(); extern void JoinFailed(const char*); char w[420]; const char* why = LinkEndWhy();
            if (LinkHostLeft()) snprintf(w, sizeof w, "%.40s stopped hosting while you were joining. You stay in your own game.", s_hostName);
            else snprintf(w, sizeof w, "The connection to %.40s's game was lost while you were joining (%s). You stay in your own game: ask them whether they are still hosting, then join again.", s_hostName, !strcmp(why, "closed") ? "their game closed it" : *why ? why : "no answer");
            if (!s_leaving && !LinkKickedRecently()) JoinFailed(w); }
        else if (inSession) { InterlockedExchange(&s_phase, 3); s_lastSave = now; Log("Your character: in %s's game", s_hostName); { extern void OnlineIn(const char*); OnlineIn(s_hostName); } }
        else if (InWorld() && LinkHostInWorld() && (!s_lastFind || now - s_lastFind > 15000) && s_finds < 8) {
            s_lastFind = now; s_finds++; InterlockedExchange(&s_phase, 2);
            Log("Your character: your character is in: joining %s's game%s", s_hostName, s_finds > 1 ? " (again)" : ""); OnlineFind();
        }
        else if (InWorld() && LinkHostInWorld() && s_finds >= 8 && now - s_lastFind > 15000) {      // two minutes of asking: said to both players
            Log("Your character: %s's game never answered the search for it: giving up", s_hostName); InterlockedExchange(&s_phase, 0);
            extern void LinkShare(int, const void*, size_t); extern void LinkStop(); extern void P2pCloseTunnels(); extern void JoinFailed(const char*);
            static const char tell[] = "your game did not answer theirs. Go back to the title screen and host again"; LinkShare(20, tell, sizeof tell - 1);
            char w[420]; snprintf(w, sizeof w, "%.40s's PC let you in, but their game did not answer for two minutes. Ask them to go back to the title screen and host again, then join again.", s_hostName);
            CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { Sleep(700); LinkStop(); P2pCloseTunnels(); return 0; }, nullptr, 0, nullptr)); JoinFailed(w);
        }
    } else if (ph == 3) {
        if (LinkRole() != 3) {                       // the host's game ended or the connection was lost: keep what was earned
            if (now - s_lastSave > 10000) GuestSaveNow("the connection to the host ended");   // (not again right after the save before a leave)
            InterlockedExchange(&s_phase, 0);
        } else if (now - s_lastSave > 5 * 60 * 1000) GuestSaveNow("every 5 minutes");
    } else if (LinkRole() == 1 && ChaosMatch() && InWorld()) {     // hosting a Chaos Squad match: what is earned is kept too
        if (!s_lastSave || now - s_lastSave > 5 * 60 * 1000) { if (s_lastSave) GuestSaveNow("every 5 minutes"); else s_lastSave = now; }
    }
    {   // in a friend's game joined from a world (the pause menu, the world list in a world), the character-loading steps
        // above are not used: the character is saved every 5 minutes and when the connection ends here instead
        static bool on = false; bool guestNow = LinkRole() == 3 && inSession && SavesGuest();
        if (guestNow) { if (!on) { on = true; if (s_phase != 3) s_lastSave = now; } else if (s_phase != 3 && now - s_lastSave > 5 * 60 * 1000) GuestSaveNow("every 5 minutes"); }
        else if (on) { on = false; if (s_phase != 3 && now - s_lastSave > 10000) GuestSaveNow("the connection to the host ended"); }
    }
    {   // any friend's game the player was in (whichever character): a lost connection is joined again
        static bool wasIn = false; static char host[48];
        if (LinkRole() == 3 && inSession) { if (!wasIn) { char id[32]; extern void LinkHostIdentity(char*, size_t, char*, size_t); *host = 0; LinkHostIdentity(id, sizeof id, host, sizeof host); if (!*host) snprintf(host, sizeof host, "the host"); snprintf(s_migOldId, sizeof s_migOldId, "%s", id); } wasIn = true; }
        else if (wasIn && LinkRole() != 3) {
            wasIn = false;
            extern bool LinkKickedRecently(); extern bool LinkHostLeft(); extern bool LinkLostRecently(); extern bool MmOn(); extern bool OnlineLastJoinText(char*, size_t);
            if (!s_leaving && LinkLostRecently() && !LinkKickedRecently() && !LinkHostLeft() && !MmOn() && OnlineLastJoinText(s_reJoin, sizeof s_reJoin)) {
                snprintf(s_reHost, sizeof s_reHost, "%s", host); { extern const char* LinkEndWhy(); snprintf(s_reWhy, sizeof s_reWhy, "%s", LinkEndWhy()); if (!strcmp(s_reWhy, "closed")) snprintf(s_reWhy, sizeof s_reWhy, "their game closed it"); } s_reTries = 0; s_reAt = now; InterlockedExchange(&s_re, 1);
                Log("Your character: the connection to %s's game was lost: the game will join it again from the title screen", s_reHost);
            } else if (!s_leaving && !MmOn() && LinkHostLeft() && !LinkKickedRecently() && MigrationStart(host, true)) {
                // the host ended their game: it goes on with a new host (above)
            } else if (!s_leaving && !MmOn() && (LinkHostLeft() || LinkKickedRecently())) {     // the host ended their game, or sent this player back
                snprintf(s_reHost, sizeof s_reHost, "%s", host); s_homeAt = now;
            }
        }
    }
    if (s_re) ReconnectTick(now);
    if (s_mig) MigrationTick(now);
    // back on the title screen after the host's game ended (or the host sent this player back): the player's own game
    // goes on, as after Back to Single Player (the session's save is written first, saves.cpp)
    if (s_homeAt) { extern bool TitleScreenShown(); extern bool SavesSessionOn(); extern bool MmOn();
        if (LinkRole() != 0 || s_re || MmOn() || now - s_homeAt > 60000) s_homeAt = 0;      // (the world goes a few seconds after the link)
        else if (!InWorld() && TitleScreenShown() && !SavesSessionOn() && now - s_homeAt > 1500) { s_homeAt = 0;
            Log("Your character: %s's game is over for you: your own game goes on", s_reHost); char t[120]; snprintf(t, sizeof t, "%s's game is over: back to your own game", s_reHost); OverlayNotify(t);
            s_cmdAt = now + 1500; InterlockedExchange(&s_cmd, 'C'); } }
    if (s_leaving && !InWorld() && LinkRole() == 0) InterlockedExchange(&s_leaving, 0);
    // back at the title screen with no online game: the multiplayer character is put away (the player's own saves again)
    if (SavesProfileOn() && !GuestKeepsCharacter() && LinkRole() == 0 && !InWorld()) {
        static ULONGLONG out = 0; if (!out) out = now;
        if (now - out > 2000) { out = 0; PutAway(); }
    }
}

// The player stops joining (the Multiplayer screen, while their own city is up): they stay in it.
void GuestCancelJoin() {
    if (!GuestJoining()) return; InterlockedExchange(&s_phase, 0); Log("Your character: joining %s's game stopped by the player", s_hostName);
    CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { extern void LinkStop(); extern void P2pCloseTunnels(); LinkStop(); P2pCloseTunnels(); return 0; }, nullptr, 0, nullptr)); OverlayNotify("Joining stopped");
}
// What is going on while a join is on its way, for the note at the bottom of the screen (null: nothing to say). Up to
// 2.23 the player stood in their own city without a word of it, for as long as the host took to load.
const char* GuestStatus() {
    static char t[200]; LONG p = s_phase; extern bool SplitGuest(); extern bool MmOn(); if (SplitGuest() || MmOn()) return nullptr;
    if (s_re) { if (!s_reTries) return nullptr; snprintf(t, sizeof t, "Reconnecting to %.40s's game (try %d of 4)...", s_reHost, s_reTries); return t; }
    if (p != 1 && p != 2) return nullptr;
    if (!InWorld()) snprintf(t, sizeof t, "Loading your character, then joining %.40s's game", s_hostName);
    else if (!LinkHostInWorld()) snprintf(t, sizeof t, "Connected to %.40s. Waiting for them to get into the city: you join on your own then", s_hostName);
    else snprintf(t, sizeof t, s_finds > 2 ? "Joining %.40s's game: it does not answer yet (try %d of 8)..." : "Joining %.40s's game...", s_hostName, s_finds);
    return t;
}
// The multiplayer character stays in use: it is loading, joining or playing a friend's game, or this game is hosted with
// it (or is about to be). Otherwise the title screen gives the player their own saves back before it continues or loads
// anything (mp.cpp).
bool GuestKeepsCharacter() { return s_phase != 0 || s_devSticky || (s_mpHost && (LinkRole() == 1 || MpHostPending())); }

#ifdef SOR_DEV
// Developer: "guest on <16 hex id> <host name>" uses that host's character for this player without a host (the title
// screen continues or starts it, nothing joins); "guest off" puts it away.
void GuestDev(const char* a, const char* b, const char* c) {
    if (a && !strcmp(a, "on") && b) { Start(b, c ? c : "Dev host"); InterlockedExchange(&s_phase, 0); s_devSticky = true; }
    else if (a && !strcmp(a, "use") && b) { wchar_t dir[MAX_PATH]; if (CharacterDir(b, c ? c : "Dev host", dir)) { s_devSticky = true; SavesSetProfile(dir); } }
    else if (a && !strcmp(a, "mp")) { s_devSticky = true; Log("dev: multiplayer character in place: %d", PutMpInPlace()); }
    else if (a && !strcmp(a, "restartnew") && b) { wchar_t dir[MAX_PATH]; if (CharacterDir(b, c ? c : "Dev host", dir)) RestartForNewCharacter(dir, b, c ? c : "Dev host", -1, true); }
    else if (a && !strcmp(a, "save")) { if (!GuestCharacterInPlay()) Log("dev: no character in a multiplayer game"); GuestSaveNow("asked by dev"); }
#ifdef SOR_DEV
    else if (a && !strcmp(a, "lastsave") && b) { *(uint32_t*)((uint8_t*)g_exe + kLastPlayed) = (uint32_t)strtoul(b, nullptr, 10); Log("dev: the save the game remembers is now %s", b); }
    else if (a && !strcmp(a, "plain")) { s_devPlain = !(b && !strcmp(b, "off")); Log("dev: plain joins %s", s_devPlain ? "on" : "off"); }
#endif
    else if (a && !strcmp(a, "off")) { InterlockedExchange(&s_phase, 0); s_devSticky = false; PutAway(); }
    else Log("dev: guest on <id> <name> | use | mp | off (phase %ld, profile %d, character %d)", s_phase, SavesProfileOn(), cfg.mpCharacter);
}
// Developer: which code asks the game's save manager (0x42ac0f0) for what (0x1883a00 queues a request; its type is
// at +0x48: 7 write a save, 1 a transition, ...), to find the game's own "save now".
typedef void (*Queue_t)(void*, uint8_t*); static Queue_t o_Queue;
static void Hook_Queue(void* mgr, uint8_t* req) {
    static volatile LONG n = 0;
    if (req && InterlockedIncrement(&n) <= 60) {
        void* bt[10] = {}; USHORT k = RtlCaptureStackBackTrace(1, 10, bt, nullptr); char line[600]; int o = 0;
        for (USHORT i = 0; i < k && o < (int)sizeof line - 40; i++) { char d[64]; DescribeAddress(bt[i], d, sizeof d); o += snprintf(line + o, sizeof line - o, " %s", d); }
        Log("dev: save manager request type %d (thread %lu):%s", *(int*)(req + 0x48), GetCurrentThreadId(), line);
    }
    o_Queue(mgr, req);
}
void InstallGuestDev() {
    uint8_t* p = (uint8_t*)g_exe + 0x1883a00;
    if (p[0] == 0x40 && p[1] == 0x53 && p[2] == 0x57 && p[3] == 0x41 && p[4] == 0x56 && MH_CreateHook(p, (void*)Hook_Queue, (void**)&o_Queue) == MH_OK && MH_EnableHook(p) == MH_OK) Log("dev: save manager requests logged");
    else Log("dev: save manager request code not as expected");
}
#endif
