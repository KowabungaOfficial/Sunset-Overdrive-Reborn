// P2P, the world list and invite codes over the internet.
//
// The work is done by a network library made for Iron Brigade Reborn (ibr_net.dll, same author, MIT): it publishes and
// finds games on public Nostr relays (the world list, invite codes) and connects two players' PCs through both routers
// (iroh: hole punching, UPnP, or a relay when nothing else gets through). It is a 32-bit library and this game is 64-bit,
// so it runs in a small program of its own, SunsetOverdriveReborn\p2p\sor_p2p.exe, which the mod starts the first time
// it is needed and talks to over pipes (one JSON object per line each way).
//
// The host publishes its game with the link's port (link.cpp) as the place players are let in: a joining player gets a
// local port from the library that leads there ("tunnel"), and the mod connects its link to it.
#include "common.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include "json.h"
#include <math.h>
#include <string>
#include <vector>

static CRITICAL_SECTION s_cs; static bool s_csInit = false;
static HANDLE s_in = nullptr, s_proc = nullptr;           // the helper's input, and the helper
static volatile LONG s_state = 0;                          // 0 not started, 1 starting, 2 running, -1 failed
static char s_node[96], s_external[64], s_relay[128], s_error[200];
static bool s_bootstrapped = false;
struct P2pGame { char peer[96]; std::string addrs; char name[64]; int players; int maxPlayers; char direct[64]; char version[16]; bool inWorld; int mm, mmState; char hostId[20]; char group[20]; DWORD seen; };
static std::vector<P2pGame> s_games;
static char s_searchId[16], s_inviteId[16], s_tunnelId[16];
static volatile LONG s_inviteResult = 0;                   // 0 waiting, 1 found, -1 not found
static P2pGame s_invite;
static volatile LONG s_tunnelPort = 0;                     // >0 the tunnel's local port, -1 failed
static char s_tunnelWhy[200]; static bool s_tunnelDirect = false;
static int s_seq = 0;
// The world list and invite codes live on public Nostr relays: any one of them that both the host and the joining player
// reach is enough. The library's own six (2.23) had gone down to two on some PCs: one no longer exists, others leave out
// an internet address for a month. So the mod names its own, tried one at a time from a PC (dev "relaytest": put a game
// there with one copy of the network program, find it with another).
static const char* const kListServers[] = {      // (all took a game and gave it back on 2026-12-29)
    "wss://relay.primal.net", "wss://offchain.pub", "wss://relay.snort.social", "wss://relay.nostr.net",
    "wss://purplerelay.com", "wss://nostr.data.haus", "wss://nostr-01.yakihonne.com" };
static const int kListN = (int)(sizeof kListServers / sizeof *kListServers);
// Games are found whatever their version, so a player hears "your friend has 2.25, you have 2.24" and not "no such game"
// (up to 2.23 the list and the codes were kept apart by version). Only a change to the list itself needs another name.
#define SOR_LIST_NAME "sunset-overdrive-reborn/games-1"
static volatile LONG s_listed = 0, s_listNo = 0, s_hostAt = 0;     // a server took this PC's game; how many said no; since when it is offered
static char s_listWhy[160];
#ifdef SOR_DEV
char g_p2pTest[96] = "";         // "p2ptest <words>": test-clock=<seconds>, test-nofix (sor_p2p.c), noservers
#endif
static DWORD s_searchAt = 0;          // the last search: games it did not find (ended, or gone from the relays) are not listed

