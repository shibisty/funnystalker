#!/usr/bin/env python3
# net1161 (A6, architecture_plan.md): перенос src/ в дерево папок решения engine.sln.
# Правит #include (пути от корня src и ../), .vcxproj/.filters/.user (Import, ProjectReference, Include-пути),
# engine.sln, CMakeLists.txt, tools/deps/*.py (LAYERS), Externals/xrLuaFix. Запуск из корня репозитория:
#   python3 tools/restructure/move_src.py --dry-run   # только отчёт
#   python3 tools/restructure/move_src.py             # перенос
import os, re, sys, io

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
SRC = os.path.join(ROOT, 'src')
DRY = '--dry-run' in sys.argv

# старый путь (от src) -> новый путь (от src); порядок: длинные ключи раньше
MOVES = [
    ('utils/xrMiscMath', 'Core/xrMiscMath'),
    ('utils/xrAssets', 'Tools/xrAssets'),
    ('utils/xrAssetsBuild', 'Tools/xrAssetsBuild'),
    ('utils/xrCompress', 'Tools/xrCompress'),
    ('utils/xrLC_Light', 'Tools/xrLC_Light'),
    ('utils/xrLoadSurface.cpp', 'Tools/xrLoadSurface.cpp'),
    ('utils/CMakeLists.txt', 'Tools/CMakeLists.txt'),
    ('Layers/xrRender', 'Engine/Render/xrRender'),
    ('Layers/xrRender_R2', 'Engine/Render/xrRender_R2'),
    ('Layers/xrRenderDX11', 'Engine/Render/xrRenderDX11'),
    ('Layers/xrRenderGL', 'Engine/Render/xrRenderGL'),
    ('Layers/xrRenderNull', 'Engine/Render/xrRenderNull'),
    ('Layers/xrRenderPC_DG', 'Engine/Render/xrRenderPC_DG'),
    ('Layers/xrRenderPC_GL', 'Engine/Render/xrRenderPC_GL'),
    ('Layers/xrRenderPC_R4', 'Engine/Render/xrRenderPC_R4'),
    ('Layers/CMakeLists.txt', 'Engine/Render/CMakeLists.txt'),
    ('xrCore', 'Core/xrCore'),
    ('xrCDB', 'Core/xrCDB'),
    ('Common', 'Core/Common'),
    ('xrCommon', 'Core/xrCommon'),
    ('Include', 'Core/Include'),
    ('xrEngine', 'Engine/xrEngine'),
    ('xrAnimation', 'Engine/xrAnimation'),
    ('xrMaterialSystem', 'Engine/xrMaterialSystem'),
    ('xrNetServer', 'Engine/xrNetServer'),
    ('xrParticles', 'Engine/xrParticles'),
    ('xrResources', 'Engine/xrResources'),
    ('xrScriptEngine', 'Engine/xrScriptEngine'),
    ('xrPhysics', 'Engine/Physics/xrPhysics'),
    ('xrSound', 'Engine/Sound/xrSound'),
    ('xrUICore', 'Engine/UI/xrUICore'),
    ('xrGame', 'Game/xrGame'),
    ('xrAICore', 'Game/xrAICore'),
    ('xrServerEntities', 'Game/xrServerEntities'),
    ('xr_3da', 'Apps/xr_3da'),
    ('xrSdk', 'Apps/xrSdk'),
    ('xrPreview', 'Apps/xrPreview'),
    ('editors', 'Apps/editors'),
    ('xrTests', 'Tests/xrTests'),
]
MOVES.sort(key=lambda m: -len(m[0]))

TEXT_EXT = {'.cpp', '.h', '.hpp', '.inl', '.c', '.cc', '.cxx', '.vcxproj', '.filters', '.user', '.sln', '.txt', '.props',
            '.targets', '.py', '.cmake', '.rc', '.def', '.natvis'}
SKIP_DIRS = {'.vs', 'packages', '.git'}

def norm(p):
    return p.replace('\\', '/')

