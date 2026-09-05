"""Статические проверки, которые дешевле сделать до запуска, чем поймать в окне.

Каждая появилась после реальной ошибки, а не из общих соображений:

* разбор файлов          — опечатка валит приложение при импорте, а не при клике;
* недостижимый код       — `return` посреди start_engine оставил движок без
                           таймера кадров, и окно молча белело;
* свойства со скобками   — `camera_attached()` возвращает функцию, а она всегда
                           истинна, так что ветка уходит не туда без ошибки...
                           до первого вызова, где TypeError валит панель;
* методы, которых нет    — панель зовёт `engine.npc_say`, а его в сборке ещё нет;
* переводы               — tr() без ключа выводит английскую строку в русском UI;
* чтение до присваивания — `self.console` использован на четыре строки раньше,
                           чем создан, и окно не открывается вовсе.

Запуск: python selfcheck.py
"""

from __future__ import annotations

import ast
import importlib.util
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SKIP = {"venv", "_to_delete", "__pycache__"}


def sources() -> list[Path]:
    return [p for p in ROOT.rglob("*.py")
            if not SKIP & set(p.relative_to(ROOT).parts) and p.name != "selfcheck.py"]


def engine_api() -> tuple[set[str], set[str]]:
    """(свойства, методы) класса Engine."""
    tree = ast.parse((ROOT / "xray_sdk.py").read_text(encoding="utf-8"))
    for node in tree.body:
        if isinstance(node, ast.ClassDef) and node.name == "Engine":
            props, methods = set(), set()
            for item in node.body:
                if not isinstance(item, ast.FunctionDef):
                    continue
                decorated = any(getattr(d, "id", "") == "property" for d in item.decorator_list)
                (props if decorated else methods).add(item.name)
            return props, methods
    return set(), set()


def check_parse(problems: list[str]) -> None:
    for path in sources():
        try:
            ast.parse(path.read_text(encoding="utf-8"))
        except SyntaxError as error:
            problems.append(f"{path.name}:{error.lineno}: не разбирается — {error.msg}")


def check_unreachable(problems: list[str]) -> None:
    for path in sources():
        tree = ast.parse(path.read_text(encoding="utf-8"))
        for node in ast.walk(tree):
            body = getattr(node, "body", None)
            if not isinstance(body, list):
                continue
            for statement in body[:-1]:
                if isinstance(statement, (ast.Return, ast.Raise, ast.Continue, ast.Break)):
                    problems.append(
                        f"{path.name}:{statement.lineno}: код после выхода недостижим")


def check_engine_calls(problems: list[str]) -> None:
    props, methods = engine_api()
    if not props and not methods:
        problems.append("xray_sdk.py: класс Engine не найден, проверка пропущена")
        return

    for path in sources():
        src = path.read_text(encoding="utf-8")
        for name in props:
            for match in re.finditer(rf"\.{name}\s*\(", src):
                line = src[:match.start()].count("\n") + 1
                problems.append(f"{path.name}:{line}: {name} — свойство, скобки лишние")

        # Обращения вида engine.foo / self._engine.foo к тому, чего в Engine нет.
        for match in re.finditer(r"(?:self\._engine|self\.engine)\.(\w+)", src):
            name = match.group(1)
            if name in props or name in methods:
                continue
            line = src[:match.start()].count("\n") + 1
            problems.append(f"{path.name}:{line}: у Engine нет '{name}'")


def check_read_before_assign(problems: list[str]) -> None:
    """Чтение self.X раньше, чем X вообще где-либо присвоен.

    Ровно так ломается сборка окна: панель подключают к сигналу соседней,
    которую создадут строкой ниже.

    Правило узкое намеренно. Если поле присваивается ещё где-то в классе — в
    __init__ или в другом методе, — читать его раньше локального присваивания
    совершенно законно: на этом стоит весь приём «if self._loaded: return»,
    и первая версия проверки выдала полсотни ложных срабатываний именно на нём.
    Ошибка есть только тогда, когда ЕДИНСТВЕННОЕ присваивание в классе стоит в
    том же методе ниже по тексту.
    """
    for path in sources():
        tree = ast.parse(path.read_text(encoding="utf-8"))
        for cls in [n for n in ast.walk(tree) if isinstance(n, ast.ClassDef)]:
            writes: dict[str, list[tuple[int, ast.FunctionDef]]] = {}

            for method in [n for n in ast.walk(cls) if isinstance(n, ast.FunctionDef)]:
                for node in ast.walk(method):
                    targets = []
                    if isinstance(node, ast.Assign):
                        targets = node.targets
                    elif isinstance(node, (ast.AnnAssign, ast.AugAssign)):
                        targets = [node.target]
                    for target in targets:
                        if (isinstance(target, ast.Attribute)
                                and isinstance(target.value, ast.Name)
                                and target.value.id == "self"):
                            writes.setdefault(target.attr, []).append((target.lineno, method))

            for method in [n for n in ast.walk(cls) if isinstance(n, ast.FunctionDef)]:
                for node in ast.walk(method):
                    if not (isinstance(node, ast.Attribute)
                            and isinstance(node.value, ast.Name)
                            and node.value.id == "self"
                            and isinstance(node.ctx, ast.Load)):
                        continue

                    places = writes.get(node.attr)
                    if not places:
                        continue  # не поле, а метод или свойство
                    # Присваивается где-то ещё — значит к моменту чтения уже есть.
                    if any(owner is not method for _line, owner in places):
                        continue
                    if node.lineno < min(line for line, _ in places):
                        problems.append(
                            f"{path.name}:{node.lineno}: self.{node.attr} читается раньше, "
                            f"чем создаётся (строка {min(l for l, _ in places)})")


