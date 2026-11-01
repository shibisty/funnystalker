# net897, обновлено net1142: схема рендера DG (doc/architecture-render.svg): слои от движка до API и путь кадра — что идёт
# старым путём на ЦП, что уже на GPU. Содержание правится руками вместе с doc/roadmap.md и doc/gpu_driven_plan.md;
# запуск: python3 tools/deps/render_dg.py
import html, os, textwrap
W = 1680
o = []
def esc(s): return html.escape(s, quote=False)
def wrap(s, px, cw):
    return textwrap.wrap(s, max(8, int(px / cw))) or [""]
def text_h(title, body, w):
    tl = wrap(title, w - 20, 7.4) if title else []
    bl = []
    for p in body: bl += wrap(p, w - 20, 6.3)
    return tl, bl, 12 + 16 * len(tl) + 14 * len(bl) + 6
def box(x, y, w, cls, title, body, h=None):
    tl, bl, hh = text_h(title, body, w)
    if h is None: h = hh
    c = "plan" if cls == "plan" else f"box {cls}"
    o.append(f'<rect class="{c}" x="{x}" y="{y}" width="{w}" height="{h}" rx="5"/>')
    ty = y + 18
    for t in tl:
        o.append(f'<text class="nm" x="{x+10}" y="{ty}">{esc(t)}</text>'); ty += 16
    for t in bl:
        o.append(f'<text class="fc" x="{x+10}" y="{ty-2}">{esc(t)}</text>'); ty += 14
    return y + h
def arrow(x1, y1, x2, y2, lab=None, lx=None):
    o.append(f'<path class="arr" d="M{x1},{y1} L{x2},{y2}" marker-end="url(#a)"/>')
    if lab:
        o.append(f'<text class="arrl" x="{lx if lx else x1+8}" y="{(y1+y2)/2+4}">{esc(lab)}</text>')

TOP = 84
# ---------------- левая колонка: слои ----------------
LX, LW = 28, 560
layers = [
 ("ok", "xrEngine — контракты рендера", ["IRender, фазы кадра rp_*/cb_* с метками и временем GPU, перепись кадра frame_census"]),
 ("ok", "xrRender + xrRender_R2 — общий код кадра", ["загрузка уровня, секторы и HOM, dsgraph, Shader → элементы по конвейеру: «классика» (= R4, -r4) или «новый» (-rdg), смена r_pipeline на лету"]),
 ("ok", "xrRenderDX11 — CBackend, StateManager, типы rhi::*", ["RhiTypes.h: в модуле DG rhi::Texture = ITexture, Buffer = IBuffer, Context = IDeviceContext…; состояния — описания движка → PSO"]),
 ("ok", "xrRenderPC_DG — слой DG", ["dg_pso (кэш PSO и SRB, сигнатуры по именам, косвенные вызовы), dg_passes (compute: GD/VG-отбор, GI, туман, облака…), dg_bindless (g_tex[], g_mat), DLSS, ImGui, RmlUi"]),
 ("ok", "Diligent Engine 2.5.6", ["IRenderDevice, отложенные контексты, очередь compute (-dg_async), сигнатуры ресурсов (своя + общая bindless), DXC (DXIL / SPIR-V); ступень шейдеров по устройству (g_tier)"]),
]
labels = ["кадр, видимые", "проходы, вызовы", "PSO, ресурсы", "команды"]
o.append(f'<rect class="col" x="{LX}" y="{TOP}" width="{LW}" height="HL" rx="8"/>')
o.append(f'<text class="h" x="{LX+16}" y="{TOP+26}">СЛОИ: от движка до API</text>')
o.append(f'<text class="hs" x="{LX+16}" y="{TOP+43}">в модуле DG нет вызовов D3D11 (A3.5); бэкенд выбирается при запуске (-r_api)</text>')
y = TOP + 58
for i, (c, t, b) in enumerate(layers):
    y = box(LX + 14, y, LW - 28, c, t, b)
    if i < len(layers) - 1:
        arrow(LX + 44, y + 2, LX + 44, y + 30, labels[i], LX + 54); y += 32
arrow(LX + 44, y + 2, LX + 44, y + 30, "бэкенд -r_api", LX + 54); y += 32
bw = (LW - 28 - 4 * 8) // 5
backs = [("ok", "D3D12", ["по умолчанию; DXC SM 6.6–6.8, Agility SDK, DLSS"]),
         ("wip", "Vulkan (V3)", ["DXC → SPIR-V SM 6.0; кадр и UI рисуются, сцена тёмная (net1141)"]),
         ("tmp", "D3D11", ["снимается после Vulkan (net1111)"]),
         ("plan", "WebGPU / WebGL2", ["Dawn → браузер (раздел G)"]),
         ("plan", "Metal", ["после Linux (A3.7)"])]
hb = max(text_h(t, b, bw)[2] for _, t, b in backs)
for i, (c, t, b) in enumerate(backs):
    box(LX + 14 + i * (bw + 8), y, bw, c, t, b, hb)
