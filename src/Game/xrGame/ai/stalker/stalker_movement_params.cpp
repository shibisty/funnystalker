////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_params.cpp
//	Created 	: 23.12.2005
//  Modified 	: 23.12.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker movement parameters class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "stalker_movement_params.h"
#include "ai/monsters/common/ai_monster_space.h"
#include "ai/movement/movement_manager_space.h"
#include "ai/movement/detail_path_manager_space.h"
#include "ai/ai_space.h"
#include "ai/cover/cover_manager.h"
#include "ai/cover/smart_cover.h"
#include "ai/cover/smart_cover_description.h"
#include "stalker_movement_manager_smart_cover.h"
#include "debug/ai/ai_trace.h"
#include "objects/base/GameObject.h"

static const u32 time_before_selection = 2000;

stalker_movement_params& stalker_movement_params::operator=(stalker_movement_params const& rhs)
{
    m_body_state = rhs.m_body_state;
    m_movement_type = rhs.m_movement_type;
    m_mental_state = rhs.m_mental_state;
    m_path_type = rhs.m_path_type;
    m_detail_path_type = rhs.m_detail_path_type;

    m_desired_position_impl = rhs.m_desired_position_impl;
    m_desired_position = rhs.m_desired_position ? &m_desired_position_impl : 0;

    m_desired_direction_impl = rhs.m_desired_direction_impl;
    m_desired_direction = rhs.m_desired_direction ? &m_desired_direction_impl : 0;

    m_cover_id = rhs.m_cover_id;
    m_cover_loophole_id = rhs.m_cover_loophole_id;
    m_cover_fire_object = rhs.m_cover_fire_object;
    m_cover_fire_object_id = rhs.m_cover_fire_object_id;

    m_cover_fire_position_impl = rhs.m_cover_fire_position_impl;
    m_cover_fire_position = rhs.m_cover_fire_position ? &m_cover_fire_position_impl : 0;

    m_selected_loophole_actual = rhs.m_selected_loophole_actual;
    m_last_selection_time = rhs.m_last_selection_time;
    m_cover_selected_loophole = rhs.m_cover_selected_loophole;

    return (*this);
}

bool stalker_movement_params::equal_to_target(stalker_movement_params const& target) const
{
    if (m_detail_path_type != target.m_detail_path_type)
        return (false);

    if (m_path_type != target.m_path_type)
        return (false);

    if (m_mental_state != target.m_mental_state)
        return (false);

    if (m_movement_type != target.m_movement_type)
        return (false);

    if (m_body_state != target.m_body_state)
        return (false);

    if (!m_desired_direction_impl.similar(target.m_desired_direction_impl))
        return (false);

    if (!m_desired_position_impl.similar(target.m_desired_position_impl))
        return (false);

    if (m_cover_id != target.m_cover_id)
        return (false);

    // По идентификатору, а не по указателю: сравнение перестаёт зависеть от
    // того, жив ли объект, к которому указатель ведёт.
    if (m_cover_fire_object_id != target.m_cover_fire_object_id)
        return (false);

    if (!m_cover_fire_position_impl.similar(target.m_cover_fire_position_impl))
        return (false);

    if (!target.m_cover_loophole)
    {
        if (m_cover_loophole != target.m_cover_selected_loophole)
            return (false);
    }
    else
    {
        if (m_cover_loophole != target.m_cover_loophole)
            return (false);
    }

    return (true);
}

void stalker_movement_params::cover_id(shared_str const& cover_id)
{
    if (m_cover_id == cover_id)
        return;

    m_cover_id = cover_id;

    cover_loophole_id("");
    VERIFY(!m_cover_loophole);

    m_selected_loophole_actual = false;
    m_cover_selected_loophole = 0;

    if (!cover_id.size())
    {
        m_cover = 0;
        return;
    }

    m_cover = ai().cover_manager().smart_cover(cover_id);
}

void stalker_movement_params::cover_fire_object(CGameObject const* object)
{
    m_cover_fire_object = object;
    m_cover_fire_object_id = object ? ALife::_OBJECT_ID(object->ID()) : ALife::INVALID_OBJECT_ID;

    if (!object)
        return;

    m_cover_fire_position = 0;
    m_cover_fire_position_impl.set(flt_max, flt_max, flt_max);
}

