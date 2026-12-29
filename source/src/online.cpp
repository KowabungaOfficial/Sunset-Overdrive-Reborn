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
#include <string>
#include <stdarg.h>
#include <ctype.h>
#include "json.h"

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
static int s_hostWait = 0;               // ticks waited for the offline session to close (hosting from a world)
static volatile LONG s_hostPending = 0;  // hosting asked for, the offline session not closed yet (2.13: the count above stayed set after hosting began, so a later join in the same run was not seen as a guest's)
static bool s_hosting = false;   // this PC started the session (never a guest)
static bool s_stayInWorld = false;   // "hostworld": keep the loaded world (no trip back to the title screen)
static void HostNow(void*);
static void HostWhenReady(void*) {
    void* w = *At<void**>(kWorld);
    bool idle = w && ((bool (*)(void*))At<void*>(kWorldIdle))(w);
    if (*At<int*>(kGameNetState) == 0 && (idle || s_stayInWorld)) { Log("net: offline session closed after %d ticks", s_hostWait); HostNow(nullptr); return; }
    if (++s_hostWait % 60 == 0) Log("net: waiting (state %d, world idle %d)", *At<int*>(kGameNetState), idle);
    if (s_hostWait < 1800) RunOnGameThread(HostWhenReady, nullptr); else { InterlockedExchange(&s_hostPending, 0); Log("net: gave up waiting"); }
}
static void Host(void*) {
    uint8_t* gs = *At<uint8_t**>(kGameNet); if (!gs) { Log("net: no GameNet"); return; }
    int st = *At<int*>(kGameNetState);
    if (st == 0) { HostNow(nullptr); return; }
    if (st != 9) { Log("net: GameNet is busy (state %d)", st); return; }
    if (s_stayInWorld) {
        ((void (*)())At<void*>(kTeardown))();
        Log("net: offline session closed in place (state now %d)", *At<int*>(kGameNetState));
        s_hostWait = 0; InterlockedExchange(&s_hostPending, 1); RunOnGameThread(HostWhenReady, nullptr); return;
    }
    alignas(16) static uint8_t req[0x60]; memset(req, 0, sizeof req);
    *(const char**)(req + 0) = *(const char**)(req + 8) = At<const char*>(kEmptyStr);
    *(int64_t*)(req + 0x10) = -1; *(int*)(req + 0x24) = 0x25;
    *At<uint8_t*>(kLeaving) = 1;
    ((void (*)(void*, void*))At<void*>(kFlowRequest))(At<void*>(kFlow), req);
    ((void (*)())At<void*>(kTeardown))();
    Log("net: leaving the offline session (state now %d)", *At<int*>(kGameNetState));
    s_hostWait = 0; InterlockedExchange(&s_hostPending, 1); RunOnGameThread(HostWhenReady, nullptr);
}
static void HostNow(void*) {
    uint8_t* gs = *At<uint8_t**>(kGameNet); s_hosting = true; InterlockedExchange(&s_hostPending, 0);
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
const char* NetLocalIp();
static const uint32_t kHostLocal = 0x552b60;
int LinkRole(); bool LinkHost(const char* secret); bool LinkJoin(const char* host, uint16_t port, const char* secret); void LinkStop(); uint16_t LinkPort();
int LinkPlayers(); const char* LinkRefused();
bool P2pStart(); int P2pState(); const char* P2pError(); int P2pListed(char* why, size_t n); void P2pHost(bool pub, const char* code, int linkPort, const char* info); void P2pInfo(const char* info); void P2pUnhost();
void P2pSearch(); int P2pList(WorldListItem* out, int max, char (*peers)[96]); bool P2pGameOf(const char* peer, std::string* addrs, char* direct, size_t dn);
bool P2pFindInvite(const char* code, char* peer, size_t pn, std::string* addrs, char* direct, size_t dn, char* name, size_t nn, char* version, size_t vn);
int P2pReach(const char* peer, const std::string& addrs, int* port, SOCKET* sock, char* why, size_t wn, void (*asking)()); bool P2pHasRelay(); void P2pCallsTick(); bool LinkJoinOn(SOCKET s, const char* secret); void LinkClearRefused(); bool P2pTunnelDirect(); void P2pCloseTunnels(); bool P2pOnList(); const char* P2pExternal();
void NetOpenPort(int port); bool NetUpnpState(char* pub, size_t n);
static char s_status[420], s_code[12], s_how[200];
// The hosted game's group (the player who first hosted it: the same game, whoever hosts it now) and whether it is public.
// A player who hosts a game whose host left (guest.cpp) hosts it with its invite code, group and public setting.
static char s_group[20], s_nextCode[12], s_nextGroup[20]; static bool s_pub = false, s_nextPub = false;
// The last hosted game that had other players in it: a host who hosts again within a minute (another kind of game, or
// the same after Back to Single Player) keeps its invite code and group, so its players find it (guest.cpp).
static char s_lastCode[12], s_lastGroup[20]; static ULONGLONG s_lastStop = 0;
// The host goes on to host another kind of game (the multiplayer screen): the same invite code, so its players follow
// (link.cpp tells them). Otherwise the code is the players' now: one of them hosts the game on with it (guest.cpp).
static void HostingStops() { extern int LinkPlayers(); extern bool MpHostPending(); if (LinkRole() == 1 && LinkPlayers() > 1 && *s_code && MpHostPending()) {
    snprintf(s_lastCode, sizeof s_lastCode, "%s", s_code); snprintf(s_lastGroup, sizeof s_lastGroup, "%s", s_group); s_lastStop = GetTickCount64(); } }
bool OnlineJoinBusy();
const char* OnlineGroup() { return s_group; }
bool OnlineIsPublic() { return s_pub; }
void OnlineHostNext(const char* code, const char* group, bool pub) {
    snprintf(s_nextCode, sizeof s_nextCode, "%s", code ? code : ""); snprintf(s_nextGroup, sizeof s_nextGroup, "%s", group ? group : ""); s_nextPub = pub; }
static volatile LONG s_joinBusy = 0;
bool OnlineJoinBusy() { return s_joinBusy != 0; }
const char* OnlineStatus() { return s_status; }
const char* OnlineCode() { return s_code; }
const char* OnlineHowReached() { return s_how; }
static void Status(const char* fmt, ...) { va_list a; va_start(a, fmt); vsnprintf(s_status, sizeof s_status, fmt, a); va_end(a); Log("Multiplayer: %s", s_status); }

void OnlineIn(const char* host) { Status("In %.40s's game", host); }
bool GuestJoining();     // guest.cpp: the host let this player in; the character is loading, or the game is joining from it
OnlineInfo OnlineGetInfo() {
    OnlineInfo o = {}; o.ready = s_ok; o.inWorld = InWorld(); if (!s_ok) return o;
    uint8_t* gs = *At<uint8_t**>(kGameNet); int st = *At<int*>(kGameNetState);
    uint8_t* cs = ((uint8_t* (*)())At<void*>(kCsMgr))(); int css = cs ? cs[0x10a0] : 0;
    uint8_t* sess = gs ? *(uint8_t**)(gs + 8) : nullptr;
    bool online = gs && sess && gs[0x3d];
    if (online && st == 9) { o.members = *(uint32_t*)(sess + 0x5a88); o.phase = ((bool (*)(void*))At<void*>(kIsHost))(gs) ? 1 : 4; }
    else if (st >= 1 && st <= 8 || (css >= 2 && css <= 6) || s_hostPending) o.phase = 3;
    else if (css == 1 || s_searchTry || s_joinBusy || GuestJoining()) o.phase = 2;      // (2.24: also while the player's character loads: the join screen took that for a failed join)
    return o;
}
// The invite code: 8 letters and digits people can read out (no 0/O, 1/I/L confusion).
static void MakeCode(char* out) {
    static const char kA[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ"; LARGE_INTEGER q; QueryPerformanceCounter(&q);
    uint64_t x = (uint64_t)q.QuadPart * 6364136223846793005ull + GetCurrentProcessId() * 1442695040888963407ull + GetTickCount64();
    for (int i = 0; i < 8; i++) { x ^= x >> 29; x *= 0xbf58476d1ce4e5b9ull; out[i] = kA[(x >> 33) % (sizeof kA - 1)]; } out[8] = 0;
}
// What other players see about this game on the world list.
static void InfoJson(std::string& j, int players) {
    char pub[64] = ""; bool up = cfg.netMode == 0 && NetUpnpState(pub, sizeof pub) && *pub;
    extern int LinkMaxPlayers();
    JOut o; o.Raw("{\"name\":"); o.Str(PlayerDisplayName()); j = o.Text();
    char t[400]; snprintf(t, sizeof t, ",\"players\":%d,\"max\":%d,\"world\":%s,\"v\":\"%s\"", players, LinkMaxPlayers(), InWorld() ? "true" : "false", SOR_SAYS_VERSION); j += t;
    if (up) { snprintf(t, sizeof t, ",\"addr\":\"%s:%d\"", pub, LinkPort()); j += t; }
    extern int MmAnnounce(int*); int st = 0; int mm = MmAnnounce(&st);      // a matchmade Chaos Squad game (mm.cpp)
    extern const char* MmGroup(); snprintf(t, sizeof t, ",\"mm\":%d,\"st\":%d,\"id\":\"%s\",\"grp\":\"%s\"", mm, st, cfg.playerId, MmGroup()); j += t;
    j += "}";
}
bool g_splitHosting = false;     // split.cpp hosts for split screen (player 1 keeps their own saves)
void OnlineHost() {
    s_stayInWorld = false; if (!s_ok) return;
    extern bool GuestForHosting(); if (!g_splitHosting && !GuestForHosting()) return;     // the multiplayer character, when chosen
    extern bool MmHosting(); bool pub = cfg.mpPublic || MmHosting();      // a matchmade lobby is on the world list for everyone
    if (*s_nextCode) {          // the game a host left: its code, group and setting go on
        snprintf(s_code, sizeof s_code, "%s", s_nextCode); snprintf(s_group, sizeof s_group, "%s", *s_nextGroup ? s_nextGroup : cfg.playerId); pub = s_nextPub;
        *s_nextCode = 0; *s_nextGroup = 0; Log("Multiplayer: hosting with the invite code given (%s, %s)", s_code, pub ? "public" : "private");
    } else if (*s_lastCode && GetTickCount64() - s_lastStop < 60000) {
        snprintf(s_code, sizeof s_code, "%s", s_lastCode); snprintf(s_group, sizeof s_group, "%s", s_lastGroup);
        Log("Multiplayer: hosting again within a minute: the same invite code (%s), so the last game's players can follow", s_code);
    } else { MakeCode(s_code); snprintf(s_group, sizeof s_group, "%s", cfg.playerId); }
    *s_lastCode = 0;
    s_pub = pub;
    if (!LinkHost(pub ? "" : s_code)) { Status("Could not host: the mod's port (%d) is in use by another program", 39750); *s_code = 0; return; }
    if (cfg.netMode == 0) { NetOpenPort(LinkPort()); snprintf(s_how, sizeof s_how, "Internet: players connect to this PC (port %d, opened on your router if it allows), or through P2P", LinkPort()); }
    else if (cfg.netMode == 1) snprintf(s_how, sizeof s_how, "P2P: players connect through both routers, or a relay");
    else snprintf(s_how, sizeof s_how, "Your network only: players on this network see the game in their list");
    if (cfg.netMode <= 1) { std::string info; InfoJson(info, 1); P2pHost(pub, s_code, LinkPort(), info.c_str()); }
    Status("Hosting: invite code %s", s_code);
    RunOnGameThread(Host, nullptr);
}
// Every game tick: a player who is joining or has joined someone else's game is a guest (their saves are kept apart);
// they stop being one once they are back at the main menu with no online game.
void SavesSetGuest(bool on); bool SavesGuest();
static int s_lastPlayers = -1; static bool s_lastWorld = false; static ULONGLONG s_lastInfo = 0;
static volatile LONG s_inFriends = 0;
// This game is joining or playing in another player's game session (the world it loads now is the host's).
bool OnlineInFriendsGame() { return s_inFriends != 0; }
static void LeaveWatch();
// Hosting: why friends can't find the game on the list or by its invite code (null: they can, or it is not known yet).
#ifdef SOR_DEV
volatile LONG g_devNoFind = 0, g_devHostOut = 0; char g_devVersion[16] = "";
#endif
static bool s_unlisted = false; static char s_unlistedWhy[200];
const char* OnlineNotListed() { return s_unlisted ? s_unlistedWhy : nullptr; }
void OnlineTick() {
    if (!s_ok) return;
    LeaveWatch();
    uint8_t* gs = *At<uint8_t**>(kGameNet); if (!gs) return;
    int st = *At<int*>(kGameNetState); uint8_t* cs = ((uint8_t* (*)())At<void*>(kCsMgr))(); int css = cs ? cs[0x10a0] : 0;
    uint8_t* sess = *(uint8_t**)(gs + 8); bool online = sess && gs[0x3d];
    bool host = online && st == 9 && ((bool (*)(void*))At<void*>(kIsHost))(gs);
    if (s_hosting && !online && !s_hostPending && st != 1) {   // the session it hosted is gone: so is the link
        s_hosting = false; if (LinkRole() == 1) { HostingStops(); LinkStop(); P2pUnhost(); *s_code = 0; *s_how = 0; Status("Stopped hosting"); } }
    extern void CoopTick(bool guest); { PERF(kPfTickCoop); CoopTick(online && st == 9 && !host && !s_hosting); }
    extern void GuestTick(bool); { PERF(kPfTickGuest); GuestTick(online && st == 9 && !host && !s_hosting); }
    extern void MmTick(); { PERF(kPfTickMm); MmTick(); }
    { extern void TpTick(); { PERF(kPfTickTp); TpTick(); }
#ifdef SOR_DEV
      extern void TpAutoTick(); TpAutoTick();
#endif
    }
    { static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (now >= next) { next = now + 1000; extern bool PadKeepPlayerController(); PadKeepPlayerController(); } }
    bool linkHost = LinkRole() == 1; int players = linkHost ? LinkPlayers() : 0;
    extern void LinkSetInWorld(bool); if (linkHost) LinkSetInWorld(InWorld()
#ifdef SOR_DEV
        && !g_devHostOut
#endif
        );
    {   static ULONGLONG nextPos = 0; ULONGLONG now = GetTickCount64();       // where this PC's hero is, for the names over heroes
        if (LinkRole() && InWorld() && now >= nextPos) { nextPos = now + 250; float p[3], yaw = 0; extern bool CoopMyHeroPos(float*); extern bool CoopMyHeroYaw(float*); extern void LinkSendPos(const float*, float); if (CoopMyHeroPos(p)) { CoopMyHeroYaw(&yaw); LinkSendPos(p, yaw); } } }
    extern void SplitTick(bool); SplitTick(online && st >= 1);
    extern void WorldListTick(bool, int, bool, int, const char*); WorldListTick(linkHost, players, InWorld(), linkHost ? LinkPort() : 0, s_pub ? "" : s_code);
    if (linkHost && cfg.netMode <= 1) {          // keep the world list entry up to date
        ULONGLONG now = GetTickCount64();
        extern int MmAnnounce(int*); int mst = 0; int mmk = MmAnnounce(&mst) * 2 + mst; static int s_lastMm = -1;
        if ((players != s_lastPlayers || InWorld() != s_lastWorld || mmk != s_lastMm) && now - s_lastInfo > 4000) { s_lastPlayers = players; s_lastWorld = InWorld(); s_lastMm = mmk; s_lastInfo = now; std::string info; InfoJson(info, players); P2pInfo(info.c_str()); }
    }
    extern int SplitPlayers(); if (linkHost && cfg.netMode <= 1 && !SplitPlayers()) {      // can friends find it? (told once each way)
        static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (now >= next) { next = now + 1000; char why[200] = ""; P2pCallsTick(); int l = P2pListed(why, sizeof why);
            if (l == -1 && !s_unlisted) { s_unlisted = true; snprintf(s_unlistedWhy, sizeof s_unlistedWhy, "%s", why); Log("Multiplayer: friends can't find this game on the internet: %s", why);
                char t[240]; snprintf(t, sizeof t, "Friends can't find your game on the internet right now. %s", why); OverlayNotify(t); }
            else if (l == 1 && s_unlisted) { s_unlisted = false; Log("Multiplayer: friends can find this game now"); OverlayNotify("Friends can find your game now"); } } }
    else s_unlisted = false;
    bool joining = (css >= 4 && css <= 7) || (online && st >= 1 && st <= 9);
    InterlockedExchange(&s_inFriends, !(host || s_hosting || s_hostPending) && joining ? 1 : 0);
    if (host || s_hosting || s_hostPending) { if (SavesGuest()) SavesSetGuest(false); return; }
    if (joining) SavesSetGuest(true);
    else if (SavesGuest() && !online && !InWorld()) SavesSetGuest(false);
}
void OnlineFind() { if (!s_ok) return;
#ifdef SOR_DEV
    if (g_devNoFind) { Log("dev: no search sent"); return; }
#endif
    s_searchTry = 0; RunOnGameThread(Search, nullptr); }

// ------------------------------------------------------------ joining: find the host, connect the link, then the game's own join
// One thread per join: the steps wait on the network (the world list, a P2P tunnel), so the game never waits for them.
struct JoinReq { char text[128]; char peer[96]; char direct[64]; char code[16]; char name[48]; char version[16]; };
// A join that did not work out: said on the screen in plain words, with what to do about it (mp.cpp: the Multiplayer
// screen, or as soon as there is a place for it). Not for joins the mod tries by itself: those have their own notes.
bool JoinQuiet() { extern bool MmOn(); extern bool GuestReconnecting(); extern bool GuestMigrating(); extern bool SplitGuest(); return g_splitHosting || SplitGuest() || MmOn() || GuestReconnecting() || GuestMigrating(); }
void JoinFailed(const char* text) {
    snprintf(s_status, sizeof s_status, "%s", text); Log("Multiplayer: could not join: %s", text);
    extern void MpJoinFailed(const char*); if (!JoinQuiet()) MpJoinFailed(text);
}
static volatile LONG s_joinCancel = 0;      // the player went back from the join screen
bool OnlineJoinCancelled() { return s_joinCancel != 0; }
void OnlineCancelJoin() { if (s_joinBusy) { InterlockedExchange(&s_joinCancel, 1); Log("Multiplayer: joining stopped by the player"); } }
static bool LinkUp(int ms) {         // waits for the host to let us in
    for (int t = 0; t < ms; t += 50) { int r = LinkRole(); if (r == 3) return true; if (r == 0 || s_joinCancel) return false; Sleep(50); }
    return false;
}
static bool TryLink(const char* host, int port, const char* secret, int ms) {
    if (!LinkJoin(host, (uint16_t)port, secret)) return false;
    if (LinkUp(ms)) return true;
    LinkStop(); return false;       // (LinkRefused: the host said why)
}
static bool SplitHostPort(const char* in, char* host, size_t hn, int* port) {
    snprintf(host, hn, "%s", in); *port = 0; char* c = strrchr(host, ':');
    if (c && strchr(host, ':') == c) { *port = atoi(c + 1); *c = 0; }
    return *host != 0;
}
static bool LooksLikeCode(const char* s) {     // 8 letters and digits (spaces and dashes allowed)
    int k = 0; for (const char* p = s; *p; p++) { if (*p == ' ' || *p == '-') continue; if (!isalnum((unsigned char)*p)) return false; k++; }
    return k == 8;
}
static void Normalize(const char* in, char* out) { int k = 0; for (const char* p = in; *p && k < 8; p++) if (isalnum((unsigned char)*p)) out[k++] = (char)toupper((unsigned char)*p); out[k] = 0; }
static void JoinGame(void*) {
    s_searchTry = 0; Status("Joined the host's game: loading it"); RunOnGameThread(Search, nullptr);
}
// Another version of the mod: said before the connection is even tried (the host would turn this player away).
static bool OtherVersion(const char* name, const char* version, char* why, size_t n) {
    if (!*version || !strcmp(version, SOR_SAYS_VERSION)) return false;
    snprintf(why, n, "%.32s has version %.12s of the mod and you have %s. You both need the same version: the older one gets an update question at the main menu, or take it from GitHub.", *name ? name : "The host", version, SOR_SAYS_VERSION); return true;
}
static char s_viaName[48];
// Through P2P, either way round (p2p.cpp). True: the host let this player in; else why says what happened.
static bool TryP2p(const char* peer, const std::string& addrs, const char* name, const char* code, char* why, size_t n) {
    snprintf(s_viaName, sizeof s_viaName, "%.47s", *name ? name : "the host"); int port = 0; SOCKET sock = INVALID_SOCKET; *why = 0;
    int way = P2pReach(peer, addrs, &port, &sock, why, n, [] { Status("Your PC can't get through to %s's yet: asking theirs to connect to yours (up to a minute)...", s_viaName); });
    if (!way) {
        if (P2pState() == -1) { snprintf(why, n, "%s", P2pError()); return false; }
        Log("Multiplayer: the way to the host: %s", why);
        snprintf(why, n, "%.32s's game was found, but no connection between your two PCs got through, not from their side either.%s Turning on UPnP in either router helps, and so does trying without a VPN.", s_viaName,
            P2pHasRelay() ? "" : " Your network also blocks the relay server that helps out then (router security, antivirus or a firewall).");
        return false; }
    if (way == 1 ? TryLink("127.0.0.1", port, code, 15000) : (LinkJoinOn(sock, code) && LinkUp(15000))) return true;
    if (way == 2 && LinkRole() == 2) LinkStop();
    snprintf(why, n, "%.32s's PC answered, but the game there did not. They may have just stopped hosting: ask them, then try again.", s_viaName); return false;
}
static DWORD WINAPI JoinThread(void* p) {
    JoinReq r = *(JoinReq*)p; delete (JoinReq*)p;
    bool ok = false; char why[420] = ""; LinkClearRefused();
    if (*r.peer || *r.direct) {                                   // a game from the list
        if (!OtherVersion(r.name, r.version, why, sizeof why)) {
            if (*r.direct && cfg.netMode != 1) { Status("Connecting to %s...", *r.name ? r.name : r.direct); char h[64]; int port; SplitHostPort(r.direct, h, sizeof h, &port); ok = TryLink(h, port, r.code, 5000); }
            if (!ok && !*LinkRefused() && *r.peer && cfg.netMode != 2) {
                std::string addrs; char direct[64]; P2pGameOf(r.peer, &addrs, direct, sizeof direct);
                Status("Connecting to %s through P2P...", *r.name ? r.name : "the host"); ok = TryP2p(r.peer, addrs, r.name, r.code, why, sizeof why);
            } else if (!ok && !*why) snprintf(why, sizeof why, "%.32s's game did not answer. They may have just stopped hosting, or a firewall on their PC blocks the game.", *r.name ? r.name : "The host");
        }
    } else if (LooksLikeCode(r.text)) {                          // an invite code
        char code[12]; Normalize(r.text, code); bool otherVer = false;
        WorldListItem g[32]; int n = cfg.netMode == 1 ? 0 : WorldListGet(g, 32);    // a game on this network with that code? (not in P2P-only)
        for (int i = 0; i < n && !ok && !otherVer; i++) if (!_stricmp(g[i].code, code) && g[i].age < 6000) {     /* (a game that stopped a moment ago is still listed for a few seconds) */
            if (OtherVersion(g[i].name, g[i].version, why, sizeof why)) { otherVer = true; break; }
            Status("Joining %s on your network...", g[i].name); ok = TryLink(g[i].ip, g[i].port, code, 5000); }
        if (!ok && !otherVer && !*LinkRefused() && cfg.netMode == 2) snprintf(why, sizeof why, "No game on your network has the invite code %s. This PC only looks on its own network: Host a Game > PLAYERS CONNECT on INTERNET or P2P also looks on the internet.", code);
        else if (!ok && !otherVer && !*LinkRefused()) {
            Status("Looking for the game with the invite code %s...", code);
            char peer[96], direct[64], name[64], ver[16]; std::string addrs;
            if (!P2pFindInvite(code, peer, sizeof peer, &addrs, direct, sizeof direct, name, sizeof name, ver, sizeof ver)) {
                if (P2pState() == -1) snprintf(why, sizeof why, "%s", P2pError());
                else if (!P2pOnList()) snprintf(why, sizeof why, "Your PC could not reach any of the game list servers, so it can't look up invite codes. Check your internet connection, and that no firewall or VPN blocks the game.");
                else snprintf(why, sizeof why, "No game has the invite code %s right now. Check the code with your friend: it is a new one each time they host. They have to be hosting now, with version %s of the mod like you.", code, SOR_VERSION);
            } else if (!OtherVersion(name, ver, why, sizeof why)) {
                if (*direct && cfg.netMode == 0) { Status("Found %s's game: connecting...", name); char h[64]; int port; SplitHostPort(direct, h, sizeof h, &port); ok = TryLink(h, port, code, 5000); }
                if (!ok && !*LinkRefused()) { Status("Found %s's game: connecting through P2P...", name); ok = TryP2p(peer, addrs, name, code, why, sizeof why); }
            }
        }
    } else {                                                      // an address: an IP, a name, "address:port" or an old SO- code
        char host[96]; int port = 0; char ip[64];
        if (InviteDecode(r.text, ip, sizeof ip)) snprintf(host, sizeof host, "%s", ip); else SplitHostPort(r.text, host, sizeof host, &port);
        Status("Connecting to %s...", host); ok = TryLink(host, port, r.code, 8000);
        if (!ok && !*LinkRefused()) snprintf(why, sizeof why, "No game answered at %s. The host's router has to let port %d through to their PC for that; an 8-letter invite code works without it.", host, port ? port : 39750);
    }
    if (s_joinCancel) { if (LinkRole() >= 2) LinkStop(); P2pCloseTunnels(); Status("Joining stopped"); InterlockedExchange(&s_joinBusy, 0); return 0; }
    // a guest plays their own character for this host: the game loads it first, then joins from it (guest.cpp)
    if (ok) { extern bool GuestBegin(); if (!GuestBegin()) RunOnGameThread(JoinGame, nullptr); else { char id[24], nm[48]; extern void LinkHostIdentity(char*, size_t, char*, size_t); LinkHostIdentity(id, sizeof id, nm, sizeof nm); Status("%s let you in: loading your character, then their game", *nm ? nm : "The host"); } }
    else JoinFailed(*LinkRefused() ? LinkRefused() : *why ? why : "The host could not be reached. Ask them whether they are still hosting, then try again.");
    InterlockedExchange(&s_joinBusy, 0);
    return 0;
}
// The last join asked for, as text (guest.cpp: a new guest character restarts the game, which then joins again).
static JoinReq s_lastJoin; static SRWLOCK s_lastLock = SRWLOCK_INIT;
bool OnlineLastJoinText(char* out, size_t n) {
    AcquireSRWLockShared(&s_lastLock); JoinReq r = s_lastJoin; ReleaseSRWLockShared(&s_lastLock);
    if (!*r.text && !*r.peer && !*r.direct) return false;
    snprintf(out, n, "%s\t%s\t%s\t%s", r.text, r.peer, r.direct, r.code); return true;
}
static bool StartJoin(JoinReq* r);
bool OnlineJoinFromText(const char* t) {
    JoinReq* r = new JoinReq(); char* f[4] = { r->text, r->peer, r->direct, r->code }; size_t cap[4] = { sizeof r->text, sizeof r->peer, sizeof r->direct, sizeof r->code };
    for (int i = 0; i < 4 && t; i++) { const char* e = strchr(t, '\t'); size_t k = e ? (size_t)(e - t) : strlen(t); if (k >= cap[i]) k = cap[i] - 1; memcpy(f[i], t, k); f[i][k] = 0; t = e ? e + 1 : nullptr; }
    Log("Multiplayer: joining again (%s%s)", *r->text ? r->text : *r->direct ? r->direct : "a game from the list", "");
    return StartJoin(r);
}
static bool StartJoin(JoinReq* r) {
    if (!s_ok) { delete r; return false; }
    AcquireSRWLockExclusive(&s_lastLock); s_lastJoin = *r; ReleaseSRWLockExclusive(&s_lastLock);
    if (InterlockedCompareExchange(&s_joinBusy, 1, 0)) { delete r; Status("Already joining a game"); return false; } InterlockedExchange(&s_joinCancel, 0);
    CloseHandle(CreateThread(nullptr, 0, JoinThread, r, 0, nullptr)); return true;
}
bool OnlineJoin(const char* address) {
    if (!address || !*address) return false;
    JoinReq* r = new JoinReq(); snprintf(r->text, sizeof r->text, "%s", address); return StartJoin(r);
}
bool OnlineJoinListed(const WorldListItem& g) {
    JoinReq* r = new JoinReq(); snprintf(r->peer, sizeof r->peer, "%s", g.peer); snprintf(r->code, sizeof r->code, "%s", g.code); snprintf(r->name, sizeof r->name, "%.47s", g.name); snprintf(r->version, sizeof r->version, "%s", g.version);
    if (g.lan) snprintf(r->direct, sizeof r->direct, "%s:%d", g.ip, g.port ? g.port : 39750); else snprintf(r->direct, sizeof r->direct, "%s", g.ip);
    return StartJoin(r);
}
int OnlineList(WorldListItem* out, int max) {
    int n = cfg.netMode == 1 ? 0 : WorldListGet(out, max);     // P2P only: a game on this network is joined through P2P too (its world list entry)
    if (*s_code) { int k = 0; for (int i = 0; i < n; i++) if (_stricmp(out[i].code, s_code)) out[k++] = out[i]; n = k; }   // not this copy's own game
    if (cfg.netMode <= 1 && n < max) { char peers[32][96]; int k = P2pList(out + n, max - n > 32 ? 32 : max - n, peers);
        for (int i = 0; i < k; i++) { snprintf(out[n + i].peer, sizeof out[n + i].peer, "%s", peers[i]); out[n + i].lan = false; out[n + i].code[0] = 0; out[n + i].port = 0; } n += k; }
    if (LinkRole() == 1) { int k = 0; for (int i = 0; i < n; i++) if (strcmp(out[i].hostId, cfg.playerId)) out[k++] = out[i]; n = k; }     // this copy's own game, from the world list
    return n;
}
void OnlineRefreshList() { if (cfg.netMode <= 1) P2pSearch(); }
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
// After the game left a session its own way (the pause menu's EXIT TO MAIN MENU): the mod's side of it goes too.
void OnlineDisconnect() {
    if (!s_ok) return;
    s_hosting = false;
    if (LinkRole() || *s_code) { HostingStops(); LinkStop(); P2pUnhost(); P2pCloseTunnels(); *s_code = 0; *s_how = 0; Status("Left the game"); Log("Multiplayer: left the game (the game's own exit)"); }
}
// The mod's own leave from a friend's world did not reach the title screen: the game let the world go and then stayed
// on its loading screen for good (the host sending the player back, and BACK TO SINGLE PLAYER alike); a second leave,
// once the world is gone, takes it there at once. So once no world has been up for 1.5 seconds after a leave, and the
// title screen is not up, the mod leaves again (and after 10 seconds in any case; twice at most).
static volatile ULONGLONG s_leftAt = 0, s_noWorldAt = 0; static volatile LONG s_leaveTries = 0;
static void LeaveWatch() {
    ULONGLONG at = s_leftAt; if (!at) return;
    extern bool TitleScreenShown(); extern int LoadStep();
    // (only the title screen counts: the world is still up for a moment after the leave is asked for)
    if (TitleScreenShown()) { s_leftAt = 0; s_noWorldAt = 0; InterlockedExchange(&s_leaveTries, 0); return; }
    ULONGLONG now = GetTickCount64();
    if (LoadStep() == 0 && !InWorld()) { if (!s_noWorldAt) s_noWorldAt = now; } else s_noWorldAt = 0;
    bool gone = s_noWorldAt && now - s_noWorldAt >= 1500;
    // (a guest character is put away first, so the title screen lists the player's own saves)
    extern bool SavesProfileOn(); extern bool GuestKeepsCharacter();
    if (gone && SavesProfileOn() && !GuestKeepsCharacter()) gone = false;
    if (!gone && now - at < 10000) return;
    if (InterlockedIncrement(&s_leaveTries) > 2) { s_leftAt = 0; s_noWorldAt = 0; return; }
    Log("Multiplayer: the game did not get back to the title screen after leaving: leaving again");
    s_leftAt = now; s_noWorldAt = 0; RunOnGameThread(LeaveJob, nullptr);
}
void OnlineLeave() {
    if (!s_ok) return;
    s_leftAt = GetTickCount64();
    RunOnGameThread(LeaveJob, nullptr);
    HostingStops();
    CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { Sleep(1500); LinkStop(); P2pUnhost(); P2pCloseTunnels(); return 0; }, nullptr, 0, nullptr));
    *s_code = 0; *s_how = 0; Status("Left the game");
}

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
    if (!strncmp(what, "join", 4) && strncmp(what, "joinlist", 8)) { OnlineJoin(what + 4); return; }
    if (!strcmp(what, "leave")) { OnlineLeave(); return; }
    if (!strcmp(what, "list")) { WorldListItem g[32]; int n = OnlineList(g, 32); Log("net: %d game(s) in the list", n);
        for (int i = 0; i < n; i++) Log("net:   \"%s\" %s %s port %d, %d player(s), %s, mod %s%s%s", g[i].name, g[i].lan ? "on this network at" : "on the world list,", g[i].ip, g[i].port, g[i].players, g[i].inWorld ? "playing" : "title screen", g[i].version, *g[i].code ? ", code " : "", g[i].code); return; }
    if (!strcmp(what, "refresh")) { OnlineRefreshList(); return; }
    if (!strncmp(what, "joinlist", 8)) { WorldListItem g[32]; int n = OnlineList(g, 32); int i = atoi(what + 8); if (i >= 0 && i < n) OnlineJoinListed(g[i]); else Log("net: no game %d in the list", i); return; }
    if (!strncmp(what, "mode", 4)) { cfg.netMode = atoi(what + 4); Log("net: network mode %d", cfg.netMode); return; }
    if (!strncmp(what, "public", 6)) { cfg.mpPublic = atoi(what + 6); Log("net: public %d", cfg.mpPublic); return; }
    if (!strcmp(what, "host")) { OnlineHost(); return; }
    s_stayInWorld = !strcmp(what, "hostworld");
    void (*fn)(void*) = s_stayInWorld ? Host : !strcmp(what, "search") ? Search : Info;
    if (!RunOnGameThread(fn, nullptr)) Log("net: the game thread is not running yet");
}
// The game's network events (0x5527d0, the event's number in ecx): 3, the connection to the session's host lost, sets
// the game's online state (0xa at 0x3c46360) and puts up "Connection to the server has been lost" (ERROR_SERVERDC)
// with a Cancel button. When the mod's own link was in use the mod takes the player on (reconnecting, the group's new
// lobby, or the player's own game: guest.cpp, mm.cpp), and that message stayed up over all of it, the next match
// included. So then only the state is set.
static const uint32_t kNetEvent = 0x5527d0, kNetEventState = 0x3c46360;
typedef void (*NetEvent_t)(int code); static NetEvent_t o_NetEvent;
static void Hook_NetEvent(int code) {
    extern bool LinkLostRecently(); extern bool LinkHostLeft();
    if (code == 3 && (LinkRole() != 0 || LinkLostRecently() || LinkHostLeft())) {
        *At<int*>(kNetEventState) = 0xa;
        Log("Multiplayer: the game's \"connection to the server has been lost\" message is not shown (the mod takes care of it)");
        return;
    }
    o_NetEvent(code);
}
void InstallOnline() {
    if (GameBuildKnown() && Matches(kNetEvent, "4881ecc800000083f9020f84") && MH_CreateHook(At<void*>(kNetEvent), (void*)Hook_NetEvent, (void**)&o_NetEvent) == MH_OK) MH_EnableHook(At<void*>(kNetEvent));
    s_ok = GameBuildKnown() && Matches(kDescInit, "40534883ec2033d241b882000000488b") && Matches(kCreateSession, "48895c2418554883ec7080793c008bea") &&
           Matches(kCsMgr, "40534883ec3048c7442420feffffff8b") && Matches(kCsSearch, "48897c24204154415641574881ec9001") &&
           Matches(kFlowRequest, "48895c2408574883ec20488bdac74248") && Matches(kTeardown, "4883ec28488d0de5");
    Log(s_ok ? "Online: game session code found" : "Online: game session code not as expected");
}
