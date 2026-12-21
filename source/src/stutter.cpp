// SSD stutter fix (2.14): the traversal hitches the game has on DirectX 11 with a fast drive, after Vevo999's
// SunsetIOFix ("Sunset Overdrive SSD Traversal Stutter Fix", MIT licence: THIRD-PARTY-NOTICES.txt), which is a proxy
// xinput9_1_0.dll too, so the two could not be used together. Vulkan (DXVK, the mod's default) does not have these
// hitches; by default the fix is on with DirectX 11 only ([Advanced] StutterFix: 0 off, 1 with DirectX 11, 2 always).
//
// What it does (the same ideas as SunsetIOFix, written for the mod's own hooks):
//  1. Reading pace: on a fast drive the game's streaming gets a whole batch of the city's textures in one go and then
//     makes hundreds of them on the GPU in one frame. Its reads of the data files (the streaming thread's overlapped
//     reads, io.cpp, and the async reader's ReadFileEx) are given out at up to StutterMaxMBps (600 MB/s, after a burst
//     of StutterBurstMB, 2 MB), the way a quick hard drive delivers them; never on the game's main thread, and never
//     more than 250 ms for one read.
//  2. Loader budget: the threads that make textures and buffers in the background may spend StutterLoaderBudgetMs
//     (2 ms) of each frame on it; past that they wait for the next frame (at most 4 ms), so a burst is spread over a few
//     frames. Never the main thread or the thread that presents, nor during a loading screen (a long frame).
//  3. Read-backs: the game reads small results back from the GPU every frame (Map READ of a staging buffer), which on
//     DirectX 11 waits for the GPU to finish everything before it (35 to 150 ms hitches). The read now sends the GPU
//     the work waiting for it, waits at most StutterReadbackWaitMs (12 ms) for the new result, else gets the last
//     finished one (a frame older); if results keep coming late, the read-backs are left to the game (issue #51).
//  4. Shader cache: the game's shaders are noted in SunsetOverdriveReborn_shadercache.bin; at start-up they are all made
//     on a thread of their own, and when the game asks for one it already has, it gets that one (DirectX 11 drivers make
//     the same shader again at full cost), so a new part of the city does not stop to make its shaders.
#include "common.h"
#include <d3d11.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

static bool s_on = false; static DWORD s_mainTid = 0;
static LARGE_INTEGER s_qpf, s_qp0;
static double Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return double(t.QuadPart - s_qp0.QuadPart) / double(s_qpf.QuadPart); }
bool StutterOn() { return s_on; }
void StutterInit() {
    s_mainTid = GetCurrentThreadId(); QueryPerformanceFrequency(&s_qpf); QueryPerformanceCounter(&s_qp0);
    s_on = cfg.stutterFix == 2 || (cfg.stutterFix == 1 && !cfg.vulkan);
    if (s_on) Log("SSD stutter fix: on (reads paced at %d MB/s after %d MB, %d ms of a frame for the loader, read-backs wait %d ms at most, shader cache %s)",
                  cfg.stutterMBps, cfg.stutterBurstMB, cfg.stutterLoaderMs, cfg.stutterReadbackMs, cfg.stutterShaders ? "on" : "off");
    else Log("SSD stutter fix: off%s", cfg.stutterFix == 1 ? " (it is for DirectX 11; Vulkan does not need it)" : "");
}

