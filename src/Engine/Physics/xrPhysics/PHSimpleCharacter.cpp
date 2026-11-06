#include "StdAfx.h"

#include "PhysicsGeomData.h" // net743: было ExtendedGeom.h (ODE)
#include "Core/xrCore/cdb/Intersect.hpp"
#include "Engine/xrEngine/xr_object_list.h"
#include "aabb_tri.h" // net743: было в tri-colliderknoopc
#include "PHSimpleCharacter.h"
#include "PHJoltWorld.h" // net244


#include "params.h"
#include "MathUtils.h"

#include "IPhysicsShellHolder.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "DamageSource.h"
#include "PHCollideValidator.h"
#include "CalculateTriangle.h"


#include "Core/xrCore/Animation/Bone.hpp"
#include "Engine/xrEngine/xr_object.h"

const float LOSE_CONTROL_DISTANCE = 0.5f; // fly distance to lose control
const float CLAMB_DISTANCE = 0.5f;
//const float CLIMB_GETUP_HEIGHT = 0.3f;

float IC sgn(float v) { return v < 0.f ? -1.f : 1.f; }
bool test_sides(const Fvector& center, const Fvector& side_dir, const Fvector& fv_dir, const Fvector& box, int tri_id)
{
    Triangle tri;
    CalculateInitTriangle(
        inl_ph_world().ObjectSpace().GetStaticTris() + tri_id, tri, inl_ph_world().ObjectSpace().GetStaticVerts());
    Fvector* verts = inl_ph_world().ObjectSpace().GetStaticVerts();
    {
        float dist = cast_fv(tri.norm).dotproduct(center) - tri.dist;
        // if(dist<0.f)return false;
        //////////////////////////////////////////////tri norm
        float fvn = cast_fv(tri.norm).dotproduct(fv_dir);
        float sg_fvn = sgn(fvn);
        float sdn = cast_fv(tri.norm).dotproduct(side_dir);
        float sg_sdn = sgn(sdn);
        if (sg_fvn * fvn * box.z + sg_sdn * sdn * box.x + _abs(tri.norm[1]) * box.y > _abs(dist))
            return false;
    }
    {
        ///////////////////////////////////////////////side///////////////////////////////////////////////////////////////////////////////////////////////////
        float sdc = side_dir.dotproduct(center);
        float sd0 = cast_fv(tri.side0).dotproduct(side_dir);
        float sg_sd0 = sgn(sd0);
        float sd1 = cast_fv(tri.side1).dotproduct(side_dir);
        float sg_sd1 = sgn(sd1);
        float abs_sd0 = sg_sd0 * sd0;
        float abs_sd1 = sg_sd1 * sd1;

        float sd, abs_sd, sg_sd;
        u32 v;
        if (sg_sd0 == sg_sd1)
        {
            sd = -sd0 - sd1;
            abs_sd = abs_sd0 + abs_sd1;
            sg_sd = -sg_sd0;
            v = tri.T->verts[2];
        }
        else if (abs_sd0 > abs_sd1)
        {
            sd = sd0;
            abs_sd = abs_sd0;
            sg_sd = sg_sd0;
            v = tri.T->verts[0];
        }
        else
        {
            sd = sd1;
            abs_sd = abs_sd1;
            sg_sd = sg_sd1;
            v = tri.T->verts[1];
        }

        float vp = side_dir.dotproduct(verts[v]);
        float dist = vp - sdc;
        float sg_dist = sgn(dist);
        float abs_dist = sg_dist * dist;

        if (sg_dist != sg_sd)
        {
            if (abs_dist - abs_sd > box.x)
                return false;
        }
        else
        {
            if (abs_dist > box.x)
                return false;
        }
    }
    ////sides cross///////////////////////////////////////////////////////////////////////////////////////////////
    Fvector crses[3];
    crses[0].set(-tri.side0[2], 0, tri.side0[0]);
    crses[1].set(-tri.side1[2], 0, tri.side1[0]);
    const Fvector& v2 = verts[tri.T->verts[2]];
    const Fvector& v0 = verts[tri.T->verts[0]];
    crses[2].x = -(v0.z - v2.z);
    crses[2].y = 0.f;
    crses[2].z = v0.x - v2.x;
    for (u8 i = 0; 3 > i; ++i)
    {
        const Fvector& crs = crses[i];
        u32 sv = tri.T->verts[i % 3];
        u32 ov = tri.T->verts[(i + 2) % 3];

        float c_prg = crs.dotproduct(center);
        float sv_prg = crs.dotproduct(verts[sv]);
        float ov_prg = crs.dotproduct(verts[ov]);
        float dist = c_prg - sv_prg;
        float sg_dist = sgn(dist);
        if (sgn(ov_prg - c_prg) != sg_dist)
        {
            if (_abs(fv_dir.dotproduct(crs)) * box.z + _abs(side_dir.dotproduct(crs)) * box.x < sg_dist * dist)
                return false;
        }
    }
    return true;
}
////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////class//CPHSimpleCharacter////////////////////
CPHSimpleCharacter::CPHSimpleCharacter()
    : m_last_environment_update(Fvector().set(-FLT_MAX, -FLT_MAX, -FLT_MAX)), m_last_picked_material(GAMEMTL_NONE_IDX)
{
    m_object_contact_callback = NULL;

    m_acceleration.set(0, 0, 0);
    b_external_impulse = false;
    m_ext_impuls_stop_step = u64(-1);
    m_ext_imulse.set(0, 0, 0);
    m_phys_ref_object = NULL;
    b_on_object = false;
    b_was_on_object = false;
    m_friction_factor = 1.f;
    dVectorSetZero(m_control_force);
    dVectorSetZero(m_depart_position);
    is_contact = false;
    was_contact = false;
    is_control = false;
    was_control = false;
    b_depart = false;
    b_meet = false;
    b_lose_control = true;
    b_lose_ground = true;
    b_depart_control = false;
    b_jump = false;
    b_side_contact = false;
    b_was_side_contact = false;
    b_clamb_jump = false;
    b_any_contacts = false;
    b_valide_ground_contact = false;
    b_valide_wall_contact = false;
    b_jump = false;
    b_exist = false;
    m_mass = 70.f;
    m_max_velocity = 5.f;
    // m_update_time=0.f;
    b_meet_control = false;
    b_jumping = false;
    b_death_pos = false;
    jump_up_velocity = 6.f;
    m_air_control_factor = 0;
    // m_capture_joint=NULL;
    dVectorSetZero(m_safe_velocity);
    m_collision_damage_factor = 1.f;
    b_collision_restrictor_touch = false;
    b_foot_mtl_check = true;
    b_non_interactive = false;
}


