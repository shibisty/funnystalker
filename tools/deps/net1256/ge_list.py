import sys,os,collections,re,json
sys.path.insert(0,os.path.expanduser('~/mnt/xray-1.7/tools/deps'))
import gameplay_exports as ge, gameplay_link as gk, game_layers as gl
from link_deps import coff_symbols
src=gk.sources(); objs={}
for OBJ in gk.OBJ_DIRS:
    for dp,dn,fn in os.walk(OBJ):
        for f in fn:
            if f.endswith('.obj'):
                p=os.path.join(dp,f); key=os.path.relpath(p,OBJ).replace('\\','/')[:-4].lower(); r=src.get(key)
                if r: objs[r]=(gl.side(r),)+coff_symbols(open(p,'rb').read())[:2]
defined=collections.defaultdict(set)
for r,(s,d,u) in objs.items():
    for x in d: defined[x].add(r)
dom={x for x,rs in defined.items() if any(objs[r][0]=='DOMAIN' for r in rs)}
need={}
for r,(s,d,u) in objs.items():
    if s=='DOMAIN':
        for x in u:
            if x in defined and x not in dom: need.setdefault(x,set()).add(r)
files=gl.load()
ann=set(re.findall(r'(?:class|struct) XRGAMEPLAY_API (?:alignas\([^)]*\) )?(\w+)', '\n'.join(t for r,t in files.items() if r.endswith('.h'))))
isdata=lambda x: bool(re.match(r'\?[^@?][^@]*@(?:[^@]+@)*@[0-9]',x))
out={'data':[],'func':[]}
for x in need:
    top=ge.scope_of(x).split('::')[0]
    # class members of annotated classes: exported by class
    m=re.match(r'\?\??[^@]*@([^@]+)@',x)
    cls=None
    parts=gk.demangle_hint(x).split('::')
    if any(p in ann for p in parts[:-1]): continue
    (out['data'] if isdata(x) else out['func']).append((x,gk.demangle_hint(x),sorted(defined[x])[0],sorted(need[x])[:3]))
json.dump(out,open(os.path.expanduser('~/ge_list.json'),'w'),ensure_ascii=False,indent=0)
print('data',len(out['data']),'func',len(out['func']))
for x in out['func'][:60]: print('F',x[1],x[2])
