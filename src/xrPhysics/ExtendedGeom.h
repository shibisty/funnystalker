#pragma once

#include "PHObject.h"

#include <ode/common.h>
#include <ode/collision.h>
#include "PhysicsCommon.h"
#include "MathUtils.h"
#ifdef DEBUG
#include "debug_output.h"
#endif

#ifdef DEBUG
// extern	u32				dbg_total_saved_tries					;
#endif
class IPhysicsShellHolder;

#include "PhysicsGeomData.h" // net238: CObjectContactCallback и dxGeomUserData переехали туда

IC dxGeomUserData* dGeomGetUserData(dxGeom* geom) { return (dxGeomUserData*)dGeomGetData(geom); }

// net238: ContactCallbackFun (следы, частицы, звук удара о статику) - точка контакта за ph::ContactGeom
IC void call_contact_callback(dxGeomUserData* ud, CDB::TRI* T, dContactGeom* c)
{
    ph::ContactGeom contact(c);
    ud->callback(T, contact);
}
// XRPHYSICS_API dxGeomUserData* PHGeomGetUserData( dxGeom* geom );

IC dGeomID retrieveGeom(dGeomID geom)
{
    if (dGeomGetClass(geom) == dGeomTransformClass)
        return dGeomTransformGetGeom(geom);
    else
        return geom;
}
XRPHYSICS_API dxGeomUserData* PHRetrieveGeomUserData(dGeomID geom);
IC dxGeomUserData* retrieveGeomUserData(dGeomID geom)
{
    return dGeomGetUserData(retrieveGeom(geom));
    // if(dGeomGetClass(geom)==dGeomTransformClass)
    //	return dGeomGetUserData(dGeomTransformGetGeom(geom));
    // else
    //	return dGeomGetUserData(geom);
}

XRPHYSICS_API void get_user_data(dxGeomUserData*& gd1, dxGeomUserData*& gd2, bool bo1, const dContactGeom& geom);

// net237 (P1.1): контакт ODE за ph::Contact - только внутри xrPhysics
IC dContact& ode_contact(ph::Contact& c)
{
    VERIFY2(!c.jolt(), "ode_contact on a jolt contact"); // net246: колбэк ODE получил контакт Jolt
    return *static_cast<dContact*>(c.native());
}
IC const dContact& ode_contact(const ph::Contact& c)
{
    VERIFY2(!c.jolt(), "ode_contact on a jolt contact");
    return *static_cast<const dContact*>(c.native());
}

IC IPhysicsShellHolder* retrieveRefObject(dGeomID geom)
{
    dxGeomUserData* ud = dGeomGetUserData(retrieveGeom(geom));
    if (ud)
        return ud->ph_ref_object;
    else
        return NULL;
}
IC void dGeomCreateUserData(dxGeom* geom)
{
    if (!geom)
        return;
    dGeomSetData(geom, xr_new<dxGeomUserData>());
    (dGeomGetUserData(geom))->pushing_neg = false;
    (dGeomGetUserData(geom))->pushing_b_neg = false;
    (dGeomGetUserData(geom))->b_static_colide = true;

    (dGeomGetUserData(geom))->last_pos[0] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[1] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[2] = -dInfinity;

    (dGeomGetUserData(geom))->ph_object = NULL;
    (dGeomGetUserData(geom))->material = 0;
    (dGeomGetUserData(geom))->tri_material = 0;
    (dGeomGetUserData(geom))->callback = NULL;
    (dGeomGetUserData(geom))->object_callbacks = NULL;
    (dGeomGetUserData(geom))->ph_ref_object = NULL;
    (dGeomGetUserData(geom))->element_position = u16(-1);
    (dGeomGetUserData(geom))->bone_id = u16(-1);
    (dGeomGetUserData(geom))->callback_data = NULL;

    (dGeomGetUserData(geom))->last_aabb_size.set(0, 0, 0);
    //((dxGeomUserData*)dGeomGetData(geom))->ContactsParameters::mu=1.f;
    //((dxGeomUserData*)dGeomGetData(geom))->ContactsParameters::damping=1.f;
    //((dxGeomUserData*)dGeomGetData(geom))->ContactsParameters::spring=1.f;
    //((dxGeomUserData*)dGeomGetData(geom))->ContactsParameters::bonce=0.f;
    //((dxGeomUserData*)dGeomGetData(geom))->ContactsParameters::bonce_vel=0.f;
}

