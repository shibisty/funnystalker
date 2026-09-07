"""Вкладка «Свет»: фонарь камеры и осветительный прибор из нескольких источников.

Строка 0 — фонарь: он едет на активной камере и включается клавишей L в полёте.
Остальные ставятся в мир и остаются там, где их поставили; кнопка «Сюда» берёт
текущее положение камеры, поэтому источник ставится тем же движением, каким
оператор выбирает ракурс.

Яркость в движке отдельной величиной не существует: `IRender_Light` знает только
цвет. Поэтому ползунок яркости — множитель цвета, ровно как это сделано у
собственных источников движка, где значения выше единицы дают пересвет.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from PyQt6.QtGui import QColor
from PyQt6.QtWidgets import (
    QCheckBox, QColorDialog, QComboBox, QDoubleSpinBox, QFormLayout, QGroupBox,
    QHBoxLayout, QLabel, QListWidget, QListWidgetItem, QPushButton, QVBoxLayout,
    QWidget,
)

from .i18n import tr

# Готовые схемы: тёплый ключевой, холодный заполняющий, нейтральный «дневной» и
# узкий яркий луч, которым удобно вести взгляд в кадре.
PRESETS = (
    ("Torch", (255, 242, 217), 3.0, 25.0, 60.0, True),
    ("Key light", (255, 227, 186), 6.0, 40.0, 90.0, True),
    ("Fill light", (186, 214, 255), 2.0, 60.0, 140.0, False),
    ("Daylight", (255, 255, 255), 4.0, 80.0, 120.0, True),
    ("Beam", (255, 255, 245), 12.0, 90.0, 20.0, True),
)


@dataclass
class LightRow:
    engine_id: int
    name: str
    follow_camera: bool = False
    on: bool = False
    spot: bool = True
    color: QColor = field(default_factory=lambda: QColor(255, 242, 217))
    brightness: float = 3.0
    range: float = 25.0
    cone: float = 60.0
    shadow: bool = True
    # Ставилось раньше присваиванием прямо на объект, из трёх мест, каждое из
    # которых сначала куда-то помещало источник. У строки, которую ещё не
    # ставили, атрибута просто не было, и выбор её в списке ронял панель - так
    # падал фонарик камеры, он не ставится никогда. Поле со значением по
    # умолчанию: атрибут есть всегда, с момента создания строки.
    position: tuple[float, float, float] = (0.0, 0.0, 0.0)


class LightPanel(QWidget):
    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._rows: list[LightRow] = []
        self._loading = False

        self.list = QListWidget()
        self.list.currentRowChanged.connect(self._select)

        self.btn_add = QPushButton(tr("Add light"))
        self.btn_add.clicked.connect(self._add_placed)
        self.btn_remove = QPushButton(tr("Remove"))
        self.btn_remove.clicked.connect(self._remove)

        list_row = QHBoxLayout()
        list_row.addWidget(self.btn_add)
        list_row.addWidget(self.btn_remove)
        list_row.addStretch(1)

        self.on = QCheckBox(tr("Light on"))
        self.on.toggled.connect(self._push)

        self.preset = QComboBox()
        for name, *_ in PRESETS:
            self.preset.addItem(tr(name))
        self.preset.activated.connect(self._apply_preset)

        self.kind = QComboBox()
        self.kind.addItem(tr("Spot"), True)
        self.kind.addItem(tr("Point"), False)
        self.kind.currentIndexChanged.connect(self._push)

        self.color_button = QPushButton()
        self.color_button.clicked.connect(self._pick_color)

        self.brightness = self._spin(0.1, 40.0, 0.5)
        self.range = self._spin(1.0, 300.0, 5.0)
        self.cone = self._spin(5.0, 170.0, 5.0)
        self.shadow = QCheckBox()
        self.shadow.toggled.connect(self._push)

        # Координаты числами: «сюда» и клик ставят грубо, а доводят цифрами.
        self.pos_x = self._spin(-100000.0, 100000.0, 0.25)
        self.pos_y = self._spin(-100000.0, 100000.0, 0.25)
        self.pos_z = self._spin(-100000.0, 100000.0, 0.25)

        position_row = QHBoxLayout()
        position_row.addWidget(QLabel(tr("Position")))
        for widget in (self.pos_x, self.pos_y, self.pos_z):
            widget.valueChanged.connect(self._push_position)
            position_row.addWidget(widget)

        self.btn_here = QPushButton(tr("Place at camera"))
        self.btn_here.clicked.connect(self._place_here)

        # Источник света не игровой объект, лучом его не выбрать и мышью не
        # потащить. Зато точку под курсором тот же луч даёт всегда - этого
        # достаточно, чтобы ставить свет туда, куда показали.
        self.btn_by_click = QPushButton(tr("Place by click"))
        self.btn_by_click.setCheckable(True)
        self.btn_by_click.setToolTip(
            tr("Click the viewport to move the selected light there"))

        form = QFormLayout()
        form.addRow(tr("Type"), self.kind)
        form.addRow(tr("Colour"), self.color_button)
        form.addRow(tr("Brightness"), self.brightness)
        form.addRow(tr("Range, m"), self.range)
        form.addRow(tr("Cone, degrees"), self.cone)
        form.addRow(tr("Casts shadows"), self.shadow)
        form.addRow(tr("Preset"), self.preset)

        self.box = QGroupBox(tr("Camera light"))
        box_layout = QVBoxLayout(self.box)
        box_layout.addWidget(self.on)
        box_layout.addLayout(form)
        box_layout.addLayout(position_row)
        box_layout.addWidget(self.btn_here)
        box_layout.addWidget(self.btn_by_click)

        note = QLabel(tr("Row 0 is the torch: it rides the camera and L toggles it while flying."))
        note.setWordWrap(True)
        note.setEnabled(False)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addLayout(list_row)
        layout.addWidget(self.list)
        layout.addWidget(self.box)
        layout.addWidget(note)
        layout.addStretch(1)

        self._refresh_color_button()
        self._set_editors_enabled(False)

    @staticmethod
    def _spin(lo: float, hi: float, step: float) -> QDoubleSpinBox:
        spin = QDoubleSpinBox()
        spin.setRange(lo, hi)
        spin.setSingleStep(step)
        return spin

    def connect_live(self) -> None:
        """Подписка на ползунки — после построения, чтобы установка начальных
        значений не разослала в движок десяток промежуточных состояний."""
        for widget in (self.brightness, self.range, self.cone):
            widget.valueChanged.connect(self._push)

    @property
    def rows(self):
        """То, что панель держит. Наружу — для сборки сценария."""
        return list(self._rows)

    def set_engine(self, engine) -> None:
        self._engine = engine
        self._rows.clear()
        self.list.clear()
        self._set_editors_enabled(False)

    # -- список ------------------------------------------------------------

    @property
    def _current(self) -> LightRow | None:
        index = self.list.currentRow()
        return self._rows[index] if 0 <= index < len(self._rows) else None

    def _ensure_torch(self) -> LightRow | None:
        """Фонарь создаётся при первом обращении, а не при старте: движка может
        ещё не быть, а пустой строки в списке никто не поймёт."""
        for row in self._rows:
            if row.follow_camera:
                return row

        engine_id = self._engine.light_add()
        if engine_id < 0:
            return None

        row = LightRow(engine_id, tr("Camera torch"), follow_camera=True)
        self._rows.insert(0, row)
        self._engine.light_follow_camera(engine_id, True)
        self._configure(row)
        self._rebuild_list(select=0)
        return row

    def _add_placed(self) -> None:
        engine_id = self._engine.light_add()
        if engine_id < 0:
            return

        row = LightRow(engine_id, f"{tr('Light')} {len(self._rows)}", on=True)
        _name, rgb, brightness, range_, cone, shadow = PRESETS[1]  # ключевой
        row.color = QColor(*rgb)
        row.brightness, row.range, row.cone, row.shadow = brightness, range_, cone, shadow
        self._rows.append(row)

        self._configure(row)
        self._engine.light_activate(engine_id, True)
        self._place(row)
        self._rebuild_list(select=len(self._rows) - 1)

    def _remove(self) -> None:
        row = self._current
        if row is None or row.follow_camera:
            return  # фонарь принадлежит камере, его не удаляют
        self._engine.light_remove(row.engine_id)
        self._rows.remove(row)
        self._rebuild_list(select=min(self.list.currentRow(), len(self._rows) - 1))

    def _rebuild_list(self, select: int = -1) -> None:
        self._loading = True
        self.list.clear()
        for row in self._rows:
            mark = "●" if row.on else "○"
            self.list.addItem(QListWidgetItem(f"{mark}  {row.name}"))
        self._loading = False
        if 0 <= select < len(self._rows):
            self.list.setCurrentRow(select)
        else:
            self._set_editors_enabled(False)

    def _select(self, index: int) -> None:
        if self._loading:
            return
        row = self._current
        if row is None:
            self._set_editors_enabled(False)
            return

        self._loading = True
        self.box.setTitle(row.name)
        self.on.setChecked(row.on)
        self.kind.setCurrentIndex(0 if row.spot else 1)
        self.brightness.setValue(row.brightness)
        self.range.setValue(row.range)
        self.cone.setValue(row.cone)
        self.shadow.setChecked(row.shadow)
        self._refresh_color_button(row.color)
        self._show_position(row)
        self._loading = False

        self._set_editors_enabled(True)
        self.btn_here.setEnabled(not row.follow_camera)
        self.btn_remove.setEnabled(not row.follow_camera)
        # У фонарика камеры позиция своя, её задаёт камера. Оставлять поля
        # включёнными - обещать правку, которую _push_position всё равно
        # отбросит.
        for widget in (self.pos_x, self.pos_y, self.pos_z):
            widget.setEnabled(not row.follow_camera)

    def _set_editors_enabled(self, on: bool) -> None:
        for widget in (self.on, self.kind, self.color_button, self.brightness,
                       self.range, self.cone, self.shadow, self.preset,
                       self.btn_here, self.btn_by_click,
                       self.pos_x, self.pos_y, self.pos_z):
            widget.setEnabled(on)

    # -- цвет --------------------------------------------------------------

    def _refresh_color_button(self, color: QColor | None = None) -> None:
        color = color or QColor(255, 242, 217)
        self.color_button.setText(color.name())
        self.color_button.setStyleSheet(
            f"background-color: {color.name()};"
            f"color: {'#000' if color.lightness() > 128 else '#fff'};")

    def _pick_color(self) -> None:
        row = self._current
        if row is None:
            return
        chosen = QColorDialog.getColor(row.color, self, tr("Colour"))
        if chosen.isValid():
            row.color = chosen
            self._refresh_color_button(chosen)
            self._push()

    def _apply_preset(self, index: int) -> None:
        row = self._current
        if row is None or not 0 <= index < len(PRESETS):
            return
        _name, rgb, brightness, range_, cone, shadow = PRESETS[index]

        self._loading = True
        row.color = QColor(*rgb)
        self.brightness.setValue(brightness)
        self.range.setValue(range_)
        self.cone.setValue(cone)
        self.shadow.setChecked(shadow)
        self._refresh_color_button(row.color)
        self._loading = False

        self._push()

    # -- в движок ----------------------------------------------------------

    def _configure(self, row: LightRow) -> None:
        self._engine.light_configure(
            row.engine_id, spot=row.spot,
            rgb=(row.color.redF(), row.color.greenF(), row.color.blueF()),
            brightness=row.brightness, range_=row.range, cone=row.cone, shadow=row.shadow)

    def _place(self, row: LightRow) -> None:
        # view(), а не camera_get(): последний отвечает только пока подключена
        # камера SDK, поэтому без свободного полёта источник оставался в нуле
        # координат — то есть в центре карты.
        view = self._engine.view()
        if view is None:
            return
        position, forward = view
        row.position = position
        self._engine.light_place(row.engine_id, position, forward)
        self._show_position(row)

    @property
    def place_by_click(self) -> bool:
        return self.btn_by_click.isChecked() and self._current is not None

    def place_at(self, position) -> bool:
        """Поставить выбранный источник в мировую точку из луча выбора."""
        row = self._current
        if row is None or row.follow_camera:
            return False

        # Приподнимаем над точкой попадания: луч упирается в пол, а лампа в
        # полу не светит.
        where = (position[0], position[1] + 1.0, position[2])
        view = self._engine.view()
        forward = view[1] if view else (0.0, -1.0, 0.0)
        row.position = where
        self._engine.light_place(row.engine_id, where, forward)
        self._show_position(row)
        return True

    def _push_position(self, *_args) -> None:
        if self._loading:
            return
        row = self._current
        if row is None or row.follow_camera:
            return
        where = (self.pos_x.value(), self.pos_y.value(), self.pos_z.value())
        view = self._engine.view()
        forward = view[1] if view else (0.0, -1.0, 0.0)
        row.position = where
        self._engine.light_place(row.engine_id, where, forward)

    def _show_position(self, row) -> None:
        """Показать координаты строки, не вызывая обратной записи."""
        for widget, value in zip((self.pos_x, self.pos_y, self.pos_z), row.position):
            widget.blockSignals(True)
            widget.setValue(value)
            widget.blockSignals(False)

    def _place_here(self) -> None:
        row = self._current
        if row is not None and not row.follow_camera:
            self._place(row)

    def _push(self, *_args) -> None:
        if self._loading:
            return
        row = self._current
        if row is None:
            return

        row.on = self.on.isChecked()
        row.spot = bool(self.kind.currentData())
        row.brightness = self.brightness.value()
        row.range = self.range.value()
        row.cone = self.cone.value()
        row.shadow = self.shadow.isChecked()

        self._configure(row)
        self._engine.light_activate(row.engine_id, row.on)

        item = self.list.item(self.list.currentRow())
        if item is not None:
            item.setText(f"{'●' if row.on else '○'}  {row.name}")

    # -- горячая клавиша L -------------------------------------------------

    def toggle_torch(self, on: bool) -> None:
        row = self._ensure_torch()
        if row is None:
            return
        row.on = on
        self._engine.light_activate(row.engine_id, on)
        if self._rows and self.list.count():
            self.list.item(0).setText(f"{'●' if on else '○'}  {row.name}")
        if self._current is row:
            self._loading = True
            self.on.setChecked(on)
            self._loading = False

    def retranslate(self) -> None:
        self.btn_add.setText(tr("Add light"))
        self.btn_remove.setText(tr("Remove"))
        self.btn_here.setText(tr("Place at camera"))
        self.btn_by_click.setText(tr("Place by click"))
        self.on.setText(tr("Light on"))