// ------------------------------------------------------------ 1. reading pace
static SRWLOCK s_paceLock = SRWLOCK_INIT; static double s_nextFree = 0;
static volatile LONG64 s_pacedBytes = 0, s_pacedReads = 0, s_pacedUs = 0, s_maxUs = 0;
static thread_local HANDLE t_timer = nullptr;
static void PreciseSleep(double s) {
    if (s <= 0) return;
    if (!t_timer) { t_timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* high resolution */, TIMER_ALL_ACCESS); if (!t_timer) t_timer = CreateWaitableTimerW(nullptr, TRUE, nullptr); }
    if (t_timer) { LARGE_INTEGER due; due.QuadPart = -(LONGLONG)(s * 1e7); if (SetWaitableTimer(t_timer, &due, 0, nullptr, nullptr, FALSE)) { WaitForSingleObject(t_timer, INFINITE); return; } }
    Sleep((DWORD)(s * 1000.0 + 0.5));
}
void StutterPace(DWORD bytes) {
    if (!s_on || !bytes || GetCurrentThreadId() == s_mainTid) return;
    double rate = cfg.stutterMBps * 1048576.0, burst = cfg.stutterBurstMB * 1048576.0, now = Now();
    AcquireSRWLockExclusive(&s_paceLock);
    double t = s_nextFree, floor = now - burst / rate; if (t < floor) t = floor;      // a burst after a quiet moment
    t += bytes / rate; s_nextFree = t;
    ReleaseSRWLockExclusive(&s_paceLock);
    double wait = t - now; if (wait > 0.25) wait = 0.25;
    InterlockedAdd64(&s_pacedBytes, bytes); InterlockedIncrement64(&s_pacedReads);
    if (wait > 0.0002) { PreciseSleep(wait); LONG64 us = (LONG64)(wait * 1e6); InterlockedAdd64(&s_pacedUs, us);
        LONG64 m = s_maxUs; while (us > m && InterlockedCompareExchange64(&s_maxUs, us, m) != m) m = s_maxUs; }
}
// ReadFileEx (the game's async reader): the completion routine is wrapped, so the pace runs on the reading thread in
// its alertable wait (the read itself is not held up).
static SRWLOCK s_ovLock = SRWLOCK_INIT; static std::unordered_map<LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE>* s_ov;
static VOID CALLBACK PacedCompletion(DWORD err, DWORD bytes, LPOVERLAPPED ov) {
    LPOVERLAPPED_COMPLETION_ROUTINE r = nullptr;
    AcquireSRWLockExclusive(&s_ovLock); auto it = s_ov->find(ov); if (it != s_ov->end()) { r = it->second; s_ov->erase(it); } ReleaseSRWLockExclusive(&s_ovLock);
    if (!err) StutterPace(bytes);
    if (r) r(err, bytes, ov);
}
LPOVERLAPPED_COMPLETION_ROUTINE StutterWrapCompletion(LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE cr) {
    if (!s_on || !ov || !cr) return cr;
    AcquireSRWLockExclusive(&s_ovLock); if (!s_ov) s_ov = new std::unordered_map<LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE>(); (*s_ov)[ov] = cr; ReleaseSRWLockExclusive(&s_ovLock);
    return PacedCompletion;
}
void StutterUnwrap(LPOVERLAPPED ov) {    // ReadFileEx failed: the routine will not run
    if (!s_on || !s_ov) return; AcquireSRWLockExclusive(&s_ovLock); s_ov->erase(ov); ReleaseSRWLockExclusive(&s_ovLock);
}

// ------------------------------------------------------------ 2. loader budget (and the frame)
static volatile LONG64 s_frame = 0, s_bgUs = 0, s_waits = 0, s_timeouts = 0, s_waitUs = 0; static volatile DWORD s_presentTid = 0; static double s_lastPresent = 0;
static thread_local bool t_noThrottle = false; static thread_local double t_bypassUntil = 0;
static void Report();
void StutterFrame() {      // every Present (d3d.cpp)
    if (!s_on) return;
    s_presentTid = GetCurrentThreadId(); s_lastPresent = Now(); InterlockedExchange64(&s_bgUs, 0); InterlockedIncrement64(&s_frame);
    Report();
}
static void BgThrottle() {
    if (!s_on || cfg.stutterLoaderMs <= 0 || t_noThrottle || !s_presentTid) return;
    DWORD me = GetCurrentThreadId(); if (me == s_mainTid || me == s_presentTid) return;
    if (s_bgUs < (LONG64)cfg.stutterLoaderMs * 1000) return;
    double t0 = Now(); if (t0 < t_bypassUntil) return;
    if (t0 - s_lastPresent > 0.05) return;                  // a loading screen or a long frame: loading is not slowed down
    LONG64 f = s_frame; double lim = 0.004;
    while (s_frame == f) { if (Now() - t0 > lim) { InterlockedIncrement64(&s_timeouts); t_bypassUntil = Now() + 2.0; break; } SwitchToThread(); }   // no frame came: maybe the frame waits for this thread
    InterlockedIncrement64(&s_waits); InterlockedAdd64(&s_waitUs, (LONG64)((Now() - t0) * 1e6));
}
struct BgTimer { double t0; bool bg; BgTimer() { DWORD me = GetCurrentThreadId(); bg = s_on && me != s_mainTid && me != s_presentTid; if (bg) BgThrottle(); t0 = bg ? Now() : 0; }
                 ~BgTimer() { if (bg) InterlockedAdd64(&s_bgUs, (LONG64)((Now() - t0) * 1e6)); } };
