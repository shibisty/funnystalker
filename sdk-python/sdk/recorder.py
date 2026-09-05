"""Log tailing, step recording/replay, and video capture."""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

from PyQt6.QtCore import QObject, QTimer, pyqtSignal


class LogTail(QObject):
    """Follows the engine log and emits whatever was appended.

    Polled rather than watched: the engine writes through its own buffered
    writer, so file-change notifications arrive in bursts anyway, and a 250 ms
    poll costs nothing next to a frame.
    """

    line = pyqtSignal(str)

    def __init__(self, path: Path, parent=None) -> None:
        super().__init__(parent)
        self._path = Path(path)
        self._offset = 0
        self._timer = QTimer(self)
        self._timer.setInterval(250)
        self._timer.timeout.connect(self._poll)

    def set_path(self, path: Path) -> None:
        self._path = Path(path)
        self._offset = 0

    def start(self, from_beginning: bool = False) -> None:
        if not from_beginning and self._path.exists():
            self._offset = self._path.stat().st_size
        self._timer.start()

    def stop(self) -> None:
        self._timer.stop()

    def is_running(self) -> bool:
        return self._timer.isActive()

    def _poll(self) -> None:
        try:
            size = self._path.stat().st_size
        except OSError:
            return

        if size < self._offset:  # log was truncated - a new engine run
            self._offset = 0
        if size == self._offset:
            return

        try:
            with self._path.open("r", encoding="utf-8", errors="replace") as f:
                f.seek(self._offset)
                chunk = f.read()
                self._offset = f.tell()
        except OSError:
            return

        for raw in chunk.splitlines():
            if raw.strip():
                self.line.emit(raw.rstrip())


@dataclass
class Step:
    t: float          # seconds since recording started
    kind: str         # key | text | motion | button | wheel
    args: tuple

    def describe(self) -> str:
        return f"{self.t:7.2f}s  {self.kind:<7} {self.args}"


@dataclass
class Recording:
    steps: list[Step] = field(default_factory=list)
    start_position: tuple[float, float, float] | None = None
    start_heading: float = 0.0

    @property
    def duration(self) -> float:
        return self.steps[-1].t if self.steps else 0.0

    def to_json(self) -> str:
        return json.dumps({
            "start_position": self.start_position,
            "start_heading": self.start_heading,
            "steps": [{"t": s.t, "kind": s.kind, "args": list(s.args)} for s in self.steps],
        }, indent=1)

    @classmethod
    def from_json(cls, text: str) -> "Recording":
        data = json.loads(text)
        rec = cls()
        pos = data.get("start_position")
        rec.start_position = tuple(pos) if pos else None
        rec.start_heading = float(data.get("start_heading", 0.0))
        rec.steps = [Step(float(s["t"]), s["kind"], tuple(s["args"])) for s in data.get("steps", [])]
        return rec


class StepRecorder(QObject):
    """Records the input the host feeds the engine, and plays it back.

    Replay is input replay, not a deterministic re-simulation: the engine
    advances on wall-clock time and the world has its own randomness, so a
    long take will drift from the original. It is meant for repeating a short
    move for a camera pass, not for frame-exact reproduction.
    """

    changed = pyqtSignal()
    finished = pyqtSignal()

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self.recording = Recording()

        self._recording = False
        self._t0 = 0.0

        self._playing = False
        self._play_index = 0
        self._play_t0 = 0.0
        self._timer = QTimer(self)
        self._timer.setInterval(4)
        self._timer.timeout.connect(self._advance)

    def set_engine(self, engine) -> None:
        self.stop_playing()
        self.stop_recording()
        self._engine = engine

    # -- record ------------------------------------------------------------

    @property
    def is_recording(self) -> bool:
        return self._recording

    @property
    def is_playing(self) -> bool:
        return self._playing

    def start_recording(self) -> None:
        self.stop_playing()
        self.recording = Recording()
        # Both, always. Restoring the position without the heading put the actor
        # back on his mark facing north, so a recorded "walk forward" replayed
        # as a walk in whatever direction north happened to be.
        self.recording.start_position = self._engine.actor_position()
        heading = self._engine.actor_direction()
        self.recording.start_heading = 0.0 if heading is None else heading
        self._t0 = time.perf_counter()
        self._recording = True
        self.changed.emit()

    def stop_recording(self) -> None:
        self._recording = False
        self.changed.emit()

    def observe(self, kind: str, args: tuple) -> None:
        """Hook handed to InputBridge; called for every event it forwards."""
        if self._recording:
            self.recording.steps.append(Step(time.perf_counter() - self._t0, kind, args))

    def clear(self) -> None:
        self.stop_playing()
        self.recording = Recording()
        self.changed.emit()

    # -- replay ------------------------------------------------------------

    def start_playing(self) -> None:
        if not self.recording.steps:
            return
        self.stop_recording()
        if self.recording.start_position:
            self._engine.actor_set_position(*self.recording.start_position)
            self._engine.actor_set_direction(self.recording.start_heading)
        self._release_all()  # nothing may be held down from the take being replayed

        self._play_index = 0
        self._play_t0 = time.perf_counter()
        self._playing = True
        self._timer.start()
        self.changed.emit()

    def stop_playing(self) -> None:
        if self._playing:
            self._playing = False
            self._timer.stop()
            self._release_all()
            self.changed.emit()

    def _advance(self) -> None:
        now = time.perf_counter() - self._play_t0
        steps = self.recording.steps

        while self._play_index < len(steps) and steps[self._play_index].t <= now:
            step = steps[self._play_index]
            self._play_index += 1
            self._dispatch(step)

        if self._play_index >= len(steps):
            self.stop_playing()
            self.finished.emit()

    def _dispatch(self, step: Step) -> None:
        e = self._engine
        if step.kind == "key":
            e.push_key(step.args[0], step.args[1])
        elif step.kind == "text":
            e.push_text(step.args[0])
        elif step.kind == "motion":
            e.push_mouse_motion(*step.args)
        elif step.kind == "button":
            e.push_mouse_button(*step.args)
        elif step.kind == "wheel":
            e.push_mouse_wheel(*step.args)

    def _release_all(self) -> None:
        # Stopping mid-take must not leave a key stuck down in the engine.
        seen = {s.args[0] for s in self.recording.steps if s.kind == "key"}
        for scancode in seen:
            self._engine.push_key(scancode, False)


