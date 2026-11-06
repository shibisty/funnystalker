#pragma once
// net335 (B2.4, doc/render_plan.md): время операций рендера по фазам кадра. run_frame_phases
// (xrRender_R2/r2_R_render.cpp) держит имя текущей фазы в g_rphase; операции внутри фазы
// (отсечение, граф, HUD, LOD, детали, следы...) пишут время ЦП в перепись с семьёй = имя
// фазы: `~ frame.census rp_sun: cull ... | graph ... | details ...`. Вне фаз - семья rp_none.
// На воркерах (отсечение при r2_mt_calculate) время идёт в сумму воркеров той же семьи.
#include "Core/xrCore/frame_census.h"

#include <optional>

namespace xray::render::RENDER_NAMESPACE
{
// net348: своя у каждого потока - запись карт солнца на воркере (r2_sun_old_mt) ставит свои фазы
// и не должна сбивать фазу основного потока
extern thread_local pcstr g_rphase;
} // namespace xray::render::RENDER_NAMESPACE

#if XR_DIAG
#define RPHASE_CENSUS(op) frame_census::Scope rphase_census(g_rphase ? g_rphase : "rp_none", op)
#else // net750: Release и Master Gold - без переписи
#define RPHASE_CENSUS(op) ((void)0)
#endif

namespace xray::render::RENDER_NAMESPACE
{
// net336: счётчики операции - вызовы отрисовки, треугольники и смены состояния шейдера на её
// списке команд (CBackend::stat) - в перепись той же семьи: <op>_calls, <op>_polys, <op>_states
// (ведра-счётчики, значение за кадр). Шаблон - чтобы заголовку не нужен был CBackend.
template <class Backend>
class RPhaseDrawCount
{
    Backend& m_cmd;
    pcstr m_family;
    pcstr m_calls, m_polys, m_states, m_proxy, m_saved;
    u32 m_calls0, m_polys0, m_states0, m_proxy0, m_saved0;
    bool m_on;

public:
    RPhaseDrawCount(Backend& cmd, pcstr calls, pcstr polys, pcstr states, pcstr proxy, pcstr saved)
        : m_cmd(cmd), m_family(g_rphase ? g_rphase : "rp_none"), m_calls(calls), m_polys(polys),
          m_states(states), m_proxy(proxy), m_saved(saved), m_calls0(cmd.stat.render.calls),
          m_polys0(cmd.stat.render.polys), m_states0(cmd.stat.states), m_proxy0(cmd.stat.proxy_tris),
          m_saved0(cmd.stat.proxy_saved), m_on(frame_census::enabled())
    {
    }
    ~RPhaseDrawCount()
    {
        if (!m_on)
            return;
        frame_census::add_count(m_family, m_calls, m_cmd.stat.render.calls - m_calls0);
        frame_census::add_count(m_family, m_polys, m_cmd.stat.render.polys - m_polys0);
        frame_census::add_count(m_family, m_states, m_cmd.stat.states - m_states0);
        // net381: прокси level.b3 - только там, где они были (карты теней)
        if (const u32 proxy = m_cmd.stat.proxy_tris - m_proxy0)
        {
            frame_census::add_count(m_family, m_proxy, proxy);
            frame_census::add_count(m_family, m_saved, m_cmd.stat.proxy_saved - m_saved0);
        }
    }
    RPhaseDrawCount(const RPhaseDrawCount&) = delete;
    RPhaseDrawCount& operator=(const RPhaseDrawCount&) = delete;
};

// net336: вложенная фаза (каскады солнца внутри rp_sun) - своя семья переписи на время блока
class RPhaseScope
{
    pcstr m_outer;
    frame_census::Scope m_census;

public:
    explicit RPhaseScope(pcstr name) : m_outer(g_rphase), m_census(g_rphase ? g_rphase : "rp_none", name)
    {
        g_rphase = name;
    }
    ~RPhaseScope() { g_rphase = m_outer; }
    RPhaseScope(const RPhaseScope&) = delete;
    RPhaseScope& operator=(const RPhaseScope&) = delete;
};
} // namespace xray::render::RENDER_NAMESPACE

namespace xray::render::RENDER_NAMESPACE
{
// net350 (B2.3): подфазы внутри фазы кадра - подряд, без вложенности: next() закрывает
// предыдущую и открывает следующую, деструктор закрывает последнюю. Каждая - маркер
// (RenderDoc; метка времени GPU, семья gpu_<префикс>) и время ЦП в семье внешней фазы;
// операции внутри пишутся в семью подфазы (g_rphase). Шаблон - чтобы заголовку не нужен
// был IRender: Render - любой класс с MarkerBegin/MarkerEnd.
template <class Render>
class RPhaseSteps
{
    Render& m_render;
    pcstr m_outer;
    pcstr m_name{};
    std::optional<frame_census::Scope> m_census;

public:
    explicit RPhaseSteps(Render& render) : m_render(render), m_outer(g_rphase) {}
    ~RPhaseSteps() { end(); }

    void next(pcstr name)
    {
        end();
        m_name = name;
        m_render.MarkerBegin(name);
        m_census.emplace(m_outer ? m_outer : "rp_none", name);
        g_rphase = name;
    }

    void end()
    {
        if (!m_name)
            return;
        g_rphase = m_outer;
        m_census.reset();
        m_render.MarkerEnd();
        m_name = nullptr;
    }

    RPhaseSteps(const RPhaseSteps&) = delete;
    RPhaseSteps& operator=(const RPhaseSteps&) = delete;
};
} // namespace xray::render::RENDER_NAMESPACE

#if XR_DIAG
// время операции + её вызовы/треугольники/смены состояния (op - строковый литерал)
#define RPHASE_CENSUS_DRAW(op, cmd)                                                                \
    RPHASE_CENSUS(op);                                                                             \
    RPhaseDrawCount rphase_draws(cmd, op "_calls", op "_polys", op "_states", op "_proxy_tris", op "_proxy_saved")
#else
#define RPHASE_CENSUS_DRAW(op, cmd) ((void)(cmd))
#endif // XR_DIAG
