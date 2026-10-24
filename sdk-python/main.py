"""X-Ray SDK — главное окно.

    python main.py

Раскладка по макету: строка меню, панель захвата, закреплённая вкладка движка
в центре, док-панели для шагов (слева), ресурсов (справа) и консоли (снизу).
Каждая панель — QDockWidget, отсюда растягивание, скрытие, перетаскивание и
отрыв в отдельное окно; QMainWindow.saveState() сохраняет всё это в settings.ini.

Настройки запуска движка живут не здесь, а в sdk.ini внутри выбранного набора
ресурсов — см. sdk/projects.py.
"""

from __future__ import annotations

import math
import os
import sys
import threading
import time
from datetime import datetime
from pathlib import Path

from PyQt6.QtCore import QProcess, Qt, QTimer, QUrl
from PyQt6.QtGui import QAction, QActionGroup, QDesktopServices
from PyQt6.QtWidgets import (
    QApplication, QDockWidget, QLabel, QMainWindow, QMessageBox,
    QSizePolicy, QTabBar, QTabWidget, QToolBar, QWidget,
)

from qt_input import InputBridge, install_alt_menu_blocker
from sdk import compat, i18n, keybinds, projects as proj, settings as cfg
from sdk.i18n import tr
from sdk.panels import ConsolePanel, ResourcesPanel, StepsPanel
from sdk.freecam import FreeCamera
from sdk.frame_panel import FramePanel
from sdk.recorder import LogTail, StepRecorder, VideoRecorder, window_rect
from sdk.script_panel import ScriptPanel
from sdk.story_view import StoryView
from sdk import scenario
from sdk.resource_dialog import ResourceDialog
from sdk.viewport import ViewportPage
from sdk.widgets import InputGuard
from sdk import localization
from sdk.search_window import SearchWindow
from sdk.b3_build import B3Build
from xray_sdk import Engine
from sdk.stallwatch import WatchedApplication
from sdk.splash import StartupOverlay


