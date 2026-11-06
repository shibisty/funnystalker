#!/usr/bin/env python3
"""net775 (A3.1, doc/architecture_plan.md): опись расхождений R4/DG - каждый блок #if XR_RENDER_DG в общем коде.

Классы (что станет с блоком, когда R4 и DG - одна DLL, а «классика»/«новый» - конвейеры кадра):
  R - ресурсный слой (обёртки Diligent над буферами/текстурами/целями, устройство) - общий, всегда включён
  O - настройки и консоль (ps_dg_*) - всегда в модуле, действуют только в конвейере «новый»
  G - уже под проверкой при работе (o.dg_gbuffer, dg_gtao, dg_scaled(), taa, ps_dg_*, g_dg_*) - добавить к
      исходной опции «конвейер = новый»
  S - шейдеры (путь gamedata/shaders/dg|r3, опции сборки) - свой набор у каждого конвейера
  T - цели кадра - свои у конвейера
  U - безусловное отличие: в классике сейчас повело бы себя иначе - нужна явная проверка конвейера
  D - объявления/включения/функции целиком (не исполняемый путь) - просто компилируются всегда

  python tools/deps/dg_blocks.py           -> doc/render_pipelines.md
"""
import glob
import os
import re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
DIRS = ['xrRender']  # net1170 (F4a): всё общее - в xrRender/{.,pipeline,rhi}; dg/ - сам DG
OVERRIDE = {
    # ручные решения по разбору 12.10 (файл:строка -> класс, примечание)
    'xrRender/Blender_Recorder_R2.cpp:234': ('S', 'сэмплер s_dg_fog - только если шейдер его объявил'),
    'xrRender/Blender_Recorder_StandartBinding.cpp:418': ('D', 'регистрация констант wave_prev/wind_prev - безвредна без шейдеров DG'),
    'xrRender/DetailManager.cpp:280': ('U', 'карта травы вдали строится при загрузке - строить только для конвейера «новый» (или по запросу при переключении)'),
    'xrRender/DetailManager.cpp:346': ('D', 'освобождение - безвредно'),
    'xrRender/DetailManager.cpp:687': ('D', 'реализация травы DG целиком'),
    'xrRender/DetailManager.h:172': ('D', 'поля'),
    'xrRender/SkeletonX.cpp:67': ('S', 'только если шейдер просит m_W_prev'),
    'xrRender/SkeletonX.cpp:136': ('S', 'только если шейдер просит sbones_prev_array'),
    'xrRender/blenders/Blender_BmmD_deferred.cpp:229': ('S', 'текстура в сборке шейдера'),
    'xrRender/blenders/blender_combine.cpp:176': ('S', 'текстура в сборке шейдера'),
    'xrRender/blenders/uber_deffer.cpp:254': ('G', 'dg_cls есть только при o.dg_gbuffer'),
    'xrRender/blenders/uber_deffer.cpp:321': ('G', 'dg_cls есть только при o.dg_gbuffer'),
    'xrRender/blenders/uber_deffer.cpp:357': ('G', 'dg_cls есть только при o.dg_gbuffer'),
    'xrRender/r__dsgraph_render.cpp:217': ('S', 'ставит m_W_prev, если шейдер просит'),
    'xrRender/r__dsgraph_render.cpp:343': ('S', 'ставит m_W_prev, если шейдер просит'),
    'xrRender/r__dsgraph_render.cpp:288': ('U', 'проекция HUD без дрожания TAA - проверять конвейер (или taa().on)'),
    'xrRender/r__dsgraph_render.cpp:305': ('U', 'пара к :288'),
    'xrRender_R2/r2.cpp:862': ('U', 'MSAA выключается для DG - в классике MSAA остаётся: проверять конвейер'),
    'xrRender_R2/r2.cpp:967': ('D', 'регистрация установщиков констант - безвредна'),
    'xrRender_R2/r2.cpp:1040': ('G', 'dg_render_w/h = полный размер, когда сцена не масштабирована'),
    'xrRender_R2/r2.cpp:1194': ('G', 'как :1040'),
    'xrRender_R2/r2.cpp:1177': ('G', 'опции GTAO из ps_dg_gtao'),
    'xrRender_R2/r2.cpp:1415': ('G', 'внутри - ps_dg_fog_dust/ps_dg_fog'),
    'xrRender_R2/r2.h:146': ('D', 'поле'),
    'xrRender_R2/r2.h:829': ('D', 'объявления'),
    'xrRender_R2/r2_R_calculate.cpp:173': ('G', 'taa_begin - по m_taa.on'),
    'xrRender_R2/r2_R_lights.cpp:105': ('G', 'по ps_dg_light_dump'),
    'xrRender_R2/r2_R_render.cpp:254': ('G', 'вызывается при o.dg_gbuffer && ps_dg_gbuffer_depth (:243)'),
    'xrRender_R2/r2_R_render.cpp:325': ('G', 'taa_begin - по m_taa.on'),
    'xrRender_R2/r2_R_render.cpp:943': ('G', 'захват зондов - по ps_dg_probe'),
    'xrRender_R2/r2_R_render.cpp:1004': ('G', 'туман - по ps_dg_fog'),
    'xrRender_R2/r2_R_render.cpp:1139': ('G', 'по dg_scaled()'),
    'xrRender_R2/r2_R_render.cpp:1150': ('G', 'по dg_scaled() и m_taa.on'),
    'xrRender_R2/r2_loader.cpp:19': ('D', 'объявление'),
    'xrRender_R2/r2_loader.cpp:134': ('D', 'освобождение'),
    'xrRender_R2/r2_loader.cpp:149': ('D', 'ожидание фоновых лучей зондов - безвредно'),
    'xrRender_R2/r2_rendertarget.cpp:25': ('G', 'dg_render_w/h = полный размер без масштаба'),
    'xrRender_R2/r2_rendertarget.cpp:220': ('U', 'размер карты дождя увеличен для DG - в классике прежний: проверять конвейер'),
    'xrRender_R2/render_phase_sun.cpp:539': ('D', 'поля отладки каскадов - безвредно'),
    'xrRenderDX11/dx11DetailManager_VS.cpp:64': ('S', 'прошлый ветер травы - для векторов движения DG'),
    'xrRenderDX11/dx11DetailManager_VS.cpp:182': ('S', 'константы *_prev - если шейдер просит'),
    'xrRenderDX11/dx11DetailManager_VS.cpp:194': ('S', 'константа dg_grass - шейдеры DG'),
    'xrRenderPC_R4/r4_rendertarget.h:78': ('D', 'поля'),
    'xrRenderPC_R4/r4_rendertarget.h:315': ('D', 'поля'),
    'xrRenderPC_R4/r4_rendertarget_accum_direct.cpp:39': ('G', 'тень облаков - по g_dg_clouds'),
    'xrRenderPC_R4/r4_rendertarget_accum_direct.cpp:356': ('G', 'как :39'),
    'xrRender_R2/r3_R_rain.cpp:228': ('U', 'мокрость копится и сохнет (DG) вместо силы дождя - в классике прежний rain_factor: проверять конвейер'),
    'xrRender_R2/r2_rendertarget.cpp:471': ('S', 'шейдер объёмного солнца - по конвейеру'),
    'xrRender_R2/r2_rendertarget.cpp:482': ('S', 'как :471'),
    'xrRender_R2/r3_rendertarget_draw_rain.cpp:8': ('U', 'fRainFactor = мокрость DG - в классике сила дождя'),
}

