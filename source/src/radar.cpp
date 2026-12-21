// The other players on the minimap (2.14), and Track Player.
//
// Every player has a number and a colour for the whole game: their place in the host's list of players (the host is
// player 1, then in the order they joined), the same on every player's game.
//
// The minimap is the game's own (ui/export/HUD/Radar.gfx): it moves and turns its map (map_terrain, with the city's
// picture in map_proxy_holder) under the player's arrow at the middle of the circle. The mod's patch of it
// (tools/menupatch.py, build_radar) asks every frame what to draw, telling where the map is (the two matrices: the
// picture's units to the radar's) and how wide the circle is; it draws what it gets in a layer of its own under the
// player's arrow (it tilts and scales with the radar). What it draws for each other player (RadarQuery):
//   a disc in the player's colour with their number, where they are; past the circle's edge the disc stays on the edge
//   with a pointer outwards, sliding round it as they move; a white triangle above or below the disc when they are
//   more than 4 m higher or lower; for the tracked player a white ring and the distance in metres.
// Positions: their game tells where their hero is 4 times a second (link.cpp); the minimap shows them 0.3 s behind,
// moving smoothly between those (time-based, so the same at 30 or 240 frames a second); a jump (a teleport, a
// respawn) is shown at once. Discs that would overlap are pushed apart.
#include "common.h"
#include <math.h>
#include <string>

int LinkRole(); int LinkPlayersV(uint32_t*, char (*)[40], int, bool); uint32_t LinkMe(); bool LinkNameOf(uint32_t, char*, size_t);
int LinkTrail(uint32_t v, float (*pos)[3], ULONGLONG* at, int max); bool TpMyPos(float*);

int RadarPlayerNumber(uint32_t v) {
    if (!LinkRole() || !v) return 0;
    uint32_t vs[8]; char n[8][40]; int k = LinkPlayersV(vs, n, 8, true);
    for (int i = 0; i < k; i++) if (vs[i] == v) return i + 1;
    return 0;
}
// Track Player: one player at a time, until it is turned off, or they leave, or the game ends.
static volatile LONG s_track = 0;
bool RadarTracking(uint32_t* v) {
    uint32_t t = (uint32_t)s_track; if (!t) return false;
    char nm[40]; if (!LinkRole() || !LinkNameOf(t, nm, sizeof nm)) { InterlockedExchange(&s_track, 0); return false; }
    if (v) *v = t; return true;
}
void RadarTrack(uint32_t v) {
    char nm[40] = ""; char t[96];
    if (v && LinkNameOf(v, nm, sizeof nm)) { InterlockedExchange(&s_track, (LONG)v); Log("Minimap: tracking %s", nm); snprintf(t, sizeof t, "Tracking %s on your minimap", nm); OverlayNotify(t); }
    else { uint32_t was = (uint32_t)InterlockedExchange(&s_track, 0); if (was) { Log("Minimap: tracking off"); OverlayNotify("Tracking off"); } }
}
// A player teleported (tp.cpp): their mark goes straight to the new place.
static volatile LONG s_jumped = 0;
void RadarPlayerMoved(uint32_t v) { InterlockedExchange(&s_jumped, (LONG)v); }

// Each player's colour (by number, 1 to 8): clear apart on the dark map and from the game's own marks.
static const uint32_t kColour[9] = { 0xffffff, 0xf5c400, 0x31c8ff, 0xff4fa3, 0x7ce33a, 0xff8a1f, 0xa77bff, 0xff4444, 0x2fe0c0 };
uint32_t RadarPlayerColour(int number) { return number >= 1 && number <= 8 ? kColour[number] : 0xffffff; }

// The city's picture's units for a place in the world: the picture is the city seen from above, north up, the same as
// the pause menu's map (Map.gfx: 1.60284 picture units a metre east, 1.51825 a metre south), 5 and 4 units over.
// Measured: where the radar put the picture under the player's arrow at known places (developer builds log that: see
// RadarQuery) matched u = kU[0] * x + kU[1] * z + kU[2], v = kV[0] * x + kV[1] * z + kV[2] within 0.05.
static const double kU[3] = { 1.60284, 0, 1725.1 }, kV[3] = { 0, 1.51825, 1726.9 }; static const bool s_calibrated = true;

