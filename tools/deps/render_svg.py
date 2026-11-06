#!/usr/bin/env python3
"""Рисует схему слоёв из tools/deps/out/deps_graph.json.

Раньше SVG делался разово и вручную, поэтому расходился с кодом при первой же
правке. Теперь он пересобирается той же командой, что и сам граф.

    python3 tools/deps/scan_includes.py && python3 tools/deps/render_svg.py
"""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "tools", "deps", "out", "deps_graph.json")
DST = os.path.join(ROOT, "doc", "architecture-layers.svg")

LAYER_TITLE = {
    "tools": "инструменты", "entry": "точки входа", "game": "игра",
    "services": "службы", "framework": "каркас", "core": "ядро",
    "subsystems": "подсистемы", "resources": "ресурсы", "platform": "платформа", "externals": "внешние",
}

W = 1680
PAD = 28
ROW_GAP = 26
BOX_H = 44
BOX_GAP = 12
LABEL_W = 132


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def main():
    g = json.load(open(SRC, encoding="utf-8"))
    layers, projects, edges = g["layers"], g["projects"], g["edges"]

    by_layer = {}
    for name, info in projects.items():
        by_layer.setdefault(info["layer"], []).append((name, info["files"]))
    for ln in by_layer:
        by_layer[ln].sort(key=lambda p: -p[1])

    avail = W - LABEL_W - PAD * 2
    place, rows = {}, []
    y = PAD + 46
    for ln in layers:
        items = by_layer.get(ln, [])
        if not items:
            continue
        total = sum(f for _, f in items) or 1
        widths = [max(96, int(avail * f / total) - BOX_GAP) for _, f in items]
        scale = (avail - BOX_GAP * (len(items) - 1)) / max(1, sum(widths))
        if scale < 1:
            widths = [max(96, int(w * scale)) for w in widths]
        x = PAD + LABEL_W
        row_h = BOX_H
        for (name, files), w in zip(items, widths):
            if x + w > W - PAD and x > PAD + LABEL_W:
                x = PAD + LABEL_W
                y += BOX_H + BOX_GAP
                row_h += BOX_H + BOX_GAP
            place[name] = (x, y, w, BOX_H)
            x += w + BOX_GAP
        rows.append((ln, y - (row_h - BOX_H), row_h))
        y += row_h + ROW_GAP
    height = y + 96

    upward = [e for e in edges if e.get("class") == "up"]
    same = [e for e in edges if e.get("class") == "same"]

    o = []
    o.append('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
             'viewBox="0 0 %d %d" font-family="Inter, Segoe UI, sans-serif">' % (W, height, W, height))
    o.append('<style>.bg{fill:#12151a}.row{fill:#191d24}'
             '.lay{fill:#7f8a99;font-size:13px;font-weight:600;letter-spacing:.04em}'
             '.box{fill:#232a34;stroke:#39424f;stroke-width:1}'
             '.hot{fill:#2b2436;stroke:#6d5591}'
             '.nm{fill:#e6e9ee;font-size:13px;font-weight:600}'
             '.fc{fill:#8b94a3;font-size:11px}'
             '.ttl{fill:#e6e9ee;font-size:19px;font-weight:700}'
             '.note{fill:#8b94a3;font-size:12px}'
             '.ok{fill:#5fb37a;font-size:12px;font-weight:600}'
             '.warn{fill:#c98a3e;font-size:12px;font-weight:600}'
             '.same{stroke:#6d5591;stroke-width:2;fill:none}</style>')
    o.append('<rect class="bg" x="0" y="0" width="%d" height="%d"/>' % (W, height))
    o.append('<text class="ttl" x="%d" y="%d">Слои сборки: %d проектов, %d файлов</text>'
             % (PAD, PAD + 16, len(projects), sum(p["files"] for p in projects.values())))
    o.append('<text class="%s" x="%d" y="%d">%s</text>'
             % ("ok" if not upward else "warn", PAD, PAD + 36,
                "Восходящих зависимостей нет" if not upward
                else "Восходящих зависимостей: %d" % len(upward)))

    for ln, ry, rh in rows:
        o.append('<rect class="row" x="%d" y="%d" width="%d" height="%d" rx="7"/>'
                 % (PAD + LABEL_W - 14, ry - 10, W - PAD * 2 - LABEL_W + 14, rh + 20))
        o.append('<text class="lay" x="%d" y="%d">%s</text>'
                 % (PAD, ry + rh / 2 + 4, esc(LAYER_TITLE.get(ln, ln))))

    for e in same:
        a, b = e["from"], e["to"]
        if a not in place or b not in place or e["count"] < 100:
            continue
        ax, ay, aw, _ = place[a]
        bx, by, bw, _ = place[b]
        x1, y1 = ax + aw / 2, ay
        x2, y2 = bx + bw / 2, by
        top = min(y1, y2) - 26
        o.append('<path class="same" d="M%.0f,%.0f C%.0f,%.0f %.0f,%.0f %.0f,%.0f"/>'
                 % (x1, y1, x1, top, x2, top, x2, y2))
        o.append('<text class="note" text-anchor="middle" x="%.0f" y="%.0f">%d</text>'
                 % ((x1 + x2) / 2, top - 4, e["count"]))

    hot = {"Game/xrGame", "Game/xrGame/entities"}
    for name, (x, y2, w, h) in place.items():
        o.append('<rect class="box%s" x="%d" y="%d" width="%d" height="%d" rx="5"/>'
                 % (" hot" if name in hot else "", x, y2, w, h))
        label = name if len(name) * 7 < w - 14 else name.split("/")[-1]
        o.append('<text class="nm" x="%d" y="%d">%s</text>' % (x + 9, y2 + 19, esc(label)))
        o.append('<text class="fc" x="%d" y="%d">%d</text>' % (x + 9, y2 + 34, projects[name]["files"]))

    fy = height - 62
    o.append('<text class="note" x="%d" y="%d">Ширина блока — число файлов. Дуга сверху — '
             'внутрислойная связь: два проекта лежат одним слоем не по замыслу, а потому что '
             'иначе не разделяются.</text>' % (PAD, fy))
    o.append('<text class="note" x="%d" y="%d">Пересобирается: python3 tools/deps/scan_includes.py '
             '&amp;&amp; python3 tools/deps/render_svg.py</text>' % (PAD, fy + 18))
    o.append('</svg>')

    open(DST, "w", encoding="utf-8").write("\n".join(o))
    print("написано:", DST)
    print("проектов:", len(projects), "рядов:", len(rows),
          "внутрислойных дуг:", len([e for e in same if e["count"] >= 100]))


if __name__ == "__main__":
    sys.exit(main())
