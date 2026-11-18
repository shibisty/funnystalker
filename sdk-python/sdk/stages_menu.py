"""Этапы кадра: один выпадающий список на панели инструментов (net1407).

Вместо отдельных кнопок «Каркас» и «Только свет» - список этапов конвейера кадра,
каждый со своей галочкой. Список не зашит в SDK: этап - это консольная
переменная движка с именем `r_stage_<этап>` (1 - включён), и меню строится из
того, что движок сам перечислил в списке команд. Появился в движке новый
`r_stage_*` - он появится и здесь, без правки SDK.

Имена этапов - те же, что в конвейере и в переписи кадра: `rp_*` - фазы кадра,
`cb_*` - шаги сведения. Этапы в движке не сохраняются в user.ltx: после
перезапуска все снова включены.

Выше этапов - разбор кадра (net1409): какой буфер показать вместо собранного кадра -
альбедо, нормали, глубину, блеск, накопленный свет, затенение (`r_view 0..6`).
Выбор один из списка: это не этап, а то, на что смотреть.

Ниже этапов - два отладочных вида, которые раньше были кнопками: «Только свет»
(`r4_light_only`) и «Каркас» (`r4_wireframe`; есть только в сборках с диагностикой).
"""

from __future__ import annotations

from PyQt6.QtGui import QAction, QActionGroup
from PyQt6.QtWidgets import QMenu, QToolButton

from .i18n import tr

STAGE_PREFIX = "r_stage_"

# Подписи известных этапов - в порядке кадра: в этом же порядке они стоят в меню.
# Этап, которого здесь нет, показывается своим именем, после известных.
STAGE_LABELS = {
    "rp_zprefill": "Depth pre-fill",
    "rp_sync": "Wait for the GPU",
    "rp_scene_prepare": "G-buffer clear",
    "rp_gbuffer": "G-buffer: level",
    "rp_light_vis": "Light visibility",
    "rp_gbuffer_late": "G-buffer: HUD, LODs, grass",
    "rp_hud_ui": "Item displays",
    "rp_wallmarks": "Wallmarks",
    "rp_gbuffer_depth": "Linear depth",
    "rp_msaa_edges": "MSAA edges",
    "rp_rain_sync": "Environment capture",
    "rp_sun": "Sun light",
    "rp_self_illum": "Self-illumination",
    "rp_lights": "Light sources",
    "rp_combine": "Combine (whole)",
    "cb_ao": "Ambient occlusion (GTAO)",
    "cb_fog": "Volumetric fog",
    "cb_sky": "Sky and clouds",
    "cb_combine1": "Light and G-buffer to HDR",
    "cb_probe": "Light probes",
    "cb_ssgi": "Bounced light (SSGI)",
    "cb_ssr": "Reflections (SSR)",
    "cb_scene_copy": "Opaque snapshot for water",
    "cb_forward": "Transparent geometry",
    "cb_volumetric": "Volumetric light",
    "cb_taa": "TAA / DLSS",
    "cb_particles": "GPU particles",
    "cb_motes": "Motes and sparks",
    "cb_bloom": "Bloom",
    "cb_distort": "Distortion",
    "cb_flares": "Lens flares",
}

# Разбор кадра: значение r_view -> подпись. Порядок и числа - как в движке (dg::frame_view).
VIEW_CVAR = "r_view"
FRAME_VIEWS = (
    (0, "Final frame"),
    (1, "Albedo"),
    (2, "Normals"),
    (3, "Depth"),
    (4, "Gloss"),
    (5, "Lighting"),
    (6, "Ambient occlusion"),
)

# Отладочные виды: (переменная движка, подпись, подсказка). Это не этапы: включённая галочка
# меняет картинку, а не возвращает её к обычной.
VIEW_MODES = (
    ("r4_light_only", "Light only", "No textures, normals kept - the light alone shapes the scene"),
    ("r4_wireframe", "Wireframe", "Polygon mesh over the main pass only"),
)


def is_on(value: str) -> bool:
    """Значение переменной из списка команд движка: «on»/«off» у флагов, число у остальных."""
    text = (value or "").strip().lower()
    if text in ("on", "true", "yes"):
        return True
    try:
        return float(text) != 0.0
    except ValueError:
        return False


def stage_rows(console_rows) -> list[tuple[str, str, bool]]:
    """Этапы из списка команд движка: (переменная, имя этапа, включён) в порядке кадра.

    Список команд движок отдаёт по алфавиту, и фазы в нём перемешаны со шагами
    сведения. Известные этапы ставятся в порядке конвейера (как в STAGE_LABELS),
    незнакомые - после них, по алфавиту.
    """
    rows = []
    seen = set()
    for row in console_rows or ():
        name = row[0]
        if not name.startswith(STAGE_PREFIX) or name in seen or len(name) == len(STAGE_PREFIX):
            continue
        seen.add(name)
        rows.append((name, name[len(STAGE_PREFIX):], is_on(row[2] if len(row) > 2 else "")))
    order = {stage: index for index, stage in enumerate(STAGE_LABELS)}
    rows.sort(key=lambda r: (order.get(r[1], len(order)), r[1]))
    return rows


