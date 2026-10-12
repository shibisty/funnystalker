"""Глобальный settings.ini рядом с приложением.

Здесь лежит только то, что принадлежит приложению: раскладка окна, язык,
корень с наборами ресурсов и какой из них выбран. Настройки запуска движка
живут в sdk.ini внутри самого набора — см. projects.py.
"""

from __future__ import annotations

import os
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


# net754: сборки движка лежат рядом - bin/x64/<Debug|Mixed|Release|Release Master Gold>.
BUILD_CONFIGS = ("Debug", "Debug ASan", "Mixed", "Release", "Release Master Gold")  # net759: + Debug ASan


def bin_dir(settings: QSettings) -> Path:
    """Папка с xrSdk.dll. paths/bin_dir - одна из сборок (или любая папка).

    * XR_SDK_BIN=<папка> - взять её как есть;
    * XR_CONFIG=Debug|Mixed|Release|... - эта сборка рядом с paths/bin_dir;
    * иначе - сборка с самым свежим xrSdk.dll среди соседних (что собирали последним);
      если xrSdk.dll нет нигде - paths/bin_dir как записан (ошибка покажет путь).
    """
    forced = os.environ.get("XR_SDK_BIN")
    if forced:
        return Path(forced)
    stored = Path(get(settings, "paths/bin_dir"))
    root = stored.parent if stored.name in BUILD_CONFIGS else stored
    config = os.environ.get("XR_CONFIG")
    if config:
        return root / config
    found = [root / c for c in BUILD_CONFIGS if (root / c / "xrSdk.dll").is_file()]
    if (stored / "xrSdk.dll").is_file() and stored not in found:
        found.append(stored)
    if not found:
        return stored
    return max(found, key=lambda d: (d / "xrSdk.dll").stat().st_mtime)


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


def fit_to_screen(window) -> None:
    """net566: окно - в доступную область экрана (без панели задач). Сохранённая геометрия
    могла быть выше экрана (другой монитор, выросшая панель) - тогда низ окна, где консоль
    и её строка ввода, уходил под панель задач Windows."""
    if window.isMaximized() or window.isFullScreen():
        return
    screen = window.screen()
    if screen is None:
        return
    avail = screen.availableGeometry()
    frame = window.frameGeometry()
    inner = window.geometry()
    # рамка и заголовок окна: frameGeometry больше geometry
    dw = frame.width() - inner.width()
    dh = frame.height() - inner.height()
    w = min(frame.width(), avail.width())
    h = min(frame.height(), avail.height())
    if (w, h) != (frame.width(), frame.height()):
        window.resize(max(w - dw, 200), max(h - dh, 200))
        frame = window.frameGeometry()
    x = min(max(frame.x(), avail.x()), avail.right() - frame.width() + 1)
    y = min(max(frame.y(), avail.y()), avail.bottom() - frame.height() + 1)
    if (x, y) != (frame.x(), frame.y()):
        window.move(x, y)


def restore_layout(window, settings: QSettings) -> bool:
    geometry = settings.value("window/geometry")
    state = settings.value("window/state")
    restored = False
    if geometry is not None:
        restored |= bool(window.restoreGeometry(geometry))
    if state is not None:
        restored |= bool(window.restoreState(state))
    return restored
