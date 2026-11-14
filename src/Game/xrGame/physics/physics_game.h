#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
extern XRGAMEPLAY_DATA ContactCallbackFun* ContactShotMark;
extern ContactCallbackFun* CharacterContactShotMark;
// net252: удар предметом Jolt по персонажу - урон и толчок (IPHWorld::set_character_impact_callback)
void CharacterObjectImpact(IPhysicsShellHolder* character, IPhysicsShellHolder* object, float contact_speed,
    const Fvector& position, const Fvector& dir, float impulse);
