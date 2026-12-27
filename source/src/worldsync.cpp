// Story co-op: what the host's missions change in the city, for friends too (issue #59: "in the train mission the fence is
// open for the host but not for the other player").
//
// The city's scripts (8500 of them: "mission done? then switch the fence off") are only made on the host's PC. A guest's
// game leaves them out when it loads a part of the city, and nothing else tells it what they did: things they switched on
// or off, showed or hid, moved or animated stayed as the city's files have them. So the host keeps a list of the things
// its scripts changed (by their id in the city's files, the same on every PC) with how they are now, and tells the
// friends; each friend's game makes its own copy of a thing the same as soon as that thing is loaded. The train mission's
// fence (LTK_TRN, "midway") is one the script deletes: only the parts the network knows went away for the friends.
//
// The same list carries the street things the game picks at random (which cars, bins and signs stand in a street this time:
// AmbientPropRandomActivate). The host's pick goes over the game's own network, but when both players come to a place at the
// same moment (a mission's teleport: within some 80 ms of each other) a friend's game throws it away, and 100 to 130 things
// stood there for the friend only.
//
// Things made during the game (enemies, players, pickups) are not in the list: the game itself takes care of those.
#include "common.h"
#include "MinHook.h"
#include <unordered_map>
#include <string>
#include <vector>
#include <math.h>

int LinkRole(); bool ChaosMatch(); bool OnlineInFriendsGame(); bool InWorld(); int LinkPlayers(); void LinkShare(int kind, const void* d, size_t n);
static uint8_t* B() { return (uint8_t*)g_exe; }
static const uint32_t kFlush = 0x17dfde0, kOn = 0x17f0030, kOff = 0x17f0580, kDraw = 0x19d6930, kPlayAnim = 0x1371cc0, kMover = 0x198ec40, kWarp = 0x19d90a0,
    kShow = 0x1815cc0, kHide = 0x1815c50, kPlace = 0x1816250, kStartAnim = 0x1807120, kAnimOf = 0x18103d0, kAnims = 0x4278550, kPhase = 0x1d9be0, kAnimType = 0x4278450,
    kGetRef = 0x17dffc0, kActorOf = 0x17ee710, kFileId = 0x17f0990, kIdFind = 0x12568b0, kIds = 0x42790d8, kCompOf = 0x198bf80, kOwned = 0x17f0d80, kDelete = 0x27edd0, kList = 0x17e0040, kTell = 0x1184660, kDeleteMsg = 0x39cd478, kStreetOff = 0x7b6c64, kLoadStep = 0x3adef80 + 0x1833c;
enum { hOn = 1, hShown = 2, hPlace = 4, hAnim = 8, hGone = 16, hForget = 0x80 };
enum { kItems = 16, kAsk = 17, kClear = 18 };

struct Rec {
    uint32_t ref = 0; uint8_t has = 0, dirty = 0; bool on = false, shown = false, anyStart = false, street = false; uint32_t anim = 0; ULONGLONG animAt = 0, seenAt = 0; float at[12] = {};
    bool animDone = false, placed = false; int fixes = 0; float from[12] = {}; ULONGLONG moveAt = 0;     // guest
};
static std::unordered_map<uint64_t, Rec> s_rec; static SRWLOCK s_lock = SRWLOCK_INIT; static bool s_ok = false, s_street = false;
static std::vector<std::string> s_in; static SRWLOCK s_inLock = SRWLOCK_INIT; static volatile LONG s_askAll = 0, s_answered = 0;
static thread_local int t_script = 0;

