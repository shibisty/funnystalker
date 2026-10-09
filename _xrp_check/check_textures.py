"""Проверка наложения текстур в предпросмотре: цифры, а не «выглядит нормально».

Запуск с Windows, из корня xray-1.7:

    sdk-python\venv\Scripts\python.exe _xrp_check\check_textures.py

Что проверяется и почему именно это:

* Откуда пришла модель. Если превью молча откатилось на sdk/ogf.py, текстур
  не будет по определению — это надо увидеть первой строкой, а не гадать.
* Разброс UV. Все нули означают, что библиотека развёртку не отдала.
* Число различных цветов граней в части модели. Вот это и есть настоящая
  проверка: при среднем цвете на часть он ровно один, при наложении текстуры
  их сотни. Никакая картинка этого так однозначно не скажет.
* PNG для глаз — отдельно, последним, чтобы посмотреть на швы и на то, не
  перевёрнута ли развёртка по вертикали.
"""

from __future__ import annotations

import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "sdk-python"))

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PyQt6.QtCore import QSize                      # noqa: E402
from PyQt6.QtGui import QImage, QPainter            # noqa: E402
from PyQt6.QtWidgets import QApplication            # noqa: E402

from sdk.model_preview import ModelPreview          # noqa: E402

GAMES = [
    ("SoC", r"C:\games\stalker\Shadow of Chernobyl\gamedata",
     r"meshes\actors\bandit\stalker_bandit_1.ogf"),
    ("CS", r"C:\games\stalker\Clear Sky\gamedata",
     r"meshes\actors\stalker_bandit\stalker_bandit_1.ogf"),
    ("CoP", r"C:\games\stalker\Call of Pripyat\gamedata",
     r"meshes\actors\stalker_bandit\stalker_bandit_1.ogf"),
]

SIZE = QSize(420, 520)


def check(tag: str, gamedata: str, relative: str) -> bool:
    print(f"\n{'=' * 62}\n{tag}: {relative}\n{'=' * 62}")

    root = Path(gamedata)
    model_path = root / relative
    if not model_path.exists():
        print(f"  ПРОПУСК: нет файла {model_path}")
        return True

    preview = ModelPreview()
    preview.resize(SIZE)
    preview.set_textures_root(root / "textures")
    if not preview.show_model(model_path):
        print(f"  ПРОВАЛ: модель не открылась: {preview._error}")
        return False

    model = preview._model
    source = type(model).__module__
    via_library = "xray_preview" in source
    print(f"  источник геометрии : {source} "
          f"({'библиотека' if via_library else 'ПИТОНОВСКИЙ ПАРСЕР — текстур не будет'})")
    print(f"  частей / граней    : {len(model.meshes)} / {model.triangle_count}")

    if not via_library:
        print("  ПРОВАЛ: превью не использует xrPreview.dll")
        return False

    ok = True
    for index, mesh in enumerate(model.meshes):
        vertices, uvs, triangles = preview._mesh_arrays(mesh)
        texture = getattr(mesh, "texture", "")
        grid = preview._grid(texture)
        dds_path = root / "textures" / (texture.replace("\\", "/") + ".dds")

        if uvs:
            us = [uv[0] for uv in uvs]
            vs = [uv[1] for uv in uvs]
            span = f"u {min(us):+.2f}..{max(us):+.2f}  v {min(vs):+.2f}..{max(vs):+.2f}"
            degenerate = max(us) - min(us) < 1e-6 and max(vs) - min(vs) < 1e-6
        else:
            span, degenerate = "НЕТ UV", True

        print(f"\n  часть {index}: {texture or '(без текстуры)'}")
        print(f"    .dds на диске    : {'да' if dds_path.exists() else 'НЕТ — ' + str(dds_path)}")
        print(f"    сетка текстуры   : {grid[0]}x{grid[1]}" if grid else
              "    сетка текстуры   : НЕ РАЗОБРАНА")
        print(f"    развёртка        : {span}")

        if degenerate:
            print("    ПРОВАЛ: развёртка вырождена — UV не пришли")
            ok = False
            continue

        # Главная метрика. Цвет считается тем же кодом, что и в превью,
        # но по всем граням части, а не по прореженным.
        if grid is None:
            print("    цветов на части  : 1 (текстуры нет, запасной цвет)")
            continue

        gain = preview._gain(preview._mesh_colour(mesh))
        colours = set()
        for a, b, c in triangles:
            u = (uvs[a][0] + uvs[b][0] + uvs[c][0]) / 3.0
            v = (uvs[a][1] + uvs[b][1] + uvs[c][1]) / 3.0
            colours.add(preview._texel(grid, u, v))
        print(f"    цветов на части  : {len(colours)} из {len(triangles)} граней")
        if len(colours) < 2:
            print("    ПРОВАЛ: цвет один на всю часть — наложения нет")
            ok = False

    # -- анимации ----------------------------------------------------------
    #
    # Имена в списке ещё ничего не доказывают: список мог наполниться, а поза
    # остаться той же самой. Поэтому сравниваем координаты между кадрами —
    # если они не разошлись, скиннинг не сработал, сколько бы имён ни нашлось.
    motions = list(getattr(model, "motions", None) or [])
    print(f"\n  анимаций         : {len(motions)}")
    if not motions:
        print("    (у модели их нет — для ящика или дерева это нормально)")
    else:
        print(f"    первые           : {', '.join(m.name for m in motions[:4])}")
        picked = next((m for m in motions if m.length > 0.05), motions[0])
        mesh = model.meshes[0]

        model.pose(picked.index, 0.0)
        start = list(mesh.positions)
        model.pose(picked.index, picked.length * 0.5)
        middle = list(mesh.positions)

        moved = sum(1 for a, b in zip(start, middle) if abs(a - b) > 1e-4)
        shift = max((abs(a - b) for a, b in zip(start, middle)), default=0.0)
        print(f"    проверяем на     : {picked.name} "
              f"({picked.frames} кадров, {picked.length:.2f} с)")
        print(f"    сдвинулось коорд.: {moved} из {len(start)}, "
              f"наибольший сдвиг {shift:.3f}")
        if moved == 0:
            print("    ПРОВАЛ: поза не меняет вершины — анимация не применяется")
            ok = False

        model.pose(-1, 0.0)   # вернуть в исходную позу перед картинкой
        preview._prepare()

    image = QImage(SIZE, QImage.Format.Format_RGB32)
    painter = QPainter(image)
    preview.render(painter)
    painter.end()
    out = Path(__file__).resolve().parent / f"textured_{tag.lower()}.png"
    image.save(str(out))
    print(f"\n  картинка: {out.name}")
    return ok


def main() -> int:
    app = QApplication(sys.argv)
    results = [check(*game) for game in GAMES]
    print(f"\n{'=' * 62}")
    if all(results):
        print("ИТОГ: наложение текстур работает на всех проверенных моделях.")
        print("Посмотрите PNG: если рисунок перевёрнут по вертикали — надо")
        print("инвертировать v в ModelPreview._texel.")
    else:
        print("ИТОГ: ЕСТЬ ПРОВАЛЫ — см. строки выше.")
    del app
    return 0 if all(results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
