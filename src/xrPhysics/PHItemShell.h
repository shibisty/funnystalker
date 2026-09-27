#pragma once
// net245 (P2.3b): оболочка предмета - Jolt (ph_backend jolt и модель без суставов, см.
// PHJoltShell.h) или ODE (P_create_Shell). Зовёт CPHShellSimpleCreator (xrGame), дальше -
// как обычно: build_FromKinematics, Activate. Заголовок без типов ODE и Jolt.
#include "xrPhysics/xrPhysics.h"

class CPhysicsShell;
class IKinematics;

XRPHYSICS_API CPhysicsShell* P_create_ItemShell(IKinematics* K);
