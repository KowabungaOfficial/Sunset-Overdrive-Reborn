// Libraries that leave while one of their threads stays (issue #30: a Chaos Squad match closed with no message).
// Something inside the game (Windows' own media, sound or driver parts, an overlay) can unload a library while a thread
// that library started is still waiting on something. Windows then takes the library's code away, and when the thread's
// wait ends it returns into memory that is gone: the game closes on the spot, too fast for Windows' error report, and the
// log's last line is a "First-chance" exception at "?+0x7ff..." on a thread whose stack holds only KERNELBASE, KERNEL32
// and ntdll. Two guards:
//   1. Before a library is unloaded (ntdll's LdrUnloadDll, where every FreeLibrary ends), the mod looks for another
//      thread that started in its code, or has a return address into its code near the top of its stack. If there is
//      one, the library stays loaded for good (pinned, as Windows itself does for libraries that must not go): the
//      thread waits on or ends harmlessly, the program that let the library go never notices, and the log names it.
//   2. If a thread still runs into a library that was unloaded anyway, only that thread is stopped (it belonged to the
//      library that is gone), not the game. The log names the library: the mod keeps a list of the libraries unloaded,
//      and Windows keeps one too.
#include "common.h"

typedef LONG (NTAPI *LdrUnloadDll_t)(void*);
typedef LONG (NTAPI *NtQIT_t)(HANDLE, int, void*, ULONG, ULONG*);
typedef LONG (NTAPI *NtGNT_t)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, HANDLE*);
typedef void (NTAPI *UnloadTrace_t)(ULONG**, ULONG**, void**);
typedef LONG (NTAPI *FindEntry_t)(void*, void**);
static LdrUnloadDll_t o_Unload; static NtQIT_t p_QIT; static NtGNT_t p_GNT; static UnloadTrace_t p_Trace; static FindEntry_t p_Find;
static CRITICAL_SECTION s_cs; static bool s_ready = false;

struct Range { uintptr_t lo, hi; };
struct Gone { uintptr_t lo, hi; char name[64]; };
static Gone s_gone[32]; static int s_goneN = 0;                 // the libraries unloaded since start-up (the last 32)
static uintptr_t s_pinned[64]; static int s_pinnedN = 0;        // the libraries kept loaded
static struct { char name[64]; int n; } s_said[32]; static int s_saidN = 0;
static volatile LONG s_calls = 0, s_scans = 0; static volatile LONG64 s_scanUs = 0;

