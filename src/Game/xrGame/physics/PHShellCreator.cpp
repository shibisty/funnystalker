#include "StdAfx.h"
#include "PHShellCreator.h"
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "Engine/Physics/xrPhysics/PHItemShell.h" // net245
#include "objects/base/GameObject.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "Engine/xrEngine/api/render/Kinematics.h"

void CPHShellSimpleCreator::CreatePhysicsShell()
{
    CPhysicsShellHolder* owner = smart_cast<CPhysicsShellHolder*>(this);
    VERIFY(owner);
    if (!owner->Visual())
        return;

    IKinematics* pKinematics = smart_cast<IKinematics*>(owner->Visual());
    VERIFY(pKinematics);

    if (owner->PPhysicsShell())
        return;

    phys_shell_verify_object_model(*owner);

    owner->PPhysicsShell() = P_create_ItemShell(pKinematics); // net245: Jolt при ph_backend jolt
#ifdef DEBUG
    owner->PPhysicsShell()->dbg_obj = owner;
#endif
    owner->m_pPhysicsShell->build_FromKinematics(pKinematics, 0);

    owner->PPhysicsShell()->set_PhysicsRefObject(owner);
    // m_pPhysicsShell->SmoothElementsInertia(0.3f);
    owner->PPhysicsShell()->mXFORM.set(owner->XFORM());
    owner->PPhysicsShell()->SetAirResistance(0.001f, 0.02f);
}
