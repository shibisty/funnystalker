import os,re,sys,json,collections
G=os.path.expanduser('~/mnt/xray-1.7/src/Game/xrGame')
R=json.load(open(os.path.expanduser('~/split_cls.json')))
APPLY='--apply' in sys.argv
def strip(t):
    t=re.sub(r'//[^\n]*|/\*.*?\*/',lambda m: re.sub(r'[^\n]',' ',m.group(0)),t,flags=re.S)
    return re.sub(r'"(?:\\.|[^"\\\n])*"',lambda m:' '*len(m.group(0)),t)
byfile=collections.defaultdict(list)
for k,(r,M,D) in R.items(): byfile[r].append((k.split('::')[-1],M))
report=[]; total=0
for r,cls in byfile.items():
    p=os.path.join(G,r); raw=open(p,'rb').read(); bom=raw.startswith(b'\xef\xbb\xbf')
    t=raw.decode('utf-8-sig','surrogateescape'); crlf='\r\n' in t; t=t.replace('\r\n','\n')
    ins=[]  # (pos, text) ; removals (start,end)
    rem=[]
    s=strip(t)
    for name,M in cls:
        m=re.search(r'^[ \t]*(?:class|struct)[ \t]+(XRGAMEPLAY_API[ \t]+)'+re.escape(name)+r'\b',s,re.M)
        if not m: report.append(('NOCLASS',r,name)); continue
        rem.append((m.start(1),m.end(1)))
        b=s.index('{',m.end()); d=0; i=b
        while True:
            c=s[i]
            if c=='{': d+=1
            elif c=='}':
                d-=1
                if d==0: break
            i+=1
        e=i
        # depth map within body
        depth=[0]*(e-b); d=0; pd=0
        for j in range(b+1,e):
            c=s[j]
            if c in '{(': 
                depth[j-b]=d+pd; 
                if c=='{': d+=1
                else: pd+=1
                continue
            if c=='}': d-=1
            elif c==')': pd-=1
            depth[j-b]=d+pd
        names=collections.defaultdict(set)
        for nm,kind in M: names[nm].add(kind)
        for nm,kinds in names.items():
            if nm.startswith('operator'): report.append(('OPER',r,name,nm)); continue
            isfunc='(' in kinds
            if nm==name: rx=re.compile(r'(?<![\w~:])'+re.escape(name)+r'\s*\(')
            elif nm=='~'+name: rx=re.compile(r'~\s*'+re.escape(name)+r'\s*\(')
            elif isfunc: rx=re.compile(r'(?<![\w~:.>])'+re.escape(nm)+r'\s*\(')
            else: rx=re.compile(r'(?<![\w~:.>])'+re.escape(nm)+r'\s*(?:;|=|\[|\{)')
            found=0
            for mm in rx.finditer(s,b+1,e):
                if depth[mm.start()-b]!=1-1 and depth[mm.start()-b]!=0: continue
                # declaration start
                k=mm.start()-1
                while k>b and not (s[k] in ';{}' and depth[k-b]==0): k-=1
                k+=1
                seg=s[k:mm.start()]
                am=re.match(r'(\s*(?:(?:public|private|protected)\s*:(?!:)\s*)*)',seg)
                st=k+am.end(1)
                decl=s[st:mm.end()+200].split(';')[0]
                head=s[st:mm.start()]
                if re.match(r'\s*(template\b|friend\b|using\b|typedef\b)',head) or 'XRGAMEPLAY' in head: continue
                if re.search(r'=\s*(delete|default)\b',decl): continue
                if not isfunc and not re.search(r'\bstatic\b',head): continue
                if '(' in head: continue
                ins.append((st,'XRGAMEPLAY_API ' if isfunc else 'XRGAMEPLAY_DATA ')); found+=1
            if not found: report.append(('NODECL',r,name,nm))
            total+=found
    if APPLY:
        out=t
        edits=[(a,b2,'') for a,b2 in rem]+[(pos,pos,txt) for pos,txt in ins]
        for a,b2,txt in sorted(set(edits),key=lambda x:(-x[0],-x[1])):
            out=out[:a]+txt+out[b2:]
        if not os.path.exists(p+'.bak_net1257'): open(p+'.bak_net1257','wb').write(raw)
        if crlf: out=out.replace('\n','\r\n')
        open(p,'wb').write((b'\xef\xbb\xbf' if bom else b'')+out.encode('utf-8','surrogateescape'))
print('files',len(byfile),'classes',len(R),'member decls',total)
for x in report: print(*x)
