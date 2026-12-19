// Gyro aiming (2.04). A controller with a gyro (DualSense, DualShock 4, Switch Pro and Joy-Cons, Switch 2, Steam
// controllers and others SDL 3 reads a gyro from) turns the game's camera directly, like a mouse: the camera's own yaw
// and pitch are moved by the angle the controller turned, times the sensitivity. Not a fake stick, so small and fast
// turns are exact, and the stick still works alongside.
//
// The controller side (pad thread): GamepadMotionHelpers (Jibb Smart, MIT) calibrates the gyro (it learns the gyro's
// drift whenever the controller is still, and from the accelerometer while it moves; "Calibrate" measures it at once)
// and works out the turn in the chosen space: player space (the default: turning left and right follows gravity, how
// the player turns, however the controller is held), world space, local yaw, local roll, or yaw and roll together.
// Then tightening (very slow turns, the shake of a hand, are faded out), smoothing (only the slowest turns are averaged,
// so fast turns stay instant) and the sensitivity, which is real world: 1.00 turns the camera by the angle the
// controller turned, 2.00 twice that. Aiming in (the view narrows) lowers it in the same proportion, so the picture moves
// with the hand at any zoom.
//
// The game side (game thread, once a frame): the view the game draws (CameraSystem 0x37abed0: one record while playing,
// +0x08 its record, the camera actor's handle at +0) and that actor's camera mover, StrafeCameraMover (vtable 0x24e3380)
// or TurretCameraMover (0x24e3298): yaw at +0x260 and pitch at +0x264 (radians, down is positive), pitch limits at
// +0x270/+0x274. Its automatic turns (FollowModifierFollower 0x24e23b8 swinging back behind the hero, and
// FollowModifierTargetFacing 0x24e20f8 following a rail) wait while the gyro turns, as they do for the stick. Nothing
// happens in menus, the pause screen, cutscenes, the weapon wheel or the mod's menu. (Where the camera lives was found by
// Gyro4All's research, https://github.com/gfgerard/Gyro4All; this is the mod's own code.)
#include "common.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "../deps/gmh/GamepadMotion.hpp"

