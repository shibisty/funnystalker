#include "stdafx.h"
#include "Layers/xrRender/RenderPhaseCensus.h" // net335

#include "Include/xrEngine/IRenderable.h"

#include "FBasicVisual.h"
#include "SkeletonCustom.h"
#include "FLOD.h"
#include "FTreeVisual.h" // net471
#include "xrCore/FMesh.hpp"

#include <unordered_set> // net347


namespace xray::render::RENDER_NAMESPACE
{
using namespace R_dsgraph;

extern float r_ssaHZBvsTEX;
extern float r_ssaGLOD_start, r_ssaGLOD_end;

ICF float calcLOD(float ssa /*fDistSq*/, float /*R*/)
{
    return _sqrt(clampr((ssa - r_ssaGLOD_end) / (r_ssaGLOD_start - r_ssaGLOD_end), 0.f, 1.f));
}

template <class T>
bool cmp_ssa(const T &lhs, const T &rhs)
{
    return lhs.ssa > rhs.ssa;
}

// Sorting by SSA and changes minimizations
// net763: было "equal() -> false, иначе ssa >= ssa" - не strict weak ordering (cmp(a, a) == true при равных ssa,
// equal() ломал транзитивность): отладочная STL - "invalid comparator", в Release std::sort мог выйти за массив.
// Теперь строгий порядок: больший ssa первым, при равных - по адресу прохода (детерминированно)
template <typename T>
bool cmp_pass(const T& left, const T& right)
{
    if (left->second.ssa != right->second.ssa)
        return left->second.ssa > right->second.ssa;
    return left->first < right->first;
}

// net347: имя отрезка времени GPU для группы проходов основного прохода - "gb:" + пиксельный
// шейдер (+ " dyn" для динамики). Отрезки с одним именем в кадре складываются; перепись хранит
// указатель на имя, поэтому имена копируются в свой набор и живут до конца процесса (шейдеры
// уровня при смене уровня уходят, а окно переписи может напечататься позже).
static pcstr gpu_pass_name(const SPass* pass, bool dynamic)
{
    static std::unordered_set<std::string> names;
    std::string key = dynamic ? "gb:dyn " : "gb:";
    key += (pass && pass->ps && pass->ps->cName.size()) ? pass->ps->cName.c_str() : "-";
    return names.insert(std::move(key)).first->c_str();
}

#ifdef XR_RENDER_DG
// net471 (DG): деревья проходом - по сетке и куску LOD (сохраняя порядок по ssa внутри), подряд одинаковые - одним
// вызовом до FTreeVisual::kInstMax экземпляров. Не деревья - как прежде, по одному
static bool dg_is_tree(const dxRender_Visual* v)
{
    return v && (v->Type == MT_TREE_ST || v->Type == MT_TREE_PM);
}

static void dg_render_trees(CBackend& cmd_list, mapNormalItems& items, bool smap)
{
    struct Tree
    {
        FTreeVisual* v;
        FTreeVisual::DrawRange r;
        float lod;
    };
    static thread_local xr_vector<Tree> trees;
    trees.clear();
    for (const auto& item : items)
    {
        const float LOD = calcLOD(item.ssa, item.pVisual->vis.sphere.R);
        if (!dg_is_tree(item.pVisual))
        {
            cmd_list.LOD.set_LOD(LOD);
            item.pVisual->Render(cmd_list, LOD, smap);
            continue;
        }
        auto* t = static_cast<FTreeVisual*>(item.pVisual);
        trees.push_back({t, t->draw_range(LOD), LOD});
    }
    std::stable_sort(trees.begin(), trees.end(), [](const Tree& a, const Tree& b) {
        if (a.v->geom()._get() != b.v->geom()._get())
            return a.v->geom()._get() < b.v->geom()._get();
        if (a.r.iBase != b.r.iBase)
            return a.r.iBase < b.r.iBase;
        if (a.r.prims != b.r.prims)
            return a.r.prims < b.r.prims;
        return a.r.vBase < b.r.vBase;
    });
    u32 batches = 0;
    FTreeVisual* batch[FTreeVisual::kInstMax];
    for (size_t i = 0; i < trees.size();)
    {
        u32 n = 0;
        size_t j = i;
        while (j < trees.size() && n < FTreeVisual::kInstMax && trees[j].v->geom()._get() == trees[i].v->geom()._get() &&
            trees[j].r == trees[i].r)
            batch[n++] = trees[j++].v;
        cmd_list.LOD.set_LOD(trees[i].lod);
        FTreeVisual::RenderBatch(cmd_list, batch, n, trees[i].r, trees[i].lod);
        ++batches;
        i = j;
    }
    if (frame_census::enabled() && !trees.empty())
    {
        frame_census::add_count("trees", smap ? "smap_draws" : "draws", batches);
        frame_census::add_count("trees", smap ? "smap_instances" : "instances", trees.size());
    }
}
#endif

void R_dsgraph_structure::render_graph(u32 _priority)
{
    XR_EXCLUSIVE(m_excl, "render context: render_graph"); // net770 (E5)
    PIX_EVENT_CTX(cmd_list, dsgraph_render_graph);
    RPHASE_CENSUS_DRAW("graph", cmd_list); // net335, net336: + вызовы
    RImplementation.BasicStats.Primitives.Begin(); // XXX: Refactor a bit later

    // net347: основной проход, приоритет 0 - время GPU каждой группы проходов (метки времени
    // вокруг неё), сложенное по пиксельному шейдеру: перепись gpu_gb. Только r__gpu_passes 1
    // и -frame_diag: ~300 меток за кадр
    const bool gpu_split = ps_r__gpu_passes && o.is_main_pass && _priority == 0 && frame_census::enabled();

    cmd_list.set_xform_world(Fidentity);

    // net379 (B3.2): статика в карту тени - по прокси level.b3 (Fvisual::Render), на время этой отрисовки
    struct ProxyScope
    {
        CBackend& cmd;
        ~ProxyScope() { cmd.proxy_geo = false; }
    } proxy_scope{ cmd_list };
    cmd_list.proxy_geo = o.proxy_geo && o.phase == CRender::PHASE_SMAP;

    // **************************************************** NORMAL
    // Perform sorting based on ScreenSpaceArea
    // Sorting by SSA and changes minimizations
    // Render several passes
    {
        ZoneScopedN("dsgraph_render_static");
        PIX_EVENT_CTX(cmd_list, dsgraph_render_static);

        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapNormalPasses[_priority][iPass];

            map.get_any_p(nrmPasses);
            std::sort(nrmPasses.begin(), nrmPasses.end(), cmp_pass<mapNormal_T::value_type*>);
            for (const auto& it : nrmPasses)
            {
                if (gpu_split)
                    RImplementation.MarkerBegin(gpu_pass_name(it->first, false));
                cmd_list.set_Pass(it->first);
                cmd_list.apply_lmaterial();

                mapNormalItems& items = it->second;
                items.ssa = 0;

                std::sort(items.begin(), items.end(), cmp_ssa<_NormalItem>);
#ifdef XR_RENDER_DG
                if (ps_dg_tree_inst && !items.empty() && dg_is_tree(items.front().pVisual))
                    dg_render_trees(cmd_list, items, o.phase == CRender::PHASE_SMAP); // net471
                else
#endif
                for (const auto& item : items)
                {
                    const float LOD = calcLOD(item.ssa, item.pVisual->vis.sphere.R);
#ifdef USE_DX11
                    cmd_list.LOD.set_LOD(LOD);
#endif
                    // --#SM+#-- Обновляем шейдерные данные модели [update shader values for this model]
                    // RCache.hemi.c_update(item.pVisual);

                    item.pVisual->Render(cmd_list, LOD, o.phase == CRender::PHASE_SMAP);
                }
                items.clear();
                if (gpu_split)
                    RImplementation.MarkerEnd();
            }
            nrmPasses.clear();
            map.clear();
        }
    }

