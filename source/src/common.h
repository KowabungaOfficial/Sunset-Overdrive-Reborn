// Sunset Overdrive Reborn  -  drop-in xinput9_1_0.dll for the PC version of Sunset Overdrive (Steam, 2018 build).
// Sunset.exe keeps its code encrypted on disk and only unpacks it in memory, so nothing here patches the game's own code:
// every feature works through the system libraries the game calls (Direct3D 11, DXGI, Windows, WinSock, Bink, XInput)
// and through the engine's own launch options.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define SOR_VERSION "2.24"
#ifdef SOR_DEV
extern char g_devVersion[16];            // "devversion <text>": this copy says it is another version
#define SOR_SAYS_VERSION (*g_devVersion ? (const char*)g_devVersion : SOR_VERSION)
#else
#define SOR_SAYS_VERSION SOR_VERSION
#endif
#define DXVK_VERSION "3.2.1"

struct Settings {
    // Display
    int   windowMode = 1;        // 0 the game decides, 1 borderless fullscreen, 2 window with a frame
    int   resWidth = 0, resHeight = 0;   // the resolution picked in the mod's Resolution row (0: the game's own Display Resolution)
    int   renderScale = 100;     // percent of that resolution the game renders at (50..200), shown scaled to the window
    int   monitor = 0;           // 0 the one the game opens on, 1.. a numbered monitor
    int   fpsCap = 0;            // 0 off (the game's own 30 / 60 / unlimited), else frames per second
    int   showFps = 0;
    int   clipCursor = 1;        // keep the mouse inside the game window while playing
    int   fov = 0;               // 0 the game's own, else the horizontal field of view in degrees at 16:9 (60..120)
    int   vulkan = 1;            // render through Vulkan (DXVK) instead of DirectX 11
    int   splitRenderer = 0;     // split screen, the other players' copies: 0 the same as player 1's, 1 DirectX 11
    int   fixKeybinds = 1;       // correct the keybind screen's Apply (weapon next/previous swap, changes that do not stick)
    int   fixSaveList = 1;       // only .save files in the game's save list (no "corrupted save" from steam_autocloud.vdf)
    int   fixDofGreen = 1;       // clean up depth of field's output (the green glow and green flicker)
    int   ultrawide = 1;         // wider than 16:9: keep the 16:9 vertical view and widen the sides (Hor+)
    int   taaSharpen = 40;       // TAA Sharpness: contrast-adaptive sharpening while the mod's TAA is on (0 off); nothing sharpens otherwise
    int   antiAliasing = 4;      // 0 off, 1 FXAA (the mod's), 2 SMAA (the mod's), 3 SMAA T2x (the game's), 4 TAA (the mod's) - options.cpp, d3d.cpp
    int   stutterFix = 1;        // SSD stutter fix (stutter.cpp): 0 off, 1 with DirectX 11, 2 always
    int   stutterMBps = 600, stutterBurstMB = 2, stutterLoaderMs = 2, stutterReadbackMs = 12, stutterShaders = 1;
    int   sharperText = 1;         // sharper menu text (uiq.cpp): the game's glyph cache made bigger; 0 the game's own
    int   taaSmaa = 0;           // SMAA fallback: SMAA on each frame under the mod's TAA (edges stay smooth where TAA has no past frames to use; d3d.cpp)
    int   betterTaa = 1;         // Improved SMAA T2x: the mod's two-frame resolve (history clipped, Catmull-Rom, follows the camera; d3d.cpp)
    int   screenShake = 1;       // camera shake (explosions, landings, hits...): 0 none
    int   hudEdges = 1;          // wider than 16:9: the HUD's side elements at the screen's sides (not the middle 16:9)
    int   hudCracks = 1;         // the HUD's cracked-glass art (health bar, minimap, style meter corners)
    // Graphics (the game's own menu still has motion blur, depth of field, film grain, bloom, SSAO, AA, anisotropy)
    int   vignette = 1, lensDirt = 1, lensFlare = 1, colorGrading = 1, outlines = 1, filmGrain = 1;
    int   radialBlur = 1;        // the game's radial blur (the streaks when boosting on rails); 0 off - gfx.cpp
    int   noMotionBlur = 0;      // engine launch option: motion blur off everywhere, cutscenes included
    // Quality of life
    int   skipIntro = 1, muteInBackground = 1, runInBackground = 0, highPriority = 1, screenshotKey = VK_F12;
    // Controls
    int   morePads = 1;          // every controller through SDL, shown to the game as an Xbox pad
    int   inputMode = 1;         // 0 both at once (the game's way), 1 last device used wins, 2 controller only, 3 keyboard and mouse only
    int   drawDistance = 0;      // 0 the game's own .. 3 the farthest
    int   lodDetail = 0;         // 0 the game's own .. 3 the most detail (textures at a distance)
    int   buttonPrompts = 0;     // 0 automatic (the controller in use), 1 Xbox, 2 PlayStation, 3 Nintendo
    int   deadzone = 0;          // extra stick deadzone in percent (0 = the game's own)
    // Gyro aiming (gyro.cpp)
    int   gyroMode = 0;          // 0 off, 1 always, 2 while aiming (left trigger held)
    int   gyroSens = 200;        // real world sensitivity in hundredths: 100 turns the camera by the angle the controller turned
    int   gyroVertical = 100;    // vertical sensitivity, percent of the horizontal
    int   gyroSpace = 0;         // 0 player space, 1 world space, 2 local yaw, 3 local roll, 4 local yaw and roll
    int   gyroInvertX = 0, gyroInvertY = 0;
    int   gyroTighten = 0;       // degrees per second below which turns fade out (0 off)
    int   gyroSmooth = 0;        // degrees per second below which turns are smoothed (0 off)
    int   gyroZoomScale = 1;     // aiming in (a narrower view) lowers the sensitivity in proportion
    int   menuKey = VK_F10;
    // Multiplayer (Chaos Squad over the engine's LAN network layer)
    int   mpMode = 0;            // 0 off, 1 host, 2 join
    char  mpJoin[128] = "";      // host address (IP or name) when joining
    char  mpPeers[256] = "";     // extra addresses that get the LAN game search, comma separated (internet play without a VPN)
    int   upnp = 1;              // open the host's ports on the router automatically
    int   netMode = 0;           // 0 Internet (listen server, P2P when the router port can't be opened), 1 P2P only, 2 your own network only
    int   mpPublic = 0;          // list the game on the world list (else invite code only)
    int   coopFollow = 1;        // a friend in the host's game is brought along when they fall far behind
    int   tpCooldown = 10;       // seconds between a player's teleport requests (tp.cpp; the host's setting rules its game)
    int   tpKey = VK_F6;         // keyboard and mouse: opens a teleport request to answer it (tp.cpp)
    char  playerName[32] = "";   // the name other players see (empty: the Steam name)
    char  playerId[20] = "";     // this PC's own id (made once): guests keep a character for each host by it (guest.cpp)
    int   guestOwnChar = 0;      // a new multiplayer character starts as a copy of your newest story save (else a new character)
    int   mpCharacter = 0;       // the character a player brings to multiplayer (guest.cpp): 0 their story character (their own
                                 // saves, in every mode), 1 their multiplayer character (one, for every host and mode)
    int   gameType = 0;          // hosting: 0 story co-op (up to 4 players), 1 free roam (up to 8; a story mission takes the host and 3: story.cpp), 2 Chaos Squad (up to 8)
    char  splitName[5][32] = {}; // split screen: the names of players 2 to 4 (empty: "Player 2" and so on)
    int   splitOwnSave = 1;
    int   nameChosen = 0;        // the first-time name question was answered (a name, or the default)      // split screen: each other player first loads their own save, then joins (their own hero and gear)
    char  mpArgs[256] = "";      // extra engine options for the multiplayer launch
    // Advanced
    char  extraArgs[512] = "";   // extra engine launch options, every launch
    int   verbose = 0;
    int   updateNotices = 1;     // ask when a newer release is on GitHub (update.cpp); 0 after "never show again"
};
extern Settings cfg;