static uint8_t* ActorOf(uint32_t ref) { return ref ? ((uint8_t* (*)(void*))(B() + kActorOf))(&ref) : nullptr; }
static uint32_t RefOf(uint8_t* a) { return ((uint32_t)(*(uint16_t*)(a + 0x10) & 0x7ff) << 20) | (*(uint32_t*)(a + 0xc) & 0xfffff); }
static uint64_t FileId(uint8_t* a) { return ((uint64_t (*)(void*))(B() + kFileId))(a); }
static uint8_t* ActorById(uint64_t id) { uint8_t** v = ((uint8_t** (*)(void*, uint64_t))(B() + kIdFind))(B() + kIds, id); return v ? *v : nullptr; }
static uint8_t* Model(uint8_t* a) { return *(uint8_t**)a; }
static bool IsOn(uint8_t* a) { return *(uint16_t*)(a + 8) & 1; }
static bool IsShown(uint8_t* a) { return !(*(uint16_t*)(Model(a) + 0x72) & 0x20); }
static bool Shared(uint8_t* a) { return *(uint32_t*)(a + 0x90) != 0xffffffff; }        // the game itself keeps this one the same on every PC (where it is, what it does)
static void ReadPlace(uint8_t* a, float* o) { const float* m = (const float*)Model(a); for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) o[r * 3 + c] = m[r * 4 + c]; }
static void* AnimCompOf(uint8_t* a) { return *(uint16_t*)(a + 0x88) ? ((void* (*)(void*, void*))(B() + 0x198b8c0))(a + 0x80, B() + kAnimType) : ((void* (*)(void*, void*))(B() + 0x17ebe20))(a + 0x58, B() + kAnimType); }

// ------------------------------------------------------------ the host: what the scripts change
static bool Listen() { return s_ok && LinkRole() < 2; }
static Rec* Note(uint8_t* a, int what) {       // (s_lock held)
    if (!a || !Model(a)) return nullptr; uint64_t id = FileId(a); if (id >> 48 == 0 || id >> 48 == 0x000f) return nullptr;     // made during the game
    if ((what & (hPlace | hAnim)) && Shared(a)) return nullptr;
    if (s_rec.size() > 20000) return nullptr;
    Rec& r = s_rec[id]; r.ref = RefOf(a); r.has |= (uint8_t)what; r.dirty |= (uint8_t)what; r.seenAt = GetTickCount64();
    if (what & hOn) r.on = IsOn(a);
    if (what & hShown) r.shown = IsShown(a);
    if (what & hPlace) ReadPlace(a, r.at);
    return &r;
}
static void NoteOne(uint8_t* a, int what) { AcquireSRWLockExclusive(&s_lock); if (Rec* r = Note(a, what)) r->street = false; ReleaseSRWLockExclusive(&s_lock); }
static void NoteStreet(uint8_t* a) { AcquireSRWLockExclusive(&s_lock); size_t n = s_rec.size(); if (Rec* r = Note(a, hOn)) if (s_rec.size() > n) r->street = true; ReleaseSRWLockExclusive(&s_lock); }
typedef void (*Flush_t)(void*); static Flush_t o_Flush;
static void Hook_Flush(void* q) { t_script++; o_Flush(q); t_script--; }
typedef void (*Actor_t)(uint8_t*); static Actor_t o_On, o_Off;
#ifdef SOR_DEV
void DevActorOn(uint8_t* a); void DevActorOff(uint8_t* a);
#endif
static void Hook_On(uint8_t* a) {
#ifdef SOR_DEV
    DevActorOn(a);
#endif
    o_On(a); if (t_script && a && Listen()) NoteOne(a, hOn);
}
static void Hook_Off(uint8_t* a) {
#ifdef SOR_DEV
    DevActorOff(a);
#endif
    bool street = s_street && (uint8_t*)__builtin_return_address(0) == B() + kStreetOff + 9;
    o_Off(a); if (a && Listen()) { if (street) NoteStreet(a); else if (t_script) NoteOne(a, hOn); }
}
typedef void (*Action_t)(uint8_t*, uint32_t, uint32_t); static Action_t o_Draw; typedef void (*PlayAnim_t)(uint8_t*); static PlayAnim_t o_PlayAnim;
static void Hook_Draw(uint8_t* c, uint32_t msg, uint32_t from) {
    o_Draw(c, msg, from); uint32_t ref = 0; if (!Listen()) return;
    if (((bool (*)(void*, uint32_t*, uint32_t))(B() + kGetRef))(*(void**)(c + 0x48), &ref, 0x5d269a38)) if (uint8_t* a = ActorOf(ref)) NoteOne(a, hShown);
}
static void Hook_PlayAnim(uint8_t* c) {
    o_PlayAnim(c); if (!Listen()) return; uint64_t who = *(uint64_t*)(c + 0x278); uint32_t anim = *(uint32_t*)(c + 0x6c);
    for (int i = 0; i < 64 && who >> i; i++) if (who >> i & 1) {
        uint8_t* p = ((uint8_t* (*)(void*))(B() + kCompOf))(c + 0x78 + i * 4); if (!p) continue;
        AcquireSRWLockExclusive(&s_lock); if (Rec* r = Note(*(uint8_t**)(p + 8), hAnim)) { r->anim = anim; r->anyStart = c[0x73] != 0; r->animAt = GetTickCount64(); } ReleaseSRWLockExclusive(&s_lock); }
}
static Action_t o_Delete;
static void Hook_Delete(uint8_t* c, uint32_t msg, uint32_t from) {
    if (Listen()) { uint32_t* l = nullptr; int n = ((int (*)(void*, uint32_t**, uint32_t))(B() + kList))(*(void**)(c + 0x48), &l, 0x7817619b);
        for (int i = 0; i < n && l; i++) if (uint8_t* a = ActorOf(l[i])) if (!Shared(a)) NoteOne(a, hGone); }
    o_Delete(c, msg, from);
}
typedef void (*Mover_t)(uint8_t*, const float*, const float*, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, float, uint8_t); static Mover_t o_Mover;
static void Hook_Mover(uint8_t* c, const float* a, const float* b, uint8_t d, uint8_t e, uint8_t f, uint8_t g, uint8_t h, float s, uint8_t i) { o_Mover(c, a, b, d, e, f, g, h, s, i); if (c && Listen()) NoteOne(*(uint8_t**)(c + 8), hPlace); }
typedef uint64_t (*Warp_t)(void*, uint8_t*, void*, void*); static Warp_t o_Warp;
static uint64_t Hook_Warp(void* c, uint8_t* a, void* m, void* x) { uint64_t r = o_Warp(c, a, m, x); if (a && Listen()) NoteOne(a, hPlace); return r; }

