// Developer builds only (SOR_DEV): a remote test hook. The mod reads commands from SunsetOverdriveReborn_cmd.txt in the
// game folder (copy 2 and up: SunsetOverdriveReborn_cmd_<n>.txt), runs them, deletes the file and logs each step.
//   wait <ms> | pad <A+B+X+Y+START+BACK+LB+RB+LS+RS+UP+DOWN+LEFT+RIGHT> [ms] | stick <L|R> <x> <y> <ms> | trig <L|R> <0-255> <ms>
//   key <F10|ENTER|ESC|SPACE|TAB|UP|DOWN|LEFT|RIGHT|W|A|S|D|E|Q|R|F|1-9|vk number> [ms] | shot <name> | shotui <name>
//   set <IniKey> <value> | menu | page <n> | info | launch <arguments> | restart | kill
#include "common.h"
#include <vector>
#include "MinHook.h"
#include <psapi.h>
volatile LONG g_devDumpMovies = 0;
#include <tlhelp32.h>
#ifdef SOR_DEV
void DevPad(int buttons, int lx, int ly, int rx, int ry, int lt, int rt);
void DevPadConnect(); int PadCalls(int i);
void DevKeyState(int vk, bool down);
void RequestScreenshotTo(const char* path, bool ui);
bool SetSettingByName(const char* key, const char* val);
void OverlaySetPage(int p);
// missiontest: the mission state ([0x41fb948]) lists its missions at +0x20 (0x30 bytes each, the name at [entry]+0x18).
static char s_mtWhat[64];
static bool HasPart(const char* s, const char* part) { size_t n = strlen(part); for (; *s; s++) if (!_strnicmp(s, part, n)) return true; return false; }
static void MissionTestJob(void*) {
    uint8_t* ms = *(uint8_t**)((uint8_t*)g_exe + 0x41fb948); uint8_t* arr = ms ? *(uint8_t**)(ms + 0x20) : nullptr; int cnt = ms ? *(int*)(ms + 0x28) : 0;
    if (!_strnicmp(s_mtWhat, "reset ", 6)) {    // reset <name>: the mission back to "can start" (what abandoning it does), to test the end of a story mission
        const char* nm = s_mtWhat + 6; uint32_t crc = ((uint32_t (*)(const char*, uint32_t))((uint8_t*)g_exe + 0x1e422f0))(nm, 0xedb88320); int idx = -1;
        ((void* (*)(void*, int*, uint32_t))((uint8_t*)g_exe + 0x1240f90))((uint8_t*)g_exe + 0x39e5bd0, &idx, crc);
        int* states = *(int**)((uint8_t*)g_exe + 0x39e5bd0 + 0x58);
        if (idx < 0 || !states) { Log("dev: no mission %s", nm); return; }
        Log("dev: %s (index %d) state %d -> 0", nm, idx, states[idx]); states[idx] = 0; return; }
    bool list = !*s_mtWhat || !_stricmp(s_mtWhat, "list"); char line[600]; int len = 0; const char* pick = nullptr;
    Log("dev: mission state %p, %d missions", (void*)ms, cnt);
    for (int i = 0; i < cnt; i++) { uint8_t* obj = *(uint8_t**)(arr + i * 0x30); const char* nm = obj ? *(const char**)(obj + 0x18) : nullptr; if (!nm) continue;
        if (list) { int st = -1; uint32_t crc = ((uint32_t (*)(const char*, uint32_t))((uint8_t*)g_exe + 0x1e422f0))(nm, 0xedb88320); int idx = -1;
            ((void* (*)(void*, int*, uint32_t))((uint8_t*)g_exe + 0x1240f90))((uint8_t*)g_exe + 0x39e5bd0, &idx, crc);
            if (idx >= 0) st = ((int (*)(void*, int))((uint8_t*)g_exe + 0x2c55d0))((uint8_t*)g_exe + 0x39e5bd0, idx);
            len += snprintf(line + len, sizeof line - len, "%s=%d/%08x ", nm, st, crc); if (len > 480) { Log("dev:   %s", line); len = 0; } }
        else if (!pick && HasPart(nm, s_mtWhat)) pick = nm; }
    if (list) { if (len) Log("dev:   %s", line); return; }
    if (!pick) { Log("dev: no mission named like %s", s_mtWhat); return; }
    Log("dev: starting %s as the host's game would", pick);
    ((void (*)(void*, const void*, bool))((uint8_t*)g_exe + 0x1244e00))(ms, pick, false);
}
void DevMissionTest(const char* what) { snprintf(s_mtWhat, sizeof s_mtWhat, "%s", what); if (!RunOnGameThread(MissionTestJob, nullptr)) Log("dev: not in the world"); }
static int Buttons(const char* s) {
    static const struct { const char* n; int b; } k[] = { {"UP",1},{"DOWN",2},{"LEFT",4},{"RIGHT",8},{"START",0x10},{"BACK",0x20},{"LS",0x40},{"RS",0x80},
        {"LB",0x100},{"RB",0x200},{"A",0x1000},{"B",0x2000},{"X",0x4000},{"Y",0x8000} };
    int b = 0; char t[128]; strncpy(t, s, sizeof t - 1); t[sizeof t - 1] = 0;
    for (char* p = strtok(t, "+"); p; p = strtok(nullptr, "+")) for (auto& e : k) if (IEquals(p, e.n)) b |= e.b;
    return b;
}
static int Vk(const char* s) {
    static const struct { const char* n; int v; } k[] = { {"F1",VK_F1},{"F10",VK_F10},{"F11",VK_F11},{"F12",VK_F12},{"ENTER",VK_RETURN},{"ESC",VK_ESCAPE},{"SPACE",VK_SPACE},
        {"TAB",VK_TAB},{"UP",VK_UP},{"DOWN",VK_DOWN},{"LEFT",VK_LEFT},{"RIGHT",VK_RIGHT},{"SHIFT",VK_SHIFT},{"CTRL",VK_CONTROL},{"ALT",VK_MENU} };
    for (auto& e : k) if (IEquals(s, e.n)) return e.v;
    if (strlen(s) == 1) { char c = s[0]; if (c >= 'a' && c <= 'z') c -= 32; return c; }
    return atoi(s);
}
void PressKey(int vk, int ms);
HWND GameWindow();
// Keys only count while the game window is active: bring it to the front first (a test copy started later takes the focus).
static void Front() {
    HWND w = GameWindow(), fg = GetForegroundWindow(); if (!w || fg == w) return;
    DWORD ft = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, me = GetCurrentThreadId();
    if (ft && ft != me) AttachThreadInput(me, ft, TRUE);
    ShowWindow(w, SW_RESTORE); SetForegroundWindow(w); BringWindowToTop(w);
    if (ft && ft != me) AttachThreadInput(me, ft, FALSE);
    Sleep(400); Log("dev: game window %s", GetForegroundWindow() == w ? "brought to the front" : "could not be brought to the front");
    PostMessageA(w, WM_MOUSEMOVE, 0, MAKELPARAM(1, 1)); Sleep(100);   // the menus follow the pointer: point at nothing
}
static void Key(int vk, int ms) { Front(); PressKey(vk, ms > 0 ? ms : 120); }
// Where every thread of the game is right now (to find what a hang waits on). Threads are suspended only while their
// registers and return addresses are read; everything that can take a lock (naming modules, the log) happens after.
// Data breakpoints: which code reads or writes an address, for a while. The debug registers of every thread of the game
// are set; a vectored handler counts the instruction addresses (each hit stops just after the instruction).
struct HitStat { uintptr_t rip, caller, caller2; LONG n; };
static HitStat s_hits[512]; static volatile LONG s_hitN = 0, s_hitTotal = 0;
static volatile DWORD s_hwbpUntil = 0;      // a hit can arrive just after the registers were cleared: still ours
static LONG CALLBACK HwbpHandler(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    if (!(e->ContextRecord->Dr6 & 0xF)) {
        if ((LONG)(s_hwbpUntil - GetTickCount()) > 0) { e->ContextRecord->Dr6 = 0; return EXCEPTION_CONTINUE_EXECUTION; }
        return EXCEPTION_CONTINUE_SEARCH;
    }
    uintptr_t rip = (uintptr_t)e->ExceptionRecord->ExceptionAddress; InterlockedIncrement(&s_hitTotal);
    LONG n = s_hitN; int i = 0;
    for (; i < n && i < 512; i++) if (s_hits[i].rip == rip) { InterlockedIncrement(&s_hits[i].n); break; }
    if (i >= n) { LONG k = InterlockedIncrement(&s_hitN) - 1; if (k < 512) { s_hits[k].rip = rip; s_hits[k].n = 1;
        // who called it (two levels), for writes found in small helpers
        CONTEXT c = *e->ContextRecord; uintptr_t up[2] = {};
        for (int l = 0; l < 2; l++) { DWORD64 ib = 0; PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &ib, nullptr); if (!f) break;
            void* hd = nullptr; DWORD64 ef = 0; RtlVirtualUnwind(UNW_FLAG_NHANDLER, ib, c.Rip, f, &c, &hd, &ef, nullptr); up[l] = c.Rip; }
        s_hits[k].caller = up[0]; s_hits[k].caller2 = up[1]; } }
    e->ContextRecord->Dr6 = 0; return EXCEPTION_CONTINUE_EXECUTION;
}
static void SetDebugRegs(const uintptr_t* addr, int n, int rw, int len) {
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te = { sizeof te }; int done = 0;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, te.th32ThreadID); if (!t) continue;
        if (SuspendThread(t) != (DWORD)-1) {
            CONTEXT c = {}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            if (GetThreadContext(t, &c)) {
                DWORD64 dr7 = 0; DWORD64* drs[4] = { &c.Dr0, &c.Dr1, &c.Dr2, &c.Dr3 };
                for (int i = 0; i < 4; i++) { *drs[i] = i < n ? addr[i] : 0; if (i < n) dr7 |= (1ull << (i * 2)) | ((DWORD64)(rw & 3) << (16 + i * 4)) | ((DWORD64)(len & 3) << (18 + i * 4)); }
                c.Dr7 = dr7; c.Dr6 = 0; if (SetThreadContext(t, &c)) done++;
            }
            ResumeThread(t);
        }
        CloseHandle(t);
    }
    CloseHandle(snap); Log("dev: debug registers %s on %d threads", n ? "set" : "cleared", done);
}
// hwbp <address|campos|view+off> <ms> [w]: count the code that touches a 4-byte value (reads and writes, or writes only)
static void Hwbp(const char* what, const char* ms, const char* mode) {
    extern void* volatile g_mainView; extern float g_mainNear, g_mainFar;
    uintptr_t a = 0;
    if (!_stricmp(what, "campos")) a = g_mainView ? (uintptr_t)g_mainView + 0x30 : 0;
    else if (!_strnicmp(what, "view+", 5)) a = g_mainView ? (uintptr_t)g_mainView + strtoull(what + 5, nullptr, 16) : 0;
    else if (!_strnicmp(what, "sview+", 6)) { extern void* volatile g_sceneView; a = g_sceneView ? (uintptr_t)g_sceneView + strtoull(what + 6, nullptr, 16) : 0; }
    else if (!_strnicmp(what, "xform+", 6)) { extern void* volatile g_mainXform; a = g_mainXform ? (uintptr_t)g_mainXform + strtoull(what + 6, nullptr, 16) : 0; }
    else { a = strtoull(what, nullptr, 16); if (a < 0x10000000) a += (uintptr_t)g_exe; }
    Log("dev: main view %p (near %.3f far %.1f), watching %p", g_mainView, g_mainNear, g_mainFar, (void*)a);
    if (!a) return;
    static PVOID veh = nullptr; if (!veh) veh = AddVectoredExceptionHandler(1, HwbpHandler);
    if (mode && strchr(mode, 'A')) {             // "WA"/"RA": watch in the background; other commands run meanwhile
        struct J { uintptr_t a; int ms; char mode[8]; }; J* j = new J{ a, ms ? atoi(ms) : 2000, {} }; strncpy(j->mode, mode, 7);
        for (char* c = j->mode; *c; c++) if (*c == 'A') *c = 0;
        CloseHandle(CreateThread(nullptr, 0, [](void* p) -> DWORD { J* j = (J*)p; char a[24], m[8]; snprintf(a, sizeof a, "%llx", (unsigned long long)j->a); snprintf(m, sizeof m, "%d", j->ms);
            Hwbp(a, m, *j->mode ? j->mode : nullptr); delete j; return 0; }, j, 0, nullptr));
        return;
    }
    s_hitN = 0; s_hitTotal = 0;
    s_hwbpUntil = GetTickCount() + 600000;
    SetDebugRegs(&a, 1, mode && toupper(*mode) == 'W' ? 1 : 3, 3);
    Sleep(ms ? atoi(ms) : 2000);
    SetDebugRegs(nullptr, 0, 0, 0);
    s_hwbpUntil = GetTickCount() + 3000;
    LONG n = s_hitN < 512 ? s_hitN : 512; Log("dev: %ld hits at %ld places", s_hitTotal, n);
    for (int k = 0; k < n; k++) {
        int best = -1; for (int i = 0; i < n; i++) if (s_hits[i].n > 0 && (best < 0 || s_hits[i].n > s_hits[best].n)) best = i;
        if (best < 0) break;
        uintptr_t r = s_hits[best].rip; DWORD64 ib = 0; PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(r, &ib, nullptr);
        uintptr_t base = (uintptr_t)g_exe;
        if (r >= base && r < base + 0x6000000) Log("dev:   +0x%llx  %ld  (function +0x%llx, called from +0x%llx, +0x%llx)", (unsigned long long)(r - base), s_hits[best].n, f ? (unsigned long long)(ib + f->BeginAddress - base) : 0ull,
            (unsigned long long)(s_hits[best].caller - base), (unsigned long long)(s_hits[best].caller2 - base));
        else Log("dev:   %p  %ld", (void*)r, s_hits[best].n);
        s_hits[best].n = -s_hits[best].n;
        if (k >= 60) break;
    }
}
static void DumpStacks() {
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te = { sizeof te };
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID); if (!t) continue;
        DWORD64 pcs[16]; int n = 0;
        if (SuspendThread(t) != (DWORD)-1) {
            CONTEXT c = {}; c.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(t, &c)) for (; n < 16 && c.Rip; n++) {
                pcs[n] = c.Rip; DWORD64 base = 0; PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
                if (!f) { if (IsBadReadPtr((void*)c.Rsp, 8)) { n++; break; } c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; continue; }
                void* hd; DWORD64 ef; RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &hd, &ef, nullptr);
            }
            ResumeThread(t);
        }
        CloseHandle(t);
        char line[2048]; int k = snprintf(line, sizeof line, "dev: thread %lu:", te.th32ThreadID);
        for (int i = 0; i < n && k < (int)sizeof line - 80; i++) { char d[160]; DescribeAddress((void*)pcs[i], d, sizeof d); k += snprintf(line + k, sizeof line - k, " %s", d); }
        Log("%s", line);
    }
    CloseHandle(snap);
}
static void Run(char* line) {
    {   // "ifhost <command>" / "ifguest <command>": the command only on the copy that hosts / is a guest now
        const char* p = line; while (*p == ' ' || *p == '\t') p++; extern int LinkRole();
        bool h = !_strnicmp(p, "ifhost ", 7), g = !_strnicmp(p, "ifguest ", 8), o = !_strnicmp(p, "ifnone ", 7);
        if (h || g || o) { int r = LinkRole(); if (o ? r == 0 : h ? r == 1 : r >= 2) { char rest[512]; snprintf(rest, sizeof rest, "%s", p + (g ? 8 : 7)); Run(rest); }
                      else Log("dev: %s (not %s now)", p, o ? "in no online game" : h ? "the host" : "a guest"); return; }
        // "ifup <mission> <command>" / "ifnotup <mission> <command>": only while the mission is (is not) up (state 1)
        bool up = !_strnicmp(p, "ifup ", 5), notup = !_strnicmp(p, "ifnotup ", 8);
        if (up || notup) { const char* m = p + (up ? 5 : 8); const char* sp = strchr(m, ' '); if (!sp) return;
            char name[64]; snprintf(name, sizeof name, "%.*s", (int)(sp - m), m); extern int DevMissionState(const char*); int st = DevMissionState(name);
            if ((st == 1) == up) { char rest[512]; snprintf(rest, sizeof rest, "%s", sp + 1); Run(rest); } else Log("dev: %s (%s is in state %d)", p, name, st); return; }
    }
    char* cmd = strtok(line, " \t\r\n"); if (!cmd || *cmd == '#') return;
    char* a1 = strtok(nullptr, " \t\r\n"); char* a2 = strtok(nullptr, " \t\r\n"); char* a3 = strtok(nullptr, " \t\r\n"); char* a4 = strtok(nullptr, "\r\n");
    Log("dev: %s %s %s %s %s", cmd, a1 ? a1 : "", a2 ? a2 : "", a3 ? a3 : "", a4 ? a4 : "");
    if (IEquals(cmd, "wait")) Sleep(a1 ? atoi(a1) : 1000);
    else if (IEquals(cmd, "vpad")) { DevPadConnect(); Sleep(1500); }
    else if (IEquals(cmd, "pad")) { DevPadConnect(); DevPad(Buttons(a1 ? a1 : ""), 0, 0, 0, 0, 0, 0); Sleep(a2 ? atoi(a2) : 150); DevPad(0, 0, 0, 0, 0, 0, 0); Sleep(100); }
    else if (IEquals(cmd, "stick") && a1 && a2 && a3) { DevPadConnect(); int x = (int)(atof(a2) * 32767), y = (int)(atof(a3) * 32767); bool L = toupper(*a1) == 'L';
        DevPad(0, L ? x : 0, L ? y : 0, L ? 0 : x, L ? 0 : y, 0, 0); Sleep(a4 ? atoi(a4) : 500); DevPad(0, 0, 0, 0, 0, 0, 0); Sleep(100); }
    else if (IEquals(cmd, "trig") && a1 && a2) { int v = atoi(a2); bool L = toupper(*a1) == 'L'; DevPad(0, 0, 0, 0, 0, L ? v : 0, L ? 0 : v); Sleep(a3 ? atoi(a3) : 300); DevPad(0, 0, 0, 0, 0, 0, 0); Sleep(100); }
    else if (IEquals(cmd, "key") && a1) Key(Vk(a1), a2 ? atoi(a2) : 120);
    else if ((IEquals(cmd, "shot") || IEquals(cmd, "shotui")) && a1) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_%s.jpg", ModDir(), a1); RequestScreenshotTo(p, IEquals(cmd, "shotui")); Sleep(1500); }
    else if (IEquals(cmd, "crop")) { extern void DevShotCrop(int, int, int, int); DevShotCrop(a1 ? atoi(a1) : 0, a2 ? atoi(a2) : 0, a3 ? atoi(a3) : 0, a4 ? atoi(a4) : 0); }
    else if (IEquals(cmd, "pngseq") && a1) {      // n frames one after another (full size, or the crop): dev_<name>_<i>.png
        extern LONG ScreenshotsTaken(); int n = a2 ? atoi(a2) : 4; if (n < 1) n = 1; if (n > 16) n = 16;
        for (int i = 0; i < n; i++) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_%s_%d.png", ModDir(), a1, i); LONG was = ScreenshotsTaken(); RequestScreenshotTo(p, false);
            for (int t = 0; t < 2000 && ScreenshotsTaken() == was; t++) Sleep(1); }
        Sleep(1500); }
    else if ((IEquals(cmd, "png") || IEquals(cmd, "pngui")) && a1) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_%s.png", ModDir(), a1); RequestScreenshotTo(p, IEquals(cmd, "pngui")); Sleep(2500); }   // full size
    else if (IEquals(cmd, "fakename") && a1) { extern int g_fakeNameFrom; g_fakeNameFrom = atoi(a1); }   // test players named "Player <n>", "Player <n+1>"... (0: "Tester <n>")
    else if (IEquals(cmd, "set") && a1 && a2) { if (SetSettingByName(a1, a2)) { extern volatile LONG g_hudGen; InterlockedIncrement(&g_hudGen); D3DSettingsChanged(); UpdateGameHooks(); DisplayApply(); ApplyResolution(); } else Log("dev: no setting %s", a1); }
    else if (IEquals(cmd, "wheel") && a1) { HWND w = GameWindow(); RECT r; GetWindowRect(w, &r); Front();
        int px = (r.left + r.right) / 2, py = (r.top + r.bottom) / 2;                       // wheel <n> [x y]: x, y fractions of the window
        if (a2 && a3) { px = r.left + (int)(atof(a2) * (r.right - r.left)); py = r.top + (int)(atof(a3) * (r.bottom - r.top));
            RECT cr; GetClientRect(w, &cr); PostMessageA(w, WM_MOUSEMOVE, 0, MAKELPARAM((int)(atof(a2) * cr.right), (int)(atof(a3) * cr.bottom))); Sleep(150); }
        PostMessageA(w, WM_MOUSEWHEEL, MAKEWPARAM(0, (short)(atoi(a1) * WHEEL_DELTA)), MAKELPARAM(px, py)); Sleep(200); }
    else if (IEquals(cmd, "hover") && a1 && a2) {   // moves the real mouse pointer to a fraction of the window (a posted move does not reach the game's menus)
        HWND w = GameWindow(); RECT r; GetClientRect(w, &r); Front();
        POINT p = { (LONG)(atof(a1) * r.right), (LONG)(atof(a2) * r.bottom) }; ClientToScreen(w, &p); SetCursorPos(p.x, p.y); Sleep(200); }
    else if (IEquals(cmd, "click") && a1 && a2) {   // click at a fraction of the window (0..1, 0..1)
        HWND w = GameWindow(); RECT r; GetClientRect(w, &r); Front();
        LPARAM l = MAKELPARAM((int)(atof(a1) * r.right), (int)(atof(a2) * r.bottom));
        PostMessageA(w, WM_MOUSEMOVE, 0, l); Sleep(150); PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, l); Sleep(80); PostMessageA(w, WM_LBUTTONUP, 0, l); Sleep(300); }
    else if (IEquals(cmd, "menu")) { OverlayToggle(); Sleep(300); }
    else if (IEquals(cmd, "mouseinfo")) { extern void DevMouseInfo(); DevMouseInfo(); }
    else if (IEquals(cmd, "page") && a1) OverlaySetPage(atoi(a1));
    else if (IEquals(cmd, "stacks")) DumpStacks();
    else if ((IEquals(cmd, "unhook") || IEquals(cmd, "rehook")) && a1) {   // unhook <rva> [rva...]: switch the mod's hooks on game functions off (or on again)
        bool on = IEquals(cmd, "rehook"); char done[600]; int k = 0;
        char all[512]; snprintf(all, sizeof all, "%s %s %s %s", a1, a2 ? a2 : "", a3 ? a3 : "", a4 ? a4 : "");
        for (char* t = all; *t; ) {
            while (*t == ' ' || *t == '\t') t++; if (!*t) break;
            uintptr_t rva = (uintptr_t)strtoull(t, &t, 16); if (!rva) { while (*t && *t != ' ') t++; continue; }
            MH_STATUS r = on ? MH_EnableHook((uint8_t*)g_exe + rva) : MH_DisableHook((uint8_t*)g_exe + rva);
            k += snprintf(done + k, sizeof done - k, " %llx:%d", (unsigned long long)rva, (int)r); if (k > 540) break;
        }
        Log("dev: %s%s (0 = done)", on ? "rehook" : "unhook", done);
    }
    else if ((IEquals(cmd, "unhookexp") || IEquals(cmd, "rehookexp")) && a1 && a2) {   // unhookexp <dll> <function>: a hook on a system function off (or on)
        void* t = GetModuleHandleA(a1) ? (void*)GetProcAddress(GetModuleHandleA(a1), a2) : nullptr;
        MH_STATUS r = !t ? MH_ERROR_NOT_CREATED : IEquals(cmd, "rehookexp") ? MH_EnableHook(t) : MH_DisableHook(t);
        Log("dev: %s %s!%s -> %d (0 = done)", cmd, a1, a2, (int)r);
    }
    else if (IEquals(cmd, "stuckreport")) { extern void StuckReport(const char*); StuckReport("asked for (developer test)"); }
    else if (IEquals(cmd, "vklost")) { extern void DevFakeDeviceLost(); DevFakeDeviceLost(); }
    else if (IEquals(cmd, "iotrace") && a1) { extern void IoTrace(bool); IoTrace(IEquals(a1, "on")); }
    else if (IEquals(cmd, "slowio") && a1) { extern void IoSlow(int); IoSlow(atoi(a1)); }
    else if (IEquals(cmd, "hudsize") && a1 && a2) { extern int g_devHudW, g_devHudH; g_devHudW = atoi(a1); g_devHudH = atoi(a2); Log("dev: the HUD now lays itself out for a %dx%d window", g_devHudW, g_devHudH); }
    else if (IEquals(cmd, "hwbp") && a1) Hwbp(a1, a2, a3);
    else if (IEquals(cmd, "peek") && a1) {     // peek <rva or address> [qwords]: log memory, with module offsets for pointers
        uintptr_t a = strtoull(a1, nullptr, 16); if (a < 0x10000000) a += (uintptr_t)g_exe; int n = a2 ? atoi(a2) : 4;
        for (int i = 0; i < n && i < 64; i++) { uintptr_t v = 0; if (!ReadProcessMemory(GetCurrentProcess(), (void*)(a + i * 8), &v, 8, nullptr)) { Log("dev: %p unreadable", (void*)(a + i * 8)); break; }
            HMODULE m = nullptr; char nm[MAX_PATH] = "";
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)v, &m) && m) { GetModuleFileNameA(m, nm, sizeof nm); }
            const char* b = strrchr(nm, '\\'); Log("dev:   %p: %016llx %s%s+0x%llx", (void*)(a + i * 8), (unsigned long long)v, m ? "" : "", m ? (b ? b + 1 : nm) : "-", m ? (unsigned long long)(v - (uintptr_t)m) : 0ull); }
    }
    else if (IEquals(cmd, "kbtest")) KeybindSelfTest();
    else if (IEquals(cmd, "kbpatch") && a1) { extern void KeybindPatch(int); KeybindPatch(atoi(a1)); }
    else if (IEquals(cmd, "kbset") && a1 && a2) { extern void KeybindSet(int, int); KeybindSet(atoi(a1), atoi(a2)); Sleep(300); }
    else if (IEquals(cmd, "ftime") && a1) { extern void FrameTimesStart(); extern void FrameTimesStop(const char*); if (IEquals(a1, "start")) FrameTimesStart(); else FrameTimesStop(a2 ? a2 : "dev"); }
    else if (IEquals(cmd, "selftest")) { extern void DevSelfTest(); DevSelfTest(); }
    else if (IEquals(cmd, "opt") && a1 && a2) {     // opt cache|earlyflush 0|1: the 2.18 speed-ups off or on (developer A/B)
        extern volatile LONG g_devNoCache, g_devNoEarlyFlush; int on = atoi(a2);
        if (IEquals(a1, "cache")) InterlockedExchange(&g_devNoCache, !on);
        else if (IEquals(a1, "pointerfix")) { extern volatile LONG g_devPointerFix; InterlockedExchange(&g_devPointerFix, on); }
        else if (IEquals(a1, "herocache")) { extern volatile LONG g_devNoHeroCache; InterlockedExchange(&g_devNoHeroCache, !on); } else if (IEquals(a1, "earlyflush")) InterlockedExchange(&g_devNoEarlyFlush, !on);
        Log("dev: speed-up %s %s", a1, on ? "on" : "off"); }
    else if (IEquals(cmd, "perf") && a1) { extern void PerfStart(); extern void PerfStop(const char*); extern void PerfMemoryLine(const char*);
        if (IEquals(a1, "start")) PerfStart(); else if (IEquals(a1, "stop")) PerfStop(a2 ? a2 : "run"); else if (IEquals(a1, "mem")) PerfMemoryLine(a2 ? a2 : "now"); }
    else if (IEquals(cmd, "stutter") && a1) { extern void DevStutter(const char*); DevStutter(a1); }
    else if (IEquals(cmd, "stutterstat")) { extern void DevStutter(const char*); DevStutter("stat"); }
    else if (IEquals(cmd, "rbflush") && a1) { extern volatile LONG g_devRbNoFlush; InterlockedExchange(&g_devRbNoFlush, !atoi(a1)); }
    else if (IEquals(cmd, "rbsim") && a1) { extern volatile LONG g_devRbSim; InterlockedExchange(&g_devRbSim, atoi(a1)); }
    else if (IEquals(cmd, "rbguard") && a1) { extern volatile LONG g_devRbNoGuard; InterlockedExchange(&g_devRbNoGuard, !atoi(a1)); }
    else if (IEquals(cmd, "dtlog")) { extern void DevDtLog(int); DevDtLog(a1 ? atoi(a1) : 300); }
    else if (IEquals(cmd, "vgyro") && a1 && a2) { extern void DevVirtualGyro(float, float, int); DevVirtualGyro((float)atof(a1), (float)atof(a2), a3 ? atoi(a3) : 1000); }
    else if (IEquals(cmd, "gyrocal")) { extern void GyroCalibrate(); GyroCalibrate(); }
    else if (IEquals(cmd, "keepold") && a1) { extern void DevKeepOld(const char*); DevKeepOld(a1); }
    else if (IEquals(cmd, "oldback") && a1) { extern void DevOldBack(const char*); DevOldBack(a1); }
    else if (IEquals(cmd, "hitch") && a1) { extern volatile LONG g_devHitchMs, g_devHitchTimes, g_devHitchEvery; InterlockedExchange(&g_devHitchMs, atoi(a1));
        InterlockedExchange(&g_devHitchEvery, a3 ? atoi(a3) : 0); InterlockedExchange(&g_devHitchTimes, a2 ? atoi(a2) : 1); Log("dev: hitch: %s frame(s) of %s ms", a2 ? a2 : "1", a1); }
    else if (IEquals(cmd, "nextcode") && a1) { extern void OnlineHostNext(const char*, const char*, bool); OnlineHostNext(a1, "", cfg.mpPublic != 0); Log("dev: the next game hosted has invite code %s", a1); }
    else if (IEquals(cmd, "backup")) { extern void DevBackupNow(); DevBackupNow(); Sleep(1500); }
    else if (IEquals(cmd, "savenow")) { extern void DevSaveNow(int); DevSaveNow(a1 ? atoi(a1) : 1); Sleep(500); }
    else if (IEquals(cmd, "savetwice")) { extern void DevSaveTwiceTest(); DevSaveTwiceTest(); }
    else if (IEquals(cmd, "oldsavesback") && a1) { extern void DevOldSavesBack(const char*, const char*); DevOldSavesBack(a1, a2); }
    else if (IEquals(cmd, "oldsaves")) { extern void DevOldSaves(const char*); DevOldSaves(a1); }
    else if (IEquals(cmd, "savetrace")) { extern void DevSaveTrace(int); DevSaveTrace(a1 ? atoi(a1) : 300); }
    else if (IEquals(cmd, "cloudfile") && a1) { extern void DevCloudFile(bool); DevCloudFile(IEquals(a1, "make")); }
    else if (IEquals(cmd, "hexreach") && a1) { extern void DevHexReach(float); DevHexReach((float)atof(a1)); }
    else if (IEquals(cmd, "front")) { Front(); }
    else if (IEquals(cmd, "hexinfo")) { extern void DevHexInfo(); DevHexInfo(); }
    else if (IEquals(cmd, "dofinfo")) { extern long DofCleanCount(); Log("dev: depth of field passes cleaned so far: %ld (fix setting %d)", DofCleanCount(), cfg.fixDofGreen); }
    else if (IEquals(cmd, "net") && a1) { extern void NetDev(const char*); char w[64]; snprintf(w, sizeof w, "%s%s", a1, a2 ? a2 : ""); NetDev(w); Sleep(300); }
    else if (IEquals(cmd, "menurow") && a1 && a2) { extern void DevMenuRow(const char*, int); DevMenuRow(a1, atoi(a2)); Sleep(400); }
    else if (IEquals(cmd, "vjoy")) { extern void DevVirtualJoystick(const char*); DevVirtualJoystick(a1); Sleep(500); }
    else if (IEquals(cmd, "memfind") && a1) {     // memfind <text>: where a text is in memory (ASCII and UTF-16), with the region it is in
        char t8[128]; snprintf(t8, sizeof t8, "%s", a1); size_t l8 = strlen(t8); wchar_t t16[128]; MultiByteToWideChar(CP_UTF8, 0, t8, -1, t16, 128); size_t l16 = wcslen(t16) * 2;
        SYSTEM_INFO si; GetSystemInfo(&si); uint8_t* p = (uint8_t*)si.lpMinimumApplicationAddress; uint8_t* end = (uint8_t*)si.lpMaximumApplicationAddress;
        int found = 0, regions = 0; unsigned long long bytes = 0; MEMORY_BASIC_INFORMATION mi;
        ULONGLONG stopAt = GetTickCount64() + 45000;        // at most 20 s (reading memory the game has not touched yet costs it memory)
        while (p < end && found < 40 && GetTickCount64() < stopAt) {
            if (!VirtualQuery(p, &mi, sizeof mi)) { p += 0x10000; continue; }
            uint8_t* b = (uint8_t*)mi.BaseAddress; size_t n = mi.RegionSize; uint8_t* next = b + n; if (next <= p) next = p + 0x1000;
            DWORD pr = mi.Protect & 0xff;
            if (mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE)) && mi.Type != MEM_MAPPED &&
                (pr == PAGE_READWRITE || pr == PAGE_READONLY || pr == PAGE_WRITECOPY || pr == PAGE_EXECUTE_READWRITE) && n < ((size_t)1 << 31)) {
                regions++; bytes += n;
                for (size_t i = 0; i + l8 <= n && found < 40; i++) {
                    if (b[i] != (uint8_t)t8[0]) continue;
                    bool a = !memcmp(b + i, t8, l8), w = i + l16 <= n && !memcmp(b + i, t16, l16);
                    if (a || w) { found++; char nm[MAX_PATH] = ""; HMODULE m = nullptr;
                        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(b + i), &m) && m) GetModuleFileNameA(m, nm, sizeof nm);
                        Log("dev: \"%s\" (%s) at %p, region %p size %llx type %lx %s", t8, a ? "text" : "UTF-16", (void*)(b + i), mi.BaseAddress, (unsigned long long)n, mi.Type, nm); i += l8; }
                }
            }
            p = next;
        }
        Log("dev: memfind done (%d found in %d regions, %llu MB)", found, regions, bytes >> 20); }
    else if (IEquals(cmd, "moviedump") && a1) { extern volatile LONG g_devDumpMovies; InterlockedExchange(&g_devDumpMovies, atoi(a1)); Log("dev: menu files %s written to dev_movies", atoi(a1) ? "are" : "are no longer"); }
    else if (IEquals(cmd, "cine") && a1) { extern void DevCutscene(bool); DevCutscene(atoi(a1) != 0); Sleep(200); }
    else if (IEquals(cmd, "storypad") && a1) { extern void StoryPickPad(WORD); StoryPickPad((WORD)strtol(a1, nullptr, 16)); Sleep(200); }   // the story picker, as a controller: 1 up, 2 down, 1000 A, 10 START, 2000 B
    else if (IEquals(cmd, "splitjoin")) { extern void SplitJoinShow(); SplitJoinShow(); Sleep(300); }
    else if (IEquals(cmd, "splitkey") && a1) { extern bool SplitJoinKey(UINT); SplitJoinKey((UINT)Vk(a1)); Sleep(200); }
    else if (IEquals(cmd, "splitpad") && a1) { extern void SplitJoinPad(const char*, const char*, int, WORD); SplitJoinPad(a1, a2 ? a2 : "Test controller", 2, (WORD)(a3 ? strtol(a3, nullptr, 16) : 0x1000)); Sleep(200); }
    else if (IEquals(cmd, "fg")) { HWND w = GameWindow(), f = GetForegroundWindow(); Log("dev: the game's window is %sin front (focus %p, game %p)", f == w ? "" : "not ", (void*)f, (void*)w); }
    else if (IEquals(cmd, "activate")) { extern void GameTellActive(); GameTellActive(); Log("dev: told the game it is active"); }
    else if (IEquals(cmd, "users")) { extern void DevUsers(); DevUsers(); }
    else if (IEquals(cmd, "heroes")) { extern void CoopDevHeroes(); CoopDevHeroes(); Sleep(100); }
    else if (IEquals(cmd, "netsim")) { extern void LinkDevSim(int, int, int, int);       // netsim <delay ms> <jitter ms> <loss %> <duplicated %> | netsim off
        if (!a1 || IEquals(a1, "off")) LinkDevSim(0, 0, 0, 0); else LinkDevSim(atoi(a1), a2 ? atoi(a2) : 0, a3 ? (int)(atof(a3) * 10) : 0, a4 ? (int)(atof(a4) * 10) : 0); }
    else if (IEquals(cmd, "outage") && a1) { extern void LinkDevOutage(int); LinkDevOutage(atoi(a1)); }
    else if (IEquals(cmd, "savefail") && a1) { extern void SavesDevFail(int, bool); bool mod = IEquals(a1, "mod"); SavesDevFail(atoi(mod && a2 ? a2 : a1), mod); }
    else if (IEquals(cmd, "stats")) { extern void DevStats(int); DevStats(a1 ? atoi(a1) : -1); }
    else if (IEquals(cmd, "padcalls")) { extern int PadCalls(int); int a[4], b[4]; for (int i = 0; i < 4; i++) a[i] = PadCalls(i); Sleep(1000); for (int i = 0; i < 4; i++) b[i] = PadCalls(i);
        Log("dev: the game read controllers %d %d %d %d times in a second", b[0] - a[0], b[1] - a[1], b[2] - a[2], b[3] - a[3]); }
    else if (IEquals(cmd, "fakejoin") && a1) { extern void LinkFakeJoin(int); LinkFakeJoin(atoi(a1)); }
    else if (IEquals(cmd, "tp")) { extern void TpDev(const char*, const char*, const char*); TpDev(a1, a2, a3); }
    else if (IEquals(cmd, "track") && a1) {      // track <name> | track off: Track Player on the minimap
        extern int LinkPlayersV(uint32_t*, char (*)[40], int, bool); extern void RadarTrack(uint32_t);
        uint32_t v[8]; char n[8][40]; int k = LinkPlayersV(v, n, 8, false); uint32_t t = 0; for (int i = 0; i < k; i++) if (!strcmp(n[i], a1)) t = v[i];
        RadarTrack(t); }
    else if (IEquals(cmd, "tpbots") && a1) { extern void LinkTpBots(int, int); LinkTpBots(atoi(a1), a2 ? atoi(a2) : 5); }
    else if (IEquals(cmd, "tpbot") && a1 && a2) { extern void LinkTpBot(int, const char*, const char*, const char*); char* a4b = a4 ? strtok(a4, " ") : nullptr; LinkTpBot(atoi(a1), a2, a3, a4b); }
    else if (IEquals(cmd, "mapdata")) { extern void DevMapData(); DevMapData(); }
    else if (IEquals(cmd, "cine2")) { extern volatile LONG g_devCine2; InterlockedExchange(&g_devCine2, 1); Sleep(200); }
    else if (IEquals(cmd, "moves")) { static uint32_t mk; mk = a1 ? (uint32_t)strtoul(a1, nullptr, 16) : 0; RunOnGameThread([](void*) { extern void DevMoves(uint32_t); DevMoves(mk); }, nullptr); Sleep(100); }
    else if (IEquals(cmd, "hexlist")) { extern void DevHexList(); RunOnGameThread([](void*) { DevHexList(); }, nullptr); Sleep(300); }
    else if (IEquals(cmd, "sceneset") && a1 && a2) { extern void DevSceneSet(uint64_t, const char*); static uint64_t id; static char path[260]; id = strtoull(a1, nullptr, 16); snprintf(path, sizeof path, "%s", a2); RunOnGameThread([](void*) { DevSceneSet(id, path); }, nullptr); Sleep(300); }
    else if (IEquals(cmd, "regions") && a1) { extern void DevRegions(const char*, int); static char part[80]; static int go; snprintf(part, sizeof part, "%s", a1); go = !a2 ? 0 : IEquals(a2, "on") ? 2 : IEquals(a2, "off") ? 3 : IEquals(a2, "load") ? 4 : 1; RunOnGameThread([](void*) { DevRegions(part, go); }, nullptr); Sleep(300); }
    else if (IEquals(cmd, "grab")) {     // grab: the parts of the game's own archives named in SunsetOverdriveReborn_grab.txt (archive offset size), into dev_grab.bin, to look at here
        extern const char* ModDir(); char lp[MAX_PATH], op[MAX_PATH], line[128]; snprintf(lp, sizeof lp, "%s\\SunsetOverdriveReborn_grab.txt", ModDir()); snprintf(op, sizeof op, "%s\\dev_grab.bin", ModDir());
        FILE* l = fopen(lp, "rb"); FILE* o = l ? fopen(op, "wb") : nullptr; int n = 0, bad = 0; std::vector<char> b; char last[64] = ""; FILE* ar = nullptr;
        while (o && fgets(line, sizeof line, l)) { char nm[64]; long long off; unsigned size; if (sscanf(line, "%63s %lld %u", nm, &off, &size) != 3 || size > (64u << 20) || strchr(nm, '\\') || strstr(nm, "..")) continue;
            if (strcmp(nm, last)) { if (ar) fclose(ar); char ap[MAX_PATH]; snprintf(ap, sizeof ap, "%s\\assets_archive\\%s", ModDir(), nm); ar = fopen(ap, "rb"); strcpy(last, nm); }
            b.assign(size, 0); if (!ar || _fseeki64(ar, off, SEEK_SET) || fread(b.data(), 1, size, ar) != size) bad++; fwrite(b.data(), 1, size, o); n++; }
        if (ar) fclose(ar); if (l) fclose(l); if (o) fclose(o); Log("dev: grab: %d parts, %d not read", n, bad); }
    else if (IEquals(cmd, "trace")) { extern volatile LONG g_devTrace; InterlockedExchange(&g_devTrace, a1 ? atoi(a1) : 3000); Log("dev: script messages are noted"); }
    else if (IEquals(cmd, "scenes")) { extern void DevScenes(); RunOnGameThread([](void*) { DevScenes(); }, nullptr); }
    else if (IEquals(cmd, "sounds")) { extern volatile LONG g_devSounds; InterlockedExchange(&g_devSounds, a1 ? atoi(a1) : 500); Log("dev: the next %s sounds are noted", a1 ? a1 : "500"); }
    else if (IEquals(cmd, "parts")) { extern void DevParts(float); static float within; within = a1 ? (float)atof(a1) : 12.0f; RunOnGameThread([](void*) { DevParts(within); }, nullptr); }
    else if (IEquals(cmd, "actors") && a1) { extern void DevActors(const char*); static char nm[32]; snprintf(nm, sizeof nm, "%s", a1); RunOnGameThread([](void*) { DevActors(nm); }, nullptr); }
    else if (IEquals(cmd, "changes")) { extern void DevWorldSync(); RunOnGameThread([](void*) { DevWorldSync(); }, nullptr); }
    else if (IEquals(cmd, "scripts") && a1) { extern void DevScripts(const char*); static char nm[32]; snprintf(nm, sizeof nm, "%s", a1); RunOnGameThread([](void*) { DevScripts(nm); }, nullptr); }
    else if (IEquals(cmd, "fire") && a1 && a2) { extern void DevFire(uint64_t, uint32_t); static uint64_t id; static uint32_t msg; id = strtoull(a1, nullptr, 16); msg = (uint32_t)strtoul(a2, nullptr, 16); RunOnGameThread([](void*) { DevFire(id, msg); }, nullptr); }
    else if (IEquals(cmd, "vanity")) { extern void DevVanity(); RunOnGameThread([](void*) { DevVanity(); }, nullptr); }
    else if (IEquals(cmd, "thing") && a1) { extern void DevThing(uint64_t); static uint64_t id; id = strtoull(a1, nullptr, 16); RunOnGameThread([](void*) { DevThing(id); }, nullptr); Sleep(60); }
    else if (IEquals(cmd, "sync") && a1) { ULONGLONG per = strtoull(a1, nullptr, 10), off = a2 ? strtoull(a2, nullptr, 10) : 0; if (per) { ULONGLONG t = GetTickCount64(), to = t - t % per + off; while (to <= t) to += per; while (GetTickCount64() < to) Sleep(1); } }      // the copies of one PC at the same moment
    else if (IEquals(cmd, "netcount")) { extern void DevNetCount(); RunOnGameThread([](void*) { DevNetCount(); }, nullptr); }
    else if (IEquals(cmd, "hexes")) { extern void DevHexes(); RunOnGameThread([](void*) { DevHexes(); }, nullptr); }
    else if (IEquals(cmd, "fade")) { extern void DevFadeInfo(); DevFadeInfo(); }
    else if (IEquals(cmd, "missiontest")) {      // missiontest list | missiontest <part of a name>: start that mission on the game thread, as the host's game would | missiontest reset <name>
        extern void DevMissionTest(const char*); char w[64]; snprintf(w, sizeof w, "%s%s%s", a1 ? a1 : "", a2 ? " " : "", a2 ? a2 : ""); DevMissionTest(w); Sleep(500); }
    else if (IEquals(cmd, "split")) {   // split <players> [layout] [kbm] | split stop
        extern bool SplitStart(int, int, bool); extern void SplitStop(); extern int SplitRunning();
        if (a1 && IEquals(a1, "stop")) SplitStop();
        else { int n = a1 ? atoi(a1) : 2; bool ok = SplitStart(n < 2 ? 2 : n > 8 ? 8 : n, a2 ? atoi(a2) : 0, a3 && atoi(a3)); Log("dev: split screen start -> %s", ok ? "started" : "failed"); }
        Sleep(300); Log("dev: split screen copies running: %d", SplitRunning()); }
    else if (IEquals(cmd, "gamesmaa") && a1) { extern volatile LONG g_devGameSmaa; extern void ApplyGameVideoOptions(); InterlockedExchange(&g_devGameSmaa, atoi(a1)); ApplyGameVideoOptions(); Log("dev: SMAA is the %s", atoi(a1) ? "game's own" : "mod's own"); }
    else if (IEquals(cmd, "smaastats")) { extern volatile LONG g_devSmaaStats; InterlockedExchange(&g_devSmaaStats, 1); Log("dev: SMAA stats armed"); }
    else if (IEquals(cmd, "drawtrace")) { extern volatile LONG g_devTraceArm; InterlockedExchange(&g_devTraceArm, a1 ? atoi(a1) : 3000); Log("dev: draw trace armed"); }
    else if (IEquals(cmd, "radialshot")) { extern volatile LONG g_devRadialShots; InterlockedExchange(&g_devRadialShots, a1 ? atoi(a1) : 1); Log("dev: radial blur shots armed"); }
    else if (IEquals(cmd, "pshist")) { extern void DevPsHist(const char*); DevPsHist(a1); Sleep(200); }
    else if (IEquals(cmd, "skipps")) { extern void DevSkipPS(const char*); DevSkipPS(a1); }
    else if (IEquals(cmd, "smaatrace")) { extern volatile LONG g_devSmaaTrace; InterlockedExchange(&g_devSmaaTrace, 1); Log("dev: SMAA trace armed (Anti-aliasing must be SMAA)"); }
    else if (IEquals(cmd, "viewdump")) { extern void DevViewDump(const char*); DevViewDump(a1); }
    else if (IEquals(cmd, "taajit") && a1) { extern void DevTaaJitter(int, float); DevTaaJitter(atoi(a1), a2 ? (float)atof(a2) : 0.f); }
    else if (IEquals(cmd, "taanew") && a1) { extern void DevTaaNew(int); DevTaaNew(atoi(a1)); Sleep(100); }
    else if (IEquals(cmd, "mipbias") && a1) { extern void DevMipBias(float); DevMipBias((float)atof(a1)); Sleep(100); }
    else if (IEquals(cmd, "gputime")) { extern void DevGpuTime(); DevGpuTime(); }
    else if (IEquals(cmd, "taadef")) { extern void DevTaaDefs(const char*); DevTaaDefs(a1 ? a1 : ""); Sleep(200); }
    else if (IEquals(cmd, "stickhold") && a1 && a2 && a3) { DevPadConnect(); int x = (int)(atof(a2) * 32767), y = (int)(atof(a3) * 32767); bool L = toupper(*a1) == 'L';
        DevPad(0, L ? x : 0, L ? y : 0, L ? 0 : x, L ? 0 : y, 0, 0); }      // the stick stays there (stickoff lets go)
    else if (IEquals(cmd, "stickoff")) { DevPad(0, 0, 0, 0, 0, 0, 0); Sleep(100); }
    else if (IEquals(cmd, "unloadtest")) { extern void DevUnloadTest(int); int m = a1 ? atoi(a1) : 1; CloseHandle(CreateThread(nullptr, 0, [](void* p) -> DWORD { DevUnloadTest((int)(intptr_t)p); return 0; }, (void*)(intptr_t)m, 0, nullptr)); }
    else if (IEquals(cmd, "unloadstats")) { extern void UnloadGuardStats(); UnloadGuardStats(); }
    else if (IEquals(cmd, "mem")) { MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); PROCESS_MEMORY_COUNTERS pc = { sizeof pc }; GetProcessMemoryInfo(GetCurrentProcess(), &pc, sizeof pc);
        PROCESS_MEMORY_COUNTERS_EX px = { sizeof px }; GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&px, sizeof px);
        Log("dev: memory: %llu MB of %llu MB free (%lu%% used), commit %llu MB free of %llu MB; this copy %llu MB in RAM, %llu MB committed", m.ullAvailPhys >> 20, m.ullTotalPhys >> 20, m.dwMemoryLoad, m.ullAvailPageFile >> 20, m.ullTotalPageFile >> 20, (unsigned long long)(pc.WorkingSetSize >> 20), (unsigned long long)(px.PrivateUsage >> 20)); }
    else if (IEquals(cmd, "collect")) { extern void CollectDev(const char*, const char*); CollectDev(a1, a2); Sleep(300); }
    else if (IEquals(cmd, "riot")) { extern void ChaosDev(const char*, const char*, const char*); char w[64]; snprintf(w, sizeof w, "%s%s", a1 ? a1 : "info", a2 ? a2 : ""); ChaosDev(w, nullptr, nullptr); Sleep(300); }
    else if (IEquals(cmd, "mm")) {     // matchmade Chaos Squad: find | cancel | info
        extern void MmFind(); extern void MmCancel(const char*); extern const char* MmStatus(); extern bool MmOn(); extern int OnlineList(WorldListItem*, int);
        if (a1 && IEquals(a1, "find")) MmFind(); else if (a1 && IEquals(a1, "cancel")) MmCancel("asked by dev"); else if (a1 && IEquals(a1, "start")) { extern void MmDevStart(); MmDevStart(); } else if (a1 && IEquals(a1, "mark")) { extern void MarkDev(); MarkDev(); }
        else { WorldListItem g[32]; int n = OnlineList(g, 32); const char* st = MmStatus(); Log("dev: mm %s (%s); %d game(s) listed", MmOn() ? "on" : "off", st ? st : "-", n);
            for (int i = 0; i < n; i++) Log("dev:   %s %s %d/%d mm %d state %d id %s %s, heard of %u ms ago", g[i].name, g[i].version, g[i].players, g[i].maxPlayers, g[i].mm, g[i].mmState, g[i].hostId, g[i].lan ? "LAN" : "P2P", g[i].age); } }
    else if (IEquals(cmd, "linkdrop")) { extern void LinkDevDrop(); LinkDevDrop(); }
    else if (IEquals(cmd, "ff")) { extern void FastForwardDev(const char*, const char*); FastForwardDev(a1, a2); }
    else if (IEquals(cmd, "chaos")) { extern void ChaosDev(const char*, const char*, const char*); ChaosDev(a1, a2, a3); Sleep(300); }
    else if (IEquals(cmd, "kick") && a1) {   // host: sends the other player with this name back to the title screen (as the story mission picker does)
        extern int LinkOthers(uint32_t*, char (*)[40], int); extern bool LinkKick(uint32_t, const char*); uint32_t v[8]; char n[8][40]; int k = LinkOthers(v, n, 8); bool done = false;
        for (int i = 0; i < k; i++) if (!_stricmp(n[i], a1)) done = LinkKick(v[i], "Test: the host sent you back to the title screen");
        Log("dev: kick %s: %s", a1, done ? "sent" : "no such player"); }
    else if (IEquals(cmd, "guest")) { extern void GuestDev(const char*, const char*, const char*); GuestDev(a1, a2, a3); Sleep(300); }
    else if (IEquals(cmd, "title") && a1) { extern void TitleCommand(char); TitleCommand(a1[0]); }
    else if (IEquals(cmd, "coop")) { extern void CoopDev(const char*); char w[64]; snprintf(w, sizeof w, "%s%s", a1 ? a1 : "", a2 ? a2 : ""); CoopDev(w); Sleep(300); }
    else if (IEquals(cmd, "uitex")) { extern void RequestUiTextureCapture(const char*); RequestUiTextureCapture(a1); Sleep(2500); }
    else if (IEquals(cmd, "fovinfo")) { extern void LogFovCallers(); LogFovCallers(); }
    else if (IEquals(cmd, "info")) { extern volatile long g_noAnimSet, g_noHeroFlag; Log("dev: characters without animations so far: %ld; hero-gone callbacks skipped: %ld", g_noAnimSet, g_noHeroFlag); NetStatus n; NetGetStatus(&n); Log("dev: xinput calls %d %d %d %d, game ticks %ld", PadCalls(0), PadCalls(1), PadCalls(2), PadCalls(3), GameTicks()); Log("dev: fps %.0f, window %p, menu %d, fov hits %d (%.1f deg @ %.2f), tcp %d udp %d search %s:%d upnp %d players %d",
        g_fps, (void*)GameWindow(), OverlayOpen(), FovHits(), g_lastFov * 57.2958f, g_lastAspect, n.tcpPort, n.udpPort, n.multicast, n.discoveryPort, n.upnp, n.sessions); }
    else if (IEquals(cmd, "p2ptest")) { extern char g_p2pTest[96]; snprintf(g_p2pTest, 96, "%s %s", a1 ? a1 : "", a2 ? a2 : ""); Log("dev: P2P test: \"%s\" (for the next start of the network program)", g_p2pTest); }
    else if (IEquals(cmd, "clocktest")) { extern void DevClockTest(); DevClockTest(); }
    else if (IEquals(cmd, "devversion")) { snprintf(g_devVersion, sizeof g_devVersion, "%s", a1 ? a1 : ""); Log("dev: this copy says it is version %s", SOR_SAYS_VERSION); }
    else if (IEquals(cmd, "devnofind")) { extern volatile LONG g_devNoFind; InterlockedExchange(&g_devNoFind, a1 ? atoi(a1) : 1); }
    else if (IEquals(cmd, "devhostout")) { extern volatile LONG g_devHostOut; InterlockedExchange(&g_devHostOut, a1 ? atoi(a1) : 1); }
    else if (IEquals(cmd, "relaytest")) { extern void DevRelayTest(); DevRelayTest(); }
    else if (IEquals(cmd, "launch")) { char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, sizeof exe); char c[1024]; snprintf(c, sizeof c, "\"%s\" %s %s %s %s", exe, a1 ? a1 : "", a2 ? a2 : "", a3 ? a3 : "", a4 ? a4 : "");
        STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi = {}; if (CreateProcessA(exe, c, nullptr, nullptr, FALSE, 0, nullptr, GameDir(), &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); Log("dev: launched another copy"); } else Log("dev: launch failed %lu", GetLastError()); }
    else if (IEquals(cmd, "restart")) RestartGame();
    else if (IEquals(cmd, "menulog") && a1) { extern volatile LONG g_devLookupLog; InterlockedExchange(&g_devLookupLog, atoi(a1)); Log("dev: logging the next %d text lookups", atoi(a1)); }
    else if (IEquals(cmd, "updprompt")) { extern void DevUpdatePrompt(const char*); DevUpdatePrompt(a1); Log("dev: update question shown"); }
    else if (IEquals(cmd, "mp")) { extern void DevMp(const char*); DevMp(a1); }
    else if (IEquals(cmd, "mapself") && a1) { extern volatile LONG g_devMapSelf; InterlockedExchange(&g_devMapSelf, atoi(a1)); Log("dev: this player on the map %s", atoi(a1) ? "on" : "off"); }
    else if (IEquals(cmd, "mapyaw") && a1 && a2) { extern volatile float g_mapYawAdd, g_mapYawSign; g_mapYawAdd = (float)atof(a1); g_mapYawSign = (float)atof(a2); Log("dev: map heading = %.0f * atan2 + %.0f", g_mapYawSign, g_mapYawAdd); }
    else if (IEquals(cmd, "update")) {   // swap in xinput9_1_0.new.dll (a loaded DLL can be renamed, not overwritten), then restart
        char cur[MAX_PATH], nw[MAX_PATH], old[MAX_PATH];
        snprintf(cur, sizeof cur, "%s\\xinput9_1_0.dll", GameDir()); snprintf(nw, sizeof nw, "%s\\xinput9_1_0.new.dll", GameDir()); snprintf(old, sizeof old, "%s\\xinput9_1_0.old.dll", GameDir());
        if (GetFileAttributesA(nw) == INVALID_FILE_ATTRIBUTES) Log("dev: no xinput9_1_0.new.dll");
        else { DeleteFileA(old); bool moved = MoveFileExA(cur, old, MOVEFILE_REPLACE_EXISTING) != 0;
            for (int k = 2; !moved && k < 20; k++) { snprintf(old, sizeof old, "%s\\xinput9_1_0.old%d.dll", GameDir(), k); DeleteFileA(old); moved = MoveFileExA(cur, old, MOVEFILE_REPLACE_EXISTING) != 0; }   // an older copy may still have .old loaded
            if (moved && MoveFileExA(nw, cur, 0)) { Log("dev: DLL replaced, restarting"); RestartGame(); } else Log("dev: update failed (%lu)", GetLastError()); } }
    else if (IEquals(cmd, "kill")) { Log("dev: closing"); TerminateProcess(GetCurrentProcess(), 0); }
    else if (IEquals(cmd, "stopothers")) {     // closes the other copies of this game folder's Sunset.exe (for a test that left a release build running)
        char me[MAX_PATH]; GetModuleFileNameA(nullptr, me, sizeof me); int n = 0;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32 pe = { sizeof pe };
        if (snap != INVALID_HANDLE_VALUE && Process32First(snap, &pe)) do {
            if (pe.th32ProcessID == GetCurrentProcessId() || _stricmp(pe.szExeFile, "Sunset.exe")) continue;
            HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID); if (!h) continue;
            char path[MAX_PATH]; DWORD len = sizeof path;
            if (QueryFullProcessImageNameA(h, 0, path, &len) && !_stricmp(path, me) && TerminateProcess(h, 0)) { n++; Log("dev: closed the other copy (process %lu)", pe.th32ProcessID); }
            CloseHandle(h);
        } while (Process32Next(snap, &pe));
        if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
        Log("dev: %d other copies closed", n); }
    else Log("dev: unknown command");
}
static DWORD WINAPI DevThread(void*) {
    char path[MAX_PATH]; if (g_instance == 1) snprintf(path, sizeof path, "%s\\SunsetOverdriveReborn_cmd.txt", ModDir()); else snprintf(path, sizeof path, "%s\\SunsetOverdriveReborn_cmd_%d.txt", ModDir(), g_instance);
    for (;;) {
        Sleep(250);
        FILE* f = fopen(path, "rb"); if (!f) continue;
        static char buf[16384]; size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f); DeleteFileA(path);
        Log("dev: commands received");
        for (char* save = nullptr, *line = strtok_s(buf, "\n", &save); line; line = strtok_s(nullptr, "\n", &save)) { char l[1024]; strncpy(l, line, sizeof l - 1); l[sizeof l - 1] = 0; Run(l); }
        Log("dev: commands finished");
    }
}
void StartDevCommands() {
    { char old[MAX_PATH]; snprintf(old, sizeof old, "%s\\xinput9_1_0.old.dll", GameDir()); DeleteFileA(old); }   // left by "update" (fails while another copy has it loaded)
    CloseHandle(CreateThread(nullptr, 0, DevThread, nullptr, 0, nullptr)); }
