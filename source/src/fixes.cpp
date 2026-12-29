// Fixes inside the game's own code (2018 Steam build only; each site is checked byte for byte first).
//
// Keybinds. The Controls > Keybinds screen keeps 27 rows; each row is an input action (by its hash) and, for the two-way
// ones, a direction. "Apply Changes" (0x288190) copies the 27 keys into the profile and rebinds the input system.
// PCGamingWiki: Next Weapon and Previous Weapon (one action, 0x633b7eab, +1 and -1) swap whenever you apply, and a change
// does not take until you leave the menu. Both are real (tested in 1.5 through the game's own lookup, 0x379ed0):
//  - the rebind (0x287890) gives the Next Weapon row's key to the -1 binding and the Previous Weapon row's to +1, while
//    the screen shows each row from its binding; so after Apply the two came back the other way round. The fix applies
//    the two keys the other way round when that happens, so the binding and the screen agree (the profile keeps the
//    game's own order, so saves stay as the game writes them and nothing changes for a player without the mod);
//  - Apply changed only the profile: the player's live copy of the bindings (0x37a110) was refreshed only on leaving the
//    menu or loading. The fix copies them over right after Apply.
// The game's two mouse wheel pictures are also the wrong way round (the Options menu patch swaps them).
#include "common.h"
#include "MinHook.h"
#include <tlhelp32.h>

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}

// ------------------------------------------------------------ keybinds
static const uint32_t kApply = 0x288190, kLookup = 0x379ed0, kProfile = 0x39d1ef0;
struct Row { uint32_t action; float dir; };
static const Row kRows[27] = {
    {0x73420c96, 1}, {0x73420c96, 0}, {0x04453c00, 0}, {0x04453c00, -1}, {0xd69724b0, 0}, {0x0f4791d0, 0}, {0x5a1ef6a4, 0},
    {0xbba2ea1a, 0}, {0x85920bad, 0}, {0x29fa2b69, 0}, {0x2221b6d3, 0}, {0xebf491a1, 0}, {0x633b7eab, 1}, {0x633b7eab, -1},
    {0x312a90a7, 0}, {0xa823c11d, 0}, {0xdf24f18b, 0}, {0x41406428, 0}, {0x364754be, 0}, {0xaf4e0504, 0}, {0xd8493592, 0},
    {0x48f62803, 0}, {0x56072046, 0}, {0x326c8886, 0}, {0x3cb700b4, 0}, {0xc863b5e5, 0}, {0x144f5fe2, 0} };
enum { kNext = 12, kPrev = 13 };
typedef void (*Apply_t)(void* profile, int* keys);
typedef int (*Lookup_t)(uint32_t action, float dir);
static Apply_t o_Apply; static Lookup_t s_lookup;
static bool s_kbOk = false;

