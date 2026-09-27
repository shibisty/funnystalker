#pragma once
// net231 (M1b.1): модуль скелета и анимации xrAnimation.
// Сюда уходит из рендера всё, что считает позу: кости, бленды, выборка ключей,
// загрузка скелетных данных .ogf. Рендер оставляет себе скиннинг, LOD, следы на
// теле и пик по треугольникам. План - doc/physics_plan.md §4.4.
// Пространство имён модуля - xray::anim.

#ifdef XRAY_STATIC_BUILD
#   define XRANIMATION_API
#else
#   ifdef XRANIMATION_EXPORTS
#       define XRANIMATION_API XR_EXPORT
#   else
#       define XRANIMATION_API XR_IMPORT
#   endif
#endif