class MainWindow(QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.setDockNestingEnabled(True)

        self.settings = cfg.open_settings()
        i18n.set_language(cfg.get(self.settings, "ui/language"))

        self.bin_dir = cfg.bin_dir(self.settings)  # net754: Debug/Mixed/Release - что собрано последним
        print(f"engine: {self.bin_dir}")
        self.projects_root = Path(cfg.get(self.settings, "paths/projects_root"))
        self.projects = proj.scan(self.projects_root)
        self.project = proj.pick(self.projects, cfg.get(self.settings, "project/selected"))

        # Правки совместимости накладываются до всего остального: без них набор
        # ресурсов просто не запускается (шейдеры Чистого неба - X3650 и чёрный
        # экран), а SDK умел о них рассказать, но не умел вернуть. Базой для
        # учёта изменений становится рабочее состояние, а не заводское.
        if self.project:
            restored = compat.apply(self.project)
            if restored:
                print(f"compat: восстановлено файлов: {len(restored)}"
                      f" ({', '.join(restored[:3])}{'...' if len(restored) > 3 else ''})")

        self._start_applied = False
        self._start_entered = False
        self._start_tries = 0
        self._start_next = 0.0
        self._restarting = False

        # Renderer hot-swap (approach A: reload the level around the swap).
        self.bridge = None
        self._last_tick = time.perf_counter()

        # Сторож фризов живёт в приложении (ему нужен notify), движку отдаём
        # только приёмник замеров вызовов.
        self.watch = getattr(QApplication.instance(), "watch", None)
        self.engine = Engine(self.bin_dir, self.project.path if self.project else Path.cwd(),
                             call_sink=self.watch.on_call if self.watch else None)

        self._build_centre()
        self._build_docks()
        self.search_window: SearchWindow | None = None
        self._build_toolbar()
        self._build_menu()

        # Сторож колеса — на всё приложение: наведённая мышь над выпадающим
        # списком молча меняла настройку движка. Клавиши он не трогает
        # намеренно, см. комментарий в InputGuard.
        app = QApplication.instance()
        # Родитель — приложение, а не окно: так объект переживает разрушение
        # окна и не оставляет висячую ссылку в списке фильтров. Снимаем его всё
        # равно вручную в closeEvent, но два запаса здесь дешевле одного отказа.
        self.input_guard = InputGuard(self.viewport_page.viewport, app)
        if app is not None:
            app.installEventFilter(self.input_guard)

        # Свет включается и с клавиши L в полёте, и галочкой на вкладке «Свет».
        # Обратный вызов держит их в одном состоянии.
        self.freecam = FreeCamera(self.engine, on_light_changed=self._on_light_changed)
        self.recorder = StepRecorder(self.engine, self)
        self.recorder.changed.connect(self._refresh_steps)
        self.video = VideoRecorder(self)

        log_path = self.project.log_path if self.project else Path("engine.log")
        self.log_tail = LogTail(log_path, self)
        if self.watch is not None:
            self.watch.sink = self.console.append
            self.watch.enabled = cfg.get(self.settings, "debug/stallwatch", "1") != "0"
            self.watch.open_log(Path(log_path).with_name("stalls.log"))
        self.log_tail.line.connect(self.console.append)
        # Отчёт профайлера идёт тем же логом: движок печатает его через Msg(),
        # поэтому вкладка просто слушает те же строки, а не парсит файл.
        if self.resources.profiler_panel is not None:
            self.log_tail.line.connect(self.resources.profiler_panel.on_log_line)

        # Кадры движка крутит его собственный поток (xrSdk), а этот такт -
        # только для хоста: полёт камеры, захват ввода, проверка, жив ли
        # движок. Не ноль: каждый вызов в движок ждёт конца кадра, и такт без
        # пауз держал бы поток интерфейса в этом ожидании постоянно.
        self.frame_timer = QTimer(self)
        self.frame_timer.setTimerType(Qt.TimerType.PreciseTimer)
        self.frame_timer.setInterval(8)
        self.frame_timer.timeout.connect(self._tick)

        if not cfg.restore_layout(self, self.settings):
            self.resize(1600, 950)
        # Размер рендера принадлежит набору ресурсов: Зов Припяти тяжелее и по
        # умолчанию открывается в 720p, остальные — по размеру панели.
        if self.project:
            self.viewport_page.set_preset_label(self.project.render_preset)
        else:
            self.viewport_page.set_preset_index(int(cfg.get(self.settings, "viewport/preset", "0") or 0))
        self.viewport_page.restart_requested.connect(self._restart_engine)
        self._retranslate()

    # -- построение --------------------------------------------------------

    def _build_centre(self) -> None:
        self.tabs = QTabWidget()
        self.tabs.setTabsClosable(True)
        self.tabs.setDocumentMode(True)
        self.tabs.tabCloseRequested.connect(self._close_tab)

        self.viewport_page = ViewportPage()
        self.viewport_page.render_size_changed.connect(self._on_render_size)
        self.tabs.addTab(self.viewport_page, "Engine")

        # Вкладка движка закреплена: движок в процессе один, закрыть её было бы
        # необратимо. Снятые кнопки закрытия говорят об этом честнее запрета.
        bar = self.tabs.tabBar()
        for side in (QTabBar.ButtonPosition.RightSide, QTabBar.ButtonPosition.LeftSide):
            bar.setTabButton(0, side, None)

        self.setCentralWidget(self.tabs)

    def _build_docks(self) -> None:
        self.steps = StepsPanel()
        self.steps.play_requested.connect(lambda: self.recorder.start_playing())
        self.steps.stop_requested.connect(lambda: self.recorder.stop_playing())
        self.steps.clear_requested.connect(lambda: self.recorder.clear())

        gamedata = self.project.gamedata if self.project else Path.cwd()
        self.resources = ResourcesPanel(
            gamedata, self.engine,
            self.project.saves_dir if self.project else None,
            on_engine_restart=self._restart_engine)
        self.resources.file_activated.connect(self._on_resource_activated)
        if self.resources.settings_panel is not None:
            # "renderer" in Settings goes through the host: the swap reloads
            # the level around it (approach A), see switch_renderer.
            self.resources.settings_panel.on_renderer_switch = self.switch_renderer
        if self.resources.story_panel is not None:
            self.resources.story_panel.open_requested.connect(self._open_story_tab)

        if getattr(self.resources, "spawner_panel", None) is not None:
            self.resources.spawner_panel.spawn_requested.connect(self._spawn_sections)

        self.console = ConsolePanel(self.engine)
        self.console.command_entered.connect(self._run_command)
        # После создания консоли, а не до: панель сценария живёт внутри неё.
        if self.console.scenario_panel is not None:
            self.console.scenario_panel.set_project(self.project)
            self.console.scenario_panel.build_requested.connect(self._scenario_request)
            self.console.scenario_panel.status.connect(self.statusBar().showMessage)

        # objectName — то, по чему saveState/restoreState узнают доки; без него
        # раскладка молча не восстанавливается.
        self.dock_steps = self._dock("dock_steps", self.steps, Qt.DockWidgetArea.LeftDockWidgetArea)
        self.dock_resources = self._dock("dock_resources", self.resources,
                                         Qt.DockWidgetArea.RightDockWidgetArea)
        self.dock_console = self._dock("dock_console", self.console,
                                       Qt.DockWidgetArea.BottomDockWidgetArea)
        # Engine frame breakdown (step 3 groundwork). Hidden by default; the
        # engine gathers statistics only while the dock is visible.
        self.frame_panel = FramePanel(self.engine)
        if self.project:
            self.frame_panel.save_dir = self.project.log_path.parent
        self.dock_frame = self._dock("dock_frame", self.frame_panel, Qt.DockWidgetArea.RightDockWidgetArea)
        self.dock_frame.hide()
        self.docks = (self.dock_steps, self.dock_resources, self.dock_console, self.dock_frame)

    def _dock(self, name: str, widget: QWidget, area) -> QDockWidget:
        dock = QDockWidget(self)
        dock.setObjectName(name)
        # net567: боковые панели - в прокрутке: их минимальная высота (вкладки, формы) иначе
        # складывается в минимум окна, и окно выше экрана - низ (консоль, строка ввода) под
        # панелью задач даже развёрнутым
        if name != "dock_console":
            from PyQt6.QtWidgets import QFrame, QScrollArea
            scroll = QScrollArea()
            scroll.setWidgetResizable(True)
            scroll.setFrameShape(QFrame.Shape.NoFrame)
            scroll.setWidget(widget)
            widget = scroll
        dock.setWidget(widget)
        dock.setAllowedAreas(Qt.DockWidgetArea.AllDockWidgetAreas)
        self.addDockWidget(area, dock)
        return dock

    def _build_toolbar(self) -> None:
        bar = QToolBar()
        bar.setObjectName("toolbar_main")
        bar.setMovable(True)
        self.addToolBar(Qt.ToolBarArea.TopToolBarArea, bar)
        self.toolbar = bar

        self.act_record_steps = QAction(self, checkable=True)
        self.act_record_steps.toggled.connect(self._toggle_record_steps)
        bar.addAction(self.act_record_steps)

        bar.addSeparator()

        # Режим камеры взаимоисключающий: либо игра ведёт её от актора, либо
        # эффектор SDK.
        self.cam_group = QActionGroup(self)
        self.cam_group.setExclusive(True)
        self.act_cam_actor = QAction(self, checkable=True, checked=True)
        self.act_cam_free = QAction(self, checkable=True)
        for act in (self.act_cam_actor, self.act_cam_free):
            self.cam_group.addAction(act)
            bar.addAction(act)
        self.act_cam_free.toggled.connect(self._toggle_free_camera)

        bar.addSeparator()

        self.act_wireframe = QAction(self, checkable=True)
        self.act_wireframe.toggled.connect(
            lambda on: self.engine.console(f"r4_wireframe {1 if on else 0}"))
        bar.addAction(self.act_wireframe)

        # Альбедо гасится, нормали остаются: видно, как свет лепит форму.
        # Распрямление нормалей есть отдельной командой r4_flat_normals, но в
        # панель не вынесено - без них картинка перестаёт что-либо показывать.
        self.act_light_only = QAction(self, checkable=True)
        self.act_light_only.toggled.connect(
            lambda on: self.engine.console(f"r4_light_only {1 if on else 0}"))
        bar.addAction(self.act_light_only)

        # Одна кнопка на выбор и панель редактора. Раздельными они были ошибкой:
        # выбор без панели показывает рамку и молчит, панель без выбора всегда
        # пуста. Включается и то и другое разом.
        self.act_select = QAction(self, checkable=True)
        self.act_select.setShortcut("F10")
        self.act_select.toggled.connect(self._toggle_edit)
        bar.addAction(self.act_select)

        # Режим правки — три взаимоисключающие кнопки. Без горячих клавиш:
        # привычные W/E/R здесь заняты ходом вперёд, использованием и
        # перезарядкой, а QAction перехватывает клавишу раньше моста ввода.
        #
        # И выключены, пока не нажата «Правка». Не косметика: у выключенного
        # QAction не срабатывает ни клик, ни горячая клавиша, поэтому такой
        # режим физически не может отобрать управление у ГГ. Ни один из трёх не
        # выбран заранее — иначе непонятно, действует сейчас сдвиг или нет.
        self.edit_modes = QActionGroup(self)
        self.edit_modes.setExclusive(True)
        self.act_move = QAction(self, checkable=True)
        self.act_rotate = QAction(self, checkable=True)
        self.act_scale = QAction(self, checkable=True)
        for index, action in enumerate((self.act_move, self.act_rotate, self.act_scale)):
            action.setData(index)
            action.setEnabled(False)
            self.edit_modes.addAction(action)
            bar.addAction(action)
        self.edit_modes.triggered.connect(self._set_edit_mode)

        bar.addSeparator()

        # Перезагрузка движка в этом же процессе - поднять его заново, не
        # выходя из SDK (в т.ч. когда уже играешь). Осмотр оружия отсюда убран:
        # он висит на клавише T во вьюпорте (движок заводит его сам).
        self.act_reload_engine = QAction(self)
        self.act_reload_engine.triggered.connect(self._restart_engine)
        bar.addAction(self.act_reload_engine)

        bar.addSeparator()

        self.act_freeze = QAction(self, checkable=True)
        self.act_freeze.setShortcut("Pause")
        self.act_freeze.toggled.connect(self._toggle_freeze)
        bar.addAction(self.act_freeze)

        bar.addSeparator()

        self.act_record_video = QAction(self, checkable=True)
        self.act_record_video.toggled.connect(self._toggle_record_video)
        bar.addAction(self.act_record_video)

        bar.addSeparator()

        self.act_set_start = QAction(self)
        self.act_set_start.triggered.connect(self._set_start_point)
        bar.addAction(self.act_set_start)


        # Телеметрия живёт справа на той же панели, а не в строке состояния:
        # строка состояния занята сообщениями, которые её перетирают, а координаты
        # нужны постоянно — по ним ставят точку старта и сверяют дубли.

        spacer = QWidget()
        spacer.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Preferred)
        bar.addWidget(spacer)

        # Режим выбора виден всегда, а не только в момент нажатия: «ничего не
        # происходит» чаще всего значит «режим выключен», и это должно быть
        # видно, а не выясняться.
        self.select_badge = QLabel("")
        self.select_badge.setStyleSheet(
            "color: #ffb454; font-weight: bold; padding-right: 12px;")
        bar.addWidget(self.select_badge)

        self.telemetry = QLabel("")
        self.telemetry.setStyleSheet("font-family: Consolas, monospace; padding-right: 8px;")
        bar.addWidget(self.telemetry)

        # Раз в 250 мс, а не каждый кадр: цифры в глазах всё равно не успевают
        # смениться чаще, а перерисовка виджета стоит кадра.
        self.telemetry_timer = QTimer(self)
        self.telemetry_timer.setInterval(250)
        self.telemetry_timer.timeout.connect(self._refresh_telemetry)
        self.telemetry_timer.start()

        self.status_label = QLabel("")
        self.statusBar().addPermanentWidget(self.status_label)

    def _build_menu(self) -> None:
        menubar = self.menuBar()

        self.menu_file = menubar.addMenu("")
        self.act_open_captures = QAction(self)
        self.act_open_captures.triggered.connect(self._open_captures_folder)
        self.menu_file.addAction(self.act_open_captures)
        self.menu_file.addSeparator()
        self.act_exit = QAction(self)
        self.act_exit.triggered.connect(self.close)
        self.menu_file.addAction(self.act_exit)

        # Показ и скрытие панелей — здесь, а не на панели инструментов.
        # Центральная вкладка сюда не попадает намеренно: её скрыть нельзя.
        self.menu_windows = menubar.addMenu("")
        for dock in self.docks:
            self.menu_windows.addAction(dock.toggleViewAction())

        # Вкладок ресурсов уже двенадцать, и половина из них нужна не всегда.
        # Скрытая вкладка не уничтожается — только вынимается из QTabWidget,
        # поэтому её состояние (списки, фильтры) переживает включение обратно.
        self.menu_windows.addSeparator()
        self.menu_resource_tabs = self.menu_windows.addMenu("")
        self.resource_tab_actions: dict[str, QAction] = {}
        hidden = set(cfg.get_list(self.settings, "resources/hidden_tabs"))
        for key in self.resources.tab_keys():
            act = QAction(tr(key), self, checkable=True)
            act.setChecked(key not in hidden)
            act.toggled.connect(lambda on, k=key: self._set_resource_tab(k, on))
            self.menu_resource_tabs.addAction(act)
            self.resource_tab_actions[key] = act
        self.resources.apply_hidden_tabs(hidden)

        # Консоль тоже стала многовкладочной: там теперь сценарий и сам лог.
        # Своё подменю, а не общее с ресурсами: это разные доки, и «Сценарий»
        # в списке вкладок ресурсов читался бы как ещё одна панель справа.
        # Сторож фризов: пишет в консоль, кто задержал кадр. Выключается
        # здесь же, если мешает читать лог.
        self.menu_windows.addSeparator()
        self.act_stallwatch = QAction(self, checkable=True)
        self.act_stallwatch.setChecked(cfg.get(self.settings, "debug/stallwatch", "1") != "0")
        self.act_stallwatch.toggled.connect(self._toggle_stallwatch)
        self.menu_windows.addAction(self.act_stallwatch)

        self.menu_console_tabs = self.menu_windows.addMenu("")
        self.console_tab_actions: dict[str, QAction] = {}
        console_hidden = set(cfg.get_list(self.settings, "console/hidden_tabs"))
        for key in self.console.tab_keys():
            act = QAction(tr(key), self, checkable=True)
            act.setChecked(key not in console_hidden)
            act.toggled.connect(lambda on, k=key: self._set_console_tab(k, on))
            self.menu_console_tabs.addAction(act)
            self.console_tab_actions[key] = act
        self.console.apply_hidden_tabs(console_hidden)
        self._sync_console_tab_actions()

        self.menu_languages = menubar.addMenu("")
        self.lang_group = QActionGroup(self)
        self.lang_group.setExclusive(True)
        self.lang_actions: dict[str, QAction] = {}
        for code, label in i18n.LANGUAGES.items():
            act = QAction(label, self, checkable=True)
            act.setChecked(code == i18n.language())
            if code not in i18n.TRANSLATED:
                # Честно предупреждаем: язык уйдёт в игру, но интерфейс
                # программы останется английским. Скрывать такой язык было бы
                # хуже — в игре перевод полный, и ради него его и выбирают.
                act.setToolTip(tr("the game gets this language; the editor stays in English"))
            act.triggered.connect(lambda _checked, c=code: self._set_language(c))
            self.lang_group.addAction(act)
            self.menu_languages.addAction(act)
            self.lang_actions[code] = act

        self.menu_resources = menubar.addMenu("")
        self.act_resource_manager = QAction(self)
        self.act_resource_manager.triggered.connect(self._open_resource_manager)
        self.menu_resources.addAction(self.act_resource_manager)

        # Docs sit in the menu bar (a clickable top-level item, not a dropdown)
        # and open in a separate window.
        self.act_docs = QAction(self)
        self.act_docs.triggered.connect(self._open_docs)
        menubar.addAction(self.act_docs)

        # Поиск по содержимому — отдельным немодальным окном: обход gamedata
        # занимает десятки секунд, и всё это время движок должен продолжать
        # получать кадры.
        #
        # Здесь, а не на панели инструментов: панель — про то, что делают
        # каждую минуту съёмки, а поиск открывают раз за сессию. И без горячей
        # клавиши: над вьюпортом её всё равно перехватывает SDL, так что она
        # работала бы через раз в зависимости от того, где стоит фокус.
        self.act_search = QAction(self)
        self.act_search.triggered.connect(self._open_search)
        self.menu_resources.addAction(self.act_search)

        # net393 (B3.6): данные рендера B3 - xrAssetsBuild отдельным процессом, вывод - в консоль.
        # Сборка всего набора - секунды, поэтому без окна: кнопка, строки [b3] в консоли, итог.
        self.menu_resources.addSeparator()
        self.b3_build = B3Build(self, self.console.append)
        self.act_b3_build = QAction(self)
        self.act_b3_build.triggered.connect(lambda: self._run_b3("build"))
        self.menu_resources.addAction(self.act_b3_build)
        self.act_b3_check = QAction(self)
        self.act_b3_check.triggered.connect(lambda: self._run_b3("check"))
        self.menu_resources.addAction(self.act_b3_check)

    # -- локализация -------------------------------------------------------

    def _retranslate(self) -> None:
        name = self.project.name if self.project else "-"
        self.setWindowTitle(f"X-Ray SDK — {name}")

        self.menu_file.setTitle(tr("File"))
        self.menu_windows.setTitle(tr("Windows"))
        self.act_stallwatch.setText(tr("Stall watch"))
        self.act_stallwatch.setToolTip(tr("Reports in the console who delayed an engine frame"))
        self.menu_resource_tabs.setTitle(tr("Resource tabs"))
        for key, act in self.resource_tab_actions.items():
            act.setText(tr(key))
        self.menu_console_tabs.setTitle(tr("Console tabs"))
        for key, act in self.console_tab_actions.items():
            act.setText(tr(key))
        self.menu_languages.setTitle(tr("Languages"))
        self.menu_resources.setTitle(tr("Resources"))
        self.act_docs.setText(tr("Docs"))
        self.act_exit.setText(tr("Exit"))
        self.act_open_captures.setText(tr("Open captures folder"))
        self.act_open_captures.setToolTip(str(self._captures_dir()))
        self.act_resource_manager.setText(tr("Resource manager"))
        self.act_search.setText(tr("Search inside files") + "…")
        self.act_search.setToolTip(tr("Find text inside the resource set"))
        self.act_b3_build.setText(tr("Build render data (B3)"))
        self.act_b3_build.setToolTip(tr("xrAssetsBuild -report -all: textures.b3, level.b3 of every level, meshes.b3"))
        self.act_b3_check.setText(tr("Check render data (B3)"))
        self.act_b3_check.setToolTip(tr("xrAssetsBuild -check: what is out of date, nothing is written"))
        if self.search_window is not None:
            self.search_window.retranslate()

        self.act_record_steps.setText("● " + tr("Record steps"))
        self.act_cam_actor.setText(tr("Camera: actor"))
        self.act_cam_free.setText(tr("Camera: free"))
        self.act_wireframe.setText("△ " + tr("Wireframe"))
        self.act_wireframe.setToolTip(tr("Polygon mesh over the main pass only"))
        self.act_select.setText("⬚ " + tr("Edit"))
        self._update_edit_badge()
        self.act_select.setToolTip(
            tr("Picking plus the engine's editor panel, together (F10)"))
        self.act_move.setText("✥ " + tr("Move"))
        self.act_move.setToolTip(tr("Drag on the ground plane; Shift drags by height")
                                 + "\n" + tr("Available while Edit is on"))
        self.act_rotate.setText("⟳ " + tr("Rotate"))
        self.act_rotate.setToolTip(tr("Drag sideways to turn; Shift is pitch, Ctrl is roll")
                                   + "\n" + tr("Available while Edit is on"))
        self.act_scale.setText("⤢ " + tr("Scale"))
        self.act_scale.setToolTip(
            tr("Drag up to grow. Visual only: collision and AI keep the old size")
            + "\n" + tr("Available while Edit is on"))
        self.act_light_only.setText("◐ " + tr("Light only"))
        self.act_light_only.setToolTip(
            tr("No textures, normals kept - the light alone shapes the scene"))
        self.act_reload_engine.setText("\U0001f504 " + tr("Reload engine"))
        self.act_reload_engine.setToolTip(
            tr("Restarts the engine in this process, keeping the SDK open"))
        self.act_freeze.setText("⏸ " + tr("Freeze"))
        self.act_freeze.setToolTip(tr("Stops the world, keeps rendering (Pause)"))
        self.act_record_video.setText("⏺ " + tr("Record video"))
        self.act_set_start.setText(tr("Set start point"))
        self.act_set_start.setToolTip(
            tr("Writes the actor position into sdk.ini of this resource set"))

        self.dock_steps.setWindowTitle(tr("Steps"))
        self.dock_resources.setWindowTitle(tr("Resources"))
        self.dock_console.setWindowTitle(tr("Console"))
        self.dock_frame.setWindowTitle(tr("Engine frame"))
        self.frame_panel.retranslate()

        for panel in (self.steps, self.resources, self.console, self.viewport_page):
            panel.retranslate()

        self._on_capture_changed(getattr(getattr(self, "bridge", None), "captured", False))

    def _set_resource_tab(self, key: str, visible: bool) -> None:
        self.resources.set_tab_visible(key, visible)
        cfg.set_list(self.settings, "resources/hidden_tabs", self.resources.hidden_tabs())

    def _set_console_tab(self, key: str, visible: bool) -> None:
        self.console.set_tab_visible(key, visible)
        cfg.set_list(self.settings, "console/hidden_tabs", self.console.hidden_tabs())
        # Спрятать последнюю вкладку панель не даёт — пустой док выглядит
        # поломкой. Отказ надо показать в галочке, иначе меню будет уверять,
        # что вкладка скрыта, а она на месте.
        self._sync_console_tab_actions()

    def _sync_console_tab_actions(self) -> None:
        hidden = set(self.console.hidden_tabs())
        for key, act in self.console_tab_actions.items():
            act.blockSignals(True)
            act.setChecked(key not in hidden)
            act.blockSignals(False)

    def _set_language(self, code: str) -> None:
        i18n.set_language(code)
        self.settings.setValue("ui/language", code)
        self._retranslate()
        self._sync_game_language(code)

    def _sync_game_language(self, code: str) -> None:
        """Тот же язык — и в игре, в `localization.ltx` набора.

        Движок читает эту строку один раз при старте (`CStringTable::Init`),
        поэтому изменение подхватывается только следующим запуском движка. Сам
        движок мы перезапускаем здесь же — программу нет: HWND и окно те же.

        Если для языка нет папки с текстами (в Тени Чернобыля есть только
        `rus`), не трогаем ничего: молча переключиться на несуществующий язык
        — это пустые строки во всём интерфейсе игры.
        """
        if not self.project:
            self.statusBar().showMessage(tr("Language takes effect immediately."))
            return

        gamedata = self.project.path / "gamedata"
        # Имя папки спрашиваем у самого набора: чешский в Чистом небе `cz`, а в
        # Зове Припяти `cze`, и угадывать по коду языка нельзя.
        wanted = localization.game_folder(gamedata, code)
        current = localization.game_language(gamedata)

        if not wanted or wanted == current:
            self.statusBar().showMessage(tr("Language takes effect immediately."))
            return

        if not localization.set_game_language(gamedata, wanted):
            available = ", ".join(localization.available_languages(gamedata)) or "-"
            self.statusBar().showMessage(
                f"{tr('the game has no texts for this language, it keeps')} "
                f"{current or '?'} ({tr('available')}: {available})")
            return

        localization.forget()
        self.resources.set_root(gamedata)
        self.statusBar().showMessage(
            f"{tr('game language')}: {wanted} - {tr('restarting the engine')}")
        self._restart_engine()

    # -- ресурсы -----------------------------------------------------------

    def _open_resource_manager(self) -> None:
        dialog = ResourceDialog(self.projects,
                                self.project.name if self.project else "",
                                str(self.projects_root), self)
        if dialog.exec() != int(dialog.DialogCode.Accepted):
            return

        chosen = dialog.selected_name()
        if not chosen:
            return

        # Тот же набор — тоже перезапуск. Кнопка называется «Применить и
        # перезапустить», и отказывать ей потому, что набор не сменился, значит
        # оставлять единственный способ перезагрузить движок через переход в
        # чужой набор и обратно.
        # Смена ИГРЫ — всегда через перезапуск процесса, не через выгрузку DLL.
        #
        # Внутрипроцессный перезапуск держится на том, что FreeLibrary честно
        # выгружает модули со всеми их статиками. Пока набор тот же, это
        # работает: расклад один и тот же, и остатки, если они есть, попадают
        # ровно туда, откуда взялись. При переходе на другую игру расклад
        # другой — иной рендер, иная фабрика объектов, иные форматы уровней, —
        # и любой недовыгруженный кусок первой игры встречает вторую в чужом
        # для себя состоянии. Отсюда те тихие вылеты на CoP -> CS.
        #
        # Спорить с этим дешевле, чем чинить: две секунды на подъём процесса
        # против гарантированно чистого состояния.
        previous = self.project.mode if self.project else None

        self.settings.setValue("project/selected", chosen)
        self.project = proj.pick(self.projects, chosen)

        if previous is not None and self.project.mode != previous:
            self.statusBar().showMessage(
                f"{tr('switching games - restarting the whole program')}: {self.project.name}")
            self._restart_application()
            return

        self._restart_engine()

    def _restart_engine(self) -> None:
        """Поднимает движок заново в этом же процессе.

        Синглтоны движка — Core, GEnv, Device, FS — процессные, но живут они
        внутри xrSdk.dll и её зависимостей, а не внутри Python. FreeLibrary
        уносит их вместе с модулем, следующий LoadLibrary поднимает всё с нуля,
        и Qt перезапускать незачем: окно вьюпорта то же самое, движок получает
        тот же HWND. Если что-то пойдёт не так — падаем на перезапуск процесса,
        поведение остаётся прежним.
        """
        self.frame_timer.stop()
        self.log_tail.stop()
        if self.video.is_recording:
            self.video.stop()
        self._detach_bridge()
        self.viewport_page.set_engine_running(False)

        try:
            self.engine.unload()
            self.engine = Engine(self.bin_dir, self.project.path,
                                 call_sink=self.watch.on_call if self.watch else None)
        except OSError as exc:
            print(f"in-process engine restart failed: {exc}", file=sys.stderr)
            self._restart_application()
            return

        self.freecam = FreeCamera(self.engine, on_light_changed=self._on_light_changed)
        self.act_cam_actor.setChecked(True)
        self.act_freeze.setChecked(False)
        self.recorder.set_engine(self.engine)
        self.recorder.clear()
        self.frame_panel.set_engine(self.engine)
        self.frame_panel.save_dir = self.project.log_path.parent
        self.resources.set_engine(self.engine)
        self.resources.set_root(self.project.path / "gamedata")
        if self.resources.saves_panel is not None:
            self.resources.saves_panel.set_dir(self.project.saves_dir)
        # LogTail тот же объект, только с новым путём — сигнал уже подключён,
        # второй раз подключать нельзя, строки пошли бы дублями.
        self.log_tail.set_path(self.project.log_path)
        self.viewport_page.set_preset_label(self.project.render_preset)

        self._start_applied = False
        self._start_entered = False
        self._start_tries = 0
        self._start_next = 0.0
        self._retranslate()
        if not self.start_engine():
            # Перезапуск движка внутри процесса опирается на то, что FreeLibrary
            # действительно выгружает модули: все синглтоны движка — статики
            # внутри них. Когда второй набор не поднимается там, где холодный
            # старт того же набора работает, спорить бесполезно: поднимаем
            # процесс заново, это две секунды и гарантированно чистое состояние.
            self.statusBar().showMessage(tr("restarting the whole program"))
            self._restart_application()
            return
        self.statusBar().showMessage(f"{tr('Resources')}: {self.project.name}")

    def _detach_bridge(self) -> None:
        if self.bridge is None:
            return
        self.viewport_page.viewport.removeEventFilter(self.bridge)
        self.bridge.set_captured(False)
        self.bridge = None

    def _restart_application(self) -> None:
        """Перезапуск процесса: движок держит процессные синглтоны, поднять его
        второй раз в том же процессе нельзя.

        Новый процесс поднимается из aboutToQuit, а не сразу: пока старый жив, он
        держит загруженными xrEngine.dll и всё, что за ней, и два процесса на
        одних и тех же DLL — это гонка на ровном месте.
        """
        self._restarting = True
        app = QApplication.instance()
        if app is not None:
            app.aboutToQuit.connect(self._spawn_replacement)
        self.close()
        if app is None:
            self._spawn_replacement()

    @staticmethod
    def _spawn_replacement() -> None:
        QProcess.startDetached(sys.executable, [str(Path(__file__).resolve())])

    # -- жизненный цикл движка ---------------------------------------------

    def start_engine(self) -> bool:
        if not self.project:
            self.statusBar().showMessage(
                f"{tr('No resource sets found in')} {self.projects_root}")
            return False

        # winId() осмысленен только после того, как виджет реализован, поэтому
        # вызов идёт после show(), а не в __init__.
        # Окно показываем ровно перед тем, как движок его заберёт: до этого его
        # некому рисовать, и оно светит системным фоном. winId() создаёт HWND
        # и для скрытого виджета, так что SDL получает всё, что ему нужно.
        self.viewport_page.set_engine_running(True)
        # Заставка поверх всего окна: пока движок поднимается и грузит уровень,
        # интерфейс полусобран, и показывать его не надо. Ступени двигает _tick.
        self.splash = StartupOverlay(self)
        self.splash.show()
        self.splash.stage("window")
        try:
            self.engine.start(int(self.viewport_page.viewport.winId()),
                              self.project.engine_args())
        except (RuntimeError, OSError) as exc:
            self._start_failed(str(exc))
            return False

        # Старт асинхронный: движок поднимается в своём потоке, а здесь такт
        # хоста ждёт start_state == 2 и тогда доводит подключение
        # (_finish_start). Пока ждём - заставка живёт, окно рисуется.
        self.splash.stage("engine")
        self.log_tail.start()
        self.frame_timer.start()
        return True

    def _start_failed(self, message: str) -> None:
        # Раньше это исключение уходило из слота Qt наружу и уносило
        # программу без единого сообщения. Теперь окно остаётся, консоль
        # ниже показывает лог движка, а движок помечен как упавший — при
        # падении внутри старта xrSdk сам пишет туда стек.
        self.frame_timer.stop()
        self.viewport_page.set_engine_running(False)
        if not self.log_tail.is_running():
            self.log_tail.start()
        if getattr(self, "splash", None) is not None:
            self.splash.fail(f"{tr('the engine did not start')}: {message}")  # net995: причина - на заставке
            self.splash = None
        self.statusBar().showMessage(
            f"{tr('the engine did not start')} - {tr('see the engine log below')} ({message})")
        print(f"engine start failed: {message}", file=sys.stderr)

    def _finish_start(self) -> None:
        """Движок поднялся: подключить ввод, размер, панели."""
        self._start_hang_watchdog()
        self.bridge = InputBridge(
            self.engine, self.viewport_page.viewport,
            on_capture_changed=self._on_capture_changed,
            observer=self.recorder.observe,
        )
        if self.freecam.active:
            self.bridge.router = self.freecam
        self.viewport_page.viewport.installEventFilter(self.bridge)
        self.viewport_page.viewport.setMouseTracking(True)
        self.viewport_page.viewport.setFocus()

        # Размер - явно, сразу после старта. Движок поднимается в своём потоке,
        # пока Qt ещё раскладывает окно, и мог взять временный размер (см.
        # SelectResolution в Device_mode.cpp); resizeEvent после этого может и
        # не прийти, если виджет уже был разложен.
        size = self.viewport_page.viewport.size()
        if size.width() > 0 and size.height() > 0:
            self.engine.resize(size.width(), size.height())

        # Старая xrSdk.dll не знает про паузу: выключенная кнопка честнее той,
        # что нажимается и ничего не делает.
        self.act_freeze.setEnabled(self.engine.supports("xrsdk_pause"))
        self.bridge.on_pick = self._pick_at
        self.bridge.select_mode = self.act_select.isChecked()
        self.bridge.on_click_report = self.console.append
        self.viewport_page.viewport.section_dropped.connect(self._drop_section)
        self.bridge.on_drag_begin = self._drag_begin
        self.bridge.on_drag_to = self._drag_to
        self.bridge.on_drag_end = self._drag_end
        self._report_exports()
        panel = getattr(self.resources, "light_panel", None)
        if panel is not None:
            panel.setEnabled(self.engine.supports("xrsdk_light_configure"))

        self._on_capture_changed(False)
        self._apply_sdk_layout()

        if self.resources.settings_panel is not None:
            self.resources.settings_panel.reload()

    def _apply_sdk_layout(self) -> None:
        """Разослать раскладку SDK при первом запуске этого набора ресурсов.

        Кнопки в настройках оказалось мало: «перебиндили» человек понимает как
        «уже применено», и ждать, что он вспомнит нажать кнопку, — значит
        каждый раз получать движок с раскладкой, в которой Tab показывает счёт,
        а Tab же держит режим правки.

        Один раз на набор ресурсов, с отметкой в settings.ini. Дальше раскладка
        принадлежит человеку: он мог поменять её под себя, и затирать это при
        каждом запуске мы не имеем права. Обе кнопки в настройках остаются —
        и «Раскладка игры», чтобы вернуть штатную.
        """
        if self.project is None:
            return

        scheme = keybinds.sdk_scheme(self.project.path)
        if not scheme:
            return

        # Снятия применяем ВСЕГДА, привязки — один раз на набор.
        #
        # Причина в том, как движок сохраняет раскладку: первой строкой в
        # user.ltx он пишет команду `default_controls`, и при следующей загрузке
        # она заново раскладывает всё из default_controls.ltx. Обычную привязку
        # это не ломает — она записана ниже и переопределит дефолт. А снятие
        # записать нечем: снятого в файле просто нет, поэтому «счёт» каждый
        # запуск возвращался на Tab, и Tab в игре снова показывал задание.
        # Именно это и осталось в Чистом небе после первого применения.
        removals = [(a, b) for a, b in scheme if not b]
        for action, _ in removals:
            self.engine.console(f"unbind {action}")

        key = f"controls/applied/{self.project.name}"
        first_time = not cfg.get(self.settings, key, "")
        if first_time:
            for action, bind in scheme:
                if bind:
                    self.engine.console(f"bind {action} {bind}")
        self.engine.console("cfg_save")
        self.settings.setValue(key, "1")

        if not first_time:
            self.console.append(
                f"[sdk] {tr('SDK layout')}: {len(removals)} {tr('unbound again')}")
            return

        # Проверяем, а не верим на слово. `bind` молча ничего не делает при
        # незнакомом имени действия или клавиши, а `cfg_save` пишет user.ltx
        # только если движок жив — и оба отказа выглядят одинаково: раскладка
        # «применилась», а в игре прежние клавиши.
        want = {action: bind for action, bind in scheme}
        got = keybinds.read_binds(self.project.path)
        wrong = [a for a, b in want.items()
                 if (got.get(a, "") or "") != (b or "")]
        if wrong:
            self.console.append(
                f"[sdk] {tr('SDK layout')}: {tr('did not take')} — {', '.join(wrong[:8])}")
        else:
            self.console.append(f"[sdk] {tr('SDK layout')}: {len(scheme)} {tr('bindings')}")

    def _tick(self) -> None:
        try:
            if self.watch is not None:
                self.watch.frame(self.engine.frame, self.frame_timer.interval(),
                                 self.engine.frame_stats)
            else:
                self.engine.frame()
        except OSError as exc:
            self._engine_lost(f"xrsdk_frame(): {exc}")
            return

        state = self.engine.start_state()
        if state == 1:
            return   # ещё стартует; заставка на экране
        if state == -1 and self.bridge is None:
            self._start_failed(tr("engine faulted - stack written to the engine log"))
            return
        if state != 2:
            self._engine_lost(tr("engine faulted - stack written to the engine log"))
            return
        if self.bridge is None:
            self._finish_start()

        now = time.perf_counter()
        dt = now - self._last_tick
        self._last_tick = now

        self._apply_start_state()
        self._advance_splash()
        # Полёт живёт в кадре хоста, а не в движке: CSdkCamera только принимает
        # позицию, поэтому без этого вызова картинка стоит на месте.
        self.freecam.update(dt)
        self.bridge.sync_capture()

        if self.engine.exit_requested:
            self.close()

    # Engine-thread hang watchdog. Lives on its own thread: when the engine
    # frame never ends, the Qt thread is usually already parked in the gate
    # behind some xrsdk_* call, so a timer on it would never fire. The two
    # calls it uses (frame_running_ms / dump_engine_stack) skip the gate.
    HANG_MS = 8000

    def _start_hang_watchdog(self) -> None:
        if getattr(self, "_hang_thread", None) is not None:
            return
        self._hang_stop = threading.Event()
        self._hang_thread = threading.Thread(
            target=self._hang_watchdog, name="engine-hang-watchdog", daemon=True)
        self._hang_thread.start()

    def _hang_watchdog(self) -> None:
        reported = False
        while not self._hang_stop.wait(1.0):
            try:
                running = self.engine.frame_running_ms()
            except Exception:
                continue
            if running < self.HANG_MS:
                reported = False
                continue
            if reported:
                continue
            reported = True
            try:
                self.engine.dump_engine_stack(f"frame running {running} ms")
            except Exception:
                pass

    def _advance_splash(self) -> None:
        """Ступени заставки по состоянию движка; уходит с готовностью актёра."""
        splash = getattr(self, "splash", None)
        if splash is None:
            return
        if self._start_applied and self.engine.actor_ready:
            splash.stage("ready")
            self.splash = None
        elif self.engine.level_name():
            splash.stage("level")

    # Стартовая точка ставится не одним вызовом, а удержанием. Причин две, и
    # обе ломали прежнюю версию, ставившую всё разом на первом же кадре, где
    # актор готов.
    #
    # Первая: jump_to_level асинхронен. Уровень меняется, актор пересоздаётся на
    # штатном старте нового уровня — а позицию мы к этому моменту уже записали
    # тому актору, которого сейчас снесут.
    #
    # Вторая: стартовые скрипты игры сами двигают ГГ. В ТЧ bind_stalker выдаёт
    # сюжетную информацию и телепортирует актора в сценарную точку через кадр
    # после спавна. Кто написал позицию последним, того и место.
    #
    # Поэтому: сперва дожидаемся нужного уровня, потом ставим точку и ещё
    # несколько секунд проверяем, что она удержалась, переписывая поверх чужих
    # телепортов. По истечении окна отпускаем — дальше это уже воля игрока.
    START_HOLD_TRIES = 8
    START_HOLD_STEP = 0.5   # секунд между проверками
    START_HOLD_EPS = 2.0    # метров, ближе которых считаем, что точка удержалась

    def _apply_start_state(self) -> None:
        # Опрос, а не задержка: готовность наступает, когда уровень догрузился и
        # актор заспавнен, а сколько это займёт — зависит от машины.
        if self._start_applied or not self.engine.actor_ready:
            return

        project = self.project

        if not self._start_entered:
            self._start_entered = True
            if project.skip_intro:
                self.engine.skip_intro()
            if project.level and (self.engine.level_name() or "") != project.level:
                self.engine.jump_to_level(project.level)
                # Уровень грузится; actor_ready снова станет False, и сюда мы
                # вернёмся уже на нужной карте.
                return

        if not project.position:
            self._start_applied = True
            return

        now = time.perf_counter()
        if now < self._start_next:
            return
        self._start_next = now + self.START_HOLD_STEP

        where = self.engine.actor_position()
        if where is not None and self._start_tries:
            delta = sum((a - b) ** 2 for a, b in zip(where, project.position)) ** 0.5
            if delta < self.START_HOLD_EPS:
                self._start_tries += 1
                if self._start_tries >= self.START_HOLD_TRIES:
                    self._start_applied = True
                    self.console.append(
                        "[start] {:.1f}, {:.1f}, {:.1f}".format(*project.position))
                return

        self.engine.actor_set_position(*project.position)
        self.engine.actor_set_direction(project.heading)
        self._start_tries += 1
        if self._start_tries >= self.START_HOLD_TRIES:
            self._start_applied = True

    def switch_renderer(self, mode: str) -> None:
        """Смена рендера на лету, прямо на загруженном уровне.

        Раньше здесь был автомат на семь шагов: выгрузить уровень, свопнуть без
        него, загрузить заново, вернуть камеру. Всё это переехало в движок -
        `renderer_switch` работает с загруженной локацией, - и от хоста осталась
        одна строка. Сцена, камера и несохранённые правки при этом на месте.
        """
        if self.engine.start_state() != 2:
            self.statusBar().showMessage(tr("engine is not ready"))
            return

        self.engine.console("renderer_switch " + mode)
        self.console.append(f"[renderer_switch] -> {mode}")
        self.statusBar().showMessage(f"{tr('switching renderer')}: {mode}")

    def _open_docs(self) -> None:
        """Show the docs panel in its own window (moved out of Resources tabs)."""
        panel = getattr(self.resources, "docs_panel", None)
        if panel is None:
            self.statusBar().showMessage(tr("Docs are available once a project is loaded"))
            return
        win = getattr(self, "_docs_window", None)
        if win is None:
            win = QMainWindow(self)
            win.setObjectName("window_docs")
            win.setWindowTitle(tr("Docs"))
            win.setCentralWidget(panel)
            win.resize(900, 700)
            self._docs_window = win
        win.show()
        win.raise_()
        win.activateWindow()

    def _engine_lost(self, message: str) -> None:
        # Движок в этом процессе уже не поднять, а загруженные DLL не дают
        # пересобрать проект ('отказано в доступе' на bin\x64\Release).
        # Окно оставляем — в консоли ниже лежит лог падения, — но файлы отпускаем.
        self.frame_timer.stop()
        self._detach_bridge()
        self.viewport_page.set_engine_running(False)
        self.engine.unload()
        self.statusBar().showMessage(f"{message} - {tr('engine unloaded')}")
        print(message, file=sys.stderr)

    # -- панель инструментов -----------------------------------------------

    def _toggle_record_steps(self, on: bool) -> None:
        if on:
            self.recorder.start_recording()
            self.statusBar().showMessage(tr("recording steps"))
        else:
            self.recorder.stop_recording()
            count = len(self.recorder.recording.steps)
            self.statusBar().showMessage(f"{count} {tr('steps recorded')}")

    def _toggle_free_camera(self, on: bool) -> None:
        if on:
            if not self.freecam.attach():
                self.statusBar().showMessage(tr("free camera needs a loaded level"))
                self.act_cam_actor.setChecked(True)
                return
            if self.bridge is not None:
                self.bridge.router = self.freecam
            self.statusBar().showMessage(tr("WASD + Q/E fly, L is the light, wheel sets speed, Esc releases"))
        else:
            # Куда прилетели — туда и возвращаемся телом. Иначе полёт был
            # только осмотром: отпустил камеру и оказался там, откуда взлетел,
            # а следующий кадр надо ставить уже отсюда.
            #
            # Место берём до detach(): после него view() отвечает уже про
            # актёра, и мы телепортировали бы его сам в себя.
            landing = self.engine.view()

            if self.bridge is not None:
                self.bridge.router = None
            self.freecam.detach()

            if landing is not None:
                position, forward = landing
                # Чуть ниже камеры: она летит на уровне глаз, а ставим ноги.
                feet = (position[0], position[1] - 1.6, position[2])
                if self.engine.actor_set_position(*feet):
                    self.engine.actor_set_direction(
                        math.atan2(forward[0], forward[2]))
                    self.statusBar().showMessage(tr("actor moved to the camera"))
                    return

            self.statusBar().showMessage(tr("camera back on the actor"))

    def _on_light_changed(self, on: bool) -> None:
        panel = getattr(self.resources, "light_panel", None)
        if panel is not None:
            panel.toggle_torch(on)

    def _toggle_stallwatch(self, on: bool) -> None:
        if self.watch is not None:
            self.watch.enabled = on
        self.settings.setValue("debug/stallwatch", "1" if on else "0")

    def _toggle_freeze(self, on: bool) -> None:
        self.engine.pause(on)
        self.statusBar().showMessage(tr("world frozen") if on else tr("world running"))

    def _refresh_telemetry(self) -> None:
        if not self.engine.alive:
            self.telemetry.setText("")
            return

        try:
            self._collect_telemetry()
        except OSError as exc:
            # ctypes отдаёт аппаратное исключение из движка как OSError. Раньше
            # оно улетало в обработчик таймера и роняло приложение трейсбеком —
            # хотя движок к этому моменту ещё жив и его можно корректно закрыть.
            self.telemetry_timer.stop()
            self.telemetry.setText("")
            self._engine_lost(f"telemetry: {exc}")

    def _collect_telemetry(self) -> None:
        # Снимок без ожидания кадра: три вызова под воротами четыре раза в
        # секунду стоили по 25 мс потока интерфейса каждый (stalls.log).
        snap = self.engine.snapshot()
        if snap is not None:
            fps, level, position = snap
        else:
            fps, level = self.engine.fps(), self.engine.level_name()
            position = self.engine.actor_position()
        parts = [f"{fps:5.1f} FPS"]
        if level:
            parts.append(level)

        # В свободной камере показываем её, а не актёра: оператор смотрит именно
        # туда, и точка старта ставится по тому, что он видит.
        if self.freecam.active:
            parts.append(f"cam {self.freecam.describe()}")
        elif position is not None:
            parts.append("{:.1f}, {:.1f}, {:.1f}".format(*position))

        self.telemetry.setText("   ".join(parts))

    def _captures_dir(self) -> Path:
        """Записи кладутся внутрь набора ресурсов, а не в общую папку: съёмка
        привязана к тому, что снималось, и переезжает вместе с ним."""
        root = self.project.path if self.project else Path.cwd()
        return root / "_appdata_" / "captures"

    def _open_captures_folder(self) -> None:
        path = self._captures_dir()
        path.mkdir(parents=True, exist_ok=True)
        QDesktopServices.openUrl(QUrl.fromLocalFile(str(path)))
        self.statusBar().showMessage(str(path))

    def _toggle_record_video(self, on: bool) -> None:
        if on:
            # Физические пиксели, а не логические: gdigrab снимает рабочий стол
            # как он есть, а Qt отдаёт координаты с учётом масштаба экрана.
            x, y, width, height = window_rect(self.viewport_page.viewport)
            stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
            out_dir = self._captures_dir()
            message = self.video.start(out_dir / f"capture-{stamp}.mkv",
                                       x, y, width, height)
            if not self.video.is_recording:
                self.act_record_video.setChecked(False)
                QMessageBox.warning(self, tr("Record video"), message)
        else:
            message = self.video.stop()
        self.statusBar().showMessage(message)

    def _actor_inspect(self) -> None:
        """Ролик покоя активного оружия — по нажатию, а не через двадцать секунд.

        Движок откажет, если руки заняты (перезарядка, смена ствола, прицел)
        или если у ствола нет ролика anm_bore. Второе — про Тень Чернобыля:
        осмотра там нет ни в конфигах, ни в hud-моделях, он появился только
        в Чистом небе и Зове Припяти. Точную причину пишет лог движка.
        """
        if not self.engine.alive:
            self.statusBar().showMessage(tr("engine is not running"))
            return
        if self.engine.actor_inspect():
            self.statusBar().showMessage(tr("inspecting the weapon"))
        else:
            self.statusBar().showMessage(tr("this weapon has no inspect animation, or it is busy"))

    def _set_start_point(self) -> None:
        """Замыкает цикл авторинга: дошли до нужной точки — нажали — записалось.

        Уровень берётся из движка, а не из sdk.ini: он мог смениться переходом.
        """
        position = self.engine.actor_position()
        if position is None:
            self.statusBar().showMessage(tr("actor not ready yet"))
            return

        heading = 0.0
        camera = self.engine.camera_get()
        if camera:
            heading = camera[1][0]

        proj.save_start(self.project, self.engine.level_name() or self.project.level,
                        position, heading)
        self.statusBar().showMessage(
            f"{tr('start point saved to sdk.ini')}: "
            f"{position[0]:.1f}, {position[1]:.1f}, {position[2]:.1f}")

    # -- прочее ------------------------------------------------------------

    def _on_render_size(self, w: int, h: int) -> None:
        self.status_label.setText(f"{w}x{h}")

    def _on_capture_changed(self, captured: bool) -> None:
        self.statusBar().showMessage(
            tr("mouse captured - Esc to release") if captured
            else tr("click the viewport to capture the mouse"))

    def _run_b3(self, mode: str) -> None:
        if not self.project:
            self.console.append(f"[b3] {tr('no resource set selected')}")
            return
        self.b3_build.start(self.bin_dir, self.project.gamedata, mode)

    def _open_search(self) -> None:
        gamedata = self.project.gamedata if self.project else Path.cwd()
        if self.search_window is None:
            self.search_window = SearchWindow(gamedata, self)
            self.search_window.file_activated.connect(self._on_search_hit)
        else:
            self.search_window.set_gamedata(gamedata)
        self.search_window.show()
        self.search_window.raise_()
        self.search_window.activateWindow()
        self.search_window.needle.setFocus()

    def _report_exports(self) -> None:
        """Одной строкой в консоль: что из нового реально нашлось в xrSdk.dll.

        Отвечает на вопрос, который иначе выясняется перебором — собран ли
        движок с нужными экспортами, или кнопки молча упираются в старую DLL.
        """
        names = ("xrsdk_pick", "xrsdk_select", "xrsdk_selected",
                 "xrsdk_sdk_mode", "xrsdk_ide_state", "xrsdk_ide_set_state")
        found = " ".join(f"{n.removeprefix('xrsdk_')}="
                         f"{'yes' if self.engine.supports(n) else 'NO'}" for n in names)
        self.console.append(f"[sdk] {found}")
        self.console.append(f"[sdk] -sdk mode: {self.engine.sdk_mode()}, "
                            f"ide state: {self.engine.ide_state()}")

    EDIT_MODE_NAMES = ("Move", "Rotate", "Scale")

    def _toggle_edit(self, on: bool) -> None:
        """Одна кнопка на выбор объектов, панель редактора и режимы правки.

        Порознь они бессмысленны: выбор без панели показывает рамку и молчит,
        панель без выбора всегда пуста, а режим правки без выбора — просто
        кнопка, отбирающая клавишу у управления.
        """
        for action in self.edit_modes.actions():
            action.setEnabled(on)

        if on:
            # Что-то одно должно быть выбрано, иначе непонятно, что делает
            # протаскивание. Прежний выбор при повторном включении сохраняется.
            if self.edit_modes.checkedAction() is None:
                self.act_move.setChecked(True)
            self._set_edit_mode(self.edit_modes.checkedAction())
        else:
            # Снять галочку в исключающей группе можно, только временно отпустив
            # исключительность: иначе Qt не даёт остаться без выбранного пункта.
            self.edit_modes.setExclusive(False)
            for action in self.edit_modes.actions():
                action.setChecked(False)
            self.edit_modes.setExclusive(True)

        if not on:
            # Снимаем выделение: рамка вокруг объекта — часть режима правки, и
            # оставаться в кадре после выхода из него она не должна.
            self.engine.select(-1)

        self._toggle_select_mode(on)
        self._toggle_ide(on)
        self._update_edit_badge()

    def _update_edit_badge(self) -> None:
        if not self.act_select.isChecked():
            self.select_badge.setText("")
            return
        action = self.edit_modes.checkedAction()
        mode = tr(self.EDIT_MODE_NAMES[int(action.data())]) if action else ""
        self.select_badge.setText(f"{tr('EDIT')} · {mode}" if mode else tr("EDIT"))

    def _toggle_ide(self, on: bool) -> None:
        # 0 hidden, 1 full (меню-бар, ввод перехвачен), 2 light (полупрозрачные
        # окна поверх сцены, ввод не перехвачен).
        #
        # Правка включает light, а не full. Разница ровно одна: в full движок
        # рисует поверх сцены свой меню-бар. Он ничего не умеет — пункты в нём
        # ведут в редакторы, которых в этой сборке нет, — а в кадр попадает.
        # Панель правки это отдельный ide_tool, и в light она видна.
        want = 2 if (on or self.engine.sdk_mode()) else 0
        before = self.engine.ide_state()
        ok = self.engine.set_ide_state(want)
        after = self.engine.ide_state()
        self.console.append(f"[sdk] ide_set_state({want}) -> "
                            f"{'ok' if ok else 'refused'}, state {before} -> {after}")
        if not ok:
            self.statusBar().showMessage(tr("this build of xrSdk.dll has no editor panel"))

    # --- перетаскивание ---------------------------------------------------
    #
    # Координаты нормируются здесь, а не в мосте: размер вьюпорта знает окно.

    # Метров перед игроком. То же число, что было у спавна на вкладке
    # постановки: рука дотягивается, и объект не оказывается внутри стены,
    # если стоять к ней вплотную.
    SPAWN_REACH = 4.0

    def _spawn_sections(self, sections: list) -> None:
        """Заспавнить выделенное перед игроком.

        Точка одна на все объекты, но каждый следующий приподнимается: десяток
        предметов в одной координате физика разбрасывает рывком, а лесенкой они
        просто ложатся стопкой и остаются там, где их поставили.
        """
        if not self.engine.alive:
            self.statusBar().showMessage(tr("engine is not running"))
            return

        view = self.engine.view()
        if not view:
            self.statusBar().showMessage(tr("actor not ready yet"))
            return

        (ox, oy, oz), (dx, dy, dz) = view
        base = (ox + dx * self.SPAWN_REACH, oy + dy * self.SPAWN_REACH + 0.3,
                oz + dz * self.SPAWN_REACH)

        spawner = getattr(self.resources, "spawner_panel", None)
        done, refused = 0, []
        for index, section in enumerate(sections):
            where = (base[0], base[1] + index * 0.25, base[2])
            if self.engine.npc_spawn(section, where) < 0:
                refused.append(section)
                if spawner is not None:
                    spawner.mark_refused(section)
            else:
                done += 1

        message = f"{tr('spawned')}: {done}"
        if refused:
            message += f", {tr('refused')}: {len(refused)}"
            self.console.append(f"[spawn] {tr('refused')}: {', '.join(refused)}")
        self.statusBar().showMessage(message)

    def _drop_section(self, section: str, x: float, y: float) -> None:
        """Секцию уронили в кадр: луч в точку броска и спавн туда.

        Место берётся из луча, а не из положения камеры: смысл жеста в том, что
        объект встаёт там, куда показали, а не там, откуда смотрят.
        """
        nx, ny = self._viewport_ndc(x, y)
        hit = self.engine.pick(nx, ny)
        if hit is None:
            self.statusBar().showMessage(tr("nothing under the cursor"))
            return

        _object_id, position = hit
        # Приподнимаем над точкой попадания: луч упирается в пол, а объект,
        # рождённый вровень с ним, проваливается сквозь него физикой.
        where = (position[0], position[1] + 0.3, position[2])
        spawned = self.engine.npc_spawn(section, where)

        spawner = getattr(self.resources, "spawner_panel", None)
        if spawned < 0:
            if spawner is not None:
                spawner.mark_refused(section)
            self.console.append(f"[drop] {section}: {tr('refused')}")
            self.statusBar().showMessage(f"{section}: {tr('refused')}")
            return

        # Выделяем и закрепляем сразу: почти всегда после броска объект хочется
        # подвинуть, а закрепление не даёт физике утащить его до первой правки.
        self.engine.select(spawned)
        self.engine.object_pin(spawned, True)
        self.console.append("[drop] {} -> id {} at {:.1f}, {:.1f}, {:.1f}".format(
            section, spawned, *where))
        self.statusBar().showMessage(f"[{spawned}] {section}")

    def _viewport_ndc(self, x: float, y: float) -> tuple[float, float]:
        view = self.viewport_page.viewport
        return x / max(1, view.width()), y / max(1, view.height())

    def _set_edit_mode(self, action) -> None:
        if action is None:
            return
        self.engine.drag_mode(int(action.data()))
        self._update_edit_badge()

    def edit_mode(self) -> int:
        action = self.edit_modes.checkedAction()
        return int(action.data()) if action is not None else 0

    def _drag_begin(self, x: float, y: float, axis: int) -> bool:
        if not self.engine.supports("xrsdk_drag_begin"):
            return False
        nx, ny = self._viewport_ndc(x, y)
        started = self.engine.drag_begin(nx, ny, self.edit_mode(), axis)
        if started:
            self.statusBar().showMessage(self._drag_hint(self.edit_mode(), axis))
        return started

    def _drag_to(self, x: float, y: float) -> None:
        nx, ny = self._viewport_ndc(x, y)
        values = self.engine.drag_to(nx, ny)
        if values is not None:
            self.statusBar().showMessage(self._format_transform(values))

    def _drag_end(self) -> None:
        self.engine.drag_end()
        selected = self.engine.selected()
        values = self.engine.object_transform(selected) if selected >= 0 else None
        if values is not None:
            self.console.append(f"[edit] {selected}  {self._format_transform(values)}")

    @staticmethod
    def _format_transform(values) -> str:
        return ("P {:.1f} {:.1f} {:.1f}   R {:.0f} {:.0f} {:.0f}   S {:.2f} {:.2f} {:.2f}"
                .format(*values))

    @staticmethod
    def _drag_hint(mode: int, axis: int) -> str:
        if mode == 1:
            return tr("rotating: pitch") if axis == 1 else (
                tr("rotating: roll") if axis == 2 else tr("rotating: yaw"))
        if mode == 2:
            return tr("scaling (visual only)")
        return tr("dragging by height (Shift)") if axis else tr("dragging on the ground plane")

    def _toggle_select_mode(self, on: bool) -> None:
        if self.bridge is not None:
            self.bridge.select_mode = on
            if not on:
                self.bridge.cancel_drag()
            # В захвате курсор спрятан и уводится в центр, координаты клика
            # теряют смысл — выбирать можно только с видимым курсором.
            if on:
                self.bridge.set_captured(False)
        # Значок собирает _update_edit_badge: он один знает и про режим правки.
        self.statusBar().showMessage(
            tr("click an object in the viewport") if on else tr("select mode off"))

    def _pick_at(self, x: float, y: float) -> None:
        """Клик по вьюпорту: луч в мир и подсветка того, во что попали."""
        self.console.append(f"[pick] click at {x:.0f}, {y:.0f}")
        if not self.engine.supports("xrsdk_pick"):
            self.statusBar().showMessage(tr("this build of xrSdk.dll has no picking"))
            return

        view = self.viewport_page.viewport
        hit = self.engine.pick(x / max(1, view.width()), y / max(1, view.height()))
        if hit is None:
            self.console.append("[pick] xrsdk_pick returned 0 (нет уровня, "
                                "или луч ни во что не попал)")
            self.statusBar().showMessage(tr("nothing under the cursor"))
            return

        object_id, position = hit

        # Свет ставится по клику раньше выбора объекта: пока режим включён,
        # клик принадлежит источнику, а не тому, во что упёрся луч.
        lights = getattr(self.resources, "light_panel", None)
        if lights is not None and lights.place_by_click and lights.place_at(position):
            where = "{:.1f}, {:.1f}, {:.1f}".format(*position)
            self.console.append(f"[light] {where}")
            self.statusBar().showMessage(f"{tr('light placed')}   {where}")
            return

        self.engine.select(object_id)
        where = "{:.1f}, {:.1f}, {:.1f}".format(*position)

        # id == -1 значит статическая геометрия уровня. Это не промах: точку в
        # мире мы узнали, просто выделять там нечего — геометрия не объект.
        if object_id < 0:
            self.statusBar().showMessage(f"{tr('level geometry')}   {where}")
            return

        info = self.engine.npc_info(object_id)
        name = info.get("name") or str(object_id)
        section = info.get("section", "")
        self.console.append(f"[pick] id {object_id}  {name}  {section}  {where}")
        self.statusBar().showMessage(f"[{object_id}] {name}   {section}   {where}")

    def _on_search_hit(self, path: str, line: int) -> None:
        self.statusBar().showMessage(f"{path}:{line}")

    # Что открывается редактором. Всё это текст в cp1251; двоичное сюда не
    # попадает, потому что открывать .dds или .ogf текстом бессмысленно.
    EDITABLE = (".script", ".lua", ".ltx", ".xml", ".ini", ".txt", ".shader", ".ps", ".vs", ".h")

    def _on_resource_activated(self, path: str) -> None:
        if Path(path).suffix.lower() in self.EDITABLE:
            self._open_editor_tab(Path(path))
            return
        self.statusBar().showMessage(path)

    # -- сценарий ----------------------------------------------------------
    #
    # Сбор и пересборка живут здесь, а не в панели сценария: свет знает панель
    # света, камеры — панель камер, состав — панель постановки. Тянуть их через
    # сценарий значило бы связать каждую панель с каждой.

    def _scenario_request(self, payload) -> None:
        """None — собрать сцену в сценарий, иначе — пересобрать сцену по нему."""
        if payload is None:
            self._scenario_grab()
        else:
            self._scenario_build(payload)

    def _scenario_grab(self) -> None:
        panel = self.console.scenario_panel
        lights = getattr(self.resources, "light_panel", None)
        cameras = getattr(self.resources, "camera_panel", None)
        staging = getattr(self.resources, "staging_panel", None)

        camera_rows = [scenario.Camera(shot.name, tuple(shot.position),
                                       tuple(shot.hpb), shot.fov)
                       for shot in (cameras.shots if cameras is not None else [])]

        light_rows = []
        for row in (lights.rows if lights is not None else []):
            if row.follow_camera:
                continue  # фонарь ездит на камере, ставить его заново некуда
            colour = row.color
            light_rows.append(scenario.Light(
                row.name, tuple(row.position),
                (colour.red(), colour.green(), colour.blue()),
                row.brightness, row.range, row.cone, row.spot, row.shadow))

        cast = []
        for npc in (staging.cast if staging is not None else []):
            transform = self.engine.object_transform(npc.engine_id)
            health = self.engine.npc_get_health(npc.engine_id)
            cast.append(scenario.Actor(
                section=npc.section,
                position=tuple(transform[0:3]) if transform else (0.0, 0.0, 0.0),
                angles=tuple(transform[3:6]) if transform else (0.0, 0.0, 0.0),
                health=health if health is not None else 1.0,
                items=[row["section"] for row in self.engine.npc_inventory(npc.engine_id)],
                pinned=self.engine.object_pinned(npc.engine_id),
                frozen=self.engine.npc_frozen(npc.engine_id),
            ))

        panel.grab(self.engine.level_name(), camera_rows, light_rows, cast)
        self.statusBar().showMessage(
            f"{tr('grabbed')}: {len(cast)} + {len(light_rows)} + {len(camera_rows)}")

    def _scenario_build(self, plan) -> None:
        """Поставить сцену заново по записанному.

        Уровень не перезагружаем, если мы уже на нём: загрузка стоит десятки
        секунд, а пересобирать постановку хочется часто.
        """
        if plan.level and (self.engine.level_name() or "") != plan.level:
            self.engine.jump_to_level(plan.level)
            self.statusBar().showMessage(
                f"{tr('loading the level')}: {plan.level} - {tr('press again when it is up')}")
            return

        if plan.actor_start:
            self.engine.actor_set_position(*plan.actor_start)
            self.engine.actor_set_direction(plan.actor_heading)

        placed = 0
        for entry in plan.cast:
            engine_id = self.engine.npc_spawn(entry.section, entry.position)
            if engine_id < 0:
                self.console.append(f"[scenario] {entry.section}: {tr('refused')}")
                continue
            placed += 1

            self.engine.object_set_transform(
                engine_id, (*entry.position, *entry.angles, 1.0, 1.0, 1.0))
            if entry.visual:
                self.engine.npc_set_visual(engine_id, entry.visual)
            for section in entry.items:
                self.engine.npc_give_item(engine_id, section)
            if entry.health:
                self.engine.npc_set_health(engine_id, entry.health)
            self.engine.object_pin(engine_id, entry.pinned)
            if entry.frozen:
                self.engine.npc_freeze(engine_id, True)

        self.statusBar().showMessage(f"{tr('rebuilt')}: {placed} / {len(plan.cast)}")

    def _open_story_tab(self, kind: str, ident: str) -> None:
        """Диалог или задание — вкладкой рядом с движком, как и файлы."""
        for index in range(1, self.tabs.count()):
            widget = self.tabs.widget(index)
            if isinstance(widget, StoryView) and (widget.kind, widget.ident) == (kind, ident):
                self.tabs.setCurrentIndex(index)
                return

        gamedata = self.project.path / "gamedata" if self.project else Path.cwd()
        view = StoryView(gamedata, kind, ident)
        view.source_requested.connect(lambda path: self._open_editor_tab(Path(path)))

        index = self.tabs.addTab(view, ident[:28])
        self.tabs.setTabToolTip(index, ident)
        self.tabs.setCurrentIndex(index)

    def _open_editor_tab(self, path: Path) -> None:
        """Открыть файл вкладкой рядом с движком.

        Именно здесь, а не сбоку в панели ресурсов: правка файла — это работа
        во весь экран, а панель ресурсов узкая и занята деревом. Один файл —
        одна вкладка; повторное открытие того же файла просто переключает на
        неё, иначе после часа работы в полосе висит десяток одинаковых.
        """
        for index in range(1, self.tabs.count()):
            widget = self.tabs.widget(index)
            if isinstance(widget, ScriptPanel) and widget.path == path:
                self.tabs.setCurrentIndex(index)
                return

        editor = ScriptPanel(self.engine)
        if not editor.open(path):
            self.statusBar().showMessage(f"{path.name}: {tr('could not open')}")
            return

        index = self.tabs.addTab(editor, path.name)
        self.tabs.setTabToolTip(index, str(path))
        self.tabs.setCurrentIndex(index)

    def _run_command(self, text: str) -> None:
        self.engine.console(text)
        self.viewport_page.viewport.setFocus()

    def _refresh_steps(self) -> None:
        rec = self.recorder.recording
        self.steps.set_steps([s.describe() for s in rec.steps], rec.duration)

    def _close_tab(self, index: int) -> None:
        if index == 0:
            return  # закреплена

        widget = self.tabs.widget(index)
        if isinstance(widget, ScriptPanel) and widget.modified:
            answer = QMessageBox.question(
                self, widget.path.name if widget.path else tr("Editor"),
                tr("The file has unsaved changes. Close anyway?"))
            if answer != QMessageBox.StandardButton.Yes:
                return

        self.tabs.removeTab(index)
        widget.deleteLater()

    def _close_step(self, what: str) -> None:
        # net594: разбор «SDK не закрывается» - каждый шаг закрытия в _appdata_/logs/sdk_close.log сразу на диск:
        # лог движка буферизован и при снятии процесса теряет хвост, а этот файл покажет, на каком шаге встали
        try:
            root = self.project.path if self.project else Path.cwd()
            path = root / "_appdata_" / "logs" / "sdk_close.log"
            path.parent.mkdir(parents=True, exist_ok=True)
            t0 = getattr(self, "_close_t0", None)
            if t0 is None:
                self._close_t0 = t0 = time.perf_counter()
            with open(path, "a", encoding="utf-8") as f:
                f.write(f"{datetime.now():%Y-%m-%d %H:%M:%S.%f} +{time.perf_counter() - t0:7.3f}s {what}\n")
                f.flush()
        except OSError:
            pass

    def closeEvent(self, event):  # noqa: N802 - именование Qt
        self._close_t0 = None
        self._close_step("close: begin")
        # Первым делом снимаем фильтр событий с приложения. Он живёт на
        # QApplication, а принадлежит окну: при выходе Qt разрушает окно вместе
        # с фильтром, но приложение продолжает слать события — и попадает по
        # уже освобождённому объекту. Это и есть ACCESS_VIOLATION в sip на
        # выходе: падал не движок, а мост Python↔Qt.
        guard = getattr(self, "input_guard", None)
        if guard is not None:
            app = QApplication.instance()
            if app is not None:
                app.removeEventFilter(guard)
            self.input_guard = None

        # The hang watchdog is a plain daemon thread; let it exit before Qt
        # tears down its thread storage, or Qt warns about a thread still
        # waiting on a destroyed QWaitCondition.
        stop = getattr(self, "_hang_stop", None)
        if stop is not None:
            stop.set()
            thread = getattr(self, "_hang_thread", None)
            if thread is not None:
                thread.join(2.0)
            self._hang_thread = None

        self._close_step("close: hang watchdog stopped")
        if self.search_window is not None:
            self.search_window.close()
        self.frame_timer.stop()
        self.log_tail.stop()
        if self.watch is not None:
            self.watch.close()
        self._close_step("close: windows, timers, stall watch closed")
        if self.video.is_recording:
            self.video.stop()
            self._close_step("close: video stopped")
        self.settings.setValue("viewport/preset", self.viewport_page.preset_index())
        cfg.save_layout(self, self.settings)
        self.settings.sync()
        self._close_step("close: layout saved, engine stop...")
        self.engine.stop()
        self._close_step("close: engine stopped")
        super().closeEvent(event)
        self._close_step("close: done")