// Where a player is shown now: between the two places their game told that bracket 0.3 s ago.
struct Shown { uint32_t v; float p[3]; bool have; };
static Shown s_shown[8];
static bool Where(uint32_t v, ULONGLONG now, float* out) {
    float t[48][3]; ULONGLONG at[48]; int n = LinkTrail(v, t, at, 48); if (!n) return false;
    ULONGLONG tr = now > 300 ? now - 300 : 0;
    if (at[0] <= tr || n == 1) { memcpy(out, t[0], 12); return true; }
    for (int i = 1; i < n; i++) if (at[i] <= tr) {          // t[i] is older than tr, t[i - 1] newer
        const float* a = t[i]; const float* b = t[i - 1];
        float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
        if (dx * dx + dy * dy + dz * dz > 30.f * 30.f) { memcpy(out, b, 12); return true; }   // a jump: straight there
        float f = at[i - 1] > at[i] ? (float)(tr - at[i]) / (float)(at[i - 1] - at[i]) : 1.f;
        for (int k = 0; k < 3; k++) out[k] = a[k] + (b[k] - a[k]) * f;
        return true;
    }
    memcpy(out, t[n - 1], 12); return true;
}

static void Add(std::string& o, const char* fmt, double v) { char b[32]; snprintf(b, sizeof b, fmt, v); o += b; o += '\x1f'; }
const char* RadarQuery(const char* args) {
    static std::string out, last; static ULONGLONG lastAt = 0;
    double m[6], h[6], maskW = 0; int got = sscanf(args ? args : "", "%lf|%lf|%lf|%lf|%lf|%lf|%lf|%lf|%lf|%lf|%lf|%lf|%lf",
        &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &h[0], &h[1], &h[2], &h[3], &h[4], &h[5], &maskW);
    ULONGLONG now = GetTickCount64();
    // the picture's units -> the radar's: map_terrain's matrix after map_proxy_holder's (Flash: x' = a x + c y + tx)
    double T[6];
    bool hOk = got >= 13 && (h[0] != 0 || h[1] != 0);
    if (got < 6) return "";
    if (hOk) { T[0] = m[0] * h[0] + m[2] * h[1]; T[1] = m[1] * h[0] + m[3] * h[1]; T[2] = m[0] * h[2] + m[2] * h[3]; T[3] = m[1] * h[2] + m[3] * h[3];
               T[4] = m[0] * h[4] + m[2] * h[5] + m[4]; T[5] = m[1] * h[4] + m[3] * h[5] + m[5]; }
    else memcpy(T, m, sizeof T);
    float me[3]; bool meOk = TpMyPos(me);
#ifdef SOR_DEV
    {   // calibration: where under the arrow (the radar's 0, 0) the picture is, against where the hero is; fitted (least
        // squares) once there are places far enough apart, for the constants above
        static ULONGLONG told = 0; static float was[3]; static double S[2][3][4]; static int ns = 0; static double xmin = 1e9, xmax = -1e9, zmin = 1e9, zmax = -1e9;
        double det = T[0] * T[3] - T[1] * T[2];
        if (meOk && det != 0 && now - told > 500 && (fabsf(me[0] - was[0]) + fabsf(me[2] - was[2]) > 2.f)) { told = now; memcpy(was, me, 12);
            double u = (T[2] * T[5] - T[3] * T[4]) / det, v = (T[1] * T[4] - T[0] * T[5]) / det;
            Log("dev: radar: hero %.2f %.2f %.2f; picture under the arrow %.3f %.3f; m %.4f %.4f %.4f %.4f %.1f %.1f; h %.4f %.4f %.4f %.4f %.1f %.1f; circle %.1f",
                me[0], me[1], me[2], u, v, m[0], m[1], m[2], m[3], m[4], m[5], h[0], h[1], h[2], h[3], h[4], h[5], maskW);
            double r3[3] = { me[0], me[2], 1 }, rhs[2] = { u, v };
            for (int q = 0; q < 2; q++) for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) S[q][i][j] += r3[i] * r3[j]; S[q][i][3] += r3[i] * rhs[q]; }
            ns++; xmin = fmin(xmin, me[0]); xmax = fmax(xmax, me[0]); zmin = fmin(zmin, me[2]); zmax = fmax(zmax, me[2]);
            if (ns >= 6 && xmax - xmin > 12 && zmax - zmin > 12) {
                double sol[2][3]; bool ok = true;
                for (int q = 0; q < 2 && ok; q++) { double A[3][4]; memcpy(A, S[q], sizeof A);
                    for (int c = 0; c < 3 && ok; c++) { int piv = c; for (int r = c + 1; r < 3; r++) if (fabs(A[r][c]) > fabs(A[piv][c])) piv = r;
                        if (fabs(A[piv][c]) < 1e-9) { ok = false; break; }
                        for (int j = 0; j < 4; j++) { double t = A[c][j]; A[c][j] = A[piv][j]; A[piv][j] = t; }
                        for (int r = 0; r < 3; r++) if (r != c) { double f = A[r][c] / A[c][c]; for (int j = 0; j < 4; j++) A[r][j] -= f * A[c][j]; } }
                    if (ok) for (int c = 0; c < 3; c++) sol[q][c] = A[c][3] / A[c][c]; }
                if (ok) { double* kU = sol[0]; double* kV = sol[1];
                    if (ns % 5 == 1) Log("dev: radar: fitted from %d places: u = %.6f x + %.6f z + %.4f, v = %.6f x + %.6f z + %.4f", ns, kU[0], kU[1], kU[2], kV[0], kV[1], kV[2]); }
            }
        }
    }