def view_rows(console_rows) -> list[tuple[str, str, str, bool]]:
    """Отладочные виды, которые есть в этой сборке движка: (переменная, подпись, подсказка, включён)."""
    values = {row[0]: (row[2] if len(row) > 2 else "") for row in console_rows or ()}
    return [(name, label, tip, is_on(values[name])) for name, label, tip in VIEW_MODES if name in values]


def frame_view(console_rows) -> int | None:
    """Текущий буфер разбора кадра (значение r_view) или None, если движок этого не умеет."""
    for row in console_rows or ():
        if row[0] == VIEW_CVAR:
            try:
                value = int(float((row[2] if len(row) > 2 else "") or 0))
            except ValueError:
                value = 0
            return value if any(value == number for number, _ in FRAME_VIEWS) else 0
    return None


def stage_title(stage: str) -> str:
    label = STAGE_LABELS.get(stage)
    return f"{tr(label)}  ({stage})" if label else stage


class _StayOpenMenu(QMenu):
    """Меню, которое не закрывается от щелчка по галочке: этапы переключают по нескольку подряд."""

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802 - именование Qt
        action = self.activeAction()
        if action is not None and action.isCheckable() and action.isEnabled():
            action.trigger()
            return
        super().mouseReleaseEvent(event)


class FrameStagesButton(QToolButton):
    """Кнопка панели инструментов со списком этапов кадра."""

    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
        self._menu = _StayOpenMenu(self)
        self._menu.aboutToShow.connect(self.rebuild)
        self.setMenu(self._menu)
        self._off = 0            # сколько этапов выключено - видно на самой кнопке
        self._modes = 0
        self._view = 0           # какой буфер показан вместо кадра (0 - сам кадр)
        self.retranslate()

    def set_engine(self, engine) -> None:
        self._engine = engine
        self._off = self._modes = self._view = 0
        self.retranslate()

    def retranslate(self) -> None:
        text = "▤ " + tr("Frame stages")
        marks = []
        if self._view:
            marks.append(tr(dict(FRAME_VIEWS).get(self._view, "")))
        if self._off:
            marks.append(f"−{self._off}")
        if self._modes:
            marks.append(f"+{self._modes}")
        self.setText(text + (" [" + " ".join(marks) + "]" if marks else ""))
        self.setToolTip(tr("Stages of the frame pipeline: switch each one on and off"))

    # -- меню -------------------------------------------------------------------

    def rebuild(self) -> None:
        """Собрать меню из того, что перечисляет движок. Зовётся перед каждым показом."""
        menu = self._menu
        menu.clear()
        try:
            rows = self._engine.console_list() if self._engine is not None else []
        except Exception as error:   # движок упал или ещё стартует - меню всё равно должно открыться
            print(f"stages_menu: список команд недоступен: {error}")
            rows = []
        stages = stage_rows(rows)
        views = view_rows(rows)
        current = frame_view(rows)

        if not rows:
            menu.addAction(tr("engine is not ready")).setEnabled(False)
        elif not stages and current is None:
            menu.addAction(tr("This engine build has no switchable stages")).setEnabled(False)

        # Разбор кадра: один буфер из списка вместо собранного кадра.
        self._frame_actions: list[QAction] = []
        if current is not None:
            group = QActionGroup(menu)
            group.setExclusive(True)
            for number, label in FRAME_VIEWS:
                action = QAction(tr(label), menu, checkable=True)
                action.setChecked(number == current)
                action.setData(number)
                group.addAction(action)
                menu.addAction(action)
                self._frame_actions.append(action)
            group.triggered.connect(lambda action: self._set_view(int(action.data())))
            self._view = current
            if stages:
                menu.addSeparator()

        self._stage_actions: list[QAction] = []
        for name, stage, on in stages:
            action = QAction(stage_title(stage), menu, checkable=True)
            action.setChecked(on)
            action.toggled.connect(lambda checked, cvar=name: self._set(cvar, checked))
            menu.addAction(action)
            self._stage_actions.append(action)
        if stages:
            menu.addSeparator()
            menu.addAction(tr("Switch all stages on"), self._all_on)

        self._view_actions: list[QAction] = []
        if views:
            menu.addSeparator()
        for name, label, tip, on in views:
            action = QAction(tr(label), menu, checkable=True)
            action.setToolTip(tr(tip))
            action.setChecked(on)
            action.toggled.connect(lambda checked, cvar=name: self._set(cvar, checked))
            menu.addAction(action)
            self._view_actions.append(action)
        menu.setToolTipsVisible(True)
        self._count()

    def _set(self, cvar: str, on: bool) -> None:
        if self._engine is not None:
            self._engine.console(f"{cvar} {1 if on else 0}")
        self._count()

    def _set_view(self, number: int) -> None:
        if number == self._view:
            return
        self._view = number
        if self._engine is not None:
            self._engine.console(f"{VIEW_CVAR} {number}")
        self.retranslate()

    def _all_on(self) -> None:
        for action in self._stage_actions:
            action.setChecked(True)   # выключенные сами отправят команду движку

    def _count(self) -> None:
        self._off = sum(not a.isChecked() for a in getattr(self, "_stage_actions", []))
        self._modes = sum(a.isChecked() for a in getattr(self, "_view_actions", []))
        self.retranslate()
