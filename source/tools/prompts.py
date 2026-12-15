"""PlayStation and Nintendo button pictures in the game's style, for src/prompts_data.h.

The game's Xbox pictures are recognised in the game by a hash of their pixels (the table below: the hash, the size and
what each one shows). This script draws the mod's own pictures at the same sizes, encodes them as BC7 and writes the
header. None of the game's pictures is used or stored: they are only matched by their hash.

    python3 prompts.py out_header.h [preview.png]
"""
import sys, os, math, random, zlib
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bc7enc

FONT = '/usr/share/fonts/truetype/google-fonts/ofl/anton/Anton-Regular.ttf'   # SIL Open Font Licence

# (name, hash of the game's Xbox picture, width, height, what it is)
ARTS = [
    ('a',        0x1a6228b249b76c86, 52, 52, 'face'),
    ('b',        0x66b8f694ec964bfc, 52, 52, 'face'),
    ('x',        0x31260216d9ad965b, 52, 52, 'face'),
    ('y',        0xb67bef3fb747bf73, 52, 52, 'face'),
    ('start',    0x728eeec665e0d546, 44, 44, 'menu'),
    ('select',   0xd165911204cf6702, 44, 44, 'view'),
    ('ls',       0x297f65955242cfc2, 64, 64, 'stick'),
    ('rs',       0x5d8f2ff0a4e38ccd, 64, 64, 'stick'),
    ('rs_press', 0xd9b5c154e54faef0, 64, 64, 'stick_press'),
    ('ls_down',  0x41d85b994cf7ce0d, 64, 64, 'stick_down'),
    ('ls_left',  0x29888aef7f8fa413, 64, 64, 'stick_left'),
    ('ls_right', 0xa5769e038d726b68, 64, 64, 'stick_right'),
    ('ls_up',    0x937479543b9ab701, 32, 32, 'stick_up_small'),
    ('lb',       0x464160fddff004d9, 104, 64, 'bumper'),
    ('rb',       0x77322d4c9f2421df, 104, 64, 'bumper'),
    ('lt',       0x3ebb8e330736b261, 72, 72, 'trigger'),
    ('rt',       0x7429b528c71d4612, 72, 72, 'trigger'),
    ('ltrt',     0xac2dd2d34f4ed4a0, 104, 72, 'triggers'),
]

PS_COL = {'a': (120, 160, 255), 'b': (255, 90, 90), 'x': (255, 120, 210), 'y': (60, 220, 170)}
PS_SYM = {'a': 'cross', 'b': 'circle', 'x': 'square', 'y': 'triangle'}
NIN_RIM = (205, 205, 205)


# ------------------------------------------------------------------ helpers
def rng(seed): return np.random.default_rng(seed)

