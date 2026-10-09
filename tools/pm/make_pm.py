import sys; sys.path.insert(0, '.')
from pm2ogf import *
G = '/mnt/user-data/uploads/stalker/Call of Pripyat/gamedata/meshes/dynamics/weapons/wpn_pm/'
parts = load_parts('/mnt/user-data/uploads/source/SM_PM_Ammo_9x18.fbx')
OFF = np.array([-0.0008, -0.0703, 0.0424])
# кости худа: 1 body, 2 breachblock, 3 cartridge, 4 nipple, 5 trigger, 6 wpn_silencer
HUDMAP = [(1, ['SM_PM_Frame']), (2, ['SM_PM_Slide', 'SM_PM_Safety']),
          (3, ['SM_PM_Magazine', 'SM_PM_Mag_P', 'SM_PM_Magazine_S_O']), (4, ['SM_PM_Hammer']), (5, ['SM_PM_Trigger'])]
def old_bone_child(b, bone, newbone=None):
    p = ogf.parts(b)[0]; I = p['i']; V = p['v']
    if 'swi' in p:   # прогрессивная сетка: берём только полный LOD (первая запись SWI)
        off, nt, nv = struct.unpack_from('<IHH', p['swi'], 20); I = I[off:off + nt * 3]
    tri = [I[i:i+3] for i in range(0, len(I), 3) if all(V[j][14] == bone for j in I[i:i+3])]
    used = sorted({j for t in tri for j in t}); rm = {j: k for k, j in enumerate(used)}
    verts = [(np.array(V[j][0:3]), np.array(V[j][3:6]), np.array(V[j][6:9]), np.array(V[j][9:12]),
              np.array(V[j][12:14]), V[j][14] if newbone is None else newbone) for j in used]
    return verts, [tuple(rm[j] for j in t) for t in tri], p['tex']
def stats(name, verts, index):
    P = np.array([v[0] for v in verts]); print(name, 'verts', len(verts), 'tris', len(index), P.min(0).round(4), P.max(0).round(4))

# --- худ
b = open(G + 'wpn_pm_hud.ogf', 'rb').read()
tb = [(bone, [t for n in names for t in parts[n]]) for bone, names in HUDMAP]
v, i = build(tb, OFF); stats('hud new', v, i)
c0 = child_chunk(v, i, 'wpn\\wpn_pm_pbr', 'models\\weapons')
sv, si, stex = old_bone_child(b, 6); stats('hud silencer', sv, si)
c1 = child_chunk(sv, si, *stex)
write_ogf(G + 'wpn_pm_hud.ogf', 'out/wpn_pm_hud.ogf', [c0, c1])
# --- мир: та же геометрия, масштаб 1.075 и сдвиг (подобраны по глушителю), всё на wpn_body (0)
S = 1.075; O = np.array([-0.001, 0.085, -0.0163])
w = open(G + 'wpn_pm.ogf', 'rb').read()
wv = [(p * S + O, n, t, bb, uv, 0) for p, n, t, bb, uv, bone in v]
stats('world new', wv, i)
c0 = child_chunk(wv, i, 'wpn\\wpn_pm_pbr', 'models\\weapons')
sv, si, stex = old_bone_child(w, 2); stats('world silencer', sv, si)
c1 = child_chunk(sv, si, *stex)
write_ogf(G + 'wpn_pm.ogf', 'out/wpn_pm.ogf', [c0, c1])
