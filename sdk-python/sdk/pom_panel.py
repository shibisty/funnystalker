"""Вкладка «Параллакс»: глубина, тень, дальность и метод POM для материала под прицелом (net1050, dg_plan §3.20, 6г).

Рабочий цикл: навести прицел на стену, «Под прицелом» (консольная `r_pom_pick` пишет `_appdata_/dg_pom_pick.txt`),
подвигать ползунки - каждое изменение сразу уходит в движок командой `r_pom_set` (видно на экране), «Записать» кладёт
строку материала в `configs/dg_pom_materials.ltx`, раздел `[textures]` - она переживёт перезапуск. «Как у класса»
снимает свою строку (значение -1 - берётся множитель класса).

Файл конфигурации правится построчно и в прежней кодировке (cp1251, CRLF): комментарии и порядок остаются как были.
"""

from __future__ import annotations

import time
from pathlib import Path

from PyQt6.QtCore import QTimer
from PyQt6.QtWidgets import (
    QCheckBox, QComboBox, QDoubleSpinBox, QFormLayout, QGroupBox, QHBoxLayout, QLabel, QMessageBox, QPushButton,
    QVBoxLayout, QWidget,
)

from .i18n import tr

# метод -> подпись; порядок = числа r_pom_method (dg_plan 7а), первая строка - «как у класса» (-1)
METHODS = (
    (-1, "As the class"),
    (0, "0 - steep parallax (original)"),
    (1, "1 - offset limiting (one step)"),
    (2, "2 - POM"),
    (3, "3 - POM + secant"),
    (4, "4 - relief (bisection)"),
    (5, "5 - cone step (needs a cone map)"),
    (6, "6 - relaxed cone (needs a cone map)"),
)


def parse_pick(text: str) -> dict[str, str]:
    """`ключ=значение` по строкам файла `dg_pom_pick.txt`; лишнее и пустое пропускается."""
    out: dict[str, str] = {}
    for line in text.splitlines():
        key, sep, value = line.partition("=")
        if sep and key.strip():
            out[key.strip()] = value.strip()
    return out


def _fmt(value: float) -> str:
    text = f"{value:.2f}".rstrip("0").rstrip(".")
    return text or "0"


def texture_line(texture: str, depth: float, shadow: float, dist: float, method: int) -> str:
    """Строка `[textures]`: `имя = глубина, тень, дальность[, метод]`; -1 у числа - как у класса.

    Метод пишется только если задан: короткая строка остаётся совместимой с net1017.
    """
    parts = [_fmt(depth), _fmt(shadow), _fmt(dist)]
    if method >= 0:
        parts.append(str(method))
    return f"{texture} = {', '.join(parts)}"


def update_textures_section(text: str, texture: str, line: str | None) -> str:
    """Меняет, добавляет (`line` задана) или убирает (`None`) строку материала в `[textures]` текста `.ltx`.

    Перевод строк и остальное содержимое сохраняются; нет раздела - он дописывается в конец.
    """
    newline = "\r\n" if "\r\n" in text else "\n"
    lines = text.split(newline)
    key = texture.strip().lower().replace("/", "\\")
    start = next((i for i, ln in enumerate(lines) if ln.strip().lower() == "[textures]"), None)
    if start is None:
        if line is None:
            return text
        if lines and lines[-1] == "":
            lines.pop()
        lines += ["", "[textures]", line, ""]
        return newline.join(lines)
    end = len(lines)
    for i in range(start + 1, len(lines)):
        if lines[i].strip().startswith("["):
            end = i
            break
    found = None
    for i in range(start + 1, end):
        raw = lines[i].strip()
        if not raw or raw.startswith(";"):
            continue
        name = raw.partition("=")[0].strip().lower().replace("/", "\\")
        if name == key:
            found = i
            break
    if found is not None:
        if line is None:
            del lines[found]
        else:
            lines[found] = line
    elif line is not None:
        at = end
        while at > start + 1 and lines[at - 1].strip() == "":
            at -= 1
        lines.insert(at, line)
    return newline.join(lines)


