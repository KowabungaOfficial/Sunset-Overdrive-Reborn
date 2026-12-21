// Developer builds: the performance tools ("perf start" / "perf stop <label>" in SunsetOverdriveReborn_cmd.txt).
// Between the two it records, and then logs:
//  - every frame's time: average fps, 1% and 0.1% lows (the fps of the slowest 1% / 0.1% of frames, averaged), the
//    99% / 99.9% frame times, the spread (standard deviation) and the pacing (average change from one frame to the next);
//  - the GPU's time for each frame (timestamp queries at the end of Present and at the next Present, read a few frames
//    later without waiting, so the measuring never holds up the CPU or the GPU);
//  - how long Present itself took (long: waiting for the GPU, so the frame is GPU-bound);
//  - the mod's own CPU time in its hot hooks (calls and time per frame, the game's own call inside each not counted);
//  - CPU time of every thread (with its name) as a share of one core, RAM (private bytes, working set), VRAM in use
//    (DXGI's budget query), handles, GDI and USER objects.
// Release builds have none of it (common.h makes the PERF macros empty).
#include "common.h"
#ifdef SOR_DEV
#include <d3d11.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <intrin.h>
#include <vector>
#include <algorithm>
#include <cmath>

static const char* kPerfNames[kPfCount] = { "PSSetShader", "PSSetSamplers", "CSSetShader", "Dispatch", "Draw calls", "Present (mod work)",
    "Present (the call)", "Map read-backs", "File reads", "Other D3D (mod)",
    "Game tick (all)", "  online", "  co-op", "  guest", "  matchmaking", "  teleports", "  zone watch", "  collectables", "  Chaos Squad", "  dev watch", "  jobs", "Menu/HUD calls", "VirtualQuery (mod, all threads)", "Map marker hook" };
struct PerfSlot { volatile LONG64 calls[kPfCount], cyc[kPfCount]; };
static PerfSlot* s_slots[64]; static volatile LONG s_slotN = 0;
static thread_local PerfSlot* t_slot = nullptr;
volatile LONG g_perfOn = 0;
PerfSlot* PerfThreadSlot() {
    if (t_slot) return t_slot;
    LONG i = InterlockedIncrement(&s_slotN) - 1; if (i >= 64) return nullptr;
    t_slot = new PerfSlot(); memset(t_slot, 0, sizeof *t_slot); s_slots[i] = t_slot; return t_slot;
}
void PerfAdd(int id, unsigned long long cyc) { PerfSlot* s = PerfThreadSlot(); if (!s) return; s->calls[id]++; s->cyc[id] += cyc; }

