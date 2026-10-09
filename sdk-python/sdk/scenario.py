"""Сценарий: постановка кадра, записанная так, чтобы её можно было повторить.

Что здесь воспроизводится, а что нет — стоит сказать прямо, потому что от
этого зависит вся конструкция.

Побайтово одинакового повтора в X-Ray не бывает: ни ИИ, ни физика, ни шаг
времени не детерминированы. Пробежавшая мимо собака во второй раз пробежит
иначе, и никакая запись этого не исправит.

Зато полностью воспроизводима ПОСТАНОВКА: тот же уровень, то же время суток,
те же люди в тех же местах с тем же снаряжением, те же источники света, те же
камеры в том же порядке. Именно это и лежит в файле. Сценарий — не запись
происходившего, а описание того, как это собрать заново.

Файл — JSON в `<набор>/.sdk/scenarios/<имя>.json`. Читаемый текст, а не
двоичное: его можно поправить руками, сравнить две версии и положить в git.
"""

from __future__ import annotations

import json
from dataclasses import dataclass, field, asdict
from pathlib import Path

VERSION = 1


@dataclass
class Actor:
    """Кого и куда ставим. Идентификатор объекта здесь не хранится намеренно:
    при повторной сборке он будет другим, а секция и место — те же."""
    section: str
    position: tuple[float, float, float] = (0.0, 0.0, 0.0)
    angles: tuple[float, float, float] = (0.0, 0.0, 0.0)
    health: float = 1.0
    visual: str = ""
    items: list[str] = field(default_factory=list)
    pinned: bool = True
    frozen: bool = False
    note: str = ""


@dataclass
class Light:
    name: str
    position: tuple[float, float, float] = (0.0, 0.0, 0.0)
    colour: tuple[int, int, int] = (255, 242, 217)
    brightness: float = 3.0
    range: float = 25.0
    cone: float = 60.0
    spot: bool = True
    shadow: bool = True


@dataclass
class Camera:
    name: str
    position: tuple[float, float, float] = (0.0, 0.0, 0.0)
    hpb: tuple[float, float, float] = (0.0, 0.0, 0.0)
    fov: float = 67.5


@dataclass
class Clip:
    """Отрезок на дорожке: какая камера и с какой по какую секунду."""
    camera: str
    start: float = 0.0
    length: float = 3.0

    @property
    def end(self) -> float:
        return self.start + self.length


@dataclass
class Scenario:
    name: str = "scenario"
    level: str = ""
    time_of_day: str = ""          # «чч:мм», пусто — не трогаем
    weather: str = ""
    actor_start: tuple[float, float, float] | None = None
    actor_heading: float = 0.0
    cast: list[Actor] = field(default_factory=list)
    lights: list[Light] = field(default_factory=list)
    cameras: list[Camera] = field(default_factory=list)
    clips: list[Clip] = field(default_factory=list)

    @property
    def duration(self) -> float:
        return max((c.end for c in self.clips), default=0.0)

    def camera(self, name: str) -> Camera | None:
        return next((c for c in self.cameras if c.name == name), None)

    def camera_at(self, moment: float) -> Camera | None:
        """Какая камера показывает этот момент.

        Отрезки могут перекрываться — руками их растягивают как попало.
        Побеждает начавшийся позже: так же ведёт себя верхняя дорожка в любом
        монтажном столе, и это единственное правило, которое не приходится
        объяснять.
        """
        active = [c for c in self.clips if c.start <= moment < c.end]
        if not active:
            return None
        return self.camera(max(active, key=lambda c: c.start).camera)


# -- файл ------------------------------------------------------------------

def folder(project_path) -> Path:
    return Path(project_path) / ".sdk" / "scenarios"


def list_names(project_path) -> list[str]:
    root = folder(project_path)
    if not root.is_dir():
        return []
    return sorted(p.stem for p in root.glob("*.json"))


def save(project_path, scenario: Scenario) -> Path:
    root = folder(project_path)
    root.mkdir(parents=True, exist_ok=True)
    path = root / f"{scenario.name}.json"

    payload = asdict(scenario)
    payload["version"] = VERSION
    path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    return path


def load(project_path, name: str) -> Scenario | None:
    path = folder(project_path) / f"{name}.json"
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None

    # Читаем по одному полю, а не через конструктор со звёздочкой: файл могли
    # править руками, и лишний или недостающий ключ не должен ронять загрузку.
    def tuple3(value, default):
        try:
            x, y, z = value
            return (float(x), float(y), float(z))
        except (TypeError, ValueError):
            return default

    scenario = Scenario(
        name=str(payload.get("name", name)),
        level=str(payload.get("level", "")),
        time_of_day=str(payload.get("time_of_day", "")),
        weather=str(payload.get("weather", "")),
        actor_heading=float(payload.get("actor_heading", 0.0) or 0.0),
    )
    start = payload.get("actor_start")
    scenario.actor_start = tuple3(start, None) if start else None

    for row in payload.get("cast", []):
        scenario.cast.append(Actor(
            section=str(row.get("section", "")),
            position=tuple3(row.get("position"), (0.0, 0.0, 0.0)),
            angles=tuple3(row.get("angles"), (0.0, 0.0, 0.0)),
            health=float(row.get("health", 1.0) or 0.0),
            visual=str(row.get("visual", "")),
            items=[str(i) for i in row.get("items", [])],
            pinned=bool(row.get("pinned", True)),
            frozen=bool(row.get("frozen", False)),
            note=str(row.get("note", "")),
        ))

    for row in payload.get("lights", []):
        colour = row.get("colour", (255, 242, 217))
        scenario.lights.append(Light(
            name=str(row.get("name", "light")),
            position=tuple3(row.get("position"), (0.0, 0.0, 0.0)),
            colour=tuple(int(c) for c in colour)[:3] if colour else (255, 242, 217),
            brightness=float(row.get("brightness", 3.0) or 0.0),
            range=float(row.get("range", 25.0) or 0.0),
            cone=float(row.get("cone", 60.0) or 0.0),
            spot=bool(row.get("spot", True)),
            shadow=bool(row.get("shadow", True)),
        ))

    for row in payload.get("cameras", []):
        scenario.cameras.append(Camera(
            name=str(row.get("name", "camera")),
            position=tuple3(row.get("position"), (0.0, 0.0, 0.0)),
            hpb=tuple3(row.get("hpb"), (0.0, 0.0, 0.0)),
            fov=float(row.get("fov", 67.5) or 67.5),
        ))

    for row in payload.get("clips", []):
        scenario.clips.append(Clip(
            camera=str(row.get("camera", "")),
            start=max(0.0, float(row.get("start", 0.0) or 0.0)),
            length=max(0.1, float(row.get("length", 3.0) or 0.1)),
        ))

    return scenario