static void Put(std::string& o, const void* d, size_t n) { o.append((const char*)d, n); }
static void PutRec(std::string& o, uint64_t id, const Rec& r, uint8_t what) {
    Put(o, &id, 8); Put(o, &what, 1); if (what & hForget) return;
    if (what & hOn) o.push_back(r.on ? 1 : 0);
    if (what & hShown) o.push_back(r.shown ? 1 : 0);
    if (what & hPlace) Put(o, r.at, 48);
    if (what & hAnim) { ULONGLONG age = (GetTickCount64() - r.animAt) / 100; uint16_t g = age > 65535 ? 65535 : (uint16_t)age; Put(o, &r.anim, 4); o.push_back(r.anyStart ? 1 : 0); Put(o, &g, 2); }
}
static void HostTick(ULONGLONG now) {
    static ULONGLONG at = 0; if (now - at < 100) return; at = now;
    bool all = InterlockedExchange(&s_askAll, 0) != 0, tell = LinkRole() == 1 && !ChaosMatch(); static ULONGLONG slowAt = 0; bool slow = now - slowAt > 1000; if (slow) slowAt = now;
    std::vector<std::string> out; std::string o; int n = 0;
    AcquireSRWLockExclusive(&s_lock);
    for (auto it = s_rec.begin(); it != s_rec.end(); ) { auto& kv = *it; ++it; Rec& r = kv.second; uint8_t* a = ActorOf(r.ref); if (a && FileId(a) != kv.first) a = nullptr;
        if (!a && r.street) { if (tell) PutRec(o, kv.first, r, hForget); s_rec.erase(kv.first); continue; }        // the next time it is picked anew
        if (r.has & hGone) { uint8_t w = all || (r.dirty & hGone) ? hGone : 0; r.dirty = 0;
            if (slow && !w && now - r.seenAt > 1500 && ActorById(kv.first)) { r.has = 0; w = hForget; }      // it is back: the part of the city came in again
            if (w && tell) { PutRec(o, kv.first, r, w); n++; } if (!r.has) r.ref = 0; continue; }
        if (!a && slow && (a = ActorById(kv.first))) { r.ref = RefOf(a); r.seenAt = now; if (r.has & hAnim) { r.has &= ~hAnim; r.anim = 0; r.dirty |= hForget; } }      // the part of the city came in again: what its scripts do now counts
        if (a && Model(a) && !(*(uint16_t*)(a + 8) & 0x1400)) {
            if (r.has & hOn && r.on != IsOn(a)) { r.on = !r.on; r.dirty |= hOn; }
            if (r.has & hShown && IsOn(a) && r.shown != IsShown(a)) { r.shown = !r.shown; r.dirty |= hShown; }
            if (r.has & hPlace) { float p[12]; ReadPlace(a, p); float d = 0; for (int i = 0; i < 12; i++) d += fabsf(p[i] - r.at[i]); if (d > 0.002f) { memcpy(r.at, p, 48); r.dirty |= hPlace; } }
        }
        uint8_t w = all ? r.has : (uint8_t)(r.dirty & r.has); bool forget = !all && (r.dirty & hForget); r.dirty = 0;
        if (!r.has) continue;
        if (tell && (w || forget)) { if (forget) { PutRec(o, kv.first, r, hForget); w = r.has; } if (w) { PutRec(o, kv.first, r, w); n++; } if (o.size() > 60000) { out.push_back(o); o.clear(); } }
    }
    ReleaseSRWLockExclusive(&s_lock);
    if (!tell) return; if (!o.empty() || (all && out.empty())) out.push_back(o);
    for (auto& s : out) LinkShare(kItems, s.data(), s.size());
    if (all) Log("Multiplayer: a friend was told about %d things the story changed in the city", n);
}

