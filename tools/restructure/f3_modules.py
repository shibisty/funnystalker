#!/usr/bin/env python3
# net1169 (F3, doc/framework_plan.md §4): xrResources -> xrCore/resources (зависит только от xrCore: очередь и учёт
# подгрузки); xrPhysicsJolt (static lib) -> внутрь xrPhysics; xrUICore -> xrUI (каталог, проект, DLL, макрос XRUI_API).
#   python3 tools/restructure/f3_modules.py --dry-run
#   python3 tools/restructure/f3_modules.py
import os, re, io, sys, uuid, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_src as ms

DRY = '--dry-run' in sys.argv
ms.DRY = DRY
NET = 'net1169'
ROOT, SRC = ms.ROOT, ms.SRC
ms.MOVES = [('Engine/xrResources', 'Core/xrCore/resources'),
            ('Engine/UI/xrUICore/xrUICore.vcxproj', 'Engine/UI/xrUI/xrUI.vcxproj'),
            ('Engine/UI/xrUICore/xrUICore.vcxproj.filters', 'Engine/UI/xrUI/xrUI.vcxproj.filters'),
            ('Engine/UI/xrUICore', 'Engine/UI/xrUI')]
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
def items(path, name):
    for c in (path,) + tuple(os.path.join(TRASH, f) for f in (os.listdir(TRASH) if os.path.isdir(TRASH) else []) if f.endswith(name)):
        if os.path.exists(c):
            t, _ = rd(c); return [(k, v) for k, v, _ in ITEM_RE.findall(t)]
    raise RuntimeError('нет ' + name)
res_items = items(P('Engine', 'xrResources', 'xrResources.vcxproj'), 'xrResources.vcxproj')
jolt_items = items(P('Engine', 'Physics', 'xrPhysics', 'jolt', 'xrPhysicsJolt.vcxproj'), 'xrPhysicsJolt.vcxproj')

# ---------------------------------------------------------------- 1. исходники (до переноса)
# xrResources: XRRESOURCES_API -> XRCORE_API
for p in ms.iter_files():
    if not p.endswith(('.h', '.hpp', '.cpp', '.inl')): continue
    t, e = rd(p)
    n = t
    if 'XRRESOURCES_API' in n: n = n.replace('XRRESOURCES_API', 'XRCORE_API')
    if 'XRUICORE_API' in n: n = n.replace('XRUICORE_API', 'XRUI_API')
    if 'XRUICORE_EXPORTS' in n: n = n.replace('XRUICORE_EXPORTS', 'XRUI_EXPORTS')
    if n != t:
        wr(p, n, e, bak=False); log.append('макросы: ' + os.path.relpath(p, ROOT))
edit(P('Engine', 'xrResources', 'Resources.h'), lambda t: re.sub(
    r'#ifdef XRAY_STATIC_BUILD\s*\n#\s*define (?:XRCORE_API|XRRESOURCES_API)\s*\n#else\s*\n#\s*ifdef XRRESOURCES_EXPORTS.*?#\s*endif\s*\n#endif\s*\n',
    '#include "Core/xrCore/xrCore_api.h" // net1169 (F3): внутри xrCore\n', t, count=1, flags=re.S))
# html_ui.h определял XRUI_API сам - теперь из ui_defs.h
edit(P('Engine', 'UI', 'xrUICore', 'html', 'html_ui.h'), lambda t: re.sub(
    r'#ifdef XRAY_STATIC_BUILD\s*\n#\s*define XRUI_API\s*\n#else\s*\n#\s*ifdef (?:XRUI_EXPORTS|XRUICORE_EXPORTS)[^\n]*\n.*?#\s*endif\s*\n#endif\s*\n',
    '#include "Engine/UI/xrUI/ui_defs.h" // net1169: XRUI_API - один макрос на модуль\n', t, count=1, flags=re.S))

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
for old, new in sorted(ms.MOVES, key=lambda m: (len(m[0].split('/')), m[0]), reverse=True):  # файлы раньше каталога
    s, d = os.path.join(SRC, old), os.path.join(SRC, new)
    if not os.path.exists(s): continue
    stats['moved'] += 1
    if not DRY: merge_move(s, d)

# ---------------------------------------------------------------- 3. проекты
XC = P('Core', 'xrCore'); XP = P('Engine', 'Physics', 'xrPhysics'); XU = P('Engine', 'UI', 'xrUI')
for f in ('xrResources.vcxproj', 'xrResources.vcxproj.filters', 'CMakeLists.txt', 'stdafx.cpp'):
    trash(os.path.join(XC, 'resources', f) if not DRY else os.path.join(SRC, 'Engine', 'xrResources', f))
for f in ('xrPhysicsJolt.vcxproj', 'xrPhysicsJolt.vcxproj.filters', 'xrPhysicsJolt.vcxproj.user'):
    trash(os.path.join(XP, 'jolt', f))
CC = '\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>\n      <IncludeInUnityFile>false</IncludeInUnityFile>\n    '
def xrcore_vcx(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    rows = [(f'    <ClCompile Include="resources\\{v}">{CC}</ClCompile>' if k == 'ClCompile' else f'    <ClInclude Include="resources\\{v}" />')
            for k, v in res_items if v != 'stdafx.cpp' and ('resources\\' + v).lower() not in have]
    block = '  <ItemGroup><!-- net1169 (F3): xrResources -> resources/ -->\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', block + '  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', 1)