// ---- GPU frame time
static ID3D11Device* s_dev; static ID3D11DeviceContext* s_ctx;
struct GpuQ { ID3D11Query *dj = nullptr, *a = nullptr, *b = nullptr; bool open = false, done = true; };
static GpuQ s_q[8]; static int s_qi = 0; static std::vector<float> s_gpu; static std::vector<float> s_ft, s_presentMs;
void PerfDevice(ID3D11Device* d, ID3D11DeviceContext* c) { s_dev = d; s_ctx = c; }
static void Collect() {
    for (auto& q : s_q) {
        if (q.done || q.open || !q.dj) continue;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj; UINT64 a, b;
        if (s_ctx->GetData(q.dj, &dj, sizeof dj, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
        if (s_ctx->GetData(q.a, &a, 8, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK || s_ctx->GetData(q.b, &b, 8, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
        q.done = true;
        if (g_perfOn && !dj.Disjoint && dj.Frequency && b > a) s_gpu.push_back((float)((double)(b - a) * 1000.0 / (double)dj.Frequency));
    }
}
// Called just before the game's Present (after the mod's own drawing) and just after it.
void PerfBeforePresent() {
    if (!s_dev) return;
    GpuQ& q = s_q[s_qi]; if (q.open) { s_ctx->End(q.b); s_ctx->End(q.dj); q.open = false; q.done = false; s_qi = (s_qi + 1) % 8; }
    Collect();
}
void PerfAfterPresent() {
    if (!s_dev || !g_perfOn) return;
    GpuQ& q = s_q[s_qi]; if (!q.done) return;            // still waiting for an old one: skip this frame
    if (!q.dj) { D3D11_QUERY_DESC d = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, t = { D3D11_QUERY_TIMESTAMP, 0 };
        if (FAILED(s_dev->CreateQuery(&d, &q.dj)) || FAILED(s_dev->CreateQuery(&t, &q.a)) || FAILED(s_dev->CreateQuery(&t, &q.b))) return; }
    s_ctx->Begin(q.dj); s_ctx->End(q.a); q.open = true;
}
void PerfFrame(float ms, float presentMs) { if (g_perfOn) { s_ft.push_back(ms); s_presentMs.push_back(presentMs); } }

// ---- threads and memory
struct ThreadT { DWORD tid; ULONGLONG t; char name[80]; };
static std::vector<ThreadT> s_thr0; static ULONGLONG s_wall0, s_cyc0; static LONG64 s_c0[kPfCount], s_k0[kPfCount];
static void Threads(std::vector<ThreadT>& out) {
    out.clear(); typedef HRESULT (WINAPI* GTD)(HANDLE, PWSTR*);
    static GTD gtd = (GTD)GetProcAddress(GetModuleHandleA("kernelbase.dll"), "GetThreadDescription");
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); if (sn == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te = { sizeof te }; DWORD me = GetCurrentProcessId();
    if (Thread32First(sn, &te)) do {
        if (te.th32OwnerProcessID != me) continue;
        HANDLE h = OpenThread(THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
        if (!h) h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID); if (!h) continue;
        FILETIME c, e, k, u; ThreadT t = { te.th32ThreadID, 0, "" };
        if (GetThreadTimes(h, &c, &e, &k, &u)) t.t = ((((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime));
        PWSTR w = nullptr; if (gtd && SUCCEEDED(gtd(h, &w)) && w) { WideCharToMultiByte(CP_UTF8, 0, w, -1, t.name, 40, nullptr, nullptr); LocalFree(w); }
        // where the thread started: the mod, the game or another library (+ offset), and which one presents
        typedef LONG (WINAPI* NQIT)(HANDLE, int, PVOID, ULONG, PULONG); static NQIT q = (NQIT)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread");
        void* start = nullptr; HMODULE mod = nullptr; char mn[MAX_PATH] = "";
        if (q && q(h, 9, &start, sizeof start, nullptr) == 0 && start && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)start, &mod) && mod) {
            GetModuleFileNameA(mod, mn, sizeof mn); const char* b = strrchr(mn, '\\'); b = b ? b + 1 : mn;
            size_t l = strlen(t.name); snprintf(t.name + l, sizeof t.name - l, "%s%s+%llx", l ? " " : "", b, (unsigned long long)((uintptr_t)start - (uintptr_t)mod)); }
        extern DWORD PresentThreadId(); if (te.th32ThreadID == PresentThreadId()) { size_t l = strlen(t.name); snprintf(t.name + l, sizeof t.name - l, " PRESENTS"); }
        CloseHandle(h); out.push_back(t);
    } while (Thread32Next(sn, &te));
    CloseHandle(sn);
}
static void Memory(char* out, size_t n) {
    PROCESS_MEMORY_COUNTERS_EX pm = {}; pm.cb = sizeof pm; K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm);
    DWORD handles = 0; GetProcessHandleCount(GetCurrentProcess(), &handles);
    DWORD gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), usr = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    double vram = -1, budget = -1;
    if (s_dev) { IDXGIDevice* dd = nullptr; IDXGIAdapter* a = nullptr; IDXGIAdapter3* a3 = nullptr;
        if (SUCCEEDED(s_dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dd)) && dd && SUCCEEDED(dd->GetAdapter(&a)) && a &&
            SUCCEEDED(a->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&a3)) && a3) {
            DXGI_QUERY_VIDEO_MEMORY_INFO vi = {}; if (SUCCEEDED(a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vi))) { vram = vi.CurrentUsage / 1048576.0; budget = vi.Budget / 1048576.0; } }
        if (a3) a3->Release(); if (a) a->Release(); if (dd) dd->Release(); }
    snprintf(out, n, "RAM %.0f MB private, %.0f MB working set; VRAM %.0f MB (budget %.0f MB); %lu handles, %lu GDI, %lu USER objects",
             pm.PrivateUsage / 1048576.0, pm.WorkingSetSize / 1048576.0, vram, budget, handles, gdi, usr);
}
void PerfMemoryLine(const char* label) { char m[300]; Memory(m, sizeof m); Log("Perf (%s): %s", label, m); }

