// Save safety.
//
// 1. A backup of the game's saves (%LOCALAPPDATA%\Sunset\Saves) when the game starts and the saves changed since the
//    last backup, in SunsetOverdriveReborn\SaveBackups\<date and time>\, the last 10 kept. A save that is only in a
//    backup about to go is kept in OldSaves first.
// 0. The game never deletes a save. Each time it saves, it writes a new file (a new date in its name) and deletes the
//    one before; the Load Game menu deletes too. Every save the game deletes, or writes over, is moved (or copied) to
//    SunsetOverdriveReborn\OldSaves\ instead, the last 500 kept there, so no save is ever lost to a bug or a mistake.
// 2. Sessions (2.13): a friend's game and a Chaos Squad match. The game saves the world it is in, and that world is the
//    host's (or the match's), so while a session is on the game's saves go to SunsetOverdriveReborn\Sessions\. When it
//    ends, the player's character gets its save back in its own folder: everything the character has from the
//    session's last save, with the story (the missions) of the save it started from. See "sessions" below.
// 3. The multiplayer character (2.13, guest.cpp): its own folder, SunsetOverdriveReborn\MultiplayerCharacter\. While it
//    is in use the game sees only that folder: its save list, the save it loads, every save it writes and every one it
//    deletes (a deleted one goes to its Old folder, the last 20 kept), so the player's story saves are left alone.
#include "common.h"
#include <algorithm>
#include <string>
#include <vector>

static wchar_t s_root[MAX_PATH];    // the game's Saves folder under AppData Local, with the trailing backslash
static size_t s_rootLen = 0;
static volatile LONG s_isGuest = 0;  // in a friend's game: a session (below)
static volatile LONG s_chaos = 0;     // a Chaos Squad match is on: a session too
static bool s_sessChaos = false;      // the session had a Chaos Squad match in it
static wchar_t s_prof[MAX_PATH];      // the multiplayer character's folder (with the trailing backslash), while s_profOn
static volatile LONG s_profOn = 0;    // the multiplayer character is in use (guest.cpp)
static wchar_t s_sess[MAX_PATH];      // the session folder: the game's saves while in a friend's game or a Chaos Squad match
// A session (a friend's game, a Chaos Squad match) comes first: its saves go to the session folder, and when it ends the
// character's save is written back where it came from (SessionEnd, below). Otherwise the multiplayer character's folder.
static inline bool Session() { return s_isGuest || s_chaos; }
static inline bool ProfMode() { return s_profOn && !Session(); }
static inline bool Redirected() { return s_profOn || Session(); }
static inline const wchar_t* RedirectBase() { return Session() ? s_sess : s_prof; }
static inline const wchar_t* RedirectName() { return Session() ? L"this game's session saves" : L"your multiplayer character"; }
static void SessionStart(); static void SessionEnd(); static void SessionNoteChaos();
bool SavesSessionOn() { return Session(); }

bool SavesGuest() { return s_isGuest != 0; }
bool SplitGuest();
void SavesSetGuest(bool on) {
    if (SplitGuest()) return;     // split screen: this copy's saves are its own already
    bool was = Session();
    if (InterlockedExchange(&s_isGuest, on ? 1 : 0) != (on ? 1 : 0)) {
        Log(on ? "Saves: you are a guest in a friend's game: what your character earns is kept, the host's story and world are not"
               : "Saves: back to your own game");
        if (!was && Session()) SessionStart(); else if (was && !Session()) SessionEnd();
    }
}

static void MakeDirs(const wchar_t* path) {     // every folder in path up to its last backslash
    wchar_t p[MAX_PATH]; wcsncpy(p, path, MAX_PATH - 1); p[MAX_PATH - 1] = 0;
    for (wchar_t* s = p + 3; *s; s++) if (*s == L'\\') { *s = 0; CreateDirectoryW(p, nullptr); *s = L'\\'; }
}
// A path inside the save folder -> the same path inside GuestSaves (false when it is not a save path).
// The game names a save file two ways: a plain path (writing) and one with the long path prefix \\?\ (deleting an old
// autosave, through 0x1e4f1b0), sometimes with forward slashes. Both are matched, so neither reaches the real file.
static bool GuestPath(const wchar_t* in, wchar_t* out);
// ------------------------------------------------------------ OldSaves: the game never deletes a save
static wchar_t s_old[MAX_PATH];     // OldSaves in the mod folder (Player N\ below it for a split screen player's copy)
static bool IsSaveName(const wchar_t* n);
static bool IsPrefs(const wchar_t* n) { wchar_t l[MAX_PATH]; size_t i = 0; for (; n[i] && i < MAX_PATH - 1; i++) l[i] = towlower(n[i]); l[i] = 0; return wcsstr(l, L"userprefs") != nullptr; }
// The part of a save path below the save folder ("1638\Sunset_....save"), for a real save file (not the settings).
static const wchar_t* SaveRel(const wchar_t* in) {
    if (!in || !s_rootLen) return nullptr;
    if (in[0] == L'\\' && in[1] == L'\\' && (in[2] == L'?' || in[2] == L'.') && in[3] == L'\\') in += 4;
    size_t n = wcslen(in); if (n <= s_rootLen || n >= MAX_PATH) return nullptr;
    for (size_t i = 0; i < s_rootLen; i++) { wchar_t a = in[i] == L'/' ? L'\\' : in[i]; if (towlower(a) != towlower(s_root[i])) return nullptr; }
    const wchar_t* rel = in + s_rootLen;
    const wchar_t* base = rel; for (const wchar_t* c = rel; *c; c++) if (*c == L'\\' || *c == L'/') base = c + 1;
    if (!IsSaveName(base) || IsPrefs(base)) return nullptr;
    return rel;
}
static void PruneOld();
typedef BOOL (WINAPI *MoveFileExW_t)(LPCWSTR, LPCWSTR, DWORD); static MoveFileExW_t o_MoveFileExW;
static SRWLOCK s_oldLock = SRWLOCK_INIT;
// While the mod itself moves or copies a save into OldSaves, Windows' own file functions call the hooked ones again on
// this thread (a move to another drive is a copy, then a delete of the save: DeleteFileW). Those calls go straight to
// Windows. Before 2.02 the inner delete came back here and waited for the lock this thread already held: the game's
// save thread stopped for good, and with it the loading screen, which waits for the autosave (load step 17), for every
// player whose game is on another drive than their saves (a second drive, or Linux / Steam Deck).
static thread_local int t_keeping = 0;
// Moves (or copies) a save into OldSaves, under the same sub-folder; a name already there gets " (2)", " (3)"...
static bool KeepOld(const wchar_t* path, const wchar_t* rel, bool move) {
    if (t_keeping || !*s_old || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return false;
    struct Guard { Guard() { t_keeping++; } ~Guard() { t_keeping--; } } guard;
    wchar_t dst[MAX_PATH]; _snwprintf(dst, MAX_PATH, L"%ls%ls", s_old, rel); dst[MAX_PATH - 1] = 0;
    for (wchar_t* c = dst; *c; c++) if (*c == L'/') *c = L'\\';
    AcquireSRWLockExclusive(&s_oldLock);
    MakeDirs(dst);
    if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) {
        wchar_t stem[MAX_PATH]; wcscpy(stem, dst); wchar_t* dot = wcsrchr(stem, L'.'); if (dot) *dot = 0;
        for (int k = 2; k < 1000; k++) { _snwprintf(dst, MAX_PATH, L"%ls (%d).save", stem, k); if (GetFileAttributesW(dst) == INVALID_FILE_ATTRIBUTES) break; }
    }
    BOOL ok = move ? (o_MoveFileExW ? o_MoveFileExW(path, dst, MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH) : MoveFileExW(path, dst, MOVEFILE_COPY_ALLOWED))
                   : CopyFileW(path, dst, TRUE);
    ReleaseSRWLockExclusive(&s_oldLock);
    if (ok) { static int shown = 0; const wchar_t* where = wcsstr(s_old, L"SunsetOverdriveReborn\\"); wchar_t w[MAX_PATH]; _snwprintf(w, MAX_PATH, L"%ls", where ? where : L"SunsetOverdriveReborn\\OldSaves\\"); w[MAX_PATH - 1] = 0;
        size_t wl = wcslen(w); if (wl && w[wl - 1] == L'\\') w[wl - 1] = 0;     // the folder it went to (a test copy's own one in a developer build)
        if (shown++ < 40) Log("Saves: %ls kept in %ls (the game %ls it)", rel, w, move ? L"deleted" : L"wrote over"); PruneOld(); }
    else Log("Saves: %ls could not be kept in OldSaves (%lu)%ls", rel, GetLastError(), move ? L": it stays in the save folder" : L"");
    return ok != 0;
}
// The game's own settings (Sunset_userprefs.save: brightness, display mode, controls, sound) are the player's in every
// game, and stay in the player's own folder: before 2.07 a change made in a Chaos Squad match or as a guest went to the
// copy, and the game was back to the old settings after it.
static bool MapTo(const wchar_t* base, const wchar_t* in, wchar_t* out);
static bool GuestPath(const wchar_t* in, wchar_t* out) { return MapTo(RedirectBase(), in, out); }
static bool MapTo(const wchar_t* base, const wchar_t* in, wchar_t* out) {
    if (!in || !s_rootLen) return false;
    if (in[0] == L'\\' && in[1] == L'\\' && (in[2] == L'?' || in[2] == L'.') && in[3] == L'\\') in += 4;
    size_t n = wcslen(in); if (n <= s_rootLen || n >= MAX_PATH) return false;
    { const wchar_t* base = in; for (const wchar_t* c = in; *c; c++) if (*c == L'\\' || *c == L'/') base = c + 1; if (IsPrefs(base)) return false; }
    for (size_t i = 0; i < s_rootLen; i++) {
        wchar_t a = in[i] == L'/' ? L'\\' : in[i], b = s_root[i];
        if (towlower(a) != towlower(b)) return false;
    }
    _snwprintf(out, MAX_PATH, L"%ls%ls", base, in + s_rootLen); out[MAX_PATH - 1] = 0;
    for (wchar_t* c = out; *c; c++) if (*c == L'/') *c = L'\\';
    return true;
}
// A Chaos Squad match (src/chaos.cpp): the game saves the match's world like a story world, so while one is on its saves
// go to ChaosSquadSaves and the player's story save is never changed by it.
void SavesSetChaos(bool on) {
    // a split screen player's copy keeps its own saves in a match too (2.13): what they earn there stays with them
    if (SplitGuest()) { static bool told = false; if (on && !told) { told = true; Log("Saves: a Chaos Squad match: this split screen player's saves stay their own"); } return; }
    bool was = Session();
    if (InterlockedExchange(&s_chaos, on ? 1 : 0) != (on ? 1 : 0)) {
        Log(on ? "Saves: a Chaos Squad match: what your character earns is kept, the match's missions stay out of your story"
               : "Saves: the Chaos Squad match is over");
        if (on) s_sessChaos = true;
        if (!was && Session()) SessionStart(); else if (was && !Session()) SessionEnd();
        else if (on) SessionNoteChaos();
    }
}