static void Lock() { if (!s_csInit) { InitializeCriticalSection(&s_cs); s_csInit = true; } EnterCriticalSection(&s_cs); }
static void Unlock() { LeaveCriticalSection(&s_cs); }
static bool Send(const char* line) {
    if (!s_in) return false; DWORD w; size_t n = strlen(line);
    return WriteFile(s_in, line, (DWORD)n, &w, nullptr) && WriteFile(s_in, "\n", 1, &w, nullptr);
}
static void FromJson(const JVal& v, P2pGame& g) {
    memset(g.peer, 0, sizeof g.peer); strncpy(g.peer, v.S("peer"), sizeof g.peer - 1);
    JOut a; a.Raw("["); if (const JVal* ar = v.Get("addrs")) for (int i = 0, k = 0; i < ar->n; i++) if (ar->kids[i].type == JVal::Str) { if (k++) a.Raw(","); a.Str(ar->kids[i].str); } a.Raw("]");
    g.addrs = a.Text();
    const JVal* info = v.Get("info"); static JVal none;
    const JVal& in = info ? *info : none;
    snprintf(g.name, sizeof g.name, "%s", in.S("name", "?")); g.players = (int)in.N("players", 1); g.maxPlayers = (int)in.N("max", 4); snprintf(g.direct, sizeof g.direct, "%s", in.S("addr"));
    snprintf(g.version, sizeof g.version, "%s", in.S("v")); g.inWorld = in.B("world"); g.seen = GetTickCount();
    g.mm = (int)in.N("mm", 0); g.mmState = (int)in.N("st", 0); snprintf(g.hostId, sizeof g.hostId, "%s", in.S("id")); snprintf(g.group, sizeof g.group, "%s", in.S("grp"));
}
// ------------------------------------------------------------ the host's PC connects to the player (2.24)
// Between some PCs only one direction works: the player's router lets others in, the host's does not, and the way through
// a relay is blocked on one of the two networks. Then the player found the host's game and never reached it ("timed out"),
// while the host could join the player's game at once (issue #59). So a player who does not get through after a few seconds
// leaves a call on the list servers, under a name made from the host's network id, with where this PC is. The host looks
// for such calls while hosting and connects to the player; the link then runs over that connection, the same as ever:
// the player says hello, and the host checks the version and the invite code. Both try at once, which also opens most
// routers on both sides.
struct Call { char peer[96] = ""; char key[24] = ""; char id[16] = ""; char name[40] = ""; int tries = 0, state = 0; DWORD at = 0; };      // state 1 connecting, 2 there, 3 failed
static Call s_calls[16]; static int s_callNext = 0; static DWORD s_callLook = 0;
static char s_askPeer[96] = ""; static volatile LONG s_askIn = 0;          // the player: the host that was asked; the port its connection came in from
static void OnCall(const P2pGame& g, const char* key) {       // (locked)
    if (!*g.peer || !*key) return; Call* c = nullptr; for (Call& x : s_calls) if (!strcmp(x.peer, g.peer) && !strcmp(x.key, key)) c = &x;
    if (c && (c->state != 3 || c->tries >= 3)) return;
    if (!c) { c = &s_calls[s_callNext++ & 15]; *c = Call(); snprintf(c->peer, sizeof c->peer, "%s", g.peer); snprintf(c->key, sizeof c->key, "%s", key); snprintf(c->name, sizeof c->name, "%.39s", g.name); }
    c->state = 1; c->tries++; c->at = GetTickCount(); snprintf(c->id, sizeof c->id, "b%d", ++s_seq);
    Log("P2P: %s can't reach this PC and asks to be connected to: trying (%d)", c->name, c->tries);
    JOut j; j.Raw("{\"cmd\":\"join\",\"id\":"); j.Str(c->id); j.Raw(",\"peer\":"); j.Str(c->peer); j.Raw(",\"addrs\":"); j.Raw(g.addrs.empty() ? "[]" : g.addrs.c_str()); j.Raw(",\"target\":0}"); Send(j.Text());
}
static void CallWent(const char* id, int port, const char* why) {       // (locked)
    for (Call& c : s_calls) if (*c.id && !strcmp(c.id, id)) {
        if (port <= 0) { c.state = 3; Log("P2P: no way to %s's PC from here either: %s", c.name, why); if (c.tries >= 2) { extern void OverlayNotify(const char*); char t[200]; snprintf(t, sizeof t, "%s is trying to join, but no connection between your PCs gets through", c.name); OverlayNotify(t); } return; }
        c.state = 2; Log("P2P: connected to %s's PC: the link runs over this connection", c.name);
        CloseHandle(CreateThread(nullptr, 0, [](void* p) -> DWORD { extern void LinkAddPlayer(int port); LinkAddPlayer((int)(intptr_t)p); return 0; }, (void*)(intptr_t)port, 0, nullptr)); return; }
}
static void OnEvent(const char* line) {
    JVal v; if (!JsonParse(line, v)) return;
    const char* ev = v.S("ev");
    Lock();
    if (!strcmp(ev, "helper")) {
        if (v.Get("clock")) { double c = v.N("clock"); Log(fabs(c) < 5 ? "P2P: this PC's clock is right (%.1f s off, by %s)" : "P2P: this PC's clock is %.0f seconds off (by %s): online play goes by the right time, the clock itself is left alone", c, v.S("from")); }
        else if (v.Get("noclock")) Log("P2P: no time server answers: online play goes by this PC's clock for now");
        else if (v.Get("error")) { snprintf(s_error, sizeof s_error, "The mod's network program could not start: %s. Antivirus may be blocking the files in SunsetOverdriveReborn\\p2p.", v.S("error")); InterlockedExchange(&s_state, -1); Log("P2P: %s", v.S("error")); }
        else if (v.Get("start")) { if ((int)v.N("start") == 0) { InterlockedExchange(&s_state, 2); Log("P2P: network library started"); } else { snprintf(s_error, sizeof s_error, "The mod's network program could not start on this PC. Restart the game; if it stays, send the log."); InterlockedExchange(&s_state, -1); Log("P2P: the network library did not start"); } }
    }
    else if (!strcmp(ev, "started")) snprintf(s_node, sizeof s_node, "%s", v.S("peer"));
    else if (!strcmp(ev, "bootstrapped")) { s_bootstrapped = true; Log("P2P: connected to the world list (%d of %d relays)", (int)v.N("peers"), (int)v.N("relays")); }
    else if (!strcmp(ev, "relay_closed")) { *s_relay = 0; Log("P2P: the relay server is gone"); }
    else if (!strcmp(ev, "external")) { if (!*s_external) Log("P2P: this PC has an address on the internet that other players can try"); snprintf(s_external, sizeof s_external, "%s", v.S("addr")); char* c = strrchr(s_external, ':'); if (c) *c = 0; }
    else if (!strcmp(ev, "relay_listen")) { snprintf(s_relay, sizeof s_relay, "%s", v.S("addr")); Log("P2P: reachable through the relay server %s", s_relay); }
    else if (!strcmp(ev, "announced")) { InterlockedExchange(&s_listed, 1); Log(*s_askPeer ? "P2P: the call to the host is on the list servers" : "P2P: your game is on the list"); }
    else if (!strcmp(ev, "match") && !strcmp(v.S("search"), s_searchId)) {
        P2pGame g; FromJson(v, g); bool have = false;
        for (auto& x : s_games) if (!strcmp(x.peer, g.peer)) { x = g; have = true; }
        if (!have && s_games.size() < 64) s_games.push_back(g);
    }
    else if (!strcmp(ev, "invite_found") && !strcmp(v.S("search"), s_inviteId) && s_inviteId[0]) { FromJson(v, s_invite); s_inviteId[0] = 0; InterlockedExchange(&s_inviteResult, 1); }
    else if (!strcmp(ev, "invite_done") && !strcmp(v.S("search"), s_inviteId) && s_inviteId[0]) { s_inviteId[0] = 0; InterlockedExchange(&s_inviteResult, -1); }
    else if (!strcmp(ev, "invite_found") && !strncmp(v.S("search"), "c", 1)) { P2pGame g; FromJson(v, g); const JVal* in = v.Get("info"); OnCall(g, in ? in->S("call") : ""); }
    else if (!strcmp(ev, "tunnel") && !strncmp(v.S("id"), "b", 1)) CallWent(v.S("id"), (int)v.N("port"), "");
    else if (!strcmp(ev, "error") && !strncmp(v.S("id"), "b", 1)) CallWent(v.S("id"), 0, v.S("msg"));
    else if (!strcmp(ev, "tunnel_in") && *s_askPeer) { if (!strcmp(v.S("peer"), s_askPeer)) InterlockedExchange(&s_askIn, (LONG)v.N("local_port")); Log("P2P: %s", !strcmp(v.S("peer"), s_askPeer) ? "the host's PC connected to this one" : "someone else connected: ignored"); }
    else if (!strcmp(ev, "tunnel") && !strcmp(v.S("id"), s_tunnelId) && s_tunnelId[0]) { s_tunnelDirect = v.B("direct"); InterlockedExchange(&s_tunnelPort, (LONG)v.N("port")); Log("P2P: connected to the host (%s)", s_tunnelDirect ? "straight through both routers" : "through a relay"); }
    else if (!strcmp(ev, "holepunch")) Log("P2P: the connection to a player now goes %s", v.B("ok") ? "straight between the PCs" : "through a relay");
    else if (!strcmp(ev, "error")) { if (!strcmp(v.S("id"), s_tunnelId) && s_tunnelId[0]) { snprintf(s_tunnelWhy, sizeof s_tunnelWhy, "%s", v.S("msg")); InterlockedExchange(&s_tunnelPort, -1); } Log("P2P: %s", v.S("msg")); }
    else if (!strcmp(ev, "log")) { const char* m = v.S("msg");
        // (stray packets on the program's port, every few seconds on every PC, also with nobody joining: once is enough)
        static bool stray = false; bool isStray = strstr(m, "authentication failed") != nullptr; if (!isStray) Log("P2P: %s", m); else if (!stray) { stray = true; Log("P2P: stray packets on the network program's port (normal; not told again)"); }
        if (const char* no = strstr(m, "didn't take the match: ")) { InterlockedIncrement(&s_listNo); snprintf(s_listWhy, sizeof s_listWhy, "%s", no + 23); } }
    else if (!strcmp(ev, "tunnel_in")) Log("P2P: a player came in through P2P");
    Unlock();
    v.Free();
}
static DWORD WINAPI ReadThread(void* h) {
    HANDLE out = (HANDLE)h; static char buf[1 << 17]; size_t n = 0;
    for (;;) {
        DWORD got = 0; if (n >= sizeof buf - 1) n = 0;
        if (!ReadFile(out, buf + n, (DWORD)(sizeof buf - 1 - n), &got, nullptr) || !got) break;
        n += got; buf[n] = 0; char* nl;
        while ((nl = (char*)memchr(buf, '\n', n)) != nullptr) {
            *nl = 0; if (nl > buf && nl[-1] == '\r') nl[-1] = 0;
            if (buf[0]) OnEvent(buf);
            size_t used = (size_t)(nl - buf) + 1; memmove(buf, nl + 1, n - used); n -= used; buf[n] = 0;
        }
    }
    Log("P2P: the network program ended"); if (!*s_error) snprintf(s_error, sizeof s_error, "The mod's network program stopped (SunsetOverdriveReborn\\p2p\\sor_p2p.exe). Restart the game to use it again; antivirus may be stopping it.");
    InterlockedExchange(&s_state, -1); return 0;
}
// Starts the helper program (once). True when it is running or starting.
bool P2pStart() {
    if (s_state == 2 || s_state == 1) return true;
    if (s_state == -1 && s_proc) return false;
    char exe[MAX_PATH]; snprintf(exe, sizeof exe, "%s\\SunsetOverdriveReborn\\p2p\\sor_p2p.exe", ModDir());
    if (GetFileAttributesA(exe) == INVALID_FILE_ATTRIBUTES) { snprintf(s_error, sizeof s_error, "A file for online play is missing: SunsetOverdriveReborn\\p2p\\sor_p2p.exe. Antivirus may have taken it: put the mod's files back."); Log("P2P: sor_p2p.exe is missing: P2P, the world list and invite codes are not available"); InterlockedExchange(&s_state, -1); return false; }
    SECURITY_ATTRIBUTES sa = { sizeof sa, nullptr, TRUE };
    HANDLE inR, inW, outR, outW;
    if (!CreatePipe(&inR, &inW, &sa, 0)) return false;
    if (!CreatePipe(&outR, &outW, &sa, 0)) { CloseHandle(inR); CloseHandle(inW); return false; }
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    // the program gets these two pipes and nothing else of the game's (up to 2.23 also its sockets: the port a game was hosted
    // on stayed taken after it ended, and the next game went to the next port, 39751 for 39750)
    STARTUPINFOEXA si = {}; si.StartupInfo.cb = sizeof si; si.StartupInfo.dwFlags = STARTF_USESTDHANDLES; si.StartupInfo.hStdInput = inR; si.StartupInfo.hStdOutput = outW; si.StartupInfo.hStdError = outW;
    HANDLE give[2] = { inR, outW }; SIZE_T need = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &need); std::vector<char> attr(need + 16); si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)attr.data();
    bool only = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &need) && UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, give, sizeof give, nullptr, nullptr);
    if (!only) { si.StartupInfo.cb = sizeof(STARTUPINFOA); si.lpAttributeList = nullptr; }
    PROCESS_INFORMATION pi = {}; char cmd[MAX_PATH + 160]; snprintf(cmd, sizeof cmd, "\"%s\" %lu", exe, GetCurrentProcessId());
