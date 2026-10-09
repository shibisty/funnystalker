"""Вкладка «Мир»: игровое время, скорость времени, погода.

Всё читается и ставится через C ABI, а не через `run_string`. Разница
принципиальная: Lua-путь требует загруженного уровня и живого скриптового
движка, а панель должна честно показывать «пока нечего» и на главном меню, и
после падения скриптов — иначе она врёт ровно тогда, когда на неё смотрят.

Игровые часы идут только вперёд: `change_game_time()` прибавляет интервал, а не
перематывает, потому что расписание alife назад не отыгрывается. Поэтому «до
06:00» — это прибавка, посчитанная здесь, а не установка.

net564: календарь мира (год, месяц, день) ставится в любую сторону: движок
доматывает часы вперёд до времени суток (< суток), а разницу дней кладёт в
сдвиг даты `env_date_offset` - небо, луна, звёзды и сезоны берут эту дату.
"""

from __future__ import annotations

from PyQt6.QtCore import QDate, QDateTime, QTime, QTimer
from PyQt6.QtWidgets import (
    QCheckBox, QComboBox, QDateTimeEdit, QDoubleSpinBox, QFormLayout, QGroupBox, QHBoxLayout,
    QLabel, QPushButton, QScrollArea, QSpinBox, QVBoxLayout, QWidget,
)

from .i18n import tr

# Часы, к которым чаще всего перематывают: рассвет, полдень, закат, ночь.
PRESET_HOURS = (6, 12, 19, 0)