    // **************************************************** MATRIX
    // Perform sorting based on ScreenSpaceArea
    // Sorting by SSA and changes minimizations
    // Render several passes
    {
        ZoneScopedN("dsgraph_render_dynamic");
        PIX_EVENT_CTX(cmd_list, dsgraph_render_dynamic);

        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapMatrixPasses[_priority][iPass];

            map.get_any_p(matPasses);
            std::sort(matPasses.begin(), matPasses.end(), cmp_pass<mapMatrix_T::value_type*>);
            for (const auto& it : matPasses)
            {
                if (gpu_split)
                    RImplementation.MarkerBegin(gpu_pass_name(it->first, true));
                cmd_list.set_Pass(it->first);

                mapMatrixItems& items = it->second;
                items.ssa = 0;

                std::sort(items.begin(), items.end(), cmp_ssa<_MatrixItem>);
                for (auto& item : items)
                {
                    cmd_list.set_xform_world(item.Matrix);
#ifdef XR_RENDER_DG
                    RImplementation.dg_object_prev(cmd_list, item.pVisual, item.pObject); // net441
#endif
                    // net451: тело от первого лица - в основном проходе голова и руки свёрнуты (CSkeletonX)
                    cmd_list.body_hide = o.phase == CRender::PHASE_NORMAL && item.pObject ?
                        item.pObject->GetRenderData().first_person_body : u8(0);
                    RImplementation.apply_object(cmd_list, item.pObject);
                    cmd_list.apply_lmaterial();

                    const float LOD = calcLOD(item.ssa, item.pVisual->vis.sphere.R);
#ifdef USE_DX11
                    cmd_list.LOD.set_LOD(LOD);
#endif
                    // --#SM+#-- Обновляем шейдерные данные модели [update shader values for this model]
                    // RCache.hemi.c_update(item.pVisual);

                    item.pVisual->Render(cmd_list, LOD, o.phase == CRender::PHASE_SMAP);
                }
                cmd_list.body_hide = 0; // net451
                items.clear();
                if (gpu_split)
                    RImplementation.MarkerEnd();
            }
            matPasses.clear();
            map.clear();
        }
    }

    RImplementation.BasicStats.Primitives.End(); // XXX: Refactor a bit later
}

