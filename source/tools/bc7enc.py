"""A small BC7 encoder (mode 6 only: one subset, RGBA endpoints, 16 weights), for the mod's own button pictures.

Mode 6 suits pictures like these (flat colours, soft edges, alpha). Each 4x4 block tries its endpoints along the
block's main axis and its corner colours, with all four p-bit choices, and keeps the one with the smallest error.

    encode(rgba) -> bytes      rgba: numpy uint8 array (h, w, 4), h and w multiples of 4
"""
import numpy as np

W16 = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64], np.int32)


def _pack(e0, e1, p0, p1, idx):
    """e0, e1: (n, 4) 7-bit endpoints; p0, p1: (n,) bits; idx: (n, 16) 4-bit indices (idx[:, 0] < 8)."""
    n = e0.shape[0]
    out = np.zeros((n, 16), np.uint8)
    bits = []          # (values (n,), width) in order, least significant bit of the block first
    bits.append((np.full(n, 1 << 6, np.int64), 7))                     # mode 6
    for c in range(4):
        bits.append((e0[:, c].astype(np.int64), 7)); bits.append((e1[:, c].astype(np.int64), 7))
    bits.append((p0.astype(np.int64), 1)); bits.append((p1.astype(np.int64), 1))
    bits.append((idx[:, 0].astype(np.int64), 3))
    for i in range(1, 16): bits.append((idx[:, i].astype(np.int64), 4))
    lo = np.zeros(n, np.uint64); hi = np.zeros(n, np.uint64); pos = 0
    for v, w in bits:
        v = v.astype(np.uint64)
        for b in range(w):
            bit = (v >> np.uint64(b)) & np.uint64(1)
            if pos < 64: lo |= bit << np.uint64(pos)
            else: hi |= bit << np.uint64(pos - 64)
            pos += 1
    assert pos == 128
    for k in range(8):
        out[:, k] = ((lo >> np.uint64(8 * k)) & np.uint64(0xff)).astype(np.uint8)
        out[:, 8 + k] = ((hi >> np.uint64(8 * k)) & np.uint64(0xff)).astype(np.uint8)
    return out


def _try(px, a, b):
    """px: (n, 16, 4) float; a, b: (n, 4) float endpoint guesses. Returns (err, e0, e1, p0, p1, idx)."""
    best = None
    for p0 in (0, 1):
        for p1 in (0, 1):
            q0 = np.clip(np.round((a - p0) / 2), 0, 127).astype(np.int32)
            q1 = np.clip(np.round((b - p1) / 2), 0, 127).astype(np.int32)
            c0 = (q0 * 2 + p0).astype(np.float64); c1 = (q1 * 2 + p1).astype(np.float64)
            # the 16 colours each block can make
            pal = (c0[:, None, :] * (64 - W16[None, :, None]) + c1[:, None, :] * W16[None, :, None] + 32) // 64   # (n, 16, 4)
            d = ((px[:, :, None, :] - pal[:, None, :, :]) ** 2)
            d[..., 3] *= 2.0                                                   # alpha edges matter here
            d = d.sum(-1)                                                      # (n, 16 px, 16 levels)
            idx = d.argmin(-1); err = d.min(-1).sum(-1)
            cand = (err, q0, q1, np.full(len(err), p0), np.full(len(err), p1), idx)
            if best is None: best = cand
            else:
                m = cand[0] < best[0]
                best = tuple(np.where(m.reshape((-1,) + (1,) * (x.ndim - 1)), x, y) for x, y in zip(cand, best))
    return best


def encode(rgba):
    rgba = np.asarray(rgba, np.uint8)
    h, w, _ = rgba.shape
    assert h % 4 == 0 and w % 4 == 0, 'size must be a multiple of 4'
    bx, by = w // 4, h // 4
    px = rgba.reshape(by, 4, bx, 4, 4).transpose(0, 2, 1, 3, 4).reshape(by * bx, 16, 4).astype(np.float64)
    # guess 1: the corners of the colour box
    lo = px.min(1); hi = px.max(1)
    # guess 2: the ends of the main axis
    mean = px.mean(1, keepdims=True); c = px - mean
    cov = np.einsum('nki,nkj->nij', c, c)
    v = np.ones((len(px), 4)) / 2.0
    for _ in range(8):
        v = np.einsum('nij,nj->ni', cov, v); v /= np.linalg.norm(v, axis=1, keepdims=True) + 1e-9
    t = np.einsum('nki,ni->nk', c, v)
    a2 = mean[:, 0] + v * t.min(1, keepdims=True); b2 = mean[:, 0] + v * t.max(1, keepdims=True)
    r1 = _try(px, lo, hi); r2 = _try(px, np.clip(a2, 0, 255), np.clip(b2, 0, 255))
    m = r2[0] < r1[0]
    err, q0, q1, p0, p1, idx = tuple(np.where(m.reshape((-1,) + (1,) * (x.ndim - 1)), x, y) for x, y in zip(r2, r1))
    # the first index of a block has no top bit: if it needs it, swap the ends
    sw = idx[:, 0] >= 8
    q0, q1 = np.where(sw[:, None], q1, q0), np.where(sw[:, None], q0, q1)
    p0, p1 = np.where(sw, p1, p0), np.where(sw, p0, p1)
    idx = np.where(sw[:, None], 15 - idx, idx)
    return _pack(q0, q1, p0, p1, idx).tobytes()


if __name__ == '__main__':
    import sys
    from PIL import Image
    import texture2ddecoder as t2d
    im = Image.open(sys.argv[1]).convert('RGBA')
    w, h = im.size; W, H = (w + 3) // 4 * 4, (h + 3) // 4 * 4
    canvas = Image.new('RGBA', (W, H), (0, 0, 0, 0)); canvas.paste(im, (0, 0))
    a = np.asarray(canvas)
    data = encode(a)
    back = np.frombuffer(t2d.decode_bc7(data, W, H), np.uint8).reshape(H, W, 4)[:, :, [2, 1, 0, 3]]
    err = np.abs(back.astype(int) - a.astype(int))
    print('size %dx%d, %d bytes, mean abs error %.2f, max %d' % (W, H, len(data), err.mean(), err.max()))
    if len(sys.argv) > 2: Image.fromarray(back, 'RGBA').save(sys.argv[2])
