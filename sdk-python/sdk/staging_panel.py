"""Вкладка «Постановка»: NPC с отключённым ИИ и очередь действий.

Ничего из этого не пришлось изобретать. В движке с 2004 года есть
`CScriptEntity`, забирающий объект у ИИ, и `CScriptEntityAction`, собирающий
перемещение, направление взгляда и анимацию в один шаг очереди. Не было только
входа снаружи скриптового движка — экспорты `xrsdk_npc_*` и есть этот вход.

Три списка здесь читаются с диска и у движка, а не задаются в коде, и это не
педантизм: придуманная секция падает в фабрике объектов, а придуманная анимация
— в `CKinematicsAnimated::ID_Cycle`. Оба падения фатальные.

Про «не слушают команд». За словом «NPC» стоят два разных канала анимации.
Монстру движок проигрывает то, что лежит в очереди `CScriptEntity`. Сталкер туда
не доходит вовсе: `CCustomMonster::UpdateCL` не зовёт `CScriptEntity::UpdateCL`,
а `CStalkerAnimationManager` каждый кадр пересчитывает позы заново — всё, что
проиграно под ним, стирается в том же кадре. У сталкеров для этого своя очередь,
`add_script_animation`, и это единственный канал, с которым менеджер не спорит.
Плюс сам захват: пока на объекте висит lua-биндер, `xr_motivator` каждый апдейт
выдаёт свои команды, а `SetScriptControl` отказывается менять владельца напрямую
и пишет об этом только в лог. Поэтому «Забрать» снимает биндер, отпускает
прежнего владельца и лишь потом берёт объект себе — и возвращает правду о том,
получилось ли.
"""

from __future__ import annotations

from pathlib import Path

from dataclasses import dataclass, field

from PyQt6.QtCore import QEvent, Qt, QTimer
from PyQt6.QtGui import QBrush, QColor
from PyQt6.QtWidgets import (
    QComboBox, QGroupBox, QHBoxLayout, QLabel, QLineEdit, QListWidget,
    QListWidgetItem, QPlainTextEdit, QPushButton, QScrollArea, QSlider,
    QSplitter, QVBoxLayout, QWidget,
)

from . import localization
from .gamedata import (carriables as carriable_items,
                       creatures as spawnable_creatures,
                       scan_sounds, scan_visuals)
from .i18n import tr
from .model_preview import ModelPreview
from .widgets import in_background, searchable


@dataclass
class Npc:
    engine_id: int
    section: str
    taken: bool = False
    animations: list[str] = field(default_factory=list)
    # То, что пришло из движка последним обновлением списка: имя, группировка,
    # ранг, здоровье, расстояние. Держим целиком, чтобы подсказка и строка
    # брали одно и то же и не расходились.
    info: dict = field(default_factory=dict)


