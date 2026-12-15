// sor_p2p.exe: runs the P2P network library for Sunset Overdrive Reborn.
//
// The library (ibr_net.dll, from Iron Brigade Reborn by the same author, MIT; source in Iron Brigade Reborn's repository,
// source/p2p/ibnet) finds games on the world list and through invite codes (Nostr relays) and connects players to each
// other (iroh: through both routers, or through a relay behind strict firewalls). It is a 32-bit library and Sunset
// Overdrive is a 64-bit game, so it runs in this small program of its own, started by the mod.
//
// Standard input: one JSON object per line. The first is the library's configuration, every other line a command.
// Standard output: the library's events, one JSON object per line. The program ends when its input closes (the game
// has ended) or when the game's process is gone.
// Build: zig cc -target x86-windows-gnu -O2 sor_p2p.c -o sor_p2p.exe
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef int (__cdecl *start_t)(const char*);
typedef int (__cdecl *cmd_t)(const char*);
typedef int (__cdecl *poll_t)(char*, int);
typedef void (__cdecl *stop_t)(void);
static start_t n_start; static cmd_t n_cmd; static poll_t n_poll; static stop_t n_stop;
static volatile LONG s_done = 0, s_started = 0;
static HANDLE s_out;

static void Emit(const char* s) {
    DWORD w; size_t n = strlen(s); WriteFile(s_out, s, (DWORD)n, &w, NULL); WriteFile(s_out, "\n", 1, &w, NULL);
}
static DWORD WINAPI Reader(void* p) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE); static char buf[1 << 16]; size_t n = 0; (void)p;
    for (;;) {
        DWORD got = 0;
        if (n >= sizeof buf - 1) n = 0;                      // a line that long is not ours
        if (!ReadFile(in, buf + n, (DWORD)(sizeof buf - 1 - n), &got, NULL) || !got) break;
        n += got; buf[n] = 0;
        char* nl;
        while ((nl = memchr(buf, '\n', n)) != NULL) {
            *nl = 0; if (nl > buf && nl[-1] == '\r') nl[-1] = 0;
            if (buf[0]) {
                if (!s_started) { int r = n_start(buf); s_started = 1; char e[96]; snprintf(e, sizeof e, "{\"ev\":\"helper\",\"start\":%d}", r); Emit(e); }
                else n_cmd(buf);
            }
            size_t used = (size_t)(nl - buf) + 1; memmove(buf, nl + 1, n - used); n -= used; buf[n] = 0;
        }
    }
    InterlockedExchange(&s_done, 1);
    return 0;
}
int main(int argc, char** argv) {
    s_out = GetStdHandle(STD_OUTPUT_HANDLE);
    char dll[MAX_PATH]; GetModuleFileNameA(NULL, dll, sizeof dll); char* sl = strrchr(dll, '\\'); if (sl) sl[1] = 0; else dll[0] = 0;
    strncat(dll, "ibr_net.dll", sizeof dll - strlen(dll) - 1);
    HMODULE m = LoadLibraryA(dll);
    if (!m) { char e[160]; snprintf(e, sizeof e, "{\"ev\":\"helper\",\"error\":\"ibr_net.dll could not be loaded (error %lu)\"}", GetLastError()); Emit(e); return 1; }
    n_start = (start_t)GetProcAddress(m, "ibr_net_start"); n_cmd = (cmd_t)GetProcAddress(m, "ibr_net_command");
    n_poll = (poll_t)GetProcAddress(m, "ibr_net_poll"); n_stop = (stop_t)GetProcAddress(m, "ibr_net_stop");
    if (!n_start || !n_cmd || !n_poll || !n_stop) { Emit("{\"ev\":\"helper\",\"error\":\"ibr_net.dll is not the expected version\"}"); return 1; }
    HANDLE game = NULL;                    // the game's process: when it is gone, so is this program
    if (argc > 1) game = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)strtoul(argv[1], NULL, 10));
    Emit("{\"ev\":\"helper\",\"ready\":true}");
    CloseHandle(CreateThread(NULL, 0, Reader, NULL, 0, NULL));
    static char ev[1 << 16];
    while (!s_done) {
        int k = 0;
        for (; k < 64; k++) { int n = n_poll(ev, sizeof ev - 1); if (n <= 0) break; ev[n] = 0; Emit(ev); }
        if (game && WaitForSingleObject(game, 0) == WAIT_OBJECT_0) break;
        if (!k) Sleep(15);
    }
    if (s_started) n_stop();
    return 0;
}
