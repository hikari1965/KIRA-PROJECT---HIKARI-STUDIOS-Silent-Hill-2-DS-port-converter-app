#!/usr/bin/env python3
"""euler_audit.py FILE.hka... : legs and arms that jump between two pictures of a clip. The engine mixes the three angles of a bone one by one; two poses that are
close can have very different angles, and the pose half way is then wild. Prints clip, bone, picture and how wrong the half-way pose is (degrees). -fix rewrites the
files: every pose takes the angles nearest to the pose before it (x+180, 180-y, z+180 is the same turn)."""
import sys,struct,os,numpy as np
def rot(a):                         # a: (...,3) in turns of 32768; row vectors: X then Y then Z
    r=a*(2*np.pi/32768); sx,sy,sz=np.moveaxis(np.sin(r),-1,0); cx,cy,cz=np.moveaxis(np.cos(r),-1,0); A=sx*sy; B=cx*sy
    return np.stack([np.stack([cy*cz,cy*sz,-sy],-1),np.stack([A*cz-cx*sz,A*sz+cx*cz,sx*cy],-1),np.stack([B*cz+sx*sz,B*sz-sx*cz,cx*cy],-1)],-2)
wrap=lambda d:(d+16384)%32768-16384
def ang(R,S): return np.degrees(np.arccos(np.clip((np.einsum('...ij,...ij->...',R,S)-1)/2,-1,1)))
def half(a,b):                      # worst error of the pose half way: distance to a plus distance to b minus distance a-b
    m=a+wrap(b-a)/2; A,B,M=rot(a.astype(float)),rot(b.astype(float)),rot(m.astype(float)); return (ang(A,M)+ang(M,B)-ang(A,B))/2, ang(A,B)
def near(prev,cur):                 # the twin angles of cur nearest to prev
    t=np.stack([cur[...,0]+16384,16384-cur[...,1],cur[...,2]+16384],-1); d0=np.abs(wrap(cur-prev)).sum(-1); d1=np.abs(wrap(t-prev)).sum(-1)
    return np.where((d1<d0)[...,None],t,cur)&32767
def load(p):
    b=bytearray(open(p,'rb').read()); nb,np_,nc=b[4],b[5],b[6]; o=8+nb*8+np_*8; C=[]
    for i in range(nc):
        nm,fps,lp,n,off=struct.unpack_from('<12sBBHI',b,o+i*20); C.append((nm.split(b'\0')[0].decode(),fps,lp,n,off))
    par=[struct.unpack_from('<b',b,8+i*8)[0] for i in range(nb)]; return b,nb,par,C
if __name__=='__main__':
    fix='-fix' in sys.argv
    for p in [x for x in sys.argv[1:] if x[0]!='-']:
        b,nb,par,C=load(p); w=0
        for nm,fps,lp,n,off in C:
            if n<2: continue
            F=np.frombuffer(b,'<i2',n*nb*6,off).reshape(n,nb,6).astype(int).copy(); A=F[...,:3]&32767
            q=A if not lp else np.concatenate([A,A[:1]]); e,g=half(q[:-1],q[1:]); bad=e>8
            if fix:
                for i in range(1,n): A[i]=near(A[i-1],A[i])
                F[...,:3]=A; b[off:off+n*nb*12]=F.astype('<i2').tobytes(); q=A if not lp else np.concatenate([A,A[:1]]); e2,_=half(q[:-1],q[1:])
            if bad.any():
                bn=sorted(set(np.where(bad)[1])); print('%s %-10s %3d fps %3d pictures: %d bad, bones %s, worst %.0f deg%s; biggest step %.0f'%(os.path.basename(p),nm,fps,n,bad.sum(),bn[:12],e.max(),' -> %.0f, %d bad'%(e2.max(),(e2>8).sum()) if fix else '',g.max()))
        if fix: open(p,'wb').write(b)
