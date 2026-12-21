// The mod's settings inside the game's own Options menu.
//
// The game's menus are Scaleform (Flash) files in its archive. When the game loads the Options menu
// (ui/export/pause/options.gfx in a game, ui/export/lobby/options.gfx on the title screen), the mod checks the file is
// exactly the one it knows (size and CRC-32) and applies a few small edits in memory (menu_patch_data.h, made by
// source/tools/menupatch.py): more rows on the Video, Advanced Video and Gameplay pages, each one an ordinary arrow
// selector of the game's own. Nothing on disk changes, and any other version of the file is left as it is.
// ui/export/uimanageras3.swf, the root movie, gets one edit too: its KeybindRepository (the one every menu uses) names
// the two mouse wheel pictures the other way round, because the game's pictures are swapped.
//
// The new rows talk to the mod through the game's text lookup, which the menu already calls for every label:
// "SOR_GET_<id>" answers the row's current choice, "SOR_SET_<id>_<n>" applies choice n, "SOR_LIST_<id>_<n>" gives
// the n-th choice of a list made when the menu opens (the resolutions), and "SOR_CLOSED" says the menu has closed
// (resolution, render scale and window mode are applied then). All are answered here, before the game looks the text up.
// ui/export/lobby/title.gfx gets a MULTIPLAYER item on the title screen ("SOR_TITLE_MULTIPLAYER", "SOR_OPEN_MULTIPLAYER").
#include "common.h"
#include "MinHook.h"
#include "menu_patch_data.h"

static uint8_t* Base() { return (uint8_t*)g_exe; }
static bool Matches(uint32_t rva, const char* hex) {
    uint8_t* p = Base() + rva; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    for (size_t i = 0; hex[i * 2] && hex[i * 2 + 1]; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); if (p[i] != (uint8_t)v) return false; }
    return true;
}

static const uint32_t kGetCacheFile = 0x194b640;  // hands a cached menu file to Scaleform (entry) -> memory file
static const uint32_t kStreamWait = 0x1957810, kStreamClose = 0x1957720;   // finish the entry's read, as GetCacheFile does
static const uint32_t kOpenFile = 0x194ba50;      // Scaleform asks for a file: from the cache, else streamed from the archive
static const uint32_t kCacheMovie = 0x194b340;    // reads a whole menu file into the cache
static const uint32_t kLookup = 0x192a690;      // the game's text lookup (table, key) -> UTF-8 text
static const uint32_t kAllocator = 0x4338af8;   // the allocator the cache uses

// ------------------------------------------------------------ the menu file
static uint32_t Crc32(const uint8_t* p, size_t n) {
    static uint32_t t[256]; static bool made = false;
    if (!made) { for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >> 1) : c >> 1; t[i] = c; } made = true; }
    uint32_t c = 0xffffffff; for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xff] ^ (c >> 8); return c ^ 0xffffffff;
}
typedef void* (*Alloc_t)(void* self, size_t size, size_t align);
typedef void (*Free_t)(void* self, void* p, size_t size, size_t align);
static volatile LONG s_patched = 0;
int MenuPatchedCount() { return (int)s_patched; }

