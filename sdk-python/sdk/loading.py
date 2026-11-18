"""Данные набора ресурсов: чтение в фоне, полоса загрузки и кеш до изменения gamedata.

Три вещи, которые раньше каждая вкладка решала сама (или не решала):

* **фон.** Обход gamedata - это тысячи файлов. В обработчике показа вкладки он
  останавливает всё окно, включая такт движка: кадр игры замирает вместе со
  списком. Здесь чтение уходит в поток, а вкладка показывается сразу;
* **полоса.** Пока данных нет, вкладка показывает `BusyBar` - с долей готового,
  если сборщик её сообщает, и «бегущую», если нет;
* **кеш.** Собранное живёт в памяти до конца сеанса и на диске между запусками
  (`sdk-python/cache/`). Признак годности - отпечаток отслеживаемых папок: имена,
  время изменения и размер файлов. Отпечаток сверяется при первом обращении и
  каждый раз, когда окно SDK снова становится активным (или SDK сам записал файл
  в gamedata): поменялось - данные собираются заново, вкладки перечитываются.

Обращение одно - `store.fetch(набор, gamedata, готово)`. Для вкладки есть
`Binding`: он помнит, загружено ли, показывает полосу и перечитывает данные по
сигналу об изменении.

Сборщики (`datasets.py`) работают в чужом потоке и виджетов не трогают: наружу
уходят только простые данные, которые можно положить в pickle.
"""

from __future__ import annotations

import hashlib
import os
import pickle
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable

from PyQt6.QtCore import QObject, QRunnable, QThreadPool, QTimer, pyqtSignal
from PyQt6.QtWidgets import QHBoxLayout, QLabel, QProgressBar, QWidget

from .i18n import tr

CACHE_DIR = Path(__file__).resolve().parent.parent / "cache"

# Формат файла кеша. Меняется - старые файлы просто не подходят и пересобираются.
FORMAT = 1


@dataclass(frozen=True)
class Watch:
    """Что в gamedata считать изменением для набора данных.

    `paths` - от корня gamedata; несуществующие пропускаются, поэтому сюда можно
    писать оба варианта имени (`config` и `configs`). Путь может быть и файлом.
    `content=False` - важен только состав имён (список звуков не зависит от
    того, что внутри .ogg), и тогда время и размер в отпечаток не входят.
    """

    paths: tuple[str, ...]
    suffixes: tuple[str, ...] = ()
    content: bool = True
    recursive: bool = True


@dataclass(frozen=True)
class Dataset:
    """Набор данных: как собрать и за чем следить.

    `build(gamedata, report, store)` зовётся в фоновом потоке. `report(готово,
    всего)` - необязательная доля для полосы; `store.resolve(другой, gamedata)` -
    способ взять набор, от которого этот зависит, не собирая его второй раз.
    `persist=False` - держать только в памяти (производные наборы, которые
    дешевле пересобрать из уже кешированных, чем хранить).
    """

    name: str
    build: Callable[[Path, Callable[[int, int], None], "Store"], Any]
    watch: tuple[Watch, ...]
    version: int = 1
    persist: bool = True


def fingerprint(gamedata, watches) -> str:
    """Отпечаток отслеживаемого: меняется, когда меняется хоть один файл.

    `os.scandir`, а не `rglob`: на Windows время и размер приходят вместе со
    списком папки, без отдельного обращения на файл, - обход конфигов занимает
    десятки миллисекунд, а не секунды.
    """
    root = Path(gamedata)
    digest = hashlib.sha1()

    for watch in watches:
        suffixes = tuple(s.lower() for s in watch.suffixes)
        for rel in watch.paths:
            start = root / rel
            if start.is_file():
                _add_file(digest, rel, start, watch.content)
                continue

            stack = [(str(start), rel)]
            while stack:
                folder, shown = stack.pop()
                try:
                    with os.scandir(folder) as found:
                        entries = sorted(found, key=lambda e: e.name)
                except OSError:
                    continue
                for entry in entries:
                    name = f"{shown}/{entry.name}"
                    try:
                        is_dir = entry.is_dir()
                    except OSError:
                        continue
                    if is_dir:
                        if watch.recursive:
                            stack.append((entry.path, name))
                        else:
                            digest.update(f"d|{name}\n".encode("utf-8", "replace"))
                        continue
                    if suffixes and not entry.name.lower().endswith(suffixes):
                        continue
                    if not watch.content:
                        digest.update(f"n|{name}\n".encode("utf-8", "replace"))
                        continue
                    try:
                        stat = entry.stat()
                    except OSError:
                        continue
                    digest.update(f"f|{name}|{stat.st_mtime_ns}|{stat.st_size}\n".encode("utf-8", "replace"))

    return digest.hexdigest()


