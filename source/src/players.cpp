// Players: the name other players see, and how many players a game takes.
//
// Names. The game names a player with Steam's persona name (ISteamFriends::GetPersonaName, the first function of the
// SteamFriends015 interface the game gets through SteamInternal_ContextInit). With the mod, a name of your own
// (Multiplayer > Your name) replaces it everywhere the game shows it, and the mod uses it too: in the link (link.cpp),
// in the list of games on your network (worldlist.cpp) and on the internet world list (p2p.cpp). In split screen,
// player 1 names the other players and each copy gets its player's name. Nothing on disk changes (steam_emu.ini and the
// Steam files are left alone): the name is swapped in memory.
//
// Player limit. Story co-op takes up to 4 players, as the game's story was made for. A free roam or Chaos Squad game
// takes up to 8 (Chaos Squad's own size; the game's session has room for 16). In free roam, a story mission
// (MissionState::StartMission, 0x1244e00, on the host; its second argument is the mission's name) starts with 4 players
// or fewer; with more, the host picks the 3 who come along (story.cpp). Collections (COLL_*) and the crafting system's
// Night Defense missions (0x5a5390) always start. In a Chaos Squad match (game mode 1, chaos.cpp) every mission starts.
#include "common.h"
#include <math.h>
#include "MinHook.h"

