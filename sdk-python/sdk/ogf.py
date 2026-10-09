"""Чтение .ogf — ровно столько, сколько нужно, чтобы показать модель.

Оказалось много проще, чем я предполагал, и это стоит записать, чтобы не
пересматривать вопрос заново.

Позиции вершин у скелетных моделей лежат **в пространстве модели**, а не в
пространстве кости: диапазон координат совпадает с габаритом из заголовка байт
в байт. Значит для статического предпросмотра не нужны ни кости, ни поза
привязки, ни IKDATA — только вершины и индексы.

Формат вершины задан числом привязок к костям, и в трёх играх встречаются все
четыре варианта. Смещение позиции внутри вершины НЕ выводится из здравого
смысла - у однопривязочной вершины матрица лежит в конце, а у остальных в
начале:

    привязок  шаг  позиция со смещения
       1       60          0
       2       64          4
       3       70          6
       4       76          8

Это не догадка: смещения подобраны перебором по 803 мешам трёх игр с проверкой
попадания всех позиций в габарит из заголовка. Каждый вариант определился
однозначно.

Уровни здесь не читаются намеренно. Их геометрия хранится чанком GCONTAINER —
это ссылка на кусок общего буфера, которого в самом файле нет.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field
from pathlib import Path

# Число привязок -> (смещение позиции, шаг). Ключ формата — то, что лежит в
# файле: в Тени Чернобыля это множители 0x12071980, в Чистом небе и Зове
# Припяти — просто количество привязок.
LAYOUT = {1: (0, 60), 2: (4, 64), 3: (6, 70), 4: (8, 76)}
LINKS = {1 * 0x12071980: 1, 2 * 0x12071980: 2, 4 * 0x12071980: 3, 5 * 0x12071980: 4,
         1: 1, 2: 2, 3: 3, 4: 4}

HEADER, TEXTURE, VERTICES, INDICES, CHILDREN, GCONTAINER = 1, 2, 3, 4, 9, 21


@dataclass
class Mesh:
    texture: str = ""
    vertices: list[tuple[float, float, float]] = field(default_factory=list)
    normals: list[tuple[float, float, float]] = field(default_factory=list)
    triangles: list[tuple[int, int, int]] = field(default_factory=list)


@dataclass
class Model:
    path: Path
    bbox_min: tuple[float, float, float] = (0.0, 0.0, 0.0)
    bbox_max: tuple[float, float, float] = (0.0, 0.0, 0.0)
    meshes: list[Mesh] = field(default_factory=list)

    @property
    def triangle_count(self) -> int:
        return sum(len(m.triangles) for m in self.meshes)

    @property
    def vertex_count(self) -> int:
        return sum(len(m.vertices) for m in self.meshes)


class OgfError(Exception):
    pass


def _chunks(data: bytes) -> dict[int, list[bytes]]:
    """Чанки X-Ray: id(u32) + размер(u32) + данные. Старший бит id — признак
    составного чанка, на разбор он не влияет."""
    out: dict[int, list[bytes]] = {}
    offset = 0
    while offset + 8 <= len(data):
        cid, size = struct.unpack_from("<II", data, offset)
        offset += 8
        if size > len(data) - offset:
            break  # обрезанный файл: берём что успели, а не падаем
        out.setdefault(cid & 0x7FFFFFFF, []).append(data[offset:offset + size])
        offset += size
    return out


def _mesh(blob: bytes) -> Mesh | None:
    parts = _chunks(blob)
    if VERTICES not in parts or INDICES not in parts:
        return None

    raw = parts[VERTICES][0]
    kind, count = struct.unpack_from("<II", raw, 0)
    links = LINKS.get(kind)
    if links is None or count == 0:
        return None

    position_at, stride = LAYOUT[links]
    # Шаг проверяем по факту: файл важнее таблицы.
    actual = (len(raw) - 8) // count
    if actual != stride:
        stride = actual
        if stride < position_at + 24:
            return None

    mesh = Mesh(parts[TEXTURE][0].split(b"\0")[0].decode("cp1251", "replace")
                if TEXTURE in parts else "")

    base = 8
    for i in range(count):
        at = base + i * stride + position_at
        x, y, z, nx, ny, nz = struct.unpack_from("<6f", raw, at)
        mesh.vertices.append((x, y, z))
        mesh.normals.append((nx, ny, nz))

    raw = parts[INDICES][0]
    (total,) = struct.unpack_from("<I", raw, 0)
    total = min(total, (len(raw) - 4) // 2)
    indices = struct.unpack_from(f"<{total}H", raw, 4)
    limit = len(mesh.vertices)
    for i in range(0, total - 2, 3):
        a, b, c = indices[i], indices[i + 1], indices[i + 2]
        if a < limit and b < limit and c < limit:
            mesh.triangles.append((a, b, c))

    return mesh


def read(path) -> Model:
    path = Path(path)
    try:
        top = _chunks(path.read_bytes())
    except OSError as error:
        raise OgfError(str(error)) from error

    if HEADER not in top:
        raise OgfError("not an OGF file")

    model = Model(path)
    box = struct.unpack_from("<6f", top[HEADER][0], 4)
    model.bbox_min, model.bbox_max = box[0:3], box[3:6]

    if GCONTAINER in top and CHILDREN not in top:
        raise OgfError("level geometry: the vertices live in a shared buffer, not here")

    blobs = [b for group in _chunks(top[CHILDREN][0]).values() for b in group] \
        if CHILDREN in top else [b for group in top.values() for b in group]

    for blob in blobs:
        mesh = _mesh(blob)
        if mesh is not None and mesh.triangles:
            model.meshes.append(mesh)

    # Модель без единого треугольника показать нечем, и молчать об этом хуже.
    if not model.meshes:
        raise OgfError("no drawable geometry in this file")
    return model
