// The link: playing together over the internet, through P2P, on your own network or in split screen, with no VPN.
//
// The game's network code is its LAN code (Net::SessionLan, ConnectionManagerLan, RoomListLan): it finds a room with a
// multicast search, connects to the address the host gives over TCP and UDP, and drops every UDP packet that does not
// come from the exact address and port a player announced. Across routers none of that works. So the game never talks
// to the real network: every copy of the game believes its address is one of its own (127.x.y.z, picked at start), and
// the mod carries everything between the players' copies over one connection per player, the link, with the host's mod
// in the middle (the host's game is the server: a listen server).
//  - UDP: the game's sendto to another player's address becomes a link message; the other player's mod hands the packet
//    to its game through recvfrom (and select), from the sender's address and port, as the game expects.
//  - TCP: the game's connect to another player's address goes to this copy's own "front door" (a listener on 127.0.0.1
//    that only this copy's mod has), which knows where it was meant for; the stream goes over the link, and the other
//    player's mod connects to its own game from the address of the player who connected. Several copies on one PC
//    (split screen) each have their own front door, so a connection always reaches the right mod.
//  - The game's room search (multicast) goes to the host's game.
// The link itself is one TCP connection per player: straight to the host's PC (your own network, split screen, the
// internet with the host's router port open) or through a P2P tunnel (p2p.cpp) that leads to the same place.
#include "common.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string>
#include <deque>
#include <vector>
#include <unordered_map>
#include <math.h>
#include <algorithm>

static const uint32_t kMagic = 0x4c524f53;   // "SORL"
static const uint16_t kProto = 1;
const uint16_t kLinkPort = 39750;
enum { tHello = 1, tWelcome, tMember, tLeave, tListen, tUdp, tOpen, tData, tClose, tRefuse, tPing, tPong, tState, tPos, tShare, tKick, tTp };

// ------------------------------------------------------------ this copy's own address
static uint32_t s_me = 0;                    // host order, 127.x.y.z
uint32_t LinkMe() { return s_me; }
static bool IsVirtual(uint32_t ip) { return (ip >> 24) == 127 && ip != 0x7f000001; }
static void IpText(uint32_t v, char* b, size_t n) { snprintf(b, n, "%u.%u.%u.%u", v >> 24, (v >> 16) & 255, (v >> 8) & 255, v & 255); }

// ------------------------------------------------------------ original socket functions (the mod's own calls)
typedef int (WSAAPI *select_t)(int, fd_set*, fd_set*, fd_set*, const timeval*);
typedef int (WSAAPI *listen_t)(SOCKET, int);
typedef int (WSAAPI *closesocket_t)(SOCKET);
typedef hostent* (WSAAPI *gethostbyname_t)(const char*);
static select_t o_select; static listen_t o_listen; static closesocket_t o_closesocket; static gethostbyname_t o_ghbn;

// ------------------------------------------------------------ state (the link thread and the game's threads share it)
static CRITICAL_SECTION s_cs;
struct Member { uint32_t v; char name[40]; char base[40] = {}; /* host: the name as the player chose it; name: as shown (numbered when two match) */ std::vector<uint16_t> listen; int conn; /* host: index in s_conns, -1 = this PC */ uint64_t steam = 0; float pos[3] = {}; ULONGLONG posAt = 0; float yaw = 0; bool hasYaw = false;
                 float trail[48][3] = {}; ULONGLONG trailAt[48] = {}; int trailN = 0, trailHead = 0; /* where the hero was, 4 times a second for 12 s (teleports: tp.cpp) */
                 float spots[16][3] = {}; int spotN = 0, spotHead = 0; /* places the hero stood still for a moment, 2 m or more apart (older than the trail) */ };
struct Conn { SOCKET s = INVALID_SOCKET; std::string in, out; uint32_t v = 0; bool hello = false; ULONGLONG lastIn = 0, lastPing = 0, kickAt = 0; };
struct Stream { SOCKET s; uint32_t peer; bool opener; bool connecting; std::string out; };
struct Packet { uint32_t v; uint16_t port; std::string data; };
static std::vector<Member> s_members;            // everybody in the game, this PC included
static std::vector<Conn> s_conns;                // host: one per player; client: [0] is the host
static std::unordered_map<uint64_t, Stream> s_streams;      // (opener address << 32) | id
static std::unordered_map<uint16_t, std::deque<Packet>> s_inbox;   // packets for the game, by its local UDP port
static std::unordered_map<SOCKET, uint16_t> s_udpPort;      // the game's UDP sockets and their local ports
static SOCKET s_server = INVALID_SOCKET;
static uint16_t s_serverPort = 0;
static volatile LONG s_role = 0;                 // 0 off, 1 host, 2 client (connecting), 3 client (in)
static uint32_t s_hostV = 0, s_nextId = 1;
static volatile LONG s_hostLeft = 0;      // guests: the host ended their game on purpose (LinkStop's tLeave), not a lost connection
static volatile LONG s_hostBack = 0;      // guests: ... and said they host again right away (another kind of game, the same invite code)
static char s_refused[160], s_endWhy[64];         // (guests: why the host said no; how the connection ended)
const char* LinkEndWhy() { return s_endWhy; }
static char s_secret[16];                        // host: the invite code a player must know (empty: anyone)
static std::vector<uint16_t> s_myListen;         // the game's own listening ports
static volatile LONG s_bytesIn = 0, s_bytesOut = 0;
static volatile LONG s_mail = 0;                 // packets waiting for the game (a quick check without the lock)
static volatile LONG s_hostType = 0;     // guests: the host's kind of game
// A matchmade Chaos Squad lobby (mm.cpp): its state (0 none, 1 waiting, 2 counting down, 3 the match is on), the seconds
// left (the countdown, or until a lone host starts alone) and the players; the host sends it in tState, guests keep it.
static volatile LONG s_lobbyState = 0, s_lobbySecs = 0, s_lobbyPlayers = 0; static volatile ULONGLONG s_lobbyAt = 0;
static volatile LONG s_hostInWorld = 0;          // client: the host is playing in the world (split screen joins then)
static CRITICAL_SECTION s_idLock; static char s_hostId[17], s_hostName[41];   // client: the host's id and name (tWelcome)
// client: the game's group, invite code and whether it is public (tWelcome), and who else was in it (kept after the
// game ends: the player who hosts it next, guest.cpp)
static char s_gameGroup[20], s_gameCode[12]; static bool s_gamePub = false;
static bool s_placed = false;                      // a guest: its own entry is where the host's list has it
struct Seen { uint32_t v; char name[40]; }; static std::vector<Seen> s_seen; static uint32_t s_seenHost = 0; static int s_seenType = 0;
static struct IdLockInit { IdLockInit() { InitializeCriticalSection(&s_idLock); } } s_idLockInit;
static volatile LONG s_max = 4;                  // host: players allowed (4 story co-op; 8 free roam or Chaos Squad)
static volatile LONG s_cap = 0;                  // host: 4 while a story mission runs in a free roam game (story.cpp), else 0
int LinkMaxPlayers() { return s_role == 1 ? (int)s_max : cfg.gameType ? 8 : 4; }

