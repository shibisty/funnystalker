import os,re,sys,collections,json
G=os.path.expanduser('~/mnt/xray-1.7/src/Game/xrGame')
mech=set(l.strip() for l in open(G+'/xrGameplay_sources.cmake') if l.strip().endswith('.cpp'))
H={};C={}
for dp,dn,fn in os.walk(G):
    dn[:]=[d for d in dn if not d.startswith('_to_delete')]
    for f in fn:
        if '.bak' in f: continue
        p=os.path.join(dp,f); r=os.path.relpath(p,G).replace('\\','/')
        if f.endswith(('.h','.hpp')): H[r]=open(p,encoding='utf-8-sig',errors='surrogateescape').read()
        elif f.endswith('.cpp'): C[r]=open(p,encoding='utf-8-sig',errors='surrogateescape').read()
def strip_comments(t):
    return re.sub(r'//[^\n]*|/\*.*?\*/',lambda m: re.sub(r'[^\n]',' ',m.group(0)),t,flags=re.S)
classes=[]
for r,t in H.items():
    for m in re.finditer(r'^[ \t]*(class|struct)[ \t]+XRGAMEPLAY_API[ \t]+(\w+)',t,re.M):
        # namespace
        pre=strip_comments(t[:m.start()]); st=[]
        for mm in re.finditer(r'\bnamespace\s+([\w:]+)\s*\{|\{|\}',pre):
            s=mm.group(0)
            if s=='}':
                if st: st.pop()
            elif s=='{': st.append(None)
            else: st.append(mm.group(1))
        ns=[x for x in st if x]
        classes.append((r,m.group(2),'::'.join(ns),m.start()))
res={}
defs_cache={}
for r,name,ns,pos in classes:
    rx=re.compile(r'(?<![\w:.>])(?:(?:\w+::)*)'+re.escape(name)+r'\s*::\s*(~?\w+|operator\s*[^\s(]+)\s*(\(|=|;|\[|\{)')
    side=collections.defaultdict(set)
    for cr,ct in C.items():
        if name not in ct: continue
        if ns and not (re.search(r'namespace\s+'+re.escape(ns.split('::')[-1])+r'\b',ct) or (ns.split('::')[-1]+'::'+name) in ct): continue
        ct2=strip_comments(ct)
        for m in rx.finditer(ct2):
            # must be definition at top level: preceded by line start-ish return type; skip calls like  X::f(  inside bodies -> crude: require ')' ... '{' after? check line starts with non-space or the match is followed by params then {
            ls=ct2.rfind('\n',0,m.start())+1
            line=ct2[ls:m.start()]
            if line.strip()=='' and m.start()-ls>0: pass
            if not re.fullmatch(r'[\w:<>,\*&\s]*',line): continue
            if re.match(r'\s',line) and ' '*4 in line[:4]: continue
            if re.search(r'\breturn\b',line): continue
            side['M' if cr in mech else 'D'].add((m.group(1),m.group(2)))
    if side['D']:
        res[f'{ns+"::" if ns else ""}{name}']=(r,sorted(side['M']),sorted(side['D']))
for k,(r,M,D) in sorted(res.items(),key=lambda x:-len(x[1][2])):
    both=sorted({a for a,_ in M}&{a for a,_ in D})
    print(f'{k} [{r}] M{len(M)} D{len(D)} both:{both[:8]}')
json.dump(res,open(os.path.expanduser('~/split_cls.json'),'w'))
print(len(res),'of',len(classes))
