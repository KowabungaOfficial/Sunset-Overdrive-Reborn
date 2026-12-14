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

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}

static const float kDetail[4] = { 1.0f, 1.5f, 2.0f, 4.0f };
static const float kDistance[4] = { 1.0f, 1.5f, 2.0f, 3.0f };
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
    Log("Draw distance: %s", n == 2 ? "active" : n ? "partly active" : "code not as expected, left alone");
}
