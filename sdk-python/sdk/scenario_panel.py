"""Вкладка «Сценарий»: собрать постановку из движка, сохранить, воспроизвести.

Стоит первой в нижней панели, раньше консоли и шагов: именно здесь идёт работа,
а лог смотрят, когда что-то пошло не так.

Воспроизведение делает две разные вещи, и их важно не путать.

«Собрать» — восстанавливает постановку: уровень, свет, людей на местах со
снаряжением. Это медленно (уровень грузится) и делается один раз.

«Играть» — гонит время по дорожке и переключает камеры. Быстро, повторяемо,
и именно это записывают. Собрать нужно один раз, играть — сколько угодно.
"""

from __future__ import annotations

import math
from pathlib import Path

from PyQt6.QtCore import QElapsedTimer, QTimer, pyqtSignal
from PyQt6.QtWidgets import (
    QComboBox, QDoubleSpinBox, QHBoxLayout, QInputDialog, QLabel, QMessageBox,
    QPushButton, QScrollArea, QVBoxLayout, QWidget,
)

from . import scenario as model
from .i18n import tr
from .timeline import Timeline


class ScenarioPanel(QWidget):
    # Попросили собрать постановку — окно знает, как это сделать.
    build_requested = pyqtSignal(object)
    status = pyqtSignal(str)

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._project = None
        self.scenario = model.Scenario()

        # -- файл
        self.names = QComboBox()
        self.names.setMinimumWidth(160)
        self.btn_load = QPushButton(tr("Load"))
        self.btn_load.clicked.connect(self._load)
        self.btn_save = QPushButton(tr("Save"))
        self.btn_save.clicked.connect(self._save)
        self.btn_new = QPushButton(tr("New"))
        self.btn_new.clicked.connect(self._new)

        file_row = QHBoxLayout()
        file_row.addWidget(QLabel(tr("Scenario")))
        file_row.addWidget(self.names, 1)
        for button in (self.btn_load, self.btn_save, self.btn_new):
            file_row.addWidget(button)

        # -- состав
        self.btn_grab = QPushButton(tr("Grab the scene"))
        self.btn_grab.setToolTip(
            tr("Writes down the level, the lights, the cameras and everyone staged"))
        self.btn_grab.clicked.connect(self._grab)
        self.btn_build = QPushButton(tr("Rebuild the scene"))
        self.btn_build.setToolTip(tr("Puts everything back the way it was written down"))
        self.btn_build.clicked.connect(lambda: self.build_requested.emit(self.scenario))

        self.summary = QLabel()
        self.summary.setWordWrap(True)
        self.summary.setStyleSheet("color: palette(mid);")

        scene_row = QHBoxLayout()
        scene_row.addWidget(self.btn_grab)
        scene_row.addWidget(self.btn_build)
        scene_row.addStretch(1)

        # -- дорожка
        self.camera_choice = QComboBox()
        self.btn_add_clip = QPushButton(tr("Add a shot"))
        self.btn_add_clip.clicked.connect(self._add_clip)
        self.btn_drop_clip = QPushButton(tr("Remove the shot"))
        self.btn_drop_clip.clicked.connect(self._drop_clip)

        self.length = QDoubleSpinBox()
        self.length.setRange(0.2, 600.0)
        self.length.setSingleStep(0.5)
        self.length.setValue(3.0)
        self.length.setSuffix(" s")
        self.length.valueChanged.connect(self._length_changed)

        clip_row = QHBoxLayout()
        clip_row.addWidget(self.camera_choice, 1)
        clip_row.addWidget(self.btn_add_clip)
        clip_row.addWidget(self.btn_drop_clip)
        clip_row.addWidget(QLabel(tr("Length")))
        clip_row.addWidget(self.length)

        self.timeline = Timeline()
        self.timeline.changed.connect(self._on_timeline_changed)
        self.timeline.seeked.connect(self._seek)
        self.timeline.clip_selected.connect(self._on_clip_selected)

        scroll = QScrollArea()
        scroll.setWidget(self.timeline)
        scroll.setWidgetResizable(False)
        scroll.setFixedHeight(self.timeline.minimumHeight() + 18)

        # -- проигрывание
        self.btn_play = QPushButton(tr("Play"))
        self.btn_play.setCheckable(True)
        self.btn_play.toggled.connect(self._toggle_play)
        self.btn_rewind = QPushButton(tr("To the start"))
        self.btn_rewind.clicked.connect(lambda: self._seek(0.0))
        self.clock = QLabel("0.0 / 0.0 s")

        play_row = QHBoxLayout()
        play_row.addWidget(self.btn_play)
        play_row.addWidget(self.btn_rewind)
        play_row.addWidget(self.clock)
        play_row.addStretch(1)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(6, 6, 6, 6)
        layout.addLayout(file_row)
        layout.addLayout(scene_row)
        layout.addWidget(self.summary)
        layout.addLayout(clip_row)
        layout.addWidget(scroll)
        layout.addLayout(play_row)

        # Часы проигрывания — реальные, а не «плюс интервал таймера»: таймер
        # Qt опаздывает под нагрузкой, и склад секунд уехал бы уже к третьей.
        self._elapsed = QElapsedTimer()
        self._offset = 0.0
        self._tick = QTimer(self)
        self._tick.setInterval(16)
        self._tick.timeout.connect(self._on_tick)
        self._shown: str | None = None

        self._refresh()

    # -- служебное ---------------------------------------------------------

    def set_engine(self, engine) -> None:
        self._engine = engine

    def set_project(self, project) -> None:
        self._project = project
        self._refresh_names()

    def _refresh_names(self) -> None:
        self.names.clear()
        if self._project is not None:
            self.names.addItems(model.list_names(self._project.path))
        enabled = self.names.count() > 0
        self.btn_load.setEnabled(enabled)

    def _refresh(self) -> None:
        s = self.scenario
        self.summary.setText(
            f"{s.name}   ·   {tr('level')}: {s.level or '—'}   ·   "
            f"{tr('cast')}: {len(s.cast)}   ·   {tr('lights')}: {len(s.lights)}   ·   "
            f"{tr('cameras')}: {len(s.cameras)}   ·   {tr('shots')}: {len(s.clips)}")

        current = self.camera_choice.currentText()
        self.camera_choice.clear()
        self.camera_choice.addItems([c.name for c in s.cameras])
        self.camera_choice.setCurrentText(current)

        self.timeline.set_clips(s.clips)
        self._update_clock()

    def _update_clock(self) -> None:
        self.clock.setText(f"{self.timeline.playhead:.1f} / {self.scenario.duration:.1f} s")

    # -- файл --------------------------------------------------------------

    def _new(self) -> None:
        name, ok = QInputDialog.getText(self, tr("New"), f"{tr('Scenario name')}:")
        name = name.strip()
        if not ok or not name:
            return
        if Path(name).name != name:
            QMessageBox.warning(self, tr("New"), tr("The name must not contain a path"))
            return
        self.scenario = model.Scenario(name=name)
        self._refresh()
        self.status.emit(name)

    def _save(self) -> None:
        if self._project is None:
            return
        path = model.save(self._project.path, self.scenario)
        self._refresh_names()
        self.names.setCurrentText(self.scenario.name)
        self.status.emit(f"{tr('saved')}: {path}")

    def _load(self) -> None:
        name = self.names.currentText()
        if self._project is None or not name:
            return
        loaded = model.load(self._project.path, name)
        if loaded is None:
            self.status.emit(f"{name}: {tr('could not open')}")
            return
        self.scenario = loaded
        self._refresh()
        self.status.emit(f"{tr('loaded')}: {name}")

    # -- сбор из движка ----------------------------------------------------

    def grab(self, level: str, cameras, lights, cast) -> None:
        """Наполнить сценарий тем, что окно собрало из движка и панелей.

        Данные приходят снаружи, а не берутся здесь: свет знает панель света,
        камеры — панель камер, состав — панель постановки. Тянуть их через
        сценарий значило бы связать всё со всем.
        """
        s = self.scenario
        s.level = level or s.level
        s.cameras = list(cameras)
        s.lights = list(lights)
        s.cast = list(cast)

        # Отрезки на несуществующие камеры выкидываем: пересобранная сцена не
        # должна ссылаться на то, чего в ней нет.
        names = {c.name for c in s.cameras}
        s.clips = [c for c in s.clips if c.camera in names]
        self._refresh()

    def _grab(self) -> None:
        # Само наполнение делает окно — у него есть доступ ко всем панелям.
        self.build_requested.emit(None)

    # -- дорожка -----------------------------------------------------------

    def _add_clip(self) -> None:
        name = self.camera_choice.currentText()
        if not name:
            self.status.emit(tr("add a camera first"))
            return
        # Новый отрезок встаёт в конец: так собирают последовательность, а
        # двигать его потом можно мышью.
        self.scenario.clips.append(
            model.Clip(name, self.scenario.duration, self.length.value()))
        self._refresh()

    def _drop_clip(self) -> None:
        index = self.timeline.selected
        if 0 <= index < len(self.scenario.clips):
            del self.scenario.clips[index]
            self._refresh()

    def _on_clip_selected(self, index: int) -> None:
        if 0 <= index < len(self.scenario.clips):
            clip = self.scenario.clips[index]
            self.length.blockSignals(True)
            self.length.setValue(clip.length)
            self.length.blockSignals(False)
            self.camera_choice.setCurrentText(clip.camera)

    def _length_changed(self, value: float) -> None:
        index = self.timeline.selected
        if 0 <= index < len(self.scenario.clips):
            self.scenario.clips[index].length = value
            self.timeline.update()
            self._update_clock()

    def _on_timeline_changed(self) -> None:
        self._update_clock()

    # -- проигрывание ------------------------------------------------------

    def _seek(self, moment: float) -> None:
        self._offset = moment
        self._elapsed.restart()
        self.timeline.set_playhead(moment)
        self._shown = None      # заставить показать камеру этого момента
        self._apply_camera(moment)
        self._update_clock()

    def _toggle_play(self, on: bool) -> None:
        if on:
            if not self.scenario.clips:
                self.btn_play.setChecked(False)
                self.status.emit(tr("nothing on the timeline yet"))
                return
            self._offset = self.timeline.playhead
            self._elapsed.restart()
            self._tick.start()
        else:
            self._tick.stop()
        self.btn_play.setText(tr("Pause") if on else tr("Play"))

    def _on_tick(self) -> None:
        moment = self._offset + self._elapsed.elapsed() / 1000.0
        if moment >= self.scenario.duration:
            moment = self.scenario.duration
            self.btn_play.setChecked(False)

        self.timeline.set_playhead(moment)
        self._apply_camera(moment)
        self._update_clock()

    def _apply_camera(self, moment: float) -> None:
        camera = self.scenario.camera_at(moment)
        if camera is None or camera.name == self._shown:
            return
        self._shown = camera.name

        # Ставим только на смене камеры, а не каждый кадр: между сменами
        # положение не меняется, а лишний вызов через границу DLL стоит дороже
        # проверки имени.
        if not self._engine.camera_attached and not self._engine.camera_attach():
            return
        self._engine.camera_set(camera.position,
                                tuple(math.radians(a) for a in camera.hpb), camera.fov)

    def retranslate(self) -> None:
        self.btn_load.setText(tr("Load"))
        self.btn_save.setText(tr("Save"))
        self.btn_new.setText(tr("New"))
        self.btn_grab.setText(tr("Grab the scene"))
        self.btn_build.setText(tr("Rebuild the scene"))
        self.btn_add_clip.setText(tr("Add a shot"))
        self.btn_drop_clip.setText(tr("Remove the shot"))
        self.btn_rewind.setText(tr("To the start"))
        self.btn_play.setText(tr("Pause") if self.btn_play.isChecked() else tr("Play"))
        self._refresh()