int LinkRole() { return s_role; }
const char* LinkRefused() { return s_refused; }
static volatile ULONGLONG s_kickedAt = 0;          // the host sent this player back to the title screen (tKick)
bool LinkKickedRecently() { return s_kickedAt && GetTickCount64() - s_kickedAt < 10000; }
bool LinkWasKicked() { return s_kickedAt != 0; }
static void Put32(std::string& b, uint32_t v) { b.append((const char*)&v, 4); }
static volatile LONG s_rtt = -1, s_rttMax = 0;      // the last round trip on the link (ms; the host: the slowest player's), the most since asked
int LinkRtt(int* most) { if (most) *most = (int)InterlockedExchange(&s_rttMax, 0); return (int)s_rtt; }
#ifdef SOR_DEV
// Developer: a network simulator for what this copy receives over the link (each copy sets its own, so both directions
// need it set on both ends): a delay and a jitter for every frame; the game's datagrams (tUdp) can also be lost,
// duplicated and, by the jitter, reordered; the rest keeps its order, as TCP does. An outage stops the link reading
// and sending for a while, as when the internet goes away (TCP holds what was sent; 20 s with nothing is a lost link).
static volatile LONG s_simLat = 0, s_simJit = 0, s_simLoss = 0, s_simDup = 0; static volatile ULONGLONG s_simOutUntil = 0;
struct Held { ULONGLONG at; uint64_t seq; int ci; SOCKET s; std::string f; };
static std::vector<Held> s_held; static ULONGLONG s_heldOrdered = 0; static uint64_t s_heldSeq = 0;
static volatile LONG s_simLost = 0, s_simDuped = 0, s_simPassed = 0;
static unsigned SimRand() { static unsigned x = 2463534242u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
void LinkDevSim(int lat, int jit, int lossPct10, int dupPct10) {
    InterlockedExchange(&s_simLat, lat); InterlockedExchange(&s_simJit, jit); InterlockedExchange(&s_simLoss, lossPct10); InterlockedExchange(&s_simDup, dupPct10);
    Log("dev: network: delay %d ms, jitter %d ms, game packets lost %.1f%%, duplicated %.1f%%", lat, jit, lossPct10 / 10.0, dupPct10 / 10.0);
}
void LinkDevOutage(int ms) { s_simOutUntil = GetTickCount64() + ms; Log("dev: network: outage for %d ms", ms); }
void LinkDevSimStats(long* lost, long* duped, long* passed, int* held) { *lost = s_simLost; *duped = s_simDuped; *passed = s_simPassed; *held = (int)s_held.size(); }
static bool SimOutage() { return s_simOutUntil && GetTickCount64() < s_simOutUntil; }
// A frame received on connection ci: held for later (true), or handled now (false). Lock held.
static bool SimHold(int ci, SOCKET s, const std::string& f, ULONGLONG now) {
    if (!s_simLat && !s_simJit && !s_simLoss && !s_simDup) return false;
    bool udp = !f.empty() && (uint8_t)f[0] == tUdp;
    int copies = 1;
    if (udp && s_simLoss && (int)(SimRand() % 1000) < s_simLoss) { InterlockedIncrement(&s_simLost); return true; }
    if (udp && s_simDup && (int)(SimRand() % 1000) < s_simDup) { copies = 2; InterlockedIncrement(&s_simDuped); }
    for (int k = 0; k < copies; k++) {
        ULONGLONG at = now + s_simLat + (s_simJit ? SimRand() % (unsigned)(s_simJit + 1) : 0);
        if (!udp) { if (at < s_heldOrdered) at = s_heldOrdered; s_heldOrdered = at; }
        s_held.push_back({ at, s_heldSeq++, ci, s, f });
    }
    InterlockedIncrement(&s_simPassed);
    return true;
}
static void Handle(int ci, int type, const char* p, size_t n);
static void SimRelease(ULONGLONG now) {
    if (s_held.empty()) return;
    std::vector<Held> due; std::vector<Held> keep;
    for (auto& h : s_held) (h.at <= now ? due : keep).push_back(std::move(h));
    s_held.swap(keep);
    std::sort(due.begin(), due.end(), [](const Held& a, const Held& b) { return a.at != b.at ? a.at < b.at : a.seq < b.seq; });
    for (auto& h : due) if (h.ci < (int)s_conns.size() && s_conns[h.ci].s == h.s && h.s != INVALID_SOCKET) Handle(h.ci, (uint8_t)h.f[0], h.f.data() + 1, h.f.size() - 1);
}
#endif
static void Put16(std::string& b, uint16_t v) { b.append((const char*)&v, 2); }
static uint32_t Get32(const char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t Get16(const char* p) { uint16_t v; memcpy(&v, p, 2); return v; }
static std::string Frame(int type, const std::string& body) { std::string f; Put32(f, (uint32_t)body.size() + 1); f.push_back((char)type); f += body; return f; }
static void Queue(int ci, const std::string& f) { if (ci >= 0 && ci < (int)s_conns.size() && s_conns[ci].s != INVALID_SOCKET && s_conns[ci].out.size() < (16u << 20)) s_conns[ci].out += f; }
int LinkTrail(uint32_t v, float (*pos)[3], ULONGLONG* at, int max);
static Member* FindMember(uint32_t v) { for (auto& m : s_members) if (m.v == v) return &m; return nullptr; }
static void Trail(Member& m) {
    memcpy(m.trail[m.trailHead], m.pos, 12); m.trailAt[m.trailHead] = m.posAt; m.trailHead = (m.trailHead + 1) % 48; if (m.trailN < 48) m.trailN++;
    if (m.trailN < 5) return;
    const float* t[5]; for (int i = 0; i < 5; i++) t[i] = m.trail[(m.trailHead - 1 - i + 96) % 48];
    if (m.trailAt[(m.trailHead - 1 + 48) % 48] - m.trailAt[(m.trailHead - 5 + 48) % 48] > 2000) return;   // a gap (a loading screen)
    const float* c = t[2]; if (c[1] < -30.f || !isfinite(c[0]) || !isfinite(c[1]) || !isfinite(c[2])) return;
    for (int i = 0; i < 5; i++) { if (fabsf(t[i][1] - c[1]) > 0.35f) return;      // on the ground: no height change for a second
        if (i) { float dx = t[i][0] - t[i - 1][0], dz = t[i][2] - t[i - 1][2]; if (dx * dx + dz * dz > 9.f) return; } }
    if (m.spotN) { const float* l = m.spots[(m.spotHead - 1 + 16) % 16]; float dx = l[0] - c[0], dy = l[1] - c[1], dz = l[2] - c[2]; if (dx * dx + dy * dy + dz * dz < 4.f) return; }
    memcpy(m.spots[m.spotHead], c, 12); m.spotHead = (m.spotHead + 1) % 16; if (m.spotN < 16) m.spotN++;
}
// Where a message for this address goes: -1 here, else the link connection to send it on (-2 nowhere).
static int Route(uint32_t v) {
    if (v == s_me) return -1;
    if (s_role >= 2) return s_conns.empty() ? -2 : 0;     // a client sends everything to the host
    Member* m = FindMember(v); return m && m->conn >= 0 ? m->conn : -2;
}
static std::string MemberBody(const Member& m) {
    std::string b; Put32(b, m.v); b.append(m.name, 40); b.push_back((char)(m.listen.size() > 16 ? 16 : m.listen.size()));
    for (size_t i = 0; i < m.listen.size() && i < 16; i++) Put16(b, m.listen[i]);
    b.append((const char*)&m.steam, 8); return b;          // the player's Steam ID: the game names players by it
}
uint64_t PlayerSteamId();
static void Broadcast(const std::string& f, int except);
// Two players with the same name are shown as "Tommy (1)" and "Tommy (2)", numbered in the order they joined. The host
// numbers them (the names it sends are the shown ones) and sends a name again when its number changes.
static void NumberNames() {
    if (s_role != 1) return;
    for (auto& m : s_members) if (!*m.base) memcpy(m.base, m.name, 40);
    for (size_t i = 0; i < s_members.size(); i++) {
        Member& m = s_members[i]; int same = 0, k = 0;
        for (size_t j = 0; j < s_members.size(); j++) if (!_stricmp(s_members[j].base, m.base)) { same++; if (j <= i) k++; }
        char nm[40]; if (same > 1) snprintf(nm, sizeof nm, "%.33s (%d)", m.base, k); else snprintf(nm, sizeof nm, "%s", m.base);
        if (strcmp(nm, m.name)) { Log("Link: %s is shown as %s", m.base, nm); memcpy(m.name, nm, 40); Broadcast(Frame(tMember, MemberBody(m)), -1); }
    }
}
// The name of the player with this Steam ID (players.cpp asks for the game), or null when none or more than one has it.
const char* LinkNameOfSteam(uint64_t id) {
    static char out[40]; const char* r = nullptr; int n = 0;
    if (!id) return nullptr;
    EnterCriticalSection(&s_cs);
    for (auto& m : s_members) if (m.steam == id) { n++; memcpy(out, m.name, 40); out[39] = 0; r = out; }
    LeaveCriticalSection(&s_cs);
    return n == 1 ? r : nullptr;
}
static void Broadcast(const std::string& f, int except) { for (int i = 0; i < (int)s_conns.size(); i++) if (i != except && s_conns[i].hello) Queue(i, f); }

static void CloseSock(SOCKET s) { if (s != INVALID_SOCKET) o_closesocket ? o_closesocket(s) : closesocket(s); }
static void NonBlocking(SOCKET s) { u_long nb = 1; ioctlsocket(s, FIONBIO, &nb); }

// ------------------------------------------------------------ the front door (this copy's game connecting to other players)
static SOCKET s_door = INVALID_SOCKET; static uint16_t s_doorPort = 0;
struct Pending { uint32_t v; uint16_t port; ULONGLONG at; };
static std::unordered_map<uint16_t, Pending> s_pending;      // the game socket's local port -> where it connects
static bool OpenDoor() {
    if (s_door != INVALID_SOCKET) return true;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) return false;
    sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (sockaddr*)&a, sizeof a) || (o_listen ? o_listen(s, 16) : listen(s, 16))) { CloseSock(s); return false; }
    int l = sizeof a; getsockname(s, (sockaddr*)&a, &l); s_doorPort = ntohs(a.sin_port); NonBlocking(s); s_door = s;
    return true;
}
static void CloseStream(uint64_t key, bool tell) {
    auto it = s_streams.find(key); if (it == s_streams.end()) return;
    if (tell) { std::string b; Put32(b, (uint32_t)(key >> 32)); Put32(b, (uint32_t)key); Put32(b, it->second.peer); b.push_back(it->second.opener ? 1 : 0); int r = Route(it->second.peer); if (r >= 0) Queue(r, Frame(tClose, b)); }
    CloseSock(it->second.s); s_streams.erase(it);
}
static void DropMember(uint32_t v) {
    for (size_t i = 0; i < s_members.size(); i++) if (s_members[i].v == v) { s_members.erase(s_members.begin() + i); break; }
    std::vector<uint64_t> gone; for (auto& kv : s_streams) if (kv.second.peer == v) gone.push_back(kv.first);
    for (uint64_t k : gone) CloseStream(k, false);
}