def noise(w, h, seed, scale=1.0):
    """Smooth noise in 0..1."""
    r = rng(seed)
    out = np.zeros((h, w))
    for s, amp in ((2, 0.5), (4, 0.3), (8, 0.2)):
        small = r.random((max(2, h // s + 2), max(2, w // s + 2)))
        out += amp * np.asarray(Image.fromarray((small * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC), float) / 255
    return out

def rough(mask, seed, amount=0.35, blur=0.9):
    """Brushy edges: blur the shape, push its edge in and out with noise, cut again."""
    h, w = mask.shape
    m = np.asarray(Image.fromarray((mask * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(blur)), float) / 255
    n = noise(w, h, seed) - 0.5
    m = np.clip((m - 0.5 + n * amount) * 4 + 0.5, 0, 1)
    return m

def ss(w, h, k=4): return w * k, h * k

def down(img, w, h):
    return img.resize((w, h), Image.LANCZOS)

def text_mask(text, w, h, height_frac=0.62, shear=0.18, cx=0.5, cy=0.5, k=4, seed=0, width_frac=None):
    """White brush lettering (Anton, slanted, rough edges) as a float mask at k times the size."""
    W, H = ss(w, h, k)
    size = int(H * height_frac * 1.35)
    font = ImageFont.truetype(FONT, size)
    im = Image.new('L', (W * 2, H * 2), 0); d = ImageDraw.Draw(im)
    bb = d.textbbox((0, 0), text, font=font)
    tw, th = bb[2] - bb[0], bb[3] - bb[1]
    d.text((W - tw / 2 - bb[0], H - th / 2 - bb[1]), text, font=font, fill=255)
    im = im.transform(im.size, Image.AFFINE, (1, shear, -shear * H, 0, 1, 0), Image.BICUBIC)
    if width_frac:   # squeeze to fit
        bbox = im.getbbox()
        if bbox and bbox[2] - bbox[0] > W * width_frac:
            f = W * width_frac / (bbox[2] - bbox[0])
            im = im.resize((int(im.size[0] * f), im.size[1]), Image.BICUBIC)
            pad = Image.new('L', (W * 2, H * 2), 0); pad.paste(im, ((W * 2 - im.size[0]) // 2, 0)); im = pad
    bbox = im.getbbox()
    out = Image.new('L', (W, H), 0)
    if bbox:
        g = im.crop(bbox); gx = int(W * cx - g.size[0] / 2); gy = int(H * cy - g.size[1] / 2)
        out.paste(g, (gx, gy))
    return rough(np.asarray(out, float) / 255, seed, 0.25, 1.2)

def comp(layers, W, H):
    """Layers of (mask 0..1, rgb) painted over each other, back to front."""
    rgb = np.zeros((H, W, 3)); a = np.zeros((H, W))
    for m, c in layers:
        c = np.broadcast_to(np.asarray(c, float), (H, W, 3)) if np.asarray(c).ndim == 1 else c
        rgb = rgb * (1 - m[..., None]) + c * m[..., None]
        a = a + m * (1 - a)
    # un-premultiply against the accumulated alpha
    return rgb, a

def to_img(rgb, a, w, h):
    W, H = a.shape[1], a.shape[0]
    arr = np.dstack([np.clip(rgb, 0, 255), np.clip(a * 255, 0, 255)]).astype(np.uint8)
    im = Image.fromarray(arr, 'RGBA')
    # resample premultiplied so dark fringes do not appear
    pm = np.asarray(im, float); pm[..., :3] *= pm[..., 3:4] / 255
    pim = Image.fromarray(pm.astype(np.uint8), 'RGBA').resize((w, h), Image.LANCZOS)
    p = np.asarray(pim, float); al = p[..., 3:4] / 255
    p[..., :3] = np.where(al > 0, p[..., :3] / np.maximum(al, 1e-3), 0)
    return Image.fromarray(np.clip(p, 0, 255).astype(np.uint8), 'RGBA')

def disc(W, H, cx, cy, r):
    y, x = np.mgrid[0:H, 0:W]
    return ((x - cx) ** 2 + (y - cy) ** 2 <= r * r).astype(float)

def ring(W, H, cx, cy, r0, r1):
    y, x = np.mgrid[0:H, 0:W]; d = np.sqrt((x - cx) ** 2 + (y - cy) ** 2)
    return ((d >= r0) & (d <= r1)).astype(float)

def poly_mask(W, H, pts, width=None):
    im = Image.new('L', (W, H), 0); d = ImageDraw.Draw(im)
    if width: d.line(pts, fill=255, width=int(width), joint='curve')
    else: d.polygon(pts, fill=255)
    return np.asarray(im, float) / 255

def rrect(W, H, x0, y0, x1, y1, rad, angle=0.0):
    im = Image.new('L', (W, H), 0); d = ImageDraw.Draw(im)
    d.rounded_rectangle((x0, y0, x1, y1), radius=rad, fill=255)
    if angle: im = im.rotate(angle, resample=Image.BICUBIC, center=((x0 + x1) / 2, (y0 + y1) / 2))
    return np.asarray(im, float) / 255

def grunge(W, H, seed, base, var=18):
    n = noise(W, H, seed + 7)
    g = np.asarray(base, float)[None, None, :] + (n[..., None] - 0.5) * var * 2
    return g

def splats(W, H, seed, cx, cy, r, count=10, size=0.06):
    r_ = random.Random(seed); m = np.zeros((H, W))
    for _ in range(count):
        a = r_.random() * math.tau; d = r * (1.0 + r_.random() * 0.25)
        x = cx + math.cos(a) * d; y = cy + math.sin(a) * d; s = W * size * (0.4 + r_.random())
        m = np.maximum(m, disc(W, H, x, y, s))
    return m


# ------------------------------------------------------------------ the pictures
def face(name, style, w, h, seed):
    k = 4; W, H = ss(w, h, k); cx, cy = W / 2, H / 2; R = W * 0.44
    col = PS_COL[name] if style == 'ps' else NIN_RIM
    glow = rough(disc(W, H, cx, cy, R * 1.04), seed, 0.5, 3)
    rim = rough(ring(W, H, cx, cy, R * 0.80, R * 0.98), seed + 1, 0.55, 1.5)
    inner = disc(W, H, cx, cy, R * 0.86)
    dark = grunge(W, H, seed, (22, 22, 24), 10)
    rimc = np.asarray(col, float) * 0.55
    layers = [(glow * 0.55, np.asarray(col, float) * 0.35), (inner, dark), (rim, rimc)]
    if style == 'ps':
        lw = W * 0.075; s = sym_mask(PS_SYM[name], W, H, cx, cy, R * 0.48, lw)
        s = rough(s, seed + 3, 0.3, 1.0)
        layers.append((s, col))
    else:
        layers.append((text_mask(name.upper(), w, h, 0.56, 0.16, 0.5, 0.52, k, seed + 3), (245, 245, 245)))
    rgb, a = comp(layers, W, H)
    return to_img(rgb, a, w, h)

def sym_mask(kind, W, H, cx, cy, r, lw):
    if kind == 'cross':
        d = r * 0.85
        return np.maximum(poly_mask(W, H, [(cx - d, cy - d), (cx + d, cy + d)], lw), poly_mask(W, H, [(cx - d, cy + d), (cx + d, cy - d)], lw))
    if kind == 'circle':
        return ring(W, H, cx, cy, r * 0.78 - lw / 2, r * 0.78 + lw / 2)
    if kind == 'square':
        d = r * 0.72; pts = [(cx - d, cy - d), (cx + d, cy - d), (cx + d, cy + d), (cx - d, cy + d), (cx - d, cy - d)]
        return poly_mask(W, H, pts, lw)
    if kind == 'triangle':
        d = r * 0.95; pts = [(cx, cy - d), (cx + d * 0.95, cy + d * 0.62), (cx - d * 0.95, cy + d * 0.62), (cx, cy - d)]
        return poly_mask(W, H, pts, lw)

def small_button(kind, style, w, h, seed):
    """The Start (menu) and Back (view) buttons: a dark disc with a light rim and a symbol."""
    k = 4; W, H = ss(w, h, k); cx, cy = W / 2, H / 2; R = W * 0.44
    rim = rough(ring(W, H, cx, cy, R * 0.80, R), seed, 0.25, 1.2)
    inner = disc(W, H, cx, cy, R * 0.84)
    layers = [(rough(disc(W, H, cx, cy, R * 1.02), seed + 1, 0.2, 2), (10, 10, 10)), (inner, grunge(W, H, seed, (40, 40, 42), 10)), (rim, (200, 200, 200))]
    lw = W * 0.07
    if style == 'nin':
        d = R * 0.42
        m = poly_mask(W, H, [(cx - d, cy), (cx + d, cy)], lw)
        if kind == 'menu': m = np.maximum(m, poly_mask(W, H, [(cx, cy - d), (cx, cy + d)], lw))
    else:   # PlayStation: Options (three lines) and Create (three rays)
        if kind == 'menu':
            d = R * 0.40; m = np.zeros((H, W))
            for dy in (-0.42, 0, 0.42): m = np.maximum(m, poly_mask(W, H, [(cx - d, cy + dy * R), (cx + d, cy + dy * R)], lw * 0.8))
        else:
            m = np.zeros((H, W)); ox, oy = cx, cy + R * 0.40; d0, d1 = R * 0.30, R * 0.78
            for ang in (-125, -90, -55):   # a fan of three strokes, like the Create button's mark
                a = math.radians(ang); m = np.maximum(m, poly_mask(W, H, [(ox + math.cos(a) * d0, oy + math.sin(a) * d0), (ox + math.cos(a) * d1, oy + math.sin(a) * d1)], lw * 0.8))
    layers.append((rough(m, seed + 2, 0.15, 0.8), (235, 235, 235)))
    rgb, a = comp(layers, W, H)
    return to_img(rgb, a, w, h)

def stick(label, w, h, seed, arrow=None, small=False):
    """A thumbstick seen from above: a grey ring with grips, a dark cap, its letter; an arrow for a direction."""
    k = 4; W, H = ss(w, h, k); cx, cy = W / 2, H / 2
    R = W * (0.40 if not arrow or arrow == 'press' or small else 0.32)
    if arrow in ('left',): cx = W * 0.58
    if arrow in ('right',): cx = W * 0.42
    if arrow in ('down',): cy = H * 0.42
    if arrow in ('up', 'press'): cy = H * 0.58
    sp = splats(W, H, seed, cx, cy, R, 9, 0.035) if not small else np.zeros((H, W))
    outer = rough(disc(W, H, cx, cy, R * 1.05), seed + 1, 0.3, 1.5)
    ringm = rough(ring(W, H, cx, cy, R * 0.72, R * 0.96), seed + 2, 0.25, 1.2)
    cap = disc(W, H, cx, cy, R * 0.74)
    layers = [(np.maximum(sp, outer), (12, 12, 12)), (ringm, grunge(W, H, seed, (110, 110, 112), 25)), (cap, grunge(W, H, seed + 5, (32, 32, 34), 12))]
    t = text_mask(label, w, h, 0.32 if not small else 0.36, 0.16, cx / W, cy / H, k, seed + 3)
    layers.append((t, (245, 245, 245)))
    if arrow:
        lw = W * 0.06; m = np.zeros((H, W))
        if arrow == 'left':  ax, ay, pts = cx - R * 1.35, cy, [(0.18, -0.25), (0, 0), (0.18, 0.25)]
        if arrow == 'right': ax, ay, pts = cx + R * 1.35, cy, [(-0.18, -0.25), (0, 0), (-0.18, 0.25)]
        if arrow == 'down':  ax, ay, pts = cx, cy + R * 1.35, [(-0.25, -0.18), (0, 0), (0.25, -0.18)]
        if arrow in ('up', 'press'):
            ax, ay, pts = cx, cy - R * 1.35, [(-0.25, 0.18), (0, 0), (0.25, 0.18)]
            if arrow == 'press': pts = [(-0.25, -0.18), (0, 0), (0.25, -0.18)]; ay = cy - R * 1.25
        p = [(ax + dx * R, ay + dy * R) for dx, dy in pts]
        m = rough(poly_mask(W, H, p, lw), seed + 4, 0.1, 0.6)
        if arrow == 'press': m = np.maximum(m, rough(poly_mask(W, H, [(ax, ay - R * 0.45), (ax, ay)], lw), seed + 6, 0.1, 0.6))
        outline = np.asarray(Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(9)), float) / 255
        layers += [(outline, (10, 10, 10)), (m, (245, 245, 245))]
    rgb, a = comp(layers, W, H)
    return to_img(rgb, a, w, h)

def plate(texts, w, h, seed, kind):
    """The shoulder buttons: a dark plate with a light edge, tilted like the game's, and white lettering."""
    k = 4; W, H = ss(w, h, k)
    layers = []
    if kind == 'bumper':
        ang = 8 if texts[0].startswith(('L', 'Z')) else -8
        boxes = [(W * 0.10, H * 0.24, W * 0.90, H * 0.80, ang)]
    elif kind == 'trigger':
        boxes = [(W * 0.22, H * 0.10, W * 0.78, H * 0.90, 0)]
    else:
        boxes = [(W * 0.06, H * 0.08, W * 0.48, H * 0.92, 0), (W * 0.52, H * 0.08, W * 0.94, H * 0.92, 0)]
    for i, (x0, y0, x1, y1, ang) in enumerate(boxes):
        rad = W * 0.06
        out = rough(rrect(W, H, x0 - 6, y0 - 6, x1 + 6, y1 + 6, rad + 6, ang), seed + i, 0.25, 1.5)
        edge = rough(rrect(W, H, x0, y0, x1, y1, rad, ang), seed + 10 + i, 0.15, 1.0)
        fill = rrect(W, H, x0 + 7, y0 + 7, x1 - 7, y1 - 7, max(rad - 7, 2), ang)
        layers += [(out, (10, 10, 10)), (edge, (200, 200, 200)), (fill, grunge(W, H, seed + i, (48, 48, 50), 22))]
        cxr, cyr = (x0 + x1) / 2 / W, (y0 + y1) / 2 / H
        hf = 0.40 if kind == 'bumper' else 0.34
        t = text_mask(texts[i], w, h, hf, 0.16, cxr, cyr, k, seed + 20 + i, width_frac=(x1 - x0) / W * 0.8)
        if ang: t = np.asarray(Image.fromarray((t * 255).astype(np.uint8)).rotate(ang, resample=Image.BICUBIC, center=(cxr * W, cyr * H)), float) / 255
        layers.append((t, (245, 245, 245)))
    rgb, a = comp(layers, W, H)
    return to_img(rgb, a, w, h)

def draw(name, kind, w, h, style):
    seed = zlib.crc32((name + style).encode()) % 100000
    ps = style == 'ps'
    if kind == 'face': return face(name, style, w, h, seed)
    if kind == 'menu': return small_button('menu', style, w, h, seed)
    if kind == 'view': return small_button('view', style, w, h, seed)
    lab = {'ls': 'L', 'rs': 'R', 'rs_press': 'R', 'ls_down': 'L', 'ls_left': 'L', 'ls_right': 'L', 'ls_up': 'L'}
    if kind.startswith('stick'):
        if name == 'rs_press' and ps: return stick('R3', w, h, seed, 'press')
        arrow = {'stick': None, 'stick_press': 'press', 'stick_down': 'down', 'stick_left': 'left', 'stick_right': 'right', 'stick_up_small': 'up'}[kind]
        return stick(lab[name], w, h, seed, arrow, small=kind.endswith('small'))
    if kind == 'bumper': return plate([('L1' if ps else 'L') if name == 'lb' else ('R1' if ps else 'R')], w, h, seed, 'bumper')
    if kind == 'trigger': return plate([('L2' if ps else 'ZL') if name == 'lt' else ('R2' if ps else 'ZR')], w, h, seed, 'trigger')
    if kind == 'triggers': return plate(['L2', 'R2'] if ps else ['ZL', 'ZR'], w, h, seed, 'triggers')
    raise ValueError(kind)


def main():
    out = sys.argv[1]; preview = sys.argv[2] if len(sys.argv) > 2 else None
    lines = ['// Generated by source/tools/prompts.py: the mod\'s own PlayStation and Nintendo button pictures (BC7), and',
             '// the hash of the game\'s Xbox picture each one stands in for. Do not edit.',
             '#pragma once', '#include <stdint.h>',
             'struct PromptArt { uint64_t hash; uint32_t w, h; const char* name; const uint8_t* ps; const uint8_t* nin; };', '']
    rows = []; pics = []
    for name, h64, w, h, kind in ARTS:
        names = {}
        for style in ('ps', 'nin'):
            im = draw(name, kind, w, h, style)
            pics.append((name + '/' + style, im))
            W4, H4 = (w + 3) // 4 * 4, (h + 3) // 4 * 4
            canvas = Image.new('RGBA', (W4, H4), (0, 0, 0, 0)); canvas.paste(im, (0, 0))
            data = bc7enc.encode(np.asarray(canvas))
            var = 'k_%s_%s' % (name, style)
            lines.append('static const uint8_t %s[] = {' % var)
            for i in range(0, len(data), 32): lines.append('    ' + ', '.join('0x%02x' % b for b in data[i:i + 32]) + ',')
            lines.append('};')
            names[style] = var
        rows.append('    { 0x%016xull, %d, %d, "%s", %s, %s },' % (h64, w, h, name, names['ps'], names['nin']))
    lines.append('static const PromptArt k_promptArts[] = {'); lines += rows; lines.append('};')
    lines.append('constexpr int kPromptArts = %d;' % len(ARTS))
    open(out, 'w').write('\n'.join(lines) + '\n')
    print('wrote', out, len(ARTS), 'pictures')
    if preview:
        cell = 120; cols = 6
        rowsn = (len(pics) + cols - 1) // cols
        sheet = Image.new('RGBA', (cols * cell, rowsn * cell), (80, 80, 80, 255)); d = ImageDraw.Draw(sheet)
        for i, (nm, im) in enumerate(pics):
            x, y = (i % cols) * cell, (i // cols) * cell
            big = im.resize((im.size[0] * 2 if im.size[0] <= 56 else im.size[0], im.size[1] * 2 if im.size[0] <= 56 else im.size[1]), Image.LANCZOS)
            sheet.alpha_composite(big, (x + 4, y + 4)); d.text((x + 4, y + cell - 14), nm, fill=(255, 255, 0, 255))
        sheet.save(preview)


if __name__ == '__main__':
    main()
