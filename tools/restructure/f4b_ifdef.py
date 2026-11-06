#!/usr/bin/env python3
# net1171 (F4b, doc/framework_plan.md §3.3): снять условную компиляцию GL и «не-DG» в коде: USE_OGL считается
# не определённым, XR_RENDER_DG - определённым. Блоки #if/#ifdef/#ifndef/#elif/#else/#endif разбираются как дерево,
# условие упрощается (defined(USE_OGL) -> 0, defined(XR_RENDER_DG) -> 1), ложные ветки удаляются, истинные
# раскрываются, неизвестные (USE_DX11, DEBUG, HAS_DX11_3...) остаются с упрощённым условием.
#   python3 tools/restructure/f4b_ifdef.py --dry-run   # сколько файлов/строк
#   python3 tools/restructure/f4b_ifdef.py
import os, re, sys, io, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_src as ms

DRY = '--dry-run' in sys.argv
NET = 'net1171'
ROOT, SRC = ms.ROOT, ms.SRC
KNOWN = {'USE_OGL': False, 'XR_RENDER_DG': True}
DIRS = ['Engine', 'Game', 'Apps', 'Tools', 'Tests', 'Core']
DIR_RE = re.compile(r'^(\s*#\s*)(if|ifdef|ifndef|elif|else|endif)\b(.*)$')

TOK = re.compile(r'\s*(defined\s*\(\s*\w+\s*\)|defined\s+\w+|&&|\|\||!|\(|\)|[^\s&|!()]+)')
def tokenize(s):
    s = s.split('//')[0]; s = re.sub(r'/\*.*?\*/', '', s).strip()
    return [t.strip() for t in TOK.findall(s)]
class P:
    def __init__(self, toks): self.t = toks; self.i = 0
    def peek(self): return self.t[self.i] if self.i < len(self.t) else None
    def take(self): self.i += 1; return self.t[self.i - 1]
    def expr(self): return self.orx()
    def orx(self):
        a = self.andx()
        while self.peek() == '||': self.take(); a = ('or', a, self.andx())
        return a
    def andx(self):
        a = self.notx()
        while self.peek() == '&&': self.take(); a = ('and', a, self.notx())
        return a
    def notx(self):
        if self.peek() == '!': self.take(); return ('not', self.notx())
        return self.atom()
    def atom(self):
        t = self.take()
        if t == '(':
            e = self.expr()
            if self.peek() == ')': self.take()
            return ('par', e)
        m = re.match(r'defined\s*\(?\s*(\w+)\s*\)?$', t)
        if m:
            n = m.group(1)
            if n in KNOWN: return ('const', KNOWN[n])
            return ('def', n)
        return ('raw', t)
def simp(e):
    k = e[0]
    if k == 'par':
        s = simp(e[1]); return s if s[0] in ('const', 'def', 'raw', 'par', 'not') else ('par', s)
    if k == 'not':
        s = simp(e[1])
        if s[0] == 'const': return ('const', not s[1])
        if s[0] == 'not': return s[1]
        return ('not', s)
    if k in ('and', 'or'):
        a, b = simp(e[1]), simp(e[2])
        if k == 'and':
            if a == ('const', False) or b == ('const', False): return ('const', False)
            if a == ('const', True): return b
            if b == ('const', True): return a
        else:
            if a == ('const', True) or b == ('const', True): return ('const', True)
            if a == ('const', False): return b
            if b == ('const', False): return a
        return (k, a, b)
    return e
def render(e):
    k = e[0]
    if k == 'const': return '1' if e[1] else '0'
    if k == 'def': return 'defined(%s)' % e[1]
    if k == 'raw': return e[1]
    if k == 'par': return '(' + render(e[1]) + ')'
    if k == 'not':
        inner = e[1]
        return '!' + (render(inner) if inner[0] in ('def', 'raw', 'par', 'const') else '(' + render(inner) + ')')
    return render(e[1]) + (' && ' if k == 'and' else ' || ') + render(e[2])
