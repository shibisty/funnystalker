#include "StdAfx.h"
#include "IActivationShape.h"
#include "Physics.h"
#include "IPhysicsShellHolder.h"
#include "PHJoltWorld.h"

// net305 (doc/physics_plan.md §2.12, шаг 2): при Jolt бокс активации - запросы к миру Jolt
// (CPHJoltWorld::ActivationBox), шаги мира ODE не идут. net742: CPHActivationShape (ODE) удалён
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
    out_size.set(size);
    if (CPHJoltWorld* w = activation_jolt())
        activate_jolt(w, nullptr, in_out_pos, size, self_obj, "explosion", in_out_pos);
}

void ActivateShapePhysShellHolder(
    IPhysicsShellHolder* obj, const Fmatrix& in_xform, const Fvector& in_size, Fvector& in_pos, Fvector& out_pos)
{
    out_pos.set(in_pos);
    if (CPHJoltWorld* w = activation_jolt())
        activate_jolt(w, &in_xform, in_pos, in_size, obj, "item", out_pos);
}

bool ActivateShapeCharacterPhysicsSupport(Fvector& out_pos, const Fvector& vbox, const Fvector& activation_pos,
    const Fmatrix& mXFORM, bool not_collide_characters, bool set_rotation, IPhysicsShellHolder* m_EntityAlife)
{
    // персонажи Jolt (капсулы) бокс не видит и так: not_collide_characters не нужен
    out_pos.set(activation_pos);
    if (CPHJoltWorld* w = activation_jolt())
        return activate_jolt(w, set_rotation ? &mXFORM : nullptr, activation_pos, vbox, m_EntityAlife,
            set_rotation ? "ragdoll" : "character", out_pos);
    return false;
}
