#!/usr/bin/env python3
# net880 (GD0, doc/gpu_driven_plan.md): статика уровней для GPU-driven - буферы вершин, форматы, классы шейдеров
# (blender) по треугольникам и видимым, оценка числа кластеров 64/124. Только стандартная библиотека; формат - b3_inventory.
# Запуск: python gd0_inventory.py <корень игры> [уровень ...]
import os, sys, json, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from b3_inventory import read_level, read_geom

STATIC = ('normal', 'progressive')

def level_report(d, name):
    lv = read_level(os.path.join(d, 'level'))
    g = read_geom(os.path.join(d, 'level.geom'))
    shaders = lv['shaders']
    vb = g['vb'] if g else []
    decls = collections.Counter(tuple(b['decl']) for b in vb)
    by_cls = collections.defaultdict(lambda: [0, 0, 0])  # видимых, треугольников, кластеров (124 тр.)
    tex_per_row = collections.Counter()
    per_visual = []
    vb_used = collections.Counter()
    for v in lv['visuals']:
        t = v.get('type')
        if t not in STATIC or 'g' not in v:
            continue
        tris = v['g'][5] // 3
        if t == 'progressive' and 'swi' in v:
            tris = v['swi'][1]
        sh = shaders[v['shader']] if v.get('shader', 0) < len(shaders) else '?'
        cls = sh.split('/', 1)[0]
        ntex = len([x for x in (sh.split('/', 1)[1].split(',') if '/' in sh else []) if x])
        c = by_cls[cls]
        c[0] += 1; c[1] += tris; c[2] += (tris + 123) // 124
        tex_per_row[ntex] += 1
        per_visual.append(tris)
        vb_used[v['g'][0]] += 1
    per_visual.sort()
    tot_tris = sum(c[1] for c in by_cls.values())
    cls_sorted = sorted(by_cls.items(), key=lambda kv: -kv[1][1])
    cover = 0; n95 = 0
    for k, c in cls_sorted:
        cover += c[1]; n95 += 1
        if cover >= 0.95 * tot_tris:
            break
    q = lambda p: per_visual[min(len(per_visual) - 1, int(p * len(per_visual)))] if per_visual else 0
    return {
        'level': name,
        'static_visuals': len(per_visual), 'static_tris': tot_tris,
        'clusters_124': sum(c[2] for c in by_cls.values()),
        'tris_per_visual_p10_p50_p90_max': [q(0.1), q(0.5), q(0.9), per_visual[-1] if per_visual else 0],
        'vb_count': len(vb), 'vb_verts_max': max((b['verts'] for b in vb), default=0),
        'vb_verts_total': sum(b['verts'] for b in vb), 'vb_strides': sorted({b['stride'] for b in vb}),
        'vertex_formats': len(decls), 'vb_used_by_static': len(vb_used),
        'textures_per_shader_row': dict(tex_per_row),
        'classes': len(by_cls), 'classes_for_95pct_tris': n95,
        'top_classes': [(k, c[0], c[1], round(100.0 * c[1] / max(tot_tris, 1), 1)) for k, c in cls_sorted[:12]],
    }

def main():
    root = sys.argv[1]
    only = set(sys.argv[2:])
    ld = os.path.join(root, 'gamedata', 'levels')
    for name in sorted(os.listdir(ld)):
        if only and name not in only:
            continue
        d = os.path.join(ld, name)
        if not os.path.exists(os.path.join(d, 'level')):
            continue
        try:
            print(json.dumps(level_report(d, name), ensure_ascii=False), flush=True)
        except Exception as e:
            print(json.dumps({'level': name, 'error': repr(e)}), flush=True)

if __name__ == '__main__':
    main()
