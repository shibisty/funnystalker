#include "StdAfx.h"

#include "PHDynamicData.h"
#include "Physics.h"
#include "ExtendedGeom.h"
#include "xrCDB/Intersect.hpp"
#include "tri-colliderknoopc/__aabb_tri.h"

#include "PHAICharacter.h"
#include "PHJoltWorld.h" // net278: замер движения НПС
#include "IPHCapture.h" // net282
#include "console_vars.h" // net279: ph_npc_move
#include "IPhysicsShellHolder.h" // net279
#include "jolt/SourceMove.h" // net279
#include "xrEngine/device.h"
#include <chrono>

extern int dTriListClass; // tri-colliderknoopc: геометрия статики уровня у ODE

// net279 (P4.2): состояние НПС на Jolt CharacterVirtual (как SActorJoltMove, без лестниц,
// воды, пандусов и камеры)
struct SAIJoltMove
{
    std::unique_ptr<ph::ICharacter> cv;
    ph::MoveState st;
    ph::MoveOutcome out;
    ph::CharacterResult r;
    bool active{}; // шаги под физикой идут по Jolt
    bool failed{};
    bool gravity{true}; // SetApplyGravity (у тела ODE она выключена, пока ведёт Jolt)
    u32 object_support{};
    Fvector body_target{};
    bool target_valid{};
    float ground_wish{2.f};
    float half{}; // половина цилиндра капсулы
};

#ifdef DEBUG

#include "debug_output.h"

#endif

CPHAICharacter::CPHAICharacter() { m_forced_physics_control = false; }
CPHAICharacter::~CPHAICharacter() { m_jolt.reset(); }
void CPHAICharacter::Create(dVector3 sizes)
{
    inherited::Create(sizes);

    m_forced_physics_control = false; //.
}
// net278: замер - шаг ODE с персонажем НПС под физикой (не TryPosition)
void CPHAICharacter::PhTune(dReal step)
{
    if (b_exist && BodyEnabled()) // net324
        ph_npc_census_phys_step(this);
    // net279: шаг на Jolt, если можно (прыжок монстра - на ODE)
    if (JoltWanted() && JoltEnsure())
    {
        if (!m_jolt->active)
            JoltEnter();
        JoltTune(step);
        return;
    }
    if (m_jolt && m_jolt->active)
        JoltLeave();
    if (m_no_ode) // net324: без тела ODE шага ODE нет
        return;
    inherited::PhTune(step);
}

bool CPHAICharacter::TryPosition(Fvector pos, bool exact_state)
{
    const auto t0 = std::chrono::steady_clock::now(); // net278
    m_in_try = true; // net287: SetPosition изнутри - не «позиция с сервера»
    const bool ret = TryPositionImpl(pos, exact_state);
    m_in_try = false;
    ph_npc_census_try(this, ret, m_try_substeps,
        u64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count()));
    return ret;
}