#ifdef SOR_DEV
// Developer: "savetrace <n>" logs the next n things the game does in its save folder (opens, deletes, moves, listings).
static volatile LONG s_ftrace = 0;
void DevSaveTrace(int n) { InterlockedExchange(&s_ftrace, n); Log("dev: logging the next %d file operations in the save folder", n); }
static bool InRoot(const wchar_t* in) {
    if (!in || !s_rootLen) return false;
    if (in[0] == L'\\' && in[1] == L'\\' && (in[2] == L'?' || in[2] == L'.') && in[3] == L'\\') in += 4;
    if (wcslen(in) < s_rootLen - 1) return false;
    for (size_t i = 0; i + 1 < s_rootLen; i++) { wchar_t a = in[i] == L'/' ? L'\\' : in[i]; if (towlower(a) != towlower(s_root[i])) return false; }
    return true;
}
static void FT(const char* op, const wchar_t* a, const wchar_t* b, long long r, void* ret) {
    if (s_ftrace <= 0 || !(InRoot(a) || InRoot(b))) return;
    InterlockedDecrement(&s_ftrace); char d[96]; DescribeAddress(ret, d, sizeof d);
    Log("dev: saves %s \"%ls\"%s%ls%s -> %lld (from %s)", op, a ? a : L"", b ? " -> \"" : "", b ? b : L"", b ? "\"" : "", r, d);
}
#define FTRACE(op, a, b, r) FT(op, a, b, (long long)(r), __builtin_return_address(0))
#else
#define FTRACE(op, a, b, r) ((void)0)
#endif
typedef HANDLE (WINAPI *CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *DeleteFileW_t)(LPCWSTR);
typedef BOOL (WINAPI *ReplaceFileW_t)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, LPVOID, LPVOID);
static CreateFileW_t o_CreateFileW; static DeleteFileW_t o_DeleteFileW; static ReplaceFileW_t o_ReplaceFileW;

// Two saves in the same second (a death and a checkpoint reload save twice, half a second apart) get the same file name
// (the date and time to the second): the game writes the file, writes it again, then deletes "the save before", which is
// that same file, and the world being played has no save in the folder until the next autosave (quit before it and the
// game is gone from the save list). A delete of the save the game wrote in the last few seconds is not done.
static SRWLOCK s_lastLock = SRWLOCK_INIT; static wchar_t s_lastWritten[MAX_PATH]; static ULONGLONG s_lastWrittenAt = 0;
static void JustWritten(const wchar_t* rel) {
    AcquireSRWLockExclusive(&s_lastLock); wcsncpy(s_lastWritten, rel, MAX_PATH - 1); s_lastWritten[MAX_PATH - 1] = 0;
    for (wchar_t* c = s_lastWritten; *c; c++) if (*c == L'/') *c = L'\\';
    s_lastWrittenAt = GetTickCount64(); ReleaseSRWLockExclusive(&s_lastLock);
}
static bool WrittenJustNow(const wchar_t* rel) {
    wchar_t r[MAX_PATH]; wcsncpy(r, rel, MAX_PATH - 1); r[MAX_PATH - 1] = 0; for (wchar_t* c = r; *c; c++) if (*c == L'/') *c = L'\\';
    AcquireSRWLockShared(&s_lastLock); bool same = s_lastWrittenAt && GetTickCount64() - s_lastWrittenAt < 10000 && !_wcsicmp(r, s_lastWritten); ReleaseSRWLockShared(&s_lastLock);
    return same;
}
// The newest save in a folder (dir with the trailing backslash): its full path in out (false: none).
static bool NewestIn(const wchar_t* dir, wchar_t* out) {
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*.save", dir); pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW d; FILETIME bt = {}; bool any = false; t_keeping++;
    HANDLE h = FindFirstFileW(pat, &d);
    if (h != INVALID_HANDLE_VALUE) { do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !IsPrefs(d.cFileName) && CompareFileTime(&d.ftLastWriteTime, &bt) > 0) {
        bt = d.ftLastWriteTime; _snwprintf(out, MAX_PATH, L"%ls%ls", dir, d.cFileName); out[MAX_PATH - 1] = 0; any = true; } while (FindNextFileW(h, &d)); FindClose(h); }
    t_keeping--; return any;
}
// The game remembers which save it played last (from its list at the start, then each save it writes) and CONTINUE
// opens that one. When a guest character comes into use, or is put away, that save is in the other folder: the game
// asks for a save that is not there (it would then start the story from its beginning). Such a read gets the newest
// save of the folder in use instead: the guest character's own newest, or, back in the player's own game, theirs.
static volatile LONG s_afterProfile = 0;    // the player's own saves are back after a guest character: stale names may come
static bool StaleSave(const wchar_t* path, wchar_t* newest) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return false;
    const wchar_t* base = wcsrchr(path, L'\\'); if (!base || !IsSaveName(base + 1) || IsPrefs(base + 1)) return false;
    wchar_t dir[MAX_PATH]; size_t n = (size_t)(base - path) + 1; if (n >= MAX_PATH) return false; wcsncpy(dir, path, n); dir[n] = 0;
    if (!NewestIn(dir, newest)) return false;
    static int told = 0; if (told++ < 12) Log("Saves: the game asked for %ls, which is not in the folder in use: its newest save is read (%ls)", base + 1, wcsrchr(newest, L'\\') + 1);
    return true;
}
// A save the game deletes in a guest character's folder (each autosave deletes the one before) goes to its Old folder,
// the last 20 kept there.
static void ProfileKeepOldIn(const wchar_t* prof, const wchar_t* path);
static void ProfileKeepOld(const wchar_t* path) { ProfileKeepOldIn(s_prof, path); }
static void ProfileKeepOldIn(const wchar_t* s_prof, const wchar_t* path) {
    const wchar_t* base = wcsrchr(path, L'\\'); base = base ? base + 1 : path;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;
    wchar_t old[MAX_PATH]; _snwprintf(old, MAX_PATH, L"%lsOld\\%ls", s_prof, base); old[MAX_PATH - 1] = 0; MakeDirs(old);
    t_keeping++; BOOL ok = MoveFileExW(path, old, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED); t_keeping--;
    if (!ok) { t_keeping++; DeleteFileW(path); t_keeping--; }
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%lsOld\\*.save", s_prof);
    struct F { FILETIME t; wchar_t n[MAX_PATH]; }; static F f[64]; int k = 0; WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pat, &d);
    if (h != INVALID_HANDLE_VALUE) { do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && k < 64) { f[k].t = d.ftLastWriteTime; wcsncpy(f[k].n, d.cFileName, MAX_PATH - 1); f[k].n[MAX_PATH - 1] = 0; k++; } while (FindNextFileW(h, &d)); FindClose(h); }
    while (k > 20) { int o = 0; for (int i = 1; i < k; i++) if (CompareFileTime(&f[i].t, &f[o].t) < 0) o = i;
        wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%lsOld\\%ls", s_prof, f[o].n); t_keeping++; DeleteFileW(p); t_keeping--; f[o] = f[--k]; }
}
// ------------------------------------------------------------ sessions: a friend's game, a Chaos Squad match
// The game saves the world it is in. In a friend's game that world is the host's, with the host's missions on, and in a
// Chaos Squad match the match's riot missions are on: a save of it, played later in single player, came back with the
// match's mission as the one to do ("Raise flags in the Harbor District") and the riot missions in its mission table.
// So while a session is on, the game's saves go to the session folder (Sessions\Copy <n>), the character's own saves
// are left as they were, and when the session ends the mod writes the character's save: the session's last save (the
// look, the outfits, the weapons and amps, money, levels, everything the character has now) with the story of the save
// the session started from (its mission table, and the mission it shows as the one to do). That save gets the name of
// the session's last save, which is the save the game remembers playing last, so CONTINUE goes on from it. The save the
// session started from goes to OldSaves (the game had deleted it when it first saved in the session), and so do the
// session's saves. A game that closes during a session gets its save written at the next start (Sessions\...\from.txt).
//
// The save format (Insomniac's DAT1): "1TAD", 6, the size, the number of sections, then for each section its id, offset
// and size; names; the sections (16-byte aligned); zeros to 16 bytes; and a CRC-64 of everything before it (the game's
// own, Sunset.exe +0x1e41f90: the reflected ECMA-182 table, starting from 0xC96C5795D7870F42, no final xor). The mission
// table is the section "M9SN" (id 0xeb364589); the mission shown as the one to do is in the section "GAME" (0xd436a987).
static const uint32_t kMissionSec = 0xeb364589, kGameSec = 0xd436a987;
static uint64_t SaveCrc(const uint8_t* b, size_t n) {
    static uint64_t T[256]; static bool ready = false;
    if (!ready) { for (int i = 0; i < 256; i++) { uint64_t c = (uint64_t)i; for (int j = 0; j < 8; j++) c = (c & 1) ? (c >> 1) ^ 0xC96C5795D7870F42ULL : c >> 1; T[i] = c; } ready = true; }
    uint64_t c = 0xC96C5795D7870F42ULL; for (size_t i = 0; i < n; i++) c = T[(c ^ b[i]) & 0xff] ^ (c >> 8); return c;
}
struct SaveSec { uint32_t id, off, size; };
static bool ParseSave(const std::string& d, std::vector<SaveSec>& out) {
    out.clear();
    if (d.size() < 40 || memcmp(d.data(), "1TAD", 4)) return false;
    uint64_t crc; memcpy(&crc, d.data() + d.size() - 8, 8); if (crc != SaveCrc((const uint8_t*)d.data(), d.size() - 8)) return false;
    uint32_t n; memcpy(&n, d.data() + 12, 4); if (!n || n > 64 || 16 + 12ull * n > d.size()) return false;
    for (uint32_t i = 0; i < n; i++) { SaveSec x; memcpy(&x, d.data() + 16 + 12 * i, 12); if ((uint64_t)x.off + x.size > d.size() - 8 || x.off < 16 + 12 * n) return false; out.push_back(x); }
    return true;
}
static const SaveSec* FindSec(const std::vector<SaveSec>& v, uint32_t id) { for (const SaveSec& x : v) if (x.id == id) return &x; return nullptr; }
// The character's save: the session's last save (s) with the mission table and the mission to do of the save it started
// from (p). changed: missions whose state differs between the two (what the session did).
static bool MergeStory(const std::string& s, const std::string& p, std::string& out, int* changed) {
    std::vector<SaveSec> ss, ps; if (!ParseSave(s, ss) || !ParseSave(p, ps)) return false;
    const SaveSec* pm = FindSec(ps, kMissionSec); if (!pm || !FindSec(ss, kMissionSec)) return false;
    std::vector<SaveSec> order = ss; for (size_t i = 0; i < order.size(); i++) for (size_t j = i + 1; j < order.size(); j++) if (order[j].off < order[i].off) std::swap(order[i], order[j]);
    out.assign(s.data(), order[0].off);
    std::vector<SaveSec> placed = ss;
    for (const SaveSec& x : order) {
        while (out.size() % 16) out.push_back(0);
        std::string data = x.id == kMissionSec ? p.substr(pm->off, pm->size) : s.substr(x.off, x.size);
        if (x.id == kGameSec) {     // the mission shown as the one to do (+0x70: 0, its kind, the mission's id; +0x6c is
            // the save's time): the player's own, when the fields before them are the same in both
            const SaveSec* pg = FindSec(ps, kGameSec);
            if (pg && pg->size >= 0x7c && data.size() >= 0x7c && !memcmp(data.data(), p.data() + pg->off, 0x60))
                memcpy(&data[0x70], p.data() + pg->off + 0x70, 12);
            else Log("Saves: the save's GAME section is not laid out as expected: its mission to do is left as the session's");
        }
        for (SaveSec& y : placed) if (y.id == x.id) { y.off = (uint32_t)out.size(); y.size = (uint32_t)data.size(); }
        out += data;
    }
    uint32_t size = (uint32_t)out.size(); memcpy(&out[8], &size, 4);
    for (size_t i = 0; i < placed.size(); i++) memcpy(&out[16 + 12 * i], &placed[i], 12);
    while (out.size() % 16) out.push_back(0);
    out.append(8, '\0'); uint64_t crc = SaveCrc((const uint8_t*)out.data(), out.size() - 8); memcpy(&out[out.size() - 8], &crc, 8);
    if (changed) {      // the mission table: "M9SN", the number of missions, then 13 bytes each (id, state, ...)
        *changed = 0; const SaveSec* sm = FindSec(ss, kMissionSec); uint32_t n1, n2; memcpy(&n1, s.data() + sm->off + 4, 4); memcpy(&n2, p.data() + pm->off + 4, 4);
        if (8 + 13ull * n1 <= sm->size && 8 + 13ull * n2 <= pm->size)      // matched by id: the two tables need not list the same missions
            for (uint32_t i = 0; i < n1; i++) { const char* e = s.data() + sm->off + 8 + 13 * i; bool same = false;
                for (uint32_t j = 0; j < n2 && !same; j++) { const char* f = p.data() + pm->off + 8 + 13 * j; if (!memcmp(e, f, 4)) { same = e[4] == f[4]; break; } }
                if (!same) (*changed)++; }
    }
    return true;
}
static bool ReadAll(const wchar_t* path, std::string& out) {
    t_keeping++; HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); t_keeping--;
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (32 << 20);
    if (ok) { out.resize((size_t)sz.QuadPart); DWORD got = 0; ok = ReadFile(h, &out[0], (DWORD)out.size(), &got, nullptr) && got == out.size(); }
    CloseHandle(h); return ok;
}
#ifdef SOR_DEV
static bool DevFailTake(const wchar_t* name);
#endif
// A new save (never one that is there already), written whole or not at all: into "<name>.writing" first (not a .save,
// so the game never lists it), then renamed. A game closed or a PC switched off in the middle leaves no half save that
// the title screen would take for the newest one.
static bool WriteAll(const wchar_t* path, const std::string& d) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) { SetLastError(ERROR_FILE_EXISTS); return false; }
    wchar_t tmp[MAX_PATH]; if (_snwprintf(tmp, MAX_PATH, L"%ls.writing", path) < 0) return false; tmp[MAX_PATH - 1] = 0;
    struct Guard { Guard() { t_keeping++; } ~Guard() { t_keeping--; } } guard;
    DeleteFileW(tmp);       // one left by a game closed while writing
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0; bool ok;
#ifdef SOR_DEV
    if (DevFailTake(path)) { WriteFile(h, d.data(), (DWORD)(d.size() / 2), &put, nullptr); SetLastError(ERROR_DISK_FULL); ok = false; } else