def _add_file(digest, rel: str, path: Path, content: bool) -> None:
    if not content:
        digest.update(f"n|{rel}\n".encode("utf-8", "replace"))
        return
    try:
        stat = path.stat()
    except OSError:
        return
    digest.update(f"f|{rel}|{stat.st_mtime_ns}|{stat.st_size}\n".encode("utf-8", "replace"))


class Request(QObject):
    """Одно обращение за данными. Держится хранилищем, пока не доставлено."""

    ready = pyqtSignal(object)
    progress = pyqtSignal(int, int)

    def __init__(self) -> None:
        super().__init__()
        self.cancelled = False

    def cancel(self) -> None:
        """Ответ больше не нужен (сменили набор ресурсов, закрыли вкладку)."""
        self.cancelled = True


class _Task(QRunnable):
    def __init__(self, work) -> None:
        super().__init__()
        self._work = work

    def run(self) -> None:  # noqa: D102 - контракт QRunnable
        self._work()


_MISS = object()


class Store(QObject):
    """Кеш наборов данных: память -> диск -> сборка."""

    # (имена наборов, gamedata строкой): что устарело и уже выброшено из памяти.
    changed = pyqtSignal(object, str)

    RECHECK_GAP = 2.0   # секунд между сверками: окно активируется и по пустякам

    def __init__(self, cache_dir: Path | None = CACHE_DIR, parent=None) -> None:
        super().__init__(parent)
        self._cache_dir = Path(cache_dir) if cache_dir else None
        self._memory: dict[tuple[str, str], tuple[str, Any, Dataset]] = {}
        self._locks: dict[tuple[str, str], threading.Lock] = {}
        self._guard = threading.Lock()
        self._live: set[Request] = set()
        self._forget: list[Callable[[], None]] = []
        self._rechecking = False
        self._rechecked_at = 0.0
        self._recheck_done = Request()
        self._recheck_done.ready.connect(self._on_rechecked)
        self._soon = QTimer(self)
        self._soon.setSingleShot(True)
        self._soon.setInterval(400)
        self._soon.timeout.connect(lambda: self.recheck(force=True))
        self.builds = 0   # сколько раз наборы собирались с диска заново - для тестов и строки состояния

    # -- обращение ---------------------------------------------------------

    def peek(self, dataset: Dataset, gamedata):
        """Данные из памяти или None. Диск не трогает."""
        hit = self._memory.get((dataset.name, str(gamedata)))
        return hit[1] if hit is not None else None

    def fetch(self, dataset: Dataset, gamedata, then, progress=None) -> Request:
        """Отдать данные в `then(данные)` в главном потоке.

        Есть в памяти - `then` зовётся сразу, до возврата. Нет - из фонового
        потока, когда соберётся; исключение сборщика приходит в `then` значением.
        """
        request = Request()
        hit = self.peek(dataset, gamedata)
        if hit is not None:
            then(hit)
            return request

        def deliver(result) -> None:
            self._live.discard(request)
            if not request.cancelled:
                then(result)

        request.ready.connect(deliver)
        if progress is not None:
            request.progress.connect(progress)
        self._live.add(request)

        last = [0.0]

        def report(done: int, total: int) -> None:
            # Не чаще двадцати раз в секунду: сигнал на каждый из трёх тысяч
            # файлов - это очередь событий, забитая полосой загрузки.
            now = time.monotonic()
            if now - last[0] >= 0.05 or done >= total:
                last[0] = now
                request.progress.emit(int(done), int(total))

        def work() -> None:
            try:
                result = self.resolve(dataset, gamedata, report)
            except Exception as error:  # noqa: BLE001 - из потока исключение не пробросить
                result = error
            request.ready.emit(result)

        QThreadPool.globalInstance().start(_Task(work))
        return request

    def resolve(self, dataset: Dataset, gamedata, report=None):
        """То же, но в текущем потоке и с ожиданием. Для сборщиков зависимых наборов.

        Замок на каждый набор: две вкладки, открытые разом, не обходят диск
        дважды - вторая дождётся первой и возьмёт готовое.
        """
        key = (dataset.name, str(gamedata))
        with self._guard:
            lock = self._locks.setdefault(key, threading.Lock())
        with lock:
            hit = self._memory.get(key)
            if hit is not None:
                return hit[1]

            mark = f"{dataset.version}:{fingerprint(gamedata, dataset.watch)}"
            data = self._read(dataset, gamedata, mark) if dataset.persist else _MISS
            if data is _MISS:
                data = dataset.build(Path(gamedata), report or (lambda _d, _t: None), self)
                self.builds += 1
                if dataset.persist:
                    self._write(dataset, gamedata, mark, data)
            self._memory[key] = (mark, data, dataset)
            return data

    # -- устаревание -------------------------------------------------------

    def on_forget(self, hook: Callable[[], None]) -> None:
        """Зарегистрировать сброс кеша уровня модуля (`gamedata.forget` и т.п.)."""
        self._forget.append(hook)

    def invalidate(self, gamedata=None) -> None:
        """Выбросить из памяти всё (или всё про один набор ресурсов) и сообщить вкладкам.

        Файлы на диске не трогаем: их годность решает отпечаток.
        """
        dropped: dict[str, set[str]] = {}
        for key in list(self._memory):
            if gamedata is None or key[1] == str(gamedata):
                del self._memory[key]
                dropped.setdefault(key[1], set()).add(key[0])
        self._run_forget()
        for root, names in dropped.items():
            self.changed.emit(names, root)

    def recheck_soon(self) -> None:
        """SDK сам записал что-то в gamedata - сверить, не дожидаясь смены окна."""
        self._soon.start()

    def recheck(self, force: bool = False) -> bool:
        """Сверить отпечатки всего, что лежит в памяти. В фоне; True - сверка запущена."""
        now = time.monotonic()
        if self._rechecking or not self._memory:
            return False
        if not force and now - self._rechecked_at < self.RECHECK_GAP:
            return False
        self._rechecking = True
        self._rechecked_at = now
        snapshot = [(key, mark, dataset) for key, (mark, _data, dataset) in self._memory.items()]

        def work() -> None:
            stale = []
            for key, mark, dataset in snapshot:
                try:
                    current = f"{dataset.version}:{fingerprint(key[1], dataset.watch)}"
                except Exception:  # noqa: BLE001 - сверка не должна ронять поток
                    continue
                if current != mark:
                    stale.append((key, mark))
            self._recheck_done.ready.emit(stale)

        QThreadPool.globalInstance().start(_Task(work))
        return True

    def _on_rechecked(self, stale) -> None:
        self._rechecking = False
        dropped: dict[str, set[str]] = {}
        for key, mark in stale:
            hit = self._memory.get(key)
            if hit is not None and hit[0] == mark:   # не пересобрали ли уже, пока шла сверка
                del self._memory[key]
                dropped.setdefault(key[1], set()).add(key[0])
        if not dropped:
            return
        self._run_forget()
        for root, names in dropped.items():
            self.changed.emit(names, root)

    def _run_forget(self) -> None:
        for hook in self._forget:
            try:
                hook()
            except Exception:  # noqa: BLE001
                pass

    # -- диск --------------------------------------------------------------

    def _file(self, dataset: Dataset, gamedata) -> Path | None:
        if self._cache_dir is None:
            return None
        folder = hashlib.sha1(str(gamedata).lower().encode("utf-8", "replace")).hexdigest()[:12]
        return self._cache_dir / folder / f"{dataset.name}.pkl"

    def _read(self, dataset: Dataset, gamedata, mark: str):
        path = self._file(dataset, gamedata)
        if path is None:
            return _MISS
        try:
            with path.open("rb") as f:
                payload = pickle.load(f)
        except Exception:  # noqa: BLE001 - нет файла, обрезан, другой формат классов: всё это «нет кеша»
            return _MISS
        if not isinstance(payload, dict) or payload.get("format") != FORMAT or payload.get("mark") != mark:
            return _MISS
        return payload.get("data")

    def _write(self, dataset: Dataset, gamedata, mark: str, data) -> None:
        path = self._file(dataset, gamedata)
        if path is None:
            return
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            temp = path.with_suffix(f".tmp{os.getpid()}")
            with temp.open("wb") as f:
                pickle.dump({"format": FORMAT, "mark": mark, "gamedata": str(gamedata), "data": data}, f,
                            protocol=pickle.HIGHEST_PROTOCOL)
            os.replace(temp, path)   # целиком или никак: оборванная запись не должна читаться как кеш
        except Exception:  # noqa: BLE001 - кеш не обязан записаться (диск только для чтения, нет места)
            pass


