"""Вкладка настроек игры: типизированный редактор консольных переменных.

Список переменных берётся у движка (`Engine.settings()`), а не хранится здесь.
Захардкоженный список молча протух бы при первом переименовании. Здесь только
две вещи, которых движок сообщить не может: человеческие названия и то, в какую
группу переменную положить.
"""

from __future__ import annotations

from dataclasses import dataclass

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import (
    QCheckBox, QComboBox, QDoubleSpinBox, QFormLayout, QGroupBox, QHBoxLayout,
    QLabel, QLineEdit, QPushButton, QScrollArea, QSlider, QSpinBox, QVBoxLayout,
    QWidget,
)

from .i18n import tr
from . import keybinds

# Группы по префиксу имени. Порядок задаёт порядок на экране.
# Группы по префиксу имени. Порядок задаёт порядок на экране, а первое
# совпадение выигрывает — поэтому узкие группы стоят выше широких.
#
# Графику пришлось разложить на пять частей: под одним заголовком её больше
# сотни строк, и «найти нужное сразу» там не получается даже с поиском.
GROUPS: list[tuple[str, tuple[str, ...]]] = [
    ("Controls", ("mouse_", "cam_", "g_always_run", "bind", "key")),
    ("Screen", ("vid_", "rs_fullscreen", "rs_v_sync", "rs_refresh", "renderer", "rs_stats",
                "rs_always_active", "rs_screenmode")),
    ("Lighting and shadows", ("r2_sun", "r2_gi", "r2_ls_", "r2_slight", "r2_shadow", "r__shadow",
                              "r2_light", "r2_volumetric")),
    ("Post-processing", ("r2_aa", "r2_ssao", "r2_mblur", "r2_tonemap", "r2_dof", "r2_drops",
                         "r2_sun_shafts", "r2_soft", "r2_steep", "r2_detail_bump")),
    ("Textures and detail", ("texture_", "r__tf_", "r__detail", "r__geometry", "r__supersample",
                             "r__optimize", "r__lod")),
    # net576: небо и облака DG (виды облаков, -1 - по погоде), небесная механика
    ("Sky and clouds", ("dg_clouds", "dg_cirrus", "dg_cirrocumulus", "dg_alto", "dg_halo", "dg_sky", "dg_stars",
                        "dg_moon", "env_")),
    ("Graphics, other", ("rs_", "r__", "r1_", "r2_", "r3_", "r4_")),
    ("HUD", ("hud_",)),
    ("Sound", ("snd_",)),
    ("Gameplay", ("g_", "ai_", "alife", "npc_")),
    ("Other", ()),
]

# Человеческие названия. Чего нет — показывается как есть, это не ошибка.
LABELS: dict[str, str] = {
    "mouse_sens": "Mouse sensitivity",
    "mouse_invert": "Invert mouse",
    "cam_inert": "Camera inertia",
    "cam_slide_inert": "Camera slide inertia",
    "hud_fov": "Weapon field of view",
    "fov": "Field of view",
    "g_always_run": "Always run",
    "renderer": "Renderer",
    "vid_mode": "Resolution",
    "vid_window_mode": "Window mode",
    "rs_fullscreen": "Fullscreen",
    "rs_v_sync": "Vertical sync",
    "rs_stats": "Show statistics",
    "rs_vis_distance": "View distance",
    "rs_always_active": "Render when unfocused",
    "r__geometry_lod": "Geometry detail",
    "r__detail_density": "Grass density",
    "r__tf_aniso": "Anisotropic filtering",
    "r__supersample": "Supersampling",
    "r2_sun": "Sun shadows",
    "r2_sun_quality": "Sun shadow quality",
    "r2_sun_shafts": "Sun shafts",
    "r2_ssao": "Ambient occlusion",
    "r2_ssao_mode": "Ambient occlusion mode",
    "r2_aa": "Antialiasing",
    "r2_gi": "Global illumination",
    "r2_tf_mipbias": "Texture sharpness",
    "r2_slight_fade": "Light fade",
    "texture_lod": "Texture detail",
    "snd_volume_music": "Music volume",
    "snd_volume_eff": "Effects volume",
    "snd_cache_size": "Sound cache size",
}

