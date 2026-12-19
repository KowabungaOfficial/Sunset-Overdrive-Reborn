// New versions of the mod from GitHub, as Decksplash Revived does it. A few seconds after the game starts, the mod reads
// the list of releases of KowabungaOfficial/Sunset-Overdrive-Reborn (GitHub's API; when that can't be reached or says no
// - it allows 60 questions an hour per internet address - the release pages instead) and takes the newest version that
// has the mod's zip, Sunset-Overdrive-Reborn-<version>.zip. When that is newer than this one, a box asks:
//      A NEW VERSION OF SUNSET OVERDRIVE REBORN      2.04  -->  2.05      [ YES ]  [ NO ]  [ NEVER SHOW AGAIN ]
// Yes downloads the zip, puts its files in place and restarts the game (a file in use, such as the mod itself or DXVK, is
// renamed out of the way first: Windows lets a loaded DLL be renamed, not overwritten; the renamed copies are deleted at
// the next start). No: nothing until the next start. Never show again: Update Notices off (Options > Gameplay > Update
// Notices, or F10 > General, turns them back on). No internet at start: tried again after 1, 5 and 15 minutes.
// Controller (D-pad, A, B), keyboard (arrows, Enter, Esc) and mouse all work in the box.
#include "common.h"
#include <winhttp.h>
#include <string>
#include <vector>

static const wchar_t* kRepo = L"KowabungaOfficial/Sunset-Overdrive-Reborn";
static const char* kZipPrefix = "Sunset-Overdrive-Reborn-";
enum { kIdle, kAsk, kDownloading, kInstalling, kFailed, kDone, kWaiting };     // kWaiting: found, asked once the main menu is up
static volatile LONG s_state = kIdle;
static char s_newVer[32] = "", s_zipUrl[512] = "", s_error[160] = "";
static volatile LONG s_progress = 0;     // download, percent
static volatile LONG s_httpCode = 0;     // the last answer that was not "OK" (0: no answer at all)
static int s_sel = 0;                    // 0 yes, 1 no, 2 never
static float s_btn[3][4];                // the buttons on screen (x0, y0, x1, y1), for the mouse

// ---- HTTPS (WinHTTP)
static bool Get(const char* url, std::string* out, bool follow, std::string* location = nullptr, volatile LONG* pct = nullptr) {
    wchar_t w[1024]; MultiByteToWideChar(CP_UTF8, 0, url, -1, w, 1024);
    URL_COMPONENTS u = { sizeof u }; wchar_t host[256], path[1024]; u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(w, 0, 0, &u)) return false;
    wchar_t ua[64]; _snwprintf(ua, 64, L"SunsetOverdriveReborn/%hs", SOR_VERSION);
    HINTERNET s = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0); if (!s) return false;
    DWORD auto_ = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY; WinHttpSetOption(s, WINHTTP_OPTION_PROXY, &auto_, 0);    // (Windows 8.1+: the system's proxy; ignored elsewhere)
    WinHttpSetTimeouts(s, 15000, 15000, 30000, 60000);
    bool ok = false;
    if (HINTERNET c = WinHttpConnect(s, host, u.nPort, 0)) {
        if (HINTERNET r = WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)) {
            if (!follow) { DWORD f = WINHTTP_DISABLE_REDIRECTS; WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &f, sizeof f); }
            bool api = strstr(url, "://api.github.com/") != nullptr;
            if (WinHttpSendRequest(r, api ? L"Accept: application/vnd.github+json\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS, api ? (DWORD)-1L : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
                DWORD code = 0, sz = sizeof code; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
                if (location && code >= 300 && code < 400) {
                    wchar_t loc[1024]; DWORD ls = sizeof loc;
                    if (WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &ls, WINHTTP_NO_HEADER_INDEX)) { char b[1024]; WideCharToMultiByte(CP_UTF8, 0, loc, -1, b, sizeof b, nullptr, nullptr); *location = b; ok = true; }
                } else if (code == 200) {
                    DWORD total = 0; sz = sizeof total; WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &total, &sz, WINHTTP_NO_HEADER_INDEX);
                    if (total) out->reserve(total);
                    ok = true; char buf[65536];
                    for (;;) { DWORD n = 0; if (!WinHttpReadData(r, buf, sizeof buf, &n)) { ok = false; break; } if (!n) break; out->append(buf, n);
                        if (pct && total) InterlockedExchange(pct, (LONG)(out->size() * 100 / total)); if (out->size() > 200u << 20) { ok = false; break; } }
                } else { InterlockedExchange(&s_httpCode, (LONG)code); Log("Update check: %s answered %lu", url, code); }
            }
            WinHttpCloseHandle(r);
        }
        WinHttpCloseHandle(c);
    }
    WinHttpCloseHandle(s);
    return ok;
}

