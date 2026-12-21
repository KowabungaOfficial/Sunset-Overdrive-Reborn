// Loading from disk.
//
// The game reads its data (assets_archive) in two ways: a streaming thread with a ring of 8 overlapped reads
// (ReadFile at 0x1956827, GetOverlappedResult at 0x195689b, waiting for the oldest read) and an unbuffered async
// reader (CreateFileW at 0x119c782 with FILE_FLAG_NO_BUFFERING | OVERLAPPED | SEQUENTIAL_SCAN, ReadFileEx at
// 0x119c520). Other files (configs, saves) go through plain buffered ReadFile.
//
// Measured on an NVMe SSD (developer build: the trace below): Continue takes about 1.7 to 2.3 s from the button to the
// world, reading about 630 MB from the data files (assets_archive\g00s000 to g05s000, about 28 GB) in reads of up to
// 680 KB, 8 at a time, and the streaming thread spends almost no time waiting for them (0.01 s in a load): loading is
// bound by the work the game does on what it read (one chunk after another), not by the drive. Crossing the city at
// 45 m/s for 2 km gave 99.9% of frames under 18.6 ms and none over 23 ms. A fast drive is used in full already; the
// game keeps 8 reads in flight, which also lets a hard drive order them. The mod logs which kind of drive the game is
// on (Windows' seek penalty and bus type), so a report of slow loading can be read against it.
//
// Developer build: the trace counts every read the game makes and times each stage of a world load (the world load
// system's state at 0x3adef80 + 0x1833c), so a load can be split into time spent reading and time spent on the rest.
#include "common.h"
#include <winioctl.h>

static uint8_t* B() { return (uint8_t*)g_exe; }
static volatile LONG64 s_reads, s_bytes, s_waitUs, s_syncUs, s_asyncReads, s_maxRead;
static LARGE_INTEGER s_freq;
static uint64_t Us() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (uint64_t)(t.QuadPart * 1000000 / s_freq.QuadPart); }

