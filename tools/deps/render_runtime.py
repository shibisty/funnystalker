# net399, обновлено net897, net1142, 2026-12-10 (состояние net1443): схема времени выполнения (doc/architecture-runtime.svg). Содержание правится здесь руками
# вместе с doc/roadmap.md и doc/status-*.md; запуск: python3 tools/deps/render_runtime.py
import html, textwrap
W = 1680
o = []
def esc(s): return html.escape(s, quote=False)
def wrap(s, px, cw):
    n = max(8, int(px / cw))
    return textwrap.wrap(s, n) or [""]
def box(x, y, w, cls, title, body, h=None):
    tl = wrap(title, w - 20, 7.4)
    bl = []
    for para in body:
        bl += wrap(para, w - 20, 6.3)
    hh = 14 + 16 * len(tl) + 14 * len(bl) + 6
    if h is None: h = hh
    if cls == "plan":
        o.append(f'<rect class="plan" x="{x}" y="{y}" width="{w}" height="{h}" rx="5"/>')
    else:
        o.append(f'<rect class="box {cls}" x="{x}" y="{y}" width="{w}" height="{h}" rx="5"/>')
    ty = y + 18
    for t in tl:
        o.append(f'<text class="nm" x="{x+10}" y="{ty}">{esc(t)}</text>'); ty += 16
    for t in bl:
        o.append(f'<text class="fc" x="{x+10}" y="{ty-2}">{esc(t)}</text>'); ty += 14
    return y + h
def col(x, y, w, h, title, sub):
    o.append(f'<rect class="col" x="{x}" y="{y}" width="{w}" height="{h}" rx="8"/>')
    o.append(f'<text class="h" x="{x+16}" y="{y+26}">{esc(title)}</text>')
    o.append(f'<text class="hs" x="{x+16}" y="{y+43}">{esc(sub)}</text>')
def sect(x, y, t):
    o.append(f'<text class="h" x="{x}" y="{y}">{esc(t)}</text>')
def stack(x, y, w, items, gap=8):
    for cls, t, b in items:
        y = box(x, y, w, cls, t, b) + gap
    return y
def pair(x, y, w, a, b, gap=10):
    hw = (w - gap) // 2
    # одинаковая высота пары
    def hgt(it):
        cls, t, bd = it
        tl = wrap(t, hw - 20, 7.4); bl = []
        for p in bd: bl += wrap(p, hw - 20, 6.3)
        return 14 + 16 * len(tl) + 14 * len(bl) + 6
    h = max(hgt(a), hgt(b))
    box(x, y, hw, a[0], a[1], a[2], h); box(x + hw + gap, y, hw, b[0], b[1], b[2], h)
    return y + h + 8

# ---------------- колонки ----------------
SX, SW = 28, 520
TX, TW = 572, 420
CX, CW = 1016, 636
TOP = 84

server = [
 ("ok", "xrServer + game_sv_single — авторитет мира", ["спавн и уничтожение, A-Life онлайн/офлайн, время; звук мира — клиентам (net197)"]),
]
srv_pairs = [
 (("ok", "A-Life + детальный ИИ", ["GOAP + Lua-схемы; шов stalker_sim::tick (8a); расписание A-Life и для онлайна (4a)"]),
  ("ok", "Физика — только Jolt", ["персонажи CharacterVirtual, трупы и «сбит с ног», машины, ракеты; ODE удалён из проекта (P9, net738–744)"])),
 (("ok", "null-рендер по умолчанию (B2.5)", ["без окна и устройства: уровень 1,3 с, куча 536 МБ, ~94 fps (net366); кости — ядро xrAnimation"]),
  ("ok", "xrWorld — мир без рендера (W1–W3)", ["погода, воздух, «внутри/снаружи», свет в точке, ветер, поле огня — одинаково у всех"])),
 (("ok", "mp/server: намерения игрока (R3)", ["intent_guard; разговор, торговля, ПДА, физобъекты — проекции (17.3–17.5, 17.8)"]),
  ("wip", "Шаг 1b: актёр #0 — первому клиенту", ["net156 сделано; открыто: смерть #0, скриптовые эффекты на актёра у клиента"])),
]
srv_after = [
 ("wip", "17.6 — «игрок» в скриптах мира", ["разрез actor_binder, db.actor по местам чтения, реестры на игрока; актёры всех игроков в A-Life (= R7)"]),
]
srv_plan_pairs = [
 (("plan", "Свет NPC — величина мира (A5 = W5)", ["стелс не зависит от рендера; W4 — разделение CEnvironment"]),
  ("plan", "Сейв = снимок мира (5c)", ["сейчас память и план NPC пишет клиент"])),
 (("plan", "ID объекта шире u16 (5b)", ["вместе с кодеком 8"]),
  ("plan", "xrAiHost отдельным процессом (9)", ["состояние ИИ вне процесса (5) — опись сделана"])),
 (("plan", "ИИ: обход и расхождение (AI0–AI3)", ["физобъекты и трупы, ORCA, укрытие от дождя"]),
  ("plan", "Большой мир: уровни склеиваются", ["страницы геометрии, ячейки мира, координаты от камеры (GD6)"])),
]
srv_fallback = [("ok", "/listen и кооператив", ["хост и сервер в одном процессе; кооп проверен: машины, лечение, сон, двери (net255–321)"])]