bool CPHAICharacter::TryPositionImpl(Fvector pos, bool exact_state)
{
    m_try_substeps = 0;
    if (!b_exist)
        return false;
    if (m_forced_physics_control || JumpState())
        return false; // b_was_on_object||b_on_object||
    if (JoltWanted() && JoltEnsure()) // net279
        return JoltTryPosition(pos);
    if (m_no_ode) // net324: капсула Jolt не создалась - пробы ODE нет
        return false;
    if (DoCollideObj())
        return false;
    Fvector current_pos;
    GetPosition(current_pos);
    Fvector cur_vel;
    GetVelocity(cur_vel);

    Fvector displace;
    displace.sub(pos, current_pos);
    float disp_mag = displace.magnitude();

    if (fis_zero(disp_mag) || fis_zero(Device.fTimeDelta))
        return true;
    const u32 max_steps = 15;
    const float fmax_steps = float(max_steps);
    float fsteps_num = 1.f;
    u32 steps_num = 1;
    float disp_pstep = FootRadius();
    float rest = 0.f;

    float parts = disp_mag / disp_pstep;
    fsteps_num = floor(parts);
    steps_num = iFloor(parts);
    if (steps_num > max_steps)
    {
        steps_num = max_steps;
        fsteps_num = fmax_steps;
        disp_pstep = disp_mag / fsteps_num;
    }
    rest = disp_mag - fsteps_num * disp_pstep;
    m_try_substeps = steps_num + 1; // net278

    Fvector vel;
    vel.mul(displace, disp_pstep / fixed_step / disp_mag);
    bool ret = true;
    int save_gm = dBodyGetGravityMode(m_body);
    dBodySetGravityMode(m_body, 0);
    for (u32 i = 0; steps_num > i; ++i)
    {
        SetVelocity(vel);
        Enable();
        if (!step_single(fixed_step))
        {
            SetVelocity(cur_vel);
            ret = false;
            break;
        }
    }

    vel.mul(displace, rest / fixed_step / disp_mag);
    SetVelocity(vel);
    Enable();
    ret = step_single(fixed_step);

    dBodySetGravityMode(m_body, save_gm);
    SetVelocity(cur_vel);
    Fvector pos_new;
    GetPosition(pos_new);

#if 0
	Fvector	dif;dif .sub( pos, pos_new );
	float	dif_m = dif.magnitude();
	if(ret&&dif_m>EPS_L)
	{
		Msg("dif vec %f,%f,%f \n",dif.x,dif.y,dif.z);
		Msg("dif mag %f \n",dif_m);
	}
#endif

    SetPosition(pos_new);
    m_last_move.sub(pos_new, current_pos).mul(1.f / Device.fTimeDelta);
    m_body_interpolation.UpdatePositions();
    m_body_interpolation.UpdatePositions();
    if (ret)
        Disable();
    m_collision_damage_info.m_contact_velocity = 0.f;
    return ret;
}
/*
void CPHAICharacter::		SetPosition	(const Fvector &pos)
{
    //m_vDesiredPosition.set(pos);
    inherited::SetPosition(pos);

}
*/
/*
void CPHAICharacter::BringToDesired(float time,float velocity,float force)
{
    Fvector pos,move;
    GetPosition(pos);

    move.sub(m_vDesiredPosition,pos);
    move.y=0.f;
    float dist=move.magnitude();

    float vel;
    if(dist>EPS_L*100.f)
    {
        vel=dist/time;
        move.mul(1.f/dist);
    }
    else if(dist>EPS_L*10.f)
    {
        vel=dist*dist*dist;
        move.mul(1.f/dist);
    }
    else
    {
        vel=0.f;
        move.set(0,0,0);
    }

    if(vel>velocity)//&&velocity>EPS_L
        vel=velocity;

    if(velocity<EPS_L/fixed_step)
    {
        vel=0.f;
        move.set(0,0,0);
    }

    SetMaximumVelocity(vel);

    SetAcceleration(move);
}

*/

void CPHAICharacter::Jump(const Fvector& jump_velocity)
{
    ph_npc_census_jump(); // net278
    b_jump = true;
    m_jump_accel.set(jump_velocity);
}
void CPHAICharacter::ValidateWalkOn()
{
    // if(b_on_object)
    //	ValidateWalkOnObject();
    // else
    //	 b_clamb_jump=true;
    inherited::ValidateWalkOn();
}
void CPHAICharacter::InitContact(dContact* c, bool& do_collide, u16 material_idx_1, u16 material_idx_2)
{
    // net279: НПС на Jolt держит капсула Jolt - контакт ODE со статикой уровня без отклика
    if (m_jolt && m_jolt->active &&
        (dGeomGetClass(c->geom.g1) == dTriListClass || dGeomGetClass(c->geom.g2) == dTriListClass))
    {
        do_collide = false;
        return;
    }
    SGameMtl* material_1 = GMLib.GetMaterialByIdx(material_idx_1);
    SGameMtl* material_2 = GMLib.GetMaterialByIdx(material_idx_2);
    if ((material_1 && material_1->Flags.test(SGameMtl::flActorObstacle)) ||
        (material_2 && material_2->Flags.test(SGameMtl::flActorObstacle)))
        do_collide = true;
    inherited::InitContact(c, do_collide, material_idx_1, material_idx_2);
    if (is_control || b_lose_control || b_jumping)
        c->surface.mu = 0.00f;
    dxGeomUserData* D1 = retrieveGeomUserData(c->geom.g1);
    dxGeomUserData* D2 = retrieveGeomUserData(c->geom.g2);
    if (D1 && D2 && D1->ph_object && D2->ph_object && D1->ph_object->CastType() == tpCharacter &&
        D2->ph_object->CastType() == tpCharacter)
    {
        b_on_object = true;
        b_valide_wall_contact = false;
    }
#ifdef DEBUG
    if (debug_output().ph_dbg_draw_mask().test(phDbgNeverUseAiPhMove))
        do_collide = false;
#endif
}
/*
EEnvironment CPHAICharacter::CheckInvironment()
{

    return inherited::CheckInvironment();
}
*/
#ifdef DEBUG
void CPHAICharacter::OnRender()
{
    inherited::OnRender();
#if 0
	if(!b_exist) return;

	Fvector pos;
	GetDesiredPosition(pos);
	pos.y+=m_radius;


	Fvector scale;
	scale.set(0.35f,0.35f,0.35f);
	Fmatrix M;
	M.identity();
	M.scale(scale);
	M.c.set(pos);


	Level().debug_renderer().draw_ellipse(M, 0xffffffff);
#endif
}
#endif

