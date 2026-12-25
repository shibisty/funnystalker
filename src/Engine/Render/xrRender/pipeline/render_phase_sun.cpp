#include "stdafx.h"

#include "r2_R_sun_support.h"
#include "Core/xrCore/frame_census.h" // net453: перепись кэша каскадов
#include "Core/xrCore/Threading/ParallelFor.hpp"
#include "Engine/Render/xrRender/lw_draw.h" // mm14 (LW3е): lw_shadow_wanted, lw_draw_shadow

namespace xray::render::RENDER_NAMESPACE
{
extern float r_ssaDISCARD; // r__dsgraph_build.cpp - net896: отсев мелкой статики в тени солнца (GPU-путь)
extern float r_ssaGLOD_start, r_ssaGLOD_end; // net901
void render_sun::init()
{
    float fBias = -0.0000025f;

    // net453 (S2, dg_plan.md 3.3): 4 каскада, прогрессия ~2,6-2,9 (было 3: 20/40/160)
    static constexpr float sizes[] = {20.f, 50.f, 140.f, 400.f};
    static_assert(std::size(sizes) >= R__NUM_SUN_CASCADES);
    m_sun_cascades[0].reset_chain = true;
    for (u32 i = 0; i < R__NUM_SUN_CASCADES; ++i)
    {
        m_sun_cascades[i].size = sizes[i];
        m_sun_cascades[i].bias = m_sun_cascades[i].size * fBias;
    }

    // 	for( u32 i = 0; i < cascade_count; ++i )
    // 	{
    // 		m_sun_cascades[i].size = size;
    // 		size *= MAP_GROW_FACTOR;
    // 	}
    /// 	m_sun_cascades[m_sun_cascades.size()-1].size = 80;
    sun = (light*)RImplementation.Lights.sun._get();

    const Fcolor sun_color = sun->color;
    o.active = ps_r2_ls_flags.test(R2FLAG_SUN) && (u_diffuse2s(sun_color.r, sun_color.g, sun_color.b) > EPS);
    if (RImplementation.o.sunstatic)
        o.active = false;

    if (!o.active)
    {
        report_sun_state("sun", false, sun_color, nullptr, 0);
        return;
    }

    // pre-allocate contexts
    for (u32 i = 0; i < R__NUM_SUN_CASCADES; ++i)
    {
        contexts_ids[i] = RImplementation.alloc_context();
        VERIFY(contexts_ids[i] != R_dsgraph_structure::INVALID_CONTEXT_ID);
    }

    o.mt_calc_enabled = RImplementation.o.mt_calculate;
    o.mt_draw_enabled = RImplementation.o.mt_render;

    report_sun_state("sun", o.active, sun_color, contexts_ids, R__NUM_SUN_CASCADES);
}

void report_sun_state(pcstr who, bool active, const Fcolor& sun_color, const u32* contexts, u32 context_count)
{
    const bool flag_sun = ps_r2_ls_flags.test(R2FLAG_SUN);
    const bool sunstatic = RImplementation.o.sunstatic;
    const bool old_cascades = RImplementation.o.oldshadowcascades;

    const u32 state = (active ? 1u : 0u) | (flag_sun ? 2u : 0u) | (sunstatic ? 4u : 0u) | (old_cascades ? 8u : 0u);
    static u32 s_reported = u32(-1);
    if (state == s_reported)
        return;
    // net535: ночью солнце мигает вкл/выкл (цвет около 0, вспышки молний) - в лог не чаще раза в 30 с, с числом
    // пропущенных переключений; первое переключение - сразу
    static u32 s_last_ms = 0, s_skipped = 0;
    const u32 now_ms = RHost().Frame().dwTimeGlobal;
    if (s_reported != u32(-1) && now_ms - s_last_ms < 30000)
    {
        ++s_skipped;
        return;
    }
    s_reported = state;
    s_last_ms = now_ms;
    const u32 skipped = s_skipped;
    s_skipped = 0;

    if (!active)
    {
        Msg("! render_%s: OFF - R2FLAG_SUN=%d sunstatic=%d oldcascades=%d color(%.3f %.3f %.3f) lumscale=%.2f "
            "(flips not logged %u)",
            who, flag_sun ? 1 : 0, sunstatic ? 1 : 0, old_cascades ? 1 : 0,
            sun_color.r, sun_color.g, sun_color.b, ps_r2_sun_lumscale, skipped);
        return;
    }

    string256 ctx{};
    for (u32 i = 0; i < context_count; ++i)
    {
        string32 one;
        xr_sprintf(one, "%s%u", i ? " " : "", contexts[i]);
        xr_strcat(ctx, one);
    }
    DiagMsg("~ render_%s: ON - oldcascades=%d color(%.3f %.3f %.3f) lumscale=%.2f ctx(%s) (flips not logged %u)",
        who, old_cascades ? 1 : 0, sun_color.r, sun_color.g, sun_color.b, ps_r2_sun_lumscale, ctx, skipped);
}

void render_sun::calculate()
{
    ZoneScoped;

    need_to_render_sunshafts = RImplementation.Target->need_to_render_sunshafts();
    last_cascade_chain_mode = m_sun_cascades[R__NUM_SUN_CASCADES - 1].reset_chain;
    if (need_to_render_sunshafts)
        m_sun_cascades[R__NUM_SUN_CASCADES - 1].reset_chain = true;

    // Lets begin from base frustum
    Fmatrix fullxform_inv = RHost().View().mInvFullTransform;

    // Create approximate ortho-xform
    // view: auto find 'up' and 'right' vectors
    Fmatrix mdir_View, mdir_Project;
    Fvector L_dir, L_up, L_right, L_pos;
    L_pos.set(sun->position);
    L_dir.set(sun->direction).normalize();
    L_right.set(1, 0, 0);
    if (_abs(L_right.dotproduct(L_dir)) > .99f)
        L_right.set(0, 0, 1);
    L_up.crossproduct(L_dir, L_right).normalize();
    L_right.crossproduct(L_up, L_dir).normalize();
    mdir_View.build_camera_dir(L_pos, L_dir, L_up);

    // THIS NEED TO BE A CONSTATNT
    Fplane light_top_plane;
    light_top_plane.build_unit_normal(L_pos, L_dir);
    float dist = light_top_plane.classify(RHost().View().vCameraPosition);

    // build viewport xform
    float view_dim = float(RImplementation.o.smapsize);
    Fmatrix m_viewport =
    {
        view_dim / 2.f, 0.0f, 0.0f, 0.0f,
        0.0f, -view_dim / 2.f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        view_dim / 2.f, view_dim / 2.f, 0.0f, 1.0f
    };
    Fmatrix m_viewport_inv;
    XMStoreFloat4x4((XMFLOAT4X4*)&m_viewport_inv,
        XMMatrixInverse(nullptr, XMLoadFloat4x4((XMFLOAT4X4*)&m_viewport)));

    // Compute volume(s) - something like a frustum for infinite directional light
    // Also compute virtual light position and sector it is inside
    xr_vector<Fplane> cull_planes;

    CFrustum cull_frustum[R__NUM_SUN_CASCADES];
    Fvector3 cull_COP[R__NUM_SUN_CASCADES];
    Fmatrix cull_xform[R__NUM_SUN_CASCADES];

    // net453 (S3): кэш дальних каскадов - последний рисуется раз в r2_sun_cascade_interval кадров, предпоследний -
    // вдвое чаще, в другие кадры (не вместе); ближние - каждый кадр. Карта и xform каскада, который в этом кадре
    // не рисуется, - прошлые (свет считается тем же xform, что и карта). Сразу заново: первый кадр, новая цель карт
    // (vid_restart), сдвиг камеры > 1 м, поворот > 2 градусов, сдвиг солнца > 0,5 градуса. Без массива карт - нет
    // (один слой на все каскады)
    {
        const u32 frame = RHost().Frame().dwFrame;
        const auto& view = RHost().View();
        const void* smap = RImplementation.Target ? RImplementation.Target->rt_smap_depth._get() : nullptr;
        const bool new_target = smap != m_cache_smap;
        m_cache_smap = smap;
        const u32 interval = u32(std::clamp(ps_r2_sun_cascade_interval, 1, 8));
        const bool can_cache = RImplementation.o.support_rt_arrays && interval > 1 && !new_target;
        static const float cos_turn = _cos(deg2rad(2.f));
        static const float cos_sun = _cos(deg2rad(0.5f));
        for (u32 i = 0; i < R__NUM_SUN_CASCADES; ++i)
        {
            sun::cascade& c = m_sun_cascades[i];
            u32 period = 1, phase = 0;
            if (i == R__NUM_SUN_CASCADES - 1)
                period = interval;
            else if (i == R__NUM_SUN_CASCADES - 2 && R__NUM_SUN_CASCADES > 2)
            {
                period = std::max(interval / 2, 1u);
                phase = period > 1 ? 1 : 0; // не в один кадр с последним
            }
            bool update = !can_cache || period <= 1 || c.cache_frame == u32(-1) || frame < c.cache_frame ||
                frame - c.cache_frame >= period * 2 || frame % period == phase;
            // перепись (-frame_diag, семья sun): сколько раз дальние каскады рисовались и почему вне очереди
            static constexpr const char* drawn[] = {"c0_drawn", "c1_drawn", "c2_drawn", "c3_drawn", "c4_drawn"};
            static constexpr const char* moved[] = {"c0_move", "c1_move", "c2_move", "c3_move", "c4_move"};
            static constexpr const char* turned[] = {"c0_turn", "c1_turn", "c2_turn", "c3_turn", "c4_turn"};
            if (!update && period > 1)
            {
                const bool by_move = c.cache_pos.distance_to(view.vCameraPosition) > 1.f;
                const bool by_turn = c.cache_dir.dotproduct(view.vCameraDirection) < cos_turn;
                update = by_move || by_turn || c.cache_sun.dotproduct(L_dir) < cos_sun;
                if (frame_census::enabled() && i < std::size(drawn))
                {
                    if (by_move)
                        frame_census::add_count("sun", moved[i], 1);
                    else if (by_turn)
                        frame_census::add_count("sun", turned[i], 1);
                }
            }
            if (update && period > 1 && frame_census::enabled() && i < std::size(drawn))
                frame_census::add_count("sun", drawn[i], 1);
            c.skip = !update;
            if (update)
            {
                c.cache_frame = frame;
                c.cache_pos = view.vCameraPosition;
                c.cache_dir = view.vCameraDirection;
                c.cache_sun = L_dir;
            }
        }
    }

    for (u32 cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
    {
        cull_planes.clear();

        //******************************* Need to be placed after cuboid built **************************
        // COP - 100 km away
        cull_COP[cascade_ind].mad(RHost().View().vCameraPosition, sun->direction, -tweak_COP_initial_offs);

#ifdef _DEBUG
        typedef FixedConvexVolume<true> t_cuboid;
#else
        typedef FixedConvexVolume<false> t_cuboid;
#endif

        t_cuboid light_cuboid;
        {
            // Initialize the first cascade rays, then each cascade will initialize rays for next one.
            if (cascade_ind == 0 || m_sun_cascades[cascade_ind].reset_chain)
            {
                Fvector3 near_p, edge_vec;
                light_cuboid.view_frustum_rays.reserve(4);
                for (int p = 0; p < 4; p++)
                {
                    near_p = wform(fullxform_inv, sun::corners[sun::facetable[4][p]]);

                    edge_vec = wform(fullxform_inv, sun::corners[sun::facetable[5][p]]);
                    edge_vec.sub(near_p);
                    edge_vec.normalize();

                    light_cuboid.view_frustum_rays.emplace_back(near_p, edge_vec);
                }
            }
            else
                light_cuboid.view_frustum_rays = m_sun_cascades[cascade_ind].rays;

            // net453: ближний каскад прижимается к точкам лучей ближней плоскости вида - камера оказывалась ровно на
            // краю его карты (худ и всё у камеры - в полосе перехода и за краем: то каскад 1, то «вне карты»,
            // мерцание). Четыре добавочные точки вокруг камеры (±запас по осям света) держат её внутри карты с
            // запасом в полосу; после расчёта их убираем - цепочка лучей следующего каскада прежняя
            if (cascade_ind == 0)
            {
                const float margin = m_sun_cascades[0].size * (std::max(ps_r2_sun_cascade_band, 0.f) + 0.04f);
                const Fvector& cam = RHost().View().vCameraPosition;
                const Fvector& vd = RHost().View().vCameraDirection;
                for (int k = 0; k < 4; ++k)
                {
                    Fvector p = cam;
                    p.mad(L_right, (k & 1) ? margin : -margin);
                    p.mad(L_up, (k & 2) ? margin : -margin);
                    light_cuboid.view_frustum_rays.emplace_back(p, vd);
                }
            }

            light_cuboid.view_ray.P = RHost().View().vCameraPosition;
            light_cuboid.view_ray.D = RHost().View().vCameraDirection;
            light_cuboid.light_ray.P = L_pos;
            light_cuboid.light_ray.D = L_dir;
        }

        float map_size = m_sun_cascades[cascade_ind].size;
        XMStoreFloat4x4((XMFLOAT4X4*)&mdir_Project, XMMatrixOrthographicOffCenterLH(
            -map_size * 0.5f, map_size * 0.5f, -map_size * 0.5f,
            map_size * 0.5f, 0.1f, dist + /*sqrt(2)*/ 1.41421f * map_size)
        );
        //////////////////////////////////////////////////////////////////////////
        // snap view-position to pixel
        cull_xform[cascade_ind].mul(mdir_Project, mdir_View);
        Fmatrix cull_xform_inv;
        cull_xform_inv.invert(cull_xform[cascade_ind]);

        for (int p = 0; p < 8; p++)
        {
            Fvector3 xf = wform(cull_xform_inv, sun::corners[p]);
            light_cuboid.light_cuboid_points[p] = xf;
        }

        // only side planes
        for (int plane = 0; plane < 4; plane++)
        {
            for (int pt = 0; pt < 4; pt++)
            {
                int asd = sun::facetable[plane][pt];
                light_cuboid.light_cuboid_polys[plane].points[pt] = asd;
            }
        }

        Fvector lightXZshift;
        light_cuboid.compute_caster_model_fixed(
            cull_planes, lightXZshift,
            m_sun_cascades[cascade_ind].size,
            m_sun_cascades[cascade_ind].reset_chain
        );

        // net453: добавочные точки ближнего каскада - не в цепочку
        if (cascade_ind == 0 && light_cuboid.view_frustum_rays.size() > 4)
            light_cuboid.view_frustum_rays.resize(4);

        // Initialize rays for the next cascade
        if (cascade_ind < R__NUM_SUN_CASCADES - 1)
            m_sun_cascades[cascade_ind + 1].rays = light_cuboid.view_frustum_rays;

#ifdef DEBUG
        static bool draw_debug = false;
        if (draw_debug && cascade_ind == 0)
            for (u32 it = 0; it < cull_planes.size(); it++)
                RImplementation.Target->dbg_addplane(cull_planes[it], it * 0xFFF);
#endif

        Fvector cam_shifted = L_pos;
        cam_shifted.add(lightXZshift);

        // rebuild the view transform with the shift.
        mdir_View.identity();
        mdir_View.build_camera_dir(cam_shifted, L_dir, L_up);
        cull_xform[cascade_ind].identity();
        cull_xform[cascade_ind].mul(mdir_Project, mdir_View);
        cull_xform_inv.invert(cull_xform[cascade_ind]);

        // Create frustum for query
        cull_frustum[cascade_ind]._clear();
        for (auto& cull_plane : cull_planes)
            cull_frustum[cascade_ind]._add(cull_plane);

        {
            Fvector cam_proj = RHost().View().vCameraPosition;
            const float align_aim_step_coef = 4.f;
            cam_proj.set(floorf(cam_proj.x / align_aim_step_coef) + align_aim_step_coef / 2,
                         floorf(cam_proj.y / align_aim_step_coef) + align_aim_step_coef / 2,
                         floorf(cam_proj.z / align_aim_step_coef) + align_aim_step_coef / 2);
            cam_proj.mul(align_aim_step_coef);
            Fvector cam_pixel = wform(cull_xform[cascade_ind], cam_proj);
            cam_pixel = wform(m_viewport, cam_pixel);
            Fvector shift_proj = lightXZshift;
            cull_xform[cascade_ind].transform_dir(shift_proj);
            m_viewport.transform_dir(shift_proj);

            const float align_granularity = 4.f;
            shift_proj.x = shift_proj.x > 0 ? align_granularity : -align_granularity;
            shift_proj.y = shift_proj.y > 0 ? align_granularity : -align_granularity;
            shift_proj.z = 0;

            cam_pixel.x = cam_pixel.x / align_granularity - floorf(cam_pixel.x / align_granularity);
            cam_pixel.y = cam_pixel.y / align_granularity - floorf(cam_pixel.y / align_granularity);
            cam_pixel.x *= align_granularity;
            cam_pixel.y *= align_granularity;
            cam_pixel.z = 0;

            cam_pixel.sub(shift_proj);

            m_viewport_inv.transform_dir(cam_pixel);
            cull_xform_inv.transform_dir(cam_pixel);
            Fvector diff = cam_pixel;
            static float sign_test = -1.f;
            diff.mul(sign_test);
            Fmatrix adjust;
            adjust.translate(diff);
            cull_xform[cascade_ind].mulB_44(adjust);
        }

        // net453: каскад из кэша - xform и карта прошлые (цепочка лучей для следующего каскада посчитана выше)
        if (m_sun_cascades[cascade_ind].skip)
            continue;

        m_sun_cascades[cascade_ind].xform = cull_xform[cascade_ind];

        s32 limit = RImplementation.o.smapsize - 1;
        sun->X.D[cascade_ind].minX = 0;
        sun->X.D[cascade_ind].maxX = limit;
        sun->X.D[cascade_ind].minY = 0;
        sun->X.D[cascade_ind].maxY = limit;
        sun->X.D[cascade_ind].combine = cull_xform[cascade_ind];

        // full-xform
    }

    // net896 (GD4): пирамиды каскадов для отбора статики на GPU - запуск на главном потоке (gd4_dispatch)
    gd4_frame = {};
    for (u32 c = 0; c < R__NUM_SUN_CASCADES && c < dg::kGd4Cascades; ++c)
    {
        const u32 np = std::min<u32>(u32(cull_frustum[c].p_count), 8u);
        gd4_frame.plane_count[c] = np;
        for (u32 k = 0; k < np; ++k) // плоскости CFrustum - наружу; шейдеру - внутрь
        {
            gd4_frame.planes[c][k][0] = -cull_frustum[c].planes[k].n.x;
            gd4_frame.planes[c][k][1] = -cull_frustum[c].planes[k].n.y;
            gd4_frame.planes[c][k][2] = -cull_frustum[c].planes[k].n.z;
            gd4_frame.planes[c][k][3] = -cull_frustum[c].planes[k].d;
        }
        gd4_frame.proxy[c] = ps_r2_sun_proxy >= 2 || (ps_r2_sun_proxy >= 1 && c == R__NUM_SUN_CASCADES - 1);
        gd4_frame.active[c] = !m_sun_cascades[c].skip;
    }
    gd4_frame.cam[0] = RHost().View().vCameraPosition.x;
    gd4_frame.cam[1] = RHost().View().vCameraPosition.y;
    gd4_frame.cam[2] = RHost().View().vCameraPosition.z;
    gd4_frame.ssa_discard = ps_r2_sun_portals == 0 ? r_ssaDISCARD : 0.f; // как insert_static: отсев при no_portals
    gd4_frame.glod_start = r_ssaGLOD_start; // net901: LOD progressive
    gd4_frame.glod_end = r_ssaGLOD_end;
    gd4_pending = true;

    const auto process_cascade = [&, this](const TaskRange<u32>& range)
    {
        for (u32 cascade_ind = range.begin(); cascade_ind != range.end(); ++cascade_ind)
        {
            // Begin SMAP-render
            if (m_sun_cascades[cascade_ind].skip)
                continue; // net453: из кэша - списки пусты, render_cascade карту не трогает
            auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);
            {
                //		sun->svis.begin					();
                dsgraph.o.phase = CRender::PHASE_SMAP;
                dsgraph.r_pmask(true, RImplementation.o.Tshadows);
                dsgraph.o.sector_id = RImplementation.get_largest_sector();
                dsgraph.o.xform = cull_xform[cascade_ind];
                dsgraph.o.view_frustum = cull_frustum[cascade_ind];
                dsgraph.o.view_pos = cull_COP[cascade_ind];
                // net379 (B3.2): статика по прокси level.b3 - дальний каскад (r2_sun_proxy 1) или все (2)
                dsgraph.o.proxy_geo =
                    ps_r2_sun_proxy >= 2 || (ps_r2_sun_proxy >= 1 && cascade_ind == R__NUM_SUN_CASCADES - 1);
                dsgraph.o.no_portals = ps_r2_sun_portals == 0; // net456
                dsgraph.o.gd4_cascade = RImplementation.gd4_on() ? int(cascade_ind) : -1; // net896 (GD4)

                // Fill the database
                dsgraph.build_subspace();
            }
        }
    };

    if (o.mt_calc_enabled)
    {
        xr_parallel_for(TaskRange<u32>(0, R__NUM_SUN_CASCADES), process_cascade);
    }
    else
    {
        process_cascade(TaskRange<u32>(0, R__NUM_SUN_CASCADES));
    }
}

void render_sun::render()
{
    if (!o.active)
        return;

    if (need_to_render_sunshafts)
        m_sun_cascades[R__NUM_SUN_CASCADES - 1].reset_chain = last_cascade_chain_mode;

    // net803: задачу травы ждём здесь, до раздачи каскадов. Ожидание внутри задач каскадов давало цикл
    // (13.10, кадр 15968): поток задачи травы в своём parallel_for крадёт корень parallel_for каскадов и ждёт
    // его детей, а ребёнок на другом воркере ждёт задачу травы. После этого ожидания m_calc_task пуст -
    // Render() в каскадах не ждёт. false - render() сам исполняется внутри задачи травы: трава в тени
    // солнца в этом кадре пропускается
    const bool sun_details = ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS) && RImplementation.Details &&
        RImplementation.Details->WaitCalc();

