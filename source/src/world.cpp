// Draw distance and level of detail.
//
// Draw distance: small scattered things (the clutter on streets and roofs) are drawn up to a distance set per kind
// (25 to 70 metres) times a scale the system keeps (0x19643a0 reads it at +0x1230, 1.0 in the game), and fade out
// over the last fifth of it; lights fade out at a distance of their own (0x1848860 reads it at +0x88 and +0xd0). The
// setting raises the scale and gives the light function a copy of each light with its fade distances multiplied.
//
// Level of detail: the renderer decides how sharp each texture has to be from how big the surface is on screen, in
// pixels: one function (0x1846c90) works that out (size / distance, times the render size, over the view's extent)
// for every textured thing, thousands of times a frame, and the texture streamer loads the mip levels that size
// needs. The setting multiplies that size, so distant surfaces get the sharper mips sooner.
#include "common.h"
#include "MinHook.h"
#include <psapi.h>

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}

// Level of Detail: High, Very High, Maximum. At Maximum a surface asks for the mip it would ask for 16 times nearer
// (four mips sharper): textures are at full detail as far out as the streamer has them (buildings across the city).
static const float kDetail[4] = { 1.0f, 2.0f, 4.0f, 16.0f };
// Draw Distance: Far, Very Far, Maximum (small things and lights up to four times farther).
static const float kDistance[4] = { 1.0f, 1.5f, 2.5f, 4.0f };
static int Level(int v) { return v < 0 ? 0 : v > 3 ? 3 : v; }
typedef float (*ScreenSize_t)(void* scene, void* view, float dist, float size);
static ScreenSize_t o_ScreenSize;
static float Hook_ScreenSize(void* scene, void* view, float dist, float size) { return o_ScreenSize(scene, view, dist, size) * kDetail[Level(cfg.lodDetail)]; }

typedef void (*Clutter_t)(void* sys, void* kind, void* item, void* view);
static Clutter_t o_Clutter; static float s_clutterBase = 0; static void* s_clutterSys = nullptr;
static void Hook_Clutter(void* sys, void* kind, void* item, void* view) {
    if (sys) {
        float* scale = (float*)((uint8_t*)sys + 0x1230);
        if (sys != s_clutterSys) { s_clutterSys = sys; s_clutterBase = *scale > 0.01f && *scale < 100.f ? *scale : 1.0f; }
        float want = s_clutterBase * kDistance[Level(cfg.drawDistance)];
        if (*scale != want) *scale = want;
    }
    o_Clutter(sys, kind, item, view);
}
typedef void (*LightFade_t)(void* light, void* view, float* rgb, float* intensity, int* flag);
static LightFade_t o_LightFade;
static void Hook_LightFade(void* light, void* view, float* rgb, float* intensity, int* flag) {
    int lv = Level(cfg.drawDistance);
    if (!lv || !light) { o_LightFade(light, view, rgb, intensity, flag); return; }
    alignas(16) uint8_t copy[0x100]; memcpy(copy, light, sizeof copy);           // the function only reads the light
    *(float*)(copy + 0x88) *= kDistance[lv]; *(float*)(copy + 0xd0) *= kDistance[lv];
    o_LightFade(copy, view, rgb, intensity, flag);
}

