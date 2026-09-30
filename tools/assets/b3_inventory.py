#!/usr/bin/env python3
# B3.0 (net377): замер ресурсов уровней - статика, LOD, деревья, шейдеры и текстуры.
# Только стандартная библиотека; читает level, level.geom, level.geomx, level.cform.
import os, struct, sys, collections, json

CFS_COMPRESS = 0x80000000
MT = {0:'normal',1:'hierarchy',2:'progressive',3:'skel_anim',4:'skel_pm',5:'skel_st',6:'lod',7:'tree_st',
      8:'pe',9:'pg',10:'skel_rigid',11:'tree_pm',12:'fluid'}
DECL_SIZE = {0:4,1:8,2:12,3:16,4:4,5:4,6:4,7:8,8:4,9:4,10:8,11:4,12:8,13:4,14:4,15:4,16:8}

def chunks(buf, off=0, end=None):
    end = len(buf) if end is None else end
    out = {}
    while off + 8 <= end:
        cid, size = struct.unpack_from('<II', buf, off)
        out.setdefault(cid, []).append((off + 8, size))
        off += 8 + size
    return out

def read_level(path):
    with open(path, 'rb') as f:
        buf = f.read()
    top = chunks(buf)
    compressed = [c for c in top if c & CFS_COMPRESS]
    res = {'compressed_chunks': [hex(c) for c in compressed]}
    # шейдеры
    shaders = []
    if 2 in top:
        o, s = top[2][0]
        n = struct.unpack_from('<I', buf, o)[0]; p = o + 4
        for _ in range(n):
            e = buf.index(b'\0', p); shaders.append(buf[p:e].decode('cp1251', 'replace')); p = e + 1
    res['shaders'] = shaders
    visuals = []
    if 3 in top:
        o, s = top[3][0]
        sub = chunks(buf, o, o + s)
        for idx in sorted(sub):
            vo, vs = sub[idx][0]
            ch = chunks(buf, vo, vo + vs)
            v = {'i': idx}
            if 1 in ch:
                ho = ch[1][0][0]
                ver, typ, shid = struct.unpack_from('<BBH', buf, ho)
                bb = struct.unpack_from('<6f', buf, ho + 4); bs = struct.unpack_from('<4f', buf, ho + 28)
                v.update(type=MT.get(typ, str(typ)), shader=shid, bb=bb, r=bs[3])
            if 21 in ch:
                go = ch[21][0][0]
                v['g'] = struct.unpack_from('<6I', buf, go)
            if 22 in ch:
                fo, fs = ch[22][0]; fch = chunks(buf, fo, fo + fs)
                if 21 in fch: v['gx'] = struct.unpack_from('<6I', buf, fch[21][0][0])
                if 6 in fch:
                    so = fch[6][0][0]; cnt = struct.unpack_from('<I', buf, so + 16)[0]
                    v['xswi'] = [struct.unpack_from('<IHH', buf, so + 20 + 8 * k) for k in (0, cnt - 1)] if cnt else []
            if 6 in ch:
                so = ch[6][0][0]; cnt = struct.unpack_from('<I', buf, so + 16)[0]
                sws = [struct.unpack_from('<IHH', buf, so + 20 + 8 * k) for k in range(cnt)]
                v['swi'] = (cnt, sws[0][1] if sws else 0, sws[-1][1] if sws else 0)
            if 20 in ch:
                v['swic'] = struct.unpack_from('<I', buf, ch[20][0][0])[0]
            if 10 in ch:
                co = ch[10][0][0]; cnt = struct.unpack_from('<I', buf, co)[0]
                v['children'] = list(struct.unpack_from('<%dI' % cnt, buf, co + 4))
            if 12 in ch:
                to = ch[12][0][0]; m = struct.unpack_from('<16f', buf, to)
                sx = (m[0]**2 + m[1]**2 + m[2]**2) ** 0.5
                v['tree_scale'] = sx
            if 11 in ch:
                v['lod'] = True
            visuals.append(v)
    res['visuals'] = visuals
    res['sectors'] = len(chunks(buf, *(lambda t: (t[0], t[0] + t[1]))(top[8][0]))) if 8 in top else 0
    res['portals_bytes'] = top[4][0][1] if 4 in top else 0
    res['lights_bytes'] = top[6][0][1] if 6 in top else 0
    return res