static void PatchMovie(uint8_t* e) {
    uint32_t size = *(uint32_t*)(e + 0x18); uint8_t* data = *(uint8_t**)(e + 0x20);
#ifdef SOR_DEV
    Log("dev: menu file %08x: %u bytes%s", *(uint32_t*)e, size, data && (!memcmp(data, "GFX", 3) || !memcmp(data, "FWS", 3)) ? "" : " (not a movie)");
    extern volatile LONG g_devDumpMovies;
    if (g_devDumpMovies && data && size) { char d[MAX_PATH], f[MAX_PATH]; snprintf(d, sizeof d, "%s\\dev_movies", ModDir()); CreateDirectoryA(d, nullptr);
        snprintf(f, sizeof f, "%s\\%08x.gfx", d, *(uint32_t*)e); HANDLE h = CreateFileA(f, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(h, data, size, &w, nullptr); CloseHandle(h); } }
#endif
    if (!data || size < 16 || (memcmp(data, "GFX", 3) && memcmp(data, "FWS", 3))) return;
    for (const MenuPatch& p : k_menuPatches) {
        if (p.size != size || Crc32(data, size) != p.crc) continue;
        void* al = *(void**)(Base() + kAllocator); if (!al) return;
        void** vt = *(void***)al;
        uint8_t* out = (uint8_t*)((Alloc_t)vt[3])(al, p.newSize, 16);
        if (!out) return;
        size_t o = 0, cur = 0; bool ok = true;
        for (int i = 0; i < p.edits && ok; i++) {
            const MenuEdit& ed = p.list[i];
            if (ed.offset < cur || ed.offset + ed.removed > size) { ok = false; break; }
            size_t keep = ed.offset - cur;
            if (o + keep + ed.inserted > p.newSize) { ok = false; break; }
            memcpy(out + o, data + cur, keep); o += keep;
            memcpy(out + o, ed.bytes, ed.inserted); o += ed.inserted;
            cur = ed.offset + ed.removed;
        }
        if (ok && o + (size - cur) == p.newSize) { memcpy(out + o, data + cur, size - cur); o += size - cur; }
        else ok = false;
        if (!ok) { ((Free_t)vt[4])(al, out, p.newSize, 16); Log("Options menu (%s): the edits did not fit, menu left as it is", p.name); return; }
        ((Free_t)vt[4])(al, data, size, 16);
        *(uint8_t**)(e + 0x20) = out; *(uint32_t*)(e + 0x18) = p.newSize;
        InterlockedIncrement(&s_patched);
        static bool told[3]; int k = (int)(&p - k_menuPatches);
        if (k < 2 && !told[k]) { told[k] = true; Log("Options menu (%s): the mod's rows added (Gameplay and Advanced Video pages)", p.name); }
        if (k == 2 && !told[k]) { told[k] = true; Log("Keybinds screen: the mouse wheel pictures put the right way round (Next Weapon = wheel down)"); }
        static bool toldName[16]; if (k >= 3 && k < 16 && !toldName[k]) { toldName[k] = true; Log("Menu file patched: %s", p.name); }
        return;
    }
}
// The read into the cache is asynchronous: the bytes are there once GetCacheFile has waited for it, just before it wraps
// them for Scaleform. The hook does that wait itself (the same two calls), applies the edits, then lets the game go on.
typedef void* (*GetCacheFile_t)(uint8_t* entry);
typedef void (*Stream_t)(void* stream);
static GetCacheFile_t o_GetCacheFile;
static void* Hook_GetCacheFile(uint8_t* entry) {
    if (entry) {
        uint32_t st = *(uint32_t*)(entry + 8);
        if (st - 1 <= 2) { ((Stream_t)(Base() + kStreamWait))(entry + 8); ((Stream_t)(Base() + kStreamClose))(entry + 8); }
        if (*(uint8_t**)(entry + 0x20)) PatchMovie(entry);
    }
    return o_GetCacheFile(entry);
}

