#!/usr/bin/env python3
# net1166 (F1a, doc/framework_plan.md §4): xrCDB, xrMiscMath, Common, xrCommon -> внутрь xrCore (cdb/, math/, common/).
# Проекты xrCDB, xrMiscMath, Common снимаются из engine.sln; ссылки на них - из всех .vcxproj; XRCDB_API -> XRCORE_API;
# функции xrMiscMath получают экспорт XRCORE_API (Fmatrix/Fquaternion - по объявлениям, _vector3<float> - явная
# инстанциация класса). Пути #include/.vcxproj/.sln/CMake переписывает move_src.py (его MOVES подменяются).
#   python3 tools/restructure/f1_core.py --dry-run
#   python3 tools/restructure/f1_core.py
import os, re, io, sys, uuid, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_src as ms

DRY = '--dry-run' in sys.argv
ms.DRY = DRY
NET = 'net1166'
ROOT, SRC = ms.ROOT, ms.SRC
ms.MOVES = [('Core/xrCDB', 'Core/xrCore/cdb'), ('Core/xrMiscMath', 'Core/xrCore/math'),
            ('Core/Common', 'Core/xrCore/common'), ('Core/xrCommon', 'Core/xrCore/common')]
ms.MOVES.sort(key=lambda m: -len(m[0]))
ms.DIR_ALIAS = {}
TRASH = os.path.join(ROOT, '_to_delete', NET)
log = []

NEWDIR = {'xrCDB': ('xrCore', 'cdb'), 'xrMiscMath': ('xrCore', 'math'), 'Common': ('xrCore', 'common'), 'xrCommon': ('xrCore', 'common')}
def P(*a):
    p = os.path.join(SRC, *a)
    if not os.path.exists(p) and len(a) >= 3 and a[0] == 'Core' and a[1] in NEWDIR:
        q = os.path.join(SRC, 'Core', *NEWDIR[a[1]], *a[2:])
        if os.path.exists(q): return q
    return p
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

# ---------------------------------------------------------------- 1. опись сливаемых проектов (до переноса)
ITEM_RE = re.compile(r'<(ClCompile|ClInclude)\s+Include="([^"]+)"\s*(/>|>)')
def items(vcx):
    t, _ = rd(vcx)
    return [(k, v) for k, v, _ in ITEM_RE.findall(t)]
def find_vcx(name, *alt):
    for c in [P('Core', *name)] + [os.path.join(TRASH, a) for a in alt]:
        if os.path.exists(c): return c
    raise RuntimeError('нет ' + name[-1])
cdb_items = items(find_vcx(('xrCDB', 'xrCDB.vcxproj'), 'cdb_xrCDB.vcxproj', 'xrCDB.vcxproj'))
math_items = items(find_vcx(('xrMiscMath', 'xrMiscMath.vcxproj'), 'math_xrMiscMath.vcxproj', 'xrMiscMath.vcxproj'))
common_hdrs = sorted(set(f for d in ('Common', 'xrCommon', 'xrCore/common') for f in (os.listdir(P('Core', d)) if os.path.isdir(P('Core', d)) else [])
                     if f.endswith(('.h', '.hpp', '.inl'))))

# ---------------------------------------------------------------- 2. правки исходников (старые пути)
# 2a. XRCDB_API -> XRCORE_API везде
for p in ms.iter_files():
    if not p.endswith(('.h', '.hpp', '.cpp', '.inl')): continue
    t, e = rd(p)
    if 'XRCDB_API' in t:
        wr(p, t.replace('XRCDB_API', 'XRCORE_API'), e, bak=False); log.append('XRCDB_API: ' + os.path.relpath(p, ROOT))
# 2b. xrCDB.h: убрать определение макроса (теперь XRCORE_API из xrCore.h)
def cdb_h(t):
    return re.sub(r'#ifdef XRAY_STATIC_BUILD\s*\n#\s*define XRCORE_API\s*\n#else\s*\n#\s*ifdef XRCDB_EXPORTS.*?#\s*endif\s*\n#endif\s*\n', '', t, flags=re.S)
