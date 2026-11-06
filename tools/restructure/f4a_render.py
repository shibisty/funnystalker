#!/usr/bin/env python3
# net1170 (F4a, doc/framework_plan.md §3.3): рендер - два каталога и два проекта. GL (xrRenderPC_GL, xrRenderGL) и
# проект xrRender_R4 сняты; xrRender_R2 -> xrRender/pipeline, xrRenderPC_R4 (что компилирует DG) -> xrRender/pipeline,
# xrRenderDX11 -> xrRender/rhi, xrRenderPC_DG -> xrRender/dg; проект xrRender_DG -> xrRender (xrRender.dll),
# xrRender_Null -> xrRenderNull (xrRenderNull.dll). Пути переписывает move_src.py.
#   python3 tools/restructure/f4a_render.py --dry-run
#   python3 tools/restructure/f4a_render.py
import os, re, io, sys, uuid, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_src as ms

DRY = '--dry-run' in sys.argv
ms.DRY = DRY
NET = 'net1170'
ROOT, SRC = ms.ROOT, ms.SRC
R = 'Engine/Render/'
ms.MOVES = [(R + 'xrRenderPC_DG/xrRender_DG.vcxproj', R + 'xrRender/xrRender.vcxproj'),
            (R + 'xrRenderPC_DG/xrRender_DG.vcxproj.filters', R + 'xrRender/xrRender.vcxproj.filters'),
            (R + 'xrRenderNull/xrRender_Null.vcxproj', R + 'xrRenderNull/xrRenderNull.vcxproj'),
            (R + 'xrRenderNull/xrRender_Null.vcxproj.filters', R + 'xrRenderNull/xrRenderNull.vcxproj.filters'),
            (R + 'xrRender_R2', R + 'xrRender/pipeline'),
            (R + 'xrRenderPC_R4', R + 'xrRender/pipeline'),
            (R + 'xrRenderDX11', R + 'xrRender/rhi'),
            (R + 'xrRenderPC_DG', R + 'xrRender/dg')]
ms.MOVES.sort(key=lambda m: -len(m[0]))
ms.DIR_ALIAS = {}
TRASH = os.path.join(ROOT, '_to_delete', NET)
log = []

def P(*a):
    p = os.path.join(SRC, *a)
    if os.path.exists(p): return p
    new = ms.map_rel(ms.norm(os.path.join(*a)))
    return os.path.join(SRC, new) if new and os.path.exists(os.path.join(SRC, new)) else p
def rd(p):
    t, e = ms.read(p)
    if t is None: raise RuntimeError('не читается ' + p)
    return t, e
def wr(p, t, e, bak=True):
    if DRY: return
    if bak and os.path.exists(p) and not os.path.exists(p + '.bak_' + NET):
        shutil.copy2(p, p + '.bak_' + NET)
    ms.write(p, t, e)
def edit(p, fn, bak=True):
    if not os.path.exists(p):
        log.append('! нет файла ' + os.path.relpath(p, ROOT)); return False
    t, e = rd(p); n = fn(t)
    if n != t:
        wr(p, n, e, bak); log.append('правка ' + os.path.relpath(p, ROOT))
    return n != t
def trash(p, name=None):
    if not os.path.exists(p): return
    log.append('в _to_delete: ' + os.path.relpath(p, ROOT))
    if DRY: return
    os.makedirs(TRASH, exist_ok=True)
    dst = os.path.join(TRASH, name or (os.path.basename(os.path.dirname(p)) + '_' + os.path.basename(p)))
    if os.path.exists(dst): dst += '.' + str(uuid.uuid4())[:8]
    shutil.move(p, dst)

# ---------------------------------------------------------------- 1. снять GL и R4-only (до переноса, чтобы не было коллизий)
trash(P(*(R + 'xrRenderGL').split('/')), 'xrRenderGL')
trash(P(*(R + 'xrRenderPC_GL').split('/')), 'xrRenderPC_GL')
for f in ('xrRender_R4.cpp', 'xrRender_R4.vcxproj', 'xrRender_R4.vcxproj.filters', 'stdafx.cpp', 'stdafx.h', 'CMakeLists.txt', 'packages.config'):
    trash(P(*(R + 'xrRenderPC_R4').split('/'), f), 'xrRenderPC_R4_' + f)

