// Start-up video. The game plays its logo video (movies/SO_Boot/SO_Boot.movie, 514 frames) before the title screen. Bink
// is handed the game's own file handle rather than a name, so the video is recognised as the first one opened in the
// first minute after start-up. The game lets you skip it with Esc ("Esc Skip" in the corner): with Skip Intro Videos on,
// the mod presses Esc for you a moment after it starts, the same as doing it by hand. (Changing the video itself does
// not work: seeking crashes Bink, and a shortened video leaves the game waiting on a black screen.)
// Story cutscenes come later and are never touched.
#include "common.h"

typedef void* (WINAPI *BinkOpen_t)(const char*, unsigned);
static BinkOpen_t o_BinkOpen; static DWORD s_start;
static const char* kSkip[] = { "SO_Boot", "BSG_BSE_LOGO", "BSG_LOGO", "Insomniac_Logo", "Microsoft_Logo", "Legal" };

static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi; if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return (uintptr_t)p + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static void* WINAPI Hook_BinkOpen(const char* name, unsigned flags) {
    void* h = o_BinkOpen(name, flags);
    char nm[200] = "(not a file name)";
    bool str = !(flags & (0x04000000 /* from memory */ | 0x00800000 /* file handle */)) && Readable(name, 4);
    if (str) { size_t i = 0; for (; i < sizeof nm - 1 && Readable(name + i, 1) && name[i]; i++) nm[i] = (name[i] >= 32 && name[i] < 127) ? name[i] : '?'; nm[i] = 0; }
    unsigned frames = h && Readable(h, 16) ? ((unsigned*)h)[2] : 0;
    bool skip = false; static int opened = 0;
    if (cfg.skipIntro && h && str) for (const char* k : kSkip) if (IFind(nm, k)) skip = true;
    if (cfg.skipIntro && h && !str && opened == 0 && GetTickCount() - s_start < 60000 && frames > 1 && frames < 3000) skip = true;
    opened++;
    Log("Video %d: %s (%u frames, flags %08x)%s", opened, nm, frames, flags, skip ? ": skipped" : "");
    if (skip) CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD {
        Sleep(1500); extern void PressKey(int vk, int ms); PressKey(VK_ESCAPE, 150); Log("Intro video skipped (Esc)"); return 0; }, nullptr, 0, nullptr));
    return h;
}
void InstallMovies() {
    s_start = GetTickCount();
    HookExport("bink2w64.dll", "BinkOpen", (void*)Hook_BinkOpen, (void**)&o_BinkOpen);
}
