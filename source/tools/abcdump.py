#!/usr/bin/env python3
"""abcdump.py - list the ActionScript 3 code inside a SWF or Scaleform GFX file.

Usage: abcdump.py file.gfx [class-filter]

Prints every class with its fields and methods, and each method's bytecode
with names resolved, so you can see how a menu works without a decompiler.
Only reads the file; it never changes it.
"""
import struct, sys, zlib

# ---------------------------------------------------------------- SWF tags
def swf_tags(data):
    sig = data[:3]
    if sig in (b'CWS', b'CFX'):
        data = data[:8] + zlib.decompress(data[8:])
    elif sig not in (b'FWS', b'GFX'):
        raise SystemExit('not a SWF/GFX file')
    nbits = data[8] >> 3
    p = 8 + (5 + 4 * nbits + 7) // 8 + 4
    while p + 2 <= len(data):
        code, = struct.unpack_from('<H', data, p); p += 2
        t, n = code >> 6, code & 0x3f
        if n == 0x3f:
            n, = struct.unpack_from('<I', data, p); p += 4
        yield t, data[p:p + n]
        p += n
        if t == 0:
            break

# ---------------------------------------------------------------- ABC reader
class R:
    def __init__(s, b, p=0): s.b, s.p = b, p
    def u8(s): v = s.b[s.p]; s.p += 1; return v
    def u16(s): v, = struct.unpack_from('<H', s.b, s.p); s.p += 2; return v
    def s24(s):
        v = s.b[s.p] | s.b[s.p + 1] << 8 | s.b[s.p + 2] << 16; s.p += 3
        return v - (1 << 24) if v & 0x800000 else v
    def u30(s):
        v = sh = 0
        for _ in range(5):
            c = s.u8(); v |= (c & 0x7f) << sh; sh += 7
            if not c & 0x80: break
        return v
    def s32(s):
        v = s.u30()
        return v - (1 << 32) if v & 0x80000000 else v
    def d64(s): v, = struct.unpack_from('<d', s.b, s.p); s.p += 8; return v
    def raw(s, n): v = s.b[s.p:s.p + n]; s.p += n; return v

class ABC:
    def __init__(a, b):
        r = R(b); r.u16(); r.u16()
        a.ints = [0] + [r.s32() for _ in range(max(r.u30() - 1, 0))]
        a.uints = [0] + [r.u30() for _ in range(max(r.u30() - 1, 0))]
        a.dbls = [0.0] + [r.d64() for _ in range(max(r.u30() - 1, 0))]
        a.strs = [None] + [r.raw(r.u30()).decode('utf8', 'replace') for _ in range(max(r.u30() - 1, 0))]
        a.nss = [None] + [(r.u8(), r.u30()) for _ in range(max(r.u30() - 1, 0))]
        a.nssets = [None] + [[r.u30() for _ in range(r.u30())] for _ in range(max(r.u30() - 1, 0))]
        a.mns = [None]
        for _ in range(max(r.u30() - 1, 0)):
            k = r.u8()
            if k in (0x07, 0x0D): a.mns.append(('q', r.u30(), r.u30()))
            elif k in (0x0F, 0x10): a.mns.append(('rtq', r.u30()))
            elif k in (0x11, 0x12): a.mns.append(('rtql',))
            elif k in (0x09, 0x0E): a.mns.append(('m', r.u30(), r.u30()))
            elif k in (0x1B, 0x1C): a.mns.append(('ml', r.u30()))
            elif k == 0x1D:
                q = r.u30(); a.mns.append(('t', q, [r.u30() for _ in range(r.u30())]))
            else: raise ValueError('multiname kind %x' % k)
        a.methods = []
        for _ in range(r.u30()):
            pc = r.u30(); ret = r.u30(); pt = [r.u30() for _ in range(pc)]
            name = r.u30(); fl = r.u8()
            if fl & 0x08:
                for _ in range(r.u30()): r.u30(); r.u8()
            if fl & 0x80:
                for _ in range(pc): r.u30()
            a.methods.append(dict(params=pt, ret=ret, name=name, body=None))
        for _ in range(r.u30()):
            r.u30(); n = r.u30(); [r.u30() for _ in range(2 * n)]
        nc = r.u30()
        a.inst = []
        for _ in range(nc):
            nm = r.u30(); sup = r.u30(); fl = r.u8()
            if fl & 0x08: r.u30()
            ifs = [r.u30() for _ in range(r.u30())]
            ii = r.u30()
            a.inst.append(dict(name=nm, sup=sup, iinit=ii, traits=a.traits(r)))
        a.cls = [dict(cinit=r.u30(), traits=a.traits(r)) for _ in range(nc)]
        a.scripts = [dict(init=r.u30(), traits=a.traits(r)) for _ in range(r.u30())]
        for _ in range(r.u30()):
            m = r.u30(); r.u30(); r.u30(); r.u30(); r.u30()
            code = r.raw(r.u30())
            for _ in range(r.u30()): [r.u30() for _ in range(5)]
            a.methods[m]['body'] = code
            a.traits(r)

    def traits(a, r):
        out = []
        for _ in range(r.u30()):
            nm = r.u30(); k = r.u8(); t = k & 0xf
            if t in (0, 6):
                sid = r.u30(); tn = r.u30(); vi = r.u30(); vk = r.u8() if vi else 0
                out.append(('var' if t == 0 else 'const', nm, tn, vi, vk))
            elif t in (1, 2, 3):
                r.u30(); m = r.u30()
                out.append((('method', 'get', 'set')[t - 1], nm, m))
            elif t in (4, 5):
                r.u30(); out.append(('class' if t == 4 else 'function', nm, r.u30()))
            if k >> 4 & 4:
                [r.u30() for _ in range(r.u30())]
        return out

    def val(a, vi, vk):
        if not vi: return None
        if vk == 0x01: return repr(a.s(vi))
        if vk == 0x03: return str(a.ints[vi])
        if vk == 0x04: return str(a.uints[vi])
        if vk == 0x06: return str(a.dbls[vi])
        return {0x0a: 'false', 0x0b: 'true', 0x0c: 'null', 0x00: 'undefined'}.get(vk, '?%x' % vk)

    def s(a, i): return a.strs[i] if 0 < i < len(a.strs) else ''
    def ns(a, i):
        return a.s(a.nss[i][1]) if 0 < i < len(a.nss) else ''
    def mn(a, i):
        if not 0 < i < len(a.mns): return '*'
        m = a.mns[i]
        if m[0] in ('q',):
            n = a.ns(m[1]); return (n + '::' if n and m[0] == 'q' and False else '') + a.s(m[2])
        if m[0] == 'rtq': return a.s(m[1])
        if m[0] == 'm': return a.s(m[1])
        if m[0] == 't': return a.mn(m[1]) + '.<' + ','.join(a.mn(x) for x in m[2]) + '>'
        return '[runtime]'

