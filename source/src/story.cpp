// Story missions in a Free Roam game (up to 8 players).
//
// The story was made for the host and up to 3 friends tagging along (story co-op). In a Free Roam game:
// - With 4 players or fewer, a story mission starts as in story co-op. While it runs, the game takes no more than 4
//   players (link.cpp: joins are held at 4), and when it is over the game is open to 8 again.
// - With 5 to 8 players, the mission does not start: the host gets a picker with the other players' names, ticks up to
//   3 of them and starts, or cancels and everyone keeps roaming. The players not picked get the reason on their screen
//   and go back to the title screen (their own saves were never touched: a guest's saves go to GuestSaves); joins are
//   held at 4 at once, and the mission starts by itself once they have left (at most 15 seconds).
// A mission is the host's MissionState::StartMission (0x1244e00, players.cpp) with its name. Its state in the mission
// system (0x39e5bd0, the same object as the call's first argument; found by the name's CRC with 0x1240f90, state from
// 0x2c55d0) is 0 when it can start (StartMission does nothing otherwise), 1 while it runs and 2 once it is done.
// Collections (COLL_*) and the crafting system's Night Defense missions are not story missions and always start.
#include "common.h"

static uint8_t* B() { return (uint8_t*)g_exe; }
static const uint32_t kMissions = 0x39e5bd0, kMissionFind = 0x1240f90, kMissionState = 0x2c55d0, kCrc = 0x1e422f0;

int LinkPlayers(); int LinkRole(); void LinkStoryCap(int); bool LinkKick(uint32_t, const char*);
int LinkOthers(uint32_t*, char (*)[40], int); bool InWorld();

static SRWLOCK s_lock = SRWLOCK_INIT;
static volatile LONG s_pick = 0;                 // the picker is open on the host's screen
struct Cand { uint32_t v; char name[40]; bool on; };
static Cand s_cand[8]; static int s_nCand = 0, s_cur = 0; static char s_note[96];
struct Act { char name[64]; bool seen; ULONGLONG since; };
static Act s_active[8]; static int s_nActive = 0;              // story missions running (by name; seen running yet)
static ULONGLONG s_waitUntil = 0;                // after the picker: joins stay held until a mission starts (or 5 min)
static void* s_heldMs = nullptr; static bool s_heldFlag = false; static char s_held[64];    // the mission the picker holds
static ULONGLONG s_startAt = 0;                  // the host picked: start it once the others have left (or at this time + 15 s)
static volatile LONG s_queued = 0;               // ... and the start is queued for the game thread

