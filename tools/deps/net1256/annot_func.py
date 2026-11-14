import json,os,re,sys,collections
G=os.path.expanduser('~/mnt/xray-1.7/src/Game/xrGame')
L=json.load(open(os.path.expanduser('~/ge_list.json')))
files={}
for dp,dn,fn in os.walk(G):
    dn[:]=[d for d in dn if not d.startswith('_to_delete')]
    for f in fn:
        if f.endswith(('.h','.hpp')) and '.bak' not in f:
            p=os.path.join(dp,f); raw=open(p,'rb').read(); t=raw.decode('utf-8-sig','surrogateescape')
            files[os.path.relpath(p,G).replace('\\','/')]=[raw,t.replace('\r\n','\n'),'\r\n' in t,raw.startswith(b'\xef\xbb\xbf'),False]
def ns_at(t,pos):
    # crude: namespace stack + class nesting at pos via brace scan
    st=[]; i=0
    for m in re.finditer(r'\bnamespace\s+([\w:]+)\s*\{|\b(?:class|struct|union|enum)\b[^;{()]*\{|\{|\}',t[:pos]):
        s=m.group(0)
        if s=='}':
            if st: st.pop()
        elif s=='{': st.append('{')
        elif s.startswith('namespace'): st.append('ns:'+m.group(1))
        else: st.append('cls')
    return st
res=collections.Counter(); miss=[]; plan=[]
seen=set()
for sym,hint,deff,users in L['func']:
    mm=re.match(r'\?([^@?]+)@((?:[^@]+@)*)@(.)',sym)
    if mm.group(3)!='Y': continue
    name=mm.group(1); scope=list(reversed([x for x in mm.group(2).split('@') if x])); hint='::'.join(scope+[name])
    if hint in seen: continue
    seen.add(hint)
    pat=re.compile(r'^([ \t]*)(?!return\b|XRGAMEPLAY_API|friend\b|static\b|inline\b|#|//|typedef|using|template|virtual)((?:extern[ \t]+)?[A-Za-z_][\w:<>,\*& \t]*?[\s\*&])('+re.escape(name)+r')[ \t]*\(([^;{}]*?)\)[ \t\w]*;',re.M)
    hits=[]
    for r,v in files.items():
        for m in pat.finditer(v[1]):
            st=ns_at(v[1],m.start())
            if 'cls' in st or '{' in st: continue
            ns=[x[3:] for x in st if x.startswith('ns:')]
            ns='::'.join(ns).split('::') if ns else []
            if ns!=scope:
                # qualified declaration like  void a::b();  not typical
                continue
            hits.append((r,m))
    if not hits: miss.append((hint,deff)); continue
    res['decl']+=len(hits); res['func']+=1
    for r,m in hits: plan.append((r,m.start(2),hint,m.group(0).strip()[:90]))
print(res,'miss',len(miss))
for x in miss: print('MISS',x)
if '--show' in sys.argv:
    for x in plan: print(x[0],'|',x[3])
if '--apply' in sys.argv:
    by=collections.defaultdict(list)
    for r,pos,h,_ in plan: by[r].append(pos)
    inc='#include "objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API\n'
    for r,ps in by.items():
        v=files[r]; t=v[1]
        for pos in sorted(set(ps),reverse=True):
            seg=t[pos:pos+7]
            if seg.startswith('extern'):
                t=t[:pos+6]+' XRGAMEPLAY_API'+t[pos+6:]
            else: t=t[:pos]+'XRGAMEPLAY_API '+t[pos:]
        if 'objects/base/gameplay_api.h' not in t and not r.endswith('gameplay_api.h'):
            m=re.search(r'^#pragma once[^\n]*\n',t,re.M); p0=m.end() if m else 0
            t=t[:p0]+inc+t[p0:]
        p=os.path.join(G,r)
        if not os.path.exists(p+'.bak_net1256'): open(p+'.bak_net1256','wb').write(v[0])
        out=t.replace('\n','\r\n') if v[2] else t
        open(p,'wb').write((b'\xef\xbb\xbf' if v[3] else b'')+out.encode('utf-8','surrogateescape'))
    print('written',len(by))
