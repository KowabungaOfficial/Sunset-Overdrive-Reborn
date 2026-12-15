// Fixes inside the game's own code (2018 Steam build only; each site is checked byte for byte first).
//
// Keybinds. The Controls > Keybinds screen keeps 27 rows; each row is an input action (by its hash) and, for the two-way
// ones, a direction. "Apply Changes" (0x288190) copies the 27 keys into the profile and rebinds the input system.
// PCGamingWiki reports Next Weapon and Previous Weapon (one action, 0x633b7eab, +1 and -1) as swapped. Tested in the
// game: the binding itself is right (Next Weapon is the wheel rolled down, and rolling it down gives +1, the next
// weapon), and applying does not swap anything. What is wrong is the picture: the game's mouse_wheel_down picture
// shows the wheel rolled up and the other way round, so the screen said "Next Weapon: wheel up". The fix is in the
// Options menu patch (tools/menupatch.py swaps the two pictures). The apply check below stays in developer builds.
#include "common.h"
#include "MinHook.h"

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
static void Hook_Apply(void* profile, int* keys) {
    o_Apply(profile, keys);
    if (!keys || !cfg.fixKeybinds) return;
    int want[27], got[27]; memcpy(want, keys, sizeof want);
    // Rows 1 and 2 have no direction of their own: the lookup cannot tell their two keys apart, so they are not checked.
    auto diff = [&]() { int n = Differences(want, got); if (got[1] != want[1]) n--; if (got[2] != want[2]) n--; return n; };
    int n = diff(); if (!n) return;
    if (want[kNext] != want[kPrev] && got[kNext] == want[kPrev] && got[kPrev] == want[kNext]) {
        int sw[27]; memcpy(sw, want, sizeof sw); sw[kNext] = want[kPrev]; sw[kPrev] = want[kNext];
        o_Apply(profile, sw); n = diff();
        Log("Keybinds: Next and Previous Weapon came out swapped; applied the other way round (%s)", n ? "still off" : "now right");
        if (!n) return;
    }
    o_Apply(profile, keys); int m = diff();
    Log("Keybinds: %d row(s) did not take on the first apply; applied again (%d left)", n, m);
}
// Developer test: apply the current bindings twice and report what moved (no menu needed). Runs on the game thread.
static void KeybindSelfTestJob(void*);
void KeybindSelfTest() { if (!RunOnGameThread(KeybindSelfTestJob, nullptr)) Log("dev: not in gameplay (no game thread hook)"); }
static void KeybindSelfTestJob(void*) {
    if (!s_kbOk) { Log("dev: keybind fix not active"); return; }
    int keys[27], after[27]; for (int i = 0; i < 27; i++) keys[i] = s_lookup(kRows[i].action, kRows[i].dir);
    Log("dev: keybinds now: next %d prev %d", keys[kNext], keys[kPrev]);
    int saved = cfg.fixKeybinds; cfg.fixKeybinds = 0;
    o_Apply(Base() + kProfile, keys); Differences(keys, after);
    Log("dev: raw apply -> next %d prev %d", after[kNext], after[kPrev]);
    for (int i = 0; i < 27; i++) if (after[i] != keys[i]) Log("dev:   row %d: %d -> %d", i, keys[i], after[i]);
    cfg.fixKeybinds = saved;
    Hook_Apply(Base() + kProfile, keys); Differences(keys, after);
    Log("dev: fixed apply -> next %d prev %d", after[kNext], after[kPrev]);
}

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
static void RunJobs() {
    InterlockedIncrement(&s_ticks); OnlineTick();
    if (s_jobN) { AcquireSRWLockExclusive(&s_jobLock); int n = s_jobN; void (*j[16])(void*); void* a[16]; memcpy(j, s_jobs, sizeof j); memcpy(a, s_jobArg, sizeof a); s_jobN = 0; ReleaseSRWLockExclusive(&s_jobLock);
        for (int i = 0; i < n; i++) j[i](a[i]); }
}
static volatile ULONGLONG s_lastGameplay = 0;
bool InWorld() { return o_Update && GetTickCount64() - s_lastGameplay < 1500; }   // gameplay mode ran in the last 1.5 s
static void Hook_Update(void* self, double dt) { s_lastGameplay = GetTickCount64(); RunJobs(); o_Update(self, dt); }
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
void InstallFixes() {
    { extern void PadsTakeGameCalls(); PadsTakeGameCalls(); extern void InstallWorld(); InstallWorld(); extern void InstallCoop(); InstallCoop(); extern void InstallMultiplayerFixes(); InstallMultiplayerFixes(); }
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
#ifdef SOR_DEV   // the apply check and the weapon-cycle logs: developer builds only
    if (Matches(kApply, "40534883ec20486381a8220000488bd94c69c00801000048") && Matches(kLookup, "4889742410574881ece00000008bf90f29b424d000000048")) {
        s_lookup = (Lookup_t)(Base() + kLookup);
        if (MH_CreateHook(Base() + kApply, (void*)Hook_Apply, (void**)&o_Apply) == MH_OK && MH_EnableHook(Base() + kApply) == MH_OK) { s_kbOk = true; Log("Keybind fix: active"); }
    } else Log("Keybind fix: code not as expected, left alone");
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
    InstallAnimSetFix();
    extern void InstallOnline(); InstallOnline();
    InstallMenu();
    InstallResolution();
}
