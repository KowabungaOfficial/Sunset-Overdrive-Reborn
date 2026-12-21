#!/usr/bin/env python3
"""menupatch.py - build the in-game Options menu patch.

Reads the game's own Options menu files (ui/export/pause/options.gfx and
ui/export/lobby/options.gfx, taken from assets_archive/g05s000 with
extractui.py) and writes source/src/menu_patch_data.h: a list of small edits
(offset, bytes removed, bytes inserted) for each file. The mod applies the
edits in memory when the game loads the menu, after checking the file is
exactly the one the edits were made for. No game file is copied into the mod
and nothing on disk is changed.

The edits add rows to the menu's Gameplay and Advanced Video pages. Each row
is an ordinary arrow selector of the game's own (OptionsArrowSelectionWidget).
A row reads its value with ExternalInterface.call('localize', 'SOR_GET_<id>')
and reports a change with ExternalInterface.call('localize', 'SOR_SET_<id>_<n>');
the mod answers both in its hook of the game's text lookup (menu.cpp).

The other files it patches the same way: the root movie (uimanageras3.swf: the mouse wheel pictures), the title
screen (lobby/title.gfx: MULTIPLAYER and SPLIT SCREEN, and the title screen going on by itself), the HUD's markers
(HUD/POIs.gfx), the HUD (HUD.gfx), the character creator (fortmenu/Vanity_2.swf), the pause menu's map
(pause/Map.gfx: the other players, live, with their names), the pause menu's tab bar (PauseShell.gfx: a MULTIPLAYER tab
with the game's own multiplayer icon) and the game's own multiplayer page behind it (pause/Multiplayer.gfx: the mod's
multiplayer actions as its list).

Usage: menupatch.py pause_options.gfx lobby_options.gfx out.h [uimanageras3.swf title.gfx POIs.gfx HUD.gfx
       Vanity_2.swf Map.gfx PauseShell.gfx Multiplayer.gfx Radar.gfx]
"""
import struct, sys, zlib, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import abcdump

# ------------------------------------------------------------------ the rows
# (key, title, [value labels]). The key names the setting in menu.cpp.
# Row ids are 100 + position in ROWS, the same in both files.
TITLE_DX, TITLE_DY = 78.0, -139.0  # the main menu rows moved right and up, in TitleMenu's own pixels (2 screen pixels each at 4K)