// ------------------------------------------------------------ messages
static void Deliver(uint32_t srcV, uint16_t srcPort, uint16_t dstPort, const char* d, size_t n) {
    auto& q = s_inbox[dstPort]; if (q.size() > 2048) { q.pop_front(); InterlockedDecrement(&s_mail); }
    q.push_back({ srcV, srcPort, std::string(d, n) }); InterlockedIncrement(&s_mail);
}
static void OnOpen(uint32_t opener, uint32_t id, uint16_t port) {     // another player's game connects to this PC's game
    uint64_t key = ((uint64_t)opener << 32) | id;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) return;
    sockaddr_in from = {}; from.sin_family = AF_INET; from.sin_addr.s_addr = htonl(opener);       // the game sees the player's address
    if (bind(s, (sockaddr*)&from, sizeof from)) { sockaddr_in any = {}; any.sin_family = AF_INET; any.sin_addr.s_addr = htonl(INADDR_LOOPBACK); bind(s, (sockaddr*)&any, sizeof any); }
    NonBlocking(s); BOOL nd = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof nd);
    sockaddr_in to = {}; to.sin_family = AF_INET; to.sin_addr.s_addr = htonl(INADDR_LOOPBACK); to.sin_port = htons(port);
    connect(s, (sockaddr*)&to, sizeof to);
    s_streams[key] = { s, opener, false, true, "" };
}
static void DropConn(int i, const char* why); static void GuestTrouble(uint32_t v, const char* p, size_t n);
static void Handle(int ci, int type, const char* p, size_t n) {
    Conn& c = s_conns[ci];
    if (!c.hello && type != tHello && type != tWelcome && type != tRefuse) return;
    switch (type) {
    case tHello: {                                    // host: a player arrives
        if (s_role != 1 || n < 4 + 2 + 4 + 16 + 40 + 16) return;
        char ver[17] = {}, name[41] = {}, secret[17] = {}; memcpy(ver, p + 10, 16); memcpy(name, p + 26, 40); memcpy(secret, p + 66, 16);
        uint32_t v = Get32(p + 6); char why[128] = "", tell[160] = ""; for (char* q = name; *q; q++) if ((uint8_t)*q < 32) *q = ' '; for (char* q = ver; *q; q++) if ((uint8_t)*q < 33) *q = '?';
        const char* who = *name ? name : "Someone"; extern const char* PlayerDisplayName();
        // this player from before: their connection broke and the host has not noticed yet (it does after 20 seconds)
        if (Member* old = FindMember(v)) if (v != s_me && old->conn >= 0 && old->conn != ci && !strcmp(*old->base ? old->base : old->name, name)) { Log("Link: %s is back: the old connection goes", name); DropConn(old->conn, "back on a new connection"); }
        if (Get32(p) != kMagic || Get16(p + 4) != kProto || strcmp(ver, SOR_SAYS_VERSION)) {
            snprintf(why, sizeof why, "%.24s has version %s of the mod and you have %.12s. You both need the same version (the newer one).", PlayerDisplayName(), SOR_SAYS_VERSION, ver);
            snprintf(tell, sizeof tell, "%.32s tried to join with version %.12s of the mod. You have %s: you both need the same one", who, ver, SOR_SAYS_VERSION); }
        else if (*s_secret && !*secret) {      // (joined by address: no code given)
            snprintf(why, sizeof why, "This game is private. Join it with its invite code: ask %.32s for it.", PlayerDisplayName());
            snprintf(tell, sizeof tell, "%.32s tried to join without your invite code. Your game is private", who); }
        else if (*s_secret && _stricmp(secret, s_secret)) {
            snprintf(why, sizeof why, "That invite code is not right for this game. Ask %.32s for the code they have now.", PlayerDisplayName());
            snprintf(tell, sizeof tell, "%.32s tried to join with a wrong invite code", who); }
        else if (!IsVirtual(v) || FindMember(v)) {
            snprintf(why, sizeof why, "The host's game still counts you as being in it. Restart your game, then join again.");
            snprintf(tell, sizeof tell, "%.32s tried to join, but your game still counts them as being in it: they have to restart theirs", who); }
        else if (s_cap && (int)s_members.size() >= s_cap) {
            snprintf(why, sizeof why, "%.32s is on a story mission, with room for 4 players. Join again when it is over.", PlayerDisplayName());
            snprintf(tell, sizeof tell, "%.32s tried to join: there is room again when your story mission is over", who); }
        else if ((int)s_members.size() >= s_max) {
            snprintf(why, sizeof why, "The game is full (%d players%s).", (int)s_max, s_max == 8 ? "" : ": story co-op");
            snprintf(tell, sizeof tell, "%.32s tried to join, but your game is full (%d players)", who, (int)s_max); }
        if (*why) { std::string b(why); b.resize(128); Queue(ci, Frame(tRefuse, b)); Log("Link: %s was turned away: %s", name, tell); c.hello = false; c.lastIn = 1;
            static ULONGLONG at = 0; static char last[160] = ""; ULONGLONG now = GetTickCount64(); if (now - at > 6000 || strcmp(last, tell)) { at = now; memcpy(last, tell, sizeof last); OverlayNotify(tell); } return; }
        c.hello = true; c.v = v;
        Member m = {}; m.v = v; strncpy(m.name, name, 39); m.conn = ci; if (n >= 90) memcpy(&m.steam, p + 82, 8); s_members.push_back(m);
        NumberNames();
        std::string w; Put32(w, s_me);
        { std::string id(cfg.playerId); id.resize(16); w += id; extern const char* PlayerDisplayName(); std::string hn(PlayerDisplayName()); hn.resize(40); w += hn; }   // who the host is (guest characters, guest.cpp)
        { extern const char* OnlineGroup(); extern bool OnlineIsPublic(); extern const char* OnlineCode();     // the game, for whoever hosts it next (guest.cpp)
          std::string g(OnlineGroup()); g.resize(20); w += g; w.push_back(OnlineIsPublic() ? 1 : 0); std::string c(OnlineCode()); c.resize(12); w += c; }
        Queue(ci, Frame(tWelcome, w));
        { std::string st; st.push_back(s_hostInWorld ? 1 : 0); st.push_back((char)cfg.gameType); st.push_back((char)s_lobbyState); st.push_back((char)(s_lobbySecs & 255)); st.push_back((char)(s_lobbySecs >> 8)); st.push_back((char)s_lobbyPlayers); Queue(ci, Frame(tState, st)); }
        for (auto& x : s_members) Queue(ci, Frame(tMember, MemberBody(x)));
        Broadcast(Frame(tMember, MemberBody(s_members.back())), ci);
        char ip[24]; IpText(v, ip, sizeof ip); Log("Link: %s joined (as %s), %d player(s)", name, ip, (int)s_members.size());
        { char t[80]; snprintf(t, sizeof t, "%.40s is joining your game", s_members.back().name); OverlayNotify(t); }
        break; }
    case tWelcome: if (s_role == 2 && n >= 4) {
        s_hostV = Get32(p);
        if (n >= 4 + 16 + 40) { EnterCriticalSection(&s_idLock); memcpy(s_hostId, p + 4, 16); s_hostId[16] = 0; memcpy(s_hostName, p + 20, 40); s_hostName[40] = 0; LeaveCriticalSection(&s_idLock); }
        s_seen.clear(); EnterCriticalSection(&s_idLock); *s_gameCode = 0; *s_gameGroup = 0; LeaveCriticalSection(&s_idLock);     // a game: what was known of the last one goes
        if (n >= 4 + 16 + 40 + 20 + 1 + 12) { EnterCriticalSection(&s_idLock); memcpy(s_gameGroup, p + 60, 20); s_gameGroup[19] = 0; s_gamePub = p[80] != 0;
            memcpy(s_gameCode, p + 81, 12); s_gameCode[11] = 0; LeaveCriticalSection(&s_idLock); }
        c.hello = true; InterlockedExchange(&s_role, 3); Log("Link: in the host's game"); } break;
    case tRefuse: { char why[129] = {}; memcpy(why, p, n < 128 ? n : 128); snprintf(s_refused, sizeof s_refused, "%s", why); Log("Link: the host turned us away: %s", why); c.lastIn = 1; break; }
    case tMember: {
        if (n < 45) return; Member m = {}; m.v = Get32(p); memcpy(m.name, p + 4, 39); int k = (uint8_t)p[44]; m.conn = 0;
        for (int i = 0; i < k && 45 + i * 2 + 2 <= (int)n; i++) m.listen.push_back(Get16(p + 45 + i * 2));
        if ((int)n >= 45 + k * 2 + 8) memcpy(&m.steam, p + 45 + k * 2, 8);
        if (m.v == s_me) {                             // the host lists everybody in its order, this player included: the
            if (!s_placed) { s_placed = true;          // first time, our own entry moves to that place, so "Player n" and the
                for (size_t i = 0; i < s_members.size(); i++) if (s_members[i].v == s_me) { Member me = s_members[i];   // minimap colours
                    s_members.erase(s_members.begin() + i); s_members.push_back(me); break; } }                          // match on every PC
            return; }
        Member* have = FindMember(m.v); if (have) { have->listen = m.listen; have->steam = m.steam; if (strcmp(have->name, m.name)) { Log("Link: %s is now shown as %s", have->name, m.name); memcpy(have->name, m.name, 40); } } else { s_members.push_back(m); char ip[24]; IpText(m.v, ip, sizeof ip); Log("Link: player %s (%s) is in the game", m.name, ip); }
        break; }
    case tLeave: if (n >= 4 && s_role >= 2) { uint32_t v = Get32(p); Member* m = FindMember(v); if (m) Log("Link: %s left", m->name);
        if (v == s_hostV) { InterlockedExchange(&s_hostLeft, 1); InterlockedExchange(&s_hostBack, n >= 5 && p[4] ? 1 : 0); Log("Link: the host ended their game%s", s_hostBack ? " (hosting again in a moment)" : ""); } DropMember(v);
        extern void TpPlayerLeft(uint32_t); TpPlayerLeft(v); } break;
    case tListen: {
        if (n < 6) return; uint32_t v = Get32(p); uint16_t port = Get16(p + 4);
        if (s_role == 1 && v != c.v) return;          // a player speaks only for themselves
        Member* m = FindMember(v); if (!m) return;
        bool have = false; for (uint16_t x : m->listen) if (x == port) have = true;
        if (!have) m->listen.push_back(port);
        if (s_role == 1) Broadcast(Frame(tMember, MemberBody(*m)), ci);
        break; }
    case tUdp: {
        if (n < 12) return; uint32_t src = Get32(p), dst = Get32(p + 6); uint16_t sp = Get16(p + 4), dp = Get16(p + 10);
        if (s_role == 1 && src != c.v) return;
        if (dst == 0 || dst == s_me) Deliver(src, sp, dp, p + 12, n - 12);
        else if (s_role == 1) { int r = Route(dst); if (r >= 0) Queue(r, Frame(tUdp, std::string(p, n))); }
        break; }
    case tOpen: {
        if (n < 14) return; uint32_t opener = Get32(p), id = Get32(p + 4), dst = Get32(p + 8); uint16_t port = Get16(p + 12);
        if (s_role == 1 && opener != c.v) return;
        if (dst == s_me) OnOpen(opener, id, port);
        else if (s_role == 1) { int r = Route(dst); if (r >= 0) Queue(r, Frame(tOpen, std::string(p, n))); }
        break; }
    case tData: case tClose: {
        if (n < 13) return; uint32_t opener = Get32(p), id = Get32(p + 4), dst = Get32(p + 8);
        if (dst != s_me) { if (s_role == 1) { int r = Route(dst); if (r >= 0) Queue(r, Frame(type, std::string(p, n))); } break; }
        uint64_t key = ((uint64_t)opener << 32) | id; auto it = s_streams.find(key); if (it == s_streams.end()) break;
        if (type == tClose) CloseStream(key, false); else { it->second.out.append(p + 13, n - 13); }
        break; }
    case tState: if (n >= 1 && s_role >= 2) { InterlockedExchange(&s_hostInWorld, p[0] ? 1 : 0); if (n >= 2) InterlockedExchange(&s_hostType, (uint8_t)p[1]);
        if (n >= 6) { InterlockedExchange(&s_lobbyState, (uint8_t)p[2]); InterlockedExchange(&s_lobbySecs, (uint8_t)p[3] | ((uint8_t)p[4] << 8)); InterlockedExchange(&s_lobbyPlayers, (uint8_t)p[5]); s_lobbyAt = GetTickCount64(); } } break;
    case tPos: {                                      // a player's hero is here (for the names over heroes)
        if (n < 16) return; uint32_t v = Get32(p);
        if (s_role == 1 && v != c.v) return;
        if (Member* m = FindMember(v)) { memcpy(m->pos, p + 4, 12); m->posAt = GetTickCount64(); if (n >= 20) { memcpy(&m->yaw, p + 16, 4); m->hasYaw = true; } Trail(*m); }
        if (s_role == 1) Broadcast(Frame(tPos, std::string(p, n)), ci);
        break; }
    case tShare: {                                    // something one player did that every player gets (1: a collectable)
        if (n < 5) return; uint32_t v = Get32(p);
        if (s_role == 1 && v != c.v) return;
        if (p[4] >= 16 && p[4] <= 18) { extern void WorldReceived(int, const char*, size_t); if ((s_role == 1) == (p[4] == 17)) WorldReceived(p[4], p + 5, n - 5); break; }
        if (p[4] == 20) { if (s_role == 1) GuestTrouble(v, p + 5, n - 5); break; }
        if (p[4] == 19) { extern void MovesReceived(const char*, size_t); if (s_role != 1) MovesReceived(p + 5, n - 5); break; }      // the moves the host's story has unlocked: only the host tells      // what the story changed in the city: only the host tells, only the friends ask
        if (s_role == 1) Broadcast(Frame(tShare, std::string(p, n)), ci);
        if (p[4] == 1) { extern void CollectReceived(const char*, size_t); CollectReceived(p + 5, n - 5); }
        else { extern void SplitShared(int, const char*, size_t); SplitShared((uint8_t)p[4], p + 5, n - 5); }
        break; }
    case tTp: {                                       // a teleport request (tp.cpp): the host is the referee, a guest hears from the host only
        extern void TpHostReceive(uint32_t, const char*, size_t); extern void TpClientReceive(const char*, size_t);
        if (s_role == 1) TpHostReceive(c.v, p, n); else if (s_role == 3) TpClientReceive(p, n);
        break; }
    case tPing: Queue(ci, Frame(tPong, std::string(p, n))); break;
    case tKick: {                                     // the host sent this player back to the title screen
        if (s_role == 1) break;
        static char why[129]; memset(why, 0, sizeof why); memcpy(why, p, n < 128 ? n : 128);
        Log("Link: the host sent this player back to the title screen: %s", why); s_kickedAt = GetTickCount64();
        CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { extern void OnlineLeave(); extern void GuestSaveNow(const char*); extern bool GuestCharacterInPlay();
            if (GuestCharacterInPlay()) { GuestSaveNow("the host sent you back to the title screen"); Sleep(1500); }     // the player's character keeps what was earned (before the host closes the connection, 3 s after)
            extern void GuestLeaving(); GuestLeaving(); OverlayNotify(why); OnlineLeave(); return 0; }, nullptr, 0, nullptr));
        break; }
    case tPong: if (n >= 4) { LONG r = (LONG)((uint32_t)GetTickCount64() - Get32(p)); if (r >= 0 && r < 600000) { InterlockedExchange(&s_rtt, r); if (r > s_rttMax) InterlockedExchange(&s_rttMax, r); } } break;
    }
}

