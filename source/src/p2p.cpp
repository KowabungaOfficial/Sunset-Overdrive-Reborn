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
#include "json.h"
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
static void OnEvent(const char* line) {
    JVal v; if (!JsonParse(line, v)) return;
    const char* ev = v.S("ev");
    Lock();
    if (!strcmp(ev, "helper")) {
        if (v.Get("error")) { snprintf(s_error, sizeof s_error, "%s", v.S("error")); InterlockedExchange(&s_state, -1); Log("P2P: %s", s_error); }
        else if (v.Get("start")) { if ((int)v.N("start") == 0) { InterlockedExchange(&s_state, 2); Log("P2P: network library started"); } else { InterlockedExchange(&s_state, -1); Log("P2P: the network library did not start"); } }
    }
    else if (!strcmp(ev, "started")) snprintf(s_node, sizeof s_node, "%s", v.S("peer"));
    else if (!strcmp(ev, "bootstrapped")) { s_bootstrapped = true; Log("P2P: connected to the world list (%d of %d relays)", (int)v.N("peers"), (int)v.N("relays")); }
    else if (!strcmp(ev, "external")) { snprintf(s_external, sizeof s_external, "%s", v.S("addr")); char* c = strrchr(s_external, ':'); if (c) *c = 0; }
    else if (!strcmp(ev, "relay_listen")) snprintf(s_relay, sizeof s_relay, "%s", v.S("addr"));
    else if (!strcmp(ev, "announced")) Log("P2P: your game is on the list");
    else if (!strcmp(ev, "match") && !strcmp(v.S("search"), s_searchId)) {
        P2pGame g; FromJson(v, g); bool have = false;
        for (auto& x : s_games) if (!strcmp(x.peer, g.peer)) { x = g; have = true; }
        if (!have && s_games.size() < 64) s_games.push_back(g);
    }
    else if (!strcmp(ev, "invite_found") && !strcmp(v.S("search"), s_inviteId) && s_inviteId[0]) { FromJson(v, s_invite); s_inviteId[0] = 0; InterlockedExchange(&s_inviteResult, 1); }
    else if (!strcmp(ev, "invite_done") && !strcmp(v.S("search"), s_inviteId) && s_inviteId[0]) { s_inviteId[0] = 0; InterlockedExchange(&s_inviteResult, -1); }
    else if (!strcmp(ev, "tunnel") && !strcmp(v.S("id"), s_tunnelId) && s_tunnelId[0]) { s_tunnelDirect = v.B("direct"); InterlockedExchange(&s_tunnelPort, (LONG)v.N("port")); Log("P2P: connected to the host (%s)", s_tunnelDirect ? "straight through both routers" : "through a relay"); }
    else if (!strcmp(ev, "holepunch")) Log("P2P: the connection to a player now goes %s", v.B("ok") ? "straight between the PCs" : "through a relay");
    else if (!strcmp(ev, "error")) { if (!strcmp(v.S("id"), s_tunnelId) && s_tunnelId[0]) { snprintf(s_tunnelWhy, sizeof s_tunnelWhy, "%s", v.S("msg")); InterlockedExchange(&s_tunnelPort, -1); } Log("P2P: %s", v.S("msg")); }
    else if (!strcmp(ev, "log")) Log("P2P: %s", v.S("msg"));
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
    Log("P2P: the network program ended"); InterlockedExchange(&s_state, -1); return 0;
}
// Starts the helper program (once). True when it is running or starting.
bool P2pStart() {
    if (s_state == 2 || s_state == 1) return true;
    if (s_state == -1 && s_proc) return false;
    char exe[MAX_PATH]; snprintf(exe, sizeof exe, "%s\\SunsetOverdriveReborn\\p2p\\sor_p2p.exe", ModDir());
    if (GetFileAttributesA(exe) == INVALID_FILE_ATTRIBUTES) { snprintf(s_error, sizeof s_error, "SunsetOverdriveReborn\\p2p\\sor_p2p.exe is missing"); Log("P2P: %s: P2P, the world list and invite codes are not available", s_error); InterlockedExchange(&s_state, -1); return false; }
    SECURITY_ATTRIBUTES sa = { sizeof sa, nullptr, TRUE };
    HANDLE inR, inW, outR, outW;
    if (!CreatePipe(&inR, &inW, &sa, 0)) return false;
    if (!CreatePipe(&outR, &outW, &sa, 0)) { CloseHandle(inR); CloseHandle(inW); return false; }
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si = { sizeof si }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = outW;
    PROCESS_INFORMATION pi = {}; char cmd[MAX_PATH + 32]; snprintf(cmd, sizeof cmd, "\"%s\" %lu", exe, GetCurrentProcessId());
    char dir[MAX_PATH]; snprintf(dir, sizeof dir, "%s\\SunsetOverdriveReborn\\p2p", ModDir());
    BOOL ok = CreateProcessA(exe, cmd, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, dir, &si, &pi);
    CloseHandle(inR); CloseHandle(outW);
    if (!ok) { snprintf(s_error, sizeof s_error, "the P2P program could not start (error %lu)", GetLastError()); Log("P2P: %s", s_error); CloseHandle(inW); CloseHandle(outR); InterlockedExchange(&s_state, -1); return false; }
    CloseHandle(pi.hThread); s_proc = pi.hProcess; s_in = inW;
    InterlockedExchange(&s_state, 1);
    CloseHandle(CreateThread(nullptr, 0, ReadThread, outR, 0, nullptr));
    JOut c; c.Raw("{\"version\":"); c.Str("sunset-overdrive-reborn/" SOR_VERSION); c.Raw(",\"upnp\":true}");
    Send(c.Text());
    Log("P2P: network program started");
    return true;
}
int P2pState() { return s_state; }
const char* P2pError() { return s_error; }
bool P2pOnList() { return s_bootstrapped; }
const char* P2pExternal() { return s_external; }
static bool WaitRunning(int ms) { for (int t = 0; t < ms && s_state == 1; t += 50) Sleep(50); return s_state == 2; }

