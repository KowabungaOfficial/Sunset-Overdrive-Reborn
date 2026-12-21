// Mission Fast-Forward (2.13): a story mission you finished in a friend's game can be skipped when your own story gets
// there, like Mission Fast-Forward in Borderlands 3.
//
// Recording: in a friend's game the host's game sends each mission it completes, and the guest's game completes it in
// its own mission state too (network message "CompleteMission": MissionState::CompleteMission, 0x123e890, called with
// the mission system's "from the network" byte +0x4d6a6 set). The mod notes those (story missions *_MISSION and side
// quests *_QUEST; not challenges, collections, Night Defense or Chaos Squad's riot missions, which are played again on
// purpose) for the character that was there: SunsetOverdriveReborn\MissionRecords\Story.txt or Multiplayer.txt. The
// missions a host had already done when the guest joined come in another message (MissionStateCompletedMissionSync)
// and are not noted: only what was finished together counts. The guest's own story is not changed by any of it (the
// session's save keeps the story of the save it started from, saves.cpp).
//
// Skip or play: when the player's own game starts a noted mission (MissionState::StartMission, players.cpp), with no
// friend in the game, the Multiplayer screen asks: SKIP IT or PLAY IT. Skip completes it the game's own way, the way
// its Missions Debug Menu does (0x1245e80: a running mission is completed with CompleteMission(system, name, false),
// then 0x12444a0(system, name)): the mission's end, its unlocks and items and the next missions follow as when it is
// played; its cash and Overcharge, paid in the friend's game already, are not paid again (below). A noted mission the
// player plays and finishes is crossed off, and so is one their story has finished some other way.
#include "common.h"
#include "MinHook.h"

int LinkRole(); int LinkPlayers(); bool SavesGuest(); bool SavesProfileOn(); bool ChaosMatch(); bool TestSavesOn();
void OverlayNotify(const char* text);

static const uint32_t kCompleteMission = 0x123e890, kSaveMissionState = 0x12444a0, kFromNetwork = 0x4d6a6;
typedef void (*Complete_t)(void*, const char*, bool); static Complete_t o_Complete;
static SRWLOCK s_lock = SRWLOCK_INIT;

