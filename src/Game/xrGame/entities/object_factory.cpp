////////////////////////////////////////////////////////////////////////////
//	Module 		: object_factory.cpp
//	Created 	: 27.05.2004
//  Modified 	: 27.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Object factory
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "object_factory.h"
#include "Core/xrCore/common/object_broker.h"

XRGAMEPLAY_DATA CObjectFactory* g_object_factory = nullptr;

CObjectFactory::CObjectFactory()
{
    ZoneScoped;
    m_actual = false;
    register_classes();
}

CObjectFactory::~CObjectFactory() { delete_data(m_clsids); }
void CObjectFactory::init()
{
    ZoneScoped;
    register_script_classes();
}

// net1248 (G1b.15): методы с телами в домене - через object_factory_hooks (фабрика создаётся лениво, после регистрации)
void CObjectFactory::register_classes() { (this->*object_factory_hooks.register_classes)(); }
#ifndef MASTER_GOLD
void CObjectFactory::on_tool_frame() { (this->*object_factory_hooks.on_tool_frame)(); }
void CObjectFactory::init_spawn_data() { (this->*object_factory_hooks.init_spawn_data)(); }
#endif