static uint8_t* B() { return (uint8_t*)g_exe; }
// ------------------------------------------------------------ the controller side
static SRWLOCK s_lock = SRWLOCK_INIT;
static double s_yaw = 0, s_pitch = 0;           // degrees still to turn (yaw left positive, pitch up positive)
static volatile LONG s_calibrate = 0;           // 1: "Calibrate" asked for
static volatile LONG s_seen = 0;                // a gyro is sending
static char s_gyroName[80];
void* GyroNewMotion() {
    auto* m = new GamepadMotion(); m->SetCalibrationMode(GamepadMotionHelpers::Stillness | GamepadMotionHelpers::SensorFusion); return m;
}
void GyroFreeMotion(void* m) { delete (GamepadMotion*)m; }
void GyroCalibrate() { InterlockedExchange(&s_calibrate, 1); OverlayNotify("Gyro: put the controller down and leave it still for 3 seconds"); }
bool GyroPresent() { return s_seen != 0; }
const char* GyroControllerName() { return s_gyroName; }
bool OverlayOpen(); bool InCutscene();
// Tightening and smoothing (GyroWiki, "Good gyro controls"): below the tightening speed a turn shrinks in proportion
// (a hand's tremor disappears, a slow deliberate turn is only a little slower); below the smoothing speed turns are
// averaged over 0.125 s, above twice that speed they are passed on as they are, with a blend in between.
static void Tighten(float& x, float& y, float threshold) {
    if (threshold <= 0) return; float m = sqrtf(x * x + y * y); if (m < threshold && m > 0) { float k = m / threshold; x *= k; y *= k; }
}
struct Smooth { float bx[32], by[32]; int at = 0, n = 0; };
static void SmoothIt(Smooth& s, float& x, float& y, float threshold, float dt) {
    if (threshold <= 0) return;
    int want = (int)(0.125f / (dt > 0.001f ? dt : 0.004f)); if (want < 1) want = 1; if (want > 32) want = 32;
    s.bx[s.at] = x; s.by[s.at] = y; s.at = (s.at + 1) % 32; if (s.n < 32) s.n++;
    int k = want < s.n ? want : s.n; float ax = 0, ay = 0; for (int i = 0; i < k; i++) { int j = (s.at - 1 - i + 64) % 32; ax += s.bx[j]; ay += s.by[j]; } ax /= k; ay /= k;
    float m = sqrtf(x * x + y * y), lo = threshold, hi = threshold * 2;
    float direct = m <= lo ? 0 : m >= hi ? 1 : (m - lo) / (hi - lo);
    x = x * direct + ax * (1 - direct); y = y * direct + ay * (1 - direct);
}
// One gyro report (SDL 3: radians per second and metres per second squared, X right, Y up, Z towards the player).
void GyroSample(void* motion, const float* g, const float* a, float dt, bool use, BYTE lt, const char* name) {
    auto* m = (GamepadMotion*)motion; if (!m) return;
    const float r2d = 57.2957795f, g2 = 1.0f / 9.80665f;
    // "Calibrate": the gyro's drift measured over 3 seconds of stillness, then learnt on as usual
    static ULONGLONG calUntil = 0;
    if (InterlockedExchange(&s_calibrate, 0)) { m->ResetContinuousCalibration(); m->SetCalibrationMode(GamepadMotionHelpers::Manual); m->StartContinuousCalibration(); calUntil = GetTickCount64() + 3000; }
    if (calUntil && GetTickCount64() > calUntil) {
        calUntil = 0; m->PauseContinuousCalibration(); m->SetCalibrationMode(GamepadMotionHelpers::Stillness | GamepadMotionHelpers::SensorFusion);
        float ox, oy, oz; m->GetCalibrationOffset(ox, oy, oz); Log("Gyro: calibrated (drift %.2f %.2f %.2f degrees per second)", ox, oy, oz); OverlayNotify("Gyro calibrated");
    }
    m->ProcessMotion(g[0] * r2d, g[1] * r2d, g[2] * r2d, a[0] * g2, a[1] * g2, a[2] * g2, dt);
    if (!InterlockedExchange(&s_seen, 1)) { snprintf(s_gyroName, sizeof s_gyroName, "%s", name ? name : "controller"); Log("Gyro: %s sends its gyro (gyro aiming %s)", s_gyroName, cfg.gyroMode ? "on" : "off: Options, Controller, Gyro Aiming"); }
    if (!use || !cfg.gyroMode || calUntil) return;
    if (cfg.gyroMode == 2 && lt < 60) return;                 // only while aiming (left trigger)
    // the turn, degrees per second: x horizontal (left positive), y vertical (up positive)
    float x = 0, y = 0, cx, cy, cz;
    switch (cfg.gyroSpace) {
    case 1: m->GetWorldSpaceGyro(y, x); break;
    case 2: m->GetCalibratedGyro(cx, cy, cz); x = cy; y = cx; break;                 // local yaw
    case 3: m->GetCalibratedGyro(cx, cy, cz); x = cz; y = cx; break;                 // local roll
    case 4: m->GetCalibratedGyro(cx, cy, cz); x = cy + cz; y = cx; break;            // yaw and roll together
    default: m->GetPlayerSpaceGyro(y, x); break;                                       // player space
    }
    static Smooth sm; Tighten(x, y, (float)cfg.gyroTighten); SmoothIt(sm, x, y, (float)cfg.gyroSmooth, dt);
    float k = cfg.gyroSens / 100.0f;
    if (cfg.gyroInvertX) x = -x; if (cfg.gyroInvertY) y = -y;
    AcquireSRWLockExclusive(&s_lock); s_yaw += x * k * dt; s_pitch += y * k * (cfg.gyroVertical / 100.0f) * dt;
    if (fabs(s_yaw) > 90) s_yaw = s_yaw > 0 ? 90 : -90; if (fabs(s_pitch) > 90) s_pitch = s_pitch > 0 ? 90 : -90;
    ReleaseSRWLockExclusive(&s_lock);
}
static void Take(double* yaw, double* pitch) { AcquireSRWLockExclusive(&s_lock); *yaw = s_yaw; *pitch = s_pitch; s_yaw = s_pitch = 0; ReleaseSRWLockExclusive(&s_lock); }