// main.cpp
void Log(const char* fmt, ...);
void LoadSettings();
void SaveSettings();
const char* ModDir();
const char* GameDir();
bool FromGame(void* ret);                  // the call came from Sunset.exe (not from the mod, Steam or a driver)
bool FromMod(void* ret);
bool RendererIsVulkan(const char** gpu);   // d3d.cpp: running on Vulkan (DXVK)?
void VulkanFellBack();                     // overlay.cpp: the last Vulkan start failed, tell the player
void SaveOneSetting(const char* sec, const char* key, int v);   // write one key now, whatever this run overrides
constexpr int kGameFovDeg = 69;            // the game's own on-foot horizontal field of view at 16:9 (measured)
void DescribeAddress(void* a, char* out, size_t n);   // "module+0xoffset"
void RestartGame();                        // relaunch with the current settings (multiplayer mode, launch options)
extern HMODULE g_self, g_exe;
extern char g_cmdline[2048];               // the engine launch options in effect

// hooks.cpp
bool Hook(void* target, void* detour, void** original, const char* name);
bool HookExport(const char* dll, const char* fn, void* detour, void** original);
void HooksEnable();

// d3d.cpp
void InstallD3D();
bool D3DReady();
void D3DSettingsChanged();
extern float g_fps, g_frameMs;
extern volatile LONG g_shaderCount, g_shaderReflected;
struct EffectStat { const char* name; int shaders; int hits; };
int EffectStats(EffectStat* out, int max);

