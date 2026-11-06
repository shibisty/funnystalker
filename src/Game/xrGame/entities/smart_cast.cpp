////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cast.cpp
//	Created 	: 17.09.2004
//  Modified 	: 17.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Smart dynamic cast
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#ifndef PURE_DYNAMIC_CAST
#ifdef XRGAME_EXPORTS
#include "Engine/xrEngine/api/render/rendervisual.h"
#include "alife_space.h"
#include "physics/Hit.h"
#include "actor/Actor.h"
#include "ai/monsters/common/CustomMonster.h"
#include "ai/stalker/ai_stalker.h"
#include "Engine/UI/xrUI/Windows/UIWindow.h"
#include "zones/CustomZone.h"
#include "items/weapons/Weapon.h"
#include "effects/CameraEffector.h"
#endif
#include "xrServer_Objects_ALife_Monsters.h"
#endif

#undef SMART_CAST_H
#include "smart_cast.h"
