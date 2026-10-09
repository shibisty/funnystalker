# ozz-animation в OpenXRay

Версия 0.16.0 (https://github.com/guillaumeblanc/ozz-animation, тег `0.16.0`), лицензия MIT
(`LICENSE.md`). Взята часть дерева без изменений: `include/ozz/base`,
`include/ozz/animation/{runtime,offline}`, `src/base`, `src/animation/{runtime,offline}`
(без `fbx`, `gltf`, `tools`, примеров и тестов ozz).

Сборка: `Externals/ozz-proj` (`ozz.vcxproj` для engine.sln, `CMakeLists.txt`, цель `xrOzz`).
Использует только `src/xrAnimation` (net234, doc/physics_plan.md §4.5).

Обновление: заменить эти каталоги из нового тега целиком и пересобрать тест
`skeleton: ozz sampling matches x-ray` (xrTests).
