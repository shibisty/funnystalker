"""Сторож фризов: кто и на сколько задержал кадр движка.

Движок крутит кадры в своём потоке (xrSdk), но каждый вызов хоста в движок
ждёт конца кадра и держит ворота на время вызова — и в это время движок ждёт
хоста. Долгий вызов (`xrsdk_npc_animations` на 2500 имён) — это пропущенный
кадр. А сама панель по-прежнему живёт в одном потоке: перерисовка превью,
разбор скелета, сборка мусора Python — это её собственные рывки. Ощущать и то и
другое легко, а найти виновного вслепую нельзя: между двумя тактами успевает
пройти сотня событий.

Сторож не гадает, а измеряет. Четыре источника, все дешёвые:

* **сторона движка** — `xrsdk_frame_stats`: сколько поток движка ждал ворота
  перед кадром (хоста) и сколько шёл сам кадр, максимумы с прошлого такта;
* **сторона хоста** — промежуток между тактами за вычетом интервала таймера;
* **события Qt** — `QApplication.notify` замеряет каждое событие и запоминает
  те, что дольше порога: класс получателя, его имя, тип события;
* **вызовы DLL** — обёртка над `ctypes.CDLL` замеряет каждый вызов в движок:
  `xrsdk_npc_animations` на 120 мс виден сразу;
* **стек главного потока** — фоновый поток раз в несколько миллисекунд
  снимает `sys._current_frames()` главного потока. Когда задержка есть, самые
  частые стеки за это время показывают, ГДЕ именно стояли: строку в
  `model_preview.py`, а не «где-то в paintEvent». Так ловится и то, что не
  является ни событием, ни вызовом DLL — долгий цикл на Python.

Плюс сборщик мусора: `gc.callbacks` замеряет старшие поколения. У панели сотни
тысяч мелких объектов (треугольники, имена анимаций), и полная сборка стоит
десятки миллисекунд — раз в несколько секунд, без всякого повода. Это и есть
«фриз на ровном месте», если он окажется здесь.

Отчёт — одной строкой в консоль SDK и в `stalls.log` рядом с логом движка:

    [stall] engine waited for the host 23 ms: dll xrsdk_npc_animations 22.4 ms
        | Timer StagingPanel 24 ms | at staging_panel.py:_load_animations:1010 (5)
    [stall] ui 48 ms: Paint ModelPreview 39 ms
        | at model_preview.py:_gouraud:512 <- model_preview.py:paintEvent:430 (9)

Всё выключаемое: `StallWatch.enabled`. В выключенном виде остаётся только
замер длительности в `notify` — микросекунды на событие.
"""

from __future__ import annotations

import gc
import sys
import threading
import time
from collections import Counter, deque
from pathlib import Path
from typing import Callable

from PyQt6.QtCore import QObject
from PyQt6.QtWidgets import QApplication

# Порог, с которого задержка считается фризом. Кадр при 60 fps — 16 мс; всё,
# что дольше десяти миллисекунд между кадрами, уже видно как рывок.
THRESHOLD_MS = 10.0
# Порог для отдельного события/вызова, чтобы оно попало в отчёт. Меньше не
# имеет смысла: полсотни событий по полмиллисекунды — это шум, а не причина.
ITEM_MS = 1.0
# Шаг выборки стека. Четыре миллисекунды — от двух до десяти выборок на фриз,
# хватает назвать место; чаще — уже заметная нагрузка на GIL.
SAMPLE_S = 0.004
# Кадр движка дольше этого - фриз уже в самом движке, не в хосте.
ENGINE_FRAME_MS = 33.0


