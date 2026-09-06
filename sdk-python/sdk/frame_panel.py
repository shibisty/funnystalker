"""Панель «Кадр движка»: разбивка времени кадра по подсистемам.

Числа берутся из тех же таймеров, что рисует оверлей `rs_stats` (Device,
Render, Sheduler, TaskManager, Level, Physics, Sound, Input), но без оверлея:
пока панель видна, движку выставлен внешний сбор статистики, и он раз в кадр
собирает строки в текст (`CStats::Collect`). Панель опрашивает их 4 раза в
секунду и показывает как есть — формат строк тот, к которому привыкли по
оверлею, плюс подсветка предупреждений (`! …`).

Это первая ступень шага 3 (xrJobs): прежде чем раскладывать работу по
воркерам, нужно видеть, где кадр проводит время.
"""

from __future__ import annotations

import time
from pathlib import Path

from PyQt6.QtCore import Qt, QTimer
from PyQt6.QtGui import QFont, QTextCharFormat, QColor, QTextCursor
from PyQt6.QtWidgets import (
    QCheckBox, QHBoxLayout, QLabel, QPlainTextEdit, QPushButton, QVBoxLayout, QWidget,
)

from .i18n import tr


class FramePanel(QWidget):
    POLL_MS = 250

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._enabled = False
        self._frozen = False
        self._last_frame = 0
        self._capture: list[tuple[float, str]] | None = None
        # Where "Capture" writes; the host points this at the engine log folder
        # so the profile lands next to openxray_*.log.
        self.save_dir: Path | None = None

        self.text = QPlainTextEdit()
        self.text.setReadOnly(True)
        mono = QFont("Consolas")
        mono.setStyleHint(QFont.StyleHint.Monospace)
        mono.setPointSize(9)
        self.text.setFont(mono)
        self.text.setLineWrapMode(QPlainTextEdit.LineWrapMode.NoWrap)

        self.chk_freeze = QCheckBox()
        self.chk_freeze.toggled.connect(self._set_frozen)
        self.btn_capture = QPushButton()
        self.btn_capture.clicked.connect(self._toggle_capture)
        self.status = QLabel()

        top = QHBoxLayout()
        top.addWidget(self.chk_freeze)
        top.addWidget(self.btn_capture)
        top.addStretch(1)
        top.addWidget(self.status)

        lay = QVBoxLayout(self)
        lay.setContentsMargins(4, 4, 4, 4)
        lay.addLayout(top)
        lay.addWidget(self.text, 1)

        self.timer = QTimer(self)
        self.timer.setInterval(self.POLL_MS)
        self.timer.timeout.connect(self._poll)
        self.retranslate()

    # -- engine -----------------------------------------------------------

    def set_engine(self, engine) -> None:
        self._engine = engine
        if self._enabled:
            self._engine.profile_enable(True)

    def set_active(self, on: bool) -> None:
        """Called by the host when the dock is shown/hidden: gather only while visible."""
        if on == self._enabled:
            return
        self._enabled = on
        try:
            self._engine.profile_enable(on)
        except Exception:
            pass
        if on:
            self.timer.start()
        else:
            self.timer.stop()

    def showEvent(self, event):  # noqa: N802
        super().showEvent(event)
        self.set_active(True)

    def hideEvent(self, event):  # noqa: N802
        super().hideEvent(event)
        self.set_active(False)

    # -- polling ----------------------------------------------------------

    def _poll(self) -> None:
        try:
            frame, body = self._engine.frame_profile()
        except Exception:
            return
        if not body:
            self.status.setText(tr("no statistics yet - is the engine running?"))
            return
        if self._capture is not None:
            self._capture.append((time.perf_counter(), body))
            self.status.setText(tr("capturing… {n} frames").format(n=len(self._capture)))
        elif frame != self._last_frame:
            self.status.setText(tr("frame {n}").format(n=frame))
        self._last_frame = frame
        if self._frozen:
            return
        self._render(body)

    def _render(self, body: str) -> None:
        scroll = self.text.verticalScrollBar().value()
        self.text.setPlainText(body)
        # warnings from the performance alert come prefixed with "! "
        warn = QTextCharFormat()
        warn.setForeground(QColor("#b91c1c"))
        warn.setFontWeight(QFont.Weight.Bold)
        cur = self.text.textCursor()
        for i, line in enumerate(body.split("\n")):
            if line.startswith("! "):
                cur.movePosition(QTextCursor.MoveOperation.Start)
                cur.movePosition(QTextCursor.MoveOperation.Down, QTextCursor.MoveMode.MoveAnchor, i)
                cur.movePosition(QTextCursor.MoveOperation.EndOfLine, QTextCursor.MoveMode.KeepAnchor)
                cur.mergeCharFormat(warn)
        self.text.verticalScrollBar().setValue(scroll)

    def _set_frozen(self, on: bool) -> None:
        self._frozen = on

    # -- capture ----------------------------------------------------------

    def _toggle_capture(self) -> None:
        if self._capture is None:
            self._capture = []
            self.btn_capture.setText(tr("Stop and save"))
            return
        samples, self._capture = self._capture, None
        self.btn_capture.setText(tr("Capture"))
        if not samples:
            return
        out = (self.save_dir or Path.home()) / "xray_frame_profile.txt"
        try:
            with out.open("w", encoding="utf-8") as f:
                t0 = samples[0][0]
                for t, body in samples:
                    f.write(f"### t={t - t0:.3f}s\n{body}\n")
            self.status.setText(tr("saved {n} samples to {path}").format(n=len(samples), path=str(out)))
        except OSError as exc:
            self.status.setText(f"{tr('save failed')}: {exc}")

    def retranslate(self) -> None:
        self.chk_freeze.setText(tr("Freeze"))
        self.btn_capture.setText(tr("Stop and save") if self._capture is not None else tr("Capture"))
        self.text.setPlaceholderText(tr("Engine frame statistics appear here while the panel is visible"))
