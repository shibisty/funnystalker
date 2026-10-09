"""Полоска «файл правится нами» с кнопкой возврата к исходному.

Одинаковая для всех вкладок, которые пишут в gamedata: видно, какой файл
затронут, есть ли рядом резервная копия, и одна кнопка, чтобы всё отменить.
"""

from __future__ import annotations

from pathlib import Path

from PyQt6.QtWidgets import QHBoxLayout, QLabel, QPushButton, QWidget

from . import backups
from .i18n import tr


class RevertBar(QWidget):
    def __init__(self, on_reverted=None, parent=None) -> None:
        super().__init__(parent)
        self._paths: list[Path] = []
        self._on_reverted = on_reverted

        self.label = QLabel()
        self.label.setWordWrap(True)
        self.label.setEnabled(False)

        self.button = QPushButton(tr("Revert to default"))
        self.button.setToolTip(tr("Restores the file from the .bak made before our first write"))
        self.button.clicked.connect(self._revert)

        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.addWidget(self.label, 1)
        layout.addWidget(self.button)

        self.set_paths([])

    def set_paths(self, paths) -> None:
        self._paths = [Path(p) for p in paths]
        self.refresh()

    def refresh(self) -> None:
        existing = [p for p in self._paths if backups.has_backup(p)]
        self.button.setEnabled(bool(existing))
        if not self._paths:
            self.label.setText("")
        elif existing:
            self.label.setText(f"{tr('edited by us, original kept in')} "
                               + ", ".join(backups.backup_of(p).name for p in existing))
        else:
            self.label.setText(f"{tr('untouched')}: "
                               + ", ".join(p.name for p in self._paths))

    def _revert(self) -> None:
        done = [p for p in self._paths if backups.revert(p)]
        self.refresh()
        if done and self._on_reverted is not None:
            self._on_reverted()

    def retranslate(self) -> None:
        self.button.setText(tr("Revert to default"))
        self.button.setToolTip(tr("Restores the file from the .bak made before our first write"))
        self.refresh()
