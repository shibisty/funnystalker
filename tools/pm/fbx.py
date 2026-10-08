# минимальный разбор двоичного FBX 7.x: узлы, свойства, массивы (zlib)
import struct, zlib
class Node:
    def __init__(s,name,props,ch): s.name,s.props,s.ch=name,props,ch
    def find(s,n): return [c for c in s.ch if c.name==n]
    def first(s,n):
        r=s.find(n); return r[0] if r else None
def _prop(b,o):
    t=chr(b[o]); o+=1
    if t=='Y': return struct.unpack_from('<h',b,o)[0],o+2
    if t=='C': return b[o]!=0,o+1
    if t=='I': return struct.unpack_from('<i',b,o)[0],o+4
    if t=='F': return struct.unpack_from('<f',b,o)[0],o+4
    if t=='D': return struct.unpack_from('<d',b,o)[0],o+8
    if t=='L': return struct.unpack_from('<q',b,o)[0],o+8
    if t in 'SR':
        n=struct.unpack_from('<I',b,o)[0]; d=b[o+4:o+4+n]; return (d.decode('utf-8','replace') if t=='S' else d),o+4+n
    if t in 'fdlib':
        n,enc,cl=struct.unpack_from('<III',b,o); o+=12; d=b[o:o+cl]; o+=cl
        if enc: d=zlib.decompress(d)
        f={'f':'f','d':'d','l':'q','i':'i','b':'B'}[t]
        return list(struct.unpack('<%d%s'%(n,f),d)),o
    raise ValueError(t)
def _node(b,o,v):
    if v>=7500: end,np,pl=struct.unpack_from('<QQQ',b,o); o+=24
    else: end,np,pl=struct.unpack_from('<III',b,o); o+=12
    if end==0: return None,o
    nl=b[o]; name=b[o+1:o+1+nl].decode(); o+=1+nl
    props=[]
    for _ in range(np):
        p,o=_prop(b,o); props.append(p)
    ch=[]
    while o<end:
        c,o=_node(b,o,v)
        if c is None: break
        ch.append(c)
    return Node(name,props,ch),end
def load(fn):
    b=open(fn,'rb').read(); v=struct.unpack_from('<I',b,23)[0]; o=27; top=[]
    while o<len(b):
        n,o=_node(b,o,v)
        if n is None: break
        top.append(n)
    return Node('root',[],top),v
