#include "stdafx.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/frame_census.h" // net334: время фаз


#include "Layers/xrRender/FBasicVisual.h"

namespace xray::render::RENDER_NAMESPACE
{
void CRender::RenderMenu()
{
#if defined(USE_DX11)
    TracyD3D11Zone(HW.profiler_ctx, "render_menu");
#endif
    PIX_EVENT(render_menu);
    //	Globals
    RCache.set_CullMode(CULL_CCW);
    RCache.set_Stencil(FALSE);
    RCache.set_ColorWriteEnable();

    // Main Render
    {
        Target->u_setrt(RCache, Target->rt_Generic_0, nullptr, nullptr, Target->rt_Base_Depth); // LDR RT
        RHost().OnRenderPPUI_main(); // PP-UI
    }
    // Distort
    {
        Target->u_setrt(RCache, Target->rt_Generic_1, nullptr, nullptr, Target->rt_Base_Depth); // Now RT is a distortion mask
        RCache.ClearRT(Target->rt_Generic_1, color_rgba(127, 127, 0, 127));
        RHost().OnRenderPPUI_PP(); // PP-UI
    }

    // Actual Display
    Target->u_setrt(RCache, RHost().Frame().dwWidth, RHost().Frame().dwHeight, Target->get_base_rt(), 0, 0, Target->get_base_zb());
    RCache.set_Shader(Target->s_menu);
    RCache.set_Geometry(Target->g_menu);

    Fvector2 p0, p1;
    u32 Offset;
    u32 C = color_rgba(255, 255, 255, 255);
    float _w = float(RHost().Frame().dwWidth);
    float _h = float(RHost().Frame().dwHeight);
    float d_Z = EPS_S;
    float d_W = 1.f;
    p0.set(.5f / _w, .5f / _h);
    p1.set((_w + .5f) / _w, (_h + .5f) / _h);

    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, Target->g_menu->vb_stride, Offset);
#if defined(USE_DX11)
    pv->set(EPS, float(_h + EPS), d_Z, d_W, C, p0.x, p1.y);
    pv++;
    pv->set(EPS, EPS, d_Z, d_W, C, p0.x, p0.y);
    pv++;
    pv->set(float(_w + EPS), float(_h + EPS), d_Z, d_W, C, p1.x, p1.y);
    pv++;
    pv->set(float(_w + EPS), EPS, d_Z, d_W, C, p1.x, p0.y);
    pv++;
#elif defined(USE_OGL)
    pv->set(EPS, EPS, d_Z, d_W, C, p0.x, p0.y);
    pv++;
    pv->set(EPS, float(_h + EPS), d_Z, d_W, C, p0.x, p1.y);
    pv++;
    pv->set(float(_w + EPS), EPS, d_Z, d_W, C, p1.x, p0.y);
    pv++;
    pv->set(float(_w + EPS), float(_h + EPS), d_Z, d_W, C, p1.x, p1.y);
    pv++;
#else
#   error No graphics API selected or enabled!
#endif
    RImplementation.Vertex.Unlock(4, Target->g_menu->vb_stride);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

extern u32 g_r;

// net334 (B2.2, doc/render_plan.md): кадр - список фаз. Исполнитель ставит вокруг фазы маркер
// GPU (rp_*: в захвате RenderDoc прежние PIX_EVENT оказываются внутри) и время ЦП в перепись
// (-frame_diag, семья rphase). Пропущенная фаза (условие ложно) не оставляет ни маркера, ни
// ведра. Не путать с i_render_phase (r_main/r_sun/r_rain) - это задачи отсечения, фазы кадра
// их запускают (rp_cull_*) и дожидаются (rp_sync, rp_rain_sync, rp_sun).
thread_local pcstr g_rphase = nullptr; // net335, net348 - у каждого потока своя: текущая фаза - семья переписи для операций внутри (RenderPhaseCensus.h)

void CRender::run_frame_phases(const frame_phase* phases, size_t count)
{
    for (size_t i = 0; i < count; ++i)
    {
        const frame_phase& phase = phases[i];
        if (phase.enabled && !(this->*phase.enabled)())
            continue;
        MarkerBegin(phase.name);
        {
            const pcstr outer = g_rphase;
            g_rphase = phase.name;
            frame_census::Scope census("rphase", phase.name);
            (this->*phase.execute)();
            g_rphase = outer;
        }
        MarkerEnd();
        if (m_step[0])
            step_after(phase.name); // net355: после маркера - чтение целей в захвате не внутри фазы
    }
}

// net355 (B2.4 ч.2, doc/render_plan.md): r__step - цели фазы в captures/step_<уровень>_<кадр>/
// <NN>_<фаза>_<цель>.dds. Цели фазы - по её смыслу (контракт фаз пока не знает выходов):
// G-буфер, накопитель света, итог сборки. Формат один для всех API - RGBA16F без
// преобразований (sRGB - как хранится), чтобы файлы R4/GL/DG сравнивались напрямую.
namespace
{
void step_write_dds(pcstr file, u32 w, u32 h, const xr_vector<u16>& rgba16f)
{
    IWriter* fs = FS.w_open("$app_data_root$", file);
    if (!fs)
    {
        Msg("! r__step: can't create %s", file);
        return;
    }
    // DDS: заголовок 124 байта, формат - FourCC 113 (D3DFMT_A16B16G16R16F)
    u32 header[32]{};
    header[0] = 0x20534444; // "DDS "
    header[1] = 124;
    header[2] = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000; // CAPS | HEIGHT | WIDTH | PITCH | PIXELFORMAT
    header[3] = h;
    header[4] = w;
    header[5] = w * 8; // шаг строки
    header[19] = 32; // DDS_PIXELFORMAT.dwSize
    header[20] = 0x4; // DDPF_FOURCC
    header[21] = 113;
    header[27] = 0x1000; // DDSCAPS_TEXTURE
    fs->w(header, sizeof(header));
    fs->w(rgba16f.data(), rgba16f.size() * sizeof(u16));
    FS.w_close(fs);
}
} // namespace

void CRender::step_after(pcstr phase)
{
    const u32 index = m_step_index++;
    const bool all = 0 == xr_strcmp(m_step, "all");
    if (!all && 0 != xr_strcmp(m_step, phase))
        return;

    struct step_target
    {
        pcstr name;
        CRT* rt;
    };
    step_target targets[3];
    size_t count = 0;
    // net356: цель базового буфера DX11 (CreateBase) - без pTexture, valid() ложно; её берём всегда
    const auto add = [&](pcstr name, CRT* rt, bool base = false) {
        if (rt && (base || rt->valid()) && count < std::size(targets))
            targets[count++] = { name, rt };
    };
    const auto is = [phase](pcstr name) { return 0 == xr_strcmp(phase, name); };
    if (is("rp_gbuffer") || is("rp_gbuffer_late") || is("rp_hud_ui") || is("rp_wallmarks"))
    {
        add("position", Target->rt_Position._get());
        add("normal", Target->rt_Normal._get());
        add("color", Target->rt_Color._get());
    }
    else if (is("rp_light_only") || is("rp_sun") || is("rp_self_illum") || is("rp_lights"))
        add("accum", Target->rt_Accumulator._get());
    else if (is("rp_combine"))
    {
        add("generic_0", Target->rt_Generic_0._get());
        if (HW.CurrentBackBuffer < Target->rt_Base.size())
            add("final", Target->rt_Base[HW.CurrentBackBuffer]._get(), true);
    }
    if (!count)
    {
        if (!all)
            Msg("! r__step: phase '%s' has no targets to save", phase);
        return;
    }

    xr_vector<u16> pixels;
    for (size_t i = 0; i < count; ++i)
    {
        u32 w = 0, h = 0;
        if (!step_read_rt(*targets[i].rt, pixels, w, h))
        {
            Msg("! r__step: %s: can't read '%s'", phase, targets[i].name);
            continue;
        }
        string_path file;
        xr_sprintf(file, "captures" DELIMITER "step_%s_%u" DELIMITER "%02u_%s_%s.dds",
            RHost().HasLevel() ? RHost().LevelName().c_str() : "nolevel", RHost().Frame().dwFrame, index, phase,
            targets[i].name);
        step_write_dds(file, w, h, pixels);
        Msg("* r__step: %s: %s %ux%u -> %s", phase, targets[i].name, w, h, file);
    }
}

bool CRender::rp_zprefill_on() const { return ps_r2_ls_flags.test(R2FLAG_ZFILL); }
bool CRender::rp_split_on() const { return ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE); }
bool CRender::rp_hud_ui_on() const { return RHost().HUD() && RHost().HUD()->RenderActiveItemUIQuery(); }
bool CRender::rp_wallmarks_on() const { return Wallmarks != nullptr; }
bool CRender::rp_msaa_on() const { return o.msaa; }
bool CRender::rp_light_only_on() const { return ps_r2_ls_flags_ext.test(R2FLAGEXT_LIGHT_ONLY); }

