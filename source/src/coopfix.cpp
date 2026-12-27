// Story co-op, what a friend's game sees of the host's world (issue #59).
//
// Collectables: a collectable (Fizzie balloon, camera, shoe, ...) shows only when the story mission that unlocks its kind
// is done, and the game asks this player's OWN story for that (the mission system 0x39e5bd0 keeps two tables of mission
// states: its own story's at +0x58, and the one behind the pointer at +0x4d698, which in a friend's game follows the
// host's). A friend whose story was behind the host's saw none of them, or not all, while the host saw them. In a
// friend's game a kind counts as unlocked when either story has it. (0x30ca50: "is this collectable's kind still
// locked": the mission's CRC at +0x160 of the component, an objective of it at +0x164.)
#include "common.h"
#include "MinHook.h"
#include <math.h>

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
int LinkRole(); bool ChaosMatch(); bool OnlineInFriendsGame();
static const uint32_t kMissions = 0x39e5bd0, kMissionFind = 0x1240f90, kLiveState = 0x1241140, kFindObjective = 0x1240950,
    kLiveObjective = 0x1241560, kLocked = 0x30ca50;
typedef bool (*Locked_t)(void* comp); static Locked_t o_Locked;
static bool Hook_Locked(void* comp) {
    if (!o_Locked(comp)) return false;
    if (LinkRole() != 3 || ChaosMatch()) return true;
    void* sys = Base() + kMissions; uint32_t mission = *(uint32_t*)((uint8_t*)comp + 0x160), objective = *(uint32_t*)((uint8_t*)comp + 0x164);
    int idx = -1; ((void* (*)(void*, int*, uint32_t))(Base() + kMissionFind))(sys, &idx, mission);
    if (idx < 0) return true;
    if (((int (*)(void*, int))(Base() + kLiveState))(sys, idx) == 2) return false;          // done in the host's story
    int part = -1, obj = -1;
    if (((bool (*)(void*, uint32_t, uint32_t, int*, int*))(Base() + kFindObjective))(sys, mission, objective, &part, &obj) &&
        ((int (*)(void*, int, int))(Base() + kLiveObjective))(sys, idx, obj) == 2) return false;
    return true;
}
bool CollectLocked(void* comp, bool* own) { if (!o_Locked) return false; if (own) *own = o_Locked(comp); return Hook_Locked(comp); }

// The city's versions. Some hexes of the city come twice, one version before a mission and one after it (Hex_429 and
// Hex_429_Old at Tidalwave ...), and the game state (+0x578, one switch per hex, sent by the host) says which one is on.
// In play the game takes the switches over all the time (0x12598c0: bit 0 of a hex's flags), but not when a world load
// makes its list of parts to wait for (0x125dd20): there every version counts as on. The host's game had long dropped
// the version that is off, a friend's load asked for it and waited for it for good: a black or loading screen near such
// a hex, and "joining the host's game again" over and over. So in a friend's game the list is made with the host's
// switches (HexSwitches, called where the load picks its place), and a load whose list was made before the switches came
// is started over (the way the game does it when the overlay groups change: +0x18354).
//
// What is left: the load asks for the hexes within the load distance of the host's hero, and the host's hero may have
// moved on since. When nothing more comes and only a few far hexes are missing, the load goes on without them: they are
// let go the way the game drops a hex in play (0x1261700), and the game brings them in by itself once this player is
// near and the host's game has them.
static const uint32_t kWorld = 0x3adef80, kHexAt = 0x1258e80, kDropZone = 0x125d680, kZoneTable = 0x4284058, kGameState = 0x12a3230;
bool LinkHostPos(float* xyz);
static bool s_hexOk = false;
static uint8_t* HexAt(uint8_t* db, int i) { return ((uint8_t* (*)(uint8_t*, int))(Base() + kHexAt))(db, i); }
static bool HexDb(uint8_t*& w, uint8_t*& db, uint8_t*& gs, int& n) {
    if (!s_hexOk) return false;
    w = Base() + kWorld; db = *(uint8_t**)(w + 0x18088); gs = ((uint8_t* (*)())(Base() + kGameState))();
    n = db ? *(int*)(db + 0x58) : 0; return gs && n > 0 && n <= 1024;
}
static bool HexSwitch(uint8_t* gs, int i) { return (((uint32_t*)(gs + 0x578))[(0x3ff - i) >> 5] >> (i & 31)) & 1; }
void HexSwitches() {                        // in the load, just before the hexes are picked
    uint8_t *w, *db, *gs; int n, off = 0; if (LinkRole() < 2 || !OnlineInFriendsGame() || !HexDb(w, db, gs, n)) return;
    for (int i = 0; i < n; i++) { uint8_t* h = HexAt(db, i); if (!h) continue; bool on = HexSwitch(gs, i); if (!on) off++; h[0x66] = (uint8_t)((h[0x66] & ~1) | (on ? 1 : 0)); }
    Log("Multiplayer: the city as the host's story has it: %d of %d parts are switched off", off, n);
}
bool LoadHexesChanged() {                   // game thread, load steps 11 and 12: does the load wait for a part the host has switched off?
    uint8_t *w, *db, *gs; int n; if (LinkRole() < 2 || !OnlineInFriendsGame() || !HexDb(w, db, gs, n)) return false;
    uint32_t* on = (uint32_t*)(w + 0x18094); for (int i = 0; i < n; i++) if (((on[(0x3ff - i) >> 5] >> (i & 31)) & 1) && !HexSwitch(gs, i)) return true;
    return false;
}
void LoadStartOver() { *(uint8_t*)(Base() + kWorld + 0x18354) = 1; }
static bool ZoneMissing(uint8_t* w, uint8_t* tbl, int z) {
    if (z < 0 || z > 0xfff) return false; uint32_t bit = 1u << (z & 31); int dw = (0xfff - z) >> 5;
    if (!(((uint32_t*)(w + 0x218))[dw] & bit) || (((uint32_t*)(w + 0xe18))[dw] & bit)) return false;
    return !tbl[(size_t)(z + 3) * 8 + 2];
}
static int HexZones(uint8_t* h, int16_t* out, int max) {    // a hex's own parts: what it loads (+0x38) and their lights (+0x40)
    int n = 0; for (int q = 1; q < 3; q++) { int16_t* z = *(int16_t**)(h + 0x30 + q * 8); int k = *(int16_t*)(h + 0x58 + q * 2); for (int j = 0; z && j < k && n < max; j++) out[n++] = z[j]; } return n;
}
int LoadDropHexes(int missingZones) {       // game thread, load step 12, no zone for a while: the number of hexes let go
    uint8_t *w, *db, *gs; int n; if (!HexDb(w, db, gs, n)) return 0;
    uint8_t* tbl = *(uint8_t**)(Base() + kZoneTable); float at[3]; if (!tbl || !LinkHostPos(at)) return 0;
    uint32_t* on = (uint32_t*)(w + 0x18094); int wanted = 0, lost = 0, lostZones = 0, closest = -1, closestLost = 0; float closestD = 1e30f; static uint8_t miss[1024]; int16_t zs[64];
    for (int i = 0; i < n; i++) {
        miss[i] = 0; if (!((on[(0x3ff - i) >> 5] >> (i & 31)) & 1)) continue;
        uint8_t* h = HexAt(db, i); if (!h) continue; wanted++;
        int k = HexZones(h, zs, 64), m = 0; for (int j = 0; j < k; j++) if (ZoneMissing(w, tbl, zs[j])) m++;
        float dx = *(float*)(h + 4) - at[0], dz = *(float*)(h + 0xc) - at[2], d = dx * dx + dz * dz;
        if (m) { miss[i] = 1; lost++; lostZones += m; }
        if (d < closestD) { closestD = d; closest = i; closestLost = m; }
    }
    if (!lost || lostZones != missingZones || closest < 0 || closestLost || lost * 3 > wanted) return 0;    // not just a few far ones
    int gone = 0;
    for (int i = 0; i < n; i++) {
        if (!miss[i]) continue; uint8_t* h = HexAt(db, i); int k = HexZones(h, zs, 64); bool all = true;
        for (int j = 0; j < k; j++) {
            int z = zs[j]; ((bool (*)(uint8_t*, int))(Base() + kDropZone))(w, z);
            uint32_t bit = 1u << (z & 31); int dw = (0xfff - z) >> 5;
            if ((((uint32_t*)(w + 0x218))[dw] & bit) && !(((uint32_t*)(w + 0x818))[dw] & bit)) all = false;    // the game did not take it (busy): next time
        }
        if (!all) continue;
        on[(0x3ff - i) >> 5] &= ~(1u << (i & 31)); h[0x67] = 0; gone++;
        float dx = *(float*)(h + 4) - at[0], dz = *(float*)(h + 0xc) - at[2];
        Log("Multiplayer: a part of the city %.0f m away is not in the host's game: this world loads without it for now", sqrtf(dx * dx + dz * dz));
    }
    return gone;
}

// The black screen after the host takes on a quest. The game lays a black cover over the picture and the HUD (HUD movie
// "ShowHUDFullBlack" 0x52f9c0, "HideHUDFullBlack" 0x52f940) while the quest's cutscene makes way for the quest screen.
// A mission's script shows it on every player's PC (network message SecretFadeIn), but it goes away with the quest
// screen, which only the host has: a friend's screen stayed black, the game going on behind it. In a friend's game the
// cover is taken away once nothing of this player's own needs it.
static const uint32_t kShowBlack = 0x52f9c0, kHideBlack = 0x52f940, kHud = 0x52b7d0;
typedef void (*Black_t)(void* hud, float secs, float wait); static Black_t o_ShowBlack, o_HideBlack;
static volatile ULONGLONG s_blackAt = 0;        // the cover is on since then (0: off)
static void Hook_ShowBlack(void* hud, float secs, float wait) {
#ifdef SOR_DEV
    Log("dev: black cover ON %.2f %.2f from +0x%llx", secs, wait, (unsigned long long)((uint8_t*)__builtin_return_address(0) - Base()));
#endif
    if (!s_blackAt) s_blackAt = GetTickCount64(); o_ShowBlack(hud, secs, wait);
}
static void Hook_HideBlack(void* hud, float secs, float wait) {
#ifdef SOR_DEV
    if (s_blackAt) Log("dev: black cover OFF %.2f %.2f from +0x%llx", secs, wait, (unsigned long long)((uint8_t*)__builtin_return_address(0) - Base()));
#endif
    s_blackAt = 0; o_HideBlack(hud, secs, wait);
}
// The game's own check before it takes the cover away (0x32a920): none of its screens that sit on the cover is open
// (mission start, quest and mission result, the clothing menu, the credits).
static bool OwnScreenOnBlack() {
    uint8_t* B = Base(); struct { uint32_t get, flag; } k[] = { { 0x4ecfe0, 0x2d3 }, { 0x4eb350, 0xcc }, { 0x548450, 0x15d }, { 0x516220, 0x113 } };
    for (auto& e : k) { uint8_t* o = ((uint8_t* (*)())(B + e.get))(); if (o && o[e.flag]) return true; }
    return false;
}
void BlackTick() {                              // game thread, every tick
    ULONGLONG at = s_blackAt; if (!at || !o_HideBlack || LinkRole() != 3) return;
    extern bool InWorld(); static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (now < next) return; next = now + 200;
    if (now - at < 1200 || !InWorld() || OwnScreenOnBlack()) return;
    void* hud = ((void* (*)(int))(Base() + kHud))(0); if (!hud) return;
    Log("Multiplayer: the host is on a mission's screen: this player's black cover taken away"); Hook_HideBlack(hud, 0.5f, 0.0f);
}