// ---- versions: "2.04" < "2.05" < "2.10" (number by number)
static int CmpVer(const char* a, const char* b) {
    while (*a || *b) { long x = strtol(a, (char**)&a, 10), y = strtol(b, (char**)&b, 10); if (x != y) return x < y ? -1 : 1; if (*a == '.') a++; if (*b == '.') b++; if (!isdigit((unsigned char)*a) && !isdigit((unsigned char)*b)) break; }
    return 0;
}
// Every "...Sunset-Overdrive-Reborn-<version>.zip" link in text (the API's JSON or a release page): the newest one.
static bool Newest(const std::string& t, const char* base, char* ver, char* url) {
    bool found = false; size_t p = 0, pre = strlen(kZipPrefix);
    while ((p = t.find(kZipPrefix, p)) != std::string::npos) {
        size_t v0 = p + pre, v1 = v0; while (v1 < t.size() && (isdigit((unsigned char)t[v1]) || t[v1] == '.')) v1++;
        p = v1;                                    // "2.05.zip": v1 is at the z
        if (v1 - v0 < 2 || t[v1 - 1] != '.' || t.compare(v1, 3, "zip") != 0) continue;
        std::string v = t.substr(v0, v1 - 1 - v0); if (v.size() > 20 || !isdigit((unsigned char)v[0])) continue;
        size_t q0 = t.rfind('"', v0), q1 = t.find('"', v1); if (q0 == std::string::npos || q1 == std::string::npos) continue;
        std::string link = t.substr(q0 + 1, q1 - q0 - 1);
        if (link.find("/releases/download/") == std::string::npos || link.find(' ') != std::string::npos) continue;
        if (link.compare(0, 4, "http")) link = std::string(base) + link;
        if (!found || CmpVer(v.c_str(), ver) > 0) { snprintf(ver, 32, "%s", v.c_str()); snprintf(url, 512, "%s", link.c_str()); found = true; }
    }
    return found;
}
static bool Check() {
    char repo[128]; WideCharToMultiByte(CP_UTF8, 0, kRepo, -1, repo, sizeof repo, nullptr, nullptr);
    char url[512]; std::string t; char ver[32] = "", zip[512] = "";
    snprintf(url, sizeof url, "https://api.github.com/repos/%s/releases?per_page=20", repo);
    if (Get(url, &t, true) && Newest(t, "https://github.com", ver, zip)) {}
    else {   // the release pages: /releases/latest sends on to the latest release's tag, whose files are on expanded_assets/<tag>
        std::string loc; t.clear(); snprintf(url, sizeof url, "https://github.com/%s/releases/latest", repo);
        if (!Get(url, &t, false, &loc)) return false;
        size_t k = loc.find("/releases/tag/"); if (k == std::string::npos) return false;
        snprintf(url, sizeof url, "https://github.com/%s/releases/expanded_assets/%s", repo, loc.substr(k + 14).c_str()); t.clear();
        if (!Get(url, &t, true) || !Newest(t, "https://github.com", ver, zip)) return false;
    }
    Log("Update check: the newest release is %s (this is %s)", ver, SOR_VERSION);
    if (CmpVer(ver, SOR_VERSION) <= 0) return true;
    snprintf(s_newVer, sizeof s_newVer, "%s", ver); snprintf(s_zipUrl, sizeof s_zipUrl, "%s", zip);
    s_sel = 0; InterlockedExchange(&s_state, kWaiting);
    Log("Update check: %s is out: asking on the main menu", ver);
    return true;
}

