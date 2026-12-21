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
// Readable, from a short memory of whole memory regions. Heroes() runs several times a frame (teleports, following the
// host, the minimap, name tags), and each VirtualQuery is a system call that also measures the region it finds, page by
// page: in the game's big heaps that took 0.2 to 0.4 ms a call. Three per hero every tick cost about 1.5 ms a frame on a
// fast PC in single player in 2.14 to 2.18 and 8 to 10 ms with 8 players, far more on an older CPU (issue #51: 2.13's
// frame rate halved). A region found readable is remembered for half a second, so a check inside it costs nothing; an
// address found unreadable is remembered too. The components are dropped from s_comps when the game frees them. Also
// used for this player's name tag (chaos.cpp), which the game asks for once a frame for every other player's tag.
#ifdef SOR_DEV
volatile LONG g_devNoHeroCache = 0;      // opt herocache 0: every check made again, as in 2.14 to 2.18 (developer A/B)
#endif
bool ReadableSoon(const void* p, size_t n) {
#ifdef SOR_DEV
    if (g_devNoHeroCache) return Readable(p, n);
#endif
    struct R { uintptr_t lo, hi; ULONGLONG at; }; static thread_local R ok[16], bad[16]; static thread_local unsigned okNext, badNext;
    uintptr_t a = (uintptr_t)p, b = a + n; ULONGLONG now = GetTickCount64();
    if (!p || b < a) return false;
    for (const R& r : ok) if (r.hi && a >= r.lo && b <= r.hi && now - r.at < 500) return true;
    for (const R& r : bad) if (r.hi && a == r.lo && b == r.hi && now - r.at < 500) return false;
    MEMORY_BASIC_INFORMATION mi;
    if (VirtualQuery(p, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
        uintptr_t lo = (uintptr_t)mi.BaseAddress, hi = lo + mi.RegionSize;
        if (b <= hi) { R& r = ok[okNext++ & 15]; r.lo = lo; r.hi = hi; r.at = now; return true; }
    }
    R& r = bad[badNext++ & 15]; r.lo = a; r.hi = b; r.at = now; return false;
}
// Game thread only: the heroes in the world now.
static int Heroes(Hero* out, int max) {
    int k = 0; AcquireSRWLockShared(&s_lock);
    for (int i = 0; i < s_n && k < max; i++) {
        uint8_t* c = (uint8_t*)s_comps[i];
        if (!ReadableSoon(c, 0x48) || *(void**)c != Base() + kWarpVtbl) continue;
        uint8_t* a = *(uint8_t**)(c + 8); if (!ReadableSoon(a, 0x100)) continue;
        float* m = *(float**)a; if (!ReadableSoon(m, 64) || !isfinite(m[12]) || !isfinite(m[13]) || !isfinite(m[14])) continue;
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
// (With three players or more the first other hero was often another friend's, not the host's: a friend left behind
// by the host stayed with the other friend. The host's hero is the one nearest to where the host's game says it is.)
bool LinkHostPos(float* xyz);
static bool FindPair(Hero* me, Hero* host) {
    Hero h[32]; int n = Heroes(h, 32); bool gotMe = false, gotHost = false; float hp[3], best = 1e30f;
    bool told = LinkHostPos(hp) && !(fabsf(hp[0]) < 4.0f && fabsf(hp[2]) < 4.0f);
    for (int i = 0; i < n; i++) {
        if (h[i].mine) { if (!gotMe) { *me = h[i]; gotMe = true; } continue; }
        float d = told ? (h[i].m[12] - hp[0]) * (h[i].m[12] - hp[0]) + (h[i].m[14] - hp[2]) * (h[i].m[14] - hp[2]) : 0.0f;
        if (!gotHost || d < best) { *host = h[i]; gotHost = true; best = d; }
    }
    return gotMe && gotHost;
}
static void GotoHostJob(void*) {
    Hero me, host; if (!FindPair(&me, &host)) { Log("Co-op: no other player's hero in the world yet"); return; }
    WarpBeside(me, host, "brought next to the host");
}
void CoopGotoHost() { if (s_ok && !RunOnGameThread(GotoHostJob, nullptr)) Log("Co-op: not in the game world"); }
// Teleport to a friend (the Multiplayer screen): this PC's hero goes beside the named player's hero. The name is matched
// to a hero by where that player's game says they are; a player whose hero this PC's world does not have yet (far
// away) is reached by their position, with a loading screen.
const char* LinkNameNear(const float* xyz, float maxDist); bool LinkPosOf(const char* name, float* xyz);
static char s_gotoName[40];
static void GotoPlayerJob(void*) {
    Hero h[32]; int n = Heroes(h, 32); Hero* me = nullptr; for (int i = 0; i < n; i++) if (h[i].mine) { me = &h[i]; break; }
    if (!me) { Log("Co-op: teleport: this PC's hero is not in the world"); return; }
    Hero* to = nullptr; int others = 0; Hero* only = nullptr;
    for (int i = 0; i < n; i++) if (!h[i].mine) { others++; only = &h[i]; const char* nm = LinkNameNear(&h[i].m[12], 25.f); if (nm && !strcmp(nm, s_gotoName)) { to = &h[i]; break; } }
    if (!to && others == 1) to = only;
    char why[96]; snprintf(why, sizeof why, "teleported to %s", s_gotoName);
    if (to) { WarpBeside(*me, *to, why); return; }
    float p[3]; if (!LinkPosOf(s_gotoName, p)) { Log("Co-op: teleport: %s's position is not known", s_gotoName); OverlayNotify("Could not find that player"); return; }
    Hero t = *me; alignas(16) static float m[16]; memcpy(m, me->m, sizeof m); m[12] = p[0]; m[13] = p[1]; m[14] = p[2]; t.m = m;
    WarpBeside(*me, t, why);
}
// Teleport requests (tp.cpp): this PC's hero goes to a safe place near the player who said yes. Where that player's hero
// stood a moment ago is safe: a hero was there (not inside a wall, not under the city), it was standing (the height
// steady over a second: not jumping, falling or flying), and it is near (1.5 to 15 m from where the hero is now, so
// the two do not stand inside each other). Their game tells where their hero is 4 times a second (link.cpp keeps the
// last 12 seconds); the newest such place wins. With none (the other player has been in the air, or only just
// arrived), the place their hero is now, a little above it. A place far below the city (y below -30) is never used.
int LinkTrail(uint32_t v, float (*pos)[3], ULONGLONG* at, int max);
int LinkSpots(uint32_t v, float (*pos)[3], int max);
// Where to land near player v (now: where v's hero is): a place where v's hero stood a moment ago (the trail, 4 times a
// second for 12 s) or earlier (spots it stood still at), 1.5 to 15 m away, on the ground (no height change for a second,
// walking pace) and not under the city, with no hero within 1.2 m.
static bool SafeSpot(uint32_t v, const float* now, const float (*others)[3], int nOthers, float* out) {
    auto ok = [&](const float* c) {
        if (c[1] < -30.f || !isfinite(c[0]) || !isfinite(c[1]) || !isfinite(c[2])) return false;
        float dx = c[0] - now[0], dy = c[1] - now[1], dz = c[2] - now[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d < 1.5f || d > 15.f) return false;
        for (int k = 0; k < nOthers; k++) { float ox = c[0] - others[k][0], oy = c[1] - others[k][1], oz = c[2] - others[k][2]; if (ox * ox + oy * oy + oz * oz < 1.44f) return false; }
        return true; };
    float t[48][3]; ULONGLONG at[48]; int n = LinkTrail(v, t, at, 48);
    for (int i = 2; i + 2 < n; i++) {                   // newest first; i-2..i+2 is about a second around the sample
        float* c = t[i]; bool steady = true;
        for (int j = i - 2; j <= i + 2 && steady; j++) { if (fabsf(t[j][1] - c[1]) > 0.35f) steady = false;
            if (j > i - 2) { float dx = t[j][0] - t[j - 1][0], dz = t[j][2] - t[j - 1][2]; if (dx * dx + dz * dz > 3.0f * 3.0f) steady = false; } }   // under 12 m/s
        if (steady && ok(c)) { memcpy(out, c, 12); return true; }
    }
    float s[16][3]; int k = LinkSpots(v, s, 16);
    for (int i = 0; i < k; i++) if (ok(s[i])) { memcpy(out, s[i], 12); return true; }
    return false;
}
bool CoopTeleportTo(uint32_t v, const char* name, float* landed, char* why, size_t whyN) {
    Hero h[32]; int n = Heroes(h, 32); Hero* me = nullptr; for (int i = 0; i < n; i++) if (h[i].mine) { me = &h[i]; break; }
    if (!me) { snprintf(why, whyN, "your hero is not in the world"); return false; }
    float cur[3]; bool have = false;
    for (int i = 0; i < n && !have; i++) if (!h[i].mine) { const char* nm = LinkNameNear(&h[i].m[12], 25.f); if (nm && !strcmp(nm, name)) { memcpy(cur, &h[i].m[12], 12); have = true; } }
    if (!have) have = LinkPosOf(name, cur);
    if (!have) { snprintf(why, whyN, "%s's position is not known", name); return false; }
    if (cur[1] < -30.f) { snprintf(why, whyN, "%s is somewhere no one can go", name); return false; }
    float others[32][3]; int no = 0; for (int i = 0; i < n; i++) if (!h[i].mine) memcpy(others[no++], &h[i].m[12], 12);
    float spot[3]; bool safe = SafeSpot(v, cur, others, no, spot);
    if (!safe) { memcpy(spot, cur, 12); spot[1] += 0.4f; }
    alignas(16) float m[16]; memcpy(m, me->m, sizeof m);       // this hero's own facing; only the place changes
    float d = sqrtf((m[12] - spot[0]) * (m[12] - spot[0]) + (m[13] - spot[1]) * (m[13] - spot[1]) + (m[14] - spot[2]) * (m[14] - spot[2]));
    m[12] = spot[0]; m[13] = spot[1] + 0.2f; m[14] = spot[2];
    uint8_t flags = d > kFadeDistance ? 0x80 : 0;
    typedef void (*Warp_t)(void* comp, const float* mat, uint8_t flags, void* lookAt, int extra);
    ((Warp_t)(Base() + kWarp))(me->comp, m, flags, nullptr, 0);
    Log("Co-op: teleported to %s (%.0f m%s; %s, %.1f m from them)", name, d, flags ? ", with a loading screen" : "", safe ? "where they stood a moment ago" : "where they are",
        sqrtf((spot[0] - cur[0]) * (spot[0] - cur[0]) + (spot[1] - cur[1]) * (spot[1] - cur[1]) + (spot[2] - cur[2]) * (spot[2] - cur[2])));
    landed[0] = spot[0]; landed[1] = spot[1]; landed[2] = spot[2];
    return true;
}
void CoopGotoPlayer(const char* name) {
    snprintf(s_gotoName, sizeof s_gotoName, "%s", name ? name : "");
    if (!s_ok || !RunOnGameThread(GotoPlayerJob, nullptr)) { Log("Co-op: teleport: not in the game world"); OverlayNotify("Teleporting works in the game world"); }
}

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
    if (fabsf(host.m[12]) < 4.0f && fabsf(host.m[14]) < 4.0f) { s_farSince = 0; return; }    // the host's new hero, not placed yet (a world load)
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
    // The groups the world keeps loaded follow a set in the game state object (0x12a3230() +0x450, 1024 bits: word
    // (0x3ff - group) / 32, bit group % 32), copied by 0x1260fc0 every update. (+0x50 and +0x250 are 4096-bit flag sets.)
    uint8_t* gsObj = ((uint8_t* (*)())(Base() + 0x12a3230))();
    if (!Readable(gsObj, 0x560)) { Log("zones: no game state object"); return; }
    uint32_t* word = (uint32_t*)(gsObj + 0x450 + ((0x3ff - s_group) >> 5) * 4);
    Log("zones: group %d was %s in the game state; switching it on", s_group, (*word >> (s_group & 31) & 1) ? "on" : "off");
    *word |= 1u << (s_group & 31);
}
static void GameStateJob(void*) {   // the overlay groups the game state wants, and the ones the world has active
    uint8_t* w = *(uint8_t**)(Base() + 0x4203580); uint8_t* gsObj = ((uint8_t* (*)())(Base() + 0x12a3230))();
    Log("zones: world %p, game state object %p (group set at %p)", w, gsObj, gsObj ? gsObj + 0x450 : nullptr);
    if (!Readable(gsObj, 0x560) || !Readable(w, 0x182c0)) return;
    char a[1024] = "", b[1024] = ""; size_t ka = 0, kb = 0;
    for (int g = 0; g < 0x400; g++) {
        int word = (0x3ff - g) >> 5;
        if ((*(uint32_t*)(gsObj + 0x450 + word * 4) >> (g & 31) & 1) && ka < sizeof a - 8) ka += snprintf(a + ka, sizeof a - ka, " %d", g);
        if ((*(uint32_t*)(w + 0x182bc + word * 4) >> (g & 31) & 1) && kb < sizeof b - 8) kb += snprintf(b + kb, sizeof b - kb, " %d", g);
    }
    Log("zones: wanted:%s", a); Log("zones: active:%s", b);
    Log("zones: game mode %d, game state +4e0 %d", ((int (*)())(Base() + 0x12aa140))(), gsObj[0x4e0]);
}
// The game mode: [0x12a70f0() + 0x260], read through 0x12aa140 by 140 places; 77 of them check for 1 (Chaos Squad).
static int s_mode = 0;
static void ModeJob(void*) {
    uint8_t* o = ((uint8_t* (*)())(Base() + 0x12a70f0))(); if (!Readable(o, 0x270)) { Log("zones: no game mode object"); return; }
    Log("zones: game mode %d -> %d (object %p)", *(int*)(o + 0x260), s_mode, o); *(int*)(o + 0x260) = s_mode;
}
// The game's own way to switch an overlay group on: 0x12a4000(game state, group) sends a "set" change (type 4) through
// 0x12a46a0 to the game state's handler 0x12a3650 (types: 0/1 set/clear flags +0x50, 2/3 clear/set flags +0x250, 4/5
// set/clear groups +0x450, 6/7 set/clear +0x578, 8 clear all). The world calls it by group name hash (0x12609c0).
static void ActivateJob(void*) {
    uint8_t* gsObj = ((uint8_t* (*)())(Base() + 0x12a3230))(); if (!Readable(gsObj, 0x560)) return;
    bool ok = ((bool (*)(void*, int))(Base() + 0x12a4000))(gsObj, s_group);
    Log("zones: asked the game to switch group %d on -> %d", s_group, ok);
}
// Who asks for overlay changes: a log of 0x12a46a0(game state, type, uint16 list, count) calls with their caller.
typedef void (*SendChange_t)(void* gs, uint8_t type, const uint16_t* list, int count, void* extra);
static SendChange_t o_SendChange; static volatile LONG s_changeLog = 0;
static void Hook_SendChange(void* gs, uint8_t type, const uint16_t* list, int count, void* extra) {
    if (s_changeLog > 0) { InterlockedDecrement(&s_changeLog);
        char l[256] = ""; size_t k = 0; for (int i = 0; i < count && i < 24 && list; i++) k += snprintf(l + k, sizeof l - k, " %u", list[i]);
        void* fr[8]; USHORT n = RtlCaptureStackBackTrace(1, 8, fr, nullptr); char c[160] = ""; size_t kc = 0;
        for (USHORT i = 0; i < n && kc < sizeof c - 20; i++) { uintptr_t a = (uintptr_t)fr[i]; if (a > (uintptr_t)Base() && a < (uintptr_t)Base() + 0x6000000) kc += snprintf(c + kc, sizeof c - kc, " +0x%llx", (unsigned long long)(a - (uintptr_t)Base())); }
        if (type != 0 || count > 1) Log("zones: change type %u, %d item(s):%s  (from%s)", type, count, l, c); }
    o_SendChange(gs, type, list, count, extra);
}
// The overlay rule manager (global 0x365b488): a list at +0x10 (count +0x18) of 0x18-byte rules: +0 a condition object
// (vtable +0x58 evaluates it), +8 the overlay group's name hash, +0xc an id, +0x10 state (0 off, 1 on, 2 switched off,
// 3 waiting), +0x14 the last condition result (3 true). 0x12d9a80(manager, rule) evaluates one rule and switches its
// group on or off by name (0x12609c0 / 0x1260a30). A condition calls it when its value changes (0x12d9410).
static void RulesJob(void* recheck) {
    uint8_t* m = Base() + 0x365b488; int n = *(int*)(m + 0x18); uint8_t* list = *(uint8_t**)(m + 0x10);
    uint8_t* w = *(uint8_t**)(Base() + 0x4203580);
    Log("zones: %d overlay rule(s)%s", n, recheck ? ", checking them all again" : "");
    if (n <= 0 || n > 4096 || !Readable(list, (size_t)n * 0x18)) return;
    for (int i = 0; i < n; i++) {
        uint8_t* r = list + i * 0x18; uint32_t h = *(uint32_t*)(r + 8); int g = -1;
        if (Readable(w, 0x182c0)) { int ng = *(int*)(w + 0x182b0); uint8_t* gr = *(uint8_t**)(w + 0x182a8); for (int k = 0; k < ng; k++) if (*(uint32_t*)(gr + k * 0x20) == h) { g = k; break; } }
        int before = *(int*)(r + 0x10);
        if (recheck) ((void (*)(void*, int))(Base() + 0x12d9a80))(m, i);
        void* cond = *(void**)r; uintptr_t vt = Readable(cond, 8) ? *(uintptr_t*)cond - (uintptr_t)Base() : 0;
        if (!recheck || before != *(int*)(r + 0x10)) Log("zones:   rule %d: group %d, state %d -> %d, condition %d (vtable +0x%llx)", i, g, before, *(int*)(r + 0x10), *(int*)(r + 0x14), (unsigned long long)vt);
    }
}
// Developer: the stutter test. This PC's hero is carried round a circle (radius 250 m, 30 m above where it started) at a
// set speed, warped a little further every game tick, while the frame times are recorded: the world streams in as fast
// as it does when the player grinds and air-dashes across the city.
static float s_runSpeed = 30.0f; static ULONGLONG s_runEnd = 0, s_runLast = 0; static double s_runAngle = 0; static float s_runCenter[3], s_runY = 0;
static double s_runDist = 0;
void FrameTimesStart(); void FrameTimesStop(const char* label);
static void RunJob(void*) {
    Hero h[32]; int n = Heroes(h, 32); Hero* me = nullptr; for (int i = 0; i < n; i++) if (h[i].mine) { me = &h[i]; break; }
    ULONGLONG now = GetTickCount64();
    if (!me) { Log("dev: speed run: no hero of this PC"); s_runEnd = 0; FrameTimesStop("speed run, stopped"); return; }
    const float R = 250.0f;
    if (!s_runLast) { s_runCenter[0] = me->m[12] - R; s_runCenter[2] = me->m[14]; s_runY = me->m[13] + 30.0f; s_runAngle = 0; s_runDist = 0; s_runLast = now; FrameTimesStart();
        Log("dev: speed run at %.0f m/s from %.0f %.0f %.0f", s_runSpeed, me->m[12], me->m[13], me->m[14]); }
    double dt = (now - s_runLast) / 1000.0; if (dt > 0.25) dt = 0.25; s_runLast = now;
    s_runAngle += s_runSpeed * dt / R; s_runDist += s_runSpeed * dt;
    alignas(16) float m[16]; memcpy(m, me->m, sizeof m);
    m[12] = s_runCenter[0] + R * (float)cos(s_runAngle); m[13] = s_runY; m[14] = s_runCenter[2] + R * (float)sin(s_runAngle); m[3] = m[7] = m[11] = 0; m[15] = 1;
    typedef void (*Warp_t)(void* comp, const float* mat, uint8_t flags, void* lookAt, int extra);
    ((Warp_t)(Base() + kWarp))(me->comp, m, 0, nullptr, 0);
    if (now < s_runEnd) RunOnGameThread(RunJob, nullptr);
    else { char l[64]; snprintf(l, sizeof l, "speed run %.0f m/s, %.0f m", s_runSpeed, s_runDist); FrameTimesStop(l); s_runLast = 0; s_runEnd = 0; }
}
#ifdef SOR_DEV
// Dev: "coop warp x,y,z" puts this PC's hero there (with the loading screen when far).
static float s_warpTo[3];
static void WarpJob(void*) {
    Hero h[32]; int n = Heroes(h, 32); Hero* me = nullptr; for (int i = 0; i < n; i++) if (h[i].mine) { me = &h[i]; break; }
    if (!me) { Log("dev: warp: no hero of this PC"); return; }
    alignas(16) float m[16]; memcpy(m, me->m, sizeof m); m[12] = s_warpTo[0]; m[13] = s_warpTo[1]; m[14] = s_warpTo[2]; m[3] = m[7] = m[11] = 0; m[15] = 1;
    float dx = me->m[12] - m[12], dy = me->m[13] - m[13], dz = me->m[14] - m[14]; float d = sqrtf(dx * dx + dy * dy + dz * dz);
    typedef void (*Warp_t)(void* comp, const float* mat, uint8_t flags, void* lookAt, int extra);
    ((Warp_t)(Base() + kWarp))(me->comp, m, d > kFadeDistance ? 0x80 : 0, nullptr, 0);
    Log("dev: warp to %.1f %.1f %.1f (%.0f m)", m[12], m[13], m[14], d);
}
// Dev: what a HUD marker's data holds, beside the heroes (to find how a friend's marker points at its hero).
static volatile LONG s_markReset = 0, s_markBrief = 0;
void CoopDumpMarker(const uint8_t* data) {
    static const uint8_t* seen[24]; static int nSeen = 0; static int dumps = 0;
    if (InterlockedExchange(&s_markReset, 0)) { nSeen = 0; dumps = 0; }
    for (int i = 0; i < nSeen; i++) if (seen[i] == data) return;
    if (nSeen >= 24 || dumps >= 24) return; seen[nSeen++] = data; dumps++;
    if (s_markBrief) { const float* at = (const float*)(data + 0xc); Log("dev: mark %.1f,%.1f,%.1f kind %u text \"%.16s\"", at[0], at[1], at[2], *(uint32_t*)data, (const char*)(data + 0x40)); return; }
    Hero h[16]; int n = Heroes(h, 16);
    const float* at = (const float*)(data + 0xc); float best = 1e9f; int bi = -1;
    for (int i = 0; i < n; i++) { float dx = h[i].m[12] - at[0], dy = h[i].m[13] - at[1], dz = h[i].m[14] - at[2], d = sqrtf(dx * dx + dy * dy + dz * dz); if (d < best) { best = d; bi = i; } }
    Log("dev: marker %p at %.1f %.1f %.1f flags %08x text \"%.32s\"; nearest hero %d (%s) %.1f m: comp %p actor %p", data, at[0], at[1], at[2], *(uint32_t*)(data + 0x18), (const char*)(data + 0x40),
        bi, bi >= 0 && h[bi].mine ? "mine" : "other", best, bi >= 0 ? h[bi].comp : nullptr, bi >= 0 ? (void*)h[bi].actor : nullptr);
    char line[200]; for (int r = 0; r < 0x1a0; r += 32) { int k = snprintf(line, sizeof line, "  +%03x", r); for (int j = 0; j < 32; j += 8) k += snprintf(line + k, sizeof line - k, " %016llx", *(unsigned long long*)(data + r + j)); Log("%s", line); }
}
#endif
void CoopDev(const char* what) {
    if (what && !strncmp(what, "speed", 5)) { s_runSpeed = (float)atof(what + 5); if (s_runSpeed <= 0) s_runSpeed = 30; s_runEnd = GetTickCount64() + 45000; s_runLast = 0;
        if (!RunOnGameThread(RunJob, nullptr)) Log("dev: not in the game world"); return; }
    if (what && !strncmp(what, "still", 5)) { FrameTimesStart(); CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { Sleep(20000); FrameTimesStop("standing still, 20 s"); return 0; }, nullptr, 0, nullptr)); return; }
    if (what && !strcmp(what, "rules")) { RunOnGameThread(RulesJob, nullptr); return; }
    if (what && !strcmp(what, "recheck")) { RunOnGameThread(RulesJob, (void*)1); return; }
    if (what && !strncmp(what, "changes", 7)) {
        if (!o_SendChange && MH_CreateHook(Base() + 0x12a46a0, (void*)Hook_SendChange, (void**)&o_SendChange) == MH_OK) MH_EnableHook(Base() + 0x12a46a0);
        InterlockedExchange(&s_changeLog, 200); Log("zones: logging the next 200 overlay and flag changes"); return; }
    if (what && !strncmp(what, "activate", 8)) { s_group = atoi(what + 8); if (!RunOnGameThread(ActivateJob, nullptr)) Log("zones: not in the world"); return; }
    if (what && !strncmp(what, "mode", 4)) { s_mode = atoi(what + 4); if (!RunOnGameThread(ModeJob, nullptr)) Log("zones: not in the world"); return; }
    if (what && !strcmp(what, "gs")) { if (!RunOnGameThread(GameStateJob, nullptr)) Log("zones: not in the world"); return; }
    if (what && !strncmp(what, "groupd", 6)) {   // the same, one second later (to set a write watch first)
        s_group = atoi(what + 6);
        CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { Sleep(1000); RunOnGameThread(GroupJob, nullptr); return 0; }, nullptr, 0, nullptr)); return; }
    if (what && !strncmp(what, "group", 5)) { s_group = atoi(what + 5); if (!RunOnGameThread(GroupJob, nullptr)) Log("zones: not in the world"); return; }
    if (what && !strcmp(what, "waitzones")) { RunOnGameThread([](void*) {   // the zones the world load (state 12, 0x1261d92) still waits for
        uint8_t* w = Base() + 0x3adef80; uint8_t* lvl = *(uint8_t**)(w + 0x10); int n = lvl ? *(int*)(lvl + 0x48) : 0;
        Log("dev: world load state %d, busy flag %d, %d zones", *(int*)(w + 0x1833c), w[0x173f8], n);
        typedef bool (*Loaded_t)(int); typedef const char* (*Name_t)(void*, int); int shown = 0;
        for (int z = 0; z < n && z < 0x1000; z++) {
            uint32_t bit = 1u << (z & 31); int word = (0xfff - z) >> 5;
            bool wanted = (*(uint32_t*)(w + 0x218 + word * 4) & bit) != 0, skip = (*(uint32_t*)(w + 0xe18 + word * 4) & bit) != 0;
            if (!wanted || skip) continue;
            bool loaded = ((Loaded_t)(Base() + 0x1858490))(z + 3);
            if (!loaded && shown++ < 40) Log("dev:   waiting for zone %d %s", z, ((Name_t)(Base() + 0x1941b60))(lvl, z));
        }
        Log("dev: %d zone(s) not loaded", shown); }, nullptr); return; }
    if (what && !strcmp(what, "makeheroes")) { RunOnGameThread([](void*) { Log("dev: make heroes now"); ((bool (*)(void*))(Base() + 0x48e680))(Base() + 0x316bd50); }, nullptr); return; }
    if (what && !strcmp(what, "marks")) { InterlockedExchange(&s_markBrief, 1); InterlockedExchange(&s_markReset, 1); return; }
    if (what && !strncmp(what, "warp", 4)) { if (sscanf(what + 4, "%f,%f,%f", &s_warpTo[0], &s_warpTo[1], &s_warpTo[2]) == 3 && !RunOnGameThread(WarpJob, nullptr)) Log("dev: not in the world"); return; }
    if (what && !strncmp(what, "dist", 4)) { kFollowDistance = (float)atof(what + 4); Log("Co-op: follow distance %.0f m", kFollowDistance); return; }
    void (*fn)(void*) = what && !strcmp(what, "goto") ? GotoHostJob : what && !strcmp(what, "zones") ? ZonesJob : InfoJob;
    if (!RunOnGameThread(fn, nullptr)) Log("Co-op: not in the game world");
}
#endif
// Puts this PC's hero at a place (game thread only), with the loading screen that waits for the world there (flag 0x80).
bool CoopWarpMe(const float* at) {
    Hero h[32]; int n = Heroes(h, 32); Hero* me = nullptr; for (int i = 0; i < n; i++) if (h[i].mine) { me = &h[i]; break; }
    if (!me) return false;
    alignas(16) float m[16]; memcpy(m, me->m, sizeof m); m[12] = at[0]; m[13] = at[1] + 0.3f; m[14] = at[2]; m[3] = m[7] = m[11] = 0; m[15] = 1;
    typedef void (*Warp_t)(void* comp, const float* mat, uint8_t flags, void* lookAt, int extra);
    ((Warp_t)(Base() + kWarp))(me->comp, m, 0x80, nullptr, 0);
    return true;
}
#ifdef SOR_DEV
// Developer: every hero this game has and where (heroes), on the game thread, with the time: comparing a player's own
// line with the other copies' lines at the same moment shows how far their views of that hero are apart.
static void HeroesJob(void*) {
    Hero h[16]; int n = Heroes(h, 16); char t[600]; size_t l = 0;
    for (int i = 0; i < n && l < sizeof t - 80; i++) l += snprintf(t + l, sizeof t - l, " [%s %.2f %.2f %.2f]", h[i].mine ? "mine" : "other", h[i].m[12], h[i].m[13], h[i].m[14]);
    Log("dev: heroes %d:%s (fps %.0f)", n, t, g_fps);
}
void CoopDevHeroes() { if (!RunOnGameThread(HeroesJob, nullptr)) Log("dev: not in the game world"); }
#endif
// This PC's hero's heading, in degrees, for the arrow on the other players' maps (the map's own convention: see SorAllies).
volatile float g_mapYawAdd = 0, g_mapYawSign = -1;      // checked in the game: matches the heading it gives its own arrow
bool CoopMyHeroYaw(float* deg) {
    Hero h[16]; int n = Heroes(h, 16);
    for (int i = 0; i < n; i++) if (h[i].mine) { float fx = h[i].m[8], fz = h[i].m[10]; if (fx * fx + fz * fz < 1e-6f) return false;
        *deg = g_mapYawSign * atan2f(fx, fz) * 57.29578f + g_mapYawAdd; return true; }
    return false;
}
// Another player's hero (the oldest one this PC sees: the host's), game thread only.
bool CoopOtherHeroPos(float* xyz) {
    Hero h[16]; int n = Heroes(h, 16);
    for (int i = 0; i < n; i++) if (!h[i].mine) { xyz[0] = h[i].m[12]; xyz[1] = h[i].m[13]; xyz[2] = h[i].m[14]; return true; }
    return false;
}
// Whether an actor is a hero in the world: where it is and whether it is this PC's (game thread only).
bool CoopHeroOfActor(const void* actor, float* xyz, bool* mine) {
    Hero h[16]; int n = Heroes(h, 16);
    for (int i = 0; i < n; i++) if (h[i].actor == actor) { xyz[0] = h[i].m[12]; xyz[1] = h[i].m[13]; xyz[2] = h[i].m[14]; *mine = h[i].mine; return true; }
    return false;
}
// This PC's hero's position (game thread only): the link tells the other players, so the names over heroes are right.
bool CoopMyHeroPos(float* xyz) {
    Hero h[16]; int n = Heroes(h, 16);
    for (int i = 0; i < n; i++) if (h[i].mine) { xyz[0] = h[i].m[12]; xyz[1] = h[i].m[13]; xyz[2] = h[i].m[14]; return true; }
    return false;
}
void InstallCoop() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    if (!Matches(kWarpInit, "4c8bdc49895b08574881eca0000000") || !Matches(kWarpFree, "48895c2408574883ec208bda488bf9") ||
        !Matches(kWarp, "488bc455565741564157488da878feffff") || !Matches(kOwnedHere, "40534883ec20488bd9")) { Log("Co-op: hero warp code not as expected, following the host is off"); return; }
    if (MH_CreateHook(Base() + kWarpInit, (void*)Hook_WarpInit, (void**)&o_WarpInit) != MH_OK || MH_EnableHook(Base() + kWarpInit) != MH_OK ||
        MH_CreateHook(Base() + kWarpFree, (void*)Hook_WarpFree, (void**)&o_WarpFree) != MH_OK || MH_EnableHook(Base() + kWarpFree) != MH_OK) { Log("Co-op: could not hook the hero warp"); return; }
    s_ok = true; Log("Co-op: following the host is ready");