// ------------------------------------------------------------ a friend's game
void WorldReceived(int kind, const char* d, size_t n) {        // link thread
    if (kind == kAsk) { if (LinkRole() == 1) InterlockedExchange(&s_askAll, 1); return; }
    if (LinkRole() < 2 || n > (1u << 20)) return;
    AcquireSRWLockExclusive(&s_inLock); if (s_in.size() < 4000) { std::string s(1, (char)kind); s.append(d, n); s_in.push_back(s); } ReleaseSRWLockExclusive(&s_inLock);
}
static void TakeItems(const char* p, size_t n, ULONGLONG now) {
    const char* e = p + n;
    while (e - p >= 9) { uint64_t id; memcpy(&id, p, 8); uint8_t w = (uint8_t)p[8]; p += 9;
        if (w & hForget) { s_rec.erase(id); continue; }
        if (w & hGone) { Rec& g = s_rec[id]; g.has = hGone; g.fixes = 0; continue; }
        size_t need = (w & hOn ? 1 : 0) + (w & hShown ? 1 : 0) + (w & hPlace ? 48 : 0) + (w & hAnim ? 7 : 0); if ((size_t)(e - p) < need || s_rec.size() > 20000) return;
        Rec& r = s_rec[id]; r.has |= w;
        if (w & hOn) { bool on = *p++ != 0; if (on != r.on) r.fixes = 0; r.on = on; }
        if (w & hShown) { r.shown = *p++ != 0; r.fixes = 0; }
        if (w & hPlace) { float t[12]; memcpy(t, p, 48); p += 48; bool ok = true; for (float v : t) if (!(fabsf(v) < 1e6f)) ok = false; if (ok) { uint8_t* a = r.placed ? ActorOf(r.ref) : nullptr; if (a && Model(a)) { ReadPlace(a, r.from); r.moveAt = now; } else r.moveAt = 0; memcpy(r.at, t, 48); } }
        if (w & hAnim) { uint16_t g; memcpy(&r.anim, p, 4); r.anyStart = p[4] != 0; memcpy(&g, p + 5, 2); p += 7; r.animAt = now - (ULONGLONG)g * 100; r.animDone = false; }
    }
}
static void SetPlace(uint8_t* a, const float* t) { alignas(16) float m[16]; for (int r = 0; r < 4; r++) { for (int c = 0; c < 3; c++) m[r * 4 + c] = t[r * 3 + c]; m[r * 4 + 3] = r == 3 ? 1.0f : 0.0f; } ((void (*)(void*, const float*))(B() + kPlace))(Model(a), m); }
static int s_changed = 0;
static void Make(uint64_t id, Rec& r, ULONGLONG now, bool slow) {       // this PC's copy of the thing as in the host's game
    uint8_t* a = ActorOf(r.ref); if (a && FileId(a) != id) a = nullptr;
    if (!a) { if (!slow) return; a = ActorById(id); if (!a) { r.ref = 0; return; } r.ref = RefOf(a); r.animDone = r.placed = false; r.fixes = 0; }
    uint16_t f = *(uint16_t*)(a + 8); if (!Model(a) || f & 0x1400) return;
    if (r.has & hGone) { if (!slow || Shared(a) || r.fixes >= 12) return; uint32_t ref = RefOf(a); r.fixes++; s_changed++; r.ref = 0;
        ((void (*)(int, uint64_t, uint32_t*, int, void*, int))(B() + kTell))(1, *(uint64_t*)(B() + kDeleteMsg), &ref, 1, nullptr, 0); return; }      // what the script does, for a thing only this PC knows
    if (r.has & hPlace) {
        if (!r.placed || !r.moveAt) { if (!r.placed) { float p[12]; ReadPlace(a, p); float d = 0; for (int i = 0; i < 12; i++) d += fabsf(p[i] - r.at[i]); if (d > 0.002f) { SetPlace(a, r.at); s_changed++; } } r.placed = true; r.moveAt = 0; }
        else { float k = (now - r.moveAt) / 130.0f; if (k >= 1) { SetPlace(a, r.at); r.moveAt = 0; } else { float t[12]; for (int i = 0; i < 12; i++) t[i] = r.from[i] + (r.at[i] - r.from[i]) * k; SetPlace(a, t); } }
    }
    if (!slow) return; if (Shared(a) && ((bool (*)(void*))(B() + kOwned))(a)) return;       // this player's own
    if (r.has & hOn && r.on != (bool)(f & 1) && r.fixes < 12) { r.fixes++; s_changed++; (r.on ? o_On : o_Off)(a); if (r.fixes == 12) Log("Multiplayer: something keeps switching %016llx %s here: left alone", (unsigned long long)id, r.on ? "off" : "on"); }
    if (!IsOn(a)) return;
    if (r.has & hShown && r.shown != IsShown(a) && r.fixes < 12) { r.fixes++; s_changed++; ((void (*)(void*))(B() + (r.shown ? kShow : kHide)))(Model(a)); }
    if (r.has & hAnim && !r.animDone) { r.animDone = true; void* c = AnimCompOf(a); if (!c || Shared(a)) return; uint32_t h = 0; s_changed++;
        ((uint32_t* (*)(void*, uint32_t*, uint32_t, uint32_t, float))(B() + kStartAnim))(c, &h, r.anim, 0, -1.0f);
        if (h && !r.anyStart && now - r.animAt > 1500) if (void* i = ((void* (*)(void*, uint32_t))(B() + kAnimOf))(B() + kAnims, h)) ((void (*)(void*, float))(B() + kPhase))(i, 1.0f); }     // it played long ago: how it ends
}
static void GuestTick(ULONGLONG now) {
    static ULONGLONG askAt = 0, slowAt = 0, sayAt = 0; static int said = 0;
    std::vector<std::string> in; AcquireSRWLockExclusive(&s_inLock); in.swap(s_in); ReleaseSRWLockExclusive(&s_inLock);
    if (LinkRole() != 3 || ChaosMatch() || !OnlineInFriendsGame()) { s_rec.clear(); s_answered = 0; askAt = 0; return; }
    for (auto& s : in) { if (s[0] == kClear) s_rec.clear(); else if (s[0] == kItems) { s_answered = 1; TakeItems(s.data() + 1, s.size() - 1, now); } }
    if (!s_answered && now - askAt > 4000) { askAt = now; LinkShare(kAsk, "", 0); }
    if (*(int*)(B() + kLoadStep) != 19) return;
    bool slow = now - slowAt > 200; if (slow) slowAt = now;
    for (auto& kv : s_rec) if (slow || kv.second.moveAt) Make(kv.first, kv.second, now, slow);
    static int says = 0; if (s_changed != said && now - sayAt > (says < 4 ? 5000u : 60000u)) { says++; sayAt = now; Log("Multiplayer: %d changes made to the city to match the host's story (%d things known)", s_changed, (int)s_rec.size()); said = s_changed; }
}
void WorldSyncTick() {          // game thread, every tick
    if (!s_ok) return; ULONGLONG now = GetTickCount64(); static int was = 0; int step = *(int*)(B() + kLoadStep);
    static bool guest = false; bool g = LinkRole() >= 2;
    if (g != guest) { AcquireSRWLockExclusive(&s_lock); s_rec.clear(); ReleaseSRWLockExclusive(&s_lock); guest = g; }
    if (g) { AcquireSRWLockExclusive(&s_lock); GuestTick(now); ReleaseSRWLockExclusive(&s_lock); was = step; return; }
    if (was == 19 && step != 19) { AcquireSRWLockExclusive(&s_lock); s_rec.clear(); ReleaseSRWLockExclusive(&s_lock); if (LinkRole() == 1) LinkShare(kClear, "", 0); }      // the city is loaded anew
    was = step; HostTick(now);
}
void InstallWorldSync() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    struct H { uint32_t rva; const char* hex; void* to; void** o; } h[] = {
        { kFlush, "40534883ec20488b4110488bd948394118744f", (void*)Hook_Flush, (void**)&o_Flush }, { kOn, "488bc456574156", (void*)Hook_On, (void**)&o_On }, { kOff, "488bc456574156", (void*)Hook_Off, (void**)&o_Off },
        { kDraw, "48895c2410574883ec20", (void*)Hook_Draw, (void**)&o_Draw }, { kPlayAnim, "4053565741544155", (void*)Hook_PlayAnim, (void**)&o_PlayAnim }, { kMover, "48895c241048896c2418", (void*)Hook_Mover, (void**)&o_Mover },
        { kWarp, "488bc4555657", (void*)Hook_Warp, (void**)&o_Warp }, { kDelete, "40534883ec30488bd9488d542440", (void*)Hook_Delete, (void**)&o_Delete } };
    auto same = [](uint32_t rva, const char* hex) { for (size_t i = 0; hex[i * 2]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (B()[rva + i] != (uint8_t)v) return false; } return true; };
    bool ok = same(kPlace, "4053") && same(kStartAnim, "48895c2408") && same(kPhase, "f6410404") && same(kGetRef, "488bc14533c944890a") && same(kFileId, "8b510c488b05") && same(kList, "4055564156") && same(kTell, "4c8bdc49895310") && same(kIdFind, "48895c2408");
    for (H& x : h) if (!same(x.rva, x.hex)) { Log("Multiplayer: the city's scripts are not as expected at +0x%x", x.rva); ok = false; }
    if (ok) for (H& x : h) ok = ok && MH_CreateHook(B() + x.rva, x.to, x.o) == MH_OK;
    if (ok) for (H& x : h) ok = ok && MH_EnableHook(B() + x.rva) == MH_OK;
    s_ok = ok; s_street = ok && same(kStreetOff, "488b4908e8"); Log(ok ? "Multiplayer: friends see what the host's missions change in the city" : "Multiplayer: what the host's missions change in the city stays unseen for friends");
}
#ifdef SOR_DEV
// dev "scripts <file>": every script of the city in memory: its class, what it is wired to, the things it works on
void DevScripts(const char* name) {
    uint8_t* t = *(uint8_t**)(B() + 0x4278fd0); uint32_t n = *(uint32_t*)(B() + 0x4278fec); if (!t || n > 0x100000) return;
    extern const char* ModDir(); char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_scripts_%s.txt", ModDir(), name); FILE* f = fopen(p, "wb"); if (!f) return; int k = 0;
    auto thing = [&](uint32_t ref) { uint8_t* a = ActorOf(ref); if (!a) { fprintf(f, " none"); return; } float at[12] = {}; if (Model(a)) ReadPlace(a, at); fprintf(f, " %016llx/%x/%d/%.1f,%.1f,%.1f", (unsigned long long)FileId(a), *(uint32_t*)(a + 0x90), IsOn(a), at[9], at[10], at[11]); };
    for (uint32_t i = 0; i < n; i++) { uint8_t* a = t + (size_t)i * 0xa0; if (!(*(uint16_t*)(a + 0x10) & 0x7ff) || (*(uint32_t*)(a + 0xc) & 0xfffff) != i || (*(uint16_t*)(a + 8) & 0x400) || Model(a)) continue;
        uint8_t* cs = *(uint8_t**)(a + 0x68); int cn = *(uint16_t*)(a + 0x70); if (!cs || cn != 1) continue; uint8_t* c = *(uint8_t**)(cs + 8); if (!c) continue; uint32_t vt = (uint32_t)(*(uint8_t**)c - B());
        uint8_t* node = *(uint8_t**)(c + 0x48); MEMORY_BASIC_INFORMATION mi; if ((uintptr_t)node < 0x10000 || (uintptr_t)node & 7 || !VirtualQuery(node, &mi, sizeof mi) || mi.State != MEM_COMMIT || *(uint32_t*)(node + 0x20) != *(uint32_t*)(c + 0x10)) node = nullptr;
        fprintf(f, "%016llx %x z%d", (unsigned long long)FileId(a), vt, (int)(*(uint32_t*)(a + 0xc) >> 20)); k++; if (!node) { fprintf(f, "\n"); continue; }
        const char* nm = nullptr; if (((bool (*)(void*, const char**, uint32_t))(B() + 0x17e0310))(node, &nm, 0x918d9104) && nm && *nm) fprintf(f, " name %.60s", nm);
        nm = nullptr; if (((bool (*)(void*, const char**, uint32_t))(B() + 0x17e0310))(node, &nm, 0x3b6b6e0d) && nm && *nm) fprintf(f, " part %.60s", nm);
        uint8_t* o = *(uint8_t**)node; for (int j = 0; j < node[0x19] && o; j++, o += 12) { uint8_t* to = ((uint8_t* (*)(void*))(B() + kCompOf))(o + 8); fprintf(f, " out %x>%x>%016llx", *(uint32_t*)o, *(uint32_t*)(o + 4), to ? (unsigned long long)FileId(*(uint8_t**)(to + 8)) : 0); }
        uint32_t* l = nullptr; int ln = 0; uint32_t one = 0; uint32_t list = vt == 0x29045a0 || vt == 0x272adc8 || vt == 0x2464000 ? 0x7817619b : vt == 0x2904120 ? 0xe153be82 : 0, single = vt == 0x2904458 ? 0x5d269a38 : vt == 0x27082e0 ? 0x2b6bf465 : 0;
        if (list) { ln = ((int (*)(void*, uint32_t**, uint32_t))(B() + 0x17e0040))(node, &l, list); fprintf(f, " things"); for (int j = 0; j < ln && j < 40 && l; j++) thing(l[j]); }
        if (single) { ((bool (*)(void*, uint32_t*, uint32_t))(B() + kGetRef))(node, &one, single); fprintf(f, " things"); thing(one); }
        fprintf(f, "\n"); }
    fclose(f); Log("dev: %d scripts written to %s", k, p);
}
void DevFire(uint64_t id, uint32_t msg) {       // dev "fire <script> <message>": as if a script had sent it that
    uint8_t* a = ActorById(id); if (!a) { Log("dev: no script %016llx", (unsigned long long)id); return; } uint8_t* cs = *(uint8_t**)(a + 0x68); uint8_t* c = cs ? *(uint8_t**)(cs + 8) : nullptr; if (!c) return;
    uint32_t h = *(uint32_t*)(c + 0x10); bool ok = ((bool (*)(void*, uint32_t*, uint32_t, uint32_t))(B() + 0x17dfd30))(B() + 0x423e8e0, &h, msg, h); Log("dev: script %016llx told %x: %d", (unsigned long long)id, msg, ok);
}
void DevThing(uint64_t id) {     // dev "thing <id>": its flags and parts (by class table)
    uint8_t* a = ActorById(id); if (!a) { Log("dev: thing %016llx is not here", (unsigned long long)id); return; } char t[600]; int k = 0; t[0] = 0;
    uint8_t* cs = *(uint8_t**)(a + 0x68); int cn = *(uint16_t*)(a + 0x70); for (int i = 0; i < cn && i < 24 && cs; i++) { uint8_t* c = *(uint8_t**)(cs + i * 16 + 8); if (c) k += snprintf(t + k, sizeof t - k, " %llx", (unsigned long long)(*(uint8_t**)c - B())); }
    auto it = s_rec.find(id); Log("dev: thing %016llx: ref %08x net %08x flags %04x model %04x %04x, story %d (has %x on %d):%s", (unsigned long long)id, RefOf(a), *(uint32_t*)(a + 0x90), *(uint16_t*)(a + 8), Model(a) ? *(uint16_t*)(Model(a) + 0x70) : 0, Model(a) ? *(uint16_t*)(Model(a) + 0x72) : 0, it != s_rec.end(), it != s_rec.end() ? it->second.has : 0, it != s_rec.end() ? it->second.on : 0, t);
}
void DevVanity() {      // dev "vanity": the clothing menu, as talking to Callista opens it
    uint8_t* ui = ((uint8_t* (*)())(B() + 0x548450))(); if (!ui) return; ui[0x154] = 0; ui[0x155] = 0; void** vt = *(void***)ui; ((void (*)(void*))vt[8])(ui); Log("dev: clothing menu asked for");
}
void DevWorldSync() {
    AcquireSRWLockShared(&s_lock); int on = 0, off = 0, sh = 0, pl = 0, an = 0, go = 0; for (auto& kv : s_rec) { const Rec& r = kv.second; if (r.has & hOn) (r.on ? on : off)++; if (r.has & hShown) sh++; if (r.has & hPlace) pl++; if (r.has & hAnim) an++; if (r.has & hGone) go++;
        if (r.has & (hPlace | hAnim | hShown | hGone)) Log("dev: changed %016llx: has %x on %d shown %d anim %08x at %.2f %.2f %.2f %s", (unsigned long long)kv.first, r.has, r.on, r.shown, r.anim, r.at[9], r.at[10], r.at[11], ActorOf(r.ref) ? "here" : "not loaded"); }
    Log("dev: story changes: %d things: %d on, %d off, %d shown or hidden, %d moved, %d animated, %d gone", (int)s_rec.size(), on, off, sh, pl, an, go); ReleaseSRWLockShared(&s_lock);
}
#endif
