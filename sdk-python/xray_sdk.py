"""ctypes wrapper around xrSdk.dll - the embedded OpenXRay engine.

Deliberately no pybind11: the DLL exports a plain C ABI, so this needs nothing
outside the standard library and stays decoupled from the Python version used
to build anything.

Hard rules inherited from the engine:
  * every call must happen on the SAME thread, and that thread must own the
    window handle passed to start() - i.e. Qt's GUI thread;
  * the engine uses process-wide singletons, so there is one instance per
    process and stop() is final - no restart;
  * the process working directory must be the game folder (the one holding
    fsgame.ltx) before start() is called.
"""

from __future__ import annotations

import ctypes
import os
from pathlib import Path


class Engine:
    def __init__(self, bin_dir: str | os.PathLike, game_dir: str | os.PathLike,
                 call_sink=None):
        self._bin_dir = Path(bin_dir).resolve()
        self._game_dir = Path(game_dir).resolve()
        self._lib: ctypes.CDLL | None = None
        # Сторож фризов: замер каждого вызова в движок. Обёртка надевается
        # после расстановки сигнатур, см. _load.
        self._call_sink = call_sink
        self._started = False
        # net1411: имя уровня, открытого без симуляции (load_level_free); пусто - идёт обычная игра.
        self.free_level = ""
        self._optional: set[str] = set()

    def _load(self) -> ctypes.CDLL:
        if self._lib is not None:
            return self._lib

        # The engine DLLs resolve each other from the bin folder, and the game
        # resolves its data relative to the current directory.
        os.add_dll_directory(str(self._bin_dir))
        os.chdir(self._game_dir)

        # net995: сборка, упавшая на одном проекте, оставляет bin без его DLL и всех, кто от него зависит
        # (xrUICore -> xrGame). Тогда CDLL падает «модуль или одна из зависимостей не найдены», лога движка ещё
        # нет - со стороны выглядело как тихое падение. Проверяем заранее и называем, чего нет.
        # net1257: xrUICore.dll давно xrUI.dll; механизмы игры - отдельная xrGameplay.dll (её грузит xrGame)
        required = ("xrCore.dll", "xrEngine.dll", "xrUI.dll", "xrGameplay.dll", "xrGame.dll", "xrSdk.dll")
        missing = [n for n in required if not (self._bin_dir / n).exists()]
        if missing:
            raise RuntimeError("no " + ", ".join(missing) + " in " + str(self._bin_dir)
                               + " - the build did not finish, see the build errors")
        try:
            lib = ctypes.CDLL(str(self._bin_dir / "xrSdk.dll"))
        except OSError as exc:
            raise OSError(f"xrSdk.dll or one of its DLLs failed to load from {self._bin_dir}: {exc}") from exc
        lib.xrsdk_start.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.xrsdk_start.restype = ctypes.c_int
        lib.xrsdk_frame.argtypes = []
        lib.xrsdk_frame.restype = None
        lib.xrsdk_exit_requested.argtypes = []
        lib.xrsdk_exit_requested.restype = ctypes.c_int
        lib.xrsdk_alive.argtypes = []
        lib.xrsdk_alive.restype = ctypes.c_int
        lib.xrsdk_stop.argtypes = []
        lib.xrsdk_stop.restype = None
        lib.xrsdk_console.argtypes = [ctypes.c_char_p]
        lib.xrsdk_console.restype = ctypes.c_int
        lib.xrsdk_lua.argtypes = [ctypes.c_char_p]
        lib.xrsdk_lua.restype = ctypes.c_int
        lib.xrsdk_push_key.argtypes = [ctypes.c_int, ctypes.c_int]
        lib.xrsdk_push_key.restype = None
        lib.xrsdk_push_text.argtypes = [ctypes.c_char_p]
        lib.xrsdk_push_text.restype = None
        lib.xrsdk_push_mouse_motion.argtypes = [ctypes.c_int] * 4
        lib.xrsdk_push_mouse_motion.restype = None
        lib.xrsdk_push_mouse_button.argtypes = [ctypes.c_int] * 4
        lib.xrsdk_push_mouse_button.restype = None
        lib.xrsdk_push_mouse_wheel.argtypes = [ctypes.c_int, ctypes.c_int]
        lib.xrsdk_push_mouse_wheel.restype = None
        lib.xrsdk_resize.argtypes = [ctypes.c_int, ctypes.c_int]
        lib.xrsdk_resize.restype = None
        lib.xrsdk_ui_cursor_visible.argtypes = []
        lib.xrsdk_ui_cursor_visible.restype = ctypes.c_int
        lib.xrsdk_actor_ready.argtypes = []
        lib.xrsdk_actor_ready.restype = ctypes.c_int
        lib.xrsdk_actor_get_position.argtypes = [ctypes.POINTER(ctypes.c_float)]
        lib.xrsdk_actor_get_position.restype = ctypes.c_int
        lib.xrsdk_actor_set_position.argtypes = [ctypes.c_float] * 3
        lib.xrsdk_actor_set_position.restype = ctypes.c_int
        lib.xrsdk_actor_set_direction.argtypes = [ctypes.c_float]
        lib.xrsdk_actor_set_direction.restype = ctypes.c_int
        lib.xrsdk_level_name.argtypes = []
        lib.xrsdk_level_name.restype = ctypes.c_char_p
        lib.xrsdk_settings_dump.argtypes = [ctypes.c_char_p, ctypes.c_int]
        lib.xrsdk_settings_dump.restype = ctypes.c_int
        lib.xrsdk_camera_attach.argtypes = []
        lib.xrsdk_camera_attach.restype = ctypes.c_int
        lib.xrsdk_camera_detach.argtypes = []
        lib.xrsdk_camera_detach.restype = None
        lib.xrsdk_camera_attached.argtypes = []
        lib.xrsdk_camera_attached.restype = ctypes.c_int
        lib.xrsdk_camera_set.argtypes = [ctypes.c_float] * 7
        lib.xrsdk_camera_set.restype = ctypes.c_int
        lib.xrsdk_camera_get.argtypes = [ctypes.POINTER(ctypes.c_float)]
        lib.xrsdk_camera_get.restype = ctypes.c_int
        lib.xrsdk_screenshot.argtypes = [ctypes.c_int, ctypes.c_char_p]
        lib.xrsdk_screenshot.restype = None

        # Optional exports, bound only if this build of xrSdk.dll has them.
        # The DLL and this file are rebuilt separately, so a stale DLL must
        # degrade to "feature missing", not to an import-time AttributeError.
        self._optional = set()
        u32p = ctypes.POINTER(ctypes.c_uint)
        for name, argtypes, restype in (
            ("xrsdk_actor_get_direction", [ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_pause", [ctypes.c_int], None),
            ("xrsdk_paused", [], ctypes.c_int),
            ("xrsdk_weather_list", [ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_weather_current", [], ctypes.c_char_p),
            ("xrsdk_weather_set", [ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_rain_factor", [], ctypes.c_float),
            ("xrsdk_env_get", [ctypes.POINTER(ctypes.c_float), ctypes.c_int], ctypes.c_int),
            ("xrsdk_env_set", [ctypes.POINTER(ctypes.c_float), ctypes.c_int], ctypes.c_int),
            ("xrsdk_env_override", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_env_override_get", [], ctypes.c_int),
            ("xrsdk_world_get", [ctypes.POINTER(ctypes.c_float), ctypes.c_int], ctypes.c_int),  # net640
            ("xrsdk_time_get", [u32p, u32p, u32p], ctypes.c_int),
            ("xrsdk_time_add", [ctypes.c_uint] * 3, ctypes.c_int),
            ("xrsdk_date_get", [u32p] * 5, ctypes.c_int),
            ("xrsdk_date_set", [ctypes.c_uint] * 5, ctypes.c_int),
            ("xrsdk_fps", [], ctypes.c_float),
            ("xrsdk_frame_stats", [ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_frame_running_ms", [], ctypes.c_int),
            ("xrsdk_profile_enable", [ctypes.c_int], None),
            ("xrsdk_frame_profile", [ctypes.c_char_p, ctypes.c_int], ctypes.c_uint),
            ("xrsdk_dump_engine_stack", [ctypes.c_char_p], ctypes.c_int),
            ("xrsdk_start_state", [], ctypes.c_int),
            ("xrsdk_snapshot", [ctypes.POINTER(ctypes.c_float), ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_actor_set_visual", [ctypes.c_char_p], ctypes.c_int),
            ("xrsdk_level_list", [ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_console_list", [ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_actor_third_person", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_actor_get_health",
             [ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_actor_set_health", [ctypes.c_float, ctypes.c_float], ctypes.c_int),
            ("xrsdk_hud_enable", [ctypes.c_int], None),
            ("xrsdk_hud_enabled", [], ctypes.c_int),
            ("xrsdk_light_add", [], ctypes.c_int),
            ("xrsdk_light_remove", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_light_clear", [], None),
            ("xrsdk_light_count", [], ctypes.c_int),
            ("xrsdk_light_exists", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_light_configure",
             [ctypes.c_int, ctypes.c_int] + [ctypes.c_float] * 6 + [ctypes.c_int], ctypes.c_int),
            ("xrsdk_light_place", [ctypes.c_int] + [ctypes.c_float] * 6, ctypes.c_int),
            ("xrsdk_light_follow_camera", [ctypes.c_int, ctypes.c_int], ctypes.c_int),
            ("xrsdk_light_activate", [ctypes.c_int, ctypes.c_int], ctypes.c_int),
            ("xrsdk_light_is_active", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_light_get", [ctypes.c_int, ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_npc_spawn", [ctypes.c_char_p] + [ctypes.c_float] * 3, ctypes.c_int),
            ("xrsdk_npc_alive", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_position", [ctypes.c_int, ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_npc_script", [ctypes.c_int, ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_has_animation", [ctypes.c_int, ctypes.c_char_p], ctypes.c_int),
            ("xrsdk_npc_action",
             [ctypes.c_int, ctypes.c_char_p, ctypes.POINTER(ctypes.c_float),
              ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_npc_clear", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_info", [ctypes.c_int, ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_animations", [ctypes.c_int, ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_nearby",
             [ctypes.c_float, ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_sdk_mode", [], ctypes.c_int),
            ("xrsdk_ide_state", [], ctypes.c_int),
            ("xrsdk_ide_set_state", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_pick",
             [ctypes.c_float, ctypes.c_float,
              ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_select", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_selected", [], ctypes.c_int),
            ("xrsdk_drag_begin",
             [ctypes.c_float, ctypes.c_float, ctypes.c_int, ctypes.c_int], ctypes.c_int),
            ("xrsdk_drag_to",
             [ctypes.c_float, ctypes.c_float, ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_drag_end", [], None),
            ("xrsdk_drag_mode", [ctypes.c_int], None),
            ("xrsdk_object_transform",
             [ctypes.c_int, ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_object_set_transform",
             [ctypes.c_int, ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_npc_inventory",
             [ctypes.c_int, ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_set_health", [ctypes.c_int, ctypes.c_float], ctypes.c_int),
            ("xrsdk_npc_get_health",
             [ctypes.c_int, ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_npc_set_visual", [ctypes.c_int, ctypes.c_char_p], ctypes.c_int),
            ("xrsdk_npc_give_item", [ctypes.c_int, ctypes.c_char_p], ctypes.c_int),
            ("xrsdk_npc_drop_item", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_active_item", [ctypes.c_int, ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_freeze", [ctypes.c_int, ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_frozen", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_npc_say", [ctypes.c_int, ctypes.c_char_p], ctypes.c_int),
            ("xrsdk_npc_say_stop", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_object_pin", [ctypes.c_int, ctypes.c_int], ctypes.c_int),
            ("xrsdk_object_pinned", [ctypes.c_int], ctypes.c_int),
            ("xrsdk_community_list", [ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_community_relation_get",
             [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)], ctypes.c_int),
            ("xrsdk_community_relation_set",
             [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_view_get", [ctypes.POINTER(ctypes.c_float)], ctypes.c_int),
            ("xrsdk_actor_inventory", [ctypes.c_char_p, ctypes.c_int], ctypes.c_int),
            ("xrsdk_actor_inspect", [], ctypes.c_int),
            ("xrsdk_fun_mode", [ctypes.c_int], None),
            ("xrsdk_fun_mode_get", [], ctypes.c_int),
            ("xrsdk_grabbing", [], ctypes.c_int),
            ("xrsdk_highlight", [ctypes.c_int], None),
            ("xrsdk_npc_hold", [ctypes.c_int, ctypes.c_int], None),
        ):
            try:
                fn = getattr(lib, name)
            except AttributeError:
                continue
            fn.argtypes = argtypes
            fn.restype = restype
            self._optional.add(name)

        if self._call_sink is not None:
            from sdk.stallwatch import TimedLibrary
            lib = TimedLibrary(lib, self._call_sink)
        self._lib = lib
        return lib

    def start(self, window_handle: int, args: str = "-shoc -i -nosplash") -> None:
        """Adopt window_handle (QWidget.winId()) and start the engine thread.

        Асинхронно: возвращается, как только поток движка запущен. Поднялся
        ли движок - `start_state()` (2) или `starting` (ещё нет). Все обёртки
        в это время можно звать: DLL отвечает «нет», не ожидая.

        '-i' keeps CInput from grabbing the mouse globally; the host feeds
        input in instead.
        """
        if self._started:
            raise RuntimeError("engine already started; one instance per process")

        # net545: распределитель памяти выбирается при первом выделении - ещё при загрузке DLL, до xrsdk_start;
        # ключи -sysalloc / -mem_check доходят до движка поздно, поэтому - переменной окружения до загрузки
        if self._lib is None:
            if "-sysalloc" in args:
                os.environ["XRAY_MEM"] = "sys"
            elif "-mem_check" in args:
                os.environ["XRAY_MEM"] = "check"

        lib = self._load()
        if not lib.xrsdk_start(ctypes.c_void_p(int(window_handle)), args.encode("utf-8")):
            raise RuntimeError("xrsdk_start failed")
        self._started = True

    def frame(self) -> None:
        if self._started:
            self._lib.xrsdk_frame()

    # Буфер под текстовые ответы движка. Раньше каждый список читался в два
    # вызова - «сколько байт» и «сюда» - и каждый ждал конца кадра движка.
    # Теперь один вызов с запасом, второй - только если запаса не хватило.
    TEXT_BUFFER = 32768

    def _read_text(self, fn, *args) -> str:
        buf = ctypes.create_string_buffer(self.TEXT_BUFFER)
        needed = fn(*args, buf, self.TEXT_BUFFER)
        if needed <= 0:
            return ""
        if needed >= self.TEXT_BUFFER:
            buf = ctypes.create_string_buffer(needed + 1)
            fn(*args, buf, needed + 1)
        return buf.value.decode("utf-8", "replace")

    def snapshot(self):
        """(fps, level, actor_position | None) без ожидания кадра.

        Снимок с последнего кадра движка; None, если DLL его не умеет - тогда
        телеметрия идёт прежними вызовами под воротами.
        """
        if not self._has("xrsdk_snapshot"):
            return None
        out = (ctypes.c_float * 4)()
        level = ctypes.create_string_buffer(64)
        ready = self._lib.xrsdk_snapshot(out, level, 64)
        position = (float(out[1]), float(out[2]), float(out[3])) if ready else None
        return float(out[0]), level.value.decode("utf-8", "replace"), position

    def start_state(self) -> int:
        """0 - не запущен, 1 - стартует, 2 - крутит кадры, -1 - упал."""
        if not self._started:
            return 0
        if "xrsdk_start_state" in self._optional:
            return int(self._lib.xrsdk_start_state())
        return 2 if self._lib.xrsdk_alive() else -1

    @property
    def starting(self) -> bool:
        return self.start_state() == 1

    @property
    def alive(self) -> bool:
        """False once the engine has faulted. The stack is in the engine log."""
        return self.start_state() in (1, 2)

    @property
    def exit_requested(self) -> bool:
        return bool(self._started and self._lib.xrsdk_exit_requested())

    def stop(self) -> None:
        if not self._started:
            return
        # Флаг снимаем ДО вызова, а не после.
        #
        # xrsdk_stop внутри зовёт s_app->End(), а тот крутит очередь сообщений.
        # На этом прокруте успевают сработать таймеры панелей - опрос здоровья,
        # список живых вокруг, хвост лога, - и каждый идёт в движок, который в
        # этот момент уже разбирают. Отсюда был вылет при смене языка: она
        # перезапускает движок, а перезапуск начинается с остановки.
        #
        # Флаг проверяют все обёртки, поэтому снятый первым он закрывает сразу
        # все двери - перечислять таймеры по одному и не нужно.
        self._started = False
        self._lib.xrsdk_stop()

    def unload(self) -> None:
        """Release xrSdk.dll and, with it, every engine DLL it pulled in.

        Windows keeps a loaded module locked on disk, so a Python process that
        merely *held* the engine is enough to make the next build fail with
        'access denied' on bin/x64/Release. After a fault the engine is not
        coming back in this process anyway, so let the files go rather than
        force the user to hunt down a zombie python.exe.
        """
        if self._lib is None:
            return
        self.stop()
        handle = self._lib._handle
        self._lib = None
        try:
            ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(handle))
        except (AttributeError, OSError):
            pass

    def console(self, command: str) -> bool:
        """Queue an engine console command, e.g. 'jump_to_level escape'."""
        return bool(self._started and self._lib.xrsdk_console(command.encode("utf-8")))

    def lua(self, chunk: str) -> bool:
        """Run a Lua chunk. Needs a loaded level - it goes through 'run_string'."""
        return bool(self._started and self._lib.xrsdk_lua(chunk.encode("utf-8")))

    # -- input bridge ------------------------------------------------------
    # Posted into SDL's event queue; the engine picks them up on the next
    # frame. See qt_input.InputBridge for the Qt side.

    def push_key(self, scancode: int, down: bool) -> None:
        if self._started:
            self._lib.xrsdk_push_key(int(scancode), 1 if down else 0)

    def push_text(self, text: str) -> None:
        if self._started:
            self._lib.xrsdk_push_text(text.encode("utf-8"))

    def push_mouse_motion(self, x: int, y: int, dx: int, dy: int) -> None:
        if self._started:
            self._lib.xrsdk_push_mouse_motion(int(x), int(y), int(dx), int(dy))

    def push_mouse_button(self, button: int, down: bool, x: int, y: int) -> None:
        if self._started:
            self._lib.xrsdk_push_mouse_button(int(button), 1 if down else 0, int(x), int(y))

    def push_mouse_wheel(self, dx: int, dy: int) -> None:
        if self._started:
            self._lib.xrsdk_push_mouse_wheel(int(dx), int(dy))

    def resize(self, width: int, height: int) -> None:
        if self._started:
            self._lib.xrsdk_resize(int(width), int(height))

    @property
    def ui_cursor_visible(self) -> bool:
        """True while the game shows its own cursor (dialogs, inventory, PDA)."""
        return bool(self._started and self._lib.xrsdk_ui_cursor_visible())

    # -- actor -------------------------------------------------------------

    @property
    def actor_ready(self) -> bool:
        """True once the level finished loading and the actor exists.

        Из снимка, когда DLL его умеет: такт хоста спрашивает это каждые 8 мс,
        и вызов под воротами ждал бы конца кадра каждый раз.
        """
        if not self._started:
            return False
        snap = self.snapshot()
        if snap is not None:
            return snap[2] is not None
        return bool(self._lib.xrsdk_actor_ready())

    def actor_position(self) -> tuple[float, float, float] | None:
        if not self._started:
            return None
        buf = (ctypes.c_float * 3)()
        if not self._lib.xrsdk_actor_get_position(buf):
            return None
        return buf[0], buf[1], buf[2]

    def actor_set_position(self, x: float, y: float, z: float) -> bool:
        return bool(self._started
                    and self._lib.xrsdk_actor_set_position(float(x), float(y), float(z)))

    def actor_direction(self) -> float | None:
        """Heading in radians, or None while the actor is not spawned."""
        if not self._started or "xrsdk_actor_get_direction" not in self._optional:
            return None
        out = ctypes.c_float()
        if not self._lib.xrsdk_actor_get_direction(ctypes.byref(out)):
            return None
        return out.value

    def actor_set_direction(self, heading: float) -> bool:
        """Heading in radians."""
        return bool(self._started and self._lib.xrsdk_actor_set_direction(float(heading)))

    def set_fun_mode(self, on: bool) -> bool:
        """Fun Mod: здоровье живое, но всё, что мешает съёмке, снято.

        Не заменяет God Mode и не пересекается с ним: там здоровье не тратится
        вовсе, здесь оно настоящее, а сняты выносливость, предел веса, задержка
        прыжка и запрет спринта в тяжёлом костюме.
        """
        if not self._started or "xrsdk_fun_mode" not in self._optional:
            return False
        self._lib.xrsdk_fun_mode(1 if on else 0)
        return True

    def fun_mode(self) -> bool:
        if not self._started or "xrsdk_fun_mode_get" not in self._optional:
            return False
        return bool(self._lib.xrsdk_fun_mode_get())

    def highlight(self, npc_id: int) -> None:
        """Зелёная рамка вокруг объекта. -1 снимает.

        Отдельно от `select`: наведение мышью в списке — ещё не выбор, и
        сбивать им того, с кем уже работают, нельзя.
        """
        if self._started and "xrsdk_highlight" in self._optional:
            self._lib.xrsdk_highlight(int(npc_id))

    def npc_hold(self, npc_id: int, on: bool) -> None:
        """Одолжить персонажа: пока включено, он не думает сам.

        Не выбирает врага, не строит маршрут — и слушается, даже будучи
        враждебным. Выключили — вернулся к своим делам вместе со своим
        отношением к игроку: мы его одолжили, а не переубедили.
        """
        if self._started and "xrsdk_npc_hold" in self._optional:
            self._lib.xrsdk_npc_hold(int(npc_id), 1 if on else 0)

    def grabbing(self) -> bool:
        """Держит ли человек CapsLock — правку на ходу."""
        if not self._started or "xrsdk_grabbing" not in self._optional:
            return False
        return bool(self._lib.xrsdk_grabbing())

    def actor_inspect(self) -> bool:
        """Проиграть анимацию покоя активного оружия прямо сейчас.

        Это тот же ролик, который движок сам заводит после двадцати секунд
        без движения, - у каждого ствола свой. Вернёт False, если оружия в
        руках нет или оно занято перезарядкой, прицеливанием, сменой.
        """
        if not self._started or "xrsdk_actor_inspect" not in self._optional:
            return False
        return bool(self._lib.xrsdk_actor_inspect())

    def settings(self) -> list[dict]:
        """Console variables the engine reports, as dicts.

        Enumerated from the engine rather than hardcoded here: a list written on
        this side would quietly rot the first time a variable is renamed.
        """
        if not self._started:
            return []

        text = self._read_text(self._lib.xrsdk_settings_dump)
        if not text:
            return []

        rows = []
        for line in text.splitlines():
            parts = line.split("\t")
            if len(parts) < 6:
                continue
            name, kind, value, lo, hi, tokens = parts[:6]
            rows.append({
                "name": name,
                "kind": kind,
                "value": value,
                "min": lo,
                "max": hi,
                "tokens": [t for t in tokens.split(",") if t],
            })
        return rows

    def console_list(self) -> list[tuple[str, str, str, str]]:
        """Все команды консоли с действиями: (имя, вид, значение, справка).

        Для автодополнения консоли SDK. Старая DLL без xrsdk_console_list -
        только переменные из settings() (без действий вроде jump_to_level).
        """
        if not self._started:
            return []
        if not self._has("xrsdk_console_list"):
            return [(r["name"], r["kind"], r["value"], "") for r in self.settings()]
        rows = []
        for line in self._read_text(self._lib.xrsdk_console_list).splitlines():
            parts = line.split("\t")
            if len(parts) >= 4 and parts[0]:
                rows.append((parts[0], parts[1], parts[2], parts[3]))
        return rows

    def level_name(self) -> str:
        """Name of the loaded level, empty when none."""
        if not self._started:
            return ""
        snap = self.snapshot()
        if snap is not None:
            return snap[1]
        raw = self._lib.xrsdk_level_name()
        return raw.decode("utf-8", "replace") if raw else ""

    # -- world -------------------------------------------------------------

    def supports(self, name: str) -> bool:
        """Есть ли экспорт в загруженной DLL. Нужно интерфейсу: кнопка, которая
        молча ничего не делает на старой сборке, хуже отключённой."""
        return name in self._optional

    def _has(self, name: str) -> bool:
        return self._started and name in self._optional

    def pause(self, on: bool) -> None:
        """Freeze simulation and the game clock; rendering carries on."""
        if self._has("xrsdk_pause"):
            self._lib.xrsdk_pause(1 if on else 0)

    @property
    def paused(self) -> bool:
        return bool(self._has("xrsdk_paused") and self._lib.xrsdk_paused())

    def weather_list(self) -> list[str]:
        """Weather cycles this resource set actually ships."""
        if not self._has("xrsdk_weather_list"):
            return []
        text = self._read_text(self._lib.xrsdk_weather_list)
        return [line.strip() for line in text.splitlines() if line.strip()]

    def weather(self) -> str:
        if not self._has("xrsdk_weather_current"):
            return ""
        raw = self._lib.xrsdk_weather_current()
        return raw.decode("utf-8", "replace") if raw else ""

    def set_weather(self, name: str, forced: bool = True) -> bool:
        if not self._has("xrsdk_weather_set"):
            return False
        return bool(self._lib.xrsdk_weather_set(name.encode("utf-8"), 1 if forced else 0))

    def rain_factor(self) -> float:
        if not self._has("xrsdk_rain_factor"):
            return 0.0
        return float(self._lib.xrsdk_rain_factor())

    # Live fine-weather (24 floats: 0-2 fog rgb, 3 density, 4 far, 5-7 sky rgb,
    # 8 sky rot, 9-11 sun rgb, 12-14 sun dir, 15 wind vel, 16 wind dir,
    # 17-19 ambient rgb, 20-22 hemi rgb, 23 rain).
    ENV_COUNT = 24

    def env_get(self) -> list[float] | None:
        if not self._has("xrsdk_env_get"):
            return None
        arr = (ctypes.c_float * self.ENV_COUNT)()
        n = self._lib.xrsdk_env_get(arr, self.ENV_COUNT)
        return list(arr) if n >= self.ENV_COUNT else None

    def env_set(self, values) -> bool:
        if not self._has("xrsdk_env_set") or len(values) < self.ENV_COUNT:
            return False
        arr = (ctypes.c_float * self.ENV_COUNT)(*[float(x) for x in values[: self.ENV_COUNT]])
        return bool(self._lib.xrsdk_env_set(arr, self.ENV_COUNT))

    def env_override(self, on: bool) -> bool:
        if not self._has("xrsdk_env_override"):
            return False
        return bool(self._lib.xrsdk_env_override(1 if on else 0))

    def env_override_get(self) -> bool:
        if not self._has("xrsdk_env_override_get"):
            return False
        return bool(self._lib.xrsdk_env_override_get())

    # net640: состояние мира (20 значений): 0 есть, 1 T, 2 влажность, 3 точка росы, 4 день, 5 дождь, 6 туман,
    # 7 ветер, 8 ветер средний, 9 курс, 10 порыв, 11 T у камеры, 12 влажность у камеры, 13 давление,
    # 14 «снаружи», 15 поверхности есть (DG), 16 мокрость, 17 лужи, 18 роса, 19 иней
    WORLD_COUNT = 20

    def world_get(self) -> list[float] | None:
        if not self._has("xrsdk_world_get"):
            return None
        arr = (ctypes.c_float * self.WORLD_COUNT)()
        n = self._lib.xrsdk_world_get(arr, self.WORLD_COUNT)
        if n < self.WORLD_COUNT or arr[0] < 0.5:
            return None
        return list(arr)

    def game_time(self) -> tuple[int, int, int] | None:
        """(day, hour, minute) of the game clock, None until a level runs."""
        if not self._has("xrsdk_time_get"):
            return None
        d = ctypes.c_uint()
        h = ctypes.c_uint()
        m = ctypes.c_uint()
        if not self._lib.xrsdk_time_get(ctypes.byref(d), ctypes.byref(h), ctypes.byref(m)):
            return None
        return d.value, h.value, m.value

    def add_game_time(self, days: int = 0, hours: int = 0, minutes: int = 0) -> bool:
        """Forward only - alife's schedule cannot be rewound."""
        if not self._has("xrsdk_time_add"):
            return False
        return bool(self._lib.xrsdk_time_add(int(days), int(hours), int(minutes)))

    def game_date(self) -> tuple[int, int, int, int, int] | None:
        """(year, month, day, hour, minute) of the world calendar, None until a level runs."""
        if not self._has("xrsdk_date_get"):
            return None
        v = [ctypes.c_uint() for _ in range(5)]
        if not self._lib.xrsdk_date_get(*(ctypes.byref(x) for x in v)):
            return None
        return tuple(x.value for x in v)

    def set_game_date(self, year: int, month: int, day: int, hour: int, minute: int) -> bool:
        """Any date, back or forward: the time of day is reached by moving the clock
        forward (< 24 h), the day difference goes to env_date_offset."""
        if not self._has("xrsdk_date_set"):
            return False
        return bool(self._lib.xrsdk_date_set(int(year), int(month), int(day), int(hour), int(minute)))

    def actor_third_person(self, on: bool) -> bool:
        if not self._has("xrsdk_actor_third_person"):
            return False
        return bool(self._lib.xrsdk_actor_third_person(1 if on else 0))

    def actor_health(self) -> tuple[float, float] | None:
        if not self._has("xrsdk_actor_get_health"):
            return None
        cur = ctypes.c_float()
        mx = ctypes.c_float()
        if not self._lib.xrsdk_actor_get_health(ctypes.byref(cur), ctypes.byref(mx)):
            return None
        return cur.value, mx.value

    def actor_set_health(self, current: float = 0.0, maximum: float = 0.0) -> bool:
        """0 оставляет значение как есть; потолок ставится раньше текущего."""
        if not self._has("xrsdk_actor_set_health"):
            return False
        return bool(self._lib.xrsdk_actor_set_health(float(current), float(maximum)))

    def hud_enable(self, on: bool) -> None:
        if self._has("xrsdk_hud_enable"):
            self._lib.xrsdk_hud_enable(1 if on else 0)

    @property
    def hud_enabled(self) -> bool:
        return bool(self._has("xrsdk_hud_enabled") and self._lib.xrsdk_hud_enabled())

    # -- свет ---------------------------------------------------------------
    #
    # Идентификаторы стабильны: освободившийся не сдвигает остальные, поэтому
    # ссылку на источник можно держать сколько угодно.

    def light_add(self) -> int:
        if not self._has("xrsdk_light_add"):
            return -1
        return int(self._lib.xrsdk_light_add())

    def light_remove(self, light_id: int) -> bool:
        return bool(self._has("xrsdk_light_remove") and self._lib.xrsdk_light_remove(int(light_id)))

    def light_clear(self) -> None:
        if self._has("xrsdk_light_clear"):
            self._lib.xrsdk_light_clear()

    def light_exists(self, light_id: int) -> bool:
        return bool(self._has("xrsdk_light_exists") and self._lib.xrsdk_light_exists(int(light_id)))

    def light_configure(self, light_id: int, *, spot: bool = True,
                        rgb: tuple[float, float, float] = (1.0, 0.95, 0.85),
                        brightness: float = 3.0, range_: float = 25.0,
                        cone: float = 60.0, shadow: bool = True) -> bool:
        if not self._has("xrsdk_light_configure"):
            return False
        return bool(self._lib.xrsdk_light_configure(
            int(light_id), 2 if spot else 1, *(float(c) for c in rgb),
            float(brightness), float(range_), float(cone), 1 if shadow else 0))

    def light_place(self, light_id: int, position, direction) -> bool:
        if not self._has("xrsdk_light_place"):
            return False
        return bool(self._lib.xrsdk_light_place(
            int(light_id), *(float(v) for v in (*position, *direction))))

    def light_follow_camera(self, light_id: int, follow: bool) -> bool:
        if not self._has("xrsdk_light_follow_camera"):
            return False
        return bool(self._lib.xrsdk_light_follow_camera(int(light_id), 1 if follow else 0))

    def light_activate(self, light_id: int, on: bool) -> bool:
        if not self._has("xrsdk_light_activate"):
            return False
        return bool(self._lib.xrsdk_light_activate(int(light_id), 1 if on else 0))

    def light_is_active(self, light_id: int) -> bool:
        return bool(self._has("xrsdk_light_is_active")
                    and self._lib.xrsdk_light_is_active(int(light_id)))

    def light_get(self, light_id: int):
        """((x, y, z), (dx, dy, dz)) или None."""
        if not self._has("xrsdk_light_get"):
            return None
        buf = (ctypes.c_float * 6)()
        if not self._lib.xrsdk_light_get(int(light_id), buf):
            return None
        return (buf[0], buf[1], buf[2]), (buf[3], buf[4], buf[5])

    # -- постановка ---------------------------------------------------------

    def npc_spawn(self, section: str, position) -> int:
        """Идентификатор объекта или -1, если секции нет в system.ltx."""
        if not self._has("xrsdk_npc_spawn"):
            return -1
        return int(self._lib.xrsdk_npc_spawn(section.encode("utf-8"),
                                             *(float(v) for v in position)))

    def npc_alive(self, npc_id: int) -> bool:
        return bool(self._has("xrsdk_npc_alive") and self._lib.xrsdk_npc_alive(int(npc_id)))

    def npc_position(self, npc_id: int):
        if not self._has("xrsdk_npc_position"):
            return None
        buf = (ctypes.c_float * 3)()
        if not self._lib.xrsdk_npc_position(int(npc_id), buf):
            return None
        return buf[0], buf[1], buf[2]

    def npc_script(self, npc_id: int, on: bool) -> bool:
        return bool(self._has("xrsdk_npc_script")
                    and self._lib.xrsdk_npc_script(int(npc_id), 1 if on else 0))

    def npc_has_animation(self, npc_id: int, animation: str) -> bool:
        return bool(self._has("xrsdk_npc_has_animation")
                    and self._lib.xrsdk_npc_has_animation(int(npc_id), animation.encode("utf-8")))

    def npc_action(self, npc_id: int, animation: str = "", move_to=None, look_at=None) -> bool:
        """Ставит шаг в очередь. Любая часть может отсутствовать."""
        if not self._has("xrsdk_npc_action"):
            return False
        move = (ctypes.c_float * 3)(*map(float, move_to)) if move_to else None
        look = (ctypes.c_float * 3)(*map(float, look_at)) if look_at else None
        return bool(self._lib.xrsdk_npc_action(
            int(npc_id), animation.encode("utf-8") if animation else None, move, look))

    def npc_clear(self, npc_id: int) -> bool:
        return bool(self._has("xrsdk_npc_clear") and self._lib.xrsdk_npc_clear(int(npc_id)))

    def _dump(self, name: str, *args) -> str:
        """Двухшаговое чтение строкового дампа: сначала размер, потом текст."""
        if not self._started or not self._has(name):
            return ""
        return self._read_text(getattr(self._lib, name), *args)

    def npc_info(self, npc_id: int) -> dict[str, str]:
        """Чем объект занят прямо сейчас: вид, здоровье, кто им управляет.

        Ключ `lua binder` здесь главный: пока биндер на месте, схема каждый
        апдейт выдаёт свои команды, и наши тонут в них.
        """
        rows: dict[str, str] = {}
        for line in self._dump("xrsdk_npc_info", int(npc_id)).splitlines():
            key, _, value = line.partition(":")
            if _:
                rows[key.strip()] = value.strip()
        return rows

    def npc_animations(self, npc_id: int) -> list[str]:
        """Все циклы скелета этого объекта. Список принадлежит модели, а не
        классу: у собаки он другой, чем у сталкера."""
        return [n for n in self._dump("xrsdk_npc_animations", int(npc_id)).splitlines() if n]

    def npc_nearby(self, radius: float = 0.0) -> list[dict]:
        """[{id, section, name, kind, community, rank, health, distance}]."""
        rows = []
        for line in self._dump("xrsdk_npc_nearby", ctypes.c_float(radius)).splitlines():
            parts = line.split("\t")
            if len(parts) < 2:
                continue
            try:
                npc_id = int(parts[0])
            except ValueError:
                continue
            def part(index: int) -> str:
                return parts[index] if len(parts) > index else ""

            def number(index: int) -> float:
                try:
                    return float(part(index))
                except ValueError:
                    return 0.0

            rows.append({"id": npc_id, "section": parts[1], "name": part(2),
                         "kind": part(3), "community": part(4), "rank": part(5),
                         "health": number(6), "distance": number(7)})
        return rows

    # -- editor ------------------------------------------------------------

    def sdk_mode(self) -> bool:
        """True, если движок поднят с ключом -sdk."""
        return bool(self._has("xrsdk_sdk_mode") and self._lib.xrsdk_sdk_mode())

    def ide_state(self) -> int:
        """0 скрыт, 1 полный, 2 полупрозрачный, -1 движка нет."""
        if not self._has("xrsdk_ide_state"):
            return -1
        return int(self._lib.xrsdk_ide_state())

    def set_ide_state(self, state: int) -> bool:
        return bool(self._has("xrsdk_ide_set_state")
                    and self._lib.xrsdk_ide_set_state(int(state)))

    def pick(self, nx: float, ny: float):
        """Луч в точку вьюпорта. (id, (x, y, z)) или None.

        `id` равен -1, когда попали в статическую геометрию уровня: место в мире
        при этом известно, а выбирать там нечего — геометрия не объект.
        """
        if not self._has("xrsdk_pick"):
            return None
        object_id = ctypes.c_int(-1)
        position = (ctypes.c_float * 3)()
        if not self._lib.xrsdk_pick(ctypes.c_float(nx), ctypes.c_float(ny),
                                    ctypes.byref(object_id), position):
            return None
        return int(object_id.value), (position[0], position[1], position[2])

    def select(self, object_id: int) -> bool:
        """Подсветить объект. -1 снимает выделение."""
        return bool(self._has("xrsdk_select") and self._lib.xrsdk_select(int(object_id)))

    def selected(self) -> int:
        if not self._has("xrsdk_selected"):
            return -1
        return int(self._lib.xrsdk_selected())

    # Трансформ везде ходит одной девяткой: позиция, углы в градусах, масштаб.
    MOVE, ROTATE, SCALE = 0, 1, 2

    def drag_begin(self, nx: float, ny: float, mode: int = 0, axis: int = 0) -> bool:
        """Взяться за выбранный объект. mode: 0 сдвиг, 1 поворот, 2 масштаб."""
        return bool(self._has("xrsdk_drag_begin")
                    and self._lib.xrsdk_drag_begin(ctypes.c_float(nx), ctypes.c_float(ny),
                                                   int(mode), int(axis)))

    def drag_to(self, nx: float, ny: float):
        """Новый трансформ как кортеж из девяти чисел, либо None."""
        if not self._has("xrsdk_drag_to"):
            return None
        out = (ctypes.c_float * 9)()
        if not self._lib.xrsdk_drag_to(ctypes.c_float(nx), ctypes.c_float(ny), out):
            return None
        return tuple(out)

    def drag_end(self) -> None:
        if self._has("xrsdk_drag_end"):
            self._lib.xrsdk_drag_end()

    def drag_mode(self, mode: int) -> None:
        """Режим правки — его же показывает указатель в углу вьюпорта."""
        if self._has("xrsdk_drag_mode"):
            self._lib.xrsdk_drag_mode(int(mode))

    def object_transform(self, object_id: int):
        if not self._has("xrsdk_object_transform") or object_id < 0:
            return None
        out = (ctypes.c_float * 9)()
        if not self._lib.xrsdk_object_transform(int(object_id), out):
            return None
        return tuple(out)

    # -- постановка --------------------------------------------------------

    def npc_inventory(self, npc_id: int) -> list[dict]:
        """[{id, section, name, active}] — что у него на руках и в рюкзаке."""
        if not self._has("xrsdk_npc_inventory") or npc_id < 0:
            return []
        text = self._read_text(self._lib.xrsdk_npc_inventory, int(npc_id))
        if not text:
            return []

        rows = []
        for line in text.splitlines():
            parts = line.split("\t")
            if len(parts) < 2:
                continue
            rows.append({"id": int(parts[0]) if parts[0].lstrip("-").isdigit() else -1,
                         "section": parts[1],
                         "name": parts[2] if len(parts) > 2 else "",
                         "active": len(parts) > 3 and parts[3] == "1"})
        return rows

    def npc_set_health(self, npc_id: int, health: float) -> bool:
        return bool(self._has("xrsdk_npc_set_health") and npc_id >= 0
                    and self._lib.xrsdk_npc_set_health(int(npc_id), ctypes.c_float(health)))

    def npc_get_health(self, npc_id: int):
        """0..1, либо None. Именно текущее — чтобы поле не стояло на нуле."""
        if not self._has("xrsdk_npc_get_health") or npc_id < 0:
            return None
        out = ctypes.c_float(0.0)
        if not self._lib.xrsdk_npc_get_health(int(npc_id), ctypes.byref(out)):
            return None
        return out.value

    def npc_set_visual(self, npc_id: int, visual: str) -> bool:
        return bool(self._has("xrsdk_npc_set_visual") and npc_id >= 0
                    and self._lib.xrsdk_npc_set_visual(int(npc_id), visual.encode("utf-8")))

    def npc_give_item(self, npc_id: int, section: str) -> bool:
        return bool(self._has("xrsdk_npc_give_item") and npc_id >= 0
                    and self._lib.xrsdk_npc_give_item(int(npc_id), section.encode("utf-8")))

    def npc_drop_item(self, item_id: int) -> bool:
        return bool(self._has("xrsdk_npc_drop_item") and item_id >= 0
                    and self._lib.xrsdk_npc_drop_item(int(item_id)))

    def npc_active_item(self, npc_id: int, item_id: int) -> bool:
        """Взять предмет в руки."""
        return bool(self._has("xrsdk_npc_active_item") and npc_id >= 0 and item_id >= 0
                    and self._lib.xrsdk_npc_active_item(int(npc_id), int(item_id)))

    def npc_freeze(self, npc_id: int, on: bool) -> bool:
        """Доиграть и застыть: логика отбирается, бленды останавливаются."""
        return bool(self._has("xrsdk_npc_freeze") and npc_id >= 0
                    and self._lib.xrsdk_npc_freeze(int(npc_id), 1 if on else 0))

    def npc_frozen(self, npc_id: int) -> bool:
        return bool(self._has("xrsdk_npc_frozen") and npc_id >= 0
                    and self._lib.xrsdk_npc_frozen(int(npc_id)))

    def npc_say(self, npc_id: int, sound: str) -> bool:
        return bool(self._has("xrsdk_npc_say") and npc_id >= 0
                    and self._lib.xrsdk_npc_say(int(npc_id), sound.encode("utf-8")))

    def npc_say_stop(self, npc_id: int) -> bool:
        return bool(self._has("xrsdk_npc_say_stop") and npc_id >= 0
                    and self._lib.xrsdk_npc_say_stop(int(npc_id)))

    def object_pin(self, object_id: int, on: bool) -> bool:
        """Держать объект на месте. Правка трансформа включает это сама."""
        return bool(self._has("xrsdk_object_pin") and object_id >= 0
                    and self._lib.xrsdk_object_pin(int(object_id), 1 if on else 0))

    def object_pinned(self, object_id: int) -> bool:
        return bool(self._has("xrsdk_object_pinned") and object_id >= 0
                    and self._lib.xrsdk_object_pinned(int(object_id)))

    def object_set_transform(self, object_id: int, values) -> bool:
        """values — девятка: позиция, углы в градусах, масштаб."""
        if not self._has("xrsdk_object_set_transform") or object_id < 0:
            return False
        data = (ctypes.c_float * 9)(*[float(v) for v in values])
        return bool(self._lib.xrsdk_object_set_transform(int(object_id), data))

    def community_list(self) -> list[str]:
        """Группировки так, как их знает движок, в порядке из game_relations."""
        return [n for n in self._dump("xrsdk_community_list").splitlines() if n]

    def community_relation(self, source: str, target: str):
        """Отношение группировки к группировке. None — если движок не ответил."""
        if not self._has("xrsdk_community_relation_get"):
            return None
        out = ctypes.c_int(0)
        ok = self._lib.xrsdk_community_relation_get(
            source.encode("utf-8"), target.encode("utf-8"), ctypes.byref(out))
        return int(out.value) if ok else None

    def set_community_relation(self, source: str, target: str, value: int) -> bool:
        """Действует сразу и живёт до перезапуска движка: таблица статическая и
        грузится из ltx, а не из сейва."""
        return bool(self._has("xrsdk_community_relation_set")
                    and self._lib.xrsdk_community_relation_set(
                        source.encode("utf-8"), target.encode("utf-8"), int(value)))

    def view(self):
        """((x, y, z), (dx, dy, dz)) активной камеры — любой, не только SDK.

        `camera_get()` отвечает только пока подключена камера SDK, поэтому всё,
        что ставилось «в точку камеры» без свободного полёта, уезжало в ноль
        координат, то есть в центр карты.
        """
        if not self._has("xrsdk_view_get"):
            return None
        buf = (ctypes.c_float * 6)()
        if not self._lib.xrsdk_view_get(buf):
            return None
        return (buf[0], buf[1], buf[2]), (buf[3], buf[4], buf[5])

    def actor_inventory(self) -> list[dict]:
        """[{id, section, name}] — то, что сейчас лежит у актёра."""
        if not self._has("xrsdk_actor_inventory"):
            return []
        text = self._read_text(self._lib.xrsdk_actor_inventory)
        if not text:
            return []

        rows = []
        for line in text.splitlines():
            parts = line.split("\t")
            if len(parts) < 2:
                continue
            rows.append({"id": parts[0], "section": parts[1],
                         "name": parts[2] if len(parts) > 2 else ""})
        return rows

    def profile_enable(self, on: bool) -> None:
        """Turn per-frame statistics gathering on/off (no on-screen overlay)."""
        if self._has("xrsdk_profile_enable"):
            self._lib.xrsdk_profile_enable(1 if on else 0)

    def frame_profile(self) -> tuple[int, str]:
        """(frame, text) - the engine's statistics lines for the last frame."""
        if not self._has("xrsdk_frame_profile"):
            return 0, ""
        buf = ctypes.create_string_buffer(16384)
        frame = int(self._lib.xrsdk_frame_profile(buf, len(buf)))
        return frame, buf.value.decode("utf-8", "replace")

    def frame_running_ms(self) -> int:
        """How long the engine frame in progress has been running; 0 between frames."""
        if not self._started or not self._has("xrsdk_frame_running_ms"):
            return 0
        return int(self._lib.xrsdk_frame_running_ms())

    def dump_engine_stack(self, reason: str) -> int:
        """Write the engine thread's stack into the engine log (hang diagnostics)."""
        if not self._started or not self._has("xrsdk_dump_engine_stack"):
            return 0
        return int(self._lib.xrsdk_dump_engine_stack(reason.encode("utf-8")))

    def frame_stats(self) -> tuple[float, float] | None:
        """(сколько поток движка ждал хоста, длина кадра) - максимумы в мс с
        прошлого опроса. None, если движок ещё крутится в кадре хоста."""
        if not self._has("xrsdk_frame_stats"):
            return None
        out = (ctypes.c_float * 2)()
        if not self._lib.xrsdk_frame_stats(out):
            return None
        return float(out[0]), float(out[1])

    def fps(self) -> float:
        """Как их считает движок: свой таймер мерил бы цикл Qt целиком."""
        if not self._has("xrsdk_fps"):
            return 0.0
        return float(self._lib.xrsdk_fps())

    def actor_set_visual(self, visual: str) -> bool:
        if not self._has("xrsdk_actor_set_visual"):
            return False
        return bool(self._lib.xrsdk_actor_set_visual(visual.encode("utf-8")))

    def level_list(self) -> list[str]:
        """Имена уровней из графа игры - ровно то, что принимает jump_to_level."""
        if not self._has("xrsdk_level_list"):
            return []
        text = self._read_text(self._lib.xrsdk_level_list)
        return [s.strip() for s in text.splitlines() if s.strip()]

    def spawn_item(self, section: str) -> bool:
        """Кладёт предмет прямо в инвентарь актёра.

        Через Lua, а не своим экспортом: `alife():create(section, pos, lvid,
        gvid, parent_id)` - канонический идиом и ТЧ, и ЗП, и он один умеет
        подобрать предмету правильного родителя.
        """
        section = section.strip()
        if not section or " " in section:
            return False
        return self.lua(
            f'alife():create("{section}", db.actor:position(), '
            "db.actor:level_vertex_id(), db.actor:game_vertex_id(), db.actor:id())")

    def load_save(self, name: str) -> bool:
        """Загрузить сейв. После уровня без симуляции - запуском сервера (net1411).

        Консольная `load` работает только при живом A-Life («ALife simulator has not
        been started yet» - и больше ничего). После load_level_free() его нет, поэтому
        сейв поднимается так же, как из главного меню: новым сервером с `/alife/load`.
        """
        if self.free_level:
            self.free_level = ""
            return self.console(f"start server({name}/single/alife/load) client(localhost)")
        return self.console(f"load {name}")

    def save_game(self, name: str) -> bool:
        return self.console(f"save {name}")

    def set_time_factor(self, factor: float) -> bool:
        """Global time dilation via the console: 1 = normal, <1 = slow motion.

        Device.time_factor, not the game clock - it scales animation and physics
        too, which is the knob a capture wants.
        """
        return self.console(f"time_factor {factor:.4f}")

    # -- camera & capture --------------------------------------------------

    def camera_attach(self) -> bool:
        """Take the camera over. Seeds from the current view, so it does not jump."""
        return bool(self._started and self._lib.xrsdk_camera_attach())

    def camera_detach(self) -> None:
        if self._started:
            self._lib.xrsdk_camera_detach()

    @property
    def camera_attached(self) -> bool:
        return bool(self._started and self._lib.xrsdk_camera_attached())

    def camera_set(self, pos: tuple[float, float, float],
                   hpb: tuple[float, float, float], fov: float = 0.0) -> bool:
        """Angles in radians; fov in degrees, <= 0 keeps the current one."""
        if not self._started:
            return False
        return bool(self._lib.xrsdk_camera_set(*map(float, (*pos, *hpb, fov))))

    def camera_get(self) -> tuple[tuple[float, float, float],
                                  tuple[float, float, float], float] | None:
        if not self._started:
            return None
        buf = (ctypes.c_float * 7)()
        if not self._lib.xrsdk_camera_get(buf):
            return None
        return (buf[0], buf[1], buf[2]), (buf[3], buf[4], buf[5]), buf[6]

    def screenshot(self, name: str = "", mode: int = 0) -> None:
        """mode 0 writes a numbered jpeg into _appdata_/screenshots and ignores name."""
        if self._started:
            self._lib.xrsdk_screenshot(int(mode), name.encode("utf-8"))

    # -- convenience on top of the two bridges -----------------------------

    def new_game(self, spawn: str = "all") -> None:
        """Start a fresh single-player game.

        The first token of `server(...)` is the name of a SPAWN FILE under
        $game_spawn$ ("gamedata/spawns"), not a level name - CALifeSpawnRegistry
        asserts on it directly. Shadow of Chernobyl ships exactly one,
        `all.spawn`, which holds the whole world, so "all" is the only valid
        value here and the game opens at its scripted start on Escape.

        To get somewhere else, follow this with jump_to_level() and
        set_actor_position().

        The same string works on the command line as
        `-start server(all/single/alife) client(localhost)`.
        """
        self.console(f"start server({spawn}/single/alife) client(localhost)")
        self.free_level = ""

    def jump_to_level(self, level: str) -> None:
        """Move an already running game to another level. Needs new_game() first."""
        self.console(f"jump_to_level {level}")

    def load_level_free(self, level: str) -> None:
        """Загрузить уровень по имени папки, без симуляции (net1406).

        `server(<уровень>/single)` без `/alife`: сервер одиночной игры берёт уровень
        по имени, а не из графа игры, и не поднимает A-Life. Так открываются сетевые
        карты (mp_*), которых в графе нет. Сюжета, сейвов и переходов там нет - только
        пройтись или облететь камерой; назад - обычный запуск игры или загрузка сейва.
        """
        self.console(f"start server({level}/single) client(localhost)")
        self.free_level = level

    def disconnect(self) -> None:
        self.console("disconnect")

    def skip_intro(self) -> None:
        """Suppress Shadow of Chernobyl's opening AVI and its story gate.

        bind_stalker.script:313 grants the actor the "storyline_actor_start"
        info portion the first time it sees him on l01_escape and sets
        _G.g_start_avi = true, which is what avi_start.script waits on to play
        the intro. Granting the portion up front makes that branch a no-op, and
        clearing the flag stops a playback already queued. Both are exactly what
        the game itself does one frame later, so nothing is skipped that the
        story depends on.
        """
        self.lua('if db.actor then db.actor:give_info_portion("storyline_actor_start") end')
        self.lua("_G.g_start_avi = false")

    # The Lua route is kept for anything the typed API does not cover yet;
    # actor_set_position() above is preferred - it needs no loaded scripts.
    def lua_set_actor_position(self, x: float, y: float, z: float) -> None:
        self.lua(f"db.actor:set_actor_position(vector():set({x},{y},{z}))")