// ============================================================================
// net279 (P4.2, doc/physics_plan.md §2.7): НПС на Jolt CharacterVirtual.
//
// Замер net278: ИИ ставит НПС в точку пути сам; физика - только рядом с объектами:
// TryPosition (проход тела ODE подшагами; неудача - касание другого подвижного объекта) и
// шаги под физикой (Calculate: ускорение к пути). После P3 предметы, трупы и двери - в Jolt,
// ODE их не видит. Теперь оба пути - капсула Jolt (как у актёра, net248):
// * TryPosition - один ход капсулы на смещение (скольжение, ступенька, прижатие к полу);
//   неудача - как у ODE: коснулся подвижного тела или персонажа (не статики);
// * шаг под физикой - правила Source (ph::move_begin) к скорости пути, капсула Jolt, телу ODE
//   - скорость, которая за шаг приводит его туда же; толчок ODE (персонажи ODE) - поправка.
// Прыжок монстра (b_jump / b_jumping): net281 - тоже Jolt (скорость прыжка, полёт по правилам
// воздуха, приземление - конец прыжка); в net279-280 был персонаж ODE.
// ============================================================================

namespace
{
bool jolt_npc_filter(ph::CharacterContactInfo& contact, void* ctx)
{
    const u16 material = contact.material;
    const u64 user = contact.user;
    if (user) // тело (предмет Jolt, капсула персонажа) - упор; net282: кроме схваченного
    {
        const ph::GeomData* data = reinterpret_cast<ph::GeomData*>(uintptr_t(user));
        // net397: труп (рэгдолл) низко - насквозь, как у актёра: ИИ ведёт путь сквозь трупы
        if (data->ragdoll && contact.height < ph::walk_through_height)
        {
            contact.walk_through = true;
            return false;
        }
        return !ph_captured_by(static_cast<CPHAICharacter*>(ctx)->PhysicsRefObject(), data->ph_ref_object);
    }
    if (material >= GMLib.CountMaterial())
        return true;
    const SGameMtl* m = GMLib.GetMaterialByIdx(material);
    return !m->Flags.test(SGameMtl::flPassable); // кусты, вода - сквозь
}

ph::MoveParams jolt_npc_params()
{
    ph::MoveParams p;
    p.accelerate = ph_console::ph_mv_accel;
    p.friction = ph_console::ph_mv_friction;
    p.stop_speed = ph_console::ph_mv_stopspeed;
    p.air_accelerate = ph_console::ph_mv_airaccel;
    p.air_cap = ph_console::ph_mv_aircap;
    p.step_up = ph_console::ph_mv_step;
    p.stick_down = ph_console::ph_mv_stick;
    p.max_speed = 40.f; // НПС: скорость задаёт ИИ (кабан, собаки быстрее актёра)
    p.max_slope_cos = std::cos(std::clamp(ph_console::ph_mv_slope, 30.f, 75.f) * PI / 180.f); // net283
    p.landing_grace = unsigned(std::max(ph_console::ph_mv_grace, 0));
    p.gravity = ph_world ? ph_world->Gravity() : 19.62f;
    return p;
}
} // namespace