// ------------------------------------------------------------ names
typedef void* (__cdecl *ContextInit_t)(void*); static ContextInit_t o_ContextInit;
typedef const char* (*PersonaName_t)(void* self); static PersonaName_t o_PersonaName; static void* s_friends;
typedef const char* (*FriendName_t)(void* self, uint64_t id); static FriendName_t o_FriendName;
static uint64_t s_mySteamId = 0;
uint64_t PlayerSteamId() { return s_mySteamId; }
const char* LinkNameOfSteam(uint64_t id);
// Another player's name: the game asks Steam for it by that player's Steam ID (GetFriendPersonaName, the friends
// interface's eighth function). The players in the game told the link their Steam IDs and names.
static const char* Hook_FriendName(void* self, uint64_t id) {
    const char* r = o_FriendName ? o_FriendName(self, id) : "";
    const char* mine = id && id == s_mySteamId ? PlayerDisplayName() : LinkNameOfSteam(id);
    static int told = 0; if (told < 12) { told++; Log("Names: the game asks for the name of %016llx: Steam says \"%s\"%s%s%s", (unsigned long long)id, r ? r : "", mine ? ", shown as \"" : "", mine ? mine : "", mine ? "\"" : ""); }
    return mine && *mine ? mine : r;
}
static char s_steamName[64];
static const char* Hook_PersonaName(void* self) {
    const char* steam = o_PersonaName ? o_PersonaName(self) : "";
    if (steam && *steam && !*s_steamName) snprintf(s_steamName, sizeof s_steamName, "%s", steam);
    return *cfg.playerName ? cfg.playerName : steam;
}
static bool Exec(void* p) { MEMORY_BASIC_INFORMATION mi; return p && VirtualQuery(p, &mi, sizeof mi) && mi.State == MEM_COMMIT && (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)); }
static bool Readable(void* p, size_t n) { MEMORY_BASIC_INFORMATION mi; return p && VirtualQuery(p, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (uint8_t*)p + n <= (uint8_t*)mi.BaseAddress + mi.RegionSize; }
// The game's Steam context (client, user, friends, utils, matchmaking...): the friends interface's first function is
// the persona name. Its table is swapped once, in memory.
static void* __cdecl Hook_ContextInit(void* data) {
    void* ctx = o_ContextInit(data);
    if (!s_friends && Readable(ctx, 0x18)) {
        void* friends = ((void**)ctx)[2];
        if (Readable(friends, 8)) {
            void** vt = *(void***)friends;
            if (Readable(vt, 8) && Exec(vt[0]) && vt[0] != (void*)Hook_PersonaName) {
                DWORD old; if (VirtualProtect(vt, sizeof(void*), PAGE_READWRITE, &old)) {
                    o_PersonaName = (PersonaName_t)vt[0]; vt[0] = (void*)Hook_PersonaName; VirtualProtect(vt, sizeof(void*), old, &old);
                    if (Exec(vt[7]) && VirtualProtect(&vt[7], sizeof(void*), PAGE_READWRITE, &old)) { o_FriendName = (FriendName_t)vt[7]; vt[7] = (void*)Hook_FriendName; VirtualProtect(&vt[7], sizeof(void*), old, &old); }
                    // this PC's Steam ID: ISteamUser::GetSteamID (third function; the ID comes back through a pointer)
                    void* user = ((void**)ctx)[1];
                    if (Readable(user, 8)) { void** uvt = *(void***)user; if (Readable(uvt, 24) && Exec(uvt[2])) { uint64_t id = 0; ((void (*)(void*, uint64_t*))uvt[2])(user, &id); s_mySteamId = id; } }
                    s_friends = friends;
                    const char* steam = o_PersonaName(friends); if (steam) snprintf(s_steamName, sizeof s_steamName, "%s", steam);
                    Log("Names: Steam name \"%s\" (Steam ID %016llx)%s%s%s", s_steamName, (unsigned long long)s_mySteamId, *cfg.playerName ? ", shown as \"" : "", cfg.playerName, *cfg.playerName ? "\"" : "");
                }
            }
        }
    }
    return ctx;
}
// The default name: the Steam name, else the PC's name.
const char* PlayerDisplayNameDefault() {
    static char computer[64];
    if (*s_steamName) return s_steamName;
    if (!*computer) { DWORD k = sizeof computer; if (!GetComputerNameA(computer, &k)) snprintf(computer, sizeof computer, "Player"); }
    return computer;
}
const char* PlayerDisplayName() { return *cfg.playerName ? cfg.playerName : PlayerDisplayNameDefault(); }
// ------------------------------------------------------------ The names over other players' heroes
// The game updates each HUD marker with 0x12a0760(marker, data, index). data+0 is the marker's kind (2 = a friend's hero)
// and data+0xc where it points in the world (1.9 m above the hero). Inside, it calls the HUD (0x1954400, "UpdatePOI",
// 10 values: the marker's number, then what POIAlly.Update gets). The HUD runs its script later, on its own, so the
// place is matched to the call by the screen position it was given: each friend's marker is noted here with the
// player whose hero is there, and POIAlly.Update (patched, menu_patch_data.h) asks for the name with that position.
static const uint32_t kPoiUpdate = 0x12a0760, kHudCall = 0x1954400;
typedef void (*PoiUpdate_t)(void* poi, uint8_t* data, int index); static PoiUpdate_t o_PoiUpdate;
typedef bool (*HudCall_t)(void* hud, const char* name, uint8_t* values, uint32_t count, void* a5, float a6, int a7, void* a8); static HudCall_t o_HudCall;
static thread_local const uint8_t* t_poi = nullptr;
struct NamedMark { double x, y; float w[3]; uintptr_t key; ULONGLONG at; };     // a friend's marker: where on the screen, where in the world, which
static NamedMark s_marks[32]; static int s_markNext; static SRWLOCK s_markLock = SRWLOCK_INIT;
// Every friend's marker the game keeps up to date (kind 2), whether or not the HUD was told anything new: where its
// hero is now and when the game last looked at it.
struct AllyMark { uintptr_t key; float w[3]; ULONGLONG seen; unsigned n; };
static AllyMark s_ally[16];
const char* LinkNameNear(const float* xyz, float maxDist);
// The newest mission marker on the HUD (kind 3: a mission's start, "Start the ... mission"), for matchmade Chaos Squad
// (mm.cpp: the host is taken onto it when the match starts).
static SRWLOCK s_objLock = SRWLOCK_INIT; static float s_objAt[3]; static ULONGLONG s_objWhen = 0;
bool ObjectiveMarker(float* at, ULONGLONG fresh) {
    AcquireSRWLockShared(&s_objLock); bool ok = s_objWhen && GetTickCount64() - s_objWhen < fresh; if (ok) memcpy(at, s_objAt, sizeof s_objAt); ReleaseSRWLockShared(&s_objLock);
    return ok;
}
// The game puts a mission's marker up with 0x523270(poi, slot, text, ...): kind 3 in the marker's data (poi+0x50+slot*0x190).
// The HUD is told where a marker is only when it changes on screen, so the mod keeps each marker put up here, with where
// its owner is (0x17ecf30, asked right then, while the marker is surely there). Later only the marker's kind is read
// (still 3: still up); the game frees the marker when its mission starts, so nothing of it is called after that.
static const uint32_t kSetMissionMark = 0x523270, kPoiPlace = 0x17ecf30;
typedef void (*SetMark_t)(void* poi, int slot, const char* text, int a4, uint8_t a5, int a6, int a7); static SetMark_t o_SetMark;
struct PutUp { uint8_t* poi; int slot; ULONGLONG when; float at[3]; bool hasAt; int style; }; static PutUp s_putUp[8]; static int s_putNext = 0;
static void Hook_SetMark(void* poi, int slot, const char* text, int a4, uint8_t a5, int a6, int a7) {
    PERF(kPfMark); ORIG(o_SetMark(poi, slot, text, a4, a5, a6, a7));
    if (!poi || slot < 0 || slot > 1) return;
    float at[3] = {}; bool hasAt = false; uint8_t* owner = Readable(poi, 0x10) ? *(uint8_t**)((uint8_t*)poi + 8) : nullptr;
    if (owner && Readable(owner, 0x10)) {
        const float* p = ((const float* (*)(void*))((uint8_t*)g_exe + kPoiPlace))(poi);
        if (p && Readable((void*)p, 12) && isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]) && (p[0] != 0 || p[1] != 0 || p[2] != 0)) { memcpy(at, p, sizeof at); hasAt = true; } }
    AcquireSRWLockExclusive(&s_objLock);
    int k = -1; for (int i = 0; i < 8; i++) if (s_putUp[i].poi == poi && s_putUp[i].slot == slot) k = i;
    if (k < 0) k = s_putNext++ & 7;
    s_putUp[k].poi = (uint8_t*)poi; s_putUp[k].slot = slot; s_putUp[k].when = GetTickCount64(); memcpy(s_putUp[k].at, at, sizeof at); s_putUp[k].hasAt = hasAt; s_putUp[k].style = a6;
    ReleaseSRWLockExclusive(&s_objLock);