// ------------------------------------------------------------ the link thread
static HANDLE s_thread; static volatile LONG s_stop = 0;
static void SendSome(SOCKET s, std::string& out) {
    while (!out.empty()) { int k = send(s, out.data(), (int)(out.size() > 65536 ? 65536 : out.size()), 0); if (k <= 0) break; InterlockedExchangeAdd(&s_bytesOut, k); out.erase(0, k); }
}
// The host's game ended while this player was in it (the host quit or lost the connection): the game says "Connection
// to the server has been lost", and after Cancel it stayed on a loading screen for good. A few seconds later, unless the
// game is back at the title screen by itself (or this player has joined a game again), the mod takes it there.
// The connection to the host's game ended by itself, not by this player leaving (guest.cpp reconnects then).
static volatile ULONGLONG s_lostAt = 0;
bool LinkLostRecently() { return s_lostAt && GetTickCount64() - s_lostAt < 10000; }
#ifdef SOR_DEV
// Developer: the connection to the host breaks, as on a network failure (no goodbye).
void LinkDevDrop() { EnterCriticalSection(&s_cs); for (auto& c : s_conns) if (c.s != INVALID_SOCKET) shutdown(c.s, SD_BOTH); LeaveCriticalSection(&s_cs); Log("dev: the link's connections are cut"); }
#endif
// A friend's world that does not load (fixes.cpp): the link to the host is let go as on a network failure, so the
// player joins again the usual way (guest.cpp reconnects; mm.cpp goes back to the host's match).
void LinkDropForRetry() {
    EnterCriticalSection(&s_cs); for (auto& c : s_conns) if (c.s != INVALID_SOCKET) shutdown(c.s, SD_BOTH); LeaveCriticalSection(&s_cs);
}
static DWORD WINAPI HostGone(void*) {
    Sleep(4000);
    extern bool TitleScreenShown(); if (s_role || TitleScreenShown()) return 0;
    Log("Link: the host's game is gone%s: back to the title screen", s_hostLeft ? "" : " (or the connection to it)");
    OverlayNotify(s_hostLeft ? "The host's game ended" : "The connection to the host's game was lost"); extern void OnlineLeave(); extern void GuestLeaving(); GuestLeaving(); OnlineLeave();
    return 0;
}
// A guest whose join did not work out after the host let it in says why (share kind 20): the host sees it, and not only
// "left your game" a moment later.
static ULONGLONG s_toldAt = 0; static ULONGLONG now0() { return GetTickCount64(); }
static void GuestTrouble(uint32_t v, const char* p, size_t n) {
    char why[140]; if (n > sizeof why - 1) n = sizeof why - 1; memcpy(why, p, n); why[n] = 0; for (char* q = why; *q; q++) if ((uint8_t)*q < 32) *q = ' ';
    Member* m = FindMember(v); if (!m || !*why) return; if (s_toldAt && now0() - s_toldAt < 5000) return; s_toldAt = now0();
    char t[200]; snprintf(t, sizeof t, "%.40s could not get into your game: %s", m->name, why); Log("Link: %s", t); OverlayNotify(t);
}
static void DropConn(int i, const char* why) {
    Conn& c = s_conns[i]; if (c.s == INVALID_SOCKET) return;
    CloseSock(c.s); c.s = INVALID_SOCKET;
    if (s_role == 1) {
        Member* m = c.v ? FindMember(c.v) : nullptr;
        if (m) { Log("Link: %s left (%s)", m->name, why); std::string b; Put32(b, c.v); Broadcast(Frame(tLeave, b), i); uint32_t gone = c.v; char t[120]; const char* nm = m->name;
                 if (!strcmp(why, "closed")) snprintf(t, sizeof t, "%.40s left your game", nm); else if (!strncmp(why, "sent back", 9) || !strncmp(why, "back on", 7)) *t = 0; else snprintf(t, sizeof t, "The connection to %.40s was lost (%s)", nm, why);
                 DropMember(gone); NumberNames(); if (*t && now0() - s_toldAt > 4000) OverlayNotify(t);
                 extern void TpPlayerLeft(uint32_t); TpPlayerLeft(gone); }
    } else {
        Log("Link: the connection to the host ended (%s)", why); snprintf(s_endWhy, sizeof s_endWhy, "%s", why);
        bool wasIn = s_role == 3; if (wasIn) s_lostAt = GetTickCount64();
        while (s_members.size()) DropMember(s_members.back().v);
        extern void TpReset(const char*); TpReset("the connection to the host ended");
        InterlockedExchange(&s_role, 0);
        extern bool OnlineInFriendsGame();      // (still in the own city, on the way in: the player just stays there)
        extern bool SplitGuest(); if (wasIn && OnlineInFriendsGame() && !LinkKickedRecently() && !SplitGuest()) CloseHandle(CreateThread(nullptr, 0, HostGone, nullptr, 0, nullptr));
    }
    c.in.clear(); c.out.clear(); c.v = 0; c.hello = false;
}
static void TakeConn(SOCKET s, ULONGLONG now) {          // host: a player is on this socket (s_cs held)
    NonBlocking(s); BOOL nd = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof nd);
    int slot = -1; for (int i = 0; i < (int)s_conns.size(); i++) if (s_conns[i].s == INVALID_SOCKET) { slot = i; break; }
    if (slot < 0) { s_conns.push_back(Conn()); slot = (int)s_conns.size() - 1; }
    s_conns[slot] = Conn(); s_conns[slot].s = s; s_conns[slot].lastIn = now;
}
// Host: a player who could not reach this PC, and whom this PC reached instead (p2p.cpp): the way there starts at a local port.
void LinkAddPlayer(int port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) return; sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = htons((uint16_t)port);
    if (connect(s, (sockaddr*)&a, sizeof a)) { Log("Link: the way to a player's PC is gone again (%d)", WSAGetLastError()); CloseSock(s); return; }
    EnterCriticalSection(&s_cs); if (s_role == 1) TakeConn(s, GetTickCount64()); else CloseSock(s); LeaveCriticalSection(&s_cs);
}
static void Pump() {
    fd_set rd, wr; FD_ZERO(&rd); FD_ZERO(&wr); int n = 0;
    auto add = [&](SOCKET s, bool w) { if (s == INVALID_SOCKET || n >= 60) return; FD_SET(s, &rd); if (w) FD_SET(s, &wr); n++; };
    EnterCriticalSection(&s_cs);
    add(s_server, false);
    add(s_door, false);
    for (auto& c : s_conns) add(c.s, !c.out.empty());
    for (auto& kv : s_streams) add(kv.second.s, kv.second.connecting || !kv.second.out.empty());
    LeaveCriticalSection(&s_cs);
    if (!n) { Sleep(20); return; }
    timeval tv = { 0, 5000 };
    if ((o_select ? o_select(0, &rd, &wr, nullptr, &tv) : select(0, &rd, &wr, nullptr, &tv)) < 0) { Sleep(5); return; }
    EnterCriticalSection(&s_cs);
    ULONGLONG now = GetTickCount64();
    if (s_server != INVALID_SOCKET && FD_ISSET(s_server, &rd)) {          // a player connects
        sockaddr_in a = {}; int l = sizeof a; SOCKET s = accept(s_server, (sockaddr*)&a, &l);
        if (s != INVALID_SOCKET) TakeConn(s, now);
    }
    if (s_door != INVALID_SOCKET && FD_ISSET(s_door, &rd)) for (int k = 0; k < 8; k++) {   // this PC's game connects to another player
        sockaddr_in a = {}; int l = sizeof a; SOCKET s = accept(s_door, (sockaddr*)&a, &l); if (s == INVALID_SOCKET) break;
        auto it = s_pending.find(ntohs(a.sin_port));
        if (it == s_pending.end()) { CloseSock(s); continue; }
        Pending pd = it->second; s_pending.erase(it);
        NonBlocking(s); BOOL nd = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof nd);
        uint32_t id = s_nextId++; uint64_t key = ((uint64_t)s_me << 32) | id;
        s_streams[key] = { s, pd.v, true, false, "" };
        std::string b; Put32(b, s_me); Put32(b, id); Put32(b, pd.v); Put16(b, pd.port); int r = Route(pd.v); if (r >= 0) Queue(r, Frame(tOpen, b)); else CloseStream(key, false);
    }
    for (int i = 0; i < (int)s_conns.size(); i++) {
        Conn& c = s_conns[i]; if (c.s == INVALID_SOCKET) continue;
#ifdef SOR_DEV
        if (SimOutage()) { if (now - c.lastIn > 20000u && c.lastIn > 1) DropConn(i, "no answer for 20 seconds"); continue; }
#endif
        if (FD_ISSET(c.s, &rd)) {
            char buf[65536]; int k = recv(c.s, buf, sizeof buf, 0);
            if (k <= 0) { DropConn(i, k == 0 ? "closed" : "network error"); continue; }
            InterlockedExchangeAdd(&s_bytesIn, k); c.in.append(buf, k); c.lastIn = now;
            while (c.in.size() >= 5 && s_conns[i].s != INVALID_SOCKET) {
                uint32_t len = Get32(c.in.data()); if (len < 1 || len > (1u << 20)) { DropConn(i, "garbled data"); break; }
                if (c.in.size() < 4 + len) break;
                std::string f = c.in.substr(4, len); c.in.erase(0, 4 + len);
#ifdef SOR_DEV
                if (SimHold(i, c.s, f, now)) continue;
#endif
                Handle(i, (uint8_t)f[0], f.data() + 1, f.size() - 1);
            }
            if (s_conns[i].s == INVALID_SOCKET) continue;
        }
        if (!c.out.empty() && FD_ISSET(c.s, &wr)) SendSome(c.s, c.out);
        if (c.lastIn == 1 && c.out.empty()) { DropConn(i, "turned away"); continue; }
        if (c.kickAt && now > c.kickAt) { DropConn(i, "sent back to the title screen for the host's story mission"); continue; }
        if (c.hello && now - c.lastPing > 2000) { c.lastPing = now; std::string b; Put32(b, (uint32_t)now); Queue(i, Frame(tPing, b)); }
        if (now - c.lastIn > (c.hello ? 20000u : 15000u) && c.lastIn > 1) DropConn(i, "no answer for 20 seconds");
    }
    std::vector<uint64_t> gone;
    for (auto& kv : s_streams) {
        Stream& st = kv.second;
        if (st.connecting && FD_ISSET(st.s, &wr)) st.connecting = false;
        if (FD_ISSET(st.s, &rd)) {
            char buf[32768]; int k = recv(st.s, buf, sizeof buf, 0);
            if (k <= 0) { gone.push_back(kv.first); continue; }
            std::string b; Put32(b, (uint32_t)(kv.first >> 32)); Put32(b, (uint32_t)kv.first); Put32(b, st.peer); b.push_back(st.opener ? 1 : 0); b.append(buf, k);
            int r = Route(st.peer); if (r >= 0) Queue(r, Frame(tData, b)); else gone.push_back(kv.first);
        }
        if (!st.connecting && !st.out.empty() && FD_ISSET(st.s, &wr)) SendSome(st.s, st.out);
    }
    for (uint64_t k : gone) CloseStream(k, true);
    if (s_role == 3 && s_members.size()) {      // who is in the host's game now (the list is gone once the link drops)
        s_seen.clear(); for (auto& m : s_members) { Seen x; x.v = m.v; memcpy(x.name, m.name, 40); x.name[39] = 0; s_seen.push_back(x); }
        s_seenHost = s_hostV; s_seenType = (int)s_hostType; }
