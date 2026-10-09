# net230 (M0/P0, 26.09)
"""Чтение .ogf/.omf X-Ray (ЗП) для переписи M0/P0. Форматы - по исходникам движка:
xrCore/FMesh.hpp, xrCore/Animation/SkeletonMotions.cpp, Layers/xrRender/SkeletonCustom.cpp,
xrCore/Animation/Bone.{hpp,cpp}."""
import struct
import numpy as np

OGF_HEADER, OGF_CHILDREN, OGF_S_BONE_NAMES, OGF_S_MOTIONS, OGF_S_SMPARAMS = 1, 9, 13, 14, 15
OGF_S_IKDATA, OGF_S_USERDATA, OGF_S_MOTION_REFS, OGF_S_MOTION_REFS2 = 16, 17, 19, 24

flTKeyPresent, flRKeyAbsent, flTKey16IsBit = 1, 2, 4
ESM = ["FX", "StopAtEnd", "NoMix", "SyncPart", "FootSteps", "RootMover", "Idle", "WeaponBone"]
FPS = 30.0


def chunks(d, o=0, end=None):
    end = len(d) if end is None else end
    out = {}
    while o + 8 <= end:
        cid, sz = struct.unpack_from("<II", d, o)
        assert not cid & 0x80000000, "сжатый чанк"
        out.setdefault(cid, []).append((o + 8, sz))
        o += 8 + sz
    return out


class R:
    def __init__(self, d, o=0):
        self.d, self.o = d, o

    def u8(self):
        v = self.d[self.o]; self.o += 1; return v

    def u16(self):
        v = struct.unpack_from("<H", self.d, self.o)[0]; self.o += 2; return v

    def u32(self):
        v = struct.unpack_from("<I", self.d, self.o)[0]; self.o += 4; return v

    def f(self, n=1):
        v = struct.unpack_from("<%df" % n, self.d, self.o); self.o += 4 * n
        return v[0] if n == 1 else v

    def sz(self):
        e = self.d.index(b"\0", self.o); s = self.d[self.o:e].decode("cp1251"); self.o = e + 1; return s

    def line(self):  # IReader::r_string - до \r\n
        e = self.d.index(b"\r\n", self.o); s = self.d[self.o:e].decode("cp1251"); self.o = e + 2; return s

    def raw(self, n):
        v = self.d[self.o:self.o + n]; self.o += n; return v


def read_smparams(d, off):
    r = R(d, off)
    vers = r.u16()
    parts = []
    for _ in range(r.u16()):
        name = r.sz()
        bones = []
        for _ in range(r.u16()):
            bones.append((r.sz(), r.u32()))
        parts.append((name, bones))
    mdefs = []
    for _ in range(r.u16()):
        name = r.sz(); flags = r.u32()
        bone_or_part, motion = r.u16(), r.u16()
        speed, power, accrue, falloff = r.f(4)
        marks = []
        if vers >= 4:
            for _ in range(r.u32()):
                mn = r.line(); cnt = r.u32(); r.o += 8 * cnt  # интервалы (float, float)
                marks.append((mn, cnt))
        mdefs.append(dict(name=name.lower(), flags=flags, part=bone_or_part, motion=motion, marks=marks))
    return vers, parts, mdefs


