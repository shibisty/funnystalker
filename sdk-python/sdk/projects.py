"""Наборы ресурсов и их sdk.ini.

Набор ресурсов — это папка установленной игры: рядом лежат fsgame.ltx,
gamedata и _appdata_. Open X-Ray умеет все три части, поэтому в корне может
лежать несколько таких папок, и SDK переключается между ними.

Настройки запуска движка живут не в коде и не в общем settings.ini, а в sdk.ini
внутри самого набора. Причина простая: они принадлежат ресурсам, а не
приложению. Уровень и координаты стартовой точки для Тени Чернобыля бессмысленны
в Зове Припяти, и наоборот.
"""

from __future__ import annotations

import configparser
from dataclasses import dataclass
from pathlib import Path

SDK_INI = "sdk.ini"

# Как отличить часть серии по разметке ресурсов. Тень Чернобыля — единственная,
# где каталог конфигов называется config, а не configs.
def _guess_mode(path: Path) -> str:
    if (path / "gamedata" / "config").is_dir():
        return "shoc"
    name = path.name.lower()
    if "clear" in name or "чист" in name:
        return "cs"
    return "cop"


DEFAULT_INI = """\
; Настройки запуска SDK для этого набора ресурсов.
; Файл принадлежит ресурсам, а не приложению: уровень и координаты имеют смысл
; только внутри своей части серии.

[engine]
; shoc | cs | cop — превращается в аргумент -shoc / -cs / -cop
mode = {mode}
; имя файла в gamedata/spawns без расширения; проверяется CALifeSpawnRegistry
spawn = {spawn}
; дополнительные аргументы. -i не даёт движку захватывать мышь глобально,
; ввод ему подаёт хост
extra_args = -i -nosplash
; true — сервер одиночной игры открывает сокет (порт 5445) для вторых
; клиентов: xrEngine.exe -{mode} -nosplash -start client(127.0.0.1)
listen = false

[view]
; размер рендера при старте: "Fit to panel" или "1280 x 720" и т.п.
; Зов Припяти тяжелее остальных частей, поэтому по умолчанию у него 720p
render_preset = {preset}

[start]
; куда перейти после загрузки. Пусто — оставить штатное начало сценария
level =
; "x, y, z". Пусто — актора не двигать
position =
; радианы
heading = 0.0
; для Тени Чернобыля глушит вступительный ролик и его сюжетный гейт
skip_intro = {skip_intro}
"""


@dataclass
class Project:
    name: str
    path: Path
    mode: str
    spawn: str
    extra_args: str
    level: str
    position: tuple[float, float, float] | None
    heading: float
    skip_intro: bool
    render_preset: str
    # Открыть сокет для вторых клиентов (шаг 7/10): "/listen" рядом с
    # "/single". Хост владеет NPC, второй xrEngine.exe видит их марионетками.
    listen: bool = False

    @property
    def gamedata(self) -> Path:
        return self.path / "gamedata"

    @property
    def saves_dir(self) -> Path:
        return self.path / "_appdata_" / "savedgames"

    @property
    def log_path(self) -> Path:
        """Свежий лог движка. Имя содержит имя пользователя Windows, поэтому
        ищем по маске, а не по фиксированной строке."""
        logs = self.path / "_appdata_" / "logs"
        found = sorted(logs.glob("openxray_*.log"), key=lambda p: p.stat().st_mtime, reverse=True)
        return found[0] if found else logs / "openxray.log"

    def engine_args(self) -> str:
        # -sdk всегда: это и есть SDK. Ключ ортогонален режиму игры и включает
        # то, чему в игре делать нечего — встроенную ImGui-панель и инструменты
        # редактирования.
        server = f"{self.spawn}/single/alife" + ("/listen" if self.listen else "")
        parts = [f"-{self.mode}", "-sdk", self.extra_args.strip(),
                 f"-start server({server}) client(localhost)"]
        return " ".join(p for p in parts if p)


