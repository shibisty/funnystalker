#pragma once
// net231 (M1b.1): модуль скелета и анимации xrAnimation.
// Сюда уходит из рендера всё, что считает позу: кости, бленды, выборка ключей,
// загрузка скелетных данных .ogf. Рендер оставляет себе скиннинг, LOD, следы на
// теле и пик по треугольникам. План - doc/physics_plan.md §4.4.
// Пространство имён модуля - xray::anim.

#include "Engine/xrEngine/engine_api.h" // net1168 (F2): модуль внутри xrEngine
#define XRANIMATION_API ENGINE_API
