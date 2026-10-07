#include "StdAfx.h"
#include "console_vars.h"

#include "PhysicsCommon.h"

BOOL ph_console::g_bDebugDumpPhysicsStep = 0;
float ph_console::ph_tri_query_ex_aabb_rate = 1.3f;
int ph_console::ph_tri_clear_disable_count = 10;

float ph_console::phBreakCommonFactor = 0.01f;
float ph_console::phRigidBreakWeaponFactor = 1.f;

float ph_console::ph_step_time = fixed_step;
int ph_console::ph_actor_move = 1; // net248
int ph_console::ph_npc_move = 1; // net279
float ph_console::ph_mv_accel = 5.5f;
float ph_console::ph_mv_friction = 5.2f;
float ph_console::ph_mv_stopspeed = 1.5f;
float ph_console::ph_mv_airaccel = 12.f;
float ph_console::ph_mv_aircap = 0.76f;
float ph_console::ph_mv_step = 0.45f;
float ph_console::ph_mv_slope = 55.f; // net283
float ph_console::ph_rd_friction = 0.3f; // net289
float ph_console::ph_knock_speed = 2.f; // net291
float ph_console::ph_rd_drive = 1.f; // net294
float ph_console::ph_knock_drop = 4.f; // net295
float ph_console::ph_knock_jump = 1.f; // net297
int ph_console::ph_car_jolt = 1; // net302
float ph_console::ph_wind = 1.f; // net373
float ph_console::ph_wind_mass = 40.f; // net373
int ph_console::ph_jolt_threads = 0; // net402
int ph_console::ph_jolt_mt_bodies = 48; // net402; net405: по стенду net404 - 4 потока быстрее одного с ~48 тел
int ph_console::ph_jolt_ab = 0; // net403
float ph_console::ph_mv_stick = 0.35f;
float ph_console::ph_mv_maxspeed = 15.f;
float ph_console::ph_mv_smooth = 0.06f;
int ph_console::ph_mv_grace = 4;
float ph_console::ph_mv_water = 0.5f; // net249
float ph_console::ph_mv_radius = 0.3f; // net656
int ph_console::ph_mv_fake = 4; // net662, net664
int ph_console::ph_car_wheel_fix = 0; // net253
