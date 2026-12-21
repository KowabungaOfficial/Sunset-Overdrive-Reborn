// Teleport requests (2.14): any player asks to teleport to another; the other player says yes or no; only then, and
// only that player, moves. Up to 8 players, every direction alike (host to guest, guest to host, guest to guest).
//
// The host is the referee. A guest's request, answer, cancel and "done" go to the host (link.cpp, tTp); the host checks
// them and tells the players what happens: the request to the player asked (ASK), "go" to the player who asked (GO),
// the end of a request (END: declined, expired, cancelled, a player left, not allowed now, wait...), and to everyone that
// a player teleported (MOVED). A player's game moves only its own hero, and only for a GO that answers the request it
// made itself (no forced or repeated teleports). The host's own requests and answers take the same path, inside its PC.
//
// Rules (the host's): one request a player at a time; a new one TeleportCooldown seconds after the last (10 by
// default); unanswered requests end after 15 s; a player asked by several waits with them in the order they came.
// While a story mission runs in the host's world (story co-op or free roam) a teleport can only be to the host: the
// host leads the mission, and nobody skips ahead of it (the host cannot teleport away from it either). Nobody teleports
// or takes a teleport in a cutscene, while loading, or with no hero (respawning). Requests end when either player
// leaves, the game ends, or the game goes on with a new host.
//
// Where the player lands (coop.cpp): a place near the other player where that player's hero stood a moment ago (their
// game tells where their hero is 4 times a second): not inside walls, not under the city, not in the air.
#include "common.h"
#include <string>
#include <vector>
#include <math.h>

int LinkRole(); uint32_t LinkMe(); uint32_t LinkHostV(); bool LinkNameOf(uint32_t, char*, size_t); bool InWorld(); bool InCutscene();
void LinkTpToHost(const std::string&); void LinkTpToPlayer(uint32_t, const std::string&); int LinkHostGameType();
int LinkPlayersV(uint32_t*, char (*)[40], int, bool);

enum { kReq = 1, kCancel, kAnswer, kDone,                          // a player to the host
       kAsk = 10, kGo, kEnd, kMoved, kSent };                      // the host to a player
enum { eDeclined = 1, eExpired, eCancelled, eLeft, eRule, eCooldown, eBusy, eFailed, eGone, eNotNow, eSelf };
static const ULONGLONG kExpireMs = 15000;