trans = [
 ("ok", "Ненадёжный, nodelay — кадры позы", ["NPC, монстры, машины (net255–262); свой актёр — на сервер"]),
 ("ok", "Надёжный — спавн, события, смены", ["M_EVENT; сообщения клиентов — в главный поток сервера (net216)"]),
 ("ok", "xrNetServer = GNS + transport", ["xrNet2 влит (net175), GameSpy и старые режимы MP удалены (net181)"]),
 ("ok", "mp/protocol: сообщения игрока (R1–R6)", ["8 GE_PLAYER_* с реестром, роли и жетоны, разделы ПДА, диагностика -mp_diag"]),
 ("ok", "Часы сервера — эталон (net139)", ["MSYS_PING 1 Гц, ресинк по выбросу"]),
 ("plan", "Кодек кадров и состояний (8) — A4", ["после blend-space (A3 = M3): не кодировать то, что выводится из движения"]),
 ("plan", "Чат между игроками (10)", []),
]

client = [
 ("ok", "Марионетки: очередь NET, интерполяция 100 мс", ["NPC, монстры, машины, физобъекты по элементам"]),
]
cl_pairs = [
 (("ok", "Свой актёр на Jolt по правилам Source", ["CharacterVirtual, ступеньки, лестницы, камера Jolt; сквозь трупы (net397)"]),
  ("ok", "Анимация на ozz по умолчанию", ["выборка и смешивание (net331); скелет — модуль xrAnimation (M1b)"])),
 (("ok", "Звук: miniaudio", ["среды и реверб по геометрии, окклюзия, 5.1/7.1, оглушение (S0–S7)"]),
  ("ok", "Интерфейс: xrUICore/html — RmlUi + QuickJS", ["весь UI: меню, настройки, HUD, ПДА с картой, инвентарь, торговля, разговоры; старого нет (U2–U7, net965–991)"])),
 (("ok", "Эффекты: GPU-частицы, огонь, дождь", ["брызги, попадания, капли и капель, марево; огонь мира F7; пылинки (net893–895)"]),
  ("ok", "xrResources: загрузка в фоне (RS0–RS4)", ["кэш файлов, прогрев к онлайну, текстуры с заглушкой, модели и звуки на фоне; подгрузок в кадре 64 → 14 (net911–936)"])),
]
render = [
 (("ok", "Один модуль рендера DG", ["конвейеры «классика» (= R4, -r4) и «новый» (-rdg), смена r_pipeline на лету (A3, net776–790)"]),
  ("ok", "Всё через Diligent, бэкенд при запуске", ["D3D12 по умолчанию (DXC 6.6–6.8, Agility SDK, DLSS); D3D11 снимается после Vulkan (net1111)"])),
 (("wip", "Vulkan: V3 сделан, дальше V4 (vulkan_plan)", ["DXC → SPIR-V, Затон рисуется со скоростью около D3D12 (net1159–1160); V4 состояния и очереди, V5 DLSS, V6 паритет"]),
  ("ok", "«Новый»: dg_plan ступени 1–3, 5; материалы", ["G-буфер, TAA/DLSS, GTAO, атмосфера и облака, туман, зонды, SSR/SSGI; параллакс и мокрость по рельефу (§3.20)"])),
 (("ok", "GPU-driven GD0–GD5 + VG0–VG5", ["level.vg: запечённая статика кластерами, DAG LOD, поток страниц; отбор и тени солнца на GPU; деревья и импосторы; дальний план FP1–FP6"]),
  ("wip", "GI по SDF, G1–G6 (gi_plan)", ["SDF-каскады, кэш излучения, экранные зонды, отражения — написано, ждёт прогона в игре (net1098–1107, 1121)"])),
 (("wip", "NG (-rng): рендер нового поколения (ng_plan)", ["кластерный свет точечных ламп и прожекторов (NG3a), кэш статического слоя теней ламп (NG4a): Юпитер rp_lights ЦП 10 → 2,4 мс (net1378–1401)"]),
  ("plan", "NG дальше: NG3b Forward+, NG4b–NG7", ["сравнение с Forward+, отсечение и мешлеты, GI и ReSTIR, пост-обработка; xrCompute — вычисления в несколько путей"])),
]
dg = [
 ("tmp", "Узкие места (замер 16.10): GPU кадра 21–30 мс, rp_lights ЦП 10–12 мс", ["тени источников на ЦП; после VG/GI не перемерялось; GL-модуль отстаёт; два пути статики (level.vg и normal) живут параллельно"]),
 ("plan", "Дальше: Vulkan V4–V6 → снятие D3D11; VG6–VG8; O3–O6", ["тени источников на GPU, visibility buffer / mesh-шейдеры, WebGPU / WebGL2 (G), Metal (A3.7), RT: тени → AO → отражения → DDGI"]),
]
cl_plan = [(("plan", "Blend-space локомоции (M3 = A3)", ["марионеткам хватит позиции и курса"]),
            ("plan", "IK на ozz (M4), рэгдолл из позы (M5)", []))]