DIR_ALIAS = {'utils': 'Tools', 'Layers': 'Engine/Render'}  # сами каталоги-контейнеры (add_subdirectory, слои)

def map_rel(rel):
    """rel - путь от src (с прямыми слэшами). Возвращает новый путь от src или None, если не переносится."""
    rel = norm(rel)
    for old, new in MOVES:
        if rel == old or rel.startswith(old + '/'):
            return new + rel[len(old):]
    # net1161b: только сам каталог (add_subdirectory, слои) - не префикс: utils/ есть и внутри проектов (xrGame/utils)
    for old, new in DIR_ALIAS.items():
        if rel == old:
            return new
    return None

def map_abs(path):
    path = norm(os.path.abspath(path))
    srcn = norm(SRC)
    if not path.startswith(srcn + '/'):
        return None
    rel = path[len(srcn) + 1:]
    new = map_rel(rel)
    return None if new is None else srcn + '/' + new

def relpath(target, start):
    r = os.path.relpath(target, start)
    return norm(r)

# ---------------------------------------------------------------------------------------------------------------------
INCLUDE_RE = re.compile(r'(#\s*include\s*["<])([^">]+)([">])')

def rewrite_includes(text, old_dir, new_dir, stats):
    def sub(m):
        p = m.group(2)
        pn = norm(p)
        newp = None
        if pn.startswith('../') or pn.startswith('./'):
            absold = norm(os.path.normpath(os.path.join(old_dir, pn)))
            absnew = map_abs(absold)
            if absnew is None:
                absnew = absold if os.path.exists(absold) or map_abs(absold) is None else absold
                # цель не переносится, но сам файл переехал - пересчитать относительный путь
                if norm(SRC) + '/' in absold + '/' and os.path.exists(absold):
                    newp = relpath(absold, new_dir)
            else:
                newp = relpath(absnew, new_dir)
        else:
            mapped = map_rel(pn)
            if mapped is not None:
                newp = mapped
        if newp is None or newp == pn:
            return m.group(0)
        stats['includes'] += 1
        return m.group(1) + newp + m.group(3)
    return INCLUDE_RE.sub(sub, text)

# ---------------------------------------------------------------------------------------------------------------------
# .vcxproj / .filters / .user / .props: пути в атрибутах Include= / Project= и в списках каталогов
ATTR_RE = re.compile(r'((?:Include|Project)=")([^"]+)(")')
EXISTS_RE = re.compile(r"(Exists\(')([^']+)('\))")
LIST_TAGS = ('AdditionalIncludeDirectories', 'AdditionalLibraryDirectories', 'ForcedIncludeFiles', 'AdditionalDependencies',
             'AdditionalUsingDirectories')
LIST_RE = re.compile(r'(<(' + '|'.join(LIST_TAGS) + r')[^>]*>)([^<]*)(</\2>)')
SOLDIR = '$(SolutionDir)'

def rewrite_token(tok, old_dir, new_dir, stats):
    t = tok.strip()
    if not t or t.startswith('%(') or t.startswith('$(xr') or t.startswith('$(Int') or t.startswith('$(Out'):
        return tok
    if t.startswith(SOLDIR):
        rel = norm(t[len(SOLDIR):]).strip('/')
        mapped = map_rel(rel)
        if mapped is None:
            return tok
        stats['proj'] += 1
        return SOLDIR + mapped.replace('/', '\\') + ('\\' if t.endswith('\\') or t.endswith('/') else '')
    if t.startswith('$('):
        return tok
    tn = norm(t)
    if ':' in tn:
        return tok
    absold = norm(os.path.normpath(os.path.join(old_dir, tn)))
    # net1170: голое имя без разделителей (nvsdk_ngx_d.lib, Version.lib в AdditionalDependencies) - не путь, если
    # такого файла нет рядом с проектом
    if '/' not in tn and '\\' not in tn and (not os.path.exists(absold) or '$(' in tn):
        return tok
    srcn = norm(SRC)
    if not (absold == srcn or absold.startswith(srcn + '/')) and not absold.startswith(norm(ROOT) + '/'):
        return tok
    absnew = map_abs(absold)
    if absnew is None:
        # цель не переезжает (корень src, Externals, ..\xray.props): пересчитать относительный путь, если файл переехал
        if old_dir == new_dir:
            return tok
        if not (tn.startswith('../') or tn.startswith('..\\')):
            return tok  # путь внутри проекта
        absnew = absold
    newrel = relpath(absnew, new_dir)
    out = newrel.replace('/', '\\')
    if t.endswith('\\') or t.endswith('/'):
        out += '\\'
    if out != t:
        stats['proj'] += 1
    return tok.replace(t, out)

