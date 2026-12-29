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
//
// The right time (2.24): a hosted game is on the world list with the time it was put there and the time it runs out (2.5
// minutes later), and the relays and the other players' games go by those. A PC whose clock was a few minutes slow hosted
// games nobody could find, while its player could join everyone else's; a fast one could not find the others'. So this
// program asks internet time servers for the time and gives that to the library, whatever the PC's clock says (or is set
// to meanwhile). The PC's clock itself is left alone.
//
// Command line: sor_p2p.exe <the game's process id> [test-clock=<seconds>] [test-nofix]
//   test-clock: as if the PC's clock was that many seconds off; test-nofix: without the right time (as before 2.24).
// Build: zig cc -target x86-windows-gnu -O2 sor_p2p.c -o sor_p2p.exe -lws2_32
#include <winsock2.h>
#include <ws2tcpip.h>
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
// ------------------------------------------------------------ the right time (100 ns units since 1601, as FILETIME)
typedef void (WINAPI *time_t_)(FILETIME*); static time_t_ s_pcClock;
static LONGLONG s_testOff = 0; static int s_noFix = 0;
static struct { ULONGLONG at, tick; } s_right; static volatile LONG s_known = 0;       // the time that it was at a tick count: the PC's clock plays no part from then on
static ULONGLONG U(FILETIME f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static ULONGLONG PcClock(void) { FILETIME f; s_pcClock(&f); return U(f) + s_testOff; }
static void WINAPI LibraryTime(FILETIME* f) {      // what the library gets for "now"
    ULONGLONG t = s_known ? s_right.at + (GetTickCount64() - s_right.tick) * 10000 : PcClock();
    f->dwLowDateTime = (DWORD)t; f->dwHighDateTime = (DWORD)(t >> 32);
}
static void SetRight(ULONGLONG t, ULONGLONG tick, const char* from) {
    if (s_noFix || s_known) return;
    s_right.at = t; s_right.tick = tick; MemoryBarrier(); InterlockedExchange(&s_known, 1);
    double off = (double)(LONGLONG)(PcClock() - (t + (GetTickCount64() - tick) * 10000)) / 1e7;
    char e[160]; snprintf(e, sizeof e, "{\"ev\":\"helper\",\"clock\":%.1f,\"from\":\"%s\"}", off, from); Emit(e);
}
// One time server (SNTP, RFC 4330). Its answer has to carry back the random number that was sent.
typedef struct { const char* host; volatile LONG done; ULONGLONG at, tick; } Ask;
static DWORD WINAPI AskTime(void* p) {
    Ask* a = (Ask*)p; struct addrinfo hint, *res = NULL; memset(&hint, 0, sizeof hint); hint.ai_family = AF_INET; hint.ai_socktype = SOCK_DGRAM;
    int ok = 0;
    if (!getaddrinfo(a->host, "123", &hint, &res) && res) {
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); DWORD ms = 900;
        if (s != INVALID_SOCKET && !connect(s, res->ai_addr, (int)res->ai_addrlen)) {
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof ms);
            for (int k = 0; k < 2 && !ok; k++) {
                unsigned char q[48] = { 0x23 }, r[128]; LARGE_INTEGER c; QueryPerformanceCounter(&c); ULONGLONG id = (ULONGLONG)c.QuadPart * 0x9E3779B97F4A7C15ull ^ ((ULONGLONG)GetCurrentProcessId() << 32 | GetTickCount());
                memcpy(q + 40, &id, 8); ULONGLONG t0 = GetTickCount64();
                if (send(s, (const char*)q, 48, 0) != 48) break;
                int n = recv(s, (char*)r, sizeof r, 0); ULONGLONG t1 = GetTickCount64();
                if (n < 48 || (r[0] & 7) != 4 || (r[0] >> 6) == 3 || !r[1] || r[1] > 15 || memcmp(r + 24, &id, 8)) continue;
                ULONGLONG sec = (ULONGLONG)r[40] << 24 | r[41] << 16 | r[42] << 8 | r[43], frac = (ULONGLONG)r[44] << 24 | r[45] << 16 | r[46] << 8 | r[47];
                if (sec < 0x80000000u) sec += 0x100000000ull;           // (after 2036)
                a->at = (sec + 9435484800ull) * 10000000ull + (frac * 10000000ull >> 32) + (t1 - t0) * 5000;      // 1900 -> 1601, and half the way there and back
                a->tick = t1; ok = 1;
            }
        }
        if (s != INVALID_SOCKET) closesocket(s);
        freeaddrinfo(res);
    }
    InterlockedExchange(&a->done, ok ? 1 : -1); return 0;
}
// Where time servers are blocked: the "Date:" line of a plain web answer (to the second).
static int WebTime(const char* host, const char* path, ULONGLONG* at, ULONGLONG* tick) {
    struct addrinfo hint, *res = NULL; memset(&hint, 0, sizeof hint); hint.ai_family = AF_INET; hint.ai_socktype = SOCK_STREAM; int ok = 0;
    if (getaddrinfo(host, "80", &hint, &res) || !res) return 0;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); DWORD ms = 4000; char b[4096]; int n = 0;
    if (s != INVALID_SOCKET && !connect(s, res->ai_addr, (int)res->ai_addrlen)) {
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof ms);
        int l = snprintf(b, sizeof b, "HEAD %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host); send(s, b, l, 0);
        for (;;) { int k = recv(s, b + n, (int)sizeof b - 1 - n, 0); if (k <= 0) break; n += k; b[n] = 0; if (strstr(b, "\r\n\r\n") || n > 4000) break; }
        *tick = GetTickCount64(); b[n] = 0; char* d = strstr(b, "\r\nDate: "); char mon[4] = ""; SYSTEMTIME st; memset(&st, 0, sizeof st); int day, y, h, m, sec;
        if (d && sscanf(d + 8, "%*3s, %d %3s %d %d:%d:%d", &day, mon, &y, &h, &m, &sec) == 6) {
            const char* names = "JanFebMarAprMayJunJulAugSepOctNovDec"; const char* f = strstr(names, mon); FILETIME ft;
            st.wYear = (WORD)y; st.wMonth = f ? (WORD)((f - names) / 3 + 1) : 0; st.wDay = (WORD)day; st.wHour = (WORD)h; st.wMinute = (WORD)m; st.wSecond = (WORD)sec;
            if (SystemTimeToFileTime(&st, &ft)) { *at = U(ft); ok = 1; }
        }
    }
    if (s != INVALID_SOCKET) closesocket(s);
    freeaddrinfo(res); return ok;
}
static LONGLONG Apart(ULONGLONG a, ULONGLONG ta, ULONGLONG b, ULONGLONG tb) { LONGLONG d = (LONGLONG)(a - ta * 10000) - (LONGLONG)(b - tb * 10000); return d < 0 ? -d : d; }
// Two time servers that agree, or the only one that answers in 2.5 seconds; two web answers that agree when there is none.
static int FindTime(void) {
    static const char* hosts[3] = { "time.windows.com", "time.cloudflare.com", "time.google.com" }; Ask* a = (Ask*)calloc(3, sizeof(Ask));      // (left to the threads)
    if (!a) return 0;
    for (int i = 0; i < 3; i++) { a[i].host = hosts[i]; HANDLE h = CreateThread(NULL, 0, AskTime, &a[i], 0, NULL); if (h) CloseHandle(h); else a[i].done = -1; }
    for (int t = 0; t < 2500; t += 10) {
        int over = 0; for (int i = 0; i < 3; i++) if (a[i].done) over++;
        for (int i = 0; i < 3; i++) for (int j = i + 1; j < 3; j++) if (a[i].done == 1 && a[j].done == 1 && Apart(a[i].at, a[i].tick, a[j].at, a[j].tick) < 50000000) { SetRight(a[i].at, a[i].tick, hosts[i]); return 1; }
        if (over == 3) break; Sleep(10);
    }
    int one = -1, n = 0; for (int i = 0; i < 3; i++) if (a[i].done == 1) { one = i; n++; }
    if (n == 1) { SetRight(a[one].at, a[one].tick, hosts[one]); return 1; }
    return 0;
}
static DWORD WINAPI KeepAsking(void* p) {
    (void)p; ULONGLONG a, ta, b, tb;
    for (int k = 0; !s_known && !s_done; k++) {
        if (k && FindTime()) break;
        if (WebTime("www.msftconnecttest.com", "/connecttest.txt", &a, &ta) && WebTime("www.gstatic.com", "/generate_204", &b, &tb) && Apart(a, ta, b, tb) < 600000000) { SetRight(a, ta, "the web"); break; }
        if (!k) Emit("{\"ev\":\"helper\",\"noclock\":true}");
        for (int t = 0; t < 60000 && !s_done; t += 200) Sleep(200);
    }
    return 0;
}
// The library reads the clock through one import: it gets LibraryTime instead.
static int GiveTime(HMODULE m) {
    BYTE* b = (BYTE*)m; IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!dir.VirtualAddress) return 0;
    for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(b + dir.VirtualAddress); d->Name; d++) {
        IMAGE_THUNK_DATA32* names = (IMAGE_THUNK_DATA32*)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk)); IMAGE_THUNK_DATA32* to = (IMAGE_THUNK_DATA32*)(b + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, to++) {
            if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG32 || strcmp((const char*)((IMAGE_IMPORT_BY_NAME*)(b + names->u1.AddressOfData))->Name, "GetSystemTimePreciseAsFileTime")) continue;
            DWORD old; if (!VirtualProtect(&to->u1.Function, 4, PAGE_READWRITE, &old)) return 0;
            s_pcClock = (time_t_)(ULONG_PTR)to->u1.Function; to->u1.Function = (DWORD)(ULONG_PTR)LibraryTime; VirtualProtect(&to->u1.Function, 4, old, &old); return 1;
        }
    }
    return 0;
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
                if (!s_started) {
                    if (s_pcClock && !s_noFix && !FindTime()) { HANDLE h = CreateThread(NULL, 0, KeepAsking, NULL, 0, NULL); if (h) CloseHandle(h); }
                    int r = n_start(buf); s_started = 1; char e[96]; snprintf(e, sizeof e, "{\"ev\":\"helper\",\"start\":%d}", r); Emit(e); }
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
    WSADATA ws; WSAStartup(MAKEWORD(2, 2), &ws);
    for (int i = 2; i < argc; i++) { if (!strncmp(argv[i], "test-clock=", 11)) s_testOff = (LONGLONG)atoi(argv[i] + 11) * 10000000; else if (!strcmp(argv[i], "test-nofix")) s_noFix = 1; }
    if (!GiveTime(m)) Emit("{\"ev\":\"helper\",\"noclock\":true}");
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
