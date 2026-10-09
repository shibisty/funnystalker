"""Вкладка «Профиль Lua»: измерение до оптимизации.

Профайлер уже есть в движке — `CScriptProfiler`, два режима и восемь консольных
команд. Сюда не пришлось добавлять ни строчки C++: панель дёргает те же
команды, а отчёт ловит из лога, который и так тянет консольная панель. Строки
отчёта идут через `Msg()` с префиксом `[P]` и имеют жёсткий формат, поэтому
разбираются регулярным выражением, а не парсингом файла — формат сохранения на
диск другой, и завязываться на него незачем.

Два режима меряют разное, и путать их дорого:

* **хуковый** считает каждый вызов через `lua_sethook`. Даёт точные счётчики
  вызовов и среднее время, но сам заметно тормозит игру — числа сравнимы между
  собой, но не с реальным кадром;
* **сэмплирующий** снимает стек по таймеру родным `luaJIT_profile_*`. Почти
  ничего не стоит и показывает, где время проводится на самом деле, но счётчика
  вызовов у него нет.

Порядок обычно такой: сэмплирующим найти горячее место, хуковым понять,
дорогая это функция или просто часто вызываемая.
"""

from __future__ import annotations

import re
from dataclasses import dataclass

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import (
    QComboBox, QGroupBox, QHBoxLayout, QHeaderView, QLabel, QPushButton,
    QSpinBox, QTableWidget, QTableWidgetItem, QVBoxLayout, QWidget,
)

from .i18n import tr

# [P] [  0]  1234.567 ms 12.34%     0.123 ms |    100500 | trace
HOOK_LINE = re.compile(
    r"\[P\]\s*\[\s*(\d+)\]\s*([\d.]+)\s*ms\s*([\d.]+)%\s*([\d.]+)\s*ms\s*\|\s*(\d+)\s*\|\s*(.*)")

# [P] [  0]     1234  12.34% | trace
SAMPLING_LINE = re.compile(r"\[P\]\s*\[\s*(\d+)\]\s*(\d+)\s*([\d.]+)%\s*\|\s*(.*)")

HEADER_LINE = re.compile(r"\[P\].*(Hook|Sampling) profiler report")


@dataclass
class Entry:
    trace: str
    share: float
    total_ms: float = 0.0
    avg_ms: float = 0.0
    calls: int = 0
    samples: int = 0


