#!/usr/bin/env python3
"""palfit.py [LIMIT_KB] <hdr>... : trims the colours of a room to LIMIT (default 56 KB). The DS has 64 KB of colour memory in all; two detailed people, a knife and the
shadows need about 6 KB. Above that the second person stands there without clothes (Angela in ap84, knife_agl: 59 KB; found 2026-12-28 with g_plain of HDK_OVER).
The pictures in the 4x4 format give up their least needed colour pairs, each in proportion. Same file size; safe to run twice."""
import sys,os,struct,numpy as np
from multiprocessing import Pool
sys.path[:0]=[os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','converter')]
from hdk import tex4x4
def decode(b,w,h,do,po,nc):
    n=w*h//16; tx=np.frombuffer(b,'<u4',n,do); ix=np.frombuffer(b,'<u2',n,do+n*4).astype(int); P=np.frombuffer(b,'<u2',nc,po).astype(int); P=np.stack([P&31,P>>5&31,P>>10&31],-1).astype(float)
    P=np.concatenate([P,np.zeros((4,3))]); o=(ix&0x3fff)*2; m=ix>>14; c=np.stack([P[np.minimum(o+k,nc+3)] for k in range(4)],1); a=np.full((n,4),255)
    q=m==1; c[q,2]=(c[q,0]+c[q,1])/2; q=m==3; c[q,2]=(c[q,0]*5+c[q,1]*3)/8; c[q,3]=(c[q,0]*3+c[q,1]*5)/8; q=m<2; c[q,3]=0; a[q,3]=0
    i=(tx[:,None]>>(2*np.arange(16,dtype='u4')))&3; r=np.arange(n)[:,None]; px=np.dstack([c[r,i]*255/31,a[r,i][...,None]])
    return px.reshape(h//4,w//4,4,4,4).swapaxes(1,2).reshape(h,w,4).round().astype('u1')
def one(a):
    f,lim=a; f=os.path.realpath(f); b=bytearray(open(f,'rb').read()); to,tc=struct.unpack_from('<2I',b,68); T=[list(struct.unpack_from('<HHBBHII',b,to+16*i)) for i in range(tc)]; n=os.path.basename(f)[:-4]
    pal=lambda: sum(t[4]*2 for t in T); p0=pal(); did=[]
    if p0<=lim*1024: return n,p0/1024,p0/1024,did
    C=[i for i,t in enumerate(T) if t[2]==5 and t[4]>=256]; big=sum(T[i][4]*2 for i in C); k=1-(p0-lim*1024)/big
    for i in C:
        w,h,fm,fl,nc,do,po=T[i]; px=decode(bytes(b),w,h,do,po,nc); e=tex4x4.encode(px,w,h,bool(fl&1),colours=int(nc*k)&~3); q=len(e['pal']); d=e['texel']+e['index']; assert len(d)==w*h*3//8
        if q>=nc*2: continue
        b[do:do+len(d)]=d; b[po:po+nc*2]=e['pal']+bytes(nc*2-q); T[i][4]=q//2; struct.pack_into('<HHBBHII',b,to+16*i,*T[i]); did.append((i,round(e['psnr'],1),nc,q//2))
    open(f+'.t','wb').write(b); os.replace(f+'.t',f); return n,p0/1024,pal()/1024,did
if __name__=='__main__':
    a=sys.argv[1:]; lim=56
    if a and a[0].isdigit(): lim=int(a.pop(0))
    with Pool(int(os.environ.get('N','4'))) as p:
        for r in p.imap_unordered(one,[(f,lim) for f in a]):
            if r[3]: print(r[0],'%.1f -> %.1f KB'%r[1:3],r[3],flush=True)