// Z-предзаполнение: отсечение для него (при r2_zfill)
void CRender::rp_zprefill()
{
    PIX_EVENT(DEFER_Z_FILL);
    auto& dsgraph = get_imm_context();
    BasicStats.Culling.Begin();
    float z_distance = ps_r2_zfill;
    Fmatrix m_zfill, m_project;
    m_project.build_projection(deg2rad(RHost().View().fFOV /* *RHost().View().fASPECT*/), RHost().View().fASPECT, VIEWPORT_NEAR,
        z_distance * RHost().Environment().Descriptor().far_plane);
    m_zfill.mul(m_project, RHost().View().mView);

    if (last_sector_id != IRender_Sector::INVALID_SECTOR_ID)
    {
        dsgraph.o.phase = PHASE_SMAP;
        dsgraph.r_pmask(true, false); // enable priority "0"
        dsgraph.set_Recorder(nullptr);
        dsgraph.o.use_hom = true;
        dsgraph.o.is_main_pass = true;
        dsgraph.o.sector_id = last_sector_id;
        dsgraph.o.portal_traverse_flags = CPortalTraverser::VQ_HOM | CPortalTraverser::VQ_SSA | CPortalTraverser::VQ_FADE;
        dsgraph.o.spatial_traverse_flags = ISpatial_DB::O_ORDERED;
        dsgraph.o.spatial_types = STYPE_RENDERABLE | STYPE_LIGHTSOURCE;
        dsgraph.o.view_pos = RHost().View().vCameraPosition;
        dsgraph.o.xform = m_zfill;
        dsgraph.o.view_frustum = ViewBase;
        dsgraph.o.query_box_side = VIEWPORT_NEAR + EPS_L;
        dsgraph.o.precise_portals = true;

        dsgraph.build_subspace();
    }
    BasicStats.Culling.End();
}

