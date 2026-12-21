// Picture quality: the TAA camera jitter, radial blur, the shadow maps, and (developer builds) what the renderer is set up with.
//
// TAA jitter. With the game's SMAA T2x (and the mod's TAA, which runs on its passes) the camera is moved by a fraction of a pixel every frame, so edges are
// sampled at more than one place: 0x1886ec0 (view, &x, &y) gives the offset, scale (view +0x1210) times one of two
// entries of a table at 0x377cb00 ((0.25, -0.25), (-0.25, 0.25), picked by the frame counter at 0x427ceb0 & 1) over
// the view's size (+0x388, +0x38c), and nothing when it is off. Two places only: with the mod's TAA, which keeps its
// own picture of the past frames (d3d.cpp), the camera visits sixteen places (Halton 2,3) instead, so the past frames
// together hold sixteen samples of every pixel.
//
// Shadow maps. The renderer's start (0x1891830) makes the shadow map pool (0x192c480: ShadowMapManager at 0x4338530, up
// to 256 maps of one size, from the start settings +0x1c count and +0x20 size: 16 maps of 1536x1536 in one texture array,
// R16). The sun's cascades and the lights' shadows are drawn into it.
#include "common.h"
#include "MinHook.h"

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

// ------------------------------------------------------------ TAA jitter
bool TaaAccumOn();       // d3d.cpp: the mod's TAA with its own past frames is in use
// 2.16: sixteen places (Halton 2, 3, 1..16, minus 0.5) over the whole pixel. The game's jitter is in clip space per
// half view size (its own SMAA T2x places, +-0.25, are +-0.125 pixels; read back from the projection the resolve gets,
// b0's view-to-clip row 2), so a spread of 2 is one whole pixel: 2.15's eight places over "0.7" covered 35% of a pixel
// and the first 2.16's sixteen over "1.0" half of it, which left thin wires, railings and roof edges stepped.
// Measured against a 1.5x render scale picture with the 2.16 resolve: 8 and 32 places came out a little further from it
// than 16, and 8 shimmered more.
static float s_halton[32][2]; static int s_jitN = 16; static float s_spread = 2.0f;
static float Radical(int i, int b) { float f = 1, r = 0; while (i > 0) { f /= b; r += f * (i % b); i /= b; } return r; }
static struct HaltonInit { HaltonInit() { for (int i = 0; i < 32; i++) { s_halton[i][0] = Radical(i + 1, 2) - 0.5f; s_halton[i][1] = Radical(i + 1, 3) - 0.5f; } } } s_haltonInit;
#ifdef SOR_DEV
void DevTaaJitter(int n, float spread) { if (n == 2 || n == 4 || n == 8 || n == 16 || n == 32) s_jitN = n; if (spread > 0 && spread <= 8) s_spread = spread; Log("dev: TAA jitter %d places over %.2f of a pixel", s_jitN, s_spread); }
#endif
volatile float g_taaJitX = 0, g_taaJitY = 0;       // the last place given to the main view (Halton units)
typedef void (*Jitter_t)(uint8_t* view, float* x, float* y);
static Jitter_t o_Jitter;
static void Hook_Jitter(uint8_t* view, float* x, float* y) {
    o_Jitter(view, x, y);
#ifdef SOR_DEV
    if (view && *(float*)(view + 0x388) >= 640.0f) { extern uint8_t* volatile g_devMainView; g_devMainView = view; static bool t = false; if (!t) { t = true; Log("dev: the jitter runs on thread %lu", GetCurrentThreadId()); } }
    if (view && x && y && *(float*)(view + 0x388) >= 640.0f) {     // the main view: when does the game turn its TAA off?
        static int last = -1, said = 0; int on = (*x != 0.0f || *y != 0.0f) ? 1 : 0;
        if (on != last && said < 60) { said++; last = on;
            Log("dev: TAA jitter %s (view %.0fx%.0f, flags +364 %08x, scale %.3f, aa %d, +1160 %p)", on ? "on" : "off", *(float*)(view + 0x388), *(float*)(view + 0x38c),
                *(uint32_t*)(view + 0x364), *(float*)(view + 0x1210), *(int*)(B() + 0x42aed00), *(void**)(view + 0x1160)); }
    }
#endif
    if (!x || !y || (*x == 0.0f && *y == 0.0f) || !TaaAccumOn()) return;      // TAA off, or the game's own resolve
    float s = *(float*)(view + 0x1210), w = *(float*)(view + 0x388), h = *(float*)(view + 0x38c);
    if (!(s > 0.0f) || !(w > 0.0f) || !(h > 0.0f)) return;
    int i = (int)(*(volatile uint32_t*)(B() + 0x427ceb0) & (s_jitN - 1));
    *x = s * s_halton[i][0] * s_spread / w; *y = s * s_halton[i][1] * s_spread / h;
    if (w >= 640.0f) { g_taaJitX = s_halton[i][0] * s_spread; g_taaJitY = s_halton[i][1] * s_spread; }    // the main view's, for the resolve's dev check
#ifdef SOR_DEV
    static int n = 0; if (n++ < 3) Log("dev: TAA jitter: scale %.3f, view %.0fx%.0f, sample %d (%.3f, %.3f px)", s, w, h, i, s_halton[i][0], s_halton[i][1]);
#endif
}

