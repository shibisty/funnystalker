#include "stdafx.h"
#if defined(USE_DX11)
#include "Engine/Render/xrRender/rhi/dx11ResourceCreate.h" // net795 (GL этот файл тоже собирает)
#include "Engine/Render/xrRender/rhi/dx11RhiOps.h" // net835
#endif

#include "Core/xrCore/Threading/TaskManager.hpp"
#include "Core/xrCore/frame_census.h" // net334: время фаз

#ifdef XR_RENDER_NG
#include "Engine/Render/xrRenderNG/ng_frame_graph.h" // net1373 (NG1a): граф кадра NG - описание и сверка
#endif
#include <filesystem> // net435: снимки r__step
#include <fstream>


#include "Engine/Render/xrRender/FBasicVisual.h"
#include "Engine/Render/xrRender/dg/dg_passes.h" // net468: dg::linear_depth
#include "Engine/Render/xrRender/dg/dg_library.h" // mm5 (LW3c): lw::frame
#include "Engine/Render/xrRender/Blender.h" // net942 (FP4.2): блендер импостора
#include "Engine/Render/xrRender/FVF.h"

namespace xray::render::RENDER_NAMESPACE
{
void CRender::RenderMenu()
{
    DG_GPU_ZONE(gpu_zone, "render_menu"); // net862: профайлер GPU - бэкенд (Tracy D3D11; на D3D12 - нет)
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

// net1407: фаза кадра, которую можно выключить (r_stage_<фаза>); 0 - фаза не выключается
static u32 frame_stage_of(pcstr phase)
{
    static const struct
    {
        pcstr name;
        u32 stage;
    } map[] = {
        {"rp_hud_ui", RSTAGE_HUD_UI},
        {"rp_wallmarks", RSTAGE_WALLMARKS},
        {"rp_self_illum", RSTAGE_SELF_ILLUM},
        {"rp_lights", RSTAGE_LIGHTS},
    };
    for (const auto& m : map)
        if (0 == xr_strcmp(m.name, phase))
            return m.stage;
    return 0;
}

// net1410: фазы, которые при выключении просто не идут (r_stage_<фаза>, ps_r_stage2); 0 - не из их числа
static u32 frame_stage2_of(pcstr phase)
{
    static const struct
    {
        pcstr name;
        u32 stage;
    } map[] = {
        {"rp_zprefill", RSTAGE2_ZPREFILL},
        {"rp_scene_prepare", RSTAGE2_SCENE_PREPARE},
        {"rp_gbuffer_depth", RSTAGE2_GBUFFER_DEPTH},
        {"rp_msaa_edges", RSTAGE2_MSAA_EDGES},
    };
    for (const auto& m : map)
        if (0 == xr_strcmp(m.name, phase))
            return m.stage;
    return 0;
}

void CRender::run_frame_phases(const frame_phase* phases, size_t count)
{
    for (size_t i = 0; i < count; ++i)
    {
        const frame_phase& phase = phases[i];
        if (phase.enabled && !(this->*phase.enabled)())
            continue;
        // net1407: этап выключен из консоли/SDK. У фаз света накопитель всё равно должен быть очищен в этом
        // кадре (его чистит первый phase_accumulator кадра) - иначе сведение взяло бы свет прошлого кадра.
        if (const u32 stage2 = frame_stage2_of(phase.name); stage2 && !r_stage2_on(stage2)) // net1410
            continue;
        if (const u32 stage = frame_stage_of(phase.name); stage && !r_stage_on(stage))
        {
            auto& skipped = get_imm_context();
            if (stage == RSTAGE_SELF_ILLUM || stage == RSTAGE_LIGHTS)
                Target->phase_accumulator(skipped.cmd_list);
            // net1408: списки, которые чистит сама выключенная фаза (render_and_clean), - иначе копятся по кадрам
            if (stage == RSTAGE_SELF_ILLUM)
            {
                skipped.mapEmissive.clear();
                skipped.mapHUDEmissive.clear();
            }
            else if (stage == RSTAGE_WALLMARKS)
                skipped.mapWmark.clear();
            continue;
        }
        MarkerBegin(phase.name);
        {
            const pcstr outer = g_rphase;
            g_rphase = phase.name;
            frame_census::Scope census("rphase", phase.name);
#ifdef XR_RENDER_NG
            ng::phase_enter(phase.name); // net1373 (NG1a)
#endif
            (this->*phase.execute)();
#ifdef XR_RENDER_NG
            ng::phase_exit();
#endif
            g_rphase = outer;
        }
        MarkerEnd();
#ifdef XR_RENDER_NG
        {
            // net1374 (NG1b): узлы NG после фазы (граф расширяемый)
            const ng::Node* nodes[8];
            const int n = ng::nodes_after(phase.name, nodes, 8);
            for (int k = 0; k < n; ++k)
            {
                MarkerBegin(nodes[k]->decl.name);
                {
                    const pcstr outer = g_rphase;
                    g_rphase = nodes[k]->decl.name;
                    frame_census::Scope census("rphase", nodes[k]->decl.name);
                    ng::phase_enter(nodes[k]->decl.name);
                    nodes[k]->run();
                    ng::phase_exit();
                    g_rphase = outer;
                }
                MarkerEnd();
            }
        }
#endif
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
// net435: без FS-писателя - тот при нехватке места валит игру (R_ASSERT «Disk maybe full», 02.10). Проверка места до
// записи и отказ с сообщением; false - снимок не записан
bool step_write_dds(pcstr file, u32 w, u32 h, const xr_vector<u16>& rgba16f)
{
    namespace fs = std::filesystem;
    string_path full;
    FS.update_path(full, "$app_data_root$", file, false);
    const fs::path path(full);
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const u64 need = 128 + u64(rgba16f.size()) * sizeof(u16);
    const fs::space_info space = fs::space(path.parent_path(), ec);
    // запас 256 МБ - чтобы не забрать у игры и системы последнее
    if (!ec && space.available < need + (u64(256) << 20))
    {
        Msg("! r__step: not enough disk space for %s (%llu MB free) - capture stopped; delete old captures/step_*",
            file, (unsigned long long)(space.available >> 20));
        return false;
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        Msg("! r__step: can't create %s", file);
        return false;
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
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out.write(reinterpret_cast<const char*>(rgba16f.data()), std::streamsize(rgba16f.size() * sizeof(u16)));
    out.close();
    if (!out)
    {
        Msg("! r__step: write failed for %s (disk full?) - capture stopped", file);
        fs::remove(path, ec);
        return false;
    }
    return true;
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
    step_target targets[6]; // net434: + экспозиция (lum64, lum8, lum)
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
        // net434: экспозиция кадра (после phase_combine пулы уже переставлены - свежая в [0])
        add("lum64", Target->rt_LUM_64._get());
        add("lum8", Target->rt_LUM_8._get());
        add("lum", Target->rt_LUM_pool[(RHost().Frame().dwFrame % HW.Caps.iGPUNumReal) * 2]._get());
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
        if (!step_write_dds(file, w, h, pixels))
        {
            // net435: места нет - снимок этого кадра и пары прекратить
            m_step[0] = 0;
            m_step_failed = true;
            return;
        }
        Msg("* r__step: %s: %s %ux%u -> %s", phase, targets[i].name, w, h, file);
    }
    // net1389: снимок = копия + Map контекстом Diligent (WaitForIdle): кэш состояний движка не знает, что цели/состояние
    // сброшены, и следующая фаза (rp_self_illum, rp_lights) могла рисовать в никуда - в парах 10/11_*_accum выходили
    // нулевыми при ненулевом 09_rp_sun_accum. Сбросить кэш, как после прочих проходов Diligent
    get_imm_context().cmd_list.Invalidate();
    // net778: чем снят снимок - r__step_compare печатает это у обеих папок (сравнение «классики» DG с R4 без
    // перезапуска после r_pipeline 0 сравнивало новый конвейер: DLSS 370x278 против 640x480 R4)
    string_path info_rel, info;
    xr_sprintf(info_rel, "captures" DELIMITER "step_%s_%u" DELIMITER "info.txt",
        RHost().HasLevel() ? RHost().LevelName().c_str() : "nolevel", RHost().Frame().dwFrame);
    FS.update_path(info, "$app_data_root$", info_rel, false);
    if (!std::filesystem::exists(info))
    {
        if (std::ofstream f{ info }; f)
        {
            f << "renderer=dg pipeline=" << (pipeline_new() ? "new" : "classic") << "\n";
        }
    }
}

bool CRender::rp_zprefill_on() const { return ps_r2_ls_flags.test(R2FLAG_ZFILL); }
bool CRender::rp_split_on() const { return ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE); }
bool CRender::rp_hud_ui_on() const { return RHost().HUD() && RHost().HUD()->RenderActiveItemUIQuery(); }
bool CRender::rp_wallmarks_on() const { return Wallmarks != nullptr && !lw::level_hidden(); } // mm11: мир - локация
// net468 (GB2): гибрид глубины - G-буфер 2 и dg_gbuffer_depth 1
bool CRender::rp_gbuffer_depth_on() const
{
    return o.dg_gbuffer && ps_dg_gbuffer_depth != 0;
}

// net468 (GB2): z вида - не из G-буфера (цель 0 там не привязана, phase_scene_begin), а из буфера глубины сцены
// (Diligent, dg::linear_depth); дальше свет и постобработка читают rt_Position как прежде
void CRender::rp_gbuffer_depth()
{
    const auto& view = RHost().View();
    dg::LinearDepthInputs in;
    in.depth = Target->rt_MSAADepth->pSurface;
    in.output = Target->rt_Position->pSurface;
    in.proj[0] = view.mProject._33;
    in.proj[1] = view.mProject._43;
    if (m_dg_hud_frame == RHost().Frame().dwFrame)
    {
        in.hud[0] = m_dg_hud_z[0];
        in.hud[1] = m_dg_hud_z[1];
    }
    if (dg::linear_depth(in))
        RCache.Invalidate();
    else
    {
        static bool reported = false;
        if (!reported)
            Msg("! DG: linear depth pass failed - G-buffer depth is not written this frame");
        reported = true;
    }
}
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
        if (r_stage2_on(RSTAGE2_SYNC)) // net1410: этап выключен - GPU не ждём (задачи отсечения ниже ждём всегда)
            q_sync_point.Wait(ps_r2_wait_sleep, ps_r2_wait_timeout);
    }
    BasicStats.WaitS.End();
    q_sync_point.End();

    r_main.sync();
    // net437: дрожание TAA. net457: обычно уже в rp_cull_init (до задач отсечения - солнце/дождь на воркерах читают
    // матрицы вида, а taa_begin их переписывал, пока задача солнца шла); здесь - если Calculate не было
    taa_begin();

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
    Gd3Cull(dsgraph.cmd_list); // net891 (GD3): отбор статики на GPU - до целей G-буфера
    const bool split_the_scene_to_minimize_wait = ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE);
    // net1410: этап rp_gbuffer выключен - геометрия проходится как обычно (списки чистит рисование), но без записи
    // цвета: цели G-буфера остаются пустыми. Тот же приём, что у r2_zfill в rp_scene_prepare.
    const bool hidden = !r_stage2_on(RSTAGE2_GBUFFER);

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
    if (wireframe)
        dsgraph.cmd_list.set_FillModeOverride(true);
    if (!split_the_scene_to_minimize_wait)
    {
        PIX_EVENT(DEFER_PART0_NO_SPLIT);
        // level, DO NOT SPLIT
        Target->phase_scene_begin();
        if (hidden)
            dsgraph.cmd_list.set_ColorWriteEnable(FALSE);
        dsgraph.render_hud();
        dsgraph.render_graph(0);
        Gd3HizPass2(dsgraph.cmd_list); // net904: Hi-Z проход 2 - закрытое в прошлом кадре, открывшееся в этом
        dsgraph.render_lods(true, true);
        if (Details)
            Details->Render(dsgraph.cmd_list);
        if (hidden)
            dsgraph.cmd_list.set_ColorWriteEnable();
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
        if (hidden)
            dsgraph.cmd_list.set_ColorWriteEnable(FALSE);
        dsgraph.render_graph(0);
        Gd3HizPass2(dsgraph.cmd_list); // net904
        Target->disable_aniso();
    }
    if (hidden)
        dsgraph.cmd_list.set_ColorWriteEnable();
    if (wireframe)
        dsgraph.cmd_list.set_FillModeOverride(false, D3DFILL_SOLID);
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
                DiagMsg("~ lights accumulated: shadowed=%u unshadowed=%u (point=%u spot=%u)",
                    u32(Stats.l_shadowed), u32(Stats.l_unshadowed),
                    u32(LP.v_point.size()), u32(LP.v_spot.size()));
            }
        }

        // perform tests
        size_t count = 0;
        count = _max(count, LP.v_point.size());
        count = _max(count, LP.v_spot.size());
        count = _max(count, LP.v_shadowed.size());
        if (!r_stage2_on(RSTAGE2_LIGHT_VIS)) // net1410: этап выключен - источники не проверяются, списки кадра пустые
            count = 0;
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
    {
        // net515: снимок источников для объёмного тумана - ближайшие к камере (до 32), в пределах сетки тумана
        light_Package& LP = Lights.package;
        const Fvector& cam = RHost().View().vCameraPosition;
        const float reach = ps_dg_fog_far + 20.f;
        // net524: порядок - по вкладу (яркость · r² / (r² + d²), d - до центра), а не по близости: яркий фонарь
        // поодаль важнее тусклой лампочки рядом. Прожектор/фонарик с тенью и старым объёмным конусом - мимо
        // (иначе два конуса друг в друге): свой конус у него с тенью, у тумана теней источников пока нет
        const bool old_vol = RImplementation.o.advancedpp && ps_r2_ls_flags.is(R2FLAG_VOLUMETRIC_LIGHTS);
        u32 skipped_vol = 0;
        struct Cand
        {
            float d2; // ключ сортировки: меньше - важнее
            light* L;
        };
        xr_vector<Cand> cand;
        const auto take = [&](const xr_vector<light*>& v) {
            for (light* L : v)
            {
                if (!L || !L->flags.bActive || L->range <= 0.01f)
                    continue;
                const float dc = cam.distance_to(L->position);
                const float d = dc - L->range;
                if (d > reach)
                    continue;
                if (ps_dg_fog_lights_skip_vol && old_vol && L->flags.type == IRender_Light::SPOT && L->shadow_now() &&
                    L->flags.bVolumetric)
                {
                    ++skipped_vol;
                    continue;
                }
                float key = std::max(d, 0.f);
                if (ps_dg_fog_lights_pick)
                {
                    const float lum = std::max(L->color.r, std::max(L->color.g, L->color.b));
                    const float r2 = L->range * L->range;
                    key = -(std::max(lum, 0.f) * r2 / (r2 + dc * dc));
                }
                cand.push_back({key, L});
            }
        };
        take(LP.v_point);
        take(LP.v_spot);
        take(LP.v_shadowed);
        std::sort(cand.begin(), cand.end(), [](const Cand& a, const Cand& b) { return a.d2 < b.d2; });
        m_dg_fog_lights.clear();
        // net526: слои теней прожекторов - прошлого кадра (туман считается до теней этого кадра)
        m_dg_fog_lsm_prev_n = m_dg_fog_lsm_cur_n;
        for (u32 s = 0; s < 4; ++s)
        {
            m_dg_fog_lsm_prev[s] = m_dg_fog_lsm_cur[s];
            std::memcpy(&m_dg_fog_lsm_mats[s * 16], &m_dg_fog_lsm_prev[s].m, 16 * sizeof(float));
        }
        m_dg_fog_lsm_cur_n = 0;
        m_dg_fog_lsm_want.clear();
        u32 taken = 0;
        u32 lsm_skipped = 0; // net527
        static xr_vector<const light*> fade_taken; // net535
        fade_taken.clear();
        u32 fade_out = 0;
        for (size_t i = 0; i < cand.size() && taken < 32; ++i)
        {
            const light* L = cand[i].L;
            if (L->flags.type == IRender_Light::DIRECT || L->flags.type == IRender_Light::REFLECTED)
                continue;
            // часть точечного с тенью (OMNIPART, до 6 штук) - как точечный, один раз на позицию
            const bool spot = L->flags.type == IRender_Light::SPOT;
            bool dup = false;
            for (size_t k = 0; k < m_dg_fog_lights.size(); k += 3)
                if (m_dg_fog_lights[k].w == L->range && m_dg_fog_lights[k].x == L->position.x &&
                    m_dg_fog_lights[k].y == L->position.y && m_dg_fog_lights[k].z == L->position.z)
                    dup = true;
            if (dup)
                continue;
            ++taken;
            Fvector dir = L->direction;
            dir.normalize_safe();
            m_dg_fog_lights.push_back({L->position.x, L->position.y, L->position.z, L->range});
            m_dg_fog_lights.push_back({dir.x, dir.y, dir.z, spot ? _cos(L->cone * 0.5f) : -2.f});
            // net525: конус (фонарик, прожектор) в воздухе заметнее - луч узкий и яркий; лампы - как есть (без «молока»)
            const float boost = spot ? std::max(ps_dg_fog_spot_boost, 0.f) : 1.f;
            // net526: прожектор с тенью - в кандидаты на слой; слой прошлого кадра (если был) - в w (слой + 1)
            float lsm_slot = 0.f;
            if (ps_dg_fog_light_shadows && spot && L->shadow_now() && m_dg_fog_lsm_want.size() < 4)
            {
                m_dg_fog_lsm_want.push_back(L);
                for (u32 s = 0; s < m_dg_fog_lsm_prev_n; ++s)
                    if (m_dg_fog_lsm_prev[s].L == L)
                        lsm_slot = float(s + 1);
                // net527: прожектор с тенью без слоя (в прошлом кадре тень не рисовалась - объём света не виден,
                // закрыт стеной; или только появился) - в туман не берём: без тени его свет шёл сквозь стены
                if (lsm_slot == 0.f)
                {
                    m_dg_fog_lights.resize(m_dg_fog_lights.size() - 2); // две строки выше - назад
                    --taken;
                    ++lsm_skipped;
                    continue;
                }
            }
            m_dg_fog_lights.push_back({L->color.r * boost, L->color.g * boost, L->color.b * boost, lsm_slot});
            fade_taken.push_back(L);
        }
        // net535: плавное появление и угасание источников в тумане (смена набора 32 лучших, выход за дальность) -
        // вес на источник растёт/падает за dg_fog_lights_fade с; выпавший доживает своими последними строками (без тени,
        // указатель только для сравнения), до 8 сверх 32
        if (ps_dg_fog_lights_fade > 0.f)
        {
            const float rate = RHost().Frame().fTimeDelta / ps_dg_fog_lights_fade;
            for (auto& [ptr, f] : m_dg_fog_fade)
                f.seen = false;
            for (size_t k = 0; k < fade_taken.size(); ++k)
            {
                dg_fog_fade& f = m_dg_fog_fade[fade_taken[k]];
                f.w = std::min(f.w + rate, 1.f);
                f.seen = true;
                for (int r = 0; r < 3; ++r)
                    f.rows[r] = m_dg_fog_lights[k * 3 + r];
                Fvector4& c = m_dg_fog_lights[k * 3 + 2];
                c.x *= f.w;
                c.y *= f.w;
                c.z *= f.w;
            }
            u32 extra = 0;
            for (auto it = m_dg_fog_fade.begin(); it != m_dg_fog_fade.end();)
            {
                dg_fog_fade& f = it->second;
                if (!f.seen)
                {
                    f.w -= rate;
                    // прожектор с тенью без тени не доживает - иначе на полсекунды светит сквозь стену (net527)
                    if (f.w <= 0.f || f.rows[2].w > 0.f)
                    {
                        it = m_dg_fog_fade.erase(it);
                        continue;
                    }
                    if (extra < 8)
                    {
                        ++extra;
                        m_dg_fog_lights.push_back(f.rows[0]);
                        m_dg_fog_lights.push_back(f.rows[1]);
                        m_dg_fog_lights.push_back({f.rows[2].x * f.w, f.rows[2].y * f.w, f.rows[2].z * f.w, 0.f});
                    }
                }
                ++it;
            }
            fade_out = extra;
        }
        else
            m_dg_fog_fade.clear();
        static u32 log_time = 0;
        if (ps_dg_fog_lights_pick > 1 && RHost().Frame().dwTimeGlobal - log_time > 2000)
        {
            log_time = RHost().Frame().dwTimeGlobal;
            DiagMsg("~ dg: fog lights: candidates %u, taken %u, skipped volumetric %u, shadowed %u/%u (no shadow - out %u), "
                "fading out %u, weakest key %.3f",
                u32(cand.size()), taken, skipped_vol, m_dg_fog_lsm_prev_n, u32(m_dg_fog_lsm_want.size()), lsm_skipped, fade_out, taken && !cand.empty() ? cand[std::min<size_t>(taken, cand.size()) - 1].d2 : 0.f);
        }
    }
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
    const bool hidden = !r_stage2_on(RSTAGE2_GBUFFER_LATE); // net1410: как rp_gbuffer - без записи цвета
    if (hidden)
        dsgraph.cmd_list.set_ColorWriteEnable(FALSE);
    dsgraph.render_hud();
    dsgraph.render_lods(true, true);
    if (Details)
        Details->Render(dsgraph.cmd_list);
    if (hidden)
        dsgraph.cmd_list.set_ColorWriteEnable();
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