bool StoryPickOpen() { return s_pick != 0; }
static int StateOf(const char* name) {          // -1: not in the mission system
    uint32_t crc = ((uint32_t (*)(const char*, uint32_t))(B() + kCrc))(name, 0xedb88320);
    int idx = -1; ((void* (*)(void*, int*, uint32_t))(B() + kMissionFind))(B() + kMissions, &idx, crc);
    if (idx < 0) return -1;
    int st = ((int (*)(void*, int))(B() + kMissionState))(B() + kMissions, idx);
#ifdef SOR_DEV
    static char last[64]; static int lastSt = -9; if (strcmp(last, name) || lastSt != st) { snprintf(last, sizeof last, "%s", name); lastSt = st; Log("dev: story mission %s: state %d", name, st); }
#endif
    return st;
}
int StoryMissionState(const char* name) { return name && *name ? StateOf(name) : -1; }     // tp.cpp (game thread)
static void Track(const char* name) {
    AcquireSRWLockExclusive(&s_lock);
    bool have = false; for (int i = 0; i < s_nActive; i++) if (!strcmp(s_active[i].name, name)) have = true;
    if (!have && s_nActive < 8) { Act& a = s_active[s_nActive++]; snprintf(a.name, 64, "%s", name); a.seen = false; a.since = GetTickCount64(); }
    s_waitUntil = 0;
    ReleaseSRWLockExclusive(&s_lock);
    LinkStoryCap(4);
}
static void OpenPicker() {
    uint32_t v[8]; char names[8][40]; int n = LinkOthers(v, names, 8);
    AcquireSRWLockExclusive(&s_lock);
    s_nCand = n; s_cur = 0; *s_note = 0;
    for (int i = 0; i < n; i++) { s_cand[i].v = v[i]; snprintf(s_cand[i].name, 40, "%s", names[i]); s_cand[i].on = i < 3; }   // the first 3 to join, ticked
    ReleaseSRWLockExclusive(&s_lock);
    InterlockedExchange(&s_pick, 1);
    Log("Story: a story mission with %d players: the host picks up to 3 to tag along", n + 1);
}
// Called by the mission guard on the host of a free roam game, for every mission its game starts there.
bool StoryMayStart(const char* name, void* ms, bool flag) {
    if (!name || !*name) return true;
    int st = StateOf(name);
    if (st != 0) return true;                    // done or running already: the game does not start it again (nothing to pick)
    if (s_startAt || s_queued) return false;     // the picked mission is about to start
    if (LinkPlayers() <= 4) {
        Log("Story: %s starts with %d player(s); joins held at 4 until it is over", name, LinkPlayers() < 1 ? 1 : LinkPlayers());
        Track(name); return true;
    }
    if (!s_pick) {
        AcquireSRWLockExclusive(&s_lock); s_heldMs = ms; s_heldFlag = flag; snprintf(s_held, sizeof s_held, "%s", name); ReleaseSRWLockExclusive(&s_lock);
        OpenPicker(); OverlayNotify("A story mission takes 4 players: pick the 3 who come along");
    }
    return false;
}
static void Close(bool start) {
    if (!start) { InterlockedExchange(&s_pick, 0); Log("Story: the host cancelled; everyone keeps roaming"); OverlayNotify("Story mission not started: everyone keeps roaming"); return; }
    AcquireSRWLockExclusive(&s_lock);
    int on = 0; for (int i = 0; i < s_nCand; i++) on += s_cand[i].on;
    if (on > 3) { snprintf(s_note, sizeof s_note, "Pick up to 3 players (%d are ticked).", on); ReleaseSRWLockExclusive(&s_lock); return; }
    Cand c[8]; int n = s_nCand; memcpy(c, s_cand, sizeof c);
    s_waitUntil = GetTickCount64() + 5 * 60 * 1000;
    ReleaseSRWLockExclusive(&s_lock);
    LinkStoryCap(4); s_startAt = GetTickCount64();
    for (int i = 0; i < n; i++) if (!c[i].on)
        LinkKick(c[i].v, "Back to the title screen: the host started a story mission for 4 players. Join again when it is over.");
    InterlockedExchange(&s_pick, 0);
    Log("Story: %d player(s) stay, %d go back to the title screen; %s starts when they have left", on, n - on, s_held);
    OverlayNotify(on < n ? "The mission starts in a moment, when the others have left" : "The mission starts now");
}
// Controller (pad.cpp's thread, while the picker is open): D-pad up and down, A ticks, START starts, B cancels.
void StoryPickPad(WORD pressed) {
    if (!s_pick) return;
    if (pressed & 0x10) { Close(true); return; }
    if (pressed & 0x2000) { Close(false); return; }
    AcquireSRWLockExclusive(&s_lock);
    if (s_nCand) {
        if (pressed & 1) s_cur = (s_cur + s_nCand - 1) % s_nCand;
        if (pressed & 2) s_cur = (s_cur + 1) % s_nCand;
        if (pressed & 0x1000) { s_cand[s_cur].on = !s_cand[s_cur].on; *s_note = 0; }
    }
    ReleaseSRWLockExclusive(&s_lock);
}
// Keyboard (the window thread): arrows, SPACE ticks, ENTER starts, ESC cancels.
void StoryPickKey(UINT vk) {
    if (!s_pick) return;
    if (vk == VK_RETURN) { Close(true); return; }
    if (vk == VK_ESCAPE) { Close(false); return; }
    WORD b = vk == VK_UP ? 1 : vk == VK_DOWN ? 2 : vk == VK_SPACE ? 0x1000 : 0;
    if (b) StoryPickPad(b);
}
// What the picker shows (overlay.cpp).
int StoryPickRows(char (*names)[40], bool* on, int* cur, char* note) {
    AcquireSRWLockShared(&s_lock); int n = s_nCand;
    for (int i = 0; i < n; i++) { memcpy(names[i], s_cand[i].name, 40); on[i] = s_cand[i].on; }
    *cur = s_cur; snprintf(note, 96, "%s", s_note);
    ReleaseSRWLockShared(&s_lock); return n;
}
// Every 2 seconds: drop the story missions that are over (done, or given up: state no longer 1; a mission not yet
// seen running gets 10 seconds); open the game to 8 again when none runs.
static void CheckJob(void*) {
    AcquireSRWLockExclusive(&s_lock); ULONGLONG now = GetTickCount64();
    for (int i = 0; i < s_nActive; ) {
        Act& a = s_active[i]; int st = InWorld() ? StateOf(a.name) : -1;
        if (st == 1) { a.seen = true; i++; continue; }
        if (!a.seen && st == 0 && now - a.since < 10000) { i++; continue; }
        Log("Story: %s is over (%s)", a.name, st == 2 ? "done" : !a.seen ? "it never started" : "left");
        memmove(&s_active[i], &s_active[i + 1], sizeof(Act) * (s_nActive - i - 1)); s_nActive--;
    }
    bool waiting = s_waitUntil && GetTickCount64() < s_waitUntil; int left = s_nActive;
    if (!waiting) s_waitUntil = 0;
    ReleaseSRWLockExclusive(&s_lock);
    extern int LinkStoryCapNow();
    if (!left && !waiting && LinkStoryCapNow()) { LinkStoryCap(0); if (LinkRole() == 1) OverlayNotify("Story mission over: the game is open to 8 players again"); }
}
// The host picked: the mission the picker held starts once the game (and the link) have 4 players or fewer.
// The mission is found again in the mission state's list (a name the game keeps), and started past the picker.
static void StartHeldJob(void*) {
    char name[64]; void* ms; bool flag;
    AcquireSRWLockShared(&s_lock); snprintf(name, sizeof name, "%s", s_held); ms = s_heldMs; flag = s_heldFlag; ReleaseSRWLockShared(&s_lock);
    struct Done { ~Done() { InterlockedExchange(&s_queued, 0); } } done;
    uint8_t* st = *(uint8_t**)(B() + 0x41fb948); uint8_t* arr = st ? *(uint8_t**)(st + 0x20) : nullptr; int cnt = st ? *(int*)(st + 0x28) : 0;
    const char* keep = nullptr;
    for (int i = 0; i < cnt && !keep; i++) { uint8_t* obj = *(uint8_t**)(arr + i * 0x30); const char* nm = obj ? *(const char**)(obj + 0x18) : nullptr; if (nm && !strcmp(nm, name)) keep = nm; }
    if (!keep || !ms) { Log("Story: %s was not found again: the host starts it again", name); OverlayNotify("Step into the mission again to start it"); return; }
    Log("Story: %s starts with %d player(s)", name, LinkPlayers()); Track(name);
    extern void MissionStartNow(void*, const char*, bool); MissionStartNow(ms, keep, flag);
}
static DWORD WINAPI StoryThread(void*) {
    for (int tick = 0;; tick++) {
        Sleep(500);
        if (LinkRole() != 1) {                   // not hosting (left the game): nothing held, nothing tracked
            if (s_pick) InterlockedExchange(&s_pick, 0); s_startAt = 0;
            if (s_nActive || s_waitUntil) { AcquireSRWLockExclusive(&s_lock); s_nActive = 0; s_waitUntil = 0; ReleaseSRWLockExclusive(&s_lock); }
        }
        if (s_startAt) { int members = OnlineGetInfo().members;
            if ((LinkPlayers() <= 4 && members <= 4) || GetTickCount64() - s_startAt > 15000) {
                s_startAt = 0; InterlockedExchange(&s_queued, 1);
                if (!RunOnGameThread(StartHeldJob, nullptr)) { InterlockedExchange(&s_queued, 0); Log("Story: the host is not in the world: the mission did not start"); } } }
        if (tick % 4 == 0 && (s_nActive || s_waitUntil)) RunOnGameThread(CheckJob, nullptr);
    }
}
void InstallStory() { CloseHandle(CreateThread(nullptr, 0, StoryThread, nullptr, 0, nullptr)); }
