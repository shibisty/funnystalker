"""Свободная камера: полёт от хоста, а не от движка.

`CSdkCamera` в движке умышленно пассивна — она только принимает позицию извне,
кадр за кадром. Это то, что нужно таймлайну, но у живого оператора остаётся
пустая рука: камера отцепилась от актёра и застыла, картинка выглядит
зависшей. Полёт живёт здесь.

Разложение hpb в направление повторяет затравку `CSdkCamera::CSdkCamera()`
(SdkCamera.cpp), а не общую формулу: там из `Device.mView` считается
`hpb.x = 2*PI - acos(z)` при `x >= 0`, что даёт

    dir = (-sin(h) * cos(p),  sin(p),  cos(h) * cos(p))

Отсюда же и знак разворота: правый вектор при h = 0 равен (1, 0, 0), значит
рост h уводит взгляд от него — мышь вправо уменьшает h.
"""

from __future__ import annotations

import math

from PyQt6.QtCore import Qt

# Раскладка привычная по любому редактору уровней: WASD в плоскости взгляда,
# E/Q — строго вверх и вниз по миру, а не по камере.
MOVE_KEYS = {
    Qt.Key.Key_W: "forward",
    Qt.Key.Key_S: "back",
    Qt.Key.Key_A: "left",
    Qt.Key.Key_D: "right",
    Qt.Key.Key_E: "up",
    Qt.Key.Key_Q: "down",
    Qt.Key.Key_Shift: "fast",
    Qt.Key.Key_Control: "slow",
}

PITCH_LIMIT = math.pi / 2 - 0.01  # ровно на полюсе разложение вырождается


def direction(heading: float, pitch: float) -> tuple[tuple[float, float, float],
                                                     tuple[float, float, float]]:
    """Возвращает (взгляд, право) для пары углов — см. заголовок модуля."""
    cp, sp = math.cos(pitch), math.sin(pitch)
    ch, sh = math.cos(heading), math.sin(heading)
    forward = (-sh * cp, sp, ch * cp)
    right = (ch, 0.0, sh)
    return forward, right


class FreeCamera:
    """Держит своё состояние, а не вычитывает его из движка каждый кадр.

    Чтение через `camera_get()` на каждом шаге давало бы дрожь: движок хранит
    позицию во float и прогоняет её через матрицу вида, так что накопленная
    ошибка ушла бы в управление.
    """

    def __init__(self, engine, on_light_changed=None) -> None:
        self._engine = engine
        self._on_light_changed = on_light_changed
        self._light = False
        self._held: set[str] = set()
        self._pos: list[float] | None = None
        self._hpb: list[float] | None = None
        self._fov = 67.5
        self.speed = 6.0            # метров в секунду
        self.sensitivity = 0.0022   # радиан на пиксель

    # -- жизненный цикл ----------------------------------------------------

    @property
    def active(self) -> bool:
        return self._pos is not None

    def attach(self) -> bool:
        if not self._engine.camera_attach():
            return False
        got = self._engine.camera_get()
        if not got:
            self._engine.camera_detach()
            return False
        pos, hpb, fov = got
        self._pos = list(pos)
        self._hpb = list(hpb)
        self._fov = fov
        self._held.clear()

        # Оба переключателя — часть полёта, а не отдельная опция. Камера ушла от
        # ГГ, значит его модель должна появиться в кадре, а интерфейс с оружием
        # от первого лица — исчезнуть: снимать поверх «Игра окончена» нельзя.
        self._engine.actor_third_person(True)
        self._engine.hud_enable(False)
        return True

    def detach(self) -> None:
        self.set_light(False)
        self._engine.hud_enable(True)
        self._engine.actor_third_person(False)
        self._engine.camera_detach()
        self._pos = None
        self._hpb = None
        self._held.clear()

    def get_pose(self):
        """Current pose (pos, hpb, fov) or None when not flying. Used to
        restore the view across a renderer switch that reloads the level."""
        if not self.active:
            return None
        return (tuple(self._pos), tuple(self._hpb), self._fov)

    def set_pose(self, pos, hpb, fov=None) -> None:
        """Restore a pose captured by get_pose(). No-op unless attached."""
        if self._pos is None:
            return
        self._pos = list(pos)
        self._hpb = list(hpb)
        if fov is not None:
            self._fov = float(fov)

    # -- фонарь ------------------------------------------------------------

    @property
    def light(self) -> bool:
        return self._light

    def set_light(self, on: bool) -> None:
        """Сам источник принадлежит вкладке «Свет», здесь только клавиша.

        Так фонарь остаётся одной строкой в списке приборов, а не вторым,
        невидимым источником, про который забыли выключить.
        """
        if on == self._light:
            return
        self._light = on
        if self._on_light_changed:
            self._on_light_changed(on)

    # -- ввод --------------------------------------------------------------

    def handle_key(self, key, down: bool) -> bool:
        """True — событие съедено и в движок не пойдёт.

        Иначе W/A/S/D дошли бы до актёра, и он бы разгуливал под неподвижной
        камерой, пока оператор летает.
        """
        if not self.active:
            return False

        if down and Qt.Key(key) == Qt.Key.Key_L:
            self.set_light(not self._light)
            return True

        action = MOVE_KEYS.get(Qt.Key(key))
        if action is None:
            return False
        if down:
            self._held.add(action)
        else:
            self._held.discard(action)
        return True

    def handle_motion(self, dx: int, dy: int) -> bool:
        if not self.active:
            return False
        self._hpb[0] -= dx * self.sensitivity
        self._hpb[1] = max(-PITCH_LIMIT,
                           min(PITCH_LIMIT, self._hpb[1] - dy * self.sensitivity))
        return True

    def handle_wheel(self, steps: int) -> bool:
        """Колесо меняет скорость полёта: множитель, а не прибавка, иначе шаг
        от 1 м/с и шаг от 50 м/с ощущаются по-разному."""
        if not self.active or not steps:
            return False
        self.speed = max(0.25, min(200.0, self.speed * (1.25 ** steps)))
        return True

    def release_all(self) -> None:
        self._held.clear()

    # -- кадр --------------------------------------------------------------

    def update(self, dt: float) -> None:
        if not self.active:
            return

        if self._held - {"fast", "slow"}:
            speed = self.speed
            if "fast" in self._held:
                speed *= 4.0
            if "slow" in self._held:
                speed *= 0.25
            step = speed * max(0.0, min(dt, 0.1))  # длинный кадр не должен катапультировать

            forward, right = direction(self._hpb[0], self._hpb[1])
            move = [0.0, 0.0, 0.0]

            def add(vec, scale):
                for i in range(3):
                    move[i] += vec[i] * scale

            if "forward" in self._held:
                add(forward, 1.0)
            if "back" in self._held:
                add(forward, -1.0)
            if "right" in self._held:
                add(right, 1.0)
            if "left" in self._held:
                add(right, -1.0)
            if "up" in self._held:
                add((0.0, 1.0, 0.0), 1.0)
            if "down" in self._held:
                add((0.0, 1.0, 0.0), -1.0)

            length = math.sqrt(sum(c * c for c in move))
            if length > 1e-6:
                for i in range(3):
                    self._pos[i] += move[i] / length * step

        self._engine.camera_set(tuple(self._pos), tuple(self._hpb), self._fov)

    # -- состояние для интерфейса -----------------------------------------

    def describe(self) -> str:
        if not self.active:
            return ""
        x, y, z = self._pos
        return f"{x:.1f}, {y:.1f}, {z:.1f}   {self.speed:.1f} m/s"