#ifdef SOR_DEV
// Developer: the game's cutscenes of the newer kind (Cinematic2ManagerComponent): state +0x50 (7 playing, 8 paused), time.
struct C2Seen { uint8_t* c; int st, sig; float t; ULONGLONG at, moved; bool stuck; }; static C2Seen s_c2[8]; volatile LONG g_devCine2 = 0;
static void PauseText(char* o, size_t n) {
    uint8_t* B = Base(); snprintf(o, n, "pause asked %d, menu %d, clock %d, +98 %d, dt %.4f", B[0x41cbdc0], ((bool (*)())(B + 0x4f0340))(), *(int*)(B + 0x427cf20), B[0x427ce98], *(double*)(B + 0x427cea8));
}
void DevCine2Tick() {
    uint8_t* B = Base(); static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); bool say = InterlockedExchange(&g_devCine2, 0) != 0; if (!say && now < next) return; next = now + 100;
    extern bool InWorld(); if (!InWorld()) return;
    struct { uint8_t* arr; int n; int pad; void* a; void* b; } l = {}; ((void (*)(void*, void*, void*, void*, int))(B + 0x1814390))(B + 0x4278740, &l, B + 0x44e6c10, nullptr, 0);
    char pt[160]; PauseText(pt, sizeof pt); if (say) Log("dev: %d cutscene(s); %s", l.n, pt);
    for (int i = 0; i < l.n && i < 32; i++) {
        uint8_t* c = ((uint8_t* (*)(void*))(B + 0x198bf80))(l.arr + i * 0x10 + 8); if (!c) continue;
        int st = *(int*)(c + 0x50), sig = *(int*)(c + 0x160); float t = *(float*)(c + 0x8c);
        C2Seen* s = nullptr; for (auto& e : s_c2) if (e.c == c) { s = &e; break; }
        bool fresh = !s; if (!s) for (auto& e : s_c2) if (!e.c || now - e.at > 2000) { e = {}; e.c = c; e.st = -1; e.moved = now; s = &e; break; }
        if (!s) continue;
        uint8_t* as = *(uint8_t**)(c + 0x60); (void)as;
        if (t != s->t) { if (s->stuck) { s->stuck = false; Log("dev: cutscene2 %p moves again at %.2f (state %d, signal %d; %s)", c, t, st, sig, pt); } s->moved = now; }
        else if (!s->stuck && now - s->moved > 1000 && st == 7) { s->stuck = true; Log("dev: cutscene2 %p STANDS STILL at %.2f (state %d, signal %d, +54 %d, +4c %x, +a8 %d; %s)", c, t, st, sig, *(int*)(c + 0x54), *(uint32_t*)(c + 0x4c), c[0xa8], pt); }
        if (say || fresh || st != s->st || sig != s->sig) Log("dev: cutscene2 %p: state %d, signal %d, time %.2f, +54 %d, +4c %x, +a8 %d, %s", c, st, sig, t, *(int*)(c + 0x54), *(uint32_t*)(c + 0x4c), c[0xa8], pt);
        s->st = st; s->sig = sig; s->t = t; s->at = now;
    }
    ((void (*)(void*))(B + 0x17eb820))(&l);
}
static void* CompOf(uint8_t* actor, uint32_t type); static const uint32_t kOutfitType = 0x3afc420;
static void DressChain(char* o, size_t n) {
    void* st[16]; USHORT k = RtlCaptureStackBackTrace(2, 16, st, nullptr); size_t l = 0; o[0] = 0;
    for (USHORT i = 0; i < k && l + 12 < n; i++) { uint8_t* r = (uint8_t*)st[i]; if (r > Base() && r < Base() + 0x5000000) l += snprintf(o + l, n - l, " %x", (unsigned)(r - Base())); else l += snprintf(o + l, n - l, " -"); }
}
static void SignalSay(char* o, size_t n) {      // the signal being handled now: who sent it (class, thing), to whom
    uint8_t* B = Base(); uint8_t* rec = *(uint8_t**)(B + 0x423e8f8); o[0] = 0; if (!rec || rec == *(uint8_t**)(B + 0x423e8f0)) return;
    uint8_t* to = ((uint8_t* (*)(void*))(B + 0x198bf80))(rec); uint8_t* by = ((uint8_t* (*)(void*))(B + 0x198bf80))(rec + 8);
    float p[3] = {}; uint8_t* act = nullptr; if (by) { uint8_t* q = *(uint8_t**)(by + 8); uint8_t* t = *(uint8_t**)(B + 0x4278fd0); if (q >= t && q < t + (size_t)*(uint32_t*)(B + 0x4278fec) * 0xa0) { act = q; uint8_t* m = *(uint8_t**)q; if (m) memcpy(p, m + 0x30, 12); } }
    snprintf(o, n, " signal %x to %llx from %llx id %016llx at %.1f %.1f %.1f", *(uint32_t*)(rec + 4), to ? (unsigned long long)(*(uint8_t**)to - B) : 0, by ? (unsigned long long)(*(uint8_t**)by - B) : 0,
        act ? (unsigned long long)((uint64_t (*)(void*))(B + 0x17f0990))(act) : 0, p[0], p[1], p[2]);
}
static volatile LONG s_dressLeft = 260;
struct DressSeen { void* c; int n; }; static DressSeen s_dressSeen[256]; static int s_dressN = 0;
static bool DressSay(void* c, int most) {
    for (int i = 0; i < s_dressN; i++) if (s_dressSeen[i].c == c) return s_dressSeen[i].n++ < most;
    if (s_dressN < 256) { s_dressSeen[s_dressN].c = c; s_dressSeen[s_dressN++].n = 1; } return true;
}
static void DressPos(uint8_t* actor, float* p) { p[0] = p[1] = p[2] = 0; uint8_t* m = actor ? *(uint8_t**)actor : nullptr; if (m) memcpy(p, m + 0x30, 12); }
typedef void (*Equip_t)(uint8_t*, uint8_t*); static Equip_t o_Equip;
static void Hook_Equip(uint8_t* c, uint8_t* item) {
    if (c && item && s_dressLeft > 0 && DressSay(c, 1)) { InterlockedDecrement(&s_dressLeft); char t[240]; DressChain(t, sizeof t); float p[3]; DressPos(*(uint8_t**)(c + 8), p);
        Log("dev: dress: part %08x on %p at %.1f %.1f %.1f, thread %lu:%s", *(uint32_t*)(item + 0x10), c, p[0], p[1], p[2], GetCurrentThreadId(), t); }
    o_Equip(c, item);
}
typedef void (*DressInit_t)(uint8_t*, uint8_t*); static DressInit_t o_DressInit;
static void Hook_DressInit(uint8_t* c, uint8_t* d) {
    if (c && s_dressLeft > 0) { InterlockedDecrement(&s_dressLeft); char t[240]; DressChain(t, sizeof t); float p[3]; DressPos(*(uint8_t**)(c + 8), p); Log("dev: dress: outfit made for actor %p at %.1f %.1f %.1f:%s", *(void**)(c + 8), p[0], p[1], p[2], t); }
    o_DressInit(c, d);
}
// dev: every actor of the city's files that is switched on after its zone is in, with who did it
static volatile LONG s_onLeft = 6000;
void DevActorOn(uint8_t* a) {
    static volatile LONG netLeft = 6000; if (a && !(*(uint16_t*)(a + 8) & 0x1401) && (s_onLeft > 0 || (*(uint32_t*)(a + 0x90) != 0xffffffff && InterlockedDecrement(&netLeft) > 0))) {
        uint32_t zone = *(uint16_t*)(a + 0x10) & 0x7ff, id = *(uint32_t*)(a + 0xc) & 0xfffff; char t[240]; DressChain(t, sizeof t);
        if (CompOf(a, kOutfitType) || (id && !strstr(t, " 1824017") && !strstr(t, " 12a666a"))) { InterlockedDecrement(&s_onLeft); float p[3]; DressPos(a, p); char g[200]; g[0] = 0; if (strstr(t, " 17dfe22")) SignalSay(g, sizeof g); Log("dev: actor on: zone %u id %u net %08x flags %04x at %.1f %.1f %.1f:%s%s", zone, id, *(uint32_t*)(a + 0x90), *(uint16_t*)(a + 8), p[0], p[1], p[2], t, g); }
    }
}
// dev: a scene (Cinematic2) made: which file, where, and which actors play which roles
static void DevScene(uint8_t* d, uint8_t* r) {
    static volatile LONG left = 400; bool say = d && InterlockedDecrement(&left) >= 0; char t[700]; int k = 0; t[0] = 0;
    if (say) { int n = *(uint16_t*)(d + 0x14); uint8_t* e = d + 0x3c;
        for (int i = 0; i < n && i < 16 && k < 560; i++) { uint32_t ref = *(uint32_t*)(e + i * 8); uint8_t* a = ref ? ((uint8_t* (*)(void*))(Base() + 0x17ee710))(e + i * 8) : nullptr; float p[3] = {}; if (a) DressPos(a, p);
            k += snprintf(t + k, sizeof t - k, " [%08x role %08x %s net %x at %.1f %.1f %.1f]", ref, *(uint32_t*)(e + i * 8 + 4), a ? "is" : "NOBODY", a ? *(uint32_t*)(a + 0x90) : 0, p[0], p[1], p[2]); } }
    char c[160]; if (say) { DressChain(c, sizeof c); float p[3]; DressPos(r, p);
        Log("dev: scene %08x (%016llx %016llx) at %.1f %.1f %.1f, flags %x %x %x, %d roles given:%s;%s", *(uint32_t*)(d + 0x10), *(unsigned long long*)d, *(unsigned long long*)(d + 8), p[0], p[1], p[2], *(uint16_t*)(d + 0x34), *(uint16_t*)(d + 0x36), *(uint32_t*)(d + 0x38), *(uint16_t*)(d + 0x14), t, c); }
}
// dev: when a scene goes to a shot of its camera, and when it jumps in time
typedef void (*Shot_t)(uint8_t*, uint8_t*, uint64_t, uint64_t); static Shot_t o_Shot;
static void Hook_Shot(uint8_t* sc, uint8_t* shot, uint64_t a, uint64_t b) {
    static volatile LONG left = 300; if (sc && shot && sc[0x4c + 1] & 2 && InterlockedDecrement(&left) >= 0) { char c[160]; DressChain(c, sizeof c);
        Log("dev: scene %p shot %p: time %.3f, state %d, signal %d, flags %x, view %d, first %d, shot's own %.3f %.3f:%s", sc, shot, *(float*)(sc + 0x8c), *(int*)(sc + 0x50), *(int*)(sc + 0x160), *(uint32_t*)(sc + 0x4c), sc[0x70], sc[0x71], *(float*)(shot + 0x10), *(float*)(shot + 0x14), c); }
    o_Shot(sc, shot, a, b);
}
typedef void (*Seek_t)(uint8_t*, float*); static Seek_t o_Seek;
static void Hook_Seek(uint8_t* sc, float* to) {
    static volatile LONG left = 300; if (sc && to && InterlockedDecrement(&left) >= 0) { char c[160]; DressChain(c, sizeof c);
        Log("dev: scene %p to %.3f (%08x): time %.3f, state %d, signal %d, flags %x, view %d, first %d:%s", sc, *to, *(uint32_t*)(to + 1), *(float*)(sc + 0x8c), *(int*)(sc + 0x50), *(int*)(sc + 0x160), *(uint32_t*)(sc + 0x4c), sc[0x70], sc[0x71], c); }
    o_Seek(sc, to);
}
void DevActorOff(uint8_t* a) {
    static volatile LONG netLeft = 6000; if (a && (*(uint16_t*)(a + 8) & 0x1001) == 1 && (s_onLeft > 0 || (*(uint32_t*)(a + 0x90) != 0xffffffff && InterlockedDecrement(&netLeft) > 0))) {
        uint32_t zone = *(uint16_t*)(a + 0x10) & 0x7ff, id = *(uint32_t*)(a + 0xc) & 0xfffff; char t[240]; DressChain(t, sizeof t);
        InterlockedDecrement(&s_onLeft); float p[3]; DressPos(a, p); char g[200]; g[0] = 0; if (strstr(t, " 17dfe22")) SignalSay(g, sizeof g); Log("dev: actor off: zone %u id %u net %08x flags %04x at %.1f %.1f %.1f:%s%s", zone, id, *(uint32_t*)(a + 0x90), *(uint16_t*)(a + 8), p[0], p[1], p[2], t, g);
    }
}
// dev: the city's scripts that ask about missions: what goes on in them on each PC
typedef bool (*Emit_t)(uint8_t*, uint32_t); static Emit_t o_Emit; static volatile LONG s_emitLeft = 4000;
static bool Hook_Emit(uint8_t* node, uint32_t sig) {
    bool ok = o_Emit(node, sig); if (s_emitLeft <= 0 || !node) return ok;
    uint8_t* B = Base(); uint8_t* c = ((uint8_t* (*)(void*))(B + 0x198bf80))(node + 0x20); if (!c) return ok; uint32_t vt = (uint32_t)(*(uint8_t**)c - B);
    uint8_t* q = *(uint8_t**)(c + 8); uint8_t* t = *(uint8_t**)(B + 0x4278fd0); if (q < t || q >= t + (size_t)*(uint32_t*)(B + 0x4278fec) * 0xa0) return ok;
    uint64_t id = ((uint64_t (*)(void*))(B + 0x17f0990))(q); static const uint64_t want[] = { 0x8ad02ed32b8ddee7, 0xb86e9004f94936fd, 0x8ddcb33c4f750fb6, 0xfe4e7e078e0bc474, 0xbc5df7a376273a60, 0xb75e663578ba900d, 0x9a2642a974087115 };
    bool w = vt >= 0x270e000 && vt < 0x2710000; for (uint64_t x : want) if (x == id) w = true; if (!w) return ok;
    InterlockedDecrement(&s_emitLeft); const char* nm = nullptr; ((bool (*)(uint8_t*, const char**, uint32_t))(B + 0x17e0310))(node, &nm, 0x918d9104); char ch[200]; DressChain(ch, sizeof ch);
    Log("dev: script %016llx: %x sends %x (%s, flags %02x) mission %.40s:%.60s", (unsigned long long)id, vt, sig, ok ? "wired" : "nobody", c[0x19], nm ? nm : "-", ch); return ok;
}
typedef uint8_t* (*RegionEv_t)(void*, uint32_t, uint32_t, uint32_t); static RegionEv_t o_RegionEv, o_RegionEv2, o_RegionEv3;
static void RegionSay(const char* w, uint8_t* e) { char ch[240]; DressChain(ch, sizeof ch); uint8_t* wd = Base() + kWorld; Log("dev: region loaded event (%s) %p, role %d, world step %d, loading %u:%s", w, e, LinkRole(), *(int*)(wd + 0x1833c), wd[0x1835a], ch); }
static uint8_t* Hook_RegionEv(void* a, uint32_t b, uint32_t c, uint32_t d) { uint8_t* e = o_RegionEv(a, b, c, d); RegionSay("queued", e); return e; }
static uint8_t* Hook_RegionEv2(void* a, uint32_t b, uint32_t c, uint32_t d) { uint8_t* e = o_RegionEv2(a, b, c, d); RegionSay("new", e); return e; }
static uint8_t* Hook_RegionEv3(void* a, uint32_t b, uint32_t c, uint32_t d) { uint8_t* e = o_RegionEv3(a, b, c, d); RegionSay("made", e); return e; }
typedef void (*CheckMis_t)(uint8_t*, uint32_t, uint32_t); static CheckMis_t o_CheckMis;
static void Hook_CheckMis(uint8_t* c, uint32_t a, uint32_t b) { if (s_emitLeft > 0) { char g[200]; SignalSay(g, sizeof g); Log("dev: check mission asked:%s", g); } o_CheckMis(c, a, b); }
void DevMissions() {        // once a second: the mission states of the game this player is in, and the own ones
    static int live[512], own[512]; static bool first = true; uint8_t* B = Base(); uint8_t* cfg = *(uint8_t**)(B + 0x41fb948); if (!cfg) return; int n = *(int*)(cfg + 0x28); uint8_t* e = *(uint8_t**)(cfg + 0x20); if (!e || n <= 0 || n > 512) return;
    int** lp = *(int***)(B + 0x39e5bd0 + 0x4d698); int* l = lp ? *lp : nullptr; int* o = *(int**)(B + 0x39e5bd0 + 0x58); char t[900]; int k = 0, c = 0; t[0] = 0;
    for (int i = 0; i < n; i++) { int a = l ? l[i] : -1, b = o ? o[i] : -1; if (a != live[i] || b != own[i]) { c++; if (k < 800) k += snprintf(t + k, sizeof t - k, " %08x:%d/%d", *(uint32_t*)(e + i * 0x30 + 8), a, b); live[i] = a; own[i] = b; } }
    if (c) Log("dev: missions: %d changed (live/own)%s:%s", c, first ? ", first look" : "", t); first = false;
}
// dev "actors <name>": every thing of the city's files in memory, to compare two PCs: dev_actors_<name>.bin
void DevActors(const char* name) {
    uint8_t* B = Base(); uint8_t* t = *(uint8_t**)(B + 0x4278fd0); uint32_t n = *(uint32_t*)(B + 0x4278fec); if (!t || n > 0x100000) return;
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_actors_%s.bin", ModDir(), name); FILE* f = fopen(p, "wb"); if (!f) return; int k = 0;
    for (uint32_t i = 0; i < n; i++) { uint8_t* a = t + (size_t)i * 0xa0; if (!(*(uint16_t*)(a + 0x10) & 0x7ff) || (*(uint32_t*)(a + 0xc) & 0xfffff) != i || (*(uint16_t*)(a + 8) & 0x400)) continue;
        uint64_t id = ((uint64_t (*)(void*))(B + 0x17f0990))(a); if (!id) continue;
#pragma pack(push, 1)
        struct { uint64_t id; uint32_t net; uint16_t fl, mfl, mst, comps; float p[3]; uint32_t pad; } r = {};
#pragma pack(pop)
        r.id = id; r.net = *(uint32_t*)(a + 0x90); r.fl = *(uint16_t*)(a + 8); r.comps = *(uint16_t*)(a + 0x70); uint8_t* m = *(uint8_t**)a; if (m) { r.mfl = *(uint16_t*)(m + 0x72); r.mst = *(uint16_t*)(m + 0x70); memcpy(r.p, m + 0x30, 12); } else r.mst = 0xffff;
        fwrite(&r, sizeof r, 1, f); k++; }
    fclose(f); Log("dev: %d things of the city written to %s", k, p);
}
// dev: the state messages of the network layer, sent (0x1855880) and come in (0x18577d0)
typedef void (*StateIn_t)(uint32_t, uint8_t*, void*, void*); static StateIn_t o_StateIn; typedef void (*StateOut_t)(uint8_t*, uint8_t*); static StateOut_t o_StateOut;
struct NetCount { uint32_t net; const char* what; int n; }; static NetCount s_out[4096], s_in[4096]; static int s_outN = 0, s_inN = 0; static volatile LONG s_lostN = 0;
static void Count(NetCount* t, int& n, uint32_t net, const char* w) { for (int i = 0; i < n; i++) if (t[i].net == net && t[i].what == w) { t[i].n++; return; } if (n < 4096) { t[n].net = net; t[n].what = w; t[n++].n = 1; } }
static void Hook_StateIn(uint32_t role, uint8_t* h, void* a, void* b) {
    if (h) { uint32_t id = *(uint32_t*)h; uint8_t* r = ((uint8_t* (*)(void*))(Base() + 0x1856290))(&id); Count(s_in, s_inN, id, r ? "in" : "LOST");
        if (!r && InterlockedIncrement(&s_lostN) <= 200) Log("dev: a state message for %08x (%d bytes) finds nobody here", id, *(uint16_t*)(h + 4)); }
    o_StateIn(role, h, a, b);
}
static void Hook_StateOut(uint8_t* rep, uint8_t* msg) { if (rep) Count(s_out, s_outN, *(uint32_t*)(rep), "out"); o_StateOut(rep, msg); }
void DevNetCount() {
    int a = 0, b = 0; for (int i = 0; i < s_outN; i++) a += s_out[i].n; for (int i = 0; i < s_inN; i++) b += s_in[i].n;
    Log("dev: state messages: %d out (%d sources), %d in (%d sources), %ld for nobody", a, s_outN, b, s_inN, s_lostN);
    char l[1500]; int k = 0; for (int i = 0; i < s_outN && k < 1400; i++) if ((s_out[i].net & 0x3fff) < 0x2000) k += snprintf(l + k, sizeof l - k, " %x:%d", s_out[i].net, s_out[i].n); if (k) Log("dev: out:%s", l);
    k = 0; for (int i = 0; i < s_inN && k < 1400; i++) if ((s_in[i].net & 0x3fff) < 0x2000) k += snprintf(l + k, sizeof l - k, " %x:%d%s", s_in[i].net, s_in[i].n, s_in[i].what[0] == 'L' ? "L" : ""); if (k) Log("dev: in:%s", l);
    s_outN = s_inN = 0;
}
// dev "parts [metres]": the people near this player's hero and the parts (head, shirt, trousers) each is put together from
void DevParts(float within) {
    uint8_t* B = Base(); extern bool InWorld(); if (!InWorld()) { Log("dev: parts: not in the world"); return; }
    float at[3] = {}; bool CoopMyHeroPos(float*); CoopMyHeroPos(at);
    typedef uint8_t* (*Inst_t)(void*); Inst_t inst = (Inst_t)(B + 0x1815fe0);
    struct { uint8_t* arr; int n; int pad; void* a; void* b; } l = {}; ((void (*)(void*, void*, void*, void*, int))(B + 0x1814390))(B + 0x4278740, &l, B + 0x41d4ef0, nullptr, 0);
    int shown = 0; Log("dev: parts: %d people, my hero %.1f %.1f %.1f", l.n, at[0], at[1], at[2]);
    for (int i = 0; i < l.n; i++) {
        uint8_t* c = ((uint8_t* (*)(void*))(B + 0x198bf80))(l.arr + i * 0x10 + 8); if (!c || !ReadableSoon(c, 0x160)) continue;
        uint8_t* actor = *(uint8_t**)(c + 8); if (!actor || !ReadableSoon(actor, 0x90)) continue; uint8_t* m = *(uint8_t**)actor; if (!m || !ReadableSoon(m, 0xf0)) continue;
        float* p = (float*)(m + 0x30); float dx = p[0] - at[0], dy = p[1] - at[1], dz = p[2] - at[2], d = sqrtf(dx * dx + dy * dy + dz * dz); if (d > within) continue;
        uint32_t n = *(uint32_t*)(c + 0xec); uint8_t* sl = *(uint8_t**)(c + 0xf0); char t[900]; int k = 0, used = 0, asked = 0; t[0] = 0;
        for (uint32_t q = 0; q < n && q < 256 && sl; q++) {
            bool on = (*(uint64_t*)(c + 0xf8 + (q >> 6) * 8) >> (q & 63)) & 1; uint8_t* e = sl + q * 0x350; bool ask = (*(uint16_t*)(e + 0x348) & 0x200) != 0; if (!on && !ask) continue; used += on; asked += ask;
            uint8_t* a = inst(e), *b = inst(e + 4);
            if (k < (int)sizeof t - 80) k += snprintf(t + k, sizeof t - k, " %u:%08x%s f%x p%d %s%s", q, *(uint32_t*)(e + 0x24), ask ? "?" : "", *(uint16_t*)(e + 0x348), e[0x339], a ? "A" : "-", b ? "B" : "-");
            if (a && k < (int)sizeof t - 80) k += snprintf(t + k, sizeof t - k, "(%x %x)", *(uint16_t*)(a + 0x70), *(uint16_t*)(a + 0x72));
            if (ask && k < (int)sizeof t - 80) k += snprintf(t + k, sizeof t - k, "[wants %08x %08x %08x]", *(uint32_t*)(e + 0x30), *(uint32_t*)(e + 0x34), *(uint32_t*)(e + 0x38));
        }
        Log("dev: person %p at %.1f %.1f %.1f (%.1f m), model %x %x, flags %02x %02x %02x %02x, layers %d, slots %u, on %d, asked %d:%s", c, p[0], p[1], p[2], d, *(uint16_t*)(m + 0x70), *(uint16_t*)(m + 0x72), c[0x151], c[0x153], c[0x154], c[0x155], *(int*)(c + 0xe8), n, used, asked, t);
        { auto comp = [&](uint32_t type) -> uint8_t* { if (*(uint16_t*)(actor + 0x88)) return ((uint8_t* (*)(void*, void*))(B + 0x198b8c0))(actor + 0x80, B + type); return ((uint8_t* (*)(void*, void*))(B + 0x17ebe20))(actor + 0x58, B + type); };
          static const uint32_t tys[2] = { 0x3afc310u, 0x3afc510u }; for (uint32_t ty : tys) { uint8_t* inv = comp(ty); if (!inv) { Log("dev:   no inventory %x", ty); continue; }
              alignas(16) uint8_t it[0x400] = {}; char li[400]; int lk = 0, cnt = 0; li[0] = 0; ((void (*)(void*, void*))(B + 0x1279440))(inv, it);
              while (((bool (*)(void*))(B + 0x1272670))(it) && cnt < 64) { uint8_t* item = ((uint8_t* (*)(void*))(B + 0x1272660))(it); cnt++; uint8_t* cf = item ? ((uint8_t* (*)(void*))(B + 0x127c110))(item) : nullptr; if (lk < 380) lk += snprintf(li + lk, sizeof li - lk, " %08x", cf ? *(uint32_t*)(cf + 8) : 0); ((void (*)(void*))(B + 0x1272680))(it); }
              Log("dev:   %s: %d items, +118 %p %d, +128 %p %d:%s", ty == 0x3afc310u ? "owned" : "worn", cnt, ty == 0x3afc510u ? *(void**)(inv + 0x118) : nullptr, ty == 0x3afc510u ? *(int*)(inv + 0x120) : 0, ty == 0x3afc510u ? *(void**)(inv + 0x128) : nullptr, ty == 0x3afc510u ? *(int*)(inv + 0x130) : 0, li); }
          uint8_t* o = comp(0x420a8d0); uint8_t* im = comp(0x420a9f0); uint8_t* sm = comp(0x3afd0b0); bool own = ((bool (*)(void*))(B + 0x17f0d80))(actor);
          Log("dev:   actor %p: flags %02x %02x, +18 %04x, net %08x, owned %d, items' manager %p %p, outfit list %p flags %02x %02x waits %08x %.70s", actor, actor[8], actor[9], *(uint16_t*)(actor + 0x18), *(uint32_t*)(actor + 0x90), own, im, sm,
              o, o ? o[0x18] : 0, o ? o[0x19] : 0, o ? *(uint32_t*)(o + 0x34) : 0, o && *(const char**)(o + 0x50) ? *(const char**)(o + 0x50) : "-"); }
        if (++shown >= 40) break;
    }
    ((void (*)(void*))(B + 0x17eb820))(&l);
    struct { uint8_t* arr; int n; int pad; void* a; void* b; } lo = {}; ((void (*)(void*, void*, void*, void*, int))(B + 0x1814390))(B + 0x4278740, &lo, B + 0x420a8d0, nullptr, 0);
    uint8_t* sys = *(uint8_t**)(B + 0x420a870); Log("dev: parts: %d with an outfit list; outfits' system %p ready %d", lo.n, sys, sys ? ((bool (*)(void*))(*(void***)sys)[0x68 / 8])(sys) : -1);
    for (int i = 0; i < lo.n; i++) {
        uint8_t* c = ((uint8_t* (*)(void*))(B + 0x198bf80))(lo.arr + i * 0x10 + 8); if (!c || !ReadableSoon(c, 0x98)) continue;
        uint8_t* actor = *(uint8_t**)(c + 8); float p[3] = {}; if (actor && *(uint8_t**)actor) memcpy(p, *(uint8_t**)actor + 0x30, 12); float dx = p[0] - at[0], dz = p[2] - at[2]; if (sqrtf(dx * dx + dz * dz) > within * 4) continue;
        const char* nm = *(const char**)(c + 0x50); bool mine = ((bool (*)(void*))(*(void***)c)[0x30 / 8])(c); void* cf = sys && nm && ReadableSoon(nm, 4) ? ((void* (*)(void*, const char*))(B + 0x126ecc0))(sys, nm) : nullptr;
        void* net = actor ? (*(uint16_t*)(actor + 0x88) ? ((void* (*)(void*, void*))(B + 0x198b8c0))(actor + 0x80, B + 0x420d310) : ((void* (*)(void*, void*))(B + 0x17ebe20))(actor + 0x58, B + 0x420d310)) : nullptr;
        Log("dev: outfit list on %p at %.1f %.1f %.1f: flags %02x %02x, may %d, near only %d, bot %p, found %d, %.90s", actor, p[0], p[1], p[2], c[0x18], c[0x19], mine, c[0x60], net, cf != nullptr, nm && ReadableSoon(nm, 4) ? nm : "-");
    }
    ((void (*)(void*))(B + 0x17eb820))(&lo);
    uint8_t* mgr = *(uint8_t**)(B + 0x41d4da8); if (mgr) { int busy = 0; for (int i = 0; i < 0x400; i++) if (*(uint32_t*)(mgr + 0x14058 + i * 0x310)) busy++; Log("dev: parts asked for: %d of 1024 places in use, %d files waited for (of 2048)", busy, *(int*)(mgr + 0x10050)); }
}
void DevHexes() {      // every hex of the city that is wanted or near: distance, load and unload distance, state, zones missing
    uint8_t* w = Base() + kWorld; uint8_t* db = *(uint8_t**)(w + 0x18088); uint8_t* tbl = *(uint8_t**)(Base() + kZoneTable); int n = db ? *(int*)(db + 0x58) : 0;
    if (!tbl || n <= 0 || n > 1024) { Log("dev: no hexes"); return; }
    float at[3] = {}; bool CoopMyHeroPos(float*); if (!CoopMyHeroPos(at)) LinkHostPos(at);
    typedef bool (*Focus_t)(void*, float*); float f[4] = {}; bool fo = ((Focus_t)(Base() + 0x1258230))(w + 0x18118, f);
    uint8_t* gs = ((uint8_t* (*)())(Base() + 0x12a3230))();
    uint32_t* on = (uint32_t*)(w + 0x18094); Log("dev: hexes %d, from %.2f %.2f %.2f, focus %d %.2f %.2f %.2f, load step %d", n, at[0], at[1], at[2], fo, f[0], f[1], f[2], *(int*)(w + 0x1833c));
    for (int i = 0; i < n; i++) {
        uint8_t* h = HexAt(db, i); if (!h) continue; bool o = (on[(0x3ff - i) >> 5] & (1u << (i & 31))) != 0; uint8_t* c = *(uint8_t**)(h + 0x10); if (!c) continue;
        float dx = *(float*)(h + 4) - at[0], dz = *(float*)(h + 0xc) - at[2], d = sqrtf(dx * dx + dz * dz), l = sqrtf((float)*(uint32_t*)(c + 0x10)), u = sqrtf((float)*(uint32_t*)(c + 0x14));
        if (!o && d > u + 30) continue;
        int16_t* zs = *(int16_t**)(h + 0x38); int k = *(int16_t*)(h + 0x5a), m = 0, sv = 0; for (int j = 0; j < k; j++) { if (ZoneMissing(w, tbl, zs[j])) m++; if (tbl[(size_t)(zs[j] + 3) * 8 + 2]) sv++; }
        char lists[700] = ""; int ln = 0;
        for (int q = 0; q < 4; q++) { int16_t* zl = *(int16_t**)(h + 0x30 + q * 8); int c2 = *(int16_t*)(h + 0x58 + q * 2); ln += snprintf(lists + ln, sizeof lists - ln, " [%d:", c2);
            for (int j = 0; j < c2 && j < 14 && zl && ln < (int)sizeof lists - 40; j++) { int z = zl[j]; uint32_t bit = 1u << (z & 31); int dw = (0xfff - z) >> 5; ln += snprintf(lists + ln, sizeof lists - ln, " %d%s%s", z, ((uint32_t*)(w + 0x218))[dw] & bit ? "w" : "", tbl[(size_t)(z + 3) * 8 + 2] ? "h" : ""); }
            ln += snprintf(lists + ln, sizeof lists - ln, "]"); }
        Log("dev:   hex %d %.60s: %.1f m (in at %.1f, out at %.1f) %s, flags %02x host switch %d, state %d, %d zones, %d in the host's game, %d waited for%s", i,
            ((const char* (*)(void*, int))(Base() + 0x1941930))(*(void**)(w + 0x10), *(int16_t*)(h + 0x64)), d, l, u, o ? "WANTED" : "-", h[0x66], gs ? (((uint32_t*)(gs + 0x578))[(0x3ff - i) >> 5] >> (i & 31)) & 1 : -1, h[0x67], k, sv, m, lists);
    }
    char off[900] = ""; int on2 = 0; for (int i = 0; i < n; i++) { uint8_t* h = HexAt(db, i); if (h && (h[0x66] & 3) != 3 && on2 < (int)sizeof off - 60) on2 += snprintf(off + on2, sizeof off - on2, " %d:%.24s(%02x)", i, ((const char* (*)(void*, int))(Base() + 0x1941930))(*(void**)(w + 0x10), *(int16_t*)(h + 0x64)), h[0x66]); }
    Log("dev: hexes switched off:%s", off);
}
// Developer: what cutscenes and screen fades do, in the log.
typedef void (*CineUpdate_t)(uint8_t* c, float dt); static CineUpdate_t o_CineUpdate;
struct CineSeen { uint8_t* c; uint32_t st; uint8_t play, paused; float t; ULONGLONG at, moved; bool stuck; };
static CineSeen s_cs[16];
static void Hook_CineUpdate(uint8_t* c, float dt) {
    o_CineUpdate(c, dt);
    ULONGLONG now = GetTickCount64(); CineSeen* s = nullptr; for (auto& e : s_cs) if (e.c == c) { s = &e; break; }
    if (!s) { for (auto& e : s_cs) if (!e.c || now - e.at > 3000) { e = {}; e.c = c; e.st = 99; e.moved = now; s = &e; break; } if (!s) return; }
    uint32_t st = *(uint32_t*)(c + 0x1590); uint8_t play = c[0xb65], paused = c[0xb66]; float t = *(float*)(c + 0x88);
    bool auth = (*(bool (***)(void*))c)[6](c); uint8_t* d = *(uint8_t**)(c + 0x68); const char* nm = d ? *(const char**)(d + 8) : nullptr;
    if (t != s->t) { s->moved = now; if (s->stuck) { s->stuck = false; Log("dev: cutscene %p moves again at %.2f", c, t); } }
    else if (!s->stuck && now - s->moved > 1500) { s->stuck = true; Log("dev: cutscene %p STANDS STILL at %.2f (state %u, play %u, paused %u, rate %.2f / %.2f, dt %.4f, flags %02x)", c, t, st, play, paused, *(float*)(c + 0x98), *(float*)(c + 0x9c), dt, c[0x1d30]); }
    if (st != s->st || play != s->play || paused != s->paused)
        Log("dev: cutscene %p %.90s: state %u, play %u, paused %u, time %.2f, rate %.2f / %.2f, length %.2f..%.2f, flags %02x, done %u, %s", c, nm ? nm : "?", st, play, paused, t, *(float*)(c + 0x98), *(float*)(c + 0x9c),
            *(float*)(c + 0x94), *(float*)(c + 0xa0), c[0x1d30], c[0x1d18], auth ? "this game leads" : "follows the host");
    s->st = st; s->play = play; s->paused = paused; s->t = t; s->at = now;
}
typedef void (*Fade_t)(uint8_t* m, float secs, uint32_t colour, uint8_t flag); static Fade_t o_FadeIn, o_FadeOut;
static void Hook_FadeIn(uint8_t* m, float secs, uint32_t colour, uint8_t flag) { Log("dev: screen fade IN %.2f s (flag %u, was %u) from +0x%llx", secs, flag, *(uint32_t*)(m + 0xd0), (unsigned long long)((uint8_t*)__builtin_return_address(0) - Base())); o_FadeIn(m, secs, colour, flag); }
static void Hook_FadeOut(uint8_t* m, float secs, uint32_t colour, uint8_t flag) { Log("dev: screen fade OUT %.2f s (flag %u, was %u) from +0x%llx", secs, flag, *(uint32_t*)(m + 0xd0), (unsigned long long)((uint8_t*)__builtin_return_address(0) - Base())); o_FadeOut(m, secs, colour, flag); }
void DevFadeInfo() { uint8_t* m = Base() + 0x4368d60; Log("dev: fade: state %u, times %.2f %.2f %.2f %.2f, colour %08x, flags %02x %02x %02x", *(uint32_t*)(m + 0xd0), *(float*)(m + 0xb8), *(float*)(m + 0xbc), *(float*)(m + 0xc0), *(float*)(m + 0xc4), *(uint32_t*)(m + 0xc8), m[0xd4], m[0xd5], m[0xe8]); }
#endif

