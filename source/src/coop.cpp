// Playing the story together: a friend who joined the host's game is brought back next to the host when they fall far
// behind (a cutscene, a mission start or fast travel moves the host's hero on the host's PC only).
//
// The game moves heroes with a component of its own, HeroWarpProcessor (vtable 0x24ab048, 0x48 bytes, one on every
// hero): fast travel and story scripts send it a warp request, and on the PC that owns the hero it calls 0x4afb30
// (component, destination matrix, flags, optional "look at" actor, extra). Flag 0x80 adds HeroWarpFadeout, the loading
// screen that waits for the world around the destination to stream in. The mod keeps a list of these components (their
// set-up 0x4af860 and destructor 0x4af950 are hooked), finds which hero belongs to this PC (0x17f0d80 on the hero
// actor) and which belong to other players, and warps this PC's hero next to the host's.
//
// A component's +8 is its actor; an actor's +0 points to its world matrix (position at +0x30).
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
static const uint32_t kWarpInit = 0x4af860, kWarpFree = 0x4af950, kWarp = 0x4afb30, kOwnedHere = 0x17f0d80, kWarpVtbl = 0x24ab048;
static float kFollowDistance = 75.0f;     // metres behind the host before a friend is brought along
static const float kFadeDistance = 120.0f;      // farther than this, the warp shows the loading screen while the world streams in

static SRWLOCK s_lock = SRWLOCK_INIT;
static void* s_comps[32]; static int s_n = 0;    // HeroWarpProcessor components, oldest first
static bool s_ok = false;

typedef void (*WarpInit_t)(void* comp); static WarpInit_t o_WarpInit;
typedef void* (*WarpFree_t)(void* comp, int flags); static WarpFree_t o_WarpFree;
static void Hook_WarpInit(void* comp) {
    AcquireSRWLockExclusive(&s_lock);
    bool have = false; for (int i = 0; i < s_n; i++) if (s_comps[i] == comp) have = true;
    if (!have && s_n < 32) s_comps[s_n++] = comp;
    ReleaseSRWLockExclusive(&s_lock);
    o_WarpInit(comp);
}
static void* Hook_WarpFree(void* comp, int flags) {
    AcquireSRWLockExclusive(&s_lock);
    for (int i = 0; i < s_n; i++) if (s_comps[i] == comp) { memmove(s_comps + i, s_comps + i + 1, (s_n - i - 1) * sizeof(void*)); s_n--; break; }
    ReleaseSRWLockExclusive(&s_lock);
    return o_WarpFree(comp, flags);
}
static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi; if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (uint8_t*)p + n <= (uint8_t*)mi.BaseAddress + mi.RegionSize;
}
struct Hero { void* comp; uint8_t* actor; float* m; bool mine; };
// Game thread only: the heroes in the world now.
static int Heroes(Hero* out, int max) {
    int k = 0; AcquireSRWLockShared(&s_lock);
    for (int i = 0; i < s_n && k < max; i++) {
        uint8_t* c = (uint8_t*)s_comps[i];
        if (!Readable(c, 0x48) || *(void**)c != Base() + kWarpVtbl) continue;
        uint8_t* a = *(uint8_t**)(c + 8); if (!Readable(a, 0x100)) continue;
        float* m = *(float**)a; if (!Readable(m, 64) || !isfinite(m[12]) || !isfinite(m[13]) || !isfinite(m[14])) continue;
        out[k].comp = c; out[k].actor = a; out[k].m = m; out[k].mine = ((bool (*)(void*))(Base() + kOwnedHere))(a); k++;
    }
    ReleaseSRWLockShared(&s_lock); return k;
}
static float Dist(const float* a, const float* b) { float x = a[12] - b[12], y = a[13] - b[13], z = a[14] - b[14]; return sqrtf(x * x + y * y + z * z); }
// Puts this PC's hero two metres beside the other hero, facing the same way.
static bool WarpBeside(const Hero& me, const Hero& to, const char* why) {
    alignas(16) float m[16]; memcpy(m, to.m, sizeof m);
    float sx = m[0], sz = m[2], len = sqrtf(sx * sx + sz * sz);       // the target's own sideways axis, flattened
    if (len > 0.01f) { m[12] += sx / len * 2.0f; m[14] += sz / len * 2.0f; }
    m[13] += 0.3f; m[3] = m[7] = m[11] = 0; m[15] = 1;
    float d = Dist(me.m, to.m);
    uint8_t flags = d > kFadeDistance ? 0x80 : 0;
    typedef void (*Warp_t)(void* comp, const float* mat, uint8_t flags, void* lookAt, int extra);
    ((Warp_t)(Base() + kWarp))(me.comp, m, flags, nullptr, 0);
    Log("Co-op: %s (%.0f m%s)", why, d, flags ? ", with a loading screen" : "");
    return true;
}
// The host's hero, as this PC sees it: the oldest hero that is not this PC's (the host's hero is in the world before a
// friend's game loads it).
static bool FindPair(Hero* me, Hero* host) {
    Hero h[32]; int n = Heroes(h, 32); bool gotMe = false, gotHost = false;
    for (int i = 0; i < n; i++) {
        if (h[i].mine && !gotMe) { *me = h[i]; gotMe = true; }
        else if (!h[i].mine && !gotHost) { *host = h[i]; gotHost = true; }
    }
    return gotMe && gotHost;
}
static void GotoHostJob(void*) {
    Hero me, host; if (!FindPair(&me, &host)) { Log("Co-op: no other player's hero in the world yet"); return; }
    WarpBeside(me, host, "brought next to the host");
}
void CoopGotoHost() { if (s_ok && !RunOnGameThread(GotoHostJob, nullptr)) Log("Co-op: not in the game world"); }