// menu.cpp: the mod's rows in the game's own Options menu
void InstallMenu();
int  MenuPatchedCount();

// overlay.cpp
void OverlayNotify(const char* text);       // a short message at the bottom of the screen
void OverlayInit(HWND hwnd, void* device, void* context);
void OverlayFrame(void* rtv, unsigned w, unsigned h);
void OverlayShutdown();
bool OverlayOpen();
void OverlayToggle();
LRESULT OverlayWndProc(HWND h, UINT m, WPARAM w, LPARAM l, bool* eaten);
void OverlayPadInput(WORD buttons, SHORT lx, SHORT ly, BYTE lt, BYTE rt);

// display.cpp
void InstallDisplay();
HWND GameWindow();
void DisplayOnSwapChain(HWND hwnd, unsigned w, unsigned h, bool windowed);
bool DisplayForceWindowed();
void DisplayApply();
void InstallResolution();                   // the game's resolution goes through the mod (any shape, render scale)
void ApplyResolution();                     // set the game's resolution again after a change in the mod's rows
bool WindowedBufferSize(UINT reqW, UINT reqH, UINT* w, UINT* h);   // the picture's size in a window (resolution row, render scale)
int  ResolutionList(int (*out)[2], int max); // the monitor's resolutions, largest first
void DisplayPump();
void MuteProcess(bool mute);

// input.cpp (keyboard/mouse side of the input arbitration) and pad.cpp
void InstallInput();
enum { kOwnerAny = 0, kOwnerPad = 1, kOwnerKbm = 2 };
extern volatile LONG g_owner;
void InputSawKbm();                        // keyboard or mouse used
void InputSawPad();                        // a controller used
bool PadBlocksKbm();                       // controller owns the input: hide keyboard/mouse from the game
bool KbmBlocksPad();
void InstallPads();
struct PadInfo { int slot, kind; bool mapped; char name[80]; };
enum { kPadXbox = 0, kPadPlayStation = 1, kPadNintendo = 2, kPadOther = 3 };
int  PadList(PadInfo* out, int max);
extern volatile LONG g_padKind;

// net.cpp
void InstallNet();
void BuildMultiplayerArgs(char* out, size_t n);       // the testers' own options (cfg.mpArgs)
struct NetStatus { int tcpPort, udpPort, discoveryPort; char multicast[32]; char localIp[32]; char publicHint[64]; int upnp; int peers; int sessions; };
void NetGetStatus(NetStatus* s);
// online.cpp: playing together (the game's own LAN session layer, driven by the mod)
struct OnlineInfo { bool ready, inWorld; int phase; int members; };   // phase: 0 offline, 1 hosting, 2 looking, 3 joining, 4 joined
OnlineInfo OnlineGetInfo();
struct WorldListItem { char ip[48]; char name[64]; int players; bool inWorld; char version[16]; int port; char code[16]; char peer[96]; bool lan; int maxPlayers;
    int mm; int mmState; char hostId[20]; char group[20]; unsigned age; };   // age: ms since the game was last heard of   // mm: a matchmade Chaos Squad game (mm.cpp); mmState 0 its lobby, 1 its match is on;
                                                                   // hostId the host's PlayerId; group: the players who started it together (mm.cpp)
const char* PlayerDisplayName();     // names.cpp: the name other players see
int WorldListGet(WorldListItem* out, int max);      // games hosted on this network (worldlist.cpp)
void WorldListStart();
void OnlineHost();
void OnlineFind();
bool OnlineJoin(const char* addressOrCode);
bool OnlineJoinListed(const WorldListItem& g);       // a game from the list (your network or the world list)
int  OnlineList(WorldListItem* out, int max);         // every game found: your network's, then the world list's
void OnlineRefreshList();                             // look for games on the world list again
const char* OnlineStatus();                           // what joining or hosting is doing, for the Multiplayer page
const char* OnlineCode();                             // the invite code while hosting

