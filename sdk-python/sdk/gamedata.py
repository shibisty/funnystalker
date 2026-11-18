"""Что вообще можно заспавнить, по данным набора ресурсов.

Списков в коде здесь нет и не будет. Урок стоил вылета движка: придуманный путь
к модели заканчивается в `xrDebug::Fatal` внутри `CModelPool`, а придуманная
секция — в фабрике объектов. Единственный надёжный источник — сами конфиги.

Признак того, что секцию можно заспавнить, — свойство `class`: именно по нему
фабрика подбирает клиентский и серверный классы, и без него спавн бессмысленен.
Но объявлено оно чаще всего не в самой секции, а в её предке: `[dog_normal]` —
это `:m_dog_e`, и только там написано `class = SM_DOG_S`. Первая версия сканера
наследование не разбирала — двоеточие в заголовке стоит ЗА скобкой, а regexp
обрывался на ней, — и находила несколько десятков секций вместо трёх сотен.
Отсюда и «объектов для спавна маловато».

Разделение на существ и предметы идёт по clsid, а не по имени папки: у трёх игр
раскладка папок разная, а список классов движка — один.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

# `[имя]:родитель, родитель` — двоеточие стоит за скобкой, а не внутри неё.
HEADER_RE = re.compile(r"^\s*\[([^\]]+)\]\s*(?::\s*(.*?))?\s*(?:;.*)?$")
CLASS_RE = re.compile(r"^\s*class\s*=\s*([^;\r\n]*)", re.I)

# Групповые и служебные классы движок не регистрирует — спавнить их нельзя,
# а попытка заканчивается в фабрике объектов.
NOT_SPAWNABLE = {"AI_GRAPH", "AI_FLE_G", "AI_RAT_G", "AI_SPGRP", "EVENT"}


def _is_creature(clsid: str) -> bool:
    """Сталкеры (AI_STL*, AI_TRD*), актёр и все монстры (SM_*, прочие AI_*)."""
    if clsid in NOT_SPAWNABLE:
        return False
    return clsid == "S_ACTOR" or clsid.startswith(("SM_", "AI_"))


# Свойства, которые вытягиваются вместе с `class` и по тем же правилам
# наследования: имя для показа и прямоугольник иконки в атласе инвентаря.
# `inv_weight` и `can_take` - это ровно то условие, по которому сам движок
# решает, брать предмет или нет.
#
# `inv_weight` есть у каждого inventory_item и нет ни у зон, ни у дверей, ни у
# точек перехода. По clsid то же самое не отличить: список классов предметов у
# трёх игр разный, а таблица по именам ошибается там, где это дороже всего.
#
# `can_take` - вторая половина. CInventory::CanTakeItem вес для актёра
# игнорирует ("актер всегда может взять вещь"), но перед этим спрашивает
# CanTake(), а он читается из `can_take` (по умолчанию TRUE). Предмет с
# `can_take = false` в инвентарь не уходит и остаётся лежать в мире - выдавать
# такое бессмысленно, поэтому в список оно не попадает.
#
# Падение, из-за которого этот фильтр писался, было не здесь: оно оказалось в
# CALifeSimulatorBase::spawn_item, где smart_cast к CSE_ALifeDynamicObject
# возвращал ноль, а следующая строка через него писала. Чинится это в движке,
# не списком секций; фильтр остаётся просто потому, что он верен по существу.
WANTED = ("class", "inv_name", "inv_name_short", "inv_weight", "can_take",
          "inv_grid_x", "inv_grid_y", "inv_grid_width", "inv_grid_height")

FALSEY = {"false", "off", "no", "0"}

PROPERTY_RE = re.compile(r"^\s*([A-Za-z_][\w]*)\s*=\s*([^;\r\n]*)")


@dataclass(frozen=True)
class Section:
    name: str
    clsid: str
    group: str  # creature | item
    inv_name: str = ""          # ключ строки перевода, не сам текст
    grid: tuple[int, int, int, int] | None = None  # x, y, w, h в клетках атласа
    carriable: bool = False     # можно положить в инвентарь

    @property
    def label(self) -> str:
        return f"{self.name}   ({self.clsid})"


_cache: dict[str, list[Section]] = {}


def _carriable(resolve, name: str) -> bool:
    """То же условие, что и у CInventory::CanTakeItem, до проверки веса."""
    if resolve(name, "inv_weight") is None:
        return False
    can_take = resolve(name, "can_take")
    return can_take is None or can_take.strip().lower() not in FALSEY


def config_root(gamedata) -> Path | None:
    """`config` в Тени Чернобыля, `configs` в Чистом небе и Зове Припяти."""
    for name in ("config", "configs"):
        path = Path(gamedata) / name
        if path.is_dir():
            return path
    return None


def forget() -> None:
    """Сбросить кеши модуля - gamedata изменилась (см. loading.Store)."""
    _cache.clear()
    _sound_cache.clear()


def scan_sections(gamedata, report=None) -> list[Section]:
    """Все спавнящиеся секции набора. Результат кешируется по пути.

    `report(готово, всего)` - доля для полосы загрузки, по файлам конфигов.
    """
    root = config_root(gamedata)
    if root is None:
        return []

    key = str(root)
    if key in _cache:
        return _cache[key]

    parents: dict[str, list[str]] = {}
    own: dict[str, dict[str, str]] = {}

    files = sorted(root.rglob("*.ltx"))
    for number, path in enumerate(files):
        if report is not None:
            report(number, len(files))
        try:
            text = path.read_text(encoding="cp1251", errors="replace")
        except OSError:
            continue

        current = None
        for line in text.splitlines():
            header = HEADER_RE.match(line)
            if header:
                current = header.group(1).strip().lower()
                if header.group(2):
                    parents[current] = [
                        p.strip().lower() for p in header.group(2).split(",") if p.strip()
                    ]
                continue
            if current is None:
                continue
            match = PROPERTY_RE.match(line)
            if match and match.group(1).lower() in WANTED:
                own.setdefault(current, {})[match.group(1).lower()] = match.group(2).strip()

    def resolve(name: str, key: str, seen: set[str] | None = None) -> str | None:
        """Значение свойства с учётом наследования — то же правило, по которому
        его ищет сам движок: сначала своя секция, потом предки слева направо."""
        seen = seen or set()
        if name in seen:
            return None
        seen.add(name)
        value = own.get(name, {}).get(key)
        if value:
            return value
        for parent in parents.get(name, ()):
            found = resolve(parent, key, seen)
            if found:
                return found
        return None

    def grid_of(name: str) -> tuple[int, int, int, int] | None:
        cells = []
        for key in ("inv_grid_x", "inv_grid_y", "inv_grid_width", "inv_grid_height"):
            value = resolve(name, key)
            if value is None:
                return None
            try:
                cells.append(int(float(value)))
            except ValueError:
                return None
        return tuple(cells)  # type: ignore[return-value]

    found: list[Section] = []
    for name in set(own) | set(parents):
        clsid = resolve(name, "class")
        if not clsid or clsid in NOT_SPAWNABLE:
            continue
        group = "creature" if _is_creature(clsid) else "item"
        found.append(Section(
            name, clsid, group,
            inv_name=resolve(name, "inv_name") or resolve(name, "inv_name_short") or "",
            grid=grid_of(name) if group == "item" else None,
            carriable=group == "item" and _carriable(resolve, name)))

    found.sort(key=lambda s: s.name)
    _cache[key] = found
    return found


def creatures(gamedata) -> list[Section]:
    return [s for s in scan_sections(gamedata) if s.group == "creature"]


def items(gamedata) -> list[Section]:
    return [s for s in scan_sections(gamedata) if s.group == "item"]


def is_real(section: Section, label: str) -> bool:
    """Есть ли этой секции место в игре, или она осталась от разработки.

    Один признак на весь SDK, чтобы Спавнер и список выдачи актору не расходились
    в том, что считать настоящим. У вещи он тот же, по которому её отсутствие
    замечает человек: нет переведённого названия И нет иконки. Такую движок не
    покажет ни в инвентаре, ни в торговле — она либо вырезана, либо
    мультиплеерная, либо служебная.

    Для живых правило другое и живёт в Спавнере: у монстра иконки нет никогда.
    """
    named = bool(label) and label != section.name
    return named or section.grid is not None


def carriables(gamedata) -> list[Section]:
    """Только то, что действительно кладётся в инвентарь и существует в игре.

    Двух условий мало по отдельности. `carriable` отсекает то, что физически не
    берётся в руки — двери, зоны, машины. `is_real` отсекает вырезанное и
    мультиплеерное: оно `carriable`, но без названия и иконки, и выдача такого
    актору кончается предметом-невидимкой в инвентаре.
    """
    from . import localization

    out = []
    for section in scan_sections(gamedata):
        if not section.carriable:
            continue
        if is_real(section, localization.labelled(gamedata, section)):
            out.append(section)
    return out


_sound_cache: dict[str, list[str]] = {}


def scan_sounds(gamedata) -> list[str]:
    """Пути к звукам так, как их ждёт движок: от папки sounds, без расширения.

    Именно в таком виде их принимает external_sound_start - тот же путь, что
    пишут в схеме xr_sound. Реплики диалогов лежат в characters_voice во всех
    трёх играх, но сканируется вся папка: постановке случается понадобиться и
    выстрел, и скрип двери.

    Файлов здесь тысячи (в Тени Чернобыля - четырнадцать), поэтому результат
    кешируется по пути, а показывать их списком целиком нельзя - только через
    фильтр.
    """
    root = Path(gamedata) / "sounds"
    if not root.is_dir():
        return []

    key = str(root)
    if key in _sound_cache:
        return _sound_cache[key]

    names = []
    for path in root.rglob("*.ogg"):
        names.append(str(path.relative_to(root).with_suffix("")).replace("/", "\\"))
    names.sort()
    _sound_cache[key] = names
    return names


def scan_visuals(gamedata) -> list[str]:
    """Пути к моделям персонажей так, как их ждёт движок.

    Работает, только если gamedata распакована; для запакованной остаётся поле
    ввода рядом, а движок проверяет файл перед сменой модели.
    """
    meshes = Path(gamedata) / "meshes"
    root = meshes / "actors"
    if not root.is_dir():
        return []

    names = []
    for path in root.rglob("*.ogf"):
        names.append(str(path.relative_to(meshes).with_suffix("")).replace("/", "\\"))
    return sorted(names)