// Every game tick (from OnlineTick): a guest who has been far from the host for a few seconds is brought along.
static ULONGLONG s_farSince = 0, s_joinedAt = 0, s_lastWarp = 0;
void CoopTick(bool guest) {
    if (!s_ok) return;
    ULONGLONG now = GetTickCount64();
    extern bool InWorld();
    if (!guest || !InWorld()) { if (!guest) s_joinedAt = 0; s_farSince = 0; return; }
    if (!s_joinedAt) s_joinedAt = now;
    if (!cfg.coopFollow || now - s_joinedAt < 20000 || now - s_lastWarp < 10000) { s_farSince = 0; return; }
    static ULONGLONG s_lastCheck = 0; if (now - s_lastCheck < 500) return; s_lastCheck = now;
    Hero me, host; if (!FindPair(&me, &host)) { s_farSince = 0; return; }
    if (Dist(me.m, host.m) < kFollowDistance) { s_farSince = 0; return; }
    if (!s_farSince) { s_farSince = now; return; }
    if (now - s_farSince < 4000) return;
    s_farSince = 0; s_lastWarp = now;
    WarpBeside(me, host, "fell behind the host, brought along");
}
void CoopInfo() {
    if (!s_ok) { Log("Co-op: not active"); return; }
    Hero h[32]; int n = Heroes(h, 32); Log("Co-op: %d hero(es) in the world (%d warp components seen)", n, s_n);
    for (int i = 0; i < n; i++) Log("Co-op:   %s hero at %.1f %.1f %.1f", h[i].mine ? "this PC's" : "another player's", h[i].m[12], h[i].m[13], h[i].m[14]);
}
static void InfoJob(void*) { CoopInfo(); }
#ifdef SOR_DEV
// Developer research for Chaos Squad: the world's overlay zones (the riot missions are overlays of sunset_city). The world
// object (0x4203580) keeps overlay groups at +0x182a8 (0x20 bytes each, count +0x182b0): +8 overlay indices, +0x10 a game
// flag per overlay, +0x18 count, +0x1c and +0x1d flags. Which groups are active is the set at +0x182bc (word (0x3ff - group)
// / 32, bit group % 32); 0x1260fc0 brings it in line with a set in the game state object every update. 0x1941b60(level,
// index) names an overlay (the level is world +0x10). The "LOADED" column below (+0x18 bits) is not reliable.
static void ZonesJob(void*) {
    uint8_t* w = *(uint8_t**)(Base() + 0x4203580); if (!Readable(w, 0x182c0)) { Log("zones: no world"); return; }
    uint8_t* lvl = *(uint8_t**)(w + 0x10); int ng = *(int*)(w + 0x182b0); uint8_t* groups = *(uint8_t**)(w + 0x182a8);
    Log("zones: level %p, %d overlay group(s)", lvl, ng);
    if (!Readable(lvl, 0xb0) || ng <= 0 || ng > 512 || !Readable(groups, (size_t)ng * 0x20)) return;
    typedef const char* (*Name_t)(void*, int); Name_t name = (Name_t)(Base() + 0x1941b60);
    auto flagOn = [&](int f) { if (f < 0 || f > 0xfff) return false; int b = 0xfff - f; return ((*(uint32_t*)(w + 0x218 + (b >> 5) * 4)) >> (b & 31) & 1) != 0; };
    auto loaded = [&](int z) { if (z < 0 || z > 0xfff) return false; return ((*(uint32_t*)(w + 0x18 + (z >> 5) * 4)) >> (z & 31) & 1) != 0; };
    for (int i = 0; i < ng; i++) {
        uint8_t* g = groups + i * 0x20; int n = *(int16_t*)(g + 0x18); int16_t* zs = *(int16_t**)(g + 8); int16_t* fs = *(int16_t**)(g + 0x10);
        bool active = i < 0x400 && ((*(uint32_t*)(w + 0x182bc + ((0x3ff - i) >> 5) * 4)) >> (i & 31) & 1);
        Log("zones: group %d: %d overlay(s), %s, type %d%s", i, n, g[0x1c] & 1 ? "enabled" : "off", g[0x1d], active ? ", ACTIVE" : "");
        if (n <= 0 || n > 4096 || !Readable(zs, n * 2) || !Readable(fs, n * 2)) continue;
        for (int k = 0; k < n; k++) Log("zones:   %4d %-70s flag %4d %s  %s", zs[k], name(lvl, zs[k]), fs[k], flagOn(fs[k]) ? "ON " : "off", loaded(zs[k]) ? "LOADED" : "");
    }
}
static int s_group = -1;
static void GroupJob(void*) {   // experiment: switch an overlay group on (the world update then loads its zones)
    uint8_t* w = *(uint8_t**)(Base() + 0x4203580); if (!Readable(w, 0x182c0)) return;
    int ng = *(int*)(w + 0x182b0); uint8_t* groups = *(uint8_t**)(w + 0x182a8);
    if (s_group < 0 || s_group >= ng || !Readable(groups + s_group * 0x20, 0x20)) { Log("zones: no group %d", s_group); return; }
    // The groups the world keeps loaded follow a set in the game state object (0x12a3230() +0x4d0, 1024 bits: word
    // (0x3ff - group) / 32, bit group % 32), copied by 0x1260fc0 every update.
    uint8_t* gsObj = ((uint8_t* (*)())(Base() + 0x12a3230))();
    if (!Readable(gsObj, 0x560)) { Log("zones: no game state object"); return; }
    uint32_t* word = (uint32_t*)(gsObj + 0x4d0 + ((0x3ff - s_group) >> 5) * 4);
    Log("zones: group %d was %s in the game state; switching it on", s_group, (*word >> (s_group & 31) & 1) ? "on" : "off");
    *word |= 1u << (s_group & 31);
}
void CoopDev(const char* what) {
    if (what && !strncmp(what, "group", 5)) { s_group = atoi(what + 5); if (!RunOnGameThread(GroupJob, nullptr)) Log("zones: not in the world"); return; }
    if (what && !strncmp(what, "dist", 4)) { kFollowDistance = (float)atof(what + 4); Log("Co-op: follow distance %.0f m", kFollowDistance); return; }
    void (*fn)(void*) = what && !strcmp(what, "goto") ? GotoHostJob : what && !strcmp(what, "zones") ? ZonesJob : InfoJob;
    if (!RunOnGameThread(fn, nullptr)) Log("Co-op: not in the game world");
}
#endif
void InstallCoop() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    if (!Matches(kWarpInit, "4c8bdc49895b08574881eca0000000") || !Matches(kWarpFree, "48895c2408574883ec208bda488bf9") ||
        !Matches(kWarp, "488bc455565741564157488da878feffff") || !Matches(kOwnedHere, "40534883ec20488bd9")) { Log("Co-op: hero warp code not as expected, following the host is off"); return; }
    if (MH_CreateHook(Base() + kWarpInit, (void*)Hook_WarpInit, (void**)&o_WarpInit) != MH_OK || MH_EnableHook(Base() + kWarpInit) != MH_OK ||
        MH_CreateHook(Base() + kWarpFree, (void*)Hook_WarpFree, (void**)&o_WarpFree) != MH_OK || MH_EnableHook(Base() + kWarpFree) != MH_OK) { Log("Co-op: could not hook the hero warp"); return; }
    s_ok = true; Log("Co-op: following the host is ready");
}
