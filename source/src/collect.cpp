// Shared collectables: in a game with other players (online co-op, free roam, Chaos Squad, split screen), whatever one
// player collects every player gets: Fizzie balloons, Fizzco security cameras, smelly shoes, toilet paper, Overcharge
// hologram signs and the rest, with the count, the rewards for every so many, and the "12 / 50" message.
//
// How the game collects one: each collectable is a component on an actor (MissionCollectablePickup, ...Breakable,
// ...InteractDecal, ...InteractCameraView, ...InteractAim; their virtual function 14 is "collect"). Collecting calls
// the mission system (0x39e5bd0) at 0x2c3930 (system, collection name, objective name, actor): every kind of
// collectable is a "mission" whose name the component holds (+0x60, 128 bytes; its CRC at +0x5c; the objective's
// name at +0xe0), and the actor's ID (0x17f0990: the same on every PC and in the save) is added to that mission's list.
// Then the count goes up, rewards are given, the message is shown, and the save remembers it.
//
// The mod notes each collection on this PC (0x2c3930 hooked) and tells the other players (the link's "share" message:
// the actor's ID and the two names). On their PCs, unless they have it already (0x2c55d0: the mission's state, 2 =
// all found; 0x2c8cb0: this ID in the list), it is collected the game's own way: the component's own "collect" when
// that collectable is in the world around them (the mod keeps the collectables the game is updating: 0x30cba0, run
// each frame for each active one), so it also disappears there; else straight through 0x2c3930 with a stand-in for
// the actor (0x17f0990 is hooked to give the stand-in the ID), and the game hides it when that part of the city loads.
#include "common.h"
#include "MinHook.h"
#include <unordered_map>
#include <string>

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
static const uint32_t kCollect = 0x2c3930, kCompUpdate = 0x30cba0, kActorId = 0x17f0990, kMissions = 0x39e5bd0,
    kMissionFind = 0x1240f90, kMissionState = 0x2c55d0, kMissionHas = 0x2c8cb0, kHandleActor = 0x17ee710, kCrc = 0x1e422f0;
typedef void (*Collect_t)(void* sys, const char* name, const char* objective, void* actor); static Collect_t o_Collect;
typedef void (*CompUpdate_t)(void* comp, float dt); static CompUpdate_t o_CompUpdate;
typedef uint64_t (*ActorId_t)(void* actor); static ActorId_t o_ActorId;
static bool s_ok = false;
static thread_local bool t_applying = false;
int LinkRole(); bool InWorld();

// ---- the collectables the game is updating (the world around this PC's hero)
struct Seen { void* comp; ULONGLONG at; };
static Seen s_seen[8192]; static SRWLOCK s_seenLock = SRWLOCK_INIT;
static void Hook_CompUpdate(void* comp, float dt) {
    size_t h = ((uintptr_t)comp >> 4) * 2654435761u & 8191; ULONGLONG now = GetTickCount64();
    for (int k = 0; k < 16; k++, h = (h + 1) & 8191) {
        Seen& s = s_seen[h];
        if (s.comp == comp) { s.at = now; break; }
        if (!s.comp || now - s.at > 5000) { s.comp = comp; s.at = now; break; }
    }
    o_CompUpdate(comp, dt);
}
static void* ActorOf(void* comp) { return ((void* (*)(void*))(Base() + kHandleActor))((uint8_t*)comp + 0x54); }
static void* FindComp(uint64_t id, const char* name) {
    ULONGLONG now = GetTickCount64();
    for (auto& s : s_seen) {
        if (!s.comp || now - s.at > 400) continue;           // updated in the last few frames: still in the world
        uint8_t* c = (uint8_t*)s.comp; void* a = ActorOf(c);
        if (a && o_ActorId(a) == id && !strncmp((const char*)c + 0x60, name, 0x80)) return c;
    }
    return nullptr;
}

// ---- the stand-in actor: +0 its world matrix (the position counts it in a district's stats), +0xc no slot
static uint8_t s_standIn[0xa0]; static float s_standInMatrix[16]; static uint64_t s_standInId;
static uint64_t Hook_ActorId(void* actor) { return actor == s_standIn ? s_standInId : o_ActorId(actor); }