static bool IsPinned(uintptr_t b) { for (int i = 0; i < s_pinnedN; i++) if (s_pinned[i] == b) return true; return false; }
static bool In(uintptr_t v, const Range* r, int n) { for (int i = 0; i < n; i++) if (v >= r[i].lo && v < r[i].hi) return true; return false; }
// The library's code: its sections that can run (headers are readable while it is loaded).
static int CodeRanges(uintptr_t base, Range* out, int max, uintptr_t* end) {
    auto* dos = (IMAGE_DOS_HEADER*)base; if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 4096) return 0;
    auto* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew); if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    *end = base + nt->OptionalHeader.SizeOfImage;
    auto* s = IMAGE_FIRST_SECTION(nt); int n = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections && n < max; i++) if (s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) {
        out[n].lo = base + s[i].VirtualAddress; out[n].hi = out[n].lo + (s[i].Misc.VirtualSize ? s[i].Misc.VirtualSize : s[i].SizeOfRawData); n++; }
    return n;
}
// Another thread of the game that started in these ranges, or has a return address into them in the top 64 KB of its
// stack (where a thread's own function and what it called sit). Stacks are read with ReadProcessMemory, so a thread
// ending meanwhile only makes the read fail.
static DWORD ThreadUsing(const Range* r, int n, bool* byStart) {
    if (!p_QIT || !p_GNT) return 0;
    struct { LONG exitStatus; void* teb; HANDLE pid, tid; ULONG_PTR affinity; LONG prio, basePrio; } bi;
    DWORD me = GetCurrentThreadId(), found = 0; HANDLE t = nullptr, nx = nullptr; uintptr_t page[512]; SIZE_T got;
    while (!found && p_GNT(GetCurrentProcess(), t, THREAD_QUERY_INFORMATION, 0, 0, &nx) == 0) {
        if (t) CloseHandle(t); t = nx;
        DWORD tid = GetThreadId(t); if (tid == me) continue;
        if (p_QIT(t, 0 /* basic information */, &bi, sizeof bi, nullptr) != 0 || bi.exitStatus != 0x103 /* still running */) continue;
        void* start = nullptr;
        if (p_QIT(t, 9 /* Win32 start address */, &start, sizeof start, nullptr) == 0 && In((uintptr_t)start, r, n)) { found = tid; *byStart = true; break; }
        uintptr_t tib[3];   // NT_TIB: exception list, stack base (top), stack limit
        if (!bi.teb || !ReadProcessMemory(GetCurrentProcess(), bi.teb, tib, sizeof tib, &got) || got != sizeof tib) continue;
        uintptr_t top = tib[1] & ~(uintptr_t)4095, low = tib[2]; if (!top || top <= low) continue;
        uintptr_t stop = top - low > 65536 ? top - 65536 : low;
        for (uintptr_t p = top; p >= stop + 4096 && !found; p -= 4096) {
            if (!ReadProcessMemory(GetCurrentProcess(), (void*)(p - 4096), page, 4096, &got) || got != 4096) break;
            for (int i = 0; i < 512; i++) if (In(page[i], r, n)) { found = tid; *byStart = false; break; }
        }
    }
    if (t) CloseHandle(t);
    return found;
}
// How many references the library still has (the loader's own count, LDR_DDAG_NODE.LoadCount, Windows 8 and later):
// a FreeLibrary only unloads it when this is 1, so only then are the threads looked at (static and pinned libraries
// read 0xffffffff and never go). 0 when the loader's record does not look as expected: then every unload is checked.
static ULONG LoadCount(uintptr_t base, uintptr_t end) {
    uint8_t* e = nullptr; if (!p_Find || p_Find((void*)base, (void**)&e) != 0 || !e) return 0;
    if (*(uintptr_t*)(e + 0x30) != base || (end && *(ULONG*)(e + 0x40) != end - base)) return 0;      // DllBase, SizeOfImage
    uint8_t* node = *(uint8_t**)(e + 0x98); if (!node) return 0;                                       // DdagNode
    bool held = false; uint8_t* p = *(uint8_t**)node;                                                  // its module list holds this one
    for (int i = 0; i < 16 && p && p != node; i++, p = *(uint8_t**)p) if (p == e + 0xa0) { held = true; break; }
    return held ? *(ULONG*)(node + 0x18) : 0;
}
static void NameOf(uintptr_t base, char* out, size_t n) {
    char p[MAX_PATH] = ""; GetModuleFileNameA((HMODULE)base, p, sizeof p); const char* b = strrchr(p, '\\');
    snprintf(out, n, "%s", *p ? (b ? b + 1 : p) : "a library");
}
static bool SayAgain(const char* name) {   // each library's unloads are noted twice at most
    for (int i = 0; i < s_saidN; i++) if (!_stricmp(s_said[i].name, name)) return ++s_said[i].n <= 2;
    if (s_saidN < 32) { snprintf(s_said[s_saidN].name, sizeof s_said[0].name, "%s", name); s_said[s_saidN++].n = 1; }
    return true;
}