_store: Store | None = None


def store() -> Store:
    """Хранилище приложения. Заводится при первом обращении (нужен QApplication)."""
    global _store
    if _store is None:
        _store = Store()
        from . import backups, datasets   # здесь, а не наверху: datasets сам импортирует этот модуль
        datasets.register_forget(_store)
        backups.on_write.append(_store.recheck_soon)
    return _store


def use_store(replacement: "Store | None") -> None:
    """Подменить хранилище приложения (тесты: свой каталог кеша) или сбросить его."""
    global _store
    _store = replacement
    if replacement is not None:
        from . import datasets

        datasets.register_forget(replacement)


class BusyBar(QWidget):
    """Полоса загрузки вкладки: скрыта в покое, видна, пока данные едут.

    Появляется не сразу, а через долю секунды: данные из памяти и с диска
    приходят быстрее, и мигающая на каждый показ полоса хуже, чем никакая.
    """

    SHOW_AFTER = 150   # мс

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.bar = QProgressBar()
        self.bar.setTextVisible(False)
        self.bar.setFixedHeight(6)
        self.bar.setRange(0, 0)
        self.label = QLabel()
        self.label.setStyleSheet("color: palette(mid);")

        row = QHBoxLayout(self)
        row.setContentsMargins(0, 0, 0, 0)
        row.addWidget(self.bar, 1)
        row.addWidget(self.label)

        self._text = ""
        self._busy = False
        self._delay = QTimer(self)
        self._delay.setSingleShot(True)
        self._delay.setInterval(self.SHOW_AFTER)
        self._delay.timeout.connect(self._reveal)
        self.hide()

    @property
    def busy(self) -> bool:
        return self._busy

    def begin(self, text: str = "") -> None:
        self._busy = True
        self._text = text or tr("reading the resource set...")
        self.bar.setRange(0, 0)   # доли пока нет - бегущая
        self.label.setText(self._text)
        self._delay.start()

    def progress(self, done: int, total: int) -> None:
        if not self._busy or total <= 0:
            return
        self.bar.setRange(0, total)
        self.bar.setValue(min(done, total))
        self.label.setText(f"{self._text}  {done} / {total}")

    def end(self) -> None:
        self._busy = False
        self._delay.stop()
        self.hide()

    def _reveal(self) -> None:
        if self._busy:
            self.show()


