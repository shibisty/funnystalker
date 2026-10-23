#!/usr/bin/env python3
"""D0 (destruction_plan.md): опись - что разрушаемо, материалы статики, тонкие стены, взрывчатка.
usage: d0_census.py <gamedata> <out.md> [levels...]"""
import os, re, struct, sys, collections, math
import numpy as np

GD = sys.argv[1]; OUT = sys.argv[2]
LEVELS = sys.argv[3:] or ['zaton', 'jupiter', 'pripyat', 'jupiter_underground', 'labx8']
out = []
def P(*a): out.append(' '.join(str(x) for x in a))

# ---------- gamemtl.xr ----------
def chunks(buf, off=0, end=None):
    end = len(buf) if end is None else end
    while off + 8 <= end:
        cid, sz = struct.unpack_from('<II', buf, off)
        yield cid & 0x7fffffff, off + 8, sz
        off += 8 + sz
def cstr(buf, off):
    e = buf.index(b'\0', off); return buf[off:e].decode('cp1251'), e + 1
FL = {0:'Breakable',2:'Bounceable',7:'Passable',8:'Dynamic',9:'Liquid',12:'ActorObstacle',13:'NoRicoshet',29:'Shootable',30:'Transparent'}
mtl = {}
b = open(os.path.join(GD, 'gamemtl.xr'), 'rb').read()
for cid, o, sz in chunks(b):
    if cid != 0x1002: continue
    for _, mo, msz in chunks(b, o, o + sz):
        m = {}
        for c2, o2, s2 in chunks(b, mo, mo + msz):
            if c2 == 0x1000:
                m['id'] = struct.unpack_from('<I', b, o2)[0]; m['name'], _ = cstr(b, o2 + 4)
            elif c2 == 0x1001: m['flags'] = struct.unpack_from('<I', b, o2)[0]
            elif c2 == 0x1003: m['shoot'], m['bdmg'], m['vis'], m['snd'] = struct.unpack_from('<4f', b, o2)
            elif c2 == 0x1007: m['density'] = struct.unpack_from('<f', b, o2)[0]
            elif c2 == 0x1008: m['shoot_mp'] = struct.unpack_from('<f', b, o2)[0]
        if 'id' in m: mtl[m['id']] = m
def fl(m): return ','.join(v for k, v in FL.items() if m.get('flags', 0) >> k & 1)

def mclass(name):
    n = name.lower()
    for k, ws in [('стекло', ['glass']), ('дерево', ['wood', 'tree', 'bush']), ('кирпич', ['brick']),
                  ('бетон', ['concrete', 'beton', 'stone', 'asphalt', 'tile']), ('металл', ['metal', 'iron', 'tin', 'pipe', 'setka']),
                  ('земля', ['earth', 'dirt', 'grass', 'sand', 'mud', 'gravel', 'water', 'ground']), ('ткань/прочее', ['cloth', 'fabric', 'rubber', 'plastic', 'flesh'])]:
        if any(w in n for w in ws): return k
    return 'прочее'

# ---------- level.cform ----------
def cform(level):
    f = os.path.join(GD, 'levels', level, 'level.cform')
    if not os.path.exists(f): return None
    d = open(f, 'rb').read()
    ver, nv, nt = struct.unpack_from('<III', d, 0)
    v = np.frombuffer(d, np.float32, nv * 3, 36).reshape(-1, 3)
    t = np.frombuffer(d, np.uint32, nt * 4, 36 + nv * 12).reshape(-1, 4)
    return v, t

