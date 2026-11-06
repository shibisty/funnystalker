# net1164: целевая архитектура (doc/framework_plan.md) - слои по вертикали, в слое модули по горизонтали, в модуле
# подмодули (каталоги). Так же выглядят папки решения и дерево src/. Содержание правится здесь руками.
# Запуск: python3 tools/deps/render_target.py  ->  doc/architecture-target.svg
import html, os
W = 1680
o = []
def esc(s): return html.escape(s, quote=False)

# (слой, подпись, [группы]); группа = (имя модуля, тип, [подмодули], ширина, пометка)
LAYERS = [
 ("Apps · Tools · Tests", "src/Apps, Tools, Tests", [
    ("xr_3da", "exe", ["игра: окно SDL", "Create({Native, DG}) + RunGame"], 300, ""),
    ("xrServer", "exe · консоль", ["Create({None, Null}) без SDL", "stdin/stdout, --log-json, Ctrl+C → save"], 300, "new"),
    ("xrFrame", "exe · консоль", ["Create({Hidden, DG, Software})", "кадр по параметрам → PNG/EXR, --serve"], 300, "new"),
    ("xrPreview", "dll", ["LoadVisual → Play → Render", "без своего разбора OGF"], 250, "chg"),
    ("xrSdk", "dll", ["редактор поверх embed"], 180, ""),
    ("Tools", "exe", ["xrLC_Light", "xrAssets · xrAssetsBuild", "xrCompress"], 170, ""),
    ("Tests", "exe", ["xrTests"], 110, ""),
 ]),
 ("Game", "src/Game", [
    ("xrGame", "dll", ["игровые объекты, актёр, ИИ персонажей, UI игры, скрипты уровня, A-Life", "entities/ ← xrServerEntities (CSE_*)"], 1000, "chg"),
    ("xrAICore", "dll", ["графы, навигация, восприятие"], 420, ""),
 ]),
 ("Engine", "src/Engine", None),
 ("Core", "src/Core", [
    ("xrCore", "dll · платформа", ["memory/ — xrMemory, xalloc, пулы", "threading/ — xrJobs, очереди, Event", "fs/ — VFS, архивы, lzo", "log/ — Log, Crashpad",
                                   "math/ ← xrMiscMath", "cdb/ ← xrCDB (OPCODE)", "common/ ← Common, xrCommon", "strings, containers, xr_ini",
                                   "net/ ← xrNetServer: transport/ (INetTransport, GNS), NET_Compressor, NET_Ports, ip_filter, NET_Log"], 1190, "chg"),
 ]),
 ("Externals", "подмодули git, как есть", [
    ("Diligent", "", [], 150, "ext"), ("jolt", "", [], 110, "ext"), ("GameNetworkingSockets", "", [], 230, "ext"), ("LuaJIT · luabind", "", [], 170, "ext"),
    ("RmlUi · quickjs · freetype", "", [], 240, "ext"), ("imgui", "", [], 100, "ext"), ("miniaudio", "", [], 120, "ext"), ("ozz", "", [], 90, "ext"),
    ("protobuf", "", [], 120, "ext"), ("OPCODE", "", [], 110, "ext"), ("sentry · Discord", "", [], 166, "ext"),
 ]),
]

# Слой Engine рисуется особо: сверху фреймворк xrEngine во всю ширину, под ним четыре модуля с бэкендами
ENGINE_FW = ("xrEngine", "dll · фреймворк", [
    "api/ ← Include/xrAPI, xrEngine, xrRender, editor — IRender*, ISound*, IPhysics*, IUI*, GEnv → xr::Engine",
    "embed/ — xr::Engine::Create(EngineDesc) · LoadVisual · Play · Render · Tick · LoadLevel",
    "device/ — устройство кадра, окно (Native/Hidden/None), граф стадий, ввод",
    "resources/ ← xrResources · materials/ ← xrMaterialSystem · animation/ ← xrAnimation · particles/ ← xrParticles",
    "script/ ← xrScriptEngine (LuaJIT, luabind) · net/ ← протокол игры: NET_Client/Server/Messages/Rights/AuthCheck",
])
ENGINE_MODS = [
    ("Render / xrRender", "dll", ["← xrRender_DG; pipeline/ ← xrRender_R2 (конвейер кадра, r_mode classic|new)", "dg/ ← xrRenderPC_DG (проходы, PSO, Diligent, imgui/rml)",
                                       "rhi/ ← xrRenderDX11 (ресурсы поверх Diligent)", "ядро ← xrRender: визуалы, сцена, свет, трава, деревья, UI-рендер",
                                       "бэкенд при запуске: d3d12 · vulkan · software (WARP/lavapipe)"], 560, "chg"),
    ("Render / xrRenderNull", "dll", ["← xrRender_Null · NullModels — модели на ЦП", "сервер, тесты без устройства"], 250, ""),
    ("Sound / xrSound", "dll", ["core/ — эмиттеры, среда, реверб", "output/miniaudio", "output/null"], 250, "chg"),
    ("Physics / xrPhysics", "dll", ["ядро — оболочки, персонаж, машины", "backend/jolt (ph::IWorld)", "backend/null"], 270, "chg"),
    ("UI / xrUI", "dll", ["← xrUICore (XRUI_API)", "окна, виджеты, RmlUi"], 250, "chg"),
]

