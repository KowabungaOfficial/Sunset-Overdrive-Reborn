// Controllers. This DLL is the xinput9_1_0.dll the game loads, so every controller read goes through here.
// With More Pads on, every pad is read with SDL 3 (built in, 2.04): Xbox, PlayStation (DualSense, DualSense Edge,
// DualShock 4 and 3), Switch Pro, Switch 2 and Joy-Cons, GameCube, Stadia, Luna, 8BitDo, Steam controllers and the
// hundreds in SDL's list and the community list (padmap_data.h), and all of them together are shown to the game as one
// Xbox pad in the first slot. Otherwise Windows' own XInput is used. Controllers with a gyro also aim with it (gyro.cpp).
#include "common.h"
#include <SDL3/SDL.h>
#include "MinHook.h"
#include "padmap_data.h"

struct XPad { WORD b; BYTE lt, rt; SHORT lx, ly, rx, ry; };
struct XState { DWORD packet; XPad pad; };
struct XVib { WORD low, high; };
struct XCaps { BYTE type, sub; WORD flags; XPad pad; XVib vib; };
typedef DWORD (WINAPI *XGet_t)(DWORD, XState*); typedef DWORD (WINAPI *XSet_t)(DWORD, XVib*); typedef DWORD (WINAPI *XCap_t)(DWORD, DWORD, XCaps*);
static XGet_t o_Get; static XSet_t o_Set; static XCap_t o_Cap;
static INIT_ONCE s_sysOnce = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK LoadSystemXInput(PINIT_ONCE, PVOID, PVOID*) {
    char p[MAX_PATH]; GetSystemDirectoryA(p, sizeof p); strcat(p, "\\xinput1_4.dll"); HMODULE m = LoadLibraryA(p);
    if (!m) { GetSystemDirectoryA(p, sizeof p); strcat(p, "\\xinput9_1_0.dll"); m = LoadLibraryA(p); }
    if (m) { o_Get = (XGet_t)GetProcAddress(m, "XInputGetState"); o_Set = (XSet_t)GetProcAddress(m, "XInputSetState"); o_Cap = (XCap_t)GetProcAddress(m, "XInputGetCapabilities"); }
    if (!o_Get) Log("Windows' XInput could not be loaded");
    return TRUE;
}
static void Sys() { InitOnceExecuteOnce(&s_sysOnce, LoadSystemXInput, nullptr, nullptr); }

struct Slot { SDL_Gamepad* gc; SDL_Joystick* js; SDL_JoystickID id; int kind; bool steamVirtual; DWORD connectedAt; char name[80]; char key[200]; XPad pad; LONG vibSent; DWORD vibAt;
              SDL_Haptic* hap; bool rumbleBad, hapTried, rumbleSaid; bool gyro; void* motion; WORD face[4]; };
static const int kMax = 8; static Slot s_slot[kMax]; static CRITICAL_SECTION s_cs;
static XPad s_merged; static DWORD s_mergedPacket = 1; static bool s_any = false; static int s_last = -1;
static XVib s_vib; static LONG s_vibSeq = 0;
static volatile LONG s_state = 0;            // 0 starting, 1 SDL running, -1 SDL off (Windows' XInput only)
volatile LONG g_padKind = kPadXbox;
static const char* KindName(int k) { return k == kPadPlayStation ? "PlayStation" : k == kPadNintendo ? "Nintendo" : k == kPadXbox ? "Xbox" : "other"; }

int PadList(PadInfo* out, int max) {
    int n = 0; if (s_state != 1) return 0; EnterCriticalSection(&s_cs);
    for (int i = 0; i < kMax && n < max; i++) if (s_slot[i].js) { out[n].slot = i; out[n].kind = s_slot[i].kind; strncpy(out[n].name, s_slot[i].name, sizeof out[n].name - 1); out[n].name[sizeof out[n].name - 1] = 0; out[n].mapped = s_slot[i].gc != nullptr; n++; }
    LeaveCriticalSection(&s_cs); return n;
}

