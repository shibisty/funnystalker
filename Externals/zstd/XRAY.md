# zstd в X-Ray (mm1)

Только распаковщик Zstandard, одним файлом: им `src/Core/xrCore/common/LibraryArchive.hpp` читает архивы библиотеки
мувимейкера `rawdata<N>.zstd` (`doc/formats/rawdata_archive.md`, план `doc/library_plan.md`).

| Файл | Откуда |
|---|---|
| `zstddeclib.c` | facebook/zstd `v1.5.7`, собран скриптом `build/single_file_libs/create_single_file_decoder.sh` |
| `zstd.h`, `zstd_errors.h` | `lib/zstd.h`, `lib/zstd_errors.h` того же тега |
| `LICENSE` | лицензия BSD из корня zstd (библиотека под двумя лицензиями, BSD или GPLv2; берём BSD) |

Правок нет. Сжатия, словарей и старых форматов в этом файле нет (`ZSTD_LEGACY_SUPPORT 0`), ассемблерные вставки
выключены (`ZSTD_DISABLE_ASM`), так что файл собирается любым компилятором C без настроек. В проект подключается
один исходник `zstddeclib.c` (сейчас - только в `xrTests`), заголовок - `#include "zstd/zstd.h"` от корня `Externals`.

Обновление: тот же скрипт на новом теге, три файла заменить, строку в `Externals/README.md` поправить.
