#!/usr/bin/env python3
# net1167 (F1b, doc/framework_plan.md §4): Include/* -> xrEngine/api (xrAPI.h -> xrCore), xrNetServer -> xrCore/net,
# xrServerEntities -> xrGame/entities, xr_area*/xrXRC* -> xrEngine (долг cdb -> Include). Пути переписывает move_src.py.
#   python3 tools/restructure/f1b_core.py --dry-run
#   python3 tools/restructure/f1b_core.py
import os, re, io, sys, uuid, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_src as ms

DRY = '--dry-run' in sys.argv
ms.DRY = DRY
NET = 'net1167'
ROOT, SRC = ms.ROOT, ms.SRC
AREA = ['xr_area.h', 'xr_area.cpp', 'xr_area_query.cpp', 'xr_area_raypick.cpp', 'xrXRC.h', 'xrXRC.cpp']
ms.MOVES = [('Core/Include/xrAPI/xrAPI.h', 'Core/xrCore/xrAPI.h'),
            ('Core/Include/xrEngine', 'Engine/xrEngine/api/engine'),
            ('Core/Include/xrRender', 'Engine/xrEngine/api/render'),
            ('Core/Include/editor', 'Engine/xrEngine/api/editor'),
            ('Engine/xrNetServer', 'Core/xrCore/net'),
            ('Game/xrServerEntities', 'Game/xrGame/entities')] + \
           [('Core/xrCore/cdb/' + f, 'Engine/xrEngine/' + f) for f in AREA]
ms.MOVES.sort(key=lambda m: -len(m[0]))
ms.DIR_ALIAS = {}
TRASH = os.path.join(ROOT, '_to_delete', NET)
log = []

def P(*a):
    p = os.path.join(SRC, *a)
    if os.path.exists(p): return p
    rel = ms.norm(os.path.join(*a))
    new = ms.map_rel(rel)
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
    t, e = rd(p); n = fn(t)
    if n != t:
        wr(p, n, e, bak); log.append('правка ' + os.path.relpath(p, ROOT))
    return n != t
def trash(p):
    if not os.path.exists(p): return
    log.append('в _to_delete: ' + os.path.relpath(p, ROOT))
    if DRY: return
    os.makedirs(TRASH, exist_ok=True)
    dst = os.path.join(TRASH, os.path.basename(os.path.dirname(p)) + '_' + os.path.basename(p))
    if os.path.exists(dst): dst += '.' + str(uuid.uuid4())[:8]
    shutil.move(p, dst)

ITEM_RE = re.compile(r'<(ClCompile|ClInclude)\s+Include="([^"]+)"\s*(/>|>)')
def items(vcx):
    t, _ = rd(vcx)
    return [(k, v) for k, v, _ in ITEM_RE.findall(t)]
netvcx = P('Engine', 'xrNetServer', 'xrNetServer.vcxproj')
if not os.path.exists(netvcx):
    for c in os.listdir(TRASH) if os.path.isdir(TRASH) else []:
        if c.endswith('xrNetServer.vcxproj'): netvcx = os.path.join(TRASH, c)
net_items = items(netvcx)

# ---------------------------------------------------------------- 1. правки исходников (до переноса)
for p in ms.iter_files():
    if not p.endswith(('.h', '.hpp', '.cpp', '.inl')): continue
    t, e = rd(p)
    if 'XRNETSERVER_API' in t:
        wr(p, t.replace('XRNETSERVER_API', 'XRCORE_API'), e, bak=False); log.append('XRNETSERVER_API: ' + os.path.relpath(p, ROOT))
edit(P('Engine', 'xrNetServer', 'NET_Shared.h'), lambda t: re.sub(
    r'#ifdef XRAY_STATIC_BUILD\s*\n#\s*define XRCORE_API\s*\n#else\s*\n#\s*ifdef XR_NETSERVER_EXPORTS.*?#\s*endif\s*\n#endif\s*\n', '', t, flags=re.S))
# xr_area*/xrXRC* -> xrEngine: экспорт ENGINE_API, локальные include -> полные пути в cdb
LOCAL = ['xr_collide_defs.h', 'xrCDB.h', 'ICollisionForm.h', 'ISpatial.h', 'ICollidable.h', 'Intersect.hpp', 'Frustum.h']
def area_fix(t):
    t = t.replace('XRCORE_API', 'ENGINE_API')
    for h in LOCAL:
        t = t.replace('#include "%s"' % h, '#include "Core/xrCore/cdb/%s"' % h)
    return t
for f in AREA:
    edit(P('Core', 'xrCore', 'cdb', f), area_fix)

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
for old, new in sorted(ms.MOVES, key=lambda m: m[0]):
    s, d = os.path.join(SRC, old), os.path.join(SRC, new)
    if not os.path.exists(s): continue
    stats['moved'] += 1
    if not DRY: merge_move(s, d)

