#!/usr/bin/env python3
# net1168 (F2, doc/framework_plan.md §4): xrAnimation, xrParticles, xrScriptEngine, xrMaterialSystem -> внутрь xrEngine
# (animation/, particles/, script/, materials/), одна DLL. xrResources остаётся до F3 (его линкует xrSound, который
# линкует xrEngine - иначе цикл). Макросы экспорта модулей -> ENGINE_API (псевдонимы оставлены).
#   python3 tools/restructure/f2_engine.py --dry-run
#   python3 tools/restructure/f2_engine.py
import os, re, io, sys, uuid, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_src as ms

DRY = '--dry-run' in sys.argv
ms.DRY = DRY
NET = 'net1168'
ROOT, SRC = ms.ROOT, ms.SRC
# (старый каталог, подкаталог в xrEngine, проект, pch-cpp, заголовок с макросом, макрос, EXPORTS-define, GUID)
MODS = [
    ('Engine/xrAnimation',      'animation', 'xrAnimation',      'stdafx.cpp', 'xrAnimation.h',      'XRANIMATION_API',    'XRANIMATION_EXPORTS',    '{0CAD5427-8489-4653-9CC3-724E2BC2EFE2}'),
    ('Engine/xrParticles',      'particles', 'xrParticles',      'stdafx.cpp', 'psystem.h',          'PARTICLES_API',      'XR_PARTICLES_EXPORTS',   '{94A1C366-3D19-48E6-8170-4ADC2E70DF97}'),
    ('Engine/xrScriptEngine',   'script',    'xrScriptEngine',   'pch.cpp',    'xrScriptEngine.hpp', 'XRSCRIPTENGINE_API', 'XRSCRIPTENGINE_EXPORTS', '{132C62DE-DE85-4978-9675-C78ED4DA46F0}'),
    ('Engine/xrMaterialSystem', 'materials', 'xrMaterialSystem', 'stdafx.cpp', 'GameMtlLib.h',       'MTL_EXPORT_API',     'XRMTL_LIB_EXPORTS',      '{2C419512-6EEE-4707-BC51-2E834855552E}'),
]
ms.MOVES = [(old, 'Engine/xrEngine/' + sub) for old, sub, *_ in MODS]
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
def items(name, old):
    for c in (P(*old.split('/'), name + '.vcxproj'),) + tuple(os.path.join(TRASH, f) for f in (os.listdir(TRASH) if os.path.isdir(TRASH) else []) if f.endswith(name + '.vcxproj')):
        if os.path.exists(c):
            t, _ = rd(c)
            return [(k, v) for k, v, _ in ITEM_RE.findall(t)]
    raise RuntimeError('нет ' + name + '.vcxproj')
ITEMS = {name: items(name, old) for old, sub, name, *_ in MODS}

# ---------------------------------------------------------------- 1. макросы экспорта -> ENGINE_API
for old, sub, name, pch, hdr, api, exp, guid in MODS:
    def fix(t, api=api, exp=exp):
        return re.sub(r'#ifdef XRAY_STATIC_BUILD\s*\n#\s*define ' + api + r'\s*\n#else\s*\n#\s*ifdef ' + exp + r'.*?#\s*endif\s*\n#endif\s*\n',
                      '#include "Engine/xrEngine/engine_api.h" // net1168 (F2): модуль внутри xrEngine\n#define ' + api + ' ENGINE_API\n', t, count=1, flags=re.S)
    edit(P(*old.split('/'), hdr), fix)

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
XE = P('Engine', 'xrEngine')
for old, sub, name, pch, *_ in MODS:
    base = os.path.join(XE, sub) if not DRY else os.path.join(SRC, old)
    for f in (name + '.vcxproj', name + '.vcxproj.filters', 'CMakeLists.txt', pch, name + 'B.bpf', name + 'B.bpr'):
        trash(os.path.join(base, f))
