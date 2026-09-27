#include "StdAfx.h"
// net240 (P1.6): см. PhysicsGeomOps.h - тонкие обёртки над CODEGeom.

#include "PhysicsGeomOps.h"
#include "Geometry.h"

void PHGeomAddObjectContactCallback(CODEGeom* g, ObjectContactCallbackFun* callback) { g->add_obj_contact_cb(callback); }
void PHGeomGetXform(const CODEGeom* g, Fmatrix& form) { g->get_xform(form); }
void PHGeomSetBoneId(CODEGeom* g, u16 bone_id) { g->set_bone_id(bone_id); }
void PHGeomDestroy(CODEGeom*& g)
{
    g->destroy();
    xr_delete(g);
}
#ifdef DEBUG
void PHGeomDbgDraw(const CODEGeom* g, float scale, u32 color, Flags32 flags) { g->dbg_draw(scale, color, flags); }
#endif
