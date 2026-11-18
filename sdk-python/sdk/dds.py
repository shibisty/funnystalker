"""Чтение DDS ровно настолько, насколько нужно для иконок инвентаря.

Иконки предметов лежат одним атласом — `textures/ui/ui_icon_equipment.dds`,
1024×2048 в DXT5, — а секция предмета указывает на прямоугольник в нём через
`inv_grid_x/y/width/height` в клетках по 50 пикселей (`INV_GRID_WIDTH` в
движке; комментарий про 64×64 в конфигах остался с каких-то ранних версий и
неверен — проверено на wpn_ak74).

Внешней библиотеки здесь нет намеренно. Pillow в зависимостях не было, а Qt в
этой сборке DDS не читает: плагина `qdds` в колесе PyQt6 нет. Своего кода на это
уходит сотня строк, и он декодирует только запрошенный прямоугольник — иконка
это три-четыре сотни блоков, а не два миллиона.
"""

from __future__ import annotations

import struct
from pathlib import Path

BLOCK_BYTES = {b"DXT1": 8, b"DXT3": 16, b"DXT5": 16}


# Атлас читается целиком и остаётся в памяти. Две причины: он один на весь
# набор ресурсов (ui_icon_equipment.dds, около двух мегабайт), а нарезать из
# него нужно триста-девятьсот прямоугольников подряд. Без кеша каждая иконка
# означала бы чтение и разбор всего файла заново — на Тени Чернобыля это пять с
# половиной секунд замершего окна при первом открытии вкладки, и больше на
# наборах покрупнее.
_file_cache: dict[str, tuple[bytes, tuple[int, int, bytes, int]]] = {}


def _load(path) -> tuple[bytes, tuple[int, int, bytes, int]]:
    key = str(path)
    cached = _file_cache.get(key)
    if cached is not None:
        return cached

    data = Path(path).read_bytes()
    loaded = (data, _parse_header(data))
    _file_cache[key] = loaded
    return loaded


def forget() -> None:
    """Сбросить кеш — после смены набора ресурсов атлас другой."""
    _file_cache.clear()


def _parse_header(head: bytes) -> tuple[int, int, bytes, int]:
    """(ширина, высота, fourcc, смещение данных) из первых 128 байт."""
    if len(head) < 128 or head[:4] != b"DDS ":
        raise ValueError("not a DDS file")
    _size, _flags, height, width = struct.unpack_from("<4I", head, 4)
    return width, height, head[84:88], 128


def header(path) -> tuple[int, int, bytes, int]:
    return _load(path)[1]