# ---------------------------------------------------------------- 2. перенос и переписывание путей
stats = {'includes': 0, 'proj': 0, 'sln': 0, 'cmake': 0, 'py': 0, 'files': 0, 'moved': 0}
changed = []
for p in ms.iter_files():
    text, enc = ms.read(p)
    if text is None: continue
    old_dir = ms.norm(os.path.dirname(p))
    new_abs = ms.map_abs(p)
    new_dir = ms.norm(os.path.dirname(new_abs)) if new_abs else old_dir
    fn = os.path.basename(p); ext = os.path.splitext(fn)[1].lower()
    if fn.endswith('.sln'): out = ms.rewrite_sln(text, stats)
    elif fn.endswith(('.vcxproj', '.filters', '.user')) or ext in ('.props', '.targets'): out = ms.rewrite_msbuild(text, old_dir, new_dir, stats)
    elif fn == 'CMakeLists.txt' or ext == '.cmake': out = ms.rewrite_cmake(text, old_dir, new_dir, stats)
    elif ext == '.py': out = ms.rewrite_py(text, stats)
    else: out = ms.rewrite_includes(text, old_dir, new_dir, stats)
    if out != text:
        stats['files'] += 1; changed.append(ms.norm(os.path.relpath(p, ROOT)))
        if not DRY: ms.write(p, out, enc)
def merge_move(src, dst):
    if not os.path.exists(dst):
        os.makedirs(os.path.dirname(dst), exist_ok=True); os.rename(src, dst); return
    for n in os.listdir(src):
        s, d = os.path.join(src, n), os.path.join(dst, n)
        if os.path.isdir(s) and os.path.isdir(d): merge_move(s, d)
        else:
            if os.path.exists(d): raise RuntimeError('коллизия при слиянии: ' + d)
            os.rename(s, d)
    try: os.rmdir(src)
    except OSError: log.append('! не удалён пустой каталог ' + src)
for old, new in sorted(ms.MOVES, key=lambda m: (len(m[0].split('/')), m[0]), reverse=True):  # файлы раньше каталогов
    s, d = os.path.join(SRC, old), os.path.join(SRC, new)
    if not os.path.exists(s): continue
    stats['moved'] += 1
    if not DRY: merge_move(s, d)

# ---------------------------------------------------------------- 3. проекты и точки входа
XR = P(*(R + 'xrRender').split('/')); XN = P(*(R + 'xrRenderNull').split('/'))
edit(P(*(R + 'xrRenderPC_DG').split('/'), 'xrRender_DG.vcxproj'), lambda t: t.replace('<RootNamespace>xrRender_DG</RootNamespace>', '<RootNamespace>xrRender</RootNamespace>'))
edit(P(*(R + 'xrRenderNull').split('/'), 'xrRender_Null.vcxproj'), lambda t: t.replace('<RootNamespace>xrRender_Null</RootNamespace>', '<RootNamespace>xrRenderNull</RootNamespace>'))
REF_RE = re.compile(r'\s*<ProjectReference Include="[^"]*[\\/](?:xrRender_GL|xrRender_R4)\.vcxproj"[^>]*(?:/>|>.*?</ProjectReference>)', re.S)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn.endswith('.vcxproj') and '.bak_' not in fn:
            edit(os.path.join(dp, fn), lambda t: REF_RE.sub('', t), bak=False)
