#!/usr/bin/env python3
"""groundsmall.py <hdr>... : flat pieces of floor that groundflag.py left out because they are small (under 1 m2) become ground too (bit 0x4000): one
missing slab in front of the walker is seen at once, and it costs one or two triangles. Safe to run twice. (2026-12-24, ma81 garden)
Also: large pieces that groundflag.py called hardly seen (0x2000, drawn last) go with the walls (0x1000)."""
import sys,os,struct,numpy as np
from multiprocessing import Pool
sys.path[:0]=[os.path.dirname(os.path.abspath(__file__)),os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','converter')]
import hdrpatch as H
def one(f):
    f=os.path.realpath(f); R=H.load(f); b=R['b']; w=struct.unpack_from('<17I',b,68); bo,bc,lo,lw=w[6:10]; words=np.frombuffer(bytes(b[lo:lo+4*lw]),'<u4'); s=1.0/(1<<R['shift'])
    W=np.array(R['walk'],float).reshape(-1,3); n=t=g2=t2=0
    if not len(W): return os.path.basename(f)[:-4],0,0,0,0
    for k in range(bc):
        m,nt,a,l,_=struct.unpack_from('<HHIII',b,bo+16*k)
        if nt&0x4000: continue
        P=np.asarray(H.gx_triangles(words[a:a+l],s)[0],float).reshape(-1,3,3)
        if not len(P): continue
        N=np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]); L=np.linalg.norm(N,axis=1); A=L.sum()/2; up=L[N[:,1]>.75*np.where(L>0,L,1)].sum()/2
        if nt&0x2000 and A/len(P)>=.05: nt=nt&~0x2000|0x1000; struct.pack_into('<H',b,bo+16*k+2,nt); g2+=1; t2+=nt&0xfff      # large triangles marked as hardly seen (the check looks from 40 spots only): not last
        if A<.12 or A/len(P)<.1 or up<.8*A: continue
        c=P.reshape(-1,3); near=(abs(W[:,0]-c[:,0].mean())<3)&(abs(W[:,2]-c[:,2].mean())<3)
        if near.any() and abs(W[near][:,1]-np.median(c[:,1])).min()<.3: struct.pack_into('<H',b,bo+16*k+2,nt|0x4000); n+=1; t+=nt&0xfff
    if n or g2: open(f+'.t','wb').write(b); os.replace(f+'.t',f)
    return os.path.basename(f)[:-4],n,t,g2,t2
def safe(f):
    try: return one(f)
    except Exception as e: return os.path.basename(f)[:-4],-1,repr(e)
if __name__=='__main__':
    with Pool(int(os.environ.get('N','4'))) as p:
        for r in p.imap_unordered(safe,sys.argv[1:]): print(*r)