// ------------------------------------------------------------ the game side
static const uint32_t kViews = 0x37abed0, kPool = 0x4278fd0, kPoolCount = 0x4278fec, kStrafe = 0x24e3380, kTurret = 0x24e3298,
    kFollower = 0x24e23b8, kFacing = 0x24e20f8, kGameTime = 0x427ce88, kHud = 0x420f1c8, kFovStand = 0x3b42718;
static bool Ptr(uintptr_t p) { return p >= 0x10000 && p < 0x7ff000000000ull && !(p & 7); }
template <class T> static bool Get(uintptr_t a, T& v) { if (!Ptr(a & ~7ull) && !Ptr(a)) return false; v = *(volatile T*)a; return true; }
static bool Readable(uintptr_t p, size_t n) { MEMORY_BASIC_INFORMATION mi; return Ptr(p) && VirtualQuery((void*)p, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && p + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize; }
struct Cam { uintptr_t record, actor, mover; uint32_t handle; };
static Cam s_cam;                                   // the last camera found (checked again every frame)
// The camera actor of the view drawn now, and its mover (cached while the actor stays the same).
static bool FindCamera(Cam& c) {
    uintptr_t views = (uintptr_t)B() + kViews; uint32_t count = *(uint32_t*)(views + 0x18); if (count != 1) return false;
    uintptr_t rec = *(uintptr_t*)(views + 8); if (!Ptr(rec)) return false;
    uint32_t h = *(uint32_t*)rec; if (!h) return false;
    uint32_t index = h & 0xfffff, gen = (h >> 20) & 0x7ff;
    uintptr_t pool = *(uintptr_t*)(B() + kPool); uint32_t limit = *(uint32_t*)(B() + kPoolCount);
    if (!Ptr(pool) || !gen || index >= limit) return false;
    uintptr_t actor = pool + 0xa0ull * index; if (*(uint16_t*)(actor + 0x10) != gen) return false;
    if (s_cam.handle == h && s_cam.actor == actor && Ptr(s_cam.mover)) {
        uintptr_t vt = *(uintptr_t*)s_cam.mover;
        if (vt == (uintptr_t)B() + kStrafe || vt == (uintptr_t)B() + kTurret) { c = s_cam; c.record = rec; return true; }
    }
    // the actor's components: a flat list (+0x68, count +0x70) and a table (+0x80, size +0x88), 16 bytes an entry,
    // the component at +8 of each; the mover is told by its class (vtable)
    uintptr_t lists[2] = { *(uintptr_t*)(actor + 0x68), *(uintptr_t*)(actor + 0x80) }; uint32_t ns[2] = { *(uint16_t*)(actor + 0x70), *(uint16_t*)(actor + 0x88) };
    for (int l = 0; l < 2; l++) {
        if (!Ptr(lists[l]) || !ns[l] || ns[l] > 512 || !Readable(lists[l], 16ull * ns[l])) continue;
        for (uint32_t i = 0; i < ns[l]; i++) {
            uintptr_t comp = *(uintptr_t*)(lists[l] + 16ull * i + 8); if (!Ptr(comp) || !Readable(comp, 0x280)) continue;
            uintptr_t vt = *(uintptr_t*)comp;
            if (vt == (uintptr_t)B() + kStrafe || vt == (uintptr_t)B() + kTurret) { s_cam = { rec, actor, comp, h }; c = s_cam; return true; }
        }
    }
    return false;
}
// The camera's own automatic turns wait, as they do when the stick moves.
static void HoldRecentring(uintptr_t actor, double now) {
    uintptr_t list = *(uintptr_t*)(actor + 0x68); uint32_t n = *(uint16_t*)(actor + 0x70);
    if (!Ptr(list) || !n || n > 512 || !Readable(list, 16ull * n)) return;
    for (uint32_t i = 0; i < n; i++) {
        uintptr_t comp = *(uintptr_t*)(list + 16ull * i + 8); if (!Ptr(comp) || !Readable(comp, 0x110)) continue;
        uintptr_t vt = *(uintptr_t*)comp;
        if (vt == (uintptr_t)B() + kFollower) {                                  // back behind the hero: waits until +0x10c (game time)
            float until = (float)(now + 0.05); float* w = (float*)(comp + 0x10c); if (*w < until) *w = until;
        } else if (vt == (uintptr_t)B() + kFacing) {                             // along a rail: starts after +0x98 (delay) from +0x9c
            bool stickStops = *(uint8_t*)(comp + 0xc1) != 0, runsWithStick = *(uint8_t*)(comp + 0xc2) != 0;
            if (!stickStops && runsWithStick) continue;                          // the stick would not stop this one either
            float* st = (float*)(comp + 0x98);
            if ((double)st[1] + st[0] < now + 0.5) { st[0] = 0.5f; st[1] = (float)now; }
            *(uint64_t*)(comp + 0x7c) = 0;                                       // its turn speed: from rest again
        }
    }
}
static bool WheelOpen() {
    uintptr_t hud = *(uintptr_t*)(B() + kHud); if (!Ptr(hud) || !Readable(hud + 0x1528, 0x10)) return false;
    return *(uintptr_t*)(hud + 0x1528) == hud && *(uint8_t*)(hud + 0x1528 + 0xc) == 1;
}
bool GyroWheelOpen() { return g_exe && WheelOpen(); }
// Once a frame on the game thread, before the game moves its camera.
void GyroApply() {
    if (!g_exe || !GameBuildKnown()) return;
    static double lastTime = -1; double now = *(double*)(B() + kGameTime);
    double yaw, pitch; Take(&yaw, &pitch);
    bool paused = now == lastTime; lastTime = now;
    if (!cfg.gyroMode || paused || (!yaw && !pitch) || OverlayOpen() || InCutscene() || WheelOpen()) return;
    Cam c; if (!FindCamera(c)) return;
    // aiming in: the narrower the view, the slower (the view's FOV at the record's +0x108, the on-foot one at 0x3b42718)
    float fov = *(float*)(c.record + 0x108), stand = *(float*)(B() + kFovStand) * 0.0174533f;
    double zoom = 1.0;
    if (cfg.gyroZoomScale && fov > 0.05f && fov < 3.0f && stand > 0.3f && stand < 2.7f && fov < stand) zoom = tan(fov * 0.5) / tan(stand * 0.5);
    float* ang = (float*)(c.mover + 0x260); float lo = *(float*)(c.mover + 0x270), hi = *(float*)(c.mover + 0x274);
    double y = ang[0] + yaw * zoom * 0.0174533, p = ang[1] - pitch * zoom * 0.0174533;       // the game's yaw grows to the left (as the gyro's), its pitch downwards
    if (lo < hi && lo > -2.0f && hi < 2.0f) { if (p < lo) p = lo; if (p > hi) p = hi; } else { if (p < -1.48) p = -1.48; if (p > 1.48) p = 1.48; }
    if (y > 3.14159265) y -= 6.2831853; if (y < -3.14159265) y += 6.2831853;
    ang[0] = (float)y; ang[1] = (float)p;
    HoldRecentring(c.actor, now);
    static int told = 0; if (!told++) Log("Gyro: turning the camera (%s)", *(uintptr_t*)c.mover == (uintptr_t)B() + kTurret ? "a turret" : "on foot");
}
