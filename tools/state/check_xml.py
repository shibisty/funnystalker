#!/usr/bin/env python3
"""Проверка XML геймдаты на разбираемость.

Движок валит игру на первом же битом файле и называет только его, поэтому
дефекты вскрываются по одному за запуск: правишь, пересобираешь, ловишь
следующий. Этот обход находит их все сразу.

Разбор идёт тем же правилом, что и у движка: TinyXML требует правильно
оформленные атрибуты и закрытые теги. Кодировка берётся из объявления
(в геймдате это windows-1251), а не угадывается.

    python tools/state/check_xml.py "C:/games/stalker/Call of Pripyat/gamedata/configs"
    python tools/state/check_xml.py <путь> --ext xml,ltx

Код возврата 1, если хоть один файл не разобрался - удобно для CI.
"""

import argparse
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

DECL = re.compile(rb"""encoding\s*=\s*['"]([\w-]+)['"]""")


def decode(raw: bytes) -> str:
    """Текст файла в юникоде, по объявленной кодировке."""
    m = DECL.search(raw[:200])
    enc = m.group(1).decode("ascii") if m else "windows-1251"
    try:
        return raw.decode(enc, errors="strict")
    except (LookupError, UnicodeDecodeError):
        return raw.decode("windows-1251", errors="replace")


def check(path: Path):
    """None если файл разобрался, иначе (строка, колонка, описание)."""
    text = decode(path.read_bytes())
    # Объявление кодировки мешает ElementTree: он читает байты, а у нас уже
    # юникод. Разбор от этого не меняется - проверяем структуру, не кодировку.
    text = DECL.sub(b'encoding="utf-8"', text.encode("utf-8")).decode("utf-8")
    try:
        ET.fromstring(text)
    except ET.ParseError as e:
        line, col = e.position
        return line, col, str(e).split(":")[0]
    return None


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("root", help="корень с конфигами геймдаты")
    ap.add_argument("--ext", default="xml", help="расширения через запятую (по умолчанию xml)")
    args = ap.parse_args()

    root = Path(args.root)
    if not root.is_dir():
        print(f"нет такого каталога: {root}", file=sys.stderr)
        return 2

    exts = {"." + e.strip().lstrip(".").lower() for e in args.ext.split(",")}
    files = sorted(p for p in root.rglob("*") if p.is_file() and p.suffix.lower() in exts)

    broken = []
    for p in files:
        try:
            bad = check(p)
        except OSError as e:
            broken.append((p, 0, 0, f"не читается: {e}"))
            continue
        if bad:
            broken.append((p, *bad))

    for p, line, col, desc in broken:
        rel = p.relative_to(root)
        print(f"{rel}:{line}:{col}: {desc}")
        try:
            src = decode(p.read_bytes()).splitlines()
            if 0 < line <= len(src):
                print(f"    {src[line - 1].strip()[:160]}")
        except OSError:
            pass

    print(f"\nпроверено файлов: {len(files)}, с ошибками: {len(broken)}")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
