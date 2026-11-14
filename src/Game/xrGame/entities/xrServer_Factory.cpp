////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Factory.cpp
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//	Description : Server objects factory
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1257
#include "object_factory.h"

XRGAMEPLAY_API CSE_Abstract* F_entity_Create(LPCSTR section)
{
    return object_factory().server_object(pSettings->r_clsid(section, "class"), section);
}

XRGAMEPLAY_API CSE_Abstract* F_entity_Create(LPCSTR section, bool no_assert)
{
    return object_factory().server_object(pSettings->r_clsid(section, "class"), section, no_assert);
}
