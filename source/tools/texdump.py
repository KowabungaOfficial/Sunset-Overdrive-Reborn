# Decodes a dev_tex_<name>.bin capture (developer build, "uitex <name>") into PNGs. pip install texture2ddecoder pillow numpy
import sys, struct, os, numpy as np
from PIL import Image
import texture2ddecoder as t2d
# DXGI formats: 28/29 RGBA8, 87/91 BGRA8, 71/72 BC1, 74/75 BC2, 77/78 BC3, 80 BC4, 83 BC5, 98/99 BC7, 61 R8, 65 A8
def decode(w,h,fmt,pitch,data):
    if fmt in (28,29,27): a=np.frombuffer(data,np.uint8).reshape(h,pitch)[:, :w*4].reshape(h,w,4); return Image.fromarray(a,'RGBA')
    if fmt in (87,91,90): a=np.frombuffer(data,np.uint8).reshape(h,pitch)[:, :w*4].reshape(h,w,4)[:,:,[2,1,0,3]]; return Image.fromarray(np.ascontiguousarray(a),'RGBA')
    if fmt in (61,65): a=np.frombuffer(data,np.uint8).reshape(h,pitch)[:, :w]; return Image.fromarray(np.ascontiguousarray(a),'L')
    bw=(w+3)//4; bh=(h+3)//4
    bs={71:8,72:8,80:8,81:8,74:16,75:16,77:16,78:16,83:16,84:16,98:16,99:16}.get(fmt)
    if not bs: return None
    raw=b''.join(data[r*pitch:r*pitch+bw*bs] for r in range(bh))
    nm={71:'bc1',72:'bc1',74:'bc2',75:'bc2',77:'bc3',78:'bc3',80:'bc4',81:'bc4',83:'bc5',84:'bc5',98:'bc7',99:'bc7'}[fmt]
    f=getattr(t2d,'decode_'+nm)
    out=f(raw,bw*4,bh*4); return Image.frombuffer('RGBA',(bw*4,bh*4),out,'raw','BGRA').crop((0,0,w,h))
src=sys.argv[1]; dst=sys.argv[2]; os.makedirs(dst,exist_ok=True)
d=open(src,'rb').read(); o=0; i=0
while o+16<=len(d):
    w,h,fmt,pitch=struct.unpack_from('<4I',d,o); o+=16
    block = fmt in (70,71,72,73,74,75,76,77,78,79,80,81,82,83,84,94,95,96,97,98,99)
    rows=(h+3)//4 if block else h
    data=d[o:o+pitch*rows]; o+=pitch*rows
    im=None
    try: im=decode(w,h,fmt,pitch,data)
    except Exception as e: print('err',i,e)
    name=f'{i:03d}_{w}x{h}_f{fmt}.png'
    print(name)
    if im: im.save(os.path.join(dst,name))
    i+=1