# Человеческие названия действий. Ключи — имена из xr_level_controller.cpp.
BIND_LABELS: dict[str, str] = {
    "forward": "Forward", "back": "Back",
    "lstrafe": "Strafe left", "rstrafe": "Strafe right",
    "left": "Turn left", "right": "Turn right", "up": "Look up", "down": "Look down",
    "jump": "Jump", "crouch": "Crouch", "crouch_toggle": "Crouch toggle",
    "accel": "Walk (hold)", "sprint_toggle": "Sprint toggle",
    "llookout": "Lean left", "rlookout": "Lean right",
    "wpn_fire": "Fire", "wpn_zoom": "Aim", "wpn_reload": "Reload",
    "wpn_func": "Weapon function", "wpn_next": "Next weapon",
    "wpn_firemode_prev": "Previous fire mode", "wpn_firemode_next": "Next fire mode",
    "artefact": "Artefact", "use": "Use", "drop": "Drop",
    "torch": "Torch", "night_vision": "Night vision", "show_detector": "Detector",
    "use_bandage": "Use bandage", "use_medkit": "Use medkit",
    "inventory": "Inventory", "active_jobs": "Tasks", "map": "Map",
    "contacts": "Contacts", "scores": "Scores", "talk": "Talk",
    "quit": "Quit", "console": "Console", "screenshot": "Screenshot",
    "pause": "Pause", "quick_save": "Quick save", "quick_load": "Quick load",
    "buy_menu": "Buy menu", "skin_menu": "Skin menu", "team_menu": "Team menu",
    "cam_1": "Camera: first person", "cam_2": "Camera: third person",
    "cam_3": "Camera: free look", "cam_4": "Camera: fourth",
    "cam_zoom_in": "Camera zoom in", "cam_zoom_out": "Camera zoom out",
    "cam_autoaim": "Camera autoaim",
    "next_slot": "Next slot", "prev_slot": "Previous slot",
}

# Переменные, которые нельзя менять на лету. Смена рендера ("renderer") живая и
# идёт через хост (on_renderer_switch) - одной командой renderer_switch, прямо
# на загруженном уровне: сцена и камера остаются на месте.
READ_ONLY: set[str] = set()
# Переменные, применение которых делегируется хосту (имя -> атрибут-хук).
HOST_APPLIED = {"renderer": "on_renderer_switch"}


# Развёрнуты те группы, где строк немного и они нужны почти всегда.
EXPANDED_BY_DEFAULT = {"Controls", "Screen", "Sound"}


@dataclass
class _Row:
    name: str
    box: QGroupBox
    form: QFormLayout
    index: int
    matches: bool = True
    label: str = ""   # у привязок подпись своя; у переменных пусто и берётся из LABELS


def _label_for(name: str) -> str:
    return tr(LABELS.get(name, name))


def _group_for(name: str) -> str:
    for title, prefixes in GROUPS:
        if any(name.startswith(p) for p in prefixes):
            return title
    return "Other"


