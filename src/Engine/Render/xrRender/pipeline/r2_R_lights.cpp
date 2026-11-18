#include "stdafx.h"
#include "Engine/Render/xrRender/dg/dg_passes.h" // net526: тени прожекторов в тумане
#ifdef XR_RENDER_NG
#include "Engine/Render/xrRenderNG/ng_lights.h"
#endif

namespace xray::render::RENDER_NAMESPACE
{
// net668: замер перед кластерным светом - какие источники с тенью рисуются каждый кадр. По census rp_lights 9,6 мс ЦП
// (медиана) при 0,1 мс GPU и ~80 «затенённых» в пакете: цена - карты теней (отсев сцены + запись на каждый), а не
// накопление света. Чтобы решить, что переводить в кластеры без тени, а что кэшировать, - раз в 10 с в лог:
// сколько затенённых видимо за кадр (части омни / прожекторы), по дальности и экранному размеру, сколько стоят на
// месте, размеры карт
namespace
{
struct LightCensus
{
    u32 frames{}, vis{}, omni{}, spot{}, other{};
    u32 dist[3]{}; // < 15 м, 15-40, > 40
    u32 scr[3]{}; // радиус на экране < 3 %, 3-15 %, > 15 % высоты
    u32 still{}, level{}; // не двигался с прошлой проверки; из уровня (bStatic)
    u32 smap[4]{}; // <= 128, 256, 512, >= 1024
    float t0{-1.f};
    xr_unordered_map<const light*, Fvector> last;
};
LightCensus s_lc;

void light_census(const xr_vector<light*>& vis)
{
    const float now = RHost().Frame().fTimeGlobal;
    if (s_lc.t0 < 0.f)
        s_lc.t0 = now;
    ++s_lc.frames;
    const Fvector& cam = RHost().View().vCameraPosition;
    const float tan_half = std::tan(deg2rad(RHost().View().fFOV) * 0.5f);
    for (const light* L : vis)
    {
        ++s_lc.vis;
        const u32 t = L->flags.type;
        (t == IRender_Light::OMNIPART ? s_lc.omni : (t == IRender_Light::SPOT ? s_lc.spot : s_lc.other))++;
        const float d = cam.distance_to(L->position);
        ++s_lc.dist[d < 15.f ? 0 : (d < 40.f ? 1 : 2)];
        const float r = L->range / std::max(d * tan_half, 0.1f); // доля половины высоты экрана
        ++s_lc.scr[r < 0.06f ? 0 : (r < 0.3f ? 1 : 2)];
        auto it = s_lc.last.find(L);
        if (it != s_lc.last.end() && it->second.similar(L->position, 0.01f))
            ++s_lc.still;
        s_lc.last[L] = L->position;
        if (L->flags.bStatic)
            ++s_lc.level;
        const u32 sz = L->X.S.size;
        ++s_lc.smap[sz <= 128 ? 0 : (sz <= 256 ? 1 : (sz <= 512 ? 2 : 3))];
    }
    if (now - s_lc.t0 >= 10.f && s_lc.frames)
    {
        const float f = 1.f / float(s_lc.frames);
        DiagMsg("~ dg lights 10s: shadowed visible %.1f/frame (omni parts %.1f, spot %.1f, other %.1f) | dist <15m %.1f, "
            "15-40 %.1f, >40 %.1f | screen <3%% %.1f, 3-15%% %.1f, >15%% %.1f | still %.0f%%, level %.0f%% | smap <=128 "
            "%.1f, 256 %.1f, 512 %.1f, >=1024 %.1f",
            s_lc.vis * f, s_lc.omni * f, s_lc.spot * f, s_lc.other * f, s_lc.dist[0] * f, s_lc.dist[1] * f,
            s_lc.dist[2] * f, s_lc.scr[0] * f, s_lc.scr[1] * f, s_lc.scr[2] * f,
            s_lc.vis ? 100.f * s_lc.still / s_lc.vis : 0.f, s_lc.vis ? 100.f * s_lc.level / s_lc.vis : 0.f,
            s_lc.smap[0] * f, s_lc.smap[1] * f, s_lc.smap[2] * f, s_lc.smap[3] * f);
        const auto last = std::move(s_lc.last);
        s_lc = LightCensus{};
        s_lc.t0 = now;
        s_lc.last = last;
        if (s_lc.last.size() > 4096)
            s_lc.last.clear();
    }
}
} // namespace

// net693: снимок источников кадра (dg_light_dump N: N кадров подряд, потом 0) - какой свет где и с тенью ли. Для
// «протечки» лампы под палубой рубки (видео 07.10 21:02): ищем источник у стены, его тень и размер карты
void light_dump(const light_Package& LP)
{
    if (ps_dg_light_dump <= 0)
        return;
    --ps_dg_light_dump;
    const Fvector& cam = RHost().View().vCameraPosition;
    DiagMsg("~ dg light dump: frame %u cam [%.2f,%.2f,%.2f], shadowed %u, point %u, spot %u", RHost().Frame().dwFrame, cam.x,
        cam.y, cam.z, u32(LP.v_shadowed.size()), u32(LP.v_point.size()), u32(LP.v_spot.size()));
    const auto one = [&](const char* list, const light* L) {
        static const char* types[] = {"direct", "point", "spot", "omnipart", "reflected"};
        const u32 t = L->flags.type;
        DiagMsg("~   %s %s at [%.2f,%.2f,%.2f] d %.1f r %.2f col [%.2f %.2f %.2f] cone %.0f | shadow flag %d now %d, static %d, "
            "smap %u, dir [%.2f,%.2f,%.2f]",
            list, t < 5 ? types[t] : "?", L->position.x, L->position.y, L->position.z, cam.distance_to(L->position),
            L->range, L->color.r, L->color.g, L->color.b, rad2deg(L->cone), L->flags.bShadow ? 1 : 0, L->shadow_now() ? 1 : 0,
            L->flags.bStatic ? 1 : 0, u32(L->X.S.size), L->direction.x, L->direction.y, L->direction.z);
    };
    for (const light* L : LP.v_shadowed)
        one("shadowed", L);
    for (const light* L : LP.v_point)
        one("point", L);
    for (const light* L : LP.v_spot)
        one("spot", L);
}

void CRender::render_lights(light_Package& LP)
{
    ZoneScoped;
    light_dump(LP); // net693
#ifdef XR_RENDER_NG
    ng::shadow_cache_stats_frame(); // net1397
#endif
    u32 d_pt = 0, d_sp = 0, d_in = LP.v_point.size() + LP.v_spot.size(), d_sh = LP.v_shadowed.size(); // net1389: диагностика пары - сколько рисуем

    //////////////////////////////////////////////////////////////////////////
    // Refactor order based on ability to pack shadow-maps
    // 1. calculate area + sort in descending order
    // const	u16		smap_unassigned		= u16(-1);
    {
        xr_vector<light*>& source = LP.v_shadowed;
        for (u32 it = 0; it < source.size(); it++)
        {
            light* L = source[it];
            L->vis_update();
            if (!L->vis.visible)
            {
                source.erase(source.begin() + it);
                it--;
            }
            else
            {
                LR.compute_xf_spot(L);
            }
        }
        light_census(source); // net668
    }

    // 2. refactor - infact we could go from the backside and sort in ascending order
    {
        xr_vector<light*>& source = LP.v_shadowed;
        xr_vector<light*> refactored;
        refactored.reserve(source.size());
        const size_t total = source.size();

        for (u16 smap_ID = 0; refactored.size() != total; ++smap_ID)
        {
            LP_smap_pool.initialize(RImplementation.o.smapsize);
            std::sort(source.begin(), source.end(), [](light* l1, light* l2)
            {
                const u32 a0 = l1->X.S.size;
                const u32 a1 = l2->X.S.size;
                return a0 > a1; // reverse -> descending
            });
            for (size_t test = 0; test < source.size(); ++test)
            {
                light* L = source[test];
                SMAP_Rect R{};
                if (LP_smap_pool.push(R, L->X.S.size))
                {
                    // OK
                    L->X.S.posX = R.min.x;
                    L->X.S.posY = R.min.y;
                    L->vis.smap_ID = smap_ID;
                    refactored.push_back(L);
                    source.erase(source.begin() + test);
                    --test;
                }
            }
        }

        // save (lights are popped from back)
        std::reverse(refactored.begin(), refactored.end());
        LP.v_shadowed = std::move(refactored);
    }

    auto& cmd_list = get_imm_context().cmd_list;
    Target->rt_smap_depth->set_slice_read(0);
#ifdef XR_RENDER_NG
    ng::shadow_cache_probe(LP); // net1395: сухой прогон кэша карт теней
#endif

    PIX_EVENT(SHADOWED_LIGHTS);

    //////////////////////////////////////////////////////////////////////////
    // sort lights by importance???
    // while (has_any_lights_that_cast_shadows) {
    //		if (has_point_shadowed)		->	generate point shadowmap
    //		if (has_spot_shadowed)		->	generate spot shadowmap
    //		switch-to-accumulator
    //		if (has_point_unshadowed)	-> 	accum point unshadowed
    //		if (has_spot_unshadowed)	-> 	accum spot unshadowed
    //		if (was_point_shadowed)		->	accum point shadowed
    //		if (was_spot_shadowed)		->	accum spot shadowed
    //	}
    //	if (left_some_lights_that_doesn't cast shadows)
    //		accumulate them
    static xr_vector<light*> L_spot_s;

    struct task_data_t
    {
        light* L{};
        Task* task{};
        u32 batch_id{};
        // net1398 (NG4a-3): 0 - вся карта (как раньше); 1 - только статика (корзины GD4, деревья GD5/FP4) - слой для кэша;
        // 2 - всё, кроме статики GD4 (подвижные и прочее), поверх слоя статики, уже лежащего в атласе
        int part{};
    };
    static xr_vector<task_data_t> lights_queue{};
    lights_queue.reserve(R__NUM_SUN_CASCADES);

    const auto& flush_lights = [&]()
    {
        ZoneScopedN("flush lights");
        for (const auto& [L, task, batch_id, part] : lights_queue)
        {
            if (task)
                TaskScheduler->Wait(*task);

            auto& dsgraph = get_context(batch_id);

            bool bNormal = !dsgraph.mapNormalPasses[0][0].empty() || !dsgraph.mapMatrixPasses[0][0].empty();
            // net908: статику и деревья тени источника рисуют корзины отбора на GPU - отбор перед картой
            // (часть 2: статика уже в атласе из кэша - ни отбора, ни корзин)
            if (dsgraph.o.gd4_cascade >= 0 && part != 2)
            {
                RImplementation.Gd4LightCull(L->X.S.combine);
                dsgraph.cmd_list.Invalidate(); // контекст Diligent сброшен проходом
                bNormal = true;
            }
            const bool bSpecial = !dsgraph.mapNormalPasses[1][0].empty() || !dsgraph.mapMatrixPasses[1][0].empty() ||
                !dsgraph.mapSorted.empty();
            if (part == 2)
                L_spot_s.push_back(L); // карта лампы есть всегда: статика в атласе, даже если дорисовывать нечего
            if (bNormal || bSpecial)
            {
                PIX_EVENT_CTX(dsgraph.cmd_list, SHADOWED_LIGHT);

                Stats.s_merged++;
                if (part != 2)
                    L_spot_s.push_back(L);
                Target->phase_smap_spot(dsgraph.cmd_list, L);
                dsgraph.cmd_list.set_xform_world(Fidentity);
                dsgraph.cmd_list.set_xform_view(L->X.S.view);
                dsgraph.cmd_list.set_xform_project(L->X.S.project);
                if (part == 2)
                    dsgraph.o.gd4_cascade = -1; // корзины GD4 и деревья GD5/FP4 - в слое статики
                dsgraph.render_graph(0);
                // net543: трава в тень прожектора - по замеру 11-12 мс (rp_lights:details, пики rp_lights 13-22 мс):
                // рисуется вся видимая трава кадра в каждую карту прожектора; по умолчанию выкл (r__detail_spot_shadows)
                if (part != 1 && ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS) && ps_r__detail_spot_shadows)
                    Details->Render(dsgraph.cmd_list);
                L->X.S.transluent = FALSE;
                if (bSpecial && part != 1)
                {
                    L->X.S.transluent = TRUE;
                    Target->phase_smap_spot_tsh(dsgraph.cmd_list, L);
                    PIX_EVENT_CTX(dsgraph.cmd_list, SHADOWED_LIGHTS_RENDER_GRAPH);
                    dsgraph.render_graph(1); // normal level, secondary priority
                    PIX_EVENT_CTX(dsgraph.cmd_list, SHADOWED_LIGHTS_RENDER_SORTED);
                    dsgraph.render_sorted(); // strict-sorted geoms
                }
            }
            else
            {
                Stats.s_finalclip++;
            }

            if (part != 1)
                L->svis[batch_id].end(); // NOTE(DX11): occqs are fetched here, this should be done on the imm context only
            RImplementation.release_context(batch_id);
        }

        lights_queue.clear();
    };