y = TOP + 56
y = stack(SX + 14, y, SW - 28, server)
for a, b in srv_pairs: y = pair(SX + 14, y, SW - 28, a, b)
y = stack(SX + 14, y, SW - 28, srv_after)
sect(SX + 16, y + 16, "По целевой модели — сюда"); y += 26
for a, b in srv_plan_pairs: y = pair(SX + 14, y, SW - 28, a, b)
sect(SX + 16, y + 16, "Запасной режим"); y += 26
y = stack(SX + 14, y, SW - 28, srv_fallback)
ys = y

y = TOP + 56
y = stack(TX + 14, y, TW - 28, trans)
o.append(f'<text class="note" x="{TX+16}" y="{y+14}">Владение объектом не передаётся никогда:</text>')
o.append(f'<text class="note" x="{TX+16}" y="{y+30}">онлайн — переключение подробности, не миграция.</text>')
o.append(f'<text class="note" x="{TX+16}" y="{y+52}">Худший случай принят: при плохой связи</text>')
o.append(f'<text class="note" x="{TX+16}" y="{y+68}">персонажи дёргаются — это не повод</text>')
o.append(f'<text class="note" x="{TX+16}" y="{y+84}">вернуть владение клиенту.</text>')
yt = y + 96

y = TOP + 56
y = stack(CX + 14, y, CW - 28, client)
for a, b in cl_pairs: y = pair(CX + 14, y, CW - 28, a, b)
sect(CX + 16, y + 16, "Рендер — подробно в doc/architecture-render.svg"); y += 26
for a, b in render: y = pair(CX + 14, y, CW - 28, a, b)
y = stack(CX + 14, y, CW - 28, dg)
sect(CX + 16, y + 16, "Анимация дальше"); y += 26
for a, b in cl_plan: y = pair(CX + 14, y, CW - 28, a, b)
yc = y

H1 = max(ys, yt, yc) - TOP + 8
body = o; o = []
col(SX, TOP, SW, H1, "СИМУЛЯЦИЯ — сервер -headless (процесс мира)", "xr_3da -headless: xrEngine + xrGame + null-рендер; 94 fps, без окна")
col(TX, TOP, TW, H1, "ТРАНСПОРТ — xrNetServer (GNS)", "два канала; протокол игрока — mp/protocol")
col(CX, TOP, CW, H1, "КЛИЕНТ — проигрывание, рендер, ввод", "xr_3da: xrEngine + xrGame + DG на D3D12 (Vulkan V4 — в работе), NG — прототип; Затон, «новый»: 35–39 fps (16.10)")
cols = o; o = body
def arr(x1, x2, yy, lab, back=False):
    o.append(f'<path class="arr" d="M{x1},{yy} L{x2},{yy}" marker-end="url(#a)"' + (' marker-start="url(#a)"' if back else '') + '/>')
    o.append(f'<text class="arrl" text-anchor="middle" x="{(x1+x2)/2}" y="{yy-5}">{lab}</text>')
