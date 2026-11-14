////////////////////////////////////////////////////////////////////////////
//	Module 		: object_item_script.h
//	Created 	: 27.05.2004
//  Modified 	: 30.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Object item script class
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "object_factory_space.h"
#include "object_item_abstract.h"
#include "Engine/xrEngine/script/Functor.hpp"

class XRGAMEPLAY_API CObjectItemScript : public CObjectItemAbstract
{
protected:
    typedef CObjectItemAbstract inherited;

protected:
    mutable luabind::functor<ObjectFactory::ClientObjectBaseClass*, luabind::policy::adopt<0>> m_client_creator;
    mutable luabind::functor<ObjectFactory::ServerObjectBaseClass*, luabind::policy::adopt<0>> m_server_creator;

    // Ближайшие C++ предки скриптовых классов (cse_alife_smart_zone для
    // se_smart_terrain и т.п.). Клиент-марионетка создаёт объекты из них,
    // минуя Lua-часть: её STATE_Read/net_spawn рассчитаны на хост с A-Life.
    mutable luabind::functor<ObjectFactory::ClientObjectBaseClass*, luabind::policy::adopt<0>> m_client_cpp_creator;
    mutable luabind::functor<ObjectFactory::ServerObjectBaseClass*, luabind::policy::adopt<0>> m_server_cpp_creator;
    mutable bool m_cpp_creators_resolved = false;
    void resolve_cpp_creators() const;
    static luabind::object nearest_cpp_class(luabind::object const& lua_class);

    static bool s_cpp_bases_only;

public:
    // Режим клиента-марионетки: скриптовые классы подменяются их C++ предками.
    static void cpp_bases_only(bool on) { s_cpp_bases_only = on; }
    static bool cpp_bases_only() { return s_cpp_bases_only; }

    CObjectItemScript(luabind::object client_creator,luabind::object server_creator,
        const CLASS_ID& clsid, LPCSTR script_clsid);

    CObjectItemScript(luabind::object creator, const CLASS_ID& clsid, LPCSTR script_clsid);
    virtual ObjectFactory::ClientObjectBaseClass* client_object() const;

    virtual ObjectFactory::ServerObjectBaseClass* server_object(LPCSTR section) const;
};
