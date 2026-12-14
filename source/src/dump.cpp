// Developer builds only (SOR_DEV): Sunset.exe's code is encrypted on disk, so to study it the running image is written to
// SunsetOverdriveReborn_image.bin, laid out by address (file offset = offset from the start of Sunset.exe in memory).
// It is a raw memory image for reading in a disassembler, not a program: it cannot be run. Release builds do not have this.
#include "common.h"
#ifdef SOR_DEV
static volatile LONG s_busy = 0;
static void DumpNow(const char* why) {
    if (InterlockedExchange(&s_busy, 1)) return;
    auto* b = (uint8_t*)g_exe; auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew); size_t size = nt->OptionalHeader.SizeOfImage;
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\SunsetOverdriveReborn_image.bin", ModDir());
    FILE* f = fopen(p, "wb"); if (!f) { InterlockedExchange(&s_busy, 0); return; }
    static uint8_t zero[65536]; size_t done = 0, unreadable = 0;
    while (done < size) {
        MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery(b + done, &mi, sizeof mi)) break;
        size_t n = (uintptr_t)mi.BaseAddress + mi.RegionSize - (uintptr_t)(b + done); if (done + n > size) n = size - done;
        bool ok = mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && mi.Protect != 0;
        if (ok) fwrite(b + done, 1, n, f); else { unreadable += n; for (size_t k = 0; k < n; k += sizeof zero) fwrite(zero, 1, n - k < sizeof zero ? n - k : sizeof zero, f); }
        done += n;
    }
    fclose(f);
    snprintf(p, sizeof p, "%s\\SunsetOverdriveReborn_image.txt", ModDir());
    if (FILE* t = fopen(p, "w")) { fprintf(t, "base %p\nsize %zx\nunreadable %zx\nwhen %s\n", (void*)b, size, unreadable, why); fclose(t); }
    Log("Developer: memory image written (%zu MB, %s)", size >> 20, why);
    InterlockedExchange(&s_busy, 0);
}
void DevDumpNow() { CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { DumpNow("on request (Ctrl+Shift+F11)"); return 0; }, nullptr, 0, nullptr)); }
void StartDevDump() {
    CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD {
        for (int i = 0; i < 1200 && !D3DReady(); i++) Sleep(100);
        Sleep(20000); DumpNow("20 seconds after the first frame"); return 0; }, nullptr, 0, nullptr));
}
#else
void StartDevDump() {}
void DevDumpNow() {}
#endif
