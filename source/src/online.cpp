// Playing together: the game's own session layer, driven by the mod (experimental).
//
// What the PC build has (see CHAOS-SQUAD-NOTES.md): GameNet (0x3c46358, its state at 0x3c46360) wraps one Net::Session.
// Joining a room is GameSession::JoinRoom (0x12a58f0) = CreateSession (0x12a5d50) + Session::Join (vtable +0xb8).
// Session::Host (vtable +0xb0) is still in SessionLan, but nothing in the PC build calls it. Here the mod calls it,
// the same way JoinRoom calls Join, so a PC can create a room that RoomListLan answers searches for.
#include "common.h"
#include "MinHook.h"
#include <winsock2.h>
#include <ws2tcpip.h>

static uint8_t* Base() { return (uint8_t*)g_exe; }
template <class T> static T At(uint32_t rva) { return (T)(Base() + rva); }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}

static const uint32_t kGameNet = 0x3c46358, kGameNetState = 0x3c46360, kGameNetTimer = 0x3c46364;
static const uint32_t kDescInit = 0x18f3eb0, kCreateSession = 0x12a5d50, kJoinDone = 0x5526b0, kIsHost = 0x12a5f60;
static const uint32_t kCsMgr = 0x5a1c00, kCsSearch = 0x5a2560, kGameMode = 0x12aa140, kRoomList = 0x4336818;
static bool s_ok = false;

