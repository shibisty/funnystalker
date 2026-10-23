#pragma once

// Опись держателей объектов рендера.
//
// Смена рендера на лету отличается от сброса устройства тем, что меняется сама
// реализация: каждый объект, выданный старым рендером (визуал, ros, свет,
// объекты фабрики), после свопа принадлежит мёртвому модулю. Пока уровень не
// загружен, их держит только слой game-persistent, и снос-подъём этого слоя
// закрывает вопрос целиком. С загруженным уровнем держателей больше, и сколько
// именно - чтением кода не выяснить.
//
// Поэтому счётчик на каждое семейство: не накопительный, как в
// DeviceObjectCounters, а *остаток* - сколько выдано и ещё не возвращено. Он и
// есть список работы для шага «переродить объекты уровня».
namespace xray::render
{
enum render_holder_kind
{
    rhk_visual = 0, // model_Create/CreateChild/Duplicate/CreatePE/CreateParticles
    rhk_dm, // модели детализации
    rhk_ros, // per-object render data
    rhk_light,
    rhk_glow,

    // объекты фабрики (FactoryPtr<> у держателя)
    rhk_ui_shader,
    rhk_ui_video,
    rhk_stat_graph,
    rhk_wallmark_array,
    rhk_flare,
    rhk_thunderbolt,
    rhk_thunderbolt_desc,
    rhk_rain,
    rhk_lens_flare,
    rhk_imgui,
    rhk_environment,
    rhk_env_descriptor,
    rhk_font,
    rhk_object_space,
    rhk_rml, // net965 (U2)

    rhk_count
};

extern int g_render_holders[rhk_count];
extern const char* g_render_holder_names[rhk_count];

inline void note_render_holder(render_holder_kind kind, int delta) { g_render_holders[kind] += delta; }
} // namespace xray::render
