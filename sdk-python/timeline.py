"""Camera timeline for machinima capture.

Key frames and interpolation live here rather than in C++ on purpose: the engine
side only needs to be able to place the camera and advance exactly one frame,
and everything above that is cheaper to iterate on in Python.

    tl = Timeline()
    tl.add(0.0, (10, 2, 5), (0.0, 0.0, 0.0))
    tl.add(4.0, (24, 2, 5), (1.2, -0.1, 0.0))

    engine.camera_attach()
    for _ in tl.play(engine, fps=30, capture=True):
        pass

`play` is a generator: it yields after every rendered frame, so a Qt host can
drive it from its own loop and keep the UI alive instead of blocking.
"""

from __future__ import annotations

import math
import time
from bisect import bisect_left
from dataclasses import dataclass, field


def _lerp(a: float, b: float, k: float) -> float:
    return a + (b - a) * k


def _lerp_angle(a: float, b: float, k: float) -> float:
    """Interpolate along the shortest arc, so a pan across the +/-pi seam of
    heading does not spin the camera the long way round."""
    d = (b - a + math.pi) % (2.0 * math.pi) - math.pi
    return a + d * k


@dataclass
class Key:
    t: float
    pos: tuple[float, float, float]
    hpb: tuple[float, float, float]
    fov: float = 0.0


@dataclass
class Timeline:
    keys: list[Key] = field(default_factory=list)

    def add(self, t: float, pos, hpb, fov: float = 0.0) -> None:
        self.keys.append(Key(float(t), tuple(pos), tuple(hpb), float(fov)))
        self.keys.sort(key=lambda k: k.t)

    @property
    def duration(self) -> float:
        return self.keys[-1].t if self.keys else 0.0

    def sample(self, t: float):
        if not self.keys:
            raise ValueError("timeline is empty")
        if t <= self.keys[0].t:
            k = self.keys[0]
            return k.pos, k.hpb, k.fov
        if t >= self.keys[-1].t:
            k = self.keys[-1]
            return k.pos, k.hpb, k.fov

        i = bisect_left([k.t for k in self.keys], t)
        a, b = self.keys[i - 1], self.keys[i]
        span = b.t - a.t
        k = 0.0 if span <= 0.0 else (t - a.t) / span

        pos = tuple(_lerp(a.pos[j], b.pos[j], k) for j in range(3))
        hpb = tuple(_lerp_angle(a.hpb[j], b.hpb[j], k) for j in range(3))
        fov = _lerp(a.fov, b.fov, k) if (a.fov > 0 and b.fov > 0) else a.fov
        return pos, hpb, fov

    def play(self, engine, fps: int = 30, capture: bool = False):
        """Step the timeline one rendered frame at a time.

        Yields (index, t) after each frame. Camera placement happens before the
        frame is drawn, so what gets captured is what was asked for - this is
        the whole reason the host owns the loop instead of the engine.
        """
        if not self.keys:
            return
        if not engine.camera_attached:
            raise RuntimeError("call engine.camera_attach() first")

        total = max(1, int(round(self.duration * fps)) + 1)
        for i in range(total):
            t = i / fps
            pos, hpb, fov = self.sample(t)
            engine.camera_set(pos, hpb, fov)
            # Кадры крутит поток движка, engine.frame() пустой: даём ему время
            # нарисовать кадр с новой камерой, прежде чем снимать.
            time.sleep(2.0 / fps)
            if capture:
                engine.screenshot()
            yield i, t