static bool Eligible(const char* name) {
    if (!name || !*name || strlen(name) > 60) return false;
    if (!strncmp(name, "RS_", 3) || !strncmp(name, "COLL_", 5) || strstr(name, "_ND") || strstr(name, "CHALLENGE")) return false;
    size_t l = strlen(name);
    return (l > 8 && !strcmp(name + l - 8, "_MISSION")) || (l > 6 && !strcmp(name + l - 6, "_QUEST"));
}
static void RecordFile(bool mp, char* out, size_t n) {
    if (TestSavesOn()) snprintf(out, n, "%s\\SunsetOverdriveReborn\\TestSaves\\MissionRecords %d\\%s.txt", ModDir(), g_instance, mp ? "Multiplayer" : "Story");
    else snprintf(out, n, "%s\\SunsetOverdriveReborn\\MissionRecords\\%s.txt", ModDir(), mp ? "Multiplayer" : "Story");
}
static void MakeDirsA(const char* path) {
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s", path);
    for (char* s = p + 3; *s; s++) if (*s == '\\') { *s = 0; CreateDirectoryA(p, nullptr); *s = '\\'; }
}
// The noted missions of a character (up to max, one name each).
static int ReadRecords(bool mp, char (*out)[64], int max) {
    char f[MAX_PATH]; RecordFile(mp, f, sizeof f); FILE* i = fopen(f, "rb"); if (!i) return 0;
    int n = 0; char line[128];
    while (n < max && fgets(line, sizeof line, i)) { size_t l = strlen(line); while (l && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0; if (Eligible(line)) snprintf(out[n++], 64, "%s", line); }
    fclose(i); return n;
}
static void WriteRecords(bool mp, char (*v)[64], int n) {
    char f[MAX_PATH]; RecordFile(mp, f, sizeof f); MakeDirsA(f); FILE* o = fopen(f, "wb"); if (!o) return;
    for (int i = 0; i < n; i++) fprintf(o, "%s\r\n", v[i]);
    fclose(o);
}
static bool Noted(bool mp, const char* name) {
    static char v[256][64]; AcquireSRWLockShared(&s_lock); int n = ReadRecords(mp, v, 256); bool hit = false;
    for (int i = 0; i < n; i++) if (!strcmp(v[i], name)) hit = true;
    ReleaseSRWLockShared(&s_lock); return hit;
}
static void Note(bool mp, const char* name) {
    static char v[256][64]; AcquireSRWLockExclusive(&s_lock); int n = ReadRecords(mp, v, 256); bool have = false;
    for (int i = 0; i < n; i++) if (!strcmp(v[i], name)) have = true;
    if (!have && n < 256) { snprintf(v[n++], 64, "%s", name); WriteRecords(mp, v, n); Log("Mission Fast-Forward: %s done in a friend's game: noted for your %s character", name, mp ? "multiplayer" : "story"); }
    ReleaseSRWLockExclusive(&s_lock);
}
static void Forget(bool mp, const char* name) {
    static char v[256][64]; AcquireSRWLockExclusive(&s_lock); int n = ReadRecords(mp, v, 256), k = 0; bool had = false;
    for (int i = 0; i < n; i++) { if (!strcmp(v[i], name)) { had = true; continue; } memcpy(v[k++], v[i], 64); }
    if (had) WriteRecords(mp, v, k);
    ReleaseSRWLockExclusive(&s_lock);
}
int FastForwardCount(bool mp) { static char v[256][64]; AcquireSRWLockShared(&s_lock); int n = ReadRecords(mp, v, 256); ReleaseSRWLockShared(&s_lock); return n; }

// The mission being offered (the game's mission system and the mission's name, as StartMission had them).
static void* s_sys = nullptr; static char s_offer[64]; static volatile LONG s_offering = 0;
// A mission's state in the game's table of mission states (0x39e5bd0, read with 0x2c55d0: what a save keeps; -1: no such
// mission). In a friend's game it keeps the guest's own story's states (the mission system's live states follow the
// host's game).
static int SavedStateOf(const char* name) {
    uint8_t* B = (uint8_t*)g_exe; uint32_t crc = ((uint32_t (*)(const char*, uint32_t))(B + 0x1e422f0))(name, 0xedb88320);
    int idx = -1; ((void* (*)(void*, int*, uint32_t))(B + 0x1240f90))(B + 0x39e5bd0, &idx, crc);
    return idx < 0 ? -1 : ((int (*)(void*, int))(B + 0x2c55d0))(B + 0x39e5bd0, idx);
}
static void Hook_Complete(void* sys, const char* name, bool flag) {
    bool net = sys && ((uint8_t*)sys)[kFromNetwork];
    if (Eligible(name)) {
        // one the guest's own story has done already has nothing to skip later
        if (net && SavesGuest() && !ChaosMatch()) { if (SavedStateOf(name) == 2) Log("Mission Fast-Forward: %s done in a friend's game, and in your own story already: not noted", name); else Note(SavesProfileOn(), name); }
        else if (!net && !SavesGuest()) { Forget(SavesProfileOn(), name); if (s_offering && !strcmp(s_offer, name)) InterlockedExchange(&s_offering, 0); }
    }
    o_Complete(sys, name, flag);
}
// A mission's state in the mission system: 0 not started, 1 running, 2 done (-1: no such mission). The mission's index
// is found by the CRC of its name (0x1e422f0 with 0xedb88320, then 0x1240f90); the state is read with 0x1241140.
static int MissionStateOf(void* sys, const char* name) {
    uint8_t* B = (uint8_t*)g_exe; uint32_t crc = ((uint32_t (*)(const char*, uint32_t))(B + 0x1e422f0))(name, 0xedb88320);
    int idx = -1; ((int* (*)(void*, int*, uint32_t))(B + 0x1240f90))(sys, &idx, crc);
    return idx < 0 ? -1 : ((int (*)(void*, int))(B + 0x1241140))(sys, idx);
}
#ifdef SOR_DEV
// Developer: a mission's state now (-1: not found), for "ifup" / "ifnotup" in test scripts.
int DevMissionState(const char* name) { void* sys = *(void**)((uint8_t*)g_exe + 0x41fb948); return sys && name ? MissionStateOf(sys, name) : -1; }
#endif
// Noted missions that the player's own story has since finished (played the normal way, or skipped in another copy of the
// story) are crossed off, once the player has been in their own world for 10 s, then every minute. A noted mission that
// is already under way in the player's story (it was started before it was finished in the friend's game, as a side
// quest picked up earlier; the game does not start it again when the world loads) is offered then, once a run.
static char s_played[32][64]; static int s_playedN = 0;        // PLAY IT was chosen for these in this run
static bool Played(const char* name) { for (int i = 0; i < s_playedN; i++) if (!strcmp(s_played[i], name)) return true; return false; }
static bool Offer(void* sys, const char* name);
// Mission Fast-Forward is for the player's own single-player story: never while hosting (even alone), in a friend's
// game, in a Chaos Squad match or matchmaking, in split screen, joining, reconnecting, or in a session's saves.
static bool Online() {
    extern bool MmOn(); extern bool OnlineJoinBusy(); extern bool GuestMigrating(); extern bool GuestReconnecting(); extern bool SavesSessionOn();
    return LinkRole() != 0 || SavesGuest() || ChaosMatch() || MmOn() || OnlineJoinBusy() || GuestMigrating() || GuestReconnecting() || SavesSessionOn();
}
static void PruneJob(void*) {
    void* sys = *(void**)((uint8_t*)g_exe + 0x41fb948); if (!sys || Online()) return;
    bool mp = SavesProfileOn(); static char v[256][64]; AcquireSRWLockExclusive(&s_lock); int n = ReadRecords(mp, v, 256), k = 0;
    for (int i = 0; i < n; i++) { if (MissionStateOf(sys, v[i]) == 2) continue; memcpy(v[k++], v[i], 64); }
    if (k != n) WriteRecords(mp, v, k);
    ReleaseSRWLockExclusive(&s_lock);
    if (k != n) Log("Mission Fast-Forward: %d noted mission(s) are done in your own story now: crossed off", n - k);
    extern bool InCutscene(); extern bool MpOpen();
    if (s_offering && !MpOpen()) InterlockedExchange(&s_offering, 0);       // the screen went away unanswered (another screen took its place)
    if (s_offering || InCutscene() || MpOpen() || Online()) return;
    for (int i = 0; i < k; i++) if (MissionStateOf(sys, v[i]) == 1 && !Played(v[i]) && Offer(sys, v[i])) { Log("Mission Fast-Forward: %s is under way in your story, and you finished it in a friend's game: skip or play", v[i]); break; }
}
// players.cpp, on the game thread, after the player's own game started a mission (not one sent by a host).
void FastForwardStarted(void* sys, const char* name) {
    if (!o_Complete || !sys || !Eligible(name) || Online()) return;
    if (!Noted(SavesProfileOn(), name)) return;
    int st = MissionStateOf(sys, name);
    if (st != 1) { if (st == 2) Forget(SavesProfileOn(), name); return; }      // not running (already done: crossed off)
    if (s_offering) { Log("Mission Fast-Forward: %s starts too: asked once this one is answered", name); return; }   // (PruneJob asks for it)
    if (Offer(sys, name)) Log("Mission Fast-Forward: %s starts, and you finished it in a friend's game: skip or play", name);
}
// The SKIP IT / PLAY IT screen for a running noted mission (false: a mission the player does not see: no name in the game's text).
static bool Offer(void* sys, const char* name) {
    { extern bool MissionTitle(const char*, char*, size_t); char t[96]; if (!MissionTitle(name, t, sizeof t)) return false; }
    s_sys = sys; snprintf(s_offer, sizeof s_offer, "%s", name); InterlockedExchange(&s_offering, 1);
    extern void MpFastForward(const char*); MpFastForward(name);
    return true;
}
// A mission's definition: the mission list at +0x20 has 0x30 bytes a mission, the definition first (its name at +0x18).
// A definition's cash reward is at +0xc0 and its Overcharge reward at +0xc4 (the amounts the success screen shows, and
// what a save's inventory gains when the mission completes).
static uint8_t* MissionDef(void* sys, const char* name) {
    uint8_t* arr = sys ? *(uint8_t**)((uint8_t*)sys + 0x20) : nullptr; int cnt = sys ? *(int*)((uint8_t*)sys + 0x28) : 0;
    for (int i = 0; arr && i < cnt; i++) { uint8_t* def = *(uint8_t**)(arr + i * 0x30); const char* nm = def ? *(const char**)(def + 0x18) : nullptr; if (nm && !strcmp(nm, name)) return def; }
    return nullptr;
}
// A skipped mission pays no cash or Overcharge: the player got those in the friend's game (the game pays them when the
// mission completes). Its items and unlocks still come (an item the player has already is not given twice). The
// amounts are put back in the definition once the success screen is done with them.
static char s_held[64]; static int32_t s_heldCash, s_heldOc; static ULONGLONG s_heldAt; static volatile LONG s_holding = 0;
static void RestoreJob(void*) {
    if (!s_holding) return;
    uint8_t* def = MissionDef(*(void**)((uint8_t*)g_exe + 0x41fb948), s_held);
    if (def && !*(int32_t*)(def + 0xc0) && !*(int32_t*)(def + 0xc4)) { *(int32_t*)(def + 0xc0) = s_heldCash; *(int32_t*)(def + 0xc4) = s_heldOc; Log("Mission Fast-Forward: %s pays its usual rewards again (when played)", s_held); }
    InterlockedExchange(&s_holding, 0);
}
static void SkipJob(void*) {
    if (!s_offering || !s_sys) return;
    char name[64]; snprintf(name, sizeof name, "%s", s_offer); InterlockedExchange(&s_offering, 0);
    if (s_holding) RestoreJob(nullptr);
    uint8_t* def = MissionDef(s_sys, name);
    if (def) { snprintf(s_held, sizeof s_held, "%s", name); s_heldCash = *(int32_t*)(def + 0xc0); s_heldOc = *(int32_t*)(def + 0xc4); *(int32_t*)(def + 0xc0) = 0; *(int32_t*)(def + 0xc4) = 0; s_heldAt = GetTickCount64(); InterlockedExchange(&s_holding, 1); }
    Log("Mission Fast-Forward: skipping %s (the game completes it; its $%d and %d Overcharge were paid in the friend's game, so not again)", name, def ? s_heldCash : 0, def ? s_heldOc : 0);
    o_Complete(s_sys, name, false);
    ((void (*)(void*, const char*))((uint8_t*)g_exe + kSaveMissionState))(s_sys, name);
    Forget(SavesProfileOn(), name);
}
bool InWorld();
void FastForwardTick() {
    static ULONGLONG since = 0, last = 0; ULONGLONG now = GetTickCount64();
    if (s_holding && now - s_heldAt > 20000 && InWorld()) RunOnGameThread(RestoreJob, nullptr);
    if (s_offering && Online()) {      // the SKIP IT / PLAY IT screen was up as the player went online: it goes, unanswered
        extern void MpCloseFastForward(); MpCloseFastForward(); InterlockedExchange(&s_offering, 0);
        Log("Mission Fast-Forward: the question about %s is put away (an online game; asked again in your own game)", s_offer); }
    if (!o_Complete || !InWorld() || Online()) { since = 0; return; }
    if (!since) { since = now; last = 0; return; }
    if (now - since < 10000 || (last && now - last < 60000)) return;
    last = now; RunOnGameThread(PruneJob, nullptr);
}
// The Multiplayer screen's answer (mp.cpp).
void FastForwardChoose(bool skip) {
    if (!s_offering) return;
    if (skip) { if (!RunOnGameThread(SkipJob, nullptr)) Log("Mission Fast-Forward: not in the world: nothing skipped"); else OverlayNotify("Mission skipped: you did it with a friend"); }
    else { Log("Mission Fast-Forward: playing %s (it stays noted until you finish it)", s_offer);
        if (!Played(s_offer) && s_playedN < 32) snprintf(s_played[s_playedN++], 64, "%s", s_offer);
        InterlockedExchange(&s_offering, 0); }
}
void InstallFastForward() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    {   // the test builds of 2.13 kept a list of the missions changed in a friend's game in MissionRecords.txt; it is not
        // used: it goes into the records' folder, out of the way (nothing is deleted)
        char old[MAX_PATH], to[MAX_PATH]; snprintf(old, sizeof old, "%s\\SunsetOverdriveReborn\\MissionRecords.txt", ModDir());
        if (GetFileAttributesA(old) != INVALID_FILE_ATTRIBUTES) {
            snprintf(to, sizeof to, "%s\\SunsetOverdriveReborn\\MissionRecords\\Old list from a test build (not used).txt", ModDir()); MakeDirsA(to);
            if (MoveFileExA(old, to, 0)) Log("Mission Fast-Forward: the old MissionRecords.txt (a test build's list, not used) was moved to SunsetOverdriveReborn\\MissionRecords");
        }
    }
    uint8_t* p = (uint8_t*)g_exe + kCompleteMission;
    static const uint8_t want[] = { 0x44, 0x88, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10, 0x56, 0x41, 0x54, 0x41, 0x56 };
    if (memcmp(p, want, sizeof want) || MH_CreateHook(p, (void*)Hook_Complete, (void**)&o_Complete) != MH_OK || MH_EnableHook(p) != MH_OK) { o_Complete = nullptr; Log("Mission Fast-Forward: the game's mission code is not as expected: off"); return; }
    Log("Mission Fast-Forward: on (missions finished in a friend's game can be skipped in your own story)");
}
#ifdef SOR_DEV
// Developer: "ff note <name>", "ff list".
static char s_devName[64];
static void DevCompleteJob(void*) {
    void* sys = *(void**)((uint8_t*)g_exe + 0x41fb948); if (!sys || !o_Complete) return;
    if (!_stricmp(s_devName, "riot")) {     // the Chaos Squad mission under way (an RS_ mission in state 1)
        uint8_t* arr = *(uint8_t**)((uint8_t*)sys + 0x20); int cnt = *(int*)((uint8_t*)sys + 0x28); s_devName[0] = 0;
        for (int i = 0; arr && i < cnt && i < 1024; i++) { uint8_t* def = *(uint8_t**)(arr + i * 0x30); const char* nm = def ? *(const char**)(def + 0x18) : nullptr;
            if (nm && !strncmp(nm, "RS_", 3) && MissionStateOf(sys, nm) == 1) { snprintf(s_devName, sizeof s_devName, "%s", nm); break; } }
        if (!s_devName[0]) { Log("dev: no Chaos Squad mission is under way"); return; }
    }
    Log("dev: completing %s (state %d)", s_devName, MissionStateOf(sys, s_devName));
    // the game's own entry (hooked), as when the mission is played to its end
    ((Complete_t)((uint8_t*)g_exe + kCompleteMission))(sys, s_devName, false); ((void (*)(void*, const char*))((uint8_t*)g_exe + kSaveMissionState))(sys, s_devName);
    Log("dev: %s state now %d", s_devName, MissionStateOf(sys, s_devName));
}
static void DevDumpJob(void*) {      // the mission's definition: 0x400 bytes as dwords, to find its reward fields
    uint8_t* sys = *(uint8_t**)((uint8_t*)g_exe + 0x41fb948); uint8_t* arr = sys ? *(uint8_t**)(sys + 0x20) : nullptr; int cnt = sys ? *(int*)(sys + 0x28) : 0;
    for (int i = 0; i < cnt; i++) { uint8_t* def = *(uint8_t**)(arr + i * 0x30); const char* nm = def ? *(const char**)(def + 0x18) : nullptr;
        if (!nm || strcmp(nm, s_devName)) continue;
        Log("dev: %s definition at %p", nm, (void*)def);
        for (int o = 0; o < 0x400; o += 32) { uint32_t* w = (uint32_t*)(def + o); Log("dev:   +%03x %08x %08x %08x %08x %08x %08x %08x %08x", o, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]); }
        return; }
    Log("dev: no mission %s", s_devName);
}
static void DevStateJob(void*) { void* sys = *(void**)((uint8_t*)g_exe + 0x41fb948); if (sys) Log("dev: %s state %d", s_devName, MissionStateOf(sys, s_devName)); }
void FastForwardDev(const char* a, const char* b) {
    if (a && !strcmp(a, "note") && b) { Note(SavesProfileOn(), b); return; }
    if (a && !strcmp(a, "title") && b) { extern bool MissionTitle(const char*, char*, size_t); char t[96]; MissionTitle(b, t, sizeof t); Log("dev: %s is shown as \"%s\"", b, t); return; }
    if (a && !strcmp(a, "complete") && b) { snprintf(s_devName, sizeof s_devName, "%s", b); RunOnGameThread(DevCompleteJob, nullptr); return; }
    if (a && !strcmp(a, "dump") && b) { snprintf(s_devName, sizeof s_devName, "%s", b); RunOnGameThread(DevDumpJob, nullptr); return; }
    if (a && !strcmp(a, "state") && b) { snprintf(s_devName, sizeof s_devName, "%s", b); RunOnGameThread(DevStateJob, nullptr); return; }
    static char v[256][64]; int n = ReadRecords(SavesProfileOn(), v, 256); Log("dev: %d noted mission(s) for the %s character", n, SavesProfileOn() ? "multiplayer" : "story");
    for (int i = 0; i < n; i++) Log("dev:   %s", v[i]);
}
#endif