def entry(t):
    t = re.sub(r'^#\s*define XR_WITH_RENDER_R4[^\n]*\n', '', t, flags=re.M)
    t = re.sub(r'^#\s*define XR_WITH_RENDER_GL[^\n]*\n', '', t, flags=re.M)
    t = re.sub(r'^#if defined\(XR_PLATFORM_WINDOWS\) && defined\(XR_WITH_RENDER_R4\)\r?\n.*?\r?\n#endif\r?\n', '', t, flags=re.M | re.S)
    t = re.sub(r'^#ifdef XR_WITH_RENDER_GL\r?\n.*?\r?\n#endif\r?\n', '', t, flags=re.M | re.S)
    return t.replace('// net774 (A3.0): набор модулей рендера - XR_RENDERERS (xray_build.props); без него (CMake) - все, как раньше',
                     '// net774 (A3.0): набор модулей рендера - XR_RENDERERS (xray_build.props); без него (CMake) - все.\n// net1170 (F4a): остались два модуля - xrRender (DG: Diligent, d3d12/vulkan) и xrRenderNull; GL и старый R4 сняты')
edit(P('Apps', 'xr_3da', 'entry_point.cpp'), entry)
edit(P('Apps', 'xrSdk', 'xrSdk.cpp'), entry)
def props(t):
    t = t.replace("<XR_RENDERERS Condition=\"'$(XR_RENDERERS)'==''\">DG;GL;Null</XR_RENDERERS>", "<XR_RENDERERS Condition=\"'$(XR_RENDERERS)'==''\">DG;Null</XR_RENDERERS><!-- net1170 (F4a): GL и R4 сняты -->")
    t = re.sub(r'^\s*<XrRendererDefines Condition="\$\(XR_RENDERERS\.Contains\(\'(?:R4|GL)\'\)\)">[^\n]*\n', '', t, flags=re.M)
    return t
edit(P('xray_build.props'), props)
GUIDS = ['{AC9B12ED-A2D7-4337-A981-5BD8430E96D8}', '{2C5AF8C8-96A6-45B2-860B-5E9C9911DDD6}']
def sln(t):
    for g in GUIDS:
        t = re.sub(r'Project\("\{[0-9A-F-]+\}"\) = "[^"]+", "[^"]+", "' + re.escape(g) + r'"\r?\n(?:.*?\r?\n)*?EndProject\r?\n', '', t, flags=re.I)
        t = re.sub(r'^\s*' + re.escape(g) + r'[^\r\n]*\r?\n', '', t, flags=re.M | re.I)
    t = t.replace('= "xrRender_DG", "Engine\\Render\\xrRender\\xrRender.vcxproj"', '= "xrRender", "Engine\\Render\\xrRender\\xrRender.vcxproj"')
    return t.replace('= "xrRender_Null", "Engine\\Render\\xrRenderNull\\xrRenderNull.vcxproj"', '= "xrRenderNull", "Engine\\Render\\xrRenderNull\\xrRenderNull.vcxproj"')
edit(P('engine.sln'), sln)
# CMake
def render_cmake(t):
    t = re.sub(r'^\s*add_subdirectory\(xrRenderPC_R4\)[^\n]*\n', '', t, flags=re.M)
    t = re.sub(r'^\s*add_subdirectory\(xrRenderPC_GL\)[^\n]*\n', '', t, flags=re.M)
    return t
edit(P(*(R + 'CMakeLists.txt').split('/')), render_cmake)
# tools/deps
def scan_py(t):
    return re.sub(r'"Engine/Render/xrRender", "Engine/Render/xrRenderDX11", "Engine/Render/xrRenderGL",\s*\n\s*"Engine/Render/xrRenderPC_GL", "Engine/Render/xrRenderPC_R4", "Engine/Render/xrRenderPC_DG",\s*\n\s*"Engine/Render/xrRender_R2", "Engine/Render/xrRenderNull"\]\),',
                  '"Engine/Render/xrRender", "Engine/Render/xrRenderNull"]),  # net1170 (F4a): два модуля рендера', t)
edit(os.path.join(ROOT, 'tools', 'deps', 'scan_includes.py'), scan_py)

print('dry-run' if DRY else 'done', stats)
with io.open(os.path.join(ROOT, 'tools', 'restructure', 'f4a_render_log.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(log + ['', 'переписаны:'] + changed))
print('\n'.join(log[:40])); print('... записей в логе:', len(log), 'переписано файлов:', len(changed))
