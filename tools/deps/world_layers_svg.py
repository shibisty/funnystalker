# -*- coding: utf-8 -*-
"""net1422: схема слоёв игры (doc/world_layers.svg) по числам world_layers.py. Стиль - как у render_svg.py."""
import math

W = 1680
PAD = 28
BAND_X, BAND_W = 28, 1010
GUT_X = BAND_X + BAND_W            # жёлоб со стрелками склеек
GUT_W = 330
MODE_X = GUT_X + GUT_W
MODE_W = W - MODE_X - PAD
TOP = 96
BOX_H, GAP = 42, 8

ORDER = ['level', 'world', 'sim', 'player']
TITLE = {'level': 'Уровень', 'world': 'Мир', 'sim': 'Симуляция', 'player': 'Игрок', 'mode': 'Режим игры: сюжет'}
NEEDS = {'level': 'чтобы существовать, не нужно ничего',
         'world': 'время, погода, перечень уровней · нужны уровни',
         'sim': 'объекты, триггеры, смарт-террейны, НПС · нужен мир, игроки не нужны',
         'player': 'массив игроков · нужен мир; симуляцией и сюжетом может пользоваться, может нет'}

CSS = ('.bg{fill:#12151a}.row{fill:#191d24}.lay{fill:#e6e9ee;font-size:17px;font-weight:700}'
       '.need{fill:#8b94a3;font-size:12px}.box{fill:#232a34;stroke:#39424f;stroke-width:1}'
       '.mode{fill:#221d2b;stroke:#6d5591;stroke-width:1}.nm{fill:#e6e9ee;font-size:13px;font-weight:600}'
       '.fc{fill:#8b94a3;font-size:11px}.ttl{fill:#e6e9ee;font-size:19px;font-weight:700}'
       '.note{fill:#8b94a3;font-size:12px}.warn{fill:#e0a458;font-size:12px;font-weight:600}'
       '.bad{fill:#e07a6a;font-size:12px;font-weight:600}.glue{stroke:#c98a3e;stroke-width:1.6;fill:none}'
       '.gluem{stroke:#8f6fc0;stroke-width:1.6;fill:none}.cnt{fill:#e0a458;font-size:12px;font-weight:700}'
       '.cntm{fill:#b39ddb;font-size:12px;font-weight:700}.th{fill:#8b94a3;font-size:11px;font-weight:600;letter-spacing:.04em}'
       '.td{fill:#e6e9ee;font-size:12px}.ok{fill:#5fb37a;font-size:12px;font-weight:600}')


def esc(text):
    return str(text).replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')


def text_w(text, size=13):
    return len(text) * size * 0.56


def flow(blocks, width):
    """Блоки в ряды: ширина блока - по подписи и числу файлов. [(x, ряд, ширина, имя, файлов)]."""
    out, x, row = [], 0, 0
    for name, count in blocks:
        w = max(text_w(name) + 22, 44 + math.sqrt(count) * 9)
        w = min(w, width)
        if x and x + w > width:
            x, row = 0, row + 1
        out.append((x, row, w, name, count))
        x += w + GAP
    return out, row + 1


