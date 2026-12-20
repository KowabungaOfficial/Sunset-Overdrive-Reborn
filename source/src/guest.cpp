// Guest characters (2.13): a player who joins someone else's game plays their own character there, and keeps it.
//
// Before 2.13 a guest joined from the title screen with no save loaded, so the game gave them its default hero, and
// what they earned in the host's world went to GuestSaves and was never used again. Now each guest has a character of
// their own for each host, kept on the guest's PC:
//   SunsetOverdriveReborn\GuestSaves\<host's name> (<host's id>)\<guest's name>\
// The host's id (cfg.playerId, made once on every PC) comes with the link's welcome (link.cpp), so a host who changes
// their name keeps their guests' characters; there is no limit on how many guests a host has had.
//
// Joining: once the link is up, the guest's game puts the character's folder in place of the player's own saves
// (saves.cpp: the save list, the loads, the saves and the deletes all go there), then loads the character the way the
// split screen players load theirs: the title screen continues its newest save. A character with no save yet starts
// as a copy of the player's own newest save (GuestOwnCharacter=1: their look, weapons, amps and the rest) or as a new
// character (the game restarts and the player makes one in the game's character creator, see below). Once that world
// is in, the game joins the host's (the game's own join, as split screen does), so the hero comes along with
// everything it has. While the guest plays, every save the game writes goes to the character's folder: in story
// co-op, free roam and Chaos Squad alike. The mod also saves it every 5 minutes, when the connection to the host ends
// (the host quit or switched to another kind of game), when the host sends the player back to the title screen, and
// when the player leaves with Back to Single Player. The host's world and story stay the host's; the player's own
// saves are never touched. Back at the title screen the character is put away and the game sees the player's own
// saves again.
#include "common.h"
#include "MinHook.h"

int LinkRole(); bool LinkHostInWorld(); bool InWorld(); bool SplitGuest(); void OnlineFind();
void LinkHostIdentity(char* id, size_t idn, char* name, size_t nn);
void SavesSetProfile(const wchar_t* dir); bool SavesProfileOn(); int SavesProfileCount(); bool SavesCopyOwnNewest();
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
void GuestLeaving() { if (SavesProfileOn()) InterlockedExchange(&s_leaving, 1); }
static bool s_devSticky = false;         // developer: a character in use without a host (dev "guest use")
int GuestPhase() { return s_phase; }
bool GuestKeepsCharacter();   // below