static void* CompOf(uint8_t* actor, uint32_t type) {
    uint8_t* B = Base(); if (*(uint16_t*)(actor + 0x88)) return ((void* (*)(void*, void*))(B + 0x198b8c0))(actor + 0x80, B + type);
    return ((void* (*)(void*, void*))(B + 0x17ebe20))(actor + 0x58, B + type);
}
#ifdef SOR_DEV
static void DevScene(uint8_t* d, uint8_t* r);
#endif
static const uint32_t kNetSpawn = 0x1256580, kSceneFn = 0x624920, kSceneMake = 0x199e900, kFileId = 0x17f0990, kIdFind = 0x12568b0, kIds = 0x42790d8, kActorOf = 0x17ee710;
static const uint32_t kByNet = 0x80000000u, kById = 0x90000000u; static const int kSceneBytes = 0x80, kSceneRoles = 8;
struct SceneRole { uint32_t actor, role; };
static uint8_t* ActorOf(uint32_t ref) { return ref ? ((uint8_t* (*)(void*))(Base() + kActorOf))(&ref) : nullptr; }
static uint32_t RefOf(uint8_t* a) { return a ? ((uint32_t)(*(uint16_t*)(a + 0x10) & 0x7ff) << 20) | (*(uint32_t*)(a + 0xc) & 0xfffff) : 0; }
static uint8_t* ActorById(uint64_t id) { uint8_t** v = id ? ((uint8_t** (*)(void*, uint64_t))(Base() + kIdFind))(Base() + kIds, id) : nullptr; return v ? *v : nullptr; }
static uint8_t* ActorByNet(uint32_t net) {      // rare: somebody who is not in the city's files (made during the game)
    uint8_t* t = *(uint8_t**)(Base() + 0x4278fd0); uint32_t n = *(uint32_t*)(Base() + 0x4278fec); if (!t || n > 0x100000) return nullptr;
    for (uint32_t i = 0; i < n; i++) { uint8_t* a = t + (size_t)i * 0xa0; if (*(uint32_t*)(a + 0x90) == net && (*(uint16_t*)(a + 0x10) & 0x7ff) && !(*(uint16_t*)(a + 8) & 0x400) && (*(uint32_t*)(a + 0xc) & 0xfffff) == i) return a; }
    return nullptr;
}
typedef bool (*NetSpawn_t)(void*, uint8_t*, uint32_t, void*, void*); static NetSpawn_t o_NetSpawn;
static bool Hook_NetSpawn(void* sys, uint8_t* data, uint32_t n, void* fn, void* opt) {
    int roles = data && fn == Base() + kSceneFn && n == (uint32_t)kSceneBytes ? *(uint16_t*)(data + 0x14) : 0;
    if (!LinkRole() || roles < 1 || roles > kSceneRoles) return o_NetSpawn(sys, data, n, fn, opt);
    alignas(16) uint8_t d[kSceneBytes]; memcpy(d, data, sizeof d); SceneRole* e = (SceneRole*)(d + 0x3c); int spare = kSceneRoles;
    for (int i = 0; i < roles; i++) {
        uint8_t* a = ActorOf(e[i].actor); if (!a) continue;
        uint64_t id = ((uint64_t (*)(void*))(Base() + kFileId))(a); uint32_t net = *(uint32_t*)(a + 0x90);
        if (id && spare > roles && ActorById(id) == a) { spare--; memcpy(&e[spare], &id, 8); e[i].actor = kById | (uint32_t)spare; }
        else if (net != 0xffffffffu && net < 0x10000000u) e[i].actor = kByNet | net;
    }
    return o_NetSpawn(sys, d, n, fn, opt);
}
// A cutscene of the host's can start before that part of the city (and the scene's file with it) is in the friend's game: a
// slower PC, or a mission that takes both players there. The game read the missing file and crashed. The friend's copy of the
// scene now waits for its file.
static const uint32_t kSceneUpdate = 0x19a1de0, kSceneFiles = 0x37aa970, kSceneType = 0x44e6c10;
struct LateScene { uint8_t* c; uint32_t file; }; static LateScene s_late[16]; static int s_lateNext = 0;      // game thread
static uint8_t* SceneFileOf(uint8_t* sc) { uint8_t* f = *(uint8_t**)(sc + 0x60); return f && *(uint32_t*)(f + 4) == *(uint32_t*)(sc + 0x58) ? f : nullptr; }
static uint8_t* SceneFile(uint32_t id) {      // a scene's file by its id, once it is loaded
    uint8_t* m = Base() + kSceneFiles; uint32_t* keys = *(uint32_t**)(m + 0x10); uint32_t* at = *(uint32_t**)(m + 0x18); uint32_t n = *(uint32_t*)(m + 0x24); if (!id || !keys || !at || !n) return nullptr;
    uint32_t i = id % n; for (uint32_t k = 0; k < n && keys[i]; k++, i = i + 1 < n ? i + 1 : 0) if (keys[i] == id) { uint8_t* f = *(uint8_t**)(m + 0x40) + (uint64_t)at[i] * *(uint64_t*)(m + 0x48); return f[0] == 3 ? f : nullptr; }
    return nullptr;
}
static void NoteScene(uint8_t* data, uint8_t* actor) {
    uint8_t* c = actor ? (uint8_t*)CompOf(actor, kSceneType) : nullptr; if (!c || SceneFileOf(c)) return; s_late[s_lateNext++ & 15] = { c, *(uint32_t*)(data + 0x10) };
    static volatile LONG n = 0; if (InterlockedIncrement(&n) <= 10) Log("Multiplayer: a cutscene of the host's (%08x) waits for its part of the city here", *(uint32_t*)(data + 0x10));
}
typedef void (*SceneUpdate_t)(uint8_t*, float); static SceneUpdate_t o_SceneUpdate;
static void Hook_SceneUpdate(uint8_t* sc, float dt) {
    if (*(int*)(sc + 0x50) == 1 && !SceneFileOf(sc)) {
        uint32_t id = 0; for (auto& l : s_late) if (l.c == sc) id = l.file; uint8_t* f = SceneFile(id); if (!f) return;
        *(uint32_t*)(sc + 0x58) = *(uint32_t*)(f + 4); *(uint8_t**)(sc + 0x60) = f; for (auto& l : s_late) if (l.c == sc) l.c = nullptr;
        static volatile LONG n = 0; if (InterlockedIncrement(&n) <= 10) Log("Multiplayer: the cutscene (%08x) can play here now", id); }
    o_SceneUpdate(sc, dt);
}
typedef uint8_t* (*SceneMake_t)(uint8_t*, bool); static SceneMake_t o_SceneMake;
static uint8_t* Hook_SceneMake(uint8_t* data, bool on) {
    int roles = data ? *(uint16_t*)(data + 0x14) : 0; bool named = false; const SceneRole* s = (const SceneRole*)(data + 0x3c);
    if (roles >= 1 && roles <= kSceneRoles) for (int i = 0; i < roles; i++) if (s[i].actor & 0x80000000u) named = true;
    if (!named) {
        uint8_t* sc = o_SceneMake(data, on);
        if (o_SceneUpdate) NoteScene(data, sc);
#ifdef SOR_DEV
        DevScene(data, sc);
#endif
        return sc; }
    alignas(16) uint8_t d[kSceneBytes]; memcpy(d, data, sizeof d); SceneRole* e = (SceneRole*)(d + 0x3c); int found = 0, lost = 0;
    for (int i = 0; i < roles; i++) {
        uint32_t r = e[i].actor; if (!(r & 0x80000000u)) continue; uint8_t* a = nullptr;
        if ((r & 0xf0000000u) == kById) { uint32_t k = r & 0xfffffffu; uint64_t id = 0; if (k < (uint32_t)kSceneRoles) memcpy(&id, &s[k], 8); a = ActorById(id); }
        else a = ActorByNet(r & 0xfffffffu);
        e[i].actor = RefOf(a); if (a) found++; else lost++;
    }
    static volatile LONG said = 0; if (LinkRole() >= 2 && found && !InterlockedExchange(&said, 1)) Log("Multiplayer: the people in the host's scenes are found in this game's city");
    if (LinkRole() >= 2 && lost) { static volatile LONG n = 0; if (InterlockedIncrement(&n) <= 10) Log("Multiplayer: %d of %d people of a scene of the host's are not in this game's city (scene %08x)", lost, roles, *(uint32_t*)(d + 0x10)); }
    uint8_t* sc = o_SceneMake(d, on);
    if (o_SceneUpdate) NoteScene(d, sc);
#ifdef SOR_DEV
    DevScene(d, sc);
#endif
    return sc;
}
// A friend's copy of a scene follows the host's (0x19a4d40: state +0x238, time, +0x244 which shot of the camera). It goes to
// a shot when the host's is another one than its own (+0x68), and its own is the first one from the start: the first shot of
// a cutscene never came, and the friend kept looking at his own hero until the next cut (6 s into some of them). A scene
// that has not started yet (state 6) has no shot now, so the first one counts as new.
static const uint32_t kSceneFollow = 0x19a4d40;
typedef void (*SceneFollow_t)(uint8_t*); static SceneFollow_t o_SceneFollow;
static void Hook_SceneFollow(uint8_t* sc) {
    if (sc && *(int*)(sc + 0x50) == 6 && *(int*)(sc + 0x238) != 6 && *(int*)(sc + 0x244) >= 0 && *(int*)(sc + 0x68) == *(int*)(sc + 0x244)) *(int*)(sc + 0x68) = -1;
    o_SceneFollow(sc);
}
// What the host tells friends about the city goes through two queues of 32 KB, emptied once a frame. When a group of people
// is dressed in the same frame that is more than fits, and the game drops what is left over: people without clothes (a
// floating head), a door that stays as it was. The queues get more room (there is nothing in them when they are reset).
// The same for the 256 KB one through which the host's side of it answers a friend whose game just loaded parts of the city.
static const uint32_t kRingReset = 0x1e5ad10, kRingFull = 0x18584f0, kSyncOut = 0x4284010, kSyncAll = 0x4283f80, kSyncServer = 0x4284088, kRingRoom = 0x800000;
typedef void (*RingReset_t)(uint8_t*); static RingReset_t o_RingReset; static uint8_t* s_ring[3]; static volatile LONG s_ringLost = 0;
static void Hook_RingReset(uint8_t* r) {
    uint8_t* sv = *(uint8_t**)(Base() + kSyncServer); int i = r == Base() + kSyncAll ? 0 : r == Base() + kSyncOut ? 1 : sv && r == *(uint8_t**)(sv + 0x4b0) ? 2 : -1;
    if (i >= 0 && *(uint8_t**)r && *(uint32_t*)(r + 0xc) == (i < 2 ? 0x8000u : 0x40000u)) {
        if (!s_ring[i]) s_ring[i] = (uint8_t*)VirtualAlloc(nullptr, kRingRoom, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (s_ring[i]) { *(uint8_t**)r = s_ring[i]; *(uint32_t*)(r + 0xc) = kRingRoom; }
    }
    o_RingReset(r);
}
typedef void (*RingFull_t)(const char*, uint64_t, uint64_t, uint64_t); static RingFull_t o_RingFull;
static void Hook_RingFull(const char* what, uint64_t a, uint64_t b, uint64_t c) { if (!LinkRole() || !what || !strstr(what, "Unable to write")) { o_RingFull(what, a, b, c); return; } LONG n = InterlockedIncrement(&s_ringLost); if (n <= 5 || n == 100) Log("Multiplayer: the game had no room for a message to the other players (%d so far)", n); o_RingFull(what, a, b, c); }
#ifdef SOR_DEV
typedef bool (*RingPut_t)(uint8_t*, const void**, const uint64_t*, int); static RingPut_t o_RingPut;
static bool Hook_RingPut(uint8_t* r, const void** d, const uint64_t* n, int c) { bool ok = o_RingPut(r, d, n, c); static volatile LONG left = 60; uint8_t* sv = *(uint8_t**)(Base() + kSyncServer);
    static volatile LONG most = 0; if (sv && r == *(uint8_t**)(sv + 0x4b0)) { uint32_t w = *(uint32_t*)(r + 0x20), rd = *(uint32_t*)(r + 0x10), used = w >= rd ? w - rd : *(uint32_t*)(r + 0x24) - rd + w; if ((LONG)used > most + 20000) { most = used; Log("dev: the host's answers: %u bytes waiting of %u", used, *(uint32_t*)(r + 0xc)); } }
    if (!ok && LinkRole() && (r == Base() + kSyncAll || r == Base() + kSyncOut || (sv && r == *(uint8_t**)(sv + 0x4b0))) && InterlockedDecrement(&left) >= 0) { char t[200]; DressChain(t, sizeof t); Log("dev: a queue is full: %s, room %u:%s", r == Base() + kSyncAll ? "to everybody" : r == Base() + kSyncOut ? "out" : sv && r == *(uint8_t**)(sv + 0x4b0) ? "the host's answers" : "another", *(uint32_t*)(r + 0xc), t); } return ok; }
#endif
static void InstallQueues() {
#ifdef SOR_DEV
    if (MH_CreateHook(Base() + 0x1e5ad30, (void*)Hook_RingPut, (void**)&o_RingPut) == MH_OK) MH_EnableHook(Base() + 0x1e5ad30);
#endif
    if (Matches(kRingReset, "8b410c48c1e020c74110000000004889") && MH_CreateHook(Base() + kRingReset, (void*)Hook_RingReset, (void**)&o_RingReset) == MH_OK && MH_EnableHook(Base() + kRingReset) == MH_OK)
        Log("Multiplayer: more room for what the host tells friends in one go");
    else Log("Multiplayer: the message queues are not as expected (friends may miss clothes and doors)");
    if (Matches(kRingFull, "48894c240848895424104c894424184c894c24204883ec28") && MH_CreateHook(Base() + kRingFull, (void*)Hook_RingFull, (void**)&o_RingFull) == MH_OK) MH_EnableHook(Base() + kRingFull);
}
// The heroes' voices in a cutscene. Every PC plays a cutscene with its own hero in the hero's part, and that hero says the
// lines (male or female voice). The game also sends whatever a hero says to the other players, so each player heard two
// heroes say every line: his own and the other player's. A line this player's own hero says for a scene (0x19ab6a0, the
// scene's dialogue track, to 0x195c570, "say this") is now said on this PC only (0x195ceb0, what a PC does with a line that
// has come in), and not sent.
static const uint32_t kLineTrack = 0x19ab6a0, kSay = 0x195c570, kSendMsg = 0x1855070, kSayHere = 0x195ceb0, kSaySent = 0x195c83c, kHeroMoves = 0x3b1fc70, kOwnedFn = 0x17f0d80;
static thread_local int t_sceneLine = 0; static thread_local uint8_t* t_ownLine = nullptr; static volatile LONG s_ownLines = 0;
typedef void (*LineTrack_t)(void*, void*, void*, float); static LineTrack_t o_LineTrack;
static void Hook_LineTrack(void* c, void* rec, void* slice, float dt) { t_sceneLine++; o_LineTrack(c, rec, slice, dt); t_sceneLine--; }
typedef uint64_t (*Say_t)(uint8_t*, void*, uint64_t, uint64_t); static Say_t o_Say;
static bool OwnHero(uint8_t* a) { return a && ((bool (*)(void*))(Base() + kOwnedFn))(a) && CompOf(a, kHeroMoves); }
// Most lines are said a moment after the scene asked for them (0x19a7540, a sound track with a line of dialogue in it, puts
// them in the game's queue): then the line itself tells. Only a scene fills in all of these: which mouth movement goes with
// it (+0x114) and its last flag (+0x120). What the heroes say on their own or for a script leaves them out.
static bool SceneLine(const uint8_t* ev) { return ev && (*(uint64_t*)(ev + 0xb0) & 0x26000) == 0x26000; }
static uint64_t Hook_Say(uint8_t* c, void* ev, uint64_t x, uint64_t y) {
    uint8_t* was = t_ownLine; t_ownLine = (t_sceneLine || SceneLine((uint8_t*)ev)) && LinkRole() && OwnHero(*(uint8_t**)(c + 8)) ? c : nullptr;
#ifdef SOR_DEV
    if (OwnHero(*(uint8_t**)(c + 8)) && ev) Log("dev: my hero says a line: number %08x, filled in %llx, from a scene's track %d, on this PC only %d", *(uint32_t*)((uint8_t*)ev + 0x108), *(unsigned long long*)((uint8_t*)ev + 0xb0), t_sceneLine, t_ownLine != nullptr);
#endif
    uint64_t r = o_Say(c, ev, x, y); t_ownLine = was; return r;
}
typedef bool (*SendMsg_t)(uint8_t*); static SendMsg_t o_SendMsg;
static bool Hook_SendMsg(uint8_t* msg) {
    if (t_ownLine && (uint8_t*)__builtin_return_address(0) == Base() + kSaySent + 5) {
        uint64_t slots = *(uint64_t*)(msg + 0x208); int slot = slots ? __builtin_ctzll(slots) : 99;
        if (slot < 4) { if (InterlockedIncrement(&s_ownLines) == 1) Log("Multiplayer: what your hero says in a cutscene is heard on this PC only"); ((void (*)(uint8_t*, uint32_t))(Base() + kSayHere))(t_ownLine, (uint32_t)slot); return true; }
    }
    return o_SendMsg(msg);
}

// The hero's moves (0x3102e48, UnlockSystem: +0x10 the moves still locked: super bounce 23, water dash 24, air dash 30, slam
// bounce 22; +0x18 the two extra amp slots). The story's scripts unlock them, and those only run on the host's PC: a friend
// went without the water dash the host had just got. The host tells how his are. In the host's game a friend can do what
// either story has unlocked (0x1d72c0: "which moves are locked"), and what is unlocked while the friend is there is the
// friend's to keep, like everything else earned online.
static const uint32_t kUnlocks = 0x3102e48, kLockedMoves = 0x1d72c0, kSlot1 = 0x1d73c0, kSlot2 = 0x1d73d0, kMove3 = 0x5907a0, kMovesMask = 0x41c00008; enum { kMovesShare = 19 };
static volatile LONG s_hostMoves = -1, s_hostSlots = 0, s_movesNew = 0;       // a friend's game: the host's, as last told (-1: not told yet)
typedef uint32_t (*LockedMoves_t)(uint8_t*); static LockedMoves_t o_LockedMoves;
static uint32_t Hook_LockedMoves(uint8_t* u) {
    LONG host = s_hostMoves; if (host == -1 || LinkRole() != 3 || ChaosMatch()) return o_LockedMoves(u);
    uint32_t own = *(uint32_t*)(u + 0x10) & ~((uint32_t)~host & kMovesMask); return ((bool (*)(int))(Base() + kMove3))(0) ? own : own | 8;
}
void MovesReceived(const char* d, size_t n) {       // link thread
    if (n < 5 || LinkRole() < 2) return; uint32_t m; memcpy(&m, d, 4); InterlockedExchange(&s_hostSlots, (uint8_t)d[4]); InterlockedExchange(&s_hostMoves, (LONG)(m & 0x7fffffff)); InterlockedExchange(&s_movesNew, 1);
}
void MovesTick() {              // game thread, every tick
    if (!o_LockedMoves) return; extern bool InWorld(); extern void LinkShare(int, const void*, size_t); extern void OverlayNotify(const char*);
    uint8_t* u = Base() + kUnlocks; static uint32_t was = 0; static uint8_t slots = 0; static bool told = false; static ULONGLONG at = 0; int role = LinkRole();
    if (role == 1 && !ChaosMatch()) {
        if (!InWorld() || *(int*)(Base() + kWorld + 0x1833c) != 19) return; ULONGLONG now = GetTickCount64(); uint32_t m = *(uint32_t*)(u + 0x10); uint8_t f = u[0x18];
        if (told && m == was && f == slots && now - at < 5000) return; told = true; was = m; slots = f; at = now; char b[5]; memcpy(b, &m, 4); b[4] = (char)f; LinkShare(kMovesShare, b, 5); return;
    }
    if (role != 3 || ChaosMatch()) { told = false; if (role != 2) InterlockedExchange(&s_hostMoves, -1); return; }
    if (!InterlockedExchange(&s_movesNew, 0)) return; uint32_t m = (uint32_t)s_hostMoves; uint8_t f = (uint8_t)s_hostSlots; if (m == 0xffffffffu) return;
    uint32_t got = told ? was & ~m & kMovesMask : 0; uint8_t gotSlots = told ? f & ~slots & 3 : 0; bool first = !told; told = true; was = m; slots = f;
    if (first) { uint32_t more = *(uint32_t*)(u + 0x10) & ~m & kMovesMask; if (more) Log("Multiplayer: the host's story has moves unlocked that yours has not (%08x): you have them in this game", more); }
    uint32_t mine = got & *(uint32_t*)(u + 0x10); if (mine) *(uint32_t*)(u + 0x10) &= ~mine;
    if ((gotSlots & 1) && !(u[0x18] & 1)) ((void (*)(uint8_t*))(Base() + kSlot1))(u); else gotSlots &= ~1;
    if ((gotSlots & 2) && !(u[0x18] & 2)) ((void (*)(uint8_t*))(Base() + kSlot2))(u); else gotSlots &= ~2;
    if (!mine && !gotSlots) return; const char* nm = mine & (1u << 24) ? "Water Dash" : mine & (1u << 30) ? "Air Dash" : mine & (1u << 23) ? "Super Bounce" : mine & (1u << 22) ? "Slam Bounce" : nullptr;
    Log("Multiplayer: the host's story unlocked moves %08x, amp slots %x: yours too", mine, gotSlots); char t[120]; if (nm) snprintf(t, sizeof t, "New move unlocked: %s", nm); else snprintf(t, sizeof t, gotSlots ? "New amp slot unlocked" : "New move unlocked"); OverlayNotify(t);
}
// ------------------------------------------------------------ cutscenes: where a scene's own things stand
// A scene makes its things on every PC (people, props, and empty markers that its effects hang on: "fx_Boundry_Text",
// "fx_GliderImpact"), but only the PC the scene belongs to puts them where the scene's file has them. On a friend's PC the
// people and props come out right (they are made in place and their animations carry them), the markers stay at the city's
// zero point, and so did every effect on them: Fizzco's wall and the explosions of the glider crash, for one (issue #59).
static const uint32_t kPlaceNew = 0x19a3d00, kPlaceAgain = 0x19a28d0, kMatMul = 0x1e43bc0, kPlaceModel = 0x1816250;
typedef void (*PlaceNew_t)(uint8_t*); typedef void (*PlaceAgain_t)(uint8_t*, uint8_t); static PlaceNew_t o_PlaceNew; static PlaceAgain_t o_PlaceAgain;
static void PlaceSceneThings(uint8_t* sc, bool first) {
    if (LinkRole() < 2) return; uint8_t* as = *(uint8_t**)(sc + 0x60); if (!as || *(uint32_t*)(as + 4) != *(uint32_t*)(sc + 0x58)) return;
    uint8_t* e = *(uint8_t**)(sc + 0x130); int n = *(uint16_t*)(sc + 0x138), have = *(uint16_t*)(as + 0x60); int32_t* tb = *(int32_t**)(as + 0x88); uint8_t* recs = *(uint8_t**)(as + 0x80); if (!e || !tb || !recs) return;
    uint8_t* own = *(uint8_t**)(sc + 8); const void* at = own ? *(void**)own : nullptr; if (!at) return; int k = 0;
    for (int i = 0; i < n && i < have; i++, e += 0x40) { uint16_t f = *(uint16_t*)(e + 0x34); if ((f & 3) != 1 || *(int*)(e + 0x38) == 6) continue;      // made by the scene on this PC, and not placed by the game
        uint8_t* rec = recs + tb[i * 4 + 2]; if (first && rec[0] & 4) continue; uint8_t* a = ActorOf(*(uint32_t*)(e + 8)); uint8_t* m = a ? *(uint8_t**)a : nullptr; if (!m) continue;
        alignas(16) float w[16]; ((void (*)(const void*, float*, const void*))(Base() + kMatMul))(rec + 0x10, w, at); ((void (*)(void*, const float*))(Base() + kPlaceModel))(m, w); k++; }
    static bool said = false; if (k && !said) { said = true; Log("Multiplayer: a cutscene's own things stand where the scene has them (its effects are seen here too)"); }
}
static void Hook_PlaceNew(uint8_t* sc) { o_PlaceNew(sc); PlaceSceneThings(sc, true); }
static void Hook_PlaceAgain(uint8_t* sc, uint8_t w) { o_PlaceAgain(sc, w); PlaceSceneThings(sc, false); }
static void InstallLinesAndMoves() {
    if (Matches(kLineTrack, "488bc44c89401848894808555657415441554156") && Matches(kSay, "405641564881ec88020000488b01488bf24c8bf1ff5030") && Matches(kSendMsg, "48895c2408574883ec20488bd94881c104020000e8") &&
        Matches(kSayHere, "83fa040f832a0a0000488bc4") && Matches(kSaySent, "e82f88efffeb3b") &&
        MH_CreateHook(Base() + kLineTrack, (void*)Hook_LineTrack, (void**)&o_LineTrack) == MH_OK && MH_CreateHook(Base() + kSay, (void*)Hook_Say, (void**)&o_Say) == MH_OK && MH_CreateHook(Base() + kSendMsg, (void*)Hook_SendMsg, (void**)&o_SendMsg) == MH_OK &&
        MH_EnableHook(Base() + kSendMsg) == MH_OK && MH_EnableHook(Base() + kSay) == MH_OK && MH_EnableHook(Base() + kLineTrack) == MH_OK) Log("Multiplayer: one hero's voice in cutscenes");
    else Log("Multiplayer: the dialogue code is not as expected (both heroes are heard in cutscenes)");
    if (Matches(kPlaceNew, "488bc45741544155415641574881ecd0010000") && Matches(kPlaceAgain, "488bc441544883ec70440fb781380100") && Matches(kMatMul, "4883ec284c8bca488bd1498bc9e8") && Matches(kPlaceModel, "40534883ec300f28094c8bc2") &&
        MH_CreateHook(Base() + kPlaceNew, (void*)Hook_PlaceNew, (void**)&o_PlaceNew) == MH_OK && MH_CreateHook(Base() + kPlaceAgain, (void*)Hook_PlaceAgain, (void**)&o_PlaceAgain) == MH_OK &&
        MH_EnableHook(Base() + kPlaceNew) == MH_OK && MH_EnableHook(Base() + kPlaceAgain) == MH_OK) Log("Multiplayer: a cutscene's effects are seen on every PC");
    else Log("Multiplayer: the scene's placing code is not as expected (friends miss some effects in cutscenes)");
    if (Matches(kLockedMoves, "40534883ec208b591033c9e8") && Matches(kSlot1, "80491801c3") && Matches(kSlot2, "40574883ec20f6411802") && Matches(kMove3, "4863c1488d0d") &&
        MH_CreateHook(Base() + kLockedMoves, (void*)Hook_LockedMoves, (void**)&o_LockedMoves) == MH_OK && MH_EnableHook(Base() + kLockedMoves) == MH_OK) Log("Multiplayer: the moves the host's story unlocks are for friends too");
    else { o_LockedMoves = nullptr; Log("Multiplayer: the moves' code is not as expected (friends only have the moves of their own story)"); }
}
static void InstallScenes() {
    if (Matches(kNetSpawn, "488bc45741544155415641574883ec4048c740b8") && Matches(kSceneMake, "488bc455574156488d68984881ec50010000") && Matches(kSceneFn, "48895c24084889742410574883ec20488bf2488bf9b201e8") &&
        Matches(kFileId, "8b510c488b053687a802488b04d0c3") && Matches(kIdFind, "48895c24084c8bd2488bd94885d274504c8b194d85db") && Matches(kActorOf, "448b01418bd04181e0ffff0f00c1ea144b8d0480") &&
        MH_CreateHook(Base() + kSceneMake, (void*)Hook_SceneMake, (void**)&o_SceneMake) == MH_OK && MH_CreateHook(Base() + kNetSpawn, (void*)Hook_NetSpawn, (void**)&o_NetSpawn) == MH_OK &&
        MH_EnableHook(Base() + kSceneMake) == MH_OK && MH_EnableHook(Base() + kNetSpawn) == MH_OK) Log("Multiplayer: who plays in a scene is the same on every PC");
    else Log("Multiplayer: the scene code is not as expected (friends may miss people in cutscenes)");
    if (!Matches(kSceneUpdate, "488bc4574883ec6048c740c8feffffff488958104889681848897020") || MH_CreateHook(Base() + kSceneUpdate, (void*)Hook_SceneUpdate, (void**)&o_SceneUpdate) != MH_OK || MH_EnableHook(Base() + kSceneUpdate) != MH_OK) {
        o_SceneUpdate = nullptr; Log("Multiplayer: the scene's own code is not as expected (a cutscene must not start before its part of the city is loaded)"); }
    if (Matches(kSceneFollow, "40534883ec208b4150488bd983e80683f8030f87") && MH_CreateHook(Base() + kSceneFollow, (void*)Hook_SceneFollow, (void**)&o_SceneFollow) == MH_OK &&
        MH_EnableHook(Base() + kSceneFollow) == MH_OK) Log("Multiplayer: friends see a cutscene from its first shot");
    else Log("Multiplayer: the scene's camera code is not as expected (friends may miss a cutscene's first shot)");
}
void InstallCoopFix() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true; InstallScenes(); InstallQueues(); InstallLinesAndMoves();
    if (Matches(kLocked, "40534883ec30448b8160010000") && Matches(kMissionFind, "4c8b5920") && Matches(kLiveState, "83faff741d488b05") &&
        Matches(kFindObjective, "48895c241848896c2420574154") &&
        MH_CreateHook(Base() + kLocked, (void*)Hook_Locked, (void**)&o_Locked) == MH_OK && MH_EnableHook(Base() + kLocked) == MH_OK)
        Log("Collectables: in a friend's game, what the host's story has unlocked shows too");
    else { o_Locked = nullptr; Log("Collectables: the unlock code is not as expected (a friend sees only what their own story has unlocked)"); }
    s_hexOk = Matches(kHexAt, "85d278113b51587d0c4863c2") && Matches(kDropZone, "48895c2408488974241057");
    if (!s_hexOk) Log("Multiplayer: the city loading code is not as expected (a friend's load waits for every part of the city)");
    if (Matches(kShowBlack, "4881ec8800000048c7442440feffffff") && Matches(kHideBlack, "4881ec8800000048c7442440feffffff") && Matches(kHud, "e95b6cd700ccf00fb7962801") &&
        MH_CreateHook(Base() + kShowBlack, (void*)Hook_ShowBlack, (void**)&o_ShowBlack) == MH_OK && MH_CreateHook(Base() + kHideBlack, (void*)Hook_HideBlack, (void**)&o_HideBlack) == MH_OK &&
        MH_EnableHook(Base() + kShowBlack) == MH_OK && MH_EnableHook(Base() + kHideBlack) == MH_OK) Log("Multiplayer: the black cover of a mission's start goes away for friends too");
    else { o_HideBlack = nullptr; Log("Multiplayer: the black cover's code is not as expected"); }
#ifdef SOR_DEV
    if (MH_CreateHook(Base() + 0x11bf590, (void*)Hook_Equip, (void**)&o_Equip) == MH_OK) MH_EnableHook(Base() + 0x11bf590);
    if (MH_CreateHook(Base() + 0x199f5b0, (void*)Hook_Shot, (void**)&o_Shot) == MH_OK) MH_EnableHook(Base() + 0x199f5b0);
    if (MH_CreateHook(Base() + 0x19a0b70, (void*)Hook_Seek, (void**)&o_Seek) == MH_OK) MH_EnableHook(Base() + 0x19a0b70);
    if (MH_CreateHook(Base() + 0x15cf000, (void*)Hook_RegionEv, (void**)&o_RegionEv) == MH_OK) MH_EnableHook(Base() + 0x15cf000);
    if (MH_CreateHook(Base() + 0x15d01f0, (void*)Hook_RegionEv2, (void**)&o_RegionEv2) == MH_OK) MH_EnableHook(Base() + 0x15d01f0);
    if (MH_CreateHook(Base() + 0x15d1f90, (void*)Hook_RegionEv3, (void**)&o_RegionEv3) == MH_OK) MH_EnableHook(Base() + 0x15d1f90);
    if (MH_CreateHook(Base() + 0x17e04a0, (void*)Hook_Emit, (void**)&o_Emit) == MH_OK) MH_EnableHook(Base() + 0x17e04a0);
    if (MH_CreateHook(Base() + 0x1246c50, (void*)Hook_CheckMis, (void**)&o_CheckMis) == MH_OK) MH_EnableHook(Base() + 0x1246c50);
    if (MH_CreateHook(Base() + 0x18577d0, (void*)Hook_StateIn, (void**)&o_StateIn) == MH_OK) MH_EnableHook(Base() + 0x18577d0);
    if (MH_CreateHook(Base() + 0x1855880, (void*)Hook_StateOut, (void**)&o_StateOut) == MH_OK) MH_EnableHook(Base() + 0x1855880);
    if (MH_CreateHook(Base() + 0x330820, (void*)Hook_DressInit, (void**)&o_DressInit) == MH_OK) MH_EnableHook(Base() + 0x330820);
    if (MH_CreateHook(Base() + 0x61d950, (void*)Hook_CineUpdate, (void**)&o_CineUpdate) == MH_OK) MH_EnableHook(Base() + 0x61d950);
    if (MH_CreateHook(Base() + 0x194e6f0, (void*)Hook_FadeIn, (void**)&o_FadeIn) == MH_OK) MH_EnableHook(Base() + 0x194e6f0);
    if (MH_CreateHook(Base() + 0x194e7d0, (void*)Hook_FadeOut, (void**)&o_FadeOut) == MH_OK) MH_EnableHook(Base() + 0x194e7d0);
#endif
}