arr(SX + SW + 2, TX - 2, TOP + 75, "позы", True)
arr(SX + SW + 2, TX - 2, TOP + 140, "события", True)
arr(TX + TW + 2, CX - 2, TOP + 75, "позы", True)
arr(TX + TW + 2, CX - 2, TOP + 140, "спавн", False)

Y2 = TOP + H1 + 20
frame_items = [
 (("ok", "xrJobs: граф кадра (T0–T3)", ["стадии, уровни, сродство MainThread, рельсы AssertMainThreadStage; логика → poses → particles → рендер"]),
  ("ok", "Запись рендера в потоки; очередь compute", ["отложенные контексты со своим учётом состояний (net865–866); -dg_async: вторая очередь, заборы, облака на compute (O2, net1110–1120; на Vulkan — V4)"])),
 (("plan", "T4–T6: снимок мира рендера", ["render N ∥ game N+1; запись G-буфера и теней источников пачками"]),
  ("plan", "T2 Jolt на xrJobs (P6), T3 позы пачкой (M2.2)", ["опора для снимка рендера и для сервера"])),
]
GX, GW = 28, 1624
Hf = 56 + 4
for a, b in frame_items:
    _save = o; o = []; _y = pair(GX + 14, 0, GW - 28, a, b); o = _save; Hf += _y
o.append(f'<rect class="col" x="{GX}" y="{Y2}" width="{GW}" height="{Hf}" rx="8"/>')
o.append(f'<text class="h" x="{GX+16}" y="{Y2+26}">КАДР И ПОТОКИ — xrJobs (оба процесса)</text>')
o.append(f'<text class="hs" x="{GX+16}" y="{Y2+43}">замер 16.10, Затон, DG «новый», D3D12: ЦП rp_cull_main ~1 мс, rp_gbuffer ~1 мс, rp_lights 10–12 мс; GPU кадра 21–30 мс — кадр упирается в GPU и тени источников</text>')
Y3 = Y2 + Hf + 20
tools = [
 (("ok", "SDK = клиент с привилегиями", ["sdk-python (PyQt6) + xrSdk.dll: движок внутри; спавн, сцены, захват, меню B3"]),
  ("ok", "xrTests (doctest) и CI, ворота", ["слои 0 вверх, ODE не возвращается, db.actor не растёт; внешние библиотеки — подмодули (net745)"])),
 (("ok", "Ловля ошибок (E0–E6)", ["Crashpad + Sentry, Debug/ASan, самописец, lockdep, Tracy, TSan (net750–771)"]),
  ("ok", "Переписи и замеры", ["frame_census (rp_*/cb_*/gd*), -frame_diag_all, r_pso_census, RenderDoc, r__step_pair"])),
]
Ht = 56 + 4
for a, b in tools:
    _save = o; o = []; _y = pair(GX + 14, 0, GW - 28, a, b); o = _save; Ht += _y
Y4 = Y3 + Ht + 20
nxt = [
 "1. Сейчас — интерфейс (ui_split_plan): блюпринты экранов UI0–UI2c сделаны (net1436–1443) → UI2d RmlUi на GL → UI1 ч.2 (судьба 114 старых экранов) → UI3 перенос оставшихся экранов → UI4–UI6 снятие старого.",
 "2. Слои игры и игрок первичен (world_layers_plan): профили всех игроков сделаны (net1430–1433) → симуляция не ждёт игрока → карты mp как уровни мира; сеть: RL1 проверка → RL2–RL3, кодек поз (8).",
 "3. Рендер: Vulkan V4–V6 → снятие D3D11; GI G4–G6 прогон → G7–G9; VG6–VG8; O3–O6; NG3b. Тесты: прогон всех уровней × DG/NG, стенды как регрессия.",
 "4. Игра и ИИ: G5a способности монстров компонентами, G6 события в Lua, G9 линтер контента; ИИ AI0–AI3; разрушения D0.2–D3; эффекты F5, аномалии, бочки.",
]
Hn = 56 + 20 * len(nxt) + 30
H = Y4 + Hn + 20

