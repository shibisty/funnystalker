"""The engine viewport and the page that frames it.

The engine renders straight into this widget's native HWND, so its render
resolution IS the widget's pixel size - there is no separate back buffer we
could show scaled. That shapes what "resolution preset" can honestly mean here:

  * if the preset fits the available area, the widget is set to exactly that
    size and the engine renders at it;
  * if it does not fit, the widget is scaled down keeping the preset's aspect
    ratio, and the engine renders at the reduced size.

So the preset fixes the ASPECT and the upper bound, not a guaranteed 1080p
render on a 900px-tall panel. Rendering 1080p into a smaller preview needs an
offscreen render target on the engine side - see the note in README.
"""

from __future__ import annotations

from PyQt6.QtCore import Qt, pyqtSignal
from PyQt6.QtGui import QColor, QPalette

# Только константа: вьюпорт про каталог знать не должен, ему достаточно уметь
# отличать свой груз от чужого.
from .widgets import SECTION_MIME as CATALOG_MIME
from PyQt6.QtWidgets import (
    QPushButton,
    QComboBox, QHBoxLayout, QLabel, QSizePolicy, QVBoxLayout, QWidget,
)

from .i18n import tr

# Тот же тон, что у остальной программы: пустая область не должна светить
# в глаза, пока движок не поднялся.
BACKDROP = "#151515"

# (label, width, height); width 0 means "whatever the panel gives us"
PRESETS: list[tuple[str, int, int]] = [
    ("Fit to panel", 0, 0),
    ("1280 x 720", 1280, 720),
    ("1600 x 900", 1600, 900),
    ("1920 x 1080", 1920, 1080),
    ("2560 x 1440", 2560, 1440),
]


class Viewport(QWidget):
    """Bare native surface. Qt must not paint on it - the engine owns the pixels.

    Which is exactly why it starts out hidden. WA_PaintOnScreen plus a null
    paintEngine mean nobody paints this window: not Qt, and - until the engine
    adopts the HWND - not the engine either. Windows then leaves whatever the
    default class brush put there, and on a light system theme that is a white
    rectangle in the middle of a dark program. Hidden, the Stage behind it shows
    through instead, and the window is only revealed once the engine owns it.
    """

    # Секция и точка броска в пикселях вьюпорта. Луч в мир строит окно: только
    # оно знает размер поверхности, а нормировать координаты надо от него.
    section_dropped = pyqtSignal(str, float, float)

    def __init__(self) -> None:
        super().__init__()
        # Поверхность рисует движок, но события мыши и броска идут через Qt как
        # обычно: WA_PaintOnScreen отнимает только отрисовку.
        self.setAcceptDrops(True)
        self.setAttribute(Qt.WidgetAttribute.WA_NativeWindow)
        self.setAttribute(Qt.WidgetAttribute.WA_PaintOnScreen)
        self.setAttribute(Qt.WidgetAttribute.WA_NoSystemBackground)
        self.setAutoFillBackground(False)
        self.setUpdatesEnabled(False)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        # Positioned by hand via setGeometry, never by a layout - see Stage.
        # A minimum of 1x1 keeps it from ever pushing the window wider.
        self.setMinimumSize(1, 1)
        self.hide()

    def paintEngine(self):  # noqa: N802 - Qt naming
        return None

    def enterEvent(self, event):  # noqa: N802 - именование Qt
        """Мышь над картинкой — фокус ей.

        Без этого Tab уходил в обход фокуса Qt: мост ввода ловит клавиши
        фильтром на этом виджете, а фильтр получает только то, что виджету и
        доставили. Кликнул по дереву ресурсов, вернул мышь на картинку, нажал
        Tab — и вместо режима правки поехал фокус по полям формы.

        Именно наведение, а не клик: клик по вьюпорту в режиме правки уже
        занят - он берёт предмет.
        """
        super().enterEvent(event)
        if self.isVisible():
            self.setFocus(Qt.FocusReason.MouseFocusReason)

    # -- приём перетаскивания ---------------------------------------------

    def dragEnterEvent(self, event):  # noqa: N802 - именование Qt
        if event.mimeData().hasFormat(CATALOG_MIME):
            event.acceptProposedAction()

    def dragMoveEvent(self, event):  # noqa: N802 - именование Qt
        if event.mimeData().hasFormat(CATALOG_MIME):
            event.acceptProposedAction()

    def dropEvent(self, event):  # noqa: N802 - именование Qt
        payload = event.mimeData()
        if not payload.hasFormat(CATALOG_MIME):
            return
        section = bytes(payload.data(CATALOG_MIME)).decode("utf-8", "replace")
        at = event.position()
        event.acceptProposedAction()
        self.section_dropped.emit(section, at.x(), at.y())


