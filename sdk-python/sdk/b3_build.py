"""Данные рендера B3 из SDK: xrAssetsBuild собирает и сверяет textures.b3, level.b3 и meshes.b3.

net393 (B3.6, doc/assets_plan.md). Процесс запускается через QProcess: движок во вьюпорте продолжает
получать кадры, вывод идёт в консоль построчно с префиксом [b3]. Две команды:

* «Собрать» — ``xrAssetsBuild -report -all <gamedata>``: текстуры, все уровни, модели и отчёты рядом
  с ними (textures_b3_report.html, level_b3_trees.html, meshes_b3_report.html);
* «Проверить» — ``xrAssetsBuild -check <gamedata>``: ничего не пишет, перечисляет устаревшее.

level.b3 движок читает при загрузке уровня, поэтому после сборки уровень нужно загрузить заново.
"""

from __future__ import annotations

import time
from pathlib import Path
from typing import Callable

from PyQt6.QtCore import QObject, QProcess

from sdk.i18n import tr

EXE_NAME = "xrAssetsBuild.exe"


class B3Build(QObject):
    """Один запуск xrAssetsBuild за раз; вывод - в append (строка консоли)."""

    def __init__(self, parent: QObject, append: Callable[[str], None]) -> None:
        super().__init__(parent)
        self._append = append
        self._proc: QProcess | None = None
        self._buffer = b""
        self._mode = ""
        self._started = 0.0

    def running(self) -> bool:
        return self._proc is not None and self._proc.state() != QProcess.ProcessState.NotRunning

    def start(self, bin_dir: Path, gamedata: Path, mode: str) -> None:
        """mode: "build" или "check"."""
        if self.running():
            self._append(f"[b3] {tr('already running')}")
            return
        exe = bin_dir / EXE_NAME
        if not exe.exists():
            self._append(f"[b3] {tr('not found')}: {exe}")
            return
        args = ["-check", str(gamedata)] if mode == "check" else ["-report", "-all", str(gamedata)]
        self._mode = mode
        self._buffer = b""
        self._started = time.monotonic()
        self._proc = QProcess(self)
        self._proc.setProcessChannelMode(QProcess.ProcessChannelMode.MergedChannels)
        self._proc.setWorkingDirectory(str(bin_dir))
        self._proc.readyReadStandardOutput.connect(self._read)
        self._proc.finished.connect(self._finished)
        self._proc.errorOccurred.connect(self._error)
        self._append(f"[b3] {EXE_NAME} {' '.join(args)}")
        self._proc.start(str(exe), args)

    @staticmethod
    def _decode(line: bytes) -> str:
        # Сообщения инструмента - ASCII, пути Windows - в кодовой странице ANSI.
        try:
            return line.decode("utf-8")
        except UnicodeDecodeError:
            return line.decode("cp1251", errors="replace")

    def _read(self) -> None:
        if self._proc is None:
            return
        self._buffer += bytes(self._proc.readAllStandardOutput())
        *lines, self._buffer = self._buffer.split(b"\n")
        for line in lines:
            text = self._decode(line.rstrip(b"\r"))
            if text.strip():
                self._append(f"[b3] {text}")

    def _finished(self, code: int, _status: QProcess.ExitStatus) -> None:
        self._read()
        if self._buffer.strip():
            self._append(f"[b3] {self._decode(self._buffer.rstrip())}")
        self._buffer = b""
        seconds = time.monotonic() - self._started
        if code == 0:
            self._append(f"[b3] {tr('done')}, {seconds:.1f} s")
            if self._mode == "build":
                self._append(f"[b3] {tr('level.b3 is read when a level loads - reload the level to use it')}")
        else:
            self._append(f"[b3] ! {tr('finished with errors or stale data')} ({code}), {seconds:.1f} s")

    def _error(self, error: QProcess.ProcessError) -> None:
        if error == QProcess.ProcessError.FailedToStart:
            self._append(f"[b3] ! {tr('failed to start')}: {EXE_NAME}")