void* StutterCreateBegin() { return s_on ? new BgTimer() : nullptr; }
void StutterCreateEnd(void* t) { delete (BgTimer*)t; }

// ------------------------------------------------------------ 3. read-backs
struct Shadow { std::vector<BYTE> data; UINT size = 0; bool valid = false, mapped = false; };
static SRWLOCK s_rbLock = SRWLOCK_INIT; static std::unordered_map<ID3D11Resource*, Shadow>* s_rb;
static volatile LONG64 s_rbFresh = 0, s_rbOld = 0, s_rbBlock = 0;
// The game reads back two small results a frame and paces itself by them (a result from a frame before makes it hold
// back: 215 fps fell to 124 when one of the two came a frame late). So a result is waited for, and:
//  - the work waiting to go to the GPU is sent first (Flush). A read that does not wait does not send it on every
//    driver, and then the result could not come in time: every read ran out its wait and got an old result, and the
//    game stayed at 40 to 50 fps with the GPU half idle (issue #51).
//  - if results still come late in more than a quarter of the reads over 2 s, the read-backs are left as the game
//    makes them (waiting, as without the fix) for the rest of the session.
static bool s_rbAside = false; static double s_rbWinT0 = 0; static int s_rbWinMaps = 0, s_rbWinOld = 0; static LONG64 s_rbFlushFrame = -1;
#ifdef SOR_DEV
static volatile LONG64 s_rbWaitUs = 0, s_rbTimeouts = 0, s_rbCalls = 0, s_rbBlockUs = 0;
volatile LONG g_devRbNoFlush = 0, g_devRbSim = 0, g_devRbNoGuard = 0;    // dev: no Flush; act as a driver whose results never come in time; no stepping aside
#endif
static void RbCount(bool old) {
    double n = Now(); if (!s_rbWinT0) s_rbWinT0 = n;
    s_rbWinMaps++; if (old) s_rbWinOld++;
    if (n - s_rbWinT0 < 2.0) return;
    bool late = s_rbWinMaps >= 60 && s_rbWinOld * 4 > s_rbWinMaps;
#ifdef SOR_DEV
    if (g_devRbNoGuard) late = false;
#endif
    if (late) { s_rbAside = true; Log("SSD stutter fix: the graphics card's results came late in %d of %d reads (2 s), so read-backs now wait as the game asks (as without the fix)", s_rbWinOld, s_rbWinMaps); }
    s_rbWinT0 = n; s_rbWinMaps = s_rbWinOld = 0;
}
typedef HRESULT (STDMETHODCALLTYPE* Map_t)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE*);
typedef void (STDMETHODCALLTYPE* Unmap_t)(ID3D11DeviceContext*, ID3D11Resource*, UINT);
typedef void (STDMETHODCALLTYPE* CopyRes_t)(ID3D11DeviceContext*, ID3D11Resource*, ID3D11Resource*);
typedef void (STDMETHODCALLTYPE* CopySub_t)(ID3D11DeviceContext*, ID3D11Resource*, UINT, UINT, UINT, UINT, ID3D11Resource*, UINT, const D3D11_BOX*);
typedef void (STDMETHODCALLTYPE* CopyCount_t)(ID3D11DeviceContext*, ID3D11Buffer*, UINT, ID3D11UnorderedAccessView*);
static Map_t o_Map; static Unmap_t o_Unmap; static CopyRes_t o_CopyRes; static CopySub_t o_CopySub; static CopyCount_t o_CopyCount;
static UINT SmallReadback(ID3D11Resource* r) {      // a small staging buffer the CPU reads: its size, else 0
    D3D11_RESOURCE_DIMENSION dim; r->GetType(&dim); if (dim != D3D11_RESOURCE_DIMENSION_BUFFER) return 0;
    ID3D11Buffer* b = nullptr; D3D11_BUFFER_DESC d = {}; if (FAILED(r->QueryInterface(__uuidof(ID3D11Buffer), (void**)&b)) || !b) return 0;
    b->GetDesc(&d); b->Release();
    return d.Usage == D3D11_USAGE_STAGING && (d.CPUAccessFlags & D3D11_CPU_ACCESS_READ) && d.ByteWidth && d.ByteWidth <= 65536 ? d.ByteWidth : 0;
}
static HRESULT STDMETHODCALLTYPE Hook_Map(ID3D11DeviceContext* c, ID3D11Resource* r, UINT s, D3D11_MAP t, UINT f, D3D11_MAPPED_SUBRESOURCE* m) {
    PERF(kPfMap);
    if (s_on && !s_rbAside && r && m && t == D3D11_MAP_READ && !(f & D3D11_MAP_FLAG_DO_NOT_WAIT) && !s)
        if (UINT size = SmallReadback(r)) {
            HRESULT hr;
#ifdef SOR_DEV
            double tw0 = Now(); InterlockedIncrement64(&s_rbCalls);
            if (g_devRbSim) hr = DXGI_ERROR_WAS_STILL_DRAWING; else
#endif
            ORIG(hr = o_Map(c, r, s, t, f | D3D11_MAP_FLAG_DO_NOT_WAIT, m));
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING && s_rbFlushFrame != s_frame) {     // send the GPU what is waiting (once a frame)
#ifdef SOR_DEV
                if (!g_devRbNoFlush)
#endif
                c->Flush(); s_rbFlushFrame = s_frame;
            }
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING && cfg.stutterReadbackMs > 0) {      // a short wait for the new result
                double until = Now() + cfg.stutterReadbackMs / 1000.0;
                while (hr == DXGI_ERROR_WAS_STILL_DRAWING && Now() < until) { SwitchToThread();
#ifdef SOR_DEV
                    if (g_devRbSim) continue;
#endif
                    ORIG(hr = o_Map(c, r, s, t, f | D3D11_MAP_FLAG_DO_NOT_WAIT, m)); }
#ifdef SOR_DEV
                if (hr == DXGI_ERROR_WAS_STILL_DRAWING) InterlockedIncrement64(&s_rbTimeouts);
#endif
            }
