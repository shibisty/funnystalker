#include "stdafx.h"

#include "Core/xrCore/Threading/TaskManager.hpp"
#include "Engine/Render/xrRender/lw_draw.h" // mm14 (LW3е): lw_frame_step

namespace xray::render::RENDER_NAMESPACE
{
float g_fSCREEN;

extern float r_dtex_range;
extern float r_ssaDISCARD;
extern float r_ssaDONTSORT;
extern float r_ssaLOD_A;
extern float r_ssaLOD_B;
extern float r_ssaHZBvsTEX;
extern float r_ssaGLOD_start, r_ssaGLOD_end;

extern int ps_r2_mt_calculate;
extern int ps_r2_mt_render;


//-----
void render_main::init()
{
    o.mt_calc_enabled = RImplementation.o.mt_calculate && !RImplementation.o.oldshadowcascades && !ps_r2_ls_flags.test(R2FLAG_ZFILL);
    o.mt_draw_enabled = false; // always on imm context
    o.active = true; // always active
}

void render_main::calculate()
{
    ZoneScoped;

    auto& dsgraph_main = RImplementation.get_imm_context();

    dsgraph_main.o.phase = CRender::PHASE_NORMAL;
    dsgraph_main.r_pmask(true, true, true); // enable priority "0,1",+ capture wmarks
    // Спрашивали не ту фазу. Каскадов две реализации, и при oldshadowcascades
    // работает r_sun_old, а r_sun::init() не зовётся вовсе - его o.active так и
    // остаётся нулём с момента старта процесса. То есть условие «старые каскады И
    // солнце включено» не выполнялось НИКОГДА, и запись грубой структуры для
    // солнечного прохода не включалась. Спрашиваем ту фазу, которая на этом
    // режиме действительно работает; её init() отрабатывает выше по коду.
    if (RImplementation.o.oldshadowcascades && RImplementation.r_sun_old.o.active)
        dsgraph_main.set_Recorder(&RImplementation.main_coarse_structure); // this is a show-stopper. Can't be paralleled with sun
    else
        dsgraph_main.set_Recorder(nullptr);
    dsgraph_main.o.use_hom = true;
    dsgraph_main.o.is_main_pass = true;
    dsgraph_main.o.sector_id = RImplementation.last_sector_id;
    dsgraph_main.o.portal_traverse_flags =
        CPortalTraverser::VQ_HOM | CPortalTraverser::VQ_SSA | CPortalTraverser::VQ_FADE;
    dsgraph_main.o.spatial_traverse_flags = ISpatial_DB::O_ORDERED;
    dsgraph_main.o.spatial_types = STYPE_RENDERABLE | STYPE_LIGHTSOURCE;
    dsgraph_main.o.view_pos = RHost().View().vCameraPosition;
    dsgraph_main.o.xform = RHost().View().mFullTransform;
    dsgraph_main.o.view_frustum = RImplementation.ViewBase;
    dsgraph_main.o.query_box_side = VIEWPORT_NEAR + EPS_L;
    dsgraph_main.o.precise_portals = true;
    dsgraph_main.o.mt_calculate = o.mt_calc_enabled;

    dsgraph_main.build_subspace();
}

void render_main::render()
{
    // TODO
}

//-----

void CRender::Calculate()
{
    ZoneScopedN("r2_calculate");

    // Transfer to global space to avoid deep pointer access
    float fov_factor = _sqr(90.f / RHost().View().fFOV);
    g_fSCREEN = float(Target->get_width(RCache) * Target->get_height(RCache)) * fov_factor * (EPS_S + ps_r__LOD);
    r_ssaDISCARD = _sqr(ps_r__ssaDISCARD) / g_fSCREEN;
    r_ssaDONTSORT = _sqr(ps_r__ssaDONTSORT / 3) / g_fSCREEN;
    r_ssaLOD_A = _sqr(ps_r2_ssaLOD_A / 3) / g_fSCREEN;
    r_ssaLOD_B = _sqr(ps_r2_ssaLOD_B / 3) / g_fSCREEN;
    r_ssaGLOD_start = _sqr(ps_r__GLOD_ssa_start / 3) / g_fSCREEN;
    r_ssaGLOD_end = _sqr(ps_r__GLOD_ssa_end / 3) / g_fSCREEN;
    r_ssaHZBvsTEX = _sqr(ps_r__ssaHZBvsTEX / 3) / g_fSCREEN;
    r_dtex_range = ps_r2_df_parallax_range * g_fSCREEN / (1024.f * 768.f);

    // Configure
    o.distortion    = o.distortion_enabled;
    o.mt_calculate  = ps_r2_mt_calculate > 0;
#ifdef USE_DX11
    o.mt_render     = ps_r2_mt_render > 0;
    // net855/865: на D3D12/Vulkan запись отложенными контекстами - кроме -dg_st (состояния общих целей и буферов
    // отложенных списков ставит немедленный контекст перед исполнением - submit_deferred)
    if (o.mt_render && !dg::mt_record_allowed())
        o.mt_render = false;
#else
    o.mt_render     = 0; // OpenGL does not support parallel draw calls
#endif

    // mm14 (LW3е): шаг мира библиотеки - до фаз: rp_cull_sun запускает задачи каскадов солнца, они рисуют мир в карты
    // тени рабочими потоками, а шаг меняет буферы мира (r2_lw_draw.cpp)
    lw_frame_step();

    if (m_bFirstFrameAfterReset)
        return;

    // net334 (B2.2): фазы отсечения - тот же исполнитель, что у Render (r2_R_render.cpp)
    static const frame_phase phases[] = {
        {"rp_sector_lights", nullptr, &CRender::rp_sector_lights},
        {"rp_cull_init", nullptr, &CRender::rp_cull_init},
        {"rp_cull_main", nullptr, &CRender::rp_cull_main},
#if RENDER != R_R2
        {"rp_cull_rain", nullptr, &CRender::rp_cull_rain},
#endif
        {"rp_cull_sun", nullptr, &CRender::rp_cull_sun},
    };
    run_frame_phases(phases, std::size(phases));
}

// сектор камеры, список источников, источники вокруг камеры; ожидание HOM
void CRender::rp_sector_lights()
{
    auto& dsgraph_main = get_imm_context();

    // Detect camera-sector
    if (!RHost().View().vCameraDirectionSaved.similar(RHost().View().vCameraPosition, EPS_L))
    {
        const auto sector_id = dsgraph_main.detect_sector(RHost().View().vCameraPosition);
        if (sector_id != IRender_Sector::INVALID_SECTOR_ID)
        {
            if (sector_id != last_sector_id)
            {
                RHost().OnSectorChanged(sector_id);
                // net680: смена сектора камеры - где, чем найден (портал/геометрия, луч вниз/вверх, дальности)
                static u32 s_logged = 0;
                if (s_logged++ < 60)
                {
                    const Fvector& c = RHost().View().vCameraPosition;
                    const SectorDetectInfo& i = g_sector_detect;
                    DiagMsg("~ dg: camera sector %d -> %d at [%.3f,%.3f,%.3f] frame %u: by %s, ray %s, portal tri %d at %.3f, geom tri %d at %.3f",
                        int(last_sector_id), int(sector_id), c.x, c.y, c.z, RHost().Frame().dwFrame, i.by_portal ? "portal" : "geometry",
                        i.dir_y < 0.f ? "down" : "up", i.id_portal, i.range_portal, i.id_geom, i.range_geom);
                }
            }

            last_sector_id = sector_id;
        }
    }

    //
    Lights.Update();

    // Check if we touch some light even trough portal
    static xr_vector<ISpatial*> spatial_lights;
    RHost().SpatialSpace().q_sphere(spatial_lights, 0, STYPE_LIGHTSOURCE, RHost().View().vCameraPosition, EPS_L);
    for (auto spatial : spatial_lights)
    {
        const auto& entity_pos = spatial->spatial_sector_point();
        spatial->spatial_updatesector(dsgraph_main.detect_sector(entity_pos));
        const auto sector_id = spatial->GetSpatialData().sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
            continue; // disassociated from S/P structure

        VERIFY(spatial->GetSpatialData().type & STYPE_LIGHTSOURCE);
        // lightsource
        light* L = (light*)spatial->dcast_Light();
        VERIFY(L);
        Lights.add_light(L);
    }

    if (ProcessHOMTask)
    {
        TaskScheduler->Wait(*ProcessHOMTask);
        ProcessHOMTask = nullptr;
    }
}

// настройка проходов отсечения (основной, солнце, дождь)
void CRender::rp_cull_init()
{
    // net457: дрожание TAA - до запуска задач отсечения (HOM уже дождались в rp_sector_lights). Было в rp_sync, когда
    // задача каскадов солнца на воркере уже шла и читала RHost().View() (mInvFullTransform - лучи каскадов) - гонка
    taa_begin();
    r_main.init();
    if (o.oldshadowcascades)
        r_sun_old.init();
    else
        r_sun.init();
#if RENDER != R_R2
    r_rain.init();
#endif
}

// отсечение основного прохода (при r2_mt_calculate - запуск задачи на воркерах)
void CRender::rp_cull_main()
{
    BasicStats.Culling.Begin();
    {
        r_main.run();
    }
    BasicStats.Culling.End();
}

#if RENDER != R_R2
// отсечение для карты дождя
void CRender::rp_cull_rain()
{
    r_rain.run();
}
#endif

// отсечение каскадов солнца
void CRender::rp_cull_sun()
{
    if (o.oldshadowcascades)
        r_sun_old.run();
    else
        r_sun.run();
}
} // namespace xray::render::RENDER_NAMESPACE