def _colours(data: bytes, off: int):
    """Четыре цвета блока BC1 и двухбитные индексы."""
    c0, c1 = struct.unpack_from("<HH", data, off)
    bits = struct.unpack_from("<I", data, off + 4)[0]

    def rgb(c: int) -> tuple[int, int, int]:
        return (((c >> 11) & 31) * 255 // 31,
                ((c >> 5) & 63) * 255 // 63,
                (c & 31) * 255 // 31)

    palette = [rgb(c0), rgb(c1)]
    if c0 > c1:
        palette.append(tuple((2 * palette[0][i] + palette[1][i]) // 3 for i in range(3)))
        palette.append(tuple((palette[0][i] + 2 * palette[1][i]) // 3 for i in range(3)))
    else:
        # Режим с прозрачностью: третий цвет — среднее, четвёртый — дырка.
        palette.append(tuple((palette[0][i] + palette[1][i]) // 2 for i in range(3)))
        palette.append((0, 0, 0))
    return palette, bits, c0 <= c1


def _alphas(data: bytes, off: int):
    """Восемь значений альфы блока BC3 и трёхбитные индексы."""
    a0, a1 = data[off], data[off + 1]
    bits = int.from_bytes(data[off + 2:off + 8], "little")
    values = [a0, a1]
    if a0 > a1:
        values += [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
    else:
        values += [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [0, 255]
    return values, bits


def decode_rect(path, rect_x: int, rect_y: int, rect_w: int, rect_h: int):
    """(ширина, высота, RGBA-байты) для прямоугольника из атласа."""
    data, (width, height, fourcc, data_off) = _load(path)
    block_bytes = BLOCK_BYTES.get(fourcc)
    if block_bytes is None:
        raise ValueError(f"unsupported DDS format {fourcc!r}")

    rect_x = max(0, min(rect_x, width))
    rect_y = max(0, min(rect_y, height))
    rect_w = max(0, min(rect_w, width - rect_x))
    rect_h = max(0, min(rect_h, height - rect_y))
    if rect_w == 0 or rect_h == 0:
        return 0, 0, b""

    blocks_per_row = (width + 3) // 4
    out = bytearray(rect_w * rect_h * 4)

    for block_y in range(rect_y // 4, (rect_y + rect_h + 3) // 4):
        for block_x in range(rect_x // 4, (rect_x + rect_w + 3) // 4):
            off = data_off + (block_y * blocks_per_row + block_x) * block_bytes
            if off + block_bytes > len(data):
                continue

            if fourcc == b"DXT5":
                alpha, alpha_bits = _alphas(data, off)
                palette, bits, punch = _colours(data, off + 8)
            elif fourcc == b"DXT3":
                alpha, alpha_bits = None, 0
                palette, bits, punch = _colours(data, off + 8)
            else:
                alpha, alpha_bits = None, 0
                palette, bits, punch = _colours(data, off)

            for pixel_y in range(4):
                y = block_y * 4 + pixel_y
                if not rect_y <= y < rect_y + rect_h:
                    continue
                for pixel_x in range(4):
                    x = block_x * 4 + pixel_x
                    if not rect_x <= x < rect_x + rect_w:
                        continue
                    shift = 2 * (pixel_y * 4 + pixel_x)
                    index = (bits >> shift) & 3
                    red, green, blue = palette[index]
                    if alpha is not None:
                        value = alpha[(alpha_bits >> (3 * (pixel_y * 4 + pixel_x))) & 7]
                    elif punch and index == 3:
                        value = 0
                    else:
                        value = 255
                    at = ((y - rect_y) * rect_w + (x - rect_x)) * 4
                    out[at:at + 4] = bytes((red, green, blue, value))

    return rect_w, rect_h, bytes(out)


def thumbnail(path, size: int) -> tuple[int, int, bytes]:
    """Уменьшенная копия всей картинки — быстро и грубо.

    `decode_rect` распаковывает каждый пиксель запрошенного прямоугольника, и
    для иконки инвентаря это правильно: там триста блоков. Для карты уровня —
    нет: она 1024x1024 и больше, а нужен из неё квадратик в полсотни пикселей.
    Разворачивать два миллиона пикселей, чтобы выбросить 99.8% из них, — это и
    были те секунды, за которые открывался список локаций.

    Здесь другой приём. Блок DXT несёт два опорных цвета в первых четырёх
    байтах; их среднее — это средний цвет блока с точностью, которой для
    миниатюры более чем достаточно. Берём по одному такому пикселю с каждого
    n-го блока и получаем картинку сразу нужного размера, не трогая ни индексы,
    ни альфу. Работы выходит в сотни раз меньше.
    """
    data, (width, height, fourcc, data_off) = _load(path)
    block_bytes = BLOCK_BYTES.get(fourcc)
    if block_bytes is None or size <= 0:
        raise ValueError(f"unsupported DDS format {fourcc!r}")

    blocks_x = (width + 3) // 4
    blocks_y = (height + 3) // 4
    out_w = min(size, blocks_x)
    out_h = min(size, blocks_y)
    if out_w == 0 or out_h == 0:
        return 0, 0, b""

    # Смещение до цветовой пары: у DXT3 и DXT5 первые восемь байт заняты альфой.
    colour_off = 8 if block_bytes == 16 else 0

    out = bytearray(out_w * out_h * 4)
    for y in range(out_h):
        block_y = y * blocks_y // out_h
        for x in range(out_w):
            block_x = x * blocks_x // out_w
            off = data_off + (block_y * blocks_x + block_x) * block_bytes + colour_off
            if off + 4 > len(data):
                continue

            c0, c1 = struct.unpack_from("<HH", data, off)
            red = ((((c0 >> 11) & 31) + ((c1 >> 11) & 31)) * 255) // 62
            green = ((((c0 >> 5) & 63) + ((c1 >> 5) & 63)) * 255) // 126
            blue = (((c0 & 31) + (c1 & 31)) * 255) // 62

            i = (y * out_w + x) * 4
            out[i] = red
            out[i + 1] = green
            out[i + 2] = blue
            out[i + 3] = 255

    return out_w, out_h, bytes(out)


# --- целые текстуры для видеокарты (net1404) ---------------------------------
#
# Предпросмотр модели на OpenGL не распаковывает DXT в питоне: блоки уходят в
# видеопамять как есть, вместе с готовыми мип-уровнями из файла. Здесь только
# разбор заголовка и нарезка уровней.

class Texture:
    """Текстура как она лежит в файле: формат и байты каждого мип-уровня."""

    __slots__ = ("width", "height", "format", "mips")

    def __init__(self, width: int, height: int, fmt: str, mips: list) -> None:
        self.width = width
        self.height = height
        self.format = fmt          # "DXT1" | "DXT3" | "DXT5" | "BGRA" | "BGRX" | "BGR"
        self.mips = mips           # [(ширина, высота, bytes)], от крупного к мелкому


_DDPF_ALPHAPIXELS = 0x1
_DDPF_FOURCC = 0x4
_DDSCAPS2_CUBEMAP = 0x200


def read_texture(path) -> Texture:
    """Прочитать .dds целиком: DXT1/3/5 и несжатые 24/32 бита, со всеми мипами.

    Кубические карты и объёмные текстуры не читаются (ValueError): моделям они
    не нужны, а молча отдать первую грань куба как плоскую картинку - это
    странная текстура без объяснения.
    """
    data = Path(path).read_bytes()
    if len(data) < 128 or data[:4] != b"DDS ":
        raise ValueError("not a DDS file")

    height, width = struct.unpack_from("<2I", data, 12)
    mip_count = max(1, struct.unpack_from("<I", data, 28)[0])
    pf_flags, fourcc, bits = struct.unpack_from("<I4sI", data, 80)
    alpha_mask = struct.unpack_from("<I", data, 104)[0]
    caps2 = struct.unpack_from("<I", data, 112)[0]
    if caps2 & _DDSCAPS2_CUBEMAP:
        raise ValueError("cube maps are not supported")
    if width == 0 or height == 0:
        raise ValueError("empty DDS")

    if pf_flags & _DDPF_FOURCC:
        if fourcc not in BLOCK_BYTES:
            raise ValueError(f"unsupported DDS format {fourcc!r}")
        fmt = fourcc.decode("ascii")
        block = BLOCK_BYTES[fourcc]

        def level_size(w: int, h: int) -> int:
            return ((w + 3) // 4) * ((h + 3) // 4) * block
    elif bits == 32:
        fmt = "BGRA" if (pf_flags & _DDPF_ALPHAPIXELS) and alpha_mask else "BGRX"

        def level_size(w: int, h: int) -> int:
            return w * h * 4
    elif bits == 24:
        fmt = "BGR"

        def level_size(w: int, h: int) -> int:
            return w * h * 3
    else:
        raise ValueError(f"unsupported DDS pixel format ({bits} bits)")

    mips = []
    offset = 128
    w, h = width, height
    for _level in range(mip_count):
        size = level_size(w, h)
        if offset + size > len(data):
            break   # файл короче, чем обещает заголовок: берём уровни, которые есть
        mips.append((w, h, data[offset:offset + size]))
        offset += size
        if w == 1 and h == 1:
            break
        w, h = max(1, w // 2), max(1, h // 2)
    if not mips:
        raise ValueError("truncated DDS")
    return Texture(width, height, fmt, mips)


# --- .thm: описание текстуры рядом с .dds ------------------------------------

_THM_CHUNK_BUMP = 0x0817


def thm_bump(path) -> str:
    """Имя карты рельефа из .thm ("act\\\\act_stalker_hero_bump") или пустая строка.

    Чанк 0x0817: высота (float), режим (u32: 1 - нет, 2 - есть), имя с нулём.
    Файла нет, чанка нет или режим «нет» - пусто: вызывающий пробует "<имя>_bump".
    """
    try:
        data = Path(path).read_bytes()
    except OSError:
        return ""
    offset = 0
    while offset + 8 <= len(data):
        chunk, size = struct.unpack_from("<II", data, offset)
        offset += 8
        if size > len(data) - offset:
            break
        if chunk == _THM_CHUNK_BUMP and size >= 9:
            mode = struct.unpack_from("<I", data, offset + 4)[0]
            raw = data[offset + 8:offset + size].split(b"\0", 1)[0]
            return raw.decode("cp1251", "replace") if mode == 2 else ""
        offset += size
    return ""
