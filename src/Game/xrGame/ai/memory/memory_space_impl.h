////////////////////////////////////////////////////////////////////////////
//	Module 		: memory_space_impl.h
//	Created 	: 25.05.2004
//  Modified 	: 25.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Memory space implementation
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "memory_space.h"
#include "objects/base/GameObject.h"
#include "debug/ai/ai_trace.h"
#ifdef USE_GAME_TIME
// Единственное, ради чего здесь нужен Level(), - строка m_game_time в fill(), и
// она под этим же ключом, который выключен. Включение переехало под ключ, чтобы
// зависимость существовала ровно тогда, когда существует код: иначе слой памяти
// тянет за собой уровень ради мёртвой строки.
#include "level/Level.h"
#endif
#include "ai/ai_space.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Game/xrAICore/Navigation/ai_object_location_impl.h"
#include "Game/xrAICore/Navigation/level_graph.h"

template <typename T>
IC SRotation CObjectParams<T>::orientation(const T* object) const
{
    Fvector t;
    object->XFORM().getHPB(t.x, t.y, t.z);
    return (SRotation(t.x, t.y, 0.f));
}

template <typename T>
IC void CObjectParams<T>::fill(const T* game_object)
{
#ifdef USE_ORIENTATION
    m_orientation = game_object ? orientation(game_object) : SRotation(0.f, 0.f, 0.f);
#endif

    m_level_vertex_id = game_object ? game_object->ai_location().level_vertex_id() : u32(-1);
    //	if (game_object && ai().get_level_graph() && ai().level_graph().valid_vertex_id(m_level_vertex_id) &&
    //! ai().level_graph().inside(m_level_vertex_id,game_object->Position())) {
    //		m_position			= ai().level_graph().vertex_position(m_level_vertex_id);
    //		m_position.y		= game_object->Position().y;
    //		return;
    //	}

    if (game_object)
    {
        game_object->Center(m_position);
        m_position.set(game_object->Position().x, m_position.y, game_object->Position().z);
    }
    else
        m_position = Fvector().set(0.f, 0.f, 0.f);
}

template <typename T>
IC CMemoryObject<T>::CMemoryObject()
{
    m_squad_mask.one();
    m_object = 0;
    m_object_id = ALife::_OBJECT_ID(-1);
}

template <typename T>
IC bool CMemoryObject<T>::operator==(u16 id) const
{
    // Прибор к самой правке: поле должно совпадать с тем, что даёт указатель.
    // Расхождение означает либо незаполненную запись, либо протухший указатель -
    // и то и другое надо увидеть до того, как на поле начнут полагаться.
    // Совпадения считаются знаменателем, расхождения пишутся все: они редки, а
    // счётчик редкого события не разрешает (урок замеров 4a).
    if (ai_trace::enabled())
    {
        static u32 s_checks = 0;
        static u32 s_mismatches = 0;

        ++s_checks;
        const u16 from_pointer = object_id(m_object);
        if (from_pointer != m_object_id)
        {
            ++s_mismatches;

            // Потолок обязателен. «Событие редкое, пишем каждое» - правильное
            // правило ровно до тех пор, пока событие действительно редкое;
            // 8 сентября расхождений оказалось 770 829 на 1.3 млн сверок, и
            // трасса выросла до 65 МБ. Первые двадцать строк показывают вид
            // расхождения, дальше хватает счётчика.
            if (s_mismatches <= 20 || (s_mismatches % 10000) == 0)
                ai_trace::note(nullptr, "memory_id_mismatch", "stored=%u;pointer=%u;checks=%u;total=%u",
                    u32(m_object_id), u32(from_pointer), s_checks, s_mismatches);
        }
        else if (s_checks == 1 || (s_checks % 100000) == 0)
            ai_trace::note(nullptr, "memory_id_check", "checks=%u;mismatches=%u", s_checks, s_mismatches);
    }

    return (m_object_id == id);
}

template <typename T>
IC void CMemoryObject<T>::fill(const T* game_object, const T* self, const squad_mask_type& mask)
{
#ifdef USE_UPDATE_COUNT
    ++m_update_count;
#endif
#ifdef USE_LAST_GAME_TIME
    m_last_game_time = m_game_time;
#endif
#ifdef USE_LAST_LEVEL_TIME
    m_last_level_time = m_level_time;
#endif
#ifdef USE_GAME_TIME
    m_game_time = Level().GetGameTime();
#endif
#ifdef USE_LEVEL_TIME
    m_level_time = Device.dwTimeGlobal;
#endif
    m_object = game_object;
    m_object_id = object_id(game_object);
    m_object_params.fill(game_object);
    m_self_params.fill(self);
    m_squad_mask.assign(mask);
    SMemoryObject::fill();
}

template <typename T>
IC ALife::_OBJECT_ID object_id(const T* object)
{
    return (object ? ALife::_OBJECT_ID(object->ID()) : ALife::INVALID_OBJECT_ID);
}
