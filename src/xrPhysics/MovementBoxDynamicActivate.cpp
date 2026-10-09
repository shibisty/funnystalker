#include "StdAfx.h"

#include "MovementBoxDynamicActivate.h"

// net324: персонаж без тела ODE - пробы ODE нет; место под размер проверяет капсула Jolt (TryBoxJolt), когда она
// уже есть, а до первого шага - принимаем. net742 (P9.4c): проба шагами мира ODE (TTestDepthCallback,
// CutVelocity, усилия на тело) удалена
bool ActivateBoxDynamic(IPHMovementControl* mov_control, bool /*character_exist*/, u32 /*id*/, int /*num_it*/,
    int /*num_steps*/, float /*resolve_depth*/)
{
    VERIFY(mov_control);
    return true;
}
