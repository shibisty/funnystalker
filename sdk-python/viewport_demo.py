"""Minimal PyQt6 host: the engine renders into a QWidget, Qt drives the loop.

    python viewport_demo.py

Why the widget looks the way it does:
  * WA_NativeWindow      - forces a real HWND, which is what SDL adopts;
  * WA_PaintOnScreen +
    WA_NoSystemBackground+
    paintEngine() = None - stop Qt from painting over the D3D surface;
  * QTimer(0)            - one engine frame per event-loop pass, on the GUI
                           thread (see the threading note in xray_sdk.py).
"""

from __future__ import annotations

import sys
import os
from pathlib import Path

from PyQt6.QtCore import Qt, QTimer
from PyQt6.QtWidgets import (
    QApplication, QHBoxLayout, QLineEdit, QMainWindow, QPushButton, QVBoxLayout, QWidget,
)

from qt_input import InputBridge
from xray_sdk import Engine

BIN_DIR = Path(os.environ.get("XR_SDK_BIN") or Path(r"C:\OSPanel6\home\xray-1.7\bin\x64") / os.environ.get("XR_CONFIG", "Debug"))  # net754
GAME_DIR = Path(r"C:\soc-raw")

# '-i'        - do not let the engine grab the mouse; the host feeds input in.
# '-start ..' - CApplication runs this through the console during startup, so the
#               SDK skips the intro and the main menu. "all" is the spawn file
#               name (gamedata/spawns/all.spawn), not a level - SoC has only one.
#               Drop it to get the normal main menu.
ENGINE_ARGS = "-shoc -i -nosplash -start server(all/single/alife) client(localhost)"

# Where to drop the player once the level is up, instead of the scripted start
# in Sidorovich's bunker with its long intro dialogue. None keeps the original
# start. Use the "Pos" button to read coordinates off a spot you walked to.
START_POSITION: tuple[float, float, float] | None = None
START_HEADING = 0.0  # radians

# Suppress the opening AVI and the story gate behind it - see Engine.skip_intro.
SKIP_INTRO = True


class Viewport(QWidget):
    def __init__(self) -> None:
        super().__init__()
        self.setAttribute(Qt.WidgetAttribute.WA_NativeWindow)
        self.setAttribute(Qt.WidgetAttribute.WA_PaintOnScreen)
        self.setAttribute(Qt.WidgetAttribute.WA_NoSystemBackground)
        self.setAutoFillBackground(False)
        self.setUpdatesEnabled(False)
        self.setMinimumSize(640, 480)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)

    def paintEngine(self):  # noqa: N802 - Qt naming
        return None


class MainWindow(QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("X-Ray SDK")

        self.viewport = Viewport()
        self.command = QLineEdit()
        self.command.setPlaceholderText("console command, e.g. jump_to_level escape")
        self.command.returnPressed.connect(self._run_command)

        run = QPushButton("Run")
        run.clicked.connect(self._run_command)

        pos = QPushButton("Pos")
        pos.setToolTip("Print the actor position - use it to pick START_POSITION")
        pos.clicked.connect(self._show_position)

        bar = QHBoxLayout()
        bar.addWidget(self.command)
        bar.addWidget(run)
        bar.addWidget(pos)

        layout = QVBoxLayout()
        layout.setContentsMargins(0, 0, 0, 0)
        layout.addWidget(self.viewport, 1)
        layout.addLayout(bar)

        central = QWidget()
        central.setLayout(layout)
        self.setCentralWidget(central)

        self.engine = Engine(BIN_DIR, GAME_DIR)
        self._start_position_applied = False
        self.timer = QTimer(self)
        self.timer.setInterval(0)
        self.timer.timeout.connect(self._tick)

    def start_engine(self) -> None:
        # winId() is only meaningful once the widget has been realised, so this
        # runs after show(), never in __init__.
        self.engine.start(int(self.viewport.winId()), ENGINE_ARGS)

        # Qt keeps ownership of the widget's WndProc; input is translated and
        # posted into SDL's queue instead of letting SDL subclass it.
        self.bridge = InputBridge(self.engine, self.viewport, self._on_capture_changed)
        self.viewport.installEventFilter(self.bridge)
        self.viewport.setMouseTracking(True)
        self.viewport.setFocus()

        self.timer.start()
        self._on_capture_changed(False)

    def _on_capture_changed(self, captured: bool) -> None:
        self.statusBar().showMessage(
            "mouse captured - Esc to release" if captured
            else "click the viewport to capture the mouse"
        )

    def _tick(self) -> None:
        try:
            self.engine.frame()
        except OSError as exc:
            # Belt and braces: xrsdk_frame catches hardware exceptions itself and
            # reports them through alive(), but a stack overflow or a C++ throw
            # can still surface here.
            self._engine_lost(f"engine died in xrsdk_frame(): {exc}")
            return

        if not self.engine.alive:
            self._engine_lost(
                "engine faulted - stack written to _appdata_/logs/openxray_*.log"
            )
            return

        self._apply_start_position()
        self.bridge.sync_capture()

        if self.engine.exit_requested:
            self.close()

    def _apply_start_position(self) -> None:
        # Polled rather than timed: actor_ready only goes true once the level has
        # finished loading and the actor is spawned, and how long that takes
        # depends on the machine.
        if self._start_position_applied:
            return
        if not self.engine.actor_ready:
            return

        if SKIP_INTRO:
            self.engine.skip_intro()

        if START_POSITION is not None:
            self.engine.actor_set_position(*START_POSITION)
            self.engine.actor_set_direction(START_HEADING)
            self.statusBar().showMessage(f"actor moved to {START_POSITION}")

        self._start_position_applied = True

    def _show_position(self) -> None:
        p = self.engine.actor_position()
        if p is None:
            self.statusBar().showMessage("actor not ready yet")
            return
        text = f"START_POSITION = ({p[0]:.2f}, {p[1]:.2f}, {p[2]:.2f})"
        self.statusBar().showMessage(text)
        print(text)
        self.viewport.setFocus()

    def _engine_lost(self, message: str) -> None:
        # Nothing is recoverable after this: the engine's singletons are
        # process-wide, so a restart means a new process.
        self.timer.stop()
        self.statusBar().showMessage(message)
        print(message, file=sys.stderr)

    def _run_command(self) -> None:
        text = self.command.text().strip()
        if text:
            self.engine.console(text)
            self.command.clear()
        self.viewport.setFocus()

    def closeEvent(self, event):  # noqa: N802 - Qt naming
        self.timer.stop()
        self.engine.stop()
        super().closeEvent(event)


def main() -> int:
    app = QApplication(sys.argv)
    window = MainWindow()
    window.resize(1280, 800)
    window.show()
    window.start_engine()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
