////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_explosive.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger explosive class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "objects/base/GameObject.h"
#include "inventory/weapon_api.h" // net1210: IExplosiveSource вместо CExplosive

class CGameObject;
class CAI_Stalker;

class CDangerExplosive
{
public:
    const IExplosiveSource* m_grenade;
    const CGameObject* m_game_object;
    CAI_Stalker* m_reactor;
    u32 m_time;

public:
    IC CDangerExplosive(const IExplosiveSource* grenade, const CGameObject* game_object, CAI_Stalker* reactor, u32 time);
    IC bool operator==(const IExplosiveSource* grenade) const;
    bool operator==(const u16& id) const;
};

#include "danger_explosive_inline.h"