#ifdef SOR_DEV
    if (*g_p2pTest) { size_t l = strlen(cmd); snprintf(cmd + l, sizeof cmd - l, " %s", g_p2pTest); Log("dev: P2P test: %s", g_p2pTest); }
#endif
    char dir[MAX_PATH]; snprintf(dir, sizeof dir, "%s\\SunsetOverdriveReborn\\p2p", ModDir());
    BOOL ok = CreateProcessA(exe, cmd, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | (only ? EXTENDED_STARTUPINFO_PRESENT : 0), nullptr, dir, &si.StartupInfo, &pi);
    if (only) DeleteProcThreadAttributeList(si.lpAttributeList); CloseHandle(inR); CloseHandle(outW);
    if (!ok) { DWORD e = GetLastError(); snprintf(s_error, sizeof s_error, "The mod's network program could not start (error %lu). Antivirus may be blocking SunsetOverdriveReborn\\p2p\\sor_p2p.exe.", e); Log("P2P: the program could not start (error %lu)", e); CloseHandle(inW); CloseHandle(outR); InterlockedExchange(&s_state, -1); return false; }
    CloseHandle(pi.hThread); s_proc = pi.hProcess; s_in = inW;
    InterlockedExchange(&s_state, 1);
    CloseHandle(CreateThread(nullptr, 0, ReadThread, outR, 0, nullptr));
    JOut c; c.Raw("{\"version\":"); c.Str(SOR_LIST_NAME); c.Raw(",\"upnp\":true");
