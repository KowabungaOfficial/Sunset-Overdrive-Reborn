// Save safety.
//
// 1. A backup of the game's saves (%LOCALAPPDATA%\Sunset\Saves) every time the game starts, in
//    SunsetOverdriveReborn\SaveBackups\<date and time>\, the last 10 kept.
// 2. A player who joins someone else's game is a guest in the host's world, and the game would save that world over the
//    guest's own story. While a guest, every save the game writes, renames or deletes goes to
//    SunsetOverdriveReborn\GuestSaves\ instead, so the guest's own progress is never touched.
#include "common.h"

static wchar_t s_root[MAX_PATH];    // the game's Saves folder under AppData Local, with the trailing backslash
static size_t s_rootLen = 0;
static wchar_t s_guest[MAX_PATH];   // the GuestSaves folder in the mod folder, with the trailing backslash
static volatile LONG s_isGuest = 0;
static wchar_t s_chaosDir[MAX_PATH];  // ChaosSquadSaves\Copy N in the mod folder, with the trailing backslash
static volatile LONG s_chaos = 0;     // a Chaos Squad match is on: its saves go to s_chaosDir

bool SavesGuest() { return s_isGuest != 0; }
bool SplitGuest();
void SavesSetGuest(bool on) {
    if (SplitGuest()) return;     // split screen: this copy's saves are its own already
    if (InterlockedExchange(&s_isGuest, on ? 1 : 0) != (on ? 1 : 0))
        Log(on ? "Saves: you are a guest in a friend's game: the game's saves now go to GuestSaves, your own are left alone"
               : "Saves: back to your own game: saves go to your own save folder again");
}

static void MakeDirs(const wchar_t* path) {     // every folder in path up to its last backslash
    wchar_t p[MAX_PATH]; wcsncpy(p, path, MAX_PATH - 1); p[MAX_PATH - 1] = 0;
    for (wchar_t* s = p + 3; *s; s++) if (*s == L'\\') { *s = 0; CreateDirectoryW(p, nullptr); *s = L'\\'; }
}
// A path inside the save folder -> the same path inside GuestSaves (false when it is not a save path).
// The game names a save file two ways: a plain path (writing) and one with the long path prefix \\?\ (deleting an old
// autosave, through 0x1e4f1b0), sometimes with forward slashes. Both are matched, so neither reaches the real file.
static bool GuestPath(const wchar_t* in, wchar_t* out) {
    if (!in || !s_rootLen) return false;
    if (in[0] == L'\\' && in[1] == L'\\' && (in[2] == L'?' || in[2] == L'.') && in[3] == L'\\') in += 4;
    size_t n = wcslen(in); if (n <= s_rootLen || n >= MAX_PATH) return false;
    for (size_t i = 0; i < s_rootLen; i++) {
        wchar_t a = in[i] == L'/' ? L'\\' : in[i], b = s_root[i];
        if (towlower(a) != towlower(b)) return false;
    }
    _snwprintf(out, MAX_PATH, L"%ls%ls", s_isGuest ? s_guest : s_chaosDir, in + s_rootLen); out[MAX_PATH - 1] = 0;
    for (wchar_t* c = out; *c; c++) if (*c == L'/') *c = L'\\';
    return true;
}
// A Chaos Squad match (src/chaos.cpp): the game saves the match's world like a story world, so while one is on its saves
// go to ChaosSquadSaves and the player's story save is never changed by it.
void SavesSetChaos(bool on) {
    if (InterlockedExchange(&s_chaos, on ? 1 : 0) != (on ? 1 : 0))
        Log(on ? "Saves: a Chaos Squad match: the game's saves now go to ChaosSquadSaves, your story saves are left alone"
               : "Saves: the Chaos Squad match is over: saves go to your own save folder again");
}

typedef HANDLE (WINAPI *CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *DeleteFileW_t)(LPCWSTR);
typedef BOOL (WINAPI *MoveFileExW_t)(LPCWSTR, LPCWSTR, DWORD);
typedef BOOL (WINAPI *ReplaceFileW_t)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, LPVOID, LPVOID);
static CreateFileW_t o_CreateFileW; static DeleteFileW_t o_DeleteFileW; static MoveFileExW_t o_MoveFileExW; static ReplaceFileW_t o_ReplaceFileW;