extern volatile long g_netCalls[8]; extern volatile long s_traceLeft;
static void Info(void*) {
    Log("net: calls send %ld recv %ld recvfrom %ld WSASend %ld WSARecv %ld WSASendTo %ld WSARecvFrom %ld, trace left %ld", g_netCalls[0], g_netCalls[1], g_netCalls[2], g_netCalls[3], g_netCalls[4], g_netCalls[5], g_netCalls[6], s_traceLeft);
    uint8_t* gs = *At<uint8_t**>(kGameNet); int st = *At<int*>(kGameNetState);
    uint8_t* sess = gs ? *(uint8_t**)(gs + 8) : nullptr;
    uint8_t* cs = ((uint8_t* (*)())At<void*>(kCsMgr))();
    uint8_t* rl = *At<uint8_t**>(kRoomList);
    Log("net: GameNet %p state %d (+3c %d +3d %d), session %p flags %x members %u local %u, host %d, mode %d, CS state %d results %d, room list %p rooms %d socket %lld",
        gs, st, gs ? gs[0x3c] : -1, gs ? gs[0x3d] : -1, sess, sess ? *(uint32_t*)(sess + 0x5a8c) : 0, sess ? *(uint32_t*)(sess + 0x5a88) : 0, sess ? *(uint32_t*)(sess + 0x5778) : 0,
        gs ? ((bool (*)(void*))At<void*>(kIsHost))(gs) : 0, ((int (*)())At<void*>(kGameMode))(), cs ? cs[0x10a0] : -1, cs ? *(int*)(cs + 0x1094) : -1,
        rl, rl ? *(int*)(rl + 0x1238) : -1, rl ? *(long long*)(rl + 0x1240) : 0);
    if (cs && *(int*)(cs + 0x1094) > 0) Log("net: first result: activity %d, props %d %d %d %d %d %d %d %d, lan %d", *(int*)(cs + 0x10 + 0xac),
        *(int*)(cs + 0x94), *(int*)(cs + 0x98), *(int*)(cs + 0x9c), *(int*)(cs + 0xa0), *(int*)(cs + 0xa4), *(int*)(cs + 0xa8), *(int*)(cs + 0xac), *(int*)(cs + 0xb0), cs[0x10 + 0xb0]);
    if (sess) { uint8_t* cm = sess + 0x58; char line[512] = ""; size_t k = 0;   // connection manager: 16 connections of 0x568 bytes
        for (int i = 0; i < 16; i++) { uint8_t* c = cm + 8 + i * 0x568; uint16_t f = *(uint16_t*)(c + 0x560); if (f && k < sizeof line - 40) k += snprintf(line + k, sizeof line - k, " [%d] flags %03x socket %lld", i, f, *(long long*)(c + 0x548)); }
        Log("net: connections (%d):%s", *(int*)(cm + 0x5688), *line ? line : " none"); }
    if (sess) { uint8_t* d = sess + 0x5a94; Log("net: our room: activity %d, props %d %d %d %d %d %d %d %d", *(int*)(d + 0xac),
        *(int*)(d + 0x84), *(int*)(d + 0x88), *(int*)(d + 0x8c), *(int*)(d + 0x90), *(int*)(d + 0x94), *(int*)(d + 0x98), *(int*)(d + 0x9c), *(int*)(d + 0xa0)); }
}
// Leaving the offline session the way the Chaos Squad join does (0x5a22ac): a transition request (type 0x25) to the
// game flow manager (0x42ac0f0) through 0x18852b0, the "leaving" flag at 0x42acb30, then GameNet teardown (0x552170),
// then wait until the world is unloaded (0x125f3e0 on 0x4203580) before creating the room.
static const uint32_t kFlow = 0x42ac0f0, kFlowRequest = 0x18852b0, kLeaving = 0x42acb30, kTeardown = 0x552170;
static const uint32_t kWorld = 0x4203580, kWorldIdle = 0x125f3e0, kEmptyStr = 0x2bbccb1;
static int s_hostWait = 0;
static bool s_hosting = false;   // this PC started the session (never a guest)
static bool s_stayInWorld = false;   // "hostworld": keep the loaded world (no trip back to the title screen)
static void HostNow(void*);
static void HostWhenReady(void*) {
    void* w = *At<void**>(kWorld);
    bool idle = w && ((bool (*)(void*))At<void*>(kWorldIdle))(w);
    if (*At<int*>(kGameNetState) == 0 && (idle || s_stayInWorld)) { Log("net: offline session closed after %d ticks", s_hostWait); HostNow(nullptr); return; }
    if (++s_hostWait % 60 == 0) Log("net: waiting (state %d, world idle %d)", *At<int*>(kGameNetState), idle);
    if (s_hostWait < 1800) RunOnGameThread(HostWhenReady, nullptr); else Log("net: gave up waiting");
}
static void Host(void*) {
    uint8_t* gs = *At<uint8_t**>(kGameNet); if (!gs) { Log("net: no GameNet"); return; }
    int st = *At<int*>(kGameNetState);
    if (st == 0) { HostNow(nullptr); return; }
    if (st != 9) { Log("net: GameNet is busy (state %d)", st); return; }
    if (s_stayInWorld) {
        ((void (*)())At<void*>(kTeardown))();
        Log("net: offline session closed in place (state now %d)", *At<int*>(kGameNetState));
        s_hostWait = 0; RunOnGameThread(HostWhenReady, nullptr); return;
    }
    alignas(16) static uint8_t req[0x60]; memset(req, 0, sizeof req);
    *(const char**)(req + 0) = *(const char**)(req + 8) = At<const char*>(kEmptyStr);
    *(int64_t*)(req + 0x10) = -1; *(int*)(req + 0x24) = 0x25;
    *At<uint8_t*>(kLeaving) = 1;
    ((void (*)(void*, void*))At<void*>(kFlowRequest))(At<void*>(kFlow), req);
    ((void (*)())At<void*>(kTeardown))();
    Log("net: leaving the offline session (state now %d)", *At<int*>(kGameNetState));
    s_hostWait = 0; RunOnGameThread(HostWhenReady, nullptr);
}
static void HostNow(void*) {
    uint8_t* gs = *At<uint8_t**>(kGameNet); s_hosting = true;
    alignas(16) static uint8_t desc[0x100]; memset(desc, 0, sizeof desc);
    ((void (*)(void*))At<void*>(kDescInit))(desc);
    desc[0xb0] = 1;                                                     // a LAN room
    *(int*)(desc + 0xac) = 1;                                           // activity 1 (Chaos Squad picks types 1-4 without DLC checks)
    bool ok = ((bool (*)(void*, int))At<void*>(kCreateSession))(gs, 1);
    uint8_t* sess = *(uint8_t**)(gs + 8);
    Log("net: create session -> %d (%p)", ok, sess);
    if (!ok || !sess) return;
    typedef bool (*HostFn)(void*, void*); bool h = (*(HostFn**)sess)[0xb0 / 8](sess, desc);
    Log("net: Session::Host -> %d, flags %x", h, *(uint32_t*)(sess + 0x5a8c));
    if (!h) return;
    *(void**)(gs + 0x10) = At<void*>(kJoinDone); *(uint16_t*)(gs + 0x3c) = 0x101;
    *At<float*>(kGameNetTimer) = 45.0f; *At<int*>(kGameNetState) = 1;
    Info(nullptr);
}
bool InWorld();
static int s_searchTry = 0;
static void Search(void*) {
    uint8_t* cs = ((uint8_t* (*)())At<void*>(kCsMgr))();
    // The game only allows a search once its front end has set "ready for online play" (world object +0x18359). A copy with
    // no save of its own (a friend who has not played yet, or a second copy on the same PC) never sets it at the main menu.
    if (s_searchTry == 30 && !InWorld()) {
        uint8_t* w = *At<uint8_t**>(kWorld);
        if (w && !w[0x18359] && *(int*)(w + 0x9520) <= 0 && *(int*)(w + 0xd3a8) <= 0) { w[0x18359] = 1; Log("net: the main menu is not marked ready for online play; marking it"); }
    }
    bool ok = ((bool (*)(void*, int, uint8_t, uint8_t))At<void*>(kCsSearch))(cs, 1, 1, 1);
    if (!ok && ++s_searchTry < 3600) { if (s_searchTry % 120 == 1) Log("net: Chaos Squad search not possible yet (CS state %d), retrying", cs[0x10a0]); RunOnGameThread(Search, nullptr); return; }
    Log("net: Chaos Squad search -> %d (after %d tries)", ok, s_searchTry); s_searchTry = 0;
}
// ------------------------------------------------------------ what the Multiplayer page uses
bool InWorld();
bool NetSetPeer(const char* host);
const char* NetLocalIp();
static const uint32_t kHostLocal = 0x552b60;
OnlineInfo OnlineGetInfo() {
    OnlineInfo o = {}; o.ready = s_ok; o.inWorld = InWorld(); if (!s_ok) return o;
    uint8_t* gs = *At<uint8_t**>(kGameNet); int st = *At<int*>(kGameNetState);
    uint8_t* cs = ((uint8_t* (*)())At<void*>(kCsMgr))(); int css = cs ? cs[0x10a0] : 0;
    uint8_t* sess = gs ? *(uint8_t**)(gs + 8) : nullptr;
    bool online = gs && sess && gs[0x3d];
    if (online && st == 9) { o.members = *(uint32_t*)(sess + 0x5a88); o.phase = ((bool (*)(void*))At<void*>(kIsHost))(gs) ? 1 : 4; }
    else if (st >= 1 && st <= 8 || (css >= 2 && css <= 6) || s_hostWait) o.phase = 3;
    else if (css == 1 || s_searchTry) o.phase = 2;
    return o;
}
void OnlineHost() { s_stayInWorld = false; if (s_ok) RunOnGameThread(Host, nullptr); }
// Every game tick: a player who is joining or has joined someone else's game is a guest (their saves are kept apart);
// they stop being one once they are back at the main menu with no online game.
void SavesSetGuest(bool on); bool SavesGuest();
void OnlineTick() {
    if (!s_ok) return;
    uint8_t* gs = *At<uint8_t**>(kGameNet); if (!gs) return;
    int st = *At<int*>(kGameNetState); uint8_t* cs = ((uint8_t* (*)())At<void*>(kCsMgr))(); int css = cs ? cs[0x10a0] : 0;
    uint8_t* sess = *(uint8_t**)(gs + 8); bool online = sess && gs[0x3d];
    bool host = online && st == 9 && ((bool (*)(void*))At<void*>(kIsHost))(gs);
    if (s_hosting && !online && !s_hostWait && st != 1) s_hosting = false;   // the session it hosted is gone
    extern void CoopTick(bool guest); CoopTick(online && st == 9 && !host && !s_hosting);
    extern void WorldListTick(bool, int, bool); WorldListTick(host, host ? (int)*(uint32_t*)(sess + 0x5a88) : 0, InWorld());
    if (host || s_hosting || s_hostWait) { if (SavesGuest()) SavesSetGuest(false); return; }
    bool joining = (css >= 4 && css <= 7) || (online && st >= 1 && st <= 9);
    if (joining) SavesSetGuest(true);
    else if (SavesGuest() && !online && !InWorld()) SavesSetGuest(false);
}
void OnlineFind() { if (!s_ok) return; NetSetPeer(nullptr); s_searchTry = 0; RunOnGameThread(Search, nullptr); }
bool OnlineJoin(const char* address) {
    if (!s_ok) return false;
    char ip[64]; if (InviteDecode(address, ip, sizeof ip)) address = ip;
    if (!NetSetPeer(address)) { Log("Multiplayer: \"%s\" could not be found", address); return false; }
    Log("Multiplayer: looking for a game at %s", address); s_searchTry = 0; RunOnGameThread(Search, nullptr); return true;
}
// Leave: back to the main menu with an offline session, the way a failed Chaos Squad join does it.
static void LeaveJob(void*) {
    alignas(16) static uint8_t req[0x60]; memset(req, 0, sizeof req);
    *(const char**)(req + 0) = *(const char**)(req + 8) = At<const char*>(kEmptyStr);
    *(int64_t*)(req + 0x10) = -1; *(int*)(req + 0x24) = 0x25;
    *At<uint8_t*>(kLeaving) = 1;
    ((void (*)(void*, void*))At<void*>(kFlowRequest))(At<void*>(kFlow), req);
    ((void (*)())At<void*>(kTeardown))();
    bool ok = ((bool (*)())At<void*>(kHostLocal))();
    Log("Multiplayer: left the game (offline session %s)", ok ? "back" : "not restored");
}
void OnlineLeave() { if (s_ok) RunOnGameThread(LeaveJob, nullptr); }