// ---- installing: the zip's files over the game folder
static void GameDirW(wchar_t* out) { GetModuleFileNameW(nullptr, out, MAX_PATH); if (wchar_t* s = wcsrchr(out, L'\\')) *s = 0; }
static uint32_t U32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
size_t InflateRaw(const uint8_t* s, size_t n, uint8_t* d, size_t cap);
static bool WriteFileAll(const wchar_t* path, const uint8_t* d, size_t n) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0; bool ok = WriteFile(h, d, (DWORD)n, &w, nullptr) && w == n; CloseHandle(h); return ok;
}
static void MakeDirs(const wchar_t* path) {     // the folders above a file
    wchar_t b[MAX_PATH]; wcsncpy(b, path, MAX_PATH - 1); b[MAX_PATH - 1] = 0;
    for (wchar_t* p = b + 3; *p; p++) if (*p == L'\\') { *p = 0; CreateDirectoryW(b, nullptr); *p = L'\\'; }
}
static bool Install(const std::string& z) {
    const uint8_t* d = (const uint8_t*)z.data(); size_t n = z.size();
    size_t e = n >= 22 ? n - 22 : 0; while (e > 0 && U32(d + e) != 0x06054b50) e--;
    if (U32(d + e) != 0x06054b50) { snprintf(s_error, sizeof s_error, "The download is not a zip"); return false; }
    uint32_t count = U16(d + e + 10), cd = U32(d + e + 16);
    wchar_t game[MAX_PATH]; GameDirW(game);
    wchar_t cleanup[MAX_PATH]; _snwprintf(cleanup, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\update_cleanup.txt", game); MakeDirs(cleanup);
    FILE* cl = _wfopen(cleanup, L"a, ccs=UTF-8");
    int files = 0;
    for (uint32_t i = 0, p = cd; i < count; i++) {
        if (p + 46 > n || U32(d + p) != 0x02014b50) { snprintf(s_error, sizeof s_error, "The zip's list of files is damaged"); if (cl) fclose(cl); return false; }
        uint16_t method = U16(d + p + 10), nl = U16(d + p + 28), xl = U16(d + p + 30), cl2 = U16(d + p + 32);
        uint32_t csize = U32(d + p + 20), usize = U32(d + p + 24), lh = U32(d + p + 42);
        std::string name((const char*)d + p + 46, nl); p += 46 + nl + xl + cl2;
        if (name.empty() || name.back() == '/' || name.find("..") != std::string::npos || name[0] == '/' || name.find(':') != std::string::npos) continue;
        if (lh + 30 > n || U32(d + lh) != 0x04034b50) continue;
        size_t data = lh + 30 + U16(d + lh + 26) + U16(d + lh + 28); if (data + csize > n) continue;
        std::vector<uint8_t> out(usize ? usize : 1);
        if (method == 0) { if (csize != usize) continue; memcpy(out.data(), d + data, usize); }
        else if (method == 8) { if (InflateRaw(d + data, csize, out.data(), usize) != usize) { snprintf(s_error, sizeof s_error, "Could not unpack %s", name.c_str()); if (cl) fclose(cl); return false; } }
        else continue;
        for (char& c : name) if (c == '/') c = '\\';
        wchar_t rel[MAX_PATH], dst[MAX_PATH], tmp[MAX_PATH], old[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, rel, MAX_PATH);
        _snwprintf(dst, MAX_PATH, L"%ls\\%ls", game, rel); _snwprintf(tmp, MAX_PATH, L"%ls.sor_new", dst); _snwprintf(old, MAX_PATH, L"%ls.sor_old", dst);
        MakeDirs(dst);
        if (!WriteFileAll(tmp, out.data(), usize)) { snprintf(s_error, sizeof s_error, "Could not write %s (is the game folder read-only?)", name.c_str()); if (cl) fclose(cl); return false; }
        if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) {
            DeleteFileW(old);
            if (!MoveFileExW(dst, old, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp); snprintf(s_error, sizeof s_error, "%s is in use", name.c_str()); if (cl) fclose(cl); return false; }
            if (cl) fwprintf(cl, L"%ls\n", old);
        }
        if (!MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING)) { MoveFileExW(old, dst, MOVEFILE_REPLACE_EXISTING); snprintf(s_error, sizeof s_error, "Could not put %s in place", name.c_str()); if (cl) fclose(cl); return false; }
        files++;
    }
    if (cl) fclose(cl);
    Log("Update: %d files of %s put in place", files, s_newVer);
    return files > 0;
}
static DWORD WINAPI DownloadThread(void*) {
    std::string z; InterlockedExchange(&s_progress, 0);
    Log("Update: downloading %s", s_zipUrl);
    InterlockedExchange(&s_httpCode, 0);
    if (!Get(s_zipUrl, &z, true, nullptr, &s_progress)) {     // GitHub answered with an error (the file is not there), or no answer / a cut-off download
        if (s_httpCode) snprintf(s_error, sizeof s_error, "GitHub did not have the download (error %ld). Try again later, or get it from the GitHub releases page", (long)s_httpCode);
        else snprintf(s_error, sizeof s_error, "The download did not finish (check the internet connection)");
        Log("Update failed: %s", s_error); InterlockedExchange(&s_state, kFailed); return 0; }
    InterlockedExchange(&s_state, kInstalling);
    if (!Install(z)) { Log("Update failed: %s", s_error); InterlockedExchange(&s_state, kFailed); return 0; }
    InterlockedExchange(&s_state, kDone); Sleep(1200);
    Log("Update: restarting with %s", s_newVer); RestartGame();
    return 0;
}
static void Choose(int k) {
    if (s_state == kFailed || s_state == kDone) { InterlockedExchange(&s_state, kIdle); return; }
    if (s_state != kAsk) return;
    if (k == 0) { InterlockedExchange(&s_state, kDownloading); CloseHandle(CreateThread(nullptr, 0, DownloadThread, nullptr, 0, nullptr)); }
    else if (k == 1) { Log("Update: not now (%s)", s_newVer); InterlockedExchange(&s_state, kIdle); }
    else { Log("Update: never show again"); cfg.updateNotices = 0; SaveSettings(); InterlockedExchange(&s_state, kIdle); OverlayNotify("Update notices are off. Options > Gameplay > Update Notices turns them back on"); }
}

