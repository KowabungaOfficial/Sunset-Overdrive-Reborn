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

bool SavesGuest() { return s_isGuest != 0; }
void SavesSetGuest(bool on) {
    if (InterlockedExchange(&s_isGuest, on ? 1 : 0) != (on ? 1 : 0))
        Log(on ? "Saves: you are a guest in a friend's game: the game's saves now go to GuestSaves, your own are left alone"
               : "Saves: back to your own game: saves go to your own save folder again");
}

static void MakeDirs(const wchar_t* path) {     // every folder in path up to its last backslash
    wchar_t p[MAX_PATH]; wcsncpy(p, path, MAX_PATH - 1); p[MAX_PATH - 1] = 0;
    for (wchar_t* s = p + 3; *s; s++) if (*s == L'\\') { *s = 0; CreateDirectoryW(p, nullptr); *s = L'\\'; }
}
// A path inside the save folder -> the same path inside GuestSaves (false when it is not a save path).
static bool GuestPath(const wchar_t* in, wchar_t* out) {
    if (!in || !s_rootLen || _wcsnicmp(in, s_root, s_rootLen)) return false;
    _snwprintf(out, MAX_PATH, L"%ls%ls", s_guest, in + s_rootLen); out[MAX_PATH - 1] = 0;
    return true;
}

typedef HANDLE (WINAPI *CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *DeleteFileW_t)(LPCWSTR);
typedef BOOL (WINAPI *MoveFileExW_t)(LPCWSTR, LPCWSTR, DWORD);
typedef BOOL (WINAPI *ReplaceFileW_t)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, LPVOID, LPVOID);
static CreateFileW_t o_CreateFileW; static DeleteFileW_t o_DeleteFileW; static MoveFileExW_t o_MoveFileExW; static ReplaceFileW_t o_ReplaceFileW;

static HANDLE WINAPI Hook_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
    wchar_t g[MAX_PATH];
    if (s_isGuest && GuestPath(name, g)) {
        bool writes = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE)) || disp == CREATE_ALWAYS || disp == CREATE_NEW || disp == TRUNCATE_EXISTING;
        if (writes || GetFileAttributesW(g) != INVALID_FILE_ATTRIBUTES) {   // reads go to the guest copy once there is one
            if (writes) MakeDirs(g);
            static int shown = 0; if (writes && shown++ < 20) Log("Saves: guest save written to GuestSaves (%ls)", name + s_rootLen);
            return o_CreateFileW(g, access, share, sa, disp, flags, tmpl);
        }
    }
    return o_CreateFileW(name, access, share, sa, disp, flags, tmpl);
}
static BOOL WINAPI Hook_DeleteFileW(LPCWSTR name) {
    wchar_t g[MAX_PATH];
    if (s_isGuest && GuestPath(name, g)) { Log("Saves: the game deleted a save while you were a guest: only the GuestSaves copy was removed (%ls)", name + s_rootLen); o_DeleteFileW(g); return TRUE; }
    return o_DeleteFileW(name);
}
static BOOL WINAPI Hook_MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD fl) {
    wchar_t a[MAX_PATH], b[MAX_PATH];
    if (s_isGuest && (GuestPath(from, a) || GuestPath(to, b))) {
        const wchar_t* f = GuestPath(from, a) ? a : from; const wchar_t* t = to && GuestPath(to, b) ? b : to;
        if (t) MakeDirs(t);
        return o_MoveFileExW(f, t, fl);
    }
    return o_MoveFileExW(from, to, fl);
}
static BOOL WINAPI Hook_ReplaceFileW(LPCWSTR repl, LPCWSTR with, LPCWSTR backup, DWORD fl, LPVOID e, LPVOID r) {
    wchar_t a[MAX_PATH], b[MAX_PATH], c[MAX_PATH];
    if (s_isGuest && (GuestPath(repl, a) || GuestPath(with, b))) {
        const wchar_t* x = GuestPath(repl, a) ? a : repl; const wchar_t* y = GuestPath(with, b) ? b : with; const wchar_t* z = backup && GuestPath(backup, c) ? c : backup;
        MakeDirs(x);
        return o_ReplaceFileW(x, y, z, fl, e, r);
    }
    return o_ReplaceFileW(repl, with, backup, fl, e, r);
}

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
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) { _snwprintf(s_root, MAX_PATH, L"%ls\\Sunset\\Saves\\", la); s_rootLen = wcslen(s_root); }
    wchar_t mod[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, ModDir(), -1, mod, MAX_PATH);
    _snwprintf(s_guest, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\GuestSaves\\", mod);
    if (!s_rootLen) { Log("Saves: the save folder was not found"); return; }
    const char* kb = GetModuleHandleA("kernelbase.dll") ? "kernelbase.dll" : "kernel32.dll";
    HookExport(kb, "CreateFileW", (void*)Hook_CreateFileW, (void**)&o_CreateFileW);
    HookExport(kb, "DeleteFileW", (void*)Hook_DeleteFileW, (void**)&o_DeleteFileW);
    if (!HookExport(kb, "MoveFileExW", (void*)Hook_MoveFileExW, (void**)&o_MoveFileExW)) HookExport("kernel32.dll", "MoveFileExW", (void*)Hook_MoveFileExW, (void**)&o_MoveFileExW);
    if (!GetProcAddress(GetModuleHandleA(kb), "ReplaceFileW") || !HookExport(kb, "ReplaceFileW", (void*)Hook_ReplaceFileW, (void**)&o_ReplaceFileW))
        HookExport("kernel32.dll", "ReplaceFileW", (void*)Hook_ReplaceFileW, (void**)&o_ReplaceFileW);
    if (g_instance == 1) CloseHandle(CreateThread(nullptr, 0, BackupThread, nullptr, 0, nullptr));
}