// net694 (окружение E4.0, проба): захват G-буфера куба из точки камеры - по грани за кадр (dg_capture_test 1). Свой
// контекст отсечения (как дождь): вид грани 90°, сектор точки, порталы без HOM; G-буфер DG в малые цели (z R32F,
// нормаль RGBA16, альбедо RGBA8, глубина D24S8) теми же шейдерами; итог каждой грани - в файлы
// _appdata_/captures/dg_cap_<грань>_{z,n,a}.raw (u32 ш, u32 в, RGBA16F) и время в лог. Решить по цене и картинке,
// делать ли E4.1 (кэш, расписание) и E4.2 (альбедо и нормали в кубы E2)
namespace
{
struct DgCaptureRT
{
    ref_rt z, n, a, zb;
    u32 res{};
};
struct DgCapture
{
    DgCaptureRT test, live; // проба 128² (в файлы), рабочий 64² (в массив кубов E4)
    int face{-1};
    Fvector at{};
    u32 live_faces{};
    float live_ms{};
    float log_time{};
};
DgCapture g_cap;
} // namespace

// net695: расписание и итог захвата - у кубов E2 (r4_rendertarget_phase_combine.cpp)
bool dg_rcube_capture_next(const Fvector& cam, int& slot, int& face, Fvector& center);
void dg_rcube_capture_done(int slot, int face, const Fvector& center);
u32 dg_rcube_slots();