# ---------------------------------------------------------------- opcodes
O = {}
def op(code, name, *args): O[code] = (name, args)
for c, n in [(0x01,'bkpt'),(0x02,'nop'),(0x03,'throw'),(0x07,'dxnslate'),(0x09,'label'),
             (0x1c,'pushwith'),(0x1d,'popscope'),(0x1e,'nextname'),(0x1f,'hasnext'),(0x20,'pushnull'),
             (0x21,'pushundefined'),(0x23,'nextvalue'),(0x26,'pushtrue'),(0x27,'pushfalse'),(0x28,'pushnan'),
             (0x29,'pop'),(0x2a,'dup'),(0x2b,'swap'),(0x30,'pushscope'),(0x47,'returnvoid'),(0x48,'returnvalue'),
             (0x57,'newactivation'),(0x64,'getglobalscope'),(0x70,'convert_s'),(0x71,'esc_xelem'),(0x72,'esc_xattr'),
             (0x73,'convert_i'),(0x74,'convert_u'),(0x75,'convert_d'),(0x76,'convert_b'),(0x77,'convert_o'),
             (0x78,'checkfilter'),(0x81,'coerce_b'),(0x82,'coerce_a'),(0x83,'coerce_i'),(0x84,'coerce_d'),
             (0x85,'coerce_s'),(0x87,'astypelate'),(0x88,'coerce_u'),(0x89,'coerce_o'),(0x90,'negate'),
             (0x91,'increment'),(0x93,'decrement'),(0x95,'typeof'),(0x96,'not'),(0x97,'bitnot'),(0xa0,'add'),
             (0xa1,'subtract'),(0xa2,'multiply'),(0xa3,'divide'),(0xa4,'modulo'),(0xa5,'lshift'),(0xa6,'rshift'),
             (0xa7,'urshift'),(0xa8,'bitand'),(0xa9,'bitor'),(0xaa,'bitxor'),(0xab,'equals'),(0xac,'strictequals'),
             (0xad,'lessthan'),(0xae,'lessequals'),(0xaf,'greaterthan'),(0xb0,'greaterequals'),(0xb1,'instanceof'),
             (0xb3,'istypelate'),(0xb4,'in'),(0xc0,'increment_i'),(0xc1,'decrement_i'),(0xc4,'negate_i'),
             (0xc5,'add_i'),(0xc6,'subtract_i'),(0xc7,'multiply_i'),(0xd0,'getlocal0'),(0xd1,'getlocal1'),
             (0xd2,'getlocal2'),(0xd3,'getlocal3'),(0xd4,'setlocal0'),(0xd5,'setlocal1'),(0xd6,'setlocal2'),
             (0xd7,'setlocal3')] + [(c,'mem%02x'%c) for c in list(range(0x35,0x3f))+[0x50,0x51,0x52]]:
    op(c, n)
for c, n in [(0x04,'getsuper'),(0x05,'setsuper'),(0x59,'getdescendants'),(0x5d,'findpropstrict'),
             (0x5e,'findproperty'),(0x5f,'finddef'),(0x60,'getlex'),(0x61,'setproperty'),(0x66,'getproperty'),
             (0x68,'initproperty'),(0x6a,'deleteproperty'),(0x80,'coerce'),(0x86,'astype'),(0xb2,'istype')]:
    op(c, n, 'mn')
