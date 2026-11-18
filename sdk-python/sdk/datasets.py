"""Наборы данных gamedata, которые читают вкладки (см. loading.py).

Каждый набор - это сборщик и список того, за чем следить. Сборщик работает в
фоновом потоке: виджетов и QPixmap здесь быть не должно (QImage - можно, он
потокобезопасен, и миниатюры ужимаются тут же).

Зависимые наборы берут исходные через `store.resolve()`, а не обходят диск сами:
секции конфигов нужны и Спавнеру, и выдаче актёру, и постановке - обход один.
"""

from __future__ import annotations

from pathlib import Path

from . import dds, gamedata as gd, localization, story
from .loading import Dataset, Watch

CONFIGS = Watch(("config", "configs"), (".ltx", ".xml"))
ATLAS = Watch(("textures/ui/ui_icon_equipment.dds",))

ICON_HEIGHT = 24   # как ROW_HEIGHT в icons.py: в списке разнобой по высоте читается хуже мелкого значка
THUMB = 48


# -- секции конфигов ---------------------------------------------------------

def _build_sections(gamedata: Path, report, _store):
    found = gd.scan_sections(gamedata, report)
    labels = {s.name: localization.labelled(gamedata, s) for s in found}
    return {"sections": found, "labels": labels}


# Секции с подписями на языке игры: {"sections": [Section], "labels": {секция: подпись}}.
SECTIONS = Dataset("sections", _build_sections, (CONFIGS,))


def carriable(data) -> list:
    """Секции, которые кладутся в инвентарь и существуют в игре (как gamedata.carriables)."""
    labels = data["labels"]
    return [s for s in data["sections"] if s.carriable and gd.is_real(s, labels.get(s.name, ""))]


def creatures(data) -> list:
    return [s for s in data["sections"] if s.group == "creature"]


# -- иконки предметов --------------------------------------------------------

def _build_icons(gamedata: Path, report, store):
    """{секция: (ширина, высота, RGBA)} - уже ужатые до высоты строки.

    Распаковка куска атласа на чистом питоне стоит миллисекунды на иконку, а
    предметов под тысячу: в главном потоке это секунды рывков. Здесь это
    делается один раз на набор ресурсов и дальше читается из кеша.
    """
    from PyQt6.QtCore import Qt
    from PyQt6.QtGui import QImage

    atlas = localization.atlas_path(gamedata)
    if atlas is None:
        return {}

    wanted = [s for s in store.resolve(SECTIONS, gamedata)["sections"] if s.grid is not None]
    out = {}
    for number, section in enumerate(wanted):
        report(number, len(wanted))
        rect = localization.icon_rect(section)
        if rect is None:
            continue
        try:
            width, height, pixels = dds.decode_rect(atlas, *rect)
        except (OSError, ValueError):
            break   # атлас не читается - остальные иконки не появятся тоже
        if not width or not height:
            continue
        if height > ICON_HEIGHT:
            image = QImage(pixels, width, height, width * 4, QImage.Format.Format_RGBA8888)
            image = image.scaledToHeight(ICON_HEIGHT, Qt.TransformationMode.SmoothTransformation)
            image = image.convertToFormat(QImage.Format.Format_RGBA8888)
            width, height = image.width(), image.height()
            pixels = bytes(image.constBits().asarray(image.sizeInBytes()))
            stride = image.bytesPerLine()
            if stride != width * 4:   # строки QImage выровнены - убрать хвосты
                pixels = b"".join(pixels[y * stride:y * stride + width * 4] for y in range(height))
        out[section.name] = (width, height, pixels)
    return out


ICONS = Dataset("icons", _build_icons, (Watch(("config", "configs"), (".ltx",)), ATLAS))


# -- звуки и модели ----------------------------------------------------------

SOUNDS = Dataset("sounds", lambda gamedata, _r, _s: gd.scan_sounds(gamedata),
                 (Watch(("sounds",), (".ogg",), content=False),))

