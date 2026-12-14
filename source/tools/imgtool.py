# Study helper for the runtime memory image (file offset == RVA) that the developer build writes.
# pip install capstone pefile numpy; then in Python: import imgtool as T; T.dis(0x5a2560, 0x80); T.xrefs(0x3c45cf8)
# Used for CHAOS-SQUAD-NOTES.md. Addresses are RVAs; the dump's own base is in SunsetOverdriveReborn_image.txt.
import numpy as np, capstone, re, os, sys, pickle, struct
IMG = os.environ.get('SOR_IMG', 'SunsetOverdriveReborn_image.bin')   # written by the developer build (Ctrl+Shift+F11)
BASE = 0x140000000
data = open(IMG,'rb').read()
import pefile
pe = pefile.PE(data=data[:0x1000], fast_load=True)
secs = [(s.Name.rstrip(b'\0').decode(), s.VirtualAddress, s.Misc_VirtualSize) for s in pe.sections]
def read(rva, n): return data[rva:rva+n]
def find_bytes(b, lo=0, hi=None):
    res=[]; i=data.find(b, lo)
    while i!=-1 and (hi is None or i<hi): res.append(i); i=data.find(b,i+1)
    return res
def find_str(s, wide=False):
    b = s.encode('utf-16le')+b'\0\0' if wide else s.encode()+b'\0'
    return find_bytes(b)
CODE = [(va,vs) for n,va,vs in secs if n=='.text']
CACHE = IMG + '.xref.pkl'
def build_xrefs():
    if os.path.exists(CACHE): return pickle.load(open(CACHE,'rb'))
    T=[];S=[]
    for va,vs in CODE:
        buf=np.frombuffer(data[va:va+vs],dtype=np.uint8); n=len(buf); idx=np.arange(n-10)
        mod=lambda p: (buf[p]&0xC7)==0x05
        cands=[]
        p=idx[(buf[idx]>=0x40)&(buf[idx]<=0x4F)]; p=p[mod(p+2)]; cands.append((p,p+3,7,p+1))
        p=idx; p=p[mod(p+1)]; cands.append((p,p+2,6,p))
        p=idx[np.isin(buf[idx],np.array([0x66,0xF3,0xF2],dtype=np.uint8))&(buf[idx+1]==0x0F)]; p=p[mod(p+3)]; cands.append((p,p+4,8,p+2))
        p=idx[buf[idx]==0x0F]; p=p[mod(p+2)]; cands.append((p,p+3,7,p+1))
        p=idx[np.isin(buf[idx],np.array([0x66,0xF3,0xF2],dtype=np.uint8))&(buf[idx+1]>=0x40)&(buf[idx+1]<=0x4F)&(buf[idx+2]==0x0F)]; p=p[mod(p+4)]; cands.append((p,p+5,9,p+3))
        # call/jmp rel32
        for start,dpos,ln,opp in cands:
            d=(buf[dpos].astype(np.int64)|(buf[dpos+1].astype(np.int64)<<8)|(buf[dpos+2].astype(np.int64)<<16)|(buf[dpos+3].astype(np.int64)<<24))
            d=np.where(d>=2**31,d-2**32,d)
            op=buf[opp]
            extra=np.where(np.isin(op,[0x83,0x80,0xC6]),1,np.where(np.isin(op,[0xC7,0x81]),4,0)) if ln in (6,7) else 0
            T.append(va+start+ln+extra+d); S.append(va+start)
        p=idx[np.isin(buf[idx],np.array([0xE8,0xE9],dtype=np.uint8))]
        d=(buf[p+1].astype(np.int64)|(buf[p+2].astype(np.int64)<<8)|(buf[p+3].astype(np.int64)<<16)|(buf[p+4].astype(np.int64)<<24)); d=np.where(d>=2**31,d-2**32,d)
        T.append(va+p+5+d); S.append(va+p)
    t=np.concatenate(T); s=np.concatenate(S); o=np.argsort(t,kind='stable'); r=(t[o],s[o]); pickle.dump(r,open(CACHE,'wb')); return r
