import os,re,sys,collections
G=os.path.expanduser('~/mnt/xray-1.7/src/Game/xrGame')
APPLY='--apply' in sys.argv
v=re.findall(r'<ClCompile Include="([^"]+\.cpp)"',open(G+'/xrGameplay.vcxproj',encoding='utf-8-sig').read())
mech={x.replace('\\','/').lower() for x in v}
H={};C={}
import pickle
_c=pickle.load(open(os.path.expanduser('~/src_cache.pkl'),'rb'))
for r,raw in _c.items():
    t=raw.decode('utf-8-sig','surrogateescape').replace('\r\n','\n')
    if r.endswith(('.h','.hpp')): H[r]=t
    elif r.endswith(('.cpp','.cxx')): C[r]=t
def strip(t): return re.sub(r'//[^\n]*|/\*.*?\*/',lambda m: re.sub(r'[^\n]',' ',m.group(0)),t,flags=re.S)
decls=[]
for r,t in H.items():
    s=strip(t)
    for m in re.finditer(r'\bDECLARE_SCRIPT_REGISTER_FUNCTION\s*\(([^)]*)\)\s*;',s):
        # enclosing class: scan back for class/struct NAME ... { with depth
        d=0; i=m.start(); name=None
        while i>0:
            i-=1
            c=s[i]
            if c=='}': d+=1
            elif c=='{':
                if d==0:
                    hd=s[max(0,i-3000):i]
                    mm=list(re.finditer(r'\b(?:class|struct)\s+(?:\w+_API\s+)?(\w+)\s*(?:final\s*)?(?::[^{;]*)?$',hd))
                    if mm: name=mm[-1].group(1); break
                else: d-=1
        decls.append((r,m.start(),m.end(),name,m.group(1).strip()))
res=collections.Counter(); conv=[]; rep=[]
deftab={}
for r,a,b,name,args in decls:
    if not name: rep.append(('NONAME',r)); continue
    rx=re.compile(r'^([ \t]*)(?:void\s+)((?:\w+::)*'+re.escape(name)+r')::script_register\s*\(',re.M)
    hits=[(cr,mm) for cr,ct in C.items() for mm in [rx.search(strip(ct))] if mm]
    if len(hits)!=1: rep.append(('DEFS',name,r,[h[0] for h in hits])); continue
    cr,mm=hits[0]; side='MECH' if cr.lower() in mech else 'DOM'
    deftab[name]=side
    res[side]+=1
    if side=='DOM': conv.append((r,a,b,name,args,cr,mm.start(),mm.group(2)))
# MECH classes depending on DOM classes
for r,a,b,name,args in decls:
    if deftab.get(name)=='MECH':
        for dep in [x.strip().split('::')[-1] for x in args.split(',') if x.strip()]:
            if deftab.get(dep)=='DOM': rep.append(('MECH_DEP_ON_DOM',name,dep))
print(res,'convert',len(conv))
for x in rep: print(*x)
if APPLY:
    byh=collections.defaultdict(list); byc=collections.defaultdict(list)
    for r,a,b,name,args,cr,pos,q in conv:
        byh[r].append((a,b,args)); byc[cr].append((pos,q,args,name))
    def io(p):
        raw=open(p,'rb').read(); bom=raw.startswith(b'\xef\xbb\xbf'); t=raw.decode('utf-8-sig','surrogateescape'); crlf='\r\n' in t
        return raw,bom,crlf,t.replace('\r\n','\n')
    def wr(p,raw,bom,crlf,t):
        if not os.path.exists(p+'.bak_net1257'): open(p+'.bak_net1257','wb').write(raw)
        if crlf: t=t.replace('\n','\r\n')
        open(p,'wb').write((b'\xef\xbb\xbf' if bom else b'')+t.encode('utf-8','surrogateescape'))
    for r,L in byh.items():
        p=os.path.join(G,r); raw,bom,crlf,t=io(p)
        assert t==H[r],r
        for a,b,args in sorted(L,reverse=True):
            new=f'DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN({args}); // net1257: узел - в .cpp с script_register (домен)'
            t=t[:a]+new+t[b:]
        wr(p,raw,bom,crlf,t)
    for cr,L in byc.items():
        p=os.path.join(G,cr); raw,bom,crlf,t=io(p)
        assert t==C[cr],cr
        for pos,q,args,name in sorted(L,reverse=True):
            line=f'IMPLEMENT_SCRIPT_REGISTER_NODE({q}{", "+args if args else ""}) // net1257\n'
            t=t[:pos]+line+t[pos:]
        wr(p,raw,bom,crlf,t)
    print('headers',len(byh),'cpps',len(byc))
