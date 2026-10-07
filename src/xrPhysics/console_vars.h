#pragma once

struct XRPHYSICS_API ph_console
{
    static BOOL g_bDebugDumpPhysicsStep; //= 0;
    static float ph_tri_query_ex_aabb_rate; //= 1.3f;
    static int ph_tri_clear_disable_count; //= 10;
    static float phBreakCommonFactor; //= 0.01f;
    static float phRigidBreakWeaponFactor; //= 1.f;
    static float ph_step_time; //=fixed_step;
    // net284 (P7): физика - Jolt по умолчанию (предметы, трупы, физобъекты, разлом, захват,
    // актёр и НПС). Ключ запуска -ph_ode - всё на ODE, как в оригинале (для сравнения); прежние
    // ph_backend, ph_objects_jolt, ph_ragdoll_jolt и ph_actor_smooth (net247) убраны.
    // net248 (P4.1): движение актёра - 1: капсула Jolt CharacterVirtual и правила Source,
    // 0 - персонаж ODE, как было. Числа ниже - правила Source (ph::MoveParams), на лету.
    static int ph_actor_move;
    static int ph_npc_move; // net279: НПС на Jolt CharacterVirtual (TryPosition и шаги под физикой)
    static float ph_mv_accel; // разгон на земле, 1/с (sv_accelerate)
    static float ph_mv_friction; // трение, 1/с (sv_friction)
    static float ph_mv_stopspeed; // м/с (sv_stopspeed)
    static float ph_mv_airaccel; // разгон в воздухе (sv_airaccelerate)
    static float ph_mv_aircap; // потолок проекции в воздухе, м/с
    static float ph_mv_step; // ступенька, м
    static float ph_mv_slope; // net283: предел наклона земли, градусы (у Source 45.6)
    static float ph_rd_friction; // net289: трение рэгдолла Jolt о статику - доля трения материалов
    static float ph_knock_speed; // net291: сбит с ног - скорость удара на массу, м/с (0 - никогда)
    static float ph_rd_drive; // net294: активный рэгдолл - сила моторов позы (0 - нет)
    static float ph_knock_drop; // net295: сбит с ног - от этой скорости роняет оружие, м/с (0 - никогда)
    static float ph_knock_jump; // net297: мутант в прыжке бьёт телом - доля импульса удара (0 - как было)
    static int ph_car_jolt; // net302: машины на Jolt (VehicleConstraint) - новые при спавне; 0 - ODE, как было
    static float ph_mv_stick; // прижатие к полу, м
    static float ph_mv_maxspeed; // предел по горизонтали, м/с
    static float ph_mv_smooth; // сглаживание камеры на ступеньке, с (0 - нет)
    static int ph_mv_grace; // шагов без трения после приземления
    static float ph_mv_water; // net249: замедление в воде и болоте (доля, 0 - нет)
    static int ph_mv_fake; // net662: невидимый пандус для актёра: 0 сквозь, 1 упор, 2 лицевая сторона, 3 изнанка, 4 упор над полом (net664)
    static float ph_mv_radius; // net656: радиус капсулы Jolt актёра, м (0 - из ph_box*_size)
    static int ph_car_wheel_fix; // net253: мягкость контакта колеса машины по задумке (1) или как было (0)
    static float ph_wind; // net373 (W3): ветер мира по лёгким телам Jolt - множитель (0 - выкл)
    static float ph_wind_mass; // net373: тела тяжелее, кг, ветер не двигает
    // net402 (T2): потоки решателя Jolt на xrJobs - 0: все потоки пула, 1: один (как было), N: не больше N;
    // пул - когда бодрствующих тел не меньше ph_jolt_mt_bodies (на малом шаге раздача задач дороже)
    static int ph_jolt_threads;
    static int ph_jolt_mt_bodies;
    static int ph_jolt_ab; // net403: замер - шаги, которым положен пул, по очереди на пуле и в один поток
};