bool CPHAICharacter::JoltWanted()
{
    if (!b_exist || (!ph_console::ph_npc_move && !m_no_ode)) // net324: без тела ODE - только Jolt
        return false;
    if (m_jolt && m_jolt->failed)
        return false;
    return ph_jolt_world() != nullptr;
}

bool CPHAICharacter::JoltEnsure()
{
    if (!m_jolt)
        m_jolt = std::make_unique<SAIJoltMove>();
    if (m_jolt->cv)
        return true;
    CPHJoltWorld* world = ph_jolt_world();
    ph::CharacterDesc d;
    d.radius = m_radius;
    d.half_height = std::max((m_cyl_hight - ph::character_top_cut(m_radius)) * 0.5f, 0.01f);
    m_jolt->half = d.half_height;
    const Fvector body = BodyPosition();
    d.position.set(body.x, body.y - m_radius, body.z);
    d.mass = m_mass;
    d.ignore = world->ProxyBody(this);
    d.max_slope_cos = jolt_npc_params().max_slope_cos; // net283
    m_jolt->cv = world->World().create_character(d);
    if (!m_jolt->cv)
    {
        m_jolt->failed = true;
        Msg("! [ph] npc jolt move: CharacterVirtual not created - [%s] stays on ODE",
            PhysicsRefObject() ? PhysicsRefObject()->ObjectName() : "?");
        return false;
    }
    m_jolt->cv->set_filter(&jolt_npc_filter, this);
    m_jolt->gravity = BodyGravity(); // net324
    ph_npc_census_jolt_character();
    return true;
}

void CPHAICharacter::JoltEnter()
{
    SAIJoltMove& j = *m_jolt;
    const Fvector body = BodyPosition();
    j.cv->set_position(Fvector().set(body.x, body.y - m_radius, body.z));
    j.st = ph::MoveState{};
    j.st.velocity.set(BodyVel()); // net324
    j.st.on_ground = !b_lose_control && b_valide_ground_contact;
    if (j.st.on_ground)
    {
        j.st.velocity.y = 0.f;
        j.st.ground_normal.set(cast_fv(m_ground_contact_normal));
    }
    j.target_valid = false;
    j.object_support = 0;
    j.active = true;
    b_external_impulse = false;
    m_ext_impuls_stop_step = u64(-1);
    SetBodyGravity(false); // net324
    // net306: статика уровня в ODE для НПС на Jolt - не нужна (материалы и брызги - Sense);
    // net308: и всё остальное в ODE (толкают друг друга прокси Jolt)
    OdeCollisionOff();
}

void CPHAICharacter::JoltLeave()
{
    SAIJoltMove& j = *m_jolt;
    j.active = false;
    j.target_valid = false;
    SetBodyGravity(j.gravity); // net324
    if (b_exist)
        SetBodyVel(j.st.velocity);
    b_lose_control = !j.st.on_ground;
    OdeCollisionOn(); // net306, net308
}