def has_known(cond): return any(k in cond for k in KNOWN)
def evaluate(kind, cond):
    if kind == 'ifdef': cond = 'defined(%s)' % cond.split('//')[0].strip()
    elif kind == 'ifndef': cond = '!defined(%s)' % cond.split('//')[0].strip()
    toks = tokenize(cond)
    if not toks: return None, cond
    try:
        e = simp(P(toks).expr())
    except Exception:
        return None, cond
    if e[0] == 'const': return e[1], None
    if not has_known(cond): return None, cond.split('//')[0].strip()
    return None, render(e)

def parse(lines):
    pos = 0
    def block(stop_at_branch):
        nonlocal pos
        nodes = []
        while pos < len(lines):
            m = DIR_RE.match(lines[pos])
            if m:
                kind = m.group(2)
                if kind in ('if', 'ifdef', 'ifndef'):
                    branches = []
                    indent = m.group(1)
                    cur_kind, cur_cond = kind, m.group(3)
                    pos += 1
                    while True:
                        body = block(True)
                        branches.append((cur_kind, cur_cond, indent, body))
                        m2 = DIR_RE.match(lines[pos]) if pos < len(lines) else None
                        if m2 is None: raise RuntimeError('нет #endif')
                        k2 = m2.group(2)
                        if k2 == 'endif': pos += 1; break
                        cur_kind, cur_cond = k2, m2.group(3); pos += 1
                    nodes.append(('cond', branches))
                    continue
                if kind in ('elif', 'else', 'endif'):
                    if stop_at_branch: return nodes
                    raise RuntimeError('лишний #' + kind)
            nodes.append(('line', lines[pos])); pos += 1
        return nodes
    return block(False)

def touches(branches):
    return any(has_known(c or '') for k, c, _, _ in branches)

def emit(nodes, out, stats):
    for n in nodes:
        if n[0] == 'line': out.append(n[1]); continue
        branches = n[1]
        if not touches(branches):
            for k, c, ind, body in branches:
                out.append(f'{ind}{k}{c}')
                emit(body, out, stats)
            out.append(f'{branches[0][2]}endif')
            continue
        stats['blocks'] += 1
        opened = False; done = False
        for k, c, ind, body in branches:
            if done: continue
            if k == 'else': v, txt = True, None
            else: v, txt = evaluate(k, c)
            if v is False: continue
            if v is True:
                if opened: out.append(f'{ind}else')
                emit(body, out, stats); done = True; continue
            out.append(f'{ind}{"elif" if opened else "if"} {txt}')
            opened = True
            emit(body, out, stats)
        if opened: out.append(f'{branches[0][2]}endif')

def process(path, stats):
    text, enc = ms.read(path)
    if text is None or not has_known(text): return
    nl = '\r\n' if '\r\n' in text else '\n'
    lines = [l.rstrip('\r') for l in text.split('\n')]
    try:
        nodes = parse(lines)
    except RuntimeError as e:
        stats['skip'].append(f'{os.path.relpath(path, ROOT)}: {e}'); return
    out = []
    emit(nodes, out, stats)
    new = nl.join(out)
    if new != nl.join(lines):
        stats['files'] += 1
        stats['lines'] += len(lines) - len(out)
        stats['changed'].append(os.path.relpath(path, ROOT))
        if not DRY:
            if not os.path.exists(path + '.bak_' + NET): shutil.copy2(path, path + '.bak_' + NET)
            ms.write(path, new, enc)

stats = {'files': 0, 'lines': 0, 'blocks': 0, 'skip': [], 'changed': []}
for d in DIRS:
    for dp, dns, fns in os.walk(os.path.join(SRC, d)):
        dns[:] = [x for x in dns if x not in ms.SKIP_DIRS]
        for fn in fns:
            if os.path.splitext(fn)[1].lower() in ('.cpp', '.h', '.hpp', '.inl', '.c') and '.bak_' not in fn:
                process(os.path.join(dp, fn), stats)
print('dry-run' if DRY else 'done', {k: v for k, v in stats.items() if k not in ('skip', 'changed')})
for s in stats['skip']: print('! пропущен', s)
with io.open(os.path.join(ROOT, 'tools', 'restructure', 'f4b_ifdef_log.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(stats['changed'] + [''] + ['! ' + s for s in stats['skip']]))
