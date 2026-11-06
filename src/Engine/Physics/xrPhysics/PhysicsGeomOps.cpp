#include "StdAfx.h"
// net240 (P1.6): см. PhysicsGeomOps.h. net743 (P9.4d): геометрий ODE (CODEGeom) больше нет - у оболочек Jolt
// get_GeomByID/geometry(i) дают nullptr, действия игры над ними - пустые

#include "PhysicsGeomOps.h"

void PHGeomAddObjectContactCallback(CODEGeom* /*g*/, ObjectContactCallbackFun* /*callback*/) {}
void PHGeomGetXform(const CODEGeom* /*g*/, Fmatrix& form) { form.identity(); }
void PHGeomSetBoneId(CODEGeom* /*g*/, u16 /*bone_id*/) {}
void PHGeomDestroy(CODEGeom*& g) { g = nullptr; }
#ifdef DEBUG
void PHGeomDbgDraw(const CODEGeom* /*g*/, float /*scale*/, u32 /*color*/, Flags32 /*flags*/) {}
#endif