class StagingPanel(QWidget):
    VOICE_LIMIT = 300  # больше в списке всё равно не просматривают

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._npcs: list[Npc] = []
        self._gamedata = None
        self._sections_loaded = False
        self._sounds: list[str] = []
        self._loader = None
        self._nearby_signature: list = []
        # Идёт ли сейчас автообновление списка. Пока идёт, выбор в движке не
        # трогаем: он принадлежит человеку и режиму правки, а не таймеру.
        self._refreshing = False
        # Кого показывали в последний раз. Нужен, чтобы отличить смену строки
        # человеком от программной переустановки на автообновлении.
        self._selected_id = -1
        # Сняли ли выбор вручную. Без этого автообновление через секунду
        # возвращало бы выделение на первую строку, и снять его было бы нельзя.
        self._deselected = False
        # Кого мы одолжили - все, кто ждёт команд. Раньше ровно один: выбор
        # второго возвращал первого. Оказалось, что для съёмки нужно как раз
        # наоборот: расставить нескольких по очереди, и чтобы каждый стоял и
        # ждал, пока его явно не отпустят правой кнопкой. Чтобы «полкарты стоит
        # и не помнит почему» не случилось, ждущие подсвечены в списке.
        self._borrowed: set[int] = set()

        # -- кто рядом
        #
        # Спавн отсюда убран: он теперь в Спавнере, и держать две двери в одну
        # комнату незачем. Здесь занимаются теми, кто УЖЕ есть, и список ведёт
        # себя соответственно - обновляется сам, а не по кнопке.
        self.radius = QComboBox()
        for metres in (15, 30, 60, 120, 0):
            self.radius.addItem(tr("everyone on the level") if metres == 0
                                else f"{metres} {tr('m')}", metres)
        self.radius.setCurrentIndex(1)
        self.radius.currentIndexChanged.connect(lambda _i: self._refresh_nearby())

        radius_row = QHBoxLayout()
        radius_row.addWidget(QLabel(tr("Around the actor")))
        radius_row.addWidget(self.radius, 1)

        spawn_box = QGroupBox(tr("Who is nearby"))
        spawn_layout = QVBoxLayout(spawn_box)
        spawn_layout.addLayout(radius_row)
        self.section_count = self._note("")
        spawn_layout.addWidget(self.section_count)

        # -- список
        self.list = QListWidget()
        self.list.currentRowChanged.connect(self._select)
        # Наведение подсвечивает персонажа в игре: по строке «сталкер» понять,
        # кто из десятка стоящих вокруг имеется в виду, невозможно.
        self.list.setMouseTracking(True)
        self.list.itemEntered.connect(self._hover)
        self.list.viewport().installEventFilter(self)

        # Кнопок «взять», «отпустить», «забыть» больше нет: взятие делает
        # ЛКМ по строке, отпуск - ПКМ, далёкие сами уходят из списка.

        # -- состояние: здоровье, инвентарь, руки
        #
        # Всё в одной коробке и рядом со списком: постановка кадра - это одно
        # движение мысли («этот, раненый, с ножом»), а не три вкладки.
        # Ноль-сто, а не ноль-единица. Движок хранит долю, но человек мыслит
        # процентами: «поставь семьдесят» произносится, «поставь ноль семь» -
        # нет. Пересчёт в долю живёт в одном месте, при отправке.
        self.health = QSlider(Qt.Orientation.Horizontal)
        self.health.setRange(0, 100)
        self.health.setSingleStep(5)
        self.health.setPageStep(10)
        self.health_value = QLabel("0")
        self.health_value.setMinimumWidth(32)
        self.health_value.setAlignment(Qt.AlignmentFlag.AlignRight
                                       | Qt.AlignmentFlag.AlignVCenter)
        self.health.valueChanged.connect(
            lambda v: self.health_value.setText(str(v)))
        self.btn_health = QPushButton(tr("Set"))
        self.btn_health.clicked.connect(self._apply_health)

        self.btn_freeze = QPushButton(tr("Freeze"))
        self.btn_freeze.setCheckable(True)
        self.btn_freeze.setToolTip(
            tr("Hold the pose the animation ended on, instead of falling back to idle"))
        self.btn_freeze.toggled.connect(self._toggle_freeze)

        health_row = QHBoxLayout()
        health_row.addWidget(QLabel(tr("Health")))
        health_row.addWidget(self.health, 1)
        health_row.addWidget(self.health_value)
        health_row.addWidget(self.btn_health)
        health_row.addStretch(1)
        health_row.addWidget(self.btn_freeze)

        self.visual = searchable(QComboBox())
        self.btn_visual = QPushButton(tr("Apply"))
        self.btn_visual.clicked.connect(self._apply_visual)

        visual_row = QHBoxLayout()
        visual_row.addWidget(QLabel(tr("Model")))
        visual_row.addWidget(self.visual, 1)
        visual_row.addWidget(self.btn_visual)

        # Предпросмотр рядом с выбором: смотреть на модель до того, как её
        # применили, а не после.
        self.preview = ModelPreview()
        self.visual.currentTextChanged.connect(self._preview_visual)

        self.inventory = QListWidget()
        self.inventory.setMaximumHeight(140)
        self.inventory.itemDoubleClicked.connect(lambda _item: self._to_hands())

        self.give = searchable(QComboBox())
        self.btn_give = QPushButton(tr("Give"))
        self.btn_give.clicked.connect(self._give)
        self.btn_hands = QPushButton(tr("To hands"))
        self.btn_hands.setToolTip(tr("Double-clicking a line does the same"))
        self.btn_hands.clicked.connect(self._to_hands)
        self.btn_drop = QPushButton(tr("Destroy"))
        self.btn_drop.setToolTip(
            tr("Removes it from the shot entirely - a dropped item stays underfoot"))
        self.btn_drop.clicked.connect(self._drop)

        give_row = QHBoxLayout()
        give_row.addWidget(self.give, 1)
        give_row.addWidget(self.btn_give)

        item_row = QHBoxLayout()
        item_row.addWidget(self.btn_hands)
        item_row.addWidget(self.btn_drop)
        item_row.addStretch(1)

        self.state_box = QGroupBox(tr("State and inventory"))
        state_layout = QVBoxLayout(self.state_box)
        state_layout.addLayout(health_row)
        state_layout.addLayout(visual_row)
        state_layout.addWidget(self.preview)
        state_layout.addLayout(give_row)
        state_layout.addWidget(self.inventory)
        state_layout.addLayout(item_row)

        # -- реплика
        #
        # Шестнадцать тысяч файлов списком не покажешь, поэтому здесь только
        # фильтр и то, что он нашёл. Начальное «characters_voice» — потому что
        # реплики диалогов лежат именно там во всех трёх играх, а искать
        # начинают с них.
        self.voice_filter = QLineEdit()
        self.voice_filter.setPlaceholderText(tr("filter sounds"))
        self.voice_filter.setText("characters_voice")
        self.voice_filter.textChanged.connect(self._filter_sounds)

        self.voice_list = QListWidget()
        self.voice_list.setMaximumHeight(120)
        self.voice_list.itemDoubleClicked.connect(lambda _item: self._say())

        self.voice_count = QLabel()
        self.voice_count.setStyleSheet("color: palette(mid);")

        self.btn_say = QPushButton(tr("Say"))
        self.btn_say.clicked.connect(self._say)
        self.btn_say_stop = QPushButton(tr("Stop"))
        self.btn_say_stop.clicked.connect(self._say_stop)

        voice_row = QHBoxLayout()
        voice_row.addWidget(self.voice_count, 1)
        voice_row.addWidget(self.btn_say)
        voice_row.addWidget(self.btn_say_stop)

        self.voice_box = QGroupBox(tr("Voice line"))
        voice_layout = QVBoxLayout(self.voice_box)
        voice_layout.addWidget(self.voice_filter)
        voice_layout.addWidget(self.voice_list)
        voice_layout.addLayout(voice_row)

        # -- анимация
        #
        # Отдельной коробки со списком анимаций больше нет: тот же список уже
        # есть под моделью в предпросмотре, и выбранное там сразу видно на
        # картинке. Кнопка «применить» стоит рядом с ним - ставит на живого
        # персонажа то, что сейчас крутится в предпросмотре.
        self.btn_apply = QPushButton(tr("Apply"))
        self.btn_apply.setToolTip(
            tr("Plays the selected animation on the character right away"))
        self.btn_apply.clicked.connect(self._apply_animation)
        self.preview.add_control(self.btn_apply)

        self.status = QLabel()
        self.status.setWordWrap(True)

        # Всё содержимое — внутрь прокрутки. Коробок стало шесть, и в узкой
        # панели нижние просто не помещаются: без прокрутки Qt сжимает их до
        # нечитаемого, а не прячет.
        inner = QWidget()
        inner_layout = QVBoxLayout(inner)
        inner_layout.setContentsMargins(0, 0, 0, 0)
        inner_layout.addWidget(spawn_box)
        inner_layout.addWidget(self.list)
        inner_layout.addWidget(self.state_box)
        inner_layout.addWidget(self.voice_box)
        inner_layout.addStretch(1)

        scroll = QScrollArea()
        scroll.setWidget(inner)
        scroll.setWidgetResizable(True)
        scroll.setFrameShape(QScrollArea.Shape.NoFrame)
        # По горизонтали не прокручиваем: содержимое должно сжиматься по ширине
        # панели, а ездить — только вверх-вниз.
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        inner.setMinimumWidth(320)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(scroll, 1)
        layout.addWidget(self.status)

        # Состояние объекта живёт в движке и меняется без нашего участия;
        # опрашиваем его, только пока вкладка на экране.
        self._info_timer = QTimer(self)
        self._info_timer.setInterval(1000)
        self._info_timer.timeout.connect(self._refresh_info)

        # Состав вокруг актёра меняется сам: кто-то подошёл, кого-то убили.
        # Раз в секунду и только пока вкладка на экране.
        self._nearby_timer = QTimer(self)
        self._nearby_timer.setInterval(1000)
        self._nearby_timer.timeout.connect(self._refresh_nearby)

        self._set_enabled(False)

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setEnabled(False)
        return label

    # -- жизненный цикл ----------------------------------------------------

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._load_sections()
        self._info_timer.start()
        self._nearby_timer.start()
        self._refresh_nearby()

    def hideEvent(self, event):  # noqa: N802 - именование Qt
        super().hideEvent(event)
        self._info_timer.stop()
        self._nearby_timer.stop()
        self._engine.highlight(-1)
        # Одолженных при уходе с вкладки НЕ отпускаем: их расставили ради
        # кадра, а кадр снимают с другой вкладки. Отпускает только правая
        # кнопка, и ждущие подсвечены в списке, чтобы о них не забыли.

    @property
    def cast(self):
        """То, что панель держит. Наружу — для сборки сценария."""
        return list(self._npcs)

    def set_engine(self, engine) -> None:
        self._engine = engine
        self._npcs.clear()
        self.list.clear()
        self._borrowed.clear()
        self._set_enabled(False)

    def set_gamedata(self, gamedata) -> None:
        self._gamedata = gamedata
        self._sections_loaded = False
        self.preview.set_textures_root(Path(gamedata) / "textures")
        if self.isVisible():
            self._load_sections()

    def _load_sections(self) -> None:
        """Всё тяжёлое — в фоне.

        Здесь сходятся три обхода gamedata: конфиги, модели и звуки. Последний
        на Тени Чернобыля перебирает шестнадцать тысяч файлов и занимает сорок
        секунд — в обработчике showEvent это ровно сорок секунд неотвечающего
        окна. Панель показывается сразу и наполняется, когда поток закончит.
        """
        if self._sections_loaded or self._gamedata is None:
            return
        self._sections_loaded = True

        gamedata = self._gamedata
        self.section_count.setText(tr("reading the resource set..."))

        def work():
            # Всё, что трогает диск, — здесь. Обратно уходят готовые списки:
            # виджеты из чужого потока трогать нельзя.
            creatures = spawnable_creatures(gamedata)
            return {
                "visuals": scan_visuals(gamedata),
                "sounds": scan_sounds(gamedata),
                "items": [(localization.labelled(gamedata, i), i.name)
                          for i in carriable_items(gamedata)],
                "creatures": [(f"{localization.labelled(gamedata, c)}   ({c.clsid})", c.name)
                              for c in creatures],
                "creature_count": len(creatures),
            }

        self._loader = in_background(work, self._on_sections_loaded)

    def _on_sections_loaded(self, result) -> None:
        if isinstance(result, Exception):
            self.section_count.setText(f"{tr('could not read the resource set')}: {result}")
            self._sections_loaded = False   # дать повторить при следующем показе
            return

        # Сигналы гасим: currentTextChanged подключён к предпросмотру, и
        # clear() с addItems() дёргали его дважды - сначала пустым путём, потом
        # ПЕРВОЙ моделью списка. Список приезжает из потока, то есть уже после
        # того, как персонажа выбрали, и первая модель ложилась поверх его
        # собственной. Это и читалось как «по умолчанию стоит не тот».
        self.visual.blockSignals(True)
        self.visual.clear()
        self.visual.addItems(result["visuals"])
        self.visual.blockSignals(False)

        npc = self._current
        if npc is not None:
            self._show_current_visual(npc)

        self._sounds = result["sounds"]
        self._filter_sounds(self.voice_filter.text())

        self.give.clear()
        for label, name in result["items"]:
            self.give.addItem(label, name)


    # -- состав ------------------------------------------------------------

    @property
    def _current(self) -> Npc | None:
        index = self.list.currentRow()
        return self._npcs[index] if 0 <= index < len(self._npcs) else None

    SPAWN_REACH = 6.0   # метров перед игроком, если стены нет
    SPAWN_MARGIN = 0.8  # отступ от стены, чтобы не родить объект внутри неё

    def _spawn_point(self):
        """Куда ставить: перед игроком по взгляду, но не за препятствием.

        Раньше объект появлялся ровно в точке камеры — то есть внутри игрока.
        Луч в центр кадра даёт и направление, и расстояние до первого, во что
        он упрётся; если упёрся ближе шести метров, отходим от преграды.
        """
        view = self._engine.view()
        if view is None:
            return None
        position, forward = view

        reach = self.SPAWN_REACH
        hit = self._engine.pick(0.5, 0.5)
        if hit is not None:
            _id, at = hit
            distance = sum((a - b) ** 2 for a, b in zip(at, position)) ** 0.5
            if distance < reach:
                reach = max(0.5, distance - self.SPAWN_MARGIN)

        return tuple(position[i] + forward[i] * reach for i in range(3))

    def _camera(self):
        """Положение и направление активной камеры — любой, не только SDK."""
        return self._engine.view()

    def _add(self, npc: Npc, note: str = "") -> None:
        self._npcs.append(npc)
        self.list.addItem(QListWidgetItem(f"[{npc.engine_id}]  {npc.section}"))
        self.list.setCurrentRow(len(self._npcs) - 1)
        if note:
            self.status.setText(note)

    def _refresh_nearby(self) -> None:
        """Пересобрать список живых вокруг актёра.

        Зовётся по таймеру, а не кнопкой. Кнопка «подобрать ближайших» была
        честной, пока список считался составом сцены; теперь это просто окно в
        мир, а окно не открывают нажатием.

        Выбранного сохраняем по id: обновление раз в секунду, сбрасывающее
        выбор, сделало бы панель непригодной для работы.
        """
        if not self._engine.alive:
            return

        keep = self._current.engine_id if self._current is not None else -1
        radius = float(self.radius.currentData() or 0)
        rows = sorted(self._engine.npc_nearby(radius), key=lambda r: r.get("distance", 0.0))

        # Ничего не изменилось - не трогаем список вовсе: перестроение сбивает
        # прокрутку и мигает под курсором.
        signature = [(r["id"], round(r.get("health", 0.0), 2)) for r in rows]
        if signature == self._nearby_signature:
            return
        self._nearby_signature = signature

        # Записи переиспользуем по id, а не создаём заново. В Npc лежит
        # разобранный скелет - у сталкера это две с половиной тысячи имён, - и
        # пересоздание объекта сбрасывало разбор на каждом обновлении: список
        # анимаций перечитывался у движка и перестраивался раз в секунду.
        previous = {npc.engine_id: npc for npc in self._npcs}

        self._refreshing = True
        self.list.blockSignals(True)
        self.list.clear()
        self._npcs = []
        for row in rows:
            npc = previous.get(row["id"])
            if npc is None:
                npc = Npc(row["id"], row["section"] or row["name"])
            npc.info = row
            self._npcs.append(npc)
            self.list.addItem(self._row(row))
        self._mark_rows()
        self.list.blockSignals(False)

        index = next((i for i, n in enumerate(self._npcs) if n.engine_id == keep), -1)
        if index >= 0:
            self.list.setCurrentRow(index)
        else:
            # Сами не выбираем никого - ни первого, ни любого. Пока человек не
            # ткнул в строку, настроек быть не должно: панель показывает работу
            # с КОНКРЕТНЫМ персонажем, а не с кем-то из списка. Раньше здесь
            # автоматически бралась первая строка, и настройки появлялись до
            # всякого выбора.
            self.list.setCurrentRow(-1)
            self._select(-1)

        self._refreshing = False
        self.section_count.setText(f"{len(rows)} {tr('alive around')}")

    def _row(self, row: dict) -> QListWidgetItem:
        """Строка списка: имя, группировка, ранг, здоровье, расстояние.

        Раньше здесь было условное «stalker», и десять сталкеров выглядели
        десятью одинаковыми строками - выбрать среди них было нечего.
        """
        name = row.get("name") or row.get("section") or "?"
        bits = [b for b in (row.get("community"), row.get("rank")) if b]
        health = int(round(row.get("health", 0.0) * 100))
        title = name if not bits else f"{name}  ·  {' / '.join(bits)}"
        item = QListWidgetItem(f"{title}   {health}%   {row.get('distance', 0.0):.0f} м")
        item.setData(Qt.ItemDataRole.UserRole, row["id"])
        # Подробности - в подсказке, а не в отдельном окне: то окно занимало
        # место постоянно, а нужно оно на секунду и по одному персонажу.
        item.setToolTip(self._describe(row))   # дёшево; полное - при наведении
        return item

    def _describe(self, row: dict) -> str:
        """Короткая подсказка из того, что уже пришло со списком.

        Без обращений в движок: строится для КАЖДОЙ строки на каждом обновлении
        списка, а обновление идёт раз в секунду. Раньше здесь стоял npc_info -
        два вызова в движок на строку, то есть десятки вызовов в секунду ради
        текста, который прочитают у одной строки, да и то не всегда.
        """
        health = int(round(row.get("health", 0.0) * 100))
        lines = [f"id {row['id']}", row.get("section", ""),
                 f"{tr('health')}: {health}%"]
        return "\n".join(line for line in lines if line)

    def _describe_full(self, npc_id: int) -> str:
        """Подробности из движка. Зовётся при наведении на строку, один раз."""
        rows = self._engine.npc_info(int(npc_id))
        if not rows:
            return ""
        return "\n".join(f"{k}: {v}" for k, v in rows.items())

    # Роль под отметку «подробности уже добраны»: подсказка собирается один раз
    # на строку, а строки живут до следующего перестроения списка.
    TOOLTIP_READY = Qt.ItemDataRole.UserRole + 1

    def _hover(self, item) -> None:
        """Наведение подсвечивает персонажа в игре зелёной рамкой."""
        npc_id = item.data(Qt.ItemDataRole.UserRole) if item is not None else None
        self._engine.highlight(int(npc_id) if npc_id is not None else -1)

        if item is None or npc_id is None or item.data(self.TOOLTIP_READY):
            return
        details = self._describe_full(npc_id)
        if details:
            item.setToolTip(f"{item.toolTip()}\n\n{details}")
        item.setData(self.TOOLTIP_READY, True)

    def eventFilter(self, obj, event):  # noqa: N802 - именование Qt
        if obj is self.list.viewport():
            # Ушли курсором со списка - гасим подсветку. Без этого рамка
            # остаётся висеть на последнем, над кем проходили, и попадает в кадр.
            if event.type() == QEvent.Type.Leave:
                self._engine.highlight(-1)
            elif (event.type() == QEvent.Type.MouseButtonPress
                  and event.button() == Qt.MouseButton.RightButton):
                self._deselect()
                return True   # своё меню списку не показываем
        return False

    def _deselect(self) -> None:
        """Снять выбор правой кнопкой.

        Раньше выбор снимался только выбором кого-то другого - то есть никак.

        Персонаж возвращается своей схеме - ровно то, ради чего снимают
        выбор: «поработал с ним, отпустил, он пошёл по своим делам». Раньше
        здесь было наоборот, но тогда взятие было необратимым и повторный выбор
        ничего не брал; теперь выбор берёт сам, и отпускать безопасно.
        """
        # Правая кнопка отпускает ТОГО, кто выбран. Остальные ждущие стоят:
        # их расставляли по одному, и отпускать тоже по одному. Без выбора
        # правая кнопка отпускает всех - иначе до них не добраться.
        npc = self._current
        if npc is not None and npc.engine_id in self._borrowed:
            self._let_go(npc.engine_id)
        elif npc is None and self._borrowed:
            for npc_id in list(self._borrowed):
                self._let_go(npc_id)
            self.status.setText(tr("everyone released"))
        self._deselected = True
        self.list.setCurrentRow(-1)
        self.list.clearSelection()
        self._engine.select(-1)
        self._engine.highlight(-1)
        self.preview.clear()

    def _sync_state(self, npc) -> None:
        """Здоровье, замирание и инвентарь — то, что меняется без нас.

        Инвентарь читается не сразу, а следующим тактом. Он идёт из движка
        построчно и перестраивает список; при выборе персонажа это как раз тот
        микрофриз, который на этой вкладке уже приходилось лечить, — и я вернул
        его сюда, повесив чтение на выбор. Здоровье и заморозка дёшевы и
        читаются сразу, потому что от них зависит, что показывают поля.
        """
        self._sync_condition(npc)
        if npc is not None:
            QTimer.singleShot(0, lambda n=npc: self._refresh_inventory(n))

    def _sync_condition(self, npc) -> None:
        """Только здоровье и замирание — то, что можно спрашивать раз в секунду.

        Отдельно от инвентаря намеренно: инвентарь читается построчно из движка
        и перестраивает список, а делать это каждую секунду — тот самый фриз,
        из-за которого вкладку уже приходилось чинить.
        """
        if npc is None:
            return
        self.btn_freeze.blockSignals(True)
        self.btn_freeze.setChecked(self._engine.npc_frozen(npc.engine_id))
        self.btn_freeze.blockSignals(False)

        # Поле показывает то, что есть сейчас. Пока оно стояло на нуле, «задать»
        # означало «убить»: значение из поля уходило в движок как есть.
        health = self._engine.npc_get_health(npc.engine_id)
        if health is not None and not self.health.hasFocus():
            self.health.blockSignals(True)
            self.health.setValue(int(round(health * 100)))
            self.health.blockSignals(False)
            self.health_value.setText(str(self.health.value()))

    def _select(self, _index: int) -> None:
        npc = self._current
        self._set_enabled(npc is not None)

        # Автообновление списка раз в секунду переустанавливает строку
        # программно, и до сих пор это тянуло за собой всю тяжёлую часть выбора:
        # разбор скелета, перезагрузку модели в предпросмотре (с распаковкой
        # текстур) и приказ персонажу повернуться. Раз в секунду, из потока,
        # который тем же таймером качает кадры движка, - отсюда и микрофризы.
        #
        # Если персонаж тот же, повторять нечего: живые величины - здоровье и
        # заморозку - добирает _refresh_info по своему таймеру.
        if self._refreshing and npc is not None and npc.engine_id == self._selected_id:
            return
        self._selected_id = npc.engine_id if npc is not None else -1
        if npc is not None and not self._refreshing:
            self._deselected = False
            # Взятие под управление делает _acknowledge - последним действием
            # перед приказом, после всех отпусков. Здесь его нет нарочно.

        # Здоровье и заморозка меняются без нас, поэтому читаются у движка при
        # каждом выборе. Раньше _sync_state существовал, но его никто не звал —
        # отсюда и «здоровье стоит на нуле»: поле показывало не состояние НПС, а
        # своё начальное значение, и «задать» отправляло этот ноль в движок.
        self._sync_state(npc)
        if npc is None:
            return
        self._load_animations(npc)
        self._refresh_info()
        self._show_current_visual(npc)

        # Рамка вокруг выбранного — чтобы не искать его глазами среди
        # одинаковых силуэтов. Но НЕ во время автообновления списка: оно идёт
        # раз в секунду и переустанавливало бы выбор в движке, отбирая его у
        # режима правки. Именно поэтому в зажиме оказывался не тот, кого взяли.
        if not self._refreshing:
            self._engine.select(npc.engine_id)
        self._acknowledge(npc)

    # Ближе этого подходить не просим: персонаж, вставший вплотную, загораживает
    # собой кадр, ради которого его и выбирали.
    ACKNOWLEDGE_NEAR = 4.0

    def _let_go(self, npc_id: int) -> None:
        """Вернуть персонажа его схеме и снять отметку ожидания."""
        self._engine.npc_hold(npc_id, False)
        self._engine.npc_script(npc_id, False)
        self._borrowed.discard(npc_id)
        for npc in self._npcs:
            if npc.engine_id == npc_id:
                npc.taken = False
        self._mark_rows()

    # Ждущие команд - тёплым цветом и точкой впереди: они стоят по нашей воле,
    # и это должно быть видно, даже когда выбран кто-то другой.
    WAITING = QColor(255, 190, 60)

    def _mark_rows(self) -> None:
        for index in range(self.list.count()):
            item = self.list.item(index)
            npc_id = item.data(Qt.ItemDataRole.UserRole)
            waiting = npc_id is not None and int(npc_id) in self._borrowed
            text = item.text()
            if text.startswith("● "):
                text = text[2:]
            item.setText(f"● {text}" if waiting else text)
            item.setForeground(QBrush(self.WAITING) if waiting else QBrush())

    def _acknowledge(self, npc) -> None:
        """Подтверждение выбора: персонаж поворачивается к камере.

        А если он далеко — сначала подходит. Это не украшение: выбрав строку в
        списке, надо убедиться, что выбран именно тот, кого видно, и что он
        слушается. Поворот отвечает на оба вопроса разом.

        Работает только под скриптовым управлением: без него анимационный
        менеджер сталкера перепишет позу тем же кадром, и подтверждения не
        будет. Молча брать персонажа под управление нельзя — это односторонняя
        операция, о ней предупреждает отдельная кнопка.
        """
        # Одалживаем персонажа на время команды: без этого враждебный будет
        # стрелять вместо того, чтобы повернуться, а любой другой — продолжать
        # свой маршрут и спорить с нашим приказом.
        # Прежних НЕ отпускаем: кого выбрали - тот и ждёт, пока его не
        # отпустят правой кнопкой. Так расставляют несколько человек по кадру.
        self._borrowed.add(npc.engine_id)
        self._mark_rows()
        self._engine.npc_hold(npc.engine_id, True)

        # Очередь действий разбирает CScriptEntity, и только когда он у руля.
        # Одалживание его больше не берёт: попытка делать это на каждый клик
        # отцепляла скриптовый биндер и роняла схемы Чистого неба. Значит,
        # «повернуться» и «подойти» работают после кнопки «Взять под
        # управление» — она предупреждает о необратимости, и это честнее, чем
        # делать то же самое молча.
        # Взятие под управление - ЗДЕСЬ, последним перед приказом. Лог показал:
        # взятие в начале _select отвечало «ok», а к моменту приказа контроля уже
        # не было (control=0) - между ними отпуск прежнего, одалживание нового и
        # опросы состояния. Кто именно снимал контроль, искать дороже, чем
        # сделать порядок железным: отпустить прежнего, одолжить нового, взять
        # нового, приказать. Повторное взятие уже взятого безвредно.
        if not self._engine.npc_script(npc.engine_id, True):
            npc.taken = False
            self.status.setText(tr("the engine refused to hand the object over"))
            return
        npc.taken = True

        view = self._engine.view()
        if not view:
            return

        (cx, cy, cz), _direction = view
        distance = float(npc.info.get("distance", 0.0))

        move_to = None
        if distance > self.ACKNOWLEDGE_NEAR:
            # Цель - не под актёром, а в ACKNOWLEDGE_NEAR метрах от него, по
            # прямой к персонажу. Под актёра сталкеру не дойти: он вставал у
            # ближайшего достижимого узла - в логе это было 7.4 м - и приказ
            # никогда не завершался. Точка на отрезке между двумя стоящими на
            # земле - на сетке проходимости почти всегда; если нет, движок
            # откажет строкой в логе, а не вылетом.
            actor = self._engine.actor_position()
            mine = self._engine.npc_position(npc.engine_id)
            if actor and mine:
                dx, dy, dz = mine[0] - actor[0], mine[1] - actor[1], mine[2] - actor[2]
                length = (dx * dx + dy * dy + dz * dz) ** 0.5 or 1.0
                k = self.ACKNOWLEDGE_NEAR / length
                move_to = (actor[0] + dx * k, actor[1] + dy * k, actor[2] + dz * k)
            else:
                move_to = actor

        ok = self._engine.npc_action(npc.engine_id, move_to=move_to, look_at=(cx, cy, cz))
        # Пишем, что именно ушло в движок: «не подходит» может означать и
        # «команда не отправилась», и «отправилась, но не исполнена», а это
        # разные поломки в разных местах.
        self.status.setText(
            f"[{npc.engine_id}] {tr('distance')} {distance:.1f} "
            f"{tr('walk')}={'да' if move_to else 'нет'} {tr('accepted')}={'да' if ok else 'нет'}")

    def _set_enabled(self, on: bool) -> None:
        for widget in (self.health, self.btn_health, self.btn_freeze, self.give,
                       self.btn_give, self.inventory, self.btn_hands, self.btn_drop,
                       self.voice_filter, self.voice_list, self.btn_say, self.btn_say_stop,
                       self.visual, self.btn_visual):
            widget.setEnabled(on)
        # Не гасим, а прячем. Погашенные поля читаются как «сломалось»;
        # спрятанные - как «сначала выбери, с кем работаешь», а это и есть
        # то, что происходит.
        for box in (self.state_box, self.voice_box):
            box.setVisible(on)
        # «Заморозить» спрятана: не пригодилась. Состояние заморозки при этом
        # читается у движка (_sync_condition), поэтому сама кнопка остаётся.
        self.btn_freeze.setVisible(False)

        if not on:
            self._set_step_enabled(False)
            self.inventory.clear()

    # -- реплика -----------------------------------------------------------

    def _filter_sounds(self, text: str) -> None:
        self.voice_list.clear()
        needle = text.strip().lower()
        if len(needle) < 3:
            # Ниже трёх букв выборка бессмысленна: она либо пуста, либо в ней
            # тысячи строк, и заполнение списка вешает окно на секунды.
            self.voice_count.setText(tr("type at least three characters"))
            return

        found = [name for name in self._sounds if needle in name.lower()]
        shown = found[:self.VOICE_LIMIT]
        self.voice_list.addItems(shown)
        self.voice_count.setText(f"{len(shown)} / {len(found)}"
                                 if len(shown) < len(found) else str(len(found)))

    def _chosen_sound(self) -> str:
        row = self.voice_list.currentItem()
        return row.text() if row is not None else ""

    def _say(self) -> None:
        npc = self._current
        sound = self._chosen_sound()
        if npc is None or not sound:
            return
        ok = self._engine.npc_say(npc.engine_id, sound)
        self.status.setText(sound if ok else tr("refused"))

    def _say_stop(self) -> None:
        npc = self._current
        if npc is not None:
            self._engine.npc_say_stop(npc.engine_id)

    # -- состояние ---------------------------------------------------------

    def _show_current_visual(self, npc) -> None:
        """Открыть предпросмотр на той модели, что на персонаже сейчас.

        Первая строка длинного списка не значит ничего: смотреть приходят на
        конкретного персонажа, и «до» должно быть настоящим, иначе сравнивать
        не с чем.
        """
        rows = self._engine.npc_info(npc.engine_id)
        visual = (rows or {}).get("visual", "").strip()
        if not visual:
            return
        # Список визуалов хранит пути без расширения — приводим к тому же виду.
        if visual.lower().endswith(".ogf"):
            visual = visual[:-4]
        self.visual.blockSignals(True)
        self.visual.setCurrentText(visual)
        self.visual.blockSignals(False)
        self._preview_visual(visual)

    def _preview_visual(self, path: str) -> None:
        """Показать выбранную модель. Путь в списке — как его ждёт движок:
        от meshes/, с обратными слэшами и без расширения."""
        path = path.strip()
        if not path or self._gamedata is None:
            self.preview.clear()
            return
        self.preview.show_model(Path(self._gamedata) / "meshes" / path.replace("\\", "/"))

    def _apply_visual(self) -> None:
        npc = self._current
        path = self.visual.currentText().strip()
        if npc is None or not path:
            return
        ok = self._engine.npc_set_visual(npc.engine_id, path)
        # Отдельное сообщение про «нет такой модели»: движок проверяет файл до
        # смены визуала и возвращает false вместо падения в CModelPool.
        self.status.setText(tr("applied") if ok
                            else tr("no such model, or no running level"))

    def _apply_health(self) -> None:
        npc = self._current
        if npc is None:
            return
        ok = self._engine.npc_set_health(npc.engine_id, self.health.value() / 100.0)
        self.status.setText(tr("applied") if ok else tr("needs a running level"))

    def _toggle_freeze(self, on: bool) -> None:
        npc = self._current
        if npc is None:
            return
        if not self._engine.npc_freeze(npc.engine_id, on):
            self.status.setText(tr("this build of xrSdk.dll cannot freeze"))
            return
        self.status.setText(tr("frozen on the last frame") if on else tr("released"))

    def _selected_item(self) -> int:
        row = self.inventory.currentItem()
        return int(row.data(Qt.ItemDataRole.UserRole)) if row is not None else -1

    def _give(self) -> None:
        npc = self._current
        if npc is None:
            return
        # Секция лежит в userData, как и в выдаче актёру: подпись содержит ещё
        # и человеческое имя, выдавать по ней нельзя.
        text = self.give.currentText().strip()
        index = self.give.findText(text)
        section = (self.give.itemData(index) if index >= 0 else text) or text
        if not section:
            return
        ok = self._engine.npc_give_item(npc.engine_id, section)
        self.status.setText(f"{section}: {tr('sent') if ok else tr('refused')}")
        self._refresh_inventory(npc)

    def _to_hands(self) -> None:
        npc = self._current
        item = self._selected_item()
        if npc is None or item < 0:
            return
        ok = self._engine.npc_active_item(npc.engine_id, item)
        self.status.setText(tr("in hands") if ok else tr("refused"))
        self._refresh_inventory(npc)

    def _drop(self) -> None:
        npc = self._current
        item = self._selected_item()
        if npc is None or item < 0:
            return
        self._engine.npc_drop_item(item)
        self._refresh_inventory(npc)

    def _refresh_inventory(self, npc) -> None:
        self.inventory.clear()
        if npc is None:
            return
        for row in self._engine.npc_inventory(npc.engine_id):
            name = row["name"] or row["section"]
            mark = "> " if row["active"] else "   "
            entry = QListWidgetItem(f"{mark}{name}    [{row['section']}]")
            entry.setData(Qt.ItemDataRole.UserRole, row["id"])
            entry.setToolTip(tr("in hands") if row["active"] else f"id {row['id']}")
            self.inventory.addItem(entry)

    def _set_step_enabled(self, on: bool) -> None:
        """Пока объект не забран, анимация не приживётся: схема каждый апдейт
        выдаёт свои команды поверх наших. Раньше об этом сообщалось уже после
        нажатия — теперь просто не нажимается."""
        self.btn_apply.setEnabled(on)
        self.btn_apply.setToolTip(
            tr("Plays the selected animation on the character right away") if on
            else tr("take the object over first"))

    # -- управление --------------------------------------------------------

    def _refresh_info(self) -> None:
        npc = self._current
        if npc is None:
            return
        rows = self._engine.npc_info(npc.engine_id)
        if not rows:
            return   # объект ещё не доехал до уровня
        npc.taken = rows.get("script control") == "yes"

        # Тот же такт добирает анимации: к моменту, когда объект отвечает на
        # запрос состояния, скелет у него уже есть.
        if not npc.animations:
            self._load_animations(npc)
        self._set_step_enabled(npc.taken)

        # И здоровье: НПС может получить его от кого угодно, пока панель
        # открыта, а поле обязано показывать то, что есть сейчас, — иначе
        # «задать» отправит в движок устаревшее число.
        self._sync_condition(npc)

    # -- анимации ----------------------------------------------------------

    def _load_animations(self, npc: Npc) -> bool:
        """Читает скелет объекта. False — пока читать нечего.

        `alife():spawn_item` создаёт серверный объект, а клиентский появляется
        через кадр-другой, когда до него дойдёт пакет спавна. Спросить скелет
        сразу после спавна — значит гарантированно получить пусто, и раньше на
        этом список так и оставался пустым навсегда: перечитывался он только по
        смене выделения, а выделять было нечего, объект в списке один.
        """
        if not npc.animations:
            npc.animations = self._engine.npc_animations(npc.engine_id)
        return bool(npc.animations)

    def _play_on_npc(self, name: str) -> None:
        """Проиграть анимацию на живом НПС.

        Очередь перед этим очищается: иначе ролик встал бы в хвост к тому, что
        уже поставлено, и «посмотреть» превратилось бы в «подождать».
        """
        npc = self._current
        if npc is None or not name:
            return
        if not npc.taken:
            # Без скриптового управления анимация не приживётся: менеджер
            # анимаций сталкера пересчитывает позу каждым кадром и затирает её.
            self.status.setText(tr("take control of the character first"))
            return
        self._engine.npc_clear(npc.engine_id)
        if self._engine.npc_action(npc.engine_id, name):
            self.status.setText(f"{tr('playing')}: {name}")
        else:
            self.status.setText(tr("the engine refused this animation"))

    def _apply_animation(self) -> None:
        """Поставить на живого персонажа то, что крутится в предпросмотре."""
        name = self.preview.motion_name()
        if not name:
            self.status.setText(tr("pick an animation in the preview first"))
            return
        self._play_on_npc(name)

    def retranslate(self) -> None:
        self.radius.setItemText(self.radius.count() - 1, tr("everyone on the level"))
        self.btn_apply.setText(tr("Apply"))
        self.btn_health.setText(tr("Set"))
        self.btn_freeze.setText(tr("Freeze"))
        self.btn_give.setText(tr("Give"))
        self.btn_hands.setText(tr("To hands"))
        self.btn_drop.setText(tr("Destroy"))
        self.btn_say.setText(tr("Say"))
        self.btn_say_stop.setText(tr("Stop"))
        self.voice_filter.setPlaceholderText(tr("filter sounds"))
