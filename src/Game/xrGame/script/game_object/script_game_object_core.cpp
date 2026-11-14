// net1246 (G1b.11): ядро Lua-обёртки объекта (тип - механизм с net1209): конструктор, имя, приведение. Экспорт методов
// в Lua - домен (script_game_object*.cpp); эти четыре зовут механизмы (биндер, ИИ-планировщики, действия скриптов).
#include "pch_script.h"
#include "script_game_object.h"
#include "script_game_object_impl.h"
#include "objects/base/GameObject.h"
#include "ai/ai_space.h" // net1247: двери
#include "ai/doors/doors_manager.h"

CScriptGameObject::CScriptGameObject(CGameObject* game_object) : m_game_object(game_object), m_door(0)
{
    R_ASSERT2(m_game_object, "Null actual object passed!");
}
LPCSTR CScriptGameObject::Name() const { return (object().cName().c_str()); }
shared_str CScriptGameObject::cName() const { return (object().cName()); }
CScriptGameObject::operator IGameObject*() { return (&object()); }

// net1247: деструктор (на него ссылается конструктор) и снятие двери - механизм ИИ (doors_manager)
CScriptGameObject::~CScriptGameObject()
{
    if (!m_door)
        return;

    unregister_door();
}
void CScriptGameObject::unregister_door()
{
    VERIFY2(m_door, make_string("object %s is not a door", m_game_object->cName().c_str()));
    ai().doors().unregister_door(m_door);
    m_door = 0;
}
