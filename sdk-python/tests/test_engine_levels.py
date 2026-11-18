"""net1411: чем движок просят загрузить сейв - зависит от того, жив ли A-Life.

DLL здесь не нужна: проверяется только строка, уходящая в консоль движка.
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from xray_sdk import Engine  # noqa: E402


def engine() -> tuple[Engine, list[str]]:
    sent: list[str] = []
    eng = Engine.__new__(Engine)
    eng.free_level = ""
    eng.console = lambda line: (sent.append(line), True)[1]
    return eng, sent


class LoadSave(unittest.TestCase):
    def test_running_game_loads_through_the_console_command(self) -> None:
        eng, sent = engine()
        self.assertTrue(eng.load_save("quick"))
        self.assertEqual(sent, ["load quick"])

    def test_level_without_simulation_is_remembered(self) -> None:
        eng, sent = engine()
        eng.load_level_free("mp_limansk")
        self.assertEqual(sent, ["start server(mp_limansk/single) client(localhost)"])
        self.assertEqual(eng.free_level, "mp_limansk")

    def test_after_a_free_level_the_save_starts_its_own_server(self) -> None:
        # `load` без A-Life движок отвергает («ALife simulator has not been started yet»).
        eng, sent = engine()
        eng.load_level_free("mp_limansk")
        self.assertTrue(eng.load_save("quick"))
        self.assertEqual(sent[-1], "start server(quick/single/alife/load) client(localhost)")
        self.assertEqual(eng.free_level, "")

        eng.load_save("quick")   # симуляция снова есть - обычная команда
        self.assertEqual(sent[-1], "load quick")

    def test_new_game_ends_the_free_level(self) -> None:
        eng, sent = engine()
        eng.load_level_free("mp_limansk")
        eng.new_game()
        self.assertEqual(eng.free_level, "")


if __name__ == "__main__":
    unittest.main()
