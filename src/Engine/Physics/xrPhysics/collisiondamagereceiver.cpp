#include "StdAfx.h"

#include "icollisiondamagereceiver.h"
#include "IPhysicsShellHolder.h"

#include "PhysicsGeomData.h" // net743: было ExtendedGeom.h (ODE)
#include "PHObject.h"
#include "PhysicsContact.h"

void DamageReceiverCollisionCallback(bool& do_colide, bool bo1, ph::Contact& contact, SGameMtl* material_1, SGameMtl* material_2)
{
    // net309 (§2.12, шаг 4): контакт Jolt - колбэк на элементе кости (CPHCollisionDamageReceiver::Init).
    // Энергия - как E_NL у ODE: кинетическая энергия сближения по нормали в системе центра масс
    if (const ph::JoltContact* j = contact.jolt())
    {
        if (material_1->Flags.test(SGameMtl::flPassable) || material_2->Flags.test(SGameMtl::flPassable))
            return;
        dxGeomUserData* self = bo1 ? j->data1 : j->data2;
        dxGeomUserData* damager = bo1 ? j->data2 : j->data1;
        if (!self || !self->ph_ref_object)
            return;
        ICollisionDamageReceiver* receiver = self->ph_ref_object->ObjectPhCollisionDamageReceiver();
        if (!receiver)
            return;
        IPhysicsShellHolder* o_damager = damager ? damager->ph_ref_object : nullptr;
        SGameMtl* material_self = bo1 ? material_1 : material_2;
        SGameMtl* material_damager = bo1 ? material_2 : material_1;
        float damager_material_factor = material_damager->fBounceDamageFactor;
        if (damager && damager->ph_object && damager->ph_object->CastType() == CPHObject::tpCharacter && o_damager)
            o_damager->BonceDamagerCallback(damager_material_factor);
        const float dfs = material_self->fBounceDamageFactor + damager_material_factor;
        if (fis_zero(dfs))
            return;
        // нормаль контакта ODE - от второго к первому
        const Fvector to_self = bo1 ? j->normal : Fvector().invert(j->normal);
        const Fvector& v_self = bo1 ? j->velocity1 : j->velocity2;
        const Fvector& v_dam = bo1 ? j->velocity2 : j->velocity1;
        const float m_self = bo1 ? j->mass1 : j->mass2;
        const float m_dam = bo1 ? j->mass2 : j->mass1;
        const float approach = std::max(0.f, Fvector().sub(v_dam, v_self).dotproduct(to_self));
        const float mu = m_self > 0.f && m_dam > 0.f ? m_self * m_dam / (m_self + m_dam) : std::max(m_self, m_dam);
        const float energy = 0.5f * mu * approach * approach;
        if (energy <= 0.f)
            return;
        Fvector pos = Fvector().sub(j->position, self->ph_ref_object->ObjectXFORM().c); // не точка в кости - как у ODE
        receiver->CollisionHit(o_damager ? o_damager->ObjectID() : u16(-1), self->bone_id,
            energy * damager_material_factor / dfs, to_self, pos);
        static u32 logged = 0;
        if (logged < 8 && energy > 50.f)
        {
            ++logged;
            DiagMsg("~ [ph] jolt collision damage: [%s] bone %u, energy %.0f J", self->ph_ref_object->ObjectName(),
                u32(self->bone_id), energy);
        }
        return;
    }
    // net743 (P9.4d): контакта ODE больше нет
}

void BreakableObjectCollisionCallback(
    bool& /**do_colide**/, bool bo1, ph::Contact& contact, SGameMtl* /*material_1*/, SGameMtl* /*material_2*/)
{
    // net300: контакт Jolt - стекло (бокс CPHStaticGeomShell в мире Jolt, CPHJoltWorld::AddStaticBox).
    // Энергия - как E_NlS у ODE: кинетическая энергия другого тела по нормали навстречу стеклу
    if (const ph::JoltContact* j = contact.jolt())
    {
        dxGeomUserData* self = bo1 ? j->data1 : j->data2;
        if (!self || !self->ph_ref_object)
            return;
        ICollisionDamageReceiver* receiver = self->ph_ref_object->ObjectPhCollisionDamageReceiver();
        if (!receiver)
            return;
        // нормаль контакта ODE - от второго к первому
        const Fvector to_self = bo1 ? j->normal : Fvector().invert(j->normal);
        const Fvector& v = bo1 ? j->velocity2 : j->velocity1;
        const float m = bo1 ? j->mass2 : j->mass1;
        const float approach = std::max(0.f, v.dotproduct(to_self));
        const float energy = m * approach * approach * 0.5f;
        Fvector pos = j->position;
        receiver->CollisionHit(u16(-1), u16(-1), energy, to_self, pos);
        static u32 logged = 0;
        if (logged < 8 && energy > 50.f)
        {
            ++logged;
            DiagMsg("~ [ph] jolt glass hit: [%s] energy %.0f J (mass %.1f, %.1f m/s)", self->ph_ref_object->ObjectName(),
                energy, m, approach);
        }
        return;
    }
    // net743 (P9.4d): контакта ODE больше нет
}

// net402 (T2, doc/threads_plan.md): урон от удара (CollisionHit -> GE_HIT) и стекло (поля объекта) - последствия:
// мир Jolt с потоками решателя зовёт их после шага на главном потоке
static const bool s_damage_after_step = ph_contact_callback_after_step(DamageReceiverCollisionCallback);
static const bool s_glass_after_step = ph_contact_callback_after_step(BreakableObjectCollisionCallback);
