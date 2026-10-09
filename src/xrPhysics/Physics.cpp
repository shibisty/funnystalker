#include "StdAfx.h"

#include <limits>

#include "Physics.h"

// net743 (P9.4d): ODE удалён - здесь только параметры физики (шаг, пределы скорости, тяжесть, границы мира).
// Столкновения ODE (NearCallback, CollideStatic, контакты, эффекторы), работа с телами ODE (BodyCutForce,
// FixBody, E_NL...) - удалены

const float default_w_limit = 9.8174770f; //(M_PI/16.f/(fixed_step=0.02f));
const float default_l_limit = 150.f; //(3.f/fixed_step=0.02f);
const float default_l_scale = 1.01f;
const float default_w_scale = 1.01f;
const float default_k_l = 0.0002f; // square resistance !!
const float default_k_w = 0.05f;

extern const u16 max_joint_allowed_for_exeact_integration = 30;

// base	params
const float base_fixed_step = 0.02f;
const float base_erp = 0.54545456f;
const float base_cfm = 1.1363636e-006f;
// base params
float fixed_step = 0.01f;
float world_cfm = CFM(SPRING_S(base_cfm, base_erp, base_fixed_step), DAMPING(base_cfm, base_erp));
float world_erp = ERP(SPRING_S(base_cfm, base_erp, base_fixed_step), DAMPING(base_cfm, base_erp));
float world_spring = 1.0f * SPRING(world_cfm, world_erp);
float world_damping = 1.0f * DAMPING(world_cfm, world_erp);

const float default_world_gravity = 2 * 9.81f;

/////////////////////////////////////////////////////

int phIterations = 18;
float phTimefactor = 1.f;
// float		phBreakCommonFactor										= 0.01f;
// float		phRigidBreakWeaponFactor								= 1.f;
Fbox phBoundaries = {1000.f, 1000.f, -1000.f, -1000.f};
// float		ph_tri_query_ex_aabb_rate								= 1.3f;
// int			ph_tri_clear_disable_count								= 10;
