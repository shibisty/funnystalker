"""Иконки предметов из атласа инвентаря — по требованию и с кешем.

Атлас один на весь набор ресурсов и весит два мегабайта в DXT5. Декодировать
его целиком незачем: `sdk.dds` умеет вынимать отдельный прямоугольник, а иконка
— это три-четыре сотни блоков. Поэтому здесь только кеш и приведение к QIcon.

Высота приведена к 24 пикселям: иконки в атласе бывают от 50×50 до 250×100, и в
выпадающем списке разнобой по высоте читается хуже, чем мелкий значок.
"""

from __future__ import annotations

from pathlib import Path

from PyQt6.QtCore import Qt
from PyQt6.QtGui import QIcon, QImage, QPixmap

from . import dds, localization
from .gamedata import Section

ROW_HEIGHT = 24


class IconCache:
    """Иконки одного набора ресурсов."""

    def __init__(self, gamedata) -> None:
        self._atlas: Path | None = localization.atlas_path(gamedata)
        self._cache: dict[str, QIcon] = {}
        # Один раз не смогли — не пробуем снова на каждой из трёхсот секций.
        self._broken = self._atlas is None

    @property
    def available(self) -> bool:
        return not self._broken

    def icon(self, section: Section) -> QIcon | None:
        if self._broken or self._atlas is None:
            return None
        if section.name in self._cache:
            return self._cache[section.name]

        rect = localization.icon_rect(section)
        if rect is None:
            return None

        try:
            width, height, pixels = dds.decode_rect(self._atlas, *rect)
        except (OSError, ValueError):
            self._broken = True
            return None
        if width == 0 or height == 0:
            return None

        image = QImage(pixels, width, height, width * 4, QImage.Format.Format_RGBA8888)
        # copy(): QImage не владеет буфером, а `pixels` уйдёт со стека.
        pixmap = QPixmap.fromImage(image.copy())
        if pixmap.height() > ROW_HEIGHT:
            pixmap = pixmap.scaledToHeight(
                ROW_HEIGHT, Qt.TransformationMode.SmoothTransformation)

        icon = QIcon(pixmap)
        self._cache[section.name] = icon
        return icon


# Миниатюры уровней. Их немного (тридцать-шестьдесят на набор), а список
# перестраивается на каждое обновление — считать заново каждый раз незачем.
_level_icons: dict[str, "QIcon | None"] = {}


def level_icon(gamedata, level: str, size: int = 48):
    """Миниатюра уровня — та же карта, что игра показывает в ПДА.

    Лежит она в `textures/map/map_<уровень>.dds`. Раньше здесь распаковывалась
    вся картинка целиком (1024x1024 и больше) и потом ужималась до сорока
    восьми пикселей — именно из-за этого список локаций и открывался долго.
    Теперь берётся сразу миниатюра: `dds.thumbnail` читает по одному усреднённому
    пикселю с блока и не трогает ни индексы, ни альфу.
    """
    key = f"{gamedata}|{level}|{size}"
    if key in _level_icons:
        return _level_icons[key]

    path = Path(gamedata) / "textures" / "map" / f"map_{level}.dds"
    icon = None
    if path.is_file():
        try:
            width, height, pixels = dds.thumbnail(path, size)
        except (OSError, ValueError):
            width = height = 0
            pixels = b""
        if width and height:
            image = QImage(pixels, width, height, width * 4,
                           QImage.Format.Format_RGBA8888)
            icon = QIcon(QPixmap.fromImage(image.copy()))

    _level_icons[key] = icon
    return icon