// ожидание GPU прошлого кадра и готовности отсечения основного прохода
void CRender::rp_sync()
{
    BasicStats.WaitS.Begin();
    {
        q_sync_point.Wait(ps_r2_wait_sleep, ps_r2_wait_timeout);
    }
    BasicStats.WaitS.End();
    q_sync_point.End();

    r_main.sync();

    // net348: отсечение основного прохода готово (приёмники солнца - main_coarse_structure) -
    // карты каскадов старого солнца пишутся на воркере, пока основной поток рисует G-буфер,
    // траву, HUD, следы; ждёт их rp_sun (r_sun_old.sync -> render)
#if defined(USE_DX11) // у GL своя копия старого солнца (xrRenderPC_GL/r2_R_sun.cpp)
    if (o.oldshadowcascades)
        r_sun_old.start_async();
#endif
}

// очистка целей G-буфера; при r2_zfill - заодно глубина без цвета
void CRender::rp_scene_prepare()
{
    auto& dsgraph = get_imm_context();
    if (ps_r2_ls_flags.test(R2FLAG_ZFILL))
    {
        // flush
        Target->phase_scene_prepare();
        dsgraph.cmd_list.set_ColorWriteEnable(FALSE);
        dsgraph.render_graph(0);
        dsgraph.cmd_list.set_ColorWriteEnable();
    }
    else
    {
        Target->phase_scene_prepare();
    }
}

