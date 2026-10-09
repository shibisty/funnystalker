# Ресурсы репозитория

net179: вся геймдата, которую хранит репозиторий, — здесь.

* `gamedata/` — слой движка (от OpenXRay): меню, настройки, локализация,
  скрипты интерфейса. Ставится `install()` из CMake, `misc/windows/xrbinprep.cmd`
  связывает его с `bin/`.
* `games/<soc|cs|cop>/` — правки поверх конкретной игры: `fixes/` — дерево от
  корня установки игры (накладывает SDK, `sdk-python/sdk/compat.py`),
  `defaults/` — `sdk.ini` и `_appdata_/user.ltx`. Подробно —
  `games/README.md`.
* `fsgame.ltx`, `openxray_plus.ltx` — файловая система и настройки движка.