static int Differences(const int* want, int* got) {
    int n = 0; for (int i = 0; i < 27; i++) { got[i] = s_lookup(kRows[i].action, kRows[i].dir); if (got[i] != want[i]) n++; } return n;
}
// The bindings the player plays with are a copy: Apply (0x288190) changes the profile's, and the game copies them to the
// player (0x37a110) only at other times (leaving the Options menu, loading), so a change did not take until then
// (PCGamingWiki: apply, leave the menu, come back, apply again). The fix copies them over right after Apply.
static const uint32_t kPushToPlayer = 0x37a110;
static bool s_pushOk = false;
static void PushToPlayer() { if (s_pushOk) ((void (*)())(Base() + kPushToPlayer))(); }
#ifdef SOR_DEV   // developer study: the two rows read the other way round in the rebind itself (not used: see above)
// The rebind (0x287890) gave the key of the Next Weapon row to the "previous" binding and the Previous Weapon key to
// "next": a key set for Next Weapon switched to the previous weapon (PCGamingWiki: "the keys for Next Weapon and
// Previous Weapon swap whenever you apply"). The two rows are read the other way round (each with its own default).
static bool s_rowsPatched = false;
static bool PatchWeaponRows(bool on) {
    // mov rax,[rip+d] (row 12 -> binding +0xe08), lea edx,[rax+0xd]; mov rax,[rip+d] (row 13 -> +0xe98), lea edx,[rax+0xe]
    uint8_t* a = Base() + 0x287b69; uint8_t* b = Base() + 0x287b9e; uint8_t* la = Base() + 0x287b7c; uint8_t* lb = Base() + 0x287bb1;
    int32_t want12 = (int32_t)(0x39d3dd0 - 0x287b70), want13 = (int32_t)(0x39d3dd4 - 0x287ba5);       // as built: row 12 then row 13
    int32_t da, db; memcpy(&da, a + 3, 4); memcpy(&db, b + 3, 4);
    bool built = da == want12 && db == want13 && la[2] == 0x0d && lb[2] == 0x0e;
    bool fixed = da == (int32_t)(0x39d3dd4 - 0x287b70) && db == (int32_t)(0x39d3dd0 - 0x287ba5) && la[2] == 0x0e && lb[2] == 0x0d;
    if (!built && !fixed) return false;
    if (on == fixed) return true;
    int32_t na = on ? (int32_t)(0x39d3dd4 - 0x287b70) : want12, nb = on ? (int32_t)(0x39d3dd0 - 0x287ba5) : want13;
    DWORD o1, o2; VirtualProtect(a, 0x60, PAGE_EXECUTE_READWRITE, &o1);
    memcpy(a + 3, &na, 4); memcpy(b + 3, &nb, 4); la[2] = on ? 0x0e : 0x0d; lb[2] = on ? 0x0d : 0x0e;
    VirtualProtect(a, 0x60, o1, &o2); FlushInstructionCache(GetCurrentProcess(), a, 0x60);
    s_rowsPatched = on; return true;
}
#endif
static void Hook_Apply(void* profile, int* keys) {
    o_Apply(profile, keys);
    if (keys && cfg.fixKeybinds) PushToPlayer();
    if (!keys || !cfg.fixKeybinds) return;
    int want[27], got[27]; memcpy(want, keys, sizeof want);
    // Rows 1 and 2 have no direction of their own: the lookup cannot tell their two keys apart, so they are not checked.
    auto diff = [&]() { int n = Differences(want, got); if (got[1] != want[1]) n--; if (got[2] != want[2]) n--; return n; };
    int n = diff(); if (!n) return;
    if (want[kNext] != want[kPrev] && got[kNext] == want[kPrev] && got[kPrev] == want[kNext]) {
        int sw[27]; memcpy(sw, want, sizeof sw); sw[kNext] = want[kPrev]; sw[kPrev] = want[kNext];
        o_Apply(profile, sw); PushToPlayer(); n = diff();
        Log("Keybinds: Next and Previous Weapon came out swapped; applied the other way round (%s)", n ? "still off" : "now right");
        if (!n) return;
    }
    o_Apply(profile, keys); PushToPlayer(); int m = diff();
    Log("Keybinds: %d row(s) did not take on the first apply; applied again (%d left)", n, m);
}
#ifdef SOR_DEV
// Developer test: apply the current bindings twice and report what moved (no menu needed). Runs on the game thread.
static void KeybindSelfTestJob(void*);
void KeybindSelfTest() { if (!RunOnGameThread(KeybindSelfTestJob, nullptr)) Log("dev: not in gameplay (no game thread hook)"); }
// Developer: bind Next and Previous Weapon to two keys through the game's own Apply (as the Keybinds screen does).
static int s_kbNext, s_kbPrev;
static void KeybindSetJob(void*) {
    if (!s_kbOk) { Log("dev: keybind fix not active"); return; }
    int keys[27], after[27]; for (int i = 0; i < 27; i++) keys[i] = s_lookup(kRows[i].action, kRows[i].dir);
    Log("dev: keybinds before: next %d prev %d", keys[kNext], keys[kPrev]);
    keys[kNext] = s_kbNext; keys[kPrev] = s_kbPrev;
    Hook_Apply(Base() + kProfile, keys); Differences(keys, after);
    Log("dev: keybinds after Apply: next %d prev %d (asked for %d and %d)", after[kNext], after[kPrev], s_kbNext, s_kbPrev);
}
void KeybindPatch(int on) { Log("dev: weapon rows %s", PatchWeaponRows(on != 0) ? (on ? "read the right way round" : "read as built") : "code not as expected"); }
void KeybindSet(int next, int prev) { s_kbNext = next; s_kbPrev = prev; if (!RunOnGameThread(KeybindSetJob, nullptr)) Log("dev: not in gameplay"); }
static void KeybindSelfTestJob(void*) {
    if (!s_kbOk) { Log("dev: keybind fix not active"); return; }
    int keys[27], after[27]; for (int i = 0; i < 27; i++) keys[i] = s_lookup(kRows[i].action, kRows[i].dir);
    Log("dev: keybinds now: next %d prev %d", keys[kNext], keys[kPrev]);
    { char line[400]; int k = 0; for (int i = 0; i < 27; i++) k += snprintf(line + k, sizeof line - k, " %d", keys[i]); Log("dev: all 27 rows:%s", line); }
    int saved = cfg.fixKeybinds; cfg.fixKeybinds = 0;
    o_Apply(Base() + kProfile, keys); Differences(keys, after);
    Log("dev: raw apply -> next %d prev %d", after[kNext], after[kPrev]);
    for (int i = 0; i < 27; i++) if (after[i] != keys[i]) Log("dev:   row %d: %d -> %d", i, keys[i], after[i]);
    cfg.fixKeybinds = saved;
    Hook_Apply(Base() + kProfile, keys); Differences(keys, after);
    Log("dev: fixed apply -> next %d prev %d", after[kNext], after[kPrev]);
}

#endif
#ifdef SOR_DEV
// Developer: the scene view the player's camera is copied into each frame (0x188b830 copies a view into it).
void* volatile g_sceneView = nullptr;
typedef void (*ViewCopy_t)(void* dst, void* src);
static ViewCopy_t o_ViewCopy;
static void Hook_ViewCopy(void* dst, void* src) { extern void* volatile g_mainView; if (src && src == g_mainView) g_sceneView = dst; o_ViewCopy(dst, src); }
// Developer: log each weapon cycle the game makes (the value the input gives the action, and the slot it lands on).
typedef int (*Cycle_t)(void* self, float v, void* p, int cur);
static Cycle_t o_Cycle;
static int Hook_Cycle(void* self, float v, void* p, int cur) {
    int r = o_Cycle(self, v, p, cur); Log("dev: weapon cycle value %.2f -> %d", v, r); return r;
}

// Developer: the value the input system gives the weapon-cycle action (0x633b7eab) whenever it is not 0.
typedef void* (*ActFind_t)(void* ctx, void* key); typedef float (*ActValue_t)(void* ctx, void* entry);
static ActFind_t o_ActFind; static ActValue_t o_ActValue; static void* volatile s_cycleEntry;
static void* Hook_ActFind(void* ctx, void* key) {
    void* e = o_ActFind(ctx, key); if (e && key && *(uint32_t*)((uint8_t*)key + 0x14) == 0x633b7eab) s_cycleEntry = e; return e;
}
static float Hook_ActValue(void* ctx, void* entry) {
    float v = o_ActValue(ctx, entry); if (entry && entry == s_cycleEntry && v != 0) Log("dev: weapon-cycle action value %.2f", v); return v;
}
#endif

