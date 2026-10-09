"""Дорожка времени: блоки камер, которые двигают и растягивают мышью.

Одна дорожка, а не много. Соблазн сделать «как в монтажном столе» велик, но
здесь монтируется ровно одна вещь — какая камера показывает какой момент, — и
второй дорожке нечего было бы держать. Перекрытия при этом разрешены: их
проще допустить и разрешить в пользу начавшегося позже, чем запрещать мышью.

Рисуется вручную, без графической сцены. Блоков десяток, а не тысяча, и
собственный paintEvent короче, чем возня с QGraphicsScene ради того же.
"""

from __future__ import annotations

from PyQt6.QtCore import QRect, Qt, pyqtSignal
from PyQt6.QtGui import QColor, QFontMetrics, QPainter, QPen
from PyQt6.QtWidgets import QWidget

from .i18n import tr
from .scenario import Clip

RULER_HEIGHT = 18
TRACK_TOP = RULER_HEIGHT + 6
TRACK_HEIGHT = 40
EDGE = 6           # ширина зоны у краёв блока, за которую он растягивается
MIN_LENGTH = 0.2   # секунд


class Timeline(QWidget):
    """Владеет списком отрезков; сам сценарий про виджет ничего не знает."""

    changed = pyqtSignal()
    seeked = pyqtSignal(float)
    clip_selected = pyqtSignal(int)     # индекс, либо -1

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.clips: list[Clip] = []
        self.scale = 60.0          # пикселей на секунду
        self.playhead = 0.0
        self.duration_hint = 20.0

        self._selected = -1
        self._drag = None          # («move» | «left» | «right», индекс, зацеп)

        self.setMinimumHeight(TRACK_TOP + TRACK_HEIGHT + 10)
        self.setMouseTracking(True)

    # -- пересчёт ----------------------------------------------------------

    def _x(self, seconds: float) -> int:
        return int(seconds * self.scale)

    def _seconds(self, x: int) -> float:
        return max(0.0, x / self.scale)

    def _rect(self, clip: Clip) -> QRect:
        return QRect(self._x(clip.start), TRACK_TOP,
                     max(2, self._x(clip.length)), TRACK_HEIGHT)

    def _at(self, point) -> tuple[str, int] | None:
        """Что под курсором: край блока (растягивание) или его середина."""
        for index in reversed(range(len(self.clips))):
            rect = self._rect(self.clips[index])
            if not rect.contains(point):
                continue
            if point.x() - rect.left() <= EDGE:
                return "left", index
            if rect.right() - point.x() <= EDGE:
                return "right", index
            return "move", index
        return None

    def total(self) -> float:
        return max((c.end for c in self.clips), default=0.0)

    def set_clips(self, clips: list[Clip]) -> None:
        self.clips = clips
        self._selected = -1
        self._refresh_width()
        self.update()

    def _refresh_width(self) -> None:
        span = max(self.total(), self.duration_hint) + 5.0
        self.setMinimumWidth(self._x(span))

    def set_playhead(self, seconds: float) -> None:
        self.playhead = max(0.0, seconds)
        self.update()

    # -- рисование ---------------------------------------------------------

    def paintEvent(self, _event):  # noqa: N802 - именование Qt
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor(30, 30, 34))

        self._paint_ruler(painter)
        for index, clip in enumerate(self.clips):
            self._paint_clip(painter, index, clip)

        # Указатель времени поверх всего.
        x = self._x(self.playhead)
        painter.setPen(QPen(QColor(230, 90, 90), 1))
        painter.drawLine(x, 0, x, self.height())

    def _paint_ruler(self, painter: QPainter) -> None:
        painter.setPen(QPen(QColor(120, 120, 130), 1))
        # Шаг подписи выбираем так, чтобы метки не слипались при любом масштабе.
        step = 1.0
        while step * self.scale < 60:
            step *= 2
        seconds = 0.0
        while self._x(seconds) < self.width():
            x = self._x(seconds)
            painter.drawLine(x, RULER_HEIGHT - 5, x, RULER_HEIGHT)
            painter.drawText(x + 3, RULER_HEIGHT - 6, f"{seconds:g}s")
            seconds += step

    def _paint_clip(self, painter: QPainter, index: int, clip: Clip) -> None:
        rect = self._rect(clip)
        selected = index == self._selected

        painter.fillRect(rect, QColor(64, 96, 132) if selected else QColor(52, 76, 104))
        painter.setPen(QPen(QColor(150, 190, 230) if selected else QColor(90, 120, 150), 1))
        painter.drawRect(rect)

        # Края, за которые тянут, помечены светлее: иначе про них не догадаться.
        edge = QColor(150, 190, 230, 120)
        painter.fillRect(QRect(rect.left(), rect.top(), EDGE, rect.height()), edge)
        painter.fillRect(QRect(rect.right() - EDGE, rect.top(), EDGE, rect.height()), edge)

        painter.setPen(QPen(QColor(235, 235, 240), 1))
        metrics = QFontMetrics(painter.font())
        label = metrics.elidedText(f"{clip.camera}   {clip.length:.1f}s",
                                   Qt.TextElideMode.ElideRight, rect.width() - EDGE * 2 - 6)
        painter.drawText(rect.adjusted(EDGE + 3, 0, -EDGE - 3, 0),
                         Qt.AlignmentFlag.AlignVCenter, label)

    # -- мышь --------------------------------------------------------------

    def mousePressEvent(self, event):  # noqa: N802 - именование Qt
        point = event.position().toPoint()
        hit = self._at(point)

        if hit is None:
            self._selected = -1
            self.clip_selected.emit(-1)
            # Щелчок по пустому месту — перемотка: это ожидаемо и бесплатно.
            self.seeked.emit(self._seconds(point.x()))
            self.update()
            return

        mode, index = hit
        self._selected = index
        self.clip_selected.emit(index)
        clip = self.clips[index]
        self._drag = (mode, index, self._seconds(point.x()) - clip.start)
        self.update()

    def mouseMoveEvent(self, event):  # noqa: N802 - именование Qt
        point = event.position().toPoint()

        if self._drag is None:
            hit = self._at(point)
            if hit and hit[0] in ("left", "right"):
                self.setCursor(Qt.CursorShape.SizeHorCursor)
            elif hit:
                self.setCursor(Qt.CursorShape.OpenHandCursor)
            else:
                self.setCursor(Qt.CursorShape.ArrowCursor)
            return

        mode, index, grab = self._drag
        clip = self.clips[index]
        moment = self._seconds(point.x())

        if mode == "move":
            clip.start = max(0.0, moment - grab)
        elif mode == "left":
            # Тянем левый край: конец остаётся на месте, иначе блок «убегает».
            end = clip.end
            clip.start = max(0.0, min(moment, end - MIN_LENGTH))
            clip.length = end - clip.start
        else:
            clip.length = max(MIN_LENGTH, moment - clip.start)

        self._refresh_width()
        self.update()

    def mouseReleaseEvent(self, _event):  # noqa: N802 - именование Qt
        if self._drag is not None:
            self._drag = None
            self.changed.emit()

    def wheelEvent(self, event):  # noqa: N802 - именование Qt
        # Колесо меняет масштаб, а не прокручивает: прокрутку делает область
        # вокруг, а масштаб иначе менять нечем.
        step = 1.25 if event.angleDelta().y() > 0 else 1 / 1.25
        self.scale = max(8.0, min(400.0, self.scale * step))
        self._refresh_width()
        self.update()

    @property
    def selected(self) -> int:
        return self._selected