// ---- this PC collected one: tell the others
struct Item { uint64_t id; char name[128], objective[128]; float pos[3]; };
static void Hook_Collect(void* sys, const char* name, const char* objective, void* actor) {
    if (!t_applying && actor && name && *name && LinkRole() && LinkRole() != 2) {
        Item it = {}; it.id = o_ActorId(actor);
        snprintf(it.name, sizeof it.name, "%s", name); snprintf(it.objective, sizeof it.objective, "%s", objective ? objective : "");
        if (void* m = *(void**)actor) memcpy(it.pos, (uint8_t*)m + 0x30, 12);
        extern void LinkShare(int kind, const void* d, size_t n); LinkShare(1, &it, sizeof it);
        Log("Collectables: collected %s (%016llx), shared with the other players", it.name, (unsigned long long)it.id);
    }
    o_Collect(sys, name, objective, actor);
}

// ---- another player collected one
static Item s_queue[64]; static int s_qn = 0; static SRWLOCK s_qLock = SRWLOCK_INIT;
static bool Have(const Item& it) {
    void* sys = Base() + kMissions;
    uint32_t crc = ((uint32_t (*)(const char*, uint32_t))(Base() + kCrc))(it.name, 0xedb88320);
    int idx = -1; ((void* (*)(void*, int*, uint32_t))(Base() + kMissionFind))(sys, &idx, crc);
    if (idx < 0) return false;                                    // not started here yet: none found
    int state = ((int (*)(void*, int))(Base() + kMissionState))(sys, idx);
    if (state == 2) return true;                                  // all of them found
    return state == 1 && ((bool (*)(void*, const char*, uint64_t))(Base() + kMissionHas))(sys, it.name, it.id);
}
static void ApplyJob(void*) {
    Item q[64]; int n;
    AcquireSRWLockExclusive(&s_qLock); n = s_qn; memcpy(q, s_queue, n * sizeof(Item)); s_qn = 0; ReleaseSRWLockExclusive(&s_qLock);
    for (int i = 0; i < n; i++) {
        const Item& it = q[i];
        if (Have(it)) { Log("Collectables: %s (%016llx) from another player: already collected here", it.name, (unsigned long long)it.id); continue; }
        t_applying = true;
        if (uint8_t* c = (uint8_t*)FindComp(it.id, it.name)) {
            Log("Collectables: %s (%016llx) from another player: collected here too (it was in sight)", it.name, (unsigned long long)it.id);
            void** vt = *(void***)c; ((void (*)(void*))vt[14])(c);
        } else {
            Log("Collectables: %s (%016llx) from another player: collected here too", it.name, (unsigned long long)it.id);
            memset(s_standIn, 0, sizeof s_standIn); memset(s_standInMatrix, 0, sizeof s_standInMatrix);
            s_standInMatrix[0] = s_standInMatrix[5] = s_standInMatrix[10] = s_standInMatrix[15] = 1; memcpy(&s_standInMatrix[12], it.pos, 12);
            *(void**)s_standIn = s_standInMatrix; *(uint32_t*)(s_standIn + 0xc) = 0xffffffff; s_standInId = it.id;
            o_Collect(Base() + kMissions, it.name, it.objective, s_standIn);
            s_standInId = 0;
        }
        t_applying = false;
    }
}
void CollectReceived(const char* d, size_t n) {
    if (!s_ok || n < sizeof(Item)) return;
    Item it; memcpy(&it, d, sizeof it); it.name[127] = it.objective[127] = 0;
    AcquireSRWLockExclusive(&s_qLock); if (s_qn < 64) s_queue[s_qn++] = it; ReleaseSRWLockExclusive(&s_qLock);
    if (!RunOnGameThread(ApplyJob, nullptr)) Log("Collectables: %s from another player is waiting until you are in the world", it.name);
}
// Items that arrived outside the world (loading) wait in the queue: tried again every few seconds.
void CollectTick() {
    static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (now < next) return; next = now + 3000;
    if (s_qn && InWorld()) RunOnGameThread(ApplyJob, nullptr);
}

