////////////////////////////////////////////////////////////////////////////
//	Module 		: object_item_script.cpp
//	Created 	: 27.05.2004
//  Modified 	: 30.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Object item script class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "xrEngine/Engine.h"
#include "xrScriptEngine/Functor.hpp"

#include "object_item_script.h"
#include "object_factory.h"

ObjectFactory::ClientObjectBaseClass* CObjectItemScript::client_object() const
{
    ObjectFactory::ClientObjectBaseClass* object = nullptr;
    try
    {
        object = m_client_creator();
    }
    catch (...)
    {
        return (0);
    }
    R_ASSERT(object);
    return (object->_construct());
}

ObjectFactory::ServerObjectBaseClass* CObjectItemScript::server_object(LPCSTR section) const
{
    ObjectFactory::ServerObjectBaseClass* object = nullptr;

    try
    {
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