class Binding(QObject):
    """Привязка вкладки к набору данных.

    Вкладка зовёт `set_gamedata()` при смене набора ресурсов и `ensure()` из
    `showEvent`; `apply(данные)` приходит в главном потоке. Скрытая вкладка ничего
    не читает - данные запрашиваются при первом показе. Когда хранилище сообщает,
    что набор устарел, видимая вкладка перечитывается сама (прежнее содержимое
    остаётся на экране, пока едет новое), скрытая - при следующем показе.
    """

    def __init__(self, owner: QWidget, dataset: Dataset, apply, busy: BusyBar | None = None,
                 failed=None, source: Store | None = None, text: str = "") -> None:
        super().__init__(owner)
        self._owner = owner
        self._dataset = dataset
        self._apply = apply
        self._busy = busy
        self._failed = failed
        self._text = text
        self._store = source or store()
        self._gamedata: Path | None = None
        self._loaded = False
        self._request: Request | None = None
        self._answered = False
        self._store.changed.connect(self._on_changed)

    @property
    def loaded(self) -> bool:
        return self._loaded and self._request is None

    def set_gamedata(self, gamedata) -> None:
        self._gamedata = Path(gamedata) if gamedata else None
        self._drop()
        if self._owner.isVisible():
            self.ensure()

    def ensure(self) -> None:
        if self._loaded or self._gamedata is None:
            return
        self._loaded = True
        if self._busy is not None:
            self._busy.begin(tr(self._text) if self._text else "")
        progress = self._busy.progress if self._busy is not None else None
        self._answered = False
        request = self._store.fetch(self._dataset, self._gamedata, self._done, progress)
        if not self._answered:   # иначе данные были в памяти и ответ уже пришёл
            self._request = request

    def reload(self) -> None:
        self._drop()
        self.ensure()

    def _drop(self) -> None:
        if self._request is not None:
            self._request.cancel()
            self._request = None
        self._loaded = False
        if self._busy is not None:
            self._busy.end()

    def _done(self, result) -> None:
        self._answered = True
        self._request = None
        if self._busy is not None:
            self._busy.end()
        if isinstance(result, Exception):
            self._loaded = False   # дать повторить при следующем показе
            if self._failed is not None:
                self._failed(result)
            return
        self._apply(result)

    def _on_changed(self, names, gamedata: str) -> None:
        if self._gamedata is None or str(self._gamedata) != gamedata or self._dataset.name not in names:
            return
        self._drop()
        if self._owner.isVisible():
            self.ensure()


def image_from(pixels: tuple[int, int, bytes]):
    """QImage из (ширина, высота, RGBA) - так картинки лежат в кеше."""
    from PyQt6.QtGui import QImage

    width, height, data = pixels
    return QImage(data, width, height, width * 4, QImage.Format.Format_RGBA8888).copy()