class SettingsPanel(QWidget):
    """Строится один раз по дампу от движка. Изменение применяется сразу."""

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        # Хук хоста для "renderer": callable(mode). Пока не задан, строка
        # остаётся read-only.
        self.on_renderer_switch = None
        self._rows: list[_Row] = []
        self._root = None   # корень набора ресурсов: оттуда читаются привязки

        self.filter = QLineEdit()
        self.filter.setPlaceholderText(tr("Filter settings"))
        self.filter.textChanged.connect(self._apply_filter)

        self._body = QWidget()
        self._body_layout = QVBoxLayout(self._body)
        self._body_layout.setContentsMargins(6, 6, 6, 6)
        self._body_layout.setSpacing(10)

        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setWidget(self._body)

        self.hint = QLabel(tr("Settings appear once the engine is running."))
        self.hint.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(4, 4, 4, 4)
        layout.addWidget(self.filter)
        layout.addWidget(scroll, 1)
        layout.addWidget(self.hint)

    def set_engine(self, engine) -> None:
        self._engine = engine

    def set_root(self, root) -> None:
        """Корень установки игры — там лежит user.ltx с текущими привязками."""
        self._root = root

    # -- построение --------------------------------------------------------

    def reload(self) -> None:
        rows = self._engine.settings()
        for i in reversed(range(self._body_layout.count())):
            item = self._body_layout.takeAt(i)
            if item.widget():
                item.widget().deleteLater()
        self._rows.clear()

        if not rows:
            self.hint.setText(tr("Settings appear once the engine is running."))
            return

        buckets: dict[str, list[dict]] = {title: [] for title, _ in GROUPS}
        for row in rows:
            buckets[_group_for(row["name"])].append(row)

        for title, _ in GROUPS:
            items = sorted(buckets[title], key=lambda r: r["name"])
            if not items:
                continue

            box = QGroupBox(f"{tr(title)}  ({len(items)})")
            # Сворачиваемая группа: у графики строк больше сотни, и держать их
            # все развёрнутыми — значит не видеть ничего.
            box.setCheckable(True)
            box.setChecked(title in EXPANDED_BY_DEFAULT)
            form = QFormLayout(box)
            form.setLabelAlignment(Qt.AlignmentFlag.AlignRight)
            box.toggled.connect(lambda on, b=box: self._set_group_expanded(b, on))

            for row in items:
                editor = self._editor_for(row)
                if editor is None:
                    continue
                label = QLabel(_label_for(row["name"]))
                label.setToolTip(row["name"])
                index = form.rowCount()
                form.addRow(label, editor)
                self._rows.append(_Row(row["name"], box, form, index))

            self._set_group_expanded(box, box.isChecked())
            self._body_layout.addWidget(box)

        binds = self._build_bindings()
        self._body_layout.addStretch(1)
        self.hint.setText(f"{len(rows)} {tr('settings')}, {binds} {tr('bindings')}")

    # -- управление --------------------------------------------------------
    #
    # Привязки живут отдельно от настроек, потому что они и в движке отдельно:
    # это не консольные переменные, `xrsdk_settings_dump` их не видит, и
    # настраиваются они командой `bind`. В интерфейсе их держим здесь же -
    # человеку всё равно, что внутри движка это два разных механизма.

    def _build_bindings(self) -> int:
        binds = keybinds.read_binds(self._root) if self._root else {}
        if not binds:
            return 0

        # Две кнопки и список занятых клавиш — над самими привязками, потому что
        # именно с них начинают, когда раскладка «уехала».
        head = QGroupBox(tr("Controls"))
        head_layout = QVBoxLayout(head)

        buttons = QHBoxLayout()
        default = QPushButton(tr("Game defaults"))
        default.setToolTip(tr("Everything from default_controls.ltx of this resource set"))
        default.clicked.connect(lambda: self._apply_scheme(
            keybinds.default_scheme(self._root), tr("Game defaults")))
        sdk = QPushButton(tr("SDK layout"))
        sdk.setToolTip(tr("Defaults plus: E use, Q tasks, C crouch, "
                          "Shift run, Ctrl walk, Tab free for the editor"))
        sdk.clicked.connect(lambda: self._apply_scheme(
            keybinds.sdk_scheme(self._root), tr("SDK layout")))
        buttons.addWidget(default)
        buttons.addWidget(sdk)
        buttons.addStretch(1)
        head_layout.addLayout(buttons)

        reserved = QLabel("\n".join(f"{key} — {tr(what)}" for key, what in keybinds.RESERVED))
        reserved.setWordWrap(True)
        reserved.setStyleSheet("color: #9a9aa2;")
        head_layout.addWidget(QLabel(tr("Held by the engine itself:")))
        head_layout.addWidget(reserved)
        self._body_layout.addWidget(head)

        # Действия, которых нет ни в одной нашей группе, не теряем: список
        # движка длиннее любого разбиения, и «пропало и не сказали» - худший
        # исход из возможных.
        grouped = {name for _title, names in keybinds.GROUPS for name in names}
        rest = tuple(a for a in keybinds.ACTIONS if a not in grouped)
        sections = list(keybinds.GROUPS) + ([("Other actions", rest)] if rest else [])

        total = 0
        for title, names in sections:
            rows = [a for a in names if a in keybinds.ACTIONS]
            if not rows:
                continue

            box = QGroupBox(f"{tr(title)}  ({len(rows)})")
            box.setCheckable(True)
            box.setChecked(title == "Movement")
            form = QFormLayout(box)
            form.setLabelAlignment(Qt.AlignmentFlag.AlignRight)
            box.toggled.connect(lambda on, b=box: self._set_group_expanded(b, on))

            for action in rows:
                caption = tr(BIND_LABELS.get(action, action))
                label = QLabel(caption)
                label.setToolTip(f"bind {action}")
                index = form.rowCount()
                form.addRow(label, self._bind_editor(action, binds.get(action, "")))
                self._rows.append(_Row(action, box, form, index, label=caption))
                total += 1

            self._set_group_expanded(box, box.isChecked())
            self._body_layout.addWidget(box)

        return total

    def _apply_scheme(self, scheme, title: str) -> None:
        """Разослать раскладку в движок и перечитать вкладку.

        Пустая клавиша означает `unbind`: в раскладке SDK так снимаются
        выглядывание из-за угла и «счёт», чтобы освободить Q, E и Tab.
        """
        if not scheme:
            return
        for action, key in scheme:
            self._engine.console(f"bind {action} {key}" if key else f"unbind {action}")
        self._engine.console("cfg_save")
        self.reload()   # перечитываем user.ltx, который движок только что записал

    def _bind_editor(self, action: str, current: str) -> QWidget:
        combo = QComboBox()
        combo.addItem(tr("not bound"), "")
        for token, caption in keybinds.KEYS:
            combo.addItem(f"{caption}   ({token})", token)

        found = combo.findData(current)
        # Клавиша, которой нет в нашей таблице, всё равно должна быть видна:
        # иначе она молча заменится на «не назначена» при первом же касании
        # соседней строки.
        if found < 0 and current:
            combo.addItem(f"{current}   (?)", current)
            found = combo.count() - 1
        combo.setCurrentIndex(max(found, 0))

        combo.currentIndexChanged.connect(
            lambda _i, a=action, c=combo: self._apply_bind(a, c.currentData()))
        return combo

    def _apply_bind(self, action: str, key: str) -> None:
        # unbind, а не «привязать к пустоте»: команда bind без клавиши движком
        # не разбирается и просто уходит в лог ошибкой.
        self._engine.console(f"bind {action} {key}" if key else f"unbind {action}")
        # Движок держит привязки в памяти и пишет user.ltx сам - но только при
        # выходе. Сохраняем сразу, иначе падение движка забирает с собой всю
        # раскладку, которую человек только что собрал.
        self._engine.console("cfg_save")

    def _editor_for(self, row: dict) -> QWidget | None:
        name, kind, value = row["name"], row["kind"], row["value"]
        read_only = name in READ_ONLY or (
            name in HOST_APPLIED and getattr(self, HOST_APPLIED[name], None) is None)

        if kind == "bool":
            box = QCheckBox()
            box.setChecked(value.strip().lower() in ("on", "1", "true", "yes"))
            box.setEnabled(not read_only)
            box.toggled.connect(lambda on, n=name: self._apply(n, "on" if on else "off"))
            return box

        if kind == "token":
            combo = QComboBox()
            combo.addItems(row["tokens"] or [value])
            if value in row["tokens"]:
                combo.setCurrentText(value)
            combo.setEnabled(not read_only)
            if read_only:
                combo.setToolTip(tr("Changing this requires a restart"))
            elif name == "renderer":
                combo.setToolTip(tr("Switches the renderer without leaving the level"))
            combo.currentTextChanged.connect(lambda text, n=name: self._apply(n, text))
            return combo

        if kind in ("int", "float"):
            return self._numeric_editor(row, read_only)

        if kind == "string":
            edit = QLineEdit(value)
            edit.setEnabled(not read_only)
            edit.editingFinished.connect(lambda e=edit, n=name: self._apply(n, e.text()))
            return edit

        return None

    def _numeric_editor(self, row: dict, read_only: bool) -> QWidget:
        """Ползунок, когда диапазон осмысленный; иначе просто поле.

        Открытый диапазон вроде [0, 1e9] ползунком не редактируется — там любое
        движение мыши перепрыгивает через всё полезное.
        """
        name, kind, value = row["name"], row["kind"], row["value"]
        try:
            lo, hi = float(row["min"]), float(row["max"])
            current = float(value)
        except ValueError:
            edit = QLineEdit(value)
            edit.setEnabled(not read_only)
            edit.editingFinished.connect(lambda e=edit, n=name: self._apply(n, e.text()))
            return edit

        sane_range = hi > lo and (hi - lo) <= 10000

        container = QWidget()
        box = QHBoxLayout(container)
        box.setContentsMargins(0, 0, 0, 0)
        box.setSpacing(6)

        if kind == "int":
            spin = QSpinBox()
            spin.setRange(int(lo), int(hi))
            spin.setValue(int(current))
        else:
            spin = QDoubleSpinBox()
            spin.setDecimals(3)
            spin.setRange(lo, hi)
            spin.setSingleStep(max((hi - lo) / 100.0, 0.001))
            spin.setValue(current)
        spin.setEnabled(not read_only)

        if sane_range:
            slider = QSlider(Qt.Orientation.Horizontal)
            slider.setRange(0, 1000)
            slider.setValue(int((current - lo) / (hi - lo) * 1000) if hi > lo else 0)
            slider.setEnabled(not read_only)

            def from_slider(pos: int, n=name, s=spin, a=lo, b=hi):
                s.blockSignals(True)
                s.setValue(int(a + (b - a) * pos / 1000) if isinstance(s, QSpinBox)
                           else a + (b - a) * pos / 1000)
                s.blockSignals(False)
                self._apply(n, f"{s.value()}")

            def to_slider(val, sl=slider, a=lo, b=hi):
                sl.blockSignals(True)
                sl.setValue(int((val - a) / (b - a) * 1000) if b > a else 0)
                sl.blockSignals(False)

            slider.valueChanged.connect(from_slider)
            spin.valueChanged.connect(to_slider)
            box.addWidget(slider, 1)

        spin.valueChanged.connect(lambda v, n=name: self._apply(n, f"{v}"))
        box.addWidget(spin)
        return container

    # -- применение --------------------------------------------------------

    def _apply(self, name: str, value: str) -> None:
        hook = HOST_APPLIED.get(name)
        if hook is not None:
            fn = getattr(self, hook, None)
            if fn is not None:
                fn(value)
                return
        self._engine.console(f"{name} {value}")

    @staticmethod
    def _set_row_visible(form: QFormLayout, index: int, visible: bool) -> None:
        # setRowVisible есть с Qt 6.4; ручное скрытие оставлено запасным путём,
        # потому что оно оставляет от строки пустое место в некоторых стилях.
        try:
            form.setRowVisible(index, visible)
        except AttributeError:
            for role in (QFormLayout.ItemRole.LabelRole, QFormLayout.ItemRole.FieldRole):
                item = form.itemAt(index, role)
                if item is not None and item.widget() is not None:
                    item.widget().setVisible(visible)

    def _set_group_expanded(self, box: QGroupBox, expanded: bool) -> None:
        for row in self._rows:
            if row.box is box:
                self._set_row_visible(row.form, row.index, expanded and row.matches)

    def _apply_filter(self, text: str) -> None:
        needle = text.strip().lower()

        # Поиск идёт по строкам, а не по группам: искали конкретную настройку,
        # а не раздел, в котором она лежит. При непустом запросе группы
        # раскрываются сами, иначе найденное осталось бы спрятанным.
        for row in self._rows:
            caption = row.label or _label_for(row.name)
            row.matches = (not needle
                           or needle in row.name.lower()
                           or needle in caption.lower())

        for box in {r.box for r in self._rows}:
            hits = [r for r in self._rows if r.box is box and r.matches]
            box.setVisible(bool(hits))
            if needle and hits:
                box.blockSignals(True)
                box.setChecked(True)
                box.blockSignals(False)
            self._set_group_expanded(box, box.isChecked())

    def retranslate(self) -> None:
        self.filter.setPlaceholderText(tr("Filter settings"))
        self.reload()