def thin_walls(v, idx, mats, area, nrm):
    """вертикальные плоскости: кластер (материал, азимут 2°, смещение 2 см); пара встречных плоскостей 3-80 см -
    стена с толщиной. Возврат: площадь пар по материалу, гистограмма толщин, число панелей > 2 м^2."""
    vert = np.abs(nrm[:, 1]) < 0.2
    ii = np.nonzero(vert)[0]
    n = nrm[ii]; c = (v[idx[ii, 0]] + v[idx[ii, 1]] + v[idx[ii, 2]]) / 3
    az = np.degrees(np.arctan2(n[:, 2], n[:, 0])) % 360
    azb = np.round(az / 2).astype(np.int64) % 180
    d = (n * c).sum(1)
    db = np.round(d / 0.02).astype(np.int64)
    key = (mats[ii].astype(np.int64) << 40) | (azb << 30) | (db + (1 << 29))
    order = np.argsort(key, kind='stable'); key = key[order]
    starts = np.r_[0, np.nonzero(np.diff(key))[0] + 1]; ends = np.r_[starts[1:], len(key)]
    # касательная плоскости (горизонтальная) и высота
    tdir = np.stack([-np.sin(np.radians(azb * 2.0)), np.zeros(len(azb)), np.cos(np.radians(azb * 2.0))], 1)
    u = (c * tdir).sum(1); h = c[:, 1]
    cl = {}
    a_ii = area[ii]
    for s, e in zip(starts, ends):
        o = order[s:e]; k = int(key[s])
        cl[k] = (float(a_ii[o].sum()), float(u[o].min()), float(u[o].max()), float(h[o].min()), float(h[o].max()), int(mats[ii[o[0]]]), int(azb[o[0]]), int(db[o[0]]))
    by = collections.defaultdict(list)
    for k, cv in cl.items(): by[(cv[5], cv[6])].append(cv)
    pair_area = collections.Counter(); thick = collections.defaultdict(collections.Counter); panels = collections.Counter(); used = set()
    for (m, a), lst in by.items():
        opp = by.get((m, (a + 90) % 180))
        if not opp: continue
        od = {cv[7]: cv for cv in opp}
        for cv in lst:
            if cv[0] < 0.5: continue
            # встречная: d' = -(d - t) -> db' = -db + t/0.02
            best = None
            for tb in range(2, 41):
                o2 = od.get(-cv[7] + tb)
                if o2 and o2[0] >= 0.5:
                    # перекрытие по u: у встречной плоскости касательная противоположна
                    u0, u1 = -o2[2], -o2[1]
                    ov = max(0., min(cv[2], u1) - max(cv[1], u0)) * max(0., min(cv[4], o2[4]) - max(cv[3], o2[3]))
                    if ov > 0.3 * min((cv[2]-cv[1])*(cv[4]-cv[3]), (o2[2]-o2[1])*(o2[4]-o2[3])) and ov > 0.25:
                        best = (tb * 0.02, min(cv[0], o2[0])); break
            if best:
                ar = best[1] / 2  # пара считается с обеих сторон
                pair_area[m] += ar; thick[m][min(int(best[0] / 0.1), 7)] += ar
                if best[1] > 2: panels[m] += 0.5
    return pair_area, thick, panels

P('# D0 — опись для плана разрушений\n')
P('Скрипт: `tools/destruction/d0_census.py`. Площади — м², по `level.cform` (физическая статика уровня).\n')
if os.environ.get('D0_PART') != 'rest':
    P('## 1. Материалы статики уровней\n')
