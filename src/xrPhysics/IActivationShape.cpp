#include "StdAfx.h"
#include "IActivationShape.h"
#include "PHActivationShape.h"
#include "Physics.h"
#include "IPhysicsShellHolder.h"
#include "PHCollideValidator.h"
#include "PHJoltWorld.h"

// net305 (doc/physics_plan.md §2.12, шаг 2): при Jolt бокс активации - запросы к миру Jolt
// (CPHJoltWorld::ActivationBox), шаги мира ODE не идут. ODE - только с -ph_ode
namespace
{
CPHJoltWorld* activation_jolt() { return ph_backend_jolt() ? ph_jolt_world() : nullptr; }

bool activate_jolt(CPHJoltWorld* w, const Fmatrix* rotation, const Fvector& pos, const Fvector& size,
    IPhysicsShellHolder* obj, const char* who, Fvector& out_pos)
{
    Fmatrix box;
    box.identity();
    if (rotation)
    {
        box.i.set(rotation->i);
        box.j.set(rotation->j);
        box.k.set(rotation->k);
    }
    box.c.set(pos);
    const bool ret = w->ActivationBox(box, Fvector().mul(size, 0.5f), obj, who);
    out_pos.set(box.c);
    return ret;
}
} // namespace
void ActivateShapeExplosive(IPhysicsShellHolder* self_obj, const Fvector& size, Fvector& out_size, Fvector& in_out_pos)
{
    if (CPHJoltWorld* w = activation_jolt())
    {
        activate_jolt(w, nullptr, in_out_pos, size, self_obj, "explosion", in_out_pos);
        out_size.set(size);
        return;
    }
    //////////////
    CPHActivationShape activation_shape; // Fvector start_box;m_PhysicMovementControl.Box().getsize(start_box);
    activation_shape.Create(in_out_pos, size, self_obj);

    CPHCollideValidator::SetCharacterClassNotCollide(activation_shape);

    dBodySetGravityMode(activation_shape.ODEBody(), 0);
    activation_shape.Activate(size, 1, 1.f, float(M_PI) / 8.f);
    in_out_pos.set(activation_shape.Position());
    activation_shape.Size(out_size);
    activation_shape.Destroy();
    //////////
}

void ActivateShapePhysShellHolder(
    IPhysicsShellHolder* obj, const Fmatrix& in_xform, const Fvector& in_size, Fvector& in_pos, Fvector& out_pos)
{
    if (CPHJoltWorld* w = activation_jolt())
    {
        activate_jolt(w, &in_xform, in_pos, in_size, obj, "item", out_pos);
        return;
    }
    CPHActivationShape activation_shape;
    activation_shape.Create(in_pos, in_size, obj);
    activation_shape.set_rotation(in_xform);
    if (obj->ObjectPPhysicsShell())
    {
        activation_shape.collide_bits() = obj->ObjectPPhysicsShell()->collide_bits();
        activation_shape.collide_class_bits() = obj->ObjectPPhysicsShell()->collide_class_bits();
    }
    activation_shape.Activate(in_size, 1, 1.f, float(M_PI) / 8.f);

    out_pos = activation_shape.Position();
    VERIFY(valid_pos(out_pos, phBoundaries));
    activation_shape.Destroy();

#ifdef DEBUG
    if (!valid_pos(out_pos, phBoundaries))
    {
        Msg("not valid position	%f,%f,%f", out_pos.x, out_pos.y, out_pos.z);
        Msg("size	%f,%f,%f", in_size.x, in_size.y, in_size.z);
        Msg("Object: %s", obj->ObjectName());
        Msg("Visual: %s", obj->ObjectNameVisual());
        // Msg("Object	pos	%f,%f,%f",Position().x,Position().y,Position().z);
    }
#endif // DEBUG
}

bool ActivateShapeCharacterPhysicsSupport(Fvector& out_pos, const Fvector& vbox, const Fvector& activation_pos,
    const Fmatrix& mXFORM, bool not_collide_characters, bool set_rotation, IPhysicsShellHolder* m_EntityAlife)
{
    // персонажи Jolt (капсулы) бокс не видит и так: not_collide_characters не нужен
    if (CPHJoltWorld* w = activation_jolt())
        return activate_jolt(w, set_rotation ? &mXFORM : nullptr, activation_pos, vbox, m_EntityAlife,
            set_rotation ? "ragdoll" : "character", out_pos);
    CPHActivationShape activation_shape;
    activation_shape.Create(activation_pos, vbox, m_EntityAlife);
    if (not_collide_characters)
    {
        CPHCollideValidator::SetCharacterClassNotCollide(activation_shape);
    }
    if (set_rotation)
        activation_shape.set_rotation(mXFORM);
    bool ret = activation_shape.Activate(vbox, 1, 1.f, float(M_PI) / 8.f);
    out_pos.set(activation_shape.Position());
    activation_shape.Destroy();
    return ret;
}