#else
void StartDevCommands() {}
#endif

#ifdef SOR_DEV
// Developer: one line of the process's state (stats), or one every <seconds> (stats <seconds>; stats 0 stops): memory,
// handles, threads, CPU, the link's traffic and round trip, the frame rate and the longest frame since the last line.
#include <psapi.h>
#include <tlhelp32.h>
static volatile LONG s_statsEvery = 0;
static void StatsLine() {
    static ULONGLONG lastT = 0; static ULONGLONG lastCpu = 0; static long lastIn = 0, lastOut = 0;
    PROCESS_MEMORY_COUNTERS_EX pm = {}; pm.cb = sizeof pm; K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm);
    DWORD handles = 0; GetProcessHandleCount(GetCurrentProcess(), &handles);
    int threads = 0; HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (sn != INVALID_HANDLE_VALUE) { THREADENTRY32 te = { sizeof te }; DWORD me = GetCurrentProcessId(); if (Thread32First(sn, &te)) do if (te.th32OwnerProcessID == me) threads++; while (Thread32Next(sn, &te)); CloseHandle(sn); }
    FILETIME c, e, k, u; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    ULONGLONG cpu = ((((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 10000;   // ms
    ULONGLONG now = GetTickCount64(); SYSTEM_INFO si; GetSystemInfo(&si);
    double cpuPct = lastT && now > lastT ? (double)(cpu - lastCpu) * 100.0 / (double)(now - lastT) / si.dwNumberOfProcessors : 0;
    extern void LinkTraffic(long*, long*); extern int LinkRtt(int*); long in = 0, out = 0; LinkTraffic(&in, &out);
    double secs = lastT && now > lastT ? (now - lastT) / 1000.0 : 0;
    int most = 0; int rtt = LinkRtt(&most);
    long lost = 0, duped = 0, passed = 0; int held = 0; extern void LinkDevSimStats(long*, long*, long*, int*); LinkDevSimStats(&lost, &duped, &passed, &held);
    extern volatile float g_frameMaxMs; float fmax = g_frameMaxMs; g_frameMaxMs = 0;
    Log("stats: memory %llu MB (private %llu MB, peak %llu MB), handles %lu, threads %d, CPU %.0f%%, link in %.1f KB/s out %.1f KB/s, round trip %d ms (most %d), sim lost %ld duped %ld held %d, fps %.0f, longest frame %.0f ms",
        (unsigned long long)(pm.WorkingSetSize >> 20), (unsigned long long)(pm.PrivateUsage >> 20), (unsigned long long)(pm.PeakWorkingSetSize >> 20), handles, threads, cpuPct,
        secs ? (in - lastIn) / 1024.0 / secs : 0.0, secs ? (out - lastOut) / 1024.0 / secs : 0.0, rtt, most, lost, duped, held, g_fps, fmax);
    lastT = now; lastCpu = cpu; lastIn = in; lastOut = out;
}
static DWORD WINAPI StatsThread(void*) { for (;;) { LONG e = s_statsEvery; if (e <= 0) return 0; Sleep((DWORD)e * 1000); if (s_statsEvery > 0) StatsLine(); } }
void DevStats(int every) {
    if (every < 0) { StatsLine(); return; }
    LONG was = InterlockedExchange(&s_statsEvery, every); StatsLine();
    if (every > 0 && was <= 0) CloseHandle(CreateThread(nullptr, 0, StatsThread, nullptr, 0, nullptr));
}
#endif