// The game's own "save now", as its records and missions ask for it (0x2c503d, 0x330f86): 0x286400(save system
// 0x39ce520, no object, true) asks the save manager for a save of the game as it is, once the world is ready. While a
// guest character is in use the save goes to its folder (saves.cpp).
static const uint32_t kSaveNow = 0x286400, kSaveSystem = 0x39ce520;
static bool SaveNowOk() {
    static int ok = -1;
    if (ok < 0) { static const uint8_t want[] = { 0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x41,0x0f,0xb6,0xf8,0x48,0x8b,0xda };
        ok = GameBuildKnown() && !memcmp((uint8_t*)g_exe + kSaveNow, want, sizeof want); if (!ok) Log("Guest character: the game's save code is not as expected (the mod does not ask for saves)"); }
    return ok == 1;
}
static char s_saveWhy[80];
static void SaveJob(void*) {
    if (!InWorld() || !SavesProfileOn()) return;
    ((void (*)(void*, void*, bool))((uint8_t*)g_exe + kSaveNow))((uint8_t*)g_exe + kSaveSystem, nullptr, true);
    Log("Guest character: saved (%s)", s_saveWhy);
}
// Saves the guest character now (why: for the log). Only while it is in use and in a world.
void GuestSaveNow(const char* why) {
    if (!SavesProfileOn() || !InWorld() || s_leaving || !SaveNowOk()) return;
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
// The character's folder for this host and this player (the host's folder is found by its id, whatever its name now).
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
// A new character: the game's character creator only comes in a new game that knows no save of the player's (the game
// keeps the save it played last from its start, and a new game takes the character from it, with no creator). So the
// game restarts with the character's (empty) folder in use from its first moment (-sor_guestjoin, the folder and the
// join in GuestJoin.txt): the player makes their hero in the game's own first new game, and once that world is in, the
// game joins the host again from it.
bool g_guestJoinStart = false;
static char s_joinText[512];
static void JoinFile(wchar_t* out) { wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH); _snwprintf(out, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\GuestJoin.txt", mod); }
static bool RestartForNewCharacter(const wchar_t* dir, const char* hostId, const char* hostName, bool noJoin = false) {
    extern bool OnlineLastJoinText(char*, size_t); char join[512] = "";
    if (!noJoin && !OnlineLastJoinText(join, sizeof join)) return false;
    wchar_t f[MAX_PATH]; JoinFile(f); FILE* o = _wfopen(f, L"wb"); if (!o) return false;
    char d8[MAX_PATH * 3]; WideCharToMultiByte(CP_UTF8, 0, dir, -1, d8, sizeof d8, nullptr, nullptr);
    fprintf(o, "%s\n%s\n%s\n%s\n", d8, hostId, hostName ? hostName : "", join); fclose(o);
    Log("Guest character: a new character for %s's game: the game restarts to make it, then joins again", hostName ? hostName : "the host");
    OverlayNotify("Making your new character: the game restarts, then joins your friend's game");
    extern void RestartGameWith(const wchar_t*); RestartGameWith(L" -sor_guestjoin");
    return true;
}
// At the start (saves.cpp, before the game lists its saves): after a restart for a new character, its folder is in use
// from the first moment.
void GuestStartup() {
    if (!g_guestJoinStart) return;
    wchar_t f[MAX_PATH]; JoinFile(f); FILE* i = _wfopen(f, L"rb"); if (!i) { Log("Guest character: no new character to make (GuestJoin.txt is gone)"); return; }
    char d8[MAX_PATH * 3] = "", id[40] = "", name[64] = "";
    auto line = [&](char* b, size_t n) { if (!fgets(b, (int)n, i)) { *b = 0; return; } size_t l = strlen(b); while (l && (b[l - 1] == '\n' || b[l - 1] == '\r')) b[--l] = 0; };
    line(d8, sizeof d8); line(id, sizeof id); line(name, sizeof name); line(s_joinText, sizeof s_joinText); fclose(i); DeleteFileW(f);
    wchar_t dir[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, d8, -1, dir, MAX_PATH);
    if (!*dir) return;
    snprintf(s_hostName, sizeof s_hostName, "%s", *name ? name : "the host");
    SavesSetProfile(dir);
    s_since = GetTickCount64(); InterlockedExchange(&s_phase, 4);
    Log("Guest character: making a new character for %s's game (%s)", s_hostName, id);
}
static void Start(const char* hostId, const char* hostName) {
    wchar_t dir[MAX_PATH]; if (!CharacterDir(hostId, hostName, dir)) return;
    snprintf(s_hostName, sizeof s_hostName, "%s", hostName && *hostName ? hostName : "the host");
    SavesSetProfile(dir);
    int n = SavesProfileCount();
    const char* how;
    if (n > 0) how = "continuing your character";
    else if (cfg.guestOwnChar && SavesCopyOwnNewest()) { how = "your character starts as a copy of your own newest save"; n = 1; }
    else if (!s_devSticky && RestartForNewCharacter(dir, hostId, hostName)) return;
    else how = "a new character: make your hero";
    Log("Guest character: %s's game (%s): %s", s_hostName, hostId, how);
    char note[160]; snprintf(note, sizeof note, n ? "Loading your character for %s's game" : "Make your character for %s's game", s_hostName); OverlayNotify(note);
    s_since = GetTickCount64(); s_lastFind = 0; s_finds = 0;
    s_cmdAt = s_since + 500; InterlockedExchange(&s_cmd, n ? 'C' : 'N');
    InterlockedExchange(&s_phase, 1);
}
// The link to the host is up and the game is at the title screen: load this player's character for that host first.
// False: not for this copy (a split screen player's copy keeps its own saves; a game already in a world joins from it).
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
bool GuestBegin() {
    if (SplitGuest() || InWorld()) return false;
#ifdef SOR_DEV
    if (s_devPlain) { Log("dev: guest characters off: a plain join"); return false; }
#endif
    char id[24], name[48]; LinkHostIdentity(id, sizeof id, name, sizeof name);
    if (strlen(id) != 16) { Log("Guest character: the host did not say who they are: joining from the title screen"); return false; }
    Start(id, name);
    return s_phase == 1;
}
// Each game tick (online.cpp). online: the game is in an online session; inSession: in the host's game as a guest.
void GuestTick(bool inSession) {
    ULONGLONG now = GetTickCount64();
    if (s_cmd && now >= s_cmdAt) { char c = (char)InterlockedExchange(&s_cmd, 0); TitleCommand(c); }
    LONG ph = s_phase;
    if (ph == 4) {                                   // a new character: the game's first new game (brightness, the creator), then join
        extern bool TitleScreenShown(); static bool asked = false;
        if (!asked && TitleScreenShown()) { asked = true; TitleCommand('N'); }
        if (InWorld()) { extern bool OnlineJoinFromText(const char*); InterlockedExchange(&s_phase, 5); s_since = now;
            if (!*s_joinText) { Log("Guest character: your new character is in (no game to join)"); InterlockedExchange(&s_phase, 0); return; }
            Log("Guest character: your new character is in: joining %s's game", s_hostName); if (!OnlineJoinFromText(s_joinText)) InterlockedExchange(&s_phase, 0); }
        return;
    }
    if (ph == 5) {
        if (inSession) { InterlockedExchange(&s_phase, 3); s_lastSave = now; Log("Guest character: in %s's game", s_hostName); }
        else if (now - s_since > 120000) { Log("Guest character: could not join %s's game (you keep playing your new character on your own)", s_hostName); InterlockedExchange(&s_phase, 0); }
        return;
    }
    if (ph == 1 || ph == 2) {
        if (LinkRole() != 3) { Log("Guest character: the link to the host is gone (you keep playing your character on your own)"); InterlockedExchange(&s_phase, 0); }
        else if (inSession) { InterlockedExchange(&s_phase, 3); s_lastSave = now; Log("Guest character: in %s's game", s_hostName); }
        else if (InWorld() && LinkHostInWorld() && (!s_lastFind || now - s_lastFind > 15000) && s_finds < 8) {
            s_lastFind = now; s_finds++; InterlockedExchange(&s_phase, 2);
            Log("Guest character: your character is in: joining %s's game%s", s_hostName, s_finds > 1 ? " (again)" : ""); OnlineFind();
        }
    } else if (ph == 3) {
        if (LinkRole() != 3) {                       // the host's game ended or the connection was lost: keep what was earned
            if (now - s_lastSave > 10000) GuestSaveNow("the connection to the host ended");   // (not again right after the save before a leave)
            InterlockedExchange(&s_phase, 0);
        } else if (now - s_lastSave > 5 * 60 * 1000) GuestSaveNow("every 5 minutes");
    }
    if (s_leaving && !InWorld() && LinkRole() == 0) InterlockedExchange(&s_leaving, 0);
    // back at the title screen with no game: the character is put away (the player's own saves again)
    if (SavesProfileOn() && s_phase == 0 && !s_devSticky && LinkRole() == 0 && !InWorld()) {
        static ULONGLONG out = 0; if (!out) out = now;
        if (now - out > 2000) { out = 0; SavesSetProfile(nullptr); }
    }
}

// The character stays in use (it is loading, joining or playing); otherwise the title screen gives the player their own
// saves back before it continues or loads anything (mp.cpp).
bool GuestKeepsCharacter() { return s_phase != 0 || s_devSticky; }

#ifdef SOR_DEV
// Developer: "guest on <16 hex id> <host name>" uses that host's character for this player without a host (the title
// screen continues or starts it, nothing joins); "guest off" puts it away.
void GuestDev(const char* a, const char* b, const char* c) {
    if (a && !strcmp(a, "on") && b) { Start(b, c ? c : "Dev host"); InterlockedExchange(&s_phase, 0); s_devSticky = true; }
    else if (a && !strcmp(a, "use") && b) { wchar_t dir[MAX_PATH]; if (CharacterDir(b, c ? c : "Dev host", dir)) { s_devSticky = true; SavesSetProfile(dir); } }
    else if (a && !strcmp(a, "restartnew") && b) { wchar_t dir[MAX_PATH]; if (CharacterDir(b, c ? c : "Dev host", dir)) RestartForNewCharacter(dir, b, c ? c : "Dev host", true); }
    else if (a && !strcmp(a, "save")) { if (!SavesProfileOn()) Log("dev: no guest character in use"); GuestSaveNow("asked by dev"); }
#ifdef SOR_DEV
    else if (a && !strcmp(a, "lastsave") && b) { *(uint32_t*)((uint8_t*)g_exe + kLastPlayed) = (uint32_t)strtoul(b, nullptr, 10); Log("dev: the save the game remembers is now %s", b); }
    else if (a && !strcmp(a, "plain")) { s_devPlain = !(b && !strcmp(b, "off")); Log("dev: plain joins %s", s_devPlain ? "on" : "off"); }
#endif
    else if (a && !strcmp(a, "off")) { InterlockedExchange(&s_phase, 0); s_devSticky = false; SavesSetProfile(nullptr); }
    else Log("dev: guest on <id> <name> | off (phase %ld, profile %d)", s_phase, SavesProfileOn());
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
