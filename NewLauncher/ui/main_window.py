# -*- coding: utf-8 -*-
"""
main_window.py
Главное окно лаунчера Open X-Ray в стиле S.T.A.L.K.E.R.:
 - слева страница "КПК" (resources/index.html) с состоянием: часть серии,
   папка игры, движок, последний сейв (заполняется через window.setInfo);
 - справа меню: ОДИНОЧНАЯ ИГРА / ПРОДОЛЖИТЬ / НАСТРОЙКИ / ВЫХОД;
 - окно без рамки ОС, тянется (640x480 .. 8K), помнит размер и масштаб.

"Одиночная игра" — xrEngine.exe -<cop|cs|shoc> [доп. аргументы] с cwd = папка
игры: движок открывает главное меню. "Продолжить" добавляет
-start server(<последний сейв>/single/alife/load) client(localhost).
"""

import datetime
import json
import os
import subprocess
import sys

from PyQt5.QtCore import QEvent, QUrl, Qt, QTimer
from PyQt5.QtGui import QKeySequence
from PyQt5.QtWidgets import (
    QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
    QPushButton, QLabel, QMessageBox, QSizeGrip, QShortcut
)

from config import (
    load_config, save_config, build_launch_args, resource_path,
    game_dir, last_save, apply_window_mode,
)
from i18n import tr, load_language
from ui.settings_window import SettingsWindow
from ui.web_view import ZoomableWebView


class MenuButton(QPushButton):
    """Кнопка меню: крупная надпись + строка-пояснение под ней."""

    def __init__(self, primary=False, parent=None):
        super().__init__(parent)
        self.setObjectName("MenuButton")
        self.setProperty("primary", "true" if primary else "false")
        self.setCursor(Qt.PointingHandCursor)
        lay = QVBoxLayout(self)
        lay.setSpacing(2)
        self.title = QLabel()
        self.title.setObjectName("MenuButtonTitle")
        self.sub = QLabel()
        self.sub.setObjectName("MenuButtonSub")
        for l in (self.title, self.sub):
            l.setAttribute(Qt.WA_TransparentForMouseEvents)
            lay.addWidget(l)
        self._lay = lay

    def set_texts(self, title, sub=""):
        self.title.setText(title)
        self.sub.setText(sub)
        self.sub.setVisible(bool(sub))

    # цвета надписей задаём здесь: QSS-селекторы по свойству родителя до QLabel не доходят
    COLORS = {"primary": ("#ffd88a", "#d2b07a"), "normal": ("#e3d9b8", "#968d72"),
              "disabled": ("#5e5848", "#4e4a3c")}

    def apply_scale(self, s, height):
        self._s = s
        self.setFixedHeight(s(height))
        self._lay.setContentsMargins(s(16), s(6), s(12), s(6))
        self._restyle()

    def _restyle(self):
        s = getattr(self, "_s", None)
        if s is None:
            return
        big = self.property("primary") == "true"
        state = "disabled" if not self.isEnabled() else ("primary" if big else "normal")
        c_title, c_sub = self.COLORS[state]
        self.title.setStyleSheet(f"font-size:{s(18 if big else 14)}px; font-weight:600; "
                                 f"letter-spacing:{s(2)}px; color:{c_title}; background:transparent;")
        self.sub.setStyleSheet(f"font-size:{s(11)}px; color:{c_sub}; background:transparent;")

    def changeEvent(self, event):
        super().changeEvent(event)
        if event.type() == QEvent.EnabledChange:
            self._restyle()