RULES = [
    ('R', r'wrap_texture|forget_texture|release_buffer|buffer_kind|on_device_created|on_device_destroy|on_frame_end'),
    ('S', r'getShaderPath|renderer = "dg"|appendShaderOption|DG_VELOCITY'),
    ('O', r'^(int|float|extern|CV\.push_back)|RenderCVar'),
    ('T', r'\.create\(|rt_\w+\.create|t_dg_\w+\.create'),
    ('G', r'o\.dg_gbuffer|o\.dg_gtao|dg_scaled\(\)|taa\(\)|m_taa|ps_dg_\w+|g_dg_\w+|dg_gpu_drawing|options\.dg_gbuffer|options\.dg_gtao|rt_Velocity\._get'),
    ('D', r'^#\s*include|^(struct|class|namespace|static class|void \w+::|bool \w+::|IC void|ICF void|static bool|static int)\b'),
]


def blocks():
    for d in DIRS:
        for f in sorted(glob.glob(os.path.join(ROOT, 'src', 'Engine/Render', d, '**', '*.*'), recursive=True)):
            if not f.endswith(('.cpp', '.h', '.hpp')) or '.bak' in f:
                continue
            lines = open(f, encoding='utf-8', errors='replace').read().split('\n')
            rel = os.path.relpath(f, os.path.join(ROOT, 'src', 'Engine/Render')).replace('\\', '/')
            for i, l in enumerate(lines):
                if 'XR_RENDER_DG' not in l or not re.match(r'\s*#\s*(if|ifdef|ifndef|elif)', l):
                    continue
                depth, body, has_else, j = 0, [], False, i
                for j in range(i, min(len(lines), i + 2000)):
                    s = lines[j].strip()
                    if re.match(r'#\s*if', s):
                        depth += 1
                    elif re.match(r'#\s*endif', s):
                        depth -= 1
                        if depth == 0:
                            break
                    elif depth == 1 and re.match(r'#\s*(else|elif)', s):
                        has_else = True
                    if j > i:
                        body.append(s)
                code = [x for x in body if x and not x.startswith('//') and not x.startswith('#')]
                yield rel, i + 1, j - i, has_else, code