# ---------------------------------------------------------------- 3. проекты
XC = P('Core', 'xrCore'); XE = P('Engine', 'xrEngine')
for f in ('xrNetServer.vcxproj', 'xrNetServer.vcxproj.filters', 'CMakeLists.txt', 'stdafx.cpp'):
    trash(os.path.join(XC, 'net', f) if not DRY else os.path.join(SRC, 'Engine', 'xrNetServer', f))
NET_CC = ('\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>\n      <IncludeInUnityFile>false</IncludeInUnityFile>\n'
          '      <PreprocessorDefinitions>STEAMNETWORKINGSOCKETS_STATIC_LINK;_WINDOWS;%(PreprocessorDefinitions)</PreprocessorDefinitions>\n'
          '      <AdditionalIncludeDirectories>$(xrExternals)GameNetworkingSockets\\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>\n')
def xrcore_vcx(t):
    # xr_area*/xrXRC* ушли в xrEngine
    for f in AREA:
        t = re.sub(r'\s*<Cl(?:Compile|Include) Include="cdb\\' + re.escape(f) + r'"\s*(?:/>|>.*?</Cl(?:Compile|Include)>)', '', t, flags=re.S)
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    rows = []
    for k, v in net_items:
        if v == 'stdafx.cpp': continue
        rel = 'net\\' + v
        if rel.lower() in have: continue
        if k == 'ClCompile':
            extra = NET_CC + ('      <TreatWarningAsError>false</TreatWarningAsError>\n' if 'transport_gns' in v else '') + '    '
            rows.append(f'    <ClCompile Include="{rel}">{extra}</ClCompile>')
        else:
            rows.append(f'    <ClInclude Include="{rel}" />')
    if 'xrapi.h' not in have: rows.append('    <ClInclude Include="xrAPI.h" />')
    block = '  <ItemGroup><!-- net1167 (F1b): xrNetServer -> net/ -->\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    t = t.replace('  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', block + '  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', 1)
    if 'GameNetworkingSockets.vcxproj' not in t:
        t = t.replace('    <ProjectReference Include="$(xrExternals)OPCODE\\OPCODE.vcxproj">',
                      '    <ProjectReference Include="$(xrExternals)GameNetworkingSockets-proj\\GameNetworkingSockets.vcxproj"><!-- net1167: из xrNetServer -->\n      <Project>{7a3e5c21-4b8d-4f6a-9e12-3c5d7b9a1f02}</Project>\n    </ProjectReference>\n'
                      '    <ProjectReference Include="$(xrExternals)protobuf-proj\\libprotobuf.vcxproj">\n      <Project>{7a3e5c21-4b8d-4f6a-9e12-3c5d7b9a1f01}</Project>\n    </ProjectReference>\n'
                      '    <ProjectReference Include="$(xrExternals)OPCODE\\OPCODE.vcxproj">', 1)
    t = t.replace('libcrypto.lib;%(AdditionalDependencies)', 'libcrypto.lib;Ws2_32.lib;Crypt32.lib;Winmm.lib;Iphlpapi.lib;%(AdditionalDependencies)')
    return t
edit(os.path.join(XC, 'xrCore.vcxproj'), xrcore_vcx)
def xrcore_filters(t):
    for f in AREA:
        t = re.sub(r'\s*<Cl(?:Compile|Include) Include="cdb\\' + re.escape(f) + r'">.*?</Cl(?:Compile|Include)>', '', t, flags=re.S)
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    fl = [] if '<Filter Include="net">' in t else [f'    <Filter Include="net">\n      <UniqueIdentifier>{{{uuid.uuid4()}}}</UniqueIdentifier>\n    </Filter>']
    rows = []
    for k, v in net_items:
        if v == 'stdafx.cpp' or ('net\\' + v).lower() in have: continue
        rows.append(f'    <{k} Include="net\\{v}">\n      <Filter>net</Filter>\n    </{k}>')
    if 'xrapi.h' not in have: rows.append('    <ClInclude Include="xrAPI.h">\n      <Filter>Kernel</Filter>\n    </ClInclude>')
    block = ('  <ItemGroup>\n' + '\n'.join(fl) + '\n  </ItemGroup>\n' if fl else '') + '  <ItemGroup>\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('</Project>', block + '</Project>', 1)
edit(os.path.join(XC, 'xrCore.vcxproj.filters'), xrcore_filters)
def xrengine_vcx(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    rows = [f'    <{"ClCompile" if f.endswith(".cpp") else "ClInclude"} Include="{f}" />' for f in AREA if f.lower() not in have]
    if not rows: return t
    block = '  <ItemGroup><!-- net1167 (F1b): CObjectSpace и xrXRC из xrCore/cdb (нужны IGameFont, FactoryPtr) -->\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', block + '  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', 1)
