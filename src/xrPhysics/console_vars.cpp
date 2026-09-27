#include "StdAfx.h"
#include "console_vars.h"

#include "PhysicsCommon.h"

BOOL ph_console::g_bDebugDumpPhysicsStep = 0;
float ph_console::ph_tri_query_ex_aabb_rate = 1.3f;
int ph_console::ph_tri_clear_disable_count = 10;

float ph_console::phBreakCommonFactor = 0.01f;
float ph_console::phRigidBreakWeaponFactor = 1.f;

float ph_console::ph_step_time = fixed_step;
u32 ph_console::ph_backend = ph_console::backend_ode; // net244
int ph_console::ph_actor_smooth = 0; // net247, выключено в net247b: разгон до 10-14 м/с, см. roadmap
int ph_console::ph_actor_move = 1; // net248
float ph_console::ph_mv_accel = 5.5f;
float ph_console::ph_mv_friction = 5.2f;
float ph_console::ph_mv_stopspeed = 1.5f;
float ph_console::ph_mv_airaccel = 12.f;
float ph_console::ph_mv_aircap = 0.76f;
float ph_console::ph_mv_step = 0.45f;
float ph_console::ph_mv_stick = 0.35f;
float ph_console::ph_mv_maxspeed = 15.f;
float ph_console::ph_mv_smooth = 0.06f;
int ph_console::ph_mv_grace = 4;
float ph_console::ph_mv_water = 0.5f; // net249
int ph_console::ph_car_wheel_fix = 0; // net253