edit(os.path.join(XC, 'xrCore.vcxproj'), xrcore_vcx)
def xrcore_filters(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    fl = [] if '<Filter Include="resources">' in t else [f'    <Filter Include="resources">\n      <UniqueIdentifier>{{{uuid.uuid4()}}}</UniqueIdentifier>\n    </Filter>']
    rows = [f'    <{k} Include="resources\\{v}">\n      <Filter>resources</Filter>\n    </{k}>' for k, v in res_items if v != 'stdafx.cpp' and ('resources\\' + v).lower() not in have]
    block = ('  <ItemGroup>\n' + '\n'.join(fl) + '\n  </ItemGroup>\n' if fl else '') + '  <ItemGroup>\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('</Project>', block + '</Project>', 1)
edit(os.path.join(XC, 'xrCore.vcxproj.filters'), xrcore_filters)
# xrPhysics: файлы jolt/ внутрь, ссылка на xrPhysicsJolt - долой (jolt.vcxproj уже есть)
def jolt_cc(t):
    # как собирался xrPhysicsJolt: свои include jolt и определения - перенести из его ItemDefinitionGroup
    return t
def xrphysics_vcx(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    rows = [(f'    <ClCompile Include="jolt\\{v}">{CC}</ClCompile>' if k == 'ClCompile' else f'    <ClInclude Include="jolt\\{v}" />')
            for k, v in jolt_items if ('jolt\\' + v).lower() not in have]
    block = '  <ItemGroup><!-- net1169 (F3): xrPhysicsJolt (static lib) внутри xrPhysics -->\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    t = t.replace('  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', block + '  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', 1)
    t = t.replace('<AdditionalIncludeDirectories>%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>',
                  '<AdditionalIncludeDirectories>$(xrExternals)JoltPhysics;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories><!-- net1169: из xrPhysicsJolt -->', 1)
    return re.sub(r'\s*<ProjectReference Include="[^"]*xrPhysicsJolt\.vcxproj"\s*(?:/>|>.*?</ProjectReference>)', '', t, flags=re.S)
edit(os.path.join(XP, 'xrPhysics.vcxproj'), xrphysics_vcx)
def xrphysics_filters(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    fl = [] if '<Filter Include="jolt">' in t else [f'    <Filter Include="jolt">\n      <UniqueIdentifier>{{{uuid.uuid4()}}}</UniqueIdentifier>\n    </Filter>']
    rows = [f'    <{k} Include="jolt\\{v}">\n      <Filter>jolt</Filter>\n    </{k}>' for k, v in jolt_items if ('jolt\\' + v).lower() not in have]
    block = ('  <ItemGroup>\n' + '\n'.join(fl) + '\n  </ItemGroup>\n' if fl else '') + '  <ItemGroup>\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('</Project>', block + '</Project>', 1)
edit(os.path.join(XP, 'xrPhysics.vcxproj.filters'), xrphysics_filters)
# xrUI: имя проекта
edit(P('Engine', 'UI', 'xrUICore', 'xrUICore.vcxproj'), lambda t: t.replace('<RootNamespace>xrUICore</RootNamespace>', '<RootNamespace>xrUI</RootNamespace>'))
# ссылки на снятые проекты
REF_RE = re.compile(r'\s*<ProjectReference Include="[^"]*[\\/](?:xrResources|xrPhysicsJolt)\.vcxproj"\s*(?:/>|>.*?</ProjectReference>)', re.S)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn.endswith('.vcxproj') and '.bak_' not in fn:
            edit(os.path.join(dp, fn), lambda t: REF_RE.sub('', t), bak=False)
GUIDS = ['{97219887-AAAB-4C75-A9DD-27B4CC8AB28B}']  # xrPhysicsJolt
def sln(t):
    m = re.search(r'= "xrResources", "[^"]+", "(\{[0-9A-Fa-f-]+\})"', t)
    gs = GUIDS + ([m.group(1)] if m else [])
    for g in gs:
        t = re.sub(r'Project\("\{[0-9A-F-]+\}"\) = "[^"]+", "[^"]+", "' + re.escape(g) + r'"\r?\n(?:.*?\r?\n)*?EndProject\r?\n', '', t, flags=re.I)
        t = re.sub(r'^\s*' + re.escape(g) + r'[^\r\n]*\r?\n', '', t, flags=re.M | re.I)
    return t.replace('= "xrUICore", "Engine\\UI\\xrUI\\xrUI.vcxproj"', '= "xrUI", "Engine\\UI\\xrUI\\xrUI.vcxproj"')
edit(P('engine.sln'), sln)
# CMake
edit(P('CMakeLists.txt'), lambda t: re.sub(r'^add_subdirectory\(Engine/xrResources\)[^\n]*\n', '', t, flags=re.M))
def xrcore_cmake(t):
    if 'NAME "resources"' not in t:
        srcs = ' '.join(sorted('resources/' + v for _, v in res_items if v != 'stdafx.cpp'))
        t += f'\n# net1169 (F3): xrResources внутри xrCore\ntarget_sources_grouped(TARGET xrCore NAME "resources" FILES {srcs})\n'
    return t
edit(os.path.join(XC, 'CMakeLists.txt'), xrcore_cmake)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn == 'CMakeLists.txt':
            def fx(t):
                t = re.sub(r'^(\s*)(?:xrResources|xrPhysicsJolt)\s*$\n', '', t, flags=re.M)
                return re.sub(r'\bxrUICore\b', 'xrUI', t)
            edit(os.path.join(dp, fn), fx, bak=False)
# tools/deps
edit(os.path.join(ROOT, 'tools', 'deps', 'scan_includes.py'), lambda t: t.replace('    ("resources",  ["Engine/xrResources"]),  # net911 (RS1): единая точка доступа к ресурсам - ниже подсистем, выше платформы\n', ''))

print('dry-run' if DRY else 'done', stats)
with io.open(os.path.join(ROOT, 'tools', 'restructure', 'f3_modules_log.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(log + ['', 'переписаны:'] + changed))
print('\n'.join(log[:45])); print('... записей в логе:', len(log), 'переписано файлов:', len(changed))
