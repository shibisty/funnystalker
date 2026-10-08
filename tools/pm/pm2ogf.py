# net720: ПМ (FBX, PBR) -> OGF худа X-Ray: части - на кости прежней модели (скелет, анимации и ссылки - прежние),
# оси FBX (z вверх, ствол к -y, правая система) -> X-Ray (y вверх, ствол к +z, левая): (x, y, z) -> (-x, z, -y)
import sys, struct, numpy as np
sys.path.insert(0, '.')
import fbx, ogf

def load_parts(fn):
    r, _ = fbx.load(fn)
    obj = r.first('Objects')
    geo = {c.props[0]: c for c in obj.ch if c.name == 'Geometry'}
    mod = {c.props[0]: c for c in obj.ch if c.name == 'Model'}
    con = [c.props for c in r.first('Connections').ch]
    g2m = {a: b for t, a, b in con if a in geo and b in mod}
    out = {}
    for gid, g in geo.items():
        m = mod[g2m[gid]]
        name = m.props[1].split('\x00')[0]
        p70 = {p.props[0]: p.props[4:] for p in m.first('Properties70').ch}
        t = np.array(p70.get('Lcl Translation', [0, 0, 0]), float) / 100.0
        V = np.array(g.first('Vertices').props[0], float).reshape(-1, 3)
        Rz = np.array([[0, 1, 0], [-1, 0, 0], [0, 0, 1]], float)   # Lcl Rotation z -90
        W = V @ Rz.T + t
        pvi = g.first('PolygonVertexIndex').props[0]
        ln = g.first('LayerElementNormal'); lu = g.first('LayerElementUV')
        def layer(L, key, idxkey, dim):
            data = np.array(L.first(key).props[0], float).reshape(-1, dim)
            mapping = L.first('MappingInformationType').props[0]
            ref = L.first('ReferenceInformationType').props[0]
            idx = np.array(L.first(idxkey).props[0]) if ref == 'IndexToDirect' else None
            return data, mapping, idx
        Nd, Nmap, Nidx = layer(ln, 'Normals', 'NormalsIndex', 3)
        Ud, Umap, Uidx = layer(lu, 'UV', 'UVIndex', 2)
        polys, cur = [], []
        for k, i in enumerate(pvi):
            if i < 0:
                cur.append((~i, k)); polys.append(cur); cur = []
            else:
                cur.append((i, k))
        def pick(data, mapping, idx, vi, pk):
            j = pk if mapping == 'ByPolygonVertex' else vi
            if idx is not None:
                j = idx[j]
            return data[j]
        tris = []
        for poly in polys:
            vs = [(W[vi], pick(Nd, Nmap, Nidx, vi, pk) @ Rz.T, pick(Ud, Umap, Uidx, vi, pk)) for vi, pk in poly]
            for a in range(1, len(vs) - 1):
                tris.append((vs[0], vs[a], vs[a + 1]))
        out[name] = tris
    return out

AX = np.array([[-1, 0, 0], [0, 0, 1], [0, -1, 0]], float)   # FBX -> X-Ray

def build(tris_by_bone, offset, flip_green=False):
    # уникальные вершины (позиция, нормаль, uv, кость), треугольники с обходом X-Ray (cross(e1, e2) . N > 0)
    verts, index, key = [], [], {}
    for bone, tris in tris_by_bone:
        for tri in tris:
            vv = []
            for P, N, UV in tri:
                p = AX @ P + offset
                n = AX @ N; n /= max(np.linalg.norm(n), 1e-12)
                uv = (UV[0], 1.0 - UV[1])
                k = (round(p[0], 6), round(p[1], 6), round(p[2], 6), round(n[0], 4), round(n[1], 4), round(n[2], 4),
                     round(uv[0], 5), round(uv[1], 5), bone)
                if k not in key:
                    key[k] = len(verts); verts.append([p, n, np.array(uv), bone])
                vv.append(key[k])
            a, b, c = vv
            e = np.cross(verts[b][0] - verts[a][0], verts[c][0] - verts[a][0])
            if np.dot(e, verts[a][1] + verts[b][1] + verts[c][1]) < 0:
                b, c = c, b
            index.append((a, b, c))
    # касательные: T = dP/du, B = dP/dv (как в прежней модели), ортогонализация к N
    T = np.zeros((len(verts), 3)); Bt = np.zeros((len(verts), 3))
    for a, b, c in index:
        P0, P1, P2 = verts[a][0], verts[b][0], verts[c][0]
        U0, U1, U2 = verts[a][2], verts[b][2], verts[c][2]
        e1, e2 = P1 - P0, P2 - P0
        du1, dv1 = U1 - U0; du2, dv2 = U2 - U0
        det = du1 * dv2 - du2 * dv1
        if abs(det) < 1e-14:
            continue
        tu = (e1 * dv2 - e2 * dv1) / det; tv = (e2 * du1 - e1 * du2) / det
        for i in (a, b, c):
            T[i] += tu; Bt[i] += tv
    out = []
    for i, (p, n, uv, bone) in enumerate(verts):
        t = T[i] - n * np.dot(n, T[i]); t /= max(np.linalg.norm(t), 1e-12)
        bb = Bt[i] - n * np.dot(n, Bt[i]) - t * np.dot(t, Bt[i]); bb /= max(np.linalg.norm(bb), 1e-12)
        if np.linalg.norm(Bt[i]) < 1e-12:
            bb = np.cross(n, t)
        if flip_green:
            bb = -bb
        out.append((p, n, t, bb, uv, bone))
    return out, index

def child_chunk(verts, index, tex, shader):
    P = np.array([v[0] for v in verts])
    mn, mx = P.min(0), P.max(0); c = (mn + mx) / 2; r = float(np.linalg.norm(P - c, axis=1).max())
    hdr = struct.pack('<BBH', 4, 5, 0) + struct.pack('<6f', *mn, *mx) + struct.pack('<4f', *c, r)
    t = (tex + '\0' + shader + '\0').encode('cp1251')
    vb = struct.pack('<II', 1, len(verts)) + b''.join(
        struct.pack('<12f2fI', *v[0], *v[1], *v[2], *v[3], *v[4], v[5]) for v in verts)
    ib = struct.pack('<I', len(index) * 3) + b''.join(struct.pack('<3H', *t3) for t3 in index)
    ch = lambda cid, d: struct.pack('<II', cid, len(d)) + d
    return ch(1, hdr) + ch(2, t) + ch(3, vb) + ch(4, ib), mn, mx

def write_ogf(src, dst, children):
    b = open(src, 'rb').read()
    out = b''
    mn = np.array([1e9] * 3); mx = -mn
    kids = b''
    for i, (data, a, z) in enumerate(children):
        kids += struct.pack('<II', i, len(data)) + data
        mn = np.minimum(mn, a); mx = np.maximum(mx, z)
    for cid, d in ogf.chunks(b):
        if cid == 1:
            c = (mn + mx) / 2; r = float(np.linalg.norm(mx - c))
            d = d[:4] + struct.pack('<6f', *mn, *mx) + struct.pack('<4f', *c, r) + d[44:]
        if cid == 9:
            d = kids
        out += struct.pack('<II', cid, len(d)) + d
    open(dst, 'wb').write(out)