y += hb + 16
HL = y - TOP
o[0] = o[0].replace('"HL"', f'"{HL}"')

# ---------------- правая колонка: кадр ----------------
RX, RW = 612, 1040
PX, PW = RX + 14, 150           # название фазы
CX, CWd = PX + PW + 10, 330     # старый путь (ЦП)
GX, GWd = CX + CWd + 10, 370    # GPU-путь
MX = GX + GWd + 10              # цена
MW = RX + RW - 14 - MX
rows = [
 ("Загрузка уровня",
  ("ok", "level.geom → страницы", ["VB по формату вершин и одна IB, ссылки {страница, смещение} (net883)"]),
  ("ok", "level.vg — запечённая статика (VG0–VG5)", ["плотные кластеры, DAG LOD, поток страниц; bindless g_mat / g_tex[16384]; загрузка через xrResources в фоне"]),
  "—"),
 ("Отбор основной",
  ("ok", "секторы, порталы, HOM", ["динамика, НПС, прозрачное, террейн, progressive, альфа-тест, окна и линзы"]),
  ("ok", "cs_gd3_cull + Hi-Z в два прохода", ["кластеры VG и normal, LOD по экранной ошибке (FP5), деревья GD5; корзины и счётчики"]),
  "ЦП 5 → 1 мс"),
 ("G-буфер",
  ("ok", "проход на вызов", ["set_Pass и PSO через CBackend, свои текстуры на проход"]),
  ("ok", "DrawIndexedIndirect + счётчик", ["bindless deffer_base_*; вдали — импосторы деревьев (FP4), кольцо террейна, лес и океан (FP6)"]),
  "ЦП 5,6 → ~1 мс"),
 ("Тени солнца, 4 каскада",
  ("ok", "остальное — ЦП на воркерах", ["альфа-тест, progressive, деревья, динамика; кэш дальнего каскада"]),
  ("ok", "cs_gd4_cull", ["экземпляр × каскад: статика VG, деревья, импосторы, LOD; альфа-тест в картах теней"]),
  "GPU 6–7 мс"),
 ("Свет источников",
  ("tmp", "тени источников — на ЦП", ["отбор и запись теней прожекторов и точечных; накопление кластерно"]),
  ("plan", "тени источников на GPU (O3)", ["тот же отбор по граням и конусам, что GD4"]),
  "ЦП 10–12 мс"),
]
span = [
 ("Проходы DG",
  ("ok", "compute и полноэкранные", ["линейная глубина, Hi-Z, GTAO, SSR, SSGI, зонды и кубы, объёмный туман, эпиполяры, атмосфера по времени суток, облака (на очереди compute при -dg_async)"]),
  "cb_ao до 5,7 мс"),
 ("GI по SDF",
  ("wip", "Brixelizer-подобный GI, G1–G6 (dg_gi)", ["SDF-каскады статики, кэш излучения (солнце, небо, альбедо), экранные зонды, диффузный GI, отражения; написано, ждёт прогона в игре"]),
  "—"),
 ("Сведение и после",
  ("ok", "combine → TAA / DLSS-SR", ["затем GPU-частицы, пылинки, марево → bloom, экспозиция и тонмап (AgX) → HUD и UI (RmlUi через Diligent)"]),
  "пылинки 3–4,4 мс"),
]
HR_marker = len(o)
o.append("")  # фон правой колонки — подставим высоту
o.append(f'<text class="h" x="{RX+16}" y="{TOP+26}">КАДР «НОВОГО»: что на ЦП, что уже на GPU</text>')
o.append(f'<text class="hs" x="{RX+16}" y="{TOP+43}">цены — замер 16.10 (Затон, D3D12: 35–39 fps, GPU 21–30 мс); после VG и GI не перемерялось</text>')
y = TOP + 58
o.append(f'<text class="lane" x="{CX}" y="{y+10}">СТАРЫЙ ПУТЬ (ЦП)</text>')
o.append(f'<text class="lane" x="{GX}" y="{y+10}">GPU-DRIVEN (GD0–GD5, VG0–VG5)</text>')
o.append(f'<text class="lane" x="{MX}" y="{y+10}">ЦЕНА</text>')
y += 20
first_y = y
for name, cpu, gpu, cost in rows:
    h = max(text_h(cpu[1], cpu[2], CWd)[2], text_h(gpu[1], gpu[2], GWd)[2])
    for t in wrap(name, PW, 7.2):
        pass
    pl = wrap(name, PW - 4, 7.2)
    for k, t in enumerate(pl):
        o.append(f'<text class="ph" x="{PX}" y="{y+18+16*k}">{esc(t)}</text>')
    box(CX, y, CWd, cpu[0], cpu[1], cpu[2], h)
    box(GX, y, GWd, gpu[0], gpu[1], gpu[2], h)
    o.append(f'<text class="cost" x="{MX}" y="{y+18}">{esc(cost)}</text>')
    y += h + 10