class Stage(QWidget):
    """Backdrop that positions the viewport by hand.

    Deliberately has no layout. A layout would derive its own minimum size from
    the viewport, so sizing the viewport from the space available would feed the
    result straight back into that space: the window grows, the next resize
    computes a bigger viewport, and the window ratchets open forever. Manual
    geometry breaks the cycle - the child's size never propagates upward.
    """

    def __init__(self, page: "ViewportPage") -> None:
        super().__init__()
        self._page = page
        self.setAutoFillBackground(True)
        palette = self.palette()
        palette.setColor(QPalette.ColorRole.Window, QColor(BACKDROP))
        self.setPalette(palette)
        self.setStyleSheet(f"background: {BACKDROP};")
        self.setMinimumSize(1, 1)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)

    def resizeEvent(self, event):  # noqa: N802 - Qt naming
        super().resizeEvent(event)
        self._page.relayout()


class ViewportPage(QWidget):
    """Viewport centred on a dark backdrop, plus the render-size control."""

    render_size_changed = pyqtSignal(int, int)
    # Нажали «Перезапустить» на заглушке. Что это значит, решает окно.
    restart_requested = pyqtSignal()

    def __init__(self) -> None:
        super().__init__()
        self.viewport = Viewport()
        self._preset = 0

        self.preset_box = QComboBox()
        self.preset_box.addItems([p[0] for p in PRESETS])
        self.preset_box.currentIndexChanged.connect(self._on_preset)

        self.actual_label = QLabel("-")
        self.actual_label.setToolTip(tr("Size the engine is actually rendering at"))

        bar = QHBoxLayout()
        bar.setContentsMargins(6, 4, 6, 4)
        self.size_caption = QLabel(tr("Render size:"))
        bar.addWidget(self.size_caption)
        bar.addWidget(self.preset_box)
        bar.addWidget(self.actual_label)
        bar.addStretch(1)

        self._stage = Stage(self)
        self.viewport.setParent(self._stage)

        # Подпись вместо пустоты: тёмный прямоугольник без единого слова читается
        # как «программа зависла», а не как «движок ещё не запущен».
        self.placeholder = QLabel(tr("Engine is not running"), self._stage)
        self.placeholder.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.placeholder.setStyleSheet("color: #5a5a5a; background: transparent;")

        # Кнопка прямо на заглушке. После падения движка окно остаётся жить, и
        # раньше единственным способом продолжить было закрыть программу и
        # открыть заново — при отладке это происходит по десять раз за час.
        self.restart = QPushButton(tr("Restart the engine"), self._stage)
        self.restart.clicked.connect(self.restart_requested)
        self.restart.hide()

        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(0)
        layout.addLayout(bar)
        layout.addWidget(self._stage, 1)

    # -- sizing ------------------------------------------------------------

    def retranslate(self) -> None:
        self.size_caption.setText(tr("Render size:"))
        self.actual_label.setToolTip(tr("Size the engine is actually rendering at"))
        self.placeholder.setText(tr("Engine is not running"))
        self.restart.setText(tr("Restart the engine"))
        self.relayout()

    def set_engine_running(self, running: bool) -> None:
        """Показывает нативное окно только когда его есть кому рисовать."""
        self.placeholder.setVisible(not running)
        self.restart.setVisible(not running)
        self.viewport.setVisible(running)
        if running:
            self.viewport.raise_()
        self.relayout()

    def preset_index(self) -> int:
        return self._preset

    def set_preset_index(self, index: int) -> None:
        if 0 <= index < len(PRESETS):
            self.preset_box.setCurrentIndex(index)

    def set_preset_label(self, label: str) -> None:
        """Пресет по подписи из sdk.ini. Незнакомая — оставляем как есть."""
        for i, (name, _, _) in enumerate(PRESETS):
            if name == label:
                self.preset_box.setCurrentIndex(i)
                return

    def _on_preset(self, index: int) -> None:
        self._preset = index
        self.relayout()

    def relayout(self) -> None:
        available = self._stage.size()
        aw, ah = max(1, available.width()), max(1, available.height())

        _, pw, ph = PRESETS[self._preset]
        if pw == 0:
            w, h = aw, ah
        else:
            # Largest box with the preset's aspect ratio that still fits.
            scale = min(aw / pw, ah / ph, 1.0)
            w, h = max(1, int(pw * scale)), max(1, int(ph * scale))

        self.placeholder.setGeometry(0, 0, aw, ah)
        # Кнопка под подписью, по центру: заглушка занимает всю сцену, поэтому
        # позиционируем вручную — она не в разметке.
        button = self.restart.sizeHint()
        self.restart.setGeometry((aw - button.width()) // 2, ah // 2 + 16,
                                 button.width(), button.height())

        x, y = (aw - w) // 2, (ah - h) // 2
        if (w, h) != (self.viewport.width(), self.viewport.height()):
            self.viewport.setGeometry(x, y, w, h)
            self.render_size_changed.emit(w, h)
        else:
            self.viewport.move(x, y)

        exact = "" if (pw == 0 or (w, h) == (pw, ph)) else f"  ({tr('scaled to fit')})"
        self.actual_label.setText(f"{w} x {h}{exact}")