// G-буфер, часть 0: уровень (без разрезки - и HUD, LOD, детали)
void CRender::rp_gbuffer()
{
    auto& dsgraph = get_imm_context();
    const bool split_the_scene_to_minimize_wait = ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE);

    //
    // Wireframe. OpenGL has always done it right here with glPolygonMode;
    // DirectX had nothing, because on DX the fill mode lives inside the
    // rasterizer state that every shader element brings with it, so there is no
    // one switch to flip. Overriding it on the state manager is the equivalent.
    //
    // It belongs at this call site and not inside render_graph: the sun
    // cascades, the shadow maps and the rain pass all go through that same
    // function, and drawing those as lines does not show geometry, it turns the
    // lighting into noise. Both switches are honoured - the engine's own
    // rs_wireframe and r4_wireframe, which is the one the SDK panel uses.
    const bool wireframe =
        RHost().DeviceFlags().test(rsWireframe) || ps_r2_ls_flags_ext.test(R2FLAGEXT_WIREFRAME);
#ifdef USE_OGL
    if (wireframe)
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
#else
    if (wireframe)
        dsgraph.cmd_list.set_FillModeOverride(true);
#endif
    if (!split_the_scene_to_minimize_wait)
    {
        PIX_EVENT(DEFER_PART0_NO_SPLIT);
        // level, DO NOT SPLIT
        Target->phase_scene_begin();
        dsgraph.render_hud();
        dsgraph.render_graph(0);
        dsgraph.render_lods(true, true);
        if (Details)
            Details->Render(dsgraph.cmd_list);
        Target->phase_scene_end();
    }
    else
    {
        PIX_EVENT(DEFER_PART0_SPLIT);
        // level, SPLIT
        {
            // net347: очистка и привязка целей G-буфера - отдельным отрезком GPU (gpu_gb)
            const bool gpu_split = ps_r__gpu_passes && frame_census::enabled();
            if (gpu_split)
                MarkerBegin("gb:scene_begin");
            Target->phase_scene_begin();
            if (gpu_split)
                MarkerEnd();
        }
        dsgraph.render_graph(0);
        Target->disable_aniso();
    }
#ifdef USE_OGL
    if (wireframe)
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
#else
    if (wireframe)
        dsgraph.cmd_list.set_FillModeOverride(false, D3DFILL_SOLID);
#endif
}

