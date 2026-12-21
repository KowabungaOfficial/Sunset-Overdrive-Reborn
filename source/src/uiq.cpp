// Sharper menu text (2.16). Scaleform draws text that has an outline, a glow or a shadow (the title and pause menus'
// white text with its dark edge, the orange glow on the Options headings) from glyph pictures it keeps in a texture,
// each at most MaxSlotHeight pixels tall; bigger text is drawn from a smaller picture blown up, so at 1440p and 4K
// its edges came out soft and stepped. The game gives Scaleform the glyph cache's sizes from its UI settings
// (0x1948098: texture width, height, the slot height and the number of textures copied into GlyphCacheParams, whose
// defaults are 1024 x 1024, 48 and 1, just before they are handed over at 0x19480c8); the mod raises them there, so
// menu text up to 4K is drawn from pictures of its own size: a 4096 x 4096 texture and slots up to 192 pixels. (Patched
// once the game's code is decrypted, when the Direct3D device is made: fixes.cpp, before Scaleform starts.)
#include "common.h"

static uint8_t* Base() { return (uint8_t*)g_exe; }
static const uint32_t kSite = 0x1948098, kBack = 0x19480af;
static const uint32_t kTexSize = 4096, kSlot = 192;
static volatile uint32_t s_asked[4];       // what the game asked for: width, height, slot height, textures
static bool s_on = false;

static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
static uint8_t* AllocNear(uint8_t* target, size_t n) {
    SYSTEM_INFO si; GetSystemInfo(&si); uintptr_t g = si.dwAllocationGranularity;
    for (uintptr_t a = ((uintptr_t)target & ~(g - 1)) - g; a > (uintptr_t)target - 0x7ff00000ull; a -= g) {
        MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery((void*)a, &mi, sizeof mi)) continue;
        if (mi.State != MEM_FREE) continue;
        if (void* p = VirtualAlloc((void*)a, n, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE)) return (uint8_t*)p;
    }
    return nullptr;
}

void InstallUiQuality() {
    static bool tried = false; if (tried) return; tried = true;
    if (!cfg.sharperText) { Log("Menu text: drawn as the game draws it ([Advanced] SharperMenuText=0)"); return; }
    uint8_t* site = Base() + kSite;
    if (!Matches(kSite, "8b460c89018b46108941048b461489410c8b4618894108")) { Log("Menu text: this Sunset.exe is different (the menus' text stays as the game draws it)"); return; }
    uint8_t* stub = AllocNear(Base(), 256); if (!stub) return;
    uint8_t* p = stub;
    // for each of (config offset, GlyphCacheParams offset, at least): eax = config value; note it; raise it; store it
    struct F { uint8_t from, to; uint32_t least; } f[4] = { { 0x0c, 0x00, kTexSize }, { 0x10, 0x04, kTexSize }, { 0x14, 0x0c, kSlot }, { 0x18, 0x08, 0 } };
    for (int i = 0; i < 4; i++) {
        *p++ = 0x8B; *p++ = 0x46; *p++ = f[i].from;                                  // mov eax, [rsi+from]
        *p++ = 0xA3; *(uint64_t*)p = (uint64_t)&s_asked[i]; p += 8;                   // mov [s_asked+i], eax
        if (f[i].least) {
            *p++ = 0x3D; *(uint32_t*)p = f[i].least; p += 4;                           // cmp eax, least
            *p++ = 0x73; *p++ = 0x05;                                                  // jae +5
            *p++ = 0xB8; *(uint32_t*)p = f[i].least; p += 4;                           // mov eax, least
        }
        if (f[i].to) { *p++ = 0x89; *p++ = 0x41; *p++ = f[i].to; } else { *p++ = 0x89; *p++ = 0x01; }   // mov [rcx+to], eax
    }
    *p++ = 0xFF; *p++ = 0x25; *(uint32_t*)p = 0; p += 4; *(uint64_t*)p = (uint64_t)(Base() + kBack); p += 8;   // jmp back
    DWORD old; if (!VirtualProtect(site, 23, PAGE_EXECUTE_READWRITE, &old)) return;
    site[0] = 0xE9; *(int32_t*)(site + 1) = (int32_t)(stub - (site + 5)); memset(site + 5, 0x90, 18);
    VirtualProtect(site, 23, old, &old); FlushInstructionCache(GetCurrentProcess(), site, 23);
    s_on = true;
}
// The log, once the menus are up (main.cpp's first frames): what the game asked for and what Scaleform got.
void UiQualityReport() {
    static bool told = false; if (told || !s_on || !s_asked[0]) return; told = true;
    Log("Menu text: glyph cache %u x %u, slots up to %u pixels (the game asked for %u x %u, %u; %u texture(s))",
        s_asked[0] > kTexSize ? s_asked[0] : kTexSize, s_asked[1] > kTexSize ? s_asked[1] : kTexSize, s_asked[2] > kSlot ? s_asked[2] : kSlot,
        s_asked[0], s_asked[1], s_asked[2], s_asked[3]);
}