// ------------------------------------------------------------ the game's own thread
// ModeGameplay::Update (vtable 0x24bf988, slot 5) runs once a frame on the game thread while you play. Work that touches
// the game's state (rebinding keys, opening its menus) is queued here instead of running on the mod's threads.
static const uint32_t kGameplayUpdate = 0x2bc690;
typedef void (*Update_t)(void* self, double dt);
static Update_t o_Update; static volatile LONG s_ticks = 0;
typedef void (*NetUpdate_t)(); static NetUpdate_t o_NetUpdate;
static SRWLOCK s_jobLock = SRWLOCK_INIT; static void (*s_jobs[16])(void*); static void* s_jobArg[16]; static int s_jobN = 0;
bool RunOnGameThread(void (*fn)(void*), void* arg) {
    if (!o_Update && !o_NetUpdate) return false; AcquireSRWLockExclusive(&s_jobLock); bool ok = s_jobN < 16; if (ok) { s_jobs[s_jobN] = fn; s_jobArg[s_jobN] = arg; s_jobN++; } ReleaseSRWLockExclusive(&s_jobLock); return ok;
}
long GameTicks() { return s_ticks; }
void OnlineTick();
static volatile int* s_loadStep = nullptr;   // the world load step (found by StuckWatch)
#ifdef SOR_DEV
// Developer: a world load waiting at step 12 (every zone the game state wants) in a friend's game: what it waits for.
int LinkRole();
static void DevLoadWatch() {
    static ULONGLONG next = 0; ULONGLONG now = GetTickCount64();
    if (!s_loadStep || *s_loadStep != 12 || LinkRole() < 2 || now < next) return; next = now + 2000;
    uint8_t* B = Base(); uint8_t* ls = B + 0x3adef80;
    uint8_t* gs = ((uint8_t* (*)())(B + 0x12a3230))(); if (!gs) { Log("dev: load 12: no game state"); return; }
    uint8_t* w = *(uint8_t**)(ls + 0x10); int count = w ? *(int*)(w + 0x48) : 0;
    uint8_t* tbl = *(uint8_t**)(B + 0x4284058);     // the zone table 0x1858490 reads
    int gsBits = 0, lsBits = 0, diff = 0;
    for (int i = 0; i < 32; i++) { uint32_t a = ((uint32_t*)(gs + 0x450))[i], b = ((uint32_t*)(ls + 0x182bc))[i]; gsBits += __builtin_popcount(a); lsBits += __builtin_popcount(b); if (a != b) diff++; }
    char miss[900] = ""; size_t l = 0; int want = 0, missing = 0;
    for (int i = 0; i < count && i < 4000; i++) {
        uint32_t bit = 1u << (i & 31); int dw = (0xfff - i) >> 5;
        if (!(((uint32_t*)(ls + 0x218))[dw] & bit) || (((uint32_t*)(ls + 0xe18))[dw] & bit)) continue;
        want++; bool loaded = tbl && tbl[(size_t)(uint16_t)(i + 3) * 8 + 2];
        if (!loaded) { missing++; uint8_t* req = B + 0x4202f50 + 0x14; uint8_t* e = tbl ? tbl + (size_t)(uint16_t)(i + 3) * 8 : nullptr;
            const char* nm = w ? ((const char* (*)(void*, int))(B + 0x1941b60))(w, i) : "";
            if (l < sizeof miss - 80) l += snprintf(miss + l, sizeof miss - l, " %d %.40s(ask %d asked %d t %02x%02x%02x%02x)", i, nm ? nm : "?", (((uint32_t*)(ls + 0x618))[dw] & bit) != 0,
                (((uint32_t*)req)[dw] & bit) != 0, e ? e[0] : 0, e ? e[1] : 0, e ? e[2] : 0, e ? e[3] : 0); }
    }
    Log("dev: load 12: game state world %d ver %u bits %d, load world %d ver %u bits %d, %d words differ, flags %d %d, zones %d wanted %d missing %d:%s",
        *(int*)(gs + 0x4d0), *(uint16_t*)(gs + 0x4de), gsBits, *(int*)(ls + 0x18344), *(uint16_t*)(ls + 0x18348), lsBits, diff, ls[0x1835c], ls[0x18354], count, want, missing, miss);
}
#endif
// A friend's world load waiting at step 12: how many of the zones it wants are not in yet, and since when that number
// has not changed (StuckWatch: no zone for 10 s is a load that will not finish, see there).
static volatile LONG s_zoneMissing = -1; static volatile ULONGLONG s_zoneSame = 0;
static void LoadZoneWatch() {
    extern int LinkRole(); static ULONGLONG next = 0; ULONGLONG now = GetTickCount64();
    if (s_loadStep && (*s_loadStep == 11 || *s_loadStep == 12) && LinkRole() >= 2) {    // the host's city changed (or was not known yet) when the load began
        extern bool LoadHexesChanged(); extern void LoadStartOver(); static ULONGLONG again = 0;
        if (now - again > 1000 && LoadHexesChanged()) { again = now; Log("Multiplayer: the host's city is not the one this load waits for: loading it again"); LoadStartOver(); return; }
    }
    if (!s_loadStep || *s_loadStep != 12 || LinkRole() < 2) { s_zoneMissing = -1; return; }
    if (now < next) return; next = now + 1000;
    uint8_t* B = Base(); uint8_t* ls = B + 0x3adef80; uint8_t* w = *(uint8_t**)(ls + 0x10); uint8_t* tbl = *(uint8_t**)(B + 0x4284058);
    if (!w || !tbl) return;
    int count = *(int*)(w + 0x48), missing = 0;
    for (int i = 0; i < count && i < 4000; i++) {
        uint32_t bit = 1u << (i & 31); int dw = (0xfff - i) >> 5;
        if (!(((uint32_t*)(ls + 0x218))[dw] & bit) || (((uint32_t*)(ls + 0xe18))[dw] & bit)) continue;    // not wanted
        if (!tbl[(size_t)(uint16_t)(i + 3) * 8 + 2]) missing++;
    }
#ifdef SOR_DEV
    { static int told = 0; if (!missing || missing > 30) told = 0; else if (!told++) { extern void DevHexes(); DevHexes(); } }
#endif
    if (missing != s_zoneMissing) { s_zoneMissing = missing; s_zoneSame = now; }
    else if (missing && now - s_zoneSame > 2500) { extern int LoadDropHexes(int); LoadDropHexes(missing); }   // a few far parts the host's game does not have
}
static ULONGLONG LoadNoProgressMs() { LONG m = s_zoneMissing; ULONGLONG t = s_zoneSame; return m > 0 && t ? GetTickCount64() - t : 0; }
static void RunJobs() {
    PERF(kPfTick);
    InterlockedIncrement(&s_ticks); { PERF(kPfTickOnline); OnlineTick(); } { PERF(kPfTickZone); LoadZoneWatch(); }
    { extern void BlackTick(); BlackTick(); } { extern void KeepAaMode(); KeepAaMode(); extern void WorldSyncTick(); WorldSyncTick(); extern void MovesTick(); MovesTick(); }
    { extern void CollectTick(); { PERF(kPfTickCollect); CollectTick(); } extern void ChaosTick(); { PERF(kPfTickChaos); ChaosTick(); } }
#ifdef SOR_DEV
    { PERF(kPfTickDev); DevLoadWatch(); extern void DevCine2Tick(); DevCine2Tick(); extern void DevSceneTick(); DevSceneTick(); extern void DevMissions(); static ULONGLONG misAt = 0; if (GetTickCount64() - misAt > 1000) { misAt = GetTickCount64(); DevMissions(); } }
#endif
    if (s_jobN) { AcquireSRWLockExclusive(&s_jobLock); int n = s_jobN; void (*j[16])(void*); void* a[16]; memcpy(j, s_jobs, sizeof j); memcpy(a, s_jobArg, sizeof a); s_jobN = 0; ReleaseSRWLockExclusive(&s_jobLock);
        { PERF(kPfJobs); for (int i = 0; i < n; i++) j[i](a[i]); } }
}
static volatile ULONGLONG s_lastGameplay = 0;
bool InWorld() { return o_Update && GetTickCount64() - s_lastGameplay < 1500; }   // gameplay mode ran in the last 1.5 s
#ifdef SOR_DEV
// Developer: what the game takes as each frame's time (the double at 0x427cea8 that the gameplay update reads) against
// the real time between game ticks, to find clamps that tie the game's speed to the frame rate.
static volatile LONG s_dtLeft = 0; static double s_dtSum, s_realSum, s_dtMin, s_dtMax, s_rMin, s_rMax; static int s_dtN;
void DevDtLog(int n) { s_dtSum = s_realSum = 0; s_dtMin = s_rMin = 1e9; s_dtMax = s_rMax = 0; s_dtN = 0; InterlockedExchange(&s_dtLeft, n > 0 ? n : 300); }
static void DtSample() {
    static LARGE_INTEGER f, last; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER now; QueryPerformanceCounter(&now);
    double real = last.QuadPart ? (now.QuadPart - last.QuadPart) / (double)f.QuadPart : 0; last = now;
    if (s_dtLeft <= 0 || real <= 0) return;
    double dt = *(double*)(Base() + 0x427cea8);
    s_dtSum += dt; s_realSum += real; s_dtN++; if (dt < s_dtMin) s_dtMin = dt; if (dt > s_dtMax) s_dtMax = dt; if (real < s_rMin) s_rMin = real; if (real > s_rMax) s_rMax = real;
    if (InterlockedDecrement(&s_dtLeft) == 0)
        Log("dev: game frame time over %d ticks: game says %.2f ms on average (%.2f..%.2f), real %.2f ms (%.2f..%.2f): the game runs at %.0f%% of real time",
            s_dtN, s_dtSum / s_dtN * 1000, s_dtMin * 1000, s_dtMax * 1000, s_realSum / s_dtN * 1000, s_rMin * 1000, s_rMax * 1000, s_dtSum / s_realSum * 100);
}
#else
static void DtSample() {}
#endif
void GyroApply();
static void Hook_Update(void* self, double dt) { s_lastGameplay = GetTickCount64(); DtSample(); RunJobs(); GyroApply(); o_Update(self, dt); }
// GameNet::Update (0x552cf0) also runs every frame, in every mode (title screen and dedicated server included).
static const uint32_t kNetUpdate = 0x552cf0;
static void Hook_NetUpdate() { RunJobs(); o_NetUpdate(); }

