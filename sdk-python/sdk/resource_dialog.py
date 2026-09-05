"""Менеджер ресурсов: выбор набора gamedata."""

from __future__ import annotations

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import (
    QDialog, QDialogButtonBox, QLabel, QListWidget, QListWidgetItem, QVBoxLayout,
)

from .i18n import tr
from .projects import Project


class ResourceDialog(QDialog):
    def __init__(self, projects: list[Project], current: str, root: str, parent=None) -> None:
        super().__init__(parent)
        self.setWindowTitle(tr("Resource manager"))
        self.setMinimumWidth(460)
        self._projects = projects

        self.list = QListWidget()
        for project in projects:
            label = f"{project.name}   ·   {project.mode}"
            if project.name == current:
                label += f"   ({tr('current')})"
            item = QListWidgetItem(label)
            item.setData(Qt.ItemDataRole.UserRole, project.name)
            item.setToolTip(str(project.path))
            self.list.addItem(item)
            if project.name == current:
                self.list.setCurrentItem(item)

        if self.list.currentItem() is None and self.list.count():
            self.list.setCurrentRow(0)

        buttons = QDialogButtonBox()
        self.apply_button = buttons.addButton(
            tr("Apply and restart"), QDialogButtonBox.ButtonRole.AcceptRole)
        buttons.addButton(tr("Cancel"), QDialogButtonBox.ButtonRole.RejectRole)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)

        layout = QVBoxLayout(self)
        layout.addWidget(QLabel(f"{tr('Select a resource set')} — {root}"))
        layout.addWidget(self.list, 1)

        # Движок держит процессные синглтоны, второй раз в том же процессе он не
        # поднимется. Поэтому смена набора — это перезапуск приложения, и честнее
        # сказать это прямо на кнопке, чем удивить человека закрывшимся окном.
        note = QLabel(tr("Switching resources restarts the engine."))
        note.setStyleSheet("color: palette(mid);")
        layout.addWidget(note)
        layout.addWidget(buttons)

        if not projects:
            self.apply_button.setEnabled(False)
            self.list.addItem(QListWidgetItem(f"{tr('No resource sets found in')} {root}"))

    def selected_name(self) -> str | None:
        item = self.list.currentItem()
        return item.data(Qt.ItemDataRole.UserRole) if item else None
