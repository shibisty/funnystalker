#include "StdAfx.h"

#include "icollisiondamagereceiver.h"
#include "IPhysicsShellHolder.h"

#include "ExtendedGeom.h"
#include "MathUtilsOde.h"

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
            Msg("~ [ph] jolt collision damage: [%s] bone %u, energy %.0f J", self->ph_ref_object->ObjectName(),
                u32(self->bone_id), energy);
        }
        return;
    }
    dContact& c = ode_contact(contact); // net237: колбэк внутри xrPhysics - контакт ODE
    if (material_1->Flags.test(SGameMtl::flPassable) || material_2->Flags.test(SGameMtl::flPassable))
        return;
    dBodyID b1 = dGeomGetBody(c.geom.g1);
    dBodyID b2 = dGeomGetBody(c.geom.g2);
    dxGeomUserData* ud_self = bo1 ? retrieveGeomUserData(c.geom.g1) : retrieveGeomUserData(c.geom.g2);
    dxGeomUserData* ud_damager = bo1 ? retrieveGeomUserData(c.geom.g2) : retrieveGeomUserData(c.geom.g1);

    SGameMtl* material_self = bo1 ? material_1 : material_2;
    SGameMtl* material_damager = bo1 ? material_2 : material_1;
    VERIFY(ud_self);
    IPhysicsShellHolder* o_self = ud_self->ph_ref_object;
    IPhysicsShellHolder* o_damager = NULL;
    if (ud_damager)
        o_damager = ud_damager->ph_ref_object;
    u16 source_id = o_damager ? o_damager->ObjectID() : u16(-1);

    // CPHCollisionDamageReceiver	*dr	= static_cast<CPhysicsShellHolder*>( o_self )->PHCollisionDamageReceiver();
    ICollisionDamageReceiver* dr = (o_self)->ObjectPhCollisionDamageReceiver();
    VERIFY2(dr, "wrong callback");

    float damager_material_factor = material_damager->fBounceDamageFactor;

    if (ud_damager && ud_damager->ph_object && ud_damager->ph_object->CastType() == CPHObject::tpCharacter)
        o_damager->BonceDamagerCallback(damager_material_factor);

    // CCharacterPhysicsSupport* phs=static_cast<CPhysicsShellHolder*>(o_damager)->character_physics_support();
    // if(phs->IsSpecificDamager())damager_material_factor=phs->BonceDamageFactor();

    float dfs = (material_self->fBounceDamageFactor + damager_material_factor);
    if (fis_zero(dfs))
        return;
    Fvector dir;
    dir.set(*(Fvector*)c.geom.normal);
    Fvector pos;
    pos.sub(*(Fvector*)c.geom.pos,
        *(Fvector*)dGeomGetPosition(bo1 ? c.geom.g1 : c.geom.g2)); // it is not true pos in bone space

    dr->CollisionHit(
        source_id, ud_self->bone_id, E_NL(b1, b2, c.geom.normal) * damager_material_factor / dfs, dir, pos);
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
            Msg("~ [ph] jolt glass hit: [%s] energy %.0f J (mass %.1f, %.1f m/s)", self->ph_ref_object->ObjectName(),
                energy, m, approach);
        }
        return;
    }
    dContact& c = ode_contact(contact); // net237: колбэк внутри xrPhysics - контакт ODE
    dxGeomUserData* usr_data_1 = retrieveGeomUserData(c.geom.g1);
    dxGeomUserData* usr_data_2 = retrieveGeomUserData(c.geom.g2);
    VERIFY(usr_data_1);
    VERIFY(usr_data_2);
    // CBreakableObject* this_object	= 0;
    ICollisionDamageReceiver* damag_receiver = 0;

    dBodyID body = 0;
    float norm_sign = 0;

    if (bo1)
    {
        VERIFY(usr_data_1->ph_ref_object);
        damag_receiver = usr_data_1->ph_ref_object->ObjectPhCollisionDamageReceiver();
        body = dGeomGetBody(c.geom.g2);
        norm_sign = -1.f;
    }
    else
    {
        VERIFY(usr_data_2->ph_ref_object);
        damag_receiver = usr_data_2->ph_ref_object->ObjectPhCollisionDamageReceiver();
        body = dGeomGetBody(c.geom.g1);
        norm_sign = 1.f;
    }
    VERIFY(damag_receiver);

    /*

        CBreakableObject* this_object1	= 0;
        CBreakableObject* this_object2	= 0;
        VERIFY( usr_data_1 );
        VERIFY( usr_data_2 );
        this_object1 = smart_cast<CBreakableObject*>( usr_data_1->ph_ref_object );
        this_object2 = smart_cast<CBreakableObject*>( usr_data_2->ph_ref_object );
        if(
            usr_data_1&&
            usr_data_1->ph_ref_object&&
            this_object1
            )
        {
                body=dGeomGetBody(c.geom.g2);
                if(!body) return;
                this_object = this_object1;
                norm_sign=-1.f;
        }
        else if(
            usr_data_2&&
            usr_data_2->ph_ref_object&&
            this_object2
            )
        {
                body=dGeomGetBody(c.geom.g1);
                if(!body) return;
                this_object = this_object2;
                norm_sign=1.f;
        }
        else return;

        */
    // if(!this_object->m_pUnbrokenObject) return;

    float c_damage = E_NlS(body, c.geom.normal, norm_sign);
    Fvector dir =
        Fvector().set(-c.geom.normal[0] * norm_sign, -c.geom.normal[1] * norm_sign, -c.geom.normal[2] * norm_sign);
    Fvector pos = Fvector().set(c.geom.pos[0], c.geom.pos[1], c.geom.pos[2]);

    damag_receiver->CollisionHit(u16(-1), u16(-1), c_damage, dir, pos);

    // VERIFY( this_object->m_pUnbrokenObject );

    // if(this_object->m_damage_threshold<c_damage&&
    //	this_object->m_max_frame_damage<c_damage
    //	){
    //		this_object->b_resived_damage=true;
    //		this_object->m_max_frame_damage=c_damage;
    //		//this_object->m_contact_damage_pos.set(c.geom.pos[0],c.geom.pos[1],c.geom.pos[2]);
    //		this_object->m_contact_damage_pos.set( pos );
    //		//this_object->m_contact_damage_dir.set(-c.geom.normal[0]*norm_sign,-c.geom.normal[1]*norm_sign,-c.geom.normal[2]*norm_sign);
    //		this_object->m_contact_damage_dir.set( dir );
    //	}
}

// net402 (T2, doc/threads_plan.md): урон от удара (CollisionHit -> GE_HIT) и стекло (поля объекта) - последствия:
// мир Jolt с потоками решателя зовёт их после шага на главном потоке
static const bool s_damage_after_step = ph_contact_callback_after_step(DamageReceiverCollisionCallback);
static const bool s_glass_after_step = ph_contact_callback_after_step(BreakableObjectCollisionCallback);
