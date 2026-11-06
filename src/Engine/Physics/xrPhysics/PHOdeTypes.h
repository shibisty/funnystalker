#pragma once
// net743 (P9.4d): ODE удалён. Что осталось от него в коде X-Ray - простые типы (dReal, dVector3, dMatrix3),
// структура контакта dContact (данные: урон по контакту у персонажа, ElevatorState), непрозрачные указатели
// dGeomID/dBodyID в старых сигнатурах интерфейсов и арифметика векторов (dDOT, dCROSS, dFabs). Без поведения:
// ни тел, ни геометрий, ни мира ODE больше нет
#include <cmath>
#include <limits>

typedef float dReal;
typedef dReal dVector3[4];
typedef dReal dVector4[4];
typedef dReal dMatrix3[4 * 3];
typedef dReal dMatrix4[4 * 4];
typedef dReal dQuaternion[4];

struct dxGeom;
struct dxBody;
struct dxSpace;
struct dxWorld;
struct dxJoint;
struct dxJointGroup;
typedef dxGeom* dGeomID;
typedef dxBody* dBodyID;
typedef dxSpace* dSpaceID;
typedef dxWorld* dWorldID;
typedef dxJoint* dJointID;
typedef dxJointGroup* dJointGroupID;

#ifndef dInfinity
#define dInfinity (std::numeric_limits<dReal>::infinity())
#endif

inline dReal dFabs(dReal x) { return std::fabs(x); }
inline dReal dSqrt(dReal x) { return std::sqrt(x); }
inline dReal dRecipSqrt(dReal x) { return 1.f / std::sqrt(x); }
inline dReal dSin(dReal x) { return std::sin(x); }
inline dReal dCos(dReal x) { return std::cos(x); }

#define dDOT(a, b) ((a)[0] * (b)[0] + (a)[1] * (b)[1] + (a)[2] * (b)[2])
#define dDOT14(a, b) ((a)[0] * (b)[0] + (a)[1] * (b)[4] + (a)[2] * (b)[8])
#define dDOT41(a, b) ((a)[0] * (b)[0] + (a)[4] * (b)[1] + (a)[8] * (b)[2])
#define dDOT44(a, b) ((a)[0] * (b)[0] + (a)[4] * (b)[4] + (a)[8] * (b)[8])
#define dCROSS(a, op, b, c)                                \
    do                                                     \
    {                                                      \
        (a)[0] op((b)[1] * (c)[2] - (b)[2] * (c)[1]);      \
        (a)[1] op((b)[2] * (c)[0] - (b)[0] * (c)[2]);      \
        (a)[2] op((b)[0] * (c)[1] - (b)[1] * (c)[0]);      \
    } while (0)

struct dSurfaceParameters
{
    int mode;
    dReal mu;
    dReal mu2;
    dReal bounce;
    dReal bounce_vel;
    dReal soft_erp;
    dReal soft_cfm;
    dReal motion1, motion2;
    dReal slip1, slip2;
};

struct dContactGeom
{
    dVector3 pos;
    dVector3 normal;
    dReal depth;
    dGeomID g1, g2;
};

struct dContact
{
    dSurfaceParameters surface;
    dContactGeom geom;
    dVector3 fdir1;
};
