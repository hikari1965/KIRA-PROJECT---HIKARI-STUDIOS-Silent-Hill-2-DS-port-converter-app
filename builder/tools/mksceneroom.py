#!/usr/bin/env python3
"""mksceneroom.py HDS_DIR TILES OUT : for each staged scene that plays in the streets, the point its camera looks at (median of the point 8 m in front of it, metres) -> OUT, lines "key x z".
engine/kira/game.c scene_room() goes to the street piece that holds this point. The zero point in the scene file is no guide: that of machi lies a piece away from what the camera shows."""
import sys,os,glob,numpy as np
sys.path[:0]=[os.path.join(os.path.dirname(os.path.abspath(__file__)),p) for p in('check','.','../converter')]
import scenecams
D,TF,OUT=sys.argv[1:4]; T={l.split()[0]:[float(x) for x in l.split()[1:]] for l in open(TF) if len(l.split())>7}; n=0
hit=lambda x,z: any(k[0]=='c' and v[3]<=x<=v[4] and v[5]<=z<=v[6] for k,v in T.items())
with open(OUT,'w') as o:
    for f in sorted(glob.glob(D+'/*.hds')):
        try: fr,org,cams,ch=scenecams.load(f)[:4]
        except Exception as x: print('no camera',f,x); continue
        if not cams or not hit(org[0],org[2]): continue
        P=[]
        for c in cams: e=np.array(c[0]); d=np.array(c[1])-e; P.append(e+8*d/max(np.linalg.norm(d),1e-6))
        m=np.median(np.array(P),0); o.write('%s %.1f %.1f\n'%(os.path.basename(f)[:-4],m[0],m[2])); n+=1
print(n,'street scenes')