// ------------------------------------------------------------ SDL side (one thread)
static int KindOf(SDL_Gamepad* gc) {
    switch (gc ? SDL_GetGamepadType(gc) : SDL_GAMEPAD_TYPE_UNKNOWN) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return kPadPlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: case SDL_GAMEPAD_TYPE_GAMECUBE: return kPadNintendo;
    case SDL_GAMEPAD_TYPE_XBOX360: case SDL_GAMEPAD_TYPE_XBOXONE: return kPadXbox;
    default: return kPadOther;
    }
}
// The game's A, B, X and Y go by what the button says, as SDL 2 did (a Nintendo controller's A is on the right): SDL 3
// names its face buttons by place (south, east, west, north), so each is matched to the game's button by its label.
static void FaceButtons(SDL_Gamepad* gc, WORD* out) {
    static const SDL_GamepadButton face[4] = { SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH };
    static const WORD byPlace[4] = { 0x1000, 0x2000, 0x4000, 0x8000 };
    for (int i = 0; i < 4; i++) {
        WORD m = byPlace[i];
        switch (gc ? SDL_GetGamepadButtonLabel(gc, face[i]) : SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN) {
        case SDL_GAMEPAD_BUTTON_LABEL_A: case SDL_GAMEPAD_BUTTON_LABEL_CROSS: m = 0x1000; break;
        case SDL_GAMEPAD_BUTTON_LABEL_B: case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: m = 0x2000; break;
        case SDL_GAMEPAD_BUTTON_LABEL_X: case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: m = 0x4000; break;
        case SDL_GAMEPAD_BUTTON_LABEL_Y: case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: m = 0x8000; break;
        default: break;
        }
        out[i] = m;
    }
}
// The button pictures follow the controller: the one just plugged in, the one last used, and when one is unplugged the
// newest of those still connected. Steam's virtual gamepad (Steam Input showing another controller as an Xbox pad) only
// counts when it is the only controller, so a PlayStation or Nintendo controller behind it keeps its own pictures.
static void RumbleOff(Slot& s);
static bool RealPadPresent() { for (int i = 0; i < kMax; i++) if (s_slot[i].js && !s_slot[i].steamVirtual) return true; return false; }
static void ShowKindOf(int i, const char* why) {
    if (i < 0 || !s_slot[i].js) return;
    if (s_slot[i].steamVirtual && RealPadPresent()) return;
    if (g_padKind != s_slot[i].kind) { InterlockedExchange(&g_padKind, s_slot[i].kind); Log("Controllers: %s pictures (%s %s)", KindName(s_slot[i].kind), s_slot[i].name, why); }
}
void* GyroNewMotion(); void GyroFreeMotion(void* m);
static void Open(SDL_JoystickID id) {
    int s = 0; while (s < kMax && s_slot[s].js) s++;
    if (s == kMax) { Log("Controller ignored: %d are connected already (%s)", kMax, SDL_GetJoystickNameForID(id)); return; }
    for (int i = 0; i < kMax; i++) if (s_slot[i].js && s_slot[i].id == id) return;
    SDL_Gamepad* gc = SDL_IsGamepad(id) ? SDL_OpenGamepad(id) : nullptr;
    SDL_Joystick* js = gc ? SDL_GetGamepadJoystick(gc) : nullptr;
    if (!js) {
        js = SDL_OpenJoystick(id); if (!js) return;
        if (SDL_GetNumJoystickButtons(js) < 4 || SDL_GetNumJoystickAxes(js) < 2) { Log("Ignored (not a gamepad): %s", SDL_GetJoystickName(js)); SDL_CloseJoystick(js); return; }
    }
    Slot n; memset(&n, 0, sizeof n); n.gc = gc; n.js = js; n.id = id; n.kind = gc ? KindOf(gc) : kPadOther; FaceButtons(gc, n.face);
    const char* nm = gc ? SDL_GetGamepadName(gc) : SDL_GetJoystickName(js); strncpy(n.name, nm ? nm : "Controller", sizeof n.name - 1);
    n.steamVirtual = SDL_GetJoystickVendor(js) == 0x28DE || strstr(n.name, "Steam Virtual") != nullptr; n.connectedAt = GetTickCount();
    // Which controller this is, the same in every copy of the game (split screen hands it to one player's copy): its
    // device path, or else its name and how many of that name came before it.
    { const char* path = SDL_GetJoystickPath(js);
      if (path && *path) snprintf(n.key, sizeof n.key, "%s", path);
      else { int same = 0; for (int i = 0; i < kMax; i++) if (s_slot[i].js && !strcmp(s_slot[i].name, n.name)) same++; snprintf(n.key, sizeof n.key, "%s#%d", n.name, same); } }
    if (gc) SDL_SetGamepadPlayerIndex(gc, 0);
    // The gyro (and the accelerometer, which keeps the gyro's drift in check): read only from a controller that has one.
    if (gc && SDL_GamepadHasSensor(gc, SDL_SENSOR_GYRO) && SDL_SetGamepadSensorEnabled(gc, SDL_SENSOR_GYRO, true)) {
        SDL_SetGamepadSensorEnabled(gc, SDL_SENSOR_ACCEL, true); n.gyro = true; n.motion = GyroNewMotion(); }
    bool rumble = SDL_GetBooleanProperty(SDL_GetJoystickProperties(js), SDL_PROP_JOYSTICK_CAP_RUMBLE_BOOLEAN, false);
    EnterCriticalSection(&s_cs); s_slot[s] = n; LeaveCriticalSection(&s_cs);
    Log("Controller connected: %s (%s%s%s%s%s)", n.name, KindName(n.kind), gc ? "" : ", no button map: guessed layout", n.steamVirtual ? ", Steam's virtual pad" : "",
        rumble ? ", vibrates" : ", its driver reports no vibration", n.gyro ? ", gyro" : "");
    if (!n.steamVirtual || !RealPadPresent()) { if (s_last >= 0 && s_last != s && s_slot[s_last].js) RumbleOff(s_slot[s_last]); s_last = s; }
    ShowKindOf(s, "plugged in");
}
static void Close(SDL_JoystickID id) {
    for (int i = 0; i < kMax; i++) if (s_slot[i].js && s_slot[i].id == id) {
        Slot old = s_slot[i]; if (s_last == i) s_last = -1; EnterCriticalSection(&s_cs); memset(&s_slot[i], 0, sizeof s_slot[i]); LeaveCriticalSection(&s_cs);
        if (old.hap) SDL_CloseHaptic(old.hap);
        if (old.motion) GyroFreeMotion(old.motion);
        if (old.gc) SDL_CloseGamepad(old.gc); else SDL_CloseJoystick(old.js);
        Log("Controller disconnected: %s", old.name);
        int best = -1; for (int k = 0; k < kMax; k++) if (s_slot[k].js && (!s_slot[k].steamVirtual || !RealPadPresent()) && (best < 0 || s_slot[k].connectedAt > s_slot[best].connectedAt)) best = k;
        if (s_last < 0) s_last = best;
        int show = s_last >= 0 ? s_last : best;
        if (show >= 0) ShowKindOf(show, "still connected");
        else if (g_padKind != kPadXbox) { InterlockedExchange(&g_padKind, kPadXbox); Log("Controllers: none left, Xbox pictures"); }
    }
}
// Vibration: through the controller's own driver in SDL (XInput, the PlayStation and Nintendo drivers, DirectInput force
// feedback), and for a controller whose driver says no, through SDL's force feedback (haptic) side instead.
static void Rumble(Slot& s, WORD low, WORD high, Uint32 ms) {
    if (!s.rumbleBad) {
        bool r = s.gc ? SDL_RumbleGamepad(s.gc, low, high, ms) : SDL_RumbleJoystick(s.js, low, high, ms);
        if (r) { if ((low || high) && !s.rumbleSaid) { s.rumbleSaid = true; Log("Controllers: %s vibrates (%u, %u)", s.name, low, high); } return; }
        s.rumbleBad = true; Log("Controllers: %s does not vibrate through its driver (%s): trying force feedback", s.name, SDL_GetError());
    }
    if (!s.hapTried) {
        s.hapTried = true;
        if (SDL_WasInit(SDL_INIT_HAPTIC) || SDL_InitSubSystem(SDL_INIT_HAPTIC)) s.hap = SDL_OpenHapticFromJoystick(s.js);
        if (s.hap && SDL_HapticRumbleSupported(s.hap) && SDL_InitHapticRumble(s.hap)) Log("Controllers: %s vibrates through force feedback", s.name);
        else { if (s.hap) SDL_CloseHaptic(s.hap); s.hap = nullptr; Log("Controllers: %s has no vibration Windows can reach", s.name); }
    }
    if (s.hap) { float st = (low > high ? low : high) / 65535.0f; if (st > 0 && ms) SDL_PlayHapticRumble(s.hap, st, ms); else SDL_StopHapticRumble(s.hap); }
}
static void RumbleOff(Slot& s) { Rumble(s, 0, 0, 0); }
static SHORT Neg(Sint16 v) { return v == -32768 ? 32767 : (SHORT)-v; }
static BYTE Trig(Sint16 v) { return v <= 0 ? 0 : (BYTE)((v * 255 + 16383) / 32767); }
static void Read(Slot& s, XPad& p) {
    memset(&p, 0, sizeof p);
    if (SDL_Gamepad* g = s.gc) {
        static const SDL_GamepadButton face[4] = { SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH };
        for (int i = 0; i < 4; i++) if (SDL_GetGamepadButton(g, face[i])) p.b |= s.face[i];
        static const struct { SDL_GamepadButton b; WORD m; } map[] = {
            { SDL_GAMEPAD_BUTTON_BACK, 0x20 }, { SDL_GAMEPAD_BUTTON_START, 0x10 }, { SDL_GAMEPAD_BUTTON_LEFT_STICK, 0x40 }, { SDL_GAMEPAD_BUTTON_RIGHT_STICK, 0x80 },
            { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0x100 }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 0x200 }, { SDL_GAMEPAD_BUTTON_DPAD_UP, 1 },
            { SDL_GAMEPAD_BUTTON_DPAD_DOWN, 2 }, { SDL_GAMEPAD_BUTTON_DPAD_LEFT, 4 }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 8 },
            { SDL_GAMEPAD_BUTTON_TOUCHPAD, 0x20 }, { SDL_GAMEPAD_BUTTON_MISC1, 0x20 } };
        for (auto& m : map) if (SDL_GetGamepadButton(g, m.b)) p.b |= m.m;
        p.lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);  p.ly = Neg(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY));
        p.rx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX); p.ry = Neg(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY));
        p.lt = Trig(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER)); p.rt = Trig(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
        return;
    }
    SDL_Joystick* j = s.js; static const WORD bm[12] = { 0x1000, 0x2000, 0x4000, 0x8000, 0x100, 0x200, 0, 0, 0x20, 0x10, 0x40, 0x80 };
    int nb = SDL_GetNumJoystickButtons(j); for (int i = 0; i < 12 && i < nb; i++) if (SDL_GetJoystickButton(j, i)) p.b |= bm[i];
    if (nb > 7) { p.lt = SDL_GetJoystickButton(j, 6) ? 255 : 0; p.rt = SDL_GetJoystickButton(j, 7) ? 255 : 0; }
    int na = SDL_GetNumJoystickAxes(j); p.lx = SDL_GetJoystickAxis(j, 0); p.ly = Neg(SDL_GetJoystickAxis(j, 1));
    if (na >= 4) { p.rx = SDL_GetJoystickAxis(j, 2); p.ry = Neg(SDL_GetJoystickAxis(j, 3)); }
    if (SDL_GetNumJoystickHats(j) > 0) { Uint8 h = SDL_GetJoystickHat(j, 0); if (h & SDL_HAT_UP) p.b |= 1; if (h & SDL_HAT_DOWN) p.b |= 2; if (h & SDL_HAT_LEFT) p.b |= 4; if (h & SDL_HAT_RIGHT) p.b |= 8; }
}
static bool Active(const XPad& a, const XPad& b) {
    if (b.b & ~a.b) return true;
    auto big = [](int v) { return v > 20000 || v < -20000; };
    return (big(b.lx) && !big(a.lx)) || (big(b.ly) && !big(a.ly)) || (big(b.rx) && !big(a.rx)) || (big(b.ry) && !big(a.ry)) || (b.lt > 128 && a.lt <= 128) || (b.rt > 128 && a.rt <= 128);
}
#ifdef SOR_DEV
// Developer test: "vjoy ps5|ps4|switch|xbox|off" plugs a virtual controller into SDL (SDL's own virtual joystick driver,
// with a real controller's USB ids, so SDL names its type the same way), or unplugs them all. The PlayStation and
// Switch ones have a gyro and an accelerometer: "vgyro <yaw> <pitch> <ms>" turns them (degrees per second, yaw positive
// to the left, pitch positive up), lying flat otherwise.
static volatile LONG s_vjoyReq = 0; static SDL_Joystick* s_vjoy[8]; static int s_vjoyN = 0;
static volatile LONG s_vgYaw = 0, s_vgPitch = 0; static volatile LONGLONG s_vgUntil = 0;
void DevVirtualJoystick(const char* what) {
    LONG r = !what ? 0 : !_stricmp(what, "ps5") ? 1 : !_stricmp(what, "ps4") ? 2 : !_stricmp(what, "switch") ? 3 : !_stricmp(what, "xbox") ? 4 : !_stricmp(what, "off") ? 5 : 0;
    if (!r) { Log("dev: vjoy ps5|ps4|switch|xbox|off"); return; } InterlockedExchange(&s_vjoyReq, r);
}
void DevVirtualGyro(float yaw, float pitch, int ms) {
    InterlockedExchange(&s_vgYaw, (LONG)(yaw * 1000)); InterlockedExchange(&s_vgPitch, (LONG)(pitch * 1000));
    InterlockedExchange64(&s_vgUntil, (LONGLONG)GetTickCount64() + ms); Log("dev: virtual gyro %.1f %.1f deg/s for %d ms", yaw, pitch, ms);
}
static void VirtualJoystickJob() {
    LONG r = InterlockedExchange(&s_vjoyReq, 0);
    if (r == 5) { int n = 0; for (int i = 0; i < s_vjoyN; i++) if (s_vjoy[i]) { SDL_JoystickID id = SDL_GetJoystickID(s_vjoy[i]); SDL_CloseJoystick(s_vjoy[i]); if (SDL_DetachVirtualJoystick(id)) n++; s_vjoy[i] = nullptr; }
        s_vjoyN = 0; Log("dev: %d virtual controller(s) unplugged", n); }
    else if (r) {
        static const struct { Uint16 vid, pid; const char* name; bool imu; } ids[] = { { 0x054C, 0x0CE6, "DualSense_virtual", true }, { 0x054C, 0x09CC, "DualShock4_virtual", true },
            { 0x057E, 0x2009, "SwitchPro_virtual", true }, { 0x045E, 0x0B12, "XboxSeries_virtual", false } };     // no spaces: "splitpad <name>#0" can name them
        static const SDL_VirtualJoystickSensorDesc sensors[2] = { { SDL_SENSOR_GYRO, 250.0f }, { SDL_SENSOR_ACCEL, 250.0f } };
        SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d); d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1; d.vendor_id = ids[r - 1].vid; d.product_id = ids[r - 1].pid; d.name = ids[r - 1].name;
        if (ids[r - 1].imu) { d.nsensors = 2; d.sensors = sensors; }
        d.Rumble = [](void*, Uint16 lo, Uint16 hi) -> bool { static int n = 0; static Uint16 plo = 1, phi = 1; if ((lo != plo || hi != phi) && n < 60) { n++; Log("dev: the virtual controller vibrates %u %u", lo, hi); } plo = lo; phi = hi; return true; };
        SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
        if (id && s_vjoyN < 8) s_vjoy[s_vjoyN++] = SDL_OpenJoystick(id);       // kept open to send its sensors
        Log("dev: virtual controller %s %s", ids[r - 1].name, id ? "plugged in" : SDL_GetError());
    }
    // the virtual controllers' sensors: flat on a table (gravity up the Y axis), turning as asked
    static ULONGLONG next = 0; ULONGLONG now = GetTickCount64(); if (!s_vjoyN || now < next) return; next = now + 4;
    float g[3] = { 0, 0, 0 }, a[3] = { 0, SDL_STANDARD_GRAVITY, 0 };
    if ((LONGLONG)now < s_vgUntil) { g[0] = s_vgPitch / 1000.f * 0.0174533f; g[1] = s_vgYaw / 1000.f * 0.0174533f; }
    Uint64 ts = SDL_GetTicksNS();
    for (int i = 0; i < s_vjoyN; i++) if (s_vjoy[i]) { SDL_SendJoystickVirtualSensorData(s_vjoy[i], SDL_SENSOR_GYRO, ts, g, 3); SDL_SendJoystickVirtualSensorData(s_vjoy[i], SDL_SENSOR_ACCEL, ts, a, 3); }
}
#endif
// Split screen: each player's copy reads one controller. Controllers count in the order they were plugged in (Steam's
// virtual controllers only when there is no real one). -1 every controller, -2 none, else the slot of the n-th.
extern int g_padOnly; extern char g_padKey[200];
bool SplitJoinOpen(); void SplitJoinPad(const char* key, const char* name, int kind, WORD pressed);
bool StoryPickOpen(); void StoryPickPad(WORD pressed); bool UpdatePromptOpen(); void UpdatePromptPad(WORD pressed); bool OverlayOpen();
bool MpOpen(); void MpPad(WORD pressed);
static int OnlySlot() {
    if (*g_padKey) { for (int i = 0; i < kMax; i++) if (s_slot[i].js && !strcmp(s_slot[i].key, g_padKey)) return i; return -3; }   // this player's controller
    if (g_padOnly == -1) return -1; if (g_padOnly < 0) return -3;
    int order[kMax], n = 0; bool real = RealPadPresent();
    for (int i = 0; i < kMax; i++) if (s_slot[i].js && (!s_slot[i].steamVirtual || !real)) order[n++] = i;
    for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) if (s_slot[order[b]].connectedAt < s_slot[order[a]].connectedAt) { int t = order[a]; order[a] = order[b]; order[b] = t; }
    return g_padOnly < n ? order[g_padOnly] : -3;
}
int PadCount() { int n = 0; bool real = RealPadPresent(); for (int i = 0; i < kMax; i++) if (s_slot[i].js && (!s_slot[i].steamVirtual || !real)) n++; return n; }
void GyroSample(void* motion, const float* gyroRad, const float* accelMs2, float dt, bool use, BYTE lt, const char* name);
static int s_gyroFor = -1;          // the slot whose gyro aims (the controller in use, or this player's own)
static void SensorEvent(const SDL_GamepadSensorEvent& e) {
    static float accel[kMax][3]; static Uint64 lastTs[kMax];
    for (int i = 0; i < kMax; i++) {
        Slot& s = s_slot[i]; if (!s.js || s.id != e.which || !s.motion) continue;
        if (e.sensor == SDL_SENSOR_ACCEL) { memcpy(accel[i], e.data, sizeof accel[i]); return; }
        if (e.sensor != SDL_SENSOR_GYRO) return;
        float dt = lastTs[i] && e.sensor_timestamp > lastTs[i] ? (float)((e.sensor_timestamp - lastTs[i]) * 1e-9) : 0.004f; lastTs[i] = e.sensor_timestamp;
        if (dt > 0.05f) dt = 0.05f;
        GyroSample(s.motion, e.data, accel[i], dt, i == s_gyroFor, s.pad.lt, s.name);
        return;
    }
}
static DWORD WINAPI PadThread(void*) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_GAMEINPUT, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "1");       // PlayStation controllers: vibration and the gyro need the full reports
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD | SDL_INIT_HAPTIC | SDL_INIT_SENSOR) && !SDL_Init(SDL_INIT_GAMEPAD)) { Log("Controller library could not start (%s): Windows' XInput only", SDL_GetError()); InterlockedExchange(&s_state, -1); return 0; }
    static uint8_t raw[PADMAP_RAW + 64]; extern size_t InflateZ(const uint8_t*, size_t, uint8_t*, size_t);
    size_t n = InflateZ(kPadMap, sizeof kPadMap, raw, sizeof raw); int added = n ? SDL_AddGamepadMappingsFromIO(SDL_IOFromConstMem(raw, n), true) : -1;
    char user[MAX_PATH]; snprintf(user, sizeof user, "%s\\gamecontrollerdb.txt", ModDir()); int mine = GetFileAttributesA(user) != INVALID_FILE_ATTRIBUTES ? SDL_AddGamepadMappingsFromFile(user) : 0;
    int v = SDL_GetVersion();
    Log("Controllers: SDL %d.%d.%d with %d community button maps%s", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v), added, mine > 0 ? " and your gamecontrollerdb.txt" : "");
    { int k = 0; SDL_JoystickID* ids = SDL_GetJoysticks(&k); for (int i = 0; ids && i < k; i++) Open(ids[i]); SDL_free(ids); }
    SDL_Event e; while (SDL_PollEvent(&e)) {}
    InterlockedExchange(&s_state, 1);
    for (;;) {
#ifdef SOR_DEV
        VirtualJoystickJob();
#endif
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_JOYSTICK_ADDED) Open(e.jdevice.which);
            else if (e.type == SDL_EVENT_JOYSTICK_REMOVED) Close(e.jdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE) SensorEvent(e.gsensor);
        }
        DWORD now = GetTickCount(); XPad all; memset(&all, 0, sizeof all); bool any = false;
        int only = OnlySlot();
        bool joining = SplitJoinOpen(), picking = !joining && StoryPickOpen(), updating = !joining && !picking && UpdatePromptOpen() && !OverlayOpen();
        bool mp = !joining && !picking && !updating && MpOpen() && !OverlayOpen();
        for (int i = 0; i < kMax; i++) {
            Slot& s = s_slot[i]; if (!s.js) continue;
            if (picking) { XPad p; Read(s, p); WORD pressed = p.b & ~s.pad.b; s.pad = p;      // the story mission picker: every controller, to it only
                if (pressed && (!s.steamVirtual || !RealPadPresent())) StoryPickPad(pressed); any = true; continue; }
            if (updating) { XPad p; Read(s, p); WORD pressed = p.b & ~s.pad.b; s.pad = p;     // the update question: every controller, to it only
                if (pressed && (!s.steamVirtual || !RealPadPresent())) UpdatePromptPad(pressed); any = true; continue; }
            if (mp) { XPad p; Read(s, p); WORD pressed = p.b & ~s.pad.b; s.pad = p;               // the Multiplayer screen: every controller, to it only
                if (pressed && (!s.steamVirtual || !RealPadPresent())) { InputSawPad(); MpPad(pressed); } any = true; continue; }
            if (joining) { XPad p; Read(s, p); WORD pressed = p.b & ~s.pad.b; s.pad = p;          // split screen's join screen: every controller, to it only
                if (pressed && (!s.steamVirtual || !RealPadPresent())) SplitJoinPad(s.key, s.name, s.kind, pressed); any = true; continue; }   // still connected, nothing pressed
            if (only != -1 && i != only) continue;
            XPad p; Read(s, p); any = true;
            if (memcmp(&p, &s.pad, sizeof p)) {
                if (Active(s.pad, p)) { InputSawPad(); if (s_last != i && (!s.steamVirtual || !RealPadPresent())) { if (s_last >= 0 && s_slot[s_last].js) RumbleOff(s_slot[s_last]); s_last = i; s.vibSent = s_vibSeq - 1; }
                    ShowKindOf(i, "in use"); }
                s.pad = p;
            }
            all.b |= p.b; if (p.lt > all.lt) all.lt = p.lt; if (p.rt > all.rt) all.rt = p.rt;
            auto pick = [](SHORT& a, SHORT v) { if (abs(v) > abs(a)) a = v; }; pick(all.lx, p.lx); pick(all.ly, p.ly); pick(all.rx, p.rx); pick(all.ry, p.ry);
        }
        EnterCriticalSection(&s_cs); if (any != s_any || memcmp(&all, &s_merged, sizeof all)) { s_merged = all; s_mergedPacket++; } s_any = any; LeaveCriticalSection(&s_cs);
        if (s_last < 0 || !s_slot[s_last].js) for (int i = 0; i < kMax; i++) if (s_slot[i].js) { s_last = i; break; }
        // Vibration goes to one controller: this player's own in split screen, else the one last used. A controller
        // that stops being the one is stopped.
        int target = only >= 0 ? only : only == -1 ? s_last : -1; static int rumbling = -1;
        s_gyroFor = target >= 0 && s_slot[target].gyro ? target : -1;
        if (s_gyroFor < 0 && only == -1) for (int i = 0; i < kMax; i++) if (s_slot[i].js && s_slot[i].gyro && !s_slot[i].steamVirtual) { s_gyroFor = i; break; }
        if (target != rumbling) { if (rumbling >= 0 && s_slot[rumbling].js) RumbleOff(s_slot[rumbling]); rumbling = target; if (target >= 0) s_slot[target].vibSent = s_vibSeq - 1; }
        if (target >= 0 && s_slot[target].js) { Slot& s = s_slot[target]; LONG seq = s_vibSeq; bool on = s_vib.low || s_vib.high;
            if (seq != s.vibSent || (on && now - s.vibAt > 1000)) {
                s.vibSent = seq; s.vibAt = now;
                Rumble(s, s_vib.low, s_vib.high, on ? 2000 : 0);
            } }
        Sleep(1);
    }
}

