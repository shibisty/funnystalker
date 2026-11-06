#pragma once
// net743 (P9.4d): статическая оболочка без ODE (геометрии, объекта мира ODE) - стекло живёт боксом Jolt
// (JoltAttach, net300), лестница - в списке лестниц Jolt (AddLadder, net306)
#include "IPHStaticGeomShell.h"
#include "Core/xrCore/_vector3d.h"

class IPhysicsShellHolder;
class CPHStaticGeomShell : public IPHStaticGeomShell
{
public:
    void Deactivate();
    // net300 (P5): бокс оболочки - в мире Jolt (стекло: тела Jolt о него бьются и бьют его)
    void JoltAttach(IPhysicsShellHolder* obj, const Fvector& half, ObjectContactCallbackFun* callback);
    void JoltDetach();

private:
    u32 m_jolt_body{u32(-1)}; // ph::BodyId в мире Jolt

public:
    CPHStaticGeomShell() = default;
    ~CPHStaticGeomShell() override = default;
};
