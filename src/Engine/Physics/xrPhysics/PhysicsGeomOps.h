#pragma once
// net240 (P1.6, doc/physics_plan.md §2.5): действия игры с геометрией решателя без
// Geometry.h (там ODE). Для игры CODEGeom - непрозрачный указатель: оружие в руках
// трупа (геометрии переносятся с оболочки оружия на кость), урон от столкновений.
#include "Engine/Physics/xrPhysics/PhysicsExternalCommon.h" // ObjectContactCallbackFun
#include "Core/xrCore/_flags.h"

class CODEGeom;

XRPHYSICS_API void PHGeomAddObjectContactCallback(CODEGeom* g, ObjectContactCallbackFun* callback);
XRPHYSICS_API void PHGeomGetXform(const CODEGeom* g, Fmatrix& form);
XRPHYSICS_API void PHGeomSetBoneId(CODEGeom* g, u16 bone_id);
XRPHYSICS_API void PHGeomDestroy(CODEGeom*& g); // destroy() и удаление
#ifdef DEBUG
XRPHYSICS_API void PHGeomDbgDraw(const CODEGeom* g, float scale, u32 color, Flags32 flags);
#endif
