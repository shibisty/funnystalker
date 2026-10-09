#include "StdAfx.h"
#include "PhysicsExternalCommon.h"
#include "PhysicsContact.h"
#include "PhysicsGeomData.h"

// net743 (P9.4d): контакт - только Jolt (точка контакта ODE удалена)
bool ContactShotMarkGetEffectPars(const ph::ContactGeom& contact, dxGeomUserData*& data, float& vel_cret, bool& b_invert_normal)
{
    if (const ph::JoltContact* j = contact.jolt()) // net246: первое тело - предмет Jolt
    {
        data = j->data1;
        vel_cret = j->vel_cret;
        b_invert_normal = false;
        return data != nullptr;
    }
    data = nullptr;
    vel_cret = 0.f;
    b_invert_normal = false;
    return false;
}