edit(P('Core', 'xrCDB', 'xrCDB.h'), cdb_h)
# 2c. экспорт функций xrMiscMath
MAT = 'div|getHPB|identity|invert|invert_44|invert_b|mapXYZ|mapXZY|mapYXZ|mapYZX|mapZXY|mapZYX|mk_xform|mul|mul_43|rotateX|rotateY|rotateZ|rotation|setHPB|transpose'
def matrix_h(t):
    return re.sub(r'^(\s*)((?:SelfRef|bool|void)\s+(?:' + MAT + r')\s*\([^;{]*\)\s*(?:const\s*)?;)', r'\1XRCORE_API \2', t, flags=re.M)
edit(P('Core', 'xrCore', '_matrix.h'), matrix_h)
edit(P('Core', 'xrCore', '_quaternion.h'), lambda t: t.replace('    SelfRef set(const Fmatrix& m);', '    XRCORE_API SelfRef set(const Fmatrix& m);'))
def free_funcs(t):
    # объявления свободных функций без тела: тип имя(...); -> XRCORE_API
    return re.sub(r'^((?:float|bool|void|double|Fvector)\s+[A-Za-z_]\w*\s*\([^;{]*\)\s*(?:noexcept\s*)?;)', r'XRCORE_API \1', t, flags=re.M)
edit(P('Core', 'xrCommon', 'math_funcs.h'), free_funcs)
edit(P('Core', 'xrCore', '_vector3d_ext.h'), free_funcs)
def vector3d_h(t):
    t = free_funcs(t)
    marker = 'using Fvector = _vector3<float>;'
    add = ('#ifndef XRCORE_EXPORTS\n'
           '// net1166: члены, определённые в math/vector.cpp, экспортирует xrCore явной инстанциацией класса\n'
           'extern template struct XRCORE_API _vector3<float>;\n'
           '#endif\n')
    if 'extern template struct XRCORE_API _vector3<float>' not in t:
        t = t.replace(marker, add + marker, 1)
    return t
edit(P('Core', 'xrCore', '_vector3d.h'), vector3d_h)
def vector_cpp(t):
    t = t.replace('#include "pch.hpp"', '#include "Core/xrCore/stdafx.h"')
    # явные инстанциации членов -> одна инстанциация класса (двойная инстанциация запрещена)
    t = re.sub(r'^template\s+[^\n]*\bFvector::[^\n]*;\s*$\n?', '', t, flags=re.M)
    t = re.sub(r'^template\s+[^\n]*_vector3<float>::[^\n]*;\s*$\n?', '', t, flags=re.M)
    if 'template struct XRCORE_API _vector3<float>;' not in t:
        t = t.rstrip() + '\n\n// net1166: экспорт всех членов _vector3<float> из xrCore (см. _vector3d.h)\ntemplate struct XRCORE_API _vector3<float>;\n'
    return t
edit(P('Core', 'xrMiscMath', 'vector.cpp'), vector_cpp)
for f in ('matrix.cpp', 'quaternion.cpp', 'vector3d_ext.cpp', 'xrMiscMath.cpp'):
    edit(P('Core', 'xrMiscMath', f), lambda t: t.replace('#include "pch.hpp"', '#include "Core/xrCore/stdafx.h"'))

# ---------------------------------------------------------------- 3. перенос и переписывание путей (move_src)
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

# ---------------------------------------------------------------- 4. после переноса (новые пути)
XC = P('Core', 'xrCore')
for f in ('xrCDB.vcxproj', 'xrCDB.vcxproj.filters', 'CMakeLists.txt', 'packages.config', 'StdAfx.cpp'):
    trash(os.path.join(XC, 'cdb', f) if not DRY else os.path.join(SRC, 'Core', 'xrCDB', f))
for f in ('xrMiscMath.vcxproj', 'xrMiscMath.vcxproj.filters', 'CMakeLists.txt', 'pch.cpp', 'pch.hpp'):
    trash(os.path.join(XC, 'math', f) if not DRY else os.path.join(SRC, 'Core', 'xrMiscMath', f))
