"""Бюджет кадра: горстка настроек, которые действительно стоят кадров.

Повод для этой панели конкретный. В Зове Припяти `r2_smap_size` оказался равен
**16384**, при 1536 в Тени Чернобыля и 2048 в Чистом небе. Это карта теней
солнца, и стоит она квадрата стороны: 268 мегапикселей глубины против 2.4 —
в сто тринадцать раз больше пикселей, каждый кадр. Отсюда и 17 fps там, где
соседний набор даёт полторы сотни, причём в Зове Припяти окно было ещё и
меньше. Найти это среди трёхсот консольных переменных вкладки настроек можно
было только зная, что искать.

Поэтому здесь ровно то, что дорого, с ценой словами, и три пресета. Значения
пишутся консолью, то есть теми же командами, что и вручную; сохраняются они сами
— движок делает `cfg_save` в `user.ltx` при выходе (`x_ray.cpp:190`), а мы
перезапускаем движок, а не программу.

Часть настроек живая, часть требует пересоздания рендер-таргета: `o.smapsize`
читается в конструкторе `CRenderTarget` (`r2_rendertarget.cpp:207`), поэтому
размер карты теней и MSAA вступают в силу только после перезапуска движка.
"""

from __future__ import annotations

from dataclasses import dataclass

from PyQt6.QtWidgets import (
    QGroupBox, QHBoxLayout, QLabel, QPushButton, QVBoxLayout, QWidget,
)

from .i18n import tr


@dataclass(frozen=True)
class Knob:
    name: str
    label: str
    cost: str
    restart: bool = False


# Порядок — по убыванию цены, как она вела себя на RTX 2070 Max-Q.
KNOBS: tuple[Knob, ...] = (
    Knob("r2_smap_size", "Sun shadow map",
         "Quadratic: 4096 costs 7x the pixels of 1536, 16384 costs 113x", restart=True),
    Knob("r3_msaa", "MSAA",
         "On a deferred renderer every sample is a full G-buffer sample", restart=True),
    Knob("r2_ssao_mode", "Ambient occlusion mode", "hbao is several times the cost of default"),
    Knob("r2_ssao", "Ambient occlusion quality", "Scales with resolution"),
    Knob("r4_enable_tessellation", "Tessellation", "Extra geometry stage on every draw"),
    Knob("r__detail_radius", "Grass radius", "Draw calls grow with the area, so with the square"),
    Knob("r2_sun_quality", "Sun quality", "Number of shadow cascades"),
    Knob("r2_sun_far", "Sun shadow distance", "Widens the cascades, thinning the same texels"),
    Knob("r2_sun_shafts", "Sun shafts", "A full-screen pass"),
    Knob("r3_dynamic_wet_surfaces", "Dynamic wet surfaces", "Extra reflection pass in rain"),
    Knob("r2_soft_particles", "Soft particles", "Depth read per particle"),
    Knob("texture_lod", "Texture detail", "0 is full size; higher numbers drop mip levels"),
)

# Пресеты трогают только то, что стоит кадров. Всё, что относится к картинке, а
# не к скорости — тонмаппинг, блум, цвет — не трогается вовсе.
PRESETS: dict[str, dict[str, str]] = {
    "60+ fps": {
        "r2_smap_size": "2048",
        "r3_msaa": "st_opt_off",
        "r2_ssao_mode": "default",
        "r2_ssao": "st_opt_low",
        "r4_enable_tessellation": "off",
        "r__detail_radius": "80",
        "r2_sun_quality": "st_opt_medium",
        "r2_sun_far": "100.",
        "r2_sun_shafts": "st_opt_low",
        "r3_dynamic_wet_surfaces": "off",
    },
    "Balanced": {
        "r2_smap_size": "3072",
        "r3_msaa": "st_opt_off",
        "r2_ssao_mode": "default",
        "r2_ssao": "st_opt_medium",
        "r4_enable_tessellation": "off",
        "r__detail_radius": "150",
        "r2_sun_quality": "st_opt_high",
        "r2_sun_far": "140.",
        "r2_sun_shafts": "st_opt_medium",
        "r3_dynamic_wet_surfaces": "on",
    },
    "Final take": {
        "r2_smap_size": "4096",
        "r3_msaa": "st_opt_off",
        "r2_ssao_mode": "hbao",
        "r2_ssao": "st_opt_high",
        "r4_enable_tessellation": "off",
        "r__detail_radius": "300",
        "r2_sun_quality": "st_opt_high",
        "r2_sun_far": "180.",
        "r2_sun_shafts": "st_opt_high",
        "r3_dynamic_wet_surfaces": "on",
    },
}


class BudgetPanel(QWidget):
    def __init__(self, engine, on_restart=None, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._on_restart = on_restart
        self._values: dict[str, QLabel] = {}

        buttons = QHBoxLayout()
        for title in PRESETS:
            button = QPushButton(tr(title))
            button.clicked.connect(lambda _c, t=title: self._apply_preset(t))
            buttons.addWidget(button)
        self.btn_refresh = QPushButton(tr("Refresh"))
        self.btn_refresh.clicked.connect(self.reload)
        buttons.addWidget(self.btn_refresh)
        buttons.addStretch(1)

        rows = QVBoxLayout()
        rows.setSpacing(2)
        for knob in KNOBS:
            value = QLabel("-")
            value.setMinimumWidth(110)
            value.setStyleSheet("font-family: Consolas, monospace;")
            self._values[knob.name] = value

            name = QLabel(tr(knob.label))
            name.setMinimumWidth(190)
            name.setToolTip(knob.name)

            cost = QLabel(tr(knob.cost) + (f"  ({tr('needs an engine restart')})" if knob.restart else ""))
            cost.setEnabled(False)
            cost.setWordWrap(True)

            row = QHBoxLayout()
            row.addWidget(name)
            row.addWidget(value)
            row.addWidget(cost, 1)
            rows.addLayout(row)

        box = QGroupBox(tr("What a frame is spent on"))
        box_layout = QVBoxLayout(box)
        box_layout.addLayout(buttons)
        box_layout.addLayout(rows)
        box_layout.addWidget(self._note(tr(
            "Presets touch only what costs frames. Tone mapping, bloom and colour "
            "are the look of the shot and are left alone.")))

        self.status = QLabel()
        self.status.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(box)
        layout.addWidget(self.status)
        layout.addStretch(1)

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setEnabled(False)
        return label

    def set_engine(self, engine) -> None:
        self._engine = engine

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self.reload()

    # -- чтение ------------------------------------------------------------

    def reload(self) -> None:
        current = {row["name"]: row["value"] for row in self._engine.settings()}
        if not current:
            for label in self._values.values():
                label.setText("-")
            self.status.setText(tr("Settings appear once the engine is running."))
            return

        for knob in KNOBS:
            self._values[knob.name].setText(current.get(knob.name, "-").strip() or "-")
        self.status.setText("")

    # -- запись ------------------------------------------------------------

    def _apply_preset(self, title: str) -> None:
        values = PRESETS.get(title)
        if not values:
            return

        applied = 0
        for name, value in values.items():
            if self._engine.console(f"{name} {value}"):
                applied += 1

        if not applied:
            self.status.setText(tr("Settings appear once the engine is running."))
            return

        self.reload()
        note = tr("settings applied; the shadow map and MSAA need the engine restarted")
        self.status.setText(f"{tr(title)}: {applied} {note}")
        if self._on_restart is not None:
            self._on_restart()

    def retranslate(self) -> None:
        self.btn_refresh.setText(tr("Refresh"))
        self.reload()