// Buildings: the city is cut into hexes. A hex's full-detail buildings (hex_N_art.zone) are streamed in only while the
// player is within the hex's load distance and dropped again past its unload distance; farther hexes show their low-detail
// stand-in (hex_N_art_imposter.zone). 0x125e950 (world, wanted set, distances out, streaming source) decides which hexes
// are wanted: for each hex record (0x1258e80(world+0x18088, i): x at +4, z at +0xc, settings at +0x10) it compares the
// squared distance with the settings' load (+0x10) and unload (+0x14) values, whole numbers in square metres. The setting
// scales those values, so full-detail buildings reach farther. The originals are kept, so lowering the setting restores them.
// Tested: at 1.35x (17 hexes instead of 11) and 2.1x the game crashed within a minute: a hex brings its characters and
// props with its buildings, and the game's pools for them overflow (a null actor at 0x181cce0, a failed spawn at
// 0x624ac3). So the reach stays the game's own; developer builds can still try others with "hexreach".
static float kHexReach[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
struct HexCfg { uint8_t* p; uint32_t load, unload; };
static HexCfg s_hexCfg[256]; static int s_hexCfgN = 0; static int s_hexLevel = -1;
typedef bool (*Wanted_t)(uint8_t* world, uint32_t* wanted, float* dist, float* src);
static Wanted_t o_Wanted;
static bool HexReadable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi; if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE))) return false;
    return (uint8_t*)p + n <= (uint8_t*)mi.BaseAddress + mi.RegionSize;
}
static void ScaleHexes(uint8_t* world) {
    uint8_t* db = *(uint8_t**)(world + 0x18088); if (!HexReadable(db, 0x60)) return;
    int n = *(int*)(db + 0x58), lv = Level(cfg.drawDistance); if (n <= 0 || n > 1024) return;
    typedef uint8_t* (*Hex_t)(uint8_t* db, int i); Hex_t hex = (Hex_t)(Base() + 0x1258e80);
    bool changed = lv != s_hexLevel; int found = 0;
    static ULONGLONG s_scan = 0; ULONGLONG now = GetTickCount64();
    if (!changed && now - s_scan < 2000) return;           // look for newly loaded settings every two seconds
    s_scan = now;
    for (int i = 0; i < n; i++) {
        uint8_t* h = hex(db, i); if (!HexReadable(h, 0x68)) continue;
        uint8_t* c = *(uint8_t**)(h + 0x10); if (!HexReadable(c, 0x18)) continue;
        int k = 0; for (; k < s_hexCfgN; k++) if (s_hexCfg[k].p == c) break;
        if (k == s_hexCfgN) { if (s_hexCfgN >= 256) continue; s_hexCfg[k] = { c, *(uint32_t*)(c + 0x10), *(uint32_t*)(c + 0x14) }; s_hexCfgN++; changed = true; found++;
            if (s_hexCfgN <= 4) Log("Buildings: hex streaming settings: full detail within %.0f m, dropped past %.0f m", sqrt((double)s_hexCfg[k].load), sqrt((double)s_hexCfg[k].unload)); }
    }
    if (!changed) return;
    double f = (double)kHexReach[lv] * kHexReach[lv];        // squared distances
    for (int k = 0; k < s_hexCfgN; k++) {
        if (!HexReadable(s_hexCfg[k].p, 0x18)) continue;
        double l = s_hexCfg[k].load * f, u = s_hexCfg[k].unload * f; if (l > 4.0e9) l = 4.0e9; if (u > 4.0e9) u = 4.0e9;
        *(uint32_t*)(s_hexCfg[k].p + 0x10) = (uint32_t)l; *(uint32_t*)(s_hexCfg[k].p + 0x14) = (uint32_t)u;
    }
    if (lv != s_hexLevel && kHexReach[lv] != 1.0f) Log("Buildings: full-detail buildings reach %.0f%% as far (%d hexes, %d settings)", kHexReach[lv] * 100, n, s_hexCfgN);
    s_hexLevel = lv;
}
static volatile LONG s_hexOn = 0;        // only once a developer asked for another reach (the scan costs time)
static bool Hook_Wanted(uint8_t* world, uint32_t* wanted, float* dist, float* src) {
    if (world && s_hexOn) ScaleHexes(world);
    return o_Wanted(world, wanted, dist, src);
}
#ifdef SOR_DEV
void DevHexReach(float f) { for (int i = 1; i < 4; i++) kHexReach[i] = f; s_hexLevel = -1; InterlockedExchange(&s_hexOn, 1); Log("dev: full-detail building reach for draw distance 1-3 set to %.2fx", f); }
// Developer: how many hexes are loaded now (world +0x18094, bit 0x3ff - i).
void DevHexInfo() {
    uint8_t* w = ((uint8_t* (*)())(Base() + 0x125eb90))(); if (!w) { Log("dev: no world"); return; }
    uint8_t* db = *(uint8_t**)(w + 0x18088); int n = db ? *(int*)(db + 0x58) : 0, loaded = 0;
    for (int i = 0; i < n && i < 1024; i++) { uint32_t word = *(uint32_t*)(w + 0x18094 + ((0x3ff - i) >> 5) * 4); if (word & (1u << (i & 31))) loaded++; }
    PROCESS_MEMORY_COUNTERS_EX pm = { sizeof pm }; typedef BOOL (WINAPI* GPMI)(HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD);
    static GPMI gp = (GPMI)GetProcAddress(LoadLibraryA("psapi.dll"), "GetProcessMemoryInfo");
    if (gp) gp(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm);
    Log("dev: hexes: %d of %d loaded at full detail (draw distance %d), memory in use %.0f MB", loaded, n, cfg.drawDistance, pm.PrivateUsage / 1048576.0);
}
#endif
void ApplyDrawDistance() {}   // the hooks read the settings as they go
void InstallWorld() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    if (Matches(0x1846c90, "f30f108230030000f30f5fc2f30f5ed8")) {
        if (MH_CreateHook(Base() + 0x1846c90, (void*)Hook_ScreenSize, (void**)&o_ScreenSize) == MH_OK && MH_EnableHook(Base() + 0x1846c90) == MH_OK)
            Log("Level of detail: active");
    } else Log("Level of detail: code not as expected, left alone");
    int n = 0;
    if (Matches(0x19643a0, "4c8bdc49894b0855565741554881ecb8000000") &&
        MH_CreateHook(Base() + 0x19643a0, (void*)Hook_Clutter, (void**)&o_Clutter) == MH_OK && MH_EnableHook(Base() + 0x19643a0) == MH_OK) n++;
    if (Matches(0x1848860, "4883ec48") && Matches(0x184887b, "f30f106940") &&
        MH_CreateHook(Base() + 0x1848860, (void*)Hook_LightFade, (void**)&o_LightFade) == MH_OK && MH_EnableHook(Base() + 0x1848860) == MH_OK) n++;
#ifdef SOR_DEV
    if (Matches(0x125e950, "4053555741544155") && Matches(0x125ea6e, "f30f104004f30f10480c") && Matches(0x125eaca, "8b4110f3480f2ac08b4114") &&
        MH_CreateHook(Base() + 0x125e950, (void*)Hook_Wanted, (void**)&o_Wanted) == MH_OK && MH_EnableHook(Base() + 0x125e950) == MH_OK) n++;
    else Log("Buildings: hex streaming code not as expected, left alone");
#endif
    Log("Draw distance: %s", n >= 2 ? "active (small objects, lights)" : n ? "partly active" : "code not as expected, left alone");
}