static HANDLE WINAPI Hook_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
    wchar_t g[MAX_PATH];
    if ((s_isGuest || s_chaos) && GuestPath(name, g)) {
        bool writes = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE)) || disp == CREATE_ALWAYS || disp == CREATE_NEW || disp == TRUNCATE_EXISTING;
        if (writes || GetFileAttributesW(g) != INVALID_FILE_ATTRIBUTES) {   // reads go to the guest copy once there is one
            if (writes) MakeDirs(g);
            static int shown = 0; if (writes && shown++ < 20) Log("Saves: save written to %ls (%ls)", s_isGuest ? L"GuestSaves" : L"ChaosSquadSaves", g + wcslen(s_isGuest ? s_guest : s_chaosDir));
            return o_CreateFileW(g, access, share, sa, disp, flags, tmpl);
        }
    }
    return o_CreateFileW(name, access, share, sa, disp, flags, tmpl);
}
static BOOL WINAPI Hook_DeleteFileW(LPCWSTR name) {
    wchar_t g[MAX_PATH];
    if ((s_isGuest || s_chaos) && GuestPath(name, g)) { Log("Saves: the game deleted a save while you were a guest or in a Chaos Squad match: only the copy in %ls was removed (%ls)", s_isGuest ? L"GuestSaves" : L"ChaosSquadSaves", g + wcslen(s_isGuest ? s_guest : s_chaosDir)); o_DeleteFileW(g); return TRUE; }
    if (GuestPath(name, g)) { static int shown = 0; if (shown++ < 20) Log("Saves: the game deleted %ls from the save folder", g + wcslen(s_isGuest ? s_guest : s_chaosDir)); }
    return o_DeleteFileW(name);
}
static BOOL WINAPI Hook_MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD fl) {
    wchar_t a[MAX_PATH], b[MAX_PATH];
    if ((s_isGuest || s_chaos) && (GuestPath(from, a) || GuestPath(to, b))) {
        const wchar_t* f = GuestPath(from, a) ? a : from; const wchar_t* t = to && GuestPath(to, b) ? b : to;
        if (t) MakeDirs(t);
        return o_MoveFileExW(f, t, fl);
    }
    return o_MoveFileExW(from, to, fl);
}
static BOOL WINAPI Hook_ReplaceFileW(LPCWSTR repl, LPCWSTR with, LPCWSTR backup, DWORD fl, LPVOID e, LPVOID r) {
    wchar_t a[MAX_PATH], b[MAX_PATH], c[MAX_PATH];
    if ((s_isGuest || s_chaos) && (GuestPath(repl, a) || GuestPath(with, b))) {
        const wchar_t* x = GuestPath(repl, a) ? a : repl; const wchar_t* y = GuestPath(with, b) ? b : with; const wchar_t* z = backup && GuestPath(backup, c) ? c : backup;
        MakeDirs(x);
        return o_ReplaceFileW(x, y, z, fl, e, r);
    }
    return o_ReplaceFileW(repl, with, backup, fl, e, r);
}