// OCCQ и видимость источников: какие рисовать сразу, какие ждут запросов
void CRender::rp_light_vis()
{
    auto& dsgraph = get_imm_context();
    Target->phase_occq();
    LP_normal.clear();
    LP_pending.clear();
    if (o.msaa)
    {
#if defined(USE_DX11)
        dsgraph.cmd_list.set_ZB(Target->rt_MSAADepth->pZRT[dsgraph.cmd_list.context_id]);
#elif defined(USE_OGL)
        dsgraph.cmd_list.set_ZB(Target->rt_MSAADepth->pZRT);
#endif
    }
    {
        PIX_EVENT(DEFER_TEST_LIGHT_VIS);
        light_Package& LP = Lights.package;

        // stats
        Stats.l_shadowed = LP.v_shadowed.size();
        Stats.l_unshadowed = LP.v_point.size() + LP.v_spot.size();
        Stats.l_total = Stats.l_shadowed + Stats.l_unshadowed;

        // Сколько источников реально дошло до накопления.
        //
        // «Не хватает общего света» при живых солнце и тенях - это либо меньше
        // источников, либо меньше их вклад. Первое видно отсюда бесплатно:
        // счётчики уже считаются, надо только напечатать их на изменение. Числа
        // округляем до десятка, иначе строка полезет на каждый шаг камеры.
        {
            const u32 bucket = (u32(Stats.l_shadowed) / 10) | ((u32(Stats.l_unshadowed) / 10) << 8);
            static u32 s_reported = u32(-1);
            if (bucket != s_reported)
            {
                s_reported = bucket;
                Msg("~ lights accumulated: shadowed=%u unshadowed=%u (point=%u spot=%u)",
                    u32(Stats.l_shadowed), u32(Stats.l_unshadowed),
                    u32(LP.v_point.size()), u32(LP.v_spot.size()));
            }
        }

        // perform tests
        size_t count = 0;
        count = _max(count, LP.v_point.size());
        count = _max(count, LP.v_spot.size());
        count = _max(count, LP.v_shadowed.size());
        for (size_t it = 0; it < count; it++)
        {
            if (it < LP.v_point.size())
            {
                light* L = LP.v_point[it];
                L->vis_prepare(dsgraph.cmd_list);
                if (L->vis.pending)
                    LP_pending.v_point.push_back(L);
                else
                    LP_normal.v_point.push_back(L);
            }
            if (it < LP.v_spot.size())
            {
                light* L = LP.v_spot[it];
                L->vis_prepare(dsgraph.cmd_list);
                if (L->vis.pending)
                    LP_pending.v_spot.push_back(L);
                else
                    LP_normal.v_spot.push_back(L);
            }
            if (it < LP.v_shadowed.size())
            {
                light* L = LP.v_shadowed[it];
                L->vis_prepare(dsgraph.cmd_list);
                if (L->vis.pending)
                    LP_pending.v_shadowed.push_back(L);
                else
                    LP_normal.v_shadowed.push_back(L);
            }
        }
    }
    LP_normal.sort();
    LP_pending.sort();
}

// G-буфер, часть 1 (при разрезке сцены): HUD, LOD, детали
void CRender::rp_gbuffer_late()
{
    PIX_EVENT(DEFER_PART1_SPLIT);
    auto& dsgraph = get_imm_context();
    // skybox can be drawn here
    if (false)
    {
        Target->u_setrt(dsgraph.cmd_list, Target->rt_Generic_0_r, Target->rt_Generic_1_r, nullptr, Target->rt_MSAADepth);
        dsgraph.cmd_list.set_CullMode(CULL_NONE);
        dsgraph.cmd_list.set_Stencil(FALSE);

        // draw skybox
        dsgraph.cmd_list.set_ColorWriteEnable();
        dsgraph.cmd_list.set_Z(false);
        RHost().Environment().RenderSky();
        dsgraph.cmd_list.set_Z(true);
    }

    // level
    Target->phase_scene_begin();
    dsgraph.render_hud();
    dsgraph.render_lods(true, true);
    if (Details)
        Details->Render(dsgraph.cmd_list);
    Target->phase_scene_end();
}

// интерфейс предмета в руках (прицел, дисплеи) - в G-буфер
void CRender::rp_hud_ui()
{
    auto& dsgraph = get_imm_context();
    Target->phase_wallmarks();
    dsgraph.render_hud_ui();
}

// следы от попаданий
void CRender::rp_wallmarks()
{
    PIX_EVENT(DEFER_WALLMARKS);
    Target->phase_wallmarks();
    g_r = 0;
    Wallmarks->Render(); // wallmarks has priority as normal geometry
}

// сброс OCCQ источников прошлого кадра
void CRender::rp_flush_occq()
{
    PIX_EVENT(DEFER_FLUSH_OCCLUSION);
    u32 it = 0;
    for (it = 0; it < Lights_LastFrame.size(); it++)
    {
        if (0 == Lights_LastFrame[it])
            continue;
        try
        {
            for (int id = 0; id < R__NUM_CONTEXTS; ++id)
                Lights_LastFrame[it]->svis[id].flushoccq();
        }
        catch (...)
        {
            Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
        }
    }
    Lights_LastFrame.clear();
}

