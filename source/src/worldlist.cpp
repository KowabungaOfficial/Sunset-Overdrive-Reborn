// The list of games: every copy that hosts a game says so on the local network (and over VPNs that pass broadcasts,
// such as ZeroTier or Radmin VPN) every two seconds, and every copy lists what it hears on the Multiplayer page, with a
// Join button for each. This is the mod's own small message on UDP port 59011, next to the game's own game search
// (which joins the first game it finds and cannot list them).
//
// Message: "SORGAME2|<host name>|<players>|<in the world 0/1>|<mod version>|<link port>|<invite code, if the game needs
// one>|<most players: 4 story co-op, 8 free roam>|<1: a matchmade Chaos Squad game>|<0: its lobby, 1: its match is on>|
// <the host's PlayerId>" (plain text, at most 200 bytes; 1.5 sent no most players, read as 4; before 2.13 no matchmaking fields).
// Joining goes through the link (link.cpp) to that port.
#include "common.h"
#include <winsock2.h>
#include <ws2tcpip.h>

static const u_short kPort = 59011;
struct WorldEntry { char ip[48]; char name[64]; int players; int maxPlayers; bool inWorld; char version[16]; int port; char code[16]; int mm, mmState; char hostId[20]; char group[20]; DWORD seen; };
static WorldEntry s_list[32]; static int s_n = 0;
static CRITICAL_SECTION s_cs; static bool s_started = false;
static SOCKET s_send = INVALID_SOCKET;

static DWORD WINAPI Listen(void*) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); if (s == INVALID_SOCKET) return 0;
    BOOL on = TRUE; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof on);    // two copies on one PC both hear it
    sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(kPort); a.sin_addr.s_addr = INADDR_ANY;
    if (bind(s, (sockaddr*)&a, sizeof a)) { Log("Game list: could not listen on UDP port %d", kPort); closesocket(s); return 0; }
    Log("Game list: listening for games on UDP port %d", kPort);
    char buf[256];
    for (;;) {
        sockaddr_in from; int fl = sizeof from;
        int n = recvfrom(s, buf, sizeof buf - 1, 0, (sockaddr*)&from, &fl);
        if (n <= 0) { Sleep(200); continue; }
        buf[n] = 0; if (strncmp(buf, "SORGAME2|", 9)) continue;
        WorldEntry e = {}; char* f[12] = {}; int k = 0; for (char* p = buf; p && k < 12; k++) { f[k] = p; p = strchr(p, '|'); if (p) *p++ = 0; }
        if (k < 6) continue;
        e.port = atoi(f[5]); if (k > 6 && f[6]) strncpy(e.code, f[6], sizeof e.code - 1); e.maxPlayers = k > 7 && f[7] ? atoi(f[7]) : 4;
        if (k > 9) { e.mm = atoi(f[8]); e.mmState = atoi(f[9]); } if (k > 10 && f[10]) strncpy(e.hostId, f[10], sizeof e.hostId - 1);
        if (k > 11 && f[11]) strncpy(e.group, f[11], sizeof e.group - 1);
        inet_ntop(AF_INET, &from.sin_addr, e.ip, sizeof e.ip);
        strncpy(e.name, f[1], sizeof e.name - 1); e.players = atoi(f[2]); e.inWorld = atoi(f[3]) != 0; strncpy(e.version, f[4], sizeof e.version - 1);
        e.seen = GetTickCount();
        EnterCriticalSection(&s_cs);
        int i = 0; for (; i < s_n; i++) if (!strcmp(s_list[i].ip, e.ip) && !strcmp(s_list[i].name, e.name)) break;
        bool fresh = i == s_n || GetTickCount() - s_list[i].seen > 6000;
        if (i == s_n && s_n < 32) s_n++;
        if (i < s_n) s_list[i] = e;
        LeaveCriticalSection(&s_cs);
        if (fresh) Log("Game list: found \"%s\" at %s (%d player(s))", e.name, e.ip, e.players);
    }
}
static volatile LONG s_hosting = 0, s_players = 0, s_inWorld = 0, s_port = 0, s_max = 4, s_mm = 0, s_mmState = 0; static char s_code[16];
void WorldListSetMm(int mm, int state) { InterlockedExchange(&s_mm, mm); InterlockedExchange(&s_mmState, state); }
static DWORD WINAPI Announce(void*) {
    for (;; Sleep(2000)) {
        if (!s_hosting || s_send == INVALID_SOCKET) continue;
        char name[64]; snprintf(name, sizeof name, "%s", PlayerDisplayName());
        for (char* p = name; *p; p++) if (*p == '|') *p = ' ';
        extern const char* MmGroup();
        char msg[260]; int n = snprintf(msg, sizeof msg, "SORGAME2|%s|%d|%d|%s|%d|%s|%d|%d|%d|%s|%s", name, (int)s_players, s_inWorld ? 1 : 0, SOR_SAYS_VERSION, (int)s_port, s_code, (int)s_max, (int)s_mm, (int)s_mmState, cfg.playerId, MmGroup());
        sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(kPort);
        a.sin_addr.s_addr = INADDR_BROADCAST; sendto(s_send, msg, n, 0, (sockaddr*)&a, sizeof a);
        // each network card's own broadcast address too (VPN adapters do not always pass 255.255.255.255)
        char host[256]; addrinfo hint = {}, *res = nullptr; hint.ai_family = AF_INET;
        if (!gethostname(host, sizeof host) && !getaddrinfo(host, nullptr, &hint, &res)) {
            for (addrinfo* r = res; r; r = r->ai_next) {
                sockaddr_in b = *(sockaddr_in*)r->ai_addr; b.sin_port = htons(kPort);
                b.sin_addr.s_addr |= htonl(0x000000ff);     // the /24 broadcast address, the usual home network size
                sendto(s_send, msg, n, 0, (sockaddr*)&b, sizeof b);
            }
            freeaddrinfo(res);
        }
    }
}
static void Start() {
    if (s_started) return; s_started = true;
    InitializeCriticalSection(&s_cs);
    WSADATA w; WSAStartup(MAKEWORD(2, 2), &w);
    s_send = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_send != INVALID_SOCKET) { BOOL on = TRUE; setsockopt(s_send, SOL_SOCKET, SO_BROADCAST, (const char*)&on, sizeof on); }
    CloseHandle(CreateThread(nullptr, 0, Listen, nullptr, 0, nullptr));
    CloseHandle(CreateThread(nullptr, 0, Announce, nullptr, 0, nullptr));
}
void WorldListStart() { Start(); }