// TryPosition на Jolt. Как у ODE (step_single): статика уровня в проверке не участвует - путь
// ведёт ИИ по сетке, а точки анимаций (лечь на койку, сесть на ящик) бывают внутри статики;
// неудача - на пути подвижное тело или капсула персонажа. net280: в net279 здесь был ход
// CharacterVirtual со статикой - койка его не пускала, и сталкер, которому лежать, шёл на месте
bool CPHAICharacter::JoltTryPosition(const Fvector& pos)
{
    SAIJoltMove& j = *m_jolt;
    if (j.active) // шаги под физикой шли по Jolt - дальше ставит ИИ
        JoltLeave();
    Fvector current_pos;
    GetPosition(current_pos);
    Fvector displace;
    displace.sub(pos, current_pos);
    const float disp_mag = displace.magnitude();
    if (fis_zero(disp_mag) || fis_zero(Device.fTimeDelta))
        return true;
    m_try_substeps = 1;
    CPHJoltWorld* world = ph_jolt_world();
    float radius, half_height;
    jolt_capsule(radius, half_height);
    const Fvector from{current_pos.x, current_pos.y + m_radius + half_height, current_pos.z};
    ph::IWorld::CastHit hit;
    bool blocked =
        world->World().cast_capsule_dynamic(from, displace, radius, half_height, world->ProxyBody(this), hit);
    // net282: схваченное (труп, который тащит монстр) - не препятствие
    if (blocked && hit.user &&
        ph_captured_by(PhysicsRefObject(), reinterpret_cast<ph::GeomData*>(uintptr_t(hit.user))->ph_ref_object))
        blocked = false;
    ph_npc_census_jolt_try(blocked);
    Fvector pos_new = pos;
    if (blocked) // как у ODE: остаётся там, где коснулся (с запасом 1 см)
    {
        const float f = std::max(hit.fraction - 0.01f / disp_mag, 0.f);
        pos_new.mad(current_pos, displace, f);
    }
    SetPosition(pos_new);
    m_last_move.sub(pos_new, current_pos).mul(1.f / Device.fTimeDelta);
    m_body_interpolation.UpdatePositions();
    m_body_interpolation.UpdatePositions();
    if (!blocked)
        Disable();
    m_collision_damage_info.m_contact_velocity = 0.f;
    return !blocked;
}