def _report_fit(window) -> None:
    # net567: разбор - окно против экрана; если окно выше, виноват минимум доков (строка ниже)
    screen = window.screen()
    if screen is None:
        return
    avail = screen.availableGeometry()
    frame = window.frameGeometry()
    if frame.bottom() > avail.bottom() or frame.height() > avail.height():
        mins = ", ".join(f"{d.objectName()} {d.minimumSizeHint().height()}" for d in window.docks if d.isVisible())
        window.console.append(f"[sdk] window {frame.width()}x{frame.height()} at y={frame.y()} > screen "
                              f"{avail.width()}x{avail.height()}; min height {window.minimumSizeHint().height()} "
                              f"(docks: {mins})")


def main() -> int:
    app = WatchedApplication(sys.argv)
    app.setApplicationName("X-Ray SDK")

    # Держим ссылку: Qt фильтр себе не забирает, и собранный мусорщиком объект
    # оставил бы за собой висящий указатель. Без фильтра одиночный Alt уводит
    # окно в режим меню, и колесо со щелчками поверх зажатого Alt пропадают.
    app._alt_menu_blocker = install_alt_menu_blocker(app)

    window = MainWindow()
    window.show()
    # net566: не выше экрана - низ окна (консоль SDK) не под панелью задач; второй раз -
    # после раскладки доков, которые могут вырасти при первом показе
    cfg.fit_to_screen(window)
    QTimer.singleShot(800, lambda: (cfg.fit_to_screen(window), _report_fit(window)))
    window.start_engine()
    code = app.exec()
    window._close_step(f"app.exec returned {code}, process exit")
    # net594: выход сразу после остановки движка - без разбора интерпретатора и выгрузки DLL движка: потоки, что
    # движок оставил (пул задач, звук, драйвер), держали процесс при DLL_PROCESS_DETACH - окно закрыто, процесс висит.
    # Настройки и user.ltx к этому моменту сохранены (closeEvent, xrsdk_stop)
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(code)


if __name__ == "__main__":
    raise SystemExit(main())