#ifdef SOR_DEV
static struct { uintptr_t base; char name[48]; int n; ULONG refs; } s_dc[48]; static int s_dcN = 0;   // dev: who lets go of what
static void DevCount(uintptr_t base) {
    ULONG refs = LoadCount(base, 0); EnterCriticalSection(&s_cs);
    int i = 0; for (; i < s_dcN; i++) if (s_dc[i].base == base) break;
    if (i == s_dcN && s_dcN < 48) { s_dc[i].base = base; NameOf(base, s_dc[i].name, sizeof s_dc[i].name); s_dc[i].n = 0; s_dcN++; }
    if (i < s_dcN) { s_dc[i].n++; s_dc[i].refs = refs; }
    LeaveCriticalSection(&s_cs);
}
#endif
static LONG NTAPI Hook_Unload(void* h) {
    uintptr_t base = (uintptr_t)h; MEMORY_BASIC_INFORMATION mi;
    InterlockedIncrement(&s_calls);
#ifdef SOR_DEV
    if (s_ready) DevCount(base);
#endif
    if (!s_ready || !base || (base & 0xffff) || (HMODULE)base == g_self || (HMODULE)base == g_exe ||
        !VirtualQuery((void*)base, &mi, sizeof mi) || mi.Type != MEM_IMAGE || mi.AllocationBase != (void*)base) return o_Unload(h);
    EnterCriticalSection(&s_cs);
    bool pinned = IsPinned(base);
    LeaveCriticalSection(&s_cs);
    if (pinned) return o_Unload(h);
    Range r[16]; uintptr_t end = 0; int n = CodeRanges(base, r, 16, &end);
    ULONG refs = LoadCount(base, end); if (refs > 1) return o_Unload(h);          // still wanted elsewhere: it stays anyway
    char name[64]; NameOf(base, name, sizeof name);
    if (n) {
        LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
        bool byStart = false; DWORD tid = ThreadUsing(r, n, &byStart);
        QueryPerformanceCounter(&b); InterlockedIncrement(&s_scans); InterlockedAdd64(&s_scanUs, (b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart);
        HMODULE m;
        if (tid && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)base, &m)) {
            EnterCriticalSection(&s_cs); if (s_pinnedN < 64) s_pinned[s_pinnedN++] = base; LeaveCriticalSection(&s_cs);
            Log("Libraries: %s kept loaded: thread %lu %s, and unloading it now would close the game", name, tid,
                byStart ? "started in it and is still running" : "is still using it");
        }
    }
    LONG st = o_Unload(h);
    HMODULE still;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)base, &still)) {
        EnterCriticalSection(&s_cs);
        Gone& g = s_gone[s_goneN++ % 32]; g.lo = base; g.hi = end ? end : base + mi.RegionSize; snprintf(g.name, sizeof g.name, "%s", name);
        bool say = SayAgain(name);
        LeaveCriticalSection(&s_cs);
        if (say) Log("Libraries: %s unloaded", name);
    }
    return st;
}

// Which unloaded library held this address: the mod's own list, then Windows' (its last 64 unloads).
static bool PlausibleTrace(const uint8_t* t, ULONG es, ULONG cnt) {
    if (!t || es < 0x5c || es > 0x200 || cnt == 0 || cnt > 1024) return false;
    MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery(t, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    if ((uintptr_t)t + (size_t)es * cnt > (uintptr_t)mi.BaseAddress + mi.RegionSize) return false;
    for (ULONG i = 0; i < cnt; i++) { uintptr_t b = *(const uintptr_t*)(t + i * es); if (b & 0xffff) return false; }
    return true;
}
static bool UnloadedAt(uintptr_t a, char* name, size_t n, uintptr_t* lo, uintptr_t* hi) {
    for (int i = 0; i < 32 && i < s_goneN; i++) { const Gone& g = s_gone[i]; if (a >= g.lo && a < g.hi) { snprintf(name, n, "%s", g.name); *lo = g.lo; *hi = g.hi; return true; } }
    if (!p_Trace) return false;
    ULONG *esP = nullptr, *cntP = nullptr; void* tr = nullptr; p_Trace(&esP, &cntP, &tr);
    if (!esP || !cntP || !tr) return false;
    const uint8_t* t = (const uint8_t*)tr; ULONG es = *esP, cnt = *cntP;
    if (!PlausibleTrace(t, es, cnt)) { t = *(const uint8_t* const*)tr; if (!PlausibleTrace(t, es, cnt)) return false; }   // a pointer to the list
    ULONG best = 0; const uint8_t* hit = nullptr;
    for (ULONG i = 0; i < cnt; i++) { const uint8_t* e = t + i * es; uintptr_t b = *(const uintptr_t*)e; SIZE_T sz = *(const SIZE_T*)(e + 8); ULONG seq = *(const ULONG*)(e + 16);
        if (b && a >= b && a < b + sz && (!hit || seq > best)) { hit = e; best = seq; } }
    if (!hit) return false;
    const wchar_t* w = (const wchar_t*)(hit + 0x1c); char s[40]; int k = 0; for (; k < 32 && k < (int)sizeof s - 1 && w[k]; k++) s[k] = w[k] < 128 ? (char)w[k] : '?'; s[k] = 0;
    snprintf(name, n, "%s", *s ? s : "a library"); *lo = *(const uintptr_t*)hit; *hi = *lo + *(const SIZE_T*)(hit + 8); return true;
}
// For the crash report: "(in X, which was unloaded)" for an address in no loaded library.
bool DescribeUnloaded(void* a, char* out, size_t n) {
    char nm[64]; uintptr_t lo, hi; if (!UnloadedAt((uintptr_t)a, nm, sizeof nm, &lo, &hi)) return false;
    snprintf(out, n, "%s+0x%llx, which was unloaded", nm, (unsigned long long)((uintptr_t)a - lo)); return true;
}
// From the first-chance handler: a thread runs into the code of a library that was unloaded. When the thread itself
// started in that library (or in code no longer loaded), only it ends; a thread of the game or of a library still
// loaded is left alone (stopping it could freeze the game), and the crash goes on as before.
bool UnloadedCodeRescue(EXCEPTION_POINTERS* e) {
    auto* x = e->ExceptionRecord;
    if (x->ExceptionCode != 0xC0000005 || x->NumberParameters < 2 || (x->ExceptionInformation[0] != 8 && x->ExceptionInformation[0] != 0)) return false;
    uintptr_t a = (uintptr_t)x->ExceptionAddress; if (x->ExceptionInformation[1] != a || !p_QIT) return false;
    HMODULE m; if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)a, &m)) return false;
    char nm[64]; uintptr_t lo, hi; if (!UnloadedAt(a, nm, sizeof nm, &lo, &hi)) return false;
    void* start = nullptr; if (p_QIT(GetCurrentThread(), 9, &start, sizeof start, nullptr) != 0) return false;
    bool fromGone = (uintptr_t)start >= lo && (uintptr_t)start < hi;
    if (!fromGone && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)start, &m)) return false;
    Log("Libraries: thread %lu of %s ran on after %s was unloaded (at +0x%llx): that thread was stopped, the game goes on",
        GetCurrentThreadId(), nm, nm, (unsigned long long)(a - lo));
    ExitThread(0);
}

