"""Зоны окна: слева, справа и внизу; левая и правая делятся на две по высоте (net1406).

Раньше почти все панели жили вкладками одного дока справа. Теперь каждая панель -
свой QDockWidget, а доки собраны во вкладки по зонам:

    left_top     |            | right_top
    -------------|  движок    |-------------
    left_bottom  |            | right_bottom
                 |------------|
                 |   bottom   |

Перетаскивание вкладки в другую зону, деление зоны, высота и ширина зон, отрыв
панели в отдельное окно - штатные средства доков Qt; здесь только начальная
раскладка, её сохранение и восстановление.

Сохраняется раскладка сама, через полторы секунды после последнего изменения, в
settings.ini:

    [window]  geometry, state   - точное состояние (как его пишет Qt)
    [zones]   version           - номер схемы: при несовпадении state не читается
              left_top = Gamedata,Spawner   - кто в какой зоне, словами
              hidden = Engine frame         - закрытые панели

Строки [zones] нужны не только для чтения глазами: если state нет или он от
другой версии, раскладка собирается по ним - их можно править руками.
"""

from __future__ import annotations

from PyQt6.QtCore import QEvent, QObject, Qt, QTimer
from PyQt6.QtWidgets import QDockWidget, QFrame, QMainWindow, QScrollArea, QTabBar, QTabWidget

from . import settings as cfg
from .i18n import tr

ZONES = ("left_top", "left_bottom", "right_top", "right_bottom", "bottom")
FLOATING = "floating"

# Номер схемы раскладки. Меняется, когда меняется набор доков или их имена: сохранённое
# состояние Qt от другой схемы восстановилось бы наполовину и молча.
LAYOUT_VERSION = 2

DEFAULT_LAYOUT: dict[str, list[str]] = {
    "left_top": ["Gamedata", "Spawner", "Story"],
    "left_bottom": ["Steps", "Levels", "Saves"],
    "right_top": ["Settings", "World", "Light", "Cameras", "Parallax"],
    "right_bottom": ["Actor", "Staging", "Relations", "Engine frame"],
    "bottom": ["Scenario", "Console"],
}
DEFAULT_HIDDEN = ("Engine frame",)
FALLBACK_ZONE = "right_top"   # панель, которой нет в раскладке (новая вкладка)

_AREAS = {
    "left": Qt.DockWidgetArea.LeftDockWidgetArea,
    "right": Qt.DockWidgetArea.RightDockWidgetArea,
    "bottom": Qt.DockWidgetArea.BottomDockWidgetArea,
}
SAVE_DELAY_MS = 1500


def dock_name(key: str) -> str:
    """objectName дока - по нему Qt узнаёт док в сохранённом состоянии."""
    return "zone_" + "".join(ch if ch.isalnum() else "_" for ch in key.lower())


def normalise(layout: dict, keys: list[str]) -> dict[str, list[str]]:
    """Привести раскладку к виду «каждая панель ровно в одной известной зоне».

    Раскладку читают из ini, где её могли править руками: незнакомые зоны и
    панели отбрасываются, повторы - тоже (остаётся первое место), а панели, про
    которые в раскладке ничего нет, попадают в свою зону по умолчанию.
    """
    known = set(keys)
    seen: set[str] = set()
    out: dict[str, list[str]] = {zone: [] for zone in ZONES}
    for zone in ZONES:
        for key in layout.get(zone, []) or []:
            if key in known and key not in seen:
                out[zone].append(key)
                seen.add(key)
    for key in keys:
        if key in seen:
            continue
        zone = next((z for z in ZONES if key in DEFAULT_LAYOUT.get(z, [])), FALLBACK_ZONE)
        out[zone].append(key)
    return out