#ifdef SOR_DEV
    Log("dev: a mission marker put up: poi %p slot %d at %.1f %.1f %.1f%s text \"%.40s\" (%d %u %d %d)", poi, slot, at[0], at[1], at[2], hasAt ? "" : " (not known)", text ? text : "", a4, a5, a6, a7);
#endif
}
// The newest mission marker put up since `since` that is still up, and where it is. style >= 0: only markers of that
// style (the setter's 6th value: 4 for a Chaos Squad mission's start, 0 for a story mission's).
bool MissionMarkerPutUp(float* at, ULONGLONG since, int style) {
    if (!o_SetMark) return false;
    PutUp best = {}; AcquireSRWLockShared(&s_objLock);
    for (const PutUp& u : s_putUp) if (u.poi && u.hasAt && u.when >= since && u.when > best.when && (style < 0 || u.style == style)) best = u;
    ReleaseSRWLockShared(&s_objLock);
    if (!best.poi || !Readable(best.poi, 0x3a0)) return false;
    uintptr_t vt = *(uintptr_t*)best.poi; uint32_t kind = *(uint32_t*)(best.poi + 0x50 + best.slot * 0x190);
    if (vt < (uintptr_t)g_exe + 0x24b8000 || vt > (uintptr_t)g_exe + 0x24bb000 || kind != 3) return false;
    memcpy(at, best.at, sizeof best.at); return true;
}
// When the game last put a mission's marker up somewhere other than `notAt` (0: never). The same marker is put up
// again when the hero comes back after being knocked down; a mission that starts puts up markers of its own.
ULONGLONG MissionMarkerPutUpElsewhere(const float* notAt) {
    ULONGLONG t = 0; AcquireSRWLockShared(&s_objLock);
    for (const PutUp& u : s_putUp) { if (!u.poi || u.when <= t) continue;
        float dx = u.at[0] - notAt[0], dy = u.at[1] - notAt[1], dz = u.at[2] - notAt[2]; if (u.hasAt && dx * dx + dy * dy + dz * dz < 9.0f) continue;
        t = u.when; }
    ReleaseSRWLockShared(&s_objLock); return t;
}
#ifdef SOR_DEV
void MarkDev() {
    PutUp all[8]; AcquireSRWLockShared(&s_objLock); memcpy(all, s_putUp, sizeof all); ReleaseSRWLockShared(&s_objLock);
    for (const PutUp& u : all) { if (!u.poi) continue;
        bool rd = Readable(u.poi, 0x3a0); uint8_t* data = u.poi + 0x50 + u.slot * 0x190;
        Log("dev: put-up marker %p slot %d %llu s ago at %.1f %.1f %.1f: vtable +0x%llx kind %u flags %08x", u.poi, u.slot, (GetTickCount64() - u.when) / 1000, u.at[0], u.at[1], u.at[2],
            rd ? (unsigned long long)(*(uintptr_t*)u.poi - (uintptr_t)g_exe) : 0ull, rd ? *(uint32_t*)data : 0, rd ? *(uint32_t*)(data + 0x18) : 0); }
}
#endif
static void Hook_PoiUpdate(void* poi, uint8_t* data, int index) {
    if (data && *(const uint32_t*)data == 2) {
        const float* at = (const float*)(data + 0xc); ULONGLONG now = GetTickCount64();
        AcquireSRWLockExclusive(&s_markLock);
        AllyMark* a = nullptr; for (auto& e : s_ally) if (e.seen && e.key == (uintptr_t)data) { a = &e; break; }
        if (!a) { a = &s_ally[0]; for (auto& e : s_ally) if (e.seen < a->seen) a = &e; a->key = (uintptr_t)data; a->n = 0; }
        a->w[0] = at[0]; a->w[1] = at[1] - 1.9f; a->w[2] = at[2]; a->seen = now; a->n++;
        ReleaseSRWLockExclusive(&s_markLock);
    }
    if (data && *(const uint32_t*)data == 3) {
        AcquireSRWLockExclusive(&s_objLock); memcpy(s_objAt, data + 0xc, sizeof s_objAt); s_objWhen = GetTickCount64();
        ReleaseSRWLockExclusive(&s_objLock); }
#ifdef SOR_DEV
    { extern void CoopDumpMarker(const uint8_t*); extern bool InWorld(); if (data && InWorld()) CoopDumpMarker(data); }
#endif
    const uint8_t* was = t_poi; t_poi = data;
    o_PoiUpdate(poi, data, index);
    t_poi = was;
}
static bool Hook_HudCall(void* hud, const char* name, uint8_t* v, uint32_t count, void* a5, float a6, int a7, void* a8) {
    if (t_poi && *(const uint32_t*)t_poi == 2 && v && count >= 4 && name && !strcmp(name, "UpdatePOI")) {
        // a value: +0x18 its kind (5 = number), +0x20 the number
        uint32_t tx = *(uint32_t*)(v + 0x30 * 2 + 0x18) & 0x8f, ty = *(uint32_t*)(v + 0x30 * 3 + 0x18) & 0x8f;
#ifdef SOR_DEV
        { static int said = 0; if (said < 4) { said++; char line[400]; int k = 0;
            for (uint32_t i = 0; i < count && i < 10; i++) { uint32_t t = *(uint32_t*)(v + 0x30 * i + 0x18); k += snprintf(line + k, sizeof line - k, " [%u] %x:", i, t);
                if ((t & 0x8f) == 5) k += snprintf(line + k, sizeof line - k, "%g", *(double*)(v + 0x30 * i + 0x20)); else if ((t & 0x8f) == 6) k += snprintf(line + k, sizeof line - k, "\"%.20s\"", *(const char**)(v + 0x30 * i + 0x20)); }
            Log("dev: friend's marker to the HUD:%s", line); } }
#endif
        if (tx == 5 && ty == 5) {
            const float* at = (const float*)(t_poi + 0xc); float hero[3] = { at[0], at[1] - 1.9f, at[2] };
            if (LinkNameNear(hero, 15.0f)) {
                AcquireSRWLockExclusive(&s_markLock);
                NamedMark& m = s_marks[s_markNext++ & 31];
                m.x = *(double*)(v + 0x30 * 2 + 0x20); m.y = *(double*)(v + 0x30 * 3 + 0x20); memcpy(m.w, hero, sizeof m.w); m.key = (uintptr_t)t_poi; m.at = GetTickCount64();
                ReleaseSRWLockExclusive(&s_markLock);
            }
        }
    }
    return o_HudCall(hud, name, v, count, a5, a6, a7, a8);
}
// Whose name a friend's marker shows. The markers the HUD placed lately (each one's newest place) each get a different
// player: the nearest marker and player first, then the next nearest pair of the ones left. Each player's place is
// where their game last told (up to a quarter of a second old), so heroes standing on top of each other used to give
// every marker the same name, the nearest one's. A pair matched before counts 2 m nearer, so the names stay put while
// the heroes cross or stand together.
int LinkPlaces(char (*names)[40], float (*pos)[3], int max);
struct GivenName { uintptr_t key; char name[40]; ULONGLONG at; };
static GivenName s_given[16];
static bool NameAtMark(double x, double y, char* out, size_t n) {
    ULONGLONG now = GetTickCount64();
    char names[8][40]; float pos[8][3]; int np = LinkPlaces(names, pos, 8);
    AcquireSRWLockExclusive(&s_markLock);
    int me = -1; double gap = 0.01;                 // the marker asking: the record at that place on the screen (the HUD's own
    for (int i = 0; i < 32; i++) { const NamedMark& m = s_marks[i];       // numbers come back exactly; two heroes together
        if (!m.at || now - m.at >= 3000) continue;                        // are a few pixels apart), the newest if several
        double e = fabs(m.x - x) + fabs(m.y - y);
        if (e < gap || (me >= 0 && e == gap && m.at > s_marks[me].at)) { gap = e; me = i; } }
    if (me < 0 || !np) { ReleaseSRWLockExclusive(&s_markLock); return false; }
    // the friends' markers there are: the ones the game looked at in the last 1.5 seconds, where their heroes are now
    // (the HUD is told only what changed, so a marker that stands still sends nothing); the one asking in any case
    uintptr_t mkey[16]; float mw[16][3]; int nm = 0, mine = -1;
    for (auto& e : s_ally) if (e.seen && now - e.seen < 1500 && nm < 16) { mkey[nm] = e.key; memcpy(mw[nm], e.w, 12); if (e.key == s_marks[me].key) mine = nm; nm++; }
    if (mine < 0 && nm < 16) { mine = nm; mkey[nm] = s_marks[me].key; memcpy(mw[nm], s_marks[me].w, 12); nm++; }
    if (mine < 0) { ReleaseSRWLockExclusive(&s_markLock); return false; }
#ifdef SOR_DEV
    { static ULONGLONG last = 0; static int dumps = 0; if (dumps < 6 && now - last > 20000) { last = now; dumps++;
        for (auto& e : s_ally) if (e.seen && now - e.seen < 60000) Log("dev: name tags: marker %llx looked at %u times, last %llu ms ago", (unsigned long long)e.key, e.n, now - e.seen); } }
#endif
    auto given = [&](uintptr_t key) -> GivenName* { for (auto& g : s_given) if (g.at && g.key == key) return &g; return nullptr; };
    float d[16][8];
    for (int i = 0; i < nm; i++) { GivenName* g = given(mkey[i]);
        for (int j = 0; j < np; j++) { float dx = mw[i][0] - pos[j][0], dy = mw[i][1] - pos[j][1], dz = mw[i][2] - pos[j][2];
            d[i][j] = sqrtf(dx * dx + dy * dy + dz * dz); if (d[i][j] > 15.0f) d[i][j] = 1e9f; else if (g && !strcmp(g->name, names[j])) d[i][j] -= 2.0f; } }
    int whose[16]; bool taken[8] = {}; for (int i = 0; i < nm; i++) whose[i] = -1;
    for (auto& e : s_ally) if (e.seen && now - e.seen >= 1500 && now - e.seen < 60000 && e.key != mkey[mine])   // a marker that stood
        if (GivenName* g = given(e.key)) for (int j = 0; j < np; j++) if (!strcmp(g->name, names[j])) taken[j] = true;   // still keeps its name
    for (int round = 0; round < nm && round < np; round++) {
        int bi = -1, bj = -1; float best = 1e8f;
        for (int i = 0; i < nm; i++) if (whose[i] < 0) for (int j = 0; j < np; j++) if (!taken[j] && d[i][j] < best) { best = d[i][j]; bi = i; bj = j; }
        if (bi < 0) break; whose[bi] = bj; taken[bj] = true;
    }
    bool ok = whose[mine] >= 0;                     // (only the marker asking takes its name: the others show theirs until they ask)
    if (ok) { GivenName* g = given(mkey[mine]);
        if (!g) { g = &s_given[0]; for (auto& e : s_given) if (e.at < g->at) g = &e; g->key = mkey[mine]; g->name[0] = 0; }
        if (strcmp(g->name, names[whose[mine]])) {
            static int said = 0; if (said < 24) { said++; Log("Names: a friend's marker is %s's (%d marker(s), %d player(s) near)", names[whose[mine]], nm, np); }
            memcpy(g->name, names[whose[mine]], 40); }
        g->at = now; snprintf(out, n, "%s", g->name); }
    ReleaseSRWLockExclusive(&s_markLock);
    return ok;
}
// The name over another player's hero. The HUD's POIAlly marker asks with what the game gave it:
// "<5th>|<name>|<8th>|<x>|<y>". The game has no name for them on PC: the link's names are used.
int LinkNames(char (*out)[40], int max); int LinkPlayers();
const char* AllyName(const char* args) {
    static char ring[8][48]; static volatile LONG at = 0; char* b = ring[InterlockedIncrement(&at) & 7];
    char f[5][64] = {}; const char* p = args;
    for (int i = 0; i < 5 && p; i++) { const char* q = strchr(p, '|'); size_t n = q ? (size_t)(q - p) : strlen(p); snprintf(f[i], sizeof f[i], "%.*s", (int)(n < 63 ? n : 63), p); p = q ? q + 1 : nullptr; }
    static int told = 0; if (told < 8) { told++; Log("Names: a friend's marker asks for a name (\"%s\", \"%s\", %s, at %s %s)", f[0], f[1], f[2], f[3], f[4]); }
    if (*f[1] && strcmp(f[1], "null")) { snprintf(b, 48, "%s", f[1]); return b; }        // the game had a name
    if (*f[3] && *f[4] && NameAtMark(strtod(f[3], nullptr), strtod(f[4], nullptr), b, 48)) {
        static int said = 0; if (said < 4) { said++; Log("Names: the friend's marker at %s %s is %s's", f[3], f[4], b); }
        return b;
    }
    char names[8][40]; int n = LinkNames(names, 8);                                    // one other player: it is theirs
    const char* me = PlayerDisplayName(); const char* other = nullptr; int others = 0;
    for (int i = 0; i < n; i++) if (strcmp(names[i], me)) { other = names[i]; others++; }
    snprintf(b, 48, "%s", others == 1 ? other : "");
    return b;
}
void NameChanged() { static DWORD last; if (GetTickCount() - last > 2000) { last = GetTickCount(); Log("Names: now \"%s\"", PlayerDisplayName()); } }
void InstallNames() {
    if (!HookExport("steam_api64.dll", "SteamInternal_ContextInit", (void*)Hook_ContextInit, (void**)&o_ContextInit)) Log("Names: Steam's context not found (the Steam name is used)");
}