// The Options menus (and the title screen) are loaded by the menu shells while the game runs, and so are streamed from the
// archive in pieces.
// For those two files the hook first has the game read the whole file into its cache (as it does for the HUD), so the
// open that follows comes through GetCacheFile above. The file then stays cached: about half a megabyte each.
typedef void* (*OpenFile_t)(void* self, const char* path);
typedef bool (*CacheMovie_t)(const char* path);
static OpenFile_t o_OpenFile;
static bool IsOptionsMenu(const char* p) {
    size_t n = strlen(p); if (n >= 16 && !_stricmp(p + n - 16, "uimanageras3.swf")) return true;   // the wheel pictures
    if (n >= 15 && !_stricmp(p + n - 15, "lobby/title.gfx")) return true;                         // the MULTIPLAYER item
    if (n >= 12 && !_stricmp(p + n - 12, "hud/pois.gfx")) return true;                            // other players' names
    if (n >= 21 && !_stricmp(p + n - 21, "fortmenu/vanity_2.swf")) return true;                   // the character creator (split screen)
    if (n >= 21 && !_stricmp(p + n - 21, "pause/multiplayer.gfx")) return true;                   // the pause menu's MULTIPLAYER page
    if (n < 11 || _stricmp(p + n - 11, "options.gfx")) return false;
    char low[260]; size_t k = 0; for (; p[k] && k < sizeof low - 1; k++) low[k] = (char)tolower((unsigned char)p[k]); low[k] = 0;
    return strstr(low, "lobby") || strstr(low, "pause");
}
static void* Hook_OpenFile(void* self, const char* path) {
#ifdef SOR_DEV
    if (path) Log("dev: menu open %s", path);
#endif
    if (path && IsOptionsMenu(path)) ((CacheMovie_t)(Base() + kCacheMovie))(path);
    if (path) { size_t n = strlen(path); if (n >= 15 && !_stricmp(path + n - 15, "lobby/title.gfx")) { extern void ChaosTitle(); ChaosTitle(); }
                if (n >= 32 && !_stricmp(path + n - 32, "riotsquad/riotvotetocontinue.gfx")) { extern void ChaosRoundEnd(); ChaosRoundEnd(); } }
    return o_OpenFile(self, path);
}

// ------------------------------------------------------------ the rows
// Rows whose choices are numbers: the label's number is the setting ("Off" and "Game Default" are 0). num 1: as it
// reads; 100: kept in hundredths (the gyro's "2.50" is 250).
static int* RowSetting(const char* key, int* numeric) {
    *numeric = 0;
    struct K { const char* key; int* v; int num; };
    static const K kKeys[] = {
        { "fov", &cfg.fov, 1 }, 
        { "fpscap", &cfg.fpsCap, 1 }, { "aa", &cfg.antiAliasing, 0 }, { "vignette", &cfg.vignette, 0 },
        { "shake", &cfg.screenShake, 0 }, { "updates", &cfg.updateNotices, 0 },
        { "gyro", &cfg.gyroMode, 0 }, { "gyrosens", &cfg.gyroSens, 100 }, { "gyrovert", &cfg.gyroVertical, 100 }, { "gyrospace", &cfg.gyroSpace, 0 },
        { "gyroinvx", &cfg.gyroInvertX, 0 }, { "gyroinvy", &cfg.gyroInvertY, 0 },
        { "lensdirt", &cfg.lensDirt, 0 }, { "lensflare", &cfg.lensFlare, 0 }, { "grading", &cfg.colorGrading, 0 },
        { "outlines", &cfg.outlines, 0 }, { "ultrawide", &cfg.ultrawide, 0 }, { "hudedges", &cfg.hudEdges, 0 }, { "taasharp", &cfg.taaSharpen, 1 }, { "taasmaa", &cfg.taaSmaa, 0 }, { "stutter", &cfg.stutterFix, 0 }, { "hudcracks", &cfg.hudCracks, 0 }, { "showfps", &cfg.showFps, 0 },
        { "vulkan", &cfg.vulkan, 0 }, { "drawdist", &cfg.drawDistance, 0 }, { "detail", &cfg.lodDetail, 0 }, { "prompts", &cfg.buttonPrompts, 0 }, { "input", &cfg.inputMode, 0 },
        { "deadzone", &cfg.deadzone, 1 }, { "runbg", &cfg.runInBackground, 0 }, { "mutebg", &cfg.muteInBackground, 0 },
        { "skipintro", &cfg.skipIntro, 0 }, { "renderscale", &cfg.renderScale, 1 }, { "windowmode", &cfg.windowMode, 0 },
        { "nomblur", &cfg.noMotionBlur, 0 }, { "radialblur", &cfg.radialBlur, 0 }, { "cursor", &cfg.clipCursor, 0 },
        { "morepads", &cfg.morePads, 0 }, { "priority", &cfg.highPriority, 0 }, { "follow", &cfg.coopFollow, 0 },
        { "netmode", &cfg.netMode, 0 }, { "mppublic", &cfg.mpPublic, 0 }, { "gametype", &cfg.gameType, 0 }, { "splitown", &cfg.splitOwnSave, 0 }, { "mpchar", &cfg.mpCharacter, 0 }, { "guestchar", &cfg.guestOwnChar, 0 },
    };
    for (const K& k : kKeys) if (!strcmp(k.key, key)) { *numeric = k.num; return k.v; }
    return nullptr;
}
// The number a label starts with, times scale ("2.50" with 100 is 250, "50%" with 1 is 50, "Off" is 0). Read by hand,
// not with atof: under a locale whose decimal point is a comma, atof stops at the point.
static int LabelNumber(const char* t, int scale) {
    long long n = 0, d = 1;
    for (; *t >= '0' && *t <= '9'; t++) n = n * 10 + (*t - '0');
    if (*t == '.') for (t++; *t >= '0' && *t <= '9' && d < 1000000; t++) { n = n * 10 + (*t - '0'); d *= 10; }
    return (int)((n * scale + d / 2) / d);
}
// Resolution, render scale and window mode resize the game's picture: that is done when the Options menu has closed
// (resizing under the open menu left it not taking any more keys).
static volatile bool s_resizePending = false;
extern volatile LONG g_mpCharPending;       // Online Character changed here: asked about when the menu closes (mp.cpp)
static void MenuClosed() {
    { int to = (int)InterlockedExchange(&g_mpCharPending, -1);
      if (to >= 0 && to != cfg.mpCharacter) { extern bool InputLastWasPad(); extern void MpAskCharacter(int, bool); MpAskCharacter(to, InputLastWasPad()); } }
    if (!s_resizePending) return; s_resizePending = false;
    Log("Options menu closed: applying the new resolution / render scale / window mode");
    DisplayApply(); ApplyResolution();
}