//////////////////////////////////////////////////////////////////////////
// Helper classes and functions

/*
Предназначен для установки режима отрисовки HUD и возврата оригинального после отрисовки.
*/
class hud_transform_helper
{
    Fmatrix Pold;
    static u32 cullMode;
    static bool isActive;

    CBackend& cmd_list;

public:
    explicit hud_transform_helper(CBackend& cmd_list_in)
        : cmd_list(cmd_list_in)
    {
        // Change projection
        Pold  = RHost().View().mProject;

        // XXX: Xottab_DUTY: custom FOV. Implement it someday
        // It should be something like this:
        // float customFOV;
        // if (isCustomFOV)
        //     customFOV = V->getVisData().obj_data->m_hud_custom_fov;
        // else
        //     customFOV = RHost().HUDFov() * RHost().View().fFOV;
        //
        // RHost().View().mProject.build_projection(deg2rad(customFOV), RHost().View().fASPECT,
        //    VIEWPORT_NEAR, RHost().Environment().Descriptor().far_plane);
        //
        // Look at the function:
        // void __fastcall sorted_L1_HUD(mapSorted_Node* N)
        // In the commit:
        // https://github.com/ShokerStlk/xray-16-SWM/commit/869de0b6e74ac05990f541e006894b6fe78bd2a5#diff-4199ef700b18ce4da0e2b45dee1924d0R83

        Fmatrix prj_new;
        prj_new.build_projection(deg2rad(RHost().HUDFov() * RHost().View().fFOV /* *RHost().View().fASPECT*/), RHost().View().fASPECT,
            HUD_VIEWPORT_NEAR, RHost().Environment().Descriptor().far_plane);
#ifdef XR_RENDER_DG
        // net447: худу - то же дрожание TAA, что и сцене (иначе DLSS/TAA его не сглаживают), и свои векторы
        if (RImplementation.pipeline_new()) // net776: у «классики» худ как у R4
        {
            RImplementation.dg_hud_project(prj_new);
            cmd_list.dg_hud = true;
        }
#endif
        cmd_list.set_xform_project(prj_new);

        RImplementation.rmNear(cmd_list);

        // preserve culling mode
        cullMode = cmd_list.get_CullMode();
        isActive = true;
    }

