"""Типы файлов gamedata: цвет, подпись и значок.

В gamedata тридцать с лишним расширений, и по имени файла почти никогда не
видно, что это — модель, текстура, конфиг или кусок скомпилированного уровня.
Здесь одна таблица на всё: по ней раскрашивается дерево ресурсов, по ней же
фильтруется поиск.

Значки рисуются, а не грузятся: тема у программы тёмная, системные иконки
Windows на ней выглядят чужеродно, а нужен всего-то цветной прямоугольник с
двумя-тремя буквами.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from PyQt6.QtCore import QRectF, Qt
from PyQt6.QtGui import QColor, QFont, QIcon, QPainter, QPixmap


@dataclass(frozen=True)
class Kind:
    key: str
    label: str
    colour: str
    suffixes: tuple[str, ...]
    # Маска для QFileSystemModel и для отбора в поиске.
    @property
    def patterns(self) -> list[str]:
        return [f"*{s}" for s in self.suffixes]


KINDS: tuple[Kind, ...] = (
    Kind("config", "Configs", "#4f8ff0", (".ltx", ".xml", ".ini")),
    Kind("script", "Scripts", "#5cb85c", (".script", ".lua")),
    Kind("model", "Models", "#e08a3c", (".ogf", ".omf", ".object", ".dm", ".bones")),
    Kind("texture", "Textures", "#a978e0", (".dds", ".thm", ".tga", ".png", ".jpg")),
    Kind("sound", "Sounds", "#3fb0a8", (".ogg", ".wav", ".ogm")),
    Kind("anim", "Animations", "#d6c04a", (".anm", ".anms", ".skls", ".skl")),
    Kind("level", "Compiled level", "#d05a5a",
         (".level", ".geom", ".geomx", ".cform", ".ai", ".spawn", ".som", ".hom",
          ".details", ".env_mod", ".ps_static", ".game", ".graph")),
    Kind("shader", "Shaders", "#c96fb0", (".ps", ".vs", ".gs", ".hs", ".ds", ".h", ".xr")),
    Kind("text", "Text", "#9aa0a6", (".txt", ".md", ".log", ".csv")),
)

OTHER = Kind("other", "Other", "#6e747a", ())

_BY_SUFFIX = {s: k for k in KINDS for s in k.suffixes}
_ICONS: dict[str, QIcon] = {}


def kind_of(name: str) -> Kind:
    dot = name.rfind(".")
    if dot < 0:
        return OTHER
    return _BY_SUFFIX.get(name[dot:].lower(), OTHER)


def kind_by_key(key: str) -> Kind | None:
    if key == OTHER.key:
        return OTHER
    for kind in KINDS:
        if kind.key == key:
            return kind
    return None


def icon_for(kind: Kind, size: int = 16) -> QIcon:
    """Цветной прямоугольник с расширением. Кешируется — их всего десяток."""
    cache_key = f"{kind.key}:{size}"
    if cache_key in _ICONS:
        return _ICONS[cache_key]

    pixmap = QPixmap(size, size)
    pixmap.fill(Qt.GlobalColor.transparent)

    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    colour = QColor(kind.colour)
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(colour)
    painter.drawRoundedRect(QRectF(1, 1, size - 2, size - 2), 3, 3)

    letter = kind.label[0].upper() if kind is not OTHER else "·"
    font = QFont()
    font.setPixelSize(max(8, size - 6))
    font.setBold(True)
    painter.setFont(font)
    painter.setPen(QColor("#101010") if colour.lightness() > 130 else QColor("#f0f0f0"))
    painter.drawText(pixmap.rect(), Qt.AlignmentFlag.AlignCenter, letter)
    painter.end()

    icon = QIcon(pixmap)
    _ICONS[cache_key] = icon
    return icon


def icon_for_name(name: str, size: int = 16) -> QIcon:
    return icon_for(kind_of(name), size)