#endif
    out.clear();
    if (!LinkRole() || !s_calibrated || !meOk || maskW <= 0) { out = ""; }
    else {
        uint32_t vs[8]; char names[8][40]; int k = LinkPlayersV(vs, names, 8, true); uint32_t self = LinkMe();
        uint32_t tracked = 0; RadarTracking(&tracked);
        uint32_t jumped = (uint32_t)InterlockedExchange(&s_jumped, 0);
        static ULONGLONG prev = 0; float dt = prev && now > prev ? (now - prev) / 1000.f : 0.f; if (dt > 0.25f) dt = 0.25f; prev = now;
        float keep = dt > 0 ? expf(-dt / 0.06f) : 0.f;       // a little smoothing on top (frame-rate independent)
        struct Mark { int num; uint32_t v; double x, y; bool edge; float dir[2]; int elev; float dist; bool tracked; };
        Mark mk[8]; int nm = 0;
        const double R = maskW / 2, r = 7.5, Rin = R - r - 9;       // an edge disc sits in from the rim so its pointer shows inside the ring
        // this PC's place under the arrow (the radar's 0, 0) in the picture's units, from the same matrices
        double det = T[0] * T[3] - T[1] * T[2]; if (det == 0) return "";
        double u0 = (T[2] * T[5] - T[3] * T[4]) / det, v0 = (T[1] * T[4] - T[0] * T[5]) / det;
        for (int i = 0; i < k && nm < 8; i++) {
            if (vs[i] == self) continue;
            float p[3]; if (!Where(vs[i], now, p)) continue;
            Shown* sh = nullptr; for (auto& s : s_shown) if (s.v == vs[i]) sh = &s;
            if (!sh) for (auto& s : s_shown) { bool used = false; for (int j = 0; j < k; j++) if (s.v && s.v == vs[j]) used = true;
                if (!used) { s = {}; s.v = vs[i]; sh = &s; break; } }
            if (sh) { float dx = p[0] - sh->p[0], dz = p[2] - sh->p[2];
                if (!sh->have || vs[i] == jumped || dx * dx + dz * dz > 30.f * 30.f) { memcpy(sh->p, p, 12); sh->have = true; }
                else for (int c = 0; c < 3; c++) sh->p[c] = p[c] + (sh->p[c] - p[c]) * keep;
                memcpy(p, sh->p, 12); }
            // relative to this hero, in the picture's units (the relative place keeps the mark steady under the arrow)
            double du = kU[0] * (p[0] - me[0]) + kU[1] * (p[2] - me[2]), dv = kV[0] * (p[0] - me[0]) + kV[1] * (p[2] - me[2]);
            double u = u0 + du, v = v0 + dv;
            Mark& a = mk[nm++]; a.num = i + 1; a.v = vs[i];
            a.x = T[0] * u + T[2] * v + T[4]; a.y = T[1] * u + T[3] * v + T[5];
            double d = sqrt(a.x * a.x + a.y * a.y); a.edge = d > Rin;
            if (d > 1e-6) { a.dir[0] = (float)(a.x / d); a.dir[1] = (float)(a.y / d); } else { a.dir[0] = 0; a.dir[1] = -1; }
            if (a.edge) { a.x = a.dir[0] * Rin; a.y = a.dir[1] * Rin; }
            float dy = p[1] - me[1]; a.elev = dy > 4.f ? 1 : dy < -4.f ? -1 : 0;
            float ex = p[0] - me[0], ez = p[2] - me[2]; a.dist = sqrtf(ex * ex + dy * dy + ez * ez);
            a.tracked = vs[i] == tracked;
        }
        // no overlaps: discs closer than their size are pushed apart (those on the edge stay on it)
        const double minD = 2 * r + 1.5;
        for (int it = 0; it < 6; it++) {
            bool moved = false;
            for (int i = 0; i < nm; i++) for (int j = i + 1; j < nm; j++) {
                double dx = mk[j].x - mk[i].x, dy = mk[j].y - mk[i].y, d = sqrt(dx * dx + dy * dy);
                if (d >= minD) continue;
                if (d < 1e-3) { double a = (mk[j].num * 2.399963); dx = cos(a); dy = sin(a); d = 1; } else { dx /= d; dy /= d; }
                double push = (minD - (d < 1 ? 0 : d)) / 2;
                mk[i].x -= dx * push; mk[i].y -= dy * push; mk[j].x += dx * push; mk[j].y += dy * push; moved = true;
            }
            for (int i = 0; i < nm; i++) { double d = sqrt(mk[i].x * mk[i].x + mk[i].y * mk[i].y);
                if (mk[i].edge || d > Rin) { if (d > 1e-6) { mk[i].x *= Rin / d; mk[i].y *= Rin / d; } } }
            if (!moved) break;
        }
        for (int i = 0; i < nm; i++) {
            const Mark& a = mk[i]; char b[64];
            out += a.edge ? "2\x1f" : "1\x1f";
            Add(out, "%.1f", a.x); Add(out, "%.1f", a.y); Add(out, "%.0f", (double)RadarPlayerColour(a.num));
            snprintf(b, sizeof b, "%d\x1f", a.num); out += b; Add(out, "%.1f", r);
            if (a.edge) {       // the pointer: its tip outwards past the disc, its base under it
                float ux = a.dir[0], uy = a.dir[1], px = -uy, py = ux; float tip = (float)r + 7.f, base = (float)r - 1.f, w = 5.5f;
                Add(out, "%.1f", ux * tip); Add(out, "%.1f", uy * tip); Add(out, "%.1f", ux * base + px * w); Add(out, "%.1f", uy * base + py * w);
                Add(out, "%.1f", ux * base - px * w); Add(out, "%.1f", uy * base - py * w);
            } else out += "\x1f\x1f\x1f\x1f\x1f\x1f";
            if (a.elev) { float y0 = a.elev > 0 ? -(float)r - 2.f : (float)r + 2.f, y1 = a.elev > 0 ? y0 - 6.f : y0 + 6.f;
                Add(out, "%.1f", -4.5); Add(out, "%.1f", y0); Add(out, "%.1f", 4.5); Add(out, "%.1f", y0); Add(out, "%.1f", 0); Add(out, "%.1f", y1); }
            else out += "\x1f\x1f\x1f\x1f\x1f\x1f";
            if (a.tracked) { Add(out, "%.1f", r + 3.5); snprintf(b, sizeof b, "%.0f m\x1f", a.dist); out += b; Add(out, "%.1f", r + (a.elev < 0 ? 9.0 : 4.0)); }
            else out += "\x1f\x1f" "0";
            out += '\x1e';
        }
        if (!out.empty()) out.pop_back();
    }
    // unchanged: "=" (the radar draws nothing new)
    if (out == last && now - lastAt < 1000) return "=";
    last = out; lastAt = now; return out.c_str();
}