# Виджеты, у которых нет emit, и сигналы, у которых нет setText. Список
# короткий намеренно: он покрывает то, что мы реально путаем.
_WIDGETS = ("QLabel", "QLineEdit", "QPushButton", "QComboBox", "QPlainTextEdit",
            "QListWidget", "QTreeWidget", "QSlider", "QCheckBox", "QSpinBox",
            "QDoubleSpinBox", "QGroupBox", "QTabWidget", "QWidget")


def check_signal_vs_widget(problems: list[str]) -> None:
    """`self.status.emit(...)`, когда status — это QLabel, и наоборот.

    Ошибка живучая: в одной панели `status` объявлен как pyqtSignal, в соседней
    это подпись на форме, и код между ними переносится не глядя. Падает оно уже
    в работающей программе, при клике, — то есть ровно там, где дороже всего.
    """
    for path in sources():
        tree = ast.parse(path.read_text(encoding="utf-8"))
        for node in ast.walk(tree):
            if not isinstance(node, ast.ClassDef):
                continue

            kind: dict[str, str] = {}
            for sub in ast.walk(node):
                # self.x = QLabel()  ->  виджет
                if isinstance(sub, ast.Assign) and isinstance(sub.value, ast.Call):
                    func = sub.value.func
                    name = getattr(func, "id", None) or getattr(func, "attr", None)
                    for target in sub.targets:
                        if (isinstance(target, ast.Attribute)
                                and isinstance(target.value, ast.Name)
                                and target.value.id == "self"):
                            if name in _WIDGETS:
                                kind[target.attr] = "widget"
                            elif name == "pyqtSignal":
                                kind[target.attr] = "signal"
                        # x = pyqtSignal(str) прямо в теле класса
                        elif isinstance(target, ast.Name) and name == "pyqtSignal":
                            kind[target.id] = "signal"

            for sub in ast.walk(node):
                if not (isinstance(sub, ast.Call)
                        and isinstance(sub.func, ast.Attribute)
                        and isinstance(sub.func.value, ast.Attribute)
                        and isinstance(sub.func.value.value, ast.Name)
                        and sub.func.value.value.id == "self"):
                    continue
                attribute = sub.func.value.attr
                method = sub.func.attr
                what = kind.get(attribute)
                if what == "widget" and method == "emit":
                    problems.append(
                        f"{path.name}:{sub.lineno}: self.{attribute} — виджет, "
                        f"у него нет emit()")
                elif what == "signal" and method in ("setText", "setValue", "clear"):
                    problems.append(
                        f"{path.name}:{sub.lineno}: self.{attribute} — сигнал, "
                        f"у него нет {method}()")


def check_translations(problems: list[str]) -> None:
    spec = importlib.util.spec_from_file_location("i18n", ROOT / "sdk" / "i18n.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)

    for path in sources():
        src = path.read_text(encoding="utf-8")
        for match in re.finditer(r'tr\("([^"]+)"\)', src):
            if match.group(1) not in module._RU:
                line = src[:match.start()].count("\n") + 1
                problems.append(f"{path.name}:{line}: нет перевода — {match.group(1)!r}")


def main() -> int:
    problems: list[str] = []
    check_parse(problems)
    if problems:  # дальше идти бессмысленно: остальное разбирает те же файлы
        print("\n".join(problems))
        return 1

    for check in (check_unreachable, check_engine_calls,
                  check_read_before_assign, check_signal_vs_widget,
                  check_translations):
        check(problems)

    if problems:
        print("\n".join(sorted(set(problems))))
        print(f"\nнайдено: {len(set(problems))}")
        return 1

    print("чисто")
    return 0


if __name__ == "__main__":
    sys.exit(main())
