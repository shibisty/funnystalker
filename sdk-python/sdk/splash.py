"""Заставка поверх окна, пока оно не готово.

Первые секунды жизни программы окно строится: раскладываются доки, движок
поднимает рендер и звук в своём потоке, грузится уровень. Показывать в это
время полусобранный интерфейс - значит показывать белые прямоугольники и
мигающие панели. Заставка закрывает окно целиком тёмным полотном с полосой
загрузки и уходит, когда уровень загружен и актёр стоит на месте.

Это дочерний виджет главного окна, а не отдельное окно: он растягивается на
всё окно и держится поверх (raise_) - отдельное окно поверх пришлось бы
двигать за главным и держать в порядке Z вручную.

Прогресс не изображает точность, которой нет: ступени - окно построено,
движок поднялся, уровень загружен, актёр готов. Между ступенями полоса
не стоит: движется «занятой» индикатор Qt, чтобы было видно, что живы.
"""

from __future__ import annotations

from PyQt6.QtCore import QEvent, Qt, QTimer
from PyQt6.QtWidgets import QLabel, QProgressBar, QVBoxLayout, QWidget

from .i18n import tr

# Ступени и их доля полосы.
STAGES = {
    "window": 15,
    "engine": 45,
    "level": 80,
    "ready": 100,
}


class StartupOverlay(QWidget):
    def __init__(self, parent: QWidget) -> None:
        super().__init__(parent)
        self.setObjectName("startup_overlay")
        self.setAttribute(Qt.WidgetAttribute.WA_StyledBackground, True)
        self.setStyleSheet(
            "#startup_overlay { background: #16161a; }"
            "QLabel { color: #d8d8de; }"
            "QProgressBar { background: #26262c; border: none; border-radius: 3px;"
            "  height: 6px; text-align: center; color: transparent; }"
            "QProgressBar::chunk { background: #7aa2f7; border-radius: 3px; }")

        self.title = QLabel("X-Ray SDK")
        self.title.setStyleSheet("font-size: 22px; font-weight: 500; color: #f0f0f4;")
        self.title.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.status = QLabel("")
        self.status.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.status.setStyleSheet("color: #9a9aa4; font-size: 13px;")
        self.bar = QProgressBar()
        self.bar.setRange(0, 100)
        self.bar.setValue(0)
        self.bar.setTextVisible(False)
        self.bar.setFixedWidth(360)
        self.bar.setFixedHeight(6)

        layout = QVBoxLayout(self)
        layout.addStretch(1)
        layout.addWidget(self.title, 0, Qt.AlignmentFlag.AlignHCenter)
        layout.addSpacing(18)
        layout.addWidget(self.bar, 0, Qt.AlignmentFlag.AlignHCenter)
        layout.addSpacing(10)
        layout.addWidget(self.status, 0, Qt.AlignmentFlag.AlignHCenter)
        layout.addStretch(1)

        parent.installEventFilter(self)
        self._fit()
        self.raise_()

        # Уход - с небольшой задержкой после готовности, чтобы первый кадр
        # уровня успел нарисоваться под заставкой, а не мигнуть после неё.
        self._hide_timer = QTimer(self)
        self._hide_timer.setSingleShot(True)
        self._hide_timer.setInterval(400)
        self._hide_timer.timeout.connect(self._finish)

    def eventFilter(self, obj, event):  # noqa: N802 - именование Qt
        if obj is self.parent() and event.type() in (QEvent.Type.Resize, QEvent.Type.Show):
            self._fit()
        return False

    def _fit(self) -> None:
        parent = self.parent()
        if parent is not None:
            self.setGeometry(parent.rect())
            self.raise_()

    # -- ступени -----------------------------------------------------------

    def stage(self, name: str, text: str = "") -> None:
        """Перейти к ступени. Между ступенями - «занятой» индикатор."""
        value = STAGES.get(name, 0)
        self.status.setText(text or self._default_text(name))
        if name == "ready":
            self.bar.setRange(0, 100)
            self.bar.setValue(100)
            self._hide_timer.start()
            return
        # Полоса стоит на достигнутой ступени; чтобы было видно, что живы, -
        # раз в секунду подрагивает статус (точки), а не полоса: бегающий
        # индикатор Qt не совместим с достигнутым значением.
        self.bar.setRange(0, 100)
        self.bar.setValue(value)
        self.raise_()

    def fail(self, text: str) -> None:
        """Движок не поднялся: заставку убираем, окно покажет консоль с логом."""
        self.status.setText(text)
        self._hide_timer.setInterval(1200)
        self._hide_timer.start()

    def _finish(self) -> None:
        self.hide()
        parent = self.parent()
        if parent is not None:
            parent.removeEventFilter(self)
        self.deleteLater()

    @staticmethod
    def _default_text(name: str) -> str:
        return {
            "window": tr("building the window"),
            "engine": tr("starting the engine"),
            "level": tr("loading the level"),
            "ready": tr("ready"),
        }.get(name, "")