#ifdef SOR_DEV
            InterlockedAdd64(&s_rbWaitUs, (LONG64)((Now() - tw0) * 1e6));
#endif
            AcquireSRWLockExclusive(&s_rbLock); Shadow& sh = (*s_rb)[r]; if (sh.size != size) { sh.size = size; sh.data.assign(size, 0); sh.valid = false; }
            if (SUCCEEDED(hr)) { memcpy(sh.data.data(), m->pData, size); sh.valid = true; sh.mapped = false; ReleaseSRWLockExclusive(&s_rbLock); InterlockedIncrement64(&s_rbFresh); RbCount(false); return hr; }
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING && sh.valid) {          // the GPU is still busy: the last finished result
                m->pData = sh.data.data(); m->RowPitch = size; m->DepthPitch = size; sh.mapped = true; ReleaseSRWLockExclusive(&s_rbLock); InterlockedIncrement64(&s_rbOld); RbCount(true); return S_OK; }
            ReleaseSRWLockExclusive(&s_rbLock); InterlockedIncrement64(&s_rbBlock);   // nothing yet: wait this once
#ifdef SOR_DEV
            double tb0 = Now();
#endif
            ORIG(hr = o_Map(c, r, s, t, f, m));
#ifdef SOR_DEV
            InterlockedAdd64(&s_rbBlockUs, (LONG64)((Now() - tb0) * 1e6));