    if (!o.mt_draw_enabled) // net896: render() на главном потоке - отбор до записи каскадов
        gd4_dispatch();

    // Render shadow-map
    const auto render_cascade = [&, this](const TaskRange<u32>& range)
    {
        for (u32 cascade_ind = range.begin(); cascade_ind != range.end(); ++cascade_ind)
        {
#if defined(USE_DX11)
            //TracyD3D11Zone(HW.profiler_ctx, "render_sun::render_cascade");
#endif

            auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);

            bool bNormal = !dsgraph.mapNormalPasses[0][0].empty() || !dsgraph.mapMatrixPasses[0][0].empty();
            if (dsgraph.o.gd4_cascade >= 0) // net896 (GD4): статику каскада рисуют корзины отбора на GPU
                bNormal = true;
            // mm14 (LW3е): мир библиотеки рисуется в карту каскада и при пустых списках уровня (каскад из кэша не трогаем)
            if (lw_shadow_wanted() && !m_sun_cascades[cascade_ind].skip)
                bNormal = true;
            bool bSpecial = !dsgraph.mapNormalPasses[1][0].empty() || !dsgraph.mapMatrixPasses[1][0].empty() ||
                !dsgraph.mapSorted.empty();
            if (bNormal || bSpecial)
            {
                RImplementation.Target->phase_smap_direct(dsgraph.cmd_list, sun, cascade_ind);
                dsgraph.cmd_list.set_xform_world(Fidentity);
                dsgraph.cmd_list.set_xform_view(Fidentity);
                dsgraph.cmd_list.set_xform_project(sun->X.D[cascade_ind].combine);
                dsgraph.render_graph(0);
                lw_draw_shadow(dsgraph.cmd_list, dsgraph.o.view_frustum); // mm14 (LW3е): мир библиотеки - в карту тени каскада
                // net512: трава - только в ближних каскадах (r2_sun_details_cascades): тень травы вдали - доли пикселя
                // карты, а рисовать её в каждый каскад - те же сотни тысяч кустов x4
                if (sun_details && int(cascade_ind) < ps_r2_sun_details_cascades) // net803
                    RImplementation.Details->Render(dsgraph.cmd_list);
                sun->X.D[cascade_ind].transluent = FALSE;
                if (bSpecial)
                {
                    VERIFY(RImplementation.o.Tshadows);
                    sun->X.D[cascade_ind].transluent = TRUE;
                    RImplementation.Target->phase_smap_direct_tsh(dsgraph.cmd_list, sun, cascade_ind);
                    dsgraph.render_graph(1); // normal level, secondary priority
                    dsgraph.render_sorted(); // strict-sorted geoms
                }
            }

            if (!RImplementation.o.support_rt_arrays)
            {
                accumulate_cascade(cascade_ind);
            }
        }
    };

    if (o.mt_draw_enabled)
    {
        xr_parallel_for(TaskRange<u32>(0, R__NUM_SUN_CASCADES), render_cascade);
    }
    else
    {
        render_cascade(TaskRange<u32>(0, R__NUM_SUN_CASCADES));
    }
}