#ifdef SOR_DEV
    extern void RiotDevHooks(); RiotDevHooks();
#endif
}

#ifdef SOR_DEV
// Developer research, Chaos Squad: "chaos list" the riot missions (the table 0x31a6ef0: +0x10 its config, whose +0x38 is
// the list: names at +0x38, count at +0x50; a mission's ID is the CRC 0x1e41fe0 of its name); "chaos start <n> [phase]"
// starts one the way the voting screen does (0x54e310): the riot component (type 0x3c67d40) on the actor 0x1290680
// gives, then 0x5a5390(component, ID, phase, false). Needs the Chaos Squad mode (coop mode1, coop recheck) first.
static int s_chaosStart = -1, s_chaosPhase = 0; static char s_chaosName[64];
// Logs of GameManagerRiotSquad: activation (vtable slot 7, 0x5590d0), its host start (0x55f650) and the game manager
// spawn at world load (0x12a9fd0, which picks the actor by the game mode).
typedef void (*Riot1_t)(void*); static Riot1_t o_RiotAct, o_RiotHostStart;
static void Hook_RiotAct(void* m) { Log("dev: riot: GameManagerRiotSquad %p activates", m); o_RiotAct(m); }
static void Hook_RiotHostStart(void* m) { Log("dev: riot: host start %p", m); o_RiotHostStart(m); }
// The game manager's "spawn me" request (message 0): sent by a player's game with 0x12ab180, handled by the owner's
// game manager in 0x12aac10.
typedef void* (*Any4_t)(void*, void*, void*, void*); static Any4_t o_SpawnSend, o_SpawnRecv;
static void DevHeroList(const char* why) {
    Hero h[16]; int n = Heroes(h, 16); char t[600]; size_t l = 0;
    for (int i = 0; i < n && l < sizeof t - 80; i++) l += snprintf(t + l, sizeof t - l, " [%s %.1f %.1f %.1f]", h[i].mine ? "mine" : "other", h[i].m[12], h[i].m[13], h[i].m[14]);
    void* st[14]; USHORT k = RtlCaptureStackBackTrace(1, 14, st, nullptr); char chain[200] = ""; size_t cl = 0;
    for (USHORT i = 0; i < k && cl < sizeof chain - 16; i++) { uintptr_t v = (uintptr_t)st[i]; if (v >= (uintptr_t)Base() && v < (uintptr_t)Base() + 0x5000000) cl += snprintf(chain + cl, sizeof chain - cl, " +%llx", (unsigned long long)(v - (uintptr_t)Base())); }
    Log("dev: %s: heroes %d:%s; from%s", why, n, t, chain);
}
static void* Hook_SpawnSend(void* m, void* a, void* b, void* c) {
    Log("dev: spawn request sent by game manager %p (vtable +0x%llx, net byte %d)", m, m ? (unsigned long long)(*(uintptr_t*)m - (uintptr_t)Base()) : 0ull, m ? ((uint8_t*)m)[0x6e] : -1);
    { static ULONGLONG last = 0; ULONGLONG t = GetTickCount64(); if (t - last > 1500) { last = t; DevHeroList("spawn request"); } }
    return o_SpawnSend(m, a, b, c);
}
static void* Hook_SpawnRecv(void* m, void* a, void* b, void* c) {
    Log("dev: spawn request received by game manager %p (vtable +0x%llx)", m, m ? (unsigned long long)(*(uintptr_t*)m - (uintptr_t)Base()) : 0ull);
    { static ULONGLONG last = 0; ULONGLONG t = GetTickCount64(); if (t - last > 1500) { last = t; DevHeroList("spawn answer"); } }
    return o_SpawnRecv(m, a, b, c);
}
// Where heroes are made: HeroSystem (vtable 0x24a87e0) slot 13 (0x48e680) runs 0x12902f0, which asks the game manager
// (vtable slot 17, riot 0x559160) for each local player's spawn point and makes the hero with 0x1290160.
typedef void* (*Any6_t)(void*, void*, void*, void*, void*, void*); static Any6_t o_HeroSys13, o_SpawnAll, o_RiotSpawnPt;
static void* Hook_HeroSys13(void* a, void* b, void* c, void* d, void* e, void* f) {
    void* stack[12]; USHORT k = RtlCaptureStackBackTrace(0, 12, stack, nullptr); char chain[256] = ""; size_t l = 0;
    for (USHORT i = 0; i < k && l < sizeof chain - 16; i++) { uintptr_t v = (uintptr_t)stack[i]; if (v >= (uintptr_t)Base() && v < (uintptr_t)Base() + 0x5000000) l += snprintf(chain + l, sizeof chain - l, " +%llx", (unsigned long long)(v - (uintptr_t)Base())); }
    Log("dev: hero system: make heroes, called from%s", chain); void* r = o_HeroSys13(a, b, c, d, e, f); Log("dev: hero system: make heroes -> %d", (int)(uintptr_t)r & 0xff); return r; }
