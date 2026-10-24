#!/usr/bin/env python3
# net994: подписи и описания расширенных настроек графики из doc/console_commands.md -> res/gamedata/ui/menu/options_docs.js
# Запуск из корня репозитория: python tools/ui/gen_options_docs.py
# Строка таблицы: | `имя` | значения | что делает | сборка |. Подпись - первое предложение без скобок и номеров netNNN,
# описание - весь текст. Файл перезаписывается целиком; правки подписей - в doc/console_commands.md или в
# OVERRIDES ниже (короткие подписи там, где текст в документации длинный).
import json, re, sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
src = root / 'doc' / 'console_commands.md'
out = root / 'res' / 'gamedata' / 'ui' / 'menu' / 'options_docs.js'

OVERRIDES = {
    'dg_ssr': 'Отражения в экранном пространстве (SSR)',
    'dg_ssgi': 'Непрямой свет в экранном пространстве (SSGI)',
    'dg_gtao': 'Затенение окружения (GTAO)',
    'dg_taa': 'Сглаживание TAA',
    'dg_fog': 'Объёмный туман',
    'dg_clouds': 'Объёмные облака',
    'dg_probe': 'Зонды отражённого света',
}

def clean(t):
    t = t.replace('**', '').replace('`', '')
    t = re.sub(r'\b(DG|R4|GL|R2|DG и R4)\s*\((net[^)]*)\)\s*:?\s*', '', t)
    t = re.sub(r'\(?\bnet\d+[a-z]?(?:[,/–-]\s*net?\d+[a-z]?)*\)?\s*:?\s*', '', t)
    t = re.sub(r'\s+', ' ', t).strip(' :;.—-')
    return t

PREFIXES = ('dg_', 'r_', 'r1_', 'r2_', 'r3_', 'r4_', 'rs_', 'vid_', 'texture_')

def choices_of(t):
    # «… — 0 DLAA (родное), 1 качество, 2 баланс» -> ([[0, 'DLAA'], [1, 'Качество'], ...], текст до перечня)
    m = re.search(r'(?:—|:)\s*(0\s+[^;.]+)', t)
    if not m:
        return None, t
    seq = m.group(1)
    items = re.findall(r'(\d+)\s+(.+?)(?=,\s*\d+\s|$)', seq)
    nums = [int(n) for n, _ in items]
    if len(items) < 2 or nums != list(range(nums[0], nums[0] + len(nums))):
        return None, t
    out = []
    for n, txt in items:
        txt = re.sub(r'\s*\([^)]*\)?', '', txt).strip(' ,—-')
        out.append([int(n), (txt[:1].upper() + txt[1:])[:40]])
    return out, t[:m.start()].strip(' ,—-:')

def label_of(t):
    s = re.split(r'(?<=[^.])\.\s|;\s', t, maxsplit=1)[0]
    s = re.sub(r'\s*\([^)]*\)', '', s)
    s = re.sub(r'\s*\([^)]*$', '', s).replace(')', '').strip(' ,.—-')
    if len(s) > 72:
        s = s[:72].rsplit(' ', 1)[0].rstrip(' ,—-') + '…'
    return s[:1].upper() + s[1:] if s else s

docs, section = {}, ''
for line in src.read_text(encoding='utf-8').splitlines():
    if line.startswith('## '):
        section = line[3:].strip()
    m = re.match(r'\|\s*`([A-Za-z0-9_]+)`\s*\|([^|]*)\|([^|]*)\|', line)
    if not m:
        continue
    name, values, what = m.group(1), m.group(2).strip(), m.group(3).strip()
    if name in docs or not name.startswith(PREFIXES):
        continue
    d = clean(what)
    ch, head = choices_of(d)
    lab = OVERRIDES.get(name) or label_of(head if ch else d) or name
    restart = bool(re.search(r'vid_restart|перезапуск', what + values, re.I))
    docs[name] = {'l': lab, 'd': d[:400], 'v': clean(values)[:60], 'r': restart}
    if ch:
        docs[name]['c'] = ch

body = json.dumps(docs, ensure_ascii=False, indent=0, sort_keys=True)
out.write_text('// net994: СГЕНЕРИРОВАНО tools/ui/gen_options_docs.py из doc/console_commands.md - не править руками.\n'
               '// { имя: { l: подпись, d: описание, v: значения из документации, r: нужен vid_restart, c?: [[число, подпись]] } }\n'
               'export const DOCS = ' + body + ';\n', encoding='utf-8')
print(f'{len(docs)} commands -> {out}')
