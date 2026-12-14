// Developer builds only (SOR_DEV): a remote test hook. The mod reads commands from SunsetOverdriveReborn_cmd.txt in the
// game folder (copy 2 and up: SunsetOverdriveReborn_cmd_<n>.txt), runs them, deletes the file and logs each step.
//   wait <ms> | pad <A+B+X+Y+START+BACK+LB+RB+LS+RS+UP+DOWN+LEFT+RIGHT> [ms] | stick <L|R> <x> <y> <ms> | trig <L|R> <0-255> <ms>
//   key <F10|ENTER|ESC|SPACE|TAB|UP|DOWN|LEFT|RIGHT|W|A|S|D|E|Q|R|F|1-9|vk number> [ms] | shot <name> | shotui <name>
//   set <IniKey> <value> | menu | page <n> | info | launch <arguments> | restart | kill
#include "common.h"
#include <tlhelp32.h>
#ifdef SOR_DEV
void DevPad(int buttons, int lx, int ly, int rx, int ry, int lt, int rt);
void DevPadConnect(); int PadCalls(int i);
void DevKeyState(int vk, bool down);
void RequestScreenshotTo(const char* path, bool ui);
bool SetSettingByName(const char* key, const char* val);
void OverlaySetPage(int p);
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
    else if (IEquals(cmd, "set") && a1 && a2) { if (SetSettingByName(a1, a2)) { D3DSettingsChanged(); UpdateGameHooks(); DisplayApply(); } else Log("dev: no setting %s", a1); }
    else if (IEquals(cmd, "wheel") && a1) { HWND w = GameWindow(); RECT r; GetWindowRect(w, &r); Front();
        PostMessageA(w, WM_MOUSEWHEEL, MAKEWPARAM(0, (short)(atoi(a1) * WHEEL_DELTA)), MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2)); Sleep(200); }
    else if (IEquals(cmd, "click") && a1 && a2) {   // click at a fraction of the window (0..1, 0..1)
        HWND w = GameWindow(); RECT r; GetClientRect(w, &r); Front();
        LPARAM l = MAKELPARAM((int)(atof(a1) * r.right), (int)(atof(a2) * r.bottom));
        PostMessageA(w, WM_MOUSEMOVE, 0, l); Sleep(150); PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, l); Sleep(80); PostMessageA(w, WM_LBUTTONUP, 0, l); Sleep(300); }
    else if (IEquals(cmd, "menu")) { OverlayToggle(); Sleep(300); }
    else if (IEquals(cmd, "page") && a1) OverlaySetPage(atoi(a1));
    else if (IEquals(cmd, "stacks")) DumpStacks();
    else if (IEquals(cmd, "kbtest")) KeybindSelfTest();
    else if (IEquals(cmd, "net") && a1) { extern void NetDev(const char*); char w[64]; snprintf(w, sizeof w, "%s%s", a1, a2 ? a2 : ""); NetDev(w); Sleep(300); }
    else if (IEquals(cmd, "uitex")) { extern void RequestUiTextureCapture(const char*); RequestUiTextureCapture(a1); Sleep(2500); }
    else if (IEquals(cmd, "fovinfo")) { extern void LogFovCallers(); LogFovCallers(); }
    else if (IEquals(cmd, "info")) { extern volatile long g_noAnimSet; Log("dev: characters without animations so far: %ld", g_noAnimSet); NetStatus n; NetGetStatus(&n); Log("dev: xinput calls %d %d %d %d, game ticks %ld", PadCalls(0), PadCalls(1), PadCalls(2), PadCalls(3), GameTicks()); Log("dev: fps %.0f, window %p, menu %d, fov hits %d (%.1f deg @ %.2f), tcp %d udp %d search %s:%d upnp %d players %d",
        g_fps, (void*)GameWindow(), OverlayOpen(), FovHits(), g_lastFov * 57.2958f, g_lastAspect, n.tcpPort, n.udpPort, n.multicast, n.discoveryPort, n.upnp, n.sessions); }
    else if (IEquals(cmd, "launch")) { char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, sizeof exe); char c[1024]; snprintf(c, sizeof c, "\"%s\" %s %s %s %s", exe, a1 ? a1 : "", a2 ? a2 : "", a3 ? a3 : "", a4 ? a4 : "");
        STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi = {}; if (CreateProcessA(exe, c, nullptr, nullptr, FALSE, 0, nullptr, GameDir(), &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); Log("dev: launched another copy"); } else Log("dev: launch failed %lu", GetLastError()); }
    else if (IEquals(cmd, "restart")) RestartGame();
    else if (IEquals(cmd, "update")) {   // swap in xinput9_1_0.new.dll (a loaded DLL can be renamed, not overwritten), then restart
        char cur[MAX_PATH], nw[MAX_PATH], old[MAX_PATH];
        snprintf(cur, sizeof cur, "%s\\xinput9_1_0.dll", GameDir()); snprintf(nw, sizeof nw, "%s\\xinput9_1_0.new.dll", GameDir()); snprintf(old, sizeof old, "%s\\xinput9_1_0.old.dll", GameDir());
        if (GetFileAttributesA(nw) == INVALID_FILE_ATTRIBUTES) Log("dev: no xinput9_1_0.new.dll");
        else { DeleteFileA(old); if (MoveFileExA(cur, old, MOVEFILE_REPLACE_EXISTING) && MoveFileExA(nw, cur, 0)) { Log("dev: DLL replaced, restarting"); RestartGame(); } else Log("dev: update failed (%lu)", GetLastError()); } }
    else if (IEquals(cmd, "kill")) { Log("dev: closing"); TerminateProcess(GetCurrentProcess(), 0); }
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
