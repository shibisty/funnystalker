# net399: схема времени выполнения (doc/architecture-runtime.svg). Содержание правится здесь руками
# вместе с doc/roadmap.md и doc/status-*.md; запуск: python3 tools/deps/render_runtime.py
import html, textwrap
W = 1680
o = []
def esc(s): return html.escape(s, quote=False)
def wrap(s, px, cw):
    n = max(8, int(px / cw))
    return textwrap.wrap(s, n) or [""]
def box(x, y, w, cls, title, body, h=None):
    tl = wrap(title, w - 20, 7.0)
    bl = []
    for para in body:
        bl += wrap(para, w - 20, 5.9)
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
        tl = wrap(t, hw - 20, 7.0); bl = []
        for p in bd: bl += wrap(p, hw - 20, 5.9)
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
  ("ok", "Физика Jolt — авторитет", ["персонажи CharacterVirtual, трупы и «сбит с ног», машины, ракеты; ODE — только -ph_ode (net284–325)"])),
 (("ok", "null-рендер по умолчанию (B2.5)", ["без окна и устройства: уровень 1,3 с, куча 536 МБ, ~94 fps (net366); кости — ядро xrAnimation"]),
  ("ok", "xrWorld — мир без рендера (W1–W3)", ["погода, воздух, «внутри/снаружи», свет в точке, ветер — одинаково у всех (net370–373)"])),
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
]
srv_fallback = [("ok", "/listen и кооператив", ["хост и сервер в одном процессе; кооп проверен: машины, лечение, сон, двери (net255–321)"])]

# транспорт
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
 (("ok", "Свой актёр на Jolt по правилам Source", ["CharacterVirtual, ступеньки, лестницы, камера Jolt (net248–307); сквозь трупы (net397)"]),
  ("ok", "Анимация на ozz по умолчанию", ["выборка и смешивание (net331); скелет — модуль xrAnimation (M1b)"])),
 (("ok", "Звук: miniaudio по умолчанию", ["среды и реверб по геометрии, окклюзия, 5.1/7.1, оглушение (S0–S7, net367–369, 394)"]),
  ("ok", "UI, ПДА, реестры — у актёра свои", ["решение 10.09: не синхронизировать"])),
]
render = [
 (("ok", "R4 (DX11) и GL — своп на лету", ["контракт фаз B2: rp_*/cb_*, маркеры, время GPU, r__step"]),
  ("ok", "Данные B3 (xrAssetsBuild)", ["textures.b3, level.b3 (прокси, деревья), meshes.b3; тени солнца по прокси (net379)"])),
 (("ok", "Ускорения R4 (B2.4)", ["кэш дальнего каскада, трава ×4 на вызов, карты солнца на воркере (net337–348)"]),
  ("tmp", "Старый рендер не чиним (30.09)", ["тени «дорисовкой» — требования к DG; отложенные контексты DX11 проиграли (net349)"])),
]
dg = [
 ("plan", "DG на Diligent (B4): R4 под именем DG → слой устройства → DX12/Vulkan", ["модель ресурсов 4A, bindless; затем B5 асинхронность, B7 PBR → RT → RTGI, B8 инстансинг, B9 виртуальная геометрия"]),
 ("plan", "Снимок мира рендера, запись в потоки, render N ∥ game N+1 (T4–T6)", ["doc/threads_plan.md — только в DG"]),
]
cl_plan = [(("plan", "Blend-space локомоции (M3 = A3)", ["марионеткам хватит позиции и курса"]),
            ("plan", "IK на ozz (M4), рэгдолл из позы (M5)", []))]

# высоты колонок считаем, рисуя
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
sect(CX + 16, y + 16, "Рендер"); y += 26
for a, b in render: y = pair(CX + 14, y, CW - 28, a, b)
y = stack(CX + 14, y, CW - 28, dg)
sect(CX + 16, y + 16, "Анимация дальше"); y += 26
for a, b in cl_plan: y = pair(CX + 14, y, CW - 28, a, b)
yc = y

