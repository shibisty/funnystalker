#pragma once
// net743 (P9.4d): из коллайдера ODE (tri-colliderknoopc) осталось только то, чем пользуется проба ступени
// персонажа (test_sides в PHSimpleCharacter.cpp): треугольник статики уровня, его стороны и нормаль
#include "PHOdeTypes.h"
#include "MathUtils.h"
#include "Engine/xrEngine/xr_area.h"

struct Triangle
{
    dVector3 side0;
    dVector3 side1;
    dVector3 norm;
    dReal dist;
    dReal pos;
    dReal depth;
    CDB::TRI* T;
    Triangle()
    {
        T = nullptr;
#ifdef DEBUG
        depth = -dInfinity;
        dist = -dInfinity;
#endif
    }
};

ICF void GetNormal(CDB::TRI* XTri, Fvector& n, const Fvector* V_array)
{
    Fvector sd1;
    sd1.sub(V_array[XTri->verts[1]], V_array[XTri->verts[0]]);
    Fvector sd2;
    sd2.sub(V_array[XTri->verts[2]], V_array[XTri->verts[1]]);
    n.crossproduct(sd1, sd2);
}
ICF void CalculateInitTriangle(CDB::TRI* XTri, Triangle& triangle, const Fvector* V_array)
{
    const float* VRT[3] = {
        (dReal*)&V_array[XTri->verts[0]], (dReal*)&V_array[XTri->verts[1]], (dReal*)&V_array[XTri->verts[2]]};
    dVectorSub(triangle.side0, VRT[1], VRT[0]);
    dVectorSub(triangle.side1, VRT[2], VRT[1]);
    triangle.T = XTri;
    dCROSS(triangle.norm, =, triangle.side0, triangle.side1);
    cast_fv(triangle.norm).normalize();
    triangle.pos = dDOT(VRT[0], triangle.norm);
}