// грань куба G-буфера из точки at: свой контекст отсечения, цели rt (z, нормаль, альбедо, глубина)
bool CRender::dg_capture_face(const Fvector& at, int f, void* rtp, float& calc_ms, float& draw_ms)
{
    DgCaptureRT& rt = *static_cast<DgCaptureRT*>(rtp);
    const u32 res = rt.res;
    static const Fvector dirs[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const Fvector ups[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    Fmatrix view, proj, full;
    view.build_camera_dir(at, dirs[f], ups[f]);
    proj.build_projection(deg2rad(90.f), 1.f, VIEWPORT_NEAR, 150.f);
    full.mul(proj, view);
    CTimer t;
    t.Start();
    const u32 id = alloc_context();
    if (id == R_dsgraph_structure::INVALID_CONTEXT_ID)
        return false;
    auto& ds = get_context(id);
    ds.o.phase = CRender::PHASE_NORMAL;
    ds.r_pmask(true, false);
    ds.set_Recorder(nullptr);
    ds.o.use_hom = false;
    ds.o.is_main_pass = false;
    ds.o.sector_id = ds.detect_sector(at);
    ds.o.portal_traverse_flags = 0;
    ds.o.spatial_traverse_flags = ISpatial_DB::O_ORDERED;
    ds.o.spatial_types = STYPE_RENDERABLE;
    ds.o.view_pos = at;
    ds.o.xform = full;
    ds.o.view_frustum.CreateFromMatrix(full, FRUSTUM_P_ALL);
    ds.o.query_box_side = VIEWPORT_NEAR + EPS_L;
    ds.o.precise_portals = true;
    ds.o.mt_calculate = false;
    const bool ok = ds.o.sector_id != IRender_Sector::INVALID_SECTOR_ID;
    if (ok)
        ds.build_subspace();
    calc_ms = t.GetElapsed_sec() * 1000.f;
    t.Start();
    if (ok)
    {
        auto& cl = ds.cmd_list;
        Target->u_setrt(cl, rt.z, rt.n, rt.a, rt.zb->pZRT[cl.context_id]);
        cl.ClearRT(rt.z->pRT, {0.f, 0.f, 0.f, 0.f});
        cl.ClearRT(rt.n->pRT, {0.f, 0.f, 0.f, 0.f});
        cl.ClearRT(rt.a->pRT, {0.f, 0.f, 0.f, 0.f});
        cl.ClearZB(rt.zb, 1.f, 0);
        cl.SetViewport({0, 0, float(res), float(res), 0.f, 1.f});
        cl.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        cl.set_CullMode(CULL_CCW);
        cl.set_ColorWriteEnable();
        cl.set_xform_world(Fidentity);
        cl.set_xform_view(view);
        cl.set_xform_project(proj);
        ds.render_graph(0);
        cl.submit();
    }
    release_context(id);
    auto& imm = get_imm_context().cmd_list;
    imm.Invalidate();
    imm.set_xform_world(Fidentity);
    imm.set_xform_view(RHost().View().mView);
    imm.set_xform_project(RHost().View().mProject);
    draw_ms = t.GetElapsed_sec() * 1000.f;
    return ok;
}

namespace
{
// net1396: ключи запуска для отладки зависания GPU на Припяти: настройки применяются до первого кадра (команды стенда `cmd` и user.ltx в обычном клиенте
// не успевают - вылет раньше): -dg_no_capture (захват кубов отражений), -dg_no_fp4 (импосторы деревьев), -dg_no_probe (зонды)
void dg_apply_off_keys()
{
    static const bool no_capture = strstr(Core.Params, "-dg_no_capture") != nullptr;
    static const bool no_fp4 = strstr(Core.Params, "-dg_no_fp4") != nullptr;
    static const bool no_probe = strstr(Core.Params, "-dg_no_probe") != nullptr;
    if (no_capture)
        ps_dg_rcube_capture = 0;
    if (no_fp4)
        ps_dg_fp4 = 0;
    if (no_probe)
        ps_dg_probe = 0.f;
}
} // namespace

// net1397 (NG4a-2): кэш карт теней ламп - копия всего слоя 0 атласа (глубина копируется только целым подресурсом) в слот
// массива и обратно. Слотов kLampCacheSlots; цель создаётся при первом обращении
void CRender::smap_lamp_cache_copy(bool to_cache, u32 slot)
{
    constexpr u32 kLampCacheSlots = 8;
    if (!o.HW_smap || !Target->rt_smap_depth._get() || slot >= kLampCacheSlots)
        return;
    auto& cache = Target->rt_smap_lamp_cache;
    if (!cache._get())
        cache.create("$user$ng_smap_lamp_cache", Target->rt_smap_depth->dwWidth, Target->rt_smap_depth->dwHeight,
            Target->rt_smap_depth->fmt, 1, kLampCacheSlots, Flags32{});
    if (!cache._get() || !cache->pSurface)
        return;
    auto* ictx = HW.get_context(CHW::IMM_CTX_ID);
    if (to_cache)
        dg_copy_region(ictx, cache->pSurface, slot, 0, 0, 0, Target->rt_smap_depth->pSurface, 0, nullptr);
    else
        dg_copy_region(ictx, Target->rt_smap_depth->pSurface, 0, 0, 0, 0, cache->pSurface, slot, nullptr);
}

void CRender::dg_capture()
{
    dg_apply_off_keys();
    if (!RHost().HasLevel())
    {
        g_cap.face = -1;
        return;
    }
    const auto make = [](DgCaptureRT& rt, u32 res, pcstr tag) {
        if (rt.z._get())
            return;
        rt.res = res;
        string64 nm;
        xr_sprintf(nm, "$user$dg_cap%s_z", tag);
        rt.z.create(nm, res, res, D3DFMT_R32F);
        xr_sprintf(nm, "$user$dg_cap%s_n", tag);
        rt.n.create(nm, res, res, D3DFMT_A16B16G16R16);
        xr_sprintf(nm, "$user$dg_cap%s_a", tag);
        rt.a.create(nm, res, res, D3DFMT_A8R8G8B8);
        xr_sprintf(nm, "$user$dg_cap%s_zb", tag);
        rt.zb.create(nm, res, res, D3DFMT_D24S8);
    };
    // проба (net694): 6 граней из точки камеры в файлы
    if (ps_dg_capture_test > 0)
    {
        make(g_cap.test, 128, "t");
        if (g_cap.face < 0)
        {
            g_cap.face = 0;
            g_cap.at = RHost().View().vCameraPosition;
            Msg("* dg capture: start at [%.2f,%.2f,%.2f], 128 x 128 x 6", g_cap.at.x, g_cap.at.y, g_cap.at.z);
        }
        const int f = g_cap.face;
        float calc_ms = 0.f, draw_ms = 0.f;
        const bool ok = dg_capture_face(g_cap.at, f, &g_cap.test, calc_ms, draw_ms);
        if (ok)
        {
            string_path dir;
            FS.update_path(dir, "$app_data_root$", "captures\\", false);
            VerifyPath(dir);
            const auto save = [&](CRT& rt, pcstr tag) {
                xr_vector<u16> px;
                u32 w = 0, h = 0;
                if (!step_read_rt(rt, px, w, h))
                    return;
                string_path fn;
                xr_sprintf(fn, "%sdg_cap_%d_%s.raw", dir, f, tag);
                if (FILE* fp = fopen(fn, "wb"))
                {
                    fwrite(&w, 4, 1, fp);
                    fwrite(&h, 4, 1, fp);
                    fwrite(px.data(), 2, px.size(), fp);
                    fclose(fp);
                }
            };
            save(*g_cap.test.z, "z");
            save(*g_cap.test.n, "n");
            save(*g_cap.test.a, "a");
        }
        Msg("* dg capture: face %d %s, cull %.2f ms, draw+submit %.2f ms (CPU)", f, ok ? "ok" : "no sector", calc_ms,
            draw_ms);
        if (++g_cap.face >= 6)
        {
            g_cap.face = -1;
            ps_dg_capture_test = 0;
            Msg("* dg capture: done, files in %s", "_appdata_\\captures");
        }
        return;
    }
    g_cap.face = -1;
    // net695 (E4.1): рабочий захват - по грани за кадр в массив кубов E2 (альбедо 64²)
    if (ps_dg_rcube <= 0.f || ps_dg_rcube_capture <= 0)
        return;
    int slot = -1, face = 0;
    Fvector center;
    if (!dg_rcube_capture_next(RHost().View().vCameraPosition, slot, face, center))
        return;
    constexpr u32 res = 64;
    make(g_cap.live, res, "l");
    rhi::Resource* dst = dg::rcube_capture_array(dg_rcube_slots(), res);
    if (!dst)
        return;
    float calc_ms = 0.f, draw_ms = 0.f;
    if (dg_capture_face(center, face, &g_cap.live, calc_ms, draw_ms))
    {
        const UINT sub = 0 + (slot * 6 + face) * 1; // net862: = D3D11CalcSubresource(мип 0, слой, 1 мип) - без d3d11.h
        auto* imm = HW.get_context(CHW::IMM_CTX_ID);
        dg_copy_region(imm, dst, sub, 0, 0, 0, g_cap.live.a->pSurface, 0, nullptr);
        // net699 (E4.3): нормаль и z грани - для света захвата на GPU
        if (rhi::Resource* dn = dg::rcube_capture_array(dg_rcube_slots(), res, 1))
            dg_copy_region(imm, dn, sub, 0, 0, 0, g_cap.live.n->pSurface, 0, nullptr);
        if (rhi::Resource* dz = dg::rcube_capture_array(dg_rcube_slots(), res, 2))
            dg_copy_region(imm, dz, sub, 0, 0, 0, g_cap.live.z->pSurface, 0, nullptr);
    }
    dg_rcube_capture_done(slot, face, center); // и без сектора - грань пустая (чёрная), куб не встаёт
    ++g_cap.live_faces;
    g_cap.live_ms = std::max(g_cap.live_ms, calc_ms + draw_ms);
    const float now = RHost().Frame().fTimeGlobal;
    if (ps_dg_rcube_debug && now - g_cap.log_time > 5.f)
    {
        g_cap.log_time = now;
        DiagMsg("~ dg: rcube capture: %u faces in 5 s, peak %.2f ms CPU", g_cap.live_faces, g_cap.live_ms);
        g_cap.live_faces = 0;
        g_cap.live_ms = 0.f;
    }
}

// net939 (FP4.1): запекание импосторов деревьев. Порода (группа FLOD по набору сеток, образец - одна группа уровня)
// рисуется своими шейдерами G-буфера HQ в 64 кадра полуоктаэдра верхней полусферы (8x8, кадр 32x32, ортопроекция
// по сфере группы) в цели z (R32F), нормаль (RGBA16), альбедо (RGBA8) - как захват кубов E4 - и копируется в слой
// атласов fp4_atlas_array. По породе за кадр (в т.ч. под экраном загрузки).
namespace
{
constexpr u32 kFp4Grid = 8, kFp4Frame = 32, kFp4Res = kFp4Grid * kFp4Frame;
DgCaptureRT g_fp4_rt;
// net942 (FP4.2): рисование импосторов - шейдер (блендер ниже), квад (индексы QuadIB, вершины - SV_VertexID),
// атласы как текстуры движка $user$fp4_a/n/z
ref_shader g_fp4_sh;
ref_shader g_horizon_sh; // net954 (FP6.2)
ref_shader g_ocean_sh; // net957: мировой океан
ref_geom g_ocean_geom;
VertexStagingBuffer g_ocean_vb;
IndexStagingBuffer g_ocean_ib;
u32 g_ocean_verts = 0, g_ocean_tris = 0;
ref_geom g_fp4_geom;
ref_texture g_fp4_tex[3];
bool g_fp4_ready = false; // запекание всех пород закончено, поверхности поставлены
class CBlender_fp4_impostor : public IBlender
{
public:
    CBlender_fp4_impostor() { description.CLS = 0; }
    virtual LPCSTR getComment() { return "INTERNAL: dg fp4 impostor"; }
    virtual BOOL canBeDetailed() { return FALSE; }
    virtual BOOL canBeLMAPped() { return FALSE; }
    virtual void Compile(CBlender_Compile& C)
    {
        IBlender::Compile(C);
        if (C.iElement == 1) // net944 (FP4.3): тень в каскаде - кадр по направлению света, только покрытие
        {
            C.r_Pass("dg_fp4_shadow", "dg_fp4_shadow", false, TRUE, TRUE);
            C.r_dx11Texture("s_fp4_z", "$user$fp4_z");
            C.r_End();
            return;
        }
        C.r_Pass("dg_fp4_impostor", "dg_fp4_impostor", false, TRUE, TRUE);
        C.r_dx11Texture("s_fp4_a", "$user$fp4_a");
        C.r_dx11Texture("s_fp4_n", "$user$fp4_n");
        C.r_dx11Texture("s_fp4_z", "$user$fp4_z");
        C.r_End();
    }
};
// полуоктаэдр (Y вверх): e в [-1, 1]^2 -> направление на верхней полусфере
Fvector fp4_hemi_oct_dir(float ex, float ey)
{
    const float x = (ex + ey) * 0.5f, z = (ex - ey) * 0.5f;
    Fvector v{x, 1.f - _abs(x) - _abs(z), z};
    v.normalize();
    return v;
}
} // namespace

// net941: снос рендера - цели и атласы импосторов (иначе +31 живой объект Diligent при выходе)
void fp4_release()
{
    g_fp4_rt.z.destroy();
    g_fp4_rt.n.destroy();
    g_fp4_rt.a.destroy();
    g_fp4_rt.zb.destroy();
    g_fp4_sh.destroy(); // net942
    g_horizon_sh.destroy(); // net954
    g_ocean_sh.destroy(); // net957
    g_ocean_geom.destroy();
    if (g_ocean_vb.IsValid()) // net959: океан не включали - буферов нет (VERIFY при выходе)
        g_ocean_vb.Release();
    if (g_ocean_ib.IsValid())
        g_ocean_ib.Release();
    g_ocean_verts = g_ocean_tris = 0;
    g_fp4_geom.destroy();
    for (ref_texture& t : g_fp4_tex)
    {
        if (t._get())
            t->surface_set(nullptr);
        t.destroy();
    }
    g_fp4_ready = false;
    dg::fp4_atlas_release();
}

extern float r_ssaDISCARD, r_ssaLOD_A; // r__dsgraph_build.cpp - net946

// net954 (FP6.2): дальний террейн - G-буфер (цвет вершин, нормаль - в uv), блендер ниже
namespace
{
class CBlender_dg_horizon : public IBlender
{
public:
    CBlender_dg_horizon() { description.CLS = 0; }
    virtual LPCSTR getComment() { return "INTERNAL: dg horizon"; }
    virtual BOOL canBeDetailed() { return FALSE; }
    virtual BOOL canBeLMAPped() { return FALSE; }
    virtual void Compile(CBlender_Compile& C)
    {
        IBlender::Compile(C);
        C.r_Pass("dg_horizon", "dg_horizon", false, TRUE, TRUE);
        C.r_End();
    }
};
} // namespace

// net957: мировой океан - блендер: шейдер воды уровня (water_soft.ps, как effects\\water.s), свой вершинный
namespace
{
class CBlender_dg_ocean : public IBlender
{
public:
    CBlender_dg_ocean() { description.CLS = 0; }
    virtual LPCSTR getComment() { return "INTERNAL: dg ocean"; }
    virtual BOOL canBeDetailed() { return FALSE; }
    virtual BOOL canBeLMAPped() { return FALSE; }
    virtual void Compile(CBlender_Compile& C)
    {
        IBlender::Compile(C);
        C.r_Pass("dg_ocean", "water_soft", true, TRUE, FALSE, TRUE, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA);
        C.r_dx11Texture("s_base", "water\\water_water");
        C.r_dx11Texture("s_nmap", "water\\water_normal");
        C.r_dx11Texture("s_env0", "$user$sky0");
        C.r_dx11Texture("s_env1", "$user$sky1");
        C.r_dx11Texture("s_position", "$user$position");
        C.r_dx11Texture("s_scene", "$user$dg_scene");
        C.r_dx11Texture("s_leaves", "water\\water_foam");
        C.r_dx11Sampler("smp_base");
        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_rtlinear");
        C.r_End();
    }
};
} // namespace

// net957 (dg_plan.md §3.15): мировой океан - круг сетки у камеры (кольца от 4 м, шаг растёт в 1,15 раза до 6 км),
// на высоте xrOcean::level; шейдер - вода уровня (отражения, SSR, глубина, каустика), суша выше - по глубине сцены
void CRender::OceanDraw(CBackend& cmd_list)
{
    if (!xrOcean::on)
        return;
    if (!g_ocean_geom._get())
    {
        constexpr u32 seg = 96;
        xr_vector<float> radii{0.f};
        for (float r = 4.f, s = 4.f; r < 6000.f; s *= 1.15f, r += s)
            radii.push_back(r);
        xr_vector<FVF::L> v;
        for (float r : radii)
            for (u32 k = 0; k < (r > 0.f ? seg : 1u); ++k)
            {
                const float a = PI_MUL_2 * float(k) / float(seg);
                FVF::L p;
                p.set(r * _cos(a), 0.f, r * _sin(a), color_rgba(255, 255, 255, 255));
                v.push_back(p);
            }
        xr_vector<u16> idx;
        for (u32 k = 0; k < seg; ++k) // центр
            idx.insert(idx.end(), {u16(0), u16(1 + (k + 1) % seg), u16(1 + k)});
        for (u32 ring = 1; ring + 1 < radii.size(); ++ring)
        {
            const u32 a0 = 1 + (ring - 1) * seg, b0 = a0 + seg;
            for (u32 k = 0; k < seg; ++k)
            {
                const u16 a = u16(a0 + k), b = u16(a0 + (k + 1) % seg), c = u16(b0 + k), d = u16(b0 + (k + 1) % seg);
                idx.insert(idx.end(), {a, b, c, c, b, d});
            }
        }
        g_ocean_vb.Create(v.size() * sizeof(FVF::L));
        std::memcpy(g_ocean_vb.Map(), v.data(), v.size() * sizeof(FVF::L));
        g_ocean_vb.Unmap(true);
        g_ocean_ib.Create(idx.size() * sizeof(u16));
        std::memcpy(g_ocean_ib.Map(), idx.data(), idx.size() * sizeof(u16));
        g_ocean_ib.Unmap(true);
        g_ocean_geom.create(FVF::F_L, g_ocean_vb, g_ocean_ib);
        g_ocean_verts = u32(v.size());
        g_ocean_tris = u32(idx.size() / 3);
        CBlender_dg_ocean b;
        g_ocean_sh.create(&b, "dg_ocean");
        Msg("%s [ocean] mesh %u verts, %u tris; shader %s", g_ocean_sh._get() ? "*" : "!", g_ocean_verts, g_ocean_tris,
            g_ocean_sh._get() ? "ready" : "failed");
    }
    if (!g_ocean_sh._get() || !g_ocean_sh->E[0]._get())
        return;
    const Fvector& cam = RHost().View().vCameraPosition;
    Fmatrix w;
    w.translate(std::floor(cam.x / 16.f) * 16.f, xrOcean::level, std::floor(cam.z / 16.f) * 16.f);
    cmd_list.set_xform_world(w);
    cmd_list.set_Element(g_ocean_sh->E[0]);
    cmd_list.set_Geometry(g_ocean_geom);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.Render(D3DPT_TRIANGLELIST, 0, 0, g_ocean_verts, 0, g_ocean_tris);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_xform_world(Fidentity);
}

void CRender::HorizonDraw(CBackend& cmd_list)
{
    if (!ps_dg_horizon || !horizon_geom._get() || !horizon_tris)
        return;
    if (!g_horizon_sh._get())
    {
        CBlender_dg_horizon b;
        g_horizon_sh.create(&b, "dg_horizon");
        Msg("%s [FP6.2] horizon shader %s", g_horizon_sh._get() ? "*" : "!", g_horizon_sh._get() ? "ready" : "failed");
    }
    if (!g_horizon_sh._get() || !g_horizon_sh->E[0]._get())
        return;
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_Element(g_horizon_sh->E[0]);
    cmd_list.set_Geometry(horizon_geom);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.Render(D3DPT_TRIANGLELIST, 0, 0, horizon_verts, 0, horizon_tris);
    cmd_list.set_CullMode(CULL_CCW);
}

// net942 (FP4.2): импосторы включены - группы залиты, все породы запечены, GD5 рисует деревья G-буфера
bool CRender::fp4_on() const
{
    return ps_dg_fp4 > 0 && g_fp4_ready && fp4_group_count && !fp4_species.empty() &&
        fp4_next >= fp4_species.size() && gd5_main_on();
}

// net942 (FP4.2): один косвенный вызов - квад на группу из списка отбора cs_gd5_cull (вид 0);
// net944 (FP4.3): region 1..4 - каскад солнца, элемент 1 (тень)
void CRender::Fp4Draw(CBackend& cmd_list, u32 region)
{
    if (!fp4_on())
        return;
    Diligent::IBuffer* args = nullptr;
    Diligent::IBufferView* list = nullptr;
    Diligent::IBufferView* groups = nullptr;
    u32 per_region = 0, far_n = 0;
    if (region > 4 || !dg::fp4_draw_info(args, list, groups, per_region, &far_n))
        return;
    if (!g_fp4_sh._get())
    {
        if (region) // net944: каскады могут рисоваться не на главном потоке - шейдер создаёт G-буфер
            return;
        CBlender_fp4_impostor b;
        g_fp4_sh.create(&b, "dg_fp4_impostor");
        g_fp4_geom.create(FVF::F_V, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
        Msg("%s [FP4.2] impostor shader %s", g_fp4_sh._get() ? "*" : "!", g_fp4_sh._get() ? "ready" : "failed");
    }
    const u32 el = region ? 1 : 0;
    if (!g_fp4_sh._get() || !g_fp4_sh->E[el]._get() || !g_fp4_geom._get())
        return;
    static const shared_str s_dg_fp4("dg_fp4");
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_Element(g_fp4_sh->E[el]);
    // net946: x - начало области списка, y - полоса перехода, z - r_ssaDISCARD, w - r_ssaLOD_A (проявление дизерингом)
    cmd_list.set_c(s_dg_fp4, Fvector4{float(region * per_region), std::max(ps_dg_fp4_band, 1.f), r_ssaDISCARD, r_ssaLOD_A});
    cmd_list.set_Geometry(g_fp4_geom);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.RenderIndirectDG(args, region * 20, list, groups);
    if (!region && far_n && ps_dg_horizon) // net958 (FP6.3): дальний лес - постоянный список (область 5), без проявления
    {
        cmd_list.set_c(s_dg_fp4, Fvector4{float(5 * per_region), 1.f, 0.f, r_ssaLOD_A});
        cmd_list.RenderIndirectDG(args, 5 * 20, list, groups);
    }
    cmd_list.set_CullMode(CULL_CCW);
    if (frame_census::enabled())
        frame_census::add_count("trees", region ? "fp4_shadow_draws" : "fp4_draws", 1);
}

void CRender::fp4_bake()
{
    dg_apply_off_keys();
    if (ps_dg_fp4 <= 0 || !RHost().HasLevel() || fp4_species.empty() || fp4_next >= fp4_species.size())
        return;
    if (!g_fp4_rt.z._get())
    {
        g_fp4_rt.res = kFp4Res;
        g_fp4_rt.z.create("$user$dg_fp4_z", kFp4Res, kFp4Res, D3DFMT_R32F);
        g_fp4_rt.n.create("$user$dg_fp4_n", kFp4Res, kFp4Res, D3DFMT_A16B16G16R16);
        g_fp4_rt.a.create("$user$dg_fp4_a", kFp4Res, kFp4Res, D3DFMT_A8R8G8B8);
        g_fp4_rt.zb.create("$user$dg_fp4_zb", kFp4Res, kFp4Res, D3DFMT_D24S8);
    }
    const u32 slices = u32(fp4_species.size());
    rhi::Resource* dst[3] = {dg::fp4_atlas_array(slices, kFp4Res, 0), dg::fp4_atlas_array(slices, kFp4Res, 1),
        dg::fp4_atlas_array(slices, kFp4Res, 2)};
    if (!dst[0] || !dst[1] || !dst[2])
    {
        fp4_next = slices; // не вышло - не пытаться каждый кадр
        return;
    }
    CTimer t;
    t.Start();
    if (fp4_next == 0)
        g_fp4_ready = false; // net942: новый уровень - импосторы до конца запекания выключены
    const u32 si = fp4_next++;
    const Fp4Species& S = fp4_species[si];
    const u32 id = alloc_context();
    if (id == R_dsgraph_structure::INVALID_CONTEXT_ID)
    {
        --fp4_next;
        static u32 s_fail = 0; // net940
        if (s_fail++ % 300 == 0)
            Msg("! [FP4.1] species %u: no free render context (%u times)", fp4_next, s_fail);
        return;
    }
    auto& ds = get_context(id);
    auto& cl = ds.cmd_list;
    DgCaptureRT& rt = g_fp4_rt;
    Target->u_setrt(cl, rt.z, rt.n, rt.a, rt.zb->pZRT[cl.context_id]);
    cl.ClearRT(rt.z->pRT, {0.f, 0.f, 0.f, 0.f});
    cl.ClearRT(rt.n->pRT, {0.f, 0.f, 0.f, 0.f});
    cl.ClearRT(rt.a->pRT, {0.f, 0.f, 0.f, 0.f});
    cl.ClearZB(rt.zb, 1.f, 0);
    cl.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
    cl.set_CullMode(CULL_NONE); // листва - двусторонние карточки
    cl.set_ColorWriteEnable();
    cl.set_xform_world(Fidentity);
    const float R = std::max(S.sphere.R, 0.5f);
    u32 draws = 0;
    for (u32 j = 0; j < kFp4Grid; ++j)
        for (u32 i = 0; i < kFp4Grid; ++i)
        {
            const float ex = (float(i) + 0.5f) / kFp4Grid * 2.f - 1.f;
            const float ey = (float(j) + 0.5f) / kFp4Grid * 2.f - 1.f;
            const Fvector dir = fp4_hemi_oct_dir(ex, ey); // от центра к камере
            Fvector cam, look;
            cam.mad(S.sphere.P, dir, R * 3.f);
            look.invert(dir);
            const Fvector up = _abs(dir.y) > 0.99f ? Fvector{0.f, 0.f, 1.f} : Fvector{0.f, 1.f, 0.f};
            Fmatrix view, proj;
            view.build_camera_dir(cam, look, up);
            proj.build_projection_ortho(R * 2.f, R * 2.f, R * 1.f, R * 5.f);
            cl.SetViewport({float(i * kFp4Frame), float(j * kFp4Frame), float(kFp4Frame), float(kFp4Frame), 0.f, 1.f});
            cl.set_xform_view(view);
            cl.set_xform_project(proj);
            for (dxRender_Visual* v : S.pieces)
            {
                // net1046: проход с тесселяцией (кора деревьев T5) - элементом LQ: дальность тесселяции считается от
                // камеры запекания (eye_position - вид кадра), 64 вида вплотную к стволу давали сотни миллионов
                // треугольников за кадр - зависание GPU (TDR) и вылет; импостору смещение не нужно
                u32 el = SE_R2_NORMAL_HQ;
                const ShaderElement* E = v->shader ? v->shader->E[el]._get() : nullptr;
                const auto has_tess = [](const ShaderElement* e) {
                    for (const auto& ps : e->passes)
                        if (ps._get() && ((ps->hs._get() && ps->hs->sh) || (ps->ds._get() && ps->ds->sh)))
                            return true;
                    return false;
                };
                if (E && has_tess(E) && v->shader->E[SE_R2_NORMAL_LQ]._get())
                {
                    el = SE_R2_NORMAL_LQ;
                    E = v->shader->E[el]._get();
                }
                if (!E || has_tess(E))
                    continue;
                for (u32 p = 0; p < E->passes.size(); ++p)
                {
                    cl.set_Element(v->shader->E[el], p);
                    v->Render(cl, 1.f, false);
                    ++draws;
                }
            }
        }
    cl.submit();
    release_context(id);
    auto& imm = get_imm_context().cmd_list;
    imm.Invalidate();
    imm.set_xform_world(Fidentity);
    imm.set_xform_view(RHost().View().mView);
    imm.set_xform_project(RHost().View().mProject);
    auto* ictx = HW.get_context(CHW::IMM_CTX_ID);
    dg_copy_region(ictx, dst[0], si, 0, 0, 0, rt.a->pSurface, 0, nullptr);
    dg_copy_region(ictx, dst[1], si, 0, 0, 0, rt.n->pSurface, 0, nullptr);
    dg_copy_region(ictx, dst[2], si, 0, 0, 0, rt.z->pSurface, 0, nullptr);
    fp4_ms += t.GetElapsed_sec() * 1000.f;
    if (ps_dg_fp4_dump >= 0 && u32(ps_dg_fp4_dump) == si)
    {
        string_path dir;
        FS.update_path(dir, "$app_data_root$", "captures\\", false);
        VerifyPath(dir);
        const auto save = [&](CRT& c, pcstr tag) {
            xr_vector<u16> px;
            u32 w = 0, h = 0;
            if (!step_read_rt(c, px, w, h))
                return;
            string_path fn;
            xr_sprintf(fn, "%sfp4_%u_%s.raw", dir, si, tag);
            if (FILE* fp = fopen(fn, "wb"))
            {
                fwrite(&w, 4, 1, fp);
                fwrite(&h, 4, 1, fp);
                fwrite(px.data(), 2, px.size(), fp);
                fclose(fp);
            }
        };
        save(*rt.z, "z");
        save(*rt.n, "n");
        save(*rt.a, "a");
        Msg("* [FP4.1] species %u dumped to captures (fp4_%u_*.raw), %u pieces, radius %.1f m", si, si,
            u32(S.pieces.size()), S.sphere.R);
    }
    Msg("* [FP4.1] species %u/%u baked: %u pieces, %u trees, radius %.1f m, %u draws", si + 1, slices,
        u32(S.pieces.size()), S.trees, S.sphere.R, draws); // net940: ход запекания
    if (fp4_next >= slices) // net942: атласы - текстурам движка, импосторы включаются
    {
        static const pcstr names[3] = {"$user$fp4_a", "$user$fp4_n", "$user$fp4_z"};
        g_fp4_ready = true;
        for (u32 k = 0; k < 3; ++k)
        {
            if (!g_fp4_tex[k]._get())
                g_fp4_tex[k].create(names[k]);
            if (g_fp4_tex[k]._get())
                g_fp4_tex[k]->surface_set(static_cast<ID3DBaseTexture*>(dst[k]));
            else
                g_fp4_ready = false;
        }
    }
    if (fp4_next >= slices)
        Msg("* [FP4.1] impostors baked: %u species, atlas %ux%u (8x8 frames of %u px), 3 layers x %u slices, %.1f ms total",
            slices, kFp4Res, kFp4Res, kFp4Frame, slices, fp4_ms);
    (void)draws;
}

// дождь: карта теней от дождя (отсечение шло параллельно)
void CRender::rp_rain_sync()
{
    r_rain.sync();
    if (!r_stage2_on(RSTAGE2_RAIN_SYNC)) // net1410: карту дождя ждём всегда (задача уже идёт), остальное - нет
        return;
    dg_capture(); // net694
    fp4_bake(); // net939 (FP4.1)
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
    // net520: объёмный туман - пока тени прожекторов (rp_lights) не затёрли слой 0 карт солнца (ближний каскад)
    if (r_stage2_on(RSTAGE2_FOG)) // net1410
        Target->dg_fog_dispatch();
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
    if (!r_stage2_on(RSTAGE2_COMBINE))
    {
        // net1410: сведения нет. Списки прозрачного и искажений чистит их рисование - прозрачное проходим без
        // записи цвета, искажения сбрасываем; на экране остаётся то, что было (итог кадра не пишется).
        Target->u_setrt(RCache, Target->rt_Generic_0_r, nullptr, nullptr, Target->rt_MSAADepth);
        RCache.set_ColorWriteEnable(FALSE);
        render_forward();
        RCache.set_ColorWriteEnable();
        get_imm_context().mapDistort.clear();
        return;
    }
    Target->phase_combine();
}

void CRender::Render()
{
    ZoneScoped;
    DG_GPU_ZONE(gpu_zone, "Render"); // net862: профайлер GPU - бэкенд (Tracy D3D11; на D3D12 - нет)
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
    VgStreamFrame(); // net1096 (VG5): страницы запечённой статики - в самом начале кадра, до отбора GD3/GD4 и записи теневых списков
    GiFrame(); // net1099 (GI G2a)
    {
        // mm5 (library_plan.md LW3c): мир библиотеки мувимейкера - кадр его потока данных (пока без рисования)
        const auto& lw_view = RHost().View();
        const auto lw_set = [](float* to, const Fvector& from) {
            to[0] = from.x;
            to[1] = from.y;
            to[2] = from.z;
        };
        lw::Camera lw_cam;
        lw_set(lw_cam.pos, lw_view.vCameraPosition);
        lw_set(lw_cam.dir, lw_view.vCameraDirection);
        lw_set(lw_cam.top, lw_view.vCameraTop);
        lw_set(lw_cam.right, lw_view.vCameraRight);
        lw_cam.fov_y = lw_view.fFOV;
        lw_cam.aspect = lw_view.fASPECT;
        lw_cam.height = RHost().Frame().dwHeight;
        lw_cam.frame = RHost().Frame().dwFrame;
        lw::frame(lw_cam);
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
        {"rp_gbuffer_depth", &CRender::rp_gbuffer_depth_on, &CRender::rp_gbuffer_depth}, // net468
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
    const auto step_dir = [](string_path& out) {
        xr_sprintf(out, "step_%s_%u", RHost().HasLevel() ? RHost().LevelName().c_str() : "nolevel",
            RHost().Frame().dwFrame);
    };
    // net428/429: r__step_pair - три кадра. Подготовка П (обычный, без снимка) -> повтор А (frame_hold, снимок, путь 0)
    // -> повтор Б (frame_hold, снимок, путь 1) -> сравнение. Снимки - в двух повторах подряд: цели, которые кадр не
    // перезаписывает целиком (у rt_Color - небо и просветы листвы), держат остаток прошлого кадра, и у А и Б он
    // одинаковый (прошлый кадр обоих - повтор того же мира); у пары «обычный + повтор» он разный (net429, 02.10).
    // m_step_pair: 3 - П нарисован, ждём А; 2 - ждём Б.
    // net432: между П и А - ещё один повтор без снимка (5 -> 4): у А прошлый кадр - тоже повтор, а не обычный
    // (обычный П рисует с прошлой экспозицией, повтор - с новой; остаток итога П в rt_Color разнился с остатком А)
    m_step_failed = false; // net435
    if (m_step_pair == 3 || m_step_pair == 2)
    {
        xr_strcpy(m_step, m_step_pair_phase);
        m_step_index = 0;
        m_step_variant = m_step_pair == 3 ? 0 : 1;
    }
    else if (ps_r__step_pair[0])
    {
        // кадр П: без снимка, только заказ повтора
        xr_strcpy(m_step_pair_phase, ps_r__step_pair);
        ps_r__step_pair[0] = 0;
        m_step_variant = 0;
        m_step_pair = 5;
    }
    else if (ps_r__step[0])
    {
        xr_strcpy(m_step, ps_r__step);
        ps_r__step[0] = 0;
        m_step_index = 0;
    }
#ifdef XR_RENDER_NG
    ng::frame_begin(); // net1373 (NG1a): ng_graph 1 - описание, 2 - сверка привязок целей за кадр
#endif
    dg_scene_frame(true); // net444: сцена - в своём разрешении (до растяжки в phase_combine)
    // net508 (G4.2): трава с GPU - экземпляры кадра до фаз (запись травы в G-буфер идёт позже, в т.ч. на воркере -
    // отложенный контекст исполняется после этого вычисления)
    if (Details && !(!RHost().HasLevel() || RHost().MainMenuCanSkipSceneRendering()) /* net1004: мир под новым меню рисуется */)
    {
        Details->dg_ground_h_frame(); // net1053: карта высот земли для луж (один раз на уровень)
        Details->dg_gpu_generate();
        RCache.Invalidate();
    }
    if (Target && !(!RHost().HasLevel() || RHost().MainMenuCanSkipSceneRendering()))
    {
        Target->dg_sky_early(); // net1116: небо и облака на очереди compute до G-буфера (dg_async_clouds)
        RCache.Invalidate();
    }
    run_frame_phases(phases, std::size(phases));
    dg_scene_frame(false); // net444: на случай, если до растяжки не дошли
    taa_end(); // net437: проекция без дрожания, прошлый кадр
#ifdef XR_RENDER_NG
    ng::frame_end(); // net1373 (NG1a)
#endif
    compare_frame(); // net785: шторка (итог кадра готов, интерфейс ещё не нарисован)
    m_step[0] = 0;
    if (m_step_pair == 5)
    {
        m_step_pair = 4;
        RHost().ConsoleExecute("frame_hold"); // net432: следующий - повтор без снимка
    }
    else if (m_step_pair == 4)
    {
        m_step_pair = 3;
        RHost().ConsoleExecute("frame_hold"); // следующий - повтор А
    }
    else if (m_step_failed && (m_step_pair == 3 || m_step_pair == 2))
    {
        // net435: снимок не записался - пару прекратить
        Msg("! r__step_pair: stopped - a capture could not be written");
        m_step_pair = 0;
        m_step_variant = 0;
    }
    else if (m_step_pair == 3)
    {
        step_dir(m_step_pair_dir); // снят А
        m_step_pair = 2;
        RHost().ConsoleExecute("frame_hold"); // следующий - повтор Б
    }
    else if (m_step_pair == 2)
    {
        // снят Б - сравнить с А
        string_path dir_b, args;
        step_dir(dir_b);
        xr_sprintf(args, "%s %s", m_step_pair_dir, dir_b);
        m_step_pair = 0;
        m_step_variant = 0;
        // net435: прошла (differ 0) - снимки пары удалить (по 14 файлов ~18 МБ - 0,25 ГБ на пару), r__step_keep 1 -
        // оставить; не прошла - остаются для разбора
        if (r_step_compare(args) && !ps_r__step_keep)
        {
            string_path root;
            FS.update_path(root, "$app_data_root$", "captures", false);
            std::error_code ec;
            const auto removed = std::filesystem::remove_all(std::filesystem::path(root) / m_step_pair_dir, ec) +
                std::filesystem::remove_all(std::filesystem::path(root) / dir_b, ec);
            Msg("* r__step_pair: passed - captures removed (%u files; r__step_keep 1 keeps them)", u32(removed));
        }
    }

    VERIFY(get_imm_context().mapDistort.empty());
}

// net437 (B4, DG (д'), dg_plan.md 3.8): дрожание проекции для TAA - см. r2.h (taa_frame)
void CRender::taa_begin()
{
    // net457: второй вызов в кадре (rp_cull_init, затем rp_sync) - матрицы уже с дрожанием, не трогать
    if (m_taa.on)
        return;
    m_taa.on = false;
    m_taa.done = false;
    pcstr off = nullptr;
    if (!ps_dg_taa)
        off = "";
    else if (o.msaa)
        off = "msaa is on";
    else if (ps_r2_ls_flags.test(R2FLAG_ZFILL))
        off = "r2_zfill is on (depth prefill without jitter)";
    else if (step_pair_active())
        off = "r__step_pair runs";
    // в лог - только смена состояния
    static constexpr pcstr on = "on";
    static pcstr logged = nullptr;
    const pcstr state = off ? off : on;
    if (state != logged)
    {
        logged = state;
        if (!off)
            Msg("* dg: taa on (jitter halton 2,3, blend %.2f)", ps_dg_taa_blend);
        else if (off[0])
            Msg("! dg: taa off - %s", off);
    }
    if (off)
    {
        m_taa.prev_valid = false;
        return;
    }

    // матрицы вида читают задачи травы (их ждёт и G-буфер) - дождаться до правки; HOM ждёт Calculate,
    // отсечение основного прохода - r_main.sync выше
    if (Details)
        Details->WaitCalc();

    auto& view = RHost().View();
    const auto& frame = RHost().Frame();
    // разрыв камеры (телепорт, смена поля зрения - прицел) - историю не брать
    // net497: поле зрения - сброс только при резкой смене (прицел, бинокль): > 5° и > 10 %. Было > 0,5°: стоя на
    // месте поле зрения «дышит» на 2-3° (~11 сбросов в секунду, прогон 04.10) - каждый сброс = кадр без истории =
    // мерцание тонких краёв. Плавную смену поля зрения перепроекция и так учитывает (прошлая матрица - своя)
    const float taa_dfov = _abs(m_taa.prev_fov - view.fFOV);
    m_taa.reset = !m_taa.prev_valid || m_taa.prev_camera.distance_to(view.vCameraPosition) > 5.f ||
        (taa_dfov > 5.f && taa_dfov > 0.1f * view.fFOV);
    // net495: диагностика - история TAA сбрасывается ~раз в секунду на несколько кадров (видео dg_taa_debug 2:
    // кадр синий) - вспышка сырого кадра с дрожанием = мерцание. Раз в секунду - сколько сбросов и почему
    {
        static u32 s_time = 0, s_frames = 0, s_noprev = 0, s_jump = 0, s_fov = 0, s_fov_small = 0;
        static float s_jump_max = 0.f, s_fov_max = 0.f, s_fov_a = 0.f, s_fov_b = 0.f;
        ++s_frames;
        // net497: и мелкие смены поля зрения (без сброса) - откуда «дыхание»: прошлое и текущее
        if (m_taa.prev_valid && taa_dfov > 0.5f)
        {
            ++s_fov_small;
            s_fov_a = m_taa.prev_fov;
            s_fov_b = view.fFOV;
        }
        if (m_taa.reset)
        {
            const float jump = m_taa.prev_camera.distance_to(view.vCameraPosition);
            const float dfov = _abs(m_taa.prev_fov - view.fFOV);
            if (!m_taa.prev_valid)
                ++s_noprev;
            else if (jump > 5.f)
                ++s_jump, s_jump_max = std::max(s_jump_max, jump);
            else
                ++s_fov, s_fov_max = std::max(s_fov_max, dfov);
        }
        const u32 now = RHost().Frame().dwTimeGlobal;
        if (now - s_time >= 1000)
        {
            if (s_noprev + s_jump + s_fov)
                DiagMsg("~ dg: taa resets %u of %u frames: no prev pass %u, camera jump %u (max %.1f m), fov %u (max %.2f)",
                    s_noprev + s_jump + s_fov, s_frames, s_noprev, s_jump, s_jump_max, s_fov, s_fov_max);
            if (s_fov_small)
                DiagMsg("~ dg: taa fov changes > 0.5 deg: %u of %u frames, last %.2f -> %.2f", s_fov_small, s_frames,
                    s_fov_a, s_fov_b);
            s_time = now;
            s_frames = s_noprev = s_jump = s_fov = s_fov_small = 0;
            s_jump_max = s_fov_max = 0.f;
        }
    }

    const auto halton = [](u32 i, u32 base) {
        float f = 1.f, r = 0.f;
        for (; i; i /= base)
        {
            f /= float(base);
            r += f * float(i % base);
        }
        return r;
    };
    // net445: сцена ниже экрана - фаз больше (NVIDIA: 8 * (экран / сцена)^2), чтобы покрыть пиксели выхода
    u32 phases = 8;
    if (m_dg_scaled)
    {
        const float r = float(m_dg_fw) / float(m_dg_rw);
        phases = std::clamp(u32(8.f * r * r + 0.5f), 8u, 72u);
    }
    const u32 k = m_taa.index++ % phases + 1;
    m_taa.jitter[0] = halton(k, 2) - .5f;
    m_taa.jitter[1] = halton(k, 3) - .5f;
    if (!ps_dg_taa_jitter) // net457: TAA без дрожания - отделить «дрожание ломает кадр» от «TAA ломает историю»
        m_taa.jitter[0] = m_taa.jitter[1] = 0.f;

    // x_ndc += _31 (w = z): сдвиг на j пикселей - 2j / ширина; y экрана вниз - знак минус
    m_taa.project = view.mProject;
    view.mProject._31 += 2.f * m_taa.jitter[0] / float(frame.dwWidth);
    view.mProject._32 -= 2.f * m_taa.jitter[1] / float(frame.dwHeight);
    // net447: худ - прошлое положение относительно камеры (dg_object_prev); проекцию худа ставит dg_hud_project
    if (m_taa.prev_valid)
        m_taa.hud_shift.mul(view.mInvView, m_taa.prev_view);
    else
        m_taa.hud_shift.identity();
    m_taa.hud_proj[0] = 0.f;
    view.mFullTransform.mul(view.mProject, view.mView);
    view.mInvFullTransform.invert_44(view.mFullTransform);
    SetCacheXform(view.mView, view.mProject);
    m_taa.on = true;
}

void CRender::dg_object_prev(CBackend& cmd_list, const void* visual, const IRenderable* object)
{
    static shared_str s_w_prev("m_W_prev");
    R_constant* c = cmd_list.get_c(s_w_prev)._get();
    if (!c || !visual)
        return;
    const Fmatrix& now = cmd_list.xforms.m_w;
    const u32 frame = RHost().Frame().dwFrame;
    Fmatrix prev;
    {
        std::scoped_lock lock(m_dg_xforms_lock);
        dg_xform& e = m_dg_xforms[visual];
        // net1221: повторный вызов в том же кадре (другой проход/контекст dsgraph) историю не трогает. Объект для
        // непрерывности не сравниваем: один визуал приходит из разных контекстов с разным pObject (корень иерархии,
        // само вложение), порядок контекстов при r2_mt_render плавает - сравнение обнуляло вектор через кадр
        // (шлейфы за идущими НПС, net1219: object_changed ~350 на 120 кадров). Чужой визуал на освобождённом адресе
        // в следующем же кадре - редкость, и TAA отбрасывает смещение > 2 м.
        if (e.frame != frame)
        {
            const bool next = e.frame != u32(-1) && e.frame + 1 == frame;
            // net1219: статистика причин
            auto& st = m_dg_prev_stats;
            ++st.calls;
            const bool was_moving = e.frame != u32(-1) && std::memcmp(&e.cur, &e.prev, sizeof(Fmatrix)) != 0;
            if (was_moving && !next)
                ++st.moving_lost;
            if (e.frame == u32(-1))
                ++st.first;
            else if (next)
                ++(std::memcmp(&e.cur, &now, sizeof(Fmatrix)) ? st.moved : st.still);
            else if (e.frame + 2 == frame)
                ++st.gap2;
            else
                ++st.gap_more;
            if (e.object != object && e.frame != u32(-1))
                ++st.object_changed; // только учёт
            e.prev = next ? e.cur : now;
            e.cur = now;
            e.frame = frame;
            e.object = object;
        }
        prev = e.prev;
    }
    // net447: худ движется с камерой - прошлое положение относительно камеры: W' = V⁻¹ · V_прошл · W_прошл, тогда
    // m_V · (W·P - W'·P_прошл) = смещение в виде камеры (без поворота самой камеры)
    if (cmd_list.dg_hud && m_taa.on)
    {
        Fmatrix rel;
        rel.mul(m_taa.hud_shift, prev);
        prev = rel;
    }
    cmd_list.dg_w_prev = prev;
    cmd_list.set_c(c, prev);
}

void CRender::dg_hud_project(Fmatrix& project)
{
    m_dg_hud_z[0] = project._33; // net468: для линеаризации глубины худа (GB2)
    m_dg_hud_z[1] = project._43;
    m_dg_hud_frame = RHost().Frame().dwFrame;
    if (!m_taa.on)
        return;
    // как у сцены в taa_begin: x_ndc += _31 (w = z), сдвиг на j пикселей - 2j / ширина (Frame - сцена); y - вниз
    const auto& frame = RHost().Frame();
    project._31 += 2.f * m_taa.jitter[0] / float(frame.dwWidth);
    project._32 -= 2.f * m_taa.jitter[1] / float(frame.dwHeight);
    m_taa.hud_proj[0] = project._11;
    m_taa.hud_proj[1] = project._22;
    m_taa.hud_proj[2] = project._31;
    m_taa.hud_proj[3] = project._32;
}

void CRender::dg_render_dims_update()
{
    const auto& frame = RHost().Frame();
    m_dg_fw = frame.dwWidth;
    m_dg_fh = frame.dwHeight;
    // net445: DLSS с режимом 1..4 - доля по режиму NVIDIA (dg_render_scale не действует)
    static constexpr float dlss_scale[] = {1.f, 0.6667f, 0.58f, 0.5f, 0.3333f};
    const int mode = std::clamp(ps_dg_dlss_mode, 0, 4);
    const bool by_dlss = ps_dg_dlss && mode > 0;
    const float scale = by_dlss ? dlss_scale[mode] : std::clamp(ps_dg_render_scale, 0.33f, 1.f);
    m_dg_scaled = scale < 0.999f && !o.msaa;
    m_dg_rw = m_dg_scaled ? std::max(u32(float(m_dg_fw) * scale + 0.5f) & ~1u, 64u) : m_dg_fw;
    m_dg_rh = m_dg_scaled ? std::max(u32(float(m_dg_fh) * scale + 0.5f) & ~1u, 64u) : m_dg_fh;
    // net445: текстуры - мипы на долю ниже (как у полного разрешения после растяжки)
    dg_mip_bias_extra = m_dg_scaled ? std::log2(float(m_dg_rw) / float(m_dg_fw)) : 0.f;
    // net959: DLSS восстанавливает детали из дрожания - мипам нужен ещё сдвиг (рекомендация NVIDIA: -1), иначе даль - "мыло"
    dg_mip_bias_dlss = m_dg_scaled && by_dlss;
    const float dlss_mip = dg_mip_bias_dlss ? ps_dg_dlss_mip : 0.f;
#if defined(USE_DX11)
    SSManager.SetMipLODBias(ps_r__tf_Mipbias + dg_mip_bias_extra + dlss_mip);
#endif
    if (m_dg_scaled)
        Msg("* dg: scene %ux%u of %ux%u (%s %.3f, mip bias %+.2f)", m_dg_rw, m_dg_rh, m_dg_fw, m_dg_fh,
            by_dlss ? "dg_dlss_mode" : "dg_render_scale", scale, dg_mip_bias_extra + dlss_mip);
    else if (scale < 0.999f)
        Msg("! dg: render scale %.3f ignored - msaa is on", scale);
}

void CRender::dg_scene_frame(bool scene)
{
    if (!m_dg_scaled || scene == m_dg_scene_on)
        return;
    auto& frame = RHost().Frame();
    if (scene && (frame.dwWidth != m_dg_fw || frame.dwHeight != m_dg_fh))
        return; // окно сменилось, цели ещё старые - кадр без растяжки (пересоздание - сброс устройства)
    m_dg_scene_on = scene;
    frame.dwWidth = scene ? m_dg_rw : m_dg_fw;
    frame.dwHeight = scene ? m_dg_rh : m_dg_fh;
    frame.fWidth_2 = float(frame.dwWidth / 2);
    frame.fHeight_2 = float(frame.dwHeight / 2);
    RCache.SetViewport({0.f, 0.f, float(frame.dwWidth), float(frame.dwHeight), 0.f, 1.f});
}

void CRender::taa_end()
{
    // net441: прошлые матрицы объектов, не рисованных 2+ кадра, - вон (раз в 128 кадров)
    if ((RHost().Frame().dwFrame & 127) == 0)
    {
        std::scoped_lock lock(m_dg_xforms_lock);
        const u32 frame = RHost().Frame().dwFrame;
        for (auto it = m_dg_xforms.begin(); it != m_dg_xforms.end();)
            it = it->second.frame + 2 < frame ? m_dg_xforms.erase(it) : std::next(it);
    }
    // net1219: причины обнуления вектора объекта - раз в 120 кадров (dg_taa_debug 5)
    if (ps_dg_taa_debug == 5 && RHost().Frame().dwFrame % 120 == 0)
    {
        std::scoped_lock lock(m_dg_xforms_lock);
        const auto& st = m_dg_prev_stats;
        Msg("~ net1219 taa prev: calls %u, moved %u, still %u, first %u, gap2 %u, gap3+ %u, object_changed %u, moving_lost %u (map %u)",
            st.calls, st.moved, st.still, st.first, st.gap2, st.gap_more, st.object_changed, st.moving_lost,
            u32(m_dg_xforms.size()));
        m_dg_prev_stats = {};
    }
    if (!m_taa.on)
        return;
    // те же операции, что у CRenderDevice::OnCameraUpdated, - биты матриц прежние (кэш камеры net79 их сравнивает)
    auto& view = RHost().View();
    view.mProject = m_taa.project;
    view.mFullTransform.mul(view.mProject, view.mView);
    view.mInvFullTransform.invert_44(view.mFullTransform);
    SetCacheXform(view.mView, view.mProject);
    m_taa.prev_viewproj = view.mFullTransform;
    m_taa.prev_view = view.mView; // net447
    m_taa.prev_camera = view.vCameraPosition;
    m_taa.prev_fov = view.fFOV;
    m_taa.prev_valid = m_taa.done; // прохода не было (меню, обёртки нет) - со следующего кадра заново
    m_taa.on = false;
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
        OceanDraw(dsgraph.cmd_list); // net957: мировой океан (тест)
        dsgraph.PortalTraverser.fade_render(); // faded-portals
        dsgraph.render_sorted(); // strict-sorted geoms
        RHost().Environment().RenderLast(); // rain/thunder-bolts
    }
}

// Перед началом рендера мира --#SM+#--
void CRender::BeforeWorldRender() {}

// После рендера мира и пост-эффектов --#SM+#--
void CRender::AfterWorldRender() {}
// net785 (A3.4b): шторка «классика | новый» на одном кадре
namespace
{
rhi::Texture2D* compare_backbuffer(CRenderTarget& target)
{
    if (HW.CurrentBackBuffer >= target.rt_Base.size() || !target.rt_Base[HW.CurrentBackBuffer])
        return nullptr;
    CRT& rt = *target.rt_Base[HW.CurrentBackBuffer];
    rhi::Resource* resource = nullptr;
    if (rt.pSurface)
    {
        resource = rt.pSurface;
        resource->AddRef();
    }
    else if (rt.pRT)
        resource = rhi::view_resource(rt.pRT); // net835
    if (!resource)
        return nullptr;
    // net846: ресурс цели - 2D-текстура (ссылка вызывающего переходит к ней), без QueryInterface
    return static_cast<rhi::Texture2D*>(resource);
}
} // namespace

// net796: цели захвата зондов DG (g_cap, статический объект модуля) держат ref_rt; при выгрузке DLL их деструктор
// шёл после CResourceManager - CRT::destroy -> ~CTexture -> _DeleteTexture по удалённой карте (ASan 13.10, выход).
// Отпускаем в CRender::destroy, пока менеджер жив
void CRender::dg_capture_release()
{
    for (DgCaptureRT* rt : { &g_cap.test, &g_cap.live })
    {
        rt->z = nullptr;
        rt->n = nullptr;
        rt->a = nullptr;
        rt->zb = nullptr;
        rt->res = 0;
    }
    g_cap.face = -1;
}

void CRender::compare_release()
{
    _RELEASE(m_cmp.img[0]);
    _RELEASE(m_cmp.img[1]);
    _RELEASE(m_cmp.bar);
    m_cmp.state = 0;
}

void CRender::compare_on_frame()
{
    if (ps_r_compare_request)
    {
        ps_r_compare_request = 0;
        if (m_cmp.state)
        {
            const bool capturing = m_cmp.state != 3;
            compare_release();
            ps_r_pipeline = m_cmp.start;
            Msg("* r_compare: off%s", capturing ? " (capture aborted)" : "");
        }
        else if (!RHost().HasLevel())
            Msg("! r_compare: needs a level");
        else
        {
            m_cmp.start = m_pipeline_new ? 1 : 0;
            m_cmp.state = 1;
            Msg("* r_compare: capturing %s, then %s", m_pipeline_new ? "new" : "classic",
                m_pipeline_new ? "classic" : "new");
        }
    }
    // мир стоит, пока снимаем А и Б (смена конвейера, установка TAA/экспозиции)
    if (m_cmp.state == 1 || m_cmp.state == 2)
        RHost().ConsoleExecute("frame_hold");
}

void CRender::compare_frame()
{
    if (!m_cmp.state || !Target)
        return;
    rhi::Texture2D* back = compare_backbuffer(*Target);
    if (!back)
        return;
    D3D_TEXTURE2D_DESC desc{};
    rhi::tex2d_desc(back, desc); // net835
    rhi::Context* ctx = HW.get_context(CHW::IMM_CTX_ID);

    const auto make = [&](rhi::Texture2D*& out) {
        D3D_TEXTURE2D_DESC d = desc;
        d.BindFlags = 0;
        d.CPUAccessFlags = 0;
        d.MiscFlags = 0;
        d.Usage = D3D_USAGE_DEFAULT;
        d.MipLevels = 1;
        d.ArraySize = 1;
        return SUCCEEDED(CreateTexture2D(d, nullptr, &out));
    };

    if (m_cmp.state == 1)
    {
        _RELEASE(m_cmp.img[0]);
        _RELEASE(m_cmp.img[1]);
        if (!make(m_cmp.img[0]))
        {
            Msg("! r_compare: can't create a capture texture");
            compare_release();
        }
        else
        {
            dg_copy_resource(ctx, m_cmp.img[0], back);
            m_cmp.w = desc.Width;
            m_cmp.h = desc.Height;
            m_cmp.state = 2;
            m_cmp.wait = 16; // TAA (8 кадров дрожания) и экспозиция на стоящем мире
            ps_r_pipeline = m_cmp.start ? 0 : 1; // смена - в начале следующего кадра
        }
    }
    else if (m_cmp.state == 2)
    {
        if (m_pipeline_new == (m_cmp.start != 0) || --m_cmp.wait > 0)
        {
            _RELEASE(back);
            return;
        }
        if (desc.Width != m_cmp.w || desc.Height != m_cmp.h || !make(m_cmp.img[1]))
        {
            Msg("! r_compare: frame size changed - stopped");
            compare_release();
        }
        else
        {
            dg_copy_resource(ctx, m_cmp.img[1], back);
            // полоса: 2 px белого (8-битные форматы итога; у прочих - без полосы)
            const u32 bpp = (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM || desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
                                desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
                                desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) ? 4 : 0;
            if (bpp)
            {
                xr_vector<u8> white(size_t(2) * desc.Height * bpp, 0xFF);
                D3D_TEXTURE2D_DESC d = desc;
                d.Width = 2;
                d.BindFlags = 0;
                d.CPUAccessFlags = 0;
                d.MiscFlags = 0;
                d.Usage = D3D_USAGE_DEFAULT;
                d.MipLevels = 1;
                d.ArraySize = 1;
                d.SampleDesc.Count = 1;
                d.SampleDesc.Quality = 0;
                D3D_SUBRESOURCE_DATA init{ white.data(), 2 * bpp, 0 };
                if (desc.SampleDesc.Count == 1)
                    CreateTexture2D(d, &init, &m_cmp.bar);
            }
            m_cmp.state = 3;
            ps_r_pipeline = m_cmp.start; // назад, к А
            Msg("* r_compare: left - %s, right - %s; r_compare_split 0..1 moves the edge, r_compare again - off",
                m_cmp.start ? "new" : "classic", m_cmp.start ? "classic" : "new");
        }
    }
    else if (m_cmp.state == 3)
    {
        if (desc.Width != m_cmp.w || desc.Height != m_cmp.h)
        {
            Msg("! r_compare: frame size changed - stopped");
            compare_release();
            ps_r_pipeline = m_cmp.start;
        }
        else
        {
            const u32 x = u32(std::clamp(ps_r_compare_split, 0.f, 1.f) * float(m_cmp.w));
            if (x > 0)
            {
                const D3D_BOX left{ 0, 0, 0, x, m_cmp.h, 1 };
                dg_copy_region(ctx, back, 0, 0, 0, 0, m_cmp.img[0], 0, &left);
            }
            if (x < m_cmp.w)
            {
                const D3D_BOX right{ x, 0, 0, m_cmp.w, m_cmp.h, 1 };
                dg_copy_region(ctx, back, 0, x, 0, 0, m_cmp.img[1], 0, &right);
            }
            if (m_cmp.bar && x >= 1 && x + 1 <= m_cmp.w)
            {
                const D3D_BOX bar{ 0, 0, 0, 2, m_cmp.h, 1 };
                dg_copy_region(ctx, back, 0, x - 1, 0, 0, m_cmp.bar, 0, &bar);
            }
        }
    }
    _RELEASE(back);
}
} // namespace xray::render::RENDER_NAMESPACE