def classify(code):
    if not code:
        return 'D'  # одни #include
    first = code[0] if code else ''
    text = ' '.join(code[:8])
    for cls, rx in RULES:
        if cls in ('O', 'D'):
            if re.search(rx, first):
                return cls
        elif re.search(rx, text):
            return cls
    return 'U'


def main():
    rows = []
    for rel, line, size, has_else, code in blocks():
        key = '%s:%d' % (rel, line)
        cls, note = OVERRIDE.get(key, (classify(code), ''))
        summary = ' · '.join(code[:3])[:160].replace('|', '\\|')
        rows.append((rel, line, size, has_else, cls, note, summary))
    counts = {}
    for r in rows:
        counts[r[4]] = counts.get(r[4], 0) + 1
    out = ['# Расхождения R4/DG — опись к слиянию в один модуль', '',
           'Сгенерировано `tools/deps/dg_blocks.py` (net775, A3.1 `architecture_plan.md`): каждый блок',
           '`#if XR_RENDER_DG` в общем коде (`Layers/xrRender`, `xrRender_R2`, `xrRenderDX11`, `xrRenderPC_R4`).',
           'Цель A3.2: R4 и DG — одна DLL, «классика» и «новый» — конвейеры кадра; класс говорит, что станет с блоком.', '',
           '| Класс | Что делаем | Блоков |', '|---|---|---:|']
    meaning = {
        'R': 'ресурсный слой (Diligent-обёртки, устройство) — общий, всегда включён',
        'O': 'настройки и консоль `ps_dg_*` — всегда в модуле, действуют в конвейере «новый»',
        'G': 'уже под проверкой при работе — к исходной опции добавить «конвейер = новый»',
        'S': 'шейдеры — свой набор у каждого конвейера (путь `dg`/`r3`, опции сборки)',
        'T': 'цели кадра — свои у конвейера',
        'U': 'безусловное отличие — нужна явная проверка конвейера (разобрать руками)',
        'D': 'объявления, включения, функции целиком — компилируются всегда',
    }
    for c in 'RDOGSTU':
        out.append('| %s | %s | %d |' % (c, meaning[c], counts.get(c, 0)))
    out += ['', 'Всего блоков: %d.' % len(rows), '', '## Выводы разбора (12.10)', '',
            '1. **Ресурсный слой уже общий.** Обёртки Diligent (буферы, текстуры, цели, 3D-жидкость, устройство — класс R)',
            '   не меняют картинку: в объединённом модуле включены всегда, и классика рисует из тех же объектов.',
            '2. **Почти всё новое уже включается при работе** (класс G): `o.dg_gbuffer`, `o.dg_gtao`, `dg_scaled()`,',
            '   `taa().on`, `ps_dg_*`. Конвейер «классика» = эти опции выключены: одна точка — вычисление опций в',
            '   `CRender::create`/`reset` (`r2.cpp`): `o.dg_* = ... && pipeline == new`, `m_taa.on`, масштаб сцены, экспозиция',
            '   (`ps_dg_luminance`), туман, облака, зонды — через одну функцию `pipeline_new()`.',
            '3. **Безусловных отличий — 7** (класс U): MSAA (DG выключает), размер карты дождя, мокрость вместо силы дождя',
            '   (два места), проекция HUD без дрожания, карта травы вдали при загрузке. Каждое — явная проверка конвейера.',
            '4. **Главное — шейдеры** (класс S): у DG свой каталог `gamedata/shaders/dg` и кэш (`getShaderPath`, `r4_shaders.cpp`),',
            '   опция `DG_VELOCITY` всегда. Значит, элементы шейдеров (`Shader::E[]` у каждого визуала) — свои у конвейера:',
            '   `Shader` держит наборы элементов на конвейер; неактивный набор собирается при первом переключении (или',
            '   заранее по `r_keep_inactive`) и остаётся. Это ключевая правка A3.2: остальное — опции и проверки.',
            '5. **Цели кадра** (класс T + опции) — свой `CRenderTarget` у конвейера: `Target` выбирается по конвейеру;',
            '   цели неактивного держатся или отпускаются по `r_keep_inactive`.',
            '6. Классы O и D (настройки, объявления, регистрация констант) — просто компилируются всегда.',
            '', '## Блоки', '',
            '| Файл:строка | Строк | else | Класс | Начало блока |', '|---|---:|:-:|:-:|---|']
    for rel, line, size, has_else, cls, note, summary in rows:
        out.append('| `%s:%d` | %d | %s | %s | %s%s |' % (rel, line, size, 'да' if has_else else '', cls,
                   summary, (' — ' + note) if note else ''))
    rows_cv = cvar_table()
    only = sum(1 for r in rows_cv if r[8] == 'только DG')
    out += ['', '## Настройки `dg_*` (консоль)', '',
            'Читаются ли вне кода DG (вне `#if XR_RENDER_DG` и `xrRenderPC_DG`). «Только DG» — в конвейере «классика»',
            'их код не должен исполняться: проверка конвейера ставится в корне функции (обычно там, где уже есть',
            '`if (ps_dg_… > 0)` или опция `o.dg_*`), а не на каждое чтение; сами значения остаются как у игрока.',
            '', 'Только DG: %d из %d.' % (only, len(rows_cv)), '',
            '| Команда | Переменная | Тип | По умолчанию | Мин | Макс | Чтений в DG | Вне DG |',
            '|---|---|:-:|---|---|---|---:|---:|']
    for name, v, kind, dflt, lo, hi, dg_only, shared, where in rows_cv:
        out.append('| `%s` | `%s` | %s | %s | %s | %s | %d | %d |' % (name, v, kind, dflt.replace('|', '\\|'), lo, hi, dg_only, shared))
    out.append('')
    path = os.path.join(ROOT, 'doc', 'render_pipelines.md')
    open(path, 'w', encoding='utf-8', newline='\n').write('\n'.join(out))
    print(len(rows), counts, '->', path)