hdr = f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" font-family="Inter, Segoe UI, sans-serif">
<style>
.bg{{fill:#12151a}}.col{{fill:#191d24;stroke:#2a313c;stroke-width:1}}
.ttl{{fill:#e6e9ee;font-size:19px;font-weight:700}}.sub{{fill:#8b94a3;font-size:12px}}
.h{{fill:#e6e9ee;font-size:14px;font-weight:700;letter-spacing:.02em}}.hs{{fill:#8b94a3;font-size:11px}}
.box{{fill:#232a34;stroke:#39424f;stroke-width:1}}
.ok{{stroke:#5fb37a;stroke-width:1.5}}.wip{{stroke:#c98a3e;stroke-width:1.5}}.plan{{stroke:#6d7787;stroke-width:1.2;stroke-dasharray:5 4;fill:#1c2129}}.tmp{{stroke:#b8534d;stroke-width:1.5}}
.nm{{fill:#e6e9ee;font-size:12.5px;font-weight:600}}.fc{{fill:#8b94a3;font-size:11px}}
.arr{{stroke:#8b94a3;stroke-width:1.4;fill:none}}.arrl{{fill:#b3bac6;font-size:10.5px}}
.note{{fill:#8b94a3;font-size:12px}}.nx{{fill:#c4cad4;font-size:12px}}
</style>
<defs><marker id="a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="8" markerHeight="8" orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" fill="#8b94a3"/></marker></defs>
<rect class="bg" width="{W}" height="{H}"/>
<text class="ttl" x="28" y="42">Архитектура времени выполнения: где стоим 10 декабря 2026</text>
<text class="sub" x="28" y="62">Целевая модель: весь A-Life живёт в симуляции, клиент проигрывает и рисует. Два процесса на одной машине; последняя правка — net1443.</text>
'''
leg = []
lx = 1180
for cls, name in (("ok", "работает"), ("wip", "в работе"), ("plan", "план"), ("tmp", "узкое место / долг")):
    if cls == "plan":
        leg.append(f'<rect class="plan" x="{lx}" y="30" width="14" height="14" rx="3"/>')
    else:
        leg.append(f'<rect class="box {cls}" x="{lx}" y="30" width="14" height="14" rx="3"/>')
    leg.append(f'<text class="fc" x="{lx+20}" y="42">{name}</text>')
    lx += 20 + 7 * len(name) + 22

out = [hdr] + leg + cols
out += o
o = []
y = Y2 + 56
for a, b in frame_items: y = pair(GX + 14, y, GW - 28, a, b)
out += o
o = []
o.append(f'<rect class="col" x="{GX}" y="{Y3}" width="{GW}" height="{Ht}" rx="8"/>')
o.append(f'<text class="h" x="{GX+16}" y="{Y3+26}">ИНСТРУМЕНТЫ И КАЧЕСТВО</text>')
o.append(f'<text class="hs" x="{GX+16}" y="{Y3+43}">слои сборки — doc/architecture-layers.svg (восходящих зависимостей 0; число проектов и файлов — на самой схеме)</text>')
y = Y3 + 56
for a, b in tools: y = pair(GX + 14, y, GW - 28, a, b)
out += o
o = []
o.append(f'<rect class="col" x="{GX}" y="{Y4}" width="{GW}" height="{Hn}" rx="8"/>')
o.append(f'<text class="h" x="{GX+16}" y="{Y4+28}">Что дальше — порядок из doc/roadmap.md и планов</text>')
yy = Y4 + 52
for t in nxt:
    o.append(f'<text class="nx" x="{GX+16}" y="{yy}">{esc(t)}</text>'); yy += 20
o.append(f'<text class="note" x="{GX+16}" y="{yy+8}">Сводка и чекпоинт — doc/en/TODO.md (ru/, ua/ — переводы). Содержание правится руками в tools/deps/render_runtime.py; пересобирается: python3 tools/deps/render_runtime.py</text>')
out += o
out.append('</svg>')
open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)), '..', '..', 'doc', 'architecture-runtime.svg'), 'w', encoding='utf-8').write('\n'.join(out))
print(H)
