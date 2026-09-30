# B3.0 (net377): сколько треугольников останется у прокси (meshoptimizer, упрощение с абсолютной ошибкой),
# по видимым уровня и слиянием по секторам. Нужны numpy и meshoptimizer, собранный в разделяемую библиотеку:
#   g++ -O2 -shared -fPIC -o libmeshopt.so meshoptimizer/src/*.cpp
# Запуск: python3 b3_proxy_measure.py <папка уровня> <путь к libmeshopt.so|meshoptimizer.dll>
import struct, sys, time, ctypes, collections
import numpy as np
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import b3_inventory as inv

lib = ctypes.CDLL(sys.argv[2])
lib.meshopt_simplify.restype = ctypes.c_size_t
lib.meshopt_simplify.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t,
                                 ctypes.c_size_t, ctypes.c_size_t, ctypes.c_float, ctypes.c_uint, ctypes.POINTER(ctypes.c_float)]
lib.meshopt_simplifySloppy.restype = ctypes.c_size_t
lib.meshopt_simplifySloppy.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t,
                                       ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_float, ctypes.POINTER(ctypes.c_float)]
ABS = 1 << 2

D = sys.argv[1]
lv = inv.read_level(D + '/level')

def load_geom(path):
    data = open(path, 'rb').read()
    top = inv.chunks(data)
    vbs = []; ibs = []
    o, s = top[9][0]; n = struct.unpack_from('<I', data, o)[0]; p = o + 4
    for _ in range(n):
        decl = []
        while True:
            st, off, typ, meth, usage, ui = struct.unpack_from('<HHBBBB', data, p); p += 8
            if st == 0xFF: break
            decl.append((off, typ, usage))
        stride = max(off + inv.DECL_SIZE[t] for off, t, u in decl)
        pos_off = [off for off, t, u in decl if u == 0][0]
        vc = struct.unpack_from('<I', data, p)[0]; p += 4
        raw = np.frombuffer(data, dtype=np.uint8, count=vc * stride, offset=p).reshape(vc, stride)
        pos = raw[:, pos_off:pos_off + 12].copy().view(np.float32).reshape(vc, 3)
        vbs.append(pos); p += vc * stride
    o, s = top[10][0]; n = struct.unpack_from('<I', data, o)[0]; p = o + 4
    for _ in range(n):
        ic = struct.unpack_from('<I', data, p)[0]; p += 4
        ibs.append(np.frombuffer(data, dtype=np.uint16, count=ic, offset=p)); p += ic * 2
    swis = []
    if 11 in top:
        o, s = top[11][0]; n = struct.unpack_from('<I', data, o)[0]; p = o + 4
        for _ in range(n):
            cnt = struct.unpack_from('<I', data, p + 16)[0]
            swis.append([struct.unpack_from('<IHH', data, p + 20 + 8 * k) for k in range(cnt)]); p += 20 + 8 * cnt
    return vbs, ibs, swis

t0 = time.time()
G = load_geom(D + '/level.geom'); X = load_geom(D + '/level.geomx')
print('loaded %.1fs' % (time.time() - t0))

def mesh_of(v):
    """(позиции float32 Nx3, индексы uint32) - сварено по позиции; быстрый путь (geomx), если есть."""
    t = v.get('type')
    if 'gx' in v and t in ('normal', 'progressive'):
        vbid, vbase, vcnt, ibid, ibase, icnt = v['gx']; vbs, ibs, swis = X
        if t == 'progressive' and 'xswi' in v and v['xswi']:
            off, nt, nv = v['xswi'][0]; ibase += off; icnt = nt * 3
    else:
        vbid, vbase, vcnt, ibid, ibase, icnt = v['g']; vbs, ibs, swis = G
        if t == 'progressive' and 'swi' in v:
            icnt = v['swi'][1] * 3
        if t == 'tree_pm' and 'swic' in v:
            off, nt, nv = G[2][v['swic']][0]; ibase += off; icnt = nt * 3
    idx = ibs[ibid][ibase:ibase + icnt].astype(np.uint32) + vbase
    pos = vbs[vbid]
    used, inverse = np.unique(idx, return_inverse=True)
    p = pos[used]
    # сварка по позиции (швы UV и нормалей - не граница для прокси)
    q, remap = np.unique(np.round(p, 4), axis=0, return_inverse=True)
    return q.astype(np.float32), remap.reshape(-1)[inverse].astype(np.uint32)

