#!/usr/bin/env python3
"""texfit.py [LIMIT_KB] <hdr>... : makes the textures of a room fit into the DS's texture memory beside the figures, objects and shadows (512 KB in all).
What does not fit is drawn plain WHITE by the console (ap72 balcony, town streets; found 2026-12-24). Rooms above the limit (default 384 KB) get their
largest 256-colour pictures packed again in the 4x4 block format (24 KB instead of 64), best quality first, as many as needed; colours stay under 50 KB.
Same file size: the new picture and its colours lie where the old picture was. Safe to run twice."""
import sys,os,struct,numpy as np
from multiprocessing import Pool
sys.path[:0]=[os.path.dirname(os.path.abspath(__file__)),os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','converter')]
from hdk import tex4x4
SZ={1:1,2:.25,3:.5,4:1,5:.375,6:1,7:2}; PALMAX=int(os.environ.get("PALKB","50"))*1024; LIM=384
def one(a):
    f,lim=a; f=os.path.realpath(f); b=bytearray(open(f,'rb').read()); n=os.path.basename(f)[:-4]; to,tc=struct.unpack_from('<2I',b,68); T=[list(struct.unpack_from('<HHBBHII',b,to+16*i)) for i in range(tc)]
    tot=lambda: sum(t[0]*t[1]*SZ[t[2]] for t in T)/1024; pal=lambda: sum(t[4]*2 for t in T); t0=tot(); did=[]
    if t0<=lim: return n,round(t0),round(t0),[]
    rgb=lambda p: (np.stack([p&31,p>>5&31,p>>10&31],-1)*255//31).astype('u1'); C=[]
    for i,(w,h,fm,fl,nc,do,po) in enumerate(T):
        if fm not in(3,4) or w*h<64*64 or fl&2: continue
        gain=w*h*(SZ[fm]-.375)
        if gain<4096: continue
        d=np.frombuffer(bytes(b[do:do+int(w*h*SZ[fm])]),'u1'); ix=d if fm==4 else np.stack([d&15,d>>4],1).reshape(-1); ix=ix.reshape(h,w); P=np.frombuffer(bytes(b[po:po+2*nc]),'<u2').astype(int); px=np.zeros((h,w,4),'u1'); px[...,:3]=rgb(P[np.minimum(ix,nc-1)]); px[...,3]=np.where((ix==0)&bool(fl&1),0,255)
        room=int(w*h*SZ[fm])-w*h*3//8; col=min(int(os.environ.get("COLS","2048")) if w*h>=65536 else 1024, room//2)&~3; e=tex4x4.encode(px,w,h,bool(fl&1))
        if len(e['pal'])>col*2: e=tex4x4.encode(px,w,h,bool(fl&1),colours=col)
        if len(e['pal'])>room: continue
        C.append((e['psnr'],gain,i,e))
    C.sort(key=lambda c:-(c[0]+ (3 if c[1]>30000 else 0)))
    for q,g,i,e in C:
        if tot()<=lim: break
        t=T[i]; np_=len(e['pal']); 
        if pal()-t[4]*2+np_>PALMAX: 
            continue
        w,h=t[0],t[1]; old=int(w*h*SZ[t[2]]); d=e['texel']+e['index']; assert len(d)+np_<=old
        b[t[5]:t[5]+old]=d+e['pal']+bytes(old-len(d)-np_); t[2]=5; t[4]=np_//2; t[6]=t[5]+len(d); struct.pack_into('<HHBBHII',b,to+16*i,*t); did.append((i,round(q,1),np_))
    if did: open(f+'.t','wb').write(b); os.replace(f+'.t',f)
    return n,round(t0),round(tot()),did,round(pal()/1024,1)
if __name__=='__main__':
    a=sys.argv[1:]; lim=LIM
    if a and a[0].isdigit(): lim=int(a.pop(0))
    with Pool(int(os.environ.get('N','4'))) as p:
        for r in p.imap_unordered(one,[(f,lim) for f in a]): 
            if r[3] or r[2]>lim: print(*r,flush=True)