# ---- net775: настройки ps_dg_* - какие читаются только в коде DG (их надо выключать в конвейере «классика») ----
def dg_ranges():
    """{файл: [(начало, конец)]} - строки внутри #if XR_RENDER_DG (без ветки #else)"""
    out = {}
    for d in DIRS:
        for f in glob.glob(os.path.join(ROOT, 'src', 'Engine/Render', d, '**', '*.*'), recursive=True):
            if not f.endswith(('.cpp', '.h', '.hpp')) or '.bak' in f:
                continue
            lines = open(f, encoding='utf-8', errors='replace').read().split('\n')
            stack, ranges = [], []
            for i, l in enumerate(lines):
                s = l.strip()
                if re.match(r'#\s*if', s):
                    stack.append((i, 'XR_RENDER_DG' in s and not re.match(r'#\s*ifndef', s) and '!defined' not in s))
                elif re.match(r'#\s*(else|elif)', s) and stack:
                    st, dg = stack[-1]
                    if dg:
                        ranges.append((st, i))
                    stack[-1] = (i, False)
                elif re.match(r'#\s*endif', s) and stack:
                    st, dg = stack.pop()
                    if dg:
                        ranges.append((st, i))
            out[f] = ranges
    return out


def cvar_table():
    ranges = dg_ranges()
    reads = {}  # var -> [dg_only_reads, shared_reads]
    srcs = glob.glob(os.path.join(ROOT, 'src', 'Engine/Render', '**', '*.*'), recursive=True)
    for f in srcs:
        if not f.endswith(('.cpp', '.h', '.hpp')) or '.bak' in f or 'xrRender_console' in f:
            continue
        dg_file = '/xrRenderPC_DG/' in f.replace('\\', '/')
        if '/xrRenderPC_GL/' in f.replace('\\', '/') or '/xrRenderGL/' in f.replace('\\', '/'):
            continue
        rs = ranges.get(f, [])
        for i, l in enumerate(open(f, encoding='utf-8', errors='replace').read().split('\n')):
            for v in set(re.findall(r'\bps_dg_\w+', l)):
                inside = dg_file or any(a < i < b for a, b in rs)
                reads.setdefault(v, [0, 0])[0 if inside else 1] += 1
    con = open(os.path.join(ROOT, 'src', 'Engine/Render', 'xrRender', 'xrRender_console.cpp'), encoding='utf-8', errors='replace').read()
    regs = {}
    for m in re.finditer(r'RenderCVar::(\w+)\("(dg_\w+)",\s*&(ps_dg_\w+)(?:,\s*([^,)]+))?(?:,\s*([^,)]+))?', con):
        regs[m.group(3)] = (m.group(2), m.group(1), (m.group(4) or '').strip(), (m.group(5) or '').strip())
    defaults = dict(re.findall(r'^\s*(?:int|float|u32|Flags32)\s+(ps_dg_\w+)\s*=\s*([^;]+);', con, re.M))
    rows = []
    for v in sorted(set(regs) | set(reads)):
        name, kind, lo, hi = regs.get(v, ('—', '?', '', ''))
        dg_only, shared = reads.get(v, [0, 0])
        where = 'только DG' if shared == 0 and dg_only else ('и в R4' if shared else 'нигде')
        rows.append((name, v, kind, defaults.get(v, '?').strip(), lo, hi, dg_only, shared, where))
    return rows


if __name__ == '__main__':
    main()