#endif
            if (SUCCEEDED(hr)) { AcquireSRWLockExclusive(&s_rbLock); Shadow& s2 = (*s_rb)[r]; memcpy(s2.data.data(), m->pData, size); s2.valid = true; s2.mapped = false; ReleaseSRWLockExclusive(&s_rbLock); }
            return hr;
        }
    HRESULT h0; ORIG(h0 = o_Map(c, r, s, t, f, m)); return h0;
}
static void STDMETHODCALLTYPE Hook_Unmap(ID3D11DeviceContext* c, ID3D11Resource* r, UINT s) {
    if (r && !s) { AcquireSRWLockExclusive(&s_rbLock); auto it = s_rb->find(r); bool mine = it != s_rb->end() && it->second.mapped; if (mine) it->second.mapped = false; ReleaseSRWLockExclusive(&s_rbLock);
        if (mine) return; }      // it was the copy that was handed out: nothing was mapped
    o_Unmap(c, r, s);
}
static bool Harvest(ID3D11DeviceContext* c, ID3D11Resource* dst) {      // before a read-back buffer is written again: keep its finished result
    if (!dst || s_rbAside) return false;
    AcquireSRWLockShared(&s_rbLock); auto it = s_rb->find(dst); bool known = it != s_rb->end() && !it->second.mapped; ReleaseSRWLockShared(&s_rbLock);
    if (!known) return false;
    D3D11_MAPPED_SUBRESOURCE m = {};
    if (SUCCEEDED(o_Map(c, dst, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) {
        AcquireSRWLockExclusive(&s_rbLock); Shadow& sh = (*s_rb)[dst]; if (sh.size && m.pData) { memcpy(sh.data.data(), m.pData, sh.size); sh.valid = true; } ReleaseSRWLockExclusive(&s_rbLock);
        o_Unmap(c, dst, 0);
    }
    return true;
}
// The copy into a read-back buffer is sent to the GPU at once (Flush), so it is on its way while the game records the
// rest of the frame, rather than when the game asks for the result (the wait there is shorter).
#ifdef SOR_DEV
volatile LONG g_devNoEarlyFlush = 0;
#endif
static void EarlyFlush(ID3D11DeviceContext* c) {
#ifdef SOR_DEV
    if (g_devNoEarlyFlush) return;
#endif
    if (c->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) { c->Flush(); s_rbFlushFrame = s_frame; }
}
static void STDMETHODCALLTYPE Hook_CopyRes(ID3D11DeviceContext* c, ID3D11Resource* d, ID3D11Resource* s) { bool rb = Harvest(c, d); o_CopyRes(c, d, s); if (rb) EarlyFlush(c); }
static void STDMETHODCALLTYPE Hook_CopySub(ID3D11DeviceContext* c, ID3D11Resource* d, UINT ds, UINT x, UINT y, UINT z, ID3D11Resource* s, UINT ss, const D3D11_BOX* b) { bool rb = Harvest(c, d); o_CopySub(c, d, ds, x, y, z, s, ss, b); if (rb) EarlyFlush(c); }
static void STDMETHODCALLTYPE Hook_CopyCount(ID3D11DeviceContext* c, ID3D11Buffer* d, UINT off, ID3D11UnorderedAccessView* u) { bool rb = Harvest(c, d); o_CopyCount(c, d, off, u); if (rb) EarlyFlush(c); }

// ------------------------------------------------------------ 4. shader cache
// types: 1 vertex, 2 pixel, 3 compute, 4 geometry, 5 hull, 6 domain
static SRWLOCK s_scLock = SRWLOCK_INIT; static std::unordered_map<uint64_t, IUnknown*>* s_made; static std::unordered_set<uint64_t>* s_known;
static FILE* s_scFile; static volatile LONG64 s_scReused = 0, s_scNew = 0, s_scPre = 0; static thread_local bool t_pre = false;
static uint64_t Fnv(const void* p, SIZE_T n, BYTE type) { uint64_t h = 1469598103934665603ull ^ type; for (SIZE_T i = 0; i < n; i++) { h ^= ((const BYTE*)p)[i]; h *= 1099511628211ull; } return h; }
static void CachePath(char* out, size_t n) { snprintf(out, n, "%s\\SunsetOverdriveReborn_shadercache.bin", ModDir()); }
// The game asks for a shader: one already made for the same code, if there is one (true: *out is it, with a reference).
bool StutterShaderReuse(BYTE type, const void* code, SIZE_T len, void* linkage, void** out) {
    if (!s_on || !cfg.stutterShaders || t_pre || linkage || !code || !out || !s_made) return false;
    uint64_t h = Fnv(code, len, type); IUnknown* o = nullptr;
    AcquireSRWLockShared(&s_scLock); auto it = s_made->find(h); if (it != s_made->end()) o = it->second; ReleaseSRWLockShared(&s_scLock);
    if (!o) return false;
    o->AddRef(); *out = o; InterlockedIncrement64(&s_scReused); return true;
}
// A shader the game made: noted in the cache file (new code only).
void StutterShaderMade(BYTE type, const void* code, SIZE_T len, void* linkage) {
    if (!s_on || !cfg.stutterShaders || t_pre || linkage || !code || len > (8u << 20)) return;
    uint64_t h = Fnv(code, len, type);
    AcquireSRWLockExclusive(&s_scLock);
    if (!s_known) s_known = new std::unordered_set<uint64_t>();
    bool fresh = s_known->insert(h).second;
    if (fresh) { if (!s_scFile) { char p[MAX_PATH]; CachePath(p, sizeof p); s_scFile = fopen(p, "ab"); }
        if (s_scFile && ftell(s_scFile) < (96l << 20)) { DWORD l = (DWORD)len; fwrite(&type, 1, 1, s_scFile); fwrite(&l, 4, 1, s_scFile); fwrite(&h, 8, 1, s_scFile); fwrite(code, 1, len, s_scFile); fflush(s_scFile); } }
    ReleaseSRWLockExclusive(&s_scLock);
    if (fresh) InterlockedIncrement64(&s_scNew);
}
static ID3D11Device* s_dev;
static DWORD WINAPI Precache(void*) {
    t_pre = true; t_noThrottle = true;
    char p[MAX_PATH]; CachePath(p, sizeof p); FILE* f = fopen(p, "rb"); if (!f) { Log("SSD stutter fix: no shader cache yet (it fills as the game makes its shaders)"); return 0; }
    double t0 = Now(); int made = 0, bad = 0; std::vector<BYTE> code;
    for (;;) {
        BYTE type; DWORD len; uint64_t h;
        if (fread(&type, 1, 1, f) != 1 || fread(&len, 4, 1, f) != 1 || fread(&h, 8, 1, f) != 1 || !len || len > (8u << 20)) break;
        code.resize(len); if (fread(code.data(), 1, len, f) != len) break;
        if (Fnv(code.data(), len, type) != h) { bad++; continue; }
        AcquireSRWLockExclusive(&s_scLock); if (!s_known) s_known = new std::unordered_set<uint64_t>(); bool fresh = s_known->insert(h).second; bool have = s_made->count(h) != 0; ReleaseSRWLockExclusive(&s_scLock);
        (void)fresh; if (have) continue;
        IUnknown* o = nullptr; HRESULT hr = E_FAIL;     // through the device as the game would (the mod's own look at each shader happens too)
        switch (type) {
        case 1: hr = s_dev->CreateVertexShader(code.data(), len, nullptr, (ID3D11VertexShader**)&o); break;
        case 2: hr = s_dev->CreatePixelShader(code.data(), len, nullptr, (ID3D11PixelShader**)&o); break;
        case 3: hr = s_dev->CreateComputeShader(code.data(), len, nullptr, (ID3D11ComputeShader**)&o); break;
        case 4: hr = s_dev->CreateGeometryShader(code.data(), len, nullptr, (ID3D11GeometryShader**)&o); break;
        case 5: hr = s_dev->CreateHullShader(code.data(), len, nullptr, (ID3D11HullShader**)&o); break;
        case 6: hr = s_dev->CreateDomainShader(code.data(), len, nullptr, (ID3D11DomainShader**)&o); break;
        }
        if (SUCCEEDED(hr) && o) { AcquireSRWLockExclusive(&s_scLock); (*s_made)[h] = o; ReleaseSRWLockExclusive(&s_scLock); made++; } else bad++;
    }
    fclose(f); InterlockedAdd64(&s_scPre, made);
    Log("SSD stutter fix: %d shaders made ahead in %.1f s (%d left out)", made, Now() - t0, bad);
    return 0;
}
#ifdef SOR_DEV
// developer builds: "stutter on|off" switches the whole fix while the game runs; "stutterstat" logs the read-backs since the last one
void DevStutter(const char* a) {
    if (!strcmp(a, "on") || !strcmp(a, "off")) { s_on = !strcmp(a, "on"); Log("dev: SSD stutter fix %s", s_on ? "on" : "off"); return; }
    if (!strcmp(a, "back")) { s_rbAside = false; s_rbWinT0 = 0; s_rbWinMaps = s_rbWinOld = 0; Log("dev: read-backs taken over again"); return; }
    static double last = 0; static LONG64 lastF = 0; double n = Now(), dt = last ? n - last : 0; last = n; LONG64 fr = s_frame - lastF; lastF = s_frame;
    LONG64 calls = InterlockedExchange64(&s_rbCalls, 0), wu = InterlockedExchange64(&s_rbWaitUs, 0), to = InterlockedExchange64(&s_rbTimeouts, 0), bu = InterlockedExchange64(&s_rbBlockUs, 0);
    Log("dev: read-backs in %.1f s (%lld frames): %lld maps, %lld new, %lld a frame old, %lld blocked (%.1f ms); waiting %.1f ms in all (%.2f ms a frame), %lld waits ran out (flush %ld, wait %d ms)",
        dt, fr, calls, InterlockedExchange64(&s_rbFresh, 0), InterlockedExchange64(&s_rbOld, 0), InterlockedExchange64(&s_rbBlock, 0), bu / 1000.0, wu / 1000.0, fr ? wu / 1000.0 / fr : 0.0, to, (long)!g_devRbNoFlush, cfg.stutterReadbackMs);
    if (s_rbAside) Log("dev: read-backs are left to the game (stepped aside)");
}
#endif
// Every 30 s: what the fix did (the log).
static void Report() {
    static double last = 0; double n = Now(); if (n - last < 30) return; if (!last) { last = n; return; }
    double dt = n - last; last = n;
    LONG64 b = InterlockedExchange64(&s_pacedBytes, 0), r = InterlockedExchange64(&s_pacedReads, 0), us = InterlockedExchange64(&s_pacedUs, 0), mx = InterlockedExchange64(&s_maxUs, 0);
    LONG64 w = InterlockedExchange64(&s_waits, 0), to = InterlockedExchange64(&s_timeouts, 0), wu = InterlockedExchange64(&s_waitUs, 0);
    LONG64 rf = InterlockedExchange64(&s_rbFresh, 0), ro = InterlockedExchange64(&s_rbOld, 0), rb = InterlockedExchange64(&s_rbBlock, 0);
    LONG64 su = InterlockedExchange64(&s_scReused, 0), sn = InterlockedExchange64(&s_scNew, 0);
    Log("SSD stutter fix, last %.0f s: %lld reads (%.0f MB) paced %.0f ms in all (longest %.1f ms); loader waited %lld times (%.0f ms, %lld timed out); read-backs %lld new, %lld a frame old, %lld waited; shaders %lld given again, %lld new",
        dt, r, b / 1048576.0, us / 1000.0, mx / 1000.0, w, wu / 1000.0, to, rf, ro, rb, su, sn);
}
// the device's other shader kinds and resources (pixel and compute shaders, and 2D textures, go through d3d.cpp's hooks)
typedef HRESULT (STDMETHODCALLTYPE* MakeShader_t)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, void**);
typedef HRESULT (STDMETHODCALLTYPE* MakeBuf_t)(ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
typedef HRESULT (STDMETHODCALLTYPE* MakeTex3_t)(ID3D11Device*, const D3D11_TEXTURE3D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture3D**);
static MakeShader_t o_VS, o_GS, o_HS, o_DS; static MakeBuf_t o_Buf; static MakeTex3_t o_Tex3;
#define SHADER_HOOK(name, type, orig) static HRESULT STDMETHODCALLTYPE name(ID3D11Device* d, const void* c, SIZE_T n, ID3D11ClassLinkage* l, void** o) { \
    if (StutterShaderReuse(type, c, n, l, o)) return S_OK; BgTimer t; HRESULT h = orig(d, c, n, l, o); if (SUCCEEDED(h)) StutterShaderMade(type, c, n, l); return h; }
SHADER_HOOK(Hook_VS, 1, o_VS) SHADER_HOOK(Hook_GS, 4, o_GS) SHADER_HOOK(Hook_HS, 5, o_HS) SHADER_HOOK(Hook_DS, 6, o_DS)
static HRESULT STDMETHODCALLTYPE Hook_Buf(ID3D11Device* d, const D3D11_BUFFER_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Buffer** out) { BgTimer t; return o_Buf(d, desc, init, out); }
static HRESULT STDMETHODCALLTYPE Hook_Tex3(ID3D11Device* d, const D3D11_TEXTURE3D_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Texture3D** out) { BgTimer t; return o_Tex3(d, desc, init, out); }
static void* VT(void* obj, int i) { return (*(void***)obj)[i]; }
void StutterHookDevice(ID3D11Device* d, ID3D11DeviceContext* c) {
    if (!s_on) return;
    static bool done = false; if (done) return; done = true;
    s_dev = d; s_rb = new std::unordered_map<ID3D11Resource*, Shadow>(); s_made = new std::unordered_map<uint64_t, IUnknown*>();
    if (cfg.stutterReadbackMs >= 0) {
        Hook(VT(c, 14), (void*)Hook_Map, (void**)&o_Map, "Map"); Hook(VT(c, 15), (void*)Hook_Unmap, (void**)&o_Unmap, "Unmap");
        Hook(VT(c, 47), (void*)Hook_CopyRes, (void**)&o_CopyRes, "CopyResource"); Hook(VT(c, 46), (void*)Hook_CopySub, (void**)&o_CopySub, "CopySubresourceRegion");
        Hook(VT(c, 49), (void*)Hook_CopyCount, (void**)&o_CopyCount, "CopyStructureCount");
    }
    Hook(VT(d, 3), (void*)Hook_Buf, (void**)&o_Buf, "CreateBuffer"); Hook(VT(d, 6), (void*)Hook_Tex3, (void**)&o_Tex3, "CreateTexture3D");
    Hook(VT(d, 12), (void*)Hook_VS, (void**)&o_VS, "CreateVertexShader"); Hook(VT(d, 13), (void*)Hook_GS, (void**)&o_GS, "CreateGeometryShader");
    Hook(VT(d, 16), (void*)Hook_HS, (void**)&o_HS, "CreateHullShader"); Hook(VT(d, 17), (void*)Hook_DS, (void**)&o_DS, "CreateDomainShader");
    if (cfg.stutterShaders) if (HANDLE h = CreateThread(nullptr, 0, Precache, nullptr, 0, nullptr)) { SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(h); }
}
