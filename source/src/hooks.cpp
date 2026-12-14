// Thin layer over MinHook. Every hook is on a system library function or a Direct3D / DXGI method, never on the game's code.
#include "common.h"
#include "MinHook.h"

static bool s_init = false;
static volatile LONG s_live = 0;     // after start-up, hooks go live as soon as they are made
static bool Init() {
    if (s_init) return true;
    MH_STATUS s = MH_Initialize(); s_init = s == MH_OK || s == MH_ERROR_ALREADY_INITIALIZED;
    if (!s_init) Log("Hook library failed to start (%s)", MH_StatusToString(s));
    return s_init;
}
bool Hook(void* target, void* detour, void** original, const char* name) {
    if (!target || !Init()) { Log("Hook %s: target missing", name); return false; }
    MH_STATUS s = MH_CreateHook(target, detour, original);
    if (s == MH_ERROR_ALREADY_CREATED) return true;
    if (s != MH_OK) { Log("Hook %s failed: %s", name, MH_StatusToString(s)); return false; }
    if (s_live) MH_EnableHook(target);
    if (cfg.verbose) Log("Hooked %s", name);
    return true;
}
bool HookExport(const char* dll, const char* fn, void* detour, void** original) {
    HMODULE m = GetModuleHandleA(dll); if (!m) m = LoadLibraryA(dll);
    void* t = m ? (void*)GetProcAddress(m, fn) : nullptr;
    char name[128]; snprintf(name, sizeof name, "%s!%s", dll, fn);
    if (!t) { Log("Hook %s: not found", name); return false; }
    return Hook(t, detour, original, name);
}
void HooksEnable() { MH_EnableHook(MH_ALL_HOOKS); InterlockedExchange(&s_live, 1); }