void InstallUnloadGuard() {
    InitializeCriticalSection(&s_cs);
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    p_QIT = (NtQIT_t)GetProcAddress(nt, "NtQueryInformationThread"); p_GNT = (NtGNT_t)GetProcAddress(nt, "NtGetNextThread");
    p_Trace = (UnloadTrace_t)GetProcAddress(nt, "RtlGetUnloadEventTraceEx"); p_Find = (FindEntry_t)GetProcAddress(nt, "LdrFindEntryForAddress");
    if (!p_QIT || !p_GNT) { Log("Libraries: Windows' thread functions are missing: the unload guard is off"); return; }
    if (HookExport("ntdll.dll", "LdrUnloadDll", (void*)Hook_Unload, (void**)&o_Unload)) { s_ready = true; Log("Libraries: a library still in use by a thread is kept loaded"); }
}
void UnloadGuardStats() {
    Log("dev: unload guard: %ld unloads asked, %ld checked (%lld us in all), %d kept loaded, %d unloaded; reference count %s",
        (long)s_calls, (long)s_scans, (long long)s_scanUs, s_pinnedN, s_goneN, LoadCount((uintptr_t)g_self, 0) ? "readable" : "not readable");
#ifdef SOR_DEV
    for (int i = 0; i < s_dcN; i++) Log("dev:   %s let go %d times (references then %lu)", s_dc[i].name, s_dc[i].n, (unsigned long)s_dc[i].refs);
#endif
}
#ifdef SOR_DEV
// dev "unloadtest 1": a test library (dev_unloadtest.dll) starts a thread that waits, the library is let go, then the
// thread is woken: the guard keeps the library. "unloadtest 2": the same, but the library is unloaded past the guard,
// as if something else had done it: the thread must stop, not the game.
void DevUnloadTest(int mode) {
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_unloadtest%s.dll", GameDir(), mode == 2 ? "2" : "");
    HMODULE m = LoadLibraryA(p); if (!m) { Log("dev: unload test: %s did not load (%lu)", p, GetLastError()); return; }
    auto start = (HANDLE (*)())GetProcAddress(m, "StartWorker"); if (!start) { Log("dev: unload test: no StartWorker"); return; }
    HANDLE ev = start(); Sleep(300);
    Log("dev: unload test %d: the library at %p lets go of it now", mode, (void*)m);
    if (mode == 2) o_Unload(m); else FreeLibrary(m);
    HMODULE s; Log("dev: unload test %d: the library is %s", mode, GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)m, &s) ? "still loaded" : "gone");
    Sleep(300); SetEvent(ev); Sleep(1500);
    Log("dev: unload test %d: the game is still here", mode);
    UnloadGuardStats();
}
#endif
