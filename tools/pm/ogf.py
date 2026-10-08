import struct
def chunks(b):
    o=0; out=[]
    while o+8<=len(b):
        cid,sz=struct.unpack_from('<II',b,o); out.append((cid,b[o+8:o+8+sz])); o+=8+sz
    return out
def cstr(b,o):
    e=b.index(b'\0',o); return b[o:e].decode('cp1251'),e+1
def bones(b):
    for cid,d in chunks(b):
        if cid==13:
            n=struct.unpack_from('<I',d,0)[0]; o=4; r=[]
            for i in range(n):
                nm,o=cstr(d,o); par,o=cstr(d,o); obb=struct.unpack_from('<15f',d,o); o+=60; r.append((nm,par,obb))
            return r
def parts(b):
    res=[]
    for cid,d in chunks(b):
        if cid==9:
            for c2,d2 in chunks(d):
                p={}
                for c3,d3 in chunks(d2):
                    if c3==1: p['hdr']=d3
                    if c3==2: t,o=cstr(d3,0); s,o=cstr(d3,o); p['tex']=(t,s)
                    if c3==3:
                        fmt,cnt=struct.unpack_from('<II',d3,0); p['fmt']=fmt
                        p['v']=[struct.unpack_from('<12f2fI',d3,8+i*60) for i in range(cnt)]
                    if c3==4:
                        n=struct.unpack_from('<I',d3,0)[0]; p['i']=struct.unpack_from('<%dH'%n,d3,4)
                    if c3==6: p['swi']=d3
                res.append(p)
    return res