#ifdef SOR_DEV
uint8_t* volatile g_devMainView = nullptr;
// dev "viewdump <name>": the main view's first 0x2000 bytes to dev_view_<name>.bin (to find its camera matrices)
void DevViewDump(const char* name) {
    uint8_t* v = g_devMainView; if (!v || !Readable(v, 0x2000)) { Log("dev: no main view"); return; }
    static uint8_t buf[0x2000]; memcpy(buf, v, sizeof buf);
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_view_%s.bin", ModDir(), name ? name : "x");
    if (FILE* f = fopen(p, "wb")) { fwrite(buf, 1, sizeof buf, f); fclose(f); Log("dev: view %p written to %s", (void*)v, p); }
}
#endif
// ------------------------------------------------------------ TAA while the camera moves
// 0x18887e0 (view, seconds): the game's TAA strength (view +0x1210, the jitter's scale too) goes to 0 within 6 frames
// whenever the camera moves at all (position +0x30 against last frame's +0x530 faster than 0.01 a second, or its
// forward +0x20 against +0x520 faster than 0.005) and back up when it stops: its motion vectors have no camera motion.
// With the mod's TAA following the camera (d3d.cpp), it stays at full strength.
bool TaaKeepOnWhileMoving();
typedef void (*TaaStrength_t)(uint8_t* view, float dt);
static TaaStrength_t o_TaaStrength;
static void Hook_TaaStrength(uint8_t* view, float dt) {
    o_TaaStrength(view, dt);
    if (view && TaaKeepOnWhileMoving()) { *(float*)(view + 0x1214) = 1.0f; *(float*)(view + 0x1210) = 1.0f; }
}
// ------------------------------------------------------------ shadow maps (light pool)
typedef bool (*ShadowPool_t)(uint8_t* mgr, int count, int size);
static ShadowPool_t o_ShadowPool;
static int s_shadowSize = 0, s_shadowCount = 0;
// Level of Detail sets their size too (the sun's cascades and the lights' shadows share the pool): the game's own 1536,
// High 2048, Very High 3072, Maximum 4096. The pool is made once, at the start: a change applies at the next start.
static const int kShadowSize[4] = { 0, 2048, 3072, 4096 };
static bool Hook_ShadowPool(uint8_t* mgr, int count, int size) {
    int lv = cfg.lodDetail < 0 ? 0 : cfg.lodDetail > 3 ? 3 : cfg.lodDetail, want = size;
    if (size > 0 && size < kShadowSize[lv] && count > 0 && count <= 64) want = kShadowSize[lv];
    s_shadowSize = want; s_shadowCount = count;
    if (want != size) Log("Shadows: %d shadow maps of %dx%d (the game's %dx%d)", count, want, want, size, size);
    else Log("Shadows: %d shadow maps of %dx%d (the game's own)", count, size, size);
    bool ok = o_ShadowPool(mgr, count, want);
    if (!ok && want != size) { Log("Shadows: no room for %dx%d, the game's size is used", want, want); ok = o_ShadowPool(mgr, count, size); s_shadowSize = size; }
    return ok;
}

#ifdef SOR_DEV
// ------------------------------------------------------------ developer: what the renderer starts with
typedef bool (*RenderStart_t)(uint8_t* settings);
static RenderStart_t o_RenderStart;
static bool Hook_RenderStart(uint8_t* st) {
    if (Readable(st, 0x60)) {
        char line[512]; int k = 0;
        for (int i = 0; i < 0x60; i += 4) k += snprintf(line + k, sizeof line - k, " +%02x:%d", i, *(int*)(st + i));
        Log("dev: renderer start settings:%s", line);
    }
    return o_RenderStart(st);
}
// The SSAO settings of the scene (scene +0x201b0, four numbers) as the SSAO pass sets them up (0x1940fa0).
typedef void (*Ssao_t)(uint8_t* view, uint8_t* scene);
static Ssao_t o_Ssao;
static void Hook_Ssao(uint8_t* view, uint8_t* scene) {
    static ULONGLONG last = 0; ULONGLONG now = GetTickCount64();
    if (scene && now - last > 20000 && Readable(scene + 0x201b0, 16)) { last = now; float* f = (float*)(scene + 0x201b0); Log("dev: SSAO settings %.3f %.3f %.3f %.3f", f[0], f[1], f[2], f[3]); }
    o_Ssao(view, scene);
}
#endif