class WorldPanel(QWidget):
    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._weather_loaded = False

        # -- время
        self.time_label = QLabel("--:--")
        self.time_label.setStyleSheet("font-size: 20px;")

        self.skip_hours = QSpinBox()
        self.skip_hours.setRange(0, 240)
        self.skip_hours.setValue(1)
        self.btn_skip = QPushButton(tr("Skip"))
        self.btn_skip.clicked.connect(self._skip)

        skip_row = QHBoxLayout()
        skip_row.addWidget(self.skip_hours)
        skip_row.addWidget(QLabel(tr("h")))
        skip_row.addWidget(self.btn_skip)
        skip_row.addStretch(1)

        self.jump_hour = QSpinBox()
        self.jump_hour.setRange(0, 23)
        self.jump_hour.setValue(6)
        # net615: минуты к часу перемотки
        self.jump_minute = QSpinBox()
        self.jump_minute.setRange(0, 59)
        self.jump_minute.setValue(0)
        self.jump_minute.setSingleStep(5)
        self.btn_jump = QPushButton(tr("Forward to"))
        self.btn_jump.clicked.connect(self._jump)

        jump_row = QHBoxLayout()
        jump_row.addWidget(self.btn_jump)
        jump_row.addWidget(self.jump_hour)
        jump_row.addWidget(QLabel(":"))
        jump_row.addWidget(self.jump_minute)
        jump_row.addStretch(1)

        preset_row = QHBoxLayout()
        for hour in PRESET_HOURS:
            btn = QPushButton(f"{hour:02d}:00")
            btn.clicked.connect(lambda _checked, h=hour: self._forward_to(h))
            preset_row.addWidget(btn)
        preset_row.addStretch(1)

        time_box = QGroupBox(tr("Game time"))
        time_layout = QVBoxLayout(time_box)
        time_layout.addWidget(self.time_label)
        time_layout.addLayout(preset_row)
        time_layout.addLayout(jump_row)
        time_layout.addLayout(skip_row)
        time_layout.addWidget(self._note(tr("The clock only moves forward.")))

        # -- календарь (net564)
        self.date_edit = QDateTimeEdit()
        self.date_edit.setCalendarPopup(True)
        self.date_edit.setDisplayFormat("dd.MM.yyyy  HH:mm")
        self.date_edit.setDateTimeRange(QDateTime(QDate(1900, 1, 1), QTime(0, 0)),
                                        QDateTime(QDate(2200, 12, 31), QTime(23, 59)))
        self._date_loaded = False
        self.btn_date_set = QPushButton(tr("Set"))
        self.btn_date_set.clicked.connect(self._set_date)
        self.btn_date_now = QPushButton(tr("Now"))
        self.btn_date_now.clicked.connect(self._load_date)
        date_row = QHBoxLayout()
        date_row.addWidget(self.date_edit, 1)
        date_row.addWidget(self.btn_date_set)
        date_row.addWidget(self.btn_date_now)
        step_row = QHBoxLayout()
        for label, kind, n in (("-1y", "y", -1), ("-1m", "m", -1), ("-1d", "d", -1),
                               ("+1d", "d", 1), ("+1m", "m", 1), ("+1y", "y", 1)):
            btn = QPushButton(label)
            btn.setMaximumWidth(48)
            btn.clicked.connect(lambda _checked, k=kind, v=n: self._step_date(k, v))
            step_row.addWidget(btn)
        step_row.addStretch(1)
        self.date_box = QGroupBox(tr("Date"))
        date_layout = QVBoxLayout(self.date_box)
        date_layout.addLayout(date_row)
        date_layout.addLayout(step_row)
        date_layout.addWidget(self._note(tr(
            "Calendar: any date, back or forward. The clock moves forward to the time of day; "
            "the date is an offset (env_date_offset).")))
        time_layout.addWidget(self.date_box)

        # -- скорость
        self.factor = QDoubleSpinBox()
        self.factor.setDecimals(3)
        self.factor.setRange(0.001, 100.0)
        self.factor.setSingleStep(0.25)
        self.factor.setValue(1.0)
        self.factor.valueChanged.connect(self._apply_factor)

        factor_row = QHBoxLayout()
        factor_row.addWidget(self.factor)
        for label, value in ((tr("Slow-mo"), 0.25), ("1x", 1.0), ("4x", 4.0)):
            btn = QPushButton(label)
            btn.clicked.connect(lambda _checked, v=value: self.factor.setValue(v))
            factor_row.addWidget(btn)
        factor_row.addStretch(1)

        speed_box = QGroupBox(tr("Time factor"))
        speed_layout = QVBoxLayout(speed_box)
        speed_layout.addLayout(factor_row)
        speed_layout.addWidget(self._note(
            tr("Scales animation and physics too, not just the clock.")))

        # -- погода
        self.weather = QComboBox()
        self.forced = QCheckBox(tr("Instantly"))
        self.forced.setChecked(True)
        self.btn_weather = QPushButton(tr("Apply"))
        self.btn_weather.clicked.connect(self._apply_weather)

        weather_row = QHBoxLayout()
        weather_row.addWidget(self.weather, 1)
        weather_row.addWidget(self.forced)
        weather_row.addWidget(self.btn_weather)

        self.rain_label = QLabel()

        weather_box = QGroupBox(tr("Weather"))
        weather_layout = QVBoxLayout(weather_box)
        weather_layout.addLayout(weather_row)
        weather_layout.addWidget(self.rain_label)
        weather_layout.addWidget(self._note(
            tr("Cycles come from this resource set, not from a fixed list.")))

        # -- net640: состояние мира (модель мира W1-W3 и поверхности DG), раз в секунду
        self.state_labels: dict[str, QLabel] = {}
        self.state_box = QGroupBox(tr("World state"))
        state_form = QFormLayout(self.state_box)
        for key, title in (("air", "Air"), ("dew", "Dew point"), ("camera", "At camera"), ("sky", "Sky"),
                           ("wind", "Wind"), ("surface", "Surfaces")):
            lbl = QLabel("-")
            lbl.setWordWrap(True)
            self.state_labels[key] = lbl
            state_form.addRow(tr(title), lbl)

        self.hint = QLabel(tr("Available once a level is running."))
        self.hint.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(time_box)
        layout.addWidget(speed_box)
        layout.addWidget(weather_box)
        layout.addWidget(self.state_box)
        layout.addWidget(self._build_fine_weather())
        layout.addWidget(self.hint)
        layout.addStretch(1)

        # Раз в секунду: часы в игре тикают медленнее реального времени, а
        # опрос каждый кадр стоил бы кадра ради надписи.
        self._timer = QTimer(self)
        self._timer.setInterval(1000)
        self._timer.timeout.connect(self.refresh)
        self._timer.start()

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setEnabled(False)
        return label

    # -- тонкая погода: живые параметры CEnvironment.CurrentEnv через SDK C ABI.
    # 24 значения; при включённом override движок держит их против дневного
    # цикла (Environment::sdk_apply_override после lerp каждый кадр).
    FINE_PARAMS = (
        ("Fog", ((0, "R", 0.0, 1.0, 0.01), (1, "G", 0.0, 1.0, 0.01), (2, "B", 0.0, 1.0, 0.01),
                 (3, "Density", 0.0, 1.0, 0.01), (4, "Distance", 0.0, 2000.0, 10.0))),
        ("Sky", ((5, "R", 0.0, 4.0, 0.02), (6, "G", 0.0, 4.0, 0.02), (7, "B", 0.0, 4.0, 0.02),
                 (8, "Rotation", 0.0, 360.0, 1.0))),
        ("Sun", ((9, "R", 0.0, 4.0, 0.02), (10, "G", 0.0, 4.0, 0.02), (11, "B", 0.0, 4.0, 0.02),
                 (12, "Dir X", -1.0, 1.0, 0.01), (13, "Dir Y", -1.0, 1.0, 0.01), (14, "Dir Z", -1.0, 1.0, 0.01))),
        ("Wind", ((15, "Speed", 0.0, 100.0, 0.5), (16, "Direction", 0.0, 360.0, 1.0))),
        ("Ambient", ((17, "R", 0.0, 2.0, 0.01), (18, "G", 0.0, 2.0, 0.01), (19, "B", 0.0, 2.0, 0.01))),
        ("Hemi", ((20, "R", 0.0, 2.0, 0.01), (21, "G", 0.0, 2.0, 0.01), (22, "B", 0.0, 2.0, 0.01))),
        ("Rain", ((23, "Density", 0.0, 1.0, 0.01),)),
    )

    def _build_fine_weather(self) -> QGroupBox:
        self._fine_spins = [None] * 24
        self._fine_updating = False
        self.fine_override = QCheckBox(tr("Fine control (override day cycle)"))
        self.fine_override.toggled.connect(self._on_fine_override)

        inner = QWidget()
        form = QVBoxLayout(inner)
        form.setContentsMargins(0, 0, 0, 0)
        for section, params in self.FINE_PARAMS:
            head = QLabel(tr(section))
            head.setStyleSheet("font-weight: bold;")
            form.addWidget(head)
            grid = QFormLayout()
            for idx, label, lo, hi, step in params:
                spin = QDoubleSpinBox()
                spin.setRange(lo, hi)
                spin.setSingleStep(step)
                spin.setDecimals(3 if step < 0.1 else 2 if step < 1 else 0)
                spin.setEnabled(False)
                spin.valueChanged.connect(self._on_fine_changed)
                self._fine_spins[idx] = spin
                grid.addRow(tr(label), spin)
            form.addLayout(grid)

        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setWidget(inner)
        scroll.setMinimumHeight(220)

        box = QGroupBox(tr("Fine weather"))
        lay = QVBoxLayout(box)
        lay.addWidget(self.fine_override)
        lay.addWidget(scroll)
        lay.addWidget(self._note(
            tr("Overrides the interpolated sky/fog/sun/wind live. Turn off to "
               "return to the weather cycle.")))
        return box

    def _fine_read_into_spins(self) -> None:
        values = self._engine.env_get()
        if not values:
            return
        self._fine_updating = True
        try:
            for i, spin in enumerate(self._fine_spins):
                if spin is not None:
                    spin.setValue(float(values[i]))
        finally:
            self._fine_updating = False

    def _on_fine_override(self, on: bool) -> None:
        self._engine.env_override(on)
        if on:
            self._fine_read_into_spins()
        for spin in self._fine_spins:
            if spin is not None:
                spin.setEnabled(on)

    def _on_fine_changed(self, _value: float = 0.0) -> None:
        if self._fine_updating or not self.fine_override.isChecked():
            return
        values = [spin.value() if spin is not None else 0.0 for spin in self._fine_spins]
        self._engine.env_set(values)

    def set_engine(self, engine) -> None:
        self._engine = engine
        self._weather_loaded = False
        self.weather.clear()

    # -- опрос -------------------------------------------------------------

    def refresh(self) -> None:
        if not self.isVisible():
            return

        # net566: один вызов в движок вместо двух - каждый ждёт конца кадра (~33 мс, «stall» в консоли SDK)
        date = self._engine.game_date()
        now = None if date is not None else self._engine.game_time()
        running = date is not None or now is not None

        for widget in (self.btn_skip, self.btn_jump, self.btn_weather, self.date_box):
            widget.setEnabled(running)

        if not running:
            self.time_label.setText("--:--")
            self.hint.setVisible(True)
            return

        self.hint.setVisible(False)
        if date is not None:
            y, mo, d, hour, minute = date
            self.time_label.setText(f"{d:02d}.{mo:02d}.{y}   {hour:02d}:{minute:02d}")
            if not self._date_loaded:
                self._load_date()
        else:
            day, hour, minute = now
            self.time_label.setText(f"{tr('day')} {day}   {hour:02d}:{minute:02d}")
        self.rain_label.setText(f"{tr('Rain')}: {self._engine.rain_factor():.2f}")
        self._refresh_state()

        # Пока override выключен, показываем живые значения окружения, чтобы
        # при включении ползунки стартовали с текущей погоды, а не с нуля.
        if hasattr(self, "fine_override") and not self.fine_override.isChecked():
            self._fine_read_into_spins()

        if not self._weather_loaded:
            names = self._engine.weather_list()
            if names:
                self.weather.addItems(names)
                self._weather_loaded = True
                current = self._engine.weather()
                index = self.weather.findText(current)
                if index >= 0:
                    self.weather.setCurrentIndex(index)

    def _refresh_state(self) -> None:
        """net640: состояние мира - температура, влажность, точка росы, ветер, мокрость/роса/иней."""
        w = self._engine.world_get() if hasattr(self._engine, "world_get") else None
        if not w:
            for lbl in self.state_labels.values():
                lbl.setText("-")
            return
        L = self.state_labels
        L["air"].setText(f"{w[1]:+.1f} °C,  {w[2]:.0f} %,  {w[13]:.1f} {tr('kPa')}")
        spread = w[1] - w[3]
        L["dew"].setText(f"{w[3]:+.1f} °C  ({tr('spread')} {spread:.1f} °C)")
        L["camera"].setText(f"{w[11]:+.1f} °C,  {w[12]:.0f} %,  {tr('outdoor')} {w[14]:.2f}")
        L["sky"].setText(f"{tr('day')} {w[4]:.2f},  {tr('Rain')} {w[5]:.2f},  {tr('fog')} {w[6]:.2f}")
        L["wind"].setText(f"{w[7]:.1f} {tr('m/s')} ({tr('mean')} {w[8]:.1f}),  {w[9]:.0f}°,  {tr('gust')} {w[10]:+.2f}")
        if w[15] > 0.5:
            L["surface"].setText(f"{tr('wet')} {w[16]:.2f},  {tr('puddles')} {w[17]:.2f},  "
                                 f"{tr('dew')} {w[18]:.2f},  {tr('frost')} {w[19]:.2f}")
        else:
            L["surface"].setText(tr("DG renderer only"))

    # -- действия ----------------------------------------------------------

    def _skip(self) -> None:
        self._engine.add_game_time(hours=self.skip_hours.value())
        self.refresh()

    def _jump(self) -> None:
        self._forward_to(self.jump_hour.value(), self.jump_minute.value())

    def _forward_to(self, target_hour: int, target_minute: int = 0) -> None:
        now = self._engine.game_time()
        if now is None:
            return
        _day, hour, minute = now
        # Ближайшее наступление этого часа: сегодня, если ещё не прошёл, иначе
        # завтра. Минуты вычитаются, чтобы попасть ровно в HH:MM (net615: минуты цели).
        minutes = ((target_hour * 60 + target_minute) - (hour * 60 + minute)) % (24 * 60)
        if minutes <= 0:
            minutes += 24 * 60
        self._engine.add_game_time(hours=minutes // 60, minutes=minutes % 60)
        self.refresh()

    # -- календарь (net564) -------------------------------------------------

    def _load_date(self) -> None:
        date = self._engine.game_date()
        if date is None:
            return
        y, mo, d, h, mi = date
        self.date_edit.setDateTime(QDateTime(QDate(y, mo, d), QTime(h, mi)))
        self._date_loaded = True

    def _step_date(self, kind: str, n: int) -> None:
        # шаг от живой даты: время в пиккере устарело, а меньшее время суток = перемотка почти на сутки
        self._load_date()
        dt = self.date_edit.dateTime()
        if kind == "y":
            dt = dt.addYears(n)
        elif kind == "m":
            dt = dt.addMonths(n)
        else:
            dt = dt.addDays(n)
        self.date_edit.setDateTime(dt)
        self._set_date()

    def _set_date(self) -> None:
        dt = self.date_edit.dateTime()
        d, t = dt.date(), dt.time()
        self._engine.set_game_date(d.year(), d.month(), d.day(), t.hour(), t.minute())
        self.refresh()

    def _apply_factor(self, value: float) -> None:
        self._engine.set_time_factor(value)

    def _apply_weather(self) -> None:
        name = self.weather.currentText()
        if name:
            self._engine.set_weather(name, self.forced.isChecked())

    def retranslate(self) -> None:
        self.btn_skip.setText(tr("Skip"))
        self.btn_date_set.setText(tr("Set"))
        self.btn_date_now.setText(tr("Now"))
        self.date_box.setTitle(tr("Date"))
        self.btn_jump.setText(tr("Forward to"))
        self.btn_weather.setText(tr("Apply"))
        self.forced.setText(tr("Instantly"))
        self.hint.setText(tr("Available once a level is running."))
        self.state_box.setTitle(tr("World state"))