// ------------------------------------------------------------ 8 players: story missions for the host and 3 (story.cpp)
static const uint32_t kStartMission = 0x1244e00, kCsStartLo = 0x5a5390, kCsStartHi = 0x5a54f4, kFromNetwork = 0x4d6a6;
typedef void (*StartMission_t)(void* ms, void* def, bool flag); static StartMission_t o_StartMission;
int LinkRole(); int LinkMaxPlayers(); int LinkPlayers();
static volatile ULONGLONG s_chaosStartAt = 0;
ULONGLONG ChaosMissionStartedAt() { return s_chaosStartAt; }     // the last mission this player's own game started in a Chaos Squad match
static void Hook_StartMission(void* ms, void* def, bool flag) {
    uintptr_t from = (uintptr_t)__builtin_return_address(0) - (uintptr_t)g_exe;
    bool byNetwork = ms && ((uint8_t*)ms)[kFromNetwork];
    int gameMode = ((int (*)())((uint8_t*)g_exe + 0x12aa140))();       // 1: Chaos Squad, whose missions always start
#ifdef SOR_DEV
    Log("dev: StartMission %s flag %d from +0x%llx (network %d, mode %d)", def ? (const char*)def : "?", (int)flag, (unsigned long long)from, (int)byNetwork, gameMode);
#endif
    static int csShown = 0; if (gameMode == 1 && csShown++ < 20) Log("Missions: Chaos Squad starts a mission (called from +0x%llx)", (unsigned long long)from);
    const char* name = (const char*)def;
    if (gameMode != 1 && LinkRole() == 1 && LinkMaxPlayers() == 8 && !byNetwork && !(from >= kCsStartLo && from < kCsStartHi) &&
        !(name && !strncmp(name, "COLL_", 5))) {
        extern bool StoryMayStart(const char*, void*, bool);     // story.cpp: 4 players or fewer start; more, and the host picks 3
        if (!StoryMayStart(name, ms, flag)) { Log("Missions: %s held back: the host picks who comes along (called from +0x%llx)", name ? name : "?", (unsigned long long)from); return; }
    }
    o_StartMission(ms, def, flag);
    if (gameMode == 1 && !byNetwork) s_chaosStartAt = GetTickCount64();
    if (gameMode != 1 && !byNetwork && LinkRole() == 1 && name && strncmp(name, "RS_", 3) && strncmp(name, "COLL_", 5) && !strstr(name, "CHALLENGE")) {
        size_t l = strlen(name);      // a story mission or side quest in the host's world: teleport requests go to the host only (tp.cpp)
        if ((l > 8 && !strcmp(name + l - 8, "_MISSION")) || (l > 6 && !strcmp(name + l - 6, "_QUEST"))) { extern void TpMissionStarted(const char*); TpMissionStarted(name); }
    }
    if (gameMode != 1 && !byNetwork) { extern void FastForwardStarted(void*, const char*); FastForwardStarted(ms, name); }     // ff.cpp
}
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = (uint8_t*)g_exe + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
void InstallPoiNames() {
    uint8_t* t = (uint8_t*)g_exe + kPoiUpdate; uint8_t* h = (uint8_t*)g_exe + kHudCall;
    if (!Matches(kPoiUpdate, "488bc4448940185556574154415541564157") || !Matches(kHudCall, "488bc44154415641574881ec60020000")) { Log("Names: this Sunset.exe is different (the names over heroes are not matched)"); return; }
    if (MH_CreateHook(t, (void*)Hook_PoiUpdate, (void**)&o_PoiUpdate) == MH_OK && MH_CreateHook(h, (void*)Hook_HudCall, (void**)&o_HudCall) == MH_OK &&
        MH_EnableHook(t) == MH_OK && MH_EnableHook(h) == MH_OK)
        Log("Names: the names over other players' heroes follow their heroes");
    uint8_t* m = (uint8_t*)g_exe + kSetMissionMark;
    if (Matches(kSetMissionMark, "48895c240848896c24104889742418574883ec20") && Matches(kPoiPlace, "488b4908e9") &&
        MH_CreateHook(m, (void*)Hook_SetMark, (void**)&o_SetMark) == MH_OK && MH_EnableHook(m) == MH_OK) {}
    else { o_SetMark = nullptr; Log("Missions: the mission markers' code is not as expected (matchmade Chaos Squad asks the host to start the first mission)"); }
}
void InstallMissionGuard() {
    uint8_t* t = (uint8_t*)g_exe + kStartMission;
    if (Matches(kStartMission, "40555641544881ec80040000") && MH_CreateHook(t, (void*)Hook_StartMission, (void**)&o_StartMission) == MH_OK && MH_EnableHook(t) == MH_OK)
        Log("Missions: in a free roam game for 8, a story mission takes the host and 3 players");
    else Log("Missions: code not as expected (8-player games stay off)");
}
bool MissionGuardOk() { return o_StartMission != nullptr; }
// story.cpp, on the game thread: start a mission the picker held back, now that the players not picked have left.
void MissionStartNow(void* ms, const char* name, bool flag) { if (o_StartMission) o_StartMission(ms, (void*)name, flag); }
