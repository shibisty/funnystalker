import json,os,re,sys,collections
G=os.path.expanduser('~/mnt/xray-1.7/src/Game/xrGame')
L=json.load(open(os.path.expanduser('~/ge_list.json')))
DRY='--dry' in sys.argv
def parse(sym):
    m=re.match(r'\?([^@?]+)@((?:[^@]+@)*)@',sym)
    name=m.group(1); scope=[x for x in m.group(2).split('@') if x]
    return name, list(reversed(scope))
allfiles={}
for dp,dn,fn in os.walk(G):
    dn[:]=[d for d in dn if not d.startswith('_to_delete')]
    for f in fn:
        if f.endswith(('.cpp','.h','.hpp','.inl')) and '.bak' not in f:
            p=os.path.join(dp,f); raw=open(p,'rb').read()
            t=raw.decode('utf-8-sig',errors='surrogateescape')
            allfiles[os.path.relpath(p,G).replace('\\','/')]=[raw,t.replace('\r\n','\n'),'\r\n' in t,raw.startswith(b'\xef\xbb\xbf'),False]
stats=collections.Counter(); problems=[]
for sym,hint,deff,users in L['data']:
    name,scope=parse(sym)
    q=(re.escape('::'.join(scope)+'::') if scope else r'(?:\w+::)*')+re.escape(name)
    q2=r'(?:\w+::)*'+re.escape(name)
    # declarations
    dpat=re.compile(r'^([ \t]*)extern([ \t]+)(?!XRGAMEPLAY_DATA)(?![^\n;]*\()([^\n;]*?\b)'+re.escape(name)+r'\b([^\n;(]*);',re.M)
    nd=0
    for r,v in allfiles.items():
        t=v[1]
        if scope and not re.search(r'namespace\s+'+re.escape(scope[-1])+r'\b',t): continue
        new=dpat.sub(lambda m: m.group(1)+'extern XRGAMEPLAY_DATA'+m.group(2)+m.group(3)+name+m.group(4)+';', t)
        if new!=t:
            nd+=new.count('XRGAMEPLAY_DATA')-t.count('XRGAMEPLAY_DATA'); v[1]=new; v[4]=True
    # definition in defining file
    v=allfiles[deff]; t=v[1]
    fpat=re.compile(r'^([ \t]*)(?!extern\b|return\b|static_assert|//|#|XRGAMEPLAY_DATA)((?:static[ \t]+|inline[ \t]+|thread_local[ \t]+)*[A-Za-z_][^\n;(){}=]*?[\s\*&>])('+q+r')(\s*(?:\[[^\]\n]*\])*\s*(?:=|\{|;))',re.M)
    ms=[m for m in fpat.finditer(t) if 'static' not in m.group(2) and 'constexpr' not in m.group(2)]
    if not ms and scope:
        fpat2=re.compile(fpat.pattern.replace(q,q2),re.M)
        ms=[m for m in fpat2.finditer(t) if 'static' not in m.group(2) and 'constexpr' not in m.group(2)]
    if len(ms)!=1:
        problems.append((hint,deff,len(ms),[m.group(0)[:70] for m in ms[:3]])); continue
    m=ms[0]
    t=t[:m.start(2)]+'XRGAMEPLAY_DATA '+t[m.start(2):]
    v[1]=t; v[4]=True
    stats['def']+=1; stats['decl']+=nd
print(stats, 'problems', len(problems))
for p in problems: print('P',p)
if DRY: sys.exit()
inc='#include "objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA\n'
n=0
for r,v in allfiles.items():
    if not v[4]: continue
    raw,t,crlf,bom,_=v
    if 'objects/base/gameplay_api.h' not in t and not r.endswith('gameplay_api.h'):
        if r.endswith(('.h','.hpp','.inl')):
            m=re.search(r'^#pragma once[^\n]*\n',t,re.M); pos=m.end() if m else 0
        else:
            m=re.search(r'^#include[^\n]*\n',t,re.M); pos=m.end() if m else 0
        t=t[:pos]+inc+t[pos:]
    p=os.path.join(G,r)
    if not os.path.exists(p+'.bak_net1256'): open(p+'.bak_net1256','wb').write(raw)
    out=t.replace('\n','\r\n') if crlf else t
    open(p,'wb').write((b'\xef\xbb\xbf' if bom else b'')+out.encode('utf-8',errors='surrogateescape')); n+=1
print('files written',n)