// Host: puts the game on the world list (public) and/or behind an invite code. info: a JSON object (name, players...).
void P2pHost(bool pub, const char* code, int linkPort, const char* info) {
    if (!P2pStart()) return;
    JOut j; j.Raw("{\"cmd\":\"host\",\"public\":"); j.Raw(pub ? "true" : "false"); j.Raw(",\"invite\":"); j.Str(code ? code : "");
    j.Raw(",\"game_port\":"); j.Num(linkPort); j.Raw(",\"info\":"); j.Raw(info && *info ? info : "{}"); j.Raw("}");
    std::string line = j.Text();
    CloseHandle(CreateThread(nullptr, 0, [](void* p) -> DWORD { std::string* l = (std::string*)p; if (WaitRunning(15000)) Send(l->c_str()); delete l; return 0; }, new std::string(line), 0, nullptr));
}
void P2pInfo(const char* info) { if (s_state != 2) return; JOut j; j.Raw("{\"cmd\":\"info\",\"info\":"); j.Raw(info && *info ? info : "{}"); j.Raw("}"); Send(j.Text()); }
void P2pUnhost() { if (s_state == 2) Send("{\"cmd\":\"unhost\"}"); }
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
bool P2pFindInvite(const char* code, char* peer, size_t pn, std::string* addrs, char* direct, size_t dn, char* name, size_t nn) {
    if (!P2pStart() || !WaitRunning(15000)) return false;
    Lock(); snprintf(s_inviteId, sizeof s_inviteId, "i%d", ++s_seq); InterlockedExchange(&s_inviteResult, 0); JOut j; j.Raw("{\"cmd\":\"find_invite\",\"id\":"); j.Str(s_inviteId); j.Raw(",\"secret\":"); j.Str(code); j.Raw("}"); Unlock();
    Send(j.Text());
    for (int t = 0; t < 20000 && !s_inviteResult; t += 50) Sleep(50);
    if (s_inviteResult != 1) return false;
    Lock(); snprintf(peer, pn, "%s", s_invite.peer); *addrs = s_invite.addrs; snprintf(direct, dn, "%s", s_invite.direct); snprintf(name, nn, "%s", s_invite.name); Unlock();
    return true;
}
// The host's addresses from the world list (by its P2P address), for joining from the list.
bool P2pGameOf(const char* peer, std::string* addrs, char* direct, size_t dn) {
    Lock(); bool ok = false; for (auto& g : s_games) if (!strcmp(g.peer, peer)) { *addrs = g.addrs; snprintf(direct, dn, "%s", g.direct); ok = true; } Unlock(); return ok;
}
// A tunnel to the host: the local port to connect the link to (0 on failure, why says why).
int P2pTunnel(const char* peer, const std::string& addrs, char* why, size_t wn) {
    if (!P2pStart() || !WaitRunning(15000)) { snprintf(why, wn, "%s", *s_error ? s_error : "the P2P program is not running"); return 0; }
    Lock(); snprintf(s_tunnelId, sizeof s_tunnelId, "t%d", ++s_seq); InterlockedExchange(&s_tunnelPort, 0); *s_tunnelWhy = 0;
    JOut j; j.Raw("{\"cmd\":\"join\",\"id\":"); j.Str(s_tunnelId); j.Raw(",\"peer\":"); j.Str(peer); j.Raw(",\"addrs\":"); j.Raw(addrs.empty() ? "[]" : addrs.c_str()); j.Raw(",\"target\":0}"); Unlock();
    Send(j.Text());
    for (int t = 0; t < 40000 && !s_tunnelPort; t += 50) Sleep(50);
    int p = s_tunnelPort; if (p <= 0) { snprintf(why, wn, "%s", *s_tunnelWhy ? s_tunnelWhy : "the host could not be reached"); return 0; }
    return p;
}
bool P2pTunnelDirect() { return s_tunnelDirect; }
void P2pCloseTunnels() { if (s_state == 2 && *s_tunnelId) { JOut j; j.Raw("{\"cmd\":\"close_tunnel\",\"id\":"); j.Str(s_tunnelId); j.Raw("}"); Send(j.Text()); } }