class StallWatch:
    def __init__(self) -> None:
        self.enabled = True
        self.threshold_ms = THRESHOLD_MS
        self.sink: Callable[[str], None] | None = None
        self._file = None

        self._events: list[tuple[float, str]] = []
        self._calls: dict[str, list[float]] = {}
        self._gc: list[tuple[int, float]] = []
        self._gc_started = 0.0
        self._depth = 0          # вложенность notify: считаем только верхний уровень

        self._tick_end = time.perf_counter()
        self._samples: deque[tuple[float, str]] = deque(maxlen=2000)
        self._main_thread = threading.get_ident()
        self._sampler = threading.Thread(target=self._sample, name="stallwatch", daemon=True)
        self._sampler.start()

        gc.callbacks.append(self._on_gc)

    # -- подключение ----------------------------------------------------------

    def open_log(self, path: Path) -> None:
        try:
            self._file = open(path, "a", encoding="utf-8", buffering=1)
            self._file.write(f"\n--- {time.strftime('%Y-%m-%d %H:%M:%S')} ---\n")
        except OSError:
            self._file = None

    def close(self) -> None:
        if self._file:
            self._file.close()
            self._file = None
        try:
            gc.callbacks.remove(self._on_gc)
        except ValueError:
            pass

    # -- источники ------------------------------------------------------------

    def on_event(self, seconds: float, receiver, event) -> None:
        """Из QApplication.notify: событие, которое шло дольше порога.

        Получателя после доставки трогать нельзя: событие могло его же и
        разрушить (DeferredDelete у QPropertyAnimation), и objectName() тогда
        бросает RuntimeError. Имя класса - из типа Python, оно живёт дольше.
        """
        if not self.enabled or seconds * 1000.0 < ITEM_MS:
            return
        try:
            kind = event.type().name
        except (AttributeError, RuntimeError):
            kind = "?"
        name = type(receiver).__name__
        try:
            obj = receiver.objectName() if isinstance(receiver, QObject) else ""
        except RuntimeError:
            obj = "deleted"
        if obj:
            name = f"{name}({obj})"
        self._events.append((seconds, f"{kind} {name}"))

    def on_call(self, name: str, seconds: float) -> None:
        """Из обёртки DLL: вызов в движок и его длительность."""
        if not self.enabled or seconds * 1000.0 < ITEM_MS or name == "xrsdk_frame":
            return
        self._calls.setdefault(name, []).append(seconds)

    def _on_gc(self, phase: str, info: dict) -> None:
        if phase == "start":
            self._gc_started = time.perf_counter()
        elif info.get("generation", 0) >= 1:
            self._gc.append((info.get("generation", 0), time.perf_counter() - self._gc_started))

    def _sample(self) -> None:
        while True:
            time.sleep(SAMPLE_S)
            if not self.enabled:
                continue
            frame = sys._current_frames().get(self._main_thread)
            if frame is None:
                continue
            parts = []
            while frame is not None and len(parts) < 4:
                code = frame.f_code
                # Только наш код: строки Qt и стандартной библиотеки ничего не
                # называют, а место фриза — всегда в панели.
                where = code.co_filename.replace("\\", "/")
                if "sdk-python" in where and "venv" not in where and "site-packages" not in where:
                    parts.append(f"{Path(code.co_filename).name}:{code.co_name}:{frame.f_lineno}")
                frame = frame.f_back
            if parts:
                self._samples.append((time.perf_counter(), " <- ".join(parts)))

    # -- кадр -----------------------------------------------------------------

    def frame(self, run: Callable[[], None], interval_ms: float = 0.0,
              stats: Callable[[], tuple[float, float] | None] | None = None) -> None:
        """Такт хоста: замерить, что было между тактами, и спросить движок.

        Движок крутит кадры в своём потоке; его сторона - `stats`: сколько он
        ждал ворота перед кадром (то есть хоста) и сколько шёл сам кадр,
        максимумы с прошлого такта. Ожидание ворот - это чей-то вызов в DLL,
        и список вызовов за этот же такт называет его.

        Сторона хоста - промежуток между тактами за вычетом интервала таймера:
        движок от него больше не страдает, но сама панель - да, и знать, кто
        её держит, по-прежнему полезно.
        """
        started = time.perf_counter()
        gap = started - self._tick_end
        run()
        finished = time.perf_counter()

        if self.enabled:
            engine_wait = engine_frame = 0.0
            if stats is not None:
                pair = stats()
                if pair is not None:
                    engine_wait, engine_frame = pair
            ui_ms = max(0.0, gap * 1000.0 - interval_ms)
            if engine_wait >= self.threshold_ms:
                self._report(f"[stall] engine waited for the host {engine_wait:.0f} ms",
                             self._tick_end, started, engine=True)
            elif engine_frame >= ENGINE_FRAME_MS:
                self._report(f"[stall] engine frame {engine_frame:.0f} ms",
                             self._tick_end, started, engine=True)
            if ui_ms >= self.threshold_ms:
                self._report(f"[stall] ui {ui_ms:.0f} ms", self._tick_end, started, engine=False)
        self._events.clear()
        self._calls.clear()
        self._gc.clear()
        self._tick_end = time.perf_counter()

    def _report(self, head: str, since: float, until: float, engine: bool) -> None:
        parts: list[str] = []

        if self._calls:
            calls = sorted(self._calls.items(), key=lambda kv: -sum(kv[1]))[:4]
            parts.append("dll " + ", ".join(
                f"{name} {sum(secs) * 1000:.1f} ms" + (f" x{len(secs)}" if len(secs) > 1 else "")
                for name, secs in calls))

        events = sorted(self._events, reverse=True)[:4]
        if events:
            parts.append(", ".join(f"{what} {sec * 1000:.0f} ms" for sec, what in events))

        slow_gc = [(gen, sec) for gen, sec in self._gc if sec * 1000.0 >= ITEM_MS]
        if slow_gc:
            parts.append("gc " + ", ".join(f"gen{gen} {sec * 1000:.0f} ms" for gen, sec in slow_gc))

        stacks = Counter(sig for at, sig in list(self._samples) if since <= at <= until)
        if stacks:
            top = stacks.most_common(2)
            parts.append("at " + "; ".join(f"{sig} ({n})" for sig, n in top))

        if engine and not self._calls:
            parts.insert(0, "no host call held the gate - the engine itself; see the profiler tab")
        line = head + (": " + " | ".join(parts) if parts else "")

        if self._file:
            self._file.write(f"{time.strftime('%H:%M:%S')} {line}\n")
        if self.sink:
            self.sink(line)