// The Resolution row (in the place of the game's Display Resolution): Automatic (the window's size, or the screen's own
// resolution in exclusive fullscreen), then the monitor's resolutions.
// The Monitor row: "the one the game opens on", then each monitor. The Your Name row: the name, the default name, and
// CHANGE NAME, which opens the name editor (the mod's menu, with an on-screen keyboard for controllers).
static int s_modes[48][2]; static int s_modeN = 0;
static int s_monN = 0;
static BOOL CALLBACK CountMon(HMONITOR, HDC, LPRECT r, LPARAM p) { auto* a = (RECT*)p; if (s_monN < 8) a[s_monN++] = *r; return TRUE; }
static void Upper(char* t) { for (; *t; t++) *t = (char)toupper((unsigned char)*t); }
const char* PlayerDisplayName(); const char* PlayerDisplayNameDefault();
static const char* ListLabel(int row, int n) {
    static char b[96];
    if (!strcmp(k_menuRows[row].key, "monitor")) {
        static RECT mons[8];
        if (n == 0) { s_monN = 0; EnumDisplayMonitors(nullptr, nullptr, CountMon, (LPARAM)mons); return "THE ONE THE GAME OPENS ON"; }
        if (n > s_monN) return "";
        snprintf(b, sizeof b, "%d  (%ld X %ld)", n, mons[n - 1].right - mons[n - 1].left, mons[n - 1].bottom - mons[n - 1].top); return b;
    }
    if (!strcmp(k_menuRows[row].key, "name")) {
        if (n == 0) snprintf(b, sizeof b, "%s", PlayerDisplayName());
        else if (n == 1) snprintf(b, sizeof b, "DEFAULT: %s", PlayerDisplayNameDefault());
        else if (n == 2) snprintf(b, sizeof b, "CHANGE NAME");
        else return "";
        Upper(b); return b;
    }
    if (strcmp(k_menuRows[row].key, "resolution")) return "";
    if (n == 0) { s_modeN = ResolutionList(s_modes, 48); return "AUTOMATIC"; }
    if (n > s_modeN) return "";
    int w = s_modes[n - 1][0], h = s_modes[n - 1][1];
    snprintf(b, sizeof b, "%d X %d%s", w, h, n == 1 ? " (NATIVE)" : ""); return b;
}
static int RowGet(int row) {
    const MenuRow& r = k_menuRows[row];
    if (!strcmp(r.key, "monitor")) return cfg.monitor >= 0 && cfg.monitor <= s_monN ? cfg.monitor : 0;
    if (!strcmp(r.key, "name") || !strcmp(r.key, "gyrocal")) return 0;
    if (!strcmp(r.key, "mpchar") && g_mpCharPending >= 0) return g_mpCharPending ? 1 : 0;     // the choice waiting for the question
    if (!strcmp(r.key, "resolution")) {
        if (!cfg.resWidth) return 0;
        for (int i = 0; i < s_modeN; i++) if (s_modes[i][0] == cfg.resWidth && s_modes[i][1] == cfg.resHeight) return i + 1;
        return 0;
    }
    int num; int* v = RowSetting(r.key, &num);
    if (!v) return 0;
    if (!num) return *v < 0 ? 0 : *v >= r.values ? r.values - 1 : *v;
    int best = 0, bestD = 1 << 30;     // the choice nearest the setting (a value from F10 or the ini may sit between two)
    for (int i = 0; i < r.values; i++) { int d = abs(LabelNumber(r.labels[i], num) - *v); if (d < bestD) { bestD = d; best = i; } }
    return best;
}
extern void UpdateGameHooks();
static void RowSet(int row, int choice) {
    const MenuRow& r = k_menuRows[row];
    if (!strcmp(r.key, "monitor")) {
        if (choice < 0 || choice > s_monN || choice == cfg.monitor) return;
        cfg.monitor = choice; Log("Options menu: Monitor = %d%s", choice, choice ? "" : " (the one the game opens on)");
        s_resizePending = true; SaveSettings(); return;
    }
    if (!strcmp(r.key, "name")) {
        if (choice == 1) { *cfg.playerName = 0; cfg.nameChosen = 1; SaveSettings(); extern void NameChanged(); NameChanged(); OverlayNotify("Your name is now the default name"); }
        else if (choice == 2) { extern void OverlayShowPage(int); OverlayShowPage(6); }
        return;
    }
    if (!strcmp(r.key, "gyrocal")) { if (choice == 1) { extern void GyroCalibrate(); GyroCalibrate(); } return; }
    if (!strcmp(r.key, "mpchar")) {             // not yet: asked when the menu closes
        int to = choice ? 1 : 0; InterlockedExchange(&g_mpCharPending, to == cfg.mpCharacter ? -1 : to);
        Log("Options menu: Online Character = %s (asked when the menu closes)", to ? "Separate" : "Story"); return;
    }
    if (!strcmp(r.key, "resolution")) {
        int w = 0, h = 0; if (choice > 0 && choice <= s_modeN) { w = s_modes[choice - 1][0]; h = s_modes[choice - 1][1]; }
        if (w == cfg.resWidth && h == cfg.resHeight) return;
        cfg.resWidth = w; cfg.resHeight = h; Log("Options menu: Resolution = %dx%d%s", w, h, w ? "" : " (the game's own)");
        s_resizePending = true; SaveSettings(); return;
    }
    int num; int* v = RowSetting(r.key, &num);
    if (!v || choice < 0 || choice >= r.values) return;
    int nv = num ? LabelNumber(r.labels[choice], num) : choice;
    if (*v == nv) return;
    *v = nv;
    Log("Options menu: %s = %s", r.title, r.labels[choice]);
    const char* k = r.key;
    if (!strcmp(k, "gametype")) { extern void MpGameTypeChosen(); MpGameTypeChosen(); }     // the player's own choice from now on
    if (!strcmp(k, "fov")) UpdateGameHooks();
    else if (!strcmp(k, "ultrawide")) { UpdateGameHooks(); DisplayApply(); ApplyResolution(); }      // the picture's box is worked out again
    else if (!strcmp(k, "vignette") || !strcmp(k, "lensdirt") || !strcmp(k, "lensflare") || !strcmp(k, "grading") ||
             !strcmp(k, "outlines") || !strcmp(k, "aa") || !strcmp(k, "taasmaa")) D3DSettingsChanged();
    else if (!strcmp(k, "priority")) SetPriorityClass(GetCurrentProcess(), cfg.highPriority ? ABOVE_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
    else if (!strcmp(k, "nomblur") || !strcmp(k, "morepads") || !strcmp(k, "stutter")) OverlayNotify("This one takes effect from the next start  -  F10 to restart now");
    else if (!strcmp(k, "mutebg")) { if (!cfg.muteInBackground) MuteProcess(false); }
    else if (!strcmp(k, "vulkan")) OverlayNotify(cfg.vulkan ? "Vulkan: from the next start  -  F10 to restart now" : "DirectX 11: from the next start  -  F10 to restart now");
    else if (!strcmp(k, "skipintro")) {}
    else if (!strcmp(k, "renderscale") || !strcmp(k, "windowmode")) s_resizePending = true;
    else if (!strcmp(k, "drawdist") || !strcmp(k, "detail")) { extern void ApplyDrawDistance(); ApplyDrawDistance(); }
    else if (!strcmp(k, "hudedges") || !strcmp(k, "hudcracks")) { extern volatile LONG g_hudGen; InterlockedIncrement(&g_hudGen); }
    SaveSettings();
}

#ifdef SOR_DEV
// Developer test: "menurow <key> <choice>" sets a row the way choosing it in the Options menu does (and closes the menu
// for the rows that apply then), on the game thread.
static int s_devRow = -1, s_devChoice = 0;
static void DevRowJob(void*) {
    RowSet(s_devRow, s_devChoice);
    const char* k = k_menuRows[s_devRow].key;
    if (!strcmp(k, "windowmode") || !strcmp(k, "renderscale") || !strcmp(k, "resolution") || !strcmp(k, "mpchar")) MenuClosed();
}
void DevMenuRow(const char* key, int choice) {
    for (int i = 0; i < kMenuRows; i++) if (!strcmp(k_menuRows[i].key, key)) {
        if (choice < 0 || (k_menuRows[i].values && choice >= k_menuRows[i].values)) { Log("dev: %s has %d choices", key, k_menuRows[i].values); return; }
        s_devRow = i; s_devChoice = choice; if (!RunOnGameThread(DevRowJob, nullptr)) Log("dev: game thread not running"); return;
    }
    Log("dev: no row %s", key);
}
#endif

// ------------------------------------------------------------ the text lookup
typedef const char* (*Lookup_t)(void* table, const char* key);
static Lookup_t o_Lookup;
static const char* Answer(const char* key) {
    PERF(kPfUi);
    static char ring[8][16]; static volatile LONG at = 0;
    int id, choice;
    if (sscanf(key, "SOR_GET_%d", &id) == 1 && id >= kMenuRowId0 && id < kMenuRowId0 + kMenuRows) {
        char* b = ring[InterlockedIncrement(&at) & 7]; snprintf(b, 16, "%d", RowGet(id - kMenuRowId0)); return b;
    }
    if (!strcmp(key, "SOR_CLOSED")) { MenuClosed(); return ""; }
    if (!strncmp(key, "SOR_ALLY|", 9)) { extern const char* AllyName(const char*); return AllyName(key + 9); }
    if (!strcmp(key, "SOR_HUDWIDE")) { extern const char* HudWide(); return HudWide(); }
    if (!strncmp(key, "SOR_LABEL|", 10)) {             // a choice's text in an Options row (see menupatch.py)
        static char ring[16][160]; static volatile LONG at = 0; char* b = ring[InterlockedIncrement(&at) & 15];
        const char* t = key + 10;
        snprintf(b, 160, "%s", t);
        return b;
    }
    if (!strcmp(key, "SOR_LEGAL_DELAY")) return cfg.skipIntro ? "0" : "5";      // seconds of the legal / auto-save notice before the main menu
    if (!strcmp(key, "SOR_LEGAL_SHOW")) return cfg.skipIntro ? "0" : "1";       // the notice shown at all
    if (!strcmp(key, "SOR_TITLE_MENU")) { extern void MpTitleMenuShown(); MpTitleMenuShown(); return ""; }
    if (!strcmp(key, "SOR_TITLE_POLL")) { extern const char* SplitTitlePoll(); extern const char* MpTitlePoll(); const char* r = SplitTitlePoll(); return *r ? r : MpTitlePoll(); }
    if (!strncmp(key, "SOR_TITLE_CHOSE|", 16)) { extern void SplitTitleChose(char); extern void TitleCommandDone(); TitleCommandDone(); SplitTitleChose(key[16]); return ""; }
    if (!strcmp(key, "SOR_CREATOR_DONE")) { extern const char* SplitCreatorDone(); return SplitCreatorDone(); }
    if (!strcmp(key, "SOR_HUDDIRTY")) { extern const char* HudDirty(); return HudDirty(); }
    if (!strcmp(key, "SOR_HUDCRACKS")) {
#ifdef SOR_DEV
        static int asked = 0; if (asked++ < 40) Log("dev: the HUD asks about its cracks (%s)", cfg.hudCracks ? "shown" : "hidden");
#endif
        return cfg.hudCracks ? "1" : "0"; }
    // The title screen's MULTIPLAYER item (after Continue / New Game / Load Game, the single player ones): its label, and
    // choosing it opens the mod's Multiplayer page (host, the list of games, invite codes).
    if (!strcmp(key, "SOR_TITLE_MULTIPLAYER")) return "MULTIPLAYER";
    if (!strcmp(key, "SOR_TITLE_SPLITSCREEN")) return "SPLIT SCREEN";
    if (!strcmp(key, "SOR_PAUSE_MULTIPLAYER")) return "MULTIPLAYER";
    if (!strcmp(key, "SOR_PAUSE_POLL")) { extern const char* MpPausePoll(); return MpPausePoll(); }
    // the pause menu's MULTIPLAYER tab (the game's own pause/Multiplayer.gfx, drawing the mod's list: mp.cpp)
#ifdef SOR_DEV
    if (!strncmp(key, "SOR_DBG_", 8)) { Log("dev: page says %s", key + 8); return ""; }
#endif
    if (!strncmp(key, "SOR_MPPAGE_", 11)) {
        extern void MpPageOpen(); extern const char* MpPageView(); extern void MpPageMove(int); extern const char* MpPageDo(); extern const char* MpPagePick(int);
        const char* k = key + 11;
        if (!strcmp(k, "OPEN")) { MpPageOpen(); return ""; }
        if (!strcmp(k, "VIEW")) return MpPageView();
        if (!strcmp(k, "UP")) { MpPageMove(-1); return ""; }
        if (!strcmp(k, "DOWN")) { MpPageMove(1); return ""; }
        if (!strcmp(k, "DO")) return MpPageDo();
        if (!strncmp(k, "PICK_sorRow", 11)) return MpPagePick(atoi(k + 11));
        if (!strncmp(k, "HOVER_sorRow", 12)) { extern const char* MpPageHover(int); return MpPageHover(atoi(k + 12)); }
        return "";
    }
    if (!strcmp(key, "SOR_MAP_BOOTHS")) { extern const char* MapBooths(); return MapBooths(); }   // the Chaos Squad photo booths (mapmarks.cpp)
    if (!strcmp(key, "SOR_MAP_CHAOS")) return "Chaos Squad";
    if (!strcmp(key, "SOR_MAP_ALLIES")) {        // the map asks every frame: new positions 5 times a second, else "=" (unchanged)
        static char buf[1400]; static ULONGLONG last = 0; ULONGLONG now = GetTickCount64();
        if (now - last < 200) return "=";
        last = now; extern int LinkMapPlayers(char*, int, bool); extern volatile LONG g_devMapSelf;
        static int lastN = -1; int n = LinkMapPlayers(buf, sizeof buf, g_devMapSelf != 0);
        if (n != lastN) { lastN = n; Log("Map: %d other player%s shown", n, n == 1 ? "" : "s"); }
        static ULONGLONG told = 0; if (g_devMapSelf && now - told > 3000) { told = now; Log("Map: records %s", buf); }
        return buf;
    }
    if (!strncmp(key, "SOR_RADAR|", 10)) { extern const char* RadarQuery(const char*); return RadarQuery(key + 10); }   // the minimap, every frame (radar.cpp)
    if (!strncmp(key, "SOR_MAPDBG|", 11)) { static int told = 0; if (told++ < 6) Log("Map: the game's heading for this player: %s", key + 11); return ""; }
    if (!strcmp(key, "SOR_OPEN_SPLITSCREEN")) { extern void SplitJoinShow(); SplitJoinShow(); Log("Title screen: Split screen chosen"); return ""; }
    if (!strcmp(key, "SOR_OPEN_MULTIPLAYER")) { extern bool InputLastWasPad(); MpShow(InputLastWasPad()); return ""; }
    if (sscanf(key, "SOR_LIST_%d_%d", &id, &choice) == 2 && id >= kMenuRowId0 && id < kMenuRowId0 + kMenuRows)
        return ListLabel(id - kMenuRowId0, choice);
    if (sscanf(key, "SOR_SET_%d_%d", &id, &choice) == 2 && id >= kMenuRowId0 && id < kMenuRowId0 + kMenuRows) {
        RowSet(id - kMenuRowId0, choice); return "";
    }
    return nullptr;
}
#ifdef SOR_DEV
volatile LONG g_devLookupLog = 0;      // dev: log the next n text lookups (menulog <n>)
#endif
volatile LONG g_devMapSelf = 0;      // developer tests: this PC's player on the map too
static void* volatile s_lookupTable = nullptr;     // the table the game looked a text up in last (for GameText)
// The game's text for a key (its language), or null when the game has not looked anything up yet or has no such key.
const char* GameText(const char* key) {
    void* t = s_lookupTable; if (!t || !o_Lookup || !key) return nullptr;
    const char* r = o_Lookup(t, key);
    if (!r || !strcmp(r, key)) return nullptr;
    for (const char* c = r; *c; c++) if ((unsigned char)*c > ' ') return r;     // a key with no text comes back blank
    return nullptr;
}
static const char* Hook_Lookup(void* table, const char* key) {
    if (table) s_lookupTable = table;
#ifdef SOR_DEV
    if (g_devLookupLog > 0 && key) { LONG n = InterlockedDecrement(&g_devLookupLog); if (n >= 0) Log("dev: lookup %s", key); }
#endif
    if (key && key[0] == 'S' && key[1] == 'O' && key[2] == 'R' && key[3] == '_') { const char* a = Answer(key); if (a) return a; }
    return o_Lookup(table, key);
}

void InstallMenu() {
    static bool done = false; if (done || !GameBuildKnown()) return; done = true;
    if (!Matches(kGetCacheFile, "48895c2410574883ec30ff41284c8d0de404fb00") || !Matches(kStreamWait, "40574883ec3048c7442420feffffff48") ||
        !Matches(kStreamClose, "40534883ec20488bd9e8e2000000488b") || !Matches(kLookup, "40534883ec20488bc2488bd9488bc8ba2083b8ed") ||
        !Matches(kOpenFile, "40534881ec5002000048c7442438feffffff4c8b") || !Matches(kCacheMovie, "405356574881ec4002000048c7442430feffffff")) { Log("Options menu: code not as expected, the mod's rows stay in F10 only"); return; }
    if (MH_CreateHook(Base() + kLookup, (void*)Hook_Lookup, (void**)&o_Lookup) != MH_OK || MH_EnableHook(Base() + kLookup) != MH_OK) { Log("Options menu: text hook failed"); return; }
    if (MH_CreateHook(Base() + kGetCacheFile, (void*)Hook_GetCacheFile, (void**)&o_GetCacheFile) != MH_OK || MH_EnableHook(Base() + kGetCacheFile) != MH_OK) { Log("Options menu: load hook failed"); return; }
    if (MH_CreateHook(Base() + kOpenFile, (void*)Hook_OpenFile, (void**)&o_OpenFile) != MH_OK || MH_EnableHook(Base() + kOpenFile) != MH_OK) { Log("Options menu: open hook failed"); return; }
    Log("Options menu: ready (the mod's rows appear on the Gameplay and Advanced Video pages)");
}
