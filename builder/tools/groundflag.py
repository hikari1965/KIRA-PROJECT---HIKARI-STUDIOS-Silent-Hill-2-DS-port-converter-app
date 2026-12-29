#!/usr/bin/env python3
"""groundflag.py <hdr>... : marks the batches that are ground James can stand on or near (bit 0x4000 of HdkBatch.tris).
The engine draws those first, so a tight triangle budget costs far walls and never the floor. Batches of tiny
triangles (mean under 200 cm2: barrels, planks, litter) get bit 0x2000 and are drawn after walls and floor. Safe to run twice.
Rooms with original cameras are measured instead (2026-12-23): every batch is drawn from the views the player really gets; pixels (weighted by the
fog) per triangle decide: 0x1000 = worth its triangles, goes with the walls; 0x2000 = hardly or never seen, goes last."""
import sys,os,struct,numpy as np
from multiprocessing import Pool
sys.path[:0]=[os.path.dirname(os.path.abspath(__file__)),os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','converter')]
import hdrpatch as H, json
from hdk import realcam, render
K=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'); GAME=os.environ.get('SH2','.'); ORG=None
def worth(f,R,parts,two):
    """pixels per triangle of each batch, mean over the views that show it (0 = never seen); None = no original camera here"""
    global ORG
    r=os.path.basename(f)[:-4]
    if r in('ca04','ob01'): return None
    if ORG is None: ORG=json.load(open(os.path.join(os.environ.get('KIRA_WORK') or os.path.join(K,'out','local'),'origins.json')))
    c=ORG.get(r); W=np.array(R['walk'],float).reshape(-1,3)
    if not isinstance(c,list) or not len(W): return None
    c=list(c)
    for q in {'ca11':('ca10','ca14')}.get(r,()): e=ORG[q]; c[3:7]=[min(c[3],e[3]),max(c[4],e[4]),min(c[5],e[5]),max(c[6],e[6])]
    o=np.array(c[:3],float); g=W+o; W=W[(g[:,0]>=c[3])&(g[:,0]<=c[4])&(g[:,2]>=c[5])&(g[:,2]<=c[6])]; a,b,end=realcam.fog(r); v=realcam.views(GAME,r,o,W,end+.5,max_pos=40)
    q=R['P'].reshape(-1,3); s=realcam.scenes(o,np.maximum(q.min(0)+o,[c[3],-1e9,c[5]]),np.minimum(q.max(0)+o,[c[4],1e9,c[6]]),end+.5,most=80); v=np.concatenate([v,s]) if len(s) else v
    if len(v)<4: return None
    P=np.concatenate([p for p in parts if len(p)]); B=np.concatenate([np.full(len(p),i) for i,p in enumerate(parts) if len(p)]); T=np.array(two)[B]; N=np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]); S=np.zeros(len(parts)); C=np.zeros(len(parts))
    for w in v:
        i,_,z=render.raster(P,w,128,96,skip=(np.einsum('ij,ij->i',P[:,0]-w[:3],N)>=0)&~T); h=i>=0; q=np.bincount(B[i[h]],np.clip(a+b*z[h],0,1)*4,len(parts)); S+=q; C+=q>0
    return S/np.maximum(C,1)/np.array([max(1,len(p)) for p in parts])
def one(f):
    f=os.path.realpath(f); R=H.load(f); b=R['b']; w=struct.unpack_from('<17I',b,68); co,cc,bo,bc,lo,lw=w[4:10]; words=np.frombuffer(bytes(b[lo:lo+4*lw]),'<u4'); s=1.0/(1<<R['shift'])
    W=np.array(R['walk'],float).reshape(-1,3); n=0; tr=0
    mo=w[2]; parts=[]; two=[]
    for k in range(bc):
        m,_,a,l,_=struct.unpack_from('<HHIII',b,bo+16*k); parts.append(np.asarray(H.gx_triangles(words[a:a+l],s)[0],float).reshape(-1,3,3)); two.append(bool(b[mo+8*m+3]&1))
    V=worth(f,R,parts,two)
    for k in range(bc):
        m,nt,a,l,_=struct.unpack_from('<HHIII',b,bo+16*k); nt&=~0x7000; g=False; tiny=False; P=parts[k]
        if len(P) and len(W):
            P=np.asarray(P,float); N=np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]); L=np.linalg.norm(N,axis=1); A=L.sum()/2
            up=L[N[:,1]>.75*np.where(L>0,L,1)].sum()/2
            tiny=len(P)>=24 and A/len(P)<.02
            if not tiny and A>=1 and up>=.6*A:
                c=P.reshape(-1,3); near=(abs(W[:,0]-c[:,0].mean())<4)&(abs(W[:,2]-c[:,2].mean())<4); y=np.median(c[:,1]); g=bool(near.any() and abs(W[near][:,1]-y).min()<.8)
        if g: nt|=0x4000; n+=1; tr+=nt&0xfff
        if V is None: nt|=0x2000 if tiny else 0
        elif not g: nt|=0x2000 if V[k]<2 else 0x1000 if V[k]>=12 else 0
        struct.pack_into('<H',b,bo+16*k+2,nt)
    old=open(f,'rb').read()
    if old!=bytes(b): open(f+'.t','wb').write(b); os.replace(f+'.t',f)
    return os.path.basename(f)[:-4],n,bc,tr
def safe(f):
    try: return one(f)
    except Exception as e: return os.path.basename(f)[:-4],-1,0,repr(e)
if __name__=='__main__':
    with Pool(int(os.environ.get('N','6'))) as p:
        for r in p.imap_unordered(safe,sys.argv[1:]): print(*r)