def rewrite_msbuild(text, old_dir, new_dir, stats):
    def attr(m):
        # net1161b: в Include= бывает список через ';' (CopyFileToFolders)
        items = [rewrite_token(i, old_dir, new_dir, stats) for i in m.group(2).split(';')]
        return m.group(1) + ';'.join(items) + m.group(3)
    text = ATTR_RE.sub(attr, text)
    text = EXISTS_RE.sub(attr, text)
    def lst(m):
        items = m.group(3).split(';')
        items = [rewrite_token(i, old_dir, new_dir, stats) for i in items]
        return m.group(1) + ';'.join(items) + m.group(4)
    return LIST_RE.sub(lst, text)

# ---------------------------------------------------------------------------------------------------------------------
SLN_RE = re.compile(r'(= "[^"]+", ")([^"]+\.vcxproj)(")')

def rewrite_sln(text, stats):
    def sub(m):
        p = norm(m.group(2))
        mapped = map_rel(p)
        if mapped is None:
            return m.group(0)
        stats['sln'] += 1
        return m.group(1) + mapped.replace('/', '\\') + m.group(3)
    return SLN_RE.sub(sub, text)

# CMake: add_subdirectory(X), пути ../X и src/X
CMAKE_SUB_RE = re.compile(r'(add_subdirectory\(\s*)([^\s)]+)(\s*\))')
CMAKE_REL_RE = re.compile(r'(?<![\w/])((?:\.\./)+[\w./-]+)')

def rewrite_cmake(text, old_dir, new_dir, stats):
    def sub(m):
        p = norm(m.group(2))
        absold = norm(os.path.normpath(os.path.join(old_dir, p)))
        absnew = map_abs(absold)
        if absnew is None:
            if old_dir != new_dir and p.startswith('../'):
                absnew = absold
            else:
                return m.group(0)
        newrel = relpath(absnew, new_dir)
        if newrel == p:
            return m.group(0)
        stats['cmake'] += 1
        return m.group(1) + newrel + m.group(3)
    text = CMAKE_SUB_RE.sub(sub, text)
    def rel(m):
        p = m.group(1)
        absold = norm(os.path.normpath(os.path.join(old_dir, p)))
        absnew = map_abs(absold)
        if absnew is None:
            if old_dir != new_dir and os.path.exists(absold):
                absnew = absold
            else:
                return m.group(0)
        newrel = relpath(absnew, new_dir)
        if newrel == p:
            return m.group(0)
        stats['cmake'] += 1
        return newrel
    return CMAKE_REL_RE.sub(rel, text)

# tools/deps/*.py: строки с путями проектов от src ("Layers/xrRender", "Include/editor", "xrCore")
PY_STR_RE = re.compile(r'(["\'])([A-Za-z_][\w/]*)\1')

def rewrite_py(text, stats):
    def sub(m):
        mapped = map_rel(m.group(2))
        if mapped is None:
            return m.group(0)
        stats['py'] += 1
        return m.group(1) + mapped + m.group(1)
    return PY_STR_RE.sub(sub, text)