H1 = max(ys, yt, yc) - TOP + 8
body = o; o = []
col(SX, TOP, SW, H1, "СИМУЛЯЦИЯ — сервер -headless (процесс мира)", "xr_3da -headless: xrEngine + xrGame + null-рендер; 94 fps, без окна")
col(TX, TOP, TW, H1, "ТРАНСПОРТ — xrNetServer (GNS)", "два канала; протокол игрока — mp/protocol")
col(CX, TOP, CW, H1, "КЛИЕНТ — проигрывание, рендер, ввод", "xr_3da: xrEngine + xrGame + R4/GL; Затон 125 fps (кадр 7,4 мс)")
cols = o; o = body
# стрелки между колонками
def arr(x1, x2, yy, lab, back=False):
    o.append(f'<path class="arr" d="M{x1},{yy} L{x2},{yy}" marker-end="url(#a)"' + (' marker-start="url(#a)"' if back else '') + '/>')
    o.append(f'<text class="arrl" text-anchor="middle" x="{(x1+x2)/2}" y="{yy-5}">{lab}</text>')
arr(SX + SW + 2, TX - 2, TOP + 75, "позы", True)
arr(SX + SW + 2, TX - 2, TOP + 140, "события", True)
arr(TX + TW + 2, CX - 2, TOP + 75, "позы", True)
arr(TX + TW + 2, CX - 2, TOP + 140, "спавн", False)

# ---------------- общая полоса: кадр и потоки ----------------
Y2 = TOP + H1 + 20
o2 = []
frame_items = [
 (("ok", "xrJobs: граф кадра", ["стадии, уровни, сродство MainThread, рельсы AssertMainThreadStage, тайминг; сейчас: FrameMove (главный) → parallel_seq (звук, сеть) ∥ render (главный)"]),
  ("ok", "Уже на воркерах", ["отсечение рендера, карты старого солнца, видимость травы, кости для теней, прогрев звука"])),
 (("plan", "T0–T1: замер и FrameMove стадиями", ["опись: что рендер читает из игры, колбэки контактов Jolt"]),
  ("plan", "T2 Jolt на xrJobs (P6), T3 позы пачкой (M2.2)", ["кадров ~2 %, но это опора для снимка рендера и сервера"])),
]
# общий блок шириной всей схемы
GX, GW = 28, 1624
Hf = 56 + 4
for a, b in frame_items:
    _save = o; o = []; _y = pair(GX + 14, 0, GW - 28, a, b); o = _save; Hf += _y
o.append(f'<rect class="col" x="{GX}" y="{Y2}" width="{GW}" height="{Hf}" rx="8"/>')
o.append(f'<text class="h" x="{GX+16}" y="{Y2+26}">КАДР И ПОТОКИ — xrJobs (оба процесса)</text>')
o.append(f'<text class="hs" x="{GX+16}" y="{Y2+43}">замер 01.10, Затон: кадр 7,4 мс = игра 2,8 (ИИ, Lua, объекты; Jolt 0,08, кости 0,05) + рендер на главном 4,25; GPU 4,8 мс и ждёт команд</text>')
# боксы блока рисуем после фона
o2 = []
# ---------------- инструменты ----------------
Y3 = Y2 + Hf + 20
tools = [
 (("ok", "SDK = клиент с привилегиями", ["sdk-python (PyQt6) + xrSdk.dll: движок внутри; спавн, сцены, захват Alt, меню B3"]),
  ("ok", "xrTests (doctest, 190 случаев) и CI", ["физика, звук, скелет, null-модели, ресурсы, сеть; ворота: слои 0 вверх, ODE вне xrPhysics 0"])),
 (("ok", "RenderDoc внутри движка (B1)", ["rdoc_capture, rdc_markers.py; r__step — цели фазы в DDS"]),
  ("ok", "xrGame по доменам (net326–329)", ["2206 файлов по папкам: ai, alife, objects, items, physics, …"])),
]
Ht = 56 + 4
for a, b in tools:
    _save = o; o = []; _y = pair(GX + 14, 0, GW - 28, a, b); o = _save; Ht += _y
