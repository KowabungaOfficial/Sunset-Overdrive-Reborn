// zlib inflate (RFC 1951), from Iron Brigade Reborn: unpacks the built-in controller list (padmap_data.h)
#include "common.h"
struct Inf { const uint8_t* s; size_t n, p; uint32_t bits; int cnt; uint8_t* d; size_t cap, o; bool bad; };
static int Bits(Inf& z, int n) { while (z.cnt < n) { if (z.p >= z.n) { z.bad = true; return 0; } z.bits |= (uint32_t)z.s[z.p++] << z.cnt; z.cnt += 8; } int v = z.bits & ((1u << n) - 1); z.bits >>= n; z.cnt -= n; return v; }
struct Huff { short count[16], sym[288]; };
static void Build(Huff& h, const uint8_t* len, int n) { short of[16]; memset(h.count, 0, sizeof h.count); for (int i = 0; i < n; i++) h.count[len[i]]++; h.count[0] = 0; of[1] = 0; for (int i = 1; i < 15; i++) of[i + 1] = of[i] + h.count[i]; for (int i = 0; i < n; i++) if (len[i]) h.sym[of[len[i]]++] = (short)i; }
static int Sym(Inf& z, const Huff& h) { int code = 0, first = 0, idx = 0; for (int l = 1; l <= 15 && !z.bad; l++) { code |= Bits(z, 1); int c = h.count[l]; if (code - c < first) return h.sym[idx + (code - first)]; idx += c; first += c; first <<= 1; code <<= 1; } z.bad = true; return 256; }
static size_t Inflate(const uint8_t* s, size_t n, uint8_t* d, size_t cap, size_t start = 2) {      // returns the unpacked size, 0 on error (start 2: after a zlib header)
    static const short lb[] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 }, le[] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const short db[] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 }, de[] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    Inf z = { s, n, start, 0, 0, d, cap, 0, false }; int last;
    do { last = Bits(z, 1); int t = Bits(z, 2);
        if (t == 0) { z.bits = 0; z.cnt = 0; if (z.p + 4 > n) return 0; size_t l = z.s[z.p] | z.s[z.p + 1] << 8; z.p += 4; if (z.p + l > n || z.o + l > cap) return 0; memcpy(d + z.o, s + z.p, l); z.o += l; z.p += l; continue; }
        if (t == 3) return 0;
        uint8_t L[320]; Huff hl, hd;
        if (t == 1) { int i = 0; for (; i < 144; i++) L[i] = 8; for (; i < 256; i++) L[i] = 9; for (; i < 280; i++) L[i] = 7; for (; i < 288; i++) L[i] = 8; Build(hl, L, 288); for (i = 0; i < 30; i++) L[i] = 5; Build(hd, L, 30); }
        else { static const uint8_t ord[] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 }; int nl = Bits(z, 5) + 257, nd = Bits(z, 5) + 1, nc = Bits(z, 4) + 4, i = 0; if (nl > 286 || nd > 30) return 0;
            memset(L, 0, sizeof L); for (; i < nc; i++) L[ord[i]] = (uint8_t)Bits(z, 3); Build(hl, L, 19); uint8_t T[320]; memset(T, 0, sizeof T);
            for (i = 0; i < nl + nd && !z.bad;) { int y = Sym(z, hl); if (y < 16) T[i++] = (uint8_t)y; else { int v = 0, r; if (y == 16) { if (!i) return 0; v = T[i - 1]; r = 3 + Bits(z, 2); } else if (y == 17) r = 3 + Bits(z, 3); else r = 11 + Bits(z, 7); if (i + r > nl + nd) return 0; while (r--) T[i++] = (uint8_t)v; } }
            Build(hl, T, nl); Build(hd, T + nl, nd); }
        for (;;) { int y = Sym(z, hl); if (z.bad) return 0; if (y == 256) break;
            if (y < 256) { if (z.o >= cap) return 0; d[z.o++] = (uint8_t)y; continue; }
            y -= 257; if (y >= 29) return 0; int l = lb[y] + Bits(z, le[y]); int q = Sym(z, hd); if (q >= 30) return 0; size_t D = db[q] + Bits(z, de[q]); if (D > z.o || z.o + l > cap) return 0; while (l--) { d[z.o] = d[z.o - D]; z.o++; } }
    } while (!last && !z.bad);
    return z.bad ? 0 : z.o;
}

size_t InflateZ(const uint8_t* s, size_t n, uint8_t* d, size_t cap) { return Inflate(s, n, d, cap); }
size_t InflateRaw(const uint8_t* s, size_t n, uint8_t* d, size_t cap) { return Inflate(s, n, d, cap, 0); }    // raw deflate (zip files)
