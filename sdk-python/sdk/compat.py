"""Правки совместимости: набор ресурсов должен запускаться.

Это не пользовательские правки и не вкусовщина. Без них движок либо не
поднимает рендер (шейдеры Чистого неба: `half` в глобальных константах —
ошибка X3650), либо падает на переходе, либо не показывает HUD. Готовые файлы
лежат в `res/games/<часть>/fixes/` деревом от корня установки игры (net179:
раньше - `sdk-python/gamedata-presets`; вся геймдата репозитория теперь в
`res/`).

Порядок, ради которого модуль и появился: **базой считается рабочее
состояние**. При старте правки накладываются, и уже поверх них ведётся учёт
изменений. Кнопка «вернуть как было» возвращает к рабочему, а не к заводскому —
иначе один случайный клик лишает игру рендера, а починить нечем: SDK знал об
этой правке, но наложить её обратно не умел.

Заводское содержимое не теряется: при первой замене оно сохраняется рядом с
суффиксом `.stock` и больше не перезаписывается.
"""

from __future__ import annotations

import filecmp
import shutil
from pathlib import Path

from . import backups

# `_guess_mode` в projects.py даёт shoc/cs/cop, а каталоги пресетов названы
# soc/cs/cop. Разные имена одного и того же — сводим здесь, чтобы дальше по
# коду ходило одно.
_PRESET_DIR = {"shoc": "soc", "cs": "cs", "cop": "cop"}


def presets_root() -> Path:
    """`res/games` в корне репозитория (sdk-python/sdk/compat.py -> ../../../res/games)."""
    return Path(__file__).resolve().parent.parent.parent / "res" / "games"


def preset_files(mode: str) -> list[tuple[Path, str]]:
    """Пары (файл пресета, путь относительно корня установки игры)."""
    key = _PRESET_DIR.get(mode)
    if not key:
        return []
    fixes = presets_root() / key / "fixes"
    if not fixes.is_dir():
        return []
    out = []
    for path in sorted(fixes.rglob("*")):
        if path.is_file():
            out.append((path, str(path.relative_to(fixes)).replace("\\", "/")))
    return out


def outdated(project) -> list[str]:
    """Какие правки в этом наборе отсутствуют или отличаются от пресета."""
    root = Path(project.path)
    missing = []
    for source, relative in preset_files(project.mode):
        target = root / relative
        if not target.exists() or not filecmp.cmp(source, target, shallow=False):
            missing.append(relative)
    return missing


def apply(project) -> list[str]:
    """Накладывает правки и делает получившееся состояние базой.

    Возвращает список того, что действительно поменялось. Ничего не менялось —
    пустой список, и звать это при каждом старте дёшево: сравнение идёт по
    содержимому только для файлов пресета, а их сотни, не тысячи.
    """
    root = Path(project.path)
    changed = []

    for source, relative in preset_files(project.mode):
        target = root / relative
        if target.exists() and filecmp.cmp(source, target, shallow=False):
            continue

        # Заводское содержимое сохраняем один раз и больше не трогаем: второй
        # `.stock` поверх первого — это уже копия нашей правки.
        stock = target.with_name(target.name + ".stock")
        if target.exists() and not stock.exists():
            try:
                shutil.copy2(target, stock)
            except OSError:
                pass

        try:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
        except OSError:
            continue

        changed.append(relative)

    if changed:
        _rebase(root)

    return changed


def _rebase(root: Path) -> None:
    """Делает текущее (рабочее) содержимое базой для кнопки отката.

    Обычное правило модуля резервных копий — `.bak` пишется один раз и больше
    никогда. Здесь оно намеренно нарушено, и только для правок совместимости:
    их `.bak` обязан указывать на рабочее состояние, иначе откат ломает игру.
    Заводской вариант при этом остаётся в `.stock`.
    """
    for relative, _why in backups.COMPAT_EDITS:
        target = root / "gamedata" / relative
        if not target.exists():
            continue
        backup = backups.backup_of(target)
        try:
            if backup.exists():
                if backup.is_dir():
                    shutil.rmtree(backup)
                else:
                    backup.unlink()
            if target.is_dir():
                shutil.copytree(target, backup)
            else:
                shutil.copy2(target, backup)
        except OSError:
            continue