class ProfilerPanel(QWidget):
    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._entries: list[Entry] = []
        self._mode = "hook"
        self._collecting = False

        self.mode = QComboBox()
        self.mode.addItem(tr("Sampling (cheap, shows where time goes)"), "sampling")
        self.mode.addItem(tr("Hook (exact call counts, slows the game)"), "hook")

        self.interval = QSpinBox()
        self.interval.setRange(1, 1000)
        self.interval.setValue(10)
        self.interval.setSuffix(" " + tr("ms"))
        self.interval.setToolTip(tr("Sampling interval"))

        self.btn_start = QPushButton(tr("Start"))
        self.btn_start.clicked.connect(self._start)
        self.btn_stop = QPushButton(tr("Stop"))
        self.btn_stop.clicked.connect(self._stop)
        self.btn_reset = QPushButton(tr("Reset"))
        self.btn_reset.clicked.connect(lambda: self._engine.console("lua_profiler_reset"))

        run_row = QHBoxLayout()
        run_row.addWidget(self.mode, 1)
        run_row.addWidget(self.interval)
        run_row.addWidget(self.btn_start)
        run_row.addWidget(self.btn_stop)
        run_row.addWidget(self.btn_reset)

        self.limit = QSpinBox()
        self.limit.setRange(1, 1000)
        self.limit.setValue(60)
        self.btn_report = QPushButton(tr("Report"))
        self.btn_report.clicked.connect(self._report)
        self.btn_save = QPushButton(tr("Save to logs"))
        self.btn_save.clicked.connect(lambda: self._engine.console("lua_profiler_save"))

        report_row = QHBoxLayout()
        report_row.addWidget(QLabel(tr("Top")))
        report_row.addWidget(self.limit)
        report_row.addWidget(self.btn_report)
        report_row.addWidget(self.btn_save)
        report_row.addStretch(1)

        controls = QGroupBox(tr("Measurement"))
        controls_layout = QVBoxLayout(controls)
        controls_layout.addLayout(run_row)
        controls_layout.addLayout(report_row)
        controls_layout.addWidget(self._note(
            tr("Hook numbers compare with each other, not with a real frame - "
               "the hook itself costs more than most of what it measures.")))

        self.table = QTableWidget(0, 5)
        self.table.setHorizontalHeaderLabels(
            [tr("share"), tr("total"), tr("avg"), tr("calls"), tr("where")])
        self.table.horizontalHeader().setSectionResizeMode(4, QHeaderView.ResizeMode.Stretch)
        self.table.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
        self.table.setAlternatingRowColors(True)

        self.status = QLabel(tr("Not running."))
        self.status.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(controls)
        layout.addWidget(self.table, 1)
        layout.addWidget(self.status)

        self._sync_interval()
        self.mode.currentIndexChanged.connect(self._sync_interval)

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setEnabled(False)
        return label

    def set_engine(self, engine) -> None:
        self._engine = engine
        self._entries.clear()
        self.table.setRowCount(0)
        self._collecting = False
        self.status.setText(tr("Not running."))

    def _sync_interval(self) -> None:
        self.interval.setEnabled(self.mode.currentData() == "sampling")

    # -- управление --------------------------------------------------------

    def _start(self) -> None:
        self._mode = self.mode.currentData()
        if self._mode == "sampling":
            self._engine.console(f"lua_profiler_start_sampling_mode {self.interval.value()}")
        else:
            self._engine.console("lua_profiler_start_hook_mode")
        self._engine.console("lua_profiler_status")
        self.status.setText(tr("Running. Play the scene, then ask for a report."))

    def _stop(self) -> None:
        self._engine.console("lua_profiler_stop")
        self.status.setText(tr("Stopped. The data is kept until reset."))

    def _report(self) -> None:
        # Таблица собирается из строк лога: движок печатает отчёт через Msg(),
        # а консольная панель этот лог и так читает. Своего файлового парсера
        # тут нет намеренно — формат сохранения на диск другой.
        self._entries.clear()
        self.table.setRowCount(0)
        self._collecting = True
        self._engine.console(f"lua_profiler_log {self.limit.value()}")

    # -- разбор лога -------------------------------------------------------

    def on_log_line(self, line: str) -> None:
        """Подключается к LogTail. Ловит только собственные строки отчёта."""
        if not self._collecting or "[P]" not in line:
            return

        header = HEADER_LINE.search(line)
        if header:
            self._mode = header.group(1).lower()
            self._apply_headers()
            return

        match = HOOK_LINE.search(line)
        if match:
            _idx, total, share, avg, calls, trace = match.groups()
            self._add(Entry(trace.strip(), float(share), float(total), float(avg), int(calls)))
            return

        match = SAMPLING_LINE.search(line)
        if match:
            _idx, samples, share, trace = match.groups()
            self._add(Entry(trace.strip(), float(share), samples=int(samples)))

    def _apply_headers(self) -> None:
        if self._mode == "sampling":
            labels = [tr("share"), "", "", tr("samples"), tr("where")]
        else:
            labels = [tr("share"), tr("total"), tr("avg"), tr("calls"), tr("where")]
        self.table.setHorizontalHeaderLabels(labels)

    def _add(self, entry: Entry) -> None:
        self._entries.append(entry)
        row = self.table.rowCount()
        self.table.insertRow(row)

        if self._mode == "sampling":
            cells = [f"{entry.share:.2f}%", "", "", str(entry.samples), entry.trace]
        else:
            cells = [f"{entry.share:.2f}%", f"{entry.total_ms:.1f} ms",
                     f"{entry.avg_ms:.3f} ms", str(entry.calls), entry.trace]

        for column, text in enumerate(cells):
            item = QTableWidgetItem(text)
            if column < 4:
                item.setTextAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
            self.table.setItem(row, column, item)

        for column in range(4):
            self.table.resizeColumnToContents(column)
        self.status.setText(f"{len(self._entries)} {tr('entries')}")

    def retranslate(self) -> None:
        self.btn_start.setText(tr("Start"))
        self.btn_stop.setText(tr("Stop"))
        self.btn_reset.setText(tr("Reset"))
        self.btn_report.setText(tr("Report"))
        self.btn_save.setText(tr("Save to logs"))
        self._apply_headers()
