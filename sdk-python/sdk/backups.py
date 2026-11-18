"""Правки файлов набора ресурсов — с возможностью вернуть как было.

Правило одно и оно жёсткое: перед первой записью в любой файл gamedata рядом
кладётся `.bak` с исходным содержимым, и он больше никогда не перезаписывается.
Второй `.bak` поверх первого — это уже не резервная копия, а копия нашей же
правки, и именно так обычно теряют оригинал.

Отсюда же и кнопка «вернуть к исходному»: восстановление — это копирование
`.bak` обратно, а сам `.bak` остаётся на месте, чтобы вернуть можно было
сколько угодно раз.

Часть файлов мы правили до появления этого модуля и сохраняли рядом `.orig`
(и каталог `r3.orig` в Чистом небе). `adopt_orig` подхватывает их как `.bak`,
чтобы кнопка работала и для них.
"""

from __future__ import annotations

import shutil
from pathlib import Path


def backup_of(path) -> Path:
    """`config/creatures/game_relations.ltx` -> `...ltx.bak`.

    Суффикс добавляется, а не заменяется: `.ltx.bak` нельзя спутать с файлом
    игры, а `.bak` вместо `.ltx` — можно.
    """
    path = Path(path)
    return path.with_name(path.name + ".bak")


def has_backup(path) -> bool:
    return backup_of(path).exists()


def ensure_backup(path) -> bool:
    """Кладёт `.bak`, если его ещё нет. True — если копия существует."""
    path = Path(path)
    backup = backup_of(path)
    if backup.exists():
        return True
    if not path.exists():
        return False
    try:
        shutil.copy2(path, backup)
    except OSError:
        return False
    return True


def adopt_orig(path) -> bool:
    """Подхватывает старый `.orig` как `.bak`. Работает и для каталогов."""
    path = Path(path)
    backup = backup_of(path)
    orig = path.with_name(path.name + ".orig")
    if backup.exists() or not orig.exists():
        return backup.exists()
    try:
        if orig.is_dir():
            shutil.copytree(orig, backup)
        else:
            shutil.copy2(orig, backup)
    except OSError:
        return False
    return True


# Кого известить о записи в gamedata: кеш данных вкладок сверяется сразу, а не
# при следующей смене окна (см. loading.Store.recheck_soon).
on_write: list = []


def _written() -> None:
    for hook in on_write:
        try:
            hook()
        except Exception:  # noqa: BLE001 - запись уже состоялась, извещение её не отменяет
            pass


def write_text(path, text: str, encoding: str = "cp1251") -> bool:
    """Запись в файл gamedata. Без резервной копии не пишем вовсе."""
    path = Path(path)
    if path.exists() and not ensure_backup(path):
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    try:
        path.write_text(text, encoding=encoding, errors="replace", newline="\r\n")
    except OSError:
        return False
    _written()
    return True


def revert(path) -> bool:
    """Возвращает файл к содержимому `.bak`. Сам `.bak` остаётся."""
    path = Path(path)
    backup = backup_of(path)
    if not backup.exists():
        return False
    try:
        if backup.is_dir():
            if path.exists():
                shutil.rmtree(path)
            shutil.copytree(backup, path)
        else:
            shutil.copy2(backup, path)
    except OSError:
        return False
    return True


# Файлы набора ресурсов, которые правит сам SDK — ради совместимости движка, а
# не по просьбе пользователя. Список ведётся руками намеренно: искать по всему
# gamedata файлы с соседним `.bak` нельзя, в Тени Чернобыля такие лежат ещё в
# `anims` и к нам отношения не имеют.
COMPAT_EDITS: tuple[tuple[str, str], ...] = (
    ("config/ui/maingame.xml", "widescreen HUD: the <main> node"),
    ("configs/ui/maingame.xml", "widescreen HUD: the <main> node"),
    ("scripts/task_manager.script", "u32 sentinel for a cleared task target"),
    ("shaders/r3", "Clear Sky: a shader set the engine can compile"),
    ("config/creatures/game_relations.ltx", "faction relations"),
    ("configs/creatures/game_relations.ltx", "faction relations"),
)


def compat_edits(gamedata) -> list[Path]:
    """Те из наших правок, которые в этом наборе ресурсов действительно есть."""
    root = Path(gamedata)
    found = []
    for relative, _why in COMPAT_EDITS:
        path = root / relative
        if path.exists():
            found.append(path)
    return found