class Zones(QObject):
    """Доки окна, разложенные по зонам, с автосохранением раскладки."""

    def __init__(self, window: QMainWindow, settings=None) -> None:
        super().__init__(window)
        self.window = window
        self.settings = settings
        self._docks: dict[str, QDockWidget] = {}
        self._ready = False          # до первого restore() ничего не сохраняем
        self._last_zone: dict[str, str] = {}

        window.setDockNestingEnabled(True)
        window.setDockOptions(QMainWindow.DockOption.AllowNestedDocks | QMainWindow.DockOption.AllowTabbedDocks
                              | QMainWindow.DockOption.AnimatedDocks)
        window.setTabPosition(Qt.DockWidgetArea.AllDockWidgetAreas, QTabWidget.TabPosition.North)
        # Боковые зоны - на всю высоту окна, нижняя - только под движком.
        window.setCorner(Qt.Corner.BottomLeftCorner, Qt.DockWidgetArea.LeftDockWidgetArea)
        window.setCorner(Qt.Corner.BottomRightCorner, Qt.DockWidgetArea.RightDockWidgetArea)

        self._timer = QTimer(self)
        self._timer.setSingleShot(True)
        self._timer.setInterval(SAVE_DELAY_MS)
        self._timer.timeout.connect(self.save)

    # -- доки -------------------------------------------------------------------

    def add(self, key: str, widget, *, scroll: bool = True) -> QDockWidget:
        """Завести док для панели. Ключ - он же ключ перевода заголовка и имя в ini."""
        if key in self._docks:
            raise ValueError(f"панель {key!r} уже добавлена")
        dock = QDockWidget(tr(key), self.window)
        dock.setObjectName(dock_name(key))
        page = widget
        if scroll:
            # net567: минимальная высота панели не должна складываться в минимум окна
            area = QScrollArea()
            area.setWidgetResizable(True)
            area.setFrameShape(QFrame.Shape.NoFrame)
            area.setWidget(widget)
            widget = area
        dock.setWidget(widget)
        # Страница, вынутая из QTabWidget, осталась скрытой: тот прячет все вкладки, кроме текущей.
        page.show()
        dock.setAllowedAreas(Qt.DockWidgetArea.LeftDockWidgetArea | Qt.DockWidgetArea.RightDockWidgetArea
                             | Qt.DockWidgetArea.BottomDockWidgetArea)
        self.window.addDockWidget(_AREAS["right"], dock)

        dock.dockLocationChanged.connect(self.schedule_save)
        dock.topLevelChanged.connect(self.schedule_save)
        dock.visibilityChanged.connect(self.schedule_save)
        dock.installEventFilter(self)   # размер: у доков нет сигнала о смене высоты
        self._docks[key] = dock
        return dock

    def keys(self) -> list[str]:
        return list(self._docks)

    def dock(self, key: str) -> QDockWidget | None:
        return self._docks.get(key)

    def docks(self) -> list[QDockWidget]:
        return list(self._docks.values())

    def show(self, key: str) -> None:
        """Показать панель и вывести её вкладку вперёд."""
        dock = self._docks.get(key)
        if dock is not None:
            dock.show()
            dock.raise_()

    def retranslate(self) -> None:
        for key, dock in self._docks.items():
            dock.setWindowTitle(tr(key))

    # -- раскладка --------------------------------------------------------------

    def apply(self, layout: dict | None = None, hidden=DEFAULT_HIDDEN) -> None:
        """Разложить доки по зонам заново. Без аргументов - раскладка по умолчанию."""
        was_ready, self._ready = self._ready, False
        layout = normalise(layout if layout is not None else DEFAULT_LAYOUT, self.keys())
        window = self.window
        for dock in self._docks.values():
            dock.setFloating(False)
            window.removeDockWidget(dock)

        # Сначала каркас - по одной панели на зону, с делением сторон по высоте, - и только потом
        # вкладки. Наоборот нельзя: деление дока, который уже стоит в группе вкладок, Qt
        # превращает в ещё одну вкладку той же группы.
        first: dict[str, QDockWidget] = {}
        for zone in ZONES:
            if not layout[zone]:
                continue
            side, _, half = zone.partition("_")
            dock = self._docks[layout[zone][0]]
            upper = first.get(side + "_top") if half == "bottom" else None
            if upper is not None:
                window.splitDockWidget(upper, dock, Qt.Orientation.Vertical)
            else:
                window.addDockWidget(_AREAS[side], dock)
            first[zone] = dock
        for zone in ZONES:
            for key in layout[zone]:
                dock = self._docks[key]
                if dock is not first[zone]:
                    window.tabifyDockWidget(first[zone], dock)
                dock.show()
                self._last_zone[key] = zone

        hide = set(hidden or ())
        for key, dock in self._docks.items():
            if key in hide:
                dock.hide()
        for zone, dock in first.items():   # первая панель зоны - сверху, если её не спрятали
            shown = [self._docks[k] for k in layout[zone] if k not in hide]
            if shown:
                shown[0].raise_()

        # Стартовые размеры: бока по трети экрана не занимают, консоль - невысокая.
        sides = [d for z, d in first.items() if z in ("left_top", "right_top") or
                 (z in ("left_bottom", "right_bottom") and z.replace("bottom", "top") not in first)]
        if sides:
            window.resizeDocks(sides, [360] * len(sides), Qt.Orientation.Horizontal)
        if "bottom" in first:
            window.resizeDocks([first["bottom"]], [230], Qt.Orientation.Vertical)
        for side in ("left", "right"):   # половины стороны - поровну
            pair = [first[z] for z in (side + "_top", side + "_bottom") if z in first]
            if len(pair) == 2:
                window.resizeDocks(pair, [max(100, window.height() // 2)] * 2, Qt.Orientation.Vertical)
        self._ready = was_ready

    def move(self, key: str, zone: str) -> None:
        """Перенести панель в зону (последней вкладкой) - то же, что перетащить её мышью.

        Раскладка собирается заново: так не нужно знать, как Qt делит сторону, в которой
        зоны ещё нет. Размеры зон при этом возвращаются к стартовым.
        """
        if key not in self._docks or zone not in ZONES:
            return
        layout = self.layout()
        for keys in layout.values():
            if key in keys:
                keys.remove(key)
        layout[zone].append(key)
        self.apply(layout, self.hidden())
        self.schedule_save()

    def zone_of(self, key: str) -> str | None:
        """В какой зоне панель сейчас: имя зоны, "floating" или None для неизвестной."""
        dock = self._docks.get(key)
        if dock is None:
            return None
        if dock.isFloating():
            return FLOATING
        area = self.window.dockWidgetArea(dock)
        side = next((name for name, value in _AREAS.items() if value == area), None)
        if side is None:
            return self._last_zone.get(key)
        if side == "bottom":
            return "bottom"

        frame = self.window.rect()

        def box(d: QDockWidget):
            """Прямоугольник группы вкладок дока.

            У вкладки на заднем плане своей геометрии нет: Qt держит её за пределами окна
            (и при этом считает видимой). Тогда берём ту вкладку группы, что сейчас на экране.
            """
            for candidate in [d] + list(self.window.tabifiedDockWidgets(d)):
                if candidate.toggleViewAction().isChecked() and frame.intersects(candidate.geometry()):
                    return candidate.geometry()
            return None

        mine = box(dock)
        boxes = [b for b in (box(d) for d in self._docks.values()
                             if not d.isFloating() and self.window.dockWidgetArea(d) == area) if b is not None]
        if mine is None or not boxes:
            return self._last_zone.get(key) or side + "_top"
        top = min(b.top() for b in boxes)
        bottom = max(b.bottom() for b in boxes)
        # Зона одна (никто не поделил сторону) - это верхняя; иначе решает середина стороны.
        if all(abs(b.top() - top) <= 2 for b in boxes):
            return side + "_top"
        return side + ("_top" if mine.center().y() < (top + bottom) / 2 else "_bottom")

    def layout(self) -> dict[str, list[str]]:
        """Текущая раскладка словами: зона -> панели (плавающие и закрытые - по последней зоне)."""
        out: dict[str, list[str]] = {zone: [] for zone in ZONES}
        for key in self._docks:
            zone = self.zone_of(key)
            if zone in ZONES:
                self._last_zone[key] = zone
            else:
                zone = self._last_zone.get(key) or FALLBACK_ZONE
            out[zone].append(key)

        # Порядок внутри зоны - как стоят вкладки. Qt его наружу не отдаёт, но полоса вкладок
        # доков - обычный QTabBar с заголовками панелей, а заголовки у нас не повторяются.
        order: dict[str, int] = {}
        for bar in self.window.findChildren(QTabBar):
            if bar.parent() is not self.window:
                continue   # полосы вкладок внутри самих панелей нас не касаются
            for index in range(bar.count()):
                order.setdefault(bar.tabText(index), index)
        titles = {key: dock.windowTitle() for key, dock in self._docks.items()}
        for keys in out.values():
            keys.sort(key=lambda k: order.get(titles[k], len(order)))
        return out

    def hidden(self) -> list[str]:
        # По действию «показать/скрыть», а не по isHidden: вкладка на заднем плане тоже невидима, но не закрыта.
        return [key for key, dock in self._docks.items() if not dock.toggleViewAction().isChecked()]

    # -- сохранение -------------------------------------------------------------

    def restore(self, extra_hidden=()) -> bool:
        """Восстановить раскладку из settings.ini; вернуть, удалось ли точное состояние.

        Порядок: точное состояние Qt той же версии; иначе строки [zones]; иначе умолчание.
        extra_hidden - панели, которые спрятать при раскладке по умолчанию сверх обычного
        (перенос скрытых вкладок из прежней схемы).
        """
        default_hidden = list(DEFAULT_HIDDEN) + [k for k in extra_hidden if k not in DEFAULT_HIDDEN]
        settings = self.settings
        exact = False
        if settings is not None:
            version = str(settings.value("zones/version", "") or "")
            geometry = settings.value("window/geometry")
            state = settings.value("window/state")
            if geometry is not None:
                self.window.restoreGeometry(geometry)
            if version == str(LAYOUT_VERSION) and state is not None:
                exact = bool(self.window.restoreState(state))
            if not exact:
                stored = {zone: cfg.get_list(settings, f"zones/{zone}") for zone in ZONES}
                if any(stored.values()):
                    hidden = cfg.get_list(settings, "zones/hidden") if settings.contains("zones/hidden") \
                        else list(DEFAULT_HIDDEN)
                    self.apply(stored, hidden)
                else:
                    self.apply(None, default_hidden)
        else:
            self.apply(None, default_hidden)
        for key in self._docks:
            zone = self.zone_of(key)
            if zone in ZONES:
                self._last_zone[key] = zone
        self._ready = True
        return exact

    def reset(self) -> None:
        """Вернуть раскладку по умолчанию (пункт меню «Сбросить раскладку»)."""
        self.apply()
        self.schedule_save()

    def schedule_save(self, *_args) -> None:
        if self._ready:
            self._timer.start()

    def save(self) -> None:
        """Записать раскладку в settings.ini сейчас."""
        self._timer.stop()
        settings = self.settings
        if settings is None or not self._ready:
            return
        cfg.save_layout(self.window, settings)
        settings.setValue("zones/version", str(LAYOUT_VERSION))
        for zone, keys in self.layout().items():
            cfg.set_list(settings, f"zones/{zone}", keys)
        cfg.set_list(settings, "zones/hidden", self.hidden())
        settings.sync()

    def eventFilter(self, watched, event) -> bool:  # noqa: N802 - именование Qt
        if event.type() in (QEvent.Type.Resize, QEvent.Type.Move):
            self.schedule_save()
        return False