for f in ('Common.vcxproj', 'Common.vcxproj.filters'):
    trash(os.path.join(XC, 'common', f) if not DRY else os.path.join(SRC, 'Core', 'Common', f))

# 4b. xrCore.vcxproj: файлы, OPCODE, OPCODE_STATIC
def xrcore_vcx(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    rows = []
    def add(kind, rel, extra=''):
        if rel.lower() in have: return
        rows.append(f'    <{kind} Include="{rel}">{extra}</{kind}>' if extra else f'    <{kind} Include="{rel}" />')
    CC = ('\n      <PrecompiledHeader>NotUsing</PrecompiledHeader>\n      <IncludeInUnityFile>false</IncludeInUnityFile>\n'
          '      <FloatingPointModel Condition="\'$(Platform)\'==\'x64\'">Precise</FloatingPointModel>\n    ')
    for k, v in cdb_items:
        if v in ('StdAfx.cpp',): continue
        add(k, 'cdb\\' + v, CC if k == 'ClCompile' else '')
    for k, v in math_items:
        if v in ('pch.cpp', 'pch.hpp'): continue
        add(k, 'math\\' + v, CC if k == 'ClCompile' else '')
    for h in common_hdrs:
        add('ClInclude', 'common\\' + h)
    block = '  <ItemGroup><!-- net1166 (F1a): xrCDB -> cdb/, xrMiscMath -> math/, Common + xrCommon -> common/ -->\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    t = t.replace('  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', block + '  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />', 1)
    # ссылки
    t = re.sub(r'\s*<ProjectReference Include="[^"]*xrMiscMath\.vcxproj">.*?</ProjectReference>', '', t, flags=re.S)
    if 'OPCODE.vcxproj' not in t:
        t = t.replace('    <ProjectReference Include="..\\..\\..\\Externals\\sentry-proj\\sentry.vcxproj">',
                      '    <ProjectReference Include="$(xrExternals)OPCODE\\OPCODE.vcxproj"><!-- net1166: из xrCDB -->\n      <Project>{dafd6d98-3dcd-40ad-bc85-ec71797b6767}</Project>\n    </ProjectReference>\n'
                      '    <ProjectReference Include="..\\..\\..\\Externals\\sentry-proj\\sentry.vcxproj">', 1)
    if 'OPCODE_STATIC' not in t:
        t = t.replace('      <PreprocessorDefinitions>_USRDLL;XRCORE_EXPORTS;',
                      '      <PreprocessorDefinitions Condition="$(Configuration.Contains(\'Master Gold\'))">OPCODE_STATIC;%(PreprocessorDefinitions)</PreprocessorDefinitions>\n'
                      '      <AdditionalIncludeDirectories>$(xrExternals)sse2neon\\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>\n'
                      '      <PreprocessorDefinitions>_USRDLL;XRCORE_EXPORTS;', 1)
    return t
edit(os.path.join(XC, 'xrCore.vcxproj'), xrcore_vcx)

# 4c. фильтры
def xrcore_filters(t):
    have = set(v.lower() for _, v, _ in ITEM_RE.findall(t))
    fl, rows = [], []
    for name in ('cdb', 'math', 'common'):
        if f'<Filter Include="{name}">' not in t:
            fl.append(f'    <Filter Include="{name}">\n      <UniqueIdentifier>{{{uuid.uuid4()}}}</UniqueIdentifier>\n    </Filter>')
    def add(kind, rel, filt):
        if rel.lower() in have: return
        rows.append(f'    <{kind} Include="{rel}">\n      <Filter>{filt}</Filter>\n    </{kind}>')
    for k, v in cdb_items:
        if v != 'StdAfx.cpp': add(k, 'cdb\\' + v, 'cdb')
    for k, v in math_items:
        if v not in ('pch.cpp', 'pch.hpp'): add(k, 'math\\' + v, 'math')
    for h in common_hdrs: add('ClInclude', 'common\\' + h, 'common')
    block = '  <ItemGroup>\n' + '\n'.join(fl) + '\n  </ItemGroup>\n  <ItemGroup>\n' + '\n'.join(rows) + '\n  </ItemGroup>\n'
    return t.replace('</Project>', block + '</Project>', 1)
edit(os.path.join(XC, 'xrCore.vcxproj.filters'), xrcore_filters)

# 4d. ссылки на снятые проекты - из всех .vcxproj
REF_RE = re.compile(r'\s*<ProjectReference Include="[^"]*[\\/](?:xrCDB|xrMiscMath|Common)\.vcxproj"\s*(?:/>|>.*?</ProjectReference>)', re.S)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn.endswith('.vcxproj') and '.bak_' not in fn:
            edit(os.path.join(dp, fn), lambda t: REF_RE.sub('', t), bak=False)
# 4e. engine.sln
GUIDS = ['{A19B1DF2-82EC-4364-8BDF-85D13A1C89B5}', '{EDB0DFAF-5D6F-4D74-AE66-0DDADE12A7F6}', '{7885CF3C-EE04-4C67-9467-1FBF9A36B037}']
def sln(t):
    for g in GUIDS:
        t = re.sub(r'Project\("\{[0-9A-F-]+\}"\) = "[^"]+", "[^"]+", "' + re.escape(g) + r'"\r?\n(?:.*?\r?\n)*?EndProject\r?\n', '', t)
        t = re.sub(r'^\s*' + re.escape(g) + r'[^\r\n]*\r?\n', '', t, flags=re.M)
    return t
edit(P('engine.sln'), sln)
# 4f. CMake
edit(P('CMakeLists.txt'), lambda t: re.sub(r'^add_subdirectory\(Core/xrCDB\)[^\n]*\n', '', t, flags=re.M))
def xrcore_cmake(t):
    t = re.sub(r'^\s*xrMiscMath\s*$\n', '', t, flags=re.M)
    cdb_src = ' '.join(sorted('cdb/' + v for _, v in cdb_items if v != 'StdAfx.cpp'))
    math_src = ' '.join(sorted('math/' + v for _, v in math_items if v not in ('pch.cpp', 'pch.hpp')))
    if 'NAME "cdb"' not in t:
        t += ('\n# net1166 (F1a): xrCDB и xrMiscMath внутри xrCore\n'
              f'target_sources_grouped(TARGET xrCore NAME "cdb" FILES {cdb_src})\n'
              f'target_sources_grouped(TARGET xrCore NAME "math" FILES {math_src})\n'
              'target_link_libraries(xrCore PRIVATE OPCODE)\n')
    return t
edit(os.path.join(XC, 'CMakeLists.txt'), xrcore_cmake)
for dp, dns, fns in os.walk(SRC):
    dns[:] = [d for d in dns if d not in ms.SKIP_DIRS]
    for fn in fns:
        if fn == 'CMakeLists.txt' and ms.norm(dp) != ms.norm(XC) and ms.norm(dp) != ms.norm(SRC):
            edit(os.path.join(dp, fn), lambda t: re.sub(r'^(\s*)(xrCDB|xrMiscMath)\s*$\n', '', t, flags=re.M), bak=False)
# 4g. tools/deps/scan_includes.py: слой platform
def scan_py(t):
    t = t.replace('"Engine/xrMaterialSystem", "Core/xrCDB", "Engine/xrNetServer"', '"Engine/xrMaterialSystem", "Engine/xrNetServer"')
    t = t.replace('["Core/xrCore", "Core/xrCommon", "Core/Common", "Core/xrMiscMath", "Core/Include/xrAPI"]', '["Core/xrCore", "Core/Include/xrAPI"]')
    return t
edit(os.path.join(ROOT, 'tools', 'deps', 'scan_includes.py'), scan_py)

print('dry-run' if DRY else 'done', stats)
with io.open(os.path.join(ROOT, 'tools', 'restructure', 'f1_core_log.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(log + ['', 'переписаны:'] + changed))
print('\n'.join(log[:60])); print('... записей в логе:', len(log), 'переписано файлов:', len(changed))
