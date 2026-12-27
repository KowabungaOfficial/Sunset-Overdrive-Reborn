// Chaos Squad matches (mod 1.9).
//
// The PC game still has the whole Chaos Squad mode: GameManagerRiotSquad (vtable 0x24c0278), its riot missions and
// areas, and every Chaos Squad screen. What it lacks is the start: on Xbox One a dedicated server set the game mode
// and the areas. The mod does that on the host:
//
// 1. The game mode is [0x12a70f0() + 0x260] (0 story, 1 Chaos Squad). When a world loads, 0x12a9fd0 makes the game
//    manager actor for the mode (GameManagerCampaign or GameManagerRiotSquad); loading a save sets the mode back to 0
//    just before. The mod sets it to 1 there in a Chaos Squad game, so the riot manager is made instead of the story's.
// 2. The riot manager's start (0x55f650) picks the first area in the game state's area list (field 13, +0x4f4; read
//    with 0x12a3240). The list comes from 0x32b090(load system), which picks the areas for the world's phase (load
//    system +0x19c: 0 HorrorNight, 1 Area1, 2 Area1..4 and the DLC areas) only once the game state's level (+0x48) is
//    the city. At world load that is not so yet, so the list stays empty and the riot manager starts nothing. Once the
//    world is in, the mod runs 0x32b090 again (or, if that gives nothing, sets the areas of the world's phase itself
//    with 0x12a49d0 and sends them with 0x12a4ea0), then runs the riot manager's start again. The riot manager takes
//    over: it sends the squad to the area and starts its missions (MissionState via [0x41fb948] vtable +0xd8).
// 3. While a Chaos Squad match is on, the game's saves go to SunsetOverdriveReborn\ChaosSquadSaves, so the match
//    never changes the player's story save.
// 4. Once the match has started, the host's hero is sent to the match's area (the riot manager's own spawn place for
//    the host's player), with the loading screen that waits for the world there.
// 5. Friends: their game makes its own game manager from its own game mode, so their mod sets the mode too when it
//    loads the host's world. Their load streams in the city around the host's hero (the game would wait forever for
//    zones it never asked for), and their hero appears beside the host's (the riot manager's spawn place is somewhere
//    their game has not streamed in: the hero fell through the world and came back at the same place again and again).
#include "common.h"
#include "MinHook.h"
#include <math.h>

static uint8_t* B() { return (uint8_t*)g_exe; }
static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi; if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (uint8_t*)p + n <= (uint8_t*)mi.BaseAddress + mi.RegionSize;
}
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = B() + rva; if (!Readable(p, strlen(hex) / 2)) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
static const uint32_t kGameInfo = 0x12a70f0, kGameMode = 0x12aa140, kGameManager = 0x12aa0d0, kSpawnManager = 0x12a9fd0,
    kGameState = 0x12a3230, kAreaList = 0x12a3240, kSetAreas = 0x12a49d0, kSendAreas = 0x12a4ea0, kPickAreas = 0x32b090,
    kRiotStart = 0x55f650, kRiotVtbl = 0x24c0278, kFocus = 0x1258230, kMapFind = 0x287440, kStartPlaceCall = 0x125ddca,
    kRiotSpawnPt = 0x559160, kSpawnAllCall = 0x1290410, kSpawnAnswerCall = 0x12aace7;

static volatile LONG s_match = 0;          // this world was made as a Chaos Squad match
static uint8_t* s_loadSys = nullptr;       // the load system 0x32b090 last ran for
static ULONGLONG s_since = 0;              // when the match's world was made
static int s_tries = 0;
// The riot was started in this match's first world. The game loads a new world itself within a match (a trap defense
// mission such as RS_A1_DEFEND_GUMBO has its own: "Traps will take damage from OD" on its loading screen), and there the
// riot is the game's: starting it again (with the match's missions set back to not started) threw the squad out of the
// mission it had voted for, back to the first area's mission, and a friend loading into the mission stayed on the
// loading screen for good. Cleared when the match is over (the title screen, or a world that is not a match).
static volatile LONG s_riotStarted = 0;
static bool s_ok = false;

