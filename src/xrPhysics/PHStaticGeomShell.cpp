#include "StdAfx.h"
#include "PHStaticGeomShell.h"
#include "SpaceUtils.h"

#include "IPhysicsShellHolder.h"
#include "PHCharacter.h"
#include "IClimableObject.h"

#include "Include/xrRender/Kinematics.h"
#include "PHCollideValidator.h"
#include "xrEngine/xr_object.h"
#include "xrCore/Animation/Bone.hpp"
#include "PHJoltWorld.h" // net300

void CPHStaticGeomShell::get_spatial_params()
{
    Fvector AABB;
    spatialParsFromDGeom(dSpacedGeometry(), spatial.sphere.P, AABB, spatial.sphere.R);
}

void CPHStaticGeomShell::PhDataUpdate(dReal step)
{
    Island().Step(step);
    Island().Unmerge();
    PhysicsRefObject()->enable_notificate();
    CPHUpdateObject::Deactivate();
}
void CPHStaticGeomShell::Activate(const Fmatrix& form)
{
    build();
    setStaticForm(form);
    get_spatial_params();
    spatial_register();
}

void CPHStaticGeomShell::Deactivate()
{
    JoltDetach(); // net300
    spatial_unregister();
    CPHUpdateObject::Deactivate();
    destroy();
}

CPHStaticGeomShell::CPHStaticGeomShell() { spatial.type |= STYPE_PHYSIC; }

// net300 (P5): стекло (breakable_object) - статическая оболочка ODE. Предметы, трупы и персонажи
// теперь в мире Jolt и проходили сквозь целое стекло, не разбивая его: тот же бокс - неподвижным
// телом Jolt с тем же колбэком объекта (BreakableObjectCollisionCallback понимает контакт Jolt)
void CPHStaticGeomShell::JoltAttach(IPhysicsShellHolder* obj, const Fvector& half, ObjectContactCallbackFun* callback)
{
    CPHJoltWorld* jolt = ph_jolt_world();
    if (!jolt || !obj)
        return;
    m_jolt_body = jolt->AddStaticBox(obj, obj->ObjectXFORM(), half, ul_material, callback).value;
}

void CPHStaticGeomShell::JoltDetach()
{
    if (m_jolt_body == u32(-1))
        return;
    if (CPHJoltWorld* jolt = ph_jolt_world())
    {
        ph::BodyId id;
        id.value = m_jolt_body;
        jolt->RemoveStaticBox(id);
    }
    m_jolt_body = u32(-1);
}
void cb(CBoneInstance* B) {}
// net325 (P8): при мире Jolt статическая оболочка без геометрии ODE - стекло живёт боксом Jolt
// (JoltAttach, net300), лестница - в списке лестниц Jolt (AddLadder, net306); с ними в ODE давно
// никто не сталкивается (персонажи без тела ODE, net324). С -ph_ode - как было
static bool static_shell_ode_less()
{
    if (!ph_backend_jolt() || !ph_jolt_world())
        return false;
    static bool reported = false;
    if (!reported)
    {
        reported = true;
        Msg("* [ph] static shells (glass, ladders) without ODE geometry (net325)");
    }
    return true;
}

void P_BuildStaticGeomShell(CPHStaticGeomShell* pUnbrokenObject, IPhysicsShellHolder* obj,
    ObjectContactCallbackFun* object_contact_callback, const Fobb& b)
{
    if (!static_shell_ode_less())
    {
        pUnbrokenObject->add_Box(b);
        pUnbrokenObject->Activate(obj->ObjectXFORM());
    }

    pUnbrokenObject->set_PhysicsRefObject(obj);
    // m_pUnbrokenObject->SetPhObjectInGeomData(m_pUnbrokenObject);
    pUnbrokenObject->set_ObjectContactCallback(object_contact_callback);
    CPHCollideValidator::SetNonDynamicObject(*pUnbrokenObject);
}
CPHStaticGeomShell* P_BuildStaticGeomShell(
    IPhysicsShellHolder* obj, ObjectContactCallbackFun* object_contact_callback, const Fobb& b)
{
    CPHStaticGeomShell* pUnbrokenObject = xr_new<CPHStaticGeomShell>();
    P_BuildStaticGeomShell(pUnbrokenObject, obj, object_contact_callback, b);
    return pUnbrokenObject;
}

