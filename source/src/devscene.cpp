// Developer build only: what the game's cutscenes (Cinematic2) and its sounds do, in the log, to compare two PCs.
#include "common.h"
#ifdef SOR_DEV
#include "MinHook.h"
#include <stdarg.h>
#include <math.h>
static uint8_t* B() { return (uint8_t*)g_exe; }
int LinkRole(); bool InWorld();
static uint8_t* ActorOf(uint32_t ref) { return ref ? ((uint8_t* (*)(void*))(B() + 0x17ee710))(&ref) : nullptr; }
static uint8_t* CompAt(void* h) { return ((uint8_t* (*)(void*))(B() + 0x198bf80))(h); }
static uint64_t FileId(uint8_t* a) { return ((uint64_t (*)(void*))(B() + 0x17f0990))(a); }
static void* CompOf(uint8_t* a, uint32_t t) { return *(uint16_t*)(a + 0x88) ? ((void* (*)(void*, void*))(B() + 0x198b8c0))(a + 0x80, B() + t) : ((void* (*)(void*, void*))(B() + 0x17ebe20))(a + 0x58, B() + t); }
static void Chain(char* o, size_t n, int skip) {
    void* st[14]; USHORT k = RtlCaptureStackBackTrace(skip, 14, st, nullptr); size_t l = 0; o[0] = 0;
    for (USHORT i = 0; i < k && l + 12 < n; i++) { uint8_t* r = (uint8_t*)st[i]; if (r > B() && r < B() + 0x5000000) l += snprintf(o + l, n - l, " %x", (unsigned)(r - B())); else l += snprintf(o + l, n - l, " -"); }
}
static void Who(char* o, size_t n, uint8_t* a) {
    if (!a) { snprintf(o, n, "nobody"); return; } float p[3] = {}; uint8_t* m = *(uint8_t**)a; if (m) memcpy(p, m + 0x30, 12);
    uint8_t* hero = (uint8_t*)CompOf(a, 0x41d4ef0); bool own = ((bool (*)(void*))(B() + 0x17f0d80))(a);
    snprintf(o, n, "%x id %016llx net %x%s%s at %.1f %.1f %.1f%s", (unsigned)((*(uint16_t*)(a + 0x10) & 0x7ff) << 20 | (*(uint32_t*)(a + 0xc) & 0xfffff)), (unsigned long long)FileId(a), *(uint32_t*)(a + 0x90), own ? " own" : "", hero ? " PERSON" : "", p[0], p[1], p[2],
        !m ? " no model" : *(uint16_t*)(m + 0x72) & 0x20 ? " hidden" : "");
}
extern volatile LONG g_devTrace;
// the scenes' own notes ("starting vfx", "triggering play", ...): 13 calls to an empty function
static volatile LONG s_sayLeft = 60000;
static void SceneSay(uint8_t* comp, void* track, uint32_t tbits, const char* fmt, ...) {
    if (!fmt || (strstr(fmt, "triggering") && !g_devTrace) || InterlockedDecrement(&s_sayLeft) < 0) return; char t[300]; va_list v; va_start(v, fmt);
    size_t k = 0; for (const char* f = fmt; *f && k + 80 < sizeof t; f++) { if (*f != '%') { t[k++] = *f; continue; } f++; if (*f == 'd') k += snprintf(t + k, sizeof t - k, "%08x", va_arg(v, uint32_t)); else if (*f == 's') { const char* s = va_arg(v, const char*); k += snprintf(t + k, sizeof t - k, "%.70s", s ? s : "-"); } }
    t[k] = 0; va_end(v); float at; memcpy(&at, &tbits, 4); char w[200]; Who(w, sizeof w, comp ? *(uint8_t**)(comp + 8) : nullptr);
    Log("dev: scene %p %.2f: %s | %s", comp ? *(void**)(comp + 0x68) : nullptr, at, t, w);
}
typedef void* (*PlaySnd_t)(void*, uint32_t, uint32_t, uint32_t, const char*, const char*, void*, void*, int, bool); static PlaySnd_t o_PlaySnd; volatile LONG g_devSounds = 0;
static void* Hook_PlaySnd(void* out, uint32_t obj, uint32_t ev, uint32_t bank, const char* a, const char* b, void* x, void* y, int z, bool w) {
    if (g_devSounds > 0) { InterlockedDecrement(&g_devSounds); char c[180]; Chain(c, sizeof c, 1); uint8_t* co = CompAt(&obj); char t[200]; t[0] = 0; if (co) Who(t, sizeof t, *(uint8_t**)(co + 8));
        Log("dev: sound %08x %08x %.60s / %.60s on %08x (%s), ext %p %p %x:%s", ev, bank, a && (uintptr_t)a > 0x10000 ? a : "-", b && (uintptr_t)b > 0x10000 ? b : "-", obj, t, x, y, z, c); }
    return o_PlaySnd(out, obj, ev, bank, a, b, x, y, z, w);
}
typedef uint32_t (*Post_t)(uint32_t, uint64_t, uint32_t, void*, void*, uint32_t, void*, uint32_t); static Post_t o_Post;
static uint32_t Hook_Post(uint32_t ev, uint64_t obj, uint32_t fl, void* cb, void* ck, uint32_t n, void* ext, uint32_t id) {
    uint32_t r = o_Post(ev, obj, fl, cb, ck, n, ext, id); if (g_devSounds > 0) { char c[180]; Chain(c, sizeof c, 1); Log("dev: sound posted %08x on %llx, %u outside files -> %u:%s", ev, (unsigned long long)obj, n, r, c); } return r;
}
typedef uint32_t (*PostS_t)(const char*, uint64_t, uint32_t, void*, void*, uint32_t, void*, uint32_t); static PostS_t o_PostS;
static uint32_t Hook_PostS(const char* ev, uint64_t obj, uint32_t fl, void* cb, void* ck, uint32_t n, void* ext, uint32_t id) {
    uint32_t r = o_PostS(ev, obj, fl, cb, ck, n, ext, id); if (g_devSounds > 0) { char c[180]; Chain(c, sizeof c, 1); Log("dev: sound posted %.60s on %llx, %u outside files (%08x) -> %u:%s", ev, (unsigned long long)obj, n, ext ? *(uint32_t*)ext : 0, r, c); } return r;
}
static uint8_t* AssetOfScene(uint8_t* sc) { uint8_t* as = *(uint8_t**)(sc + 0x60); return as && *(uint32_t*)(as + 4) == *(uint32_t*)(sc + 0x58) ? as : nullptr; }
static void SayActors(uint8_t* sc) {
    uint8_t* as = AssetOfScene(sc); int n = *(uint16_t*)(sc + 0x138); uint8_t* e = *(uint8_t**)(sc + 0x130); if (!e) return; int32_t* tb = as ? *(int32_t**)(as + 0x88) : nullptr;
    Log("dev: scene %p (%08x): %d actors, hero kind %08x, flags %x, heroes' list: [%x %x %d own %d] [%x %x %d own %d], this player's %d", sc, *(uint32_t*)(sc + 0x58), n, *(uint32_t*)(sc + 0x220), *(uint32_t*)(sc + 0x4c),
        *(uint32_t*)(B() + 0x44e6d00), *(uint32_t*)(B() + 0x44e6d04), *(int*)(B() + 0x44e6d08), B()[0x44e6d0c], *(uint32_t*)(B() + 0x44e6d10), *(uint32_t*)(B() + 0x44e6d14), *(int*)(B() + 0x44e6d18), B()[0x44e6d1c], *(int*)(B() + 0x44e6d80));
    for (int i = 0; i < n && i < 60; i++, e += 0x40) { uint8_t* rec = tb ? *(uint8_t**)(as + 0x80) + tb[i * 4 + 2] : nullptr; char w[200]; Who(w, sizeof w, ActorOf(*(uint32_t*)(e + 8)));
        uint8_t* c = CompAt(e + 0xc); Log("dev:   actor %d: asset %08x, kind %04x name %08x %016llx, flags %04x state %d (was %d), comp %s tracks %d: %s", i, *(uint8_t**)e ? *(uint32_t*)(*(uint8_t**)e + 4) : 0, rec ? *(uint16_t*)rec : 0, rec ? *(uint32_t*)(rec + 4) : 0,
            *(unsigned long long*)(e + 0x20), *(uint16_t*)(e + 0x34), *(int*)(e + 0x38), *(int*)(e + 0x3c), c ? "yes" : "NONE", c ? *(int*)(c + 0x88) : 0, w); }
}
// the effects a scene's file has (track kind 4): which hero kinds they are for, when, their files
static void SayEffects(uint8_t* sc) {
    uint8_t* as = AssetOfScene(sc); if (!as) return; int n = *(uint16_t*)(as + 0x62); uint8_t* t = *(uint8_t**)(as + 0xc0); if (!t) return; int kinds[24][3] = {};
    for (int i = 0; i < n; i++) { uint8_t* r = *(uint8_t**)(t + i * 16 + 8); if (!r) continue; int k = r[0]; uint32_t m = *(uint32_t*)(r + 0x10); if (k < 24) { kinds[k][0]++; if (m & 2) kinds[k][1]++; if (m & 4) kinds[k][2]++; } if (k != 4) continue;
        int en = *(uint16_t*)(r + 0x20); for (int j = 0; j < en && j < 12; j++) { uint8_t* e = r + 0x28 + j * 0x68; int32_t o = *(int32_t*)(e + 0x14), o2 = *(int32_t*)(e + 0x60); Log("dev:   effect track %016llx for kinds %x, flags %x: %.2f to %.2f, how %d, %.80s | %.60s", *(unsigned long long*)(r + 0x18), m, r[1], *(float*)e, *(float*)(e + 4), e[0xa], o != -1 ? (char*)(r + o) : "-", o2 != -1 ? (char*)(r + o2) : "-"); } }
    char l[500]; int k = 0; for (int i = 0; i < 24; i++) if (kinds[i][0]) k += snprintf(l + k, sizeof l - k, " %d:%d/%d/%d", i, kinds[i][0], kinds[i][1], kinds[i][2]); Log("dev:   tracks by kind (all/for him/for her):%s", k ? l : " none");
}
typedef void (*Vfx_t)(uint8_t*, uint8_t*, uint8_t*, float); static Vfx_t o_Vfx;
static void Hook_Vfx(uint8_t* c, uint8_t* r, uint8_t* sl, float dt) {
    static volatile LONG left = 400; int en = *(uint16_t*)(r + 0x20); float now = *(float*)(sl + 0x1c), was = *(float*)(sl + 0x18);
    for (int j = 0; j < en && j < 40; j++) { uint8_t* e = r + 0x28 + j * 0x68; if (*(float*)e <= now && *(float*)e > was && InterlockedDecrement(&left) >= 0) Log("dev: scene %p effect due: event %.2f to %.2f, slice %.3f to %.3f (scene %.3f), there already %p", *(void**)(c + 0x68), *(float*)e, *(float*)(e + 4), was, now, *(float*)(sl + 0x14), ((void* (*)(void*, void*))(B() + 0x199ff00))(*(void**)(c + 0x68), e)); }
    o_Vfx(c, r, sl, dt);
}
struct Seen { uint8_t* c; int st; ULONGLONG at; }; static Seen s_seen[8]; volatile LONG g_devSceneActors = 1;
void DevSceneTick() {
    static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (now < next) return; next = now + 60;
    static int aa = -1; int m = *(int*)(B() + 0x42aed00); static uint32_t lock = 0, fl = 0; uint32_t l = *(uint32_t*)(B() + 0x3102e58), f = B()[0x3102e60];
    if (l != lock || f != fl) { Log("dev: moves not unlocked yet: %08x (was %08x), amp slots %x", l, lock, f); lock = l; fl = f; }
    int scenes = 0; if (InWorld()) {
        struct { uint8_t* arr; int n; int pad; void* a; void* b; } q = {}; ((void (*)(void*, void*, void*, void*, int))(B() + 0x1814390))(B() + 0x4278740, &q, B() + 0x44e6c10, nullptr, 0); scenes = q.n;
        for (int i = 0; i < q.n && i < 32; i++) { uint8_t* c = CompAt(q.arr + i * 0x10 + 8); if (!c) continue; int st = *(int*)(c + 0x50);
            Seen* s = nullptr; for (auto& e : s_seen) if (e.c == c) { s = &e; break; } if (!s) for (auto& e : s_seen) if (!e.c || now - e.at > 1500) { e = { c, -1, now }; s = &e; break; } if (!s) continue; s->at = now;
            if (st != s->st) { if ((st == 6 || st == 7) && s->st != 6 && g_devSceneActors) { SayActors(c); SayEffects(c); } s->st = st; } }
        ((void (*)(void*))(B() + 0x17eb820))(&q); }
    if (m != aa) { Log("dev: the game's anti-aliasing %d -> %d (%d scenes)", aa, m, scenes); aa = m; }
}
void DevScenes() {      // dev "scenes": the scripts that play a scene: their id, the scene's file, and where it is set
    uint8_t* t = *(uint8_t**)(B() + 0x4278fd0); uint32_t n = *(uint32_t*)(B() + 0x4278fec); int k = 0; if (!t || n > 0x100000) return;
    for (uint32_t i = 0; i < n; i++) { uint8_t* a = t + (size_t)i * 0xa0; if (!(*(uint16_t*)(a + 0x10) & 0x7ff) || (*(uint32_t*)(a + 0xc) & 0xfffff) != i || (*(uint16_t*)(a + 8) & 0x400)) continue;
        uint8_t* cs = *(uint8_t**)(a + 0x68); int cn = *(uint16_t*)(a + 0x70); for (int j = 0; j < cn && cs && j < 40; j++) { uint8_t* c = *(uint8_t**)(cs + j * 16 + 8); if (!c || *(uint8_t**)c != B() + 0x2901f38) continue;
            uint8_t* at = ActorOf(*(uint32_t*)(c + 0x58)); uint8_t* sc = at ? (uint8_t*)CompOf(at, 0x44e6dc0) : nullptr; char w[200]; Who(w, sizeof w, at); Log("dev:   scene script %016llx (zone %u): file %08x, %s", (unsigned long long)FileId(a), *(uint32_t*)(a + 0x10) & 0x7ff, sc ? *(uint32_t*)(sc + 0x48) : 0, w); k++; } }
    Log("dev: %d scripts play a scene", k);
}
void DevMoves(uint32_t lock) {      // dev "moves [mask]": lock these moves (to test), and which moves are locked; the scripts that unlock moves
    uint8_t* u = B() + 0x3102e48; if (lock) *(uint32_t*)(u + 0x10) |= lock; Log("dev: moves: own locked %08x, as the game sees it %08x, amp slots %x", *(uint32_t*)(u + 0x10), ((uint32_t (*)(uint8_t*))(B() + 0x1d72c0))(u), u[0x18]);
    uint8_t* t = *(uint8_t**)(B() + 0x4278fd0); uint32_t n = *(uint32_t*)(B() + 0x4278fec); if (!t || n > 0x100000) return;
    for (uint32_t i = 0; i < n; i++) { uint8_t* a = t + (size_t)i * 0xa0; if (!(*(uint16_t*)(a + 0x10) & 0x7ff) || (*(uint32_t*)(a + 0xc) & 0xfffff) != i || (*(uint16_t*)(a + 8) & 0x400)) continue;
        uint8_t* cs = *(uint8_t**)(a + 0x68); int cn = *(uint16_t*)(a + 0x70); for (int j = 0; j < cn && cs && j < 40; j++) { uint8_t* c = *(uint8_t**)(cs + j * 16 + 8); if (!c || *(uint8_t**)c != B() + 0x24a33d0) continue;
            Log("dev:   moves script %016llx: moves %08x, for good %d, +5e %d", (unsigned long long)FileId(a), *(uint32_t*)(c + 0x50), c[0x54], c[0x5e]); } }
}
void DevHexList() {     // dev "hexlist": every hex of the city: its place, name, and the names of its zones
    uint8_t* w = B() + 0x3adef80; uint8_t* db = *(uint8_t**)(w + 0x18088); int n = db ? *(int*)(db + 0x58) : 0; auto name = [&](int z) { return ((const char* (*)(void*, int))(B() + 0x1941930))(*(void**)(w + 0x10), z); };
    for (int i = 0; i < n && i < 1024; i++) { uint8_t* h = ((uint8_t* (*)(uint8_t*, int))(B() + 0x1258e80))(db, i); if (!h) continue; Log("dev: hex %d %.80s at %.0f %.0f %.0f", i, name(*(int16_t*)(h + 0x64)), *(float*)(h + 4), *(float*)(h + 8), *(float*)(h + 0xc)); }
}
void DevSceneSet(uint64_t id, const char* path) {     // dev "sceneset <thing> <path of a .cinematic2>": loads that scene's file and makes the thing (a scene's place in the city) play it
    uint8_t** v = ((uint8_t** (*)(void*, uint64_t))(B() + 0x12568b0))(B() + 0x42790d8, id); uint8_t* a = v ? *v : nullptr; uint8_t* sc = a ? (uint8_t*)CompOf(a, 0x44e6dc0) : nullptr; if (!sc) { Log("dev: no scene's place %016llx here", (unsigned long long)id); return; }
    uint32_t crc = 0; ((uint32_t* (*)(uint32_t*, const char*))(B() + 0x1e42770))(&crc, path); ((void* (*)(void*, const char*, int, const char*, int))(B() + 0x1824450))(B() + 0x37aa970, path, 0, "Script", 0);
    Log("dev: scene's place %016llx: file %08x -> %08x", (unsigned long long)id, *(uint32_t*)(sc + 0x48), crc); *(uint32_t*)(sc + 0x48) = crc;
}
void DevRegions(const char* part, int go) {      // dev "regions <part of a name>": the level's regions; "regions <number> go": the host's game goes to that one, as a mission's script does
    uint8_t* w = *(uint8_t**)(B() + 0x4203580); uint8_t* l = w ? *(uint8_t**)(w + 0x10) : nullptr; uint8_t* gs = ((uint8_t* (*)())(B() + 0x12a3230))(); if (!l || !gs) return; int n = *(int*)(l + 0x3c), k = 0;
    if (go == 4) { bool ok = ((bool (*)(void*, int))(B() + 0x12a4000))(gs, atoi(part)); Log("dev: region %s loaded too: %d", part, ok); return; }
    if (go > 1) { static int16_t id[1]; id[0] = (int16_t)atoi(part); ((void (*)(void*, int16_t*, int, bool))(B() + 0x12a4d30))(gs, id, 1, go == 2); Log("dev: area %d switched %s", id[0], go == 2 ? "on" : "off"); return; }
    if (go) { int i = atoi(part); bool ok = ((bool (*)(void*, int))(B() + 0x1260810))(w, i); Log("dev: region %d asked for: %d", i, ok); return; }
    Log("dev: %d regions, now %d / %d", n, *(int*)(gs + 0x4d0), *(int*)(gs + 0x4d4));
    for (int i = 0; i < n && k < 200; i++) { const char* nm = ((const char* (*)(void*, int))(B() + 0x1941930))(l, i); if (!nm) continue; char low[200]; int j = 0; for (; nm[j] && j < 199; j++) low[j] = (char)tolower(nm[j]); low[j] = 0; if (!strstr(low, part)) continue; k++;
        Log("dev:   region %d type %d parent %d: %.150s", i, ((int (*)(void*, int))(B() + 0x1941a50))(l, i), ((int (*)(void*, int))(B() + 0x1941990))(l, i), nm); }
}
volatile LONG g_devTrace = 0;
typedef bool (*Enq_t)(void*, uint32_t*, uint32_t, uint32_t); static Enq_t o_Enq;
static bool Hook_Enq(void* q, uint32_t* h, uint32_t msg, uint32_t from) {
    if (g_devTrace > 0) { uint8_t* c = CompAt(h); uint32_t f = from; uint8_t* o = CompAt(&f); uint8_t* a = c ? *(uint8_t**)(c + 8) : nullptr; uint8_t* oa = o ? *(uint8_t**)(o + 8) : nullptr;
        if (c && a && InterlockedDecrement(&g_devTrace) >= 0) Log("dev: trace: %x %016llx gets %x from %x %016llx", (unsigned)(*(uint8_t**)c - B()), (unsigned long long)FileId(a), msg, o ? (unsigned)(*(uint8_t**)o - B()) : 0, oa ? (unsigned long long)FileId(oa) : 0); }
    return o_Enq(q, h, msg, from);
}
void InstallDevScene() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    static const uint32_t calls[] = { 0x19a9514, 0x19a965f, 0x19a9925, 0x19a99ee, 0x19a9abb, 0x19a9d41, 0x19a9f01, 0x19ab980, 0x19abaf8, 0x19accd8, 0x19aced9, 0x19acfe1, 0x19ad8e3 };
    uint8_t* near_ = nullptr; for (uint8_t* p = B() - 0x10000; p > B() - 0x70000000 && !near_; p -= 0x100000) near_ = (uint8_t*)VirtualAlloc(p, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    int n = 0; if (near_) { near_[0] = 0x48; near_[1] = 0xb8; void* f = (void*)SceneSay; memcpy(near_ + 2, &f, 8); near_[10] = 0xff; near_[11] = 0xe0;
        for (uint32_t c : calls) { uint8_t* p = B() + c; int32_t d; memcpy(&d, p + 1, 4); if (*p != 0xe8 || p + 5 + d != B() + 0x19a8240) continue; DWORD o; if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &o)) continue; int32_t nd = (int32_t)(near_ - (p + 5)); memcpy(p + 1, &nd, 4); VirtualProtect(p, 5, o, &o); n++; } }
    bool a = MH_CreateHook(B() + 0x18647c0, (void*)Hook_PlaySnd, (void**)&o_PlaySnd) == MH_OK && MH_EnableHook(B() + 0x18647c0) == MH_OK;
    bool b = MH_CreateHook(B() + 0x22a6f80, (void*)Hook_Post, (void**)&o_Post) == MH_OK && MH_EnableHook(B() + 0x22a6f80) == MH_OK;
    bool c = MH_CreateHook(B() + 0x22a7160, (void*)Hook_PostS, (void**)&o_PostS) == MH_OK && MH_EnableHook(B() + 0x22a7160) == MH_OK;
    if (MH_CreateHook(B() + 0x17dfd30, (void*)Hook_Enq, (void**)&o_Enq) == MH_OK) MH_EnableHook(B() + 0x17dfd30);
    if (MH_CreateHook(B() + 0x19ad710, (void*)Hook_Vfx, (void**)&o_Vfx) == MH_OK) MH_EnableHook(B() + 0x19ad710);
    Log("dev: scene notes: %d of 13 calls, sounds %d %d %d", n, a, b, c);
}
#endif