def read_geom(path):
    if not os.path.exists(path):
        return None
    res = {'vb': [], 'ib': [], 'swis': None, 'bytes': os.path.getsize(path)}
    with open(path, 'rb') as f:
        data = f.read()
    top = chunks(data)
    if 9 in top:
        o, s = top[9][0]; n = struct.unpack_from('<I', data, o)[0]; p = o + 4
        for _ in range(n):
            decl = []
            while True:
                st, off, typ, meth, usage, ui = struct.unpack_from('<HHBBBB', data, p); p += 8
                if st == 0xFF: break
                decl.append((off, typ, usage, ui))
            stride = max(off + DECL_SIZE.get(t, 0) for off, t, u, ui in decl) if decl else 0
            vc = struct.unpack_from('<I', data, p)[0]; p += 4 + vc * stride
            res['vb'].append({'verts': vc, 'stride': stride, 'decl': [(t, u, ui) for _, t, u, ui in decl]})
    if 10 in top:
        o, s = top[10][0]; n = struct.unpack_from('<I', data, o)[0]; p = o + 4
        for _ in range(n):
            ic = struct.unpack_from('<I', data, p)[0]; p += 4 + ic * 2
            res['ib'].append(ic)
    if 11 in top:
        o, s = top[11][0]; n = struct.unpack_from('<I', data, o)[0]; p = o + 4
        items = []
        for _ in range(n):
            cnt = struct.unpack_from('<I', data, p + 16)[0]
            first = struct.unpack_from('<IHH', data, p + 20) if cnt else (0, 0, 0)
            last = struct.unpack_from('<IHH', data, p + 20 + 8 * (cnt - 1)) if cnt else (0, 0, 0)
            items.append((cnt, first[1], last[1])); p += 20 + 8 * cnt
        res['swis'] = items
    return res

def cform_header(path):
    if not os.path.exists(path):
        return None
    with open(path, 'rb') as f:
        h = f.read(4 + 4 + 4 + 24)
    ver, vc, fc = struct.unpack_from('<III', h)
    return {'version': ver, 'verts': vc, 'tris': fc}

def summarize(name, lv, g, gx, cf):
    V = lv['visuals']
    types = collections.Counter(v.get('type') for v in V)
    shaders = lv['shaders']
    tris_full = tris_low = 0
    tris_fast = 0
    by_type_tris = collections.Counter()
    by_tex_tris = collections.Counter()
    tree_meshes = set(); tree_inst = 0
    swis = g['swis'] if g else None
    for v in V:
        t = v.get('type')
        if 'g' not in v:
            continue
        icount = v['g'][5]
        full = icount // 3
        low = full
        if t == 'progressive' and 'swi' in v:
            full, low = v['swi'][1], v['swi'][2]
        if t == 'tree_pm' and swis and 'swic' in v and v['swic'] < len(swis):
            c, f, l = swis[v['swic']]; full, low = f, l
        tris_full += full; tris_low += low
        by_type_tris[t] += full
        if 'gx' in v:
            tris_fast += v['gx'][5] // 3
        sh = shaders[v['shader']] if v.get('shader', 0) < len(shaders) else '?'
        tex = sh.split('/', 1)[1] if '/' in sh else sh
        by_tex_tris[tex.split(',')[0]] += full
        if t in ('tree_st', 'tree_pm'):
            tree_inst += 1
            tree_meshes.add((v['g'][0], v['g'][1], v['g'][3], v['g'][4]))
    lod_children = sum(len(v.get('children', [])) for v in V if v.get('type') == 'lod')
    textures = set()
    engine_shaders = collections.Counter()
    for sh in shaders:
        if '/' in sh:
            s, tl = sh.split('/', 1)
            engine_shaders[s] += 1
            for t in tl.split(','):
                if t: textures.add(t)
    out = {
        'level': name,
        'visuals': len(V), 'types': dict(types),
        'tris_full': tris_full, 'tris_coarsest': tris_low, 'tris_fastpath': tris_fast,
        'tris_by_type': dict(by_type_tris),
        'tree_instances': tree_inst, 'tree_unique_meshes': len(tree_meshes),
        'lod_groups': types.get('lod', 0), 'lod_children': lod_children,
        'shaders': len(shaders), 'textures': len(textures), 'engine_shaders': len(engine_shaders),
        'top_engine_shaders': engine_shaders.most_common(8),
        'top_textures_by_tris': by_tex_tris.most_common(8),
        'sectors': lv['sectors'],
        'geom': None if not g else {'bytes': g['bytes'], 'vb': len(g['vb']), 'verts': sum(b['verts'] for b in g['vb']),
                                    'strides': sorted({b['stride'] for b in g['vb']}),
                                    'indices': sum(g['ib']), 'swis': len(g['swis'] or [])},
        'geomx': None if not gx else {'bytes': gx['bytes'], 'verts': sum(b['verts'] for b in gx['vb']),
                                      'strides': sorted({b['stride'] for b in gx['vb']}), 'indices': sum(gx['ib'])},
        'cform': cf, 'compressed_chunks': lv['compressed_chunks'],
    }
    return out, textures

def main():
    root = sys.argv[1]
    levels_dir = os.path.join(root, 'gamedata', 'levels')
    rows = []; all_tex = set()
    for name in sorted(os.listdir(levels_dir)):
        d = os.path.join(levels_dir, name)
        if not os.path.exists(os.path.join(d, 'level')):
            continue
        try:
            lv = read_level(os.path.join(d, 'level'))
            g = read_geom(os.path.join(d, 'level.geom'))
            gx = read_geom(os.path.join(d, 'level.geomx'))
            cf = cform_header(os.path.join(d, 'level.cform'))
            row, tex = summarize(name, lv, g, gx, cf)
            all_tex |= tex
            rows.append(row)
            print(json.dumps(row, ensure_ascii=False), flush=True)
        except Exception as e:
            print(json.dumps({'level': name, 'error': repr(e)}), flush=True)
    print(json.dumps({'unique_textures_all_levels': len(all_tex)}))

if __name__ == '__main__':
    main()