    ~hud_transform_helper()
    {
        RImplementation.rmNormal(cmd_list);
#ifdef XR_RENDER_DG
        cmd_list.dg_hud = false; // net447
#endif

        // Restore projection
        cmd_list.set_xform_project(Pold);
        // restore culling mode
        cmd_list.set_CullMode(cullMode);
        isActive = false;
    }

    static bool active() { return isActive; } // net451

    static void apply_custom_state(CBackend& cmd_list)
    {
        if (!isActive || !RHost().HUDLeftHanded())
            return;

        // Change culling mode if HUD meshes were flipped
        if (cullMode != CULL_NONE)
        {
            cmd_list.set_CullMode(cullMode == CULL_CW ? CULL_CCW : CULL_CW);
        }
    }
};

u32 hud_transform_helper::cullMode = CULL_NONE;
bool hud_transform_helper::isActive = false;

template<class T>
void __fastcall render_item(u32 context_id, const T& item)
{
    auto& dsgraph = RImplementation.get_context(context_id);

    dxRender_Visual* V = item.second.pVisual;
    VERIFY(V && V->shader._get());
    dsgraph.cmd_list.set_Element(item.second.se);
    dsgraph.cmd_list.set_xform_world(item.second.Matrix);
#ifdef XR_RENDER_DG
    RImplementation.dg_object_prev(dsgraph.cmd_list, item.second.pVisual, item.second.pObject); // net441
#endif
    // net451: тело от первого лица (прозрачное - стекло противогаза и т. п.); худ - нет
    dsgraph.cmd_list.body_hide = dsgraph.o.phase == CRender::PHASE_NORMAL && item.second.pObject &&
        !hud_transform_helper::active() ? item.second.pObject->GetRenderData().first_person_body : u8(0);
    // net555: худ освещается как игрок. Свой объект худа (оружие в руках) не в списке видимых - его ROS не
    // обновляется: hemi 0,024 / солнце 0,15 застыли с момента появления (замер net554: днём и ночью одно и то же) -
    // спиной к солнцу и в тени худ почти чёрный. ROS игрока (ViewEntity) обновляется каждый кадр
    IRenderable* light_obj = item.second.pObject;
    if (hud_transform_helper::active())
        if (IRenderable* ve = RHost().ViewEntityRenderable(); ve && ve->renderable_ROS())
            light_obj = ve;
    RImplementation.apply_object(dsgraph.cmd_list, light_obj);
    // net554: разбор тёмного худа - чем он освещён (hemi, солнце, куб hemi объекта), раз в 3 с
    if (hud_transform_helper::active() && item.second.pObject)
    {
        static u32 s_hud_log = 0;
        const u32 now = RHost().Frame().dwTimeGlobal;
        if (now - s_hud_log > 3000)
        {
            s_hud_log = now;
            const auto& cl = dsgraph.cmd_list;
            const Fvector& pos = light_obj->GetRenderData().xform.c;
            DiagMsg("~ hud light: %p at (%.1f %.1f %.1f) hemi %.3f sun %.3f | cube +x %.2f +y %.2f +z %.2f -x %.2f -y %.2f -z %.2f",
                static_cast<const void*>(light_obj), pos.x, pos.y, pos.z, cl.o_hemi, cl.o_sun, cl.o_hemi_cube[0],
                cl.o_hemi_cube[1], cl.o_hemi_cube[2], cl.o_hemi_cube[3], cl.o_hemi_cube[4], cl.o_hemi_cube[5]);
        }
    }
    dsgraph.cmd_list.apply_lmaterial();
    hud_transform_helper::apply_custom_state(dsgraph.cmd_list);
    //--#SM+#-- Обновляем шейдерные данные модели [update shader values for this model]
    //RCache.hemi.c_update(V);
    // net66: LOD второго прохода должен совпадать с LOD первого. Ключ карты
    // (item.first) - это distSQ, квадрат расстояния до камеры, а calcLOD ждёт
    // ssa (площадь на экране); distSQ почти всегда больше единицы, и LOD здесь
    // выходил 1.0 - самая подробная прогрессивная сетка, тогда как G-буфер
    // рисовал ту же модель по ssa, то есть другим окном индексов
    // (FProgressive / CSkeletonX_PM выбирают nSWI.sw[lod_id]). Разная
    // триангуляция - разная глубина, и второй проход (самосвет, стекло, вода)
    // проигрывал бы тест глубины против G-буфера. ssa лежит в самом элементе.
    V->Render(dsgraph.cmd_list, calcLOD(item.second.ssa, V->vis.sphere.R), dsgraph.o.phase == CRender::PHASE_SMAP);
}

