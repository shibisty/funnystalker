#pragma once
extern ContactCallbackFun* ContactShotMark;
extern ContactCallbackFun* CharacterContactShotMark;
// net252: удар предметом Jolt по персонажу - урон и толчок (IPHWorld::set_character_impact_callback)
void CharacterObjectImpact(IPhysicsShellHolder* character, IPhysicsShellHolder* object, float contact_speed,
    const Fvector& position, const Fvector& dir, float impulse);