#endif
    ok = WriteFile(h, d.data(), (DWORD)d.size(), &put, nullptr) && put == d.size();
    DWORD e = GetLastError(); ok = FlushFileBuffers(h) && ok; CloseHandle(h);
    if (ok && !MoveFileExW(tmp, path, MOVEFILE_WRITE_THROUGH)) { e = GetLastError(); ok = false; }
    if (!ok) { DeleteFileW(tmp); SetLastError(e); }
    return ok;
}
// The newest save one folder down (base\<id>\*.save): its full path (false: none).
static bool BrokenSave(const wchar_t* dir, const WIN32_FIND_DATAW* fd);
static ULONGLONG FtU(const FILETIME& f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
// (A save that cannot be read, BrokenSave below, is passed over: the newest whole one.)
static bool NewestUnder(const wchar_t* base, wchar_t* out) {
    struct One { ULONGLONG t; std::wstring sub; WIN32_FIND_DATAW e; }; std::vector<One> all;
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", base); WIN32_FIND_DATAW d;
    t_keeping++; HANDLE h = FindFirstFileW(pat, &d);
    if (h != INVALID_HANDLE_VALUE) {
        do if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != L'.' && _wcsicmp(d.cFileName, L"Old")) {
            wchar_t sub[MAX_PATH]; _snwprintf(sub, MAX_PATH, L"%ls%ls\\", base, d.cFileName);
            wchar_t p2[MAX_PATH]; _snwprintf(p2, MAX_PATH, L"%ls*.save", sub); WIN32_FIND_DATAW e; HANDLE g = FindFirstFileW(p2, &e);
            if (g != INVALID_HANDLE_VALUE) { do if (!(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !IsPrefs(e.cFileName)) all.push_back({ FtU(e.ftLastWriteTime), sub, e });
                while (FindNextFileW(g, &e)); FindClose(g); }
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    t_keeping--;
    std::sort(all.begin(), all.end(), [](const One& x, const One& y) { return x.t > y.t; });
    for (const One& x : all) if (!BrokenSave(x.sub.c_str(), &x.e)) { _snwprintf(out, MAX_PATH, L"%ls%ls", x.sub.c_str(), x.e.cFileName); return true; }
    return false;
}
// Whether the newest save in the folder of this one (other than it) cannot be read: the game's last save was not
// written whole (a full disk), so the save the game goes to delete next is the last whole one.
static bool NewestIsBroken(const wchar_t* path) {
    wchar_t dir[MAX_PATH]; wcsncpy(dir, path, MAX_PATH - 1); dir[MAX_PATH - 1] = 0; for (wchar_t* c = dir; *c; c++) if (*c == L'/') *c = L'\\';
    wchar_t* sl = wcsrchr(dir, L'\\'); if (!sl) return false; sl[1] = 0; const wchar_t* me = wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path;
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*.save", dir); WIN32_FIND_DATAW e, best = {}; bool any = false;
    t_keeping++; HANDLE g = FindFirstFileW(pat, &e);
    if (g != INVALID_HANDLE_VALUE) { do if (!(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !IsPrefs(e.cFileName) && _wcsicmp(e.cFileName, me) && (!any || FtU(e.ftLastWriteTime) > FtU(best.ftLastWriteTime))) { best = e; any = true; }
        while (FindNextFileW(g, &e)); FindClose(g); }
    t_keeping--;
    return any && BrokenSave(dir, &best);
}
static void FromFile(wchar_t* out) { _snwprintf(out, MAX_PATH, L"%lsfrom.txt", s_sess); }
// The session's saves go to OldSaves\Sessions (the last 500 saves are kept there with the others).
static void SessionToOld() {
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", s_sess); WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != L'.') {
        wchar_t p2[MAX_PATH]; _snwprintf(p2, MAX_PATH, L"%ls%ls\\*.save", s_sess, d.cFileName); WIN32_FIND_DATAW e; HANDLE g = FindFirstFileW(p2, &e);
        if (g != INVALID_HANDLE_VALUE) { do if (!(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            wchar_t full[MAX_PATH], rel[MAX_PATH]; _snwprintf(full, MAX_PATH, L"%ls%ls\\%ls", s_sess, d.cFileName, e.cFileName); _snwprintf(rel, MAX_PATH, L"Sessions\\%ls\\%ls", d.cFileName, e.cFileName);
            if (!KeepOld(full, rel, true)) { t_keeping++; DeleteFileW(full); t_keeping--; } } while (FindNextFileW(g, &e)); FindClose(g); }
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
static wchar_t s_from[MAX_PATH];        // the save the session started from
static void SessionLeftover(bool inRun);
// A session that became a Chaos Squad match (a lobby, then the match): the note left for an unwritten save says so too.
static void SessionNoteChaos() {
    if (!*s_from) return; wchar_t ff[MAX_PATH]; FromFile(ff);
    if (FILE* f = _wfopen(ff, L"wb")) { char u[MAX_PATH * 3]; WideCharToMultiByte(CP_UTF8, 0, s_from, -1, u, sizeof u, nullptr, nullptr); fprintf(f, "%s\n1\n", u); fclose(f); }
}
static void SessionStart() {
    const wchar_t* base = s_profOn ? s_prof : s_root; *s_from = 0; s_sessChaos = s_chaos != 0;
    SessionLeftover(true);               // an earlier session whose save could not be written then
    SessionToOld();                      // what an earlier session left
    if (!NewestUnder(base, s_from)) { Log("Saves: a session starts, and your character has no save yet: its saves stay in the session"); return; }
    MakeDirs(s_sess); wchar_t ff[MAX_PATH]; FromFile(ff);
    if (FILE* f = _wfopen(ff, L"wb")) { char u[MAX_PATH * 3]; WideCharToMultiByte(CP_UTF8, 0, s_from, -1, u, sizeof u, nullptr, nullptr); fprintf(f, "%s\n%d\n", u, s_chaos ? 1 : 0); fclose(f); }
    Log("Saves: a session starts from %ls: the game's saves go to the session; your saves are left as they are until it ends", wcsrchr(s_from, L'\\') + 1);
}
// Writes the character's save from the session (from: the save it started from). True: done, or nothing to do.
static bool WriteCharacterSave(const wchar_t* from, bool chaos) {
    wchar_t last[MAX_PATH];
    if (!*from || !NewestUnder(s_sess, last)) { Log("Saves: the session wrote no save: your saves stay as they were"); return true; }
    std::string s, p, m; int changed = 0;
    for (int k = 0; k < 20; k++) { if (ReadAll(last, s)) { std::vector<SaveSec> v; if (ParseSave(s, v)) break; } s.clear(); Sleep(100); }      // the game may still be writing it
    if (s.empty()) { Log("Saves: the session's last save could not be read: your saves stay as they were (the session's are in %ls)", s_sess); return false; }
    if (!ReadAll(from, p)) { Log("Saves: the save the session started from is gone: your saves stay as they were (the session's are in %ls)", s_sess); return false; }
    if (!MergeStory(s, p, m, &changed)) { Log("Saves: the saves are not laid out as expected: your saves stay as they were (the session's are in %ls)", s_sess); return false; }
    const wchar_t* name = wcsrchr(last, L'\\') + 1;
    wchar_t dir[MAX_PATH]; wcsncpy(dir, from, MAX_PATH - 1); dir[MAX_PATH - 1] = 0; wchar_t* sl = wcsrchr(dir, L'\\'); if (!sl) return false; sl[1] = 0;
    wchar_t to[MAX_PATH]; _snwprintf(to, MAX_PATH, L"%ls%ls", dir, name); to[MAX_PATH - 1] = 0;
    if (GetFileAttributesW(to) != INVALID_FILE_ATTRIBUTES) { Log("Saves: %ls is in your saves already: left as it is", name); return false; }
    if (!WriteAll(to, m)) { Log("Saves: your character's save could not be written (%lu): your saves stay as they were", GetLastError()); return false; }
    Log("Saves: your character's save from the %s: %ls (everything it has now, with your own story: %d mission(s) the %s changed were left as they were)",
        chaos ? "Chaos Squad match" : "friend's game", name, changed, chaos ? "match" : "friend's game");
    // the save it started from: the game deleted it when it first saved in the session
    if (_wcsicmp(from, to)) {
        if (s_rootLen && !_wcsnicmp(from, s_root, s_rootLen)) KeepOld(from, from + s_rootLen, true);
        else { wchar_t prof[MAX_PATH]; wcscpy(prof, dir); prof[wcslen(prof) - 1] = 0; wchar_t* up = wcsrchr(prof, L'\\'); if (up) { up[1] = 0; ProfileKeepOldIn(prof, from); } }   // the multiplayer character's Old folder
    }
    return true;
}
static void SessionEnd() {
    wchar_t ff[MAX_PATH]; FromFile(ff);
    if (WriteCharacterSave(s_from, s_sessChaos)) { SessionToOld(); t_keeping++; DeleteFileW(ff); t_keeping--; }
    *s_from = 0; s_sessChaos = false;
    // the game may still have names from the session's folder (its list of saves, the save it played last): a read of
    // one that is not in the player's folder reads the newest save there, the character's save just written (2.13: a
    // name with no file made CONTINUE start a new story)
    InterlockedExchange(&s_afterProfile, 1);
}
// At the start: a session that did not end (the game closed in it) gets the character's save written now.
// (inRun: a session of this run whose save could not be written when it ended, a full disk: tried again before the next)
static void SessionLeftover(bool inRun) {
    wchar_t ff[MAX_PATH]; FromFile(ff); FILE* f = _wfopen(ff, L"rb"); if (!f) return;
    char u[MAX_PATH * 3] = ""; int chaos = 0; if (fgets(u, sizeof u, f)) { size_t l = strlen(u); while (l && (u[l - 1] == '\n' || u[l - 1] == '\r')) u[--l] = 0; } if (fscanf(f, "%d", &chaos) != 1) chaos = 0; fclose(f);
    wchar_t from[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, u, -1, from, MAX_PATH);
    Log(inRun ? "Saves: your character's save from the last session was not written when it ended: it is written now"
              : "Saves: the game closed during a session last time: your character's save is written now");
    if (WriteCharacterSave(from, chaos != 0)) { SessionToOld(); t_keeping++; DeleteFileW(ff); t_keeping--; }
    else if (inRun) Log("Saves: it still could not be written: that session's saves are kept in OldSaves\\Sessions");
}

#ifdef SOR_DEV
// Developer: "savefail <n>": the game's next n save files opened for writing cannot be written (WriteFile fails with
// ERROR_DISK_FULL, as on a full disk; the file is left as it was opened, empty).
static volatile LONG s_failSaves = 0; static HANDLE s_failing[8]; static SRWLOCK s_failLock = SRWLOCK_INIT;
static volatile LONG s_failMod = 0;
void SavesDevFail(int n, bool mod) { InterlockedExchange(mod ? &s_failMod : &s_failSaves, n); Log("dev: the next %d save file(s) %s writes will fail (disk full)", n, mod ? "the mod" : "the game"); }
typedef BOOL (WINAPI *WriteFile_t)(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED); static WriteFile_t o_WriteFile;
static BOOL WINAPI Hook_WriteFile(HANDLE h, LPCVOID b, DWORD n, LPDWORD put, LPOVERLAPPED ov) {
    if (s_failing[0] || s_failing[1]) { bool hit = false; AcquireSRWLockShared(&s_failLock); for (HANDLE x : s_failing) if (x && x == h) hit = true; ReleaseSRWLockShared(&s_failLock);
        if (hit) { if (put) *put = 0; SetLastError(ERROR_DISK_FULL); static int shown = 0; if (shown++ < 20) Log("dev: a save write failed on purpose (disk full)"); return FALSE; } }
    return o_WriteFile(h, b, n, put, ov);
}
static bool DevFailTake(const wchar_t* name) {     // the mod's own save writes (the character's save after a session)
    if (s_failMod <= 0) return false; InterlockedDecrement(&s_failMod);
    Log("dev: %ls will not be written (disk full, half of it written first)", wcsrchr(name, L'\\') ? wcsrchr(name, L'\\') + 1 : name); return true;
}
static HANDLE FailIfAsked(HANDLE h, LPCWSTR name, bool writes) {
    if (!writes || h == INVALID_HANDLE_VALUE || s_failSaves <= 0) return h;
    size_t l = wcslen(name); if (l < 5 || _wcsicmp(name + l - 5, L".save") || wcsstr(name, L"userprefs")) return h;
    InterlockedDecrement(&s_failSaves);
    AcquireSRWLockExclusive(&s_failLock); static int k = 0; s_failing[k++ % 8] = h; ReleaseSRWLockExclusive(&s_failLock);
    Log("dev: %ls will not be written (disk full)", wcsrchr(name, L'\\') ? wcsrchr(name, L'\\') + 1 : name);
    return h;
}
#endif
static HANDLE WINAPI Hook_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
    if (t_keeping) return o_CreateFileW(name, access, share, sa, disp, flags, tmpl);
    wchar_t g[MAX_PATH];
    if (Redirected() && GuestPath(name, g)) {
        bool writes = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE)) || disp == CREATE_ALWAYS || disp == CREATE_NEW || disp == TRUNCATE_EXISTING;
        // in a session: writes, and reads of what it wrote, go to the session folder; other reads are the character's own
        // save (in the multiplayer character's folder when it is in use). Otherwise the multiplayer character's folder is
        // the only one the game sees.
        if (Session() && !writes && GetFileAttributesW(g) == INVALID_FILE_ATTRIBUTES) {
            if (s_profOn && MapTo(s_prof, name, g)) { wchar_t nw[MAX_PATH]; if (StaleSave(g, nw)) wcscpy(g, nw); return o_CreateFileW(g, access, share, sa, disp, flags, tmpl); }
        } else if (writes || s_profOn || GetFileAttributesW(g) != INVALID_FILE_ATTRIBUTES) {
            if (writes) MakeDirs(g);
            if (writes && disp != OPEN_EXISTING) if (const wchar_t* rel = SaveRel(name)) JustWritten(rel);     // (a second save in the same second has the same name)
            wchar_t nw[MAX_PATH]; if (!writes && ProfMode() && StaleSave(g, nw)) wcscpy(g, nw);
            static int shown = 0; if ((writes || s_profOn) && shown++ < 40) Log("Saves: save %s %ls (%ls)", writes ? "written to" : "read from", RedirectName(), g + wcslen(RedirectBase()));
            HANDLE rh = o_CreateFileW(g, access, share, sa, disp, flags, tmpl); FTRACE("open (redirected)", name, g, rh != INVALID_HANDLE_VALUE);
#ifdef SOR_DEV
            rh = FailIfAsked(rh, g, writes);
#endif
            return rh;
        }
    }
    if (s_afterProfile && !Redirected()) {
        bool writes = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE)) || disp == CREATE_ALWAYS || disp == CREATE_NEW || disp == TRUNCATE_EXISTING;
        if (writes && SaveRel(name) && !IsPrefs(SaveRel(name))) InterlockedExchange(&s_afterProfile, 0);      // the game saves in the player's own game again: names are its own
        else if (!writes && SaveRel(name)) { wchar_t nw[MAX_PATH]; wchar_t plain[MAX_PATH]; const wchar_t* in = name;
            if (in[0] == L'\\' && in[1] == L'\\' && (in[2] == L'?' || in[2] == L'.') && in[3] == L'\\') in += 4;
            wcsncpy(plain, in, MAX_PATH - 1); plain[MAX_PATH - 1] = 0; for (wchar_t* c = plain; *c; c++) if (*c == L'/') *c = L'\\';
            if (StaleSave(plain, nw)) return o_CreateFileW(nw, access, share, sa, disp, flags, tmpl); }
    }
    if ((disp == CREATE_ALWAYS || disp == TRUNCATE_EXISTING) && !Redirected())
        if (const wchar_t* rel = SaveRel(name)) { KeepOld(name, rel, false); JustWritten(rel); }     // about to be written over
#ifdef SOR_DEV
    { extern void IoOpened(LPCWSTR, DWORD, HANDLE, void*); HANDLE h = o_CreateFileW(name, access, share, sa, disp, flags, tmpl); DWORD e = GetLastError(); IoOpened(name, flags, h, __builtin_return_address(0));
      h = FailIfAsked(h, name, (access & (GENERIC_WRITE | FILE_WRITE_DATA)) && (disp == CREATE_ALWAYS || disp == CREATE_NEW || disp == TRUNCATE_EXISTING || disp == OPEN_ALWAYS));
      char op[48]; snprintf(op, sizeof op, "open(access %lx, disp %lu)", access, disp); FTRACE(op, name, nullptr, h == INVALID_HANDLE_VALUE ? -(long long)e : 1); SetLastError(e); return h; }
#endif
    return o_CreateFileW(name, access, share, sa, disp, flags, tmpl);
}
static BOOL WINAPI Hook_DeleteFileW(LPCWSTR name) {
    if (t_keeping) return o_DeleteFileW(name);
    FTRACE("delete", name, nullptr, 0);
    wchar_t g[MAX_PATH];
    if (Redirected() && GuestPath(name, g)) {
        if (ProfMode()) { ProfileKeepOld(g); return TRUE; }
        if (const wchar_t* rel = SaveRel(name)) if (WrittenJustNow(rel) && GetFileAttributesW(g) != INVALID_FILE_ATTRIBUTES) {
            // two saves in one second (the mod's save as the connection ended, and the game's own) have one name: the game
            // then deleted "the save before", which was the one it had just written, and the session had no save left
            // (the character's earnings in the match were lost)
            static int told = 0; if (told++ < 8) Log("Saves: the game saved twice in one second and went to delete the save it had just written in the session (%ls): it stays", rel);
            return TRUE; }
        if (NewestIsBroken(g)) { Log("Saves: the game's newest save in the session could not be written whole: the one before it stays (%ls)", g + wcslen(RedirectBase())); return TRUE; }
        static int told = 0; if (told++ < 12) Log("Saves: the game deleted a save in a session: only the copy in %ls was removed (%ls)", RedirectName(), g + wcslen(RedirectBase()));
        o_DeleteFileW(g); return TRUE; }
    if (const wchar_t* rel = SaveRel(name)) {
        if (NewestIsBroken(name) && GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES) {
            Log("Saves: the game's newest save could not be written whole (a full disk?): the save before it, which the game went to delete, stays in your save folder (%ls)", rel);
            return TRUE; }
        if (WrittenJustNow(rel) && GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES) {
            static int told = 0; if (told++ < 8) Log("Saves: the game saved twice in one second and went to delete the save it had just written (%ls): it stays", rel);
            return TRUE;
        }
        if (KeepOld(name, rel, true)) return TRUE;
        if (GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }   // never deleted
    }
    return o_DeleteFileW(name);
}
static BOOL WINAPI Hook_MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD fl) {
    if (t_keeping) return o_MoveFileExW(from, to, fl);
    FTRACE("move", from, to, fl);
    wchar_t a[MAX_PATH], b[MAX_PATH];
    if (Redirected() && (GuestPath(from, a) || GuestPath(to, b))) {
        const wchar_t* f = GuestPath(from, a) ? a : from; const wchar_t* t = to && GuestPath(to, b) ? b : to;
        if (!to && ProfMode()) { ProfileKeepOld(f); return TRUE; }      // a delete
        if (t) MakeDirs(t);
        return o_MoveFileExW(f, t, fl);
    }
    if (to && (fl & MOVEFILE_REPLACE_EXISTING)) if (const wchar_t* rel = SaveRel(to)) KeepOld(to, rel, false);     // about to be replaced
    if (!to) if (const wchar_t* rel = SaveRel(from)) { if (KeepOld(from, rel, true)) return TRUE; SetLastError(ERROR_ACCESS_DENIED); return FALSE; }   // a delete
    return o_MoveFileExW(from, to, fl);
}
static BOOL WINAPI Hook_ReplaceFileW(LPCWSTR repl, LPCWSTR with, LPCWSTR backup, DWORD fl, LPVOID e, LPVOID r) {
    if (t_keeping) return o_ReplaceFileW(repl, with, backup, fl, e, r);
    FTRACE("replace", repl, with, fl);
    wchar_t a[MAX_PATH], b[MAX_PATH], c[MAX_PATH];
    if (Redirected() && (GuestPath(repl, a) || GuestPath(with, b))) {
        const wchar_t* x = GuestPath(repl, a) ? a : repl; const wchar_t* y = GuestPath(with, b) ? b : with; const wchar_t* z = backup && GuestPath(backup, c) ? c : backup;
        MakeDirs(x);
        return o_ReplaceFileW(x, y, z, fl, e, r);
    }
    if (const wchar_t* rel = SaveRel(repl)) KeepOld(repl, rel, false);
    return o_ReplaceFileW(repl, with, backup, fl, e, r);
}