int LinkRole(); int LinkHostGameType(); bool InWorld(); bool OnlineInFriendsGame();
void SavesSetChaos(bool on);
// A Chaos Squad match: hosting one (Multiplayer: Host a: Chaos Squad), or loading the world of a host who hosts one.
// The game state (areas, missions) comes from the host over the network, but the game mode does not: a guest's game
// makes its game manager from its own mode, so a guest's mod sets it too, for the host's world only (a split screen
// player loads their own save first, which stays a story world).
bool OnlineInFriendsGame();
bool ChaosWanted() {
    int r = LinkRole();
    return s_ok && ((r == 1 && cfg.gameType == 2) || (r >= 2 && LinkHostGameType() == 2 && OnlineInFriendsGame()));
}
bool ChaosMatch() { return s_match != 0; }

typedef void* (*Spawn_t)(void*, void*); static Spawn_t o_Spawn;
static void* Hook_Spawn(void* a, void* b) {
    bool want = ChaosWanted();
    uint8_t* gi = ((uint8_t* (*)())(B() + kGameInfo))();
    if (want && Readable(gi, 0x270)) *(int*)(gi + 0x260) = 1;
    InterlockedExchange(&s_match, want ? 1 : 0); s_since = GetTickCount64(); s_tries = 0; if (!want) InterlockedExchange(&s_riotStarted, 0);
    SavesSetChaos(want);
    if (want) Log("Chaos Squad: this world is a Chaos Squad match (%s)", LinkRole() == 1 ? "you host it" : "the host's match");
    void* r = o_Spawn(a, b);
    if (LinkRole() >= 2) Log("Chaos Squad: a world loaded in a friend's game (game mode %d, host's kind of game %d)", ((int (*)())(B() + kGameMode))(), LinkHostGameType());
    return r;
}
typedef void (*Pick_t)(uint8_t*); static Pick_t o_Pick;
// The world streams the city around a focus (0x1258230): by the game state's mode (+0x610, replicated from the host)
// the local player's hero (0), an actor (1, +0x608) or a place (2, +0x5f8). A Chaos Squad host never sets it, so it stays
// 0, and a friend's game that loads the host's world has no hero of its own yet: no focus, nothing streams, and the load
// waits for the city around the host forever (world load state 12, 0x1261d92). Until this player's hero is there, the
// focus is the host's hero.
typedef bool (*Focus_t)(void*, float*); static Focus_t o_Focus;
bool CoopOtherHeroPos(float* xyz); bool LinkHostPos(float* xyz); bool CoopMyHeroPos(float* xyz);
// The host's hero where the host's game says it is, when it has a place: while the host's own world loads, its new hero
// is at the middle of the map (0 -98 1, falling, until the game moves it to its start place a few seconds later), and
// friends whose worlds loaded around that waited 23 s at load step 12 for parts of the city that are not there.
static bool Placed(const float* p) { return !(fabsf(p[0]) < 4.0f && fabsf(p[2]) < 4.0f); }
static bool HostAt(float* p) { return LinkHostPos(p) && Placed(p); }
static bool OtherAt(float* p) { return CoopOtherHeroPos(p) && Placed(p); }
// The place a world load streams in first: 0x125dd20 takes it from the load system's start places (a map at +0x17400,
// looked up with 0x287440 by +0x18350), and the load then waits (state 12) for every zone the game state wants, which
// in a friend's game are the zones around the host. In a Chaos Squad match the start place is not the host's, so the
// zones around the host are never asked for and the friend's load never ends: there the start place is the host's hero.
// In a story game the start place is where the host's world load began; once the host's hero has moved away from it
// (a fight, a fall: an idle host gets knocked about), a friend's load waited at the loading screen until the host's hero
// came back to life somewhere (mod 2.13). There too the start place is the host's hero, where the host's game says it is.
bool ChaosWanted();
typedef void* (*MapFind_t)(void*, uint32_t); static MapFind_t o_MapFind;
static float s_startAt[3];
static void* Hook_MapFind(void* map, uint32_t key) {
    void* r = o_MapFind(map, key);
    if ((uint8_t*)__builtin_return_address(0) == B() + kStartPlaceCall + 5) { extern void HexSwitches(); HexSwitches(); }
    if ((uint8_t*)__builtin_return_address(0) == B() + kStartPlaceCall + 5 && LinkRole() >= 2 && (ChaosWanted() || OnlineInFriendsGame()) && HostAt(s_startAt)) {
        const float* was = (const float*)r; bool ok = was && Readable(was, 12);
        Log("%s: the world loads around the host's hero (%.0f %.0f %.0f; the game's start place %.0f %.0f %.0f)", ChaosWanted() ? "Chaos Squad" : "Multiplayer",
            s_startAt[0], s_startAt[1], s_startAt[2], ok ? was[0] : 0, ok ? was[1] : 0, ok ? was[2] : 0);
        return s_startAt;
    }
    return r;
}
// Where a hero appears: the riot game manager's spawn point (vtable slot 17, 0x559160) is a spawn place in the match's
// area, which a friend's game has not streamed in (it streams around the host), so a friend's hero appeared over
// nothing, fell, and came back at the same place again and again. In a match the host answers a friend's "spawn me"
// request (0x12aac10, call at 0x12aace7) with a place beside the host's hero (the host's own hero is alive then, so a
// request for the host's own hero after it died keeps the game's choice); a friend's game making its own hero: below.
typedef void* (*SpawnPt_t)(void*, void*, float*, void*, void*, void*); static SpawnPt_t o_SpawnPt;
// Whether a player record (the spawn point's fifth argument, from 0x12a7100(player ID)) is this PC's own player
// (0x12a8f50 gives the first local player's ID from the local player list at 0x3539700).
static bool OwnPlayer(void* info) {
    alignas(16) uint32_t id[16] = {};
    uint32_t* p = ((uint32_t* (*)(void*, void*))(B() + 0x12a8f50))(B() + 0x3539700, id);
    return p && info && ((void* (*)(uint32_t))(B() + 0x12a7100))(*p) == info;
}
static void* Hook_SpawnPt(void* gm, void* a, float* m, void* c, void* d, void* e) {
    void* r = o_SpawnPt(gm, a, m, c, d, e);
    uint8_t* ret = (uint8_t*)__builtin_return_address(0); float at[3];
    bool hostAnswer = ret == B() + kSpawnAnswerCall + 7 && LinkRole() == 1 && !OwnPlayer(d) && CoopMyHeroPos(at);
    if (s_match && m && hostAnswer) {
        float yaw = (float)(GetTickCount64() % 628) / 100.0f;      // somewhere on a 2 m circle round the host
        m[12] = at[0] + 2.0f * cosf(yaw); m[13] = at[1] + 0.5f; m[14] = at[2] + 2.0f * sinf(yaw);
        Log("Chaos Squad: a friend's hero appears beside the host's (%.0f %.0f %.0f)", m[12], m[13], m[14]);
    }
    return r;
}
// The spawn place does not decide where this player's hero appears, though: the hero is made (0x1290160: the hero system,
// the player's ID, a handle to the spawn place, a matrix, a flag) at the spawn place when the handle leads to one in this
// game's world (0x12543c0), else at the matrix, which for a new hero is the identity: the middle of the map, under the
// city. A friend who joined a match some minutes in (the riot's spawn places then are away from the host, in areas a
// friend's game has not streamed) got a hero there that fell and died, asked to spawn again, got the same, and so on,
// about 10 heroes a second, until the game crashed (Sunset.exe+0x17f09c8, reading 8) some seconds later. In a friend's
// match a hero that would be made at the middle of the map with no spawn place here is made beside the host's hero (in
// a story world the game itself moves a new hero to its place afterwards).
typedef void* (*MakeHero_t)(void*, uint32_t, uint64_t, const float*, uint8_t); static MakeHero_t o_MakeHero;
static const uint32_t kMakeHero = 0x1290160, kResolveHandle = 0x12543c0;
static bool NearMiddle(const float* m) { return fabsf(m[12]) < 4.0f && fabsf(m[13]) < 4.0f && fabsf(m[14]) < 4.0f; }
static void* Hook_MakeHero(void* hs, uint32_t id, uint64_t place, const float* m, uint8_t flag) {
    float at[3]; bool friends = LinkRole() >= 2 && s_match && m && Readable(m, 64);
    uint64_t h = place; uint8_t* there = friends && h ? ((uint8_t* (*)(uint64_t*))(B() + kResolveHandle))(&h) : nullptr;
    const float* pm = there && Readable(there, 8) ? *(const float**)there : nullptr; if (pm && !Readable(pm, 64)) pm = nullptr;
#ifdef SOR_DEV
    Log("dev: make a hero for player %u (spawn place %s%s, matrix at %.0f %.0f %.0f)", id, !place ? "none" : there ? "here" : "not in this world",
        pm && NearMiddle(pm) ? " at the middle of the map" : "", m ? m[12] : 0, m ? m[13] : 0, m ? m[14] : 0);
#endif
    if (friends) {
        bool middle = there ? (pm && NearMiddle(pm)) : NearMiddle(m);
        if (middle && (HostAt(at) || OtherAt(at))) {
            alignas(16) float mm[16]; memcpy(mm, m, sizeof mm);
            float yaw = (float)(GetTickCount64() % 628) / 100.0f;
            mm[12] = at[0] + 2.0f * cosf(yaw); mm[13] = at[1] + 0.5f; mm[14] = at[2] + 2.0f * sinf(yaw);
            static ULONGLONG shown = 0; static int quiet = 0; ULONGLONG now = GetTickCount64();
            if (now - shown > 5000) { Log("Multiplayer: this player's hero had no place in this game's world (the middle of the map): it appears beside the host's hero (%.0f %.0f %.0f)%s",
                                          mm[12], mm[13], mm[14], quiet ? " (and more times since the last note)" : ""); shown = now; quiet = 0; } else quiet++;
            return o_MakeHero(hs, id, 0, mm, flag);
        }
    }
    return o_MakeHero(hs, id, place, m, flag);
}
// A Chaos Squad match moves to its next area with a new world load. In a friend's game the focus then was the host's hero
// as this game has it, which had not been placed yet (it stays at 0 0 1 until the world is in): the city streamed round
// the middle of the map and the load waited for the zones round the host for ever (a loading screen that never ended).
// While this player has no hero, a focus far from the host (or none) is the host's hero where the host's game says it is.
static bool Hook_Focus(void* self, float* out) {
    bool got = o_Focus(self, out);
    if (LinkRole() < 2 || !OnlineInFriendsGame()) return got;
    float host[3], mine[3];
#ifdef SOR_DEV
    {   static ULONGLONG dl = 0; ULONGLONG t = GetTickCount64();
        if (t - dl > 5000) { dl = t; float h[3] = {}, me[3] = {}, o[3] = {}; bool hp = LinkHostPos(h), mp = CoopMyHeroPos(me), op = CoopOtherHeroPos(o);
            Log("dev: focus: game %d (%.0f %.0f %.0f), host told %d (%.0f %.0f %.0f), my hero %d (%.0f %.0f %.0f), other hero %d (%.0f %.0f %.0f), mode %d",
                got, got ? out[0] : 0, got ? out[1] : 0, got ? out[2] : 0, hp, h[0], h[1], h[2], mp, me[0], me[1], me[2], op, o[0], o[1], o[2],
                Readable((uint8_t*)self + 0x610, 4) ? *(int*)((uint8_t*)self + 0x610) : -1); } }
#endif
    if (got && !HostAt(host)) return true;
    if (got) { float dx = out[0] - host[0], dz = out[2] - host[2]; if (dx * dx + dz * dz < 200.0f * 200.0f || CoopMyHeroPos(mine)) return true; }
    else if (!HostAt(host) && !OtherAt(host)) return false;
    memcpy(out, host, 12);
    static ULONGLONG shown = 0; ULONGLONG now = GetTickCount64();
    if (now - shown > 10000) { shown = now; Log("Multiplayer: no hero of this player's yet: the world streams around the host's hero (%.0f %.0f %.0f)", out[0], out[1], out[2]); }
    return true;
}
static void Hook_Pick(uint8_t* ls) { s_loadSys = ls; o_Pick(ls); }