void stalker_movement_params::cover_loophole_id(shared_str const& loophole_id)
{
    cover_fire_object(0);
    cover_fire_position(0);

    if (m_cover_loophole_id == loophole_id)
        return;

    m_cover_loophole_id = loophole_id;
    m_selected_loophole_actual = false;
    m_cover_selected_loophole = 0;

    if (!loophole_id.size())
    {
        m_cover_loophole = 0;
        return;
    }

    VERIFY(m_cover);

    const auto predicate = [loophole_id](const smart_cover::loophole* loophole)
    {
        return (loophole->id()._get() == loophole_id._get());
    };

    const auto& loopholes = m_cover->get_description()->loopholes();
    const auto i = std::find_if(loopholes.begin(), loopholes.end(), predicate);

    VERIFY2(i != loopholes.end(),
        make_string("loophole [%s] not present in smart_cover [%s]", loophole_id.c_str(), m_cover_id.c_str()));

    m_cover_loophole = *i;
}

void stalker_movement_params::actualize_loophole() const
{
    // m_cover is a raw pointer handed out by the cover manager, and nothing ever
    // clears it: when a smart cover is removed the pointer is left dangling, and
    // a null check cannot see that - it crashed inside best_loophole() with a
    // non-null this. Ask the owner instead of trusting the pointer: the manager
    // answers honestly, and an id that no longer resolves means the cover is
    // gone. (This is the raw-pointer fragility that handles are meant to remove;
    // until then, re-resolve at the point of use.)
    // Denominator, same reason as in CCoverManager::smart_cover(): a session
    // where this never ran must not read as a session where nothing went stale.
    if (ai_trace::enabled())
    {
        static u32 s_checks = 0;
        ++s_checks;
        if (s_checks == 1 || (s_checks % 50) == 0)
            ai_trace::note(nullptr, "cover_check", "n=%u;id=%s", s_checks,
                m_cover_id.size() ? m_cover_id.c_str() : "<none>");
    }

    cover_type const* const cover = m_cover_id.size() ? ai().cover_manager().smart_cover(m_cover_id) : nullptr;

    // The number step 5 is built on: how often the cached pointer disagrees with
    // what the id resolves to. Every hit here is a pointer that was about to be
    // used and would have been wrong - which is exactly what crashed inside
    // best_loophole(). Counted, not just guarded.
    if (ai_trace::enabled() && m_cover != cover)
    {
        static u32 s_stale = 0;
        ++s_stale;
        if (s_stale <= 200 || (s_stale % 500) == 0)
            ai_trace::note(nullptr, "cover_ptr_stale", "id=%s;cached=%p;resolved=%p;n=%u",
                m_cover_id.size() ? m_cover_id.c_str() : "<none>", (const void*)m_cover, (const void*)cover, s_stale);
    }

    if (!cover)
    {
        m_cover_selected_loophole = nullptr;
        m_selected_loophole_actual = false;
        return;
    }

    if (m_selected_loophole_actual)
    {
        if (!m_cover_selected_loophole || cover->get_description()->get_loophole(m_cover_selected_loophole->id()))
        {
            if (m_last_selection_time + time_before_selection > Device.dwTimeGlobal)
                return;
        }
    }

    m_selected_loophole_actual = true;
    m_last_selection_time = Device.dwTimeGlobal;

    float value;
    Fvector position = m_manager->position_to_cover_from();
    m_cover_selected_loophole =
        cover->best_loophole(position, value, true, m_manager->current_params().cover() == cover);
}

LPCSTR stalker_movement_params::cover_loophole_id() const
{
    VERIFY(m_cover);

    if (m_cover_loophole)
    {
        VERIFY(m_cover_loophole_id == m_cover_loophole->id());
        VERIFY(m_cover->get_description()->get_loophole(m_cover_loophole_id));
        return (m_cover_loophole_id.c_str());
    }

    actualize_loophole();
    VERIFY(!m_cover_selected_loophole || m_cover->get_description()->get_loophole(m_cover_selected_loophole->id()));
    return (m_cover_selected_loophole ? m_cover_selected_loophole->id().c_str() : "");
}

smart_cover::loophole const* stalker_movement_params::cover_loophole() const
{
    VERIFY(m_cover);

    if (m_cover_loophole)
    {
        VERIFY(m_cover_loophole_id == m_cover_loophole->id());
        VERIFY(m_cover->get_description()->get_loophole(m_cover_loophole_id));
        return (m_cover_loophole);
    }

    actualize_loophole();
    VERIFY(!m_cover_selected_loophole || m_cover->get_description()->get_loophole(m_cover_selected_loophole->id()));
    return (m_cover_selected_loophole);
}