def read_motions(d, off, size, nbones, decode=False):
    """Движения из OGF_S_MOTIONS. nbones - кости в порядке файла (m_idx).
    decode=True - вернуть ключи: список (name, len, [(flags, q[len,4] float, t[len,3] float)])."""
    ch = chunks(d, off, off + size)
    cnt = struct.unpack_from("<I", d, ch[0][0][0])[0]
    out = []
    for m in range(cnt):
        o, sz = ch[m + 1][0]
        r = R(d, o)
        name = r.sz(); n = r.u32()
        tracks = []
        for b in range(nbones):
            fl = r.u8()
            if fl & flRKeyAbsent:
                q = np.frombuffer(r.raw(8), dtype="<i2").reshape(1, 4); rn = 1
            else:
                r.u32(); q = np.frombuffer(r.raw(8 * n), dtype="<i2").reshape(n, 4); rn = n
            if fl & flTKeyPresent:
                r.u32()
                if fl & flTKey16IsBit:
                    t = np.frombuffer(r.raw(6 * n), dtype="<i2").reshape(n, 3)
                else:
                    t = np.frombuffer(r.raw(3 * n), dtype="i1").reshape(n, 3)
                sizeT = np.array(r.f(3), dtype=np.float32); initT = np.array(r.f(3), dtype=np.float32)
                tn = n
            else:
                initT = np.array(r.f(3), dtype=np.float32); t = None; sizeT = None; tn = 1
            if decode:
                qf = q.astype(np.float32) / 32767.0
                tf = (t.astype(np.float32) * sizeT + initT) if t is not None else initT.reshape(1, 3)
                tracks.append((fl, qf, tf))
            else:
                tracks.append((fl, rn, tn))
        assert r.o == o + sz, (name, r.o - o, sz)
        out.append((name, n, tracks))
    return out


def read_omf(path, decode=False):
    d = open(path, "rb").read()
    ch = chunks(d)
    vers, parts, mdefs = read_smparams(d, ch[OGF_S_SMPARAMS][0][0])
    nb = sum(len(b) for _, b in parts)
    mo, ms = ch[OGF_S_MOTIONS][0]
    return dict(vers=vers, parts=parts, mdefs=mdefs, nbones=nb, motions=read_motions(d, mo, ms, nb, decode), size=len(d))


SHAPE = ["none", "box", "sphere", "cylinder"]
JOINT = ["rigid", "cloth", "joint", "wheel", "none", "slider"]


def read_ogf(path, decode=False):
    d = open(path, "rb").read()
    ch = chunks(d)
    hdr = R(d, ch[OGF_HEADER][0][0]); hdr.u8(); mtype = hdr.u8()
    res = dict(type=mtype, size=len(d), bones=[], refs=[], embedded=None, userdata="")
    if OGF_S_BONE_NAMES in ch:
        r = R(d, ch[OGF_S_BONE_NAMES][0][0])
        for _ in range(r.u32()):
            name = r.sz().lower(); parent = r.sz().lower(); r.raw(60)
            res["bones"].append(dict(name=name, parent=parent))
    if OGF_S_IKDATA in ch:
        r = R(d, ch[OGF_S_IKDATA][0][0])
        for b in res["bones"]:
            vers = r.u32(); b["mtl"] = r.sz()
            stype, sflags = struct.unpack_from("<HH", d, r.o); r.o += 112
            jtype = r.u32(); lim = r.f(12); spring, damp = r.f(2); ikfl = r.u32(); bf, bt = r.f(2)
            fr = r.f() if vers > 0 else 0.0
            rot = r.f(3); pos = r.f(3); mass = r.f(); com = r.f(3)
            b.update(shape=stype, shape_flags=sflags, joint=jtype, limits=lim, ik_flags=ikfl,
                     break_force=bf, break_torque=bt, friction=fr, mass=mass, bind_rot=rot, bind_pos=pos)
    if OGF_S_MOTION_REFS in ch:
        res["refs"] = [s for s in R(d, ch[OGF_S_MOTION_REFS][0][0]).sz().split(",") if s]
    elif OGF_S_MOTION_REFS2 in ch:
        r = R(d, ch[OGF_S_MOTION_REFS2][0][0])
        res["refs"] = [r.sz() for _ in range(r.u32())]
    if OGF_S_SMPARAMS in ch and OGF_S_MOTIONS in ch:
        vers, parts, mdefs = read_smparams(d, ch[OGF_S_SMPARAMS][0][0])
        nb = sum(len(b) for _, b in parts)
        mo, ms = ch[OGF_S_MOTIONS][0]
        res["embedded"] = dict(vers=vers, parts=parts, mdefs=mdefs, nbones=nb, motions=read_motions(d, mo, ms, nb, decode))
    if OGF_S_USERDATA in ch:
        o, s = ch[OGF_S_USERDATA][0]
        res["userdata"] = d[o:o + s].split(b"\0")[0].decode("cp1251", "replace")
    return res