static double TscPerMs() {
    static double f = 0; if (f) return f;
    LARGE_INTEGER q0, q1, fr; QueryPerformanceFrequency(&fr); QueryPerformanceCounter(&q0); unsigned long long c0 = __rdtsc();
    Sleep(50); QueryPerformanceCounter(&q1); unsigned long long c1 = __rdtsc();
    f = (double)(c1 - c0) / ((double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)fr.QuadPart); return f;
}
static void Sum(LONG64* calls, LONG64* cyc) {
    memset(calls, 0, sizeof(LONG64) * kPfCount); memset(cyc, 0, sizeof(LONG64) * kPfCount);
    for (LONG i = 0; i < s_slotN && i < 64; i++) if (PerfSlot* s = s_slots[i]) for (int k = 0; k < kPfCount; k++) { calls[k] += s->calls[k]; cyc[k] += s->cyc[k]; }
}
// Where the mod's VirtualQuery calls come from (return addresses in this DLL), for "perf stop".
static SRWLOCK s_vqLock = SRWLOCK_INIT; static struct { void* ret; LONG64 n; } s_vq[64]; static int s_vqN;
void PerfVQ(void* ret) {
    AcquireSRWLockExclusive(&s_vqLock);
    int i = 0; for (; i < s_vqN && s_vq[i].ret != ret; i++) {}
    if (i < s_vqN) s_vq[i].n++; else if (s_vqN < 64) { s_vq[s_vqN].ret = ret; s_vq[s_vqN].n = 1; s_vqN++; }
    ReleaseSRWLockExclusive(&s_vqLock);
}
extern "C" IMAGE_DOS_HEADER __ImageBase;
static void VqCallers(const char* label, size_t frames) {
    AcquireSRWLockExclusive(&s_vqLock); char line[900]; size_t L = 0; bool used[64] = {};
    for (int k = 0; k < 8; k++) { int b = -1; for (int i = 0; i < s_vqN; i++) if (!used[i] && (b < 0 || s_vq[i].n > s_vq[b].n)) b = i; if (b < 0) break; used[b] = true;
        L += snprintf(line + L, sizeof line - L, "%s+0x%llx %.2f", L ? ", " : "", (unsigned long long)((uint8_t*)s_vq[b].ret - (uint8_t*)&__ImageBase), (double)s_vq[b].n / frames); }
    s_vqN = 0; ReleaseSRWLockExclusive(&s_vqLock);
    Log("Perf (%s): VirtualQuery callers per frame (mod offsets): %s", label, L ? line : "(none)");
}
void PerfStart() {
    TscPerMs(); s_ft.clear(); s_gpu.clear(); s_presentMs.clear(); s_ft.reserve(65536); s_gpu.reserve(65536); s_presentMs.reserve(65536);
    Sum(s_c0, s_k0); Threads(s_thr0); s_wall0 = GetTickCount64();
    AcquireSRWLockExclusive(&s_vqLock); s_vqN = 0; ReleaseSRWLockExclusive(&s_vqLock);
    InterlockedExchange(&g_perfOn, 1);
}
static double Pct(std::vector<float>& v, double p) { if (v.empty()) return 0; size_t i = (size_t)(p * (v.size() - 1)); return v[i]; }
static double LowFps(const std::vector<float>& sorted, double share) {     // fps of the slowest share of frames, averaged
    size_t n = sorted.size(), k = (size_t)std::max(1.0, n * share); double s = 0; for (size_t i = n - k; i < n; i++) s += sorted[i]; return s > 0 ? 1000.0 * k / s : 0;
}
void PerfStop(const char* label) {
    InterlockedExchange(&g_perfOn, 0); Sleep(100);
    double wall = (GetTickCount64() - s_wall0) / 1000.0;
    std::vector<float> ft = s_ft, gpu = s_gpu, pr = s_presentMs; size_t n = ft.size();
    if (n < 20) { Log("Perf (%s): too few frames (%zu)", label, n); return; }
    double sum = 0, sq = 0, dsum = 0; for (size_t i = 0; i < n; i++) { sum += ft[i]; sq += (double)ft[i] * ft[i]; if (i) dsum += fabs(ft[i] - ft[i - 1]); }
    double avg = sum / n, sd = sqrt(std::max(0.0, sq / n - avg * avg));
    std::vector<float> s = ft; std::sort(s.begin(), s.end());
    Log("Perf (%s): %zu frames in %.1f s: average %.1f fps (%.2f ms), 1%% low %.1f fps, 0.1%% low %.1f fps; median %.2f ms, 99%% %.2f ms, 99.9%% %.2f ms, worst %.1f ms; spread %.2f ms, pacing (frame to frame) %.2f ms",
        label, n, sum / 1000.0, 1000.0 / avg, avg, LowFps(s, 0.01), LowFps(s, 0.001), Pct(s, 0.5), Pct(s, 0.99), Pct(s, 0.999), s.back(), sd, dsum / (n - 1));
    if (!gpu.empty()) { std::sort(gpu.begin(), gpu.end()); double g = 0; for (float v : gpu) g += v;
        double p = 0; for (float v : pr) p += v;
        Log("Perf (%s): GPU per frame %.2f ms average, median %.2f ms, 99%% %.2f ms (%zu frames timed); Present call %.2f ms average (time waiting there)",
            label, g / gpu.size(), Pct(gpu, 0.5), Pct(gpu, 0.99), gpu.size(), pr.empty() ? 0.0 : p / pr.size()); }
    LONG64 c1[kPfCount], k1[kPfCount]; Sum(c1, k1); double tpm = TscPerMs();
    char line[1200]; int L = 0; double all = 0;
    for (int k = 0; k < kPfCount; k++) { LONG64 c = c1[k] - s_c0[k]; double ms = (k1[k] - s_k0[k]) / tpm; if (!c) continue; if (k != kPfPresentCall) all += ms;
        L += snprintf(line + L, sizeof line - L, "%s%s %.0f calls %.3f ms", L ? "; " : "", kPerfNames[k], (double)c / n, ms / n); }
    Log("Perf (%s): the mod's hooks per frame: %s; in all %.3f ms a frame", label, L ? line : "(none)", all / n);
    std::vector<ThreadT> t1; Threads(t1); struct D { double pct; DWORD tid; const char* name; }; std::vector<D> d; double tot = 0;
    for (auto& a : t1) { ULONGLONG before = 0; for (auto& b : s_thr0) if (b.tid == a.tid) { before = b.t; break; }
        double pct = (double)(a.t - before) / 1e4 / (wall * 1000.0) * 100.0; tot += pct; d.push_back({ pct, a.tid, a.name }); }
    std::sort(d.begin(), d.end(), [](const D& x, const D& y) { return x.pct > y.pct; });
    L = 0; for (size_t i = 0; i < d.size() && i < 12; i++) L += snprintf(line + L, sizeof line - L, "%s%lu%s%s%s %.0f%%", i ? ", " : "", d[i].tid, *d[i].name ? " (" : "", d[i].name, *d[i].name ? ")" : "", d[i].pct);
    SYSTEM_INFO si; GetSystemInfo(&si);
    Log("Perf (%s): threads (%% of one core): %s; all %zu threads %.0f%% (%.1f of %lu cores)", label, line, d.size(), tot, tot / 100.0, si.dwNumberOfProcessors);
    extern volatile LONG g_devPresentSync, g_devPresentFlags;
    Log("Perf (%s): the game presents with sync interval %ld, flags %lx; frame rate cap %d", label, g_devPresentSync, g_devPresentFlags, cfg.fpsCap);
    VqCallers(label, n);
    PerfMemoryLine(label);
}
#endif