    // net1398: один проход рисования карт группы ламп (part - см. task_data_t; clear - очистить атлас перед проходом)
    const auto draw_group = [&](xr_vector<light*>& group, int part, bool clear)
    {
        if (clear)
            Target->phase_smap_spot_clear(cmd_list); // generate spot shadowmap
        for (size_t gi = 0; gi < group.size();)
        {
            light* L = group[gi];
            const auto batch_id = alloc_context(false);
            if (batch_id == R_dsgraph_structure::INVALID_CONTEXT_ID)
            {
                // net453: пул занят не нами (очередь пуста) - flush не освободит ничего, без выхода цикл вечный;
                // оставшиеся затенённые света этого кадра пропускаем
                if (lights_queue.empty())
                {
                    static bool reported = false;
                    if (!reported)
                    {
                        reported = true;
                        Msg("! render: no free context for spot shadows (%zu lights skipped this frame)", group.size() - gi);
                    }
                    break;
                }
                flush_lights();
                continue;
            }

            ++gi;
            if (part != 1)
                Lights_LastFrame.push_back(L);

            task_data_t data{};
            data.batch_id = batch_id;
            data.L = L;
            data.part = part;

            const auto& calc_lights = [data]
            {
                ZoneScopedN("calc lights");
                auto& dsgraph = RImplementation.get_context(data.batch_id);
                {
                    auto* L = data.L;

                    if (data.part != 1)
                        L->svis[data.batch_id].begin();

                    dsgraph.o.phase = PHASE_SMAP;
                    dsgraph.r_pmask(true, RImplementation.o.Tshadows);
                    dsgraph.o.sector_id = L->spatial.sector_id;
                    dsgraph.o.view_pos = L->position;
                    dsgraph.o.xform = L->X.S.combine;
                    dsgraph.o.view_frustum.CreateFromMatrix(L->X.S.combine, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
                    // net908: статику с тенью из GD4 и деревья GD5 обход источника пропускает - их рисуют корзины
                    dsgraph.o.gd4_cascade = RImplementation.gd_lights_on() ? int(dg::kGd4Light) : -1;

                    if (data.part != 1) // часть 1 - только корзины статики, обход (подвижные) не нужен
                        dsgraph.build_subspace();
                }
            };

            // calculate
            if (o.mt_calculate)
            {
                data.task = &TaskScheduler->AddTask(calc_lights);
            }
            else
            {
                calc_lights();
            }
            lights_queue.emplace_back(data);
        }
        flush_lights(); // in case if something left

        cmd_list.Invalidate();
    };

    while (!LP.v_shadowed.empty())
    {
        // if (has_spot_shadowed)
        Stats.s_used++;

        // группа ламп этой карты (одна smap_ID)
        xr_vector<light*> group;
        {
            const u16 sid = LP.v_shadowed.back()->vis.smap_ID;
            while (!LP.v_shadowed.empty() && LP.v_shadowed.back()->vis.smap_ID == sid)
            {
                group.push_back(LP.v_shadowed.back());
                LP.v_shadowed.pop_back();
            }
        }
        int slot = -1;
        bool capture = false;
#ifdef XR_RENDER_NG
        // net1398 (NG4a-3): слой статики группы (корзины GD4) в кэше слоя 0 атласа; подвижное рисуется каждый кадр поверх
        if (ng::ps_ng_shadow_cache >= 2 && gd_lights_on())
        {
            slot = ng::shadow_cache_lookup(group);
            capture = slot < 0 && ng::shadow_cache_capture_wanted(group);
        }
#endif
        if (slot >= 0)
        {
            smap_lamp_cache_copy(false, u32(slot)); // слой статики - в атлас (очистка не нужна)
            cmd_list.Invalidate();
            draw_group(group, 2, false);
        }
        else if (capture)
        {
            draw_group(group, 1, true); // только статика
#ifdef XR_RENDER_NG
            ng::shadow_cache_store(group); // слой 0 атласа - в кэш
#endif
            cmd_list.Invalidate();
            draw_group(group, 2, false); // подвижное поверх
        }
        else
        {
            draw_group(group, 0, true);
        }

        PIX_EVENT(UNSHADOWED_LIGHTS);

        //		switch-to-accumulator
        Target->phase_accumulator(cmd_list);

        PIX_EVENT(POINT_LIGHTS);

        //		if (has_point_unshadowed)	-> 	accum point unshadowed
        if (!LP.v_point.empty())
        {
            light* L2 = LP.v_point.back();
            LP.v_point.pop_back();
            L2->vis_update();
            if (L2->vis.visible)
            {
                Target->accum_point(cmd_list, L2);
                ++d_pt;
                render_indirect(L2);
            }
        }

        PIX_EVENT(SPOT_LIGHTS);

        //		if (has_spot_unshadowed)	-> 	accum spot unshadowed
        if (!LP.v_spot.empty())
        {
            light* L2 = LP.v_spot.back();
            LP.v_spot.pop_back();
            L2->vis_update();
            if (L2->vis.visible)
            {
                LR.compute_xf_spot(L2);
                Target->accum_spot(cmd_list, L2);
                ++d_sp;
                render_indirect(L2);
            }
        }

        PIX_EVENT(SPOT_LIGHTS_ACCUM_VOLUMETRIC);

        //		if (was_spot_shadowed)		->	accum spot shadowed
        if (!L_spot_s.empty())
        {
            PIX_EVENT(ACCUM_SPOT);
            for (light* p_light : L_spot_s)
            {
                Target->accum_spot(cmd_list, p_light);
                render_indirect(p_light);
                ++d_sp;
            }

            PIX_EVENT(ACCUM_VOLUMETRIC);
            if (RImplementation.o.advancedpp && ps_r2_ls_flags.is(R2FLAG_VOLUMETRIC_LIGHTS))
                for (light* p_light : L_spot_s)
                    Target->accum_volumetric(cmd_list, p_light);
            // net526: тени группы ещё в слое 0 карты - кандидатов тумана копируем в его слои (следующая группа затрёт)
            if (ps_dg_fog && ps_dg_fog_light_shadows && !m_dg_fog_lsm_want.empty())
            {
                bool copied = false;
                const float smapsize = float(RImplementation.o.smapsize);
                for (light* p_light : L_spot_s)
                {
                    if (m_dg_fog_lsm_cur_n >= 4)
                        break;
                    if (std::find(m_dg_fog_lsm_want.begin(), m_dg_fog_lsm_want.end(), p_light) == m_dg_fog_lsm_want.end())
                        continue;
                    const float rect[3] = {float(p_light->X.S.posX) / smapsize, float(p_light->X.S.posY) / smapsize,
                        float(p_light->X.S.size) / smapsize};
                    if (xray::render::dg::fog_light_shadow_copy(Target->rt_smap_depth->pSurface, m_dg_fog_lsm_cur_n, rect))
                    {
                        m_dg_fog_lsm_cur[m_dg_fog_lsm_cur_n++] = {p_light, p_light->X.S.combine};
                        copied = true;
                    }
                }
                if (copied)
                    cmd_list.Invalidate(); // кэши состояний движка не знают, что ставил Diligent
            }

            L_spot_s.clear();
        }
    }

    PIX_EVENT(POINT_LIGHTS_ACCUM);
    // Point lighting (unshadowed, if left)
    if (!LP.v_point.empty())
    {
        xr_vector<light*>& Lvec = LP.v_point;
        for (light* p_light : Lvec)
        {
            p_light->vis_update();
            if (p_light->vis.visible)
            {
                render_indirect(p_light);
                Target->accum_point(cmd_list, p_light);
                ++d_pt;
            }
        }
        Lvec.clear();
    }

    PIX_EVENT(SPOT_LIGHTS_ACCUM);
    // Spot lighting (unshadowed, if left)
    if (!LP.v_spot.empty())
    {
        xr_vector<light*>& Lvec = LP.v_spot;
        for (light* p_light : Lvec)
        {
            p_light->vis_update();
            if (p_light->vis.visible)
            {
                LR.compute_xf_spot(p_light);
                render_indirect(p_light);
                Target->accum_spot(cmd_list, p_light);
                ++d_sp;
            }
        }
        Lvec.clear();
    }
    if (step_pair_active())
        Msg("* dg lights drawn: variant %u frame %u | unshadowed in %u (shadowed %u) -> point %u spot %u accum calls", step_variant(), RHost().Frame().dwFrame, d_in, d_sh, d_pt, d_sp);
}

void CRender::render_indirect(light* L) const
{
    if (!ps_r2_ls_flags.test(R2FLAG_GI))
        return;

    auto& cmd_list = RImplementation.get_imm_context().cmd_list;

    light LIGEN;
    LIGEN.set_type(IRender_Light::REFLECTED);
    LIGEN.set_shadow(false);
    LIGEN.set_cone(PI_DIV_2 * 2.f);

    const xr_vector<light_indirect>& Lvec = L->indirect;
    if (Lvec.empty())
        return;
    const float LE = L->color.intensity();
    for (auto& LI : Lvec)
    {
        // energy and color
        const float LIE = LE * LI.E;
        if (LIE < ps_r2_GI_clip)
            continue;

        Fvector T{ L->color.r, L->color.g, L->color.b };
        T.mul(LI.E);
        LIGEN.set_color(T.x, T.y, T.z);

        // geometric
        Fvector L_up{ 0, 1, 0 }, L_right;
        if (_abs(L_up.dotproduct(LI.D)) > .99f)
            L_up = { 0, 0, 1 };

        L_right.crossproduct(L_up, LI.D).normalize();
        LIGEN.spatial.sector_id = LI.S;
        LIGEN.set_position(LI.P);
        LIGEN.set_rotation(LI.D, L_right);

        // range
        // dist^2 / range^2 = A - has infinity number of solutions
        // approximate energy by linear fallof Emax / (1 + x) = Emin
        const float Emax = LIE;
        const float Emin = 1.f / 255.f;
        const float x = (Emax - Emin) / Emin;
        if (x < 0.1f)
            continue;
        LIGEN.set_range(x);

        Target->accum_reflected(cmd_list, &LIGEN);
    }
}
} // namespace xray::render::RENDER_NAMESPACE
