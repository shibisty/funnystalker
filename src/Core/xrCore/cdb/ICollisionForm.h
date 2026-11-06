#pragma once

// Collision-form contract owned by xrCDB (architecture step 2c): the object
// space only needs a form it can ray-query and its owner as an opaque handle.
// The concrete forms (CCF_Skeleton / CCF_Shape / CCF_EventBox) stay in
// xrEngine/xr_collide_form.h.

#include "Core/xrCore/cdb/xr_collide_defs.h"
#include "Core/xrCore/_fbox.h"
#include "Core/xrCore/_sphere.h"

class IGameObject;

enum ECollisionFormType
{
    cftObject,
    cftShape
};

//----------------------------------------------------------------------
// Class : CXR_CFObject
// Purpose : stores collision form
//----------------------------------------------------------------------
class ICollisionForm
{
    friend class CObjectSpace;

protected:
    IGameObject* owner; // владелец
    u32 dwQueryID;

    Fbox bv_box; // (Local) BBox объекта
    Fsphere bv_sphere; // (Local) Sphere
private:
    ECollisionFormType m_type;

public:
    ICollisionForm(IGameObject* _owner, ECollisionFormType tp)
      : owner(_owner), m_type(tp)
    {
        bv_sphere.identity();
    }

    virtual ~ICollisionForm() = default;

    virtual bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) = 0;
    // virtual void _BoxQuery ( const Fbox& B, const Fmatrix& M, u32 flags) = 0;

    IC IGameObject* Owner() const { return owner; }
    const Fbox& getBBox() const { return bv_box; }
    float getRadius() const { return bv_sphere.R; }
    const Fsphere& getSphere() const { return bv_sphere; }
    ECollisionFormType Type() const { return m_type; }
};
