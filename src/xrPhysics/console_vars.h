#pragma once

struct XRPHYSICS_API ph_console
{
    static BOOL g_bDebugDumpPhysicsStep; //= 0;
    static float ph_tri_query_ex_aabb_rate; //= 1.3f;
    static int ph_tri_clear_disable_count; //= 10;
    static float phBreakCommonFactor; //= 0.01f;
    static float phRigidBreakWeaponFactor; //= 1.f;
    static float ph_step_time; //=fixed_step;
    // net244 (P2.3): бэкенд физики - применяется при создании мира физики (загрузка
    // уровня), не на лету. Ключ -ph_jolt включает jolt независимо от сохранённого.
    enum : u32
    {
        backend_ode = 0,
        backend_jolt = 1,
    };
    static u32 ph_backend;
    // net247: плавное движение актёра (как в Source): без обрыва скорости после полёта,
    // мягкий предел скорости по горизонтали, приземление без трения, подъём на ступеньку
    // до 0.4 м и прижатие к земле на спуске. 0 - как было.
    static int ph_actor_smooth;
    // net248 (P4.1): движение актёра - 1: капсула Jolt CharacterVirtual и правила Source
    // (мир Jolt со статикой создаётся и при ph_backend ode; включать до загрузки уровня),
    // 0 - персонаж ODE, как было. Числа ниже - правила Source (ph::MoveParams), на лету.
    static int ph_actor_move;
    static float ph_mv_accel; // разгон на земле, 1/с (sv_accelerate)
    static float ph_mv_friction; // трение, 1/с (sv_friction)
    static float ph_mv_stopspeed; // м/с (sv_stopspeed)
    static float ph_mv_airaccel; // разгон в воздухе (sv_airaccelerate)
    static float ph_mv_aircap; // потолок проекции в воздухе, м/с
    static float ph_mv_step; // ступенька, м
    static float ph_mv_stick; // прижатие к полу, м
    static float ph_mv_maxspeed; // предел по горизонтали, м/с
    static float ph_mv_smooth; // сглаживание камеры на ступеньке, с (0 - нет)
    static int ph_mv_grace; // шагов без трения после приземления
    static float ph_mv_water; // net249: замедление в воде и болоте (доля, 0 - нет)
    static int ph_car_wheel_fix; // net253: мягкость контакта колеса машины по задумке (1) или как было (0)
};