// Called every game tick with what the Announce thread says while this copy hosts.
void WorldListTick(bool hosting, int players, bool inWorld, int port, const char* code) {
    extern int LinkMaxPlayers(); InterlockedExchange(&s_max, LinkMaxPlayers());
    Start(); InterlockedExchange(&s_hosting, hosting && port > 0); InterlockedExchange(&s_players, players); InterlockedExchange(&s_inWorld, inWorld); InterlockedExchange(&s_port, port);
    snprintf(s_code, sizeof s_code, "%s", code ? code : "");
}
// The games heard in the last six seconds (this PC's own game included, marked by its address).
int WorldListGet(WorldListItem* out, int max) {
    if (!s_started) return 0;
    int k = 0; DWORD now = GetTickCount();
    EnterCriticalSection(&s_cs);
    for (int i = 0; i < s_n && k < max; i++) if (now - s_list[i].seen < 6000) {
        strncpy(out[k].ip, s_list[i].ip, sizeof out[k].ip); strncpy(out[k].name, s_list[i].name, sizeof out[k].name);
        out[k].players = s_list[i].players; out[k].maxPlayers = s_list[i].maxPlayers; out[k].inWorld = s_list[i].inWorld; strncpy(out[k].version, s_list[i].version, sizeof out[k].version);
        out[k].port = s_list[i].port; snprintf(out[k].code, sizeof out[k].code, "%s", s_list[i].code); out[k].peer[0] = 0; out[k].lan = true; out[k].age = now - s_list[i].seen;
        out[k].mm = s_list[i].mm; out[k].mmState = s_list[i].mmState; snprintf(out[k].hostId, sizeof out[k].hostId, "%s", s_list[i].hostId); snprintf(out[k].group, sizeof out[k].group, "%s", s_list[i].group); k++;
    }
    LeaveCriticalSection(&s_cs);
    return k;
}
