# Open X-Ray Launcher (PyQt5)

Лаунчер движка Open X-Ray в стиле S.T.A.L.K.E.R.: страница «КПК» с состоянием
установки и меню — **Одиночная игра**, **Продолжить**, **Настройки**, **Выход**.

## Запуск

```
venv\Scripts\python main.py
```

Сборка exe: `pyinstaller launcher.spec` → `dist/OpenXRay_Launcher/`.

## Что делают кнопки

- **Одиночная игра** — `xrEngine.exe -cop|-cs|-shoc [доп. аргументы]`, рабочая папка = папка игры
  (движок берёт `fsgame.ltx` оттуда). Открывается главное меню игры.
- **Продолжить** — то же + `-start server(<последний сейв>/single/alife/load) client(localhost)`.
  Сейв — самый свежий `.scop` (ЗП) / `.sav` (ЧН, ТЧ) в `$game_saves$` из `fsgame.ltx`.

## Настройки (`launcher_config.json` рядом с main.py / exe)

| ключ | что |
|---|---|
| `game_mode` | `cop` / `cs` / `shoc` |
| `game_dirs` | папка игры для каждой части (с `fsgame.ltx`) |
| `engine_path` | путь к `xrEngine.exe` (по умолчанию `..\bin\x64\Release`, затем `Mixed`) |
| `window_mode` | `keep` / `windowed` / `fullscreen` — пишет `rs_fullscreen` в `user.ltx` игры |
| `extra_args` | доп. аргументы движка, по умолчанию `-nosplash` |
| `close_on_start` | закрывать лаунчер после запуска |
| `language` | язык лаунчера: `ru` / `ua` / `eng` (`resources/locales/*.json`) |

## Структура

```
main.py            точка входа
config.py          настройки, fsgame.ltx / user.ltx, командная строка
theme.py           палитра Fusion + resources/style.qss
i18n.py            локализация лаунчера
ui/main_window.py  главное окно (КПК + меню)
ui/settings_window.py
ui/web_view.py     QWebEngineView с зумом Ctrl+колесо
resources/index.html, style.qss, locales/{ru,ua,eng}.json
```