static int Areas(uint32_t* first) {
    int n = 0; uint8_t* gs = ((uint8_t* (*)())(B() + kGameState))(); if (!gs) return 0;
    uint32_t* a = ((uint32_t* (*)(void*, int*))(B() + kAreaList))(gs, &n);
    if (first) *first = n > 0 && a ? a[0] : 0;
    return n;
}
// The areas of the world's phase (the game's own table at 0x3140f38: lists of names, counts at 0x3140f50).
static void SetAreasOfPhase() {
    uint8_t* gs = ((uint8_t* (*)())(B() + kGameState))(); if (!gs) return;
    int phase = s_loadSys && Readable(s_loadSys + 0x19c, 4) ? *(int*)(s_loadSys + 0x19c) : 2;
    if (phase < 0 || phase > 2) phase = 2;
    static const char* const kPhase[3][4] = { { "HorrorNight" }, { "Area1" }, { "Area1", "Area2", "Area3", "Area4" } };
    static const int kCount[3] = { 1, 1, 4 };
    ((void (*)(void*, const char* const*, int))(B() + kSetAreas))(gs, kPhase[phase], kCount[phase]);
    ((void (*)(void*, const char* const*, int))(B() + kSendAreas))(gs, kPhase[phase], kCount[phase]);
    Log("Chaos Squad: areas of world phase %d set (%d)", phase, kCount[phase]);
}
// The match's start place for this PC's player: the riot game manager's own choice (its spawn point, slot 17, for the
// local player: a spawn place in the match's area), called the way the hero system calls it (0x12902f0).
bool CoopWarpMe(const float* at);
static bool AreaStart(uint8_t* gm, float* at) {
    alignas(16) uint32_t id[16] = {};
    uint32_t* p = ((uint32_t* (*)(void*, void*))(B() + 0x12a8f50))(B() + 0x3539700, id);
    void* info = p ? ((void* (*)(uint32_t))(B() + 0x12a7100))(*p) : nullptr; if (!info) return false;
    alignas(16) uint64_t handle[4] = {}; alignas(16) float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    o_SpawnPt(gm, handle, m, nullptr, info, nullptr);
    if (!isfinite(m[12]) || !isfinite(m[13]) || !isfinite(m[14]) || (m[12] == 0 && m[13] == 0 && m[14] == 0)) return false;
    at[0] = m[12]; at[1] = m[13]; at[2] = m[14]; return true;
}
// The riot starts a mission only if the mission system has it not started (0x55fd2b: state 0, else nothing happens, and
// the match waits with no mission up). Chaos Squad missions left started or done in the world's mission states (a save
// from an earlier version, or from a match before 2.13 that went into the story) were picked at random and never came
// up. The match's mission states stay out of every save (saves.cpp), so before the riot starts, its missions are set
// back to not started (the mission system at 0x39e5bd0: its list at +0x20, 0x30 bytes a mission, the name at
// [entry]+0x18; the states the game reads, 0x1241140: the array behind the pointer at +0x4d698, one int a mission).
static void ResetRiotMissions() {
    uint8_t* sys = *(uint8_t**)(B() + 0x41fb948); if (!sys) return;
    uint8_t* list = *(uint8_t**)(sys + 0x20); int cnt = *(int*)(sys + 0x28);
    int** live = *(int***)(sys + 0x4d698); int* st = live ? *live : nullptr;
    if (!list || !st || cnt <= 0 || cnt > 1024) return;
    int n = 0;
    for (int i = 0; i < cnt; i++) {
        uint8_t* def = *(uint8_t**)(list + i * 0x30); const char* nm = def ? *(const char**)(def + 0x18) : nullptr;
        if (!nm || (strncmp(nm, "RS_", 3) && strncmp(nm, "CS_", 3)) || !st[i]) continue;
        st[i] = 0; n++;
    }
    if (n) Log("Chaos Squad: %d Chaos Squad mission(s) were left started or done in this world: set back to not started, so the riot can start them", n);
}
// A Chaos Squad mission is under way (its state 1) in the world's mission states.
static bool RiotMissionUnderWay() {
    uint8_t* sys = *(uint8_t**)(B() + 0x41fb948); if (!sys) return false;
    uint8_t* list = *(uint8_t**)(sys + 0x20); int cnt = *(int*)(sys + 0x28);
    int** live = *(int***)(sys + 0x4d698); int* st = live ? *live : nullptr;
    if (!list || !st || cnt <= 0 || cnt > 1024) return false;
    for (int i = 0; i < cnt; i++) {
        uint8_t* def = *(uint8_t**)(list + i * 0x30); const char* nm = def ? *(const char**)(def + 0x18) : nullptr;
        if (nm && (!strncmp(nm, "RS_", 3) || !strncmp(nm, "CS_", 3)) && st[i] == 1) return true;
    }
    return false;
}
static int s_sendSquad = 0;        // ticks left before the host's hero is sent to the match's area
// Game thread, every tick: once the host's world is in, give the riot manager its areas and start it.
void ChaosTick() {
    if (s_sendSquad && s_match && LinkRole() == 1 && InWorld() && --s_sendSquad == 0) {
        uint8_t* gm = ((uint8_t* (*)())(B() + kGameManager))(); float at[3];
        if (gm && *(uintptr_t*)gm == (uintptr_t)(B() + kRiotVtbl) && o_SpawnPt && AreaStart(gm, at) && CoopWarpMe(at))
            Log("Chaos Squad: the host goes to the match's area (%.0f %.0f %.0f); friends appear beside the host", at[0], at[1], at[2]);
        else Log("Chaos Squad: the match's start place was not found: the host stays where the save was");
    }
    if (!s_match || LinkRole() != 1 || s_tries >= 5 || !InWorld()) return;
    ULONGLONG now = GetTickCount64(); if (now - s_since < 4000u + 3000u * s_tries) return;
    uint8_t* gm = ((uint8_t* (*)())(B() + kGameManager))();
    if (!gm || *(uintptr_t*)gm != (uintptr_t)(B() + kRiotVtbl)) { if (++s_tries == 5) Log("Chaos Squad: the Chaos Squad game manager is not there"); return; }
    if (*(uint32_t*)(gm + 0xa8)) { s_tries = 5; if (!s_riotStarted) s_sendSquad = 60; InterlockedExchange(&s_riotStarted, 1); return; }      // its area mission is on
    if (s_riotStarted) {          // a later world of the same match: the game's own (see s_riotStarted)
        if (RiotMissionUnderWay()) { s_tries = 5; Log("Chaos Squad: the match goes on in this world (a Chaos Squad mission is under way): the riot is the game's"); return; }
        if (now - s_since < 20000) return;
        Log("Chaos Squad: the game did not go on with the match in this world: the riot starts again");
    }
    s_tries++;
    uint32_t first = 0;
    if (!Areas(&first) && s_loadSys) o_Pick(s_loadSys);
    if (!Areas(&first)) SetAreasOfPhase();
    int n = Areas(&first);
    ResetRiotMissions();
    ((void (*)(void*))(B() + kRiotStart))(gm);
    Log("Chaos Squad: match started (%d area(s), first %08x, area mission %08x)", n, first, *(uint32_t*)(gm + 0xa8));
    if (*(uint32_t*)(gm + 0xa8)) { s_tries = 5; if (!s_riotStarted) s_sendSquad = 60; InterlockedExchange(&s_riotStarted, 1); }
}

