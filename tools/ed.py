def edit(p, pairs):
    raw=open(p,'rb').read(); bom=raw[:3]==b'\xef\xbb\xbf'; s=raw.decode('utf-8-sig'); crlf='\r\n' in s
    for a,b in pairs:
        if crlf: a=a.replace('\n','\r\n'); b=b.replace('\n','\r\n')
        assert s.count(a)==1,(p,a[:80],s.count(a))
        i=s.index(a)+len(a)
        assert a.endswith('\n') or i>=len(s) or s[i] in '\r\n', (p,'old string ends mid-line',a[-60:],s[i:i+40])
        s=s.replace(a,b)
    open(p,'wb').write((('﻿' if bom else '')+s).encode())
