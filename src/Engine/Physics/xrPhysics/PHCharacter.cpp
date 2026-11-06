#include "StdAfx.h"

#include "PHCharacter.h"
#include "Physics.h"
#include "PhysicsGeomData.h" // net743: было ExtendedGeom.h (ODE)
#include "IPhysicsShellHolder.h"

#include "Core/xrCore/cdb/Intersect.hpp"

#include "aabb_tri.h"
#include "PHAICharacter.h"
#include "PHActorCharacter.h"

CPHCharacter::CPHCharacter(void)
{
    m_safe_velocity[0] = 0.f;
    m_safe_velocity[1] = 0.f;
    m_safe_velocity[2] = 0.f;
    m_mean_y = 0.f;
    m_new_restriction_type = m_restriction_type = rtNone;
    b_actor_movable = true;
    p_lastMaterialIDX = &lastMaterialIDX;
    lastMaterialIDX = GAMEMTL_NONE_IDX;
    injuriousMaterialIDX = GAMEMTL_NONE_IDX;
    m_creation_step = u64(-1);
    b_in_touch_resrtrictor = false;
    m_current_object_radius = -1.f;
}

CPHCharacter::~CPHCharacter(void) {}
void CPHCharacter::FreezeContent()
{
    BodyEnable(false); // net324
    CPHObject::FreezeContent();
}
void CPHCharacter::UnFreezeContent()
{
    BodyEnable(true);
    CPHObject::UnFreezeContent();
}
void CPHCharacter::getForce(Fvector& force)
{
    if (!b_exist)
        return;
    force.set(BodyForce());
}
void CPHCharacter::setForce(const Fvector& force)
{
    if (!b_exist)
        return;
    SetBodyForce(force);
}


void CPHCharacter::get_State(SPHNetState& state)
{
    GetPosition(state.position);
    m_body_interpolation.GetPosition(state.previous_position, 0);
    GetVelocity(state.linear_vel);
    getForce(state.force);

    state.angular_vel.set(0.f, 0.f, 0.f);
    state.quaternion.identity();
    state.previous_quaternion.identity();
    state.torque.set(0.f, 0.f, 0.f);
    //	state.accel = GetAcceleration();
    //	state.max_velocity = GetMaximumVelocity();

    if (!b_exist)
    {
        state.enabled = false;
        return;
    }
    state.enabled = CPHObject::is_active(); //!!dBodyIsEnabled(m_body);
}
void CPHCharacter::set_State(const SPHNetState& state)
{
    m_body_interpolation.SetPosition(state.previous_position, 0);
    m_body_interpolation.SetPosition(state.position, 1);
    SetPosition(state.position);
    SetVelocity(state.linear_vel);
    setForce(state.force);

    //	SetAcceleration(state.accel);
    //	SetMaximumVelocity(state.max_velocity);

    if (!b_exist)
        return;
    if (state.enabled)
    {
        Enable();
    };
    if (!state.enabled)
    {
        Disable();
    };
}

void CPHCharacter::Disable()
{
    CPHObject::deactivate();
    BodyEnable(false); // net324
    m_body_interpolation.ResetPositions();
}

void CPHCharacter::Enable()
{
    if (!b_exist)
        return;
    CPHObject::activate();
    BodyEnable(true);
}

void CarHitCallback(bool& /**do_colide**/, dContact& /**c**/) {}
void CPHCharacter::GetSavedVelocity(Fvector& vvel)
{
    if (IsEnabled())
        vvel.set(m_safe_velocity);
    else
        GetVelocity(vvel);
}

void CPHCharacter::CutVelocity(float /*l_limit*/, float /*a_limit*/) {} // net324: скорость держит CharacterVirtual

const Fmatrix& CPHCharacter::XFORM() const
{
    return m_phys_ref_object->ObjectXFORM(); //>renderable.xform;
}
void CPHCharacter::get_LinearVel(Fvector& velocity) const { GetVelocity(velocity); }
void CPHCharacter::get_AngularVel(Fvector& velocity) const { velocity.set(0, 0, 0); }
const Fvector& CPHCharacter::mass_Center() const { return BodyVel(); } // так было (скорость тела)
void CPHCharacter::get_body_position(Fvector& p)
{
    VERIFY(b_exist);
    p.set(BodyPos()); // net324
}

// net742: контактов ODE у персонажа нет - колбэк виртуального хода (VirtualMoveTo) только гасит столкновение
void virtual_move_collide_callback(
    bool& do_collide, bool /*bo1*/, ph::Contact& /*contact*/, SGameMtl* /*material_1*/, SGameMtl* /*material_2*/)
{
    do_collide = false;
}

void CPHCharacter::fix_body_rotation() {} // net742: у тела Jolt-персонажа вращения нет

// net240: было в CPHMovementControl::VirtualMoveTo (класс ph_character_state_save)
void CPHCharacter::BeginVirtualMove()
{
    m_virtual_move_saved_callback = ObjectContactCallBack();
    get_State(m_virtual_move_state);
    SetObjectContactCallback(virtual_move_collide_callback);
    SetObjectContactCallbackData(static_cast<CPHObject*>(this));
    SwitchOFFInitContact();
    SetApplyGravity(FALSE);
}

void CPHCharacter::EndVirtualMove()
{
    SetObjectContactCallback(m_virtual_move_saved_callback);
    SwitchInInitContact();
    SetApplyGravity(TRUE);
    SetObjectContactCallbackData(0);
    set_State(m_virtual_move_state);
}

IPHCharacter* create_ai_character() { return xr_new<CPHAICharacter>(); } // net240: игра видит IPHCharacter
IPHCharacter* create_actor_character(bool single_game) { return xr_new<CPHActorCharacter>(single_game); }