#ifdef SOR_DEV
    if (strstr(g_p2pTest, "norelay")) c.Raw(",\"relays\":[\"https://no-relay.invalid\"],\"lookup\":false,\"upnp\":false");     // no way through a relay (a network that blocks them)
    if (strstr(g_p2pTest, "private")) c.Raw(",\"allow_private\":true");                                    // this PC can be reached from outside, over its own network's address
#endif
    c.Raw(",\"list_relays\":[");
#ifdef SOR_DEV
    if (strstr(g_p2pTest, "noservers")) c.Str("wss://no-such-server.invalid"); else
#endif
    for (int i = 0; i < kListN; i++) { if (i) c.Raw(","); c.Str(kListServers[i]); }
    c.Raw("]}"); Send(c.Text());
    Log("P2P: network program started");
    return true;
}
int P2pState() { return s_state; }
const char* P2pError() { return s_error; }
bool P2pOnList() { return s_bootstrapped; }
const char* P2pExternal() { return s_external; }
static bool WaitRunning(int ms) { for (int t = 0; t < ms && s_state == 1; t += 50) Sleep(50); return s_state == 2; }

// Hosting (game thread, every second): is a player asking to be connected to?
void P2pCallsTick() {
    if (s_state != 2 || !*s_node || !s_bootstrapped) return; DWORD now = GetTickCount(); if (now - s_callLook < 7000) return; s_callLook = now;
    char id[16]; Lock(); snprintf(id, sizeof id, "c%d", ++s_seq); std::string secret = std::string("CALL") + s_node; Unlock();
    JOut j; j.Raw("{\"cmd\":\"find_invite\",\"id\":"); j.Str(id); j.Raw(",\"secret\":"); j.Str(secret.c_str()); j.Raw("}"); Send(j.Text());
}
static void CloseTunnel(const char* id) { JOut j; j.Raw("{\"cmd\":\"close_tunnel\",\"id\":"); j.Str(id); j.Raw("}"); Send(j.Text()); }
// Host: puts the game on the world list (public) and/or behind an invite code. info: a JSON object (name, players...).
void P2pHost(bool pub, const char* code, int linkPort, const char* info) {
    InterlockedExchange(&s_hostAt, (LONG)(GetTickCount() | 1));
    if (!P2pStart()) return;
    JOut j; j.Raw("{\"cmd\":\"host\",\"public\":"); j.Raw(pub ? "true" : "false"); j.Raw(",\"invite\":"); j.Str(code ? code : "");
    j.Raw(",\"game_port\":"); j.Num(linkPort); j.Raw(",\"info\":"); j.Raw(info && *info ? info : "{}"); j.Raw("}");
    std::string line = j.Text();
    CloseHandle(CreateThread(nullptr, 0, [](void* p) -> DWORD { std::string* l = (std::string*)p; if (WaitRunning(15000)) Send(l->c_str()); delete l; return 0; }, new std::string(line), 0, nullptr));
}
void P2pInfo(const char* info) { if (s_state != 2) return; JOut j; j.Raw("{\"cmd\":\"info\",\"info\":"); j.Raw(info && *info ? info : "{}"); j.Raw("}"); Send(j.Text()); }
// Hosting on the internet: can the others find this game? 0 not known yet, 1 yes, -1 no (why says why, for the host).
// A server takes it within a second or two; the library says so once, for the first one that does.
int P2pListed(char* why, size_t n) {
    if (s_listed) return 1; LONG at = s_hostAt; if (!at) return 0;
    if (s_state == -1) { snprintf(why, n, "%s", *s_error ? s_error : "The mod's network program is not running."); return -1; }
    if ((int)(GetTickCount() - (DWORD)at) < 25000) return 0;       // (at is odd: it can be 1 ms ahead)
    if (!s_bootstrapped) snprintf(why, n, "Your PC could not reach any of the game list servers. Check your internet connection and firewall.");
    else if (s_listNo) { Lock(); snprintf(why, n, "The game list servers did not take your game (%.60s).", s_listWhy); Unlock(); }
    else snprintf(why, n, "The game list servers did not answer.");
    return -1;
}
void P2pUnhost() { InterlockedExchange(&s_hostAt, 0); if (s_state == 2) { Lock(); for (Call& c : s_calls) { if (c.state == 1 || c.state == 2) CloseTunnel(c.id); c = Call(); } Unlock(); } if (s_state == 2) Send("{\"cmd\":\"unhost\"}"); }
// The world list: starts a search; P2pList gives what has been found so far.
void P2pSearch() {
    if (!P2pStart()) return;
    Lock(); snprintf(s_searchId, sizeof s_searchId, "s%d", ++s_seq); std::string id = s_searchId; s_searchAt = GetTickCount(); Unlock();
    CloseHandle(CreateThread(nullptr, 0, [](void* p) -> DWORD { std::string* id = (std::string*)p;
        if (WaitRunning(15000)) { JOut j; j.Raw("{\"cmd\":\"search\",\"id\":"); j.Str(id->c_str()); j.Raw("}"); Send(j.Text()); } delete id; return 0; }, new std::string(id), 0, nullptr));
}
int P2pList(WorldListItem* out, int max, char (*peers)[96]) {
    Lock(); int k = 0; DWORD now = GetTickCount();
    for (auto& g : s_games) { if (now - g.seen > 200000 || k >= max) continue;
        if (s_searchAt && now - s_searchAt > 8000 && (int)(g.seen - s_searchAt) < 0) continue;     // not found by the last search (its answers come within a few seconds)
        memset(&out[k], 0, sizeof out[k]); snprintf(out[k].ip, sizeof out[k].ip, "%s", g.direct); snprintf(out[k].name, sizeof out[k].name, "%s", g.name);
        out[k].players = g.players; out[k].maxPlayers = g.maxPlayers; out[k].inWorld = g.inWorld; snprintf(out[k].version, sizeof out[k].version, "%s", g.version);
        out[k].mm = g.mm; out[k].mmState = g.mmState; snprintf(out[k].hostId, sizeof out[k].hostId, "%s", g.hostId); snprintf(out[k].group, sizeof out[k].group, "%s", g.group);
        out[k].age = now - g.seen;
        if (peers) snprintf(peers[k], 96, "%s", g.peer); k++; }
    Unlock(); return k;
}
// Blocking calls for the join thread (online.cpp).
// An invite code: the host's P2P address. True when found; direct: the host's own internet address and port, if it has one.
bool P2pFindInvite(const char* code, char* peer, size_t pn, std::string* addrs, char* direct, size_t dn, char* name, size_t nn, char* version, size_t vn) {
    if (!P2pStart() || !WaitRunning(15000)) return false;
    Lock(); snprintf(s_inviteId, sizeof s_inviteId, "i%d", ++s_seq); InterlockedExchange(&s_inviteResult, 0); JOut j; j.Raw("{\"cmd\":\"find_invite\",\"id\":"); j.Str(s_inviteId); j.Raw(",\"secret\":"); j.Str(code); j.Raw("}"); Unlock();
    Send(j.Text());
    extern bool OnlineJoinCancelled(); for (int t = 0; t < 20000 && !s_inviteResult && !OnlineJoinCancelled(); t += 50) Sleep(50);
    if (s_inviteResult != 1) return false;
    Lock(); snprintf(peer, pn, "%s", s_invite.peer); *addrs = s_invite.addrs; snprintf(direct, dn, "%s", s_invite.direct); snprintf(name, nn, "%s", s_invite.name); snprintf(version, vn, "%s", s_invite.version); Unlock();
    return true;
}
// The host's addresses from the world list (by its P2P address), for joining from the list.
bool P2pGameOf(const char* peer, std::string* addrs, char* direct, size_t dn) {
    Lock(); bool ok = false; for (auto& g : s_games) if (!strcmp(g.peer, peer)) { *addrs = g.addrs; snprintf(direct, dn, "%s", g.direct); ok = true; } Unlock(); return ok;
}
// The way to the host's PC, for the join thread: this PC connects to it, and when that takes more than a few seconds the
// host's PC is asked to connect here as well. 1: a local port to connect the link to; 2: a socket the host is on; 0: neither.
static void StartTunnel(const char* peer, const std::string& addrs) {
    Lock(); snprintf(s_tunnelId, sizeof s_tunnelId, "t%d", ++s_seq); InterlockedExchange(&s_tunnelPort, 0); *s_tunnelWhy = 0;
    JOut j; j.Raw("{\"cmd\":\"join\",\"id\":"); j.Str(s_tunnelId); j.Raw(",\"peer\":"); j.Str(peer); j.Raw(",\"addrs\":"); j.Raw(addrs.empty() ? "[]" : addrs.c_str()); j.Raw(",\"target\":0}"); Unlock();
    Send(j.Text());
}
int P2pReach(const char* peer, const std::string& addrs, int* port, SOCKET* sock, char* why, size_t wn, void (*asking)()) {
    if (!P2pStart() || !WaitRunning(15000)) { snprintf(why, wn, "%s", *s_error ? s_error : "The mod's network program is not running."); return 0; }
    StartTunnel(peer, addrs); SOCKET l = INVALID_SOCKET; ULONGLONG t0 = GetTickCount64(), last = t0; int tries = 1, got = 0; bool asked = false;
    extern bool OnlineJoinCancelled(); while (!got && GetTickCount64() - t0 < 75000 && s_state == 2 && !OnlineJoinCancelled()) {
        Sleep(50); LONG p = s_tunnelPort; if (p > 0) { *port = (int)p; got = 1; break; }
        if (p < 0 && tries < 4 && GetTickCount64() - last > 9000 && GetTickCount64() - t0 < 50000) { tries++; last = GetTickCount64(); StartTunnel(peer, addrs); }      // (the host's own try may have opened the way)
        if (!asked && GetTickCount64() - t0 > 4000) {
            asked = true; l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int al = sizeof a;
            if (l == INVALID_SOCKET || bind(l, (sockaddr*)&a, sizeof a) || listen(l, 4) || getsockname(l, (sockaddr*)&a, &al)) { if (l != INVALID_SOCKET) closesocket(l); l = INVALID_SOCKET; continue; }
            u_long nb = 1; ioctlsocket(l, FIONBIO, &nb); Lock(); snprintf(s_askPeer, sizeof s_askPeer, "%s", peer); InterlockedExchange(&s_askIn, 0); Unlock();
            char key[24]; snprintf(key, sizeof key, "%08lx%04x", GetTickCount(), (unsigned)(++s_seq & 0xffff)); std::string secret = std::string("CALL") + peer;
            JOut j; j.Raw("{\"cmd\":\"host\",\"public\":false,\"invite\":"); j.Str(secret.c_str()); j.Raw(",\"game_port\":"); j.Num(ntohs(a.sin_port)); j.Raw(",\"info\":{\"name\":"); j.Str(PlayerDisplayName()); j.Raw(",\"call\":"); j.Str(key); j.Raw("}}"); Send(j.Text());
            Log("P2P: no way to the host's PC yet (relay server here: %s): asking it to connect to this one", *s_relay ? "yes" : "none"); if (asking) asking(); }
        if (l != INVALID_SOCKET && s_askIn) { sockaddr_in f = {}; int fl = sizeof f; SOCKET s = accept(l, (sockaddr*)&f, &fl);
            if (s != INVALID_SOCKET) { if (ntohs(f.sin_port) == (uint16_t)s_askIn) { *sock = s; got = 2; } else closesocket(s); } }
    }
    if (asked) { Lock(); *s_askPeer = 0; Unlock(); if (l != INVALID_SOCKET) closesocket(l); Send("{\"cmd\":\"unhost\"}"); }
    if (got != 1) CloseTunnel(s_tunnelId);
    if (!got) snprintf(why, wn, "%s", *s_tunnelWhy ? s_tunnelWhy : s_state != 2 && *s_error ? s_error : "timed out");
    return got;
}
bool P2pHasRelay() { return *s_relay != 0; }
bool P2pTunnelDirect() { return s_tunnelDirect; }
void P2pCloseTunnels() { if (s_state == 2 && *s_tunnelId) { JOut j; j.Raw("{\"cmd\":\"close_tunnel\",\"id\":"); j.Str(s_tunnelId); j.Raw("}"); Send(j.Text()); } }