IC void dGeomDestroyUserData(dxGeom* geom)
{
    if (!geom)
        return;
    dxGeomUserData* P = dGeomGetUserData(geom);
    if (P)
    {
#ifdef DEBUG
        debug_output().dbg_total_saved_tries() -= P->cashed_tries.size();
#endif
        P->cashed_tries.clear();
        xr_delete(P->object_callbacks);
    }
    xr_delete(P);
    dGeomSetData(geom, 0);
}

IC void dGeomUserDataSetCallbackData(dxGeom* geom, void* cd) { (dGeomGetUserData(geom))->callback_data = cd; }
IC void dGeomUserDataSetPhObject(dxGeom* geom, CPHObject* phObject) { (dGeomGetUserData(geom))->ph_object = phObject; }
IC void dGeomUserDataSetPhysicsRefObject(dxGeom* geom, IPhysicsShellHolder* phRefObject)
{
    (dGeomGetUserData(geom))->ph_ref_object = phRefObject;
}

IC void dGeomUserDataSetContactCallback(dxGeom* geom, ContactCallbackFun* callback)
{
    (dGeomGetUserData(geom))->callback = callback;
}

IC void dGeomUserDataSetObjectContactCallback(dxGeom* geom, ObjectContactCallbackFun* obj_callback)
{
    xr_delete((dGeomGetUserData(geom))->object_callbacks);
    if (obj_callback)
        (dGeomGetUserData(geom))->object_callbacks = xr_new<CObjectContactCallback>(obj_callback);
}

IC void dGeomUserDataAddObjectContactCallback(dxGeom* geom, ObjectContactCallbackFun* obj_callback)
{
    if ((dGeomGetUserData(geom))->object_callbacks)
    {
        (dGeomGetUserData(geom))->object_callbacks->Add(obj_callback);
    }
    else
        dGeomUserDataSetObjectContactCallback(geom, obj_callback);
}

IC void dGeomUserDataRemoveObjectContactCallback(dxGeom* geom, ObjectContactCallbackFun* obj_callback)
{
    CObjectContactCallback::RemoveCallback((dGeomGetUserData(geom))->object_callbacks, (obj_callback));
}

// XRPHYSICS_API bool dGeomUserDataHasCallback(dxGeom* geom,ObjectContactCallbackFun	*obj_callback);

IC void dGeomUserDataSetElementPosition(dxGeom* geom, u16 e_pos) { (dGeomGetUserData(geom))->element_position = e_pos; }
IC void dGeomUserDataSetBoneId(dxGeom* geom, u16 bone_id) { (dGeomGetUserData(geom))->bone_id = bone_id; }
IC void dGeomUserDataResetLastPos(dxGeom* geom)
{
    (dGeomGetUserData(geom))->last_pos[0] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[1] = -dInfinity;
    (dGeomGetUserData(geom))->last_pos[2] = -dInfinity;
    (dGeomGetUserData(geom))->pushing_neg = false;
    (dGeomGetUserData(geom))->pushing_b_neg = false;
    (dGeomGetUserData(geom))->b_static_colide = true;

    (dGeomGetUserData(geom))->last_aabb_size.set(0, 0, 0);
}
IC void dGeomUserDataClearCashedTries(dxGeom* geom)
{
    dxGeomUserData* P = dGeomGetUserData(geom);

#ifdef DEBUG
    debug_output().dbg_total_saved_tries() -= P->cashed_tries.size();
#endif
    P->cashed_tries.clear();
    P->last_aabb_size.set(0.f, 0.f, 0.f);
}
// net238: IsCyliderContact - в PhysicsContact.h