class WatchedApplication(QApplication):
    """QApplication, замеряющий каждое событие. Только верхний уровень
    вложенности: событие внутри события и так войдёт в длительность внешнего."""

    def __init__(self, argv: list[str]) -> None:
        super().__init__(argv)
        self.watch = StallWatch()

    def notify(self, receiver, event) -> bool:  # noqa: N802 - именование Qt
        watch = self.watch
        if watch._depth or not watch.enabled:
            watch._depth += 1
            try:
                return super().notify(receiver, event)
            finally:
                watch._depth -= 1
        watch._depth = 1
        started = time.perf_counter()
        try:
            return super().notify(receiver, event)
        finally:
            watch._depth = 0
            try:
                watch.on_event(time.perf_counter() - started, receiver, event)
            except Exception:   # сторож не имеет права ронять доставку событий
                pass


class TimedLibrary:
    """Обёртка над ctypes.CDLL: те же функции, плюс замер каждого вызова.

    Надевается ПОСЛЕ того, как загрузчик расставил argtypes/restype на
    настоящих функциях: обёртке остаётся только звать их и засекать время.
    """

    def __init__(self, lib, sink: Callable[[str, float], None]) -> None:
        self._lib = lib
        self._sink = sink
        self._wrapped: dict[str, Callable] = {}

    def __getattr__(self, name: str):
        if name.startswith("_"):
            return getattr(self._lib, name)   # _handle и прочее — как есть
        wrapped = self._wrapped.get(name)
        if wrapped is None:
            fn = getattr(self._lib, name)   # AttributeError — как у самой CDLL
            sink = self._sink

            def wrapped(*args):
                started = time.perf_counter()
                try:
                    return fn(*args)
                finally:
                    sink(name, time.perf_counter() - started)

            self._wrapped[name] = wrapped
        return wrapped