static void* Hook_SpawnAll(void* a, void* b, void* c, void* d, void* e, void* f) { Log("dev: spawn all players"); return o_SpawnAll(a, b, c, d, e, f); }
static void* Hook_RiotSpawnPt(void* a, void* b, void* c, void* d, void* e, void* f) {
    void* r = o_RiotSpawnPt(a, b, c, d, e, f); const float* m = (const float*)c;
    Log("dev: riot spawn point %.1f %.1f %.1f", m ? m[12] : 0, m ? m[13] : 0, m ? m[14] : 0); return r;
}
void RiotDevHooks() {
    struct { uint32_t rva; void* fn; void** o; } g[] = { {0x48e680, (void*)Hook_HeroSys13, (void**)&o_HeroSys13}, {0x12902f0, (void*)Hook_SpawnAll, (void**)&o_SpawnAll} };     // 0x1290160 (a hero made): chaos.cpp
    for (auto& x : g) if (MH_CreateHook(Base() + x.rva, x.fn, x.o) == MH_OK) MH_EnableHook(Base() + x.rva);
    struct { uint32_t rva; void* fn; void** o; } h[] = { {0x5590d0, (void*)Hook_RiotAct, (void**)&o_RiotAct},
        {0x55f650, (void*)Hook_RiotHostStart, (void**)&o_RiotHostStart}, {0x12ab180, (void*)Hook_SpawnSend, (void**)&o_SpawnSend},
        {0x12aac10, (void*)Hook_SpawnRecv, (void**)&o_SpawnRecv} };
    for (auto& x : h) if (MH_CreateHook(Base() + x.rva, x.fn, x.o) == MH_OK) MH_EnableHook(Base() + x.rva);
}
static void* GetComp(uint8_t* actor, uint32_t type) {
    uint8_t* B = Base();
    if (*(uint16_t*)(actor + 0x88)) return ((void* (*)(void*, void*))(B + 0x198b8c0))(actor + 0x80, B + type);
    return ((void* (*)(void*, void*))(B + 0x17ebe20))(actor + 0x58, B + type);
}
static void ChaosJob(void*) {
    uint8_t* B = Base(); uint8_t* tbl = B + 0x31a6ef0; uint8_t* conf = *(uint8_t**)(tbl + 0x10);
    uint8_t* list = conf ? *(uint8_t**)(conf + 0x38) : nullptr;
    int n = list ? (int)*(uint32_t*)(list + 0x50) : 0; const char** names = list ? *(const char***)(list + 0x38) : nullptr;
    Log("dev: Chaos Squad missions: %d (table config %p)", n, (void*)conf);
    uint8_t* actor = (uint8_t*)((void* (*)(void*))(B + 0x1290680))(B + 0x316bd50);
    void* comp = actor ? GetComp(actor, 0x3c67d40) : nullptr;
    Log("dev: riot actor %p, riot component %p, game mode %d", (void*)actor, comp, *(int*)(((uint8_t* (*)())(B + 0x12a70f0))() + 0x260));
    for (int i = 0; i < n && names; i++) {
        const char* nm = names[i]; uint32_t id = nm ? ((uint32_t (*)(const char*, uint32_t))(B + 0x1e41fe0))(nm, 0xedb88320) : 0;
        if (s_chaosStart < 0) Log("dev: mission %d: %s (id %08x)", i, nm ? nm : "?", id);
        else if (i == s_chaosStart || (s_chaosName[0] && nm && !_stricmp(nm, s_chaosName))) {
            if (!comp) { Log("dev: no riot component: Chaos Squad mode is not running"); break; }
            Log("dev: starting Chaos Squad mission %d %s (id %08x), phase %d", i, nm, id, s_chaosPhase);
            ((void (*)(void*, uint32_t, int, bool))(B + 0x5a5390))(comp, id, s_chaosPhase, false);
            Log("dev: Chaos Squad mission start returned"); s_chaosName[0] = 0;
        }
    }
    if (s_chaosName[0] && s_chaosStart == 100000) {     // a name the table above did not have: its ID is the CRC of the name
        uint32_t id = ((uint32_t (*)(const char*, uint32_t))(B + 0x1e41fe0))(s_chaosName, 0xedb88320);
        if (!comp) Log("dev: no riot component: Chaos Squad mode is not running");
        else { Log("dev: starting Chaos Squad mission %s (id %08x), phase %d", s_chaosName, id, s_chaosPhase);
               ((void (*)(void*, uint32_t, int, bool))(B + 0x5a5390))(comp, id, s_chaosPhase, false); Log("dev: Chaos Squad mission start returned"); }
    }
    s_chaosStart = -1;
}
// "riot info": the current game manager (0x12aa0d0: the component of the actor 0x12a9fd0 spawned for the game mode when
// the world loaded: GameManagerCampaign, vtable 0x24c0180, or GameManagerRiotSquad, vtable 0x24c0278) and, for Chaos
// Squad's, its fields.
static int s_riotAct = 0; static char s_riotArea[32] = "Area1";
static void RiotInfoJob(void*) {
    uint8_t* B = Base();
    uint8_t* gm = ((uint8_t* (*)())(B + 0x12aa0d0))();
    int mode = ((int (*)())(B + 0x12aa140))();
    uintptr_t vt = gm ? *(uintptr_t*)gm - (uintptr_t)B : 0;
    Log("dev: riot: game mode %d, game manager %p (vtable +0x%llx: %s)", mode, gm, (unsigned long long)vt,
        vt == 0x24c0278 ? "GameManagerRiotSquad" : vt == 0x24c0180 ? "GameManagerCampaign" : "?");
    int na = 0; uint8_t* gs = ((uint8_t* (*)())(B + 0x12a3230))();
    uint32_t* a = gs ? ((uint32_t* (*)(void*, int*))(B + 0x12a3240))(gs, &na) : nullptr;
    char list[160] = ""; for (int i = 0; i < na && a && i < 16; i++) { size_t l = strlen(list); snprintf(list + l, sizeof list - l, " %08x", a[i]); }
    Log("dev: riot: %d area(s):%s", na, list);
    if (gm && vt == 0x24c0278 && s_riotAct == 1) { Log("dev: riot: host start again"); ((void (*)(void*))(B + 0x55f650))(gm); }
    if (gs && s_riotAct == 2) {   // set the area list to one area by name (Area1..Area6, HorrorNight)
        const char* names[1] = { s_riotArea };
        ((void (*)(void*, const char**, int))(B + 0x12a49d0))(gs, names, 1);
        ((void (*)(void*, const char**, int))(B + 0x12a4ea0))(gs, names, 1);
        Log("dev: riot: area list set to %s", s_riotArea);
    }
    s_riotAct = 0;
    if (gm && vt == 0x24c0278) {
        for (int o = 0x60; o < 0x318; o += 0x20) {
            uint32_t* d = (uint32_t*)(gm + o);
            Log("dev: riot +%03x: %08x %08x %08x %08x %08x %08x %08x %08x", o, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
        }
    }
}
void ChaosDev(const char* what, const char* a, const char* b) {
    if (what && !strcmp(what, "host")) { s_riotAct = 1; what = "info"; }
    if (what && !strncmp(what, "area", 4) && what[4]) { snprintf(s_riotArea, sizeof s_riotArea, "%s", what + 4); s_riotAct = 2; what = "info"; }
    if (what && !strcmp(what, "info")) { if (!RunOnGameThread(RiotInfoJob, nullptr)) Log("dev: not in the world"); return; }
    s_chaosStart = what && !strcmp(what, "start") && a ? atoi(a) : -1; s_chaosPhase = b ? atoi(b) : 0;
    s_chaosName[0] = 0; if (s_chaosStart >= 0 && a && !isdigit((unsigned char)a[0])) { snprintf(s_chaosName, sizeof s_chaosName, "%s", a); s_chaosStart = 100000; }
    if (!RunOnGameThread(ChaosJob, nullptr)) Log("dev: not in the world");
}
#endif