// net324 (P8): данные «геометрии» персонажа без ODE - как dGeomCreateUserData
static dxGeomUserData* jdata_create(CPHObject* owner)
{
    dxGeomUserData* d = xr_new<dxGeomUserData>();
    d->pushing_neg = false;
    d->pushing_b_neg = false;
    d->b_static_colide = true;
    d->neg_tri = nullptr;
    d->b_neg_tri = nullptr;
    d->last_pos[0] = d->last_pos[1] = d->last_pos[2] = -dInfinity;
    d->last_pos[3] = 0.f;
    d->ph_object = owner;
    d->ph_ref_object = nullptr;
    d->material = 0;
    d->tri_material = 0;
    d->callback = nullptr;
    d->callback_data = nullptr;
    d->object_callbacks = nullptr;
    d->element_position = u16(-1);
    d->bone_id = u16(-1);
    d->last_aabb_size.set(0.f, 0.f, 0.f);
    d->last_aabb_pos.set(0.f, 0.f, 0.f);
    return d;
}

static void jdata_set_object_callback(dxGeomUserData* d, ObjectContactCallbackFun* callback)
{
    xr_delete(d->object_callbacks);
    if (callback)
        d->object_callbacks = xr_new<CObjectContactCallback>(callback);
}

dxGeomUserData* CPHSimpleCharacter::WheelData() const { return m_jdata; } // net742