// ------------------------------------------------------------ a save's attributes
// Before CONTINUE reads the save it remembers, the game asks Windows whether that file is there (GetFileAttributes),
// and when it is not, it starts a new story from Horror Night without reading anything. That question goes where the
// reads go: the multiplayer character's folder while it is in use (2.13: a host playing with the multiplayer character
// who left their game had CONTINUE start a new story: the save it had just written was only in the character's folder),
// a session's folder, and, for a save name that is not there anymore after a character or a session, the newest save.
typedef DWORD (WINAPI *GetFileAttributesW_t)(LPCWSTR); typedef BOOL (WINAPI *GetFileAttributesExW_t)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
static GetFileAttributesW_t o_GetFileAttributesW; static GetFileAttributesExW_t o_GetFileAttributesExW;
static bool AttrTarget(const wchar_t* name, wchar_t* g) {
    if (!SaveRel(name)) return false;
    t_keeping++; bool r = false;
    if (Redirected() && GuestPath(name, g)) {
        if (Session() && o_GetFileAttributesW(g) == INVALID_FILE_ATTRIBUTES) { if (s_profOn && MapTo(s_prof, name, g)) { wchar_t nw[MAX_PATH]; if (StaleSave(g, nw)) wcscpy(g, nw); r = true; } }
        else if (s_profOn || o_GetFileAttributesW(g) != INVALID_FILE_ATTRIBUTES) { wchar_t nw[MAX_PATH]; if (ProfMode() && StaleSave(g, nw)) wcscpy(g, nw); r = true; }
    }
    if (!r && s_afterProfile && !Redirected()) {
        wchar_t plain[MAX_PATH], nw[MAX_PATH]; const wchar_t* in = name;
        if (in[0] == L'\\' && in[1] == L'\\' && (in[2] == L'?' || in[2] == L'.') && in[3] == L'\\') in += 4;
        wcsncpy(plain, in, MAX_PATH - 1); plain[MAX_PATH - 1] = 0; for (wchar_t* c = plain; *c; c++) if (*c == L'/') *c = L'\\';
        if (StaleSave(plain, nw)) { wcscpy(g, nw); r = true; }
    }
    t_keeping--; return r;
}
static DWORD WINAPI Hook_GetFileAttributesW(LPCWSTR name) {
    wchar_t g[MAX_PATH];
    if (!t_keeping && !FromMod(__builtin_return_address(0)) && AttrTarget(name, g)) { DWORD a = o_GetFileAttributesW(g); FTRACE("attributes", name, g, (long)a); return a; }
    return o_GetFileAttributesW(name);
}
static BOOL WINAPI Hook_GetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS lv, LPVOID info) {
    wchar_t g[MAX_PATH];
    if (!t_keeping && !FromMod(__builtin_return_address(0)) && AttrTarget(name, g)) { BOOL a = o_GetFileAttributesExW(g, lv, info); FTRACE("attributes (ex)", name, g, a); return a; }
    return o_GetFileAttributesExW(name, lv, info);
}