template<class T>
ICF void sort_front_to_back_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_left_right(context_id, render_item);
    vec.clear();
}

template<class T>
ICF void sort_back_to_front_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_right_left(context_id, render_item);
    vec.clear();
}

//////////////////////////////////////////////////////////////////////////
// HUD render
void R_dsgraph_structure::render_hud()
{
    XR_EXCLUSIVE(m_excl, "render context: render_hud"); // net770 (E5)
    ZoneScoped;
    PIX_EVENT_CTX(cmd_list, dsgraph_render_hud);
    RPHASE_CENSUS_DRAW("hud", cmd_list); // net335, net336: + вызовы

    if (!mapHUD.empty())
    {
        hud_transform_helper helper{ cmd_list };
        sort_front_to_back_render_and_clean(context_id, mapHUD);
    }

#if RENDER == R_R1
    if (RHost().HUD() && RHost().HUD()->RenderActiveItemUIQuery())
        render_hud_ui(); // hud ui
#endif
}

void R_dsgraph_structure::render_hud_ui()
{
    XR_EXCLUSIVE(m_excl, "render context: render_hud_ui"); // net770 (E5)
    ZoneScoped;
    IHUDRenderable* levelHud = RHost().HUD();
    VERIFY(levelHud && levelHud->RenderActiveItemUIQuery());

    PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_ui);
    RPHASE_CENSUS_DRAW("hud_ui", cmd_list); // net335, net336: + вызовы

    hud_transform_helper helper{ cmd_list };

#if RENDER != R_R1
    // Targets, use accumulator for temporary storage
    const ref_rt rt_null;
    cmd_list.set_RT(0, 1);
    cmd_list.set_RT(0, 2);
    auto zb = RImplementation.Target->rt_Base_Depth;

#if (RENDER == R_R3) || (RENDER == R_R4) || (RENDER==R_GL)
    if (RImplementation.o.msaa)
        zb = RImplementation.Target->rt_MSAADepth;
#endif
#ifdef XR_RENDER_DG
    if (RImplementation.dg_scaled())
        zb = RImplementation.Target->rt_MSAADepth; // net444: глубина сцены
#endif

    RImplementation.Target->u_setrt(cmd_list,
        RImplementation.o.albedo_wo ? RImplementation.Target->rt_Accumulator : RImplementation.Target->rt_Color,
        rt_null, rt_null, zb);