// края MSAA - в старший бит трафарета
void CRender::rp_msaa_edges()
{
    PIX_EVENT(MARK_MSAA_EDGES);
    Target->mark_msaa_edges();
}

// дождь: карта теней от дождя (отсечение шло параллельно)
void CRender::rp_rain_sync()
{
    r_rain.sync();
}

// SDK: «только свет»
void CRender::rp_light_only()
{
    // "Только свет". Точка выбрана единственно возможная: G-буфер уже заполнен
    // геометрией, декалями и краями MSAA, но его ещё не прочитал ни один проход
    // освещения - ни солнце, ни точечные источники, ни сведение. Поэтому белое
    // альбедо здесь видят все они разом, и подменять что-то в шейдерах не нужно.
    //
    // Гланец (альфа rt_Color) гасим в ноль вместе с цветом: оставленный на
    // единице, он даёт выбеленные блики там, где в норме их нет.
    auto& dsgraph = get_imm_context();
    // Через dsgraph.cmd_list, а не через RCache: в R4 G-буфер заполняет
    // именно этот список команд, и очистка с непосредственного контекста
    // встала бы в очередь не там, где нужно.
    PIX_EVENT(SDK_LIGHT_ONLY);
    dsgraph.cmd_list.ClearRT(Target->rt_Color, { 1.f, 1.f, 1.f, 0.f });

    // Нормали - отдельным флагом и по умолчанию нетронутые. Распрямлённые
    // (в видовом пространстве - строго на камеру) дают равномерную заливку:
    // видно расположение источников, но не рельеф.
    //
    // Отдельной цели нормалей может не быть вовсе: при gbuffer_opt они
    // упакованы в цель позиции, и rt_Normal тогда не создаётся (см.
    // CRenderTarget - create() стоит под `if (!options.gbuffer_opt)`).
    // Прежняя запись разыменовывала её без проверки и падала на CoP, где
    // этот режим включён по умолчанию.
    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_FLAT_NORMALS))
    {
        if (Target->rt_Normal._get())
        {
            dsgraph.cmd_list.ClearRT(Target->rt_Normal, { 0.f, 0.f, 1.f, 0.f });
        }
        else
        {
            static bool s_reported = false;
            if (!s_reported)
            {
                s_reported = true;
                Msg("! flat normals: there is no separate normal target - "
                    "nothing to flatten while gbuffer_opt is on");
            }
        }
    }
}

// солнце: каскады теней и накопление
void CRender::rp_sun()
{
    auto& dsgraph = get_imm_context();
    PIX_EVENT(DEFER_SUN);
    Stats.l_visible++;
    if (!RImplementation.o.oldshadowcascades)
        r_sun.sync();
    else
        r_sun_old.sync();
    Target->accum_direct_blend(dsgraph.cmd_list);
}

// накопитель света и самосвечение
void CRender::rp_self_illum()
{
    PIX_EVENT(DEFER_SELF_ILLUM);
    auto& dsgraph = get_imm_context();
    Target->phase_accumulator(dsgraph.cmd_list);
    // Render emissive geometry, stencil - write 0x0 at pixel pos
    dsgraph.cmd_list.set_xform_project(RHost().View().mProject);
    dsgraph.cmd_list.set_xform_view(RHost().View().mView);
    // Stencil - write 0x1 at pixel pos -
    if (!o.msaa)
    {
        dsgraph.cmd_list.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0xff,
            D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
    }
    else
    {
        dsgraph.cmd_list.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f,
            D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
    }
    dsgraph.cmd_list.set_CullMode(CULL_CCW);
    dsgraph.cmd_list.set_ColorWriteEnable();
    dsgraph.render_emissive();
}

// источники: готовые, затем ждущие OCCQ
void CRender::rp_lights()
{
    {
        PIX_EVENT(DEFER_LIGHT_NO_OCCQ);
        render_lights(LP_normal);
    }

    // Lighting, dependant on OCCQ
    {
        PIX_EVENT(DEFER_LIGHT_OCCQ);
        render_lights(LP_pending);
    }
}

