# meshoptimizer в OpenXRay

* Источник: https://github.com/zeux/meshoptimizer, тег **v1.3** (`MESHOPTIMIZER_VERSION 1030`),
  коммит `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`. Лицензия MIT — `LICENSE.md`.
* Взято только `src/` (библиотека: `meshoptimizer.h` + `*.cpp`), без демо, gltfpack и js.
* Используется конвейером ресурсов B3 (`src/utils/xrAssets`, `doc/assets_plan.md`): прокси-геометрия
  (`meshopt_simplify`), позже — кластеры (`meshopt_buildMeshlets`, `meshopt_partitionClusters`).
* Обновление: заменить `src/` файлами нового тега, поправить версию здесь, собрать `xrAssets` и
  прогнать `xrTests` (`assets:*`).
