#pragma once

#include "CycleConstStorage.h"
#include <ode/common.h>
#include "xrCore/_vector3d.h"
#include "xrCore/_quaternion.h"

class CPHInterpolation
{
public:
    CPHInterpolation();
    void SetBody(dBodyID body);
    // net324: position source without an ODE body (character on Jolt): a Fvector owned by the caller
    void SetPositionSource(const Fvector* pos);
    static const u16 PH_INTERPOLATION_POINTS = 2;
    void InterpolatePosition(Fvector& pos);
    void InterpolateRotation(Fmatrix& rot);
    void UpdatePositions();
    void UpdateRotations();
    void ResetPositions();
    void ResetRotations();
    void GetRotation(Fquaternion& q, u16 num);
    void GetPosition(Fvector& p, u16 num);
    void SetRotation(const Fquaternion& q, u16 num);
    void SetPosition(const Fvector& p, u16 num);

private:
    dBodyID m_body;
    const Fvector* m_pos_src{nullptr}; // net324
    const Fvector& SourcePosition() const;
    CCycleConstStorage<Fvector, PH_INTERPOLATION_POINTS> qPositions;
    CCycleConstStorage<Fquaternion, PH_INTERPOLATION_POINTS> qRotations;
};