// сведение: SSAO, свет, прозрачное, bloom, искажения, блики, постобработка
void CRender::rp_combine()
{
    PIX_EVENT(DEFER_LIGHT_COMBINE);
    Target->phase_combine();
}

void CRender::Render()
{
    ZoneScoped;
#if defined(USE_DX11)
    TracyD3D11Zone(HW.profiler_ctx, "Render");
#endif
    PIX_EVENT(CRender_Render);

    g_r = 1;

    rmNormal(RCache);

    const bool bMenu = RHost().MainMenuCanSkipSceneRendering();

    // XXX: do we need to handle case when there is level, but HUD isn't loaded yet?
    // if (!(RHost().HasLevel() && g_hud) || bMenu)
    if (!RHost().HasLevel() || bMenu)
    {
        Target->u_setrt(RCache, RHost().Frame().dwWidth, RHost().Frame().dwHeight, Target->get_base_rt(), 0, 0, Target->get_base_zb());
        return;
    }

    if (m_bFirstFrameAfterReset)
    {
        m_bFirstFrameAfterReset = false;
        return;
    }

    // net334: порядок и условия - те же, что были в одной функции (до net334 - r2_R_render.cpp,
    // Render, ~420 строк)
    static const frame_phase phases[] = {
        {"rp_zprefill", &CRender::rp_zprefill_on, &CRender::rp_zprefill},
        {"rp_sync", nullptr, &CRender::rp_sync},
        {"rp_scene_prepare", nullptr, &CRender::rp_scene_prepare},
        {"rp_gbuffer", nullptr, &CRender::rp_gbuffer},
        {"rp_light_vis", nullptr, &CRender::rp_light_vis},
        {"rp_gbuffer_late", &CRender::rp_split_on, &CRender::rp_gbuffer_late},
        {"rp_hud_ui", &CRender::rp_hud_ui_on, &CRender::rp_hud_ui},
        {"rp_wallmarks", &CRender::rp_wallmarks_on, &CRender::rp_wallmarks},
        {"rp_flush_occq", nullptr, &CRender::rp_flush_occq},
        {"rp_msaa_edges", &CRender::rp_msaa_on, &CRender::rp_msaa_edges},
        {"rp_rain_sync", nullptr, &CRender::rp_rain_sync},
        {"rp_light_only", &CRender::rp_light_only_on, &CRender::rp_light_only},
        {"rp_sun", nullptr, &CRender::rp_sun},
        {"rp_self_illum", nullptr, &CRender::rp_self_illum},
        {"rp_lights", nullptr, &CRender::rp_lights},
        {"rp_combine", nullptr, &CRender::rp_combine},
    };
    // net355: запрос r__step из консоли действует на один кадр уровня
    if (ps_r__step[0])
    {
        xr_strcpy(m_step, ps_r__step);
        ps_r__step[0] = 0;
        m_step_index = 0;
    }
    run_frame_phases(phases, std::size(phases));
    m_step[0] = 0;

    VERIFY(get_imm_context().mapDistort.empty());
}

void CRender::render_forward()
{
    ZoneScoped;
    auto& dsgraph = get_imm_context();

    //******* Main render - second order geometry (the one, that doesn't support deffering)
    //.todo: should be done inside "combine" with estimation of of luminance, tone-mapping, etc.
    {
        //	Igor: we don't want to render old lods on next frame.
        dsgraph.mapLOD.clear();
        dsgraph.render_graph(1); // normal level, secondary priority
        dsgraph.PortalTraverser.fade_render(); // faded-portals
        dsgraph.render_sorted(); // strict-sorted geoms
        RHost().Environment().RenderLast(); // rain/thunder-bolts
    }
}

// Перед началом рендера мира --#SM+#--
void CRender::BeforeWorldRender() {}

// После рендера мира и пост-эффектов --#SM+#--
void CRender::AfterWorldRender() {}
} // namespace xray::render::RENDER_NAMESPACE