def _write_default_ini(path: Path) -> None:
    mode = _guess_mode(path)
    spawns = path / "gamedata" / "spawns"
    names = sorted(p.stem for p in spawns.glob("*.spawn")) if spawns.is_dir() else []
    spawn = "all" if "all" in names else (names[0] if names else "all")
    text = DEFAULT_INI.format(mode=mode, spawn=spawn,
                              skip_intro="true" if mode == "shoc" else "false",
                              preset="1280 x 720" if mode == "cop" else "Fit to panel")
    (path / SDK_INI).write_text(text, encoding="utf-8")


def _read(path: Path) -> Project:
    ini = path / SDK_INI
    if not ini.exists():
        _write_default_ini(path)

    cfg = configparser.ConfigParser()
    cfg.read(ini, encoding="utf-8")

    def get(section: str, key: str, default: str = "") -> str:
        return cfg.get(section, key, fallback=default).strip()

    raw_pos = get("start", "position")
    position = None
    if raw_pos:
        try:
            parts = [float(v) for v in raw_pos.replace(";", ",").split(",")]
            if len(parts) == 3:
                position = (parts[0], parts[1], parts[2])
        except ValueError:
            position = None

    try:
        heading = float(get("start", "heading", "0") or 0.0)
    except ValueError:
        heading = 0.0

    return Project(
        name=path.name,
        path=path,
        mode=get("engine", "mode", _guess_mode(path)) or _guess_mode(path),
        spawn=get("engine", "spawn", "all") or "all",
        extra_args=get("engine", "extra_args", "-i -nosplash"),
        level=get("start", "level"),
        position=position,
        heading=heading,
        skip_intro=get("start", "skip_intro", "false").lower() in ("1", "true", "yes", "on"),
        render_preset=get("view", "render_preset", "Fit to panel") or "Fit to panel",
        listen=get("engine", "listen", "false").lower() in ("1", "true", "yes", "on"),
    )


def save_start(project: Project, level: str, position: tuple[float, float, float] | None,
               heading: float) -> None:
    """Записать стартовую точку обратно в sdk.ini набора.

    Правится текст на месте, а не переписывается configparser'ом: тот выбросил
    бы все комментарии, а они здесь и есть документация формата.
    """
    ini = project.path / SDK_INI
    if not ini.exists():
        _write_default_ini(project.path)

    lines = ini.read_text(encoding="utf-8").splitlines()
    pos_text = "" if position is None else ", ".join(f"{v:.3f}" for v in position)
    wanted = {"level": level, "position": pos_text, "heading": f"{heading:.4f}"}

    in_start = False
    for i, line in enumerate(lines):
        stripped = line.strip()
        if stripped.startswith("["):
            in_start = stripped.lower() == "[start]"
            continue
        if not in_start or "=" not in stripped or stripped.startswith(";"):
            continue
        key = stripped.split("=", 1)[0].strip().lower()
        if key in wanted:
            lines[i] = f"{key} = {wanted.pop(key)}"

    ini.write_text("\n".join(lines) + "\n", encoding="utf-8")

    project.level = level
    project.position = position
    project.heading = heading


def scan(root: Path) -> list[Project]:
    """Наборы ресурсов в корне, по алфавиту.

    Признак набора — наличие fsgame.ltx и каталога gamedata. Проверяются только
    папки первого уровня: рекурсивный обход тут неуместен, в каждой из них
    гигабайты файлов.
    """
    root = Path(root)
    if not root.is_dir():
        return []

    found = []
    for entry in sorted(root.iterdir(), key=lambda p: p.name.lower()):
        if not entry.is_dir():
            continue
        if (entry / "fsgame.ltx").exists() and (entry / "gamedata").is_dir():
            found.append(_read(entry))
    return found


def pick(projects: list[Project], remembered: str | None) -> Project | None:
    """Запомненный набор, иначе первый в папке."""
    if not projects:
        return None
    if remembered:
        for p in projects:
            if p.name == remembered:
                return p
    return projects[0]
