"""Вкладка «Камеры»: именованные ракурсы, между которыми можно прыгать.

Устроено по образцу света и намеренно: там строка списка — это источник,
который где-то стоит и что-то светит; здесь строка — это точка съёмки. В обоих
случаях кнопка «Сюда» берёт текущее положение камеры, потому что оператор
сначала находит ракурс глазами и только потом хочет его сохранить.

Камера в движке одна: `CSdkCamera` принимает позицию, углы и FOV снаружи. Так
что «камера» в этом списке — не объект в мире, а снимок её состояния. Отсюда и
поведение: выбрать строку значит перевести единственную камеру в записанное
положение, а не переключиться на другую.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

from PyQt6.QtWidgets import (
    QDoubleSpinBox, QFormLayout, QGroupBox, QHBoxLayout, QLabel, QListWidget,
    QListWidgetItem, QPushButton, QVBoxLayout, QWidget,
)

from .i18n import tr


@dataclass
class CameraShot:
    name: str
    position: tuple[float, float, float] = (0.0, 0.0, 0.0)
    hpb: tuple[float, float, float] = (0.0, 0.0, 0.0)
    fov: float = 67.5


class CameraPanel(QWidget):
    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._shots: list[CameraShot] = []
        self._loading = False

        self.list = QListWidget()
        self.list.setMaximumHeight(170)
        self.list.currentRowChanged.connect(self._select)

        self.btn_add = QPushButton(tr("Add camera"))
        self.btn_add.setToolTip(tr("Saves the current view as a new shot"))
        self.btn_add.clicked.connect(self._add)
        self.btn_remove = QPushButton(tr("Remove"))
        self.btn_remove.clicked.connect(self._remove)

        list_row = QHBoxLayout()
        list_row.addStretch(1)
        list_row.addWidget(self.btn_add)
        list_row.addWidget(self.btn_remove)

        self.x = self._spin(-100000.0, 100000.0, 0.5)
        self.y = self._spin(-100000.0, 100000.0, 0.5)
        self.z = self._spin(-100000.0, 100000.0, 0.5)
        self.heading = self._spin(-360.0, 360.0, 1.0)
        self.pitch = self._spin(-360.0, 360.0, 1.0)
        self.bank = self._spin(-360.0, 360.0, 1.0)
        self.fov = self._spin(5.0, 170.0, 1.0)

        position_row = QHBoxLayout()
        for widget in (self.x, self.y, self.z):
            position_row.addWidget(widget)
        angles_row = QHBoxLayout()
        for widget in (self.heading, self.pitch, self.bank):
            angles_row.addWidget(widget)

        form = QFormLayout()
        form.addRow(tr("Position"), position_row)
        form.addRow(tr("H / P / B"), angles_row)
        form.addRow(tr("FOV"), self.fov)

        self.btn_here = QPushButton(tr("Grab current view"))
        self.btn_here.clicked.connect(self._grab)
        self.btn_go = QPushButton(tr("Go to"))
        self.btn_go.setToolTip(tr("Selecting a row does the same"))
        self.btn_go.clicked.connect(self._apply_current)

        button_row = QHBoxLayout()
        button_row.addWidget(self.btn_here)
        button_row.addWidget(self.btn_go)
        button_row.addStretch(1)

        self.box = QGroupBox(tr("Shot"))
        box_layout = QVBoxLayout(self.box)
        box_layout.addLayout(form)
        box_layout.addLayout(button_row)

        self.status = QLabel()
        self.status.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(self.list)
        layout.addLayout(list_row)
        layout.addWidget(self.box)
        layout.addWidget(self._note(
            tr("Angles are degrees. The engine has one camera: a row is a saved "
               "state of it, not a separate object.")))
        layout.addWidget(self.status)
        layout.addStretch(1)

        self._set_editors_enabled(False)
        for widget in (self.x, self.y, self.z, self.heading, self.pitch, self.bank, self.fov):
            widget.valueChanged.connect(self._push)

    # -- служебное ---------------------------------------------------------

    @staticmethod
    def _spin(lo: float, hi: float, step: float) -> QDoubleSpinBox:
        spin = QDoubleSpinBox()
        spin.setRange(lo, hi)
        spin.setSingleStep(step)
        spin.setDecimals(2)
        return spin

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setStyleSheet("color: palette(mid);")
        return label

    @property
    def shots(self):
        """То, что панель держит. Наружу — для сборки сценария."""
        return list(self._shots)

    def set_engine(self, engine) -> None:
        self._engine = engine

    @property
    def _current(self) -> CameraShot | None:
        index = self.list.currentRow()
        return self._shots[index] if 0 <= index < len(self._shots) else None

    def _set_editors_enabled(self, on: bool) -> None:
        for widget in (self.x, self.y, self.z, self.heading, self.pitch, self.bank,
                       self.fov, self.btn_here, self.btn_go, self.btn_remove):
            widget.setEnabled(on)

    # -- список ------------------------------------------------------------

    def _read_view(self) -> CameraShot | None:
        """Текущий ракурс. camera_get отвечает только при подключённой камере
        SDK, поэтому при её отсутствии берём view() — он есть всегда."""
        # camera_attached — свойство, а не метод: у Engine их семь, и все
        # читаются без скобок.
        got = self._engine.camera_get() if self._engine.camera_attached else None
        if got is not None:
            position, hpb, fov = got
            return CameraShot("", position, tuple(_deg(a) for a in hpb), fov)

        view = self._engine.view()
        if view is None:
            return None
        position, forward = view
        return CameraShot("", position, _hpb_from_forward(forward), 67.5)

    def _add(self) -> None:
        shot = self._read_view()
        if shot is None:
            self.status.setText(tr("needs a running level"))
            return
        shot.name = f"{tr('Camera')} {len(self._shots) + 1}"
        self._shots.append(shot)
        self._rebuild(len(self._shots) - 1)

    def _remove(self) -> None:
        index = self.list.currentRow()
        if 0 <= index < len(self._shots):
            del self._shots[index]
            self._rebuild(min(index, len(self._shots) - 1))

    def _rebuild(self, select: int = -1) -> None:
        self._loading = True
        self.list.clear()
        for shot in self._shots:
            where = "{:.0f}, {:.0f}, {:.0f}".format(*shot.position)
            self.list.addItem(QListWidgetItem(f"{shot.name}    [{where}]"))
        self._loading = False
        if 0 <= select < len(self._shots):
            self.list.setCurrentRow(select)
        else:
            self._set_editors_enabled(False)

    def _select(self, _index: int) -> None:
        shot = self._current
        self._set_editors_enabled(shot is not None)
        if shot is None:
            return

        self._loading = True
        self.box.setTitle(shot.name)
        self.x.setValue(shot.position[0])
        self.y.setValue(shot.position[1])
        self.z.setValue(shot.position[2])
        self.heading.setValue(shot.hpb[0])
        self.pitch.setValue(shot.hpb[1])
        self.bank.setValue(shot.hpb[2])
        self.fov.setValue(shot.fov)
        self._loading = False

        # Выбор строки и есть переход в ракурс: держать для этого отдельную
        # кнопку и заставлять нажимать её каждый раз — лишнее движение.
        self._apply(shot)

    # -- правка ------------------------------------------------------------

    def _push(self, *_args) -> None:
        if self._loading:
            return
        shot = self._current
        if shot is None:
            return
        shot.position = (self.x.value(), self.y.value(), self.z.value())
        shot.hpb = (self.heading.value(), self.pitch.value(), self.bank.value())
        shot.fov = self.fov.value()
        self._apply(shot)

    def _grab(self) -> None:
        shot = self._current
        current = self._read_view()
        if shot is None or current is None:
            self.status.setText(tr("needs a running level"))
            return
        shot.position, shot.hpb, shot.fov = current.position, current.hpb, current.fov
        self._rebuild(self.list.currentRow())

    def _apply_current(self) -> None:
        shot = self._current
        if shot is not None:
            self._apply(shot)

    def _apply(self, shot: CameraShot) -> None:
        # Прыжок в ракурс имеет смысл только через камеру SDK: пока она не
        # подключена, положением распоряжается игра и наша запись живёт кадр.
        if not self._engine.camera_attached and not self._engine.camera_attach():
            self.status.setText(tr("needs a running level"))
            return
        ok = self._engine.camera_set(shot.position,
                                     tuple(_rad(a) for a in shot.hpb), shot.fov)
        self.status.setText(shot.name if ok else tr("needs a running level"))

    def retranslate(self) -> None:
        self.btn_add.setText(tr("Add camera"))
        self.btn_remove.setText(tr("Remove"))
        self.btn_here.setText(tr("Grab current view"))
        self.btn_go.setText(tr("Go to"))


# Движок держит углы в радианах, человек читает градусы. Перевод живёт здесь и
# только здесь, чтобы в остальном файле не приходилось помнить, что где.


def _deg(radians: float) -> float:
    return math.degrees(radians)


def _rad(degrees: float) -> float:
    return math.radians(degrees)


def _hpb_from_forward(forward) -> tuple[float, float, float]:
    """Направление взгляда в углы. Крен из направления не восстановить — он
    там просто не закодирован, и ноль здесь не приближение, а точный ответ."""
    x, y, z = forward
    heading = math.degrees(math.atan2(x, z))
    flat = math.hypot(x, z)
    pitch = math.degrees(math.atan2(-y, flat)) if flat > 1e-6 else 0.0
    return heading, pitch, 0.0