// ---- the box: input (pad.cpp, overlay.cpp) and drawing (overlay.cpp)
// The question waits for the main menu (the title screen, with nothing of the mod's on top of it): not over the intro
// videos (whose skip key would answer it), a loading screen or a game.
bool TitleScreenShown(); bool MpOpen(); bool SplitJoinOpen(); bool OverlayOpen();
bool UpdatePromptOpen() {
    LONG s = s_state;
    if (s == kWaiting) {
        static ULONGLONG since = 0; ULONGLONG now = GetTickCount64();
        if (!TitleScreenShown() || MpOpen() || SplitJoinOpen() || OverlayOpen()) { since = 0; return false; }
        if (!since) since = now;
        if (now - since < 1000) return false;          // the main menu has been up for a second
        if (InterlockedCompareExchange(&s_state, kAsk, kWaiting) == kWaiting) Log("Update: asking (%s --> %s)", SOR_VERSION, s_newVer);
        s = kAsk;
    }
    return s == kAsk || s == kDownloading || s == kInstalling || s == kFailed || s == kDone;
}
void UpdatePromptPad(WORD pressed) {
    if (pressed & 0x0004) s_sel = s_sel > 0 ? s_sel - 1 : 0;              // left
    if (pressed & 0x0008) s_sel = s_sel < 2 ? s_sel + 1 : 2;              // right
    if (pressed & 0x1000) Choose(s_state == kAsk ? s_sel : 0);            // A
    else if (pressed & 0x2000) Choose(1);                                 // B: no (or close a message)
}
void UpdatePromptKey(UINT vk) {
    if (vk == VK_LEFT || vk == VK_UP) s_sel = s_sel > 0 ? s_sel - 1 : 0;
    else if (vk == VK_RIGHT || vk == VK_DOWN || vk == VK_TAB) s_sel = s_sel < 2 ? s_sel + 1 : 2;
    else if (vk == VK_RETURN || vk == VK_SPACE) Choose(s_state == kAsk ? s_sel : 0);
    else if (vk == VK_ESCAPE) Choose(1);
}
static int Hit(float x, float y) { for (int i = 0; i < 3; i++) if (x >= s_btn[i][0] && x <= s_btn[i][2] && y >= s_btn[i][1] && y <= s_btn[i][3]) return i; return -1; }
void UpdatePromptMouse(float x, float y, bool click) {
    int k = Hit(x, y); if (k < 0) return;
    if (s_state == kAsk) { s_sel = k; if (click) Choose(k); }
    else if (click && (s_state == kFailed || s_state == kDone) && k == 0) Choose(0);
}
// What the box shows: title, version line, note, buttons (n of them, the selected one), progress (-1 none).
struct UpdateView { const char* title; char line[96]; const char* note; const char* btn[3]; int nbtn, sel, progress; };
void UpdatePromptView(UpdateView* v) {
    LONG s = s_state; memset(v, 0, sizeof *v); v->progress = -1;
    v->title = "A NEW VERSION OF SUNSET OVERDRIVE REBORN";
    snprintf(v->line, sizeof v->line, "%s   -->   %s", SOR_VERSION, s_newVer);
    if (s == kAsk) { v->note = "Update now? The game restarts with the new version (your settings and saves stay)."; v->btn[0] = "YES"; v->btn[1] = "NO"; v->btn[2] = "NEVER SHOW AGAIN"; v->nbtn = 3; v->sel = s_sel; }
    else if (s == kDownloading) { v->note = "Downloading..."; v->progress = s_progress; }
    else if (s == kInstalling) { v->note = "Putting the new files in place..."; v->progress = 100; }
    else if (s == kDone) { v->note = "Done. Restarting the game..."; v->progress = 100; }
    else if (s == kFailed) { v->note = s_error; v->btn[0] = "OK"; v->nbtn = 1; v->sel = 0; }
}
void UpdatePromptButtons(const float (*r)[4], int n) { for (int i = 0; i < 3; i++) for (int k = 0; k < 4; k++) s_btn[i][k] = i < n ? r[i][k] : -1; }