void CPHAICharacter::JoltTune(float step)
{
    SAIJoltMove& j = *m_jolt;
    CPHJoltWorld* world = ph_jolt_world();
    m_last_move.set(BodyPosition());
    b_air_contact_state = !is_contact;
    dVectorSetZero(m_control_force);
    if (b_non_interactive)
    {
        j.st.velocity.set(0.f, 0.f, 0.f);
        j.target_valid = false;
        SetBodyVel(Fvector().set(0.f, 0.f, 0.f)); // net324
        SetBodyForce(Fvector().set(0.f, 0.f, 0.f));
        return;
    }
    if (b_jump && !BodyEnabled()) // net281: прыжок будит, как у ODE
        Enable();
    if (!BodyEnabled())
    {
        j.target_valid = false;
        return;
    }
    ph_npc_census_jolt_step();
    j.cv->set_ignore(world->ProxyBody(this));
    if (!m_no_ode && dBodyGetData(m_body)) // net306: эффектор ODE (без статики ODE не появится) - отцепить
        dBodySetData(m_body, nullptr);
    {
        // net306: проходимое и вредное под капсулой, брызги - из чувств Jolt (у ODE - контакты со статикой)
        const Fvector b = BodyPosition();
        CPHJoltWorld::CharacterSense s;
        world->Sense(Fvector().set(b.x, b.y + 0.5f * m_cyl_hight - 0.05f, b.z), m_radius, 0.5f * m_cyl_hight + 0.05f,
            j.st.velocity, m_mass, WheelData(), s); // net324
        if (s.injurious != GAMEMTL_NONE_IDX)
            injuriousMaterialIDX = s.injurious;
        else if (s.passable != GAMEMTL_NONE_IDX && p_lastMaterialIDX)
            *p_lastMaterialIDX = s.passable;
    }

    // 1. тело ODE там, где его оставил прошлый шаг? Нет - толчок ODE (персонаж) или телепорт
    j.out = ph::MoveOutcome{};
    const Fvector body = BodyPosition();
    const Fvector feet{body.x, body.y - m_radius, body.z};
    ph::MoveParams p = jolt_npc_params();
    if (!j.gravity)
        p.gravity = 0.f;
    j.cv->set_max_slope(p.max_slope_cos); // net283
    if (!j.target_valid)
        j.cv->set_position(feet);
    else
    {
        Fvector delta;
        delta.sub(body, j.body_target);
        const float d = delta.magnitude();
        if (d > 1.f)
            j.cv->set_position(feet);
        else if (d > 1.0e-4f)
        {
            j.cv->set_position(feet);
            const Fvector n = Fvector().mul(delta, 1.f / d);
            ph::move_correct(j.st, delta);
            if (n.y > p.max_slope_cos) // снизу: стоит на персонаже ODE
            {
                j.object_support = 8;
                j.st.ground_normal = n;
            }
        }
    }

    // 2. правила Source: к скорости пути (Calculate: направление и максимальная скорость)
    is_control = m_acceleration.magnitude() > 0.1f;
    Fvector wish{m_acceleration.x, 0.f, m_acceleration.z};
    const float wl = wish.magnitude();
    ph::MoveInput in;
    if (wl > 1.0e-3f)
        in.wish_dir.mul(wish, 1.f / wl);
    const bool ground_before = j.st.on_ground || j.object_support > 0;
    if (ground_before)
    {
        in.wish_speed = m_max_velocity / phTimefactor;
        if (wl > 1.0e-3f && in.wish_speed > 0.3f)
            j.ground_wish = in.wish_speed;
    }
    else
        in.wish_speed = j.ground_wish;
    in.wish_speed = std::min(in.wish_speed, p.max_speed);

    if (j.object_support > 0)
        j.st.on_ground = true;
    // net281: прыжок монстра - как у ODE (CPHSimpleCharacter::PhTune): скорость прыжка целиком
    if (b_jump)
    {
        j.st.velocity = m_jump_accel;
        j.st.on_ground = false;
        j.object_support = 0;
        b_jump = false;
        b_jumping = true;
        b_lose_control = true;
        b_depart_control = true;
        ph_npc_census_jolt_jump();
    }
    Fvector move = ph::move_begin(j.st, in, p, step, j.out);
    if (j.object_support > 0)
    {
        move.y -= 0.5f;
        --j.object_support;
    }

    // 3. капсула Jolt
    ph::CharacterMove mv;
    mv.dt = step;
    mv.velocity = move;
    mv.step_up = p.step_up;
    mv.stick_down = j.st.on_ground && !b_jumping ? p.stick_down : 0.f;
    j.cv->update(mv, j.r);
    ph_npc_census_static(this, 2, &j.r.position); // net287
    ph::move_end(j.st, j.r, p, j.out);
    const bool ground = j.st.on_ground || j.object_support > 0;

    // 4. состояние для игры
    if (j.out.landed)
        b_jumping = false;
    b_lose_control = !ground;
    b_lose_ground = !ground;
    is_contact = ground;
    b_valide_ground_contact = ground;
    if (ground)
        dVectorSet(m_ground_contact_normal, cast_fp(j.st.ground_normal));
    if (j.st.on_ground && j.r.ground == ph::GroundState::on_ground && p_lastMaterialIDX &&
        j.r.ground_material < GMLib.CountMaterial() &&
        !GMLib.GetMaterialByIdx(j.r.ground_material)->Flags.test(SGameMtl::flPassable))
        *p_lastMaterialIDX = j.r.ground_material;

    // 5. тело ODE - туда же за шаг; сила тяжести у него выключена
    const Fvector target{j.r.position.x, j.r.position.y + m_radius, j.r.position.z};
    j.body_target = target;
    j.target_valid = true;
    if (m_no_ode)
    {
        // net324: тела ODE нет - положение пишет сам шаг
        SetBodyPos(target);
        SetBodyVel(j.st.velocity);
        SetBodyForce(Fvector().set(0.f, 0.f, 0.f));
        return;
    }
    Fvector vel;
    vel.sub(target, body).mul(1.f / step);
    dBodySetGravityMode(m_body, 0);
    dBodySetForce(m_body, 0.f, 0.f, 0.f);
    dBodySetTorque(m_body, 0.f, 0.f, 0.f);
    dBodySetAngularVel(m_body, 0.f, 0.f, 0.f);
    dBodySetLinearVel(m_body, vel.x, vel.y, vel.z);
}