void render_sun::flush()
{
    if (!o.active)
        return;
    gd4_dispatch(); // net896: при записи каскадов на воркерах - здесь, до исполнения их списков (accumulate_cascade)

    if (RImplementation.o.support_rt_arrays)
    {
        // mm20 (LW12c): тень от солнца лучами - до накопления; не вышло или не просили - накопление идёт по картам
        {
            const auto& target = *RImplementation.Target;
            LwSunTargets t;
            t.position = target.rt_Position->pSurface;
            t.normal = target.rt_Normal._get() ? target.rt_Normal->pSurface : nullptr;
            t.width = target.rt_Position->dwWidth;
            t.height = target.rt_Position->dwHeight;
            lw_sun_rays(t, sun->direction);
        }
        // net453: время GPU по каскадам (-frame_diag, семья gpu_sun): список каскада (его карта + min/max +
        // накопление) исполняется на немедленном контексте в submit() внутри accumulate_cascade - метки вокруг
        static constexpr pcstr span_names[] = { "sn:c0", "sn:c1", "sn:c2", "sn:c3", "sn:c4", "sn:c5", "sn:c6", "sn:c7" };
        static_assert(R__NUM_SUN_CASCADES <= std::size(span_names));
        for (u32 cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
        {
            RImplementation.MarkerBegin(span_names[cascade_ind]);
            accumulate_cascade(cascade_ind);
            RImplementation.MarkerEnd();
        }
    }

    auto &cmd_list_imm = RImplementation.get_imm_context().cmd_list;
    cmd_list_imm.Invalidate();

    // Restore XForms
    cmd_list_imm.set_xform_world(Fidentity);
    cmd_list_imm.set_xform_view(RHost().View().mView);
    cmd_list_imm.set_xform_project(RHost().View().mProject);
}

void render_sun::gd4_dispatch()
{
    if (!gd4_pending)
        return;
    gd4_pending = false;
    RImplementation.Gd4SunCull(gd4_frame);
    RImplementation.get_imm_context().cmd_list.Invalidate(); // контекст Diligent сброшен проходом
}

void render_sun::accumulate_cascade(u32 cascade_ind)
{
#if defined(USE_DX11)
    //TracyD3D11Zone(HW.profiler_ctx, "render_sun::accumulate_cascade");
#endif

    auto* target  = RImplementation.Target;
    auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);

    // net453: слой карты - до min/max: create_minmax_SM читает s_smap, а слой оставался от прошлого каскада (дальнего,
    // прошлого кадра) - при солнечных лучах (r2_sun_shafts: min/max включается с ними) ближние тени на кадр
    // пропадали или рвались блоками («помигивание», видео 03.10 06:06)
    target->rt_smap_depth->set_slice_read(cascade_ind);
    if ((cascade_ind == SE_SUN_NEAR) && target->use_minmax_sm_this_frame())
    {
        PIX_EVENT_CTX(dsgraph.cmd_list, SE_SUN_NEAR_MINMAX_GENERATE);
        target->create_minmax_SM(dsgraph.cmd_list);
    }

    // Accumulate
    target->dg_sun_cascade = cascade_ind; // net453: для r2_sun_cascade_debug
    // net453: следующий каскад (его xform посчитан в calculate(); у кэшированного - тот, которым рисована карта)
    target->dg_sun_next_ok = cascade_ind + 1 < R__NUM_SUN_CASCADES;
    if (target->dg_sun_next_ok)
        target->dg_sun_next = m_sun_cascades[cascade_ind + 1].xform;
    if (cascade_ind == 0)
    {
        PIX_EVENT_CTX(dsgraph.cmd_list, SE_SUN_NEAR);
        target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_NEAR, m_sun_cascades[cascade_ind].xform,
                                                     m_sun_cascades[cascade_ind].xform, m_sun_cascades[cascade_ind].bias);
    }
    else if (cascade_ind < R__NUM_SUN_CASCADES - 1)
    {
        PIX_EVENT_CTX(dsgraph.cmd_list, SE_SUN_MIDDLE);
        target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_MIDDLE, m_sun_cascades[cascade_ind].xform,
                                                     m_sun_cascades[cascade_ind - 1].xform, m_sun_cascades[cascade_ind].bias);
    }
    else
    {
        PIX_EVENT_CTX(dsgraph.cmd_list, SE_SUN_FAR);
        target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_FAR, m_sun_cascades[cascade_ind].xform,
                                                     m_sun_cascades[cascade_ind - 1].xform, m_sun_cascades[cascade_ind].bias);
    }

    dsgraph.cmd_list.submit(); // TODO: move into release (rename to submit?)
    RImplementation.release_context(dsgraph.context_id);
}
} // namespace xray::render::RENDER_NAMESPACE
