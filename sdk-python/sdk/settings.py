"""Глобальный settings.ini рядом с приложением.

Здесь лежит только то, что принадлежит приложению: раскладка окна, язык,
корень с наборами ресурсов и какой из них выбран. Настройки запуска движка
живут в sdk.ini внутри самого набора — см. projects.py.
"""

from __future__ import annotations

from pathlib import Path

from PyQt6.QtCore import QSettings

INI_PATH = Path(__file__).resolve().parent.parent / "settings.ini"

# Значения по умолчанию для первого запуска.
DEFAULTS = {
    "paths/bin_dir": r"C:\OSPanel6\home\xray-1.7\bin\x64\Release",
    "paths/projects_root": r"C:\games\stalker",
    "project/selected": "",
    "ui/language": "en",
    "viewport/preset": "0",
}


def open_settings() -> QSettings:
    settings = QSettings(str(INI_PATH), QSettings.Format.IniFormat)
    for key, value in DEFAULTS.items():
        if settings.value(key) is None:
            settings.setValue(key, value)
    return settings


def get(settings: QSettings, key: str, default: str = "") -> str:
    value = settings.value(key, DEFAULTS.get(key, default))
    return "" if value is None else str(value)


def get_list(settings: QSettings, key: str) -> list[str]:
    """QSettings хранит списки по-разному на разных платформах и версиях, а нам
    нужно устойчиво: одна строка через запятую."""
    raw = settings.value(key, "", str) or ""
    return [item for item in (part.strip() for part in raw.split(",")) if item]


def set_list(settings: QSettings, key: str, values) -> None:
    settings.setValue(key, ",".join(values))


def save_layout(window, settings: QSettings) -> None:
    settings.setValue("window/geometry", window.saveGeometry())
    # saveState помнит только доки и тулбары с заданным objectName — каждый из
    # них выставляет его в конструкторе именно поэтому.
    settings.setValue("window/state", window.saveState())


def restore_layout(window, settings: QSettings) -> bool:
    geometry = settings.value("window/geometry")
    state = settings.value("window/state")
    restored = False
    if geometry is not None:
        restored |= bool(window.restoreGeometry(geometry))
    if state is not None:
        restored |= bool(window.restoreState(state))
    return restored