class MainWindow(QMainWindow):
    MIN_W, MIN_H = 640, 480
    MAX_W, MAX_H = 7680, 4320
    BASE_W, BASE_H = 1000, 620      # эталон для scale = 1.0
    SCREEN_FRACTION = 0.5           # ширина окна при первом запуске
    MIN_SCALE, MAX_SCALE = 0.75, 3.5
    SAVE_DEBOUNCE_MS = 500

    def __init__(self):
        super().__init__()
        self.cfg = load_config()
        self._current_scale = None
        self._last_save = None

        self.setWindowFlags(Qt.Window | Qt.FramelessWindowHint)

        self._save_timer = QTimer(self)
        self._save_timer.setSingleShot(True)
        self._save_timer.timeout.connect(self._persist_config)

        self._build_ui()
        self._setup_zoom_shortcuts()
        self._load_start_page()
        self._configure_geometry()
        self.retranslate_ui()

    # ------------------------------------------------------------- sizing
    def _configure_geometry(self):
        self.setMinimumSize(self.MIN_W, self.MIN_H)
        self.setMaximumSize(self.MAX_W, self.MAX_H)
        screen = QApplication.primaryScreen().availableGeometry()

        saved_w, saved_h = self.cfg.get("window_width"), self.cfg.get("window_height")
        if (isinstance(saved_w, int) and isinstance(saved_h, int)
                and self.MIN_W <= saved_w <= self.MAX_W and self.MIN_H <= saved_h <= self.MAX_H):
            target_w, target_h = min(saved_w, screen.width()), min(saved_h, screen.height())
        else:
            target_w = max(self.MIN_W, min(int(screen.width() * self.SCREEN_FRACTION), screen.width()))
            target_h = max(self.MIN_H, min(int(target_w * self.BASE_H / self.BASE_W), screen.height()))

        self.resize(target_w, target_h)
        frame = self.frameGeometry()
        frame.moveCenter(screen.center())
        self.move(frame.topLeft())
        self._apply_scale(self._compute_scale(target_w, target_h))

    def _compute_scale(self, width, height):
        scale = min(width / self.BASE_W, height / self.BASE_H)
        return max(self.MIN_SCALE, min(scale, self.MAX_SCALE))

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self._apply_scale(self._compute_scale(self.width(), self.height()))
        self._save_timer.start(self.SAVE_DEBOUNCE_MS)

    def _persist_config(self):
        self.cfg["window_width"] = self.width()
        self.cfg["window_height"] = self.height()
        save_config(self.cfg)

    def closeEvent(self, event):
        self._persist_config()
        super().closeEvent(event)

    def _apply_scale(self, scale):
        if self._current_scale == scale:
            return
        self._current_scale = scale

        def s(v):
            return max(1, round(v * scale))

        self.titlebar_widget.setFixedHeight(s(34))
        self.footer_widget.setFixedHeight(s(30))
        self.menu_widget.setFixedWidth(s(290))
        self.menu_layout.setContentsMargins(s(18), s(20), s(18), s(16))
        self.menu_layout.setSpacing(s(10))

        self.title_label.setStyleSheet(f"font-size:{s(11)}px;")
        self.title_mark.setStyleSheet(f"font-size:{s(13)}px;")
        self.status_label.setStyleSheet(f"font-size:{s(11)}px;")
        self.menu_header.setStyleSheet(f"font-size:{s(11)}px;")
        self.menu_mode.setStyleSheet(f"font-size:{s(11)}px;")

        self.btn_single.apply_scale(s, 74)
        self.btn_continue.apply_scale(s, 58)
        self.btn_settings.apply_scale(s, 44)
        self.btn_exit.apply_scale(s, 44)

        for b in (self.btn_min, self.btn_close):
            b.setFixedSize(s(30), s(26))
            b.setStyleSheet(f"font-size:{s(12)}px;")
        self.size_grip.setFixedSize(s(16), s(16))

    # ------------------------------------------------------------------ UI
    def _build_ui(self):
        central = QWidget()
        central.setObjectName("Root")
        self.setCentralWidget(central)

        root = QVBoxLayout(central)
        root.setContentsMargins(1, 1, 1, 1)
        root.setSpacing(0)
        root.addWidget(self._build_titlebar())

        body = QHBoxLayout()
        body.setContentsMargins(0, 0, 0, 0)
        body.setSpacing(0)

        self.webview = ZoomableWebView()
        self.webview.setObjectName("WebView")
        self.webview.page().setBackgroundColor(Qt.transparent)
        self.webview.zoomChanged.connect(self._on_zoom_changed)
        self.webview.loadFinished.connect(lambda ok: self._push_page_info())
        self.webview.setZoomFactor(ZoomableWebView.clamp(self.cfg.get("zoom_factor", 1.0)))
        body.addWidget(self.webview, stretch=1)
        body.addWidget(self._build_menu())

        root.addLayout(body, stretch=1)
        root.addWidget(self._build_footer())

    def _build_titlebar(self):
        bar = QWidget()
        bar.setObjectName("TitleBar")
        self.titlebar_widget = bar
        layout = QHBoxLayout(bar)
        layout.setContentsMargins(12, 0, 4, 0)
        layout.setSpacing(8)

        self.title_mark = QLabel("☢")
        self.title_mark.setObjectName("TitleBarMark")
        self.title_label = QLabel()
        self.title_label.setObjectName("TitleBarLabel")
        layout.addWidget(self.title_mark)
        layout.addWidget(self.title_label)
        layout.addStretch(1)

        self.btn_min = QPushButton("—")
        self.btn_min.setObjectName("WinButton")
        self.btn_min.clicked.connect(self.showMinimized)
        self.btn_close = QPushButton("✕")
        self.btn_close.setObjectName("WinButtonClose")
        self.btn_close.clicked.connect(self.close)
        for b in (self.btn_min, self.btn_close):
            b.setCursor(Qt.PointingHandCursor)
            layout.addWidget(b)

        bar.mousePressEvent = self._titlebar_mouse_press
        bar.mouseMoveEvent = self._titlebar_mouse_move
        self._drag_pos = None
        return bar

    def _build_menu(self):
        menu = QWidget()
        menu.setObjectName("Menu")
        menu.setAttribute(Qt.WA_StyledBackground, True)
        self.menu_widget = menu
        lay = QVBoxLayout(menu)
        self.menu_layout = lay

        self.menu_header = QLabel()
        self.menu_header.setObjectName("MenuHeader")
        lay.addWidget(self.menu_header)

        self.btn_single = MenuButton(primary=True)
        self.btn_single.clicked.connect(lambda: self._start_game(None))
        self.btn_continue = MenuButton()
        self.btn_continue.clicked.connect(self._on_continue)
        lay.addWidget(self.btn_single)
        lay.addWidget(self.btn_continue)
        lay.addStretch(1)

        self.btn_settings = MenuButton()
        self.btn_settings.clicked.connect(self._open_settings)
        self.btn_exit = MenuButton()
        self.btn_exit.clicked.connect(self.close)
        lay.addWidget(self.btn_settings)
        lay.addWidget(self.btn_exit)

        self.menu_mode = QLabel()
        self.menu_mode.setObjectName("MenuMode")
        self.menu_mode.setAlignment(Qt.AlignRight)
        lay.addWidget(self.menu_mode)
        return menu

    def _build_footer(self):
        bar = QWidget()
        bar.setObjectName("Footer")
        self.footer_widget = bar
        layout = QHBoxLayout(bar)
        layout.setContentsMargins(12, 0, 2, 0)
        self.status_label = QLabel()
        self.status_label.setObjectName("StatusLabel")
        layout.addWidget(self.status_label)
        layout.addStretch(1)
        self.size_grip = QSizeGrip(self)
        self.size_grip.setObjectName("SizeGrip")
        layout.addWidget(self.size_grip, 0, Qt.AlignBottom | Qt.AlignRight)
        return bar

    # ---------------------------------------------------------- текст
    def retranslate_ui(self):
        self.setWindowTitle(tr("window_title"))
        self.title_label.setText(tr("title_bar"))
        self.menu_header.setText(tr("menu_header"))
        self.btn_single.set_texts(tr("btn_single"), tr("btn_single_sub"))
        self.btn_settings.set_texts(tr("btn_settings"))
        self.btn_exit.set_texts(tr("btn_exit"))
        self._refresh_state()

    def _refresh_state(self):
        """Последний сейв, статус и страница КПК — после старта и после настроек."""
        self._last_save = last_save(self.cfg)
        if self._last_save:
            self.btn_continue.set_texts(tr("btn_continue"), tr("btn_continue_sub", save=self._last_save[0]))
            self.btn_continue.setEnabled(True)
        else:
            self.btn_continue.set_texts(tr("btn_continue"), tr("btn_continue_none"))
            self.btn_continue.setEnabled(False)
        self.menu_mode.setText(tr("mode_" + self.cfg.get("game_mode", "cop")))
        self.status_label.setText(self._status_text())
        self._push_page_info()

    def _status_text(self):
        mode = tr("mode_" + self.cfg.get("game_mode", "cop"))
        win = tr("window_" + self.cfg.get("window_mode", "keep"))
        zoom = int(round(self.cfg.get("zoom_factor", 1.0) * 100))
        return (f"{tr('status_mode_label')}: {mode}   ·   "
                f"{tr('status_window_label')}: {win}   ·   "
                f"{tr('status_zoom_label')}: {zoom}%")

    def _push_page_info(self):
        gdir = game_dir(self.cfg)
        engine = self.cfg.get("engine_path", "")
        save = None
        if self._last_save:
            stamp = datetime.datetime.fromtimestamp(self._last_save[1]).strftime("%d.%m.%Y %H:%M")
            save = f"{self._last_save[0]}  ({stamp})"
        keys = ("page_tag", "page_title", "page_lead", "page_game", "page_dir", "page_engine",
                "page_save", "page_save_none", "page_ok", "page_missing", "page_hint")
        data = {
            "t": {k: tr(k) for k in keys},
            "game": tr("mode_" + self.cfg.get("game_mode", "cop")),
            "dir": gdir,
            "dir_ok": os.path.isfile(os.path.join(gdir, "fsgame.ltx")),
            "engine": engine,
            "engine_ok": os.path.isfile(engine),
            "save": save,
        }
        js = "window.setInfo && window.setInfo(%s);" % json.dumps(data, ensure_ascii=False)
        self.webview.page().runJavaScript(js)

    # --------------------------------------------------------------- logic
    def _load_start_page(self):
        index_path = resource_path(os.path.join("resources", "index.html"))
        if os.path.exists(index_path):
            self.webview.load(QUrl.fromLocalFile(index_path))
        else:
            self.webview.setHtml(
                "<body style='background:#16150f;color:#e3a444;font-family:Consolas,monospace;"
                "display:flex;align-items:center;justify-content:center;height:100vh;'>"
                f"<h2>{tr('err_index_not_found')}</h2></body>")

    def _on_zoom_changed(self, factor):
        self.cfg["zoom_factor"] = round(factor, 2)
        self.status_label.setText(self._status_text())
        self._save_timer.start(self.SAVE_DEBOUNCE_MS)

    def _setup_zoom_shortcuts(self):
        """Ctrl+ / Ctrl- / Ctrl+0. Дубли комбинаций отсекаем: два одинаковых QShortcut глушат друг друга."""
        self._zoom_shortcuts = []
        seen = set()

        def register(sequences, slot):
            for seq in sequences:
                if seq.isEmpty() or seq.toString() in seen:
                    continue
                seen.add(seq.toString())
                sc = QShortcut(seq, self)
                sc.activated.connect(slot)
                self._zoom_shortcuts.append(sc)

        register([QKeySequence(QKeySequence.ZoomIn), QKeySequence("Ctrl++"), QKeySequence("Ctrl+=")],
                 self.webview.zoom_in)
        register([QKeySequence(QKeySequence.ZoomOut), QKeySequence("Ctrl+-")], self.webview.zoom_out)
        register([QKeySequence("Ctrl+0")], self.webview.zoom_reset)

    def _open_settings(self):
        dlg = SettingsWindow(self, scale=self._current_scale or 1.0)
        if dlg.exec_() == SettingsWindow.Accepted:
            size = (self.cfg.get("window_width"), self.cfg.get("window_height"), self.cfg.get("zoom_factor"))
            self.cfg = load_config()
            self.cfg["window_width"], self.cfg["window_height"], self.cfg["zoom_factor"] = size
            load_language(self.cfg.get("language", "ru"))
            self.retranslate_ui()

    def _on_continue(self):
        self._refresh_state()           # сейв мог появиться/смениться, пока лаунчер был открыт
        if self._last_save:
            self._start_game(self._last_save[0])

    def _start_game(self, save_name):
        if sys.platform != "win32":
            QMessageBox.warning(self, tr("err_unsupported_platform_title"), tr("err_unsupported_platform_text"))
            return

        engine = self.cfg.get("engine_path", "")
        gdir = game_dir(self.cfg)
        if not os.path.isfile(engine):
            QMessageBox.critical(self, tr("err_engine_not_found_title"),
                                 tr("err_engine_not_found_text", path=engine))
            return
        if not os.path.isfile(os.path.join(gdir, "fsgame.ltx")):
            QMessageBox.critical(self, tr("err_game_dir_title"), tr("err_game_dir_text", path=gdir))
            return

        try:
            apply_window_mode(self.cfg)
        except OSError:
            pass  # user.ltx занят/только чтение — игра стартует со своим режимом

        cmd = [engine] + build_launch_args(self.cfg, save_name)
        try:
            # cwd = папка игры: движок берёт fsgame.ltx из рабочей папки
            subprocess.Popen(cmd, cwd=gdir)
        except OSError as e:
            QMessageBox.critical(self, tr("err_failed_start_title"), tr("err_failed_start_text", error=e))
            return

        if self.cfg.get("close_on_start", True):
            self.close()

    # -------------------------------------------------- перетаскивание окна
    def _titlebar_mouse_press(self, event):
        if event.button() == Qt.LeftButton:
            self._drag_pos = event.globalPos() - self.frameGeometry().topLeft()
            event.accept()

    def _titlebar_mouse_move(self, event):
        if event.buttons() == Qt.LeftButton and self._drag_pos is not None:
            self.move(event.globalPos() - self._drag_pos)
            event.accept()