def window_rect(widget) -> tuple[int, int, int, int]:
    """Прямоугольник виджета на экране в ФИЗИЧЕСКИХ пикселях.

    Не mapToGlobal и не width()/height(). Qt считает в логических пикселях, а
    gdigrab — в физических: при масштабе экрана 125% начало координат уезжает
    на четверть влево-вверх, а размер выходит на четверть меньше настоящего.
    Именно так в кадр записи попадала панель «Render size» сверху и обрезался
    низ картинки.

    На Windows спрашиваем систему напрямую: у вьюпорта есть настоящий HWND
    (он создан с WA_NativeWindow), а GetWindowRect отдаёт экранные координаты
    сразу в физических пикселях — никакого пересчёта по DPI, который пришлось
    бы делать отдельно для каждого монитора со своим масштабом.
    """
    if sys.platform == "win32":
        try:
            import ctypes
            from ctypes import wintypes

            rect = wintypes.RECT()
            handle = wintypes.HWND(int(widget.winId()))
            if ctypes.windll.user32.GetWindowRect(handle, ctypes.byref(rect)):
                return (rect.left, rect.top,
                        rect.right - rect.left, rect.bottom - rect.top)
        except (OSError, ValueError, AttributeError):
            pass  # ниже — запасной путь через Qt

    # Запасной путь: логические координаты, умноженные на масштаб экрана. Верен,
    # пока все мониторы с одним масштабом, — то есть почти всегда, но не всегда.
    from PyQt6.QtCore import QPoint

    ratio = widget.devicePixelRatioF()
    origin = widget.mapToGlobal(QPoint(0, 0))
    return (round(origin.x() * ratio), round(origin.y() * ratio),
            round(widget.width() * ratio), round(widget.height() * ratio))


class VideoRecorder(QObject):
    """Screen-region capture through ffmpeg.

    Captures the desktop rectangle the viewport occupies. That is a compromise
    worth stating plainly: it records what is composited on screen, so anything
    overlapping the viewport lands in the take, and the capture is bounded by
    the widget's on-screen size, not by any larger internal render. Quality-
    correct machinima capture wants the engine writing frames from its own back
    buffer - see the note in README.

    Default encode is lossless x264 (-qp 0), i.e. "source quality" at the cost
    of very large files.

    Область фиксируется в момент старта: gdigrab снимает заданный прямоугольник
    рабочего стола и не следует за окном. Двигать или менять размер окна во
    время записи нельзя - кадр уедет.
    """

    state_changed = pyqtSignal(bool)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._process: subprocess.Popen | None = None
        self._path: Path | None = None
        self._region: tuple[int, int, int, int] | None = None

    @staticmethod
    def ffmpeg_available() -> bool:
        return shutil.which("ffmpeg") is not None

    @property
    def is_recording(self) -> bool:
        return self._process is not None and self._process.poll() is None

    @property
    def output_path(self) -> Path | None:
        return self._path

    def start(self, out_path: Path, x: int, y: int, width: int, height: int, fps: int = 60) -> str:
        if self.is_recording:
            return "already recording"
        if not self.ffmpeg_available():
            return "ffmpeg not found in PATH"

        # gdigrab wants even dimensions for yuv420p; keep them even regardless
        # so the encoder never has to pad.
        width -= width % 2
        height -= height % 2

        out_path.parent.mkdir(parents=True, exist_ok=True)
        cmd = [
            "ffmpeg", "-y",
            "-f", "gdigrab",
            "-framerate", str(fps),
            "-offset_x", str(x), "-offset_y", str(y),
            "-video_size", f"{width}x{height}",
            "-draw_mouse", "0",
            "-i", "desktop",
            "-c:v", "libx264", "-preset", "ultrafast", "-qp", "0",
            "-pix_fmt", "yuv444p",
            str(out_path),
        ]
        try:
            self._process = subprocess.Popen(
                cmd, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        except OSError as exc:
            return f"could not start ffmpeg: {exc}"

        self._path = out_path
        self._region = (x, y, width, height)
        self.state_changed.emit(True)
        # Прямоугольник в сообщении не для красоты: съехавшую область видно
        # сразу по числам, а не через минуту по готовому файлу.
        return f"{width}x{height} @ {x},{y} -> {out_path.name}"

    def stop(self) -> str:
        if not self.is_recording:
            return "not recording"

        # 'q' on stdin is ffmpeg's clean stop - killing it truncates the
        # container and leaves an unplayable file.
        try:
            self._process.stdin.write(b"q")
            self._process.stdin.flush()
            self._process.wait(timeout=10)
        except Exception:
            self._process.terminate()
        finally:
            path = self._path
            self._process = None
            self._path = None
            self.state_changed.emit(False)

        return f"saved {path}" if path else "stopped"