static std::string Msg(int op, uint32_t id, uint32_t from, uint32_t to) {
    std::string b; b.push_back((char)op); b.append((const char*)&id, 4); b.append((const char*)&from, 4); b.append((const char*)&to, 4); return b;
}
static uint32_t U32(const char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
// Time since a moment, never "negative": another thread can note a request a moment after this one read the clock.
static ULONGLONG Since(ULONGLONG now, ULONGLONG at) { return now > at ? now - at : 0; }
static void NameOf(uint32_t v, char* out) { if (!LinkNameOf(v, out, 40)) snprintf(out, 40, "A player"); }
static const char* Why(int e) {
    switch (e) {
    case eDeclined: return "declined"; case eExpired: return "no answer in 15 seconds"; case eCancelled: return "cancelled";
    case eLeft: return "a player left"; case eRule: return "a story mission is on: teleports go to the host only"; case eCooldown: return "too soon after the last request";
    case eBusy: return "one request at a time"; case eFailed: return "the teleport did not happen"; case eGone: return "that player is not in the game";
    case eNotNow: return "not now (a cutscene, a loading screen, or no hero)"; case eSelf: return "that is you";
    }
    return "ended";
}

// ------------------------------------------------------------ this player's side
static SRWLOCK s_lock = SRWLOCK_INIT;
struct In { uint32_t id, from; char name[40]; ULONGLONG at; };
static std::vector<In> s_in;                                  // requests to this player, oldest first
static struct { uint32_t id, to; char name[40]; int state; ULONGLONG at; } s_out = {};   // this player's request: 0 none, 1 sent, 2 accepted (moving)
static uint32_t s_nextId = 1;
static volatile LONG s_focus = 0, s_choice = 0;               // the panel takes the keyboard / mouse / controller (F6), and which button is chosen
static ULONGLONG s_coolUntil = 0;                             // the host said: wait until then

// Can this player teleport or take a teleport now? (why: the reason when not). Worked out on the game thread every
// tick (TpTick): the hero is the game's, read there only.
bool CoopMyHeroPos(float*);
static volatile LONG s_able = 0;
static const char* AbleWhy(int c) { return c == 1 ? "you are not in the world (a loading screen or a menu)" : c == 2 ? "a cutscene is playing" : c == 3 ? "your hero is not in the world (respawning)" : ""; }
static int AbleNow() { float p[3]; return !InWorld() ? 1 : InCutscene() ? 2 : !CoopMyHeroPos(p) ? 3 : 0; }      // game thread
// This player's hero, where it was at the last game tick (radar.cpp reads it from the menu's thread).
static SRWLOCK s_posLock = SRWLOCK_INIT; static float s_myPos[3]; static bool s_myPosOk = false;
bool TpMyPos(float* out) { AcquireSRWLockShared(&s_posLock); bool ok = s_myPosOk; if (ok) memcpy(out, s_myPos, 12); ReleaseSRWLockShared(&s_posLock); return ok; }
static bool Able(const char** why) { int c = s_able; *why = AbleWhy(c); return c == 0; }
// Teleport to the named player: the request goes to the host.
bool TpRequest(uint32_t to) {
    char name[40]; const char* why = nullptr; char t[160];
    if (LinkRole() != 1 && LinkRole() != 3) { OverlayNotify("Teleport requests work in an online game"); return false; }
    if (to == LinkMe()) return false;
    if (!LinkNameOf(to, name, sizeof name)) { OverlayNotify("That player is not in the game any more"); return false; }
    if (!Able(&why)) { snprintf(t, sizeof t, "Can't ask to teleport now: %s", why); OverlayNotify(t); return false; }
    ULONGLONG now = GetTickCount64(); uint32_t id;
    AcquireSRWLockExclusive(&s_lock);
    if (s_out.state) { char was[40]; snprintf(was, 40, "%s", s_out.name); ReleaseSRWLockExclusive(&s_lock);
        snprintf(t, sizeof t, "You already asked %s: cancel that request first", was); OverlayNotify(t); return false; }
    if (now < s_coolUntil) { int secs = (int)((s_coolUntil - now + 999) / 1000); ReleaseSRWLockExclusive(&s_lock);
        snprintf(t, sizeof t, "Wait %d s before asking again", secs); OverlayNotify(t); return false; }
    id = s_nextId++; s_out.id = id; s_out.to = to; snprintf(s_out.name, 40, "%s", name); s_out.state = 1; s_out.at = now;
    ReleaseSRWLockExclusive(&s_lock);
    Log("Teleport: asking %s (request %u)", name, id);
    snprintf(t, sizeof t, "Teleport request sent to %s", name); OverlayNotify(t);
    LinkTpToHost(Msg(kReq, id, LinkMe(), to));
    return true;
}
bool TpRequestByName(const char* name) {
    uint32_t v[8]; char n[8][40]; int k = LinkPlayersV(v, n, 8, false);
    for (int i = 0; i < k; i++) if (!strcmp(n[i], name)) return TpRequest(v[i]);
    char t[96]; snprintf(t, sizeof t, "%s is not in the game", name); OverlayNotify(t); return false;
}
void TpCancel() {
    AcquireSRWLockExclusive(&s_lock);
    if (!s_out.state) { ReleaseSRWLockExclusive(&s_lock); return; }
    uint32_t id = s_out.id, to = s_out.to; char name[40]; snprintf(name, 40, "%s", s_out.name); bool moving = s_out.state == 2; if (!moving) s_out.state = 0;
    ReleaseSRWLockExclusive(&s_lock);
    if (moving) return;                                        // accepted: the move is under way
    Log("Teleport: request %u to %s cancelled", id, name);
    char t[96]; snprintf(t, sizeof t, "Teleport request to %s cancelled", name); OverlayNotify(t);
    LinkTpToHost(Msg(kCancel, id, LinkMe(), to));
}
// Accept or decline the oldest request to this player.
void TpAnswer(bool yes) {
    const char* why = nullptr; char t[160];
    if (yes && !Able(&why)) { snprintf(t, sizeof t, "Can't take a teleport now: %s", why); OverlayNotify(t); return; }
    AcquireSRWLockExclusive(&s_lock);
    if (s_in.empty()) { ReleaseSRWLockExclusive(&s_lock); return; }
    In r = s_in.front(); s_in.erase(s_in.begin());
    if (s_in.empty()) { InterlockedExchange(&s_focus, 0); }
    InterlockedExchange(&s_choice, 0);
    ReleaseSRWLockExclusive(&s_lock);
    Log("Teleport: %s %s's request (%u)", yes ? "accepted" : "declined", r.name, r.id);
    snprintf(t, sizeof t, yes ? "%s is teleporting to you" : "You declined %s's teleport request", r.name); OverlayNotify(t);
    std::string m = Msg(kAnswer, r.id, r.from, LinkMe()); m.push_back(yes ? 1 : 0); LinkTpToHost(m);
}
// The move itself (coop.cpp): this player's hero to a safe place near the other player's. False and a reason when not.
bool CoopTeleportTo(uint32_t v, const char* name, float* landed, char* why, size_t whyN);
static uint32_t s_goId, s_goTo; static char s_goName[40];
static void GoJob(void*) {
    float at[3] = {}; char why[120] = ""; int c = AbleNow();
    bool ok = !c ? CoopTeleportTo(s_goTo, s_goName, at, why, sizeof why) : (snprintf(why, sizeof why, "%s", AbleWhy(c)), false);
    AcquireSRWLockExclusive(&s_lock); if (s_out.id == s_goId) s_out.state = 0; ReleaseSRWLockExclusive(&s_lock);
    char t[160];
    if (ok) { Log("Teleport: moved to %s (request %u), now at %.1f %.1f %.1f", s_goName, s_goId, at[0], at[1], at[2]); snprintf(t, sizeof t, "Teleported to %s", s_goName); }
    else { Log("Teleport: could not move to %s (request %u): %s", s_goName, s_goId, why); snprintf(t, sizeof t, "Could not teleport to %s: %s", s_goName, why); }
    OverlayNotify(t);
    std::string m = Msg(kDone, s_goId, LinkMe(), s_goTo); m.push_back(ok ? 1 : 0); m.append((const char*)at, 12); LinkTpToHost(m);
}
// What the host says (link.cpp, or straight from the host's own side).
void TpClientReceive(const char* p, size_t n) {
    if (n < 13) return;
    int op = (uint8_t)p[0]; uint32_t id = U32(p + 1), from = U32(p + 5), to = U32(p + 9); char t[160], name[40];
    switch (op) {
    case kAsk: {
        if (to != LinkMe()) return;
        NameOf(from, name);
        AcquireSRWLockExclusive(&s_lock);
        bool have = false; for (auto& r : s_in) if (r.id == id && r.from == from) have = true;
        if (!have && s_in.size() < 8) { In r = { id, from, "", GetTickCount64() }; snprintf(r.name, 40, "%s", name); s_in.push_back(r); }
        int queued = (int)s_in.size();
        ReleaseSRWLockExclusive(&s_lock);
        if (!have) Log("Teleport: %s asks to teleport to you (request %u; %d waiting)", name, id, queued);
        break; }
    case kSent: {
        int cool = n >= 14 ? (uint8_t)p[13] : 0;
        AcquireSRWLockExclusive(&s_lock); if (cool) s_coolUntil = GetTickCount64() + cool * 1000ull; ReleaseSRWLockExclusive(&s_lock);
        break; }
    case kGo: {
        AcquireSRWLockExclusive(&s_lock);
        bool mine = from == LinkMe() && s_out.state == 1 && s_out.id == id && s_out.to == to && Since(GetTickCount64(), s_out.at) < 30000;
        if (mine) { s_out.state = 2; s_goId = id; s_goTo = to; snprintf(s_goName, 40, "%s", s_out.name); }
        ReleaseSRWLockExclusive(&s_lock);
        if (!mine) { Log("Teleport: a \"go\" for request %u that this player did not make (or not now): ignored", id); return; }
        Log("Teleport: %s accepted (request %u): moving", s_goName, id);
        if (!RunOnGameThread(GoJob, nullptr)) { std::string m = Msg(kDone, id, LinkMe(), to); m.push_back(0); m.append(12, '\0'); LinkTpToHost(m);
            AcquireSRWLockExclusive(&s_lock); s_out.state = 0; ReleaseSRWLockExclusive(&s_lock); }
        break; }
    case kEnd: {
        int e = n >= 14 ? (uint8_t)p[13] : 0, secs = n >= 15 ? (uint8_t)p[14] : 0;
        bool aboutMine = false, aboutAsk = false; char other[40] = "";
        AcquireSRWLockExclusive(&s_lock);
        if (from == LinkMe() && s_out.state && s_out.id == id) { aboutMine = true; snprintf(other, 40, "%s", s_out.name); s_out.state = 0;
            if (e == eCooldown && secs) s_coolUntil = GetTickCount64() + secs * 1000ull; }
        for (size_t i = 0; i < s_in.size(); i++) if (s_in[i].id == id && s_in[i].from == from) { aboutAsk = true; snprintf(other, 40, "%s", s_in[i].name); s_in.erase(s_in.begin() + i); break; }
        if (s_in.empty()) InterlockedExchange(&s_focus, 0);
        ReleaseSRWLockExclusive(&s_lock);
        if (aboutMine) {
            Log("Teleport: request %u to %s ended: %s", id, other, Why(e));
            if (e == eDeclined) snprintf(t, sizeof t, "%s declined your teleport request", other);
            else if (e == eExpired) snprintf(t, sizeof t, "%s did not answer your teleport request", other);
            else if (e == eCooldown) snprintf(t, sizeof t, "Wait %d s before asking again", secs);
            else snprintf(t, sizeof t, "Teleport to %s: %s", other, Why(e));
            OverlayNotify(t);
        } else if (aboutAsk) {
            Log("Teleport: %s's request %u ended: %s", other, id, Why(e));
            if (e == eCancelled) { snprintf(t, sizeof t, "%s cancelled their teleport request", other); OverlayNotify(t); }
            else if (e == eExpired) { snprintf(t, sizeof t, "%s's teleport request expired", other); OverlayNotify(t); }
        }
        break; }
    case kMoved: {
        float at[3] = {}; if (n >= 25) memcpy(at, p + 13, 12);
        { extern void RadarPlayerMoved(uint32_t); RadarPlayerMoved(from); }       // the minimap shows the jump at once
        if (to == LinkMe()) { NameOf(from, name); snprintf(t, sizeof t, "%s teleported to you", name); OverlayNotify(t); }
        { char a[40], b[40]; NameOf(from, a); NameOf(to, b); Log("Teleport: %s teleported to %s (%.1f %.1f %.1f)", a, b, at[0], at[1], at[2]); }
        break; }
    }
}

// ------------------------------------------------------------ the host's side: the referee
struct HReq { uint32_t id, from, to; ULONGLONG at; int state; /* 0 waiting for the answer, 1 moving */ };
static std::vector<HReq> s_h;
struct HLast { uint32_t v; ULONGLONG at; }; static std::vector<HLast> s_hLast;     // each player's last request (the cooldown)
static bool IsMember(uint32_t v) { char n[40]; return LinkNameOf(v, n, sizeof n); }
// The host's own world: is a story mission on? (players.cpp tells which missions the host's game starts; the state
// tells when they are over)
struct Miss { char name[64]; bool seen, dev; ULONGLONG since; }; static Miss s_miss[8]; static int s_missN = 0; static ULONGLONG s_missCheck = 0;
void TpMissionStarted(const char* name) {
    if (!name || !*name || LinkRole() != 1) return;
    AcquireSRWLockExclusive(&s_lock);
    bool have = false; for (int i = 0; i < s_missN; i++) if (!strcmp(s_miss[i].name, name)) have = true;
    if (!have && s_missN < 8) { Miss& m = s_miss[s_missN++]; snprintf(m.name, 64, "%s", name); m.seen = false; m.dev = false; m.since = GetTickCount64();
        Log("Teleport: %s is on in the host's world: teleports go to the host only until it is over", name); }
    ReleaseSRWLockExclusive(&s_lock);
}
int StoryMissionState(const char*);
static void MissionCheckJob(void*) {      // game thread: drop the missions that are over (done, or left; one not yet seen running gets 10 s)
    AcquireSRWLockExclusive(&s_lock); ULONGLONG now = GetTickCount64();
    for (int i = 0; i < s_missN; ) { Miss& m = s_miss[i]; if (m.dev) { i++; continue; } int st = InWorld() ? StoryMissionState(m.name) : 1;
        if (st == 1) { m.seen = true; i++; continue; }
        if (st == 0 && !m.seen && now - m.since < 10000) { i++; continue; }
        Log("Teleport: %s is over: teleports in every direction again", m.name); memmove(&s_miss[i], &s_miss[i + 1], (s_missN - i - 1) * sizeof(Miss)); s_missN--; }
    ReleaseSRWLockExclusive(&s_lock);
}
static bool StoryOn() { return LinkHostGameType() != 2 && s_missN > 0; }
static void SendEnd(uint32_t who, const HReq& r, int e, int secs = 0) { std::string m = Msg(kEnd, r.id, r.from, r.to); m.push_back((char)e); m.push_back((char)secs); LinkTpToPlayer(who, m); }
void TpHostReceive(uint32_t src, const char* p, size_t n) {
    if (LinkRole() != 1 || n < 13) return;
    int op = (uint8_t)p[0]; uint32_t id = U32(p + 1), from = U32(p + 5), to = U32(p + 9); ULONGLONG now = GetTickCount64();
    struct Out { uint32_t who; std::string m; }; std::vector<Out> out; char a[40], b[40];
    // (the link's own lock is never taken while this one is held: names and who is in the game are looked up first)
    bool fromIn = IsMember(from), toIn = IsMember(to); NameOf(from, a); NameOf(to, b);
    uint32_t all[8]; char allN[8][40]; int allK = LinkPlayersV(all, allN, 8, true); uint32_t hostV = LinkHostV();
    AcquireSRWLockExclusive(&s_lock);
    switch (op) {
    case kReq: {
        if (from != src) break;                                // a player asks only for themselves
        HReq r = { id, from, to, now, 0 }; int e = 0, secs = 0;
        if (to == from) e = eSelf;
        else if (!toIn) e = eGone;
        else { for (auto& x : s_h) if (x.from == from) e = eBusy;
            if (!e) for (auto& l : s_hLast) if (l.v == from && cfg.tpCooldown > 0 && Since(now, l.at) < (ULONGLONG)cfg.tpCooldown * 1000) { e = eCooldown; secs = (int)((cfg.tpCooldown * 1000ull - Since(now, l.at) + 999) / 1000); }
            if (!e && StoryOn() && to != hostV) e = eRule; }
        if (e) { Log("Teleport (host): %s -> %s refused: %s", a, b, Why(e)); std::string m = Msg(kEnd, id, from, to); m.push_back((char)e); m.push_back((char)secs); out.push_back({ from, m }); break; }
        s_h.push_back(r);
        bool had = false; for (auto& l : s_hLast) if (l.v == from) { l.at = now; had = true; } if (!had) s_hLast.push_back({ from, now });
        Log("Teleport (host): %s asks to teleport to %s (request %u)", a, b, id);
        out.push_back({ to, Msg(kAsk, id, from, to) });
        std::string s = Msg(kSent, id, from, to); s.push_back((char)(cfg.tpCooldown > 255 ? 255 : cfg.tpCooldown)); out.push_back({ from, s });
        break; }
    case kCancel:
        for (size_t i = 0; i < s_h.size(); i++) if (s_h[i].id == id && s_h[i].from == from && from == src && s_h[i].state == 0) {
            Log("Teleport (host): %s cancelled request %u", a, id);
            std::string m = Msg(kEnd, id, from, s_h[i].to); m.push_back(eCancelled); m.push_back(0); out.push_back({ s_h[i].to, m }); s_h.erase(s_h.begin() + i); break; }
        break;
    case kAnswer: {
        if (n < 14) break; bool yes = p[13] != 0;
        for (size_t i = 0; i < s_h.size(); i++) { HReq& r = s_h[i]; if (r.id != id || r.from != from || r.to != src || r.state != 0) continue;
            if (!yes) { Log("Teleport (host): %s declined %s", b, a); std::string m = Msg(kEnd, r.id, r.from, r.to); m.push_back(eDeclined); m.push_back(0); out.push_back({ r.from, m }); s_h.erase(s_h.begin() + i); break; }
            int e = !fromIn || !toIn ? eLeft : StoryOn() && r.to != hostV ? eRule : 0;
            if (e) { Log("Teleport (host): %s accepted %s, but %s", b, a, Why(e)); for (uint32_t w : { r.from, r.to }) { std::string m = Msg(kEnd, r.id, r.from, r.to); m.push_back((char)e); m.push_back(0); out.push_back({ w, m }); } s_h.erase(s_h.begin() + i); break; }
            r.state = 1; r.at = now;
            Log("Teleport (host): %s accepted %s: go", b, a);
            out.push_back({ r.from, Msg(kGo, r.id, r.from, r.to) });
            break; }
        break; }
    case kDone: {
        if (n < 14) break; bool ok = p[13] != 0; float at[3] = {}; if (n >= 26) memcpy(at, p + 14, 12);
        for (size_t i = 0; i < s_h.size(); i++) { HReq& r = s_h[i]; if (r.id != id || r.from != src || r.state != 1) continue;
            if (ok) { Log("Teleport (host): %s teleported to %s (%.1f %.1f %.1f)", a, b, at[0], at[1], at[2]);
                std::string m = Msg(kMoved, r.id, r.from, r.to); m.append((const char*)at, 12); for (int j = 0; j < allK; j++) out.push_back({ all[j], m }); }
            else { Log("Teleport (host): %s could not teleport to %s", a, b); std::string m = Msg(kEnd, r.id, r.from, r.to); m.push_back(eFailed); m.push_back(0); out.push_back({ r.to, m }); }
            s_h.erase(s_h.begin() + i); break; }
        break; }
    }
    ReleaseSRWLockExclusive(&s_lock);
    for (auto& o : out) LinkTpToPlayer(o.who, o.m);
}
// A player left (link.cpp): the host ends their requests; every player forgets the requests with them.
void TpPlayerLeft(uint32_t v) {
    struct Out { uint32_t who; std::string m; }; std::vector<Out> out;
    AcquireSRWLockExclusive(&s_lock);
    if (LinkRole() == 1) for (size_t i = 0; i < s_h.size(); ) { HReq& r = s_h[i]; if (r.from != v && r.to != v) { i++; continue; }
        uint32_t other = r.from == v ? r.to : r.from; std::string m = Msg(kEnd, r.id, r.from, r.to); m.push_back(eLeft); m.push_back(0); out.push_back({ other, m });
        Log("Teleport (host): request %u ended: a player left", r.id); s_h.erase(s_h.begin() + i); }
    for (size_t i = 0; i < s_in.size(); ) if (s_in[i].from == v) s_in.erase(s_in.begin() + i); else i++;
    if (s_in.empty()) InterlockedExchange(&s_focus, 0);
    bool mine = s_out.state && s_out.to == v; char name[40]; snprintf(name, 40, "%s", s_out.name); if (mine) s_out.state = 0;
    for (size_t i = 0; i < s_hLast.size(); ) if (s_hLast[i].v == v) s_hLast.erase(s_hLast.begin() + i); else i++;
    ReleaseSRWLockExclusive(&s_lock);
    if (mine) { char t[96]; snprintf(t, sizeof t, "%s left: teleport request ended", name); OverlayNotify(t); Log("Teleport: %s left: this player's request ended", name); }
    if (LinkRole() == 1) for (auto& o : out) LinkTpToPlayer(o.who, o.m);
}
// The game ended, a new one began, or the game goes on with a new host: every request ends.
void TpReset(const char* why) {
    AcquireSRWLockExclusive(&s_lock);
    bool any = !s_in.empty() || s_out.state || !s_h.empty();
    s_in.clear(); s_out.state = 0; s_h.clear(); s_hLast.clear(); s_missN = 0; s_coolUntil = 0; InterlockedExchange(&s_focus, 0);
    ReleaseSRWLockExclusive(&s_lock);
    if (any) Log("Teleport: requests ended (%s)", why);
}
// Every game tick (online.cpp): the host ends unanswered requests after 15 s and moves that never finished after 20 s;
// this player forgets requests the host has not ended (a lost message).
void TpTick() {
    // this player's hero: only in an online game (teleports and the minimap's players are online only; in 2.14 to 2.18
    // it was looked up every tick in single player too, issue #51)
    { bool online = LinkRole() != 0; float p[3]; bool h = online && CoopMyHeroPos(p);
      AcquireSRWLockExclusive(&s_posLock); s_myPosOk = h; if (h) memcpy(s_myPos, p, 12); ReleaseSRWLockExclusive(&s_posLock);
      InterlockedExchange(&s_able, !InWorld() ? 1 : InCutscene() ? 2 : online && !h ? 3 : 0); }
    struct Out { uint32_t who; std::string m; }; std::vector<Out> out;
    AcquireSRWLockExclusive(&s_lock); ULONGLONG now = GetTickCount64();
    if (LinkRole() == 1) {
        for (size_t i = 0; i < s_h.size(); ) { HReq& r = s_h[i];
            if (r.state == 0 && Since(now, r.at) > kExpireMs) { for (uint32_t w : { r.from, r.to }) { std::string m = Msg(kEnd, r.id, r.from, r.to); m.push_back(eExpired); m.push_back(0); out.push_back({ w, m }); }
                Log("Teleport (host): request %u expired", r.id); s_h.erase(s_h.begin() + i); continue; }
            if (r.state == 1 && Since(now, r.at) > 20000) { Log("Teleport (host): request %u: no word from the player who moved", r.id); s_h.erase(s_h.begin() + i); continue; }
            i++; }
        if (s_missN && Since(now, s_missCheck) > 2000) { s_missCheck = now; RunOnGameThread(MissionCheckJob, nullptr); }
    }
    for (size_t i = 0; i < s_in.size(); ) if (Since(now, s_in[i].at) > kExpireMs + 3000) s_in.erase(s_in.begin() + i); else i++;
    if (s_in.empty()) InterlockedExchange(&s_focus, 0);
    if (s_out.state == 1 && Since(now, s_out.at) > kExpireMs + 5000) s_out.state = 0;
    if (s_out.state == 2 && Since(now, s_out.at) > 40000) s_out.state = 0;
    ReleaseSRWLockExclusive(&s_lock);
    for (auto& o : out) LinkTpToPlayer(o.who, o.m);
}

// ------------------------------------------------------------ the panel (overlay.cpp draws it) and its input
void TpGetView(TpView* v) {
    memset(v, 0, sizeof *v);
    AcquireSRWLockShared(&s_lock); ULONGLONG now = GetTickCount64();
    if (!s_in.empty()) { v->ask = true; snprintf(v->name, 40, "%s", s_in.front().name); ULONGLONG left = kExpireMs > Since(now, s_in.front().at) ? kExpireMs - Since(now, s_in.front().at) : 0; v->secs = (int)((left + 999) / 1000); v->waiting = (int)s_in.size() - 1; }
    if (s_out.state) { v->out = true; snprintf(v->outName, 40, "%s", s_out.name); v->outState = s_out.state; ULONGLONG left = kExpireMs > Since(now, s_out.at) ? kExpireMs - Since(now, s_out.at) : 0; v->outSecs = (int)((left + 999) / 1000); }
    ReleaseSRWLockShared(&s_lock);
    v->focus = s_focus != 0 && (v->ask || v->out); v->choice = s_choice;
}
bool TpPanelShown() { TpView v; TpGetView(&v); return (v.ask || v.out) && LinkRole(); }
bool TpFocused() { return s_focus != 0 && TpPanelShown(); }
bool TpOutgoing(uint32_t* to) { AcquireSRWLockShared(&s_lock); bool o = s_out.state != 0; if (o && to) *to = s_out.to; ReleaseSRWLockShared(&s_lock); return o; }
void TpFocus(bool on) { InterlockedExchange(&s_focus, on && TpPanelShown() ? 1 : 0); InterlockedExchange(&s_choice, 0); }
// The chosen button: with a request to this player, 0 ACCEPT and 1 DECLINE; with only this player's own, CANCEL.
static void Choose() {
    TpView v; TpGetView(&v);
    if (v.ask) TpAnswer(s_choice == 0); else if (v.out) { TpCancel(); TpFocus(false); }
}
static void Move(int d) { TpView v; TpGetView(&v); if (v.ask) InterlockedExchange(&s_choice, d < 0 ? 0 : 1); }   // left: ACCEPT, right: DECLINE (no wrap-around)
// Keyboard (overlay.cpp's window hook): F6 (TeleportKey) opens or closes the panel; open: left / right / TAB choose,
// ENTER or SPACE does it, Y accepts, N declines, ESC closes the panel (the request stays).
bool TpKey(UINT vk) {
    if (!TpPanelShown()) return false;
    if ((int)vk == cfg.tpKey) { TpFocus(!s_focus); return true; }
    if (!s_focus) return false;
    TpView v; TpGetView(&v);
    if (vk == VK_LEFT || vk == VK_UP) Move(-1); else if (vk == VK_RIGHT || vk == VK_DOWN) Move(1);
    else if (vk == VK_TAB) Move(s_choice ? -1 : 1);          // (Tab goes round the two buttons)
    else if (vk == VK_RETURN || vk == VK_SPACE) Choose();
    else if (vk == 'Y' && v.ask) TpAnswer(true); else if (vk == 'N' && v.ask) TpAnswer(false);
    else if (vk == VK_ESCAPE) TpFocus(false);
    return true;
}
// The mouse on the panel's buttons (overlay.cpp keeps where they are).
static float s_btn[2][4]; static int s_btnN = 0;
void TpButtons(const float (*r)[4], int n) { s_btnN = n > 2 ? 2 : n; memcpy(s_btn, r, sizeof(float) * 4 * s_btnN); }
void TpMouse(float x, float y, bool click) {
    if (!s_focus) return;
    for (int i = 0; i < s_btnN; i++) if (x >= s_btn[i][0] && x <= s_btn[i][2] && y >= s_btn[i][1] && y <= s_btn[i][3]) {
        TpView v; TpGetView(&v); if (v.ask) InterlockedExchange(&s_choice, i);
        if (click) Choose();
        return;
    }
}
// Controller (pad.cpp): Back + A accepts and Back + B declines (with no request to this player, Back + B cancels this
// player's own); the buttons stay away from the game until let go. With the panel open (Back + Y, or F6): D-pad left /
// right, A does it, B closes the panel.
static const WORD kBack = 0x20, kA = 0x1000, kB = 0x2000, kY = 0x8000;
WORD TpPadChord(WORD b, WORD pressed) {
    if (!TpPanelShown() || !(b & kBack)) return 0;
    TpView v; TpGetView(&v);
    if (pressed & kA) { if (v.ask) TpAnswer(true); return kBack | kA; }
    if (pressed & kB) { if (v.ask) TpAnswer(false); else if (v.out) TpCancel(); return kBack | kB; }
    if (pressed & kY) { TpFocus(true); return kBack | kY; }
    return 0;
}
void TpPad(WORD pressed) {
    if (!s_focus) return;
    if (pressed & (4 | 1)) Move(-1); if (pressed & (8 | 2)) Move(1);
    if (pressed & kA) Choose(); else if (pressed & kB) TpFocus(false);
}

#ifdef SOR_DEV
// Developer: "tp req <name>", "tp cancel", "tp accept", "tp decline", "tp list", "tp auto accept|decline|off [ms]".
static volatile LONG s_auto = 0, s_autoMs = 1000;
void TpAutoTick() {
    if (!s_auto) return;
    AcquireSRWLockShared(&s_lock); bool due = !s_in.empty() && Since(GetTickCount64(), s_in.front().at) >= (ULONGLONG)s_autoMs; ReleaseSRWLockShared(&s_lock);
    if (due) TpAnswer(s_auto == 1);
}
void TpDev(const char* a, const char* b, const char* c) {
    if (!a) return;
    if (!strcmp(a, "req") && b) TpRequestByName(b);
    else if (!strcmp(a, "cancel")) TpCancel();
    else if (!strcmp(a, "accept")) TpAnswer(true);
    else if (!strcmp(a, "decline")) TpAnswer(false);
    else if (!strcmp(a, "auto") && b) { InterlockedExchange(&s_auto, !strcmp(b, "accept") ? 1 : !strcmp(b, "decline") ? 2 : 0); if (c) InterlockedExchange(&s_autoMs, atoi(c)); Log("dev: teleport requests answered by themselves: %s after %ld ms", b, s_autoMs); }
    else if (!strcmp(a, "fakego")) {         // a "go" this player never asked for: must be ignored
        Log("dev: a made-up \"go\" for request 424242"); std::string m = Msg(kGo, 424242, LinkMe(), LinkHostV()); TpClientReceive(m.data(), m.size()); }
    else if (!strcmp(a, "mission") && b) {   // as if a story mission ran in the host's world ("off": as if over)
        AcquireSRWLockExclusive(&s_lock);
        if (!strcmp(b, "off")) s_missN = 0; else if (s_missN < 8) { Miss& m = s_miss[s_missN++]; snprintf(m.name, 64, "%s", b); m.seen = true; m.dev = true; m.since = GetTickCount64(); }
        ReleaseSRWLockExclusive(&s_lock); Log("dev: teleport: mission %s", b); }
    else if (!strcmp(a, "list")) {
        AcquireSRWLockShared(&s_lock);
        Log("dev: teleport: %d waiting for this player%s", (int)s_in.size(), s_out.state ? "" : ", none of its own");
        for (auto& r : s_in) Log("dev: teleport:   %s (request %u, %llu ms ago)", r.name, r.id, Since(GetTickCount64(), r.at));
        if (s_out.state) Log("dev: teleport: own request %u to %s, state %d", s_out.id, s_out.name, s_out.state);
        if (LinkRole() == 1) for (auto& r : s_h) Log("dev: teleport (host): request %u %08x -> %08x state %d", r.id, r.from, r.to, r.state);
        ReleaseSRWLockShared(&s_lock);
        for (int i = 0; i < s_btnN; i++) Log("dev: teleport: button %d at %.0f,%.0f - %.0f,%.0f; focus %ld, choice %ld", i, s_btn[i][0], s_btn[i][1], s_btn[i][2], s_btn[i][3], s_focus, s_choice);
    }
}
#endif