IPHStaticGeomShell* P_BuildStaticGeomShell(IPhysicsShellHolder* obj, ObjectContactCallbackFun* object_contact_callback)
{
    Fobb b;
    // IRenderVisual* V=obj->ObjectVisual();
    // R_ASSERT2(V,"need visual to build");
    IKinematics* K = obj->ObjectKinematics();
    R_ASSERT2(K, "need visual to build");
    K->CalculateBones(TRUE); //. bForce - was TRUE

    // V->getVisData().box.getradius	(b.m_halfsize);
    K->GetBox().getradius(b.m_halfsize);

    b.xform_set(Fidentity);
    CPHStaticGeomShell* pUnbrokenObject = P_BuildStaticGeomShell(obj, object_contact_callback, b);
    pUnbrokenObject->JoltAttach(obj, b.m_halfsize, object_contact_callback); // net300

    // IKinematics* K=smart_cast<IKinematics*>(V); VERIFY(K);
    K->CalculateBones(TRUE);
    for (u16 k = 0; k < K->LL_BoneCount(); k++)
    {
        K->LL_GetBoneInstance(k).set_callback(bctPhysics, cb, K->LL_GetBoneInstance(k).callback_param(), TRUE);
        // K->LL_GetBoneInstance(k).Callback_overwrite = TRUE;
        // K->LL_GetBoneInstance(k).Callback = cb;
    }
    return pUnbrokenObject;
}

void DestroyStaticGeomShell(IPHStaticGeomShell*& UnbrokenObject)
{
    if (!UnbrokenObject)
        return;
    CPHStaticGeomShell* gs = static_cast<CPHStaticGeomShell*>(UnbrokenObject);
    gs->Deactivate();
    xr_delete(gs);
    UnbrokenObject = 0;
}

class IClimableObject;
class CPHLeaderGeomShell : public CPHStaticGeomShell
{
    IClimableObject* m_pClimable;

public:
    CPHLeaderGeomShell(IClimableObject* climable);
    ~CPHLeaderGeomShell() override;
    void near_callback(CPHObject* obj);
};

IPHStaticGeomShell* P_BuildLeaderGeomShell(IClimableObject* obj, ObjectContactCallbackFun* callback, const Fobb& b)
{
    CPHLeaderGeomShell* pStaticShell = xr_new<CPHLeaderGeomShell>(obj);
    P_BuildStaticGeomShell(smart_cast<CPHStaticGeomShell*>(pStaticShell), smart_cast<IPhysicsShellHolder*>(obj), 0, b);
    pStaticShell->SetMaterial(obj->Material());
    pStaticShell->set_ObjectContactCallback(callback);
    // net306: и в список лестниц Jolt - персонажи на Jolt узнают о ней оттуда
    if (CPHJoltWorld* jolt = ph_jolt_world())
        jolt->AddLadder(obj, smart_cast<IPhysicsShellHolder*>(obj)->ObjectXFORM(), b.m_halfsize);
    return pStaticShell;
}
CPHLeaderGeomShell::~CPHLeaderGeomShell()
{
    if (CPHJoltWorld* jolt = ph_jolt_world())
        jolt->RemoveLadder(m_pClimable);
}

CPHLeaderGeomShell::CPHLeaderGeomShell(IClimableObject* climable) { m_pClimable = climable; }
void CPHLeaderGeomShell::near_callback(CPHObject* obj)
{
    if (obj && obj->CastType() == CPHObject::tpCharacter)
    {
        CPHCharacter* ch = static_cast<CPHCharacter*>(obj);
        ch->SetElevator(m_pClimable);
    }
}
