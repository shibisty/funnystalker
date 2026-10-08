# net720: PBR-текстуры ПМ -> X-Ray: альбедо (AO вмешан), _bump (R=sqrt(gloss), G=nz, B=ny, A=nx), _bump# (ошибка 0, высота 0.5)
import io, struct, numpy as np
from PIL import Image
SRC = '/mnt/user-data/uploads/source/'
N = 2048
def dxt5_mips(rgba):
    # DXT5 с полной цепочкой мипов: каждый уровень жмёт Pillow, заголовок берём от нулевого
    levels, img = [], Image.fromarray(rgba, 'RGBA'); hdr = None
    while True:
        bio = io.BytesIO(); img.save(bio, 'DDS', pixel_format='DXT5'); d = bio.getvalue()
        if hdr is None: hdr = bytearray(d[:128])
        levels.append(d[128:])
        if img.size[0] == 1 and img.size[1] == 1: break
        img = img.resize((max(1, img.size[0] // 2), max(1, img.size[1] // 2)), Image.LANCZOS)
    flags = struct.unpack_from('<I', hdr, 8)[0] | 0x20000 | 0x80000   # MIPMAPCOUNT | LINEARSIZE
    struct.pack_into('<I', hdr, 8, flags)
    struct.pack_into('<I', hdr, 20, len(levels[0]))
    struct.pack_into('<I', hdr, 28, len(levels))
    caps = struct.unpack_from('<I', hdr, 108)[0] | 0x1000 | 0x400008  # TEXTURE | COMPLEX | MIPMAP
    struct.pack_into('<I', hdr, 108, caps)
    return bytes(hdr) + b''.join(levels)
ld = lambda f: np.asarray(Image.open(SRC + f).convert('RGB').resize((N, N), Image.LANCZOS)).astype(np.float32) / 255
col = ld('T_PM_BaseColor.png'); orm = ld('T_PM_OcclusionRoughnessMetallic.png'); nrm = ld('T_PM_Normal.png')
ao, rough, metal = orm[..., 0], orm[..., 1], orm[..., 2]
print('ao', ao.mean(), 'rough', rough.mean(), rough.min(), rough.max(), 'metal', metal.mean())
alb = col * (1 - 0.6 * (1 - ao))[..., None]
a = np.dstack([alb, np.ones((N, N))])
n = nrm * 2 - 1; n /= np.linalg.norm(n, axis=-1, keepdims=True); n = n * 0.5 + 0.5
gloss = np.clip(1 - rough, 0, 1)
bump = np.dstack([np.sqrt(gloss), n[..., 2], n[..., 1], n[..., 0]])
bx = np.dstack([np.full((N, N), 0.5)] * 2 + [np.full((N, N), 0.5), np.full((N, N), 0.5)])
u8 = lambda x: (np.clip(x, 0, 1) * 255 + 0.5).astype(np.uint8)
for name, img in [('wpn_pm_pbr', a), ('wpn_pm_pbr_bump', bump), ('wpn_pm_pbr_bump#', bx)]:
    d = dxt5_mips(u8(img)); open('out/' + name + '.dds', 'wb').write(d); print(name, len(d))