// ------------------------------------------------------------ what the game sees
static bool Sdl() { return s_state == 1 && cfg.morePads; }
static void Deadzone(SHORT& x, SHORT& y) {
    if (cfg.deadzone <= 0) return;
    float fx = x / 32767.f, fy = y / 32767.f, m = sqrtf(fx * fx + fy * fy), dz = cfg.deadzone / 100.f;
    if (m <= dz) { x = y = 0; return; }
    float s = (m - dz) / (1 - dz) / m; fx *= s; fy *= s;
    auto c = [](float v) { return (SHORT)(v > 1 ? 32767 : v < -1 ? -32767 : v * 32767); }; x = c(fx); y = c(fy);
}
static DWORD s_neutralPacket = 0; static bool s_wasBlocked = false;
// Developer test hook (dev.cpp): a virtual controller pressed by commands, added to the real ones.
static volatile LONG s_vb = 0, s_vlx = 0, s_vly = 0, s_vrx = 0, s_vry = 0, s_vlt = 0, s_vrt = 0; static DWORD s_vpacket = 1;
void DevPad(int buttons, int lx, int ly, int rx, int ry, int lt, int rt) {
    InterlockedExchange(&s_vb, buttons); InterlockedExchange(&s_vlx, lx); InterlockedExchange(&s_vly, ly); InterlockedExchange(&s_vrx, rx); InterlockedExchange(&s_vry, ry);
    InterlockedExchange(&s_vlt, lt); InterlockedExchange(&s_vrt, rt); s_vpacket++; if (buttons || lx || ly || rx || ry || lt || rt) InputSawPad();
}
static volatile LONG s_vconnected = 0;
// The game looks for new controllers when Windows says a device arrived: say so for the virtual one.
void DevPadConnect() {
    if (InterlockedExchange(&s_vconnected, 1)) return;
    struct { DWORD size, type, reserved; GUID cls; wchar_t name[2]; } static dev = { sizeof dev, 5 /* DBT_DEVTYP_DEVICEINTERFACE */, 0,
        { 0x4D1E55B2, 0xF16F, 0x11CF, { 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } }, { 0 } };
    if (HWND w = GameWindow()) { PostMessageW(w, WM_DEVICECHANGE, 0x8000 /* DBT_DEVICEARRIVAL */, (LPARAM)&dev); PostMessageW(w, WM_DEVICECHANGE, 0x0007 /* DBT_DEVNODES_CHANGED */, 0); }
    Log("Controllers: a virtual controller is connected (for the mod's own button press)");
}
// Any controller plugged in (for "Controller only": without one, the keyboard and mouse must keep working).
bool PadConnected() { for (int i = 0; i < kMax; i++) if (s_slot[i].js) return true; return s_vconnected != 0; }
static volatile LONG s_gameCalls[4];
int PadCalls(int i) { return i >= 0 && i < 4 ? (int)s_gameCalls[i] : 0; }
// Matchmade Chaos Squad (mm.cpp): the game gets a button pressed for a moment (the host starting the match's first
// mission at its marker). With no controller plugged in, a virtual one is connected for it (it stays connected and
// presses nothing else: a controller that went away would pause the game).
static volatile LONG s_gameB = 0; static volatile ULONGLONG s_gameFrom = 0, s_gameUntil = 0; static DWORD s_gamePacket = 0;
bool KbmBlocksPad(); bool InWorld();
// The game's local players (four slots; the first is this PC's player) and the devices bound to each: the game takes a
// device's buttons only for the player it is bound to (1 keyboard, 2 mouse, 3 controller: 0x30000 + its number). A
// game started with no controller plugged in gave its player the keyboard and mouse but no controller, and a controller
// connected later (the mod's virtual one too) was bound to no one: its buttons did nothing in the world (the Chaos Squad
// mission's Y, even Start) while the keyboard's worked. So while in the world: a player with no controller, controller
// 1 connected and nobody else's, gets it (as the game's own sign-in gives it). True: the player has controller 1.
static uint8_t* Base() { return (uint8_t*)g_exe; }
static const uint32_t kLocalUsers = 0x427b488, kUserSize = 0x190, kBindDevice = 0x19720a0, kPadState = 0x195f580;
static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi; if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (uint8_t*)p + n <= (uint8_t*)mi.BaseAddress + mi.RegionSize;
}
static int* UserDevices(int u) {       // the player's devices by kind (index 1..4); null when not there
    uint8_t* user = Base() + kLocalUsers + u * kUserSize; if (!Readable(user, kUserSize)) return nullptr;
    int* d = *(int**)(user + 8 + 0x28); return Readable(d, 20) ? d : nullptr;
}
static bool UserSignedIn(int u) { return (*(uint32_t*)(Base() + kLocalUsers + u * kUserSize + 0x15c) & 1) != 0; }
static bool BindOk() {
    static int ok = -1; if (ok >= 0) return ok == 1;
    uint8_t* p = Base() + kBindDevice; static const uint8_t want[] = { 0x48,0x89,0x5c,0x24,0x08,0x89,0x54,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x8b,0xda };
    uint8_t* q = Base() + kPadState; static const uint8_t want2[] = { 0x48,0x83,0xec,0x28,0xe8 };
    ok = GameBuildKnown() && Readable(p, sizeof want) && !memcmp(p, want, sizeof want) && Readable(q, sizeof want2) && !memcmp(q, want2, sizeof want2) ? 1 : 0;
    return ok == 1;
}
// Game thread only (it calls the game).
bool PadKeepPlayerController() {
    if (cfg.inputMode == 3 || !BindOk() || !InWorld()) return true;      // (nothing to do, or nothing known)
    int* me = UserDevices(0); if (!me || !UserSignedIn(0)) return true;
    if (me[3]) return me[3] == 0x30000;
    for (int u = 1; u < 4; u++) { int* o = UserDevices(u); if (o && o[3] == 0x30000) return false; }      // another player's
    if (((int (*)(int))(Base() + kPadState))(0) != 1) return false;     // controller 1 is not connected (yet)
    ((bool (*)(void*, uint32_t, int))(Base() + kBindDevice))(Base() + kLocalUsers + 8, 0x30000, 0);
    static int n = 0; if (n++ < 10) Log("Controllers: controller 1 was connected but the game had given it to no player: it is yours now%s", me[3] == 0x30000 ? "" : " (the game did not take it)");
    return me[3] == 0x30000;
}
#ifdef SOR_DEV
void DevUsers() {
    for (int u = 0; u < 4; u++) { int* d = UserDevices(u); uint8_t* user = Base() + kLocalUsers + u * kUserSize;
        Log("dev: local player %d: flags %08x, devices %05x %05x %05x %05x", u, Readable(user, kUserSize) ? *(uint32_t*)(user + 0x15c) : 0, d ? d[1] : -1, d ? d[2] : -1, d ? d[3] : -1, d ? d[4] : -1); }
    if (BindOk()) Log("dev: controller 1 state %d", ((int (*)(int))(Base() + kPadState))(0));
}
#endif
bool PadPressForGame(int buttons, int ms) {
    if (cfg.inputMode == 3) return false;                 // Keyboard and Mouse Only: the game is given no controller input
    bool real = false; for (int i = 0; i < kMax; i++) if (s_slot[i].js) real = true;
    XState t = {}; if (!real && o_Get && o_Get(0, &t) == ERROR_SUCCESS) real = true;
    ULONGLONG at = GetTickCount64();
    if (!real && !s_vconnected) { DevPadConnect(); at += 1500; }     // the game looks for the new controller first
    if (!PadKeepPlayerController() && at < GetTickCount64() + 2500) at = GetTickCount64() + 2500;   // not the player's yet: online.cpp binds it within a second
    s_gameFrom = at; s_gameUntil = at + (ULONGLONG)ms; InterlockedExchange(&s_gameB, buttons); s_gamePacket += 100;
    InputSawPad();                                         // "Last Used": the controller is the one in use for the press
    return true;
}
static bool VirtualPad(DWORD i, XState* s, DWORD e) {
    if (i == 0 && s && s_gameB) {
        ULONGLONG now = GetTickCount64();
        if (now >= s_gameUntil) InterlockedExchange(&s_gameB, 0);
        else if (now >= s_gameFrom && (e == ERROR_SUCCESS || s_vconnected)) { if (e != ERROR_SUCCESS) memset(s, 0, sizeof *s); s->pad.b |= (WORD)s_gameB; s->packet += s_gamePacket; return true; }
    }
#ifndef SOR_DEV
    if (i == 0 && s && s_vconnected && e != ERROR_SUCCESS) { memset(s, 0, sizeof *s); s->packet = 1; return true; }
#endif
#ifdef SOR_DEV
    if (i != 0 || !s || !s_vconnected) return false;      // once connected it stays connected (no "controller disconnected")
    bool any = s_vb || s_vlx || s_vly || s_vrx || s_vry || s_vlt || s_vrt; static bool was = false;
    if (e != ERROR_SUCCESS) memset(s, 0, sizeof *s);
    s->pad.b |= (WORD)s_vb; if (s_vlx || s_vly) { s->pad.lx = (SHORT)s_vlx; s->pad.ly = (SHORT)s_vly; } if (s_vrx || s_vry) { s->pad.rx = (SHORT)s_vrx; s->pad.ry = (SHORT)s_vry; }
    if (s_vlt) s->pad.lt = (BYTE)s_vlt; if (s_vrt) s->pad.rt = (BYTE)s_vrt; s->packet += s_vpacket * 1000; was = any; return true;
#else
    (void)i; (void)s; (void)e; return false;
#endif
}
static void Chord(const XPad& p) {   // Back + Start together opens / closes the mod menu
    static WORD prev; WORD both = 0x30;
    if ((p.b & both) == both && (prev & both) != both) OverlayToggle();
    prev = p.b;
}
// Windows' XInput (More Pads off): in split screen this player's controller is Windows' controller g_padOnly, shown to
// the game as its first; the game's other slots are empty.
static DWORD PlayerPad(DWORD i) { if (g_padOnly == -1) return i; return i != 0 || g_padOnly < 0 || g_padOnly > 3 ? 99 : (DWORD)g_padOnly; }
static DWORD WINAPI GameGetState(DWORD i, XState* s) {
    DWORD e; Sys();
    if (FromMod(__builtin_return_address(0))) return o_Get ? o_Get(i, s) : ERROR_DEVICE_NOT_CONNECTED;   // the controller library itself (old Windows without xinput1_4)
    if (i < 4) InterlockedIncrement(&s_gameCalls[i]);
    if (!Sdl()) {
        DWORD pi = PlayerPad(i);                 // split screen: this player's controller only
        e = pi < 4 && o_Get ? o_Get(pi, s) : ERROR_DEVICE_NOT_CONNECTED;
        if (e == ERROR_SUCCESS && s && i == 0) { static XPad prev; if (Active(prev, s->pad)) InputSawPad(); prev = s->pad; }
    } else { e = ERROR_DEVICE_NOT_CONNECTED; if (i == 0 && s) { EnterCriticalSection(&s_cs); if (s_any) { s->packet = s_mergedPacket; s->pad = s_merged; e = ERROR_SUCCESS; } LeaveCriticalSection(&s_cs); } }
    if (VirtualPad(i, s, e)) e = ERROR_SUCCESS;
    bool upd = UpdatePromptOpen() && !OverlayOpen(), mps = !upd && MpOpen() && !OverlayOpen();
    extern bool TpFocused(); extern void TpPad(WORD); extern WORD TpPadChord(WORD, WORD); bool tpf = !upd && !mps && !OverlayOpen() && TpFocused();
    bool prompt = upd || mps || tpf;      // the update question, the Multiplayer screen and an open teleport panel take the game's own controller reads too (Xbox pads without SDL)
    static WORD prevB = 0; static bool wasPrompt = false;
    if (e != ERROR_SUCCESS || !s) { if (i == 0) { wasPrompt = prompt; prevB = 0; } return e; }   // a controller connected while it is open: its first press counts
    if (prompt && i == 0) { if (!wasPrompt) prevB = s->pad.b;          // a button held when it opened (A on MULTIPLAYER) is not a press
        WORD pressed = s->pad.b & ~prevB; prevB = s->pad.b; if (pressed) { if (upd) UpdatePromptPad(pressed); else if (mps) MpPad(pressed); else TpPad(pressed); } }
    // a button that closed the update question or the Multiplayer screen (A on CLOSE, B) stays away from the game
    // until it is let go: it would otherwise press the menu item under it (MULTIPLAYER again)
    static WORD swallow = 0;
    // a teleport request: Back + A accepts, Back + B declines (or cancels this player's own), Back + Y opens the panel;
    // those buttons stay away from the game until they are let go
    // While a request is shown, Back itself waits: let go alone it reaches the game then (a short press: the map), so a
    // chord never also opens the game's map; with A / B / Y (or Start: the mod menu) it never does.
    WORD raw = s->pad.b; static bool backHold = false, backUsed = false; static int backReplay = 0;
    extern bool TpPanelShown();
    if (i == 0 && !prompt && !OverlayOpen()) { static WORD prevC = 0; WORD pr = raw & ~prevC; prevC = raw;
        if ((pr & 0x20) && TpPanelShown()) { backHold = true; backUsed = false; }
        if (pr) { WORD sw = TpPadChord(raw, pr); if (sw) { swallow |= sw & ~0x20; backUsed = true; } if (backHold && (pr & ~0x20)) backUsed = true; }
        if (backHold) { if (raw & 0x20) s->pad.b &= ~0x20; else { backHold = false; if (!backUsed) backReplay = 4; } } }
    if (i == 0) { if (wasPrompt && !prompt) swallow = s->pad.b; swallow &= s->pad.b; if (!prompt) s->pad.b &= ~swallow; wasPrompt = prompt; }
    // (the game reads a controller only when its packet number changes: a held or replayed Back counts as a change)
    static DWORD pktAdd = 0; static bool wasHeld = false, wasReplay = false;
    if (i == 0) { bool replay = !prompt && backReplay > 0; if (replay) { s->pad.b |= 0x20; backReplay--; }
        if (replay != wasReplay || backHold != wasHeld) pktAdd++; wasReplay = replay; wasHeld = backHold; s->packet += pktAdd; }
    if (i == 0 && !prompt) { XPad c = s->pad; c.b = raw; Chord(c); OverlayPadInput(s->pad.b, s->pad.lx, s->pad.ly, s->pad.lt, s->pad.rt); }
    Deadzone(s->pad.lx, s->pad.ly); Deadzone(s->pad.rx, s->pad.ry);
    bool block = OverlayOpen() || KbmBlocksPad() || prompt;
    if (block) { if (!s_wasBlocked) s_neutralPacket = s->packet + 1; memset(&s->pad, 0, sizeof s->pad); s->packet = s_neutralPacket; }   // still connected, nothing pressed
    s_wasBlocked = block;
#ifdef SOR_DEV
    if (i == 0 && s_vb) { static int n = 0; static DWORD last = 0; if (n < 30 && GetTickCount() - last > 100) { n++; last = GetTickCount(); Log("dev: controller 0 for the game: result %lu, buttons %04x, packet %lu%s", e, s->pad.b, s->packet, block ? ", blocked" : ""); } }
#endif
    return e;
}
extern "C" DWORD WINAPI XInputGetState(DWORD i, XState* s) { return GameGetState(i, s); }
// The Steam overlay (GameOverlayRenderer64.dll) patches the start of this DLL's XInputGetState and from then on answers
// the game itself: nothing the mod does with controllers (the controller library, deadzone, Back + Start, input mode)
// reached the game. So the game's own import of XInputGetState is pointed straight at the mod, past the overlay.
void PadsTakeGameCalls() {
    static bool done = false; if (done || !g_exe) return;
    auto* b = (uint8_t*)g_exe; auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!dd.VirtualAddress) return;
    for (auto* d = (IMAGE_IMPORT_DESCRIPTOR*)(b + dd.VirtualAddress); d->Name; d++) {
        if (_stricmp((const char*)(b + d->Name), "xinput9_1_0.dll")) continue;
        for (auto* t = (IMAGE_THUNK_DATA*)(b + d->FirstThunk); t->u1.Function; t++) {
            if ((void*)t->u1.Function != (void*)XInputGetState && (void*)t->u1.Function != (void*)GameGetState) continue;
            done = true; if ((void*)t->u1.Function == (void*)GameGetState) return;
            uint8_t first = *(uint8_t*)XInputGetState; DWORD old;
            if (VirtualProtect(&t->u1.Function, sizeof(void*), PAGE_READWRITE, &old)) {
                t->u1.Function = (ULONGLONG)(void*)GameGetState; VirtualProtect(&t->u1.Function, sizeof(void*), old, &old);
                Log("Controllers: the game's controller reads go straight to the mod%s", first == 0xE9 || first == 0xFF ? " (past the Steam overlay's hook)" : "");
            }
            return;
        }
    }
}
static DWORD WINAPI GameSetState(DWORD i, XVib* v) {
    Sys();
    DWORD r;
    if (!Sdl()) { DWORD pi = PlayerPad(i); r = pi < 4 && o_Set ? o_Set(pi, v) : ERROR_DEVICE_NOT_CONNECTED; }
    else if (i != 0 || !v || !s_any) r = ERROR_DEVICE_NOT_CONNECTED;
    else { if (memcmp(v, &s_vib, sizeof *v)) { s_vib = *v; InterlockedIncrement(&s_vibSeq); } r = ERROR_SUCCESS; }
#ifdef SOR_DEV
    { static int n = 0; static XVib prev = { 1, 1 }; if (v && memcmp(v, &prev, sizeof prev) && n < 60) { n++; prev = *v; Log("dev: the game vibrates controller %lu: %u %u -> %lu", i, v->low, v->high, r); } }
#endif
    return r;
}
static DWORD WINAPI GameGetCaps(DWORD i, DWORD fl, XCaps* c) {
    Sys();
    bool virt = false;
#ifdef SOR_DEV
    virt = i == 0 && c && s_vconnected;          // the developer build's virtual controller
#endif
    if (!Sdl() && !virt) { DWORD pi = PlayerPad(i); return pi < 4 && o_Cap ? o_Cap(pi, fl, c) : ERROR_DEVICE_NOT_CONNECTED; }
    if (i != 0 || !c || !(s_any || virt)) return ERROR_DEVICE_NOT_CONNECTED;
    memset(c, 0, sizeof *c); c->type = 1; c->sub = 1; c->pad.b = 0xF3FF; c->pad.lt = c->pad.rt = 255; c->pad.lx = c->pad.ly = c->pad.rx = c->pad.ry = 0x7FFF; c->vib.low = c->vib.high = 0xFFFF; return ERROR_SUCCESS;
}
extern "C" DWORD WINAPI XInputSetState(DWORD i, XVib* v) { return GameSetState(i, v); }
extern "C" DWORD WINAPI XInputGetCapabilities(DWORD i, DWORD fl, XCaps* c) { return GameGetCaps(i, fl, c); }
// The game's vibration does not come through this DLL: a small class of its own (0x224d560) loads Windows' XInput1_4.dll
// (or 1_3) itself (0x224d590: GetModuleHandleW, else LoadLibraryW), keeps XInputGetCapabilities and XInputSetState from
// it (0x45a9f78, 0x45a9f80) and sends the vibration straight to Windows' controller of that number (the call at
// 0x224d738). So only Xbox controllers ever vibrated, and in split screen every copy shook the first one. That loader is
// hooked: once it has run, the two pointers are the mod's, and the vibration goes where the game's input comes from.
static const uint32_t kRumbleLoad = 0x224d590, kRumbleCaps = 0x45a9f78, kRumbleSet = 0x45a9f80;
typedef void (*RumbleLoad_t)(void*); static RumbleLoad_t o_RumbleLoad;
static void RumbleThroughMod() {
    void** caps = (void**)((uint8_t*)g_exe + kRumbleCaps); void** set = (void**)((uint8_t*)g_exe + kRumbleSet);
    bool did = false;
    if (*set && *set != (void*)GameSetState) { *set = (void*)GameSetState; did = true; }
    if (*caps && *caps != (void*)GameGetCaps) { *caps = (void*)GameGetCaps; did = true; }
    static bool said = false; if (did && !said) { said = true; Log("Controllers: the game's vibration goes through the mod (every controller; each player's own in split screen)"); }
}
static void Hook_RumbleLoad(void* self) { o_RumbleLoad(self); RumbleThroughMod(); }
void PadsTakeGameRumble() {
    static bool done = false; if (done || !g_exe) return; done = true;
    static const uint8_t want[] = { 0x48, 0x83, 0xec, 0x28, 0x48, 0x83, 0x3d, 0xec, 0xc9, 0x35, 0x02, 0x00, 0x74, 0x0b, 0xff, 0x05, 0xec, 0xc9, 0x35, 0x02 };
    uint8_t* t = (uint8_t*)g_exe + kRumbleLoad; MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(t, &mi, sizeof mi) || mi.State != MEM_COMMIT || memcmp(t, want, sizeof want)) { Log("Controllers: the game's vibration code is not as expected (left as it is)"); return; }
    if (MH_CreateHook(t, (void*)Hook_RumbleLoad, (void**)&o_RumbleLoad) != MH_OK || MH_EnableHook(t) != MH_OK) { Log("Controllers: the game's vibration could not be taken"); return; }
    RumbleThroughMod();                          // in case it already ran
}
extern "C" DWORD WINAPI XInputGetDSoundAudioDeviceGuids(DWORD, GUID* a, GUID* b) { if (a) memset(a, 0, sizeof *a); if (b) memset(b, 0, sizeof *b); return ERROR_DEVICE_NOT_CONNECTED; }

void InstallPads() {
    InitializeCriticalSection(&s_cs);
    if (!cfg.morePads) { s_state = -1; Log("Controllers: Windows' XInput only (MorePads=0)"); return; }
    CloseHandle(CreateThread(nullptr, 0, PadThread, nullptr, 0, nullptr));
}