glob_thick_cls = collections.defaultdict(collections.Counter)
glob_area = collections.Counter(); glob_thin = collections.Counter(); glob_thick = collections.Counter(); glob_pan = collections.Counter()
for lv in (LEVELS if os.environ.get('D0_PART') != 'rest' else []):
    r = cform(lv)
    if r is None: P(f'- {lv}: нет level.cform'); continue
    v, t = r
    idx = t[:, :3].astype(np.int64); mats = (t[:, 3] & 0x3fff).astype(np.int64)
    p0, p1, p2 = v[idx[:, 0]], v[idx[:, 1]], v[idx[:, 2]]
    cr = np.cross(p1 - p0, p2 - p0); ln = np.linalg.norm(cr, axis=1); area = ln * 0.5
    nrm = cr / np.maximum(ln, 1e-12)[:, None]
    vert = np.abs(nrm[:, 1]) < 0.2
    P(f'### {lv} — {len(t)} треугольников, {len(v)} вершин\n')
    P('| материал | класс | флаги | треуг. | площадь | из неё вертикальная | стены с толщиной 3–80 см (площадь стены) | панелей > 2 м² |')
    P('|---|---|---|---|---|---|---|---|')
    pa, th, pn = thin_walls(v, idx, mats, area, nrm)
    for mm_, hh in th.items():
        for th_k, th_v in hh.items(): glob_thick[th_k] += th_v; glob_thick_cls[mclass(mtl.get(mm_, {'name': '?'})['name'])][th_k] += th_v
    rows = []
    for m in np.unique(mats):
        sel = mats == m; mm = mtl.get(int(m), {'name': f'?{m}'})
        rows.append((float(area[sel].sum()), mm['name'], mclass(mm['name']), fl(mm), int(sel.sum()), float(area[sel & vert].sum()), pa.get(int(m), 0.), pn.get(int(m), 0)))
        glob_area[mclass(mm['name'])] += float(area[sel & vert].sum()); glob_thin[mclass(mm['name'])] += pa.get(int(m), 0.); glob_pan[mclass(mm['name'])] += pn.get(int(m), 0)
    for a, nm, k, f, nt, va, ta, np_ in sorted(rows, reverse=True):
        P(f'| {nm} | {k} | {f} | {nt} | {a:,.0f} | {va:,.0f} | {ta:,.0f} | {np_:.0f} |'.replace(',', ' '))
    P('')
P('### Итог по классам (все уровни выше)\n')
P('| класс | вертикальная площадь | стены с толщиной | панелей > 2 м² |'); P('|---|---|---|---|')
for k in sorted(glob_area, key=lambda k: -glob_area[k]):
    P(f'| {k} | {glob_area[k]:,.0f} | {glob_thin[k]:,.0f} | {glob_pan[k]:.0f} |'.replace(',', ' '))
P('\nТолщина стен по классам (площадь, м²):\n')
for k, hh in glob_thick_cls.items():
    P(f'- {k}: ' + ', '.join(f'{b*10}–{b*10+10} см {hh[b]:,.0f}'.replace(',', ' ') for b in sorted(hh)))
P('\nТолщина стен, все (площадь): ' + ', '.join(f'{k*10}–{k*10+10} см: {glob_thick[k]:,.0f}'.replace(',', ' ') for k in sorted(glob_thick)) + '\n')

# ---------- ltx ----------
SECT = {}; PAR = {}; SRC = {}
def load_ltx(path, seen=set()):
    path = os.path.normpath(path)
    if path in seen or not os.path.exists(path): return
    seen.add(path); cur = None
    for line in open(path, 'rb').read().decode('cp1251', 'replace').splitlines():
        line = line.split(';')[0].strip()
        if not line: continue
        mi = re.match(r'#include\s+"([^"]+)"', line)
        if mi:
            inc = mi.group(1).replace('\\', '/')
            if '*' in inc:
                import glob as g
                for f in sorted(g.glob(os.path.join(os.path.dirname(path), inc))): load_ltx(f, seen)
            else: load_ltx(os.path.join(os.path.dirname(path), inc), seen)
            continue
        ms = re.match(r'\[([^\]]+)\]\s*(?::\s*(.*))?', line)
        if ms:
            cur = ms.group(1).strip().lower(); SECT.setdefault(cur, {}); SRC[cur] = os.path.relpath(path, GD)
            PAR[cur] = [x.strip().lower() for x in (ms.group(2) or '').split(',') if x.strip()]
            continue
        if cur and '=' in line:
            k, val = line.split('=', 1); SECT[cur][k.strip().lower()] = val.strip()
        elif cur: SECT[cur][line.strip().lower()] = ''
load_ltx(os.path.join(GD, 'configs', 'system.ltx'))
def get(s, k, depth=0):
    if s not in SECT or depth > 20: return None
    if k in SECT[s]: return SECT[s][k]
    for p in PAR.get(s, []):
        r = get(p, k, depth + 1)
        if r is not None: return r
    return None