#ifdef SOR_DEV
    SimRelease(now);
#endif
    LeaveCriticalSection(&s_cs);
}
static DWORD WINAPI LinkThread(void*) { while (!s_stop) Pump(); return 0; }
static void StartThread() { if (!s_thread) s_thread = CreateThread(nullptr, 0, LinkThread, nullptr, 0, nullptr); }

// ------------------------------------------------------------ host and join
static void MyName(char* out, size_t n) { snprintf(out, n, "%s", PlayerDisplayName()); }
bool LinkHost(const char* secret) {
    EnterCriticalSection(&s_cs);
    bool ok = true;
    if (s_role != 1) {
        InterlockedExchange(&s_cap, 0);              // a new game: no story mission holds it
        { extern void TpReset(const char*); TpReset("a new game"); }
        if (s_role) { for (int i = 0; i < (int)s_conns.size(); i++) if (s_conns[i].s != INVALID_SOCKET) DropConn(i, "hosting instead"); }
        s_conns.clear(); s_members.clear();
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); s_serverPort = 0;
        for (int k = 0; k < 4 && s != INVALID_SOCKET; k++) {
            sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(kLinkPort + k);
            BOOL ex = TRUE; setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&ex, sizeof ex);
            if (!bind(s, (sockaddr*)&a, sizeof a) && !(o_listen ? o_listen(s, 8) : listen(s, 8))) { s_serverPort = kLinkPort + k; break; }
        }
        if (!s_serverPort) { Log("Link: no port to host on (%d to %d are in use)", kLinkPort, kLinkPort + 3); CloseSock(s); ok = false; }
        else {
            NonBlocking(s); s_server = s; extern bool MissionGuardOk(); InterlockedExchange(&s_max, cfg.gameType && MissionGuardOk() ? 8 : 4); InterlockedExchange(&s_role, 1);
            Member me = {}; me.v = s_me; MyName(me.name, sizeof me.name); me.conn = -1; me.listen = s_myListen; me.steam = PlayerSteamId(); s_members.push_back(me);
            Log("Link: hosting on port %d (up to %d players)", s_serverPort, (int)s_max);
        }
    }
    snprintf(s_secret, sizeof s_secret, "%s", secret ? secret : "");
    LeaveCriticalSection(&s_cs);
    if (ok) StartThread();
    return ok;
}
uint16_t LinkPort() { return s_serverPort; }
// The host's game ended on purpose (not a lost connection): its guests are told, so they do not try to reconnect.
bool LinkHostLeft() { return s_hostLeft != 0; }
bool LinkHostComingBack() { return s_hostLeft && s_hostBack; }
void LinkStop() {
    EnterCriticalSection(&s_cs);
    if (s_role == 1) { extern bool MpHostPending(); std::string b; Put32(b, s_me); b.push_back(MpHostPending() ? 1 : 0); Broadcast(Frame(tLeave, b), -1); for (auto& c : s_conns) if (c.s != INVALID_SOCKET) SendSome(c.s, c.out); }
    if (s_role) {
        Log("Link: closed");
        for (int i = 0; i < (int)s_conns.size(); i++) if (s_conns[i].s != INVALID_SOCKET) { SendSome(s_conns[i].s, s_conns[i].out); CloseSock(s_conns[i].s); }
        s_conns.clear();
        std::vector<uint64_t> all; for (auto& kv : s_streams) all.push_back(kv.first); for (uint64_t k : all) CloseStream(k, false);
        s_members.clear(); s_inbox.clear(); s_pending.clear(); InterlockedExchange(&s_mail, 0);
        CloseSock(s_server); s_server = INVALID_SOCKET; s_serverPort = 0; InterlockedExchange(&s_role, 0); InterlockedExchange(&s_hostInWorld, 0);
        InterlockedExchange(&s_lobbyState, 0); InterlockedExchange(&s_lobbySecs, 0); InterlockedExchange(&s_lobbyPlayers, 0); s_lobbyAt = 0;
    }
    LeaveCriticalSection(&s_cs);
    extern void TpReset(const char*); TpReset("the game ended");
}
static void StartJoin(SOCKET s, const char* secret) {       // says hello to the host on this socket
    EnterCriticalSection(&s_cs);
    s_conns.clear(); s_conns.push_back(Conn()); s_conns[0].s = s; s_conns[0].lastIn = GetTickCount64(); *s_refused = 0;
    // (what is known of the last game stays until another game lets us in: the tries to reconnect to it need it for
    // the hand-over when they fail, guest.cpp)
    Member me = {}; me.v = s_me; MyName(me.name, sizeof me.name); me.conn = -1; me.listen = s_myListen; s_members.push_back(me); s_placed = false;
    std::string h; Put32(h, kMagic); Put16(h, kProto); Put32(h, s_me); char ver[16] = {}; strncpy(ver, SOR_SAYS_VERSION, 15); h.append(ver, 16);
    h.append(me.name, 40); char sec[16] = {}; if (secret) strncpy(sec, secret, 15); h.append(sec, 16);
    me.steam = PlayerSteamId(); s_members.back().steam = me.steam; h.append((const char*)&me.steam, 8);
    s_conns[0].out = Frame(tHello, h);
    for (uint16_t p : s_myListen) { std::string b; Put32(b, s_me); Put16(b, p); s_conns[0].out += Frame(tListen, b); }
    InterlockedExchange(&s_role, 2);
    LeaveCriticalSection(&s_cs);
    StartThread();
}
// The host's PC connected to this one (p2p.cpp): the same from there on.
bool LinkJoinOn(SOCKET s, const char* secret) {
    LinkStop(); InterlockedExchange(&s_hostLeft, 0); InterlockedExchange(&s_hostBack, 0); NonBlocking(s); BOOL nd = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof nd);
    StartJoin(s, secret); Log("Link: joining over the connection the host's PC made"); return true;
}
void LinkClearRefused() { *s_refused = 0; }
// Connects to a host (an address and port); true once the connection is under way. LinkRole() is 3 once the host let us in.
bool LinkJoin(const char* host, uint16_t port, const char* secret) {
    LinkStop(); InterlockedExchange(&s_hostLeft, 0); InterlockedExchange(&s_hostBack, 0);
    addrinfo hint = {}, *res = nullptr; hint.ai_family = AF_INET; hint.ai_socktype = SOCK_STREAM;
    char ps[8]; snprintf(ps, sizeof ps, "%u", port ? port : kLinkPort);
    if (getaddrinfo(host, ps, &hint, &res) || !res) { Log("Link: \"%s\" could not be found", host); return false; }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) { freeaddrinfo(res); return false; }
    NonBlocking(s); BOOL nd = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof nd);
    connect(s, res->ai_addr, (int)res->ai_addrlen); char where[64]; IpText(ntohl(((sockaddr_in*)res->ai_addr)->sin_addr.s_addr), where, sizeof where); freeaddrinfo(res);
    StartJoin(s, secret);
    Log("Link: connecting to %s port %u", where, port ? port : kLinkPort);
    return true;
}
// Host: tells every player whether the host is playing in the world. Client: whether the host is.
void LinkSetInWorld(bool on) {
    if (s_role != 1 || (s_hostInWorld != 0) == on) return;
    EnterCriticalSection(&s_cs); InterlockedExchange(&s_hostInWorld, on ? 1 : 0); std::string st; st.push_back(on ? 1 : 0); st.push_back((char)cfg.gameType);
    st.push_back((char)s_lobbyState); st.push_back((char)(s_lobbySecs & 255)); st.push_back((char)(s_lobbySecs >> 8)); st.push_back((char)s_lobbyPlayers); Broadcast(Frame(tState, st), -1); LeaveCriticalSection(&s_cs);
}
// Host: the matchmade lobby's state for every player (sent when it changes).
void LinkSetLobby(int state, int secs, int players) {
    if (s_role != 1 || (s_lobbyState == state && s_lobbySecs == secs && s_lobbyPlayers == players)) return;
    EnterCriticalSection(&s_cs); InterlockedExchange(&s_lobbyState, state); InterlockedExchange(&s_lobbySecs, secs); InterlockedExchange(&s_lobbyPlayers, players);
    std::string st; st.push_back(s_hostInWorld ? 1 : 0); st.push_back((char)cfg.gameType); st.push_back((char)state); st.push_back((char)(secs & 255)); st.push_back((char)(secs >> 8)); st.push_back((char)players);
    Broadcast(Frame(tState, st), -1); LeaveCriticalSection(&s_cs);
}
// Guests: the host's lobby as last told (state 0 when there is none, or when it was told more than 5 seconds ago).
int LinkLobby(int* secs, int* players) {
    if (s_role == 1) { if (secs) *secs = s_lobbySecs; if (players) *players = s_lobbyPlayers; return s_lobbyState; }
    if (s_role != 3 || !s_lobbyAt || GetTickCount64() - s_lobbyAt > 5000 + (ULONGLONG)s_lobbySecs * 1000) return 0;
    int left = (int)s_lobbySecs - (int)((GetTickCount64() - s_lobbyAt) / 1000); if (secs) *secs = left < 0 ? 0 : left; if (players) *players = s_lobbyPlayers; return s_lobbyState;
}
bool LinkHostInWorld() { return s_hostInWorld != 0; }
// The host this client is linked to: its id and its name (empty until the host has let us in).
void LinkHostIdentity(char* id, size_t idn, char* name, size_t nn) {
    EnterCriticalSection(&s_idLock); snprintf(id, idn, "%s", s_role == 3 ? s_hostId : ""); snprintf(name, nn, "%s", s_role == 3 ? s_hostName : ""); LeaveCriticalSection(&s_idLock);
}
// The kind of game: the host's own setting, or what the host told this player (0 story co-op, 1 free roam, 2 Chaos Squad).
int LinkHostGameType() { return s_role == 1 ? cfg.gameType : (int)s_hostType; }
// After the host's game ended: who hosts it next, of the players still in it at the end (the host excluded): the one
// with the lowest link address, the same answer on every one of their games. False: no one else was left in it.
bool LinkNextHost(bool* me, char* name, size_t n) {
    EnterCriticalSection(&s_cs); const Seen* best = nullptr; int others = 0;
    for (const Seen& x : s_seen) { if (x.v == s_seenHost) continue; if (x.v != s_me) others++; if (!best || x.v < best->v) best = &x; }
    bool ok = best && others > 0; if (ok) { *me = best->v == s_me; snprintf(name, n, "%s", best->name); }
    LeaveCriticalSection(&s_cs); return ok;
}
// The game this PC was last a guest in: its invite code, group, public or not, and kind (0 story, 1 free roam, 2 Chaos Squad).
bool LinkLastGame(char* code, size_t cn, char* group, size_t gn, bool* pub, int* type) {
    EnterCriticalSection(&s_idLock); snprintf(code, cn, "%s", s_gameCode); snprintf(group, gn, "%s", s_gameGroup); *pub = s_gamePub; LeaveCriticalSection(&s_idLock);
    *type = s_seenType; return *code != 0;
}
// This PC's hero's position, every half second while playing (OnlineTick).
void LinkSendPos(const float* xyz, float yaw) {
    if (!s_role) return;
    EnterCriticalSection(&s_cs);
    std::string b; Put32(b, s_me); b.append((const char*)xyz, 12); b.append((const char*)&yaw, 4);      // (2.05: the heading too; older versions read the first 12)
    if (Member* m = FindMember(s_me)) { memcpy(m->pos, xyz, 12); m->posAt = GetTickCount64(); m->yaw = yaw; m->hasYaw = true; Trail(*m); }
    if (s_role == 1) Broadcast(Frame(tPos, b), -1); else Queue(0, Frame(tPos, b));
    LeaveCriticalSection(&s_cs);
}
// Guests: where the host's hero is (told 4 times a second while the host plays), if it was told in the last 10 seconds.
bool LinkHostPos(float* xyz) {
    if (s_role < 2) return false;
    EnterCriticalSection(&s_cs); bool ok = false;
    if (Member* m = FindMember(s_hostV)) if (m->posAt && GetTickCount64() - m->posAt < 10000) { memcpy(xyz, m->pos, 12); ok = true; }
    LeaveCriticalSection(&s_cs); return ok;
}
// Something this player did that every player gets (kind 1: a collectable): the host passes it on to everybody.
void LinkShare(int kind, const void* d, size_t n) {
    if (s_role != 1 && s_role != 3) return;
    EnterCriticalSection(&s_cs);
    std::string b; Put32(b, s_me); b.push_back((char)kind); b.append((const char*)d, n);
    if (s_role == 1) Broadcast(Frame(tShare, b), -1); else Queue(0, Frame(tShare, b));
    LeaveCriticalSection(&s_cs);
}
// The name this PC's player is shown with (numbered when two players have the same name); null when not in a game.
const char* LinkMyName() {
    static char out[40]; const char* r = nullptr;
    EnterCriticalSection(&s_cs);
    for (auto& m : s_members) if (m.v == s_me && *m.name) { memcpy(out, m.name, 40); out[39] = 0; r = out; }
    LeaveCriticalSection(&s_cs); return r;
}
// The other player's name when exactly one other player is in the game.
const char* LinkOnlyOtherName() {
    static char out[40]; int n = 0;
    EnterCriticalSection(&s_cs);
    for (auto& m : s_members) if (m.v != s_me) { memcpy(out, m.name, 40); out[39] = 0; n++; }
    LeaveCriticalSection(&s_cs); return n == 1 && *out ? out : nullptr;
}
#ifdef SOR_DEV
void LinkLogMembers() {
    EnterCriticalSection(&s_cs);
    for (auto& m : s_members) Log("dev: link member %08x \"%s\"%s steam %016llx", m.v, m.name, m.v == s_me ? " (this PC)" : "", (unsigned long long)m.steam);
    LeaveCriticalSection(&s_cs);
}
#endif
// The name of the other player whose hero is nearest this place (within maxDist metres, told in the last 3 seconds).
// The pause menu's map (SOR_MAP_ALLIES): every other player's name, position and heading (where their game told it in
// the last 10 seconds), records split by \x1e, fields by \x1f. self: this PC's player too (developer tests).
int LinkMapPlayers(char* out, int cap, bool self) {
    int k = 0, n = 0; ULONGLONG now = GetTickCount64(); out[0] = 0;
    EnterCriticalSection(&s_cs);
    for (auto& m : s_members) {
        if ((m.v == s_me && !self) || !m.posAt || now - m.posAt > 10000) continue;
        int w = snprintf(out + k, cap - k, "%s%s\x1f%.1f\x1f%.1f\x1f%.1f\x1f%.1f", n ? "\x1e" : "", m.name, m.pos[0], m.pos[1], m.pos[2], m.hasYaw ? m.yaw : 0.f);
        if (w < 0 || k + w >= cap) break; k += w; n++;
    }
    LeaveCriticalSection(&s_cs); return n;
}
// Where the named player's hero is, as their game last told (in the last 10 seconds).
bool LinkPosOf(const char* name, float* xyz) {
    bool ok = false; ULONGLONG now = GetTickCount64(); EnterCriticalSection(&s_cs);
    for (auto& m : s_members) if (m.v != s_me && m.posAt && now - m.posAt < 10000 && !strncmp(m.name, name, 40)) { memcpy(xyz, m.pos, 12); ok = true; break; }
    LeaveCriticalSection(&s_cs); return ok;
}
// The other players' heroes where their games last told (in the last 3 seconds), for the name tags (players.cpp).
int LinkPlaces(char (*names)[40], float (*pos)[3], int max) {
    int k = 0; ULONGLONG now = GetTickCount64(); EnterCriticalSection(&s_cs);
    for (auto& m : s_members) {
        if (m.v == s_me || !m.posAt || now - m.posAt > 3000 || k >= max) continue;
#ifdef SOR_DEV
        if ((m.v & 0xffffff00) == 0x7f5a0200) continue;            // test players (tpbots) have no hero
#endif
        memcpy(names[k], m.name, 40); names[k][39] = 0; memcpy(pos[k], m.pos, 12); k++;
    }
    LeaveCriticalSection(&s_cs); return k;
}
const char* LinkNameNear(const float* xyz, float maxDist) {
    static char out[40]; const char* r = nullptr; float best = maxDist * maxDist; ULONGLONG now = GetTickCount64();
    EnterCriticalSection(&s_cs);
    for (auto& m : s_members) {
        if (m.v == s_me || !m.posAt || now - m.posAt > 3000) continue;
        float dx = m.pos[0] - xyz[0], dy = m.pos[1] - xyz[1], dz = m.pos[2] - xyz[2], d = dx * dx + dy * dy + dz * dz;
        if (d < best) { best = d; memcpy(out, m.name, 40); out[39] = 0; r = out; }
    }
    LeaveCriticalSection(&s_cs);
    return r;
}
#ifdef SOR_DEV
// Dev: test players who only knock on this PC's door (no game behind them), to check how many the host lets in.
// "fakejoin <n>": n more; "fakejoin 0": they all leave.
int g_fakeNameFrom = 0;
void LinkFakeJoin(int n) {
    static std::vector<SOCKET> fakes;
    if (n <= 0) { for (SOCKET f : fakes) closesocket(f); Log("dev: %d test players left", (int)fakes.size()); fakes.clear(); return; }
    uint16_t port = s_serverPort; if (s_role != 1 || !port) { Log("dev: fakejoin needs a hosted game"); return; }
    for (int i = 0; i < n; i++) {
        SOCKET f = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (f == INVALID_SOCKET) break;
        DWORD to = 1000; setsockopt(f, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
        sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(0x7f000001);
        if (connect(f, (sockaddr*)&a, sizeof a)) { Log("dev: test player %d could not connect (%d)", i + 1, WSAGetLastError()); closesocket(f); continue; }
        uint32_t v = 0x7f5a0100 + (uint32_t)fakes.size() + 1; char name[40] = {}; if (g_fakeNameFrom > 0) snprintf(name, sizeof name, "Player %d", g_fakeNameFrom + (int)fakes.size()); else snprintf(name, sizeof name, "Tester %d", (int)fakes.size() + 1);
        std::string h; Put32(h, kMagic); Put16(h, kProto); Put32(h, v); char ver[16] = {}; strncpy(ver, SOR_VERSION, 15); h.append(ver, 16);
        h.append(name, 40); char sec[16] = {}; strncpy(sec, s_secret, 15); h.append(sec, 16); uint64_t st = 0; h.append((const char*)&st, 8);
        std::string fr = Frame(tHello, h); send(f, fr.data(), (int)fr.size(), 0);
        char buf[512]; int got = recv(f, buf, sizeof buf, 0);
        if (got >= 5 && buf[4] == tWelcome) { Log("dev: %s was let in", name); fakes.push_back(f);
            // keep it in the game: a ping every 5 seconds (the host drops a player it has not heard from for 20) and
            // everything the host sends read and thrown away
            CloseHandle(CreateThread(nullptr, 0, [](void* p) -> DWORD { SOCKET s = (SOCKET)(uintptr_t)p; char b[4096];
                for (;;) { std::string pg = Frame(tPing, std::string(8, '\0')); if (send(s, pg.data(), (int)pg.size(), 0) <= 0) break;
                    ULONGLONG until = GetTickCount64() + 5000; while (GetTickCount64() < until) { int r = recv(s, b, sizeof b, 0); if (r == 0 || (r < 0 && WSAGetLastError() != WSAETIMEDOUT)) return 0; } }
                return 0; }, (void*)(uintptr_t)f, 0, nullptr)); }
        else if (got >= 5 && buf[4] == tRefuse) { char why[129] = {}; memcpy(why, buf + 5, got - 5 < 128 ? got - 5 : 128); Log("dev: %s was turned away: %s", name, why); closesocket(f); }
        else { Log("dev: %s got no answer (%d bytes)", name, got); closesocket(f); }
        Sleep(150);
    }
    EnterCriticalSection(&s_cs); int k = (int)s_members.size(); LeaveCriticalSection(&s_cs);
    Log("dev: the host has %d player(s), up to %d", k, (int)s_max);
}
// Dev: test players for teleport requests ("tpbots <n> [first number]"): like fakejoin, but they play their part of
// the teleport protocol (tp.cpp) and say where their hero is (where the host's hero stood 3 s before, so a teleport
// to one lands on real ground). Each answers requests by its mode ("tpbot <i> mode accept|decline|ignore [ms]") and
// can ask ("tpbot <i> req <name>", "tpbot <i> cancel"). They have no game: a "go" to one is answered "done" in place.
struct Bot { SOCKET s; uint32_t v; char name[40]; volatile LONG mode; volatile LONG ms; uint32_t outId, outTo; volatile LONG bad; float off[3]; };
static Bot s_bots[8]; static int s_botN = 0; static SRWLOCK s_botLock = SRWLOCK_INIT;
static void BotSend(Bot& b, int type, const std::string& body) { std::string f = Frame(type, body); AcquireSRWLockExclusive(&s_botLock); send(b.s, f.data(), (int)f.size(), 0); ReleaseSRWLockExclusive(&s_botLock); }
static std::string TpMsg(int op, uint32_t id, uint32_t from, uint32_t to) { std::string m; m.push_back((char)op); Put32(m, id); Put32(m, from); Put32(m, to); return m; }
static DWORD WINAPI BotThread(void* p) {
    Bot& b = *(Bot*)p; std::string in; char buf[8192]; ULONGLONG nextPos = 0, nextPing = 0;
    struct Ans { uint32_t id, from; ULONGLONG due; }; std::vector<Ans> todo;
    for (;;) {
        ULONGLONG now = GetTickCount64();
        if (now >= nextPing) { nextPing = now + 2000; BotSend(b, tPing, std::string(8, '\0')); }
        if (now >= nextPos) { nextPos = now + 250; float t[48][3]; ULONGLONG at[48]; int k = LinkTrail(s_me, t, at, 48);
            if (k) { int j = k > 12 ? 12 : k - 1; float pp[3]; memcpy(pp, t[j], 12); if (b.bad) pp[1] = -100.f; for (int c = 0; c < 3; c++) pp[c] += b.off[c];      // "bad": under the city; "at": moved by an offset
                std::string body; Put32(body, b.v); body.append((const char*)pp, 12); float yaw = 0; body.append((const char*)&yaw, 4); BotSend(b, tPos, body); } }
        for (size_t i = 0; i < todo.size(); ) if (now >= todo[i].due) { std::string m = TpMsg(3, todo[i].id, todo[i].from, b.v); m.push_back(b.mode == 1 ? 1 : 0); BotSend(b, tTp, m);
            Log("dev: %s %s the request %u", b.name, b.mode == 1 ? "accepts" : "declines", todo[i].id); todo.erase(todo.begin() + i); } else i++;
        int r = recv(b.s, buf, sizeof buf, 0);
        if (r == 0 || (r < 0 && WSAGetLastError() != WSAETIMEDOUT)) { Log("dev: %s is gone", b.name); return 0; }
        if (r > 0) in.append(buf, r);
        while (in.size() >= 5) { uint32_t len = Get32(in.data()); if (in.size() < 4 + len) break; std::string f = in.substr(4, len); in.erase(0, 4 + len);
            if ((uint8_t)f[0] != tTp || f.size() < 14) continue;
            int op = (uint8_t)f[1]; uint32_t id = Get32(f.data() + 2), from = Get32(f.data() + 6), to = Get32(f.data() + 10);
            if (op == 10 && to == b.v) { Log("dev: %s is asked by %08x (request %u)", b.name, from, id); if (b.mode == 1 || b.mode == 2) todo.push_back({ id, from, now + (ULONGLONG)b.ms }); }
            else if (op == 11 && from == b.v && id == b.outId) { float t[48][3]; ULONGLONG at[48]; int k = LinkTrail(to, t, at, 48); float pos[3] = {}; if (k) memcpy(pos, t[0], 12);
                Log("dev: %s got \"go\" (request %u): done in place (a test player has no hero)", b.name, id);
                std::string m = TpMsg(4, id, b.v, to); m.push_back(1); m.append((const char*)pos, 12); BotSend(b, tTp, m); b.outId = 0; }
            else if (op == 11) Log("dev: %s got a \"go\" that is not for its request (%u): ignored", b.name, id);
            else if (op == 12) { Log("dev: %s: request %u ended (reason %d)", b.name, id, f.size() > 14 ? (uint8_t)f[14] : 0); if (id == b.outId && from == b.v) b.outId = 0; }
            else if (op == 13) Log("dev: %s saw %08x teleport to %08x", b.name, from, to);
        }
    }
}
void LinkTpBots(int n, int firstNum) {
    uint16_t port = s_serverPort; if (s_role != 1 || !port) { Log("dev: tpbots needs a hosted game"); return; }
    for (int i = 0; i < n && s_botN < 8; i++) {
        Bot& b = s_bots[s_botN]; SOCKET f = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (f == INVALID_SOCKET) break;
        DWORD to = 50; setsockopt(f, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
        sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(0x7f000001);
        if (connect(f, (sockaddr*)&a, sizeof a)) { closesocket(f); continue; }
        b.s = f; b.v = 0x7f5a0200 + (uint32_t)s_botN + 1; snprintf(b.name, 40, "Bot%d", firstNum + s_botN); b.mode = 1; b.ms = 800; b.outId = 0; b.bad = 0; b.off[0] = b.off[1] = b.off[2] = 0;
        std::string h; Put32(h, kMagic); Put16(h, kProto); Put32(h, b.v); char ver[16] = {}; strncpy(ver, SOR_VERSION, 15); h.append(ver, 16);
        char nm[40] = {}; memcpy(nm, b.name, 39); h.append(nm, 40); char sec[16] = {}; strncpy(sec, s_secret, 15); h.append(sec, 16); uint64_t st = 0; h.append((const char*)&st, 8);
        std::string fr = Frame(tHello, h); send(f, fr.data(), (int)fr.size(), 0);
        s_botN++; CloseHandle(CreateThread(nullptr, 0, BotThread, &b, 0, nullptr)); Sleep(150);
        Log("dev: %s (%08x) joins", b.name, b.v);
    }
}
void LinkTpBot(int i, const char* what, const char* arg, const char* arg2) {
    if (i < 1 || i > s_botN || !what) { Log("dev: no test player %d", i); return; }
    Bot& b = s_bots[i - 1];
    if (!strcmp(what, "mode") && arg) { InterlockedExchange(&b.mode, !strcmp(arg, "accept") ? 1 : !strcmp(arg, "decline") ? 2 : 0); if (arg2) InterlockedExchange(&b.ms, atoi(arg2)); Log("dev: %s answers: %s", b.name, arg); }
    else if (!strcmp(what, "req") && arg) {
        uint32_t to = 0; EnterCriticalSection(&s_cs); for (auto& m : s_members) if (!strcmp(m.name, arg)) to = m.v; LeaveCriticalSection(&s_cs);
        if (!to) { Log("dev: %s: no player %s", b.name, arg); return; }
        static uint32_t ids = 9000; b.outId = ++ids; b.outTo = to; BotSend(b, tTp, TpMsg(1, b.outId, b.v, to)); Log("dev: %s asks to teleport to %s (request %u)", b.name, arg, b.outId);
    }
    else if (!strcmp(what, "cancel") && b.outId) { BotSend(b, tTp, TpMsg(2, b.outId, b.v, b.outTo)); Log("dev: %s cancels request %u", b.name, b.outId); }
    else if (!strcmp(what, "leave")) { shutdown(b.s, SD_BOTH); Log("dev: %s leaves", b.name); }
    else if (!strcmp(what, "at") && arg) { float o[3] = {}; sscanf(arg, "%f,%f,%f", &o[0], &o[1], &o[2]); memcpy(b.off, o, 12); Log("dev: %s is %.0f %.0f %.0f m from where the host was", b.name, o[0], o[1], o[2]); }
    else if (!strcmp(what, "bad")) { InterlockedExchange(&b.bad, 1); Log("dev: %s now says it is under the city (y -100)", b.name); }
}
void LinkDebugPos(const float* xyz) {
    ULONGLONG now = GetTickCount64(); EnterCriticalSection(&s_cs);
    for (auto& m : s_members) { float dx = m.pos[0] - xyz[0], dy = m.pos[1] - xyz[1], dz = m.pos[2] - xyz[2];
        Log("dev: marker %.1f %.1f %.1f; %s%s at %.1f %.1f %.1f (%.0f m, %llu ms old)", xyz[0], xyz[1], xyz[2], m.name, m.v == s_me ? " (me)" : "",
            m.pos[0], m.pos[1], m.pos[2], sqrtf(dx * dx + dy * dy + dz * dz), m.posAt ? now - m.posAt : 0ull); }
    LeaveCriticalSection(&s_cs);
}
#endif
// Story missions in a free roam game (story.cpp): joins are held at 4 while one runs, and players can be sent back to
// the title screen (they get the reason, leave by themselves, and the host closes their connection 3 s later).
void LinkStoryCap(int cap) {
    if (InterlockedExchange(&s_cap, cap) != cap) Log("Link: %s", cap ? "joins held at 4 players for the host's story mission" : "joins open to the game's full size again");
}
int LinkStoryCapNow() { return s_cap; }
bool LinkKick(uint32_t v, const char* why) {
    EnterCriticalSection(&s_cs); bool ok = false;
    if (s_role == 1) for (int i = 0; i < (int)s_conns.size(); i++) if (s_conns[i].s != INVALID_SOCKET && s_conns[i].v == v) {
        std::string b(why ? why : ""); b.resize(128); Queue(i, Frame(tKick, b)); s_conns[i].kickAt = GetTickCount64() + 3000; ok = true;
        if (Member* m = FindMember(v)) Log("Link: %s is sent back to the title screen (the host's story mission)", m->name);
    }
    LeaveCriticalSection(&s_cs); return ok;
}
// The other players (not this PC's), in the order they joined.
int LinkOthers(uint32_t* vs, char (*names)[40], int max) {
    EnterCriticalSection(&s_cs); int k = 0;
    for (auto& m : s_members) if (m.v != s_me && k < max) { vs[k] = m.v; memcpy(names[k], m.name, 40); names[k][39] = 0; k++; }
    LeaveCriticalSection(&s_cs); return k;
}
int LinkPlayers() { EnterCriticalSection(&s_cs); int n = (int)s_members.size(); LeaveCriticalSection(&s_cs); return n; }
int LinkNames(char (*out)[40], int max) { EnterCriticalSection(&s_cs); int k = 0; for (auto& m : s_members) if (k < max) { memcpy(out[k], m.name, 40); out[k][39] = 0; k++; } LeaveCriticalSection(&s_cs); return k; }
void LinkTraffic(long* in, long* out) { *in = s_bytesIn; *out = s_bytesOut; }
// ---- teleport requests (tp.cpp): a guest's message goes to the host; the host's to one player (itself included)
void LinkTpToHost(const std::string& body) {
    extern void TpHostReceive(uint32_t, const char*, size_t);
    if (s_role == 1) { TpHostReceive(s_me, body.data(), body.size()); return; }
    if (s_role != 3) return;
    EnterCriticalSection(&s_cs); Queue(0, Frame(tTp, body)); LeaveCriticalSection(&s_cs);
}
void LinkTpToPlayer(uint32_t v, const std::string& body) {
    extern void TpClientReceive(const char*, size_t);
    if (s_role != 1) return;
    if (v == s_me) { TpClientReceive(body.data(), body.size()); return; }
    EnterCriticalSection(&s_cs); int r = Route(v); if (r >= 0) Queue(r, Frame(tTp, body)); LeaveCriticalSection(&s_cs);
}
// A player's name by link address (false: not in the game).
bool LinkNameOf(uint32_t v, char* out, size_t n) {
    EnterCriticalSection(&s_cs); Member* m = FindMember(v); if (m) snprintf(out, n, "%s", m->name); LeaveCriticalSection(&s_cs); return m != nullptr;
}
uint32_t LinkHostV() { return s_role == 1 ? s_me : s_hostV; }
// The other players with their link addresses and names, in the order they joined (this PC's player left out).
int LinkPlayersV(uint32_t* vs, char (*names)[40], int max, bool withMe) {
    EnterCriticalSection(&s_cs); int k = 0;
    for (auto& m : s_members) if ((withMe || m.v != s_me) && k < max) { vs[k] = m.v; memcpy(names[k], m.name, 40); names[k][39] = 0; k++; }
    LeaveCriticalSection(&s_cs); return k;
}
// Where a player's hero was (their game tells it 4 times a second), newest first, for the last 12 seconds.
int LinkTrail(uint32_t v, float (*pos)[3], ULONGLONG* at, int max) {
    EnterCriticalSection(&s_cs); int k = 0; ULONGLONG now = GetTickCount64();
    if (Member* m = FindMember(v)) for (int i = 0; i < m->trailN && k < max; i++) {
        int j = (m->trailHead - 1 - i + 96) % 48; if (now - m->trailAt[j] > 12000) break;
        memcpy(pos[k], m->trail[j], 12); at[k] = m->trailAt[j]; k++;
    }
    LeaveCriticalSection(&s_cs); return k;
}

int LinkSpots(uint32_t v, float (*pos)[3], int max) {
    EnterCriticalSection(&s_cs); int k = 0;
    if (Member* m = FindMember(v)) for (int i = 0; i < m->spotN && k < max; i++) memcpy(pos[k++], m->spots[(m->spotHead - 1 - i + 32) % 16], 12);
    LeaveCriticalSection(&s_cs); return k;
}

// ------------------------------------------------------------ the game's sockets
static uint16_t LocalPort(SOCKET s) {
    auto it = s_udpPort.find(s); if (it != s_udpPort.end() && it->second) return it->second;
    sockaddr_in me = {}; int l = sizeof me; if (getsockname(s, (sockaddr*)&me, &l)) return 0;
    uint16_t p = ntohs(me.sin_port); s_udpPort[s] = p; return p;
}
// sendto: another player's address, or the room search, goes over the link while there is one.
bool LinkSendTo(SOCKET s, const char* buf, int len, const sockaddr* a) {
    if (!s_role || !a || a->sa_family != AF_INET || len < 0) return false;
    uint32_t ip = ntohl(((const sockaddr_in*)a)->sin_addr.s_addr); uint16_t port = ntohs(((const sockaddr_in*)a)->sin_port);
    bool search = ((ip >> 28) == 14 || (ip & 0xff) == 0xff) && port == 59003;      // RoomListLan's search
    if (!search && !IsVirtual(ip)) return false;
    EnterCriticalSection(&s_cs);
    uint16_t from = LocalPort(s);
    if (search) {   // the room search: only the host's game answers it
        if (s_role == 1) { LeaveCriticalSection(&s_cs); return true; }   // the host does not search its own game
        std::string b; Put32(b, s_me); Put16(b, from); Put32(b, 0); Put16(b, port); b.append(buf, len); Queue(0, Frame(tUdp, b));
        static int shown = 0; if (shown++ < 4) Log("Link: room search sent to the host");
    } else if (ip == s_me) {
        Deliver(s_me, from, port, buf, len);
    } else {
        int r = Route(ip);
        if (r >= 0) { std::string b; Put32(b, s_me); Put16(b, from); Put32(b, ip); Put16(b, port); b.append(buf, len); Queue(r, Frame(tUdp, b)); }
    }
    LeaveCriticalSection(&s_cs);
    return true;
}
// connect: to another player's address -> to this copy's front door, remembering where it was meant for. True when
// handled (*result is connect's result, with WinSock's error code kept for the game).
typedef int (WSAAPI *connect_t)(SOCKET, const sockaddr*, int);
bool LinkConnect(SOCKET s, const sockaddr* a, int n, int* result, connect_t real) {
    if (!s_role || !a || a->sa_family != AF_INET || n < (int)sizeof(sockaddr_in)) return false;
    uint32_t ip = ntohl(((const sockaddr_in*)a)->sin_addr.s_addr); uint16_t port = ntohs(((const sockaddr_in*)a)->sin_port);
    if (!IsVirtual(ip) || ip == s_me) return false;
    EnterCriticalSection(&s_cs);
    bool ok = OpenDoor() && FindMember(ip) != nullptr;
    sockaddr_in me = {}; int l = sizeof me;
    if (ok && (getsockname(s, (sockaddr*)&me, &l) || !me.sin_port)) {     // not bound yet: bind it so its port is known
        sockaddr_in lo = {}; lo.sin_family = AF_INET; lo.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ok = bind(s, (sockaddr*)&lo, sizeof lo) == 0; l = sizeof me; if (ok) ok = getsockname(s, (sockaddr*)&me, &l) == 0;
    }
    if (ok) { ULONGLONG now = GetTickCount64(); for (auto it = s_pending.begin(); it != s_pending.end();) { if (now - it->second.at > 30000) it = s_pending.erase(it); else ++it; }
        s_pending[ntohs(me.sin_port)] = { ip, port, now }; }
    uint16_t door = s_doorPort;
    LeaveCriticalSection(&s_cs);
    if (!ok) { char t[24]; IpText(ip, t, sizeof t); Log("Link: the game connects to %s port %d, who is not in the game", t, port); return false; }
    sockaddr_in d = {}; d.sin_family = AF_INET; d.sin_addr.s_addr = htonl(INADDR_LOOPBACK); d.sin_port = htons(door);
    *result = real(s, (sockaddr*)&d, sizeof d);
    return true;
}
// recvfrom: a packet another player's game sent, if one waits for this socket.
int LinkRecvFrom(SOCKET s, char* buf, int len, sockaddr* from, int* fromLen) {
    if (!s_mail) return -2;
    EnterCriticalSection(&s_cs);
    int r = -2; uint16_t port = LocalPort(s);
    auto it = port ? s_inbox.find(port) : s_inbox.end();
    if (it != s_inbox.end() && !it->second.empty()) {
        Packet& p = it->second.front(); int n = (int)p.data.size() < len ? (int)p.data.size() : len;
        memcpy(buf, p.data.data(), n);
        if (from && fromLen && *fromLen >= (int)sizeof(sockaddr_in)) { sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(p.v); a.sin_port = htons(p.port); memcpy(from, &a, sizeof a); *fromLen = sizeof a; }
        it->second.pop_front(); InterlockedDecrement(&s_mail); r = n;
    }
    LeaveCriticalSection(&s_cs);
    return r;
}
static bool HasMail(SOCKET s) {
    uint16_t port = LocalPort(s); if (!port) return false;
    auto it = s_inbox.find(port); return it != s_inbox.end() && !it->second.empty();
}
static int WSAAPI Hook_select(int nfds, fd_set* rd, fd_set* wr, fd_set* ex, const timeval* tv) {
    if (!rd || !rd->fd_count || !s_mail || !FromGame(__builtin_return_address(0))) return o_select(nfds, rd, wr, ex, tv);
    EnterCriticalSection(&s_cs);
    SOCKET ready[FD_SETSIZE]; u_int nr = 0;
    for (u_int i = 0; i < rd->fd_count; i++) if (HasMail(rd->fd_array[i])) ready[nr++] = rd->fd_array[i];
    LeaveCriticalSection(&s_cs);
    if (!nr) return o_select(nfds, rd, wr, ex, tv);
    timeval zero = { 0, 0 };
    fd_set r2 = *rd; int k = o_select(nfds, &r2, wr, ex, &zero);
    if (k < 0) { r2.fd_count = 0; k = 0; if (wr) wr->fd_count = 0; if (ex) ex->fd_count = 0; }
    int extra = 0;
    for (u_int i = 0; i < nr; i++) { bool have = false; for (u_int j = 0; j < r2.fd_count; j++) if (r2.fd_array[j] == ready[i]) have = true;
        if (!have && r2.fd_count < FD_SETSIZE) { r2.fd_array[r2.fd_count++] = ready[i]; extra++; } }
    *rd = r2; return k + extra;
}
static int WSAAPI Hook_listen(SOCKET s, int backlog) {
    int r = o_listen(s, backlog);
    if (r == 0 && FromGame(__builtin_return_address(0))) {
        sockaddr_in me = {}; int l = sizeof me; getsockname(s, (sockaddr*)&me, &l); uint16_t port = ntohs(me.sin_port);
        if (port && port != 7533 && port != 7534) {     // (7533/7534: Scaleform's profiler, not the game)
            Log("net: the game listens for players on TCP port %d", port);
            EnterCriticalSection(&s_cs);
            bool have = false; for (uint16_t p : s_myListen) if (p == port) have = true;
            if (!have) { s_myListen.push_back(port); if (s_myListen.size() > 16) s_myListen.erase(s_myListen.begin()); }
            if (Member* m = FindMember(s_me)) { bool h2 = false; for (uint16_t p : m->listen) if (p == port) h2 = true; if (!h2) m->listen.push_back(port); }
            if (s_role) { std::string b; Put32(b, s_me); Put16(b, port);
                if (s_role == 1) { Member* m = FindMember(s_me); if (m) Broadcast(Frame(tMember, MemberBody(*m)), -1); } else Queue(0, Frame(tListen, b)); }
            LeaveCriticalSection(&s_cs);
        }
    }
    return r;
}
static int WSAAPI Hook_closesocket(SOCKET s) {
    if (FromGame(__builtin_return_address(0))) { EnterCriticalSection(&s_cs); s_udpPort.erase(s); LeaveCriticalSection(&s_cs); }
    return o_closesocket(s);
}
// The game looks up its own computer's name once at start to learn its address: it gets this copy's own address.
static hostent* WSAAPI Hook_ghbn(const char* name) {
    static char host[256]; if (!*host) gethostname(host, sizeof host);
    if (name && s_me && FromGame(__builtin_return_address(0)) && (!_stricmp(name, host) || !*name)) {
        static in_addr addr; static char* list[2]; static hostent he; static char nm[256];
        addr.s_addr = htonl(s_me); list[0] = (char*)&addr; list[1] = nullptr; snprintf(nm, sizeof nm, "%s", name);
        he.h_name = nm; he.h_aliases = list + 1; he.h_addrtype = AF_INET; he.h_length = 4; he.h_addr_list = list;
        char ip[24]; IpText(s_me, ip, sizeof ip); Log("Link: the game's own address is %s (players reach each other through the mod)", ip);
        return &he;
    }
    return o_ghbn(name);
}
void InstallLink() {
    InitializeCriticalSection(&s_cs);
    LARGE_INTEGER q; QueryPerformanceCounter(&q); uint32_t r = (uint32_t)(q.QuadPart ^ (q.QuadPart >> 21) ^ GetCurrentProcessId() * 2654435761u ^ GetTickCount() * 40503u);
    s_me = (127u << 24) | ((64 + r % 62) << 16) | ((1 + (r >> 8) % 253) << 8) | (1 + (r >> 16) % 253);
    HookExport("ws2_32.dll", "select", (void*)Hook_select, (void**)&o_select);
    HookExport("ws2_32.dll", "listen", (void*)Hook_listen, (void**)&o_listen);
    HookExport("ws2_32.dll", "closesocket", (void*)Hook_closesocket, (void**)&o_closesocket);
    HookExport("ws2_32.dll", "gethostbyname", (void*)Hook_ghbn, (void**)&o_ghbn);
}