edit(os.path.join(XE, 'xrEngine.vcxproj'), xrengine_vcx)
def xrengine_filters(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    fl = [] if '<Filter Include="ObjectSpace">' in t else [f'    <Filter Include="ObjectSpace">\n      <UniqueIdentifier>{{{uuid.uuid4()}}}</UniqueIdentifier>\n    </Filter>']
    rows = [f'    <{"ClCompile" if f.endswith(".cpp") else "ClInclude"} Include="{f}">\n      <Filter>ObjectSpace</Filter>\n    </{"ClCompile" if f.endswith(".cpp") else "ClInclude"}>' for f in AREA if f.lower() not in have]
    if not rows: return t
    block = ('  <ItemGroup>\n' + '\n'.join(fl) + '\n  </ItemGroup>\n' if fl else '') + '  <ItemGroup>\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('</Project>', block + '</Project>', 1)
edit(os.path.join(XE, 'xrEngine.vcxproj.filters'), xrengine_filters)
REF_RE = re.compile(r'\s*<ProjectReference Include="[^"]*[\\/]xrNetServer\.vcxproj"\s*(?:/>|>.*?</ProjectReference>)', re.S)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn.endswith('.vcxproj') and '.bak_' not in fn:
            edit(os.path.join(dp, fn), lambda t: REF_RE.sub('', t), bak=False)
G = '{435BAC9A-B225-457D-AB40-C9BD0CC8838C}'
def sln(t):
    t = re.sub(r'Project\("\{[0-9A-F-]+\}"\) = "[^"]+", "[^"]+", "' + re.escape(G) + r'"\r?\n(?:.*?\r?\n)*?EndProject\r?\n', '', t)
    return re.sub(r'^\s*' + re.escape(G) + r'[^\r\n]*\r?\n', '', t, flags=re.M)
edit(P('engine.sln'), sln)
# CMake
edit(P('CMakeLists.txt'), lambda t: re.sub(r'^add_subdirectory\(Engine/xrNetServer\)[^\n]*\n', '', t, flags=re.M))
def xrcore_cmake(t):
    for f in AREA: t = re.sub(r'^\s*cdb/' + re.escape(f) + r'\s*$\n', '', t, flags=re.M)
    if 'NAME "net"' not in t:
        srcs = ' '.join(sorted('net/' + v.replace('\\', '/') for _, v in net_items if v != 'stdafx.cpp'))
        t += ('\n# net1167 (F1b): xrNetServer внутри xrCore\n'
              f'target_sources_grouped(TARGET xrCore NAME "net" FILES {srcs})\n'
              'target_compile_definitions(xrCore PRIVATE STEAMNETWORKINGSOCKETS_STATIC_LINK)\n'
              'target_link_libraries(xrCore PRIVATE GameNetworkingSockets protobuf::libprotobuf)\n')
    return t
edit(os.path.join(XC, 'CMakeLists.txt'), xrcore_cmake)
def xrengine_cmake(t):
    t = re.sub(r'^\s*xrNetServer\s*$\n', '', t, flags=re.M)
    if 'xr_area.cpp' not in t:
        t += '\n# net1167 (F1b): CObjectSpace, xrXRC из xrCore/cdb\ntarget_sources_grouped(TARGET xrEngine NAME "ObjectSpace" FILES ' + ' '.join(AREA) + ')\n'
    return t
edit(os.path.join(XE, 'CMakeLists.txt'), xrengine_cmake)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn == 'CMakeLists.txt' and ms.norm(dp) not in (ms.norm(XC), ms.norm(XE), ms.norm(SRC)):
            edit(os.path.join(dp, fn), lambda t: re.sub(r'^(\s*)xrNetServer\s*$\n', '', t, flags=re.M), bak=False)
# tools/deps
def scan_py(t):
    t = t.replace('("game",       ["Game/xrGame", "Game/xrServerEntities"]),', '("game",       ["Game/xrGame"]),')
    t = t.replace('("core",       ["Engine/xrEngine", "Core/Include/editor"]),', '("core",       ["Engine/xrEngine"]),')
    t = t.replace('                    "Core/Include/xrRender", "Core/Include/xrEngine",\n', '')
    t = t.replace('"Engine/xrMaterialSystem", "Core/xrCore/cdb", "Engine/xrNetServer", "xrGameSpy",', '"Engine/xrMaterialSystem", "xrGameSpy",')
    t = t.replace('["Core/xrCore", "Core/xrCore/common", "Core/xrCore/common", "Core/xrCore/math", "Core/Include/xrAPI"]', '["Core/xrCore"]')
    t = t.replace('SUBCATEGORY_DIRS = ("Engine/Render", "Engine/Physics", "Engine/Sound", "Engine/UI", "Core/Include")', 'SUBCATEGORY_DIRS = ("Engine/Render", "Engine/Physics", "Engine/Sound", "Engine/UI")')
    return t
edit(os.path.join(ROOT, 'tools', 'deps', 'scan_includes.py'), scan_py)
edit(os.path.join(ROOT, 'tools', 'deps', 'render_svg.py'), lambda t: t.replace('hot = {"Game/xrGame", "Game/xrServerEntities"}', 'hot = {"Game/xrGame"}'))

print('dry-run' if DRY else 'done', stats)
with io.open(os.path.join(ROOT, 'tools', 'restructure', 'f1b_core_log.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(log + ['', 'переписаны:'] + changed))
print('\n'.join(log[:40])); print('... записей в логе:', len(log), 'переписано файлов:', len(changed))