_X=None
def xrefs(rva):
    global _X
    if _X is None: _X=build_xrefs()
    t,s=_X; l=np.searchsorted(t,rva,'left'); r=np.searchsorted(t,rva,'right'); return sorted(set(int(x) for x in s[l:r]))
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64)
def cstr(rva,maxn=100):
    if rva<0 or rva>=len(data): return ''
    z=data[rva:rva+maxn].split(b'\0')[0]
    if len(z)>=3 and all(32<=c<127 or c in (9,10) for c in z): return repr(z.decode())
    w=data[rva:rva+maxn*2]
    try:
        i=0
        while i+1<len(w) and (w[i] or w[i+1]): i+=2
        ws=w[:i].decode('utf-16le')
        if len(ws)>=3 and ws.isprintable(): return 'L'+repr(ws)
    except Exception: pass
    return ''
def dis(rva,n=0x100,show=True,stop_ret=False):
    out=[]
    for ins in md.disasm(read(rva,n),BASE+rva):
        s=f"{ins.address-BASE:08x}: {ins.mnemonic:6} {ins.op_str}"
        m=re.search(r'\[rip ([+-]) (0x[0-9a-f]+)\]',ins.op_str)
        if m:
            t=ins.address-BASE+ins.size+int(m.group(2),16)*(1 if m.group(1)=='+' else -1)
            v=''
            if 'xmm' in ins.op_str and t+4<=len(data) and len(read(t,4))==4: v=' f=%g'%struct.unpack('<f',read(t,4))[0]
            s+=f"   ; {t:08x} {cstr(t)}{v}"
        elif ins.mnemonic in('call','jmp') and ins.op_str.startswith('0x'):
            s+=f"   ; ->{int(ins.op_str,16)-BASE:08x}"
        out.append(s)
        if stop_ret and ins.mnemonic in ('ret','int3'): break
    if show: print('\n'.join(out))
    return out
def funcstart(rva, maxback=0x4000):
    # walk back to previous padding (int3/nop run) before a plausible prologue
    i=rva
    while i>rva-maxback:
        if data[i-1] in (0xCC,0xC3) and data[i] not in (0xCC,): 
            if data[i-1]==0xCC: return i
        i-=1
    return None
def strref(s, wide=False, show=True):
    out=[]
    for r in find_str(s,wide):
        xs=xrefs(r); out.append((r,xs))
        if show: print(f"{s!r} @ {r:08x}: {[hex(x) for x in xs][:20]}")
    return out
_PD=None
def pdata():
    global _PD
    if _PD is None:
        for n,va,vs in secs:
            if n=='.pdata':
                a=np.frombuffer(data[va:va+vs-vs%12],dtype=np.uint32).reshape(-1,3); a=a[(a[:,0]<a[:,1])&(a[:,0]>0)]
                _PD=a[np.argsort(a[:,0])]
    return _PD
def func(rva):
    P=pdata(); i=np.searchsorted(P[:,0],rva,'right')-1
    if i<0: return None
    b,e,u=(int(x) for x in P[i])
    if not (b<=rva<e): return None
    # chained unwind info: follow to the primary entry (UNW_FLAG_CHAININFO=4)
    for _ in range(8):
        flags=data[u]>>3
        if not (flags & 4): break
        cnt=data[u+2]; off=u+4+((cnt+1)&~1)*2
        pb=struct.unpack('<III',data[off:off+12]); b=pb[0]; u=pb[2]
        # end of primary
        j=np.searchsorted(P[:,0],b); e=max(e,int(P[j][1]) if j<len(P) and P[j][0]==b else e)
    return b,e
def dfunc(rva, limit=0x1000, show=True):
    f=func(rva)
    if not f: print('no func'); return []
    b,e=f; print(f'--- func {b:08x}-{e:08x}')
    return dis(b, min(e-b, limit), show)