// ------------------------------------------------------------ crash: animation set missing on a joining player's PC
// AnimControllerComponent set-up (0x1806800) reads model->animSet (+0x80) and then animSet->+8 without checking the
// set exists. In multiplayer the host can spawn a character whose animations are not loaded on the joining PC: the set
// is null and the game crashed reading address 8. The game has its own "no model" path for this (the
// "AnimControllerComponent:no_model" name); the patch takes it when the set is missing.
volatile long g_noAnimSet = 0;   // how often the patch took the "no model" path
static uint8_t* NearAlloc(uint8_t* near_, size_t n) {   // executable memory within reach of a 32-bit jump
    SYSTEM_INFO si; GetSystemInfo(&si); uintptr_t g = si.dwAllocationGranularity;
    for (uintptr_t a = ((uintptr_t)near_ + 0x10000000) & ~(g - 1), k = 0; k < 0x2000; k++, a += g) {
        MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery((void*)a, &mi, sizeof mi)) continue;
        if (mi.State != MEM_FREE) continue;
        if (void* p = VirtualAlloc((void*)a, n, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) return (uint8_t*)p;
    }
    return nullptr;
}
static void Rel32(uint8_t* at, uint8_t* to) { int32_t d = (int32_t)(to - (at + 4)); memcpy(at, &d, 4); }
static void InstallAnimSetFix() {
    const uint32_t site = 0x180683a, back = 0x1806841, noModel = 0x180684d;
    if (!Matches(0x1806835, "4885c07413488b80800000004c8b4808")) { Log("Multiplayer crash fix (animations): code not as expected, left alone"); return; }
    uint8_t* b = Base(); uint8_t* st = NearAlloc(b + site, 64); if (!st) { Log("Multiplayer crash fix (animations): no memory near the game"); return; }
    uint8_t* p = st;
    memcpy(p, "\x48\x8b\x80\x80\x00\x00\x00", 7); p += 7;        // mov rax, [rax+0x80]   (the instruction replaced)
    memcpy(p, "\x48\x85\xc0", 3); p += 3;                        // test rax, rax
    *p++ = 0x0f; *p++ = 0x84; uint8_t* jz = p; p += 4;           // jz no_model
    *p++ = 0xe9; Rel32(p, b + back); p += 4;                     // jmp back
    Rel32(jz, p);
    *p++ = 0x48; *p++ = 0xb8; void* cnt = (void*)&g_noAnimSet; memcpy(p, &cnt, 8); p += 8;   // no_model: mov rax, &g_noAnimSet
    *p++ = 0xf0; *p++ = 0xff; *p++ = 0x00;                       //   lock inc dword [rax]
    *p++ = 0x31; *p++ = 0xd2;                                    //   xor edx, edx
    *p++ = 0xe9; Rel32(p, b + noModel); p += 4;                  // jmp to the game's "no model" path
    FlushInstructionCache(GetCurrentProcess(), st, p - st);
    uint8_t jmp[7] = { 0xe9, 0, 0, 0, 0, 0x90, 0x90 }; int32_t d = (int32_t)(st - (b + site + 5)); memcpy(jmp + 1, &d, 4);   // relative to the site
    DWORD old; VirtualProtect(b + site, 7, PAGE_EXECUTE_READWRITE, &old); memcpy(b + site, jmp, 7); VirtualProtect(b + site, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), b + site, 7);
    Log("Multiplayer crash fix (animations): active");
}
// Multiplayer crash fix (a player's hero gone): a small callback (0x5b3470) takes an object through two pointers, reads
// its id (+0x68), finds it and sets a flag on it. A guest whose hero the game had just taken away while the world
// streamed in around the host (a bad connection, 150 ms and 2% of packets lost, in testing) crashed there with the object
// gone (null). With no object there is nothing to flag: the callback returns.
volatile long g_noHeroFlag = 0;
static void InstallHeroFlagFix() {
    const uint32_t site = 0x5b347d, back = 0x5b3483, ret = 0x5b34a1;
    if (!Matches(0x5b3474, "488b4108488d542430488b088b4168488d0d") || !Matches(0x5b34a1, "4883c428c3")) { Log("Multiplayer crash fix (hero gone): code not as expected, left alone"); return; }
    uint8_t* b = Base(); uint8_t* st = NearAlloc(b + site, 64); if (!st) { Log("Multiplayer crash fix (hero gone): no memory near the game"); return; }
    uint8_t* p = st;
    memcpy(p, "\x48\x8b\x08", 3); p += 3;                        // mov rcx, [rax]        (replaced)
    memcpy(p, "\x48\x85\xc9", 3); p += 3;                        // test rcx, rcx
    *p++ = 0x74; uint8_t* jz = p++;                              // jz gone
    memcpy(p, "\x8b\x41\x68", 3); p += 3;                        // mov eax, [rcx+0x68]   (replaced)
    *p++ = 0xe9; Rel32(p, b + back); p += 4;                     // jmp back
    *jz = (uint8_t)(p - (jz + 1));
    *p++ = 0x48; *p++ = 0xb8; void* cnt = (void*)&g_noHeroFlag; memcpy(p, &cnt, 8); p += 8;   // gone: mov rax, &g_noHeroFlag
    *p++ = 0xf0; *p++ = 0xff; *p++ = 0x00;                       //   lock inc dword [rax]
    *p++ = 0xe9; Rel32(p, b + ret); p += 4;                      //   jmp to the callback's own return (add rsp, 0x28; ret)
    FlushInstructionCache(GetCurrentProcess(), st, p - st);
    uint8_t jmp[6] = { 0xe9, 0, 0, 0, 0, 0x90 }; int32_t d = (int32_t)(st - (b + site + 5)); memcpy(jmp + 1, &d, 4);
    DWORD old; VirtualProtect(b + site, 6, PAGE_EXECUTE_READWRITE, &old); memcpy(b + site, jmp, 6); VirtualProtect(b + site, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), b + site, 6);
    Log("Multiplayer crash fix (hero gone): active");
}
// Crash fix (no room for another thing): the city's own placers (street props: 0x11b9bb0) make a thing and, when the game has
// no place left for one, take "nothing" away again, which crashed. Seen on a friend's PC in testing, with two parts of the city
// far from each other loaded at once for two cutscenes. With nothing to take away there is nothing to do.
typedef bool (*TakeAway_t)(void*); static TakeAway_t o_TakeAway;
static bool Hook_TakeAway(void* a) {
    if (a) return o_TakeAway(a); static volatile LONG said = 0; if (!InterlockedExchange(&said, 1)) Log("Crash avoided: the game had no room for another thing in the city"); return true;
}
static void InstallNoRoomFix() {
    if (Matches(0x17f0700, "4883ec28488bd1488d0d3280a802e8") && MH_CreateHook(Base() + 0x17f0700, (void*)Hook_TakeAway, (void**)&o_TakeAway) == MH_OK && MH_EnableHook(Base() + 0x17f0700) == MH_OK) Log("Crash fix (no room for another thing): active");
    else Log("Crash fix (no room for another thing): code not as expected, left alone");
}
// ------------------------------------------------------------ the mouse in the menus on a wide screen
// The game's menus get the pointer's place from 0x194c3bc: the place in the window becomes a place in the picture. It works
// out the picture itself, as a 16:9 box in the middle of the window (from the window's size alone), so with the picture
// filling a 21:9 or 32:9 window ("Ultrawide: keep the full picture", split.cpp's Hook_Fit) or a split screen part, the menus
// had the pointer further from the middle than it was: buttons on the right answered only with the pointer to the left of
// them. Where the picture really is as wide (or, in a tall part, as high) as the window, the game's own way for a 16:9 window
// is taken instead: the whole window is the picture. Every other window goes the game's way as before.
#ifdef SOR_DEV
volatile LONG g_devPointerFix = 1;       // opt pointerfix 0: the game's own way (developer A/B)
#endif
static void InstallPointerFix() {
    const uint32_t site = 0x194c8ec, tall = 0x194c8f1, wide = 0x194c932, whole = 0x194c973, viewport = 0x42aeea0;
    if (!Matches(0x194c8e1, "0f28c2f30f59059c24b1000f2fc17641f30f590d") || !Matches(wide, "66410f6ecc0f5bc9f30f5ecaf30f59f9732f") ||
        !Matches(whole, "66410f6ec70f5bc0f30f5ec6f3440f59c0") || !Matches(0x194c89d, "448b3d0c269602")) { Log("Mouse in the menus on a wide screen: code not as expected, left alone"); return; }
    uint8_t* b = Base(); uint8_t* st = NearAlloc(b + site, 160); if (!st) { Log("Mouse in the menus on a wide screen: no memory near the game"); return; }
    // xmm0: the window's height as a 16:9 width / 16, xmm1: its width / 16; r15d, r12d: the picture's width and height;
    // xmm2: the window's height, xmm7: the pointer's y. rax is free here.
    uint8_t* p = st;
#ifdef SOR_DEV
    *p++ = 0x48; *p++ = 0xb8; { void* f = (void*)&g_devPointerFix; memcpy(p, &f, 8); } p += 8;   // mov rax, &g_devPointerFix
    memcpy(p, "\x83\x38\x00\x75\x0e", 5); p += 5;               // cmp dword [rax], 0; jnz on
    memcpy(p, "\x0f\x2f\xc1\x0f\x87", 5); p += 5; Rel32(p, b + tall); p += 4;    // comiss xmm0, xmm1; ja tall
    *p++ = 0xe9; Rel32(p, b + wide); p += 4;                     // jmp wide            on:
#endif
    *p++ = 0x48; *p++ = 0xb8; { void* v = b + viewport; memcpy(p, &v, 8); } p += 8;      // mov rax, viewport (the window's width, height)
    memcpy(p, "\x0f\x2f\xc1", 3); p += 3;                        // comiss xmm0, xmm1   (replaced)
    *p++ = 0x77; uint8_t* ja = p++;                              // ja is_tall
    memcpy(p, "\x44\x3b\x38", 3); p += 3;                        // cmp r15d, [rax]     (as wide as the window?)
    *p++ = 0x73; uint8_t* f1 = p++;                              // jae fills
    memcpy(p, "\x0f\x2f\xc1", 3); p += 3;                        // comiss xmm0, xmm1   (the game tests it again)
    *p++ = 0xe9; Rel32(p, b + wide); p += 4;                     // jmp wide
    *ja = (uint8_t)(p - (ja + 1));
    memcpy(p, "\x44\x3b\x60\x04", 4); p += 4;                    // is_tall: cmp r12d, [rax+4]
    *p++ = 0x73; uint8_t* f2 = p++;                              // jae fills
    *p++ = 0xe9; Rel32(p, b + tall); p += 4;                     // jmp tall
    *f1 = (uint8_t)(p - (f1 + 1)); *f2 = (uint8_t)(p - (f2 + 1));
    memcpy(p, b + wide, 16); p += 16;                            // fills: y * picture height / window height (the game's instructions)
    *p++ = 0xe9; Rel32(p, b + whole); p += 4;                    // jmp whole (x * picture width / window width)
    FlushInstructionCache(GetCurrentProcess(), st, p - st);
    uint8_t jmp[5] = { 0xe9 }; int32_t d = (int32_t)(st - (b + site + 5)); memcpy(jmp + 1, &d, 4);
    DWORD old; VirtualProtect(b + site, 5, PAGE_EXECUTE_READWRITE, &old); memcpy(b + site, jmp, 5); VirtualProtect(b + site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), b + site, 5);
    Log("Mouse in the menus on a wide screen: follows the whole picture");
}
// ------------------------------------------------------------ a load that never ends: a report in the log
// Some players see the loading screen stay for good. To show where the game waits, the log gets one report when a world
// load (the load system's step at 0x3adef80 + 0x1833c) began 90 seconds ago and the game has not started playing since, or when the game window is in front and no frame has been shown for 20 seconds. The report
// gives the load step, how long ago the last frame was, and for each of the game's threads where it is and the return
// addresses on its stack (module + offset). Nothing in the game is changed.
static bool CodeAt(uintptr_t a) {
    MEMORY_BASIC_INFORMATION mi;
    return a > 0x10000 && VirtualQuery((void*)a, &mi, sizeof mi) && mi.State == MEM_COMMIT && mi.Type == MEM_IMAGE &&
           (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}
static bool AfterCall(uintptr_t r) {         // the bytes just before r are a call instruction (so r is a return address)
    if (!CodeAt(r - 7) || !CodeAt(r - 1)) return false;
    const uint8_t* p = (const uint8_t*)r;
    return p[-5] == 0xE8 || (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) || (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10) ||
           (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) || (p[-4] == 0xFF && (p[-3] & 0x38) == 0x10);
}
extern unsigned long long LastPresentAt();     // d3d.cpp
// The world load step (see StuckWatch): -1 not known yet.
int LoadStep() { return s_loadStep ? *s_loadStep : -1; }
void StuckReport(const char* why) {
    static uint8_t copy[32768];
    ULONGLONG now = GetTickCount64(), lp = LastPresentAt(), gp = s_lastGameplay; if (lp > now) lp = now; if (gp > now) gp = now;
    char frame[32], play[32];
    if (lp) snprintf(frame, sizeof frame, "%.1f s ago", (now - lp) / 1000.0); else snprintf(frame, sizeof frame, "none yet");
    if (gp) snprintf(play, sizeof play, "%.1f s ago", (now - gp) / 1000.0); else snprintf(play, sizeof play, "not yet");
    Log("Stuck report: %s (load step %d, last frame %s, last played %s, Vulkan %s)", why, s_loadStep ? *s_loadStep : -1, frame, play, RendererIsVulkan(nullptr) ? "on" : "off");
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te = { sizeof te }; int shown = 0;
    for (BOOL ok = Thread32First(snap, &te); ok && shown < 80; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID); if (!t) continue;
        uintptr_t rip = 0; size_t got = 0;
        // While the thread is held: only its registers and a copy of its stack (no locks taken, nothing allocated).
        if (SuspendThread(t) != (DWORD)-1) {
            alignas(16) CONTEXT c = {}; c.ContextFlags = CONTEXT_CONTROL;
            if (GetThreadContext(t, &c)) {
                rip = c.Rip; MEMORY_BASIC_INFORMATION mi;
                if (VirtualQuery((void*)c.Rsp, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
                    size_t avail = (size_t)((uint8_t*)mi.BaseAddress + mi.RegionSize - (uint8_t*)c.Rsp); got = avail < sizeof copy ? avail : sizeof copy;
                    memcpy(copy, (void*)c.Rsp, got);
                }
            }
            ResumeThread(t);
        }
        CloseHandle(t);
        if (!rip) continue;
        char line[1600]; char d[160]; DescribeAddress((void*)rip, d, sizeof d);
        int k = snprintf(line, sizeof line, "Stuck report: thread %lu at %s; called from", te.th32ThreadID, d), n = 0;
        for (size_t i = 0; i + 8 <= got && n < 14 && k < (int)sizeof line - 170; i += 8) {
            uintptr_t v; memcpy(&v, copy + i, 8);
            if (!AfterCall(v)) continue;
            DescribeAddress((void*)v, d, sizeof d); k += snprintf(line + k, sizeof line - k, " %s", d); n++;
        }
        Log("%s", line); shown++;
    }
    CloseHandle(snap);
    Log("Stuck report: end (please attach this log to the report)");
}
static DWORD WINAPI StuckWatch(void*) {
    ULONGLONG loadSince = 0; bool toldLoad = false, toldFrames = false;
    for (;;) {
        Sleep(1000);
        ULONGLONG now = GetTickCount64();
        if (!s_loadStep) {
            uint8_t* p = Base() + 0x3adef80 + 0x1833c; MEMORY_BASIC_INFORMATION mi;
            if (VirtualQuery(p, &mi, sizeof mi) && mi.State == MEM_COMMIT && (mi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE))) s_loadStep = (volatile int*)p;
        }
        // The steps: 1 to 18 a world loading, 19 the world is in, 20 and 21 it is let go, 0 none (the title screen and
        // the character creator).
        int step = s_loadStep ? *s_loadStep : 0;
        if (step >= 1 && step <= 18 && !loadSince) { loadSince = now; toldLoad = false; }   // a world load began
        if (loadSince && (s_lastGameplay > loadSince || step == 0 || step >= 20)) loadSince = 0;   // playing, or the load was dropped
        // In a friend's game the load waits (step 12) for the city around the host. When the host's world changed while
        // this player was in it (a Chaos Squad mission with its own world, Defend Gumbo), that wait could last for good
        // (zones asked for and never there: the parts of the city the game state wanted changed during the load, seen
        // with 37 to 39 zones), while a fresh join into the same world loaded in a second. So when no zone has come
        // for 10 s (12 s into the load), or after 45 s at step 12, in a friend's game the link to the host is let go:
        // the player joins the host's game again (reconnecting; matchmade: back into the host's match), once a load.
        { extern int LinkRole(); static ULONGLONG retried = 0; ULONGLONG still = LoadNoProgressMs();
          if (loadSince && step == 12 && LinkRole() >= 2 && (now - loadSince > 45000 || (now - loadSince > 12000 && still > 10000)) && retried != loadSince) {
            retried = loadSince;
            if (still > 10000) Log("Multiplayer: the host's world is not loading (%ld part(s) of the city have not come for %llu s): joining the host's game again", (long)s_zoneMissing, still / 1000);
            else Log("Multiplayer: the host's world has not loaded in 45 s: joining the host's game again");
            { extern volatile LONG g_worldNotLoading; InterlockedIncrement(&g_worldNotLoading); extern void LinkShare(int, const void*, size_t); static const char tell[] = "your city does not load on their PC. They are trying again"; LinkShare(20, tell, sizeof tell - 1); OverlayNotify("The host's city does not load here: joining again"); Sleep(300); }
            extern void LinkDropForRetry(); LinkDropForRetry(); } }
        if (loadSince && !toldLoad && now - loadSince > 90000) { toldLoad = true; StuckReport("the game has not started playing 90 s after a load began"); }
        ULONGLONG lp = LastPresentAt(); HWND w = GameWindow(); now = GetTickCount64(); if (lp > now) lp = now;   // (a report above took time)
        if (lp && now - lp < 2000) toldFrames = false;
        else if (lp && now - lp > 20000 && !toldFrames && w && GetForegroundWindow() == w && !IsIconic(w)) { toldFrames = true; StuckReport("no frame for 20 s with the game window in front"); }
    }
}
// A Chaos Squad mission with its own world (Defend Gumbo): as a friend's game left the old world for it, the HUD's
// player markers (0x5362c0, at 0x536633) asked 0x33ee00 about a hero that was already gone (0x33a930 gave null) and
// the game crashed reading address 0x140. 0x33ee00 tells whether to leave the marker off (true); with no hero, it is.
typedef bool (*HeroOff_t)(void*); static HeroOff_t o_HeroOff;
static bool Hook_HeroOff(void* hero) {
    if (!hero) { static int n = 0; if (n++ < 5) Log("Fixes: a player marker had no hero (the world was being left): left off instead of crashing"); return true; }
    return o_HeroOff(hero);
}
void InstallFixes() {
    { extern void InstallUiQuality(); InstallUiQuality(); }      // (the game's code is decrypted by now; Scaleform's start comes after)
    if (Matches(0x33ee00, "6683b940010000007403b001c380b943010000000f95c0c3") && MH_CreateHook(Base() + 0x33ee00, (void*)Hook_HeroOff, (void**)&o_HeroOff) == MH_OK) MH_EnableHook(Base() + 0x33ee00);
    { extern void PadsTakeGameCalls(); PadsTakeGameCalls(); extern void PadsTakeGameRumble(); PadsTakeGameRumble(); extern void InstallWorld(); InstallWorld(); extern void InstallCoop(); InstallCoop(); extern void InstallCollect(); extern void InstallCoopFix(); extern void InstallWorldSync(); InstallWorldSync(); InstallCoopFix();
#ifdef SOR_DEV
      { extern void InstallDevScene(); InstallDevScene(); }
#endif
      InstallCollect(); extern void InstallChaos(); InstallChaos(); extern void InstallMultiplayerFixes(); InstallMultiplayerFixes(); extern void InstallGfx(); InstallGfx(); extern void InstallMapMarks(); InstallMapMarks(); }
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    CloseHandle(CreateThread(nullptr, 0, StuckWatch, nullptr, 0, nullptr));
    // the apply check: a row that did not take is applied again (all builds)
    if (Matches(kApply, "40534883ec20486381a8220000488bd94c69c00801000048") && Matches(kLookup, "4889742410574881ece00000008bf90f29b424d000000048")) {
        s_lookup = (Lookup_t)(Base() + kLookup);
        s_pushOk = Matches(kPushToPlayer, "4883ec28488b0dad31e903e86065f1");
        if (MH_CreateHook(Base() + kApply, (void*)Hook_Apply, (void**)&o_Apply) == MH_OK && MH_EnableHook(Base() + kApply) == MH_OK) { s_kbOk = true; Log("Keybind fix: active%s", s_pushOk ? "" : " (without the copy to the player: code not as expected)"); }
    } else Log("Keybind fix: code not as expected, left alone");
#ifdef SOR_DEV   // the weapon-cycle logs: developer builds only
    if (Matches(0x1974890, "48895c24104889742418574883ec2048") && Matches(0x1973070, "4881ecb8000000488b014c8d442430c6") &&
        MH_CreateHook(Base() + 0x1974890, (void*)Hook_ActFind, (void**)&o_ActFind) == MH_OK && MH_CreateHook(Base() + 0x1973070, (void*)Hook_ActValue, (void**)&o_ActValue) == MH_OK) {
        MH_EnableHook(Base() + 0x1974890); MH_EnableHook(Base() + 0x1973070); }
    if (Matches(0x188b830, "40534883ec20488bd9") && MH_CreateHook(Base() + 0x188b830, (void*)Hook_ViewCopy, (void**)&o_ViewCopy) == MH_OK) MH_EnableHook(Base() + 0x188b830);
    if (Matches(0x536c60, "48895c2408") && MH_CreateHook(Base() + 0x536c60, (void*)Hook_Cycle, (void**)&o_Cycle) == MH_OK) MH_EnableHook(Base() + 0x536c60);
#endif
    if (Matches(kGameplayUpdate, "40534883ec40f20f10050a08fc03660f5ac0e889d22a00e8") &&
        MH_CreateHook(Base() + kGameplayUpdate, (void*)Hook_Update, (void**)&o_Update) == MH_OK && MH_EnableHook(Base() + kGameplayUpdate) == MH_OK) Log("Game thread: hooked");
    else o_Update = nullptr;
    if (Matches(kNetUpdate, "4883ec288b0566366f0385c00f8ea801000083f8080f8e38") &&
        MH_CreateHook(Base() + kNetUpdate, (void*)Hook_NetUpdate, (void**)&o_NetUpdate) == MH_OK && MH_EnableHook(Base() + kNetUpdate) == MH_OK) Log("Game thread: network update hooked");
    else o_NetUpdate = nullptr;
    InstallAnimSetFix(); InstallHeroFlagFix(); InstallNoRoomFix(); InstallPointerFix();
    extern void InstallOnline(); InstallOnline();
    extern void InstallContinueFix(); InstallContinueFix();
    extern void InstallFastForward(); InstallFastForward();
#ifdef SOR_DEV
    extern void InstallGuestDev(); InstallGuestDev();
#endif
    extern void InstallCutsceneWatch(); InstallCutsceneWatch(); extern void InstallMissionGuard(); InstallMissionGuard(); extern void InstallPoiNames(); InstallPoiNames();
    InstallMenu();
    InstallResolution();
    extern void InstallOptions(); InstallOptions();
    extern void InstallBootSkip(); InstallBootSkip();
}