// Invite codes: this PC's IPv4 address in 7 letters and digits (Crockford base 32, 3 check bits), e.g. SO-4F8K-2QZ.
static const char kB32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
void InviteEncode(const char* ip, char* out, size_t n) {
    in_addr a = {}; if (!ip || inet_pton(AF_INET, ip, &a) != 1) { snprintf(out, n, "-"); return; }
    uint32_t v = ntohl(a.s_addr); uint32_t chk = (v ^ (v >> 7) ^ (v >> 15) ^ (v >> 23)) & 7;
    uint64_t x = ((uint64_t)v << 3) | chk; char c[8];
    for (int i = 6; i >= 0; i--) { c[i] = kB32[x & 31]; x >>= 5; } c[7] = 0;
    snprintf(out, n, "SO-%.4s-%.3s", c, c + 4);
}
bool InviteDecode(const char* code, char* ip, size_t n) {
    if (!code) return false; const char* p = code; while (*p == ' ') p++;
    if ((p[0] == 'S' || p[0] == 's') && (p[1] == 'O' || p[1] == 'o') && p[2] == '-') p += 3; else return false;
    uint64_t x = 0; int k = 0;
    for (; *p && k < 7; p++) {
        char ch = (char)toupper((unsigned char)*p); if (ch == '-' || ch == ' ') continue;
        if (ch == 'O') ch = '0'; if (ch == 'I' || ch == 'L') ch = '1';
        const char* f = strchr(kB32, ch); if (!f || !ch) return false; x = (x << 5) | (uint64_t)(f - kB32); k++;
    }
    if (k != 7) return false;
    uint32_t v = (uint32_t)(x >> 3), chk = (uint32_t)(x & 7);
    if (((v ^ (v >> 7) ^ (v >> 15) ^ (v >> 23)) & 7) != chk) return false;
    in_addr a; a.s_addr = htonl(v); inet_ntop(AF_INET, &a, ip, (socklen_t)n); return true;
}
void NetDev(const char* what) {
    if (!strncmp(what, "trace", 5)) { extern void NetTrace(int); NetTrace(atoi(what + 5) > 0 ? atoi(what + 5) : 200); return; }
    if (!s_ok) { Log("net: the online code is not active (unknown build)"); return; }
    if (!strncmp(what, "join", 4)) { OnlineJoin(what + 4); return; }
    if (!strcmp(what, "leave")) { OnlineLeave(); return; }
    if (!strcmp(what, "list")) { WorldListItem g[16]; int n = WorldListGet(g, 16); Log("net: %d game(s) in the list", n);
        for (int i = 0; i < n; i++) Log("net:   \"%s\" at %s, %d player(s), %s, mod %s", g[i].name, g[i].ip, g[i].players, g[i].inWorld ? "playing" : "title screen", g[i].version); return; }
    s_stayInWorld = !strcmp(what, "hostworld");
    void (*fn)(void*) = !strcmp(what, "host") || s_stayInWorld ? Host : !strcmp(what, "search") ? Search : Info;
    if (!RunOnGameThread(fn, nullptr)) Log("net: the game thread is not running yet");
}
void InstallOnline() {
    s_ok = GameBuildKnown() && Matches(kDescInit, "40534883ec2033d241b882000000488b") && Matches(kCreateSession, "48895c2418554883ec7080793c008bea") &&
           Matches(kCsMgr, "40534883ec3048c7442420feffffff8b") && Matches(kCsSearch, "48897c24204154415641574881ec9001") &&
           Matches(kFlowRequest, "48895c2408574883ec20488bdac74248") && Matches(kTeardown, "4883ec28488d0de5");
    Log(s_ok ? "Online: game session code found" : "Online: game session code not as expected");
}