# ---------------------------------------------------------------------------------------------------------------------
def iter_files():
    for base in (SRC,):
        for dp, dns, fns in os.walk(base):
            dns[:] = [d for d in dns if d not in SKIP_DIRS]
            for fn in fns:
                if '.bak_' in fn:
                    continue
                ext = os.path.splitext(fn)[1].lower()
                if fn.endswith('.vcxproj.filters') or fn.endswith('.vcxproj.user'):
                    ext = '.vcxproj'
                if ext in TEXT_EXT or fn == 'CMakeLists.txt':
                    yield os.path.join(dp, fn)
    extra = [os.path.join(ROOT, 'Externals', 'xrLuaFix'), os.path.join(ROOT, 'Externals', 'OPCODE')]  # net1166: OPCODE тоже включает Core/
    for base in extra:
        for dp, dns, fns in os.walk(base):
            for fn in fns:
                if os.path.splitext(fn)[1].lower() in ('.cpp', '.h', '.hpp'):
                    yield os.path.join(dp, fn)
    tools = os.path.join(ROOT, 'tools', 'deps')
    for fn in os.listdir(tools):
        if fn.endswith('.py'):
            yield os.path.join(tools, fn)

def read(p):
    with io.open(p, 'rb') as f:
        data = f.read()
    # net1161b: BOM - только если он был (utf-8-sig декодирует и файл без BOM, и запись добавляла BOM в 1648 файлов:
    # MSVC начинал читать их как UTF-8 и ронял сборку на ¼/² в строках шейдеров - C4566 под /WX)
    if data.startswith(b'\xef\xbb\xbf'):
        try:
            return data.decode('utf-8-sig'), 'utf-8-sig'
        except UnicodeDecodeError:
            return None, None
    for enc in ('utf-8', 'cp1251'):
        try:
            return data.decode(enc), enc
        except UnicodeDecodeError:
            pass
    return None, None

def write(p, text, enc):
    with io.open(p, 'w', encoding=('utf-8-sig' if enc == 'utf-8-sig' else enc), newline='') as f:
        f.write(text)

def main():
    stats = {'includes': 0, 'proj': 0, 'sln': 0, 'cmake': 0, 'py': 0, 'files': 0, 'moved': 0}
    changed = []
    for p in iter_files():
        text, enc = read(p)
        if text is None:
            continue
        old_dir = norm(os.path.dirname(p))
        new_abs = map_abs(p)
        new_dir = norm(os.path.dirname(new_abs)) if new_abs else old_dir
        fn = os.path.basename(p)
        ext = os.path.splitext(fn)[1].lower()
        before = dict(stats)
        if fn.endswith('.sln'):
            out = rewrite_sln(text, stats)
        elif fn.endswith('.vcxproj') or fn.endswith('.filters') or fn.endswith('.user') or ext in ('.props', '.targets'):
            out = rewrite_msbuild(text, old_dir, new_dir, stats)
        elif fn == 'CMakeLists.txt' or ext == '.cmake':
            out = rewrite_cmake(text, old_dir, new_dir, stats)
        elif ext == '.py':
            out = rewrite_py(text, stats)
        else:
            out = rewrite_includes(text, old_dir, new_dir, stats)
        if out != text:
            stats['files'] += 1
            changed.append(norm(os.path.relpath(p, ROOT)))
            if not DRY:
                write(p, out, enc)
    # перенос
    for old, new in sorted(MOVES, key=lambda m: m[0]):
        src = os.path.join(SRC, old)
        dst = os.path.join(SRC, new)
        if not os.path.exists(src):
            continue
        stats['moved'] += 1
        if DRY:
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        os.rename(src, dst)
    if not DRY:
        for d in ('utils', 'Layers'):
            dp = os.path.join(SRC, d)
            try:
                if os.path.isdir(dp) and not os.listdir(dp):
                    os.rmdir(dp)
            except OSError as e:
                print('! не удалён пустой каталог', d, e)
    print('dry-run' if DRY else 'done', stats)
    with io.open(os.path.join(ROOT, 'tools', 'restructure', 'changed_files.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(changed))

if __name__ == '__main__':
    main()
