// Chaos Squad on the pause map, as on Xbox One: the photo booths (the doors to Chaos Squad) are shown with the game's
// own Chaos Squad mark (the smiley face) and a "Chaos Squad" entry in the map's key.
//
// Where they are: the map screen (PauseMapUI) loads configs/sunset_city_mapdata/sunset_city_mapdata.config when it opens
// (0x4fccd0: the config at +0xe0, its load state at [+0xf0], 3 when loaded). The config keeps the Chaos Squad points in
// a list at +0x38 (entries of 0x50 bytes at [+0x40], how many at +0x48, the place at entry +0x20: x, y, z). On PC the
// map code asks "is Chaos Squad available" (0x5a3520, which answers no) before using them, so they were never shown.
// The mod reads them when the map asks (localize SOR_MAP_BOOTHS) and the map draws them (menupatch.py, SorBooths).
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

static uint8_t* volatile s_mapUI = nullptr;
typedef void (*MapOpen_t)(uint8_t* ui);
static MapOpen_t o_MapOpen;
static void Hook_MapOpen(uint8_t* ui) { s_mapUI = ui; o_MapOpen(ui); }

// "x\x1fy\x1fz\x1e..." for every Chaos Squad point, "" while the map data is not there (the map asks again).
const char* MapBooths() {
    static char buf[16384];
    uint8_t* ui = s_mapUI; if (!ui || !Readable(ui + 0xe0, 0x18)) return "";
    uint8_t* st = *(uint8_t**)(ui + 0xf0); if (!Readable(st, 1) || *st != 3) return "";
    uint8_t* c = *(uint8_t**)(ui + 0xe0); if (!Readable(c, 0x50)) return "";
    int n = *(int*)(c + 0x48); uint8_t* a = *(uint8_t**)(c + 0x40);
    if (n <= 0 || n > 256 || !Readable(a, (size_t)n * 0x50)) return "";
    int k = 0; buf[0] = 0;
    for (int i = 0; i < n && k < (int)sizeof buf - 64; i++) {
        float* p = (float*)(a + (size_t)i * 0x50 + 0x20);
        if (!(p[0] == p[0]) || fabsf(p[0]) > 1e5f || fabsf(p[2]) > 1e5f) continue;
        k += snprintf(buf + k, sizeof buf - k, "%.2f\x1f%.2f\x1f%.2f\x1e", p[0], p[1], p[2]);
    }
    static int told = 0; if (!told++) Log("Map: %d Chaos Squad photo booths", n);
#ifdef SOR_DEV
    static int dev = 0; if (!dev++) for (int i = 0; i < n && i < 4; i++) { float* p = (float*)(a + (size_t)i * 0x50 + 0x20); Log("dev: booth %d at %.1f %.1f %.1f", i, p[0], p[1], p[2]); }
#endif
    return buf;
}

#ifdef SOR_DEV
// Developer: the map's data (with the map open once): the config and every list in it, raw, to a file.
void DevMapData() {
    uint8_t* ui = s_mapUI; if (!ui || !Readable(ui + 0xe0, 0x18)) { Log("dev: open the map first"); return; }
    uint8_t* c = *(uint8_t**)(ui + 0xe0); if (!Readable(c, 0x200)) { Log("dev: no map data"); return; }
    FILE* f = fopen("SunsetOverdriveReborn_mapdata.bin", "wb"); if (!f) return;
    uint64_t at = (uint64_t)c; fwrite(&at, 8, 1, f); fwrite(c, 0x200, 1, f); int n = 0;
    for (int o = 0; o < 0x200; o += 8) {
        uint8_t* p = *(uint8_t**)(c + o); if ((uintptr_t)p < 0x10000 || !Readable(p, 16)) continue;
        uint32_t len = 0x20000; while (len > 16 && !Readable(p, len)) len /= 2;
        uint64_t a = (uint64_t)p; uint32_t h[2] = { (uint32_t)o, len }; fwrite(h, 8, 1, f); fwrite(&a, 8, 1, f); fwrite(p, len, 1, f); n++; }
    fclose(f); Log("dev: map data written (%d lists)", n);
}
#endif
void InstallMapMarks() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    if (Matches(0x4fccd0, "40534883ec20488bd9e8") && Matches(0x4fcd0a, "488d8be0000000") &&
        MH_CreateHook(B() + 0x4fccd0, (void*)Hook_MapOpen, (void**)&o_MapOpen) == MH_OK && MH_EnableHook(B() + 0x4fccd0) == MH_OK) Log("Map: Chaos Squad photo booths shown");
    else Log("Map: map screen code not as expected, no photo booths");
}