#ifdef SOR_DEV
// dev "relaytest": every server in SunsetOverdriveReborn_relays.txt (one address a line) on its own: one copy of the
// network program puts a private game there, another one finds it by its code; four servers at a time.
struct Helper { HANDLE in = nullptr, out = nullptr, proc = nullptr; std::string buf, clock;
    bool Start(const char* relay, const char* more = "") { char exe[MAX_PATH], cmd[MAX_PATH + 96], dir[MAX_PATH]; snprintf(exe, sizeof exe, "%s\\SunsetOverdriveReborn\\p2p\\sor_p2p.exe", ModDir()); snprintf(dir, sizeof dir, "%s\\SunsetOverdriveReborn\\p2p", ModDir()); snprintf(cmd, sizeof cmd, "\"%s\" %lu %s", exe, GetCurrentProcessId(), more);
        static SRWLOCK one = SRWLOCK_INIT; AcquireSRWLockExclusive(&one); SECURITY_ATTRIBUTES sa = { sizeof sa, nullptr, TRUE }; HANDLE inR, outW; CreatePipe(&inR, &in, &sa, 0); CreatePipe(&out, &outW, &sa, 0); SetHandleInformation(in, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(out, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOA si = { sizeof si }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = outW; PROCESS_INFORMATION pi = {};
        BOOL ok = CreateProcessA(exe, cmd, nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir, &si, &pi); CloseHandle(inR); CloseHandle(outW); ReleaseSRWLockExclusive(&one); if (!ok) return false; CloseHandle(pi.hThread); proc = pi.hProcess;
        std::string l = "{\"version\":\"sor-relaytest\",\"upnp\":false,\"list_relays\":["; if (relay) l += std::string("\"") + relay + "\""; else for (int i = 0; i < kListN; i++) l += std::string(i ? ",\"" : "\"") + kListServers[i] + "\""; l += "]}"; Say(l.c_str()); return true; }
    void Say(const char* l) { DWORD w; WriteFile(in, l, (DWORD)strlen(l), &w, nullptr); WriteFile(in, "\n", 1, &w, nullptr); }
    // reads until a line has this in it (ms at most); what it says about the server is kept
    bool Until(const char* what, int ms, std::string* note) { ULONGLONG end = GetTickCount64() + ms; for (;;) { size_t e; while ((e = buf.find('\n')) != std::string::npos) { std::string l = buf.substr(0, e); buf.erase(0, e + 1); if (note && (l.find("unreachable") != std::string::npos || l.find("didn't take") != std::string::npos)) *note = l; if (l.find("\"clock\"") != std::string::npos) clock = l; if (l.find(what) != std::string::npos) return true; }
            DWORD n = 0; if (!PeekNamedPipe(out, nullptr, 0, nullptr, &n, nullptr)) return false; if (!n) { if (GetTickCount64() > end) return false; Sleep(20); continue; } char b[4096]; if (!ReadFile(out, b, sizeof b, &n, nullptr) || !n) return false; buf.append(b, n); } }
    void Stop() { if (in) CloseHandle(in); if (out) CloseHandle(out); if (proc) { WaitForSingleObject(proc, 4000); TerminateProcess(proc, 0); CloseHandle(proc); } }
};
static DWORD WINAPI RelayTestOne(void* p) {
    std::string url = *(std::string*)p; Helper a, b; std::string na, nb; ULONGLONG t0 = GetTickCount64(); if (!a.Start(url.c_str()) || !b.Start(url.c_str())) { Log("dev: relay %s: no network program", url.c_str()); return 0; }
    char code[16]; snprintf(code, sizeof code, "T%07u", (unsigned)(GetTickCount() * 2654435761u + url.size() * 7919) % 10000000); char l[200];
    snprintf(l, sizeof l, "{\"cmd\":\"host\",\"public\":false,\"invite\":\"%s\",\"game_port\":39999,\"info\":{\"name\":\"test\"}}", code); a.Say(l);
    bool took = a.Until("\"announced\"", 20000, &na); ULONGLONG t1 = GetTickCount64(); bool found = false; ULONGLONG t2 = t1;
    for (int k = 0; k < 2 && !found; k++) { snprintf(l, sizeof l, "{\"cmd\":\"find_invite\",\"id\":\"f%d\",\"secret\":\"%s\"}", k, code); t2 = GetTickCount64(); b.Say(l); found = b.Until("invite_found", 9000, &nb); }
    Log("dev: relay %-38s took the game: %s (%llu ms), found it: %s (%llu ms)  %.200s", url.c_str(), took ? "yes" : "NO", t1 - t0, found ? "yes" : "NO", GetTickCount64() - t2, na.empty() ? nb.c_str() : na.c_str());
    a.Stop(); b.Stop(); return 0;
}
// dev "clocktest": a game is hosted and looked for by its code with the PC's clocks wrong, without and with the right time.
struct ClockCase { const char* what; const char* host; const char* guest; };
static DWORD WINAPI ClockTestOne(void* p) {
    const ClockCase& c = *(const ClockCase*)p; Helper a, b; if (!a.Start(nullptr, c.host) || !b.Start(nullptr, c.guest)) return 0; char code[16]; snprintf(code, sizeof code, "C%07u", (unsigned)(GetTickCount() * 2654435761u + (unsigned)(uintptr_t)p * 7919) % 10000000); char l[200];
    snprintf(l, sizeof l, "{\"cmd\":\"host\",\"public\":false,\"invite\":\"%s\",\"game_port\":39999,\"info\":{\"name\":\"test\"}}", code); a.Say(l); std::string na, nb; bool took = a.Until("\"announced\"", 25000, &na), found = false; Sleep(1500);
    for (int k = 0; k < 2 && !found; k++) { snprintf(l, sizeof l, "{\"cmd\":\"find_invite\",\"id\":\"f%d\",\"secret\":\"%s\"}", k, code); b.Say(l); found = b.Until("invite_found", 10000, &nb); }
    Log("dev: clock test: %-52s listed: %-3s found: %-3s  host %s  guest %s  %.160s", c.what, took ? "yes" : "NO", found ? "yes" : "NO", a.clock.c_str(), b.clock.c_str(), na.empty() ? nb.c_str() : na.c_str()); a.Stop(); b.Stop(); return 0;
}
void DevClockTest() {
    static const ClockCase cs[] = { { "both clocks right", "", "" },
        { "host 10 min slow, 2.23 way", "test-clock=-600 test-nofix", "test-nofix" }, { "host 10 min slow, 2.24", "test-clock=-600", "" },
        { "host 4 min slow, 2.23 way", "test-clock=-240 test-nofix", "test-nofix" }, { "host 4 min slow, 2.24", "test-clock=-240", "" },
        { "friend 10 min fast, 2.23 way", "test-nofix", "test-clock=600 test-nofix" }, { "friend 10 min fast, 2.24", "", "test-clock=600" },
        { "host 20 min fast, 2.23 way", "test-clock=1200 test-nofix", "test-nofix" }, { "host 20 min fast, 2.24", "test-clock=1200", "" },
        { "friend 10 min slow, 2.23 way", "test-nofix", "test-clock=-600 test-nofix" }, { "friend 10 min slow, 2.24", "", "test-clock=-600" },
        { "host 3 years slow, 2.23 way", "test-clock=-94608000 test-nofix", "test-nofix" }, { "host 3 years slow, friend a day fast, 2.24", "test-clock=-94608000", "test-clock=86400" } };
    const int n = (int)(sizeof cs / sizeof *cs); Log("dev: clock test: %d cases", n);
    for (int k = 0; k < n; k += 4) { HANDLE t[4]; int m = 0; for (; m < 4 && k + m < n; m++) t[m] = CreateThread(nullptr, 0, ClockTestOne, (void*)&cs[k + m], 0, nullptr); WaitForMultipleObjects(m, t, TRUE, 90000); for (int j = 0; j < m; j++) CloseHandle(t[j]); }
    Log("dev: clock test: done");
}
void DevRelayTest() {
    char f[MAX_PATH]; snprintf(f, sizeof f, "%s\\SunsetOverdriveReborn_relays.txt", ModDir()); FILE* i = fopen(f, "rb"); if (!i) { Log("dev: no SunsetOverdriveReborn_relays.txt"); return; }
    static std::string urls[64]; int n = 0; char l[200]; while (n < 64 && fgets(l, sizeof l, i)) { l[strcspn(l, "\r\n ")] = 0; if (*l) urls[n++] = l; } fclose(i); Log("dev: relay test: %d servers", n);
    for (int k = 0; k < n; k += 4) { HANDLE t[4]; int m = 0; for (; m < 4 && k + m < n; m++) t[m] = CreateThread(nullptr, 0, RelayTestOne, &urls[k + m], 0, nullptr); WaitForMultipleObjects(m, t, TRUE, 60000); for (int j = 0; j < m; j++) CloseHandle(t[j]); }
    Log("dev: relay test: done");
}
#endif