// ------------------------------------------------------------ only saves in the save list
// The game lists every file in its save folder and takes each one for a save. Steam Cloud puts steam_autocloud.vdf
// there (other tools leave desktop.ini, thumbnails and the like): the game cannot read it, shows "corrupted save" at
// every start, gives it a save slot, and crashes when that slot is picked or deleted in the save / load menu. The game
// now sees only its own .save files in that folder (nothing is moved or deleted).
static bool IsSaveName(const wchar_t* n) {
    size_t l = wcslen(n); return l > 5 && !_wcsicmp(n + l - 5, L".save");
}
// A .save that cannot be a whole save (empty, cut short or damaged: the game or the PC stopped while it was being
// written, or a disk was full): the game shows "corrupted save" for it, and when it is the newest one CONTINUE takes it
// and fails, though the save before it is fine. Such a save stays out of the list too (the file stays where it is).
// The test is the game's own: the "1TAD" header and the CRC-64 at the end. A save the game has open for writing cannot
// be read here and is left in the list. Results are kept by name, size and time.
static bool BrokenSave(const wchar_t* dir, const WIN32_FIND_DATAW* fd) {
    if (!*dir || IsPrefs(fd->cFileName)) return false;
    struct Seen { wchar_t name[64]; DWORD size; FILETIME t; bool broken; };
    static Seen seen[64]; static int next = 0; static SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockShared(&lock);
    for (const Seen& x : seen) if (x.size == fd->nFileSizeLow && !CompareFileTime(&x.t, &fd->ftLastWriteTime) && !_wcsicmp(x.name, fd->cFileName)) { bool b = x.broken; ReleaseSRWLockShared(&lock); return b; }
    ReleaseSRWLockShared(&lock);
    wchar_t path[MAX_PATH]; if (_snwprintf(path, MAX_PATH, L"%ls%ls", dir, fd->cFileName) < 0) return false;
    bool broken;
    if (fd->nFileSizeHigh) broken = false;
    else if (fd->nFileSizeLow < 40) broken = true;
    else {
        t_keeping++; HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); t_keeping--;
        if (h == INVALID_HANDLE_VALUE) return false;        // the game is writing it now
        std::string d(fd->nFileSizeLow, '\0'); DWORD got = 0; bool ok = ReadFile(h, &d[0], (DWORD)d.size(), &got, nullptr) && got == d.size(); CloseHandle(h);
        if (!ok) return false;
        uint64_t crc; memcpy(&crc, d.data() + d.size() - 8, 8);
        broken = memcmp(d.data(), "1TAD", 4) || crc != SaveCrc((const uint8_t*)d.data(), d.size() - 8);
    }
    AcquireSRWLockExclusive(&lock);
    Seen& x = seen[next++ % 64]; wcsncpy(x.name, fd->cFileName, 63); x.name[63] = 0; x.size = fd->nFileSizeLow; x.t = fd->ftLastWriteTime; x.broken = broken;
    ReleaseSRWLockExclusive(&lock);
    if (broken) Log("Saves: %ls cannot be read (%s): kept out of the game's save list, so CONTINUE takes the newest whole save (the file is left where it is)",
                    fd->cFileName, fd->nFileSizeLow < 40 ? "empty or nearly" : "cut short or damaged");
    return broken;
}
typedef HANDLE (WINAPI *FindFirstFileW_t)(LPCWSTR, LPWIN32_FIND_DATAW); typedef BOOL (WINAPI *FindNextFileW_t)(HANDLE, LPWIN32_FIND_DATAW);
static FindFirstFileW_t o_FindFirstFileW; static FindNextFileW_t o_FindNextFileW;
static SRWLOCK s_findLock = SRWLOCK_INIT; static HANDLE s_finds[16]; static wchar_t s_findDir[16][MAX_PATH]; static volatile LONG s_hiddenCount = 0;
static bool Watched(HANDLE h, wchar_t* dir = nullptr) {
    AcquireSRWLockShared(&s_findLock); bool r = false;
    for (int i = 0; i < 16; i++) if (s_finds[i] && s_finds[i] == h) { r = true; if (dir) wcscpy(dir, s_findDir[i]); }
    ReleaseSRWLockShared(&s_findLock); return r;
}
static void Watch(HANDLE h, bool on, const wchar_t* pat = nullptr) {
    AcquireSRWLockExclusive(&s_findLock);
    for (int i = 0; i < 16; i++) if (on ? !s_finds[i] : s_finds[i] == h) {
        s_finds[i] = on ? h : nullptr; s_findDir[i][0] = 0;
        if (on && pat) { wcsncpy(s_findDir[i], pat, MAX_PATH - 1); s_findDir[i][MAX_PATH - 1] = 0; for (wchar_t* c = s_findDir[i]; *c; c++) if (*c == L'/') *c = L'\\';
            wchar_t* sl = wcsrchr(s_findDir[i], L'\\'); if (sl) sl[1] = 0; else s_findDir[i][0] = 0; }
        break; }
    ReleaseSRWLockExclusive(&s_findLock);
}
static bool Hidden(const WIN32_FIND_DATAW* fd, const wchar_t* dir) {
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
    return !IsSaveName(fd->cFileName) || BrokenSave(dir, fd);
}
static void Skipped(const WIN32_FIND_DATAW* fd) {
    if (IsSaveName(fd->cFileName)) return;      // a broken save: said in BrokenSave
    LONG n = InterlockedIncrement(&s_hiddenCount);
    if (n <= 8) Log("Saves: \"%ls\" in the save folder is not a save: kept out of the game's save list (no \"corrupted save\")", fd->cFileName);
}
static BOOL WINAPI Hook_FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd) {
    BOOL r = o_FindNextFileW(h, fd); wchar_t dir[MAX_PATH];
    if (!r || !fd || !Watched(h, dir)) return r;
    while (r && Hidden(fd, dir)) { Skipped(fd); r = o_FindNextFileW(h, fd); }
#ifdef SOR_DEV
    if (s_ftrace > 0) { InterlockedDecrement(&s_ftrace); Log("dev: saves listing gives \"%ls\"%s", r ? fd->cFileName : L"", r ? "" : " (the end)"); }
#endif
    return r;
}
static HANDLE WINAPI Hook_FindFirstFileW(LPCWSTR pat, LPWIN32_FIND_DATAW fd) {
    // a guest character in use: the game lists that character's folder instead of the player's own saves
    wchar_t mapped[MAX_PATH];
    if (s_profOn && pat && s_rootLen && !_wcsnicmp(pat, s_root, s_rootLen) && wcslen(pat) - s_rootLen + wcslen(s_prof) < MAX_PATH && FromGame(__builtin_return_address(0))) {
        _snwprintf(mapped, MAX_PATH, L"%ls%ls", s_prof, pat + s_rootLen); mapped[MAX_PATH - 1] = 0;
        static int shown = 0; if (shown++ < 6) Log("Saves: the game lists your guest character's saves (%ls)", mapped + wcslen(s_prof));
        pat = mapped;
        HANDLE h = o_FindFirstFileW(pat, fd);
        if (h == INVALID_HANDLE_VALUE || !fd) return h;
        Watch(h, true, pat); wchar_t dir[MAX_PATH]; Watched(h, dir);
        if (!Hidden(fd, dir)) return h;
        Skipped(fd);
        if (Hook_FindNextFileW(h, fd)) return h;
        DWORD e = GetLastError(); Watch(h, false); FindClose(h); SetLastError(e == ERROR_NO_MORE_FILES ? ERROR_FILE_NOT_FOUND : e);
        return INVALID_HANDLE_VALUE;
    }
    HANDLE h = o_FindFirstFileW(pat, fd);
    if (h == INVALID_HANDLE_VALUE || !fd || !pat || !s_rootLen || !cfg.fixSaveList || _wcsnicmp(pat, s_root, s_rootLen) || !FromGame(__builtin_return_address(0))) return h;
    // only the folder of one player's saves (Saves\<id>\...), not the Saves folder itself
    const wchar_t* rest = pat + s_rootLen; const wchar_t* sl = wcschr(rest, L'\\'); if (!sl) sl = wcschr(rest, L'/');
    if (!sl) return h;
#ifdef SOR_DEV
    static int shown = 0; if (shown++ < 4) Log("dev: the game lists its saves with \"%ls\"", pat);
#endif
    Watch(h, true, pat); wchar_t dir[MAX_PATH]; Watched(h, dir);
    FTRACE("list first", pat, fd->cFileName, 0);
    if (!Hidden(fd, dir)) return h;
    Skipped(fd);
    if (Hook_FindNextFileW(h, fd)) return h;
    DWORD e = GetLastError(); Watch(h, false); FindClose(h); SetLastError(e == ERROR_NO_MORE_FILES ? ERROR_FILE_NOT_FOUND : e);
    return INVALID_HANDLE_VALUE;
}
typedef BOOL (WINAPI *FindClose_t)(HANDLE); static FindClose_t o_FindClose;
static BOOL WINAPI Hook_FindClose(HANDLE h) { if (h && h != INVALID_HANDLE_VALUE && Watched(h)) Watch(h, false); return o_FindClose(h); }
#ifdef SOR_DEV
// Developer test: puts a Steam Cloud file (as Steam writes it) into the save folder, or takes it away again.
// Developer test: OldSaves somewhere else (another drive, as for a player whose game is not on the drive of their saves).
void DevOldSaves(const char* dir) {
    if (dir && *dir) { MultiByteToWideChar(CP_UTF8, 0, dir, -1, s_old, MAX_PATH); size_t l = wcslen(s_old); if (l && s_old[l - 1] != L'\\' && l + 1 < MAX_PATH) wcscat(s_old, L"\\"); MakeDirs(s_old); }
    Log("dev: OldSaves is now %ls", s_old);
}
// Developer test: the game writes a save twice in one second, then deletes it: it must stay. Uses a file of its own
// (Saves\sor_dev_test.save, outside every player's folder, so the game never lists it), removed again at the end.
void DevSaveTwiceTest() {
    wchar_t f[MAX_PATH], g[MAX_PATH]; _snwprintf(f, MAX_PATH, L"%lssor_dev_test.save", s_root); _snwprintf(g, MAX_PATH, L"\\\\?\\%ls", f);
    for (int i = 0; i < 2; i++) { HANDLE h = CreateFileW(f, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) { Log("dev: save twice test: could not write the test file (%lu)", GetLastError()); return; }
        DWORD w; WriteFile(h, "test", 4, &w, nullptr); CloseHandle(h); }
    BOOL r = DeleteFileW(g); bool there = GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES;
    Log("dev: save twice test: delete said %d, the file %s", r, there ? "is still there (right)" : "is gone (wrong)");
    if (there && o_DeleteFileW) o_DeleteFileW(f);
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%lssor_dev_test*.save", s_old); WIN32_FIND_DATAW fd; HANDLE h = o_FindFirstFileW ? o_FindFirstFileW(pat, &fd) : INVALID_HANDLE_VALUE; int n = 0;
    if (h != INVALID_HANDLE_VALUE) { do { wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls%ls", s_old, fd.cFileName); if (o_DeleteFileW && o_DeleteFileW(p)) n++; } while (o_FindNextFileW(h, &fd)); FindClose(h); }
    Log("dev: save twice test: test file and %d copy(ies) in OldSaves removed", n);
}
// Developer: puts every save from a test OldSaves folder (see DevOldSaves) back into the real OldSaves, then removes
// the test folders (only empty ones: RemoveDirectoryW never removes a folder with something in it).
void DevOldSavesBack(const char* from, const char* top) {
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    _snwprintf(s_old, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\OldSaves\\", mod);
    wchar_t src[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, from, -1, src, MAX_PATH); size_t l = wcslen(src); if (l && src[l - 1] != L'\\') wcscat(src, L"\\");
    wchar_t dirs[16][MAX_PATH]; int nd = 0, moved = 0; wcscpy(dirs[nd++], src);
    for (int i = 0; i < nd; i++) {
        wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", dirs[i]); WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) continue;
        do { if (fd.cFileName[0] == L'.') continue; wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls%ls", dirs[i], fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (nd < 16) _snwprintf(dirs[nd++], MAX_PATH, L"%ls\\", p); continue; }
            if (KeepOld(p, p + wcslen(src), true)) moved++; else Log("dev: %ls not moved back", p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (int i = nd - 1; i >= 0; i--) { wchar_t d[MAX_PATH]; wcscpy(d, dirs[i]); d[wcslen(d) - 1] = 0; RemoveDirectoryW(d); }
    if (top) { wchar_t t[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, top, -1, t, MAX_PATH); RemoveDirectoryW(t); }
    Log("dev: %d save(s) moved back to %ls; test folder %s", moved, s_old, GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES ? "removed" : "still there");
}
// Developer: a save in the save folder (its path below Saves\, e.g. 1638\Sunset_....save) moved into OldSaves.
void DevKeepOld(const char* rel) {
    wchar_t r[MAX_PATH], p[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, rel, -1, r, MAX_PATH); _snwprintf(p, MAX_PATH, L"%ls%ls", s_root, r);
    Log("dev: %ls %s", r, SaveRel(p) && KeepOld(p, SaveRel(p), true) ? "moved to OldSaves" : "not moved");
}
// Developer: a save kept in OldSaves (its path below OldSaves\, e.g. 1638\Sunset_....save) moved back into the save
// folder, as it was (only if no file of that name is there).
void DevOldBack(const char* rel) {
    wchar_t r[MAX_PATH], from[MAX_PATH], to[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, rel, -1, r, MAX_PATH);
    _snwprintf(from, MAX_PATH, L"%ls%ls", s_old, r); _snwprintf(to, MAX_PATH, L"%ls%ls", s_root, r);
    t_keeping++; BOOL ok = GetFileAttributesW(to) == INVALID_FILE_ATTRIBUTES && MoveFileExW(from, to, 0); DWORD e = GetLastError(); t_keeping--;
    Log("dev: %ls %s", r, ok ? "moved back from OldSaves into the save folder" : "not moved back");
    if (!ok) Log("dev: (error %lu)", e);
}
void DevCloudFile(bool make) {
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", s_root); WIN32_FIND_DATAW fd; HANDLE h = o_FindFirstFileW ? o_FindFirstFileW(pat, &fd) : FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) { Log("dev: no save folder"); return; }
    do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') {
        wchar_t f[MAX_PATH]; _snwprintf(f, MAX_PATH, L"%ls%ls\\steam_autocloud.vdf", s_root, fd.cFileName);
        if (make) { HANDLE o = CreateFileW(f, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (o != INVALID_HANDLE_VALUE) { const char t[] = "\"steam_autocloud.vdf\"\n{\n\t\"accountid\"\t\t\"1638\"\n}\n"; DWORD w; WriteFile(o, t, sizeof t - 1, &w, nullptr); CloseHandle(o); Log("dev: test file %ls made", f); }
            else Log("dev: test file %ls not made (%lu: one is there already?)", f, GetLastError()); }
        else { Log("dev: test file %ls %s", f, DeleteFileW(f) ? "removed" : "was not there"); } }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
#endif

// ------------------------------------------------------------ backups
static int CopyTree(const wchar_t* from, const wchar_t* to) {   // files copied
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", from);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) return 0;
    int n = 0; CreateDirectoryW(to, nullptr);
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        wchar_t a[MAX_PATH], b[MAX_PATH]; _snwprintf(a, MAX_PATH, L"%ls%ls", from, fd.cFileName); _snwprintf(b, MAX_PATH, L"%ls%ls", to, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { wcscat(a, L"\\"); wcscat(b, L"\\"); n += CopyTree(a, b); }
        else if (CopyFileW(a, b, FALSE)) n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h); return n;
}
static void RemoveTree(const wchar_t* dir) {    // only ever called on a backup folder the mod made
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls\\*", dir);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(p); else DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}
static int CmpW(const void* a, const void* b) { return wcscmp((const wchar_t*)a, (const wchar_t*)b); }
// A fingerprint of a folder's files (names, sizes and times), to tell whether the saves changed since the last backup.
static uint64_t TreePrint(const wchar_t* dir, uint64_t h = 1469598103934665603ull) {
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", dir);
    WIN32_FIND_DATAW fd; HANDLE f = FindFirstFileW(pat, &fd); if (f == INVALID_HANDLE_VALUE) return h;
    static wchar_t names[256][MAX_PATH / 2]; int k = 0;   // sorted, so the order Windows lists them in does not matter
    struct E { wchar_t n[MAX_PATH / 2]; uint64_t sz, t; bool dir; }; static E es[256]; k = 0;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..") || k >= 256) continue;
        wcsncpy(es[k].n, fd.cFileName, MAX_PATH / 2 - 1); es[k].n[MAX_PATH / 2 - 1] = 0; es[k].dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        es[k].sz = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; es[k].t = (((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime) / 20000000ull;   // 2 s, as FAT keeps it
        k++;
    } while (FindNextFileW(f, &fd));
    FindClose(f); (void)names;
    qsort(es, k, sizeof(E), [](const void* a, const void* b) { return _wcsicmp(((const E*)a)->n, ((const E*)b)->n); });
    E list[256]; memcpy(list, es, sizeof(E) * k);    // es is reused by the recursion
    for (int i = 0; i < k; i++) {
        for (const wchar_t* c = list[i].n; *c; c++) h = (h ^ (uint64_t)towlower(*c)) * 1099511628211ull;
        if (list[i].dir) { wchar_t sub[MAX_PATH]; _snwprintf(sub, MAX_PATH, L"%ls%ls\\", dir, list[i].n); h = TreePrint(sub, h ^ 0x9e37); }
        else { h = (h ^ list[i].sz) * 1099511628211ull; h = (h ^ list[i].t) * 1099511628211ull; }
    }
    return h;
}
// Before an old backup goes: any save in it that is nowhere else (the save folder, the newer backups, OldSaves) is
// copied to OldSaves.
static int KeepUniqueSaves(const wchar_t* dir, const wchar_t* rel, const wchar_t* base, wchar_t (*keep)[32], int nKeep) {
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls%ls*", dir, rel);
    WIN32_FIND_DATAW fd; HANDLE f = FindFirstFileW(pat, &fd); if (f == INVALID_HANDLE_VALUE) return 0;
    int n = 0;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        wchar_t r[MAX_PATH]; _snwprintf(r, MAX_PATH, L"%ls%ls", rel, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { wcscat(r, L"\\"); n += KeepUniqueSaves(dir, r, base, keep, nKeep); continue; }
        if (!IsSaveName(fd.cFileName) || IsPrefs(fd.cFileName)) continue;
        wchar_t p[MAX_PATH]; bool found = false;
        _snwprintf(p, MAX_PATH, L"%ls%ls", s_root, r); found = GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
        for (int i = 0; !found && i < nKeep; i++) { _snwprintf(p, MAX_PATH, L"%ls%ls\\%ls", base, keep[i], r); found = GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
        if (!found) { _snwprintf(p, MAX_PATH, L"%ls%ls", s_old, r); found = GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
        if (!found) { wchar_t src[MAX_PATH]; _snwprintf(src, MAX_PATH, L"%ls%ls", dir, r); if (KeepOld(src, r, false)) n++; }
    } while (FindNextFileW(f, &fd));
    FindClose(f); return n;
}
// OldSaves keeps the last 500 saves (about 75 MB); older ones go, oldest first.
static void PruneOld() {
    static volatile LONG busy = 0; if (InterlockedExchange(&busy, 1)) return;
    struct F { wchar_t p[MAX_PATH]; FILETIME t; }; static F fs[1200]; int k = 0;
    wchar_t stack[16][MAX_PATH]; int sp = 0; wcscpy(stack[sp++], s_old);
    while (sp && k < 1200) {
        wchar_t dir[MAX_PATH]; wcscpy(dir, stack[--sp]); wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", dir);
        WIN32_FIND_DATAW fd; HANDLE f = FindFirstFileW(pat, &fd); if (f == INVALID_HANDLE_VALUE) continue;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (sp < 16) _snwprintf(stack[sp++], MAX_PATH, L"%ls%ls\\", dir, fd.cFileName); }
            else if (IsSaveName(fd.cFileName) && k < 1200) { _snwprintf(fs[k].p, MAX_PATH, L"%ls%ls", dir, fd.cFileName); fs[k].t = fd.ftLastWriteTime; k++; }
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    if (k > 500) {
        qsort(fs, k, sizeof(F), [](const void* a, const void* b) -> int { return (int)CompareFileTime(&((const F*)a)->t, &((const F*)b)->t); });
        for (int i = 0; i < k - 500; i++) DeleteFileW(fs[i].p);
        Log("Saves: OldSaves keeps the last 500 saves: %d older one(s) removed", k - 500);
    }
    InterlockedExchange(&busy, 0);
}
static DWORD WINAPI BackupThread(void*) {
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    wchar_t base[MAX_PATH]; _snwprintf(base, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\SaveBackups", mod);
#ifdef SOR_DEV
    extern bool TestSavesOn(); if (TestSavesOn()) _snwprintf(base, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\TestSaves\\SaveBackups %d", mod, g_instance);   // a test copy's own
#endif
    MakeDirs(base); wcscat(base, L"\\"); MakeDirs(base);
    static wchar_t names[256][32]; int k = 0; wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", base);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) { do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] == L'2' && wcslen(fd.cFileName) < 32 && k < 256) wcscpy(names[k++], fd.cFileName); } while (FindNextFileW(h, &fd)); FindClose(h); }
    qsort(names, k, sizeof names[0], CmpW);
    // a new backup only when the saves changed since the newest one, so starting the game again and again does not
    // push the older backups out
    bool same = false;
    if (k) { wchar_t last[MAX_PATH]; _snwprintf(last, MAX_PATH, L"%ls%ls\\", base, names[k - 1]); same = TreePrint(last) == TreePrint(s_root); }
    if (same) Log("Saves: unchanged since the last backup (SunsetOverdriveReborn\\SaveBackups\\%ls)", names[k - 1]);
    else {
        SYSTEMTIME t; GetLocalTime(&t);
        wchar_t dst[MAX_PATH]; _snwprintf(dst, MAX_PATH, L"%ls%04u-%02u-%02u_%02u-%02u-%02u\\", base, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        int n = CopyTree(s_root, dst);
        if (n) { Log("Saves: %d file(s) backed up to SunsetOverdriveReborn\\SaveBackups\\%04u-%02u-%02u_%02u-%02u-%02u", n, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
                 if (k < 256) _snwprintf(names[k++], 32, L"%04u-%02u-%02u_%02u-%02u-%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); }
        else { dst[wcslen(dst) - 1] = 0; RemoveDirectoryW(dst); }
    }
    // keep the last 10; a save that is only in a backup about to go is kept in OldSaves first
    for (int i = 0; i + 10 < k; i++) {
        wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls%ls\\", base, names[i]);
        int kept = KeepUniqueSaves(p, L"", base, names + (k - 10), 10);
        if (kept) Log("Saves: %d save(s) found only in the old backup %ls kept in OldSaves", kept, names[i]);
        p[wcslen(p) - 1] = 0; RemoveTree(p);
    }
    return 0;
}

void InstallSaves() {
    struct Later { ~Later() { extern void GuestStartup(); GuestStartup(); } } later;    // a new guest character's restart (guest.cpp), once the folders are known
    wchar_t la[MAX_PATH];   // the game asks Windows for the local application data folder (CSIDL_LOCAL_APPDATA)
    extern const wchar_t* SplitAppData(); const wchar_t* split = SplitAppData();
    if (split) { _snwprintf(s_root, MAX_PATH, L"%ls\\Sunset\\Saves\\", split); s_rootLen = wcslen(s_root); }
    else if (GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) { _snwprintf(s_root, MAX_PATH, L"%ls\\Sunset\\Saves\\", la); s_rootLen = wcslen(s_root); }
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    extern bool TestSavesOn();
    if (split && TestSavesOn()) _snwprintf(s_sess, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\TestSaves\\Sessions %d\\", mod, g_instance);
    else _snwprintf(s_sess, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\Sessions\\Copy %d\\", mod, g_instance);
    if (split && TestSavesOn()) _snwprintf(s_old, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\TestSaves\\OldSaves %d\\", mod, g_instance);   // developer test copies
    else if (split) _snwprintf(s_old, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\OldSaves\\Split screen copy %d\\", mod, g_instance);
    else _snwprintf(s_old, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\OldSaves\\", mod);
    if (!s_rootLen) { Log("Saves: the save folder was not found"); return; }
    const char* kb = GetModuleHandleA("kernelbase.dll") ? "kernelbase.dll" : "kernel32.dll";
    HookExport(kb, "CreateFileW", (void*)Hook_CreateFileW, (void**)&o_CreateFileW);
    HookExport(kb, "DeleteFileW", (void*)Hook_DeleteFileW, (void**)&o_DeleteFileW);
    if (!HookExport(kb, "MoveFileExW", (void*)Hook_MoveFileExW, (void**)&o_MoveFileExW)) HookExport("kernel32.dll", "MoveFileExW", (void*)Hook_MoveFileExW, (void**)&o_MoveFileExW);
    if (!GetProcAddress(GetModuleHandleA(kb), "ReplaceFileW") || !HookExport(kb, "ReplaceFileW", (void*)Hook_ReplaceFileW, (void**)&o_ReplaceFileW))
        HookExport("kernel32.dll", "ReplaceFileW", (void*)Hook_ReplaceFileW, (void**)&o_ReplaceFileW);
    HookExport(kb, "FindFirstFileW", (void*)Hook_FindFirstFileW, (void**)&o_FindFirstFileW);
    HookExport(kb, "GetFileAttributesW", (void*)Hook_GetFileAttributesW, (void**)&o_GetFileAttributesW);
    HookExport(kb, "GetFileAttributesExW", (void*)Hook_GetFileAttributesExW, (void**)&o_GetFileAttributesExW);
    HookExport(kb, "FindNextFileW", (void*)Hook_FindNextFileW, (void**)&o_FindNextFileW);
    HookExport(kb, "FindClose", (void*)Hook_FindClose, (void**)&o_FindClose);
#ifdef SOR_DEV
    HookExport(kb, "WriteFile", (void*)Hook_WriteFile, (void**)&o_WriteFile);
#endif
    SessionLeftover(false);
    if (g_instance == 1) CloseHandle(CreateThread(nullptr, 0, BackupThread, nullptr, 0, nullptr));     // (a developer build's test copy backs up its test saves)
}
#ifdef SOR_DEV
void DevBackupNow() { Log("dev: backup as at the game's start"); CloseHandle(CreateThread(nullptr, 0, BackupThread, nullptr, 0, nullptr)); }
#endif

// How many saves the title screen can show (every .save but the settings, in the save folder's account folders).
static int CountIn(const wchar_t* root);
int SavesCount() {
    if (!s_rootLen) return -1;
    return CountIn(s_profOn ? s_prof : s_root);
}
static int CountIn(const wchar_t* s_root) {
    int n = 0; wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", s_root);
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d); if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue;
        wchar_t p2[MAX_PATH]; _snwprintf(p2, MAX_PATH, L"%ls%ls\\*.save", s_root, d.cFileName);
        WIN32_FIND_DATAW e; HANDLE g = FindFirstFileW(p2, &e); if (g == INVALID_HANDLE_VALUE) continue;
        do if (!(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !IsPrefs(e.cFileName)) n++; while (FindNextFileW(g, &e));
        FindClose(g);
    } while (FindNextFileW(h, &d));
    FindClose(h); return n;
}

// ------------------------------------------------------------ guest characters (guest.cpp)
bool SavesProfileOn() { return s_profOn != 0; }
const wchar_t* SavesProfileDir() { return s_profOn ? s_prof : L""; }
// dir: the character's folder (with or without the trailing backslash), or null to stop using it.
void SavesSetProfile(const wchar_t* dir) {
    if (!dir || !*dir) { if (InterlockedExchange(&s_profOn, 0)) { InterlockedExchange(&s_afterProfile, 1); Log("Saves: your multiplayer character is put away: the game sees your own saves again"); } return; }
    if (s_profOn && !_wcsicmp(dir, s_prof)) return;
    InterlockedExchange(&s_profOn, 0);
    _snwprintf(s_prof, MAX_PATH - 1, L"%ls", dir); size_t l = wcslen(s_prof); if (l && s_prof[l - 1] != L'\\') wcscat(s_prof, L"\\");
    MakeDirs(s_prof);
    InterlockedExchange(&s_profOn, 1);
    Log("Saves: your multiplayer character is in use (%ls): the game sees only its saves, your story saves are left alone", s_prof);
}
// Saves the character has (its folder must be in use).
int SavesProfileCount() { return s_profOn ? CountIn(s_prof) : 0; }
// The player's own (story) saves, whatever folder is in use.
int SavesOwnCount() { return s_rootLen ? CountIn(s_root) : 0; }
// The guest character starts as a copy of the player's own newest save (their look, weapons, amps and the rest).
// The player's own save is only read.
bool SavesCopyOwnNewest() {
    if (!s_profOn || !s_rootLen) return false;
    wchar_t best[MAX_PATH] = L"", rel[MAX_PATH] = L""; FILETIME bt = {}; wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", s_root);
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(pat, &d); if (h == INVALID_HANDLE_VALUE) return false;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue;
        wchar_t p2[MAX_PATH]; _snwprintf(p2, MAX_PATH, L"%ls%ls\\*.save", s_root, d.cFileName);
        WIN32_FIND_DATAW e; HANDLE g = FindFirstFileW(p2, &e); if (g == INVALID_HANDLE_VALUE) continue;
        do if (!(e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !IsPrefs(e.cFileName) && CompareFileTime(&e.ftLastWriteTime, &bt) > 0) {
            bt = e.ftLastWriteTime; _snwprintf(best, MAX_PATH, L"%ls%ls\\%ls", s_root, d.cFileName, e.cFileName); _snwprintf(rel, MAX_PATH, L"%ls\\%ls", d.cFileName, e.cFileName); }
        while (FindNextFileW(g, &e));
        FindClose(g);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    if (!*best) return false;
    wchar_t to[MAX_PATH]; _snwprintf(to, MAX_PATH, L"%ls%ls", s_prof, rel); MakeDirs(to);
    t_keeping++; BOOL ok = CopyFileW(best, to, TRUE); t_keeping--;
    Log("Saves: your guest character %s a copy of your own newest save (%ls)", ok ? "starts as" : "could not start as", rel);
    return ok != FALSE;
}
