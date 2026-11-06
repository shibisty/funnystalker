#include "StdAfx.h"
#include "PHStaticGeomShell.h"

#include "IPhysicsShellHolder.h"
#include "IClimableObject.h"

#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/xrEngine/xr_object.h"
#include "Core/xrCore/Animation/Bone.hpp"
#include "Engine/xrEngine/materials/GameMtlLib.h"
#include "PHJoltWorld.h" // net300

void CPHStaticGeomShell::Deactivate() { JoltDetach(); } // net300

// net300 (P5): стекло (breakable_object) - статическая оболочка ODE. Предметы, трупы и персонажи
// теперь в мире Jolt и проходили сквозь целое стекло, не разбивая его: тот же бокс - неподвижным
// телом Jolt с тем же колбэком объекта (BreakableObjectCollisionCallback понимает контакт Jolt)
void CPHStaticGeomShell::JoltAttach(IPhysicsShellHolder* obj, const Fvector& half, ObjectContactCallbackFun* callback)
{
    CPHJoltWorld* jolt = ph_jolt_world();
    if (!jolt || !obj)
        return;
    // материал - как у прежней геометрии ODE (CPHGeometryOwner: objects\\small_box)
    static const u16 material = GMLib.GetMaterialIdx("objects" DELIMITER "small_box");
    m_jolt_body = jolt->AddStaticBox(obj, obj->ObjectXFORM(), half, material, callback).value;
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
    CPHStaticGeomShell* pUnbrokenObject = xr_new<CPHStaticGeomShell>(); // net743: без геометрии ODE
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
};

IPHStaticGeomShell* P_BuildLeaderGeomShell(IClimableObject* obj, ObjectContactCallbackFun* callback, const Fobb& b)
{
    CPHLeaderGeomShell* pStaticShell = xr_new<CPHLeaderGeomShell>(obj); // net743: без геометрии ODE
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
