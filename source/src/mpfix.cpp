// Multiplayer crash fix for saves far into the story.
//
// When a friend joins, the host sends the mission state (completed and active missions) in network messages whose
// fields are arrays cut into 0x20-byte pieces named "0_<name>", "1_<name>", ... Each message type declares how many
// pieces it has. With a save far into the story there are more missions than that:
//   - the host's writer (0x124ca30) looks each piece up in the message type (0x1e481b0) and, for a piece the type does
//     not have (lookup -1), writes it 0x20 bytes in front of the message's fields, over the message header: the host
//     crashes (seen: reading address 0xAB at 0x124cb4b).
//   - the guest's reader (0x124c4a0) fills the caller's array with every piece the message has, past the 64 entries the
//     mission state code (0x123d570) gives it room for, over its stack: the guest crashes on return.
// Both are tested with a 100% save; a save early in the story never had enough missions to show it.
// The fix: the writer skips a piece the message type does not have (a small detour at 0x124cafb), and the reader fills a
// big scratch array first and hands the caller only as many entries as it asked for.
#include "common.h"
#include "MinHook.h"

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}
static const uint32_t kWriterSite = 0x124cafb, kWriterNext = 0x124cb67, kWriterOn = 0x124cb08, kWriterNew = 0x124cb27;
static const uint32_t kReader = 0x124c4a0;

// Memory for the detour within 2 GB of the game's code (a 5-byte jump reaches it).
static uint8_t* AllocNear(uint8_t* target, size_t n) {
    SYSTEM_INFO si; GetSystemInfo(&si); uintptr_t g = si.dwAllocationGranularity;
    for (uintptr_t a = ((uintptr_t)target & ~(g - 1)) - g; a > (uintptr_t)target - 0x7ff00000ull; a -= g) {
        MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery((void*)a, &mi, sizeof mi)) continue;
        if (mi.State != MEM_FREE) continue;
        if (void* p = VirtualAlloc((void*)a, n, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE)) return (uint8_t*)p;
    }
    return nullptr;
}
static void AbsJump(uint8_t*& p, uint8_t* to) { *p++ = 0xFF; *p++ = 0x25; *(uint32_t*)p = 0; p += 4; *(uint64_t*)p = (uint64_t)to; p += 8; }

static bool PatchWriter() {
    uint8_t* site = Base() + kWriterSite;
    if (!Matches(kWriterSite, "4863f080bc1e1004000000741f")) return false;
    uint8_t* stub = AllocNear(Base(), 128); if (!stub) return false;
    uint8_t* p = stub;
    // cmp eax, -1 ; je skip
    *p++ = 0x83; *p++ = 0xF8; *p++ = 0xFF; *p++ = 0x74; uint8_t* jeSkip = p++;
    // the original: movsxd rsi, eax ; cmp byte ptr [rsi+rbx+0x410], 0 ; je new-field ; (else) on
    memcpy(p, "\x48\x63\xf0\x80\xbc\x1e\x10\x04\x00\x00\x00", 11); p += 11;
    *p++ = 0x75; *p++ = 14;                     // jne -> the "on" jump below (skips the 14-byte "new" jump)
    AbsJump(p, Base() + kWriterNew);
    AbsJump(p, Base() + kWriterOn);
    *jeSkip = (uint8_t)(p - (jeSkip + 1));
    AbsJump(p, Base() + kWriterNext);           // skip: a piece the message type does not have is dropped
    DWORD old; if (!VirtualProtect(site, 13, PAGE_EXECUTE_READWRITE, &old)) return false;
    site[0] = 0xE9; *(int32_t*)(site + 1) = (int32_t)(stub - (site + 5)); memset(site + 5, 0x90, 8);
    VirtualProtect(site, 13, old, &old); FlushInstructionCache(GetCurrentProcess(), site, 13);
    return true;
}

typedef int (*Reader_t)(void* msg, uint32_t hash, void* out, int elemSize, int maxCount);
static Reader_t o_Reader;
static int Hook_Reader(void* msg, uint32_t hash, void* out, int elemSize, int maxCount) {
    alignas(16) uint8_t scratch[0x2000];
    if (elemSize <= 0 || elemSize > 0x100 || maxCount <= 0) return o_Reader(msg, hash, out, elemSize, maxCount);
    int n = o_Reader(msg, hash, scratch, elemSize, maxCount);
    if (n > maxCount) { static int told = 0; if (told++ < 5) Log("Multiplayer: a mission list had %d entries, more than the %d the game keeps (extra ones dropped)", n, maxCount); n = maxCount; }
    if (n > 0 && out) memcpy(out, scratch, (size_t)n * elemSize);
    return n;
}

void InstallMultiplayerFixes() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    bool w = PatchWriter();
    bool r = Matches(kReader, "488bc444894820535556415441554156") &&
             MH_CreateHook(Base() + kReader, (void*)Hook_Reader, (void**)&o_Reader) == MH_OK && MH_EnableHook(Base() + kReader) == MH_OK;
    Log("Multiplayer crash fix (long mission lists): %s", w && r ? "active" : w || r ? "partly active" : "not active (code not as expected)");
}
