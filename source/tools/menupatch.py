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
(HUD/POIs.gfx), the HUD (HUD.gfx), the character creator (fortmenu/Vanity_2.swf) and the pause menu's map
(pause/Map.gfx: the other players, live, with their names). The pause menu's Options also get a MULTIPLAYER page.

Usage: menupatch.py pause_options.gfx lobby_options.gfx out.h [uimanageras3.swf title.gfx POIs.gfx HUD.gfx
       Vanity_2.swf Map.gfx]
"""
import struct, sys, zlib, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import abcdump

# ------------------------------------------------------------------ the rows
# (key, title, [value labels]). The key names the setting in menu.cpp.
# Row ids are 100 + position in ROWS, the same in both files.
def pct(a, b, s): return ['Off'] + ['%d%%' % v for v in range(a, b + 1, s)]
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
    ('nomblur',    'Motion Blur Off Everywhere (Restart)', ['Off', 'On']),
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
    ('splitown',   "Split Screen: Players' Own Saves", ['Off', 'On']),
]
ROWS_CONTROLLER = [  # Controller page, after the game's rows
    ('gyro',       'Gyro Aiming',              ['Off', 'Always On', 'While Aiming (Left Trigger)']),
    ('gyrosens',   'Gyro Sensitivity',         ['%d%%' % v for v in (50, 75, 100, 125, 150, 175, 200, 250, 300, 350, 400, 500, 600, 800)]),
    ('gyrovert',   'Gyro Vertical Sensitivity', ['%d%%' % v for v in range(50, 151, 10)]),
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
    ('aa',         'Anti-Aliasing',            ['Off', 'FXAA', 'SMAA', 'TAA'], {'replace': ('VIDEO_ANTI_ALIASING_INDEX', 'SETTINGS_ANTI_ALIASING')}),
    ('taasharp',   'TAA Sharpness',            ['Off'] + [str(v) for v in range(10, 101, 10)], {'after': ('VIDEO_ANTI_ALIASING_INDEX', 'VIDEO_VSYNC_INDEX'), 'slider': True}),
    ('monitor',    'Monitor',                  None),
    ('renderscale', 'Render Scale',            ['50%', '67%', '75%', '85%', '100%', '125%', '150%', '200%']),
    ('windowmode', 'Window Mode',              ['Use Display Mode', 'Borderless Fullscreen', 'Window']),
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
        s.new_strs = []; s.new_mns = []; s.new_methods = []; s.new_bodies = []

    # constant pool additions (indices continue after the existing ones)
    def string(s, text):
        base = max(s.P.strs[1], 1)
        b = text.encode('utf8')
        for i, (t, _) in enumerate(s.new_strs):
            if t == b: return base + i
        s.new_strs.append((b, u30b(len(b)) + b)); return base + len(s.new_strs) - 1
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
        # (the game's "SMAA 2x", its temporal anti-aliasing, is shown as "TAA (SMAA 2x)")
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
        # CheckAnalogInput: SorAllies() first
        ii = instrs(a, s.code(mca)); ps = next(x for x in ii if x[1] == 0x30)
        B = Asm(); B.op('getlocal0'); B.op('callpropvoid', Q('SorAllies'), 0)
        s.patch_body(mca, [(ps[0] + ps[3], B.build())], 1)
        # PlacePlayerIcon(i, at, heading): the game's heading for this PC's player, told to the mod (developer builds log it)
        ii = instrs(a, s.code(mpp)); ps = next(x for x in ii if x[1] == 0x30)
        C = Asm(); C.op('getlex', H['EI']); C.op('pushstring', s.string('localize')); C.op('pushstring', s.string('SOR_MAPDBG|')); C.op('getlocal', 3); C.op('add')
        C.op('callpropvoid', H['call'], 2)
        s.patch_body(mpp, [(ps[0] + ps[3], C.build())], 4)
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
        for nm in ('VIDEO_DISPLAY_RESOLUTION_INDEX', 'VIDEO_ANTI_ALIASING_INDEX', 'VIDEO_VSYNC_INDEX', 'VIDEO_ADVANCED_FRAMERATE_THROTTLE_INDEX'):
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
        for r in ROWS:
            if 'after' in r[4]:
                var, nxt = r[4]['after']; A = Asm()
                A.op('getlocal0'); A.op('getlocal0'); A.op('getproperty', H[var]); A.op('pushbyte', 2); A.op('add'); A.op('setproperty', H[nxt])
                points.append((before_category('Video_'), A.build()))
        # the pause menu's Options (in a game): an 8th category after EXIT TO MAIN MENU, MULTIPLAYER, which opens the mod's
        # Multiplayer screen (teleport to a friend, Chaos Squad, back to single player):
        #   AddCategory('MainMenu_', Localize('SOR_PAUSE_MULTIPLAYER'), 7, category_list_animator_exit, null)
        #   _categoryLists[7] = category_list_animator_exit       (a stand-in: nothing is shown for it)
        pause = any(a.mn(n) == 'HandleMainMenuClicked' for t, n, m in s.P.inst[ci]['traits'][3]) and 'pausemp' not in _NO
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
        F.sort(key=lambda e: e[0])
        s.file_edits = F
        return F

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

def make(path, wheel_only=False, title=False, pois=False, hud=False, vanity=False, map_=False):
    data = open(path, 'rb').read()
    p = Patch(data).build_map() if map_ else Patch(data).build_vanity() if vanity else Patch(data).build_hud() if hud else Patch(data).build_pois() if pois else Patch(data).build_title() if title else Patch(data).build(wheel_only)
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
    lines = ['// Generated by source/tools/menupatch.py from the game\'s own Options menu files. Do not edit.',
             '// Each entry: the file it fits (size, CRC-32) and the edits (offset, bytes removed, bytes inserted).',
             '#pragma once', '#include <stdint.h>', '',
             'struct MenuEdit { uint32_t offset, removed, inserted; const uint8_t* bytes; };',
             'struct MenuPatch { const char* name; uint32_t size, crc, newSize; int edits; const MenuEdit* list; };',
             'struct MenuRow { const char* group; const char* key; const char* title; int values; const char* const* labels; };', '']
    patches = []
    for name, path in (('pause', pause), ('lobby', lobby)) + ((('root', root),) if root else ()) + ((('title', title),) if title else ()) + ((('pois', pois),) if pois else ()) + ((('hud', hud),) if hud else ()) + ((('vanity', vanity),) if vanity else ()) + ((('map', map_),) if map_ else ()):
        data, edits, new = make(path, name == 'root', name == 'title', name == 'pois', name == 'hud', name == 'vanity', name == 'map')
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