for name, it, cost in span:
    w = CWd + 10 + GWd
    h = text_h(it[1], it[2], w)[2]
    for k, t in enumerate(wrap(name, PW - 4, 7.2)):
        o.append(f'<text class="ph" x="{PX}" y="{y+18+16*k}">{esc(t)}</text>')
    box(CX, y, w, it[0], it[1], it[2], h)
    o.append(f'<text class="cost" x="{MX}" y="{y+18}">{esc(cost)}</text>')
    y += h + 10
arrow(PX - 6, first_y + 4, PX - 6, y - 14)
y += 6
HR = y - TOP
o[HR_marker] = f'<rect class="col" x="{RX}" y="{TOP}" width="{RW}" height="{HR}" rx="8"/>'

# ---------------- низ: что дальше ----------------
Y2 = TOP + max(HL, HR) + 20
nxt = [
 "1. Vulkan: V3 — тёмная сцена (слои заднего буфера, -dg_async отложен), s_smap, сэмплеры, форматы GI/тумана; V4 состояния и очереди; V5 DLSS NGX Vulkan; V6 паритет с D3D12 → снятие D3D11, решение по R4 и GL.",
 "2. GI: прогон G4–G6 в игре → G7 динамика → G8 замена лайтмап. 3. VG6–VG8: DAG в рисовании, стриминг на GPU, visibility buffer / mesh-шейдеры; снятие моста тесселяции T1–T7.",
 "4. O3–O6 (opt_plan): тени источников на GPU (rp_lights 10–12 мс), прозрачное и частицы, замер после VG/GI. Большой мир: ячейки и рендер от камеры поверх страниц {страница, смещение}.",
]
Hn = 50 + 20 * len(nxt) + 10
o.append(f'<rect class="col" x="28" y="{Y2}" width="{W-56}" height="{Hn}" rx="8"/>')
o.append(f'<text class="h" x="44" y="{Y2+28}">Дальше — vulkan_plan, gi_plan, gpu_driven_plan, opt_plan</text>')
yy = Y2 + 52
for t in nxt:
    o.append(f'<text class="nx" x="44" y="{yy}">{esc(t)}</text>'); yy += 20
H = Y2 + Hn + 20

hdr = f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" font-family="Inter, Segoe UI, sans-serif" role="img" aria-label="Рендер DG: слои от движка до D3D12 и путь кадра — что идёт на ЦП, что уже на GPU">
<style>
.bg{{fill:#12151a}}.col{{fill:#191d24;stroke:#2a313c;stroke-width:1}}
.ttl{{fill:#e6e9ee;font-size:19px;font-weight:700}}.sub{{fill:#8b94a3;font-size:12px}}
.h{{fill:#e6e9ee;font-size:14px;font-weight:700;letter-spacing:.02em}}.hs{{fill:#8b94a3;font-size:11px}}
.box{{fill:#232a34;stroke:#39424f;stroke-width:1}}
.ok{{stroke:#5fb37a;stroke-width:1.5}}.wip{{stroke:#c98a3e;stroke-width:1.5}}.plan{{stroke:#6d7787;stroke-width:1.2;stroke-dasharray:5 4;fill:#1c2129}}.tmp{{stroke:#b8534d;stroke-width:1.5}}
.nm{{fill:#e6e9ee;font-size:12.5px;font-weight:600}}.fc{{fill:#8b94a3;font-size:11px}}
.ph{{fill:#c4cad4;font-size:12.5px;font-weight:600}}.lane{{fill:#7f8a99;font-size:11px;font-weight:600;letter-spacing:.06em}}
.cost{{fill:#d9b36c;font-size:12px;font-weight:600}}
.arr{{stroke:#8b94a3;stroke-width:1.4;fill:none}}.arrl{{fill:#b3bac6;font-size:10.5px}}
.nx{{fill:#c4cad4;font-size:12px}}
</style>
<defs><marker id="a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="8" markerHeight="8" orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" fill="#8b94a3"/></marker></defs>
<rect class="bg" width="{W}" height="{H}"/>
<text class="ttl" x="28" y="42">Рендер DG: где стоим 1 ноября 2026</text>
<text class="sub" x="28" y="62">Один модуль рендера, всё через Diligent, D3D12 по умолчанию, Vulkan в работе; статика уровня запечена (level.vg) и рисуется GPU-driven. Последняя правка — net1141.</text>
'''
leg = []
lx = 1180
for cls, name in (("ok", "работает"), ("wip", "ждёт прогона"), ("plan", "план"), ("tmp", "узкое место / запасное")):
    c = "plan" if cls == "plan" else f"box {cls}"
    leg.append(f'<rect class="{c}" x="{lx}" y="30" width="14" height="14" rx="3"/>')
    leg.append(f'<text class="fc" x="{lx+20}" y="42">{name}</text>')
    lx += 20 + 7 * len(name) + 22
out = [hdr] + leg + o + ['</svg>']
dst = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'doc', 'architecture-render.svg')
open(dst, 'w', encoding='utf-8').write('\n'.join(out))
print(H)
