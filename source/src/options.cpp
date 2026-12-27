// Game options the mod takes over from the game's own menu:
//  - Anti-Aliasing. The engine reads its mode from a global (0 off, 1 SMAA, 2 SMAA T2x: SMAA with a two-frame temporal
//    resolve). The mod's own row offers Off / FXAA / SMAA / SMAA T2x / TAA, TAA by default; FXAA and SMAA are the mod's
//    own passes (d3d.cpp) with the engine's anti-aliasing off; SMAA T2x is the engine's; TAA is the mod's own on the
//    engine's SMAA T2x passes (d3d.cpp). The profile apply (0x286db0, which copies the user preferences
//    into the engine's globals) is followed by the mod's choice, so the game's saved choice no longer matters.
//    (The game's TAA was thought refused on PC: it is not. Choosing it in the game's menu needs "keep changes" answered
//    within the countdown, or the menu puts the old choice back.)
//  - Frame Rate Throttle. The engine's frame interval (float: vertical blanks per frame, 0 none) comes from the same
//    apply; the mod keeps it at none and its own Frame Rate Limit takes the throttle's place in the menu.
//  - Screen shake. Every camera shake starts in the camera system's AddShake (0x19b3eb0, which hands back a handle; a
//    handle of 0 is what it gives when its 16 shake slots are full, and its callers expect that). With Screen Shake off
//    the mod answers 0 without starting the shake.
#include "common.h"
#include "MinHook.h"

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
static const uint32_t kApplyVideo = 0x286db0, kAaMode = 0x42aed00, kFrameInterval = 0x42aeebc, kAddShake = 0x19b3eb0;
static bool s_aaOk = false, s_shakeOk = false;

// SMAA is the mod's own once its shaders are ready (d3d.cpp); the game's SMAA runs until then.
#ifdef SOR_DEV
volatile LONG g_devGameSmaa = 0;          // developer: "gamesmaa 1" brings back the game's own SMAA, to compare
#define GAME_SMAA_FORCED g_devGameSmaa
#else
#define GAME_SMAA_FORCED 0
#endif
int GameAaMode() { extern bool ModSmaaReady(); return cfg.antiAliasing >= 3 ? 2 : cfg.antiAliasing == 2 ? (ModSmaaReady() && !GAME_SMAA_FORCED ? 0 : 1) : 0; }
bool ModFxaaOn() { return cfg.antiAliasing == 1; }
// Puts the mod's anti-aliasing choice and "no throttle" into the engine (game thread or the menu's thread: plain stores).
void ApplyGameVideoOptions() {
    if (!s_aaOk) return;
    *(volatile int*)(Base() + kAaMode) = GameAaMode();
    *(volatile float*)(Base() + kFrameInterval) = 0.0f;
}
// Now and then (game thread): a cutscene or the clothing menu puts back the anti-aliasing it found when it began, which is
// the old one when the player changed it meanwhile. 1 is the game's own choice while they run.
void KeepAaMode() {
    if (!s_aaOk) return; static DWORD next = 0; DWORD now = GetTickCount(); if ((int)(now - next) < 0) return; next = now + 1000;
    int m = *(volatile int*)(Base() + kAaMode); if (m != 1 && m != GameAaMode()) ApplyGameVideoOptions();
}
typedef void (*ApplyVideo_t)(void* mgr, bool save);
static ApplyVideo_t o_ApplyVideo;
static void Hook_ApplyVideo(void* mgr, bool save) {
    o_ApplyVideo(mgr, save);
    static int n = 0; int was = *(int*)(Base() + kAaMode); float fi = *(float*)(Base() + kFrameInterval);
    ApplyGameVideoOptions();
    if (n++ < 6) Log("Video options applied: anti-aliasing %s (the game's choice was %d), frame interval %.0f -> none",
                     cfg.antiAliasing == 0 ? "off" : cfg.antiAliasing == 1 ? "FXAA" : cfg.antiAliasing == 2 ? "SMAA" : cfg.antiAliasing == 3 ? "SMAA T2x" : "TAA", was, fi);
}
typedef uint32_t* (*AddShake_t)(void* cs, uint32_t* out, int a3, void* a4, float a5, float a6, float a7, void* a8);
static AddShake_t o_AddShake;
static uint32_t* Hook_AddShake(void* cs, uint32_t* out, int a3, void* a4, float a5, float a6, float a7, void* a8) {
    if (!cfg.screenShake && out) { *out = 0; return out; }
    return o_AddShake(cs, out, a3, a4, a5, a6, a7, a8);
}
void InstallOptions() {
    if (Matches(kApplyVideo, "41564883ec3048c7442420feffffff48") && Matches(0x286ed0, "418b842e401f00008905227e0204") && Matches(0x286f13, "f30f1105a17f0204") &&
        MH_CreateHook(Base() + kApplyVideo, (void*)Hook_ApplyVideo, (void**)&o_ApplyVideo) == MH_OK && MH_EnableHook(Base() + kApplyVideo) == MH_OK) {
        s_aaOk = true; Log("Anti-aliasing and frame throttle: the mod's options are used (anti-aliasing %d)", cfg.antiAliasing); }
    else Log("Anti-aliasing: code not as expected, the game's own option stays");
    if (Matches(kAddShake, "48895c240848896c24104889") &&
        MH_CreateHook(Base() + kAddShake, (void*)Hook_AddShake, (void**)&o_AddShake) == MH_OK && MH_EnableHook(Base() + kAddShake) == MH_OK) s_shakeOk = true;
    else Log("Screen shake: code not as expected, the option does nothing");
}
bool OptionsAaAvailable() { return s_aaOk; }