# ---------------- итог ----------------
Y4 = Y3 + Ht + 20
nxt = [
 "1. Мир и сеть (A): 17.6 (actor_binder) → blend-space M3 (A3) → кодек 8 + ID 5b (A4) → свет NPC W5 (A5) → xrAiHost, сейв-снимок (A6).",
 "2. Рендер (B): DG фазы 1–3 (B4) с T0–T3 из threads_plan параллельно → асинхронность и снимок (B5, T4–T5) → PBR → RT → RTGI (B7) → инстансинг (B8).",
 "3. Физика: страховка от выпадения под карту, ящик не засыпает, детектор прыжков (телепорты); машины — привод, блокировки, тормоз, дрифт.",
 "4. Ждут проверки в игре: net395 (назад в прицеле), net397 (трупы), стекло (net300/323), экзотика (net309).",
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
<text class="ttl" x="28" y="42">Архитектура времени выполнения: где стоим 1 октября 2026</text>
<text class="sub" x="28" y="62">Целевая модель: весь A-Life живёт в симуляции, клиент проигрывает и рисует. Два процесса на одной машине; последняя правка — net398.</text>
'''
leg = []
lx = 1180
for cls, name in (("ok", "работает"), ("wip", "в работе"), ("plan", "план"), ("tmp", "решение / долг")):
    if cls == "plan":
        leg.append(f'<rect class="plan" x="{lx}" y="30" width="14" height="14" rx="3"/>')
    else:
        leg.append(f'<rect class="box {cls}" x="{lx}" y="30" width="14" height="14" rx="3"/>')
    leg.append(f'<text class="fc" x="{lx+20}" y="42">{name}</text>')
    lx += 20 + 7 * len(name) + 22

# сборка: фоны колонок, боксы колонок, стрелки, полосы
out = [hdr] + leg + cols
# всё, что нарисовано в o до полосы «кадр», уже включает боксы колонок и стрелки, фон полосы и её заголовок в конце
out += o
# боксы полосы «кадр»
o = []
y = Y2 + 56
for a, b in frame_items: y = pair(GX + 14, y, GW - 28, a, b)
out += o
# инструменты
o = []
o.append(f'<rect class="col" x="{GX}" y="{Y3}" width="{GW}" height="{Ht}" rx="8"/>')
o.append(f'<text class="h" x="{GX+16}" y="{Y3+26}">ИНСТРУМЕНТЫ И КАЧЕСТВО</text>')
o.append(f'<text class="hs" x="{GX+16}" y="{Y3+43}">слои сборки — doc/architecture-layers.svg (35 проектов, 4078 файлов, восходящих зависимостей 0)</text>')
y = Y3 + 56
for a, b in tools: y = pair(GX + 14, y, GW - 28, a, b)
out += o
o = []
o.append(f'<rect class="col" x="{GX}" y="{Y4}" width="{GW}" height="{Hn}" rx="8"/>')
o.append(f'<text class="h" x="{GX+16}" y="{Y4+28}">Что дальше — порядок из doc/roadmap.md и планов</text>')
yy = Y4 + 52
for t in nxt:
    o.append(f'<text class="nx" x="{GX+16}" y="{yy}">{esc(t)}</text>'); yy += 20
o.append(f'<text class="note" x="{GX+16}" y="{yy+8}">Сводка — doc/status-2026-10-01.md. Содержание правится руками в tools/deps/render_runtime.py вместе с roadmap; пересобирается: python3 tools/deps/render_runtime.py</text>')
out += o
out.append('</svg>')
open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)), '..', '..', 'doc', 'architecture-runtime.svg'), 'w', encoding='utf-8').write('\n'.join(out))
print(H)