#endif // RENDER!=R_R1

    levelHud->RenderActiveItemUI();
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::render_sorted()
{
    XR_EXCLUSIVE(m_excl, "render context: render_sorted"); // net770 (E5)
    ZoneScoped;
    PIX_EVENT_CTX(cmd_list, dsgraph_render_sorted);
    RPHASE_CENSUS_DRAW("sorted", cmd_list); // net335, net336: + вызовы

    sort_back_to_front_render_and_clean(context_id, mapSorted);

    if (!mapHUDSorted.empty())
    {
        hud_transform_helper helper{ cmd_list };
        sort_back_to_front_render_and_clean(context_id, mapHUDSorted);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::render_emissive()
{
    XR_EXCLUSIVE(m_excl, "render context: render_emissive"); // net770 (E5)
#if RENDER != R_R1
    ZoneScoped;
    PIX_EVENT_CTX(cmd_list, dsgraph_render_emissive);
    RPHASE_CENSUS_DRAW("emissive", cmd_list); // net335, net336: + вызовы

    sort_front_to_back_render_and_clean(context_id, mapEmissive);

    if (!mapHUDEmissive.empty())
    {
        hud_transform_helper helper{ cmd_list };
        sort_front_to_back_render_and_clean(context_id, mapHUDEmissive);
    }
#endif
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::render_wmarks()
{
    XR_EXCLUSIVE(m_excl, "render context: render_wmarks"); // net770 (E5)
#if RENDER != R_R1
    ZoneScoped;
    PIX_EVENT(dsgraph_render_wmarks);
    RPHASE_CENSUS_DRAW("wmarks", cmd_list); // net335, net336: + вызовы

    sort_front_to_back_render_and_clean(context_id, mapWmark);
#endif
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::render_distort()
{
    XR_EXCLUSIVE(m_excl, "render context: render_distort"); // net770 (E5)
    ZoneScoped;
    PIX_EVENT(dsgraph_render_distort);
    RPHASE_CENSUS_DRAW("distort", cmd_list); // net335, net336: + вызовы

    sort_back_to_front_render_and_clean(context_id, mapDistort);
}

void R_dsgraph_structure::render_R1_box(IRender_Sector::sector_id_t sector_id, Fbox& BB, int sh)
{
    VERIFY(sector_id != IRender_Sector::INVALID_SECTOR_ID);
    auto* S = Sectors[sector_id];

    PIX_EVENT(dsgraph_render_R1_box);

    lstVisuals.clear();
    lstVisuals.push_back(((CSector*)S)->root());

    for (size_t test = 0; test < lstVisuals.size(); ++test)
    {
        dxRender_Visual* V = lstVisuals[test];

        // Visual is 100% visible - simply add it
        switch (V->Type)
        {
        case MT_HIERRARHY:
        {
            // Add all children
            FHierrarhyVisual* pV = (FHierrarhyVisual*)V;
            for (auto& i : pV->children)
            {
                dxRender_Visual* T = i;
                if (BB.intersect(T->vis.box))
                    lstVisuals.push_back(T);
            }
        }
        break;
        case MT_SKELETON_ANIM:
        case MT_SKELETON_RIGID:
        {
            // Add all children	(s)
            CKinematics* pV = (CKinematics*)V;
            pV->CalculateBones(TRUE);
            for (auto& i : pV->children)
            {
                dxRender_Visual* T = i;
                if (BB.intersect(T->vis.box))
                    lstVisuals.push_back(T);
            }
        }
        break;
        case MT_LOD:
        {
            FLOD* pV = (FLOD*)V;
            for (auto& i : pV->children)
            {
                dxRender_Visual* T = i;
                if (BB.intersect(T->vis.box))
                    lstVisuals.push_back(T);
            }
        }
        break;
        default:
        {
            // Renderable visual
            ShaderElement* E2 = V->shader->E[sh]._get();
            if (E2 && !(E2->flags.bDistort))
            {
                for (u32 pass = 0; pass < E2->passes.size(); pass++)
                {
                    cmd_list.set_Element(E2, pass);
                    V->Render(cmd_list, -1.f, o.phase == CRender::PHASE_SMAP);
                }
            }
        }
        break;
        }
    }
}
} // namespace xray::render::RENDER_NAMESPACE