def pct(a, b, s): return ['Off'] + ['%d%%' % v for v in range(a, b + 1, s)]
def HUNDREDTHS(vals): return ['%d.%02d' % (v // 100, v % 100) for v in vals]
FOV = ['Game Default (69)'] + [str(v) for v in range(60, 121, 5)]
FPS = ['Off', '30', '40', '45', '50', '60', '72', '75', '90', '100', '120', '144', '165', '180', '240']
# A row's fifth field, when there is one, places it: 'replace': (index variable, the game's title) puts it in the place of
# the game's own row (that row is no longer added, and the game no longer fills it in SetOptionsInfo); 'after': (index
# variable, the variable of the row after it) puts it just below a row of the game's (the rows below move down one);
# 'slider': the game's slider (11 notches) instead of an arrow selector. Other rows go after the page's own rows.
ROWS_VIDEO = [      # Advanced Video page
    ('fpscap',     'Frame Rate Limit',         FPS, {'replace': ('VIDEO_ADVANCED_FRAMERATE_THROTTLE_INDEX', 'SETTINGS_FRAMERATE_THROTTLE')}),
    ('fov',        'Field of View',            FOV),
    ('drawdist',   'Draw Distance',            ['Game Default', 'Far', 'Very Far', 'Maximum']),
    ('detail',     'Level of Detail',          ['Game Default', 'High', 'Very High', 'Maximum']),
    ('vignette',   'Vignette',                 ['Off', 'On']),
    ('lensdirt',   'Lens Dirt',                ['Off', 'On']),
    ('lensflare',  'Lens Flare',               ['Off', 'On']),
    ('grading',    'Color Grading',            ['Off', 'On']),
    ('outlines',   'Enemy Outlines',           ['Off', 'On']),
    ('ultrawide',  'Ultrawide: Full Picture',  ['Off', 'On']),
    ('hudedges',   'Ultrawide: HUD at the Sides', ['Off', 'On']),
    ('hudcracks',  'HUD Screen Cracks',        ['Off', 'On']),
    ('showfps',    'Frame Rate Counter',       ['Off', 'On', 'With Frame Time']),
    ('vulkan',     'Graphics API (Restart)',   ['DirectX 11', 'Vulkan']),
    ('stutter',    'SSD Stutter Fix (Restart)', ['Off', 'With DirectX 11', 'Always']),
    ('nomblur',    'Motion Blur Off Everywhere (Restart)', ['Off', 'On']),
    ('radialblur', 'Radial Blur',              ['Off', 'On']),
]
ROWS_GAMEPLAY = [
    ('prompts',    'Button Prompts',           ['Automatic', 'Xbox', 'PlayStation', 'Nintendo']),
    ('input',      'Input Device',             ['Both at Once', 'Last Used', 'Controller Only', 'Keyboard and Mouse Only']),
    ('deadzone',   'Extra Stick Deadzone',     pct(5, 40, 5)),
    ('shake',      'Screen Shake',             ['Off', 'On']),
    ('runbg',      'Keep Running in Background', ['Off', 'On']),
    ('mutebg',     'Mute in Background',       ['Off', 'On']),
    ('skipintro',  'Skip Intro Videos',        ['Off', 'On']),
    ('cursor',     'Keep Mouse in Window',     ['Off', 'On']),
    ('morepads',   'All Controllers (Restart)', ['Xbox Only', 'Every Controller']),
    ('priority',   'High Priority (Less Stutter)', ['Off', 'On']),
    ('updates',    'Update Notices',           ['Off', 'On']),
    ('follow',     'Co-op: Follow the Host',   ['Off', 'On']),
    ('name',       'Your Name',                None),
    ('netmode',    'Multiplayer: How Players Connect', ['Internet', 'P2P', 'Your Own Network Only']),
    ('mppublic',   'Multiplayer: Show My Game on the World List', ['Off', 'On']),
    ('gametype',   'Multiplayer: Host a', ['Story Co-op (up to 4)', 'Free Roam (up to 8)', 'Chaos Squad (up to 8)']),
    ('mpchar',     'Multiplayer: Your Character', ['Story Character', 'Multiplayer Character']),
    ('guestchar',  'Multiplayer Character: Starts As', ['New Character', 'Copy of Your Story Save']),
    ('splitown',   "Split Screen: Players' Own Saves", ['Off', 'On']),
]
ROWS_CONTROLLER = [  # Controller page, after the game's rows
    ('gyro',       'Gyro Aiming',              ['Off', 'Always On', 'While Aiming (Left Trigger)']),
    # gyro sensitivity as a plain number (real world sensitivity: 1.00 turns the camera as far as the controller turned),
    # 0.10 at a time up to 3.00; vertical as a share of it. menu.cpp keeps both in hundredths.
    ('gyrosens',   'Gyro Sensitivity',         HUNDREDTHS(list(range(50, 301, 10)) + list(range(325, 501, 25)) + list(range(550, 801, 50)))),
    ('gyrovert',   'Gyro Vertical Sensitivity', HUNDREDTHS(range(50, 151, 10))),
    ('gyrospace',  'Gyro: Turn With',          ['Player Space', 'World Space', 'Local Yaw', 'Local Roll', 'Local Yaw and Roll']),
    ('gyroinvx',   'Gyro: Invert Left / Right', ['Off', 'On']),
    ('gyroinvy',   'Gyro: Invert Up / Down',   ['Off', 'On']),
    ('gyrocal',    'Gyro Calibration',         ['Automatic', 'Calibrate Now']),
]
# Video page. A row whose values are None asks the mod for its list when the menu opens
# (SOR_LIST_<id>_<n>, one label at a time, "" after the last): the monitors, the resolutions of the monitor in use, and
# (Gameplay) the player's name: the name, the default name, and CHANGE NAME (opens the name editor).
ROWS_DISPLAY = [
    ('resolution', 'Resolution',               None, {'replace': ('VIDEO_DISPLAY_RESOLUTION_INDEX', 'SETTINGS_DISPLAY_RESOLUTION')}),
    ('aa',         'Anti-Aliasing',            ['Off', 'FXAA', 'SMAA', 'SMAA T2x', 'TAA'], {'replace': ('VIDEO_ANTI_ALIASING_INDEX', 'SETTINGS_ANTI_ALIASING')}),
    ('taasharp',   'TAA Sharpness',            ['Off'] + [str(v) for v in range(10, 101, 10)], {'after': ('VIDEO_ANTI_ALIASING_INDEX', 'VIDEO_VSYNC_INDEX'), 'slider': True}),
    ('monitor',    'Monitor',                  None),
    ('renderscale', 'Render Scale',            ['50%', '67%', '75%', '85%', '100%', '125%', '150%', '200%']),
    ('taasmaa',    'SMAA Fallback (TAA)',      ['Off', 'On']),
    ('windowmode', 'Window Mode',              ['Use Display Mode', 'Borderless Fullscreen', 'Window'], {'after': ('VIDEO_DISPLAY_MODE_INDEX', 'VIDEO_ANTI_ALIASING_INDEX')}),
]
_NO = set(os.environ.get('MENUPATCH_NO', '').split(','))     # testing: leave parts out (slider, controller, dpad, replace, after, optskip)
def _row(g, r):
    o = dict(r[3]) if len(r) > 3 else {}
    if 'slider' in _NO: o.pop('slider', None)
    if 'replace' in _NO or ('replace' in o and ('replace_' + r[0]) in _NO): o.pop('replace', None)
    if 'after' in _NO: o.pop('after', None)
    return (g, r[0], r[1].upper(), [v.upper() for v in r[2]] if r[2] else None, o)
def _row_unused(g, r): return (g, r[0], r[1].upper(), [v.upper() for v in r[2]] if r[2] else None, r[3] if len(r) > 3 else {})
ROWS = [_row('video', r) for r in ROWS_VIDEO] + [_row('gameplay', r) for r in ROWS_GAMEPLAY] + [_row('display', r) for r in ROWS_DISPLAY] + \
       ([_row('controller', r) for r in ROWS_CONTROLLER] if 'controller' not in _NO else [])       # the game's own rows are in capitals
ROW_ID0 = 100

# ------------------------------------------------------------------ reading
class R(abcdump.R):
    pass

def u30b(v):
    out = bytearray()
    while True:
        c = v & 0x7f; v >>= 7
        if v: out.append(c | 0x80)
        else: out.append(c); return bytes(out)

def s24b(v): return struct.pack('<i', v)[:3]

class Pos:
    """Offsets of everything the patch touches, relative to the ABC data."""

def parse_traits(r, a, rec=None):
    start = r.p
    n = r.u30(); out = []
    for _ in range(n):
        nm = r.u30(); k = r.u8(); t = k & 0xf
        if t in (0, 6):
            r.u30(); r.u30(); vi = r.u30()
            if vi: r.u8()
        elif t in (1, 2, 3):
            r.u30(); m = r.u30(); out.append((t, nm, m))
        elif t in (4, 5):
            r.u30(); r.u30()
        if k >> 4 & 4:
            [r.u30() for _ in range(r.u30())]
    return start, r.p, n, out

def parse(abc):
    """Walk the ABC block and note the offsets the patch needs."""
    P = Pos(); r = R(abc); r.u16(); r.u16()
    a = abcdump.ABC(abc)          # names
    P.abc = a
    def pool(read):
        off = r.p; n = r.u30()
        for _ in range(max(n - 1, 0)): read()
        return off, n, r.p
    P.ints = pool(r.s32); P.uints = pool(r.u30); P.dbls = pool(r.d64)
    P.strs = pool(lambda: r.raw(r.u30()))
    P.nss = pool(lambda: (r.u8(), r.u30()))
    P.nssets = pool(lambda: [r.u30() for _ in range(r.u30())])
    def mn():
        k = r.u8()
        if k in (0x07, 0x0D): r.u30(); r.u30()
        elif k in (0x0F, 0x10): r.u30()
        elif k in (0x11, 0x12): pass
        elif k in (0x09, 0x0E): r.u30(); r.u30()
        elif k in (0x1B, 0x1C): r.u30()
        elif k == 0x1D: r.u30(); [r.u30() for _ in range(r.u30())]
    P.mns = pool(mn)
    off = r.p; n = r.u30()
    for _ in range(n):
        pc = r.u30(); r.u30(); [r.u30() for _ in range(pc)]; r.u30(); fl = r.u8()
        if fl & 0x08:
            for _ in range(r.u30()): r.u30(); r.u8()
        if fl & 0x80: [r.u30() for _ in range(pc)]
    P.methods = (off, n, r.p)
    for _ in range(r.u30()):
        r.u30(); [r.u30() for _ in range(2 * r.u30())]
    nc = r.u30(); P.inst = []
    for i in range(nc):
        nm = r.u30(); sup = r.u30(); fl = r.u8()
        if fl & 0x08: r.u30()
        [r.u30() for _ in range(r.u30())]
        ii = r.u30()
        tr = parse_traits(r, a)
        P.inst.append(dict(name=nm, sup=sup, iinit=ii, traits=tr))
    for i in range(nc):
        r.u30(); parse_traits(r, a)
    for _ in range(r.u30()):
        r.u30(); parse_traits(r, a)
    off = r.p; n = r.u30(); P.bodies = {}
    for _ in range(n):
        st = r.p; m = r.u30(); hdr = r.p
        ms = r.u30(); lc = r.u30(); isd = r.u30(); msd = r.u30()
        clo = r.p; cl = r.u30(); co = r.p; r.p += cl
        exo = r.p; ex = [[r.u30() for _ in range(5)] for _ in range(r.u30())]
        parse_traits(r, a)
        P.bodies[m] = dict(start=st, hdr=hdr, max_stack=ms, locals=lc, isd=isd, msd=msd,
                           clen_off=clo, code_off=co, code_len=cl, ex_off=exo, ex=ex, end=r.p)
    P.bodies_hdr = (off, n, r.p)
    assert r.p == len(abc), 'ABC not fully read'
    return P

# ------------------------------------------------------------------ code
def instrs(a, code):
    """(offset, opcode, [operands], length) for each instruction."""
    r = R(code); out = []
    while r.p < len(code):
        at = r.p; c = r.u8()
        if c == 0x1b:
            d = r.s24(); n = r.u30(); cs = [r.s24() for _ in range(n + 1)]
            out.append((at, c, [d, n] + cs, r.p - at)); continue
        name, args = abcdump.O[c]; ops = []
        for t in args:
            if t in ('mn', 'u', 'str', 'int', 'uint', 'dbl', 'm'): ops.append(r.u30())
            elif t == 'b': ops.append(r.u8())
            elif t == 'j': ops.append(r.s24())
        out.append((at, c, ops, r.p - at))
    return out

class Asm:
    """A tiny assembler: ops by name, labels for branches. jump_orig(x) jumps to offset x of the method's original code
    (patch_body works out the distance once it knows where everything lands)."""
    def __init__(s): s.parts = []; s.labels = {}; s.fix = []; s.orig = []
    def jump_orig(s, target):
        s.orig.append((len(s.bytes()) + 1, target)); s.parts.append(bytes([0x10, 0, 0, 0]))
    def built(s): return (s.build(), list(s.orig))
    def op(s, name, *args):
        code = next(c for c, (n, _) in abcdump.O.items() if n == name)
        kinds = abcdump.O[code][1]; b = bytearray([code])
        for k, v in zip(kinds, args):
            if k == 'j':
                s.fix.append((len(s.bytes()) + len(b), v)); b += b'\0\0\0'
            elif k == 'b': b.append(v & 0xff)
            else: b += u30b(v)
        s.parts.append(bytes(b))
    def label(s, name): s.labels[name] = len(s.bytes())
    def bytes(s): return b''.join(s.parts)
    def build(s):
        b = bytearray(s.bytes())
        for at, lab in s.fix:
            b[at:at + 3] = s24b(s.labels[lab] - (at + 3))
        return bytes(b)

# ------------------------------------------------------------------ the patch
class Patch:
    def __init__(s, data):
        s.data = data
        # SWF/GFX header and tags (uncompressed GFX)
        assert data[:3] in (b'GFX', b'FWS')
        nbits = data[8] >> 3
        p = 8 + (5 + 4 * nbits + 7) // 8 + 4
        while True:
            code, = struct.unpack_from('<H', data, p); hp = p; p += 2
            t, n = code >> 6, code & 0x3f
            long_len = n == 0x3f
            if long_len: n, = struct.unpack_from('<I', data, p); p += 4
            if t == 82:
                s.tag_len_off = hp + 2; assert long_len
                s.tag_len = n
                e = data.index(b'\0', p + 4)
                s.abc0 = e + 1; s.abc = data[s.abc0:p + n]
                break
            p += n
        s.P = parse(s.abc); s.a = s.P.abc
        s.edits = []        # (abc offset, removed length, inserted bytes)
        s.new_strs = []; s.new_mns = []; s.new_methods = []; s.new_bodies = []; s.new_nss = []

    # constant pool additions (indices continue after the existing ones)
    def string(s, text):
        base = max(s.P.strs[1], 1)
        b = text.encode('utf8')
        for i, (t, _) in enumerate(s.new_strs):
            if t == b: return base + i
        s.new_strs.append((b, u30b(len(b)) + b)); return base + len(s.new_strs) - 1
    def pkg_qname(s, pkg, text):
        """A class name in a package the movie's code does not use yet (a new package namespace and its QName)."""
        key = ('pq', pkg, text)
        for i, (k, _) in enumerate(s.new_mns):
            if k == key: return max(s.P.mns[1], 1) + i
        nsi = None
        for i, (k, _) in enumerate(s.new_nss):
            if k == pkg: nsi = max(s.P.nss[1], 1) + i
        if nsi is None:
            s.new_nss.append((pkg, bytes([0x16]) + u30b(s.string(pkg)))); nsi = max(s.P.nss[1], 1) + len(s.new_nss) - 1
        s.new_mns.append((key, bytes([0x07]) + u30b(nsi) + u30b(s.string(text))))
        return max(s.P.mns[1], 1) + len(s.new_mns) - 1
    def qname(s, text):
        base = max(s.P.mns[1], 1)
        key = ('q', text)
        for i, (k, _) in enumerate(s.new_mns):
            if k == key: return base + i
        s.new_mns.append((key, bytes([0x07]) + u30b(s.pubns) + u30b(s.string(text))))
        return base + len(s.new_mns) - 1

    def new_method(s, name, nparams, nlocals, tb):
        """A new method on the class being patched (its trait is added to s.class_traits[s.ci]); its code comes later
        (set_body). nparams untyped parameters."""
        mi = s.P.methods[1] + len(s.new_methods)
        s.new_methods.append(u30b(nparams) + u30b(0) + b''.join(u30b(0) for _ in range(nparams)) + u30b(s.string(name)) + bytes([0]))
        s.new_bodies.append(None)
        s.pending = getattr(s, 'pending', {}); s.pending[mi] = (nlocals, tb)
        s.class_traits.setdefault(s.ci, []).append(u30b(s.qname(name)) + bytes([0x01]) + u30b(0) + u30b(mi))
        return mi
    def set_body(s, mi, code, max_stack):
        nlocals, tb = s.pending[mi]
        k = mi - s.P.methods[1]
        s.new_bodies[k] = u30b(mi) + u30b(max_stack) + u30b(nlocals) + u30b(tb['isd']) + u30b(tb['msd']) + u30b(len(code)) + code + u30b(0) + u30b(0)

    def find_class(s, name, sup):
        for i, ins in enumerate(s.P.inst):
            if s.a.mn(ins['name']) == name and s.a.mn(ins['sup']) == sup: return i
        raise SystemExit('class %s not found' % name)

    def method_of(s, ci, name):
        for t, nm, m in s.P.inst[ci]['traits'][3]:
            if s.a.mn(nm) == name: return m
        raise SystemExit('method %s not found' % name)

    def code(s, m):
        b = s.P.bodies[m]; return s.abc[b['code_off']:b['code_off'] + b['code_len']]

    def harvest(s, ms, opname, name):
        """The multiname index the game's own code uses for opname <name>."""
        want = next(c for c, (n, _) in abcdump.O.items() if n == opname)
        for m in (ms if isinstance(ms, (list, tuple)) else [ms]):
            for at, c, ops, ln in instrs(s.a, s.code(m)):
                if c == want and s.a.mn(ops[0]) == name: return ops[0]
        raise SystemExit('%s %s not found' % (opname, name))

    def harvest_any(s, opname, name):
        want = next(c for c, (n, _) in abcdump.O.items() if n == opname)
        for m in s.P.bodies:
            for at, c, ops, ln in instrs(s.a, s.code(m)):
                if c == want and s.a.mn(ops[0]) == name: return ops[0]
        raise SystemExit('%s %s not found anywhere' % (opname, name))

    def build(s, wheel_only=False):
        a = s.a
        if wheel_only:          # the root movie (UIManagerAS3.swf): its KeybindRepository is the one every menu uses
            s.class_traits = {}; s.swap_wheel_icons(); return s
        # the public namespace, for the names this patch adds
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        # Both files hold both Options menus: lobby.menus.OptionsMenu (title screen) and pause.menus.OptionsMenu (in a game).
        done = 0
        for ci, ins in enumerate(s.P.inst):
            if a.mn(ins['name']) == 'OptionsMenu' and any(a.mn(n) == 'AddProperty' for t, n, m in ins['traits'][3]):
                s.build_class(ci); done += 1
        assert done == 2, 'expected two Options menus, found %d' % done
        # the pause menu's category list shows 8 (the mod's MULTIPLAYER after EXIT TO MAIN MENU)
        n = 0
        for mm, b in s.P.bodies.items():
            ii = instrs(a, s.code(mm))
            for k in range(1, len(ii) - 1):
                if ii[k][1] == 0x24 and ii[k][2][0] == 7 and ii[k + 1][1] == 0x61 and a.mn(ii[k + 1][2][0]) == 'itemsToShow' and \
                   any(x[1] == 0x2c and a.s(x[2][0]) == 'pause.elements.OptionsCategoryListItem' for x in ii[max(0, k - 8):k]):
                    s.edits.append((b['code_off'] + ii[k][0] + 1, 1, bytes([8]))); n += 1
        assert n <= 1, 'pause category list itemsToShow found %d times' % n
        # every choice's text passes through the mod once when a row is set up (OptionsArrowSelectionWidget.SetPropertyData):
        #   valuesArray[i] = ExternalInterface.call('localize', 'SOR_LABEL|' + valuesData[i].label)
        n = 0
        for ci, ins in enumerate(s.P.inst):
            if a.mn(ins['name']) != 'OptionsArrowSelectionWidget': continue
            m = s.method_of(ci, 'SetPropertyData'); ii = instrs(a, s.code(m))
            k = next(k for k in range(len(ii) - 1) if ii[k][1] == 0x66 and a.mn(ii[k][2][0]) == 'label' and ii[k + 1][1] == 0x61)
            loc = s.P.bodies[m]['locals']
            A = Asm(); A.op('coerce_s'); A.op('setlocal', loc)
            A.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); A.op('pushstring', s.string('localize'))
            A.op('pushstring', s.string('SOR_LABEL|')); A.op('getlocal', loc); A.op('add')
            A.op('callproperty', s.harvest_any('callpropvoid', 'call'), 2); A.op('coerce_s')
            s.patch_body(m, [(ii[k + 1][0], A.build())], 4, 1); n += 1
        assert n >= 1, 'OptionsArrowSelectionWidget not found'
        s.swap_wheel_icons()
        return s

    # ---- the title screen (ui/export/lobby/title.gfx): MULTIPLAYER and SPLIT SCREEN after the single player ones.
    # The list shows 5 rows (itemsToShow): the two new items pushed the game's own EXIT TO DESKTOP out of sight, so it
    # shows 7 now (CONTINUE GAME, NEW GAME, LOAD GAME, MULTIPLAYER, SPLIT SCREEN, OPTIONS, EXIT TO DESKTOP).
    def build_title(s):
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        ci = s.find_class('TitleMenu', 'Menu'); s.ci = ci
        m = s.method_of(ci, 'UpdatePlayAsData')
        tb = s.P.bodies[s.method_of(ci, 'ToOptions')]
        traits = []; items = b''
        for method, request, label in (('SorMultiplayer', 'SOR_OPEN_MULTIPLAYER', 'SOR_TITLE_MULTIPLAYER'),
                                       ('SorSplitScreen', 'SOR_OPEN_SPLITSCREEN', 'SOR_TITLE_SPLITSCREEN')):
            # the new method: <method>() { ExternalInterface.call('localize', '<request>') }
            A = Asm(); A.op('getlocal0'); A.op('pushscope')
            A.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); A.op('pushstring', s.string('localize'))
            A.op('pushstring', s.string(request)); A.op('callpropvoid', s.harvest_any('callpropvoid', 'call'), 2)
            A.op('returnvoid'); code = A.build()
            mi = s.P.methods[1] + len(s.new_methods)
            s.new_methods.append(u30b(0) + u30b(0) + u30b(s.string(method)) + bytes([0]))
            s.new_bodies.append(u30b(mi) + u30b(3) + u30b(1) + u30b(tb['isd']) + u30b(tb['msd']) + u30b(len(code)) + code + u30b(0) + u30b(0))
            tname = s.qname(method)
            traits.append(u30b(tname) + bytes([0x01]) + u30b(0) + u30b(mi))
            # the list item: { label: Localize('<label>'), externMethodName: null, func: this.<method> }
            B = Asm(); B.op('getlocal2')
            B.op('pushstring', s.string('label'))
            B.op('findpropstrict', s.harvest(s.method_of(ci, 'Intro'), 'findpropstrict', 'Localize'))
            B.op('pushstring', s.string(label))
            B.op('callproperty', s.harvest(s.method_of(ci, 'Intro'), 'callproperty', 'Localize'), 1)
            B.op('pushstring', s.string('externMethodName')); B.op('pushnull')
            B.op('pushstring', s.string('func')); B.op('getlocal0'); B.op('getproperty', tname)
            B.op('newobject', 3); B.op('callpropvoid', s.harvest(m, 'callpropvoid', 'push'), 1)
            items += B.build()
        s.class_traits[ci] = traits
        s.title_tb = tb
        # the main menu's rows sit higher and further right (the layout asked for in 2.16), moved in TitleMenu
        dx = float(os.environ.get('MENUPATCH_TITLE_DX', TITLE_DX)); dy = float(os.environ.get('MENUPATCH_TITLE_DY', TITLE_DY))
        # (the rows shown are playAsList's: UpdatePlayAsData fills it; list_i, the console's list, goes with it)
        s.file_extra = move_placed(s.data, 'playAsList', dx, dy) + move_placed(s.data, 'list_i', dx, dy) if (dx or dy) else []
        assert dx == dy == 0 or len(s.file_extra) == 2, 'playAsList and list_i not found once each'
        # where the "has saves" and "no saves" branches meet (the jump's target), before OPTIONS
        ins = instrs(a, s.code(m))
        jumps = [(at, ln, ops) for at, c, ops, ln in ins if c == 0x10]
        at, ln, ops = jumps[0]; join = at + ln + ops[0]
        # split screen: the other players' copies wait on their title screen for player 1's choice, asking each frame
        # (SorPoll, added below):  "c" continue your own game, "n" make a new one (the new game's save slots).
        #   addEventListener(Event.ENTER_FRAME, this.SorPoll)
        poll = s.new_method('SorPoll', 1, 3, tb)
        C = Asm()
        C.op('getlocal0'); C.op('getlex', s.harvest_any('getlex', 'Event')); C.op('getproperty', s.harvest_any('getproperty', 'ENTER_FRAME'))
        C.op('getlocal0'); C.op('getproperty', s.qname('SorPoll'))
        C.op('callpropvoid', s.harvest_any('callpropvoid', 'addEventListener'), 2)
        last = [x for x, c, o2, l2 in ins if c == 0x47][-1]
        s.patch_body(m, [(join, items), (last, C.build())], 3)
        # SorPoll(e) { var a:String = ExternalInterface.call('localize', 'SOR_TITLE_POLL');
        #   if (a == 'c' && saveData.length > 0) ContinueGame(); else if (a == 'c' || a == 'n') { if (saveData.length > 0) ToNewSaveSlots(); else StartNewGameFirstTime(); } }
        D = Asm(); D.op('getlocal0'); D.op('pushscope')
        # the main menu itself is on screen (the legal / autosave notice is gone, and it is not a save slot list):
        #   if (m_Legal == null && mode != MODE_LOAD_GAME && mode != MODE_NEW_GAME) ExternalInterface.call('localize', 'SOR_TITLE_MENU')
        legal = s.harvest(s.method_of(ci, 'OnLegalHide'), 'getproperty', 'm_Legal')
        modep = s.harvest(s.method_of(ci, 'ToPlayAs'), 'getproperty', 'mode')
        D.op('getlocal0'); D.op('getproperty', legal); D.op('iftrue', 'notmenu')
        for md in ('loadgame', 'newgame'):
            D.op('getlocal0'); D.op('getproperty', modep); D.op('pushstring', s.string(md)); D.op('ifeq', 'notmenu')
        D.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); D.op('pushstring', s.string('localize'))
        D.op('pushstring', s.string('SOR_TITLE_MENU')); D.op('callpropvoid', s.harvest_any('callpropvoid', 'call'), 2)
        D.label('notmenu')
        D.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); D.op('pushstring', s.string('localize'))
        D.op('pushstring', s.string('SOR_TITLE_POLL')); D.op('callproperty', s.harvest_any('callpropvoid', 'call'), 2); D.op('coerce_s'); D.op('setlocal', 2)
        D.op('getlocal', 2); D.op('pushstring', s.string('')); D.op('ifeq', 'out')
        saveLen = lambda: (D.op('getlocal0'), D.op('getproperty', s.harvest(m, 'getproperty', 'saveData')), D.op('getproperty', s.harvest(m, 'getproperty', 'length')))
        call0 = lambda name: (D.op('getlocal0'), D.op('callpropvoid', s.harvest(m, 'getproperty', name), 0), D.op('returnvoid'))
        # player 1's own requests (the mod's Multiplayer screen, mp.cpp), in capitals: "F" a first new game (no saves);
        # "C" Continue, "L" Load Game, "N" New Game, each once the title screen has its saves (until then: wait)
        D.op('getlocal', 2); D.op('pushstring', s.string('F')); D.op('ifne', 'notF'); call0('StartNewGameFirstTime')
        D.label('notF')
        D.op('getlocal', 2); D.op('pushstring', s.string('C')); D.op('ifeq', 'up')
        D.op('getlocal', 2); D.op('pushstring', s.string('L')); D.op('ifeq', 'up')
        D.op('getlocal', 2); D.op('pushstring', s.string('N')); D.op('ifne', 'lower')
        D.label('up')
        saveLen(); D.op('pushbyte', 0); D.op('ifngt', 'out')
        D.op('getlocal', 2); D.op('pushstring', s.string('C')); D.op('ifne', 'notC'); call0('ContinueGame')
        D.label('notC')
        D.op('getlocal', 2); D.op('pushstring', s.string('L')); D.op('ifne', 'notL'); call0('ToLoadSaveSlots')
        D.label('notL'); call0('ToNewSaveSlots')
        D.label('lower')
        D.op('getlocal', 2); D.op('pushstring', s.string('c')); D.op('ifne', 'new')
        saveLen(); D.op('pushbyte', 0); D.op('ifngt', 'new')
        D.op('getlocal0'); D.op('callpropvoid', s.harvest(m, 'getproperty', 'ContinueGame'), 0); D.op('returnvoid')
        D.label('new')
        saveLen(); D.op('pushbyte', 0); D.op('ifngt', 'first')
        D.op('getlocal0'); D.op('callpropvoid', s.harvest(m, 'getproperty', 'ToNewSaveSlots'), 0); D.op('returnvoid')
        D.label('first')
        D.op('getlocal0'); D.op('callpropvoid', s.harvest(m, 'getproperty', 'StartNewGameFirstTime'), 0)
        D.label('out'); D.op('returnvoid')
        s.set_body(poll, D.build(), 4)
        # player 1's choice, told to the mod first: ContinueGame / ToLoadSaveSlots "c", ToNewSaveSlots / StartNewGameFirstTime "n"
        for meth, what in (('ContinueGame', 'c'), ('ToLoadSaveSlots', 'c'), ('ToNewSaveSlots', 'n'), ('StartNewGameFirstTime', 'n')):
            mm = s.method_of(ci, meth); ii = instrs(a, s.code(mm))
            ps = next(i for i in ii if i[1] == 0x30)
            E = Asm(); E.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); E.op('pushstring', s.string('localize'))
            E.op('pushstring', s.string('SOR_TITLE_CHOSE|' + what)); E.op('callpropvoid', s.harvest_any('callpropvoid', 'call'), 2)
            s.patch_body(mm, [(ps[0] + ps[3], E.build())], 3)
        # Skip Intro Videos: the legal and auto-save notice after the logo video stays 5 seconds before the main menu
        # (OnImageReady: delayFunc('OnLegalHide', Number(5))). The mod gives the number instead: 0 with Skip Intro Videos
        # on, so start-up goes straight to the main menu, else 5.  ... pushbyte 5; pop; ExternalInterface.call('localize',
        # 'SOR_LEGAL_DELAY') -> Number(...)
        mm = s.method_of(ci, 'OnImageReady'); ii = instrs(a, s.code(mm))
        k = [j for j in range(1, len(ii) - 1) if ii[j][1] == 0x24 and ii[j][2][0] == 5 and ii[j - 1][1] == 0x5d and a.mn(ii[j - 1][2][0]) == 'Number']
        assert len(k) == 1, 'OnImageReady: Number(5) found %d times' % len(k)
        at, c, ops, ln = ii[k[0]]
        F = Asm(); F.op('pop'); F.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); F.op('pushstring', s.string('localize'))
        F.op('pushstring', s.string('SOR_LEGAL_DELAY')); F.op('callproperty', s.harvest_any('callpropvoid', 'call'), 2)
        # ... and the notice is not shown at all then (it faded out over the main menu):
        #   m_Legal.visible = true  ->  m_Legal.visible = (ExternalInterface.call('localize', 'SOR_LEGAL_SHOW') == '1')
        legal = s.harvest(mm, 'getproperty', 'm_Legal')
        v = [j for j in range(1, len(ii) - 1) if ii[j][1] == 0x26 and ii[j - 1][1] == 0x66 and ii[j - 1][2][0] == legal and
             ii[j + 1][1] == 0x61 and a.mn(ii[j + 1][2][0]) == 'visible']
        assert len(v) == 1, 'OnImageReady: m_Legal.visible = true found %d times' % len(v)
        G = Asm(); G.op('pop'); G.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); G.op('pushstring', s.string('localize'))
        G.op('pushstring', s.string('SOR_LEGAL_SHOW')); G.op('callproperty', s.harvest_any('callpropvoid', 'call'), 2)
        G.op('pushstring', s.string('1')); G.op('equals')
        vat, vc, vops, vln = ii[v[0]]
        s.patch_body(mm, [(vat + vln, G.build()), (at + ln, F.build())], 3)
        # itemsToShow 5 -> 7 where the stage sets up playAsList (pushbyte 5; setproperty itemsToShow after getproperty playAsList)
        n = 0
        for mm, b in s.P.bodies.items():
            ii = instrs(a, s.code(mm))
            for k in range(2, len(ii)):
                at, c, ops, ln = ii[k - 1]
                if c == 0x24 and ops[0] == 5 and ii[k][1] == 0x61 and a.mn(ii[k][2][0]) == 'itemsToShow' and \
                   ii[k - 2][1] == 0x66 and a.mn(ii[k - 2][2][0]) == 'playAsList':
                    s.edits.append((b['code_off'] + at + 1, 1, bytes([7]))); n += 1
        assert n == 1, 'playAsList itemsToShow found %d times' % n
        return s

    # ---- the character creator (ui/export/fortmenu/Vanity_2.swf, the wardrobe's movie in its new game steps): split
    # screen, every player makes their character for a new game; the last step (it closes the creator and the game goes
    # on) first asks the mod. "0": not everyone is ready yet: this player stays on the last step (marked ready; A again
    # once everyone is), "1": go on.
    #   if (ExternalInterface.call('localize', 'SOR_CREATOR_DONE') != '1') { m_BootStep--; ProcessLobbyFlowEnd(); return; }
    def build_vanity(s):
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        ci = s.find_class('VanityMenu_2', 'Menu')
        m = s.method_of(ci, 'ProcessLobbyFlowStart')
        ins = instrs(a, s.code(m))
        k = next(k for k in range(1, len(ins)) if ins[k][1] == 0x4f and a.mn(ins[k][2][0]) == 'Close' and ins[k - 1][1] == 0xd0)
        at = ins[k - 1][0]
        boot = s.harvest(m, 'getproperty', 'm_BootStep'); boot_i = s.harvest(m, 'initproperty', 'm_BootStep')
        A = Asm()
        A.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); A.op('pushstring', s.string('localize'))
        A.op('pushstring', s.string('SOR_CREATOR_DONE')); A.op('callproperty', s.harvest_any('callpropvoid', 'call'), 2)
        A.op('pushstring', s.string('1')); A.op('ifeq', 'go')
        A.op('getlocal0'); A.op('getlocal0'); A.op('getproperty', boot); A.op('decrement_i'); A.op('initproperty', boot_i)
        A.op('getlocal0'); A.op('callpropvoid', s.harvest_any('callpropvoid', 'ProcessLobbyFlowEnd'), 0)
        A.op('returnvoid')
        A.label('go')
        s.patch_body(m, [(at, A.build())], 3)
        return s

    # ---- the HUD's markers (ui/export/HUD/POIs.gfx): the name over another player's hero. The game gives POIAlly.Update
    # the name to show (its sixth argument), but on PC it has none and the marker kept its placeholder text. Before the
    # name is compared, it is passed through the mod: name = localize("SOR_ALLY|" + <5th> + "|" + <6th> + "|" + <8th>).
    def build_pois(s):
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        ci = s.find_class('POIAlly', 'POI')
        m = s.method_of(ci, 'Update')
        ins = instrs(a, s.code(m))
        at = next(at for at, c, ops, ln in ins if c == 0x60 and a.mn(ops[0]) == '_text')       # getlex _text
        A = Asm()
        A.op('getlex', s.harvest_any('getlex', 'ExternalInterface')); A.op('pushstring', s.string('localize'))
        A.op('pushstring', s.string('SOR_ALLY|')); A.op('getlocal', 5); A.op('add')
        A.op('pushstring', s.string('|')); A.op('add'); A.op('getlocal', 6); A.op('add')
        A.op('pushstring', s.string('|')); A.op('add'); A.op('getlocal', 8); A.op('add')
        A.op('pushstring', s.string('|')); A.op('add'); A.op('getlocal', 2); A.op('add')       # where the HUD put it
        A.op('pushstring', s.string('|')); A.op('add'); A.op('getlocal', 3); A.op('add')
        A.op('callproperty', s.harvest_any('callproperty', 'call'), 2); A.op('coerce_s'); A.op('setlocal', 6)
        s.patch_body(m, [(at, A.build())], 4)
        return s

    # ---- the pause menu's map (ui/export/pause/Map.gfx): the other players, where they are now, with their names.
    # The map calls CheckAnalogInput every frame while it is open; first it now calls SorAllies():
    #   var d:String = ExternalInterface.call('localize', 'SOR_MAP_ALLIES');      // "=" unchanged, else records
    #   records (\x1e between): name \x1f x \x1f y \x1f z \x1f heading (degrees)
    #   for each of 8 places: the record's arrow (the legend's player arrow) and its name label, on the map at
    #   GetMapPositionFromGamePosition([x, y, z]); places with no record are hidden.
    def find_qn(s, name, ns=None):
        a = s.a
        for i, m in enumerate(a.mns):
            if i and m[0] == 'q' and a.s(m[2]) == name and (ns is None or a.ns(m[1]) == ns): return i
        raise SystemExit('multiname %s not found' % name)
    # ---- the pause menu's MULTIPLAYER page (ui/export/pause/Multiplayer.gfx, the console version's Chaos Squad page: hero
    # art, one choice on a black brush stroke with A). The mod's multiplayer actions become its list: the chosen one sits
    # where the game's own was (the stroke and A stay put), the others above and below it, following the game's text as it
    # slides in and out. The mod keeps the list and the choice (mp.cpp); the page draws them and passes the input on:
    #   Intro: localize('SOR_MPPAGE_OPEN'); addEventListener('enterFrame', SorPage); prompt.addEventListener('click', SorPromptClick)
    #   SorPage: v = localize('SOR_MPPAGE_VIEW')   ("=" unchanged, else "sel\x1erow0\x1erow1...")
    #            (changed: one text field per row, sorRow<i>, the chosen one hidden, tabIndex = i - sel)
    #            every frame: the rows follow prompt.txt; prompt.txt shows the chosen row (tabIndex 0)
    #   DPad: localize(y > 0 ? 'SOR_MPPAGE_DOWN' : 'SOR_MPPAGE_UP'); ButtonA: SorAct(localize('SOR_MPPAGE_DO'))
    #   SorRowClick: SorAct(localize('SOR_MPPAGE_PICK_' + e.currentTarget.name)); SorPromptClick: SorAct(localize('SOR_MPPAGE_DO'))
    #   SorAct(c): 'x' -> options:option_pressed(EXIT_TO_MAIN_MENU 17, 1) (leave the world the game's own way); 'p' -> close the pause menu
    # The page's A is a fixed Xbox picture: the game's own button pictures for the device in use take its place (SorPage),
    # and the page sets the keyboard and mouse hints as well as the controller ones (UpdateHints).
    def build_mppage(s):
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        ci = s.find_class('MultiplayerMenu', 'PauseMenuBase'); s.ci = ci
        m_intro = s.method_of(ci, 'Intro'); m_dpad = s.method_of(ci, 'DPad'); m_a = s.method_of(ci, 'ButtonA'); m_h = s.method_of(ci, 'UpdateHints')
        tb = s.P.bodies[m_dpad]
        def q(op_, nm):
            try: return s.harvest_any(op_, nm)
            except SystemExit: return s.qname(nm)
        G = lambda nm: q('getproperty', nm)
        S = lambda nm: q('setproperty', nm)
        EI = s.harvest_any('getlex', 'ExternalInterface'); CALL = s.harvest_any('callproperty', 'call'); CALLV = s.harvest_any('callpropvoid', 'call')
        RT = next(ops[0] for at, c, ops, ln in instrs(a, s.code(m_h)) if c == 0x66 and a.mn(ops[0]) == '[runtime]')
        TF = s.find_qn('TextField', 'flash.text')
        prompt, txt, btnA = G('prompt'), G('txt'), G('btnA')
        def loc(A, key, void=False):
            A.op('getlex', EI); A.op('pushstring', s.string('localize')); A.op('pushstring', s.string(key)); A.op('callpropvoid' if void else 'callproperty', CALLV if void else CALL, 2)
        def ptxt(A): A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', txt)
        m_page = s.new_method('SorPage', 1, 16, tb)
        m_nop = s.new_method('SorNop', 0, 1, tb)
        m_act = s.new_method('SorAct', 1, 2, tb)
        m_row = s.new_method('SorRowClick', 1, 2, tb)
        m_pr = s.new_method('SorPromptClick', 1, 2, tb)
        m_hov = s.new_method('SorRowHover', 1, 2, tb)
        SorPage, SorAct, SorRowClick, SorPromptClick = s.qname('SorPage'), s.qname('SorAct'), s.qname('SorRowClick'), s.qname('SorPromptClick')
        SorRowHover = s.qname('SorRowHover')
        A = Asm(); A.op('getlocal0'); A.op('pushscope')
        # The button picture by the chosen row: the page's own is a fixed Xbox A (its paint-splatter A), so it is hidden and
        # the game's own button pictures take its place, the one for the device in use: the controller A (which the mod
        # turns into the PlayStation or Nintendo button) or, with the keyboard and mouse, the left click. The keyboard is in
        # use while the pause menu shows its keyboard hints (parentManager.overlay.button_hints_keyboard.visible).
        IN, PD, KY, R_, KB = 11, 12, 13, 14, 15
        PM = s.harvest_any('getlex', 'parentManager')
        def child(nm): A.op('getlocal0'); A.op('getproperty', btnA); A.op('pushstring', s.string(nm)); A.op('callproperty', q('callproperty', 'getChildByName'), 1)
        child('sorPadA'); A.op('setlocal', PD); A.op('getlocal', PD); A.op('iffalse', 'nopic')
        child('sorKeyA'); A.op('setlocal', KY); A.op('getlocal', KY); A.op('iffalse', 'nopic')
        A.op('getlocal0'); A.op('getproperty', btnA); A.op('getproperty', btnA); A.op('setlocal', IN)
        if os.environ.get('MENUPATCH_DBG'):     # developer test: says when it hides the page's A (once, unless something shows it again)
            A.op('getlocal', IN); A.op('getproperty', G('visible')); A.op('iffalse', 'dh'); loc(A, 'SOR_DBG_hide', void=True); A.label('dh')
        A.op('getlocal', IN); A.op('pushfalse'); A.op('setproperty', S('visible'))
        A.op('getlocal', IN); A.op('getlocal0'); A.op('getproperty', btnA); A.op('callproperty', q('callproperty', 'getBounds'), 1); A.op('setlocal', R_)
        A.op('getlocal', R_); A.op('getproperty', G('width')); A.op('pushbyte', 1); A.op('ifngt', 'nosz')
        for H in (PD, KY):      # centred on the page's picture
            A.op('getlocal', H); A.op('getlocal', R_); A.op('getproperty', G('x')); A.op('getlocal', R_); A.op('getproperty', G('width')); A.op('pushbyte', 2); A.op('divide'); A.op('add'); A.op('setproperty', S('x'))
            A.op('getlocal', H); A.op('getlocal', R_); A.op('getproperty', G('y')); A.op('getlocal', R_); A.op('getproperty', G('height')); A.op('pushbyte', 2); A.op('divide'); A.op('add'); A.op('setproperty', S('y'))
        for H, num, den in ((PD, 50, 5200), (KY, 42, 10600)):     # half of it (the A's circle in the splatter), the mouse a bit less; the pictures' sizes
            for nm in ('scaleX', 'scaleY'):
                A.op('getlocal', H); A.op('getlocal', R_); A.op('getproperty', G('width')); A.op('pushshort', num); A.op('multiply'); A.op('pushshort', den); A.op('divide'); A.op('setproperty', S(nm))
        A.label('nosz')
        A.op('getlex', PM); A.op('setlocal', KB); A.op('getlocal', KB); A.op('iffalse', 'nokb')
        for nm in ('overlay', 'button_hints_keyboard'):
            A.op('getlocal', KB); A.op('getproperty', s.qname(nm)); A.op('setlocal', KB); A.op('getlocal', KB); A.op('iffalse', 'nokb')
        A.op('getlocal', KB); A.op('getproperty', G('visible')); A.op('convert_b'); A.op('setlocal', KB); A.op('jump', 'kbd')
        A.label('nokb'); A.op('pushfalse'); A.op('setlocal', KB)
        A.label('kbd')
        A.op('getlocal', PD); A.op('getlocal', KB); A.op('not'); A.op('setproperty', S('visible'))
        A.op('getlocal', KY); A.op('getlocal', KB); A.op('setproperty', S('visible'))
        A.label('nopic')
        loc(A, 'SOR_MPPAGE_VIEW'); A.op('coerce_s'); A.op('setlocal', 2)
        A.op('getlocal', 2); A.op('pushstring', s.string('=')); A.op('ifeq', 'layout')
        A.op('getlocal', 2); A.op('pushstring', s.string('\x1e')); A.op('callproperty', q('callproperty', 'split'), 1); A.op('setlocal', 3)
        A.op('getlocal', 3); A.op('getproperty', G('length')); A.op('pushbyte', 1); A.op('subtract'); A.op('convert_i'); A.op('setlocal', 6)
        A.op('getlocal', 3); A.op('pushbyte', 0); A.op('getproperty', RT); A.op('convert_i'); A.op('setlocal', 7)
        A.op('getlocal', 6); A.op('pushbyte', 0); A.op('ifgt', 'some')                   # no rows: no text, no A
        ptxt(A); A.op('pushstring', s.string('')); A.op('setproperty', S('text'))
        A.op('getlocal0'); A.op('getproperty', btnA); A.op('pushfalse'); A.op('setproperty', S('visible'))
        A.label('some')
        A.op('pushbyte', 0); A.op('setlocal', 4)
        A.label('loop'); A.op('label')
        A.op('getlocal0'); A.op('pushstring', s.string('sorRow')); A.op('getlocal', 4); A.op('add'); A.op('callproperty', q('callproperty', 'getChildByName'), 1); A.op('setlocal', 5)
        A.op('getlocal', 5); A.op('iftrue', 'have')
        A.op('getlocal', 4); A.op('getlocal', 6); A.op('ifge', 'next')
        A.op('findpropstrict', TF); A.op('constructprop', TF, 0); A.op('setlocal', 5)
        A.op('getlocal', 5); A.op('pushstring', s.string('sorRow')); A.op('getlocal', 4); A.op('add'); A.op('setproperty', S('name'))
        for nm in ('defaultTextFormat', 'embedFonts', 'filters', 'antiAliasType'):
            A.op('getlocal', 5); ptxt(A); A.op('getproperty', G(nm)); A.op('setproperty', S(nm))
        A.op('getlocal', 5); A.op('pushstring', s.string('left')); A.op('setproperty', S('autoSize'))
        A.op('getlocal', 5); A.op('pushfalse'); A.op('setproperty', S('selectable'))
        A.op('getlocal', 5); A.op('pushstring', s.string('click')); A.op('getlocal0'); A.op('getproperty', SorRowClick); A.op('callpropvoid', q('callpropvoid', 'addEventListener'), 2)
        for ev in ('rollOver', 'mouseMove'):     # (the game's lists follow the mouse with mouseMove; rollOver alone did not come)
            A.op('getlocal', 5); A.op('pushstring', s.string(ev)); A.op('getlocal0'); A.op('getproperty', SorRowHover); A.op('callpropvoid', q('callpropvoid', 'addEventListener'), 2)
        # at the bottom of the page's layers: the page's masks (its wipe-in) cover everything above them
        A.op('getlocal0'); A.op('getlocal', 5); A.op('pushbyte', 0); A.op('callpropvoid', q('callpropvoid', 'addChildAt'), 2)
        A.label('have')
        A.op('getlocal', 5); A.op('getlocal', 4); A.op('getlocal', 6); A.op('ifnlt', 'blank')
        A.op('getlocal', 3); A.op('getlocal', 4); A.op('pushbyte', 1); A.op('add'); A.op('getproperty', RT); A.op('jump', 'st')
        A.label('blank'); A.op('pushstring', s.string(''))
        A.label('st'); A.op('coerce_s'); A.op('setproperty', S('text'))
        A.op('getlocal', 5); A.op('getlocal', 4); A.op('getlocal', 6); A.op('ifnlt', 'hide'); A.op('getlocal', 4); A.op('getlocal', 7); A.op('ifeq', 'hide')
        A.op('pushtrue'); A.op('jump', 'sv'); A.label('hide'); A.op('pushfalse'); A.label('sv'); A.op('setproperty', S('visible'))
        A.op('getlocal', 5); A.op('getlocal', 4); A.op('getlocal', 7); A.op('subtract'); A.op('convert_i'); A.op('setproperty', S('tabIndex'))
        A.label('next')
        A.op('inclocal_i', 4); A.op('getlocal', 4); A.op('pushbyte', 10); A.op('iflt', 'loop')
        # every frame: the rows stay in their places, one under the other from the page's own line (px, py, row height,
        # clear of the stroke's tail), and the stroke, its button picture and the game's text move to the chosen row, so the
        # mouse can point at a row (it becomes the chosen one) as in the game's own menus. The page's places (twips, from
        # its timeline): stroke 504.05, btnA 457.15, prompt 249.6 533.8; its masks (stroke, button, text: 661.15, 544.1,
        # 661.15) wipe in up to frame 20 and move along after that. The text sits a little further from its button picture.
        # The whole list sits PG_UP higher than the page's own line (2.16): 8 rows fit above the bottom of the screen. The
        # masks go up with it from the first frame (at the page's own place they hid the stroke, A and text during the
        # wipe-in). A mask moved by script is no longer moved by the page's timeline, so the wipe-in is played here from
        # the page's frame, as in its timeline: the stroke and text masks slide in from the left over frames 11 to 15
        # (x -689.05 to 30.95), the button's grows over frames 15 to 20 (scale 0.045 to 1.37, x 215.55 to 206.55, y
        # 559.1 to 544.1) and waits below the page before that (y 969.1).
        PG_UP = 203
        A.label('layout')
        A.op('getlocal0'); A.op('getproperty', prompt); A.op('pushshort', 4992 + 280); A.op('pushbyte', 20); A.op('divide'); A.op('setproperty', S('x'))
        A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', G('x')); ptxt(A); A.op('getproperty', G('x'))
        A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', G('scaleX')); A.op('multiply'); A.op('add'); A.op('setlocal', 8)
        A.op('pushshort', 10676 - 20 * PG_UP); A.op('pushbyte', 20); A.op('divide'); ptxt(A); A.op('getproperty', G('y'))
        A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', G('scaleY')); A.op('multiply'); A.op('add'); A.op('setlocal', 9)
        ptxt(A); A.op('getproperty', G('textHeight')); A.op('pushbyte', 50); A.op('add')
        A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', G('scaleY')); A.op('multiply'); A.op('setlocal', 10)
        # how far down the chosen row is: rows carry their place from the chosen one (tabIndex), sorRow0 is the first row
        A.op('pushbyte', 0); A.op('setlocal', 11)
        A.op('getlocal0'); A.op('pushstring', s.string('sorRow0')); A.op('callproperty', q('callproperty', 'getChildByName'), 1); A.op('setlocal', 12)
        A.op('getlocal', 12); A.op('iffalse', 'nod')
        A.op('getlocal', 12); A.op('getproperty', G('tabIndex')); A.op('negate'); A.op('getlocal', 10); A.op('multiply'); A.op('setlocal', 11)
        A.label('nod')
        FR, GG = 13, 14      # the page's frame; frames into a wipe (0 to 5)
        A.op('getlocal0'); A.op('getproperty', G('currentFrame')); A.op('convert_i'); A.op('setlocal', FR)
        def wipe_steps(first):      # GG = clamp(frame - first, 0, 5)
            A.op('getlocal', FR); A.op('pushbyte', first); A.op('subtract'); A.op('convert_i'); A.op('setlocal', GG)
            k = 'w%d_%d' % (first, len(A.parts))
            A.op('getlocal', GG); A.op('pushbyte', 0); A.op('ifge', k + 'a'); A.op('pushbyte', 0); A.op('setlocal', GG); A.label(k + 'a')
            A.op('getlocal', GG); A.op('pushbyte', 5); A.op('ifle', k + 'b'); A.op('pushbyte', 5); A.op('setlocal', GG); A.label(k + 'b')
        for nm, tw, wiped in (('stroke', 10081, False), ('btnA', 9143, False), ('prompt', 10676, False),
                              ('stroke_mask', 13223, True), ('button_mask', 10882, True), ('text_mask', 13223, True)):
            lab = 'mv_' + nm
            tw -= 20 * PG_UP
            A.op('getlocal0'); A.op('pushstring', s.string(nm)); A.op('callproperty', q('callproperty', 'getChildByName'), 1); A.op('setlocal', 12)
            A.op('getlocal', 12); A.op('iffalse', lab)
            if nm == 'button_mask':
                A.op('getlocal', FR); A.op('pushbyte', 15); A.op('ifge', 'bm_in')
                A.op('getlocal', 12); A.op('pushshort', 19382 // 2); A.op('pushbyte', 10); A.op('divide'); A.op('setproperty', S('y'))      # below the page until frame 15
                A.op('jump', lab)
                A.label('bm_in')
                wipe_steps(15)
                for P_ in ('scaleX', 'scaleY'):      # 0.0452 + 0.265 a frame (1.37 at 5)
                    A.op('getlocal', 12); A.op('pushshort', 452); A.op('pushshort', 2650); A.op('getlocal', GG); A.op('multiply'); A.op('add'); A.op('pushshort', 10000); A.op('divide'); A.op('setproperty', S(P_))
                A.op('getlocal', 12); A.op('pushshort', 4311); A.op('pushbyte', 36); A.op('getlocal', GG); A.op('multiply'); A.op('subtract'); A.op('pushbyte', 20); A.op('divide'); A.op('setproperty', S('x'))
                A.op('getlocal', 12); A.op('pushshort', tw + 300); A.op('pushbyte', 60); A.op('getlocal', GG); A.op('multiply'); A.op('subtract'); A.op('pushbyte', 20); A.op('divide'); A.op('getlocal', 11); A.op('add'); A.op('setproperty', S('y'))
                A.label(lab); continue
            if wiped:       # the stroke and text masks: x from -689.05 to 30.95 over frames 11 to 15 (2880 twips a frame)
                wipe_steps(10)
                A.op('getlocal', 12); A.op('pushshort', 2880); A.op('getlocal', GG); A.op('multiply'); A.op('pushshort', 13781); A.op('subtract'); A.op('pushbyte', 20); A.op('divide'); A.op('setproperty', S('x'))
            A.op('getlocal', 12); A.op('pushshort', tw); A.op('pushbyte', 20); A.op('divide'); A.op('getlocal', 11); A.op('add'); A.op('setproperty', S('y'))
            A.label(lab)
        A.op('pushbyte', 0); A.op('setlocal', 4)
        A.label('l2'); A.op('label')
        A.op('getlocal0'); A.op('pushstring', s.string('sorRow')); A.op('getlocal', 4); A.op('add'); A.op('callproperty', q('callproperty', 'getChildByName'), 1); A.op('setlocal', 5)
        A.op('getlocal', 5); A.op('iffalse', 'n2')
        A.op('getlocal', 5); A.op('getlocal', 8); A.op('setproperty', S('x'))
        A.op('getlocal', 5); A.op('getlocal', 9); A.op('getlocal', 4); A.op('getlocal', 10); A.op('multiply'); A.op('add'); A.op('setproperty', S('y'))
        A.op('getlocal', 5); A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', G('scaleX')); A.op('setproperty', S('scaleX'))
        A.op('getlocal', 5); A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', G('scaleY')); A.op('setproperty', S('scaleY'))
        A.op('getlocal', 5); A.op('getlocal0'); A.op('getproperty', prompt); A.op('getproperty', G('alpha')); A.op('pushbyte', 7); A.op('pushbyte', 10); A.op('divide'); A.op('multiply'); A.op('setproperty', S('alpha'))
        A.op('getlocal', 5); A.op('getproperty', G('tabIndex')); A.op('pushbyte', 0); A.op('ifne', 'n2')       # the chosen row: the game's own text and A show it
        A.op('getlocal', 5); A.op('getproperty', G('text')); A.op('pushstring', s.string('')); A.op('ifeq', 'n2')
        ptxt(A); A.op('getlocal', 5); A.op('getproperty', G('text')); A.op('setproperty', S('text'))
        A.op('getlocal0'); A.op('getproperty', btnA); A.op('pushtrue'); A.op('setproperty', S('visible'))
        A.label('n2')
        A.op('inclocal_i', 4); A.op('getlocal', 4); A.op('pushbyte', 10); A.op('iflt', 'l2')
        # the mouse: a row the pointer moves onto becomes the chosen one, as in the game's own menus (the rows' own mouse
        # events did not come: the page follows the pointer itself). Only while the page is in use; a pointer that stays
        # where it is changes nothing (the D-pad keeps its choice). Where it was is kept on the mouse picture's holder
        # (sorKeyA, a MovieClip) as sorMx, sorMy; the first frame only notes it.
        A.op('getlocal0'); A.op('getproperty', G('canInteract')); A.op('iffalse', 'mdone')
        A.op('getlocal0'); A.op('getproperty', G('visible')); A.op('iffalse', 'mdone')
        A.op('getlocal0'); A.op('getproperty', btnA); A.op('pushstring', s.string('sorKeyA')); A.op('callproperty', q('callproperty', 'getChildByName'), 1); A.op('setlocal', 11)
        A.op('getlocal', 11); A.op('iffalse', 'mdone')
        A.op('getlocal0'); A.op('getproperty', G('mouseX')); A.op('setlocal', 12)
        A.op('getlocal0'); A.op('getproperty', G('mouseY')); A.op('setlocal', 13)
        A.op('getlocal', 11); A.op('getproperty', s.qname('sorMx')); A.op('pushundefined'); A.op('ifstricteq', 'mnote')
        A.op('getlocal', 11); A.op('getproperty', s.qname('sorMx')); A.op('getlocal', 12); A.op('ifne', 'mmoved')
        A.op('getlocal', 11); A.op('getproperty', s.qname('sorMy')); A.op('getlocal', 13); A.op('ifeq', 'mdone')
        A.label('mmoved')
        A.op('pushbyte', 0); A.op('setlocal', 4)
        A.label('m2'); A.op('label')
        A.op('getlocal0'); A.op('pushstring', s.string('sorRow')); A.op('getlocal', 4); A.op('add'); A.op('callproperty', q('callproperty', 'getChildByName'), 1); A.op('setlocal', 5)
        A.op('getlocal', 5); A.op('iffalse', 'mn')
        A.op('getlocal', 5); A.op('getproperty', G('visible')); A.op('iffalse', 'mn')
        A.op('getlocal', 12); A.op('getlocal', 5); A.op('getproperty', G('x')); A.op('iflt', 'mn')
        A.op('getlocal', 12); A.op('getlocal', 5); A.op('getproperty', G('x')); A.op('getlocal', 5); A.op('getproperty', G('width')); A.op('add'); A.op('ifge', 'mn')
        A.op('getlocal', 13); A.op('getlocal', 5); A.op('getproperty', G('y')); A.op('iflt', 'mn')
        A.op('getlocal', 13); A.op('getlocal', 5); A.op('getproperty', G('y')); A.op('getlocal', 5); A.op('getproperty', G('height')); A.op('add'); A.op('ifge', 'mn')
        A.op('getlex', EI); A.op('pushstring', s.string('localize')); A.op('pushstring', s.string('SOR_MPPAGE_HOVER_sorRow')); A.op('getlocal', 4); A.op('add'); A.op('callproperty', CALL, 2)
        A.op('pushstring', s.string('s')); A.op('ifne', 'mnote')
        A.op('getlex', EI); A.op('pushstring', s.string('playSound')); A.op('pushstring', s.string('UIMenuMoveEvent')); A.op('callpropvoid', CALLV, 2)
        A.op('jump', 'mnote')
        A.label('mn')
        A.op('inclocal_i', 4); A.op('getlocal', 4); A.op('pushbyte', 10); A.op('iflt', 'm2')
        A.label('mnote')
        A.op('getlocal', 11); A.op('getlocal', 12); A.op('setproperty', s.qname('sorMx'))
        A.op('getlocal', 11); A.op('getlocal', 13); A.op('setproperty', s.qname('sorMy'))
        A.label('mdone')
        A.op('returnvoid')
        s.set_body(m_page, A.build(), 10)
        # SorAct(code)
        B = Asm(); B.op('getlocal0'); B.op('pushscope')
        B.op('getlex', EI); B.op('pushstring', s.string('playSound')); B.op('pushstring', s.string('UIMenuSelectEvent')); B.op('callpropvoid', CALLV, 2)
        B.op('getlocal', 1); B.op('pushstring', s.string('x')); B.op('ifne', 'np')
        B.op('getlex', EI); B.op('pushstring', s.string('options:option_pressed')); B.op('pushbyte', 17); B.op('pushbyte', 1); B.op('callpropvoid', CALLV, 3); B.op('returnvoid')
        B.label('np'); B.op('getlocal', 1); B.op('pushstring', s.string('p')); B.op('ifne', 'out')
        B.op('getlex', EI); B.op('pushstring', s.string('pauseShell:closePauseMenu')); B.op('callpropvoid', CALLV, 1)
        B.label('out'); B.op('returnvoid')
        s.set_body(m_act, B.build(), 5)
        # SorRowClick(e), SorPromptClick(e)
        C = Asm(); C.op('getlocal0'); C.op('pushscope'); C.op('getlocal0')
        C.op('getlex', EI); C.op('pushstring', s.string('localize')); C.op('pushstring', s.string('SOR_MPPAGE_PICK_'))
        C.op('getlocal', 1); C.op('getproperty', G('currentTarget')); C.op('getproperty', G('name')); C.op('add'); C.op('callproperty', CALL, 2)
        C.op('callpropvoid', SorAct, 1); C.op('returnvoid')
        s.set_body(m_row, C.build(), 6)
        D = Asm(); D.op('getlocal0'); D.op('pushscope'); D.op('getlocal0'); loc(D, 'SOR_MPPAGE_DO'); D.op('callpropvoid', SorAct, 1); D.op('returnvoid')
        s.set_body(m_pr, D.build(), 5)
        # SorRowHover(e): the mouse on a row makes it the chosen one (the mod answers "s" when the choice moved)
        V = Asm(); V.op('getlocal0'); V.op('pushscope')
        V.op('getlocal0'); V.op('getproperty', G('canInteract')); V.op('iffalse', 'r')
        V.op('getlex', EI); V.op('pushstring', s.string('localize')); V.op('pushstring', s.string('SOR_MPPAGE_HOVER_'))
        V.op('getlocal', 1); V.op('getproperty', G('currentTarget')); V.op('getproperty', G('name')); V.op('add'); V.op('callproperty', CALL, 2)
        V.op('pushstring', s.string('s')); V.op('ifne', 'r')
        V.op('getlex', EI); V.op('pushstring', s.string('playSound')); V.op('pushstring', s.string('UIMenuMoveEvent')); V.op('callpropvoid', CALLV, 2)
        V.label('r'); V.op('returnvoid')
        s.set_body(m_hov, V.build(), 6)
        # Intro: tell the mod, then the page draws the list each frame
        ii = instrs(a, s.code(m_intro)); sup = next(x for x in ii if x[1] == 0x4e)   # callsupervoid Intro
        E = Asm(); loc(E, 'SOR_MPPAGE_OPEN', void=True)
        E.op('getlocal0'); E.op('pushstring', s.string('enterFrame')); E.op('getlocal0'); E.op('getproperty', SorPage); E.op('callpropvoid', q('callpropvoid', 'addEventListener'), 2)
        E.op('getlocal0'); E.op('getproperty', prompt); E.op('pushstring', s.string('click')); E.op('getlocal0'); E.op('getproperty', SorPromptClick); E.op('callpropvoid', q('callpropvoid', 'addEventListener'), 2)
        # at the end of Intro: two holders on btnA for the game's button pictures, which the page's asset loader brings
        #   if (!btnA.getChildByName('sorPadA')) { var p = new MovieClip(); p.name = 'sorPadA'; btnA.addChild(p);
        #     var k = new MovieClip(); k.name = 'sorKeyA'; k.visible = false; btnA.addChild(k); btnA.btnA.visible = false;
        #     var v = new Vector.<ImageAttachment>(2);
        #     v[0] = new ImageAttachment('\\ui\\textures\\buttons\\xb1\\key_15.texture', p, {x: 'center', y: 'center'});
        #     v[1] = new ImageAttachment('\\ui\\textures\\buttons\\pc\\mouse_leftclick.texture', k, {x: 'center', y: 'center'});
        #     _assetLoader.PrepareAndAttach(v, this, SorNop, true); }
        nl = s.P.bodies[m_intro]['locals']; LP, LK, LV = nl, nl + 1, nl + 2
        MC = s.find_qn('MovieClip', 'flash.display')
        uh = next(x for x in ii if x[1] == 0x4f and a.mn(x[2][0]) == 'UpdateHints')      # callpropvoid UpdateHints
        uh0 = ii[ii.index(uh) - 1]                                                         # its getlocal0
        J = Asm()
        dbg = lambda A_, w: loc(A_, 'SOR_DBG_' + w, void=True) if os.environ.get('MENUPATCH_DBG') else None
        dbg(J, 'pics1')
        J.op('getlocal0'); J.op('getproperty', btnA); J.op('pushstring', s.string('sorPadA')); J.op('callproperty', q('callproperty', 'getChildByName'), 1); J.op('iftrue', 'done')
        for L_, nm, vis in ((LP, 'sorPadA', True), (LK, 'sorKeyA', False)):
            J.op('findpropstrict', MC); J.op('constructprop', MC, 0); J.op('setlocal', L_)
            J.op('getlocal', L_); J.op('pushstring', s.string(nm)); J.op('setproperty', S('name'))
            if not vis: J.op('getlocal', L_); J.op('pushfalse'); J.op('setproperty', S('visible'))
            J.op('getlocal0'); J.op('getproperty', btnA); J.op('getlocal', L_); J.op('callpropvoid', q('callpropvoid', 'addChild'), 1)
        J.op('getlocal0'); J.op('getproperty', btnA); J.op('getproperty', btnA); J.op('pushfalse'); J.op('setproperty', S('visible'))
        J.op('findpropstrict', s.harvest(m_intro, 'findpropstrict', 'Vector')); J.op('getproperty', s.harvest(m_intro, 'getproperty', 'Vector'))
        J.op('getlex', s.harvest(m_intro, 'getlex', 'ImageAttachment')); J.op('applytype', 1); J.op('pushbyte', 2); J.op('construct', 1); J.op('setlocal', LV)
        IAf, IAc = s.harvest(m_intro, 'findpropstrict', 'ImageAttachment'), s.harvest(m_intro, 'constructprop', 'ImageAttachment')
        for k_, (path, L_) in enumerate(((r'\ui\textures\buttons\xb1\key_15.texture', LP), (r'\ui\textures\buttons\pc\mouse_leftclick.texture', LK))):
            J.op('getlocal', LV); J.op('pushbyte', k_)
            J.op('findpropstrict', IAf); J.op('pushstring', s.string(path)); J.op('getlocal', L_)
            J.op('pushstring', s.string('x')); J.op('pushstring', s.string('center')); J.op('pushstring', s.string('y')); J.op('pushstring', s.string('center')); J.op('newobject', 2)
            J.op('constructprop', IAc, 3); J.op('setproperty', RT)
        J.op('getlocal0'); J.op('getproperty', s.harvest(m_intro, 'getproperty', '_assetLoader')); J.op('getlocal', LV); J.op('getlocal0'); J.op('getlocal0'); J.op('getproperty', s.qname('SorNop')); J.op('pushtrue')
        J.op('callpropvoid', s.harvest(m_intro, 'callpropvoid', 'PrepareAndAttach'), 4)
        dbg(J, 'pics2')
        J.label('done')
        s.patch_body(m_intro, [(sup[0] + sup[3], E.build()), (uh0[0], J.build())], extra_stack=10, extra_locals=3)
        N = Asm(); N.op('getlocal0'); N.op('pushscope'); dbg(N, 'attached'); N.op('returnvoid')
        s.set_body(m_nop, N.build(), 4)
        # UpdateHints: the page sets only the controller hints (Close); the keyboard and mouse hints are set too, or the
        # last page's stay (the map's Center on Player and Open Legend):
        #   parentManager.SetButtonHintsKeyboard([[null, localizedStrings[LOC_CLOSE], ButtonBack]])
        hi_ = instrs(a, s.code(m_h)); hret = [x for x in hi_ if x[1] == 0x47][-1]
        bb = next(nm for t_, nm, m_ in s.P.inst[ci]['traits'][3] if a.mn(nm) == 'ButtonBack')
        K = Asm(); dbg(K, 'hints1'); K.op('getlex', s.harvest(m_h, 'getlex', 'parentManager'))
        K.op('pushnull'); K.op('getlocal0'); K.op('getproperty', G('localizedStrings')); K.op('getlocal0'); K.op('getproperty', G('LOC_CLOSE')); K.op('getproperty', RT)
        K.op('getlocal0'); K.op('getproperty', bb); K.op('newarray', 3); K.op('newarray', 1)
        K.op('callpropvoid', s.qname('SetButtonHintsKeyboard'), 1)
        dbg(K, 'hints2')
        s.patch_body(m_h, [(hret[0], K.build())], extra_stack=6)
        # DPad(x, y, n): up / down move the choice
        di = instrs(a, s.code(m_dpad)); ps = next(x for x in di if x[1] == 0x30)
        F = Asm()
        F.op('getlocal0'); F.op('getproperty', G('canInteract')); F.op('iffalse', 'r'); F.op('getlocal', 2); F.op('pushbyte', 0); F.op('ifeq', 'r')
        F.op('getlex', EI); F.op('pushstring', s.string('localize'))
        F.op('getlocal', 2); F.op('pushbyte', 0); F.op('ifle', 'up'); F.op('pushstring', s.string('SOR_MPPAGE_DOWN')); F.op('jump', 'go')
        F.label('up'); F.op('pushstring', s.string('SOR_MPPAGE_UP')); F.label('go'); F.op('callpropvoid', CALLV, 2)
        F.op('getlex', EI); F.op('pushstring', s.string('playSound')); F.op('pushstring', s.string('UIMenuMoveEvent')); F.op('callpropvoid', CALLV, 2)
        F.label('r'); F.op('returnvoid')
        s.patch_body(m_dpad, [(ps[0] + ps[3], F.build())], extra_stack=4)
        # ButtonA: the chosen row
        ai = instrs(a, s.code(m_a)); ps = next(x for x in ai if x[1] == 0x30)
        H = Asm(); H.op('getlocal0'); H.op('getproperty', G('canInteract')); H.op('iffalse', 'r')
        H.op('getlocal0'); loc(H, 'SOR_MPPAGE_DO'); H.op('callpropvoid', SorAct, 1); H.label('r'); H.op('returnvoid')
        s.patch_body(m_a, [(ps[0] + ps[3], H.build())], extra_stack=4)
        return s

    # ---- the pause menu's tab bar (ui/export/PauseShell.gfx): a MULTIPLAYER tab after OPTIONS, with the game's own
    # multiplayer icon (a frame of the tab icon the PC version never shows) and the game's own multiplayer page
    # (pauseMultiplayer: pause/Multiplayer.gfx, which the mod fills with its multiplayer actions):
    #   _headerInfo[6] = { label: Localize('SOR_PAUSE_MULTIPLAYER'), icon: 'multiplayer', reference: 'pauseMultiplayer',
    #                      gameType: 0, hasNewItems: false }
    def build_pauseshell(s):
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        ci = s.find_class('PauseMenuManager', 'MenuManager'); s.ci = ci
        ctor = s.P.inst[ci]['iinit']; ins = instrs(a, s.code(ctor))
        sid = [i for i, st in enumerate(a.strs) if st == 'TITLE_OPTIONS']
        k = next(j for j in range(len(ins)) if ins[j][1] == 0x2c and ins[j][2][0] in sid)
        setp = next(j for j in range(k, len(ins)) if ins[j][1] == 0x61)            # the options entry's setproperty [runtime]
        hi = next(x[2][0] for x in ins if x[1] == 0x66 and a.mn(x[2][0]) == '_headerInfo')
        locf = next(x for x in ins[k - 3:k] if x[1] == 0x5d)[2][0]                 # findpropstrict Localize
        locc = next(x for x in ins[k:setp] if x[1] == 0x46)[2][0]                  # callproperty Localize
        A = Asm(); A.op('getlocal0'); A.op('getproperty', hi); A.op('pushbyte', 6)
        A.op('pushstring', s.string('label')); A.op('findpropstrict', locf); A.op('pushstring', s.string('SOR_PAUSE_MULTIPLAYER')); A.op('callproperty', locc, 1)
        A.op('pushstring', s.string('icon')); A.op('pushstring', s.string('multiplayer'))
        A.op('pushstring', s.string('reference')); A.op('pushstring', s.string('pauseMultiplayer'))
        A.op('pushstring', s.string('gameType')); A.op('pushbyte', 0)
        A.op('pushstring', s.string('hasNewItems')); A.op('pushfalse')
        A.op('newobject', 5); A.op('setproperty', ins[setp][2][0])
        # The tab bar has six tab slots placed by hand (item0..item5, about 103 apart, climbing 3.65 each) on a white
        # banner sized for six, which the list collects by name on its first frame. A seventh slot of the game's own kind
        # goes after them, the banner's white strip grows to fit it (not its picture of dark splotches, one under each
        # icon: SorTabs gives the new slot its own) and the RB hint moves along:
        #   var tl = overlay.tab_list_wrapper.tab_list; var it = new TabListItem(); it.name = 'item6';
        #   it.x = 712; it.y = 38; tl.addChildAt(it, 1); tl.bg.getChildByName('shapes').scaleX = 116 / 100; overlay.hint_rb.x += 103;
        P = lambda nm: s.harvest_any('getproperty', nm)
        def setp_(nm):
            try: return s.harvest_any('setproperty', nm)
            except SystemExit: return s.qname(nm)
        def callpv(nm):
            try: return s.harvest_any('callpropvoid', nm)
            except SystemExit: return s.qname(nm)
        tli = s.P.inst[s.find_class('TabListItem', 'TabSelectorListItem')]['name']
        ret = [x for x in ins if x[1] == 0x47][-1]                                  # the constructor's returnvoid
        nl = s.P.bodies[ctor]['locals']; t0, t1 = nl, nl + 1
        B = Asm()
        B.op('getlocal0'); B.op('getproperty', P('overlay')); B.op('getproperty', P('tab_list_wrapper')); B.op('getproperty', P('tab_list'))
        B.op('setlocal', t0)
        B.op('findpropstrict', tli); B.op('constructprop', tli, 0); B.op('setlocal', t1)
        B.op('getlocal', t1); B.op('pushstring', s.string('item6')); B.op('setproperty', setp_('name'))
        B.op('getlocal', t1); B.op('pushshort', 712); B.op('setproperty', setp_('x'))
        B.op('getlocal', t1); B.op('pushbyte', 38); B.op('setproperty', setp_('y'))
        B.op('getlocal', t0); B.op('getlocal', t1); B.op('pushbyte', 1); B.op('callpropvoid', callpv('addChildAt'), 2)
        try: gcbn = s.harvest_any('callproperty', 'getChildByName')
        except SystemExit: gcbn = s.qname('getChildByName')
        B.op('getlocal', t0); B.op('getproperty', P('bg')); B.op('pushstring', s.string('shapes')); B.op('callproperty', gcbn, 1)
        B.op('pushbyte', 116); B.op('pushbyte', 100); B.op('divide'); B.op('setproperty', setp_('scaleX'))
        B.op('getlocal0'); B.op('getproperty', P('overlay')); B.op('getproperty', P('hint_rb')); B.op('dup')
        B.op('getproperty', P('x')); B.op('pushbyte', 103); B.op('add'); B.op('setproperty', setp_('x'))
        # the MULTIPLAYER tab's icon is two people joined by a chain link with the game's own multiplayer face (the Chaos
        # Squad face) as their heads: SorTabs, each frame until it is built (on the new slot)
        mi = s.new_method('SorTabs', 1, 22, s.P.bodies[s.method_of(ci, 'HighlightTab')])
        B.op('getlocal', t1); B.op('pushstring', s.string('enterFrame')); B.op('getlocal0'); B.op('getproperty', s.qname('SorTabs'))
        B.op('callpropvoid', callpv('addEventListener'), 2)
        s.patch_body(ctor, [(ins[setp][0] + ins[setp][3], A.build()), (ret[0], B.build())], extra_stack=14, extra_locals=2)
        s.build_tabs_method(mi, P, setp_, callpv)
        return s

    def build_tabs_method(s, mi, P0, setp_, callpv):
        a = s.a; Q = s.qname
        def P(nm):
            try: return P0(nm)
            except SystemExit: return Q(nm)
        def cp(nm):
            try: return s.harvest_any('callproperty', nm)
            except SystemExit: return Q(nm)
        icon_cls = s.P.inst[s.find_class('tab_item_icon_83', 'MovieClip')]['name']
        MC = s.find_qn('MovieClip', 'flash.display')
        TL, ITEM, ICON, FACE, B_, CX, CY, S_, MP, G, HEAD, LINK, PX = 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14
        A = Asm(); A.op('getlocal0'); A.op('pushscope')
        A.op('getlocal0'); A.op('getproperty', P('overlay')); A.op('getproperty', P('tab_list_wrapper')); A.op('getproperty', P('tab_list')); A.op('setlocal', TL)
        # the new slot's part of the banner's picture (header_nav_splotches: its dark splotches and specks, laid out for the
        # six icons): the picture once more, moved one slot along and masked from item5's slot to the banner's new end, so
        # item5's part (and the picture's own end) carries on under item6; the game's own is masked to end there:
        #   var bg = tl.bg; if (!bg.getChildByName('sorSplotch')) { var img = bg.getChildByName('image');
        #     if (img && _texturesLoaded) { var c = new MovieClip(); c.name = 'sorSplotch'; c.x = img.x + 103.1;
        #       c.y = img.y - 3.65; var ld = new Loader(); ld.load(new URLRequest('img://header_nav_splotches')); c.addChild(ld);
        #       var m0 = new MovieClip(); m0.graphics.beginFill(0); m0.graphics.drawRect(-300, -150, 920, 300); m0.graphics.endFill();
        #       bg.addChild(m0); img.mask = m0;
        #       var m = new MovieClip(); m.graphics.beginFill(0); m.graphics.drawRect(620, -150, 300, 300); m.graphics.endFill();
        #       bg.addChild(m); bg.addChildAt(c, bg.getChildIndex(img) + 1); c.mask = m; } }
        BG, IMG, CL, LD, MK = 15, 16, 17, 18, 19
        LDR, URQ = s.find_qn('Loader', 'flash.display'), s.find_qn('URLRequest', 'flash.net')
        A.op('getlocal', TL); A.op('getproperty', P('bg')); A.op('setlocal', BG)
        A.op('getlocal', BG); A.op('pushstring', s.string('sorSplotch')); A.op('callproperty', cp('getChildByName'), 1); A.op('iftrue', 'sp')
        A.op('getlocal', BG); A.op('pushstring', s.string('image')); A.op('callproperty', cp('getChildByName'), 1); A.op('setlocal', IMG)
        A.op('getlocal', IMG); A.op('iffalse', 'sp')
        A.op('getlocal0'); A.op('getproperty', s.harvest(s.method_of(s.ci, 'OnImagesPrepared'), 'initproperty', '_texturesLoaded')); A.op('iffalse', 'sp')     # its pictures are ready
        A.op('findpropstrict', MC); A.op('constructprop', MC, 0); A.op('setlocal', CL)
        A.op('getlocal', CL); A.op('pushstring', s.string('sorSplotch')); A.op('setproperty', setp_('name'))
        A.op('getlocal', CL); A.op('getlocal', IMG); A.op('getproperty', P('x')); A.op('pushshort', 1031); A.op('pushbyte', 10); A.op('divide'); A.op('add'); A.op('setproperty', setp_('x'))
        A.op('getlocal', CL); A.op('getlocal', IMG); A.op('getproperty', P('y')); A.op('pushshort', 365); A.op('pushbyte', 100); A.op('divide'); A.op('subtract'); A.op('setproperty', setp_('y'))
        A.op('findpropstrict', LDR); A.op('constructprop', LDR, 0); A.op('setlocal', LD)
        A.op('getlocal', LD); A.op('findpropstrict', URQ); A.op('pushstring', s.string('img://header_nav_splotches')); A.op('constructprop', URQ, 1); A.op('callpropvoid', callpv('load'), 1)
        A.op('getlocal', CL); A.op('getlocal', LD); A.op('callpropvoid', callpv('addChild'), 1)
        def rect(x10, w10):     # MK.graphics: a filled rectangle from x10/10 wide w10/10, -150..150
            A.op('getlocal', MK); A.op('getproperty', P('graphics')); A.op('pushbyte', 0); A.op('callpropvoid', callpv('beginFill'), 1)
            A.op('getlocal', MK); A.op('getproperty', P('graphics')); A.op('pushshort', abs(x10)); A.op('pushbyte', 10); A.op('divide')
            if x10 < 0: A.op('negate')
            A.op('pushshort', 150); A.op('negate'); A.op('pushshort', w10); A.op('pushbyte', 10); A.op('divide'); A.op('pushshort', 300); A.op('callpropvoid', callpv('drawRect'), 4)
            A.op('getlocal', MK); A.op('getproperty', P('graphics')); A.op('callpropvoid', callpv('endFill'), 0)
            A.op('getlocal', BG); A.op('getlocal', MK); A.op('callpropvoid', callpv('addChild'), 1)
        # the game's own picture ends where the copy starts (its right end, the old banner's end, would show mid-banner);
        # the join is at 620, under item5's icon (the gears), where it does not show
        A.op('findpropstrict', MC); A.op('constructprop', MC, 0); A.op('setlocal', MK); rect(-3000, 9200)
        A.op('getlocal', IMG); A.op('getlocal', MK); A.op('setproperty', setp_('mask'))
        # the copy from there to the banner's new end (its own end lands on it)
        A.op('findpropstrict', MC); A.op('constructprop', MC, 0); A.op('setlocal', MK); rect(6200, 3000)
        A.op('getlocal', BG); A.op('getlocal', CL); A.op('getlocal', BG); A.op('getlocal', IMG); A.op('callproperty', cp('getChildIndex'), 1); A.op('pushbyte', 1); A.op('add'); A.op('callpropvoid', callpv('addChildAt'), 2)
        A.op('getlocal', CL); A.op('getlocal', MK); A.op('setproperty', setp_('mask'))
        A.label('sp')
        # the MULTIPLAYER icon, once its frame is up
        A.op('getlocal', TL); A.op('pushstring', s.string('item6')); A.op('callproperty', cp('getChildByName'), 1); A.op('setlocal', ITEM)
        A.op('getlocal', ITEM); A.op('iftrue', 'h1'); A.op('returnvoid'); A.label('h1')
        A.op('getlocal', ITEM); A.op('getproperty', P('icon')); A.op('setlocal', ICON)
        A.op('getlocal', ICON); A.op('pushstring', s.string('sorMp')); A.op('callproperty', cp('getChildByName'), 1); A.op('iffalse', 'h2'); A.op('returnvoid'); A.label('h2')
        A.op('getlocal', ICON); A.op('getproperty', P('currentLabel')); A.op('pushstring', s.string('multiplayer')); A.op('ifeq', 'h3'); A.op('returnvoid'); A.label('h3')
        A.op('getlocal', ICON); A.op('pushbyte', 0); A.op('callproperty', cp('getChildAt'), 1); A.op('setlocal', FACE)
        A.op('getlocal', FACE); A.op('getlocal', ICON); A.op('callproperty', cp('getBounds'), 1); A.op('setlocal', B_)
        A.op('getlocal', B_); A.op('getproperty', P('x')); A.op('getlocal', B_); A.op('getproperty', P('width')); A.op('pushbyte', 2); A.op('divide'); A.op('add'); A.op('setlocal', CX)
        A.op('getlocal', B_); A.op('getproperty', P('y')); A.op('getlocal', B_); A.op('getproperty', P('height')); A.op('pushbyte', 2); A.op('divide'); A.op('add'); A.op('setlocal', CY)
        A.op('getlocal', B_); A.op('getproperty', P('width')); A.op('setlocal', S_)
        A.op('getlocal', FACE); A.op('pushfalse'); A.op('setproperty', setp_('visible'))
        A.op('findpropstrict', MC); A.op('constructprop', MC, 0); A.op('setlocal', MP)
        A.op('getlocal', MP); A.op('pushstring', s.string('sorMp')); A.op('setproperty', setp_('name'))
        A.op('getlocal', ICON); A.op('getlocal', MP); A.op('callpropvoid', callpv('addChild'), 1)
        # as bright as the game's own tab icons, in their style: those are white (0xFF) shaded with 0xCC, this one was drawn a
        # step darker (the face's and the busts' fill 0xCC, their shading 0xA8). One colour transform over all of it moves
        # it up that step: 0xCC -> 0xFF, 0xA8 -> 0xCC, black stays black (c * 17/12 - 34):
        #   sorMp.transform.colorTransform = new ColorTransform(17/12, 17/12, 17/12, 1, -34, -34, -34, 0)
        CT = s.pkg_qname('flash.geom', 'ColorTransform')
        A.op('getlocal', MP); A.op('getproperty', P('transform')); A.op('findpropstrict', CT)
        for _ in range(3): A.op('pushbyte', 17); A.op('pushbyte', 12); A.op('divide')
        A.op('pushbyte', 1)
        for _ in range(3): A.op('pushbyte', -34)
        A.op('pushbyte', 0)
        A.op('constructprop', CT, 8); A.op('setproperty', setp_('colorTransform'))
        SH, BODY = 20, 21
        def v(base, *terms):        # base + sum(S * permille / 1000), each term (+/-permille)
            A.op('getlocal', base)
            for pm in terms:
                A.op('getlocal', S_); A.op('pushshort', abs(pm)); A.op('multiply'); A.op('pushshort', 1000); A.op('divide'); A.op('add' if pm >= 0 else 'subtract')
        def sv(pm):                  # S * permille / 1000 (negative: 0 - that)
            if pm < 0: A.op('pushbyte', 0)
            A.op('getlocal', S_); A.op('pushshort', abs(pm)); A.op('multiply'); A.op('pushshort', 1000); A.op('divide')
            if pm < 0: A.op('subtract')
        def gcall(nm, n): A.op('callpropvoid', callpv(nm), n)
        def grey(g):                 # 0xGGGGGG
            A.op('pushshort', g); A.op('pushshort', 256); A.op('multiply'); A.op('pushshort', g); A.op('add')
            A.op('pushshort', 256); A.op('multiply'); A.op('pushshort', g); A.op('add')
        def bust(w2, top, bot, r):   # a rounded bust around PX, CY (permille of S)
            A.op('getlocal', G); v(PX, -w2); v(CY, bot); gcall('moveTo', 2)
            A.op('getlocal', G); v(PX, -w2); v(CY, top + r); gcall('lineTo', 2)
            A.op('getlocal', G); v(PX, -w2); v(CY, top); v(PX, -w2 + r); v(CY, top); gcall('curveTo', 4)
            A.op('getlocal', G); v(PX, w2 - r); v(CY, top); gcall('lineTo', 2)
            A.op('getlocal', G); v(PX, w2); v(CY, top); v(PX, w2); v(CY, top + r); gcall('curveTo', 4)
            A.op('getlocal', G); v(PX, w2); v(CY, bot); gcall('lineTo', 2)
            A.op('getlocal', G); v(PX, -w2); v(CY, bot); gcall('lineTo', 2)
        def black_fill():
            A.op('getlocal', G); A.op('pushbyte', 0); gcall('beginFill', 1)
        def new_clip(local, parent):  # local = new MovieClip(); parent.addChild(local)
            A.op('findpropstrict', MC); A.op('constructprop', MC, 0); A.op('setlocal', local)
            A.op('getlocal', parent); A.op('getlocal', local); A.op('callpropvoid', callpv('addChild'), 1)
        def link(th, col, grow):     # one chain link's outline: a stadium 300 x 144 (permille of S), grown by grow
            A.op('getlocal', G); sv(th); A.op('pushbyte', col); A.op('pushbyte', 1); gcall('lineStyle', 3)
            A.op('getlocal', G); sv(-150 - grow); sv(-72 - grow); sv(300 + 2 * grow); sv(144 + 2 * grow); sv(144 + 2 * grow); sv(144 + 2 * grow); gcall('drawRoundRect', 6)
        # outlines as thick as the other tab icons' (about 40 permille of the face's width, a fifth of a head's radius; they
        # were about half that), grown outward so the white inside stays as it was: a black bust OUT larger behind each
        # bust, a black disc behind each head (its own outline is thin), the links' outer black wider. And a slight drop
        # shadow down and to the right like theirs: the whole outlined picture in black, SDX, SDY along, under it all.
        OUT, HEAD_R, HEAD_OUT, SDX, SDY = 21, 235, 25, 24, 38
        LINKS = ((-75, 260), (75, 175))
        BOUT = (270 + 10 + OUT, 10 - 10 - OUT, 420 + 10 + OUT, 210 + 10 + OUT)   # the outlined bust (its stroke is 19 wide)
        # the shadow: its own clip under everything
        new_clip(SH, MP)
        A.op('getlocal', SH); A.op('getproperty', P('graphics')); A.op('setlocal', G)
        for side in (-1, 1):
            v(CX, side * 255 + SDX); A.op('setlocal', PX)
            black_fill(); w2, top, bot, r = BOUT; bust(w2, top + SDY, bot + SDY, r); A.op('getlocal', G); gcall('endFill', 0)
            black_fill(); A.op('getlocal', G); v(PX); v(CY, -215 + SDY); sv(HEAD_R + HEAD_OUT); gcall('drawCircle', 3); A.op('getlocal', G); gcall('endFill', 0)
        for dx, dy in LINKS:
            new_clip(LINK, SH)
            A.op('getlocal', LINK); A.op('getproperty', P('graphics')); A.op('setlocal', G)
            link(96, 0, 9)
            A.op('getlocal', LINK); v(CX, dx + SDX); A.op('setproperty', setp_('x'))
            A.op('getlocal', LINK); v(CY, dy + SDY); A.op('setproperty', setp_('y'))
            A.op('getlocal', LINK); A.op('pushbyte', -35); A.op('setproperty', setp_('rotation'))
        # the shoulders and the heads' outlines: their own clip over the shadow, under the heads and the links
        new_clip(BODY, MP)
        A.op('getlocal', BODY); A.op('getproperty', P('graphics')); A.op('setlocal', G)
        for side in (-1, 1):
            # the person's shoulders: a rounded bust with a black outline, shaded like the face: a white rim inside the
            # outline (thicker at the sides and bottom), a darker grey band, a light grey middle (white, light grey and
            # white once the colour transform above brightens it, so the band is wide enough to read as the other icons'
            # shading). The outline: the 19-wide stroke on a black bust OUT larger.
            v(CX, side * 255); A.op('setlocal', PX)
            black_fill(); bust(*BOUT); A.op('getlocal', G); gcall('endFill', 0)
            A.op('getlocal', G); sv(19); A.op('pushbyte', 0); A.op('pushbyte', 1); gcall('lineStyle', 3)
            A.op('getlocal', G); A.op('pushbyte', -1); gcall('beginFill', 1)
            bust(270, 10, 420, 210)
            A.op('getlocal', G); gcall('endFill', 0)
            A.op('getlocal', G); A.op('pushbyte', 0); A.op('pushbyte', 0); A.op('pushbyte', 0); gcall('lineStyle', 3)
            for (w2, top, bot, r), g in (((244, 28, 392, 188), 0xA8), ((222, 34, 348, 160), 0xCC)):
                A.op('getlocal', G); grey(g); gcall('beginFill', 1)
                bust(w2, top, bot, r)
                A.op('getlocal', G); gcall('endFill', 0)
        for side in (-1, 1):
            # the head's thicker outline: a black disc behind it, HEAD_OUT wider than the face (over the shoulders' top)
            v(CX, side * 255); A.op('setlocal', PX)
            black_fill(); A.op('getlocal', G); v(PX); v(CY, -215); sv(HEAD_R + HEAD_OUT); gcall('drawCircle', 3); A.op('getlocal', G); gcall('endFill', 0)
        for side in (-1, 1):
            # the head: the game's own multiplayer icon (its face), smaller
            v(CX, side * 255); A.op('setlocal', PX)
            A.op('findpropstrict', icon_cls); A.op('constructprop', icon_cls, 0); A.op('setlocal', HEAD)
            A.op('getlocal', HEAD); A.op('pushstring', s.string('multiplayer')); A.op('callpropvoid', callpv('gotoAndStop'), 1)
            for nm in ('scaleX', 'scaleY'):
                A.op('getlocal', HEAD); A.op('pushshort', 470); A.op('pushshort', 1000); A.op('divide'); A.op('setproperty', setp_(nm))
            A.op('getlocal', HEAD); A.op('getlocal', PX); A.op('getlocal', CX); A.op('pushshort', 470); A.op('multiply'); A.op('pushshort', 1000); A.op('divide'); A.op('subtract'); A.op('setproperty', setp_('x'))
            A.op('getlocal', HEAD); v(CY, -215); A.op('getlocal', CY); A.op('pushshort', 470); A.op('multiply'); A.op('pushshort', 1000); A.op('divide'); A.op('subtract'); A.op('setproperty', setp_('y'))
            A.op('getlocal', MP); A.op('getlocal', HEAD); A.op('callpropvoid', callpv('addChild'), 1)
        for dx, dy in LINKS:
            # the chain: two links, black with a white inside, tilted, between the two. The outer black is the wider
            # stroke on a stadium grown by 9 (its inner edge, the hole, stays where it was), the white on the first.
            new_clip(LINK, MP)
            A.op('getlocal', LINK); A.op('getproperty', P('graphics')); A.op('setlocal', G)
            link(96, 0, 9)
            link(34, -1, 0)
            A.op('getlocal', LINK); v(CX, dx); A.op('setproperty', setp_('x'))
            A.op('getlocal', LINK); v(CY, dy); A.op('setproperty', setp_('y'))
            A.op('getlocal', LINK); A.op('pushbyte', -35); A.op('setproperty', setp_('rotation'))
        A.op('returnvoid')
        s.set_body(mi, A.build(), 12)

    def build_map(s):
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        ci = s.find_class('MapMenu', 'PauseMenuBase'); s.ci = ci
        mca = s.method_of(ci, 'CheckAnalogInput'); mpp = s.method_of(ci, 'PlacePlayerIcon')
        tb = s.P.bodies[mpp]
        Q = s.qname
        rt = next(ops[0] for at, c, ops, ln in instrs(a, s.code(mpp)) if c == 0x66 and a.mn(ops[0]) == '[runtime]')
        H = dict(map=s.harvest(mpp, 'getproperty', 'map'), byname=s.harvest(mpp, 'callproperty', 'getChildByName'),
                 g2m=s.harvest_any('callproperty', 'GetMapPositionFromGamePosition'),
                 EI=s.harvest_any('getlex', 'ExternalInterface'), call=s.harvest_any('callpropvoid', 'call'),
                 icon=s.P.inst[s.find_class('legend_icon_311', 'MovieClip')]['name'],
                 TextField=s.find_qn('TextField', 'flash.text'), TextFormat=s.find_qn('TextFormat', 'flash.text'))
        mi = s.new_method('SorAllies', 0, 8, tb)
        A = Asm(); A.op('getlocal0'); A.op('pushscope')
        A.op('getlex', H['EI']); A.op('pushstring', s.string('localize')); A.op('pushstring', s.string('SOR_MAP_ALLIES'))
        A.op('callproperty', H['call'], 2); A.op('coerce_s'); A.op('setlocal', 1)
        A.op('getlocal', 1); A.op('pushstring', s.string('=')); A.op('ifne', 'go'); A.op('returnvoid'); A.label('go')
        A.op('getlocal', 1); A.op('pushstring', s.string('\x1e')); A.op('callproperty', Q('split'), 1); A.op('setlocal', 2)
        def child(nm):
            A.op('getlocal0'); A.op('getproperty', H['map']); A.op('pushstring', s.string(nm)); A.op('callproperty', H['byname'], 1)
        def color(r, g, b):     # 0xRRGGBB without an int pool entry
            A.op('pushshort', r); A.op('pushbyte', 16); A.op('lshift'); A.op('pushshort', (g << 8) | b); A.op('bitor')
        def field(k, x):        # parts[k]
            A.op('getlocal', 3); A.op('pushbyte', k); A.op('getproperty', rt)
            if x: A.op('convert_d')
        for i in range(8):
            L = lambda t: '%s%d' % (t, i)
            A.op('getlocal', 2); A.op('getproperty', Q('length')); A.op('pushbyte', i); A.op('ifngt', L('hide'))
            A.op('getlocal', 2); A.op('pushbyte', i); A.op('getproperty', rt); A.op('pushstring', s.string('\x1f')); A.op('callproperty', Q('split'), 1); A.op('setlocal', 3)
            A.op('getlocal', 3); A.op('getproperty', Q('length')); A.op('pushbyte', 5); A.op('iflt', L('hide'))
            child('sorAlly%d' % i); A.op('setlocal', 4)
            A.op('getlocal', 4); A.op('iftrue', L('have'))
            A.op('findpropstrict', H['icon']); A.op('constructprop', H['icon'], 0); A.op('setlocal', 4)
            A.op('getlocal', 4); A.op('pushstring', s.string('player')); A.op('callpropvoid', Q('gotoAndStop'), 1)
            A.op('getlocal', 4); A.op('pushstring', s.string('sorAlly%d' % i)); A.op('setproperty', Q('name'))
            A.op('getlocal0'); A.op('getproperty', H['map']); A.op('getlocal', 4); A.op('callpropvoid', Q('addChild'), 1)
            A.op('findpropstrict', H['TextField']); A.op('constructprop', H['TextField'], 0); A.op('setlocal', 5)
            A.op('getlocal', 5); A.op('pushstring', s.string('sorName%d' % i)); A.op('setproperty', Q('name'))
            A.op('getlocal', 5); A.op('findpropstrict', H['TextFormat']); A.op('pushstring', s.string('$StandardFont')); A.op('pushbyte', 20)
            color(255, 255, 255); A.op('constructprop', H['TextFormat'], 3); A.op('setproperty', Q('defaultTextFormat'))
            A.op('getlocal', 5); A.op('pushtrue'); A.op('setproperty', Q('embedFonts'))
            A.op('getlocal', 5); A.op('pushfalse'); A.op('setproperty', Q('selectable'))
            A.op('getlocal', 5); A.op('pushfalse'); A.op('setproperty', Q('mouseEnabled'))
            A.op('getlocal', 5); A.op('pushtrue'); A.op('setproperty', Q('background'))
            A.op('getlocal', 5); color(0xd0, 0x1a, 0x6c); A.op('setproperty', Q('backgroundColor'))
            A.op('getlocal', 5); A.op('pushstring', s.string('left')); A.op('setproperty', Q('autoSize'))
            A.op('getlocal0'); A.op('getproperty', H['map']); A.op('getlocal', 5); A.op('callpropvoid', Q('addChild'), 1)
            A.label(L('have'))
            child('sorName%d' % i); A.op('setlocal', 5)
            A.op('getlocal0'); field(1, True); field(2, True); field(3, True); A.op('newarray', 3); A.op('callproperty', H['g2m'], 1); A.op('setlocal', 6)
            for prop, k in (('x', 0), ('y', 1)):
                A.op('getlocal', 4); A.op('getlocal', 6); A.op('pushbyte', k); A.op('getproperty', rt); A.op('setproperty', Q(prop))
            A.op('getlocal', 4); field(4, True); A.op('pushshort', 180); A.op('add'); A.op('setproperty', Q('rotation'))
            A.op('getlocal', 4); A.op('pushtrue'); A.op('setproperty', Q('visible'))
            A.op('getlocal', 5); A.op('iffalse', L('next'))
            A.op('getlocal', 5); field(0, False); A.op('setproperty', Q('text'))
            A.op('getlocal', 5); A.op('getlocal', 6); A.op('pushbyte', 0); A.op('getproperty', rt); A.op('pushbyte', 16); A.op('add'); A.op('setproperty', Q('x'))
            A.op('getlocal', 5); A.op('getlocal', 6); A.op('pushbyte', 1); A.op('getproperty', rt); A.op('pushbyte', 14); A.op('subtract'); A.op('setproperty', Q('y'))
            A.op('getlocal', 5); A.op('pushtrue'); A.op('setproperty', Q('visible'))
            A.op('jump', L('next'))
            A.label(L('hide'))
            for nm in ('sorAlly%d' % i, 'sorName%d' % i):
                child(nm); A.op('setlocal', 4); A.op('getlocal', 4); A.op('iffalse', L('h' + nm))
                A.op('getlocal', 4); A.op('pushfalse'); A.op('setproperty', Q('visible')); A.label(L('h' + nm))
            A.label(L('next'))
        A.op('returnvoid')
        s.set_body(mi, A.build(), 8)
        # SorBooths: the Chaos Squad photo booths (mapmarks.cpp), as the Xbox One map showed them: the game's own Chaos Squad
        # mark ('riotSquad', the smiley face) on a map pin, a point of interest named "Chaos Squad", shown or hidden with the
        # key's "Chaos Squad" entry. Made once the mod has the places (the map data loads after the map opens):
        #   var ol = map.other_layer, vis = IsLocationTypeVisible('riotSquad');
        #   if (ol.getChildByName('sorBooth0')) { for (i = 0; (p = ol.getChildByName('sorBooth' + i)); i++) p.visible = vis; return; }
        #   v = localize('SOR_MAP_BOOTHS'); if (v == '') return; lab = localize('SOR_MAP_CHAOS');
        #   for each "x\x1fy\x1fz" in v: pos = GetMapPositionFromGamePosition([x, y, z]); pin = new MapPin(); pin.x/y = pos;
        #     pin.name = 'sorBooth' + k; pin.SetIconType('riotSquad'); ol.addChild(pin); pin.visible = vis; pin.cacheAsBitmap = true;
        #     o = {label: lab, mapX, mapY, id: pin.name, locationType: 'riotSquad', mission_icon: pin};
        #     CreateMapIconItem(pin.image_pivot, ITEM_TYPE_POI (2), o); _mapLocations.push(o);
        mft = s.method_of(ci, 'RefreshFastTravelPoints'); mle = s.method_of(ci, 'InitializeLegendEntries')
        F = dict(pinF=s.harvest(mft, 'findpropstrict', 'MapPin'), pinC=s.harvest(mft, 'constructprop', 'MapPin'), icon=s.harvest(mft, 'callpropvoid', 'SetIconType'),
                 ol=s.harvest(mft, 'getproperty', 'other_layer'), add=s.harvest(mft, 'callpropvoid', 'addChild'), piv=s.harvest(mft, 'getproperty', 'image_pivot'),
                 cmi=s.harvest(mft, 'callpropvoid', 'CreateMapIconItem'), locs=s.harvest(mft, 'getproperty', '_mapLocations'), push=s.harvest(mft, 'callpropvoid', 'push'),
                 vis=s.harvest(mft, 'callproperty', 'IsLocationTypeVisible'), sx=s.harvest(mft, 'setproperty', 'x'), sy=s.harvest(mft, 'setproperty', 'y'),
                 sn=s.harvest(mft, 'setproperty', 'name'), sv=s.harvest(mft, 'setproperty', 'visible'), cab=s.harvest(mft, 'setproperty', 'cacheAsBitmap'),
                 leg=s.harvest(mle, 'getproperty', '_legendEntries'))
        mb = s.new_method('SorBooths', 0, 12, tb)
        D = Asm(); D.op('getlocal0'); D.op('pushscope')
        D.op('getlocal0'); D.op('getproperty', H['map']); D.op('getproperty', F['ol']); D.op('setlocal', 1)
        D.op('getlocal0'); D.op('pushstring', s.string('riotSquad')); D.op('callproperty', F['vis'], 1); D.op('convert_b'); D.op('setlocal', 2)
        D.op('getlocal', 1); D.op('pushstring', s.string('sorBooth0')); D.op('callproperty', H['byname'], 1); D.op('iffalse', 'make')
        D.op('pushbyte', 0); D.op('setlocal', 3)
        D.label('vl'); D.op('label')
        D.op('getlocal', 1); D.op('pushstring', s.string('sorBooth')); D.op('getlocal', 3); D.op('add'); D.op('callproperty', H['byname'], 1); D.op('setlocal', 4)
        D.op('getlocal', 4); D.op('iffalse', 'vd'); D.op('getlocal', 4); D.op('getlocal', 2); D.op('setproperty', F['sv'])
        D.op('inclocal_i', 3); D.op('jump', 'vl')
        D.label('vd'); D.op('returnvoid')
        D.label('make')
        D.op('getlex', H['EI']); D.op('pushstring', s.string('localize')); D.op('pushstring', s.string('SOR_MAP_BOOTHS')); D.op('callproperty', H['call'], 2); D.op('coerce_s'); D.op('setlocal', 5)
        D.op('getlocal', 5); D.op('pushstring', s.string('')); D.op('ifne', 'go'); D.op('returnvoid'); D.label('go')
        D.op('getlex', H['EI']); D.op('pushstring', s.string('localize')); D.op('pushstring', s.string('SOR_MAP_CHAOS')); D.op('callproperty', H['call'], 2); D.op('coerce_s'); D.op('setlocal', 6)
        D.op('getlocal', 5); D.op('pushstring', s.string('\x1e')); D.op('callproperty', Q('split'), 1); D.op('setlocal', 7)
        D.op('pushbyte', 0); D.op('setlocal', 3); D.op('pushbyte', 0); D.op('setlocal', 11)
        D.label('ml'); D.op('label')
        D.op('getlocal', 3); D.op('getlocal', 7); D.op('getproperty', Q('length')); D.op('ifge', 'md')
        D.op('getlocal', 7); D.op('getlocal', 3); D.op('getproperty', rt); D.op('pushstring', s.string('\x1f')); D.op('callproperty', Q('split'), 1); D.op('setlocal', 8)
        D.op('getlocal', 8); D.op('getproperty', Q('length')); D.op('pushbyte', 3); D.op('iflt', 'mn')
        D.op('getlocal0')
        for k in range(3): D.op('getlocal', 8); D.op('pushbyte', k); D.op('getproperty', rt); D.op('convert_d')
        D.op('newarray', 3); D.op('callproperty', H['g2m'], 1); D.op('setlocal', 9)
        D.op('findpropstrict', F['pinF']); D.op('constructprop', F['pinC'], 0); D.op('setlocal', 4)
        D.op('getlocal', 4); D.op('getlocal', 9); D.op('pushbyte', 0); D.op('getproperty', rt); D.op('setproperty', F['sx'])
        D.op('getlocal', 4); D.op('getlocal', 9); D.op('pushbyte', 1); D.op('getproperty', rt); D.op('setproperty', F['sy'])
        D.op('getlocal', 4); D.op('pushstring', s.string('sorBooth')); D.op('getlocal', 11); D.op('add'); D.op('setproperty', F['sn'])
        D.op('getlocal', 4); D.op('pushstring', s.string('riotSquad')); D.op('callpropvoid', F['icon'], 1)
        D.op('getlocal', 1); D.op('getlocal', 4); D.op('callpropvoid', F['add'], 1)
        D.op('getlocal', 4); D.op('getlocal', 2); D.op('setproperty', F['sv'])
        D.op('getlocal', 4); D.op('pushtrue'); D.op('setproperty', F['cab'])
        D.op('pushstring', s.string('label')); D.op('getlocal', 6)
        D.op('pushstring', s.string('mapX')); D.op('getlocal', 9); D.op('pushbyte', 0); D.op('getproperty', rt)
        D.op('pushstring', s.string('mapY')); D.op('getlocal', 9); D.op('pushbyte', 1); D.op('getproperty', rt)
        D.op('pushstring', s.string('id')); D.op('pushstring', s.string('sorBooth')); D.op('getlocal', 11); D.op('add')
        D.op('pushstring', s.string('locationType')); D.op('pushstring', s.string('riotSquad'))
        D.op('pushstring', s.string('mission_icon')); D.op('getlocal', 4)
        D.op('newobject', 6); D.op('setlocal', 10)
        D.op('getlocal0'); D.op('getlocal', 4); D.op('getproperty', F['piv']); D.op('pushbyte', 2); D.op('getlocal', 10); D.op('callpropvoid', F['cmi'], 3)
        D.op('getlocal0'); D.op('getproperty', F['locs']); D.op('getlocal', 10); D.op('callpropvoid', F['push'], 1)
        D.op('inclocal_i', 11)
        D.label('mn'); D.op('inclocal_i', 3); D.op('jump', 'ml')
        D.label('md'); D.op('returnvoid')
        s.set_body(mb, D.build(), 16)
        # InitializeLegendEntries: a "Chaos Squad" entry at the end (before the shown / hidden choices are asked for);
        # its index is past the persistent slots the game keeps only when the DLC entry is there, so its choice holds
        # for the visit, harmlessly (the game's own store takes indexes 0..20 and ignores the rest).
        li = instrs(a, s.code(mle))
        rq = next(j for j, x in enumerate(li) if x[1] == 0x2c and a.s(x[2][0]) == ':requestLegendVisibility')
        at = li[rq - 2][0]                                                                  # getlex ExternalInterface
        G2 = Asm(); G2.op('getlocal0'); G2.op('getproperty', F['leg'])
        G2.op('pushstring', s.string('label')); G2.op('getlex', H['EI']); G2.op('pushstring', s.string('localize')); G2.op('pushstring', s.string('SOR_MAP_CHAOS')); G2.op('callproperty', H['call'], 2)
        G2.op('pushstring', s.string('locationType')); G2.op('pushstring', s.string('riotSquad'))
        G2.op('pushstring', s.string('show')); G2.op('pushtrue'); G2.op('newobject', 3); G2.op('callpropvoid', F['push'], 1)
        s.patch_body(mle, [(at, G2.build())], 10)
        # CheckAnalogInput: SorBooths() and SorAllies() first
        ii = instrs(a, s.code(mca)); ps = next(x for x in ii if x[1] == 0x30)
        B = Asm(); B.op('getlocal0'); B.op('callpropvoid', Q('SorBooths'), 0); B.op('getlocal0'); B.op('callpropvoid', Q('SorAllies'), 0)
        s.patch_body(mca, [(ps[0] + ps[3], B.build())], 1)
        # PlacePlayerIcon(i, at, heading): the game's heading for this PC's player, told to the mod (developer builds log it)
        ii = instrs(a, s.code(mpp)); ps = next(x for x in ii if x[1] == 0x30)
        C = Asm(); C.op('getlex', H['EI']); C.op('pushstring', s.string('localize')); C.op('pushstring', s.string('SOR_MAPDBG|')); C.op('getlocal', 3); C.op('add')
        C.op('callpropvoid', H['call'], 2)
        s.patch_body(mpp, [(ps[0] + ps[3], C.build())], 4)
        # CollectibleIconsFactoryBitmap(type): the collectibles (balloons, cameras, phones, shoes, signs, flags...) are
        # drawn once per kind into a BitmapData and shown as Bitmaps, so on a big screen or a zoomed map they were blurry
        # and blocky, unlike the vector icons beside them. The game sized the picture by the icon's width and height and
        # put the icon's registration point in its middle, so icons not centred on it (the toilet roll, the Fizzie head
        # with its drinks) lost their top and sides. Now drawn 4 times bigger into a picture made from the icon's real
        # bounds (plus 2 pixels all round), shown at 1/4 with smoothing, inside a holder that keeps the registration point
        # where the game had it (so every icon stays in its place). The picture starts clear black, not the game's clear
        # cyan (0x0FFFFF), which smoothing let through as a blue-green rim round every icon:
        #   if (m_CollTest[type] == null) { c = new Sprite(); i = CollectibleIconsFactory(type); c.addChild(i);
        #     i.scaleX = i.scaleY = 4; r = i.getBounds(c); d = new BitmapData(r.width + 18, r.height + 18, true, 0);
        #     i.x = 8 - r.x; i.y = 8 - r.y; d.draw(c);
        #     m_CollTest[type] = [d, (r.width / 2 + r.x - 8) / 4, (r.height / 2 + r.y - 8) / 4] }
        #   e = m_CollTest[type]; b = new Bitmap(e[0], 'auto', true); b.scaleX = b.scaleY = 1 / 4; b.x = e[1]; b.y = e[2];
        #   h = new Sprite(); h.mouseEnabled = h.mouseChildren = false; h.addChild(b); map.other_layer.addChild(h); return h
        mcb = s.method_of(ci, 'CollectibleIconsFactoryBitmap'); fi = instrs(a, s.code(mcb))
        hb = lambda op_, nm: s.harvest(mcb, op_, nm)
        SPR, BMD, BMP = (next(ops[0] for at, c, ops, ln in fi if c == 0x5d and a.mn(ops[0]) == nm) for nm in ('Sprite', 'BitmapData', 'Bitmap'))
        CT, W, HH = hb('getproperty', 'm_CollTest'), hb('getproperty', 'width'), hb('getproperty', 'height')
        PX, PY = hb('setproperty', 'x'), hb('setproperty', 'y')
        RTN = next(ops[0] for at, c, ops, ln in fi if c == 0x66 and a.mn(ops[0]) == '[runtime]')
        RTS = next(ops[0] for at, c, ops, ln in fi if c == 0x61 and a.mn(ops[0]) == '[runtime]')
        CTYPE = {nm: next(ops[0] for at, c, ops, ln in fi if c == 0x80 and a.mn(ops[0]) == nm) for nm in ('Sprite', 'BitmapData', 'Bitmap')}
        SX, SY = s.harvest_any('setproperty', 'scaleX'), s.harvest_any('setproperty', 'scaleY')
        ADD = hb('callpropvoid', 'addChild')
        K, P = 4, 8
        X = Asm()
        X.op('getlocal0'); X.op('getproperty', CT); X.op('getlocal1'); X.op('getproperty', RTN); X.op('pushnull'); X.op('ifne', 'have')
        X.op('findpropstrict', SPR); X.op('constructprop', SPR, 0); X.op('coerce', CTYPE['Sprite']); X.op('setlocal', 3)
        X.op('getlocal0'); X.op('getlocal1'); X.op('callproperty', hb('callproperty', 'CollectibleIconsFactory'), 1); X.op('coerce', CTYPE['Sprite']); X.op('setlocal', 4)
        X.op('getlocal', 3); X.op('getlocal', 4); X.op('callpropvoid', ADD, 1)
        X.op('getlocal', 4); X.op('pushbyte', K); X.op('setproperty', SX); X.op('getlocal', 4); X.op('pushbyte', K); X.op('setproperty', SY)
        X.op('getlocal', 4); X.op('getlocal', 3); X.op('callproperty', Q('getBounds'), 1); X.op('setlocal', 6)
        X.op('findpropstrict', BMD)
        X.op('getlocal', 6); X.op('getproperty', W); X.op('pushbyte', 2 * P + 2); X.op('add')
        X.op('getlocal', 6); X.op('getproperty', HH); X.op('pushbyte', 2 * P + 2); X.op('add')
        X.op('pushtrue'); X.op('pushbyte', 0); X.op('constructprop', BMD, 4); X.op('coerce', CTYPE['BitmapData']); X.op('setlocal', 5)
        for prop in (PX, PY):
            X.op('getlocal', 4); X.op('pushbyte', P); X.op('getlocal', 6); X.op('getproperty', prop); X.op('subtract'); X.op('setproperty', prop)
        X.op('getlocal', 5); X.op('getlocal', 3); X.op('callpropvoid', hb('callpropvoid', 'draw'), 1)
        X.op('getlocal0'); X.op('getproperty', CT); X.op('getlocal1')
        X.op('getlocal', 5)
        for size, pos in ((W, PX), (HH, PY)):
            X.op('getlocal', 6); X.op('getproperty', size); X.op('pushbyte', 2); X.op('divide')
            X.op('getlocal', 6); X.op('getproperty', pos); X.op('add'); X.op('pushbyte', P); X.op('subtract'); X.op('pushbyte', K); X.op('divide')
        X.op('newarray', 3); X.op('setproperty', RTS)
        X.label('have')
        X.op('getlocal0'); X.op('getproperty', CT); X.op('getlocal1'); X.op('getproperty', RTN); X.op('setlocal', 7)
        X.op('findpropstrict', BMP); X.op('getlocal', 7); X.op('pushbyte', 0); X.op('getproperty', RTN)
        X.op('pushstring', s.string('auto')); X.op('pushtrue'); X.op('constructprop', BMP, 3); X.op('coerce', CTYPE['Bitmap']); X.op('setlocal', 2)
        for P_ in (SX, SY):
            X.op('getlocal', 2); X.op('pushbyte', 1); X.op('pushbyte', K); X.op('divide'); X.op('setproperty', P_)
        for k, prop in ((1, PX), (2, PY)):
            X.op('getlocal', 2); X.op('getlocal', 7); X.op('pushbyte', k); X.op('getproperty', RTN); X.op('setproperty', prop)
        X.op('findpropstrict', SPR); X.op('constructprop', SPR, 0); X.op('setlocal', 8)
        for nm in ('mouseEnabled', 'mouseChildren'):
            X.op('getlocal', 8); X.op('pushfalse'); X.op('setproperty', Q(nm))
        X.op('getlocal', 8); X.op('getlocal', 2); X.op('callpropvoid', ADD, 1)
        X.op('getlocal0'); X.op('getproperty', hb('getproperty', 'map')); X.op('getproperty', hb('getproperty', 'other_layer'))
        X.op('getlocal', 8); X.op('callpropvoid', ADD, 1)
        X.op('getlocal', 8); X.op('returnvalue')
        start = next(at for at, c, ops, ln in fi if c == 0x20)                                       # the first pushnull
        s.patch_body(mcb, [(start, X.build())], 7, 3)
        return s

    # ---- the HUD's minimap (ui/export/HUD/Radar.gfx): the other players (2.14). The radar is the game's own: it moves
    # and turns its map (map_terrain) under the player's arrow in the middle. Every frame the radar now asks the mod what
    # to draw for the other players, telling it how the map lies (map_terrain's matrix: the map's own units to the
    # radar's; and map_proxy_holder's inside it) and how big the circle is (mask_map's width). It draws what it gets in
    # a layer of its own just under the player's arrow, so the marks tilt and scale with the radar, under its ring:
    #   ctor: addEventListener('enterFrame', SorRadar)
    #   SorRadar: m = map_terrain.transform.matrix; h = map_terrain.getChildByName('map_proxy_holder').transform.matrix
    #     d = localize('SOR_RADAR|' + m.a .. m.ty + '|' + h.a .. h.ty + '|' + mask_map.width)   ("=": unchanged)
    #     L = getChildByName('sorLayer') (made once: a MovieClip at the player's arrow's index)
    #     for i in 0..7: c = L.getChildByName('p' + i) (made once: a MovieClip with text fields t, the number, and d)
    #       f = record i (fields split by \x1f): kind, x, y, colour, number, radius, triangle A (6 numbers or ''),
    #           triangle B (6 or ''), ring radius (or ''), label, label y
    #       kind 0 or no record: c hidden. Else c at x, y: triangle A (the edge arrow) and the disc in the colour with a
    #       dark outline, triangle B (above / below) in white, a white ring (tracked), the number on the disc, the label.
    def build_radar(s):
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        ci = s.find_class('Radar', 'HUDElement'); s.ci = ci
        Q = s.qname
        def q(op_, nm):
            try: return s.harvest_any(op_, nm)
            except SystemExit: return Q(nm)
        G = lambda nm: q('getproperty', nm); S = lambda nm: q('setproperty', nm)
        CP = lambda nm: q('callproperty', nm); CV = lambda nm: q('callpropvoid', nm)
        EI = s.harvest_any('getlex', 'ExternalInterface'); CALL = s.harvest_any('callproperty', 'call')
        MC = s.find_qn('MovieClip', 'flash.display')
        TF = s.pkg_qname('flash.text', 'TextField'); TFM = s.pkg_qname('flash.text', 'TextFormat')
        RT = next(ops[0] for m in s.P.bodies for at, c, ops, ln in instrs(a, s.code(m)) if c == 0x66 and a.mn(ops[0]) == '[runtime]')
        terrain, mask, player = s.var_mn(ci, 'map_terrain'), s.var_mn(ci, 'mask_map'), s.var_mn(ci, 'player')
        ctor = s.P.inst[ci]['iinit']; ins = instrs(a, s.code(ctor))
        mi = s.new_method('SorRadar', 1, 16, s.P.bodies[s.method_of(ci, 'UpdateFOV')])
        M, H, D, L, R, I, C, F, GR, T1 = 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
        A = Asm(); A.op('getlocal0'); A.op('pushscope')
        def color(v): A.op('pushshort', v >> 8); A.op('pushbyte', 8); A.op('lshift'); A.op('pushshort', v & 0xff); A.op('bitor')
        A.op('getlocal0'); A.op('getproperty', terrain); A.op('getproperty', G('transform')); A.op('getproperty', G('matrix')); A.op('setlocal', M)
        A.op('getlocal0'); A.op('getproperty', terrain); A.op('pushstring', s.string('map_proxy_holder')); A.op('callproperty', CP('getChildByName'), 1); A.op('setlocal', H)
        A.op('getlocal', H); A.op('iffalse', 'noh'); A.op('getlocal', H); A.op('getproperty', G('transform')); A.op('getproperty', G('matrix')); A.op('setlocal', H); A.label('noh')
        A.op('getlex', EI); A.op('pushstring', s.string('localize')); A.op('pushstring', s.string('SOR_RADAR'))
        for src in (M, H):
            for k in ('a', 'b', 'c', 'd', 'tx', 'ty'):
                A.op('pushstring', s.string('|')); A.op('add')
                if src == H:      # (no holder: 0)
                    A.op('getlocal', H); A.op('iftrue', 'h' + k); A.op('pushbyte', 0); A.op('jump', 'e' + k); A.label('h' + k)
                    A.op('getlocal', H); A.op('getproperty', G(k)); A.label('e' + k)
                else: A.op('getlocal', src); A.op('getproperty', G(k))
                A.op('add')
        A.op('pushstring', s.string('|')); A.op('add'); A.op('getlocal0'); A.op('getproperty', mask); A.op('getproperty', G('width')); A.op('add')
        A.op('callproperty', CALL, 2); A.op('coerce_s'); A.op('setlocal', D)
        A.op('getlocal', D); A.op('pushstring', s.string('=')); A.op('ifne', 'go'); A.op('returnvoid'); A.label('go')
        # the layer, once
        A.op('getlocal0'); A.op('pushstring', s.string('sorLayer')); A.op('callproperty', CP('getChildByName'), 1); A.op('setlocal', L)
        A.op('getlocal', L); A.op('iftrue', 'haveL')
        A.op('findpropstrict', MC); A.op('constructprop', MC, 0); A.op('setlocal', L)
        A.op('getlocal', L); A.op('pushstring', s.string('sorLayer')); A.op('setproperty', S('name'))
        A.op('getlocal', L); A.op('pushfalse'); A.op('setproperty', S('mouseEnabled'))
        A.op('getlocal', L); A.op('pushfalse'); A.op('setproperty', S('mouseChildren'))
        A.op('getlocal0'); A.op('getlocal', L); A.op('getlocal0'); A.op('getlocal0'); A.op('getproperty', player); A.op('callproperty', CP('getChildIndex'), 1)
        A.op('callpropvoid', CV('addChildAt'), 2)
        A.label('haveL')
        A.op('getlocal', D); A.op('pushstring', s.string('\x1e')); A.op('callproperty', Q('split'), 1); A.op('setlocal', R)
        A.op('pushbyte', 0); A.op('setlocal', I)
        A.label('loop'); A.op('label')
        A.op('getlocal', I); A.op('pushbyte', 8); A.op('ifge', 'done')
        A.op('getlocal', L); A.op('pushstring', s.string('p')); A.op('getlocal', I); A.op('add'); A.op('callproperty', CP('getChildByName'), 1); A.op('setlocal', C)
        A.op('getlocal', I); A.op('getlocal', R); A.op('getproperty', Q('length')); A.op('ifge', 'hide')
        A.op('getlocal', R); A.op('getlocal', I); A.op('getproperty', RT); A.op('pushstring', s.string('\x1f')); A.op('callproperty', Q('split'), 1); A.op('setlocal', F)
        A.op('getlocal', F); A.op('getproperty', Q('length')); A.op('pushbyte', 21); A.op('iflt', 'hide')
        def fld(k): A.op('getlocal', F); A.op('pushbyte', k); A.op('getproperty', RT)
        def num(k): fld(k); A.op('convert_d')
        fld(0); A.op('pushstring', s.string('0')); A.op('ifeq', 'hide')
        A.op('getlocal', C); A.op('iftrue', 'made')
        A.op('findpropstrict', MC); A.op('constructprop', MC, 0); A.op('setlocal', C)
        A.op('getlocal', C); A.op('pushstring', s.string('p')); A.op('getlocal', I); A.op('add'); A.op('setproperty', S('name'))
        A.op('getlocal', C); A.op('pushfalse'); A.op('setproperty', S('mouseEnabled'))
        A.op('getlocal', C); A.op('pushfalse'); A.op('setproperty', S('mouseChildren'))
        A.op('getlocal', L); A.op('getlocal', C); A.op('callpropvoid', CV('addChild'), 1)
        for nm, size, col in (('t', 11, 0x101010), ('d', 12, 0xffffff)):
            A.op('findpropstrict', TF); A.op('constructprop', TF, 0); A.op('setlocal', T1)
            A.op('getlocal', T1); A.op('pushstring', s.string(nm)); A.op('setproperty', S('name'))
            A.op('getlocal', T1); A.op('findpropstrict', TFM); A.op('pushstring', s.string('$StandardFont')); A.op('pushbyte', size)
            color(col); A.op('pushtrue'); A.op('constructprop', TFM, 4); A.op('setproperty', S('defaultTextFormat'))
            A.op('getlocal', T1); A.op('pushtrue'); A.op('setproperty', S('embedFonts'))
            A.op('getlocal', T1); A.op('pushfalse'); A.op('setproperty', S('selectable'))
            A.op('getlocal', T1); A.op('pushfalse'); A.op('setproperty', S('mouseEnabled'))
            A.op('getlocal', T1); A.op('pushstring', s.string('left')); A.op('setproperty', S('autoSize'))
            if nm == 'd':
                A.op('getlocal', T1); A.op('pushtrue'); A.op('setproperty', S('background'))
                A.op('getlocal', T1); A.op('pushbyte', 0); A.op('setproperty', S('backgroundColor'))
            A.op('getlocal', C); A.op('getlocal', T1); A.op('callpropvoid', CV('addChild'), 1)
        A.label('made')
        A.op('getlocal', C); num(1); A.op('setproperty', S('x'))
        A.op('getlocal', C); num(2); A.op('setproperty', S('y'))
        A.op('getlocal', C); A.op('pushtrue'); A.op('setproperty', S('visible'))
        A.op('getlocal', C); A.op('getproperty', G('graphics')); A.op('setlocal', GR)
        def g(nm, n): A.op('callpropvoid', CV(nm), n)
        A.op('getlocal', GR); g('clear', 0)
        A.op('getlocal', GR); A.op('pushbyte', 3); A.op('pushbyte', 2); A.op('divide'); A.op('pushbyte', 0); A.op('pushbyte', 85); A.op('pushbyte', 100); A.op('divide'); g('lineStyle', 3)
        def tri(k, white, lab):
            fld(k); A.op('pushstring', s.string('')); A.op('ifeq', lab)
            A.op('getlocal', GR)
            if white: color(0xffffff)
            else: fld(3); A.op('convert_u')
            g('beginFill', 1)
            A.op('getlocal', GR); num(k); num(k + 1); g('moveTo', 2)
            A.op('getlocal', GR); num(k + 2); num(k + 3); g('lineTo', 2)
            A.op('getlocal', GR); num(k + 4); num(k + 5); g('lineTo', 2)
            A.op('getlocal', GR); num(k); num(k + 1); g('lineTo', 2)
            A.op('getlocal', GR); g('endFill', 0)
            A.label(lab)
        tri(6, False, 'noA')
        A.op('getlocal', GR); fld(3); A.op('convert_u'); g('beginFill', 1)
        A.op('getlocal', GR); A.op('pushbyte', 0); A.op('pushbyte', 0); num(5); g('drawCircle', 3)
        A.op('getlocal', GR); g('endFill', 0)
        tri(12, True, 'noB')
        fld(18); A.op('pushstring', s.string('')); A.op('ifeq', 'noRing')
        A.op('getlocal', GR); A.op('pushbyte', 2); color(0xffffff); A.op('pushbyte', 1); g('lineStyle', 3)
        A.op('getlocal', GR); A.op('pushbyte', 0); A.op('pushbyte', 0); num(18); g('drawCircle', 3)
        A.label('noRing')
        A.op('getlocal', C); A.op('pushstring', s.string('t')); A.op('callproperty', CP('getChildByName'), 1); A.op('setlocal', T1)
        A.op('getlocal', T1); fld(4); A.op('setproperty', S('text'))
        A.op('getlocal', T1); A.op('getlocal', T1); A.op('getproperty', G('width')); A.op('pushbyte', 2); A.op('divide'); A.op('negate'); A.op('setproperty', S('x'))
        A.op('getlocal', T1); A.op('getlocal', T1); A.op('getproperty', G('height')); A.op('pushbyte', 2); A.op('divide'); A.op('negate'); A.op('setproperty', S('y'))
        A.op('getlocal', C); A.op('pushstring', s.string('d')); A.op('callproperty', CP('getChildByName'), 1); A.op('setlocal', T1)
        A.op('getlocal', T1); fld(19); A.op('setproperty', S('text'))
        A.op('getlocal', T1); fld(19); A.op('pushstring', s.string('')); A.op('equals'); A.op('not'); A.op('setproperty', S('visible'))
        A.op('getlocal', T1); A.op('getlocal', T1); A.op('getproperty', G('width')); A.op('pushbyte', 2); A.op('divide'); A.op('negate'); A.op('setproperty', S('x'))
        A.op('getlocal', T1); num(20); A.op('setproperty', S('y'))
        A.op('jump', 'next')
        A.label('hide')
        A.op('getlocal', C); A.op('iffalse', 'next'); A.op('getlocal', C); A.op('pushfalse'); A.op('setproperty', S('visible'))
        A.label('next')
        A.op('inclocal_i', I); A.op('jump', 'loop')
        A.label('done'); A.op('returnvoid')
        s.set_body(mi, A.build(), 16)
        # the constructor: SorRadar every frame
        ret = [x for x in ins if x[1] == 0x47][-1]
        B = Asm(); B.op('getlocal0'); B.op('pushstring', s.string('enterFrame')); B.op('getlocal0'); B.op('getproperty', Q('SorRadar'))
        B.op('callpropvoid', CV('addEventListener'), 2)
        s.patch_body(ctor, [(ret[0], B.build())], extra_stack=4)
        return s

    def var_mn(s, ci, name):
        """The multiname of a var or const the class declares (its own namespace)."""
        for tr in s.a.inst[ci]['traits']:
            if tr[0] in ('var', 'const') and s.a.mn(tr[1]) == name: return tr[1]
        raise SystemExit('var %s not found' % name)

    def hud_block(s, A, base, R, tag):
        """The HUD's ultrawide and crack settings, applied to the managers of the HUDManager in register R['base'] (loaded
        by base(A)). Asks the mod for SOR_HUDWIDE (how far the screen reaches past the 16:9 stage on each side, in stage
        pixels) and SOR_HUDCRACKS ('0' hides the cracked-glass art). Everything is null-checked: an element that has not
        loaded yet is left for the next time (ShowHUD, or its manager's OnContentReady)."""
        a = s.a; H = s.hudcls
        EI = s.harvest_any('getlex', 'ExternalInterface'); CALL = s.harvest_any('callpropvoid', 'call')
        X = s.harvest_any('setproperty', 'x'); VIS = s.harvest_any('getproperty', 'visible')
        n = [0]
        def lab():
            n[0] += 1; return '%s_%d' % (tag, n[0])
        def ask(key):
            A.op('getlex', EI); A.op('pushstring', s.string('localize')); A.op('pushstring', s.string(key)); A.op('callproperty', CALL, 2)
        end = lab()
        base(A); A.op('coerce_a'); A.op('setlocal', R['base'])
        A.op('getlocal', R['base']); A.op('iffalse', end)
        ask('SOR_HUDWIDE'); A.op('convert_d'); A.op('setlocal', R['d'])
        ask('SOR_HUDCRACKS'); A.op('pushstring', s.string('0')); A.op('equals'); A.op('not'); A.op('setlocal', R['c'])
        def get(src, mn, dst, skip):         # dst = src.mn; if (!dst) goto skip
            A.op('getlocal', src); A.op('getproperty', mn); A.op('coerce_a'); A.op('setlocal', dst)
            A.op('getlocal', dst); A.op('iffalse', skip)
        def push_d(k):                       # k * d
            A.op('getlocal', R['d'])
            if k == -1: A.op('negate')
            elif k != 1: A.op('pushbyte', k & 0xff); A.op('multiply')
        # whole managers to one side (every element of theirs is on that side of the 16:9 stage)
        for name, k in s.HUD_SIDES:
            L = lab(); get(R['base'], s.var_mn(H['HUDManager'], name), R['m'], L)
            A.op('getlocal', R['m']); push_d(k); A.op('setproperty', X); A.label(L)
        # single elements: x = home + k * d (their manager stays put, or moves the other way)
        for mgr, cls, item, home, k in s.HUD_ITEMS:
            L = lab(); get(R['base'], s.var_mn(H['HUDManager'], mgr), R['m'], L)
            get(R['m'], s.var_mn(H[cls], item), R['e'], L)
            A.op('getlocal', R['e']); A.op('pushshort', home); push_d(k); A.op('add'); A.op('setproperty', X); A.label(L)
        # the cracked-glass art
        for mgr, cls, item, clips in s.HUD_CRACKS:
            L = lab(); get(R['base'], s.var_mn(H['HUDManager'], mgr), R['m'], L)
            get(R['m'], s.var_mn(H[cls], item), R['e'], L)
            for clip in clips:
                L2 = lab(); get(R['e'], s.qname(clip), R['t'], L2)
                A.op('getlocal', R['t']); A.op('getlocal', R['c']); A.op('setproperty', VIS); A.label(L2)
            A.label(L)
        A.label(end)

    HUD_SIDES = [('healthManager', -1), ('ammoManager', -1), ('radarManager', -1), ('overdriveManager', -1),
                 ('objectivesManager', -1), ('progressBarManager', -1), ('scrapManager', -1), ('styleManager', 1)]
    HUD_ITEMS = [('scrapManager', 'ScrapManager', 'scoreCounter', 1560, 2),              # top right, in a left-side manager
                 ('messageManager', 'MessageManager', 'connectionQueue', 1840, 1),        # bottom right
                 ('messageManager', 'MessageManager', 'helpMessageQueue', 1370, 1),
                 ('messageManager', 'MessageManager', 'phoneMessage', 1784, 1)]
    HUD_CRACKS = [('healthManager', 'HealthManager', 'health', ['crack', 'top_cracks']),
                  ('radarManager', 'RadarManager', 'radar', ['cracks', 'cracks_shadow']),
                  ('styleManager', 'StyleManager', 'styleMeter', ['white_cracks', 'black_cracks'])]

    def build_hud(s):
        """HUD.gfx: on screens wider than 16:9 the HUD's side elements move out to the screen's sides (the movie is shown
        whole and centred, so the screen reaches past the 1920-wide stage), and the cracked-glass art can be hidden.
        The same block runs at the end of HUDManager.Init, at the start of ShowHUD, at the start of UpdateList when the
        mod says a setting or the window's shape changed (SOR_HUDDIRTY), and when each manager that the block moves or
        changes has loaded its element."""
        a = s.a
        s.pubns = next(i for i, ns in enumerate(a.nss) if ns and ns[0] == 0x16 and a.s(ns[1]) == '')
        s.class_traits = {}
        H = s.hudcls = {}
        for i, ins in enumerate(s.P.inst):
            nm = a.mn(ins['name'])
            if nm in ('HUDManager', 'HUDManagerBase', 'HealthManager', 'RadarManager', 'StyleManager', 'ScrapManager', 'MessageManager') and nm not in H:
                H[nm] = i
        assert all(H.get(k) is not None for k in ('HUDManager', 'HUDManagerBase', 'HealthManager', 'RadarManager', 'StyleManager', 'ScrapManager', 'MessageManager')), H
        HUD_MN = s.var_mn(H['HUDManagerBase'], 'hud')
        def plan(ci, mname, where, from_manager, tag, dirty=False):
            m = s.method_of(ci, mname); b = s.P.bodies[m]; ins = instrs(a, s.code(m))
            if where == 'end':
                at = [x for x, c, ops, ln in ins if c == 0x47][-1]                    # the last returnvoid
            elif where == 'start':
                at = next(x + ln for x, c, ops, ln in ins if c == 0x30)               # after pushscope
            else:
                at = next(x for x, c, ops, ln in ins if c == 0x5d and a.mn(ops[0]) == where)   # findpropstrict <where>
            L0 = b['locals']; R = dict(base=L0, d=L0 + 1, c=L0 + 2, m=L0 + 3, e=L0 + 4, t=L0 + 5)
            A = Asm()
            def base(A):
                A.op('getlocal', 0)
                if from_manager: A.op('getproperty', HUD_MN)
            if dirty:      # only when the mod says the settings or the window changed (UpdateList runs all the time)
                EI = s.harvest_any('getlex', 'ExternalInterface'); CALL = s.harvest_any('callpropvoid', 'call')
                A.op('getlex', EI); A.op('pushstring', s.string('localize')); A.op('pushstring', s.string('SOR_HUDDIRTY'))
                A.op('callproperty', CALL, 2); A.op('pushstring', s.string('1')); A.op('equals'); A.op('iffalse', tag + '_skip')
            s.hud_block(A, base, R, tag)
            if dirty: A.label(tag + '_skip')
            s.patch_body(m, [(at, A.build())], 6, 6)
        plan(H['HUDManager'], 'Init', 'Layout', False, 'init')
        plan(H['HUDManager'], 'ShowHUD', 'start', False, 'show')
        plan(H['HUDManager'], 'UpdateList', 'start', False, 'upd', True)
        for nm in ('HealthManager', 'RadarManager', 'StyleManager', 'ScrapManager', 'MessageManager'):
            plan(H[nm], 'OnContentReady', 'end', True, nm[:3].lower())
        return s

    def swap_wheel_icons(s):
        """The game's two mouse wheel pictures are the wrong way round: mouse_wheel_down.texture shows the wheel rolled
        up and mouse_wheel_up.texture shows it rolled down. So the Keybinds screen showed Next Weapon (the wheel rolled
        down) as the wheel rolled up. Each place that names one picture is pointed at the other."""
        a = s.a; pre = '\\ui\\textures\\buttons\\pc\\mouse_wheel_'
        idx = {}
        for i in range(1, s.P.strs[1]):
            t = a.s(i)
            if t in (pre + 'down.texture', pre + 'up.texture'): idx[t[len(pre):]] = i
        assert len(idx) == 2, 'wheel pictures: %r' % idx
        other = {idx['down.texture']: idx['up.texture'], idx['up.texture']: idx['down.texture']}
        n = 0
        for m, b in s.P.bodies.items():
            for at, c, ops, ln in instrs(a, s.code(m)):
                if c == 0x2c and ops[0] in other:
                    old, new = u30b(ops[0]), u30b(other[ops[0]]); assert len(old) == len(new)
                    s.edits.append((b['code_off'] + at + 1, len(old), new)); n += 1
        assert n >= 2, 'wheel pictures used %d times' % n
        s.wheel_swaps = n

    def build_class(s, ci):
        a = s.a
        s.ci = ci; s.class_traits[ci] = []
        ctor = s.P.inst[ci]['iinit']
        m_thr = s.method_of(ci, 'SetFramerateThrottle')
        m_opt = s.method_of(ci, 'SetOptionsInfo')
        m_vol = s.method_of(ci, 'SetMusicVolume')
        m_dpad = s.method_of(ci, 'DPad'); m_a = s.method_of(ci, 'ButtonA')
        H = {}
        for op_, nm in [('getproperty', 'videoAdvancedPropertyList'), ('getproperty', 'Widgets'),
                        ('getlex', 'OptionsArrowSelectionWidget'), ('getlex', 'ExternalInterface'),
                        ('callproperty', 'GetCurrentSelectionIndex'), ('callpropvoid', 'call'),
                        ('coerce', 'OptionsArrowSelectionWidget')]:
            H[nm if op_ != 'coerce' else 'coerce'] = s.harvest(m_thr, op_, nm)
        H['SliderWidget'] = s.harvest(m_vol, 'getlex', 'SliderWidget'); H['coerceSlider'] = s.harvest(m_vol, 'coerce', 'SliderWidget')
        H['GetProgress'] = s.harvest(m_vol, 'callproperty', 'GetProgress')
        H['Math'] = s.harvest_any('getlex', 'Math'); H['round'] = s.harvest_any('callproperty', 'round')
        thr = instrs(a, s.code(m_thr))
        H['rt'] = next(ops[0] for at, c, ops, ln in thr if c == 0x66 and a.mn(ops[0]) == '[runtime]')
        for op_, nm in [('getproperty', 'optionsData'), ('getproperty', 'categoryData'),
                        ('getproperty', 'propertiesData'), ('getproperty', 'gameplayPropertyList'),
                        ('callpropvoid', 'AddProperty'), ('setproperty', 'valuesData')]:
            H[nm] = s.harvest([ctor, s.method_of(ci, 'AddProperty'), m_opt], op_, nm)
        H['length'] = s.harvest(m_opt, 'getproperty', 'length')
        H['push'] = s.harvest_any('callpropvoid', 'push')
        H['videoPropertyList'] = s.harvest([s.method_of(ci, 'SetVsync'), ctor], 'getproperty', 'videoPropertyList')
        H['catControllerPropertyList'] = s.harvest(s.method_of(ci, 'SetInvertY'), 'getproperty', 'catControllerPropertyList')
        H['valueIndex'] = s.harvest(m_opt, 'setproperty', 'valueIndex')
        H['currentDataCategoryIndex'] = s.harvest(s.method_of(ci, 'AddProperty'), 'getproperty', 'currentDataCategoryIndex')
        for nm in ('VIDEO_DISPLAY_RESOLUTION_INDEX', 'VIDEO_DISPLAY_MODE_INDEX', 'VIDEO_ANTI_ALIASING_INDEX', 'VIDEO_VSYNC_INDEX', 'VIDEO_ADVANCED_FRAMERATE_THROTTLE_INDEX'):
            H[nm] = s.harvest(ctor, 'getproperty', nm)
        for op_, nm in [('getproperty', '_categoryLists'), ('getproperty', '_categoryListsCurrentIndex'), ('getproperty', 'propertyList'),
                        ('callproperty', 'GetSelectedData'), ('getproperty', 'widgetClass'), ('callpropvoid', 'ChangeSelectedWidget'),
                        ('callpropvoid', 'RefreshButtonHints'), ('getproperty', 'INPUT_MODE_TABLETS')]:
            H[nm] = s.harvest([m_dpad, m_a], op_, nm)
        s.H = H
        tb = s.P.bodies[m_thr]
        s.cb_scope = (tb['isd'], tb['msd'])

        groups = {'video': ('videoAdvancedPropertyList', 'sorBaseVideo'),
                  'gameplay': ('gameplayPropertyList', 'sorBaseGameplay'),
                  'display': ('videoPropertyList', 'sorBaseDisplay'),
                  'controller': ('catControllerPropertyList', 'sorBaseController')}
        s.ctor_locals = s.P.bodies[ctor]['locals']     # three new registers for the list loop
        code = s.code(ctor); ins = instrs(a, code)
        def sids(tag): return [i for i, st in enumerate(a.strs) if st == tag]
        def at_string(tag, start=0):
            sid = sids(tag); return next(j for j in range(start, len(ins)) if ins[j][1] == 0x2c and ins[j][2][0] in sid)
        def before_category(tag):
            k = at_string(tag)
            assert ins[k - 1][1] == 0xd0, 'expected getlocal0 before the category name'
            return ins[k - 1][0]
        def call_after(k, name):
            return next(j for j in range(k, len(ins)) if ins[j][1] == 0x4f and a.mn(ins[j][2][0]) == name)
        def after_row(tag):        # just after the AddProperty call of the row titled <tag>
            j = call_after(at_string(tag), 'AddProperty'); return ins[j][0] + ins[j][3]
        def row_span(tag):
            """The statement(s) adding the game's row titled <tag>: from just after the call before it (the previous row or
            the category) to just after its last AddProperty (Display Resolution is added in an if/else, once per branch)."""
            k = at_string(tag)
            prev = max(j for j in range(k) if ins[j][1] == 0x4f)
            last = call_after(k, 'AddProperty')
            while True:
                try: k2 = at_string(tag, last + 1)
                except StopIteration: break
                if k2 - last > 12: break
                last = call_after(k2, 'AddProperty')
            return ins[prev + 1][0], ins[last][0] + ins[last][3]
        points = []
        for g in ('video', 'gameplay', 'display', 'controller'):
            rows = [(ROW_ID0 + i, r) for i, r in enumerate(ROWS) if r[0] == g]
            if not rows: continue
            pt = {'gameplay': before_category('Controls_'), 'controller': before_category('MouseKeyboard_'),
                  'display': after_row('SETTINGS_BRIGHTNESS'), 'video': after_row('SETTINGS_FOG')}[g]
            points.append((pt, s.ctor_code(g, groups[g], rows)))
        # the game's rows that the mod's take the place of: no longer added
        replaced = [r[4]['replace'] for r in ROWS if 'replace' in r[4]]
        for var, tag in replaced:
            p0, p1 = row_span(tag); A = Asm(); A.jump_orig(p1); points.append((p0,) + A.built())
        # a row placed below one of the game's: the rows below it move down one (the index variable of the next one)
        # (in the order of the page: a row placed below one of the game's moves the next one, and a row placed below that
        # one moves the row after it from there, e.g. Window Mode below Display Mode, then TAA Sharpness below Anti-Aliasing)
        after = [r for r in ROWS if 'after' in r[4]]
        ordered = []
        while after:
            first = next(r for r in after if not any(o[4]['after'][1] == r[4]['after'][0] for o in after if o is not r))
            ordered.append(first); after.remove(first)
        for r in ordered:
            if 'after' in r[4]:
                var, nxt = r[4]['after']; A = Asm()
                A.op('getlocal0'); A.op('getlocal0'); A.op('getproperty', H[var]); A.op('pushbyte', 2); A.op('add'); A.op('setproperty', H[nxt])
                points.append((before_category('Video_'), A.build()))
        # the pause menu's Options (in a game): an 8th category after EXIT TO MAIN MENU, MULTIPLAYER, which opens the mod's
        # Multiplayer screen (teleport to a friend, Chaos Squad, back to single player):
        #   AddCategory('MainMenu_', Localize('SOR_PAUSE_MULTIPLAYER'), 7, category_list_animator_exit, null)
        #   _categoryLists[7] = category_list_animator_exit       (a stand-in: nothing is shown for it)
        # (Off: multiplayer has its own tab in the pause menu now, build_pauseshell / build_mppage. MENUPATCH_PAUSEMP=1 brings
        # the category back.)
        pause = any(a.mn(n) == 'HandleMainMenuClicked' for t, n, m in s.P.inst[ci]['traits'][3]) and os.environ.get('MENUPATCH_PAUSEMP') == '1'
        if pause:
            k = at_string('TITLE_EXIT_TO_MAIN_MENU'); j = call_after(k, 'AddCategory')
            addcat = ins[j][2][0]; loc = next(x for x in ins[k - 3:k] if x[1] == 0x5d)        # findpropstrict Localize
            locp = next(x for x in ins[k:j] if x[1] == 0x46)                                 # callproperty Localize
            anim = [x for x in ins[k:j] if x[1] == 0x66][-1][2][0]
            A = Asm(); A.op('getlocal0'); A.op('pushstring', s.string('MainMenu_'))
            A.op('findpropstrict', loc[2][0]); A.op('pushstring', s.string('SOR_PAUSE_MULTIPLAYER')); A.op('callproperty', locp[2][0], 1)
            A.op('pushbyte', 7); A.op('getlocal0'); A.op('getproperty', anim); A.op('pushnull'); A.op('callpropvoid', addcat, 5)
            points.append((ins[j][0] + ins[j][3], A.build()))
            ip = next(x for x in ins if x[1] == 0x68 and a.mn(x[2][0]) == '_categoryLists')
            setrt = next(x[2][0] for x in ins if x[1] == 0x61 and a.mn(x[2][0]) == '[runtime]')
            B = Asm(); B.op('dup'); B.op('pushbyte', 7); B.op('getlocal0'); B.op('getproperty', anim); B.op('setproperty', setrt)
            points.append((ip[0], B.build()))
        points = merge_points(points)
        s.patch_body(ctor, points, extra_stack=max(len(r[3] or []) for r in ROWS) + 8, extra_locals=3)
        if pause:
            # HandleMainMenuClicked (A or a click on a category with no rows): the 8th opens the Multiplayer screen
            #   if (categories_list.selectedIndex == 7) { ExternalInterface.call('localize', 'SOR_OPEN_MULTIPLAYER'); return; }
            mh = s.method_of(ci, 'HandleMainMenuClicked'); hi = instrs(a, s.code(mh))
            k = next(i for i in range(len(hi) - 1) if hi[i][1] == 0xd0 and hi[i + 1][1] == 0x66 and a.mn(hi[i + 1][2][0]) == 'categories_list')
            cl = hi[k + 1][2][0]; si = hi[k + 2][2][0]
            #   (and from then on, each frame: SorPausePoll, below)
            C = Asm(); C.op('getlocal0'); C.op('getproperty', cl); C.op('getproperty', si); C.op('pushbyte', 7); C.op('ifne', 'skip')
            C.op('getlocal0'); C.op('getlex', s.harvest_any('getlex', 'Event')); C.op('getproperty', s.harvest_any('getproperty', 'ENTER_FRAME'))
            C.op('getlocal0'); C.op('getproperty', s.qname('SorPausePoll')); C.op('callpropvoid', s.harvest_any('callpropvoid', 'addEventListener'), 2)
            C.op('getlex', H['ExternalInterface']); C.op('pushstring', s.string('localize')); C.op('pushstring', s.string('SOR_OPEN_MULTIPLAYER'))
            C.op('callpropvoid', H['call'], 2); C.op('returnvoid'); C.label('skip')
            s.patch_body(mh, [(hi[k][0], C.build())], extra_stack=4)
            # SorPausePoll(e): the Multiplayer screen's BACK TO SINGLE PLAYER / START CHAOS SQUAD leave the game the game's
            # own way, as EXIT TO MAIN MENU does once confirmed (a friend's game is left properly):
            #   if (ExternalInterface.call('localize', 'SOR_PAUSE_POLL') == 'x')
            #       ExternalInterface.call(managerReference + ':option_pressed', EXIT_TO_MAIN_MENU_ID, 1);
            pm = s.new_method('SorPausePoll', 1, 2, s.P.bodies[m_thr])
            D = Asm(); D.op('getlocal0'); D.op('pushscope')
            D.op('getlex', H['ExternalInterface']); D.op('pushstring', s.string('localize')); D.op('pushstring', s.string('SOR_PAUSE_POLL'))
            D.op('callproperty', H['call'], 2); D.op('pushstring', s.string('x')); D.op('ifne', 'out')
            D.op('getlex', H['ExternalInterface']); D.op('getlex', s.harvest_any('getlex', 'managerReference')); D.op('pushstring', s.string(':option_pressed')); D.op('add')
            D.op('getlex', s.harvest_any('getlex', 'EXIT_TO_MAIN_MENU_ID')); D.op('pushbyte', 1); D.op('callpropvoid', H['call'], 3)
            D.label('out'); D.op('returnvoid')
            s.set_body(pm, D.build(), 5)
            # ButtonA on the categories: the 8th goes to HandleMainMenuClicked too (it has no rows to select)
            bi = instrs(a, s.code(m_a))
            k = next(i for i in range(len(bi) - 2) if bi[i][1] == 0xd0 and bi[i + 1][1] == 0x66 and a.mn(bi[i + 1][2][0]) == 'categories_list'
                     and bi[i + 2][1] == 0x66 and a.mn(bi[i + 2][2][0]) == 'selectedIndex')
            hm = next(x[2][0] for x in bi if x[1] == 0x4f and a.mn(x[2][0]) == 'HandleMainMenuClicked')
            D = Asm(); D.op('getlocal0'); D.op('getproperty', cl); D.op('getproperty', si); D.op('pushbyte', 7); D.op('ifne', 'skip')
            D.op('getlocal0'); D.op('callpropvoid', hm, 0); D.op('returnvoid'); D.label('skip')
            s.patch_body(m_a, [(bi[k][0], D.build())], extra_stack=2)
        # SetOptionsInfo: the game's data for the replaced rows is skipped (it would overwrite the mod's rows)
        oc = s.code(m_opt); oi = instrs(a, oc)
        sw = [x for x in oi if x[1] == 0x1b]; assert len(sw) == 1, 'SetOptionsInfo: expected one switch'
        at, c, ops, ln = sw[0]; cases = sorted(set(at + o for o in [ops[0]] + ops[2:]))
        opoints = []
        for var, tag in replaced:
            ref = next(x[0] for x in oi if x[1] == 0x66 and a.mn(x[2][0]) == var)
            start = max(t for t in cases if t <= ref); nxt = min([t for t in cases if t > start] + [at])
            brk = [x for x in oi if start <= x[0] < nxt and x[1] == 0x10 and x[0] + x[3] + x[2][0] >= nxt]   # the case's break
            assert brk, 'SetOptionsInfo: no break for %s' % var
            # (the case is reached by a backward branch from the switch: AVM2 wants a label there, so the skip goes after it)
            lab = next((x for x in oi if x[0] == start and x[1] == 0x09), None)
            if lab: start += lab[3]
            A = Asm(); A.jump_orig(brk[-1][0] + brk[-1][3] + brk[-1][2][0]); opoints.append((start,) + A.built())
        if opoints and 'optskip' not in _NO: s.patch_body(m_opt, merge_points(opoints), extra_stack=0)
        if 'dpad' not in _NO: s.dpad(m_dpad)
        # CleanUp(), when the menu has closed: ExternalInterface.call('localize', 'SOR_CLOSED'). Changes that resize the
        # picture (resolution, render scale, window mode) are made then, not while the menu is open.
        mc = s.method_of(ci, 'CleanUp'); cins = instrs(a, s.code(mc))
        ps = next(i for i in cins if i[1] == 0x30)          # after the method's pushscope
        A = Asm(); A.op('getlex', H['ExternalInterface']); A.op('pushstring', s.string('localize'))
        A.op('pushstring', s.string('SOR_CLOSED')); A.op('callpropvoid', H['call'], 2)
        s.patch_body(mc, [(ps[0] + ps[3], A.build())], extra_stack=3)

    # ---- D-pad left / right on a row changes its value straight away (the game wants A first, then left / right):
    # in DPad(x, y), when the rows have the focus (INPUT_MODE_TABLETS):
    #   if (x != 0 && y == 0) { var d = _categoryLists[i].propertyList.GetSelectedData();
    #       if (d != null && d.widgetClass != null) { _categoryLists[i].ChangeSelectedWidget(x, 0); RefreshButtonHints(); return; } }
    def dpad(s, m):
        a = s.a; H = s.H; ins = instrs(a, s.code(m)); loc = s.P.bodies[m]['locals']
        k = next(j for j in range(1, len(ins)) if ins[j][1] == 0x14 and ins[j - 1][1] == 0x66 and a.mn(ins[j - 1][2][0]) == 'INPUT_MODE_TABLETS')
        pt = ins[k][0] + ins[k][3]
        A = Asm()
        A.op('getscopeobject', 1); A.op('getslot', 1); A.op('pushbyte', 0); A.op('ifeq', 'skip')
        A.op('getscopeobject', 1); A.op('getslot', 2); A.op('pushbyte', 0); A.op('ifne', 'skip')
        def lst():
            A.op('getlocal0'); A.op('getproperty', H['_categoryLists']); A.op('getlocal0'); A.op('getproperty', H['_categoryListsCurrentIndex']); A.op('getproperty', H['rt'])
        lst(); A.op('getproperty', H['propertyList']); A.op('callproperty', H['GetSelectedData'], 0); A.op('setlocal', loc)
        A.op('getlocal', loc); A.op('pushnull'); A.op('ifeq', 'skip')
        A.op('getlocal', loc); A.op('getproperty', H['widgetClass']); A.op('pushnull'); A.op('ifeq', 'skip')
        lst(); A.op('getscopeobject', 1); A.op('getslot', 1); A.op('pushbyte', 0); A.op('callpropvoid', H['ChangeSelectedWidget'], 2)
        A.op('getlocal0'); A.op('callpropvoid', H['RefreshButtonHints'], 0)
        A.op('returnvoid')
        A.label('skip')
        s.patch_body(m, [(pt, A.build())], extra_stack=4, extra_locals=1)

    # ---- code for one group of rows, run in the constructor
    def ctor_code(s, g, grp, rows):
        H = s.H; A = Asm(); listvar, basevar = grp
        base = s.qname(basevar)
        # optionsData[basevar] = optionsData.categoryData[currentDataCategoryIndex].propertiesData.length
        A.op('getlocal0'); A.op('getproperty', H['optionsData'])
        s.row_list(A); A.op('getproperty', H['length'])
        A.op('setproperty', base)
        k = 0
        for rid, (_, key, title, values, opt) in rows:
            # where the row goes: the replaced row's index, just below a row of the game's, or after the page's rows
            if 'replace' in opt:   push = lambda A, v=opt['replace'][0]: (A.op('getlocal0'), A.op('getproperty', H[v]))
            elif 'after' in opt:   push = lambda A, v=opt['after'][0]: (A.op('getlocal0'), A.op('getproperty', H[v]), A.op('pushbyte', 1), A.op('add'))
            else:                  push = lambda A, kk=k: s.row_index(A, base, kk); k += 1
            slider = opt.get('slider', False)
            cb = s.callback(listvar, push, rid, slider)
            # AddProperty(title, index, this.SorRowN, OptionsArrowSelectionWidget / SliderWidget)
            A.op('getlocal0'); A.op('pushstring', s.string(title))
            push(A)
            A.op('getlocal0'); A.op('getproperty', cb)
            A.op('getlex', H['SliderWidget'] if slider else H['OptionsArrowSelectionWidget'])
            A.op('callpropvoid', H['AddProperty'], 4)
            if not slider:
                # propertiesData[index].valuesData = [{label: ...}, ...]   (the widgets show .label)
                s.row_list(A); push(A); A.op('getproperty', H['rt'])
                if values is not None:
                    for label in values:
                        A.op('pushstring', s.string('label')); A.op('pushstring', s.string(label)); A.op('newobject', 1)
                    A.op('newarray', len(values))
                else:
                    # var a = []; for (var n = 0; n < 64; n++) { var t:String = call('localize', 'SOR_LIST_<id>_' + n); if (t == '') break; a.push({label: t}) }
                    Ra, Rn, Rs = s.ctor_locals, s.ctor_locals + 1, s.ctor_locals + 2
                    loop, done = 'loop%d' % rid, 'done%d' % rid
                    A.op('newarray', 0); A.op('setlocal', Ra)
                    A.op('pushbyte', 0); A.op('setlocal', Rn)
                    A.label(loop); A.op('label')
                    A.op('getlocal', Rn); A.op('pushbyte', 64); A.op('ifge', done)
                    A.op('getlex', H['ExternalInterface']); A.op('pushstring', s.string('localize'))
                    A.op('pushstring', s.string('SOR_LIST_%d_' % rid)); A.op('getlocal', Rn); A.op('add')
                    A.op('callproperty', H['call'], 2); A.op('coerce_s'); A.op('setlocal', Rs)
                    A.op('getlocal', Rs); A.op('pushstring', s.string('')); A.op('ifstricteq', done)
                    A.op('getlocal', Ra); A.op('pushstring', s.string('label')); A.op('getlocal', Rs); A.op('newobject', 1)
                    A.op('callpropvoid', H['push'], 1)
                    A.op('inclocal_i', Rn); A.op('jump', loop)
                    A.label(done); A.op('getlocal', Ra)
                A.op('setproperty', H['valuesData'])
            # propertiesData[index].valueIndex = int(ExternalInterface.call('localize', 'SOR_GET_<id>'))   (a slider: / 10, its notch)
            s.row_list(A); push(A); A.op('getproperty', H['rt'])
            A.op('getlex', H['ExternalInterface']); A.op('pushstring', s.string('localize'))
            A.op('pushstring', s.string('SOR_GET_%d' % rid))
            A.op('callproperty', H['call'], 2)
            A.op('convert_i')
            if slider: A.op('convert_d'); A.op('pushbyte', 10); A.op('divide')
            A.op('setproperty', H['valueIndex'])
        return A.build()

    def row_list(s, A):
        """push optionsData.categoryData[currentDataCategoryIndex].propertiesData"""
        H = s.H
        A.op('getlocal0'); A.op('getproperty', H['optionsData']); A.op('getproperty', H['categoryData'])
        A.op('getlocal0'); A.op('getproperty', H['currentDataCategoryIndex']); A.op('getproperty', H['rt'])
        A.op('getproperty', H['propertiesData'])

    def row_index(s, A, base, k):
        A.op('getlocal0'); A.op('getproperty', s.H['optionsData']); A.op('getproperty', base)
        A.op('pushbyte', k); A.op('add')

    # ---- one change callback: a new method on OptionsMenu
    def callback(s, listvar, push, rid, slider=False):
        H = s.H; A = Asm()
        A.op('getlocal0'); A.op('pushscope')
        # var w = this.<list>.Widgets[index] as OptionsArrowSelectionWidget (SliderWidget)
        A.op('getlocal0'); A.op('getproperty', H[listvar])
        A.op('getproperty', H['Widgets'])
        push(A); A.op('getproperty', H['rt'])
        A.op('getlex', H['SliderWidget'] if slider else H['OptionsArrowSelectionWidget']); A.op('astypelate')
        A.op('coerce', H['coerceSlider'] if slider else H['coerce']); A.op('setlocal1')
        A.op('getlocal1'); A.op('pushnull'); A.op('ifstricteq', 'end')
        if slider:      # var v:int = Math.round(w.GetProgress() * 10)
            A.op('getlex', H['Math']); A.op('getlocal1'); A.op('callproperty', H['GetProgress'], 0); A.op('pushbyte', 10); A.op('multiply')
            A.op('callproperty', H['round'], 1); A.op('convert_i'); A.op('setlocal2')
        else:           # var v:int = w.GetCurrentSelectionIndex()
            A.op('getlocal1'); A.op('callproperty', H['GetCurrentSelectionIndex'], 0); A.op('convert_i'); A.op('setlocal2')
        # ExternalInterface.call('localize', 'SOR_SET_<id>_' + v)
        A.op('getlex', H['ExternalInterface']); A.op('pushstring', s.string('localize'))
        A.op('pushstring', s.string('SOR_SET_%d_' % rid)); A.op('getlocal2'); A.op('add')
        A.op('callpropvoid', H['call'], 2)
        A.label('end'); A.op('returnvoid')
        code = A.build()
        name = 'SorRow%d' % rid
        mi = s.P.methods[1] + len(s.new_methods)
        s.new_methods.append(u30b(0) + u30b(0) + u30b(s.string(name)) + bytes([0]))
        s.new_bodies.append(u30b(mi) + u30b(6) + u30b(3) + u30b(s.cb_scope[0]) + u30b(s.cb_scope[1])
                            + u30b(len(code)) + code + u30b(0) + u30b(0))
        tname = s.qname(name)
        s.class_traits[s.ci].append(u30b(tname) + bytes([0x01]) + u30b(0) + u30b(mi))
        return tname

    # ---- insert code into a method body, fixing branches that cross the insertion
    def patch_body(s, m, points, extra_stack, extra_locals=0):
        """Insert code at the given offsets: (offset, code) or (offset, code, [(where in code, original target)]) for
        code that jumps back into the method. Only the inserted code and the branch operands that change are written:
        the rest of the method stays as it is."""
        points = [(p[0], p[1], p[2] if len(p) > 2 else []) for p in points]
        assert len(set(p for p, c, f in points)) == len(points), 'two insertions at one offset'
        b = s.P.bodies[m]; code = s.code(m); ins = instrs(s.a, code)
        if b['ex']:
            raise SystemExit('method has exception handlers')
        def moved(x):          # a branch to x: code inserted at x runs first
            return x + sum(len(c) for p, c, f in points if p < x)
        def new_at(x):         # an instruction at x moves after code inserted at x
            return x + sum(len(c) for p, c, f in points if p <= x)
        co = b['code_off']
        for at, c, ops, ln in ins:
            if 0x0c <= c <= 0x1a:
                tgt = at + ln + ops[0]
                d = moved(tgt) - (new_at(at) + ln)
                if d != ops[0]: s.edits.append((co + at + 1, 3, s24b(d)))
            elif c == 0x1b:
                pos = at + 1
                for j, off in enumerate([ops[0]] + ops[2:]):
                    d = moved(at + off) - new_at(at)
                    if d != off: s.edits.append((co + pos, 3, s24b(d)))
                    pos += 3
                    if j == 0: pos += len(u30b(ops[1]))
        for p, c, fix in points:
            c = bytearray(c); start = moved(p)
            for where, tgt in fix:
                c[where:where + 3] = s24b(moved(tgt) - (start + where + 3))
            s.edits.append((co + p, 0, bytes(c)))
        new_len = b['code_len'] + sum(len(c) for p, c, f in points)
        s.edits.append((b['hdr'], b['code_off'] - b['hdr'],
                        u30b(b['max_stack'] + extra_stack) + u30b(b['locals'] + extra_locals) + u30b(b['isd'])
                        + u30b(b['msd']) + u30b(new_len)))

    def finish(s):
        P = s.P; E = s.edits
        def grow(pool, items):
            off, n, end = pool
            old = u30b(n); new = u30b(max(n, 1) + len(items))
            E.append((off, len(old), new))
            E.append((end, 0, b''.join(items)))
        # methods and bodies first take their indices (callbacks were built in build())
        for ci, traits in s.class_traits.items():
            tr0, tr1, tn, _ = P.inst[ci]['traits']
            E.append((tr0, len(u30b(tn)), u30b(tn + len(traits))))
            E.append((tr1, 0, b''.join(traits)))
        grow(P.methods, s.new_methods)
        grow(P.bodies_hdr, s.new_bodies)
        grow(P.nss, [b for _, b in s.new_nss])
        grow(P.mns, [b for _, b in s.new_mns])
        grow(P.strs, [b for _, b in s.new_strs])
        E.sort(key=lambda e: (e[0], e[1]))
        for (o1, l1, _), (o2, l2, _) in zip(E, E[1:]):
            assert o1 + l1 <= o2 and (o1, l1) != (o2, l2), 'overlapping edits'
        # to file offsets, plus the tag length and the file length
        delta = sum(len(n) - l for _, l, n in E)
        F = [(s.abc0 + o, l, n) for o, l, n in E]
        F.append((s.tag_len_off, 4, struct.pack('<I', s.tag_len + delta)))
        F.append((4, 4, struct.pack('<I', len(s.data) + delta)))
        F += getattr(s, 'file_extra', [])
        F.sort(key=lambda e: e[0])
        s.file_edits = F
        return F

def move_placed(data, name, dx, dy):
    """File edits moving every PlaceObject2/3 of the instance <name> by (dx, dy) pixels (in its parent's space). The
    matrix keeps its field sizes (the new translation must fit them), so the tag keeps its length."""
    class Bits:
        def __init__(b, d, p): b.d = d; b.p = p * 8
        def u(b, n):
            v = 0
            for _ in range(n): v = (v << 1) | ((b.d[b.p >> 3] >> (7 - (b.p & 7))) & 1); b.p += 1
            return v
        def sg(b, n):
            v = b.u(n)
            return v - (1 << n) if n and v & (1 << (n - 1)) else v
    edits = []
    def walk(p, end):
        while p < end:
            code, = struct.unpack_from('<H', data, p); p += 2
            t, n = code >> 6, code & 0x3f
            if n == 0x3f: n, = struct.unpack_from('<I', data, p); p += 4
            if t == 39: walk(p + 4, p + n)
            elif t in (26, 70):
                fl = data[p]; q = p + (2 if t == 70 else 1)
                fl2 = data[p + 1] if t == 70 else 0
                q += 2
                if t == 70 and fl2 & 8: q = data.index(b'\0', q) + 1
                if fl & 2: q += 2
                if fl & 4:
                    mo = q; b = Bits(data, q)
                    if b.u(1): k = b.u(5); b.u(k); b.u(k)
                    if b.u(1): k = b.u(5); b.u(k); b.u(k)
                    tp = b.p; k = b.u(5); tx = b.sg(k); ty = b.sg(k); b.p = (b.p + 7) & ~7; q = b.p // 8
                    if fl & 8:
                        c = Bits(data, q); ha = c.u(1); hm = c.u(1); k2 = c.u(4)
                        for _ in range((4 if hm else 0) + (4 if ha else 0)): c.u(k2)
                        q = ((c.p + 7) & ~7) // 8
                    if fl & 16: q += 2
                    if fl & 32:
                        e = data.index(b'\0', q)
                        if data[q:e].decode('latin1') == name:
                            nx, ny = tx + round(dx * 20), ty + round(dy * 20)
                            assert -(1 << (k - 1)) <= nx < (1 << (k - 1)) and -(1 << (k - 1)) <= ny < (1 << (k - 1)), 'translation too big'
                            out = bytearray(data[mo:q]); bit = tp - mo * 8 + 5
                            for v in (nx, ny):
                                v &= (1 << k) - 1
                                for i in range(k):
                                    bi = bit + i; m = 0x80 >> (bi & 7)
                                    out[bi >> 3] = (out[bi >> 3] | m) if (v >> (k - 1 - i)) & 1 else (out[bi >> 3] & ~m)
                                bit += k
                            edits.append((mo, q - mo, bytes(out)))
            p += n
    sig = data[:3]
    assert sig in (b'FWS', b'GFX'), 'compressed movie'
    k = data[8] >> 3; walk(8 + (5 + 4 * k + 7) // 8 + 4, len(data))
    return edits

def merge_points(points):
    """Insertions at the same offset become one (in the order given), with their jump fixes moved along."""
    out = {}
    for p in points:
        off, code, fix = p[0], p[1], (p[2] if len(p) > 2 else [])
        if off in out:
            c0, f0 = out[off]; out[off] = (c0 + code, f0 + [(w + len(c0), t) for w, t in fix])
        else: out[off] = (code, list(fix))
    return sorted((o, c, f) for o, (c, f) in out.items())

def apply(data, edits):
    out = bytearray(); cur = 0
    for o, l, n in sorted(edits, key=lambda e: e[0]):
        out += data[cur:o] + n; cur = o + l
    out += data[cur:]
    return bytes(out)

def make(path, wheel_only=False, title=False, pois=False, hud=False, vanity=False, map_=False, shell=False, mppage=False, radar=False):
    data = open(path, 'rb').read()
    p = Patch(data).build_radar() if radar else Patch(data).build_mppage() if mppage else Patch(data).build_pauseshell() if shell else Patch(data).build_map() if map_ else Patch(data).build_vanity() if vanity else Patch(data).build_hud() if hud else Patch(data).build_pois() if pois else Patch(data).build_title() if title else Patch(data).build(wheel_only)
    edits = p.finish()
    new = apply(data, edits)
    # check: the result parses and the new code disassembles cleanly
    for t, body in abcdump.swf_tags(new):
        if t == 82:
            e = body.index(b'\0', 4); a = abcdump.ABC(body[e + 1:])
            for mi in range(len(a.methods) - len(p.new_methods), len(a.methods)):
                lines = abcdump.disasm(a, a.methods[mi]['body'])
                assert not any('???' in l for l in lines)
    assert struct.unpack_from('<I', new, 4)[0] == len(new)
    return data, edits, new

def cbytes(b):
    return ', '.join('0x%02x' % x for x in b)

def main():
    pause, lobby, out = sys.argv[1:4]
    root = sys.argv[4] if len(sys.argv) > 4 else None      # ui/export/uimanageras3.swf
    title = sys.argv[5] if len(sys.argv) > 5 else None     # ui/export/lobby/title.gfx
    pois = sys.argv[6] if len(sys.argv) > 6 else None      # ui/export/HUD/POIs.gfx
    hud = sys.argv[7] if len(sys.argv) > 7 else None       # ui/export/HUD.gfx
    vanity = sys.argv[8] if len(sys.argv) > 8 else None    # ui/export/fortmenu/Vanity_2.swf
    map_ = sys.argv[9] if len(sys.argv) > 9 else None      # ui/export/pause/Map.gfx
    shell = sys.argv[10] if len(sys.argv) > 10 else None   # ui/export/PauseShell.gfx
    mppage = sys.argv[11] if len(sys.argv) > 11 else None  # ui/export/pause/Multiplayer.gfx
    radar = sys.argv[12] if len(sys.argv) > 12 else None   # ui/export/HUD/Radar.gfx
    lines = ['// Generated by source/tools/menupatch.py from the game\'s own Options menu files. Do not edit.',
             '// Each entry: the file it fits (size, CRC-32) and the edits (offset, bytes removed, bytes inserted).',
             '#pragma once', '#include <stdint.h>', '',
             'struct MenuEdit { uint32_t offset, removed, inserted; const uint8_t* bytes; };',
             'struct MenuPatch { const char* name; uint32_t size, crc, newSize; int edits; const MenuEdit* list; };',
             'struct MenuRow { const char* group; const char* key; const char* title; int values; const char* const* labels; };', '']
    patches = []
    for name, path in (('pause', pause), ('lobby', lobby)) + ((('root', root),) if root else ()) + ((('title', title),) if title else ()) + ((('pois', pois),) if pois else ()) + ((('hud', hud),) if hud else ()) + ((('vanity', vanity),) if vanity else ()) + ((('map', map_),) if map_ else ()) + ((('shell', shell),) if shell else ()) + ((('mppage', mppage),) if mppage else ()) + ((('radar', radar),) if radar else ()):
        data, edits, new = make(path, name == 'root', name == 'title', name == 'pois', name == 'hud', name == 'vanity', name == 'map', name == 'shell', name == 'mppage', name == 'radar')
        for i, (o, l, n) in enumerate(edits):
            lines.append('static const uint8_t k_%s_%d[] = { %s };' % (name, i, cbytes(n) or '0'))
        lines.append('static const MenuEdit k_%s_edits[] = {' % name)
        for i, (o, l, n) in enumerate(edits):
            lines.append('    { %d, %d, %d, k_%s_%d },' % (o, l, len(n), name, i))
        lines.append('};')
        patches.append('    { "%s", %d, 0x%08x, %d, %d, k_%s_edits },' % (
            name, len(data), zlib.crc32(data), len(new), len(edits), name))
        if os.environ.get('MENUPATCH_KEEP'):
            open(os.environ['MENUPATCH_KEEP'] + '/%s_options.gfx' % name, 'wb').write(new)
    lines.append('static const MenuPatch k_menuPatches[] = {'); lines += patches; lines.append('};')
    lines.append('constexpr int kMenuRowId0 = %d;' % ROW_ID0)
    for i, (g, key, title, values, opt) in enumerate(ROWS):
        if values: lines.append('static const char* const k_row%d[] = { %s };' % (i, ', '.join('"%s"' % v for v in values)))
    lines.append('static const MenuRow k_menuRows[] = {')
    for i, (g, key, title, values, opt) in enumerate(ROWS):
        lines.append('    { "%s", "%s", "%s", %d, %s },' % (g, key, title, len(values) if values else 0, 'k_row%d' % i if values else 'nullptr'))
    lines.append('};')
    lines.append('constexpr int kMenuRows = %d;' % len(ROWS))
    open(out, 'w').write('\n'.join(lines) + '\n')
    print('wrote', out)

if __name__ == '__main__':
    main()
