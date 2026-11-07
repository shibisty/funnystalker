# -*- coding: utf-8 -*-
"""
settings_window.py
Настройки лаунчера Open X-Ray:
 - часть серии (cop / cs / shoc) — аргумент -cop / -cs / -shoc;
 - путь к xrEngine.exe и папка игры (своя для каждой части);
 - режим экрана — пишется в user.ltx игры (rs_fullscreen) перед запуском;
 - доп. аргументы движка;
 - язык интерфейса лаунчера (на игру не влияет).
Масштаб берётся у главного окна, чтобы на 4K диалог не был мелким.
"""

import os

from PyQt5.QtCore import Qt
from PyQt5.QtWidgets import (
    QDialog, QLabel, QVBoxLayout, QHBoxLayout, QPushButton, QButtonGroup,
    QRadioButton, QFrame, QLineEdit, QCheckBox, QFileDialog
)

from config import load_config, save_config, GAME_MODES
from i18n import tr

WINDOW_MODES = ("keep", "windowed", "fullscreen")
LANGS = ("ru", "ua", "eng")


class SettingsWindow(QDialog):
    BASE_W, BASE_H = 560, 600

    def __init__(self, parent=None, scale: float = 1.0):
        super().__init__(parent)
        self.scale = max(0.75, min(scale, 3.5))
        self.setWindowFlags(Qt.Dialog | Qt.CustomizeWindowHint | Qt.WindowTitleHint | Qt.WindowCloseButtonHint)
        self.cfg = load_config()
        self._dirs = dict(self.cfg.get("game_dirs", {}))
        self._mode = self.cfg.get("game_mode", "cop")
        self._build_ui()
        self._load_values()
        self._apply_scale()

    def _s(self, v):
        return max(1, round(v * self.scale))

    # ------------------------------------------------------------------ UI
    def _build_ui(self):
        self.setWindowTitle(tr("settings_title"))
        root = QVBoxLayout(self)
        self._root_layout = root

        self.title_label = QLabel(tr("settings_title"))
        self.title_label.setObjectName("SettingsTitle")
        root.addWidget(self.title_label)
        root.addWidget(self._divider())

        self.sections = []
        self.radios = []
        self.texts = []

        # --- часть серии ---
        root.addWidget(self._section(tr("section_game")))
        self.mode_group, row = self._radio_row([tr("mode_" + m) for m in GAME_MODES])
        self.mode_group.idClicked.connect(self._on_mode_changed)
        root.addLayout(row)

        # --- пути ---
        root.addWidget(self._section(tr("section_paths")))
        self.ed_engine, row = self._path_row(tr("label_engine"), self._browse_engine)
        root.addLayout(row)
        self.ed_dir, row = self._path_row(tr("label_game_dir"), self._browse_dir)
        root.addLayout(row)

        # --- экран ---
        root.addWidget(self._section(tr("section_display")))
        self.win_group, row = self._radio_row([tr("window_" + m) for m in WINDOW_MODES])
        root.addLayout(row)

        # --- аргументы ---
        root.addWidget(self._section(tr("section_args")))
        self.ed_args = QLineEdit()
        self.ed_args.setPlaceholderText("-nosplash -r_api vulkan")
        self.texts.append(self.ed_args)
        root.addWidget(self.ed_args)
        self.cb_close = QCheckBox(tr("close_on_start"))
        self.radios.append(self.cb_close)
        root.addWidget(self.cb_close)

        # --- язык лаунчера ---
        root.addWidget(self._section(tr("section_language")))
        self.lang_group, row = self._radio_row([tr("lang_" + l) for l in LANGS])
        root.addLayout(row)

        root.addStretch(1)
        root.addWidget(self._divider())

        btns = QHBoxLayout()
        btns.addStretch(1)
        self.btn_cancel = QPushButton(tr("btn_cancel"))
        self.btn_cancel.setObjectName("SecondaryButton")
        self.btn_save = QPushButton(tr("btn_save"))
        self.btn_save.setObjectName("PrimaryButton")
        for b in (self.btn_cancel, self.btn_save):
            b.setCursor(Qt.PointingHandCursor)
            btns.addWidget(b)
        self.btn_cancel.clicked.connect(self.reject)
        self.btn_save.clicked.connect(self._on_save)
        self.btn_save.setDefault(True)
        root.addLayout(btns)

    def _divider(self):
        d = QFrame()
        d.setObjectName("Divider")
        d.setFrameShape(QFrame.HLine)
        return d

    def _section(self, text):
        lbl = QLabel(text)
        lbl.setObjectName("SectionLabel")
        self.sections.append(lbl)
        return lbl

    def _radio_row(self, labels):
        group = QButtonGroup(self)
        row = QHBoxLayout()
        for i, text in enumerate(labels):
            rb = QRadioButton(text)
            group.addButton(rb, i)
            self.radios.append(rb)
            row.addWidget(rb)
        row.addStretch(1)
        return group, row

    def _path_row(self, label, on_browse):
        col = QVBoxLayout()
        col.setSpacing(3)
        lbl = QLabel(label)
        lbl.setObjectName("FieldLabel")
        self.sections.append(lbl)
        line = QHBoxLayout()
        ed = QLineEdit()
        btn = QPushButton(tr("btn_browse"))
        btn.setObjectName("BrowseButton")
        btn.setCursor(Qt.PointingHandCursor)
        btn.clicked.connect(on_browse)
        self.texts.append(ed)
        self.browse_buttons = getattr(self, "browse_buttons", []) + [btn]
        line.addWidget(ed, 1)
        line.addWidget(btn)
        col.addWidget(lbl)
        col.addLayout(line)
        return ed, col

    # --------------------------------------------------------------- scale
    def _apply_scale(self):
        s = self._s
        self.setFixedSize(s(self.BASE_W), s(self.BASE_H))
        self._root_layout.setContentsMargins(s(26), s(22), s(26), s(18))
        self._root_layout.setSpacing(s(9))
        self.title_label.setStyleSheet(f"font-size:{s(17)}px; font-weight:600;")
        for lbl in self.sections:
            lbl.setStyleSheet(f"font-size:{s(11)}px;")
        for w in self.radios:
            w.setStyleSheet(f"font-size:{s(13)}px;")
        for ed in self.texts:
            ed.setFixedHeight(s(30))
            ed.setStyleSheet(f"font-size:{s(12)}px; font-family:Consolas;")
        for b in self.browse_buttons:
            b.setFixedSize(s(36), s(30))
        for b in (self.btn_cancel, self.btn_save):
            b.setStyleSheet(f"padding:{s(8)}px {s(22)}px; font-size:{s(12)}px;")

    # --------------------------------------------------------------- logic
    def _load_values(self):
        self.mode_group.button(GAME_MODES.index(self._mode)).setChecked(True)
        self.ed_dir.setText(self._dirs.get(self._mode, ""))
        self.ed_engine.setText(self.cfg.get("engine_path", ""))
        wm = self.cfg.get("window_mode", "keep")
        self.win_group.button(WINDOW_MODES.index(wm if wm in WINDOW_MODES else "keep")).setChecked(True)
        self.ed_args.setText(self.cfg.get("extra_args", ""))
        self.cb_close.setChecked(bool(self.cfg.get("close_on_start", True)))
        lang = self.cfg.get("language", "ru")
        self.lang_group.button(LANGS.index(lang if lang in LANGS else "ru")).setChecked(True)

    def _on_mode_changed(self, idx):
        # у каждой части своя папка: запоминаем введённую и показываем папку новой части
        self._dirs[self._mode] = self.ed_dir.text().strip()
        self._mode = GAME_MODES[idx]
        self.ed_dir.setText(self._dirs.get(self._mode, ""))

    def _browse_engine(self):
        start = os.path.dirname(self.ed_engine.text()) or ""
        path, _ = QFileDialog.getOpenFileName(self, tr("label_engine"), start, "xrEngine (*.exe)")
        if path:
            self.ed_engine.setText(os.path.normpath(path))

    def _browse_dir(self):
        path = QFileDialog.getExistingDirectory(self, tr("label_game_dir"), self.ed_dir.text())
        if path:
            self.ed_dir.setText(os.path.normpath(path))

    def _on_save(self):
        self._dirs[self._mode] = self.ed_dir.text().strip()
        self.cfg["game_mode"] = self._mode
        self.cfg["game_dirs"] = self._dirs
        self.cfg["engine_path"] = self.ed_engine.text().strip()
        self.cfg["window_mode"] = WINDOW_MODES[max(0, self.win_group.checkedId())]
        self.cfg["extra_args"] = self.ed_args.text().strip()
        self.cfg["close_on_start"] = self.cb_close.isChecked()
        self.cfg["language"] = LANGS[max(0, self.lang_group.checkedId())]
        save_config(self.cfg)
        self.accept()