// ------------------------------------------------------------ only saves in the save list
// The game lists every file in its save folder and takes each one for a save. Steam Cloud puts steam_autocloud.vdf
// there (other tools leave desktop.ini, thumbnails and the like): the game cannot read it, shows "corrupted save" at
// every start, gives it a save slot, and crashes when that slot is picked or deleted in the save / load menu. The game
// now sees only its own .save files in that folder (nothing is moved or deleted).
static bool IsSaveName(const wchar_t* n) {
    size_t l = wcslen(n); return l > 5 && !_wcsicmp(n + l - 5, L".save");
}
static bool Hidden(const WIN32_FIND_DATAW* fd) { return !(fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !IsSaveName(fd->cFileName); }
typedef HANDLE (WINAPI *FindFirstFileW_t)(LPCWSTR, LPWIN32_FIND_DATAW); typedef BOOL (WINAPI *FindNextFileW_t)(HANDLE, LPWIN32_FIND_DATAW);
static FindFirstFileW_t o_FindFirstFileW; static FindNextFileW_t o_FindNextFileW;
static SRWLOCK s_findLock = SRWLOCK_INIT; static HANDLE s_finds[16]; static volatile LONG s_hiddenCount = 0;
static bool Watched(HANDLE h) { AcquireSRWLockShared(&s_findLock); bool r = false; for (HANDLE x : s_finds) if (x && x == h) r = true; ReleaseSRWLockShared(&s_findLock); return r; }
static void Watch(HANDLE h, bool on) {
    AcquireSRWLockExclusive(&s_findLock);
    for (HANDLE& x : s_finds) if (on ? !x : x == h) { x = on ? h : nullptr; break; }
    ReleaseSRWLockExclusive(&s_findLock);
}
static void Skipped(const wchar_t* name) {
    LONG n = InterlockedIncrement(&s_hiddenCount);
    if (n <= 8) Log("Saves: \"%ls\" in the save folder is not a save: kept out of the game's save list (no \"corrupted save\")", name);
}
static BOOL WINAPI Hook_FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd) {
    BOOL r = o_FindNextFileW(h, fd);
    if (!r || !fd || !Watched(h)) return r;
    while (r && Hidden(fd)) { Skipped(fd->cFileName); r = o_FindNextFileW(h, fd); }
    return r;
}
static HANDLE WINAPI Hook_FindFirstFileW(LPCWSTR pat, LPWIN32_FIND_DATAW fd) {
    HANDLE h = o_FindFirstFileW(pat, fd);
    if (h == INVALID_HANDLE_VALUE || !fd || !pat || !s_rootLen || !cfg.fixSaveList || _wcsnicmp(pat, s_root, s_rootLen) || !FromGame(__builtin_return_address(0))) return h;
    // only the folder of one player's saves (Saves\<id>\...), not the Saves folder itself
    const wchar_t* rest = pat + s_rootLen; const wchar_t* sl = wcschr(rest, L'\\'); if (!sl) sl = wcschr(rest, L'/');
    if (!sl) return h;
#ifdef SOR_DEV
    static int shown = 0; if (shown++ < 4) Log("dev: the game lists its saves with \"%ls\"", pat);
#endif
    Watch(h, true);
    if (!Hidden(fd)) return h;
    Skipped(fd->cFileName);
    if (Hook_FindNextFileW(h, fd)) return h;
    DWORD e = GetLastError(); Watch(h, false); FindClose(h); SetLastError(e == ERROR_NO_MORE_FILES ? ERROR_FILE_NOT_FOUND : e);
    return INVALID_HANDLE_VALUE;
}
typedef BOOL (WINAPI *FindClose_t)(HANDLE); static FindClose_t o_FindClose;
static BOOL WINAPI Hook_FindClose(HANDLE h) { if (h && h != INVALID_HANDLE_VALUE && Watched(h)) Watch(h, false); return o_FindClose(h); }
#ifdef SOR_DEV
// Developer test: puts a Steam Cloud file (as Steam writes it) into the save folder, or takes it away again.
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
static DWORD WINAPI BackupThread(void*) {
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    wchar_t base[MAX_PATH]; _snwprintf(base, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\SaveBackups", mod); MakeDirs(base); wcscat(base, L"\\"); MakeDirs(base);
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t dst[MAX_PATH]; _snwprintf(dst, MAX_PATH, L"%ls%04u-%02u-%02u_%02u-%02u-%02u\\", base, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    int n = CopyTree(s_root, dst);
    if (n) Log("Saves: %d file(s) backed up to SunsetOverdriveReborn\\SaveBackups\\%04u-%02u-%02u_%02u-%02u-%02u", n, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    else { dst[wcslen(dst) - 1] = 0; RemoveDirectoryW(dst); }
    // keep the last 10
    static wchar_t names[64][32]; int k = 0; wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls*", base);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) { do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] == L'2' && wcslen(fd.cFileName) < 32 && k < 64) wcscpy(names[k++], fd.cFileName); } while (FindNextFileW(h, &fd)); FindClose(h); }
    qsort(names, k, sizeof names[0], CmpW);
    for (int i = 0; i + 10 < k; i++) { wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls%ls", base, names[i]); RemoveTree(p); }
    return 0;
}

void InstallSaves() {
    wchar_t la[MAX_PATH];   // the game asks Windows for the local application data folder (CSIDL_LOCAL_APPDATA)
    extern const wchar_t* SplitAppData(); const wchar_t* split = SplitAppData();
    if (split) { _snwprintf(s_root, MAX_PATH, L"%ls\\Sunset\\Saves\\", split); s_rootLen = wcslen(s_root); }
    else if (GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) { _snwprintf(s_root, MAX_PATH, L"%ls\\Sunset\\Saves\\", la); s_rootLen = wcslen(s_root); }
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    _snwprintf(s_guest, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\GuestSaves\\", mod);
    _snwprintf(s_chaosDir, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\ChaosSquadSaves\\Copy %d\\", mod, g_instance);
    if (!s_rootLen) { Log("Saves: the save folder was not found"); return; }
    const char* kb = GetModuleHandleA("kernelbase.dll") ? "kernelbase.dll" : "kernel32.dll";
    HookExport(kb, "CreateFileW", (void*)Hook_CreateFileW, (void**)&o_CreateFileW);
    HookExport(kb, "DeleteFileW", (void*)Hook_DeleteFileW, (void**)&o_DeleteFileW);
    if (!HookExport(kb, "MoveFileExW", (void*)Hook_MoveFileExW, (void**)&o_MoveFileExW)) HookExport("kernel32.dll", "MoveFileExW", (void*)Hook_MoveFileExW, (void**)&o_MoveFileExW);
    if (!GetProcAddress(GetModuleHandleA(kb), "ReplaceFileW") || !HookExport(kb, "ReplaceFileW", (void*)Hook_ReplaceFileW, (void**)&o_ReplaceFileW))
        HookExport("kernel32.dll", "ReplaceFileW", (void*)Hook_ReplaceFileW, (void**)&o_ReplaceFileW);
    HookExport(kb, "FindFirstFileW", (void*)Hook_FindFirstFileW, (void**)&o_FindFirstFileW);
    HookExport(kb, "FindNextFileW", (void*)Hook_FindNextFileW, (void**)&o_FindNextFileW);
    HookExport(kb, "FindClose", (void*)Hook_FindClose, (void**)&o_FindClose);
    if (g_instance == 1) CloseHandle(CreateThread(nullptr, 0, BackupThread, nullptr, 0, nullptr));
}
