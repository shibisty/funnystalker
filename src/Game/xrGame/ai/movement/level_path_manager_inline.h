////////////////////////////////////////////////////////////////////////////
//	Module 		: level_path_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Level path manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Engine/xrEngine/profiler.h"

#define TEMPLATE_SPECIALIZATION \
    template <typename _VertexEvaluator, typename _vertex_id_type, typename _index_type>

#define CLevelManagerTemplate CBaseLevelPathManager<_VertexEvaluator, _vertex_id_type, _index_type>

TEMPLATE_SPECIALIZATION
IC CLevelManagerTemplate::CBaseLevelPathManager(CRestrictedObject* object) : inherited(object) {}

TEMPLATE_SPECIALIZATION
IC void CLevelManagerTemplate::reinit(const CLevelGraph* graph) { inherited::reinit(graph); }

TEMPLATE_SPECIALIZATION
IC bool CLevelManagerTemplate::actual() const
{
    return (inherited::actual(this->m_object->object().ai_location().level_vertex_id(), this->dest_vertex_id()));
}

TEMPLATE_SPECIALIZATION
IC void CLevelManagerTemplate::build_path(const _vertex_id_type start_vertex_id, const _vertex_id_type dest_vertex_id)
{
    START_PROFILE("Build Path/Level Path");

    // Проверка была, но только для отладочной сборки.
    //
    // THROW в релизе разворачивается в VERIFY, а VERIFY в релизе - в пустоту.
    // Недействительный номер узла шёл дальше в A* и падал уже внутри поиска, да
    // ещё и в рабочем потоке (CLevelPathBuilder::process_impl исполняется
    // задачей), где стек читается хуже всего. Это четвёртое место подряд, куда
    // приходит `u32(-1)` от объекта, чьё положение на ИИ-сетке ещё не
    // пересчитано; корень - прыжок игрового времени после свопа.
    //
    // Отвечаем тем же, чем базовый класс отвечает на заведомо непроходимую пару:
    // путь пуст, поиск провален, актуальность снята. Вызывающие эту ветку умеют
    // - на неё же они попадают, когда пути честно нет.
    if (!ai().level_graph().valid_vertex_id(start_vertex_id) ||
        !ai().level_graph().valid_vertex_id(dest_vertex_id))
    {
        Msg("! level path: build_path with an invalid node (start %u, dest %u)",
            u32(start_vertex_id), u32(dest_vertex_id));

        this->m_path.clear();
        this->m_failed = true;
        this->m_current_index = _index_type(-1);
        this->m_intermediate_index = _index_type(-1);
        this->m_actuality = false;
        return;
    }

    inherited::build_path(start_vertex_id, dest_vertex_id);

#ifdef DEBUG
    if (this->failed())
    {
        Msg("! NPC %s couldn't build path from \n~ [%d][%f][%f][%f]\n~ to\n~ [%d][%f][%f][%f]",
            this->m_object->object().cName().c_str(), start_vertex_id, VPUSH(ai().level_graph().vertex_position(start_vertex_id)),
            dest_vertex_id, VPUSH(ai().level_graph().vertex_position(dest_vertex_id)));
    }
#endif

    STOP_PROFILE;
}

TEMPLATE_SPECIALIZATION
IC void CLevelManagerTemplate::before_search(
    const _vertex_id_type start_vertex_id, const _vertex_id_type dest_vertex_id)
{
    if (this->m_object)
    {
        this->m_object->add_border(start_vertex_id, dest_vertex_id);
        VERIFY(!this->m_object->applied() || ai().level_graph().is_accessible(start_vertex_id));
        VERIFY(!this->m_object->applied() || ai().level_graph().is_accessible(dest_vertex_id));
    }
}

TEMPLATE_SPECIALIZATION
IC void CLevelManagerTemplate::after_search()
{
    if (this->m_object)
        this->m_object->remove_border();
}

TEMPLATE_SPECIALIZATION
IC bool CLevelManagerTemplate::check_vertex(const _vertex_id_type vertex_id) const
{
    return (inherited::check_vertex(vertex_id) && (!this->m_object || this->object().accessible(vertex_id)));
}

TEMPLATE_SPECIALIZATION
IC void CLevelManagerTemplate::on_restrictions_change()
{
    this->m_failed_start_vertex_id = _vertex_id_type(-1);
    this->m_failed_dest_vertex_id = _vertex_id_type(-1);
}

#undef TEMPLATE_SPECIALIZATION
#undef CLevelManagerTemplate
