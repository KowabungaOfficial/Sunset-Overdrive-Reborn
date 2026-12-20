// Start-up video. The game plays its logo video (movies/SO_Boot/SO_Boot.movie, 514 frames) before the title screen. It is
// played by the boot step's two video slots (0x39da1e0 and 0x39da230, state at +0x20, file at +0x30): the step's start
// (0x2bd4e0, a virtual method) queues SO_Boot in the first (state 1: opened on a later frame) and marks the second
// waiting (state 9: the BSG logo once the first is done). Every frame (0x2bb6b0) the slots are updated (0x2bdae0) and,
// while they are busy, a press of any controller's button 15 or the keyboard's Esc calls the game's own skip (0x2bd720:
// both slots stopped, their sound and video let go, both states 0); once both are idle the step goes on to the title
// screen. The video is also the loading screen: in its last phase the step's update (0x2bd570) waits for the game to be
// ready and queues SO_Boot again each time the first slot is idle (so an early Esc only started it over). With Skip
// Intro Videos on, the mod calls the game's skip right after the start and after each update while the step runs: no
// video is opened at all, and the main menu comes as soon as the game is ready.
// (Changing the video itself does not work: seeking crashes Bink, and a shortened video leaves the game waiting on a
// black screen.)
// Where that code is not the one expected, the mod presses Esc for you instead, the same as doing it by hand. Bink is
// handed the game's own file handle rather than a name, so the video is recognised as the first one opened in the
// first minute after start-up. The press waits for the video to be really playing (frames shown), not a fixed time after it opened: on a slower PC
// it can open well before its first frame, and an Esc that early is lost (the whole video played). If the video goes on
// playing anyway, Esc is pressed again; never in its last second and a half, and never once it has closed, so no stray
// Esc reaches the title screen (where it moves the choice to Exit to Desktop). After the video the title screen shows
// its legal and auto-save notice for 5 seconds; with the setting on it goes straight on to the main menu (menu.cpp,
// SOR_LEGAL_DELAY).
// Story cutscenes come later and are never touched.
#include "common.h"
#include "MinHook.h"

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
static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool CodeIs(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; if (!Readable(p, strlen(hex) / 2)) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
static const uint32_t kBootStart = 0x2bd4e0, kBootUpdate = 0x2bd570, kBootSkip = 0x2bd720, kSlotA = 0x39da200, kSlotB = 0x39da250;
typedef void (*BootStep_t)(void*); static BootStep_t o_BootStart, o_BootUpdate;
static void BootSkip(const char* when) {
    volatile int* a = (volatile int*)(Base() + kSlotA); volatile int* b = (volatile int*)(Base() + kSlotB);
    if (!cfg.skipIntro || (*a == 0 && *b == 0)) return;
    ((void (*)())(Base() + kBootSkip))();
    static int n = 0; if (n++ < 3) Log("Intro video: not played (queued %s, skipped with the game's own skip before it opened)", when);
}
static void Hook_BootStart(void* self) { o_BootStart(self); BootSkip("at start-up"); }
static void Hook_BootUpdate(void* self) { o_BootUpdate(self); BootSkip("again while the game loads"); }
// At start-up, once the game's code is decrypted (fixes.cpp).
void InstallBootSkip() {
    static bool done = false; if (done) return; done = true;
    if (CodeIs(kBootStart, "40534883ec20488bd9e842b768018b05") && CodeIs(kBootUpdate, "40534883ec30488bd9e872060000e85d") &&
        CodeIs(kBootSkip, "48895c2408574883ec20833dcfca7103") &&
        MH_CreateHook(Base() + kBootStart, (void*)Hook_BootStart, (void**)&o_BootStart) == MH_OK &&
        MH_CreateHook(Base() + kBootUpdate, (void*)Hook_BootUpdate, (void**)&o_BootUpdate) == MH_OK &&
        MH_EnableHook(Base() + kBootStart) == MH_OK && MH_EnableHook(Base() + kBootUpdate) == MH_OK)
        Log("Intro video: the start-up video can be skipped before it starts");
    else Log("Intro video: start-up code not as expected; Esc is pressed for you instead");
}
void InstallMovies() {
    s_start = GetTickCount();
    HookExport("bink2w64.dll", "BinkDoFrame", (void*)Hook_BinkDoFrame, (void**)&o_BinkDoFrame);
    HookExport("bink2w64.dll", "BinkClose", (void*)Hook_BinkClose, (void**)&o_BinkClose);
    HookExport("bink2w64.dll", "BinkOpen", (void*)Hook_BinkOpen, (void**)&o_BinkOpen);
}
