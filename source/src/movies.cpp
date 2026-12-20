// Start-up video. The game plays its logo video (movies/SO_Boot/SO_Boot.movie, 514 frames) before the title screen. Bink
// is handed the game's own file handle rather than a name, so the video is recognised as the first one opened in the
// first minute after start-up. The game lets you skip it with Esc ("Esc Skip" in the corner): with Skip Intro Videos on,
// the mod presses Esc for you, the same as doing it by hand. (Changing the video itself does not work: seeking crashes
// Bink, and a shortened video leaves the game waiting on a black screen.)
// The press waits for the video to be really playing (frames shown), not a fixed time after it opened: on a slower PC
// it can open well before its first frame, and an Esc that early is lost (the whole video played). If the video goes on
// playing anyway, Esc is pressed again; never in its last second and a half, and never once it has closed, so no stray
// Esc reaches the title screen (where it moves the choice to Exit to Desktop). After the video the title screen shows
// its legal and auto-save notice for 5 seconds; with the setting on it goes straight on to the main menu (menu.cpp,
// SOR_LEGAL_DELAY).
// Story cutscenes come later and are never touched.
#include "common.h"

typedef void* (WINAPI *BinkOpen_t)(const char*, unsigned);
typedef int (WINAPI *BinkDoFrame_t)(void*); typedef void (WINAPI *BinkClose_t)(void*);
static BinkOpen_t o_BinkOpen; static BinkDoFrame_t o_BinkDoFrame; static BinkClose_t o_BinkClose; static DWORD s_start;
static const char* kSkip[] = { "SO_Boot", "BSG_BSE_LOGO", "BSG_LOGO", "Insomniac_Logo", "Microsoft_Logo", "Legal" };
static void* volatile s_skipping = nullptr;      // the video being skipped, while it is open
static volatile LONG s_frames = 0;               // its frames shown so far
static unsigned s_total = 0; static DWORD s_openAt = 0; static int s_skipNo = 0;

static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi; if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return (uintptr_t)p + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static int WINAPI Hook_BinkDoFrame(void* h) { if (h && h == s_skipping) InterlockedIncrement(&s_frames); return o_BinkDoFrame(h); }
static void WINAPI Hook_BinkClose(void* h) {
    if (h && h == s_skipping) { s_skipping = nullptr;
        Log("Video %d closed %.1f s after it opened, %ld of %u frames shown", s_skipNo, (GetTickCount() - s_openAt) / 1000.0, s_frames, s_total); }
    o_BinkClose(h);
}
// First press as soon as the video plays (two frames shown), again
// while it keeps playing (a third of a second later). Without frames to count (BinkDoFrame or BinkClose not hooked, or
// not used) it is one press: 1.5 s after opening when frames cannot be counted at all, 6 s when they can but none came.
static DWORD WINAPI SkipThread(void* h) {
    extern void PressKey(int vk, int ms);
    bool counting = o_BinkDoFrame && o_BinkClose; LONG pressedAt = -1; int presses = 0;
    while (presses < 5) {
        Sleep(20);
        if (s_skipping != h) break;                           // closed
        DWORD t = GetTickCount() - s_openAt; LONG f = s_frames;
        if (t > 30000) break;
        if (pressedAt < 0) {
            bool go = counting ? (f >= 2 || (f == 0 && t >= 6000)) : t >= 1500;
            if (!go) continue;
        } else {
            if (!counting || f == 0) break;                   // nothing to tell whether it is still playing
            if (f - pressedAt < 10) continue;                 // give the press a third of a second
        }
        if (s_total && f >= (LONG)s_total - 45) break;        // about to end by itself
        PressKey(VK_ESCAPE, 150); pressedAt = f; presses++;
        Log("Intro video: Esc pressed %.1f s after it opened, at frame %ld", (GetTickCount() - s_openAt) / 1000.0, f);
    }
    if (!counting && s_skipping == h) s_skipping = nullptr;
    return 0;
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
    Log("Video %d: %s (%u frames, flags %08x)%s", opened, nm, frames, flags, skip ? ": skipping it" : "");
    if (skip) {
        s_frames = 0; s_total = frames; s_openAt = GetTickCount(); s_skipNo = opened; s_skipping = h;
        CloseHandle(CreateThread(nullptr, 0, SkipThread, h, 0, nullptr));
    }
    return h;
}
void InstallMovies() {
    s_start = GetTickCount();
    HookExport("bink2w64.dll", "BinkDoFrame", (void*)Hook_BinkDoFrame, (void**)&o_BinkDoFrame);
    HookExport("bink2w64.dll", "BinkClose", (void*)Hook_BinkClose, (void**)&o_BinkClose);
    HookExport("bink2w64.dll", "BinkOpen", (void*)Hook_BinkOpen, (void**)&o_BinkOpen);
}
