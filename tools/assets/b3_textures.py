#!/usr/bin/env python3
# B3.0 (net377): замер текстур - форматы DDS, .thm (материал, bump), среднее альбедо по малому мипу.
# Только стандартная библиотека. Аргументы: <папка игры> [файл jsonl замера уровней - текстуры уровней]
import os, struct, sys, collections, json, time

def dds_info(path):
    with open(path, 'rb') as f:
        h = f.read(148)
    if len(h) < 128 or h[:4] != b'DDS ':
        return None
    height, width = struct.unpack_from('<II', h, 12)
    mips = max(1, struct.unpack_from('<I', h, 28)[0])
    pf_flags, fourcc, bits = struct.unpack_from('<I4sI', h, 80)
    caps2 = struct.unpack_from('<I', h, 112)[0]
    fmt = fourcc.decode('latin1') if pf_flags & 4 else ('RGBA%d' % bits if pf_flags & 0x40 else 'L/A%d' % bits)
    if fmt == 'DX10' and len(h) >= 148:
        fmt = 'DX10:%d' % struct.unpack_from('<I', h, 128)[0]
    cube = bool(caps2 & 0x200)
    return {'w': width, 'h': height, 'mips': mips, 'fmt': fmt, 'cube': cube, 'bits': bits}

def rgb565(c):
    return (((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)

def bc1_block(b, o):
    c0, c1, idx = struct.unpack_from('<HHI', b, o)
    p0, p1 = rgb565(c0), rgb565(c1)
    if c0 > c1:
        pal = [p0, p1, tuple((2 * a + c) // 3 for a, c in zip(p0, p1)), tuple((a + 2 * c) // 3 for a, c in zip(p0, p1))]
        alpha = [255] * 4
    else:
        pal = [p0, p1, tuple((a + c) // 2 for a, c in zip(p0, p1)), (0, 0, 0)]
        alpha = [255, 255, 255, 0]
    px = []
    for i in range(16):
        k = (idx >> (2 * i)) & 3
        px.append(pal[k] + (alpha[k],))
    return px

def bc3_alpha(b, o):
    a0, a1 = b[o], b[o + 1]
    bits = int.from_bytes(b[o + 2:o + 8], 'little')
    if a0 > a1:
        pal = [a0, a1] + [((6 - i) * a0 + (1 + i) * a1) // 7 for i in range(6)]
    else:
        pal = [a0, a1] + [((4 - i) * a0 + (1 + i) * a1) // 5 for i in range(4)] + [0, 255]
    return [pal[(bits >> (3 * i)) & 7] for i in range(16)]

def average(path, info):
    """Среднее по мипу не больше 8x8 (все блоки мипа): RGB 0..1 (sRGB как хранится), доля непрозрачных."""
    fmt = info['fmt']
    bpb = {'DXT1': 8, 'DXT3': 16, 'DXT5': 16}.get(fmt)
    if not bpb or info['cube']:
        return None
    w, h = info['w'], info['h']
    off = 128
    level = 0
    while level < info['mips'] - 1 and (w > 8 or h > 8):
        off += max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * bpb
        w, h = max(1, w // 2), max(1, h // 2); level += 1
    nb = max(1, (w + 3) // 4) * max(1, (h + 3) // 4)
    with open(path, 'rb') as f:
        f.seek(off); b = f.read(nb * bpb)
    if len(b) < nb * bpb:
        return None
    # без мипов (нижний уровень - вся текстура) - не больше 256 блоков, равномерно
    step = max(1, nb // 256)
    s = [0, 0, 0]; opaque = 0; n = 0
    for k in range(0, nb, step):
        o = k * bpb
        if fmt == 'DXT1':
            px = bc1_block(b, o)
        else:
            px = bc1_block(b, o + 8)
            if fmt == 'DXT5':
                al = bc3_alpha(b, o)
            else:
                bits = int.from_bytes(b[o:o + 8], 'little'); al = [((bits >> (4 * i)) & 15) * 17 for i in range(16)]
            px = [p[:3] + (a,) for p, a in zip(px, al)]
        for p in px:
            if p[3] >= 128:
                s[0] += p[0]; s[1] += p[1]; s[2] += p[2]; opaque += 1
            n += 1
    if not opaque:
        return {'rgb': (0, 0, 0), 'opaque': 0.0, 'mip': level}
    return {'rgb': tuple(round(c / opaque / 255, 3) for c in s), 'opaque': round(opaque / n, 3), 'mip': level, 'sampled': step > 1}

def thm_info(path):
    with open(path, 'rb') as f:
        buf = f.read()
    off = 0; ch = {}
    while off + 8 <= len(buf):
        cid, size = struct.unpack_from('<II', buf, off); ch[cid] = (off + 8, size); off += 8 + size
    r = {}
    if 0x0812 in ch:
        o = ch[0x0812][0]; r['fmt'], r['flags'] = struct.unpack_from('<II', buf, o)
        r['w'], r['h'] = struct.unpack_from('<II', buf, o + 20)
    if 0x0814 in ch:
        r['type'] = struct.unpack_from('<I', buf, ch[0x0814][0])[0]
    if 0x0816 in ch:
        r['material'], r['weight'] = struct.unpack_from('<If', buf, ch[0x0816][0])
    if 0x0817 in ch:
        o = ch[0x0817][0]; r['bump_h'], r['bump_mode'] = struct.unpack_from('<fI', buf, o)
        e = buf.index(b'\0', o + 8); r['bump'] = buf[o + 8:e].decode('cp1251', 'replace')
    if 0x0815 in ch:
        o = ch[0x0815][0]; e = buf.index(b'\0', o); r['detail'] = buf[o:e].decode('cp1251', 'replace')
    return r

def main():
    root = sys.argv[1]
    tex_root = os.path.join(root, 'gamedata', 'textures')
    used = None
    if len(sys.argv) > 2:
        used = set()
        for l in open(sys.argv[2], encoding='utf-8'):
            if l.startswith('{"level"'):
                pass  # имена текстур уровней в замере не сохраняются - берём всё дерево
    t0 = time.time()
    fmts = collections.Counter(); sizes = collections.Counter(); n_dds = 0; n_thm = 0
    mats = collections.Counter(); bump_modes = collections.Counter(); weights = []
    bumps = 0; bump_sharp = 0; with_thm = 0; cubes = 0
    samples = {}
    avg_ok = avg_fail = 0; avg_time = 0.0
    names = {}
    for d, _, files in os.walk(tex_root):
        for fn in files:
            p = os.path.join(d, fn)
            rel = os.path.relpath(p, tex_root).replace('/', '\\')
            base, ext = os.path.splitext(rel.lower())
            names.setdefault(base, {})[ext] = p
    for base, exts in names.items():
        if '.dds' in exts:
            n_dds += 1
            p = exts['.dds']
            info = dds_info(p)
            if not info:
                continue
            fmts[info['fmt']] += 1
            cubes += info['cube']
            sizes[max(info['w'], info['h'])] += 1
            if base.endswith('_bump'): bumps += 1
            if base.endswith('_bump#'): bump_sharp += 1
            if not base.endswith(('_bump', '_bump#')) and '.thm' in exts:
                with_thm += 1
            if not base.endswith(('_bump', '_bump#')):
                t = time.time(); a = average(p, info); avg_time += time.time() - t
                if a: avg_ok += 1
                else: avg_fail += 1
                if a and any(k in base for k in ('terrain_zaton', 'trees_bark_a_01', 'mtl_barrel_big_rust', 'trees_vetkagreen1', 'veh_uazik', 'wood_old_01', 'brick_wall_01', 'concrete')) and len(samples) < 12:
                    samples[base] = a
        if '.thm' in exts:
            n_thm += 1
            try:
                ti = thm_info(exts['.thm'])
            except Exception:
                continue
            if 'material' in ti:
                mats[ti['material']] += 1; weights.append(ti['weight'])
            if 'bump_mode' in ti:
                bump_modes[ti['bump_mode']] += 1
    out = {
        'dds': n_dds, 'thm': n_thm, 'diffuse_with_thm': with_thm, 'bump': bumps, 'bump#': bump_sharp, 'cube': cubes,
        'formats': fmts.most_common(12), 'max_side': sorted(sizes.items()),
        'thm_material': {['OrenNayar_Blin', 'Blin_Phong', 'Phong_Metal', 'Metal_OrenNayar'][k] if k < 4 else str(k): v for k, v in mats.items()},
        'thm_weight_avg': round(sum(weights) / len(weights), 3) if weights else None,
        'thm_bump_mode': dict(bump_modes),
        'albedo_ok': avg_ok, 'albedo_unsupported': avg_fail, 'albedo_ms_per_tex': round(avg_time / max(1, avg_ok + avg_fail) * 1000, 2),
        'albedo_samples': samples, 'seconds': round(time.time() - t0, 1),
    }
    print(json.dumps(out, ensure_ascii=False, indent=1))

if __name__ == '__main__':
    main()