// The Multiplayer screen (mp.cpp; drawn by overlay.cpp)
struct MpRowView { char label[64]; char value[72]; bool arrows, on, sel; };
// Teleport requests (tp.cpp): what the panel shows. ask: a request to this player (from name, seconds left, how many
// more wait); out: this player's own (1 waiting for the answer, 2 accepted: moving); focus: the panel takes the input.
struct TpView { bool ask; char name[40]; int secs, waiting; bool focus; int choice; bool out; char outName[40]; int outState, outSecs; };
void TpGetView(TpView* v);
struct MpViewData { const char* title; char sub[420]; char status[420]; MpRowView rows[10]; int n; bool more, pad, popup; bool entry, osk; char entryLabel[48]; char text[40]; int kr, kc, caps; const char* hint; };
bool MpOpen(); void MpShow(bool fromPad); void MpView(MpViewData* v); void MpRowRects(const float (*r)[4], int n);
const char* OnlineHowReached();                       // how players reach this game (hosting)
void OnlineLeave();
void InviteEncode(const char* ip, char* out, size_t n);
bool InviteDecode(const char* code, char* ip, size_t n);
const char* NetLocalIp();

// movies.cpp
void InstallMovies();

// gamecode.cpp
void CheckGameBuild();
bool GameBuildKnown();
void InstallFixes();                       // fixes.cpp: bug fixes inside the game's code
void KeybindSelfTest();
bool RunOnGameThread(void (*fn)(void*), void* arg);   // queue work for the game thread (while playing)
long GameTicks();
void UpdateGameHooks();
int  FovHits();
bool FovActive();
extern float g_lastFov, g_lastAspect;

// dump.cpp (developer builds only)
void StartDevDump();
extern int g_instance;                     // 1 for the first copy of the game running, 2.. for more (local multiplayer tests)

static inline bool IEquals(const char* a, const char* b) { return _stricmp(a, b) == 0; }
static inline const char* IFind(const char* hay, const char* needle) {
    if (!hay || !needle) return nullptr; size_t n = strlen(needle);
    for (; *hay; hay++) if (_strnicmp(hay, needle, n) == 0) return hay;
    return nullptr;
}

// coop.cpp: whether memory can be read, from a half-second memory of whole memory regions (cheap; see there).
bool ReadableSoon(const void* p, size_t n);

// Developer builds: the performance tools (perf.cpp). PERF(id) times the rest of the function on this thread; ORIG(call)
// leaves the game's own call (the original function inside a hook) out of the time. Release builds: nothing.
enum { kPfPSSet, kPfPSSmp, kPfCSSet, kPfDispatch, kPfDraw, kPfPresentMod, kPfPresentCall, kPfMap, kPfRead, kPfOtherD3D,
       kPfTick, kPfTickOnline, kPfTickCoop, kPfTickGuest, kPfTickMm, kPfTickTp, kPfTickZone, kPfTickCollect, kPfTickChaos, kPfTickDev, kPfJobs, kPfUi, kPfVQ, kPfMark, kPfCount };
#ifdef SOR_DEV
#include <intrin.h>
extern volatile LONG g_perfOn; void PerfAdd(int id, unsigned long long cycles);
struct PerfScope { int id; unsigned long long t0, acc; bool on;
    explicit PerfScope(int i) : id(i), t0(0), acc(0), on(g_perfOn != 0) { if (on) t0 = __rdtsc(); }
    void Pause() { if (on) acc += __rdtsc() - t0; } void Resume() { if (on) t0 = __rdtsc(); }
    ~PerfScope() { if (on) PerfAdd(id, acc + (__rdtsc() - t0)); } };
#define PERF(id) PerfScope _perf(id)
#define ORIG(x) (_perf.Pause(), (x), _perf.Resume())
// Every VirtualQuery the mod makes, counted and timed (issue #51: these system calls were the 2.14 slowdown).
void PerfVQ(void* ret);
__attribute__((noinline)) static SIZE_T SorVirtualQuery(LPCVOID a, PMEMORY_BASIC_INFORMATION m, SIZE_T n) {
    PERF(kPfVQ); if (g_perfOn) PerfVQ(__builtin_return_address(0)); return ::VirtualQuery(a, m, n); }
#define VirtualQuery SorVirtualQuery
#else
#define PERF(id) ((void)0)
#define ORIG(x) (x)
#endif
