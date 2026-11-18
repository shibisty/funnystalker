"""Вкладки сессии: сейвы, актёр, уровни.

Три способа оказаться в нужном месте, и у каждого своя цена:

* сейв — единственный, что восстанавливает всё состояние мира целиком, но
  только то, что было записано;
* `jump_to_level` — мгновенный переезд в уже идущей игре, состояние сохраняется,
  но точка прибытия задаётся графом, а не вами;
* точка старта в `sdk.ini` — воспроизводимо и точно, но требует один раз дойти
  до места ногами.

Панель не выбирает за оператора, а даёт все три рядом.
"""

from __future__ import annotations

from pathlib import Path

from PyQt6.QtCore import QSize, Qt, QTimer, pyqtSignal
from PyQt6.QtWidgets import (
    QComboBox, QDoubleSpinBox, QFormLayout, QGroupBox, QHBoxLayout, QLabel, QSpinBox,
    QLineEdit, QListWidget, QListWidgetItem, QPushButton, QVBoxLayout, QWidget,
)

from PyQt6.QtGui import QIcon, QPixmap

from . import datasets
from .icons import IconCache
from .loading import Binding, BusyBar, image_from
from .model_preview import ModelPreview
from .widgets import in_background, searchable
from .i18n import tr



# Расширение сейва зависит от части серии: Тень Чернобыля и Чистое Небо пишут .sav,
# Зов Припяти - .scop (SAVE_EXTENSION в движке). net1406: список искал только *.sav,
# поэтому на Зове Припяти вкладка была пустой при полной папке сейвов.
SAVE_SUFFIXES = (".sav", ".scop")


def save_files(saves_dir: Path) -> list[Path]:
    """Сейвы в папке, свежие первыми. Папки нет - пустой список."""
    def when(path: Path) -> float:
        try:
            return path.stat().st_mtime
        except OSError:  # движок мог перезаписать сейв прямо сейчас
            return 0.0

    try:
        files = [p for p in Path(saves_dir).iterdir() if p.suffix.lower() in SAVE_SUFFIXES and p.is_file()]
    except OSError:
        return []
    # Сортировка по времени, а не по имени: нужный сейв почти всегда
    # последний, и искать его глазами по алфавиту — лишняя работа.
    return sorted(files, key=when, reverse=True)


def disk_levels(gamedata) -> list[str]:
    """Уровни, которые лежат в gamedata/levels (папка с файлом `level`), по алфавиту.

    Граф игры знает только уровни одиночной игры. Сетевые карты (mp_*) в него не входят,
    но сами файлы уровня на месте - их можно загрузить без симуляции, чтобы пройтись.
    """
    root = Path(gamedata) / "levels"
    try:
        return sorted(p.name.lower() for p in root.iterdir() if (p / "level").is_file())
    except OSError:
        return []