CSS = (".bg{fill:#12151a}.row{fill:#191d24}.lay{fill:#7f8a99;font-size:13px;font-weight:600;letter-spacing:.04em}"
       ".sub{fill:#5c6673;font-size:11px}.box{fill:#232a34;stroke:#39424f;stroke-width:1}.new{fill:#1f2e26;stroke:#4f8a63}"
       ".chg{fill:#2b2436;stroke:#6d5591}.ext{fill:#1c2027;stroke:#2d3440}.nm{fill:#e6e9ee;font-size:13px;font-weight:600}"
       ".ty{fill:#8b94a3;font-size:11px}.fc{fill:#aab2bf;font-size:11px}.ttl{fill:#e6e9ee;font-size:19px;font-weight:700}"
       ".note{fill:#8b94a3;font-size:12px}.arr{stroke:#5c6673;stroke-width:1.5;fill:none}")

def box(x, y, w, cls, name, ty, lines, h=None):
    hh = 24 + (8 if lines else 0) + 15 * len(lines) + 6
    if h is None: h = hh
    o.append(f'<rect class="box {cls}" x="{x}" y="{y}" width="{w}" height="{h}" rx="5"/>')
    o.append(f'<text class="nm" x="{x+10}" y="{y+18}">{esc(name)}</text>')
    if ty: o.append(f'<text class="ty" x="{x+w-10}" y="{y+18}" text-anchor="end">{esc(ty)}</text>')
    yy = y + 36
    for l in lines:
        o.append(f'<text class="fc" x="{x+10}" y="{yy}">{esc(l)}</text>'); yy += 15
    return h

X0, XW = 190, W - 190 - 28
def fit(groups):
    avail = XW - 24 - 12*(len(groups)-1)
    tot = sum(g[3] for g in groups)
    return [avail*g[3]/tot for g in groups]
y = 84
bands = []
for name, sub, groups in LAYERS:
    top = y
    o.append(f'<text class="lay" x="28" y="{y+22}">{esc(name)}</text>')
    o.append(f'<text class="sub" x="28" y="{y+38}">{esc(sub)}</text>')
    if groups is None:
        # Engine
        h = box(X0+12, y+12, XW-24, "chg", ENGINE_FW[0], ENGINE_FW[1], ENGINE_FW[2])
        yy = y + 12 + h + 12
        x = X0 + 12
        mh = 0
        for n, t, ls, w, c in ENGINE_MODS:
            mh = max(mh, 24 + 8 + 15*len(ls) + 6)
        for (n, t, ls, _, c), w in zip(ENGINE_MODS, fit(ENGINE_MODS)):
            box(x, yy, w, c or "", n, t, ls, mh); x += w + 12
        y = yy + mh + 12
    else:
        mh = max(24 + (8 if ls else 0) + 15*len(ls) + 6 for _, _, ls, _, _ in groups)
        x = X0 + 12
        for (n, t, ls, _, c), w in zip(groups, fit(groups)):
            box(x, y+12, w, c or "", n, t, ls, mh); x += w + 12
        y = y + 12 + mh + 12
    bands.append((top, y))
    y += 14
H = y + 60
# подложки слоёв - вставить до коробок
rows = "".join(f'<rect class="row" x="{X0}" y="{t}" width="{XW}" height="{b-t}" rx="7"/>' for t, b in bands)
hdr = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" font-family="Inter, Segoe UI, sans-serif">'
       f'<style>{CSS}</style><rect class="bg" x="0" y="0" width="{W}" height="{H}"/>'
       f'<text class="ttl" x="28" y="44">Целевая архитектура (framework_plan.md): xr* = проект = .dll/.exe своего имени; всё остальное — папки без префикса</text>'
       f'<text class="note" x="28" y="64">зависимости только вниз · зелёное - новое · лиловое - меняется (слияние, перенос) · серое - как есть · ← откуда переезжает</text>')
o.append(f'<text class="note" x="28" y="{H-22}">Наших проектов ~30 → ~18 (каждый — одна .dll/.exe, lib-проектов нет), DLL 22 → 11, каталогов рендера 8 → 2. xrGame структурно не меняется. '
         f'Шаги F1–F8 — doc/framework_plan.md §4.</text>')
svg = hdr + rows + "".join(o) + "</svg>"
out = os.path.join(os.path.dirname(__file__), "..", "..", "doc", "architecture-target.svg")
open(out, "w", encoding="utf-8").write(svg)
print(out, W, H)