CC = '\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>\n      <IncludeInUnityFile>false</IncludeInUnityFile>\n    '
def xrengine_vcx(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    rows = []
    for old, sub, name, pch, *_ in MODS:
        for k, v in ITEMS[name]:
            if v == pch: continue
            rel = sub + '\\' + v
            if rel.lower() in have: continue
            rows.append(f'    <ClCompile Include="{rel}">{CC}</ClCompile>' if k == 'ClCompile' else f'    <ClInclude Include="{rel}" />')
    block = '  <ItemGroup><!-- net1168 (F2): xrAnimation -> animation/, xrParticles -> particles/, xrScriptEngine -> script/, xrMaterialSystem -> materials/ -->\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    t = t.replace('  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', block + '  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', 1)
    # ссылки на снятые проекты - долой, ozz и xrLuaFix - добавить
    t = re.sub(r'\s*<ProjectReference Include="[^"]*[\\/](?:xrAnimation|xrParticles|xrScriptEngine|xrMaterialSystem)\.vcxproj"\s*(?:/>|>.*?</ProjectReference>)', '', t, flags=re.S)
    if 'ozz.vcxproj' not in t:
        t = t.replace('  <ItemGroup>\n    <ProjectReference', '  <ItemGroup>\n'
                      '    <ProjectReference Include="$(SolutionDir)..\\Externals\\ozz-proj\\ozz.vcxproj"><!-- net1168: из xrAnimation -->\n      <Project>{6446b2f6-d5b9-4011-b544-2c9003d84952}</Project>\n    </ProjectReference>\n'
                      '    <ProjectReference Include="$(xrExternals)xrLuaFix\\xrLuaFix.vcxproj"><!-- net1168: из xrScriptEngine -->\n      <Project>{4e076feb-dc78-4bf7-99c7-ac8267247989}</Project>\n    </ProjectReference>\n'
                      '    <ProjectReference', 1)
    t = t.replace('<AdditionalIncludeDirectories>$(xrExternals)imgui;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>',
                  '<AdditionalIncludeDirectories>$(xrExternals)imgui;$(xrExternals)ozz-animation\\include;$(xrExternals)sse2neon\\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories><!-- net1168: ozz (animation/), sse2neon (particles/) -->', 1)
    return t
edit(os.path.join(XE, 'xrEngine.vcxproj'), xrengine_vcx)
def xrengine_filters(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    fl, rows = [], []
    for old, sub, name, pch, *_ in MODS:
        if f'<Filter Include="{sub}">' not in t:
            fl.append(f'    <Filter Include="{sub}">\n      <UniqueIdentifier>{{{uuid.uuid4()}}}</UniqueIdentifier>\n    </Filter>')
        for k, v in ITEMS[name]:
            if v == pch or (sub + '\\' + v).lower() in have: continue
            rows.append(f'    <{k} Include="{sub}\\{v}">\n      <Filter>{sub}</Filter>\n    </{k}>')
    block = ('  <ItemGroup>\n' + '\n'.join(fl) + '\n  </ItemGroup>\n' if fl else '') + '  <ItemGroup>\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('</Project>', block + '</Project>', 1)
edit(os.path.join(XE, 'xrEngine.vcxproj.filters'), xrengine_filters)
# ссылки из остальных проектов (xrSound ссылался на xrMaterialSystem без единого include - снять, иначе цикл)
REF_RE = re.compile(r'\s*<ProjectReference Include="[^"]*[\\/](?:xrAnimation|xrParticles|xrScriptEngine|xrMaterialSystem)\.vcxproj"\s*(?:/>|>.*?</ProjectReference>)', re.S)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn.endswith('.vcxproj') and '.bak_' not in fn and os.path.join(dp, fn) != os.path.join(XE, 'xrEngine.vcxproj'):
            edit(os.path.join(dp, fn), lambda t: REF_RE.sub('', t), bak=False)
# xrTests ссылался на xrAnimation, но не на xrEngine - теперь нужен xrEngine
def tests_vcx(t):
    if 'xrEngine.vcxproj' in t: return t
    m = re.search(r'( *)<ProjectReference Include="[^"]*xrCore\.vcxproj">.*?</ProjectReference>\r?\n', t, flags=re.S)
    if not m: return t
    nl = '\r\n' if '\r\n' in t else '\n'; ind = m.group(1)
    add = (f'{ind}<ProjectReference Include="$(SolutionDir)Engine\\xrEngine\\xrEngine.vcxproj"><!-- net1168: xrAnimation теперь в xrEngine -->{nl}'
           f'{ind}  <Project>{{2578c6d8-660d-48ae-9322-7422f8664f06}}</Project>{nl}{ind}</ProjectReference>{nl}')
    return t[:m.end()] + add + t[m.end():]
edit(P('Tests', 'xrTests', 'xrTests.vcxproj'), tests_vcx)
def sln(t):
    for *_, g in MODS:
        t = re.sub(r'Project\("\{[0-9A-F-]+\}"\) = "[^"]+", "[^"]+", "' + re.escape(g) + r'"\r?\n(?:.*?\r?\n)*?EndProject\r?\n', '', t, flags=re.I)
        t = re.sub(r'^\s*' + re.escape(g) + r'[^\r\n]*\r?\n', '', t, flags=re.M | re.I)
    return t
edit(P('engine.sln'), sln)
# CMake
edit(P('CMakeLists.txt'), lambda t: re.sub(r'^add_subdirectory\(Engine/(?:xrAnimation|xrParticles|xrScriptEngine|xrMaterialSystem)\)[^\n]*\n', '', t, flags=re.M))
def xrengine_cmake(t):
    t = re.sub(r'^\s*(?:xrAnimation|xrParticles|xrScriptEngine|xrMaterialSystem)\s*$\n', '', t, flags=re.M)
    if 'NAME "script"' not in t:
        t += '\n# net1168 (F2): модули внутри xrEngine\n'
        for old, sub, name, pch, *_ in MODS:
            srcs = ' '.join(sorted(sub + '/' + v.replace('\\', '/') for _, v in ITEMS[name] if v != pch))
            t += f'target_sources_grouped(TARGET xrEngine NAME "{sub}" FILES {srcs})\n'
        t += 'target_include_directories(xrEngine PRIVATE ${CMAKE_SOURCE_DIR}/Externals/ozz-animation/include ${CMAKE_SOURCE_DIR}/Externals/sse2neon/include)\n'
        t += 'target_link_libraries(xrEngine PRIVATE ozz_animation ozz_base xrLuaFix)\n'
    return t
edit(os.path.join(XE, 'CMakeLists.txt'), xrengine_cmake)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn == 'CMakeLists.txt' and ms.norm(dp) not in (ms.norm(XE), ms.norm(SRC)):
            edit(os.path.join(dp, fn), lambda t: re.sub(r'^(\s*)(?:xrAnimation|xrParticles|xrScriptEngine|xrMaterialSystem)\s*$\n', '', t, flags=re.M), bak=False)
# tools/deps
def scan_py(t):
    t = t.replace('''    ("subsystems", ["Engine/xrEngine/api",  # net1167: интерфейсы фреймворка (бывш. Core/Include/{xrEngine,xrRender,editor})
                    "Engine/xrScriptEngine", "Engine/Sound/xrSound", "Engine/xrParticles",
                    "Engine/xrMaterialSystem", "Engine/xrAnimation"]),''','''    ("subsystems", ["Engine/xrEngine/api",  # net1167: интерфейсы фреймворка (бывш. Core/Include/{xrEngine,xrRender,editor})
                    "Engine/Sound/xrSound"]),  # net1168: скрипты, частицы, материалы, анимация - внутри xrEngine''')
    return t
edit(os.path.join(ROOT, 'tools', 'deps', 'scan_includes.py'), scan_py)

print('dry-run' if DRY else 'done', stats)
with io.open(os.path.join(ROOT, 'tools', 'restructure', 'f2_engine_log.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(log + ['', 'переписаны:'] + changed))
print('\n'.join(log[:40])); print('... записей в логе:', len(log), 'переписано файлов:', len(changed))