class SavesPanel(QWidget):
    """Сейвы набора ресурсов. Загрузка — консольным `load <имя>`."""

    def __init__(self, engine, saves_dir: Path, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._dir = Path(saves_dir)

        self.list = QListWidget()
        self.list.itemDoubleClicked.connect(lambda _item: self._load())

        self.btn_load = QPushButton(tr("Load"))
        self.btn_load.clicked.connect(self._load)
        self.btn_refresh = QPushButton(tr("Refresh"))
        self.btn_refresh.clicked.connect(self.reload)

        self.save_name = QLineEdit()
        self.save_name.setPlaceholderText(tr("name for a new save"))
        self.btn_save = QPushButton(tr("Save"))
        self.btn_save.clicked.connect(self._save)

        top = QHBoxLayout()
        top.addWidget(self.btn_load)
        top.addWidget(self.btn_refresh)
        top.addStretch(1)

        bottom = QHBoxLayout()
        bottom.addWidget(self.save_name, 1)
        bottom.addWidget(self.btn_save)

        self.hint = QLabel()
        self.hint.setWordWrap(True)
        self.hint.setEnabled(False)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(6, 6, 6, 6)
        self.busy = BusyBar()
        self._listing = None    # живой запрос списка; держать, пока не ответит
        self._serial = 0        # номер запроса: ответ на устаревший игнорируется

        layout.addLayout(top)
        layout.addWidget(self.busy)
        layout.addWidget(self.list, 1)
        layout.addLayout(bottom)
        layout.addWidget(self.hint)

        self.reload()

    def set_engine(self, engine) -> None:
        self._engine = engine

    def set_dir(self, saves_dir: Path) -> None:
        self._dir = Path(saves_dir)
        self.reload()

    def reload(self) -> None:
        """Перечитать папку сейвов - в фоне (net1412).

        Папка сейвов живёт на диске пользователя и бывает на сетевом или спящем
        томе; список из нескольких сотен файлов с их временем - это сотни обращений.
        Кеша здесь нет намеренно: сейвы пишет сама игра, и список должен быть свежим.
        """
        folder = self._dir
        self._serial += 1
        serial = self._serial
        self.busy.begin(tr("reading the saves folder..."))

        def work():
            return save_files(folder) if folder.is_dir() else None

        self._listing = in_background(work, lambda result: self._listed(serial, folder, result))

    def _listed(self, serial: int, folder: Path, files) -> None:
        if serial != self._serial:
            return   # пока читали, папку сменили или попросили ещё раз
        self._listing = None
        self.busy.end()
        self.list.clear()
        if files is None or isinstance(files, Exception):
            self.hint.setText(f"{tr('No saves folder')}: {folder}")
            return

        for path in files:
            item = QListWidgetItem(path.stem)
            item.setToolTip(str(path))
            self.list.addItem(item)
        self.hint.setText(f"{len(files)} · {self._dir}")

    def _load(self) -> None:
        item = self.list.currentItem()
        if item is None:
            return
        self._engine.load_save(item.text())

    def _save(self) -> None:
        name = self.save_name.text().strip()
        if not name or " " in name:
            return
        self._engine.save_game(name)
        # Движок пишет файл асинхронно, поэтому список обновляем с задержкой,
        # а не сразу — иначе он покажет состояние до записи.
        QTimer.singleShot(1500, self.reload)

    def retranslate(self) -> None:
        self.btn_load.setText(tr("Load"))
        self.btn_refresh.setText(tr("Refresh"))
        self.btn_save.setText(tr("Save"))
        self.save_name.setPlaceholderText(tr("name for a new save"))


class ActorPanel(QWidget):
    """Настройка ГГ: предмет в инвентарь, смена модели на лету."""

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine

        # Поиск по подстроке: в списке три сотни секций, и вспоминать, с чего
        # начинается нужная, — не работа.
        self.item = searchable(QComboBox())
        self.count = QSpinBox()
        self.count.setRange(1, 200)
        self.count.setValue(1)
        self.count.setToolTip(tr("How many to give"))
        self.btn_spawn = QPushButton(tr("Give"))
        self.btn_spawn.clicked.connect(self._spawn)

        item_row = QHBoxLayout()
        item_row.addWidget(self.item, 1)
        item_row.addWidget(QLabel("x"))
        item_row.addWidget(self.count)
        item_row.addWidget(self.btn_spawn)

        # Инвентарь рядом с выдачей, а не отдельной вкладкой: смысл списка в
        # том, чтобы видеть результат выдачи в тот же момент, когда её делаешь.
        self.inventory = QListWidget()
        self.inventory.setMaximumHeight(180)
        self.btn_inventory = QPushButton(tr("Refresh"))
        self.btn_inventory.clicked.connect(self._refresh_inventory)

        inventory_row = QHBoxLayout()
        inventory_row.addWidget(QLabel(tr("In the inventory")))
        inventory_row.addStretch(1)
        inventory_row.addWidget(self.btn_inventory)

        item_box = QGroupBox(tr("Item into inventory"))
        item_layout = QVBoxLayout(item_box)
        item_layout.addLayout(item_row)
        item_layout.addWidget(self._note(
            tr("Every section the configs declare a class for - that is what "
               "the object factory needs to build one.")))
        item_layout.addLayout(inventory_row)
        item_layout.addWidget(self.inventory)

        self.visual = searchable(QComboBox())
        self.btn_visual = QPushButton(tr("Apply"))
        self.btn_visual.clicked.connect(self._apply_visual)

        visual_row = QHBoxLayout()
        visual_row.addWidget(self.visual, 1)
        visual_row.addWidget(self.btn_visual)

        # Предпросмотр рядом с выбором: смотреть на модель до того, как её
        # применили, а не после.
        self.preview = ModelPreview()
        self.visual.currentTextChanged.connect(self._preview_visual)

        visual_box = QGroupBox(tr("Actor model"))
        visual_layout = QVBoxLayout(visual_box)
        visual_layout.addLayout(visual_row)
        visual_layout.addWidget(self.preview)
        visual_layout.addWidget(self._note(
            tr("Swapped live. Visible in third person and in the mirror, "
               "not in the first-person hands.")))

        self.health = QDoubleSpinBox()
        self.health.setRange(0.0, 10000.0)
        self.health.setDecimals(1)
        self.health.setSingleStep(10.0)
        self.max_health = QDoubleSpinBox()
        self.max_health.setRange(0.0, 10000.0)
        self.max_health.setDecimals(1)
        self.max_health.setSingleStep(10.0)

        self.btn_health = QPushButton(tr("Apply"))
        self.btn_health.clicked.connect(self._apply_health)
        self.btn_god = QPushButton(tr("God mode"))
        self.btn_god.setCheckable(True)
        self.btn_god.toggled.connect(
            lambda on: self._engine.console(f"g_god {1 if on else 0}"))
        # Рядом с бессмертием, но это не его вариация: здоровье в Fun Mod
        # настоящее и тратится. Снято другое - выносливость, предел веса,
        # задержка прыжка и запрет спринта в тяжёлом костюме.
        self.btn_fun = QPushButton(tr("Fun mode"))
        self.btn_fun.setCheckable(True)
        self.btn_fun.toggled.connect(lambda on: self._engine.set_fun_mode(on))
        self.btn_ammo = QPushButton(tr("Unlimited ammo"))
        self.btn_ammo.setCheckable(True)
        self.btn_ammo.toggled.connect(
            lambda on: self._engine.console(f"g_unlimitedammo {1 if on else 0}"))

        health_form = QFormLayout()
        health_form.addRow(tr("Health"), self.health)
        health_form.addRow(tr("Maximum"), self.max_health)

        health_row = QHBoxLayout()
        health_row.addWidget(self.btn_health)
        health_row.addWidget(self.btn_god)
        health_row.addWidget(self.btn_fun)
        health_row.addWidget(self.btn_ammo)
        health_row.addStretch(1)

        health_box = QGroupBox(tr("Condition"))
        health_layout = QVBoxLayout(health_box)
        health_layout.addLayout(health_form)
        health_layout.addLayout(health_row)
        health_layout.addWidget(self._note(
            tr("Live values. The ceiling is raised before the current value, "
               "otherwise the game clamps it straight back.")))

        self.status = QLabel()
        self.status.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        # net1412: списки предметов и моделей - из кеша данных, с полосой загрузки.
        self.busy = BusyBar()
        self._lists = Binding(self, datasets.ACTOR_LISTS, self._on_lists, self.busy, self._on_lists_failed)
        self._icon_data = Binding(self, datasets.ICONS, self._on_icons)

        layout.addWidget(health_box)
        layout.addWidget(self.busy)
        layout.addWidget(item_box)
        layout.addWidget(visual_box)
        layout.addWidget(self.status)
        layout.addStretch(1)

        # Выдача пачкой идёт своим тактом — см. _give_one.
        self._pending: list[str] = []
        self._inventory_mark = 0
        self._sent_since_check = 0
        self._sent = 0
        self._checked_first = False
        self._give_timer = QTimer(self)
        self._give_timer.setInterval(120)
        self._give_timer.timeout.connect(self._give_one)

        # Здоровье читается опросом: его меняет игра, а не только эта панель.
        self._timer = QTimer(self)
        self._timer.setInterval(1000)
        self._timer.timeout.connect(self._poll_health)
        self._timer.timeout.connect(self._refresh_inventory)
        self._timer.start()

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setEnabled(False)
        return label

    def set_engine(self, engine) -> None:
        self._engine = engine
        self._pending.clear()
        self._give_timer.stop()
        self.inventory.clear()

    def _refresh_inventory(self) -> None:
        rows = self._engine.actor_inventory()
        self.inventory.clear()
        if not rows:
            self.btn_inventory.setEnabled(bool(self._engine.actor_position()))
            return

        self.btn_inventory.setEnabled(True)
        for row in rows:
            # Название игровое, секция техническая — нужны обе: по первому
            # предмет узнают в игре, по второй его выдают.
            name = row["name"] or row["section"]
            item = QListWidgetItem(f"{name}    [{row['section']}]")
            item.setToolTip(f"id {row['id']}")
            self.inventory.addItem(item)

    def _poll_health(self) -> None:
        if not self.isVisible():
            return
        got = self._engine.actor_health()
        enabled = got is not None
        for widget in (self.health, self.max_health, self.btn_health):
            widget.setEnabled(enabled)
        if not enabled:
            return
        current, maximum = got
        # Пока поле не в фокусе — показываем игру; в фокусе не перебиваем ввод.
        for widget, value in ((self.health, current), (self.max_health, maximum)):
            if not widget.hasFocus():
                widget.blockSignals(True)
                widget.setValue(value)
                widget.blockSignals(False)

    def _apply_health(self) -> None:
        ok = self._engine.actor_set_health(self.health.value(), self.max_health.value())
        self.status.setText(tr("applied") if ok else tr("needs a running level"))

    def _spawn(self) -> None:
        # Подпись пункта содержит ещё и класс, поэтому имя секции лежит в
        # userData; набранное руками секцией и является.
        text = self.item.currentText().strip()
        index = self.item.findText(text)
        section = (self.item.itemData(index) if index >= 0 else text) or text
        if not section:
            return

        # Проверка и для набранного руками: комбобокс уже отфильтрован, но поле
        # редактируемое, а цена ошибки — падение движка, а не пустой инвентарь.
        known = {entry.name for entry in spawnable_items(self._gamedata)}
        if known and section.strip().lower() not in known:
            self.status.setText(f"{section}: {tr('not an inventory item')}")
            return

        # По одному за такт, а не сотней подряд в одном обработчике:
        # `alife():create()` ставит объект в очередь спавна, а клиент разбирает
        # её по кадру за раз.
        #
        # И с проверкой, что предмет действительно лёг в инвентарь. Движок
        # теперь отказывает на секциях, которые нельзя заспавнить, вместо того
        # чтобы падать, — но отказывает молча для нас: alife():create() просто
        # возвращает nil, а причина уходит строкой в лог. Считаем прибавку и
        # останавливаем очередь на первом же предмете, который не дошёл: сотня
        # бесполезных попыток ничем не лучше одной.
        self._pending = [section] * max(1, self.count.value())
        self._inventory_mark = len(self._engine.actor_inventory())
        self._sent_since_check = 0
        self._sent = 0
        self._checked_first = False
        self._give_timer.start()
        self.status.setText(f"{section} x{len(self._pending)}: {tr('sending')}")

    GIVE_CHECK_EVERY = 5

    def _give_one(self) -> None:
        if not self._pending:
            self._give_timer.stop()
            self._refresh_inventory()
            return

        # Движок мог умереть посреди очереди — тогда остаток бессмыслен.
        if not self._engine.alive:
            self._pending.clear()
            self._give_timer.stop()
            return

        section = self._pending.pop()
        if not self._engine.spawn_item(section):
            self._pending.clear()
            self._give_timer.stop()
            self.status.setText(f"{section}: {tr('needs a running level')}")
            return

        left = len(self._pending)
        self._sent += 1
        self._sent_since_check += 1

        # Первый предмет проверяется отдельно и сразу, остальные — раз в пять:
        # если секция не спавнится вовсе, узнать об этом надо на первой попытке,
        # а не на пятой. Клиенту нужен кадр-другой, чтобы разобрать очередь
        # спавна, поэтому первую сверку делаем через такт.
        first_check = self._sent == 2 and not self._checked_first
        if first_check or self._sent_since_check >= self.GIVE_CHECK_EVERY:
            rows = self._engine.actor_inventory()
            grown = len(rows) - self._inventory_mark
            self._inventory_mark = len(rows)
            self._sent_since_check = 0
            self._checked_first = True
            self._refresh_inventory()
            # В консоль, а не только в статус: когда это опять сломается, по
            # логу должно быть видно, на какой секции и на каком счёте.
            print(f"[give] {section}: sent {self._sent}, inventory +{grown}")
            if grown <= 0:
                self._pending.clear()
                self._give_timer.stop()
                self.status.setText(f"{section}: {tr('inventory stopped accepting')}")
                return

        self.status.setText(f"{section}: {tr('sent')}" if not left
                            else f"{section}: {left} {tr('left to give')}")

    def set_gamedata(self, gamedata) -> None:
        self._gamedata = gamedata
        self.preview.set_textures_root(Path(gamedata) / "textures")
        self._lists_loaded = False
        self._lists.set_gamedata(gamedata)
        self._icon_data.set_gamedata(None)   # иконки - после списка, см. _on_lists

    def _load_lists(self) -> None:
        # И модели, и секции — это обход тысяч файлов: он идёт в фоне при первом
        # показе вкладки и кешируется до изменения gamedata (net1412).
        self._lists.ensure()
        self._icon_data.ensure()

    def _on_lists_failed(self, error) -> None:
        self.status.setText(f"{tr('could not read the resource set')}: {error}")

    def _on_lists(self, data) -> None:
        self._lists_loaded = True

        current = self.visual.currentText()
        self.visual.blockSignals(True)   # иначе предпросмотр дёргается на clear() и на первую модель списка
        self.visual.clear()
        self.visual.addItems(data["visuals"])
        self.visual.setCurrentText(current)
        self.visual.blockSignals(False)

        current = self.item.currentText()
        self.item.clear()
        # Только то, у чего есть inv_weight. Раньше здесь был весь список
        # предметов подряд, включая зоны, двери и точки перехода — а спавн
        # такого с actor:id() в родителях роняет движок в фабрике объектов,
        # и «падение при попытке добавить сотню» было именно этим, а не
        # темпом выдачи.
        #
        # Иконка и человеческое имя — чтобы выбирать глазами, а не вспоминать,
        # что wpn_ak74 это АКМ-74/2. Секция всё равно остаётся в подписи:
        # выдаём по ней, и набранное руками должно совпадать с показанным.
        for label, name in data["items"]:
            self.item.addItem(label, name)
        self.item.setCurrentText(current)

        # Иконки — отдельно и потом: список должен появиться сразу.
        self._icon_data.set_gamedata(self._gamedata)

    def _on_icons(self, pixels) -> None:
        icons = IconCache(self._gamedata, pixels)
        for index in range(self.item.count()):
            icon = icons.by_name(self.item.itemData(index))
            if icon is not None:
                self.item.setItemIcon(index, icon)

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._load_lists()

    def _preview_visual(self, path: str) -> None:
        """Показать выбранную модель. Путь в списке — как его ждёт движок:
        от meshes/, с обратными слэшами и без расширения."""
        path = path.strip()
        if not path or self._gamedata is None:
            self.preview.clear()
            return
        self.preview.show_model(Path(self._gamedata) / "meshes" / path.replace("\\", "/"))

    def _apply_visual(self) -> None:
        path = self.visual.currentText().strip()
        if not path:
            return
        ok = self._engine.actor_set_visual(path)
        # Отдельное сообщение про «нет такой модели»: движок теперь возвращает
        # false вместо падения, и это единственное место, где видно почему.
        if ok:
            self.status.setText(f"{path}: {tr('applied')}")
        else:
            self.status.setText(f"{path}: {tr('no such model, or no running level')}")

    def retranslate(self) -> None:
        self.btn_spawn.setText(tr("Give"))
        self.btn_visual.setText(tr("Apply"))
        self.btn_health.setText(tr("Apply"))
        self.btn_god.setText(tr("God mode"))
        self.btn_fun.setText(tr("Fun mode"))
        self.btn_fun.setToolTip(
            tr("Health stays real; stamina, carry weight, jump delay "
               "and the suit sprint ban do not"))
        self.btn_ammo.setText(tr("Unlimited ammo"))


class LevelsPanel(QWidget):
    """Уровни из графа игры. Переход — `jump_to_level`."""

    jumped = pyqtSignal(str)

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._loaded = False
        self._gamedata = None

        self.list = QListWidget()
        self.list.setIconSize(QSize(48, 48))
        self.list.itemDoubleClicked.connect(lambda _item: self._jump())

        self.btn_jump = QPushButton(tr("Jump"))
        self.btn_jump.clicked.connect(self._jump)
        self.btn_refresh = QPushButton(tr("Refresh"))
        self.btn_refresh.clicked.connect(self._refresh)

        row = QHBoxLayout()
        row.addWidget(self.btn_jump)
        row.addWidget(self.btn_refresh)
        row.addStretch(1)

        self.hint = QLabel(tr("Available once a level is running."))
        self.hint.setWordWrap(True)
        self.hint.setEnabled(False)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(6, 6, 6, 6)
        # net1412: уровни на диске и миниатюры карт читаются в фоне и кешируются.
        self.busy = BusyBar()
        self._disk: dict | None = None
        self._data = Binding(self, datasets.LEVELS, self._on_disk, self.busy)
        self._icons: dict[str, QIcon] = {}

        layout.addLayout(row)
        layout.addWidget(self.busy)
        layout.addWidget(self.list, 1)
        layout.addWidget(self.hint)

        # Граф игры доступен только после старта, поэтому список подтягивается
        # опросом, а не один раз при построении.
        self._timer = QTimer(self)
        self._timer.setInterval(2000)
        self._timer.timeout.connect(self._poll)
        self._timer.start()

    def set_engine(self, engine) -> None:
        self._engine = engine
        self._loaded = False
        self.list.clear()

    def set_gamedata(self, gamedata) -> None:
        """Откуда брать миниатюры карт. Меняется вместе с набором ресурсов."""
        self._gamedata = gamedata
        self._loaded = False
        self._disk = None
        self._icons = {}
        self.list.clear()
        self._data.set_gamedata(gamedata)

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._data.ensure()

    def _on_disk(self, data) -> None:
        """Список папок уровней и миниатюры приехали (или перечитаны после изменения)."""
        self._disk = data
        self._icons = {}
        self._loaded = False
        if self.isVisible():
            # Отложенно: ответ из памяти приходит прямо изнутри reload(), и
            # перестраивать список посреди его же построения нельзя.
            QTimer.singleShot(0, self.reload)

    def _icon(self, level: str):
        """Миниатюра карты уровня из кеша; None - карты нет или данные ещё едут."""
        level = level.lower()
        if level not in self._icons:
            pixels = (self._disk or {}).get("thumbs", {}).get(level)
            self._icons[level] = QIcon(QPixmap.fromImage(image_from(pixels))) if pixels else None
        return self._icons[level]

    def _poll(self) -> None:
        if self._loaded or not self.isVisible():
            return
        self.reload()

    def _refresh(self) -> None:
        """Кнопка: сверить папку уровней с диском сейчас, не дожидаясь смены окна."""
        from .loading import store

        store().recheck(force=True)
        self.reload()

    def reload(self) -> None:
        self._data.ensure()
        names = self._engine.level_list()
        if not names:
            return
        current = self._engine.level_name()
        self.list.clear()
        for name in names:
            item = QListWidgetItem(name)
            # Миниатюра карты уровня. Считается один раз на список и только для
            # тех, у кого карта есть: у служебных и тестовых уровней её нет, и
            # это нормально — строка просто останется без картинки.
            icon = self._icon(name)
            if icon is not None:
                item.setIcon(icon)
            if name == current:
                font = item.font()
                font.setBold(True)
                item.setFont(font)
                item.setText(f"{name}  ←")
            item.setData(Qt.ItemDataRole.UserRole, name)
            self.list.addItem(item)

        # net1406: уровни, которых нет в графе игры (сетевые карты mp_*), - отдельной группой
        # в конце. Переход на них - не jump_to_level, а запуск уровня без симуляции.
        known = {name.lower() for name in names}
        extra = [name for name in (self._disk or {}).get("disk", []) if name not in known]
        for name in extra:
            item = QListWidgetItem(f"{name}  · {tr('no game')}")
            item.setToolTip(tr("Not in the game graph: loads without the simulation, for a walk-through"))
            icon = self._icon(name)
            if icon is not None:
                item.setIcon(icon)
            if name == (current or "").lower():
                font = item.font()
                font.setBold(True)
                item.setFont(font)
            item.setData(Qt.ItemDataRole.UserRole, name)
            item.setData(Qt.ItemDataRole.UserRole + 1, True)
            self.list.addItem(item)
        # Пока уровни с диска не приехали, список считается недостроенным: опрос
        # перестроит его ещё раз, когда данные появятся (или сразу из _on_disk).
        self._loaded = self._disk is not None or self._gamedata is None
        hint = f"{len(names)} · {tr('from the game graph')}"
        if extra:
            hint += f"; {len(extra)} · {tr('no game')}"
        self.hint.setText(hint)

    def _jump(self) -> None:
        item = self.list.currentItem()
        if item is None:
            return
        name = item.data(Qt.ItemDataRole.UserRole) or item.text()
        if item.data(Qt.ItemDataRole.UserRole + 1):
            self._engine.load_level_free(name)   # уровня нет в графе игры - без симуляции
            self._loaded = False                 # граф после этого другой (или пуст): список перечитать
        else:
            self._engine.jump_to_level(name)
        self.jumped.emit(name)

    def retranslate(self) -> None:
        self.btn_jump.setText(tr("Jump"))
        self.btn_refresh.setText(tr("Refresh"))
