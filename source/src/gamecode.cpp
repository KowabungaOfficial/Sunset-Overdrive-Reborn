// The few places where the mod works inside the game's own code. Sunset.exe is encrypted on disk and decrypted in memory
// when it starts, so these are set up only once the game is running (when it makes its Direct3D device), and each one
// first checks that the bytes at its address are exactly the ones expected for the 2018 Steam build; anything else
// (another build, an update) is left alone and the log says so.
//
// Field of view and ultrawide. Every camera projection goes through one of two functions (Insomniac's
// View::SetPerspective, at 0x1895fd0 and 0x1896170). They take a horizontal field of view and the aspect ratio, and
// derive the vertical one from them, so on a screen wider than 16:9 the picture is cropped top and bottom ("Vert-").
// For the views drawn at the game's resolution (not shadows, light maps or reflection cube maps), the mod widens the
// horizontal angle so the vertical one stays what it is at 16:9 ("Hor+"), and adds the FOV setting on top.
#include "common.h"
#include "MinHook.h"

struct Site { uint32_t rva; const char* name; const uint8_t* sig; size_t n; };
static const uint8_t kPersp1[] = { 0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x81,0xec,0x90,0x00,0x00,0x00,0xf3,0x0f,0x10,0x84,0x24,0xc0,0x00,0x00,0x00,0x48,0x8b,0xfa,0x0f,0x2f,0x05 };
static const uint8_t kPersp2[] = { 0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x57,0x48,0x81,0xec,0xd0,0x00,0x00,0x00,0xf3,0x0f,0x10,0x84,0x24,0x00,0x01,0x00,0x00,0x48,0x8b,0xfa,0x0f,0x2f,0x05 };
static const uint32_t kRenderSize = 0x42aeeb0;      // the game's render width and height (two ints)

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const uint8_t* sig, size_t n) {
    MEMORY_BASIC_INFORMATION mi; uint8_t* p = Base() + rva;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || !(mi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
    return memcmp(p, sig, n) == 0;
}
static bool s_known = false;
bool GameBuildKnown() { return s_known; }
void CheckGameBuild() {
    static bool done = false; if (done) return; done = true;
    s_known = Matches(0x1895fd0, kPersp1, sizeof kPersp1) && Matches(0x1896170, kPersp2, sizeof kPersp2);
    Log(s_known ? "Game code: the 2018 Steam build (field of view and ultrawide available)" : "Game code: not the build the mod knows; field of view and ultrawide stay off");
}

// ------------------------------------------------------------ field of view
typedef void (*Persp_t)(void*, void*, float, float, float, float, float, float, float, float, uint8_t);
static Persp_t o_P1, o_P2;
static float s_out[8]; static int s_outN = 0; static unsigned s_outKey = 0;
static volatile LONG s_fovHits = 0;
float g_lastFov = 0, g_lastAspect = 0;
void* volatile g_mainView = nullptr;      // the last view drawn at the game's resolution (the player's camera)
void* volatile g_mainXform = nullptr;     // the camera matrix that view was given
float g_mainNear = 0, g_mainFar = 0;
struct CallerStat { uintptr_t ret; LONG n; float fov, aspect, out; };
static CallerStat s_callers[24]; static volatile LONG s_callerN = 0;
static void Note(void* ret, float fov, float aspect, float out) {
    uintptr_t r = (uintptr_t)ret - (uintptr_t)g_exe;
    for (int i = 0; i < s_callerN; i++) if (s_callers[i].ret == r) { s_callers[i].n++; s_callers[i].fov = fov; s_callers[i].aspect = aspect; s_callers[i].out = out; return; }
    LONG i = InterlockedIncrement(&s_callerN) - 1; if (i < 24) s_callers[i] = { r, 1, fov, aspect, out }; else InterlockedDecrement(&s_callerN);
}
void LogFovCallers() { for (int i = 0; i < s_callerN && i < 24; i++) Log("  projection from +0x%llx: %ld calls, fov %.2f deg, aspect %.3f -> %.2f deg", (unsigned long long)s_callers[i].ret, s_callers[i].n, s_callers[i].fov * 57.2958f, s_callers[i].aspect, s_callers[i].out * 57.2958f); }
static float Adjust(float fov, float aspect) {
    const int* rs = (const int*)(Base() + kRenderSize); int w = (rs[0] + 3) & ~3, h = (rs[1] + 3) & ~3;
    if (w < 64 || h < 64) return fov;
    float ra = (float)w / h;
    if (aspect < 0.3f || fabsf(aspect - ra) > ra * 0.02f || fov < 0.17f || fov > 2.8f) return fov;     // not a view at the game's resolution
    // A copy of a view already adjusted comes back with the angle the mod gave it: left as it is. Only angles given for the
    // current settings count, and only ones the mod changed. (Kept regardless, the game's own angle got in whenever the
    // setting was the game's 69 or Game Default, or passed through it on the slider: from then on every camera matched
    // it and the field of view stayed put until a restart.)
    unsigned key = ((unsigned)(cfg.fov * 4 + (cfg.ultrawide ? 2 : 0) + 1) * 8191u + (unsigned)w) * 8191u + (unsigned)h;   // the settings and the size
    if (key != s_outKey) { for (float& o : s_out) o = 0; s_outKey = key; }
    for (int i = 0; i < 8; i++) if (fabsf(s_out[i] - fov) < 1e-4f) return fov;
    float f = fov;
    float t = tanf(f * 0.5f);
    // Scaled in tangent space rather than added, so the game's own changes (wider when sprinting, narrower when aiming)
    // keep their proportions at any setting.
    if (cfg.fov) t *= tanf(cfg.fov * 0.00872664626f) / tanf(kGameFovDeg * 0.00872664626f);
    if (cfg.ultrawide && aspect > 16.0f / 9.0f + 0.01f) t *= aspect / (16.0f / 9.0f);
    float out = 2.0f * atanf(t); if (out > 2.97f) out = 2.97f;        // 170 degrees at most
    if (fabsf(out - fov) > 1e-5f) s_out[s_outN++ & 7] = out;
    InterlockedIncrement(&s_fovHits); g_lastFov = out; g_lastAspect = aspect;
    return out;
}
static void Hook_P1(void* v, void* o, float n, float f, float fov, float a, float a7, float a8, float a9, float a10, uint8_t a11) { float x = Adjust(fov, a); if (x != fov || (cfg.fov == 0 && fabsf(a - g_lastAspect) < 0.01f)) { g_mainView = v; g_mainXform = o; g_mainNear = n; g_mainFar = f; } Note(__builtin_return_address(0), fov, a, x); o_P1(v, o, n, f, x, a, a7, a8, a9, a10, a11); }
static void Hook_P2(void* v, void* o, float n, float f, float fov, float a, float a7, float a8, float a9, float a10, uint8_t a11) { float x = Adjust(fov, a); if (x != fov) { g_mainView = v; g_mainXform = o; g_mainNear = n; g_mainFar = f; } Note(__builtin_return_address(0), fov, a, x); o_P2(v, o, n, f, x, a, a7, a8, a9, a10, a11); }

static bool s_fovHooked = false;
static bool NeedFov() {
    if (cfg.fov && cfg.fov != kGameFovDeg) return true;
    if (!cfg.ultrawide || !s_known) return false;
    const int* rs = (const int*)(Base() + kRenderSize); return rs[1] > 0 && (float)rs[0] / rs[1] > 16.0f / 9.0f + 0.01f;
}
// Called at start-up (once the device exists) and whenever the setting changes: the hooks go in only when needed,
// so a 16:9 screen with the FOV at its default never touches the game's code.
void UpdateGameHooks() {
    if (!s_known || s_fovHooked || !NeedFov()) return;
    bool a = Hook(Base() + 0x1895fd0, (void*)Hook_P1, (void**)&o_P1, "View::SetPerspective");
    bool b = Hook(Base() + 0x1896170, (void*)Hook_P2, (void**)&o_P2, "View::SetPerspective (2)");
    if (a) MH_EnableHook(Base() + 0x1895fd0); if (b) MH_EnableHook(Base() + 0x1896170);
    s_fovHooked = a && b; Log(s_fovHooked ? "Field of view: active" : "Field of view: could not be set up");
}
int FovHits() { return (int)s_fovHits; }
bool FovActive() { return s_fovHooked; }