typedef BOOL (WINAPI *ReadFile_t)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI *ReadFileEx_t)(HANDLE, LPVOID, DWORD, LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE);
typedef BOOL (WINAPI *GetOverlappedResult_t)(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
static ReadFile_t o_ReadFile; static ReadFileEx_t o_ReadFileEx; static GetOverlappedResult_t o_GetOverlappedResult;
#ifdef SOR_DEV
static volatile LONG s_trace = 1;   // on from the start in the developer build (the archive is opened early)
#else
static volatile LONG s_trace = 0;
#endif

static void Count(DWORD n) {
    InterlockedIncrement64(&s_reads); InterlockedAdd64(&s_bytes, n);
    LONG64 m = s_maxRead; while ((LONG64)n > m && InterlockedCompareExchange64(&s_maxRead, n, m) != m) m = s_maxRead;
}
// Dev: the archive's handles (opened by the game with "assets_archive" in the path) and who reads them how.
static HANDLE s_arch[64]; static volatile LONG s_nArch;
static struct { void* at; bool ov; LONG n; } s_readers[16]; static SRWLOCK s_rdLock = SRWLOCK_INIT;
void IoOpened(LPCWSTR name, DWORD flags, HANDLE h, void* ret) {
    if (!s_trace || h == INVALID_HANDLE_VALUE || !name || !wcsstr(name, L"assets_archive")) return;
    LONG k = InterlockedIncrement(&s_nArch) - 1; if (k < 64) s_arch[k] = h;
    if (k < 12) Log("dev: archive opened: %ls, flags %08lx (from +0x%llx)", wcsrchr(name, L'\\') ? wcsrchr(name, L'\\') + 1 : name, flags, (unsigned long long)((uint8_t*)ret - B()));
}
static bool IsArch(HANDLE h) { LONG n = s_nArch; for (LONG i = 0; i < n && i < 64; i++) if (s_arch[i] == h) return true; return false; }
static void NoteReader(void* at, bool ov) {
    AcquireSRWLockExclusive(&s_rdLock);
    int i = 0; for (; i < 16 && s_readers[i].at; i++) if (s_readers[i].at == at && s_readers[i].ov == ov) break;
    if (i < 16) { if (!s_readers[i].at) { s_readers[i].at = at; s_readers[i].ov = ov; Log("dev: archive read from +0x%llx %s", (unsigned long long)((uint8_t*)at - B()), ov ? "with an OVERLAPPED" : "without an OVERLAPPED"); } s_readers[i].n++; }
    ReleaseSRWLockExclusive(&s_rdLock);
}
// The SSD stutter fix (stutter.cpp) paces the data files' reads where the game makes them: the streaming thread's
// overlapped ReadFile (call at 0x1956827; paced here when it finishes at once, else when its result is collected by
// GetOverlappedResult at 0x195689b) and the async reader's ReadFileEx (call at 0x119c520: its completion routine).
bool StutterOn(); void StutterPace(DWORD); LPOVERLAPPED_COMPLETION_ROUTINE StutterWrapCompletion(LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE); void StutterUnwrap(LPOVERLAPPED);
static const uint32_t kStreamReadRet = 0x195682d, kStreamWaitRet = 0x19568a1, kAsyncReadRet = 0x119c526;
static BOOL WINAPI Hook_ReadFile(HANDLE h, LPVOID b, DWORD n, LPDWORD got, LPOVERLAPPED ov) {
    void* ret = __builtin_return_address(0); bool pace = StutterOn() && (uint8_t*)ret == B() + kStreamReadRet;
    if (!pace && (!s_trace || !FromGame(ret))) return o_ReadFile(h, b, n, got, ov);
    if (s_trace) { Count(n); if (ov) InterlockedIncrement64(&s_asyncReads); if (IsArch(h)) NoteReader(ret, ov != nullptr); }
    uint64_t t = Us(); BOOL r = o_ReadFile(h, b, n, got, ov); DWORD e = GetLastError();
    if (s_trace && (r || e != ERROR_IO_PENDING)) InterlockedAdd64(&s_syncUs, (LONG64)(Us() - t));     // done before returning: the time was spent here
    if (pace && r) StutterPace(got ? *got : ov ? (DWORD)ov->InternalHigh : 0);
    SetLastError(e); return r;
}
// Dev: "slowio <ms>" makes every read of the game's archive take that much longer, to load like a hard drive does.
static volatile LONG s_slowMs = 0;
void IoSlow(int ms) { InterlockedExchange(&s_slowMs, ms < 0 ? 0 : ms); Log("dev: archive reads now take %d ms longer (a hard drive is about 10 to 15)", ms); }
// (Every overlapped read the game makes counts: the data files are opened in a way the archive list does not see, and
// the game's other files are read without an OVERLAPPED.)
static BOOL WINAPI Hook_ReadFileEx(HANDLE h, LPVOID b, DWORD n, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE cr) {
    void* ret = __builtin_return_address(0);
    if (s_slowMs && FromGame(ret)) Sleep(s_slowMs);
    if (s_trace && FromGame(ret)) { Count(n); InterlockedIncrement64(&s_asyncReads); }
    if (StutterOn() && (uint8_t*)ret == B() + kAsyncReadRet) {
        LPOVERLAPPED_COMPLETION_ROUTINE w = StutterWrapCompletion(ov, cr); BOOL ok = o_ReadFileEx(h, b, n, ov, w);
        if (!ok && w != cr) { DWORD e = GetLastError(); StutterUnwrap(ov); SetLastError(e); }
        return ok;
    }
    return o_ReadFileEx(h, b, n, ov, cr);
}
static BOOL WINAPI Hook_GetOverlappedResult(HANDLE h, LPOVERLAPPED ov, LPDWORD got, BOOL wait) {
    if (StutterOn() && (uint8_t*)__builtin_return_address(0) == B() + kStreamWaitRet) {
        BOOL r = o_GetOverlappedResult(h, ov, got, wait); DWORD e = GetLastError();
        if (r && got) StutterPace(*got);
        SetLastError(e); return r;
    }
    if (s_slowMs && wait && FromGame(__builtin_return_address(0))) Sleep(s_slowMs);
    if (!s_trace || !wait || !FromGame(__builtin_return_address(0))) return o_GetOverlappedResult(h, ov, got, wait);
    uint64_t t = Us(); BOOL r = o_GetOverlappedResult(h, ov, got, wait); InterlockedAdd64(&s_waitUs, (LONG64)(Us() - t)); return r;
}

static DWORD WINAPI TraceThread(void*) {
    int last = -1; uint64_t since = Us(); LONG64 r0 = 0, b0 = 0, w0 = 0, s0 = 0;
    for (;;) {
        Sleep(20);
        if (!s_trace) { last = -1; continue; }
        uint8_t* w = B() + 0x3adef80; int st = *(volatile int*)(w + 0x1833c);
        if (st == last) continue;
        uint64_t now = Us(); LONG64 r = s_reads, b = s_bytes, wt = s_waitUs, sy = s_syncUs;
        if (last >= 0)
            Log("dev: load state %d took %.2f s: %lld reads, %.1f MB (largest %lld KB), waiting for reads %.2f s, synchronous reads %.2f s",
                last, (now - since) / 1e6, r - r0, (b - b0) / 1048576.0, (long long)(s_maxRead / 1024), (wt - w0) / 1e6, (sy - s0) / 1e6);
        last = st; since = now; r0 = r; b0 = b; w0 = wt; s0 = sy; InterlockedExchange64(&s_maxRead, 0);
    }
}
void IoTrace(bool on) {
    InterlockedExchange(&s_trace, on ? 1 : 0);
    Log("dev: I/O trace %s", on ? "on (each world load state is timed)" : "off");
}
// ------------------------------------------------------------ the drive the game is on
static int s_drive = 0;      // 0 unknown, 1 hard drive, 2 SSD, 3 NVMe SSD
static void FindDrive() {
    char vol[MAX_PATH]; if (!GetVolumePathNameA(GameDir(), vol, sizeof vol) || strlen(vol) < 2 || vol[1] != ':') { Log("Storage: the game's drive is not a lettered drive"); return; }
    char dev[16]; snprintf(dev, sizeof dev, "\\\\.\\%c:", vol[0]);
    HANDLE h = CreateFileA(dev, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { Log("Storage: drive %c: could not be asked what it is (%lu)", vol[0], GetLastError()); return; }
    STORAGE_PROPERTY_QUERY q = {}; DWORD got = 0;
    q.PropertyId = StorageDeviceSeekPenaltyProperty; q.QueryType = PropertyStandardQuery;
    DEVICE_SEEK_PENALTY_DESCRIPTOR sp = {};
    bool seek = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, &sp, sizeof sp, &got, nullptr) && got >= sizeof sp ? sp.IncursSeekPenalty != 0 : false;
    bool known = got >= sizeof sp;
    q.PropertyId = StorageAdapterProperty; STORAGE_ADAPTER_DESCRIPTOR ad = {}; got = 0;
    bool nvme = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, &ad, sizeof ad, &got, nullptr) && got > 24 && ad.BusType == BusTypeNvme;
    CloseHandle(h);
    s_drive = !known ? (nvme ? 3 : 0) : seek ? 1 : nvme ? 3 : 2;
    static const char* const kName[] = { "of an unknown kind", "a hard drive", "an SSD", "an NVMe SSD" };
    Log("Storage: the game is on drive %c:, %s", vol[0], kName[s_drive]);
}
// ------------------------------------------------------------ dev: the game's big memory blocks
typedef LPVOID (WINAPI *VirtualAlloc_t)(LPVOID, SIZE_T, DWORD, DWORD); static VirtualAlloc_t o_VirtualAlloc;
static volatile LONG64 s_bigCommit;
static LPVOID WINAPI Hook_VirtualAlloc(LPVOID a, SIZE_T n, DWORD type, DWORD prot) {
    LPVOID r = o_VirtualAlloc(a, n, type, prot);
    if (r && n >= (16u << 20) && (type & MEM_COMMIT)) {
        LONG64 t = InterlockedAdd64(&s_bigCommit, (LONG64)n);
        void* ret = __builtin_return_address(0); char where[96]; DescribeAddress(ret, where, sizeof where);
        Log("dev: VirtualAlloc %llu MB %s%s (prot %lx) from %s; big commits so far %lld MB", (unsigned long long)(n >> 20), type & MEM_RESERVE ? "reserve+commit" : "commit", a ? " at a place" : "", prot, where, (long long)(t >> 20));
    }
    return r;
}
void InstallIo() {
    QueryPerformanceFrequency(&s_freq);
#ifdef SOR_DEV
    HookExport(GetModuleHandleA("kernelbase.dll") ? "kernelbase.dll" : "kernel32.dll", "VirtualAlloc", (void*)Hook_VirtualAlloc, (void**)&o_VirtualAlloc);
#endif
    FindDrive();
    bool dev = false;
#ifdef SOR_DEV
    dev = true;
#endif
    if (dev || StutterOn()) {      // the read hooks: the developer build's trace, and the SSD stutter fix
        const char* kb = GetModuleHandleA("kernelbase.dll") ? "kernelbase.dll" : "kernel32.dll";
        HookExport(kb, "ReadFile", (void*)Hook_ReadFile, (void**)&o_ReadFile);
        HookExport(kb, "ReadFileEx", (void*)Hook_ReadFileEx, (void**)&o_ReadFileEx);
        HookExport(kb, "GetOverlappedResult", (void*)Hook_GetOverlappedResult, (void**)&o_GetOverlappedResult);
    }
#ifdef SOR_DEV
    CloseHandle(CreateThread(nullptr, 0, TraceThread, nullptr, 0, nullptr));
#endif
}