VISUALS = Dataset("visuals", lambda gamedata, _r, _s: gd.scan_visuals(gamedata),
                  (Watch(("meshes/actors",), (".ogf",), content=False),))


# -- производные для вкладок --------------------------------------------------

def _build_actor_lists(gamedata: Path, _report, store):
    data = store.resolve(SECTIONS, gamedata)
    labels = data["labels"]
    return {
        "visuals": store.resolve(VISUALS, gamedata),
        "items": [(labels.get(s.name, s.name), s.name) for s in carriable(data)],
    }


# Вкладка «Актёр»: модели и то, что можно выдать. Только в памяти - собирается из кешированного.
ACTOR_LISTS = Dataset("actor_lists", _build_actor_lists, (CONFIGS,) + VISUALS.watch, persist=False)


def _build_staging(gamedata: Path, _report, store):
    data = store.resolve(SECTIONS, gamedata)
    labels = data["labels"]
    alive = creatures(data)
    return {
        "visuals": store.resolve(VISUALS, gamedata),
        "sounds": store.resolve(SOUNDS, gamedata),
        "items": [(labels.get(s.name, s.name), s.name) for s in carriable(data)],
        "creatures": [(f"{labels.get(c.name, c.name)}   ({c.clsid})", c.name) for c in alive],
        "creature_count": len(alive),
    }


STAGING = Dataset("staging", _build_staging, (CONFIGS,) + VISUALS.watch + SOUNDS.watch, persist=False)


# -- диалоги и задания -------------------------------------------------------

def _build_story(gamedata: Path, _report, _store):
    strings = localization.strings(gamedata)
    rows = []
    for dialog in story.scan_dialogs(gamedata):
        head = dialog.root
        text = strings.get(head.text, "") if head else ""
        rows.append(("dialog", dialog.id, f"{dialog.id}    {text[:70]}" if text else dialog.id))
    for task in story.scan_tasks(gamedata):
        text = strings.get(task.title, task.title)
        rows.append(("task", task.id, f"{task.id}    {text[:70]}" if text else task.id))
    return rows


STORY = Dataset("story", _build_story, (CONFIGS,))


# -- уровни ------------------------------------------------------------------

def _build_levels(gamedata: Path, report, _store):
    """Уровни на диске и миниатюры карт: {"disk": [имена], "thumbs": {уровень: (ш, в, RGBA)}}."""
    root = gamedata / "levels"
    try:
        disk = sorted(p.name.lower() for p in root.iterdir() if (p / "level").is_file())
    except OSError:
        disk = []

    thumbs = {}
    maps = gamedata / "textures" / "map"
    try:
        files = sorted(p for p in maps.iterdir() if p.name.lower().startswith("map_") and p.suffix.lower() == ".dds")
    except OSError:
        files = []
    for number, path in enumerate(files):
        report(number, len(files))
        try:
            width, height, pixels = dds.thumbnail(path, THUMB)
        except (OSError, ValueError):
            continue
        if width and height:
            thumbs[path.stem[4:].lower()] = (width, height, pixels)
    dds.forget()   # карты читались целиком и больше не нужны - не держать десятки мегабайт
    return {"disk": disk, "thumbs": thumbs}


LEVELS = Dataset("levels", _build_levels,
                 (Watch(("levels",), content=False, recursive=False), Watch(("textures/map",), (".dds",))))


# -- скрипты (справочник) ----------------------------------------------------

def _build_scripts(gamedata: Path, _report, _store):
    scripts = gamedata / "scripts"
    try:
        return sorted(p.name for p in scripts.iterdir() if p.suffix.lower() == ".script")
    except OSError:
        return []


SCRIPTS = Dataset("scripts", _build_scripts, (Watch(("scripts",), (".script",), content=False, recursive=False),))


def register_forget(store) -> None:
    """Кеши уровня модуля сбрасываются вместе с хранилищем: иначе пересборка вернула бы старое."""
    store.on_forget(gd.forget)
    store.on_forget(localization.forget)
    store.on_forget(story.forget)
    store.on_forget(dds.forget)