for c, n in [(0x45,'callsuper'),(0x46,'callproperty'),(0x4a,'constructprop'),(0x4c,'callproplex'),
             (0x4e,'callsupervoid'),(0x4f,'callpropvoid')]:
    op(c, n, 'mn', 'u')
for c, n in [(0x08,'kill'),(0x25,'pushshort'),(0x41,'call'),(0x42,'construct'),(0x49,'constructsuper'),
             (0x53,'applytype'),(0x55,'newobject'),(0x56,'newarray'),(0x5a,'newcatch'),(0x62,'getlocal'),
             (0x63,'setlocal'),(0x6c,'getslot'),(0x6d,'setslot'),(0x6e,'getglobalslot'),(0x6f,'setglobalslot'),
             (0x92,'inclocal'),(0x94,'declocal'),(0xc2,'inclocal_i'),(0xc3,'declocal_i'),(0xf0,'debugline')]:
    op(c, n, 'u')
for c in range(0x0c, 0x1b):
    op(c, ['ifnlt','ifnle','ifngt','ifnge','jump','iftrue','iffalse','ifeq','ifne','iflt','ifle','ifgt',
           'ifge','ifstricteq','ifstrictne'][c - 0x0c], 'j')
op(0x24, 'pushbyte', 'b'); op(0x65, 'getscopeobject', 'b')
op(0x2c, 'pushstring', 'str'); op(0x06, 'dxns', 'str'); op(0xf1, 'debugfile', 'str')
op(0x2d, 'pushint', 'int'); op(0x2e, 'pushuint', 'uint'); op(0x2f, 'pushdouble', 'dbl')
op(0x31, 'pushnamespace', 'u'); op(0x32, 'hasnext2', 'u', 'u')
op(0x40, 'newfunction', 'm'); op(0x58, 'newclass', 'u')
op(0x43, 'callmethod', 'u', 'u'); op(0x44, 'callstatic', 'm', 'u')
op(0xef, 'debug', 'b', 'u', 'b', 'u')

def disasm(a, code):
    r = R(code); out = []
    while r.p < len(code):
        at = r.p; c = r.u8()
        if c == 0x1b:
            d = r.s24(); n = r.u30(); cs = [r.s24() for _ in range(n + 1)]
            out.append('%5d lookupswitch default=%d %s' % (at, at + d, [at + x for x in cs])); continue
        if c not in O:
            out.append('%5d ??? %02x' % (at, c)); break
        name, args = O[c]; vals = []
        for t in args:
            if t == 'mn': vals.append(a.mn(r.u30()))
            elif t == 'u': vals.append(str(r.u30()))
            elif t == 'b': vals.append(str(struct.unpack('b', bytes([r.u8()]))[0]))
            elif t == 'j': d = r.s24(); vals.append('-> %d' % (r.p + d))
            elif t == 'str': vals.append(repr(a.s(r.u30())))
            elif t == 'int': vals.append(str(a.ints[r.u30()]))
            elif t == 'uint': vals.append(str(a.uints[r.u30()]))
            elif t == 'dbl': vals.append(str(a.dbls[r.u30()]))
            elif t == 'm': vals.append('method#%d' % r.u30())
        if name in ('debugline', 'debug', 'debugfile', 'label', 'nop'):
            continue
        out.append('%5d %s %s' % (at, name, ' '.join(vals)))
    return out

def main():
    data = open(sys.argv[1], 'rb').read()
    filt = sys.argv[2].lower() if len(sys.argv) > 2 else None
    for t, body in swf_tags(data):
        if t not in (72, 82): continue
        if t == 82:
            e = body.index(b'\0', 4); abcb = body[e + 1:]
        else:
            abcb = body
        a = ABC(abcb)
        for i, ins in enumerate(a.inst):
            cname = a.mn(ins['name'])
            if filt and filt not in cname.lower(): continue
            print('\n=== class %s extends %s' % (cname, a.mn(ins['sup'])))
            def show(label, m):
                me = a.methods[m]
                sig = ', '.join(a.mn(p) for p in me['params'])
                print('  -- %s(%s): %s' % (label, sig, a.mn(me['ret'])))
                if me['body'] is not None:
                    for l in disasm(a, me['body']): print('      ' + l)
            for tr in a.cls[i]['traits'] + ins['traits']:
                if tr[0] in ('var', 'const'):
                    v = a.val(tr[3], tr[4])
                    print('  %s %s: %s%s' % (tr[0], a.mn(tr[1]), a.mn(tr[2]), ' = ' + v if v else ''))
            show('constructor', ins['iinit'])
            for kind, nm, v, *_ in ins['traits']:
                if kind in ('method', 'get', 'set'): show('%s %s' % (kind, a.mn(nm)), v)
            for kind, nm, v, *_ in a.cls[i]['traits']:
                if kind in ('method', 'get', 'set'): show('static %s %s' % (kind, a.mn(nm)), v)

if __name__ == '__main__':
    main()
