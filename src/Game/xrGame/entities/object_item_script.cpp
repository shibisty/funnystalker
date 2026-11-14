////////////////////////////////////////////////////////////////////////////
//	Module 		: object_item_script.cpp
//	Created 	: 27.05.2004
//  Modified 	: 30.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Object item script class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "Engine/xrEngine/Engine.h"
#include "Engine/xrEngine/script/Functor.hpp"

#include "object_item_script.h"
#include "object_factory.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include <luabind/detail/class_rep.hpp>

bool CObjectItemScript::s_cpp_bases_only = false;

// Класс в Lua - userdata с class_rep внутри. Для Lua-класса идём по первому
// предку, пока не упрёмся в C++-класс (cse_alife_smart_zone, CSpaceRestrictor);
// его и возвращаем как конструктор. C++-класс или класс без предков - как есть.
luabind::object CObjectItemScript::nearest_cpp_class(luabind::object const& lua_class)
{
    using luabind::detail::class_rep;
    lua_State* L = lua_class.interpreter();
    lua_class.push(L);
    class_rep* crep = luabind::detail::is_class_rep(L, -1) ? static_cast<class_rep*>(lua_touserdata(L, -1)) : nullptr;
    lua_pop(L, 1);
    if (!crep)
        return lua_class;

    while (crep->get_class_type() == class_rep::lua_class)
    {
        if (crep->bases().empty())
            return lua_class;
        crep = crep->bases().front().base;
    }

    luabind::object cpp_class;
    if (!GEnv.ScriptEngine->function_object(crep->name(), cpp_class, LUA_TUSERDATA))
    {
        Msg("! object factory: C++ base class '%s' is not visible from Lua", crep->name());
        return lua_class;
    }
    return cpp_class;
}

void CObjectItemScript::resolve_cpp_creators() const
{
    if (m_cpp_creators_resolved)
        return;
    m_cpp_creators_resolved = true;
    m_client_cpp_creator = nearest_cpp_class(m_client_creator);
    m_server_cpp_creator = nearest_cpp_class(m_server_creator);
}

ObjectFactory::ClientObjectBaseClass* CObjectItemScript::client_object() const
{
    ObjectFactory::ClientObjectBaseClass* object = nullptr;
    try
    {
        if (s_cpp_bases_only)
        {
            resolve_cpp_creators();
            object = m_client_cpp_creator();
        }
        else
            object = m_client_creator();
    }
    catch (...)
    {
        return (0);
    }
    R_ASSERT(object);
    object->GetClassId() = clsid(); // net1356: вид монстра (CGenericMonster) нужен уже в _construct
    return (object->_construct());
}

ObjectFactory::ServerObjectBaseClass* CObjectItemScript::server_object(LPCSTR section) const
{
    ObjectFactory::ServerObjectBaseClass* object = nullptr;

    try
    {
        if (s_cpp_bases_only)
        {
            resolve_cpp_creators();
            object = m_server_cpp_creator(section);
        }
        else
            object = m_server_creator(section);
    }
    catch (const std::exception& e)
    {
        Msg("Exception [%s] raised while creating server object from section [%s]", e.what(), section);
        return (nullptr);
    }
    catch (...)
    {
        Msg("Exception raised while creating server object from section [%s]", section);
        return (nullptr);
    }

    // luabind turns a Lua nil into a null pointer without raising anything, so a constructor that
    // quietly returned nothing used to land on a nameless assert and then dereference null on the
    // next line. Name the section and the clsid, and stop before the dereference.
    if (!object)
    {
        string16 clsid_text;
        CLSID2TEXT(clsid(), clsid_text);
        Msg("! Script class for clsid [%s] returned no server object for section [%s]", clsid_text, section);
        R_ASSERT3(object, "script class returned no server object for section", section);
        return (nullptr);
    }

    object = object->init();
    R_ASSERT3(object, "script class failed to initialize a server object for section", section);
    return (object);
}

CObjectItemScript::CObjectItemScript(luabind::object client_creator, luabind::object server_creator,
    const CLASS_ID& clsid, LPCSTR script_clsid)
    : inherited(clsid, script_clsid)
{
    m_client_creator = client_creator;
    m_server_creator = server_creator;
}

CObjectItemScript::CObjectItemScript(luabind::object unknown_creator, const CLASS_ID& clsid, LPCSTR script_clsid)
    : inherited(clsid, script_clsid)
{
    m_client_creator = m_server_creator = unknown_creator;
}