class PomPanel(QWidget):
    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._appdata: Path | None = None
        self._config: Path | None = None
        self._texture = ""
        self._updating = False
        self._pick_stamp = 0.0
        self._polls = 0

        self.btn_pick = QPushButton(tr("Under the crosshair"))
        self.btn_pick.setToolTip(tr("Reads the static material the crosshair points at (r_pom_pick)"))
        self.btn_pick.clicked.connect(self._pick)
        self.status = QLabel(tr("Point the crosshair at a wall and press the button."))
        self.status.setWordWrap(True)

        self.name = QLabel("-")
        self.name.setWordWrap(True)
        self.name.setStyleSheet("font-weight: bold;")
        self.info = QLabel("")
        self.info.setWordWrap(True)

        self.depth = self._spin(0.0, 3.0, 0.05)
        self.shadow = self._spin(0.0, 3.0, 0.05)
        self.dist = self._spin(0.25, 4.0, 0.05)
        self.own_depth = QCheckBox(tr("own"))
        self.own_shadow = QCheckBox(tr("own"))
        self.own_dist = QCheckBox(tr("own"))
        self.method = QComboBox()
        for value, label in METHODS:
            self.method.addItem(tr(label), value)

        for spin, own in ((self.depth, self.own_depth), (self.shadow, self.own_shadow), (self.dist, self.own_dist)):
            spin.valueChanged.connect(lambda _v, o=own: self._edited(o))
            own.toggled.connect(lambda _on: self._apply())
        self.method.currentIndexChanged.connect(lambda _i: self._apply())

        form = QFormLayout()
        form.addRow(tr("Depth"), self._row(self.depth, self.own_depth))
        form.addRow(tr("Self-shadow"), self._row(self.shadow, self.own_shadow))
        form.addRow(tr("Distance"), self._row(self.dist, self.own_dist))
        form.addRow(tr("Method"), self.method)

        self.btn_save = QPushButton(tr("Write to dg_pom_materials.ltx"))
        self.btn_save.clicked.connect(self._save)
        self.btn_reset = QPushButton(tr("As the class"))
        self.btn_reset.setToolTip(tr("Drops the own line of this texture (live and in the file)"))
        self.btn_reset.clicked.connect(self._reset)
        buttons = QHBoxLayout()
        buttons.addWidget(self.btn_save)
        buttons.addWidget(self.btn_reset)
        buttons.addStretch(1)

        self.group = QGroupBox(tr("Material under the crosshair"))
        inner = QVBoxLayout(self.group)
        inner.addWidget(self.name)
        inner.addWidget(self.info)
        inner.addLayout(form)
        inner.addLayout(buttons)

        self.hint = QLabel(
            tr("Class defaults and the depth multiplier of a narrow source height range (auto) are in Settings, "
               "section 'Parallax'. Own values apply to this texture only; -1 in the file means the class value."))
        self.hint.setWordWrap(True)

        layout = QVBoxLayout(self)
        top = QHBoxLayout()
        top.addWidget(self.btn_pick)
        top.addWidget(self.status, 1)
        layout.addLayout(top)
        layout.addWidget(self.group)
        layout.addWidget(self.hint)
        layout.addStretch(1)

        self._timer = QTimer(self)
        self._timer.setInterval(250)
        self._timer.timeout.connect(self._poll)
        self.group.setEnabled(False)

    # -- настройка ---------------------------------------------------------

    def set_gamedata(self, gamedata: Path) -> None:
        gamedata = Path(gamedata)
        self._appdata = gamedata.parent / "_appdata_"
        self._config = gamedata / "configs" / "dg_pom_materials.ltx"

    def set_engine(self, engine) -> None:
        self._engine = engine

    def retranslate(self) -> None:
        self.btn_pick.setText(tr("Under the crosshair"))
        self.group.setTitle(tr("Material under the crosshair"))
        self.btn_save.setText(tr("Write to dg_pom_materials.ltx"))
        self.btn_reset.setText(tr("As the class"))
        for i, (_value, label) in enumerate(METHODS):
            self.method.setItemText(i, tr(label))

    # -- помощники ---------------------------------------------------------

    @staticmethod
    def _spin(lo: float, hi: float, step: float) -> QDoubleSpinBox:
        spin = QDoubleSpinBox()
        spin.setRange(lo, hi)
        spin.setSingleStep(step)
        spin.setDecimals(2)
        return spin

    @staticmethod
    def _row(spin: QDoubleSpinBox, own: QCheckBox) -> QWidget:
        box = QWidget()
        row = QHBoxLayout(box)
        row.setContentsMargins(0, 0, 0, 0)
        row.addWidget(spin)
        row.addWidget(own)
        row.addStretch(1)
        return box

    def _pick_file(self) -> Path | None:
        return self._appdata / "dg_pom_pick.txt" if self._appdata else None

    # -- «под прицелом» ----------------------------------------------------

    def _pick(self) -> None:
        path = self._pick_file()
        if path is None:
            return
        self._pick_stamp = path.stat().st_mtime if path.exists() else 0.0
        self._polls = 0
        if not self._engine.console("r_pom_pick"):
            self.status.setText(tr("The engine is not up yet."))
            return
        self.status.setText(tr("Reading..."))
        self._timer.start()

    def _poll(self) -> None:
        path = self._pick_file()
        self._polls += 1
        if path is not None and path.exists() and path.stat().st_mtime > self._pick_stamp:
            self._timer.stop()
            self._load(parse_pick(path.read_text(encoding="utf-8", errors="replace")))
        elif self._polls > 16:
            self._timer.stop()
            self.status.setText(tr("No answer: is a level loaded?"))

    def _load(self, data: dict[str, str]) -> None:
        texture = data.get("texture", "")
        if not texture:
            self.group.setEnabled(False)
            self._texture = ""
            self.name.setText("-")
            self.info.setText("")
            self.status.setText(tr("Nothing under the crosshair: aim at a static wall or object."))
            return

        def num(key: str, default: float) -> float:
            try:
                return float(data.get(key, default))
            except ValueError:
                return default

        self._texture = texture
        self._updating = True
        try:
            self.name.setText(texture)
            self.info.setText(f"{tr('class')}: {data.get('class', '?')}   "
                              f"{tr('height range multiplier (auto)')}: {num('auto', 1.0):.2f}")
            self.depth.setValue(num("depth", 1.0))
            self.shadow.setValue(num("shadow", 1.0))
            self.dist.setValue(num("dist", 1.0))
            self.own_depth.setChecked(data.get("own_depth") == "1")
            self.own_shadow.setChecked(data.get("own_shadow") == "1")
            self.own_dist.setChecked(data.get("own_dist") == "1")
            method = int(num("method", -1)) if data.get("own_method") == "1" else -1
            self.method.setCurrentIndex(max(0, self.method.findData(method)))
        finally:
            self._updating = False
        self.group.setEnabled(True)
        self.status.setText(tr("Values apply on the fly; 'Write' keeps them in the file."))

    # -- применение --------------------------------------------------------

    def _edited(self, own: QCheckBox) -> None:
        if self._updating:
            return
        if not own.isChecked():
            own.setChecked(True)  # сработает _apply через toggled
        else:
            self._apply()

    def _values(self) -> tuple[float, float, float, int]:
        return (
            self.depth.value() if self.own_depth.isChecked() else -1.0,
            self.shadow.value() if self.own_shadow.isChecked() else -1.0,
            self.dist.value() if self.own_dist.isChecked() else -1.0,
            int(self.method.currentData()),
        )

    def _apply(self) -> None:
        if self._updating or not self._texture:
            return
        depth, shadow, dist, method = self._values()
        self._engine.console(f"r_pom_set {self._texture} {depth:.3f} {shadow:.3f} {dist:.3f} {method}")

    def _reset(self) -> None:
        if not self._texture:
            return
        self._engine.console(f"r_pom_set {self._texture} -1 -1 -1 -1")
        self._write(None)
        self._pick()

    def _save(self) -> None:
        if not self._texture:
            return
        depth, shadow, dist, method = self._values()
        if depth < 0 and shadow < 0 and dist < 0 and method < 0:
            self._write(None)  # всё «как у класса» - строка не нужна
            return
        self._write(texture_line(self._texture, depth, shadow, dist, method))

    def _write(self, line: str | None) -> None:
        if self._config is None or not self._config.parent.exists():
            QMessageBox.warning(self, tr("Parallax"), tr("configs/dg_pom_materials.ltx not found."))
            return
        raw = self._config.read_bytes() if self._config.exists() else b""
        text = raw.decode("cp1251", errors="replace")
        new = update_textures_section(text, self._texture, line)
        if new == text:
            self.status.setText(tr("The file already holds these values."))
            return
        if raw:  # копия при первой записи за сеанс (рядом, .bak_sdk)
            backup = self._config.with_name(self._config.name + ".bak_sdk")
            if not backup.exists():
                backup.write_bytes(raw)
        self._config.write_bytes(new.encode("cp1251", errors="replace"))
        self.status.setText(
            (tr("Written") if line else tr("Line removed")) + f": {self._texture}  [{time.strftime('%H:%M:%S')}]")
