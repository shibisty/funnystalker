#include "StdAfx.h"
#include "CustomZone.h" // net1295 (G4.21): класса CNoGravityZone нет - невесомость у CCustomZone (m_no_gravity)
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "objects/base/entity_alive.h"
#include "physics/character/PHMovementControl.h"

#include "physics/character/CharacterPhysicsSupport.h"
// extern CPHWorld	*ph_world;
#include "Engine/Physics/xrPhysics/IPHWorld.h"
void CCustomZone::switch_gravity(SZoneObjectInfo& io, bool val)
{
    if (io.object->getDestroy())
        return;
    CPhysicsShellHolder* sh = smart_cast<CPhysicsShellHolder*>(io.object);
    if (!sh)
        return;
    CPhysicsShell* shell = sh->PPhysicsShell();
    if (shell && shell->isActive())
    {
        shell->set_ApplyByGravity(val);
        if (!val && shell->get_ApplyByGravity())
        {
            CPhysicsElement* e = shell->get_ElementByStoreOrder(u16(Random.randI(0, shell->get_ElementsNumber())));
            if (e->isActive())
            {
                e->applyImpulseTrace(Fvector().random_point(e->getRadius()), Fvector().random_dir(),
                    shell->getMass() * physics_world()->Gravity() * fixed_step, e->m_SelfID);
            }
        }
        // shell->SetAirResistance(0.f,0.f);
        // shell->set_DynamicScales(1.f);
        return;
    }
    if (!io.nonalive_object)
    {
        CEntityAlive* ea = smart_cast<CEntityAlive*>(io.object);
        CPHMovementControl* mc = ea->character_physics_support()->movement();
        mc->SetApplyGravity(BOOL(val));
        mc->SetForcedPhysicsControl(!val);
        if (!val && mc->Environment() == CPHMovementControl::peOnGround)
        {
            Fvector gn;
            mc->GroundNormal(gn);
            mc->ApplyImpulse(gn, mc->GetMass() * physics_world()->Gravity() * fixed_step);
        }
    }
}