def simplify(pos, idx, err_abs, sloppy=False):
    pos = np.ascontiguousarray(pos, dtype=np.float32); idx = np.ascontiguousarray(idx, dtype=np.uint32)
    dst = np.empty_like(idx); e = ctypes.c_float()
    if sloppy:
        n = lib.meshopt_simplifySloppy(dst.ctypes.data, idx.ctypes.data, idx.size, pos.ctypes.data, len(pos), 12, None, 0, err_abs, ctypes.byref(e))
    else:
        n = lib.meshopt_simplify(dst.ctypes.data, idx.ctypes.data, idx.size, pos.ctypes.data, len(pos), 12, 0, err_abs, ABS, ctypes.byref(e))
    return n // 3

V = lv['visuals']
ERRS = [0.02, 0.05, 0.15]
stats = collections.defaultdict(lambda: [0] * (2 + len(ERRS) + 1))
tree_cache = {}
t0 = time.time()
for v in V:
    t = v.get('type')
    if 'g' not in v or t not in ('normal', 'progressive', 'tree_st', 'tree_pm'):
        continue
    key = (v['g'][0], v['g'][1], v['g'][3], v['g'][4]) if t.startswith('tree') else None
    if key and key in tree_cache:
        r = tree_cache[key]
    else:
        pos, idx = mesh_of(v)
        r = [len(idx) // 3] + [simplify(pos, idx, e) for e in ERRS] + [simplify(pos, idx, 0.15, True)]
        if key: tree_cache[key] = r
    s = stats[t]; s[0] += 1
    for k, x in enumerate(r): s[1 + k] += x
print('per-visual %.1fs' % (time.time() - t0))
tot = [0] * (1 + len(ERRS) + 1)
print('type | visuals | tris | ' + ' | '.join('simplify %gm' % e for e in ERRS) + ' | sloppy 0.15m')
for t, s in stats.items():
    print(t, '|', s[0], '|', s[1], '|', ' | '.join('%d (%.0f%%)' % (x, 100 * x / s[1]) for x in s[2:]))
    for k in range(len(tot)): tot[k] += s[1 + k]
print('TOTAL |', tot[0], '|', ' | '.join('%d (%.0f%%)' % (x, 100 * x / tot[0]) for x in tot[1:]))
print('unique tree meshes', len(tree_cache))

# --- по секторам: статика (normal/progressive) сектора - одним мешем
import itertools
buf = open(D + '/level', 'rb').read()
top = inv.chunks(buf)
o, s = top[8][0]
sectors = inv.chunks(buf, o, o + s)
roots = []
for sid in sorted(sectors):
    so, ss = sectors[sid][0]
    sc = inv.chunks(buf, so, so + ss)
    if 2 in sc:
        roots.append(struct.unpack_from('<I', buf, sc[2][0][0])[0])
def leaves(i, out):
    v = V[i]
    if v.get('type') in ('hierarchy', 'lod'):
        for c in v.get('children', []): leaves(c, out)
    else:
        out.append(i)
t0 = time.time()
tot2 = [0, 0, 0, 0]
seen = set()
for r in roots:
    L = []; leaves(r, L)
    P = []; I = []; base = 0
    for i in L:
        v = V[i]
        if v.get('type') not in ('normal', 'progressive') or i in seen: continue
        seen.add(i)
        p, idx = mesh_of(v); P.append(p); I.append(idx + base); base += len(p)
    if not P: continue
    pos = np.concatenate(P); idx = np.concatenate(I)
    q, remap = np.unique(np.round(pos, 3), axis=0, return_inverse=True)
    idx = remap.reshape(-1)[idx].astype(np.uint32); pos = q.astype(np.float32)
    tot2[0] += len(idx) // 3
    for k, e in enumerate(ERRS): tot2[1 + k] += simplify(pos, idx, e)
print('by sector %.1fs, sectors %d' % (time.time() - t0, len(roots)))
print('static by sector |', tot2[0], '|', ' | '.join('%d (%.0f%%)' % (x, 100 * x / tot2[0]) for x in tot2[1:]))