#ifdef SOR_DEV
// Developer: "collect list" the collectables in the world around this hero; "collect take <n>" collects the n-th the
// way picking it up does (the other players should get it too); "collect have" counts.
static int s_devTake = -1;
static std::string LockText(uint8_t* c) { extern bool CollectLocked(void*, bool*); bool own = false, now = CollectLocked(c, &own); return own ? now ? ", LOCKED" : ", unlocked by the host's story" : ", unlocked"; }
static void DevJob(void*) {
    ULONGLONG now = GetTickCount64(); int k = 0;
    for (auto& s : s_seen) {
        if (!s.comp || now - s.at > 400) continue;
        uint8_t* c = (uint8_t*)s.comp; void* a = ActorOf(c); if (!a) continue;
        uint64_t id = o_ActorId(a); const float* pos = *(float**)a ? (const float*)(*(uint8_t**)a + 0x30) : nullptr;
        Item it = {}; it.id = id; snprintf(it.name, sizeof it.name, "%s", (const char*)c + 0x60);
        uint32_t crc = ((uint32_t (*)(const char*, uint32_t))(Base() + kCrc))(it.name, 0xedb88320);
        if (s_devTake < 0) Log("dev: collectable %d: %s / %s, id %016llx, crc %08x (component says %08x), at %.0f %.0f %.0f, %s", k, it.name, (const char*)c + 0xe0,
            (unsigned long long)id, crc, *(uint32_t*)(c + 0x5c), pos ? pos[0] : 0, pos ? pos[1] : 0, pos ? pos[2] : 0, (std::string(Have(it) ? "collected" : "not collected") + LockText(c)).c_str()), Log("dev:   unlocked by mission %08x part %08x, thing switched %s, seen %d", *(uint32_t*)(c + 0x160), *(uint32_t*)(c + 0x164), *(uint16_t*)((uint8_t*)a + 8) & 1 ? "on" : "off", *(uint8_t**)a ? !(*(uint16_t*)(*(uint8_t**)a + 0x72) & 0x20) : -1);
        else if (k == s_devTake) { Log("dev: collecting %d (%s, %016llx)", k, it.name, (unsigned long long)id); void** vt = *(void***)c; ((void (*)(void*))vt[14])(c); break; }
        k++;
    }
    if (s_devTake < 0) Log("dev: %d collectables in the world around this hero", k);
    if (s_devTake < 0) for (uint64_t id : *(const uint64_t(*)[2])"\xde\x67\xca\x1d\x4e\x15\xe8\x90\x70\x46\xdc\x28\xe9\xea\x49\xd1") { Item it = {}; it.id = id; snprintf(it.name, sizeof it.name, "COLL_CAMERAS"); snprintf(it.objective, sizeof it.objective, "COLL_CAMERAS_OBJ"); Log("dev: camera %016llx: %s", (unsigned long long)id, Have(it) ? "this player has it" : "this player does not have it"); }
    s_devTake = -1;
}
void CollectDev(const char* what, const char* arg) {
    if (!s_ok) { Log("dev: collectables not hooked"); return; }
    s_devTake = what && !strcmp(what, "take") && arg ? atoi(arg) : -1;
    if (!RunOnGameThread(DevJob, nullptr)) Log("dev: not in the world");
}
#endif

void InstallCollect() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    if (!Matches(kCollect, "4c8bdc5641544155415641574881ec60010000") || !Matches(kCompUpdate, "40534883ec2080795800") ||
        !Matches(kActorId, "8b510c488b05") || !Matches(kMissionFind, "4c8b5920") || !Matches(kMissionState, "89542410534883ec20") ||
        !Matches(kMissionHas, "48895c2408574883ec20") || !Matches(kHandleActor, "448b01") || !Matches(kCrc, "4885c9")) {
        Log("Collectables: code not as expected, collectables are not shared"); return; }
    if (MH_CreateHook(Base() + kCollect, (void*)Hook_Collect, (void**)&o_Collect) != MH_OK || MH_EnableHook(Base() + kCollect) != MH_OK ||
        MH_CreateHook(Base() + kCompUpdate, (void*)Hook_CompUpdate, (void**)&o_CompUpdate) != MH_OK || MH_EnableHook(Base() + kCompUpdate) != MH_OK ||
        MH_CreateHook(Base() + kActorId, (void*)Hook_ActorId, (void**)&o_ActorId) != MH_OK || MH_EnableHook(Base() + kActorId) != MH_OK) {
        Log("Collectables: could not hook, collectables are not shared"); return; }
    s_ok = true; Log("Collectables: shared with the other players in a game together");
}