void CPHAICharacter::JoltDataUpdate()
{
    SAIJoltMove& j = *m_jolt;
    if (!BodyEnabled()) // net324
        return;
    was_contact = is_contact;
    was_control = is_control;
    b_was_side_contact = b_side_contact;
    b_side_contact = false;
    b_any_contacts = false;
    b_valide_wall_contact = false;
    b_was_on_object = b_on_object;
    b_on_object = false;
    b_death_pos = false;
    m_contact_count = 0;
    m_friction_factor = 1.f;
    b_collision_restrictor_touch = false;
    b_foot_mtl_check = true;
    b_depart_control = false;
    BodyResetRotation(); // net324
    // для читающих скорость тела (ИИ, сеть, анимация) - скорость движения, а не шаг к цели
    SetBodyVel(j.st.velocity);
    const Fvector pos = BodyPos();
    m_last_move.sub(pos, m_last_move);
    m_last_move.mul(1.f / fixed_step);
    dVectorSet(m_safe_position, cast_fp(pos));
    dVectorSet(m_safe_velocity, cast_fp(j.st.velocity));
    // покой: ИИ не ведёт и стоит на земле - персонаж засыпает, как у ODE
    if (!is_control && j.st.on_ground && j.st.velocity.square_magnitude() < 0.01f)
        Disable();
    if (PhOutOfBoundaries(pos))
        Disable();
    m_body_interpolation.UpdatePositions();
}

void CPHAICharacter::PhDataUpdate(dReal step)
{
    if (m_jolt && m_jolt->active)
    {
        JoltDataUpdate();
        return;
    }
    inherited::PhDataUpdate(step);
}

EEnvironment CPHAICharacter::CheckInvironment()
{
    if (m_jolt && m_jolt->active)
        return b_lose_control ? peInAir : peOnGround;
    return inherited::CheckInvironment();
}

void CPHAICharacter::SetPosition(const Fvector& pos)
{
    inherited::SetPosition(pos);
    if (m_jolt && m_jolt->cv && b_exist)
    {
        m_jolt->cv->set_position(pos);
        m_jolt->target_valid = false;
    }
    if (!m_in_try && b_exist)
        ph_npc_census_static(this, 1, nullptr); // net287
}

void CPHAICharacter::SetVelocity(Fvector vel)
{
    inherited::SetVelocity(vel);
    if (m_jolt && m_jolt->active)
    {
        const float mag = vel.magnitude();
        if (mag > default_l_limit)
            vel.mul(default_l_limit / mag);
        m_jolt->st.velocity = vel;
        if (vel.y > 0.5f)
        {
            m_jolt->st.on_ground = false;
            m_jolt->object_support = 0;
        }
    }
}

void CPHAICharacter::ApplyImpulse(const Fvector& dir, const dReal P)
{
    if (!(m_jolt && m_jolt->active))
    {
        inherited::ApplyImpulse(dir, P);
        return;
    }
    if (!b_exist)
        return;
    Fvector dv = Fvector().mul(dir, P / std::max(m_mass, 1.f));
    const float mag = dv.magnitude();
    if (mag > 15.f)
        dv.mul(15.f / mag);
    m_jolt->st.velocity.add(dv);
    if (dv.y > 0.5f)
    {
        m_jolt->st.on_ground = false;
        m_jolt->object_support = 0;
    }
    Enable();
}

void CPHAICharacter::ApplyForce(float x, float y, float z)
{
    if (!(m_jolt && m_jolt->active))
    {
        inherited::ApplyForce(x, y, z);
        return;
    }
    if (!b_exist)
        return;
    const float k = fixed_step / std::max(m_mass, 1.f);
    m_jolt->st.velocity.add(Fvector().set(x * k, y * k, z * k));
    Enable();
}

void CPHAICharacter::SetApplyGravity(BOOL flag)
{
    if (m_jolt)
        m_jolt->gravity = !!flag;
    inherited::SetApplyGravity(flag);
    if (m_jolt && m_jolt->active && b_exist) // тело ведёт Jolt; гравитация вернётся при выходе
        SetBodyGravity(false); // net324
}

void CPHAICharacter::Destroy(void)
{
    if (m_jolt)
    {
        m_jolt->cv.reset();
        m_jolt->active = false;
        m_jolt->target_valid = false;
    }
    inherited::Destroy();
}

void CPHAICharacter::OnJoltWorldDestroy()
{
    if (!m_jolt)
        return;
    if (m_jolt->active && b_exist)
        JoltLeave();
    m_jolt->cv.reset();
    m_jolt->active = false;
}