PART = os.environ.get('D0_PART', 'all')
if PART == 'levels':
    open(OUT, 'w', encoding='utf-8').write('\n'.join(out) + '\n'); print('written', OUT); sys.exit(0)
if PART == 'rest': out.clear()
P('## 2. Взрывчатка (конфиги, с наследованием)\n')
P('| секция | класс | blast | blast_r | frags | frags_r | frag_hit | файл |'); P('|---|---|---|---|---|---|---|---|')
for s in sorted(SECT):
    if get(s, 'blast_r') is None: continue
    if s.startswith('mp_') : continue
    P(f'| {s} | {get(s,"class")} | {get(s,"blast")} | {get(s,"blast_r")} | {get(s,"frags")} | {get(s,"frags_r")} | {get(s,"frag_hit")} | {SRC.get(s)} |')
P('')

# ---------- all.spawn ----------
P('## 3. Объекты в all.spawn (по секциям интересных классов)\n')
CLS = {'O_DSTR_S': 'разрушаемый физобъект', 'O_BRKBL': 'ломкий (стекло)', 'O_PHYS_S': 'физобъект'}
sec_cls = {s: get(s, 'class') for s in SECT}
sp = open(os.path.join(GD, 'spawns', 'all.spawn'), 'rb').read()
strs = [(m.start(), m.group().decode('cp1251', 'replace')) for m in re.finditer(rb'[\x20-\x7e\xc0-\xff\\]{3,}(?=\x00)', sp)]
cnt = collections.Counter(); vis = collections.defaultdict(collections.Counter); lvlc = collections.defaultdict(collections.Counter)
BREAKV = ['skelet_crash', 'hospital_arka', 'veh_niva_u_01', 'veh_uaz_u_01', 'veh_uaz_u_02', 'veh_zaz_u_01']
brk_models = collections.Counter()
for i, (off, s) in enumerate(strs):
    c = sec_cls.get(s.lower())
    if c not in CLS: continue
    name = strs[i + 1][1] if i + 1 < len(strs) else ''
    v = next((x for o, x in strs[i + 1:i + 8] if '\\' in x and o - off < 2000), '').lstrip('\u044f')
    cnt[s.lower()] += 1; vis[c][v.lower()] += 1
    pre = name.split('_')[0] if '_' in name else '?'
    lvlc[c][pre] += 1
    for bv in BREAKV:
        if bv in v.lower(): brk_models[v.lower()] += 1
P('| класс | что | экземпляров | по префиксу уровня |'); P('|---|---|---|---|')
for c, what in CLS.items():
    tot = sum(vis[c].values())
    P(f'| {c} | {what} | {tot} | ' + ', '.join(f'{k} {n}' for k, n in lvlc[c].most_common(8)) + ' |')
P('')
for c in ['O_DSTR_S', 'O_BRKBL']:
    P(f'**{c}** — модели (top 25): ' + '; '.join(f'`{k or "?"}` {n}' for k, n in vis[c].most_common(25)) + '\n')
P('**O_PHYS_S** — модели (top 30): ' + '; '.join(f'`{k or "?"}` {n}' for k, n in vis['O_PHYS_S'].most_common(30)) + '\n')
P('**Модели с ломкими костями (net276) среди спавна:** ' + ('; '.join(f'`{k}` {n}' for k, n in brk_models.most_common()) or 'нет') + '\n')
P('## 4. Материалы gamemtl.xr\n')
P('| id | имя | класс | флаги | стрельба (пробитие) | видимость | звук | плотность |'); P('|---|---|---|---|---|---|---|---|')
for i, m in sorted(mtl.items()):
    P(f'| {i} | {m["name"]} | {mclass(m["name"])} | {fl(m)} | {m.get("shoot",0):.2f} | {m.get("vis",0):.2f} | {m.get("snd",0):.2f} | {m.get("density",0):.0f} |')
open(OUT, 'w', encoding='utf-8').write('\n'.join(out) + '\n')
print('written', OUT, len(out), 'lines')
