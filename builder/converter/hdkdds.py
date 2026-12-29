import struct,sys
def half(h):
    v = ((((h & 0xffff8000) << 3) | (h & 0x3ff) | ((h & 0x7c00) + 0x1c000)) << 13) & 0xffffffff
    return struct.unpack('<f', struct.pack('<I', v))[0]
def tracks(d):
    lights=d[0x14]+d[0x15]+d[0x16]; nchr=d[0x18]; p=0x19; names=[]
    for _ in range(nchr): names.append(d[p:p+16].split(b'\0')[0].decode()); p+=16
    rawl={n:[0,0,0] for n in names}; out={n:[] for n in names}; ev=[]
    while True:
        fr=struct.unpack_from('<H',d,p)[0]
        if fr==0xffff: break
        obj=d[p+2]; p+=3; raw=False
        while obj!=0xff:
            if obj==0:
                while True:
                    c=d[p];p+=1
                    if c==0x0b:break
                    if c==0x10:raw=True
                    if c==0x11:ev.append(('start',fr))
            elif obj==1:
                while True:
                    c=d[p];p+=1
                    if not 3<=c<=7:break
                    p+={3:12 if raw else 6,4:12 if raw else 6,5:6,6:2,7:4}[c]
            elif obj-2<lights:
                while True:
                    c=d[p];p+=1
                    if not 1<=c<=10 or c in(6,7):break
                    p+={1:0,2:0,3:12 if raw else 6,4:12 if raw else 6,5:6,8:6,9:4,10:4}[c]
            else:
                n=names[obj-2-lights]
                while True:
                    c=d[p];p+=1
                    if c not in(1,2,3):break
                    if c==3:
                        if raw: v=list(struct.unpack_from('<3f',d,p)); p+=12; rawl[n]=v
                        else:
                            h=struct.unpack_from('<3H',d,p); p+=6
                            v=[a+half(b) for a,b in zip(rawl[n],h)]
                        
                        out[n].append((fr,v))
                    else: out[n].append((fr,'k%d'%c))
            obj=d[p];p+=1
    return names,out,ev
if __name__=='__main__':
    d=open(sys.argv[1],'rb').read()
    names,out,ev=tracks(d)
    print(names,ev)
    for n in names:
        print(n)
        for fr,v in out[n]: print(' ',fr,[round(x,1) for x in v] if not isinstance(v,str) else v)
