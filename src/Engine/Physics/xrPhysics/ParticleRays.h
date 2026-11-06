#pragma once
// net409 (F3, doc/fx_plan.md): лучи частиц событий (капли крови, искры, сколы) по миру Jolt пачкой. Статика уровня
// (лицевая сторона) и подвижные тела, кроме персонажей. Пачку больше ph_particle_rays_parallel лучей бьют на xrJobs.
// Звать не во время шага физики (стадия particles - после него).
#include "Engine/Physics/xrPhysics/xrPhysics.h"
#include "Core/xrCore/_vector3d.h"

class IPhysicsShellHolder;

struct ph_particle_ray
{
    Fvector from;
    Fvector dir; // единичный
    float range;
};

struct ph_particle_hit
{
    Fvector point;
    Fvector normal;
    float distance;
    u32 triangle; // номер TRI в CDB уровня, u32(-1) - не статика
    u16 material; // материал игры (SGameMtl)
    bool hit;
    IPhysicsShellHolder* object; // тело объекта игры, nullptr - статика
};

inline constexpr u32 ph_particle_rays_parallel = 64;

// false - мира Jolt нет (ключ -ph_ode): вызывающий бьёт лучи сам
XRPHYSICS_API bool ph_particle_rays(const ph_particle_ray* rays, ph_particle_hit* hits, u32 count);
