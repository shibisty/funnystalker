#pragma once
// net743 (P9.4d): ODE удалён - здесь осталось общее для xrPhysics: оболочки (интерфейс), объекты мира,
// параметры, границы мира
#include "PHOdeTypes.h"
#include "PhysicsShell.h"
#include "PHObject.h"
#include "PHInterpolation.h"
#include "Core/xrCore/_cylinder.h"
#include "BlockAllocator.h"
#include "PhysicsCommon.h"
#include "PHWorld.h"
#include "phvalide.h"

extern Fbox phBoundaries;

IC bool PhOutOfBoundaries(const Fvector& v) { return v.y < phBoundaries.y1; }