// Radial blur. The game blurs the picture outward from a point for a list of requests each frame (0x18b5400: the list
// and its length): the streaks when boosting on rails, and whatever else asks for one. With Radial Blur off the mod
// hands it an empty list, which is what it gets when nothing asks (it then only resets its render state).
typedef void (*RadialBlur_t)(void* list, int count, void* a3, void* a4);
static RadialBlur_t o_RadialBlur;
#ifdef SOR_DEV
volatile LONG g_devRadialShots = 0;      // "radialshot N": a screenshot and a shader list of the 6th frame of the next N radial blurs
void RequestScreenshotTo(const char* path, bool ui); void DevPsHist(const char* name);
static int s_rbRun = 0, s_rbBursts = 0; static ULONGLONG s_rbLast = 0;
#endif
static void Hook_RadialBlur(void* list, int count, void* a3, void* a4) {
#ifdef SOR_DEV
    if (count > 0) { ULONGLONG now = GetTickCount64();
        if (now - s_rbLast > 250) { if (s_rbRun) Log("dev: radial blur %d lasted %d frames", s_rbBursts, s_rbRun); s_rbRun = 0; s_rbBursts++; Log("dev: radial blur %d starts (%d request(s))%s", s_rbBursts, count, cfg.radialBlur ? "" : ", not drawn"); }
        s_rbLast = now;
        if (++s_rbRun == 6 && g_devRadialShots > 0) { InterlockedDecrement(&g_devRadialShots); char p[MAX_PATH], nm[16]; snprintf(p, sizeof p, "%s\\dev_rb%d.jpg", ModDir(), s_rbBursts);
            snprintf(nm, sizeof nm, "rb%d", s_rbBursts); RequestScreenshotTo(p, false); DevPsHist(nm); } }
#endif
    o_RadialBlur(list, cfg.radialBlur ? count : 0, a3, a4);
}
void InstallGfx() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    // 0x1886ec0: cmp dword [0x42aeb64], 2 ... the jitter (begins with that compare)
    if (Matches(0x1886ec0, "833d9d7ca20202") && Matches(0x1886f13, "4c8d0de65bef01") &&
        MH_CreateHook(B() + 0x1886ec0, (void*)Hook_Jitter, (void**)&o_Jitter) == MH_OK && MH_EnableHook(B() + 0x1886ec0) == MH_OK) Log("TAA: camera jitter ready (sixteen samples with the mod's TAA)");
    else Log("TAA: camera jitter code not as expected, the game's two samples stay");
    // 0x18887e0: the TAA strength (push rbx; sub rsp, 30h ... mov dword [rbx+1214h], 1.0)
    if (Matches(0x18887e0, "40534883ec300f57c0488bd90f2fc876") && Matches(0x188883c, "c783141200000000803f") &&
        MH_CreateHook(B() + 0x18887e0, (void*)Hook_TaaStrength, (void**)&o_TaaStrength) == MH_OK && MH_EnableHook(B() + 0x18887e0) == MH_OK) Log("TAA: can stay on while the camera moves");
    else Log("TAA: the game's TAA strength code is not as expected, TAA fades while the camera moves");
    // 0x18b5400: mov rax, rsp; push rbp/rbx/rsi/rdi/r14; lea rbp, [rax-148h]; sub rsp, 220h; ... the radial blur shader
    if (Matches(0x18b5400, "488bc4555356574156488da8b8feffff4881ec20020000") && Matches(0x18b5550, "488b88b0070000") &&
        MH_CreateHook(B() + 0x18b5400, (void*)Hook_RadialBlur, (void**)&o_RadialBlur) == MH_OK && MH_EnableHook(B() + 0x18b5400) == MH_OK) Log("Radial blur: can be switched off");
    else Log("Radial blur: code not as expected, the option does nothing");
    if (Matches(0x192c480, "48895c2408") && Matches(0x192c4c7, "4c8d054adcfc00") &&
        MH_CreateHook(B() + 0x192c480, (void*)Hook_ShadowPool, (void**)&o_ShadowPool) == MH_OK) MH_EnableHook(B() + 0x192c480);
#ifdef SOR_DEV
    if (Matches(0x1891830, "40534883ec20") && MH_CreateHook(B() + 0x1891830, (void*)Hook_RenderStart, (void**)&o_RenderStart) == MH_OK) MH_EnableHook(B() + 0x1891830);
    if (Matches(0x1940fa0, "48895c2408574883ec20") && MH_CreateHook(B() + 0x1940fa0, (void*)Hook_Ssao, (void**)&o_Ssao) == MH_OK) MH_EnableHook(B() + 0x1940fa0);
#endif
}