// net324 (P8, §2.12 п. 5): при мире Jolt персонаж без тела ODE - движение и так целиком на Jolt
// (CharacterVirtual, net248), тело ODE с net308 лишь хранило положение и скорость и двигалось
// шагом ODE к цели Jolt. Теперь положение пишет шаг Jolt, ODE персонаж не видит вовсе.
// -ph_char_ode - как было (тело ODE)
bool CPHSimpleCharacter::CreateNoOde()
{
    R_ASSERT2(ph_jolt_world(), "[ph] character: no Jolt world (net742: ODE character removed)");
    m_no_ode = true;
    m_jbody = SJoltBody{};
    m_jbody.enabled = true;
    m_jdata = jdata_create(this);
    m_body_interpolation.SetPositionSource(&m_jbody.pos);
    if (m_phys_ref_object)
        SetPhysicsRefObject(m_phys_ref_object);
    if (m_object_contact_callback)
        SetObjectContactCallback(m_object_contact_callback);
    VERIFY(ph_world);
    SetStaticContactCallBack(ph_world->default_character_contact_shotmark());
    m_elevator_state.SetCharacter(static_cast<CPHCharacter*>(this));
    CPHObject::activate();
    m_last_move.set(0, 0, 0);
    CPHCollideValidator::SetCharacterClass(*this);
    m_collision_damage_info.Construct();
    m_last_environment_update = Fvector().set(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    m_last_picked_material = GAMEMTL_NONE_IDX;
    ph_jolt_character_add(this);
    static bool s_reported = false;
    if (!s_reported)
    {
        s_reported = true;
        Msg("* [ph] characters without ODE body (net324): Jolt moves them");
    }
    return true;
}

void CPHSimpleCharacter::DestroyNoOde()
{
    if (m_jdata)
    {
        xr_delete(m_jdata->object_callbacks);
        xr_delete(m_jdata);
    }
    m_body_interpolation.SetPositionSource(&m_jbody.pos); // m_no_ode остаётся: тело - поля до нового Create
}

void CPHSimpleCharacter::SetBox(const dVector3& sizes)
{
    m_radius = std::min(sizes[0], sizes[2]) / 2.f;
    m_cyl_hight = sizes[1] - 2.f * m_radius;
    if (m_cyl_hight < 0.f)
        m_cyl_hight = 0.01f;
    // net324: капсулу Jolt меняет актёр (CPHActorCharacter::SetBox); net742: геометрий ODE нет
}
void CPHSimpleCharacter::get_Box(Fvector& sz, Fvector& c) const
{
    sz.set(2.f * m_radius, 2.f * m_radius + m_cyl_hight, 2.f * m_radius);
    c.set(BodyPos());
    c.y += 0.5f * m_cyl_hight;
}

void CPHSimpleCharacter::Create(dVector3 sizes)
{
    if (b_exist)
        return;

    b_air_contact_state = false;
    lastMaterialIDX = GAMEMTL_NONE_IDX;
    injuriousMaterialIDX = GAMEMTL_NONE_IDX;
    m_creation_step = ph_world->m_steps_num;
    ////////////////////////////////////////////////////////

    m_radius = std::min(sizes[0], sizes[2]) / 2.f;
    m_current_object_radius = m_radius;
    m_cyl_hight = sizes[1] - 2.f * m_radius;
    if (m_cyl_hight < 0.f)
        m_cyl_hight = 0.01f;

    b_exist = true;
    CreateNoOde(); // net324: персонаж на Jolt без тела ODE; net742: ветка ODE удалена
}
void CPHSimpleCharacter::SwitchOFFInitContact()
{
    VERIFY(b_exist);
    b_lose_control = true;
    b_any_contacts = false;
    is_contact = false;
    b_foot_mtl_check = true;
    b_on_ground = b_valide_ground_contact = false;
}
void CPHSimpleCharacter::SwitchInInitContact() { VERIFY(b_exist); } // net742: контактов ODE нет
void CPHSimpleCharacter::Destroy()
{
    if (!b_exist)
        return;
    b_exist = false;
    ph_jolt_character_remove(this); // net244
    R_ASSERT2(!ph_world->Processing(),
        "can not deactivate physics character shell during physics processing!!!"); // if(ph_world)
    R_ASSERT2(!ph_world->IsFreezed(), "can not deactivate physics character when ph world is freezed!!!");
    R_ASSERT2(!CPHObject::IsFreezed(), "can not deactivate freezed !!!");
    m_elevator_state.Deactivate();

    spatial_unregister();
    CPHObject::deactivate();
    DestroyNoOde(); // net742: геометрий и тела ODE нет
}
const static u64 impulse_time_constant = 30;
void CPHSimpleCharacter::ApplyImpulse(const Fvector& dir, dReal P)
{
    if (!b_exist || b_external_impulse)
        return;
    // if(!dBodyIsEnabled(m_body)) dBodyEnable(m_body);
    m_ext_imulse.set(dir);
    if (b_lose_control || b_jumping || b_jump)
    {
        // m_ext_imulse.y-=3.f			;
        // m_ext_imulse.normalize_safe()	;
        m_ext_imulse.set(0, -1, 0);
        // P*=0.3f				;
    }
    Enable();
    b_lose_control = true;
    b_external_impulse = true;
    m_ext_impuls_stop_step = ph_world->m_steps_num + impulse_time_constant;
    // m_ext_imulse.set(Fvector().mul(dir,P/fixed_step/impulse_time_constant));
    SetBodyVel(Fvector().set(0.f, 0.f, 0.f)); // net324
    SetBodyForce(Fvector().set(
        m_ext_imulse.x * P / fixed_step, m_ext_imulse.y * P / fixed_step, m_ext_imulse.z * P / fixed_step));
}

void CPHSimpleCharacter::ApplyForce(const Fvector& force) { ApplyForce(force.x, force.y, force.z); }
void CPHSimpleCharacter::ApplyForce(float x, float y, float z)
{
    if (!b_exist)
        return;
    Enable();
    m_jbody.force.add(Fvector().set(x, y, z)); // net324: сила - в поле тела (актёр и НПС на Jolt берут толчки своим путём)
}

void CPHSimpleCharacter::ApplyForce(const Fvector& dir, float force)
{
    ApplyForce(dir.x * force, dir.y * force, dir.z * force);
}

void CPHSimpleCharacter::PhDataUpdate(dReal /**step**/) {} // net742: шага ODE у персонажа нет (актёр и НПС - Jolt)

void CPHSimpleCharacter::PhTune(dReal step) {} // net742: шага ODE у персонажа нет

const float CHWON_ACCLEL_SHIFT = 0.4f;
const float CHWON_AABB_FACTOR = 1.f;
//const float CHWON_ANG_COS = M_SQRT1_2;
const float CHWON_CALL_UP_SHIFT = 0.05f;
const float CHWON_CALL_FB_HIGHT = 1.5f;
const float CHWON_AABB_FB_FACTOR = 1.f;

void CPHSimpleCharacter::ValidateWalkOn()
{
    if (b_on_object || b_was_on_object)
    {
        b_clamb_jump = ValidateWalkOnMesh();
        ValidateWalkOnObject();
    }
    else
        b_clamb_jump = ValidateWalkOnMesh() && !m_elevator_state.NearDown();
}
bool CPHSimpleCharacter::ValidateWalkOnObject()
{
    // deside to stop clamb
    if (b_clamb_jump)
    {
        const Fvector& current_pos = BodyPos(); // net742
        dVector3 dif = {current_pos.x - m_clamb_depart_position[0], current_pos.y - m_clamb_depart_position[1],
            current_pos.z - m_clamb_depart_position[2]};
        if ( //! b_valide_wall_contact||
            //(dDOT(dif,dif)>CLAMB_DISTANCE*CLAMB_DISTANCE))	//	(m_wall_contact_normal[1]> M_SQRT1_2) ||
            //]
            dFabs(dif[1]) > CLAMB_DISTANCE)
        {
            b_clamb_jump = false;
            //	dBodySetLinearVel(m_body,0.f,0.f,0.f);
        }
    }

    // decide to clamb
    if (!m_elevator_state.Active() && b_valide_wall_contact && (m_contact_count > 1) &&
        (m_wall_contact_normal[1] < M_SQRT1_2) &&
        !b_side_contact) //&& dDOT(m_wall_contact_normal,m_ground_contact_normal)<.9f
    {
        // if( dDOT(m_wall_contact_normal,m_ground_contact_normal)<.999999f)
        // dVector3
        // diff={m_wall_contact_normal[0]-m_ground_contact_normal[0],m_wall_contact_normal[1]-m_ground_contact_normal[1],m_wall_contact_normal[2]-m_ground_contact_normal[2]};
        // if( dDOT(diff,diff)>0.001f)
        if (((m_wall_contact_position[0] - m_ground_contact_position[0]) * m_control_force[0] +
                (m_wall_contact_position[2] - m_ground_contact_position[2]) * m_control_force[2]) > 0.05f &&
            m_wall_contact_position[1] - m_ground_contact_position[1] > 0.01f)
            b_clamb_jump = true;
    }

    if (b_valide_wall_contact && (m_contact_count > 1) && b_clamb_jump)
        if (dFabs((m_wall_contact_position[0] - m_ground_contact_position[0]) + //*m_control_force[0]
                (m_wall_contact_position[2] - m_ground_contact_position[2])) > 0.05f && // 0.01f//*m_control_force[2]
            m_wall_contact_position[1] - m_ground_contact_position[1] > 0.01f)
            dVectorSet(m_clamb_depart_position, cast_fp(BodyPos())); // net742
    return b_clamb_jump;
}
bool CPHSimpleCharacter::ValidateWalkOnMesh()
{
    Fvector AABB, AABB_forbid, center, center_forbid, accel_add, accel;

    AABB.x = m_radius;
    AABB.y = m_radius;
    AABB.z = m_radius;

    AABB_forbid.set(AABB);
    // AABB_forbid.x*=0.7f;
    // AABB_forbid.z*=0.7f;
    AABB_forbid.y += m_radius;
    AABB_forbid.mul(CHWON_AABB_FB_FACTOR);

    accel_add.set(m_acceleration);
    float mag = accel_add.magnitude();
    if (!(mag > 0.f))
        return true;
    accel_add.mul(CHWON_ACCLEL_SHIFT / mag);
    accel.set(accel_add);
    accel.div(CHWON_ACCLEL_SHIFT);
    AABB.mul(CHWON_AABB_FACTOR);
    GetPosition(center);
    center.add(accel_add);
    center_forbid.set(center);
    center_forbid.y += CHWON_CALL_FB_HIGHT;
    center.y += m_radius + CHWON_CALL_UP_SHIFT;

    // perform single query / two usages
    Fbox query, tmp;
    Fvector q_c, q_d;
    query.set(center_forbid, center_forbid);
    query.grow(AABB_forbid);
    tmp.set(center, center);
    tmp.grow(AABB);
    query.merge(tmp);
    query.get_CD(q_c, q_d);

    XRC.box_query(0, inl_ph_world().ObjectSpace().GetStaticModel(), q_c, q_d);
    // Fvector fv_dir;fv_dir.mul(accel,1.f/mag);
    Fvector sd_dir;
    sd_dir.set(-accel.z, 0, accel.x);
    Fvector obb_fb;
    obb_fb.set(m_radius * 0.5f, m_radius * 2.f, m_radius * 0.7f);
    Fvector obb;
    obb.set(m_radius * 0.5f, m_radius, m_radius * 0.7f);
#ifdef DEBUG
    if (debug_output().ph_dbg_draw_mask().test(phDbgCharacterControl))
    {
        Fmatrix m;
        m.identity();
        m.i.set(sd_dir);
        m.k.set(accel);
        m.c.set(center);
        debug_output().DBG_DrawOBB(m, obb, color_xrgb(0, 255, 0));
        m.c.set(center_forbid);
        debug_output().DBG_DrawOBB(m, obb_fb, color_xrgb(255, 0, 0));
    }
#endif

    // if(XRC.r_end()!=XRC.r_begin()) return false;
    for (auto &Res : *XRC.r_get())
    {
        SGameMtl* m = GMLib.GetMaterialByIdx(Res.material);
        if (m->Flags.test(SGameMtl::flPassable))
            continue;
        // CDB::TRI* T = T_array + Res->id;
        Point vertices[3] = {
            Point((dReal*)&Res.verts[0]), Point((dReal*)&Res.verts[1]), Point((dReal*)&Res.verts[2])};
        if (__aabb_tri(Point((float*)&center_forbid), Point((float*)&AABB_forbid), vertices))
        {
            if (test_sides(center_forbid, sd_dir, accel, obb_fb, Res.id))
            {
#ifdef DEBUG
                if (debug_output().ph_dbg_draw_mask().test(phDbgCharacterControl))
                {
                    debug_output().DBG_DrawTri(&Res, color_xrgb(255, 0, 0));
                }
#endif
                b_side_contact = true;
                return false;
            }
            // cast_fv(side0).sub(Res->verts[1],Res->verts[0]);
            // cast_fv(side1).sub(Res->verts[2],Res->verts[1]);
            // dCROSS(norm,=,side0,side1);//optimize it !!!
            // cast_fv(norm).normalize();

            // if(dDOT(norm,(float*)&accel)<-CHWON_ANG_COS)
        }
    }

    for (auto &Res : *XRC.r_get())
    {
        // CDB::TRI* T = T_array + Res->id;
        SGameMtl* m = GMLib.GetMaterialByIdx(Res.material);
        if (m->Flags.test(SGameMtl::flPassable))
            continue;
        Point vertices[3] = {
            Point((dReal*)&Res.verts[0]), Point((dReal*)&Res.verts[1]), Point((dReal*)&Res.verts[2])};
        if (__aabb_tri(Point((float*)&center), Point((float*)&AABB), vertices))
        {
            if (test_sides(center, sd_dir, accel, obb, Res.id))
            {
#ifdef DEBUG
                if (debug_output().ph_dbg_draw_mask().test(phDbgCharacterControl))
                {
                    debug_output().DBG_DrawTri(&Res, color_xrgb(0, 255, 0));
                }
#endif
                return true;
            }
        }
    }
    return false;
}
void CPHSimpleCharacter::SetAcceleration(Fvector accel)
{
    if (!b_exist)
        return;

    if (!BodyEnabled()) // net324
        if (!fsimilar(0.f, accel.magnitude()))
            Enable();
    m_acceleration = accel;
}
void CPHSimpleCharacter::SetCamDir(const Fvector& cam_dir) { m_cam_dir.set(cam_dir); }
static const float pull_force = 25.f;

void CPHSimpleCharacter::IPosition(Fvector& pos)
{
    if (!b_exist)
    {
        pos.set(cast_fv(m_safe_position));
    }
    else
    {
        m_body_interpolation.InterpolatePosition(pos);
        pos.y -= m_radius;
    }
    VERIFY_BOUNDARIES(pos, phBoundaries, PhysicsRefObject());
    return;
}

void CPHSimpleCharacter::SetPosition(const Fvector& pos)
{
    VERIFY_BOUNDARIES(pos, phBoundaries, PhysicsRefObject());
    if (!b_exist)
        return;
    m_death_position[0] = pos.x;
    m_death_position[1] = pos.y + m_radius;
    m_death_position[2] = pos.z;
    m_safe_position[0] = pos.x;
    m_safe_position[1] = pos.y + m_radius;
    m_safe_position[2] = pos.z;
    b_death_pos = false;

    SetBodyPos(Fvector().set(pos.x, pos.y + m_radius, pos.z));
    m_body_interpolation.ResetPositions();
    spatial_move(); // net324: без ODE - вне пространства ODE (CPHSimpleCharacter::spatial_move)
}

void CPHSimpleCharacter::GetPosition(Fvector& vpos)
{
    if (!b_exist)
    {
        vpos.set(m_safe_position[0], m_safe_position[1] - m_radius, m_safe_position[2]);
    }
    else
    {
        vpos.set(BodyPos()); // net324
        vpos.y -= m_radius;
    }

    VERIFY_BOUNDARIES(vpos, phBoundaries, PhysicsRefObject());
}
void CPHSimpleCharacter::GetPreviousPosition(Fvector& pos)
{
    VERIFY(b_exist);
    VERIFY(!ph_world->Processing());
    m_body_interpolation.GetPosition(pos, 0);
}
void CPHSimpleCharacter::GetVelocity(Fvector& vvel) const
{
    if (!b_exist)
    {
        vvel.set(m_safe_velocity[0], m_safe_velocity[1], m_safe_velocity[2]);
        return;
    }
    vvel.set(BodyVel()); // net324
    return;
}

void CPHSimpleCharacter::SetVelocity(Fvector vel)
{
    if (!b_exist)
        return;
    float sq_mag = vel.square_magnitude();
    if (sq_mag > default_l_limit * default_l_limit)
    {
        float mag = _sqrt(sq_mag);
        vel.mul(default_l_limit / mag);
#ifdef DEBUG
        Msg("set velocity magnitude is too large %f", mag);
#endif
    }
    SetBodyVel(vel); // net324
}

void CPHSimpleCharacter::SetMas(dReal mass)
{
    m_mass = mass; // net324: массу персонажа на Jolt берёт CharacterVirtual при создании
}
#ifdef DEBUG
void CPHSimpleCharacter::OnRender()
{
#if 0
	if(!b_exist) return;
	Fmatrix m;
	m.identity();
	Fvector n=*(Fvector*)m_ground_contact_normal;
	n.mul(100.f);
	Fvector pos;
	GetPosition(pos);
	pos.y+=m_radius;

	GLevel().debug_renderer().draw_line(m,pos,*(Fvector*)m_control_force, color_rgba(256,0,0,1));
	GLevel().debug_renderer().draw_line(m,pos,n, 0xefffffff);


	Fvector scale;
	scale.set(0.35f,0.35f,0.35f);
	Fmatrix M;
	M.identity();
	M.scale(scale);
	M.c.set(pos);


	GLevel().debug_renderer().draw_ellipse(M, 0xffffffff);

#ifdef DRAW_BOXES
	GLevel().debug_renderer().draw_aabb			(m_bcenter,m_AABB.x,m_AABB.y,m_AABB.z,color_xrgb(0,0,255));
	GLevel().debug_renderer().draw_aabb			(m_bcenter_forbid,m_AABB_forbid.x,m_AABB_forbid.y,m_AABB_forbid.z,color_xrgb(255,0,0));
#endif
	///M.c.set(0.f,1.f,0.f);
	//Level().debug_renderer().draw_ellipse(M, 0xffffffff);
#endif
}
#endif

EEnvironment CPHSimpleCharacter::CheckInvironment()
{
    // if(b_on_ground||(is_control&&!b_lose_control))
    if (b_lose_control)
        return peInAir;
    // else									 return peAtWall;
    else if (m_elevator_state.ClimbingState())
        return peAtWall;

    return peOnGround;
}

void CPHSimpleCharacter::SetPhysicsRefObject(IPhysicsShellHolder* ref_object)
{
    m_phys_ref_object = ref_object;
    if (b_exist && m_jdata)
        m_jdata->ph_ref_object = ref_object;
}

/*
void CPHSimpleCharacter::CaptureObject(dBodyID body,const dReal* anchor)
{
    m_capture_joint=dJointCreateBall(0,0);
    Island().AddJoint(m_capture_joint);
    dJointAttach(m_capture_joint,m_body,body);
    dJointSetBallAnchor(m_capture_joint,anchor[0],anchor[1],anchor[2]);
    dJointSetFeedback(m_capture_joint,&m_capture_joint_feedback);
}
*/
/*
void CPHSimpleCharacter::CapturedSetPosition(const dReal* position)
{
    //if(!m_capture_joint) return;
    //dJointSetBallAnchor(m_capture_joint,position[0],position[1],position[2]);
}

void CPHSimpleCharacter::CheckCaptureJoint()
{
    //m_capture_joint_feedback
}

void CPHSimpleCharacter::doCaptureExist(bool& do_exist)
{
    do_exist=!!m_capture_joint;
}
*/
// float max_hit_vel_limit = 3000.f;

void CPHSimpleCharacter::SetObjectContactCallback(ObjectContactCallbackFun* callback)
{
    m_object_contact_callback = callback;
    if (!b_exist)
        return;
    jdata_set_object_callback(m_jdata, callback);
}
void CPHSimpleCharacter::SetObjectContactCallbackData(void* data)
{
    VERIFY(b_exist);
    m_jdata->callback_data = data;
}

void CPHSimpleCharacter::AddObjectContactCallback(ObjectContactCallbackFun* callback)
{
    VERIFY(b_exist);
    if (m_jdata->object_callbacks)
        m_jdata->object_callbacks->Add(callback);
    else
        jdata_set_object_callback(m_jdata, callback);
}
void CPHSimpleCharacter::RemoveObjectContactCallback(ObjectContactCallbackFun* callback)
{
    VERIFY(m_object_contact_callback != callback);
    if (!b_exist)
        return;
    CObjectContactCallback::RemoveCallback(m_jdata->object_callbacks, callback);
}

void CPHSimpleCharacter::Disable() { CPHCharacter::Disable(); } // net742: флаги провала геометрий ODE - нет
void CPHSimpleCharacter::Enable()
{
    if (!b_exist)
        return;
    CPHCharacter::Enable();
}
void CPHSimpleCharacter::EnableObject(CPHObject* obj) { CPHCharacter::EnableObject(obj); }
void CPHSimpleCharacter::SetWheelContactCallback(ObjectContactCallbackFun* callback)
{
    VERIFY(b_exist);
    jdata_set_object_callback(m_jdata, callback); // net324: колесо - это и есть данные персонажа без ODE
}
void CPHSimpleCharacter::SetStaticContactCallBack(ContactCallbackFun* callback)
{
    if (!b_exist)
        return;
    m_jdata->callback = callback; // net324: колбэк статики (след, звук удара) - прокси и приземление Jolt
}

ObjectContactCallbackFun* CPHSimpleCharacter::ObjectContactCallBack() { return m_object_contact_callback; }
u16 CPHSimpleCharacter::RetriveContactBone()
{
    Fvector dir;
    m_collision_damage_info.HitDir(dir);
    collide::ray_defs Q(m_collision_damage_info.HitPos(), dir, m_radius, CDB::OPT_ONLYNEAREST | CDB::OPT_CULL,
        collide::rqtBoth); // CDB::OPT_ONLYFIRST CDB::OPT_ONLYNEAREST
    RQR.r_clear();
    u16 contact_bone = 0;
    //	IGameObject* object		=	smart_cast<IGameObject*>(m_phys_ref_object);
    // VERIFY	(object)	;
    VERIFY(!fis_zero(Q.dir.square_magnitude()));
    if (inl_ph_world().ObjectSpace().RayQuery(RQR, m_phys_ref_object->ObjectCollisionModel(), Q))
    {
        collide::rq_result* R = RQR.r_begin();
        contact_bone = (u16)R->element;
        // int y=result.r_count();
        // for (int k=0; k<y; ++k)
        //{
        //	ICollisionForm::RayQuery::Result* R = result.r_begin()+k;
        //	if(is_Door(R->element,i))
        //	{
        //		i->second.Use();
        //		return false;

        //	}
        //}
    }
    else
    {
        // IKinematics* K=smart_cast<IKinematics*>(m_phys_ref_object->ObjectVisual());
        IKinematics* K = m_phys_ref_object->ObjectKinematics();
        u16 count = K->LL_BoneCount();
        CBoneInstance* bone_instances = &K->LL_GetBoneInstance(0);
        Fvector pos_in_object;
        pos_in_object.sub(m_collision_damage_info.HitPos(),
            m_phys_ref_object
                ->ObjectPosition()); // vector from object center to contact position currently in global frame
        Fmatrix object_form;
        object_form.set(m_phys_ref_object->ObjectXFORM());
        object_form.transpose();
        object_form.transform_dir(
            pos_in_object); // project pos_in_object on object axes now it is position of contact in object frame
        float sq_dist = dInfinity;
        for (u16 i = 0; i < count; ++i)
        {
            Fvector c_to_bone;
            c_to_bone.sub(bone_instances[i].mTransform.c, pos_in_object);
            float temp_sq_dist = c_to_bone.square_magnitude();
            if (temp_sq_dist < sq_dist)
            {
                sq_dist = temp_sq_dist;
                contact_bone = i;
            }
        }
        VERIFY(dInfinity != sq_dist);
    }
    return contact_bone;
}

///////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////

void CPHSimpleCharacter::GroundNormal(Fvector& norm)
{
    if (m_elevator_state.ClimbingState())
    {
        m_elevator_state.GetLeaderNormal(norm);
    }
    else
    {
        norm.set(*((Fvector*)m_ground_contact_normal));
    }
}
u16 CPHSimpleCharacter::ContactBone() { return RetriveContactBone(); }
void CPHSimpleCharacter::SetMaterial(u16 material)
{
    if (!b_exist)
        return;
    m_jdata->material = material;
}
void CPHSimpleCharacter::get_State(SPHNetState& state)
{
    CPHCharacter::get_State(state);

    state.previous_position.y -= m_radius;
}
void CPHSimpleCharacter::set_State(const SPHNetState& state) { CPHCharacter::set_State(state); }
void CPHSimpleCharacter::get_spatial_params()
{
    const Fvector& b = BodyPos(); // net324: капсула - по полям тела
    const float half = 0.5f * m_cyl_hight + m_radius;
    spatial.sphere.P.set(b.x, b.y + 0.5f * m_cyl_hight, b.z);
    AABB.set(m_radius, half, m_radius);
    spatial.sphere.R = _sqrt(m_radius * m_radius * 2.f + half * half);
}

// net324: без ODE персонаж не входит в пространство физобъектов ODE (SpatialSpacePhysic): с ним
// сталкивались бы оболочки ODE (лучи движения, CollideDynamics) по пустой геометрии
void CPHSimpleCharacter::spatial_register() {}

void CPHSimpleCharacter::spatial_move() {}

float CPHSimpleCharacter::FootRadius()
{
    if (b_exist)
        return m_radius;
    else
        return 0.f;
}
void CPHSimpleCharacter::DeathPosition(Fvector& deathPos)
{
    if (!b_exist)
        return;

    if (b_death_pos)
        deathPos.set(m_death_position);
    else
    {
        deathPos.set(BodyPos()); // net324
        if (!_valid(deathPos))
            deathPos.set(m_safe_position);
    }
    deathPos.y -= m_radius;
}
void CPHSimpleCharacter::AddControlVel(const Fvector& vel)
{
    m_acceleration.add(vel);
    m_max_velocity += vel.magnitude();
}
void CPHSimpleCharacter::SetInitiated() { m_collision_damage_info.is_initiated = true; }
bool CPHSimpleCharacter::IsInitiated() const { return m_collision_damage_info.is_initiated; }
u16 CPHSimpleCharacter::DamageInitiatorID() const
{
    u16 ret = u16(-1); // m_collision_damage_info.DamageInitiatorID();

    IPhysicsShellHolder* object = 0;
    if (m_collision_damage_info.m_obj_id != u16(-1))
    {
        IGameObject* obj = inl_ph_world().LevelObjects().net_Find(m_collision_damage_info.m_obj_id);
        VERIFY(!obj || smart_cast<IPhysicsShellHolder*>(obj));
        object = smart_cast<IPhysicsShellHolder*>(obj);
    }
    if (object && !object->ObjectGetDestroy())
    {
        IDamageSource* ds = object->ObjectCastIDamageSource();
        if (ds)
            ret = ds->Initiator();
    }
    //	return u16(-1);

    if (ret == u16(-1))
        ret = m_phys_ref_object->ObjectID();
    return ret;
}

IGameObject* CPHSimpleCharacter::DamageInitiator() const
{
    VERIFY(m_phys_ref_object);
    if (m_collision_damage_info.m_dmc_type == SCollisionDamageInfo::ctStatic)
        return smart_cast<IGameObject*>(m_phys_ref_object);
    u16 initiator_id = DamageInitiatorID();
    VERIFY(initiator_id != u16(-1));
    if (initiator_id == m_phys_ref_object->ObjectID())
        return smart_cast<IGameObject*>(m_phys_ref_object);
    else
    {
        return inl_ph_world().LevelObjects().net_Find(initiator_id);
    }
}

CPHSimpleCharacter::SCollisionDamageInfo::SCollisionDamageInfo() { Construct(); }
void CPHSimpleCharacter::SCollisionDamageInfo::Construct()
{
    m_contact_velocity = 0.f;
    SCollisionDamageInfo::Reinit();
    m_hit_type = ALife::eHitTypeStrike;
    // m_damege_contact;

    // m_dmc_signum;
    // m_dmc_type;
}
float CPHSimpleCharacter::SCollisionDamageInfo::ContactVelocity() const
{
    dReal ret = m_contact_velocity;
    m_contact_velocity = 0;
    return ret;
}

void CPHSimpleCharacter::SCollisionDamageInfo::HitDir(Fvector& dir) const
{
    dir.set(m_damege_contact.geom.normal[0] * m_dmc_signum, m_damege_contact.geom.normal[1] * m_dmc_signum,
        m_damege_contact.geom.normal[2] * m_dmc_signum);
}

// u16 CPHSimpleCharacter::SCollisionDamageInfo::DamageInitiatorID() const
//{
//	//if(!m_object)
//				//return u16(-1);
//	IPhysicsShellHolder* object =static_cast<IPhysicsShellHolder*>(Level().Objects.net_Find(m_obj_id));
//	if(!object)return u16(-1);
//	IDamageSource* ds=m_object->cast_IDamageSource();
//	if(ds) return ds->Initiator();
//	return u16(-1);
//}
void CPHSimpleCharacter::SCollisionDamageInfo::Reinit()
{
    // m_damege_contact;

    m_obj_id = u16(-1);
    m_hit_callback = NULL;
    m_contact_velocity = 0;
    is_initiated = false;

    // float					m_dmc_signum;
    // enum{ctStatic,ctObject}	m_dmc_type;
}
bool CPHSimpleCharacter::GetAndResetInitiated()
{
    bool ret = m_collision_damage_info.is_initiated;
    m_collision_damage_info.is_initiated = false;
    return ret;
}
void CPHSimpleCharacter::GetSmothedVelocity(Fvector& vvel)
{
    if (!b_exist)
    {
        vvel.set(0, 0, 0);
        return;
    }
    vvel.set(m_last_move);

    // if(IsEnabled()&&m_count<m_frames)
    //{
    //	vvel.set(m_mean_velocity.sum);
    //	vvel.mul(1.f/(m_frames-m_count)/fixed_step);
    //}
    // else
    //{
    //	GetSavedVelocity(vvel);
    //}
}

CElevatorState* CPHSimpleCharacter::ElevatorState() { return &m_elevator_state; }
ICollisionHitCallback* CPHSimpleCharacter::HitCallback() const { return m_collision_damage_info.m_hit_callback; }
const float resolve_depth = 0.05f;
static float restrictor_depth = 0.f;

bool CPHSimpleCharacter::UpdateRestrictionType(CPHCharacter* ach)
{
    // net324: рестрикторы - столкновения ODE; у персонажей на Jolt их нет - новый тип принимается сразу
    m_restriction_type = m_new_restriction_type;
    return true;
}
bool CPHSimpleCharacter::TouchRestrictor(ERestrictionType rttype)
{
    b_collision_restrictor_touch = true;
    return rttype == RestrictionType();
}

IC bool valide_res(u16& res_material_idx, const collide::rq_result& R)
{
    if (!R.O)
    {
        CDB::TRI* tri = inl_ph_world().ObjectSpace().GetStaticTris() + R.element;
        VERIFY(tri);
        res_material_idx = tri->material;
        return !ignore_material(res_material_idx);
    }
    IRenderVisual* V = R.O->Visual();
    if (!V)
        return false;
    IKinematics* K = V->dcast_PKinematics();
    CBoneData& bd = K->LL_GetData((u16)R.element);
    res_material_idx = bd.game_mtl_idx;
    return true;
}

bool PickMaterial(
    u16& res_material_idx, const Fvector& pos_, const Fvector& dir_, float range_, IGameObject* ignore_object)
{
    Fvector pos = pos_;
    pos.y += EPS_L;
    Fvector dir = dir_;
    float range = range_;
    collide::rq_result R;
    res_material_idx = GAMEMTL_NONE_IDX;
    while (inl_ph_world().ObjectSpace().RayPick(pos, dir, range, collide::rqtBoth, R, ignore_object))
    {
        float r_range = R.range + EPS_L;
        Fvector next_pos = pos.mad(dir, r_range);
        float next_range = range - r_range;
        if (valide_res(res_material_idx, R))
            return true;
        range = next_range;
        pos = next_pos;
        if (range < EPS_L)
            return false;
    }
    return false;
}
const float material_pick_dist = 0.5f;
const float material_pick_upset = 0.5f;
const float material_update_tolerance = 0.1f;
void CPHSimpleCharacter::update_last_material()
{
    // if( ignore_material( *p_lastMaterialIDX ) )
    //{
    Fvector pos;
    GetPosition(pos);
    pos.y += material_pick_upset;
    if (m_last_picked_material != GAMEMTL_NONE_IDX && pos.similar(m_last_environment_update, material_update_tolerance))
    {
        *p_lastMaterialIDX = m_last_picked_material;
        return;
    }
    u16 new_material;
    VERIFY(!PhysicsRefObject() || smart_cast<IGameObject*>(PhysicsRefObject()));
    if (PickMaterial(new_material, pos, Fvector().set(0, -1, 0), material_pick_dist + material_pick_upset,
            smart_cast<IGameObject*>(PhysicsRefObject())))
    {
        m_last_picked_material = new_material;
        *p_lastMaterialIDX = new_material;
        m_last_environment_update = pos;
    }
    //}
    // m->flActorObstacle
}

void CPHSimpleCharacter::SetNonInteractive(bool v) { b_non_interactive = v; }
void CPHSimpleCharacter::RegisterToPlayersGroup()
{
    CPHCollideValidator::RegisterObjToGroup(CPHCollideValidator::PlayersGroup(), *this);
}
void CPHSimpleCharacter::Collide()
{
    OnStartCollidePhase(); // net742: столкновений ODE у персонажа нет
    if (injuriousMaterialIDX == GAMEMTL_NONE_IDX && (*p_lastMaterialIDX) != GAMEMTL_NONE_IDX &&
        GMLib.GetMaterialByIdx(*p_lastMaterialIDX)->Flags.test(SGameMtl::flInjurious))
        injuriousMaterialIDX = *p_lastMaterialIDX;
}
void CPHSimpleCharacter::OnStartCollidePhase() { injuriousMaterialIDX = GAMEMTL_NONE_IDX; }
void CPHSimpleCharacter::OdeCollisionOff()
{
    if (m_ode_off)
        return;
    m_ode_off_bits = CPHCollideValidator::SetOdeCollisionOff(*this);
    m_ode_off = true;
}
void CPHSimpleCharacter::OdeCollisionOn()
{
    if (!m_ode_off)
        return;
    CPHCollideValidator::RestoreOdeCollision(*this, m_ode_off_bits);
    m_ode_off = false;
}
void CPHSimpleCharacter::NetRelcase(IPhysicsShellHolder* O)
{
    inherited::NetRelcase(O);
    m_elevator_state.NetRelcase(O);
}