// ---- at start
static DWORD WINAPI CheckThread(void*) {
    Sleep(4000);
    static const int waits[] = { 60, 300, 900 };
    for (int i = 0; ; i++) {
        if (!cfg.updateNotices) return 0;
        if (Check()) return 0;
        if (i >= 3) { Log("Update check: GitHub could not be reached"); return 0; }
        Sleep(waits[i] * 1000);
    }
}
void UpdateStart() {
    // the copies an earlier update renamed out of the way
    wchar_t g[MAX_PATH], p[MAX_PATH]; GameDirW(g); _snwprintf(p, MAX_PATH, L"%ls\\SunsetOverdriveReborn\\update_cleanup.txt", g);
    if (FILE* f = _wfopen(p, L"r, ccs=UTF-8")) { wchar_t l[MAX_PATH]; int left = 0;
        while (fgetws(l, MAX_PATH, f)) { size_t k = wcslen(l); while (k && (l[k - 1] == L'\n' || l[k - 1] == L'\r')) l[--k] = 0;
            if (k && wcsstr(l, L".sor_old") && !DeleteFileW(l) && GetFileAttributesW(l) != INVALID_FILE_ATTRIBUTES) left++; }
        fclose(f); if (!left) DeleteFileW(p); }
    extern bool SplitGuest(); if (g_instance != 1 || SplitGuest()) return;
    if (!cfg.updateNotices) { Log("Update check: off (Update Notices)"); return; }
    CloseHandle(CreateThread(nullptr, 0, CheckThread, nullptr, 0, nullptr));
}
#ifdef SOR_DEV
void DevUpdatePrompt(const char* ver) { snprintf(s_newVer, sizeof s_newVer, "%s", ver && *ver ? ver : "9.99"); snprintf(s_zipUrl, sizeof s_zipUrl, "https://github.com/KowabungaOfficial/Sunset-Overdrive-Reborn/releases/download/none/x.zip"); s_sel = 0; InterlockedExchange(&s_state, kAsk); }
#endif