// A round's end: after its last mission (Night Defense) the riot shows the personal rewards and the vote to continue,
// starts the next round's first mission (its state becomes 1) and the host's game loads a new world. The new riot
// manager there found that mission started, started nothing (0x55fd2b), and the mod took the started mission for a
// match going on in its own world (Defend Gumbo's): the second round never had a mission up. The world after the vote
// to continue is the round's first world: its riot is started as the match's first world's is (its missions set back).
void ChaosRoundEnd() {
    if (s_match && InterlockedExchange(&s_riotStarted, 0)) Log("Chaos Squad: the round is over (the vote to continue): the next round's world starts its riot as the first did");
}
// The title screen: any match is over (its saves stop going to ChaosSquadSaves before a story save is loaded).
void ChaosTitle() {
    if (InterlockedExchange(&s_match, 0)) Log("Chaos Squad: back on the title screen, the match is over");
    InterlockedExchange(&s_riotStarted, 0);
    SavesSetChaos(false);
}
// ------------------------------------------------------------ Names on the Chaos Squad screens
// The Chaos Squad screens (the score after a mission, PopupRiotObjectiveCompleteUI, and the others that list players)
// name each player with a gamer tag: inline at +0x48 of the player's profile object (the object of the handle at the
// player object's +0x10), read with 0x4dd3f0 (8 callers, all on those screens). The Xbox One servers filled it in; on
// PC nobody does, so every player showed the same leftover name ("jaumeUSA"). The mod names this PC's player with the
// name it is shown with everywhere else, and another player too when there is one other player in the game. With more
// players the others keep the game's name: their profile actors have no world ID (0x17f0990 gives 0) and no place, so
// the mod cannot tell whose they are yet.
static const uint32_t kGamerTag = 0x4dd3f0, kLookup = 0x198bf80, kPlayerList = 0x3539700, kLocalPlayer = 0x12a8f50;
typedef const char* (*GamerTag_t)(void*, uint8_t*); static GamerTag_t o_GamerTag;
static uint8_t* Lookup(uint32_t h) { return h ? ((uint8_t* (*)(uint32_t*))(B() + kLookup))(&h) : nullptr; }
static uint8_t* MyProfile() {
    alignas(16) uint32_t id[16] = {};
    uint32_t* p = ((uint32_t* (*)(void*, void*))(B() + kLocalPlayer))(B() + kPlayerList, id);
    uint8_t* player = p ? Lookup(*p) : nullptr;
    return player && ReadableSoon(player + 0x10, 4) ? Lookup(*(uint32_t*)(player + 0x10)) : nullptr;
}
const char* LinkMyName(); const char* LinkOnlyOtherName(); const char* PlayerDisplayName();
static const char* Hook_GamerTag(void* sys, uint8_t* profile) {
    const char* r = o_GamerTag(sys, profile);
    if (!profile) return r;
    const char* name = nullptr; bool mine = profile == MyProfile();
    if (mine) { name = LinkRole() ? LinkMyName() : nullptr; if (!name) name = PlayerDisplayName(); }
    else if (LinkRole()) name = LinkOnlyOtherName();
#ifdef SOR_DEV
    { static int said = 0; if (said < 12) { said++; Log("dev: gamer tag for profile %p (from +0x%llx): the game says \"%s\", shown as \"%s\"%s", profile,
        (unsigned long long)((uint8_t*)__builtin_return_address(0) - B()), r ? r : "", name ? name : "", mine ? " (this PC's player)" : ""); } }
#endif
    if (!name || !*name) return r;
    static char ring[16][40]; static unsigned k; char* out = ring[k++ & 15]; snprintf(out, 40, "%s", name); return out;
}
void InstallChaos() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    if (!Matches(kSpawnManager, "48895c2410574883ec50488bfa488bd9") || !Matches(kPickAreas, "488bc4574154415541564157") ||
        !Matches(kSetAreas, "48895c2408") || !Matches(kSendAreas, "48895c2418") ||
        *(uint32_t*)(B() + 0x55f6cd) != 0x0104808b) { Log("Chaos Squad: game code not as expected, Chaos Squad matches are off"); return; }
    if (MH_CreateHook(B() + kSpawnManager, (void*)Hook_Spawn, (void**)&o_Spawn) != MH_OK || MH_EnableHook(B() + kSpawnManager) != MH_OK ||
        MH_CreateHook(B() + kPickAreas, (void*)Hook_Pick, (void**)&o_Pick) != MH_OK || MH_EnableHook(B() + kPickAreas) != MH_OK) { Log("Chaos Squad: could not hook the game"); return; }
    if (Matches(kFocus, "48895c240857" "4883ec20488bdae8") && MH_CreateHook(B() + kFocus, (void*)Hook_Focus, (void**)&o_Focus) == MH_OK) MH_EnableHook(B() + kFocus);
    else Log("Chaos Squad: the world's streaming focus is not as expected: friends may wait on the loading screen");
    if (B()[kStartPlaceCall] == 0xe8 && *(int32_t*)(B() + kStartPlaceCall + 1) == (int32_t)(kMapFind - (kStartPlaceCall + 5)) &&
        MH_CreateHook(B() + kMapFind, (void*)Hook_MapFind, (void**)&o_MapFind) == MH_OK) MH_EnableHook(B() + kMapFind);
    else Log("Chaos Squad: the world's start place is not as expected: friends may wait on the loading screen");
    if (Matches(kRiotSpawnPt, "48895c24104c894c2420") && Matches(kSpawnAllCall, "ff9788000000") && Matches(kSpawnAnswerCall, "41ff9288000000") &&
        MH_CreateHook(B() + kRiotSpawnPt, (void*)Hook_SpawnPt, (void**)&o_SpawnPt) == MH_OK) MH_EnableHook(B() + kRiotSpawnPt);
    else Log("Chaos Squad: the spawn code is not as expected: friends' heroes appear where the game puts them");
    if (Matches(kMakeHero, "4c89442418895424105553564156488d") && Matches(kResolveHandle, "40534883ec20488b01488bd94885c074") &&
        MH_CreateHook(B() + kMakeHero, (void*)Hook_MakeHero, (void**)&o_MakeHero) == MH_OK) MH_EnableHook(B() + kMakeHero);
    else Log("Chaos Squad: the hero code is not as expected: a friend's hero may be made under the city when the match is some minutes in");
    if (Matches(kGamerTag, "33c9488d42484885d2480f44c1c3") && MH_CreateHook(B() + kGamerTag, (void*)Hook_GamerTag, (void**)&o_GamerTag) == MH_OK) MH_EnableHook(B() + kGamerTag);
    else Log("Chaos Squad: the gamer tag code is not as expected: the Chaos Squad screens show the game's own names");
    s_ok = true; Log("Chaos Squad: matches ready");
}