def render(data, path):
    o = []
    bands = {}
    y = TOP
    for layer in ORDER[::-1]:                     # игрок сверху
        blocks = list(data['blocks'].get(layer, {}).items())
        placed, rows = flow(blocks, BAND_W - 28)
        h = 54 + rows * (BOX_H + GAP) + 6
        bands[layer] = (y, h, placed)
        y += h + 14
    bottom = y - 14

    total_glue = sum(v['includes'] for k, v in data['glue'].items() if not k.endswith('>mode'))
    glue_files = sum(v['files'] for k, v in data['glue'].items() if not k.endswith('>mode'))
    mode_glue = sum(v['includes'] for k, v in data['glue'].items() if k.endswith('>mode'))

    height = bottom + 400
    o.append('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" '
             'font-family="Inter, Segoe UI, sans-serif">' % (W, height, W, height))
    o.append('<style>%s</style>' % CSS)
    o.append('<defs><marker id="ah" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="9" markerHeight="9" '
             'markerUnits="userSpaceOnUse" orient="auto"><path d="M0,0 L10,5 L0,10 z" fill="#c98a3e"/></marker>'
             '<marker id="am" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="9" markerHeight="9" '
             'markerUnits="userSpaceOnUse" orient="auto"><path d="M0,0 L10,5 L0,10 z" fill="#8f6fc0"/></marker></defs>')
    o.append('<rect class="bg" x="0" y="0" width="%d" height="%d"/>' % (W, height))
    o.append('<text class="ttl" x="%d" y="44">Слои игры: что есть в коде и где слои склеены</text>' % PAD)
    o.append('<text class="warn" x="%d" y="66">Нижний слой включает заголовки верхнего: %d включений в %d файлах. '
             'Слои тянут режим игры: %d включений.</text>' % (PAD, total_glue, glue_files, mode_glue))
    o.append('<text class="note" x="%d" y="84">Должно быть: слой существует без верхних и ничего о них не знает; '
             'режим игры пользуется слоями, слои о нём не знают.</text>' % PAD)

    for layer in ORDER[::-1]:
        by, bh, placed = bands[layer]
        o.append('<rect class="row" x="%d" y="%d" width="%d" height="%d" rx="7"/>' % (BAND_X, by, BAND_W, bh))
        o.append('<text class="lay" x="%d" y="%d">%s</text>' % (BAND_X + 14, by + 26, TITLE[layer]))
        o.append('<text class="fc" x="%d" y="%d">%d файлов</text>' % (
            BAND_X + 14 + text_w(TITLE[layer], 17) * 1.18 + 12, by + 26, data['files'].get(layer, 0)))
        o.append('<text class="need" x="%d" y="%d">%s</text>' % (BAND_X + 14, by + 44, esc(NEEDS[layer])))
        for bx, row, bw, name, count in placed:
            x0, y0 = BAND_X + 14 + bx, by + 54 + row * (BOX_H + GAP)
            o.append('<rect class="box" x="%.0f" y="%d" width="%.0f" height="%d" rx="5"/>' % (x0, y0, bw, BOX_H))
            o.append('<text class="nm" x="%.0f" y="%d">%s</text>' % (x0 + 9, y0 + 18, esc(name)))
            o.append('<text class="fc" x="%.0f" y="%d">%d</text>' % (x0 + 9, y0 + 33, count))

    # режим игры - колонка справа на всю высоту слоёв
    o.append('<rect class="mode" x="%d" y="%d" width="%d" height="%d" rx="7"/>' % (MODE_X, TOP, MODE_W, bottom - TOP))
    o.append('<text class="lay" x="%d" y="%d">%s</text>' % (MODE_X + 14, TOP + 26, TITLE['mode']))
    o.append('<text class="fc" x="%d" y="%d">%d файлов в движке, остальное - скрипты</text>' % (
        MODE_X + 14, TOP + 44, data['files'].get('mode', 0)))
    my = TOP + 62
    for name, count in data['blocks'].get('mode', {}).items():
        o.append('<rect class="box" x="%d" y="%d" width="%d" height="%d" rx="5"/>' % (MODE_X + 14, my, MODE_W - 28, BOX_H))
        o.append('<text class="nm" x="%d" y="%d">%s</text>' % (MODE_X + 23, my + 18, esc(name)))
        o.append('<text class="fc" x="%d" y="%d">%d</text>' % (MODE_X + 23, my + 33, count))
        my += BOX_H + GAP
    o.append('<text class="need" x="%d" y="%d">один режим при любом числе игроков</text>' % (MODE_X + 14, my + 16))

    # склейки между слоями: дорожки в жёлобе, стрелка снизу вверх
    pairs = [k for k in data['glue'] if not k.endswith('>mode')]
    pairs.sort(key=lambda k: (ORDER.index(k.split('>')[1]) - ORDER.index(k.split('>')[0]), -data['glue'][k]['includes']))
    lane_w = 34
    out_slot = {l: 0 for l in ORDER}
    in_slot = {l: 0 for l in ORDER}
    for i, key in enumerate(pairs):
        src, dst = key.split('>')
        row = data['glue'][key]
        sy, sh, _ = bands[src]
        dy, dh, _ = bands[dst]
        y1 = sy + 22 + out_slot[src] * 16
        y2 = dy + dh - 22 - in_slot[dst] * 16
        out_slot[src] += 1
        in_slot[dst] += 1
        lx = GUT_X + 26 + i * lane_w
        width = 1.2 + min(3.4, row['includes'] / 45.0)
        o.append('<polyline class="glue" style="stroke-width:%.1f" marker-end="url(#ah)" '
                 'points="%d,%d %d,%d %d,%d %d,%d"/>' % (width, GUT_X, y1, lx, y1, lx, y2, GUT_X + 3, y2))
        o.append('<text class="cnt" x="%d" y="%d" transform="rotate(-90 %d %d)" text-anchor="middle">%d</text>' % (
            lx - 5, (y1 + y2) // 2, lx - 5, (y1 + y2) // 2, row['includes']))

    # слои -> режим: горизонтальные стрелки через жёлоб
    for layer in ORDER:
        key = layer + '>mode'
        if key not in data['glue']:
            continue
        by, bh, _ = bands[layer]
        yy = by + bh // 2 + 6
        x_from = GUT_X + 26 + len(pairs) * lane_w + 4
        o.append('<line class="gluem" x1="%d" y1="%d" x2="%d" y2="%d" marker-end="url(#am)"/>' % (x_from, yy, MODE_X - 3, yy))
        o.append('<line class="gluem" x1="%d" y1="%d" x2="%d" y2="%d" stroke-dasharray="3 4"/>' % (GUT_X, yy, x_from, yy))
        o.append('<text class="cntm" x="%d" y="%d" text-anchor="middle">%d</text>' % (
            (x_from + MODE_X) // 2, yy - 6, data['glue'][key]['includes']))

    # таблица склеек
    ty = bottom + 40
    o.append('<text class="lay" x="%d" y="%d">Склейки по убыванию</text>' % (PAD, ty))
    cols = [PAD, PAD + 250, PAD + 340, PAD + 420, PAD + 1000]
    ty += 22
    for x, head in zip(cols, ('ОТКУДА → КУДА', 'ВКЛЮЧЕНИЙ', 'ФАЙЛОВ', 'КТО ТЯНЕТ', 'ЧТО ТЯНУТ')):
        o.append('<text class="th" x="%d" y="%d">%s</text>' % (x, ty, head))
    for key, row in data['glue'].items():
        ty += 19
        src, dst = key.split('>')
        o.append('<text class="td" x="%d" y="%d">%s → %s</text>' % (cols[0], ty, TITLE[src], TITLE[dst].split(':')[0]))
        o.append('<text class="%s" x="%d" y="%d">%d</text>' % ('cntm' if dst == 'mode' else 'cnt', cols[1], ty, row['includes']))
        o.append('<text class="td" x="%d" y="%d">%d</text>' % (cols[2], ty, row['files']))
        o.append('<text class="note" x="%d" y="%d">%s</text>' % (cols[3], ty, esc(', '.join(
            '%s %d' % (f.split('/')[-1], n) for f, n in row['top_sources'][:3] if len(f.split('/')[-1]) < 34))))
        o.append('<text class="note" x="%d" y="%d">%s</text>' % (cols[4], ty, esc(', '.join(
            '%s %d' % (f.split('/')[-1], n) for f, n in row['top_targets'][:3]))))

    # обращения по имени
    ty += 34
    o.append('<text class="lay" x="%d" y="%d">Обращения по имени из слоёв, которым они не положены</text>' % (PAD, ty))
    owners = {'актёр (g_actor / Actor())': ('player', 'mode'), 'симулятор (alife() / get_alife())': ('sim', 'mode')}
    for name, by_layer in data['names'].items():
        ty += 20
        parts = []
        for layer in ORDER:
            if layer in owners.get(name, ()) or layer not in by_layer:
                continue
            parts.append('%s %d (файлов: %d)' % (TITLE[layer].lower(), by_layer[layer]['uses'], by_layer[layer]['files']))
        o.append('<text class="td" x="%d" y="%d">%s</text>' % (PAD, ty, esc(name)))
        o.append('<text class="bad" x="%d" y="%d">%s</text>' % (PAD + 300, ty, esc(' · '.join(parts) or 'нет')))
    ty += 30
    o.append('<text class="note" x="%d" y="%d">Число в блоке - файлов. Оранжевая стрелка - нижний слой включает заголовки '
             'верхнего (число включений); фиолетовая - слой включает заголовки режима игры.</text>' % (PAD, ty))
    o.append('<text class="note" x="%d" y="%d">Разметка по каталогам; каркас (скриптовый движок, сеть, консоль, отладка, устройство) '
             'в счёт не идёт. Пересобирается: python3 tools/deps/world_layers.py</text>' % (PAD, ty + 18))
    o.append('</svg>')
    with open(path, 'w', encoding='utf-8') as f:
        f.write('\n'.join(o) + '\n')
