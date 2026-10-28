#include "stdafx.h"
#include <atomic>
#include "Layers/xrRender/RenderPhaseCensus.h" // net335

#include "Include/xrEngine/IRenderable.h"

#include "FBasicVisual.h"
#include "FVisual.h"
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_passes.h" // net891: gd3_buffers
#endif // net882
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

// net899 (GD5): корзины деревьев отбора на GPU - вид view (0 - G-буфер, 1..4 - каскады солнца). Общие константы
// дерева (ветер, волна, consts.z - множитель света) ставит FTreeVisual::Render дерева-образца после set_Pass
static void dg_render_gd5(CBackend& cmd_list, u32 view, bool shadow)
{
    RImplementation.Gd5Draw(cmd_list, view, shadow); // net906: общее с проходом 2 Hi-Z
}
[[maybe_unused]] static void dg_render_gd5_old(CBackend& cmd_list, u32 view, bool shadow)
{
    rhi::Buffer* args = nullptr;
    rhi::Buffer* counts = nullptr;
    u32 draws = 0, nb = 0;
    if (!dg::gd5_buffers(args, counts, draws, nb))
        return;
    SPass* cur = nullptr;
    const auto& B = RImplementation.gd5_buckets;
    u32 drawn = 0;
    for (u32 b = 0; b < u32(B.size()) && b < nb; ++b)
    {
        if (B[b].shadow != shadow || !B[b].cap)
            continue;
        if (B[b].pass != cur)
        {
            cur = B[b].pass;
            cmd_list.set_Pass(cur);
#ifdef USE_DX11
            cmd_list.LOD.set_LOD(1.f);
#endif
            static_cast<FTreeVisual*>(B[b].tree)->FTreeVisual::Render(cmd_list, 1.f, shadow);
        }
        cmd_list.set_Geometry(B[b].geom);
        cmd_list.RenderCountDG(args, view * draws + B[b].base, B[b].cap, counts, (view * nb + b) * 4);
        ++drawn;
    }
    if (frame_census::enabled())
        frame_census::add_count("trees", shadow ? "gd5_smap_buckets" : "gd5_buckets", drawn);
}
#endif


// net880 (GD0, gpu_driven_plan.md): что рисует основной проход и карты теней - вызовы, треугольники и время ЦП по виду
// видимого (статика уровня: normal / progressive / деревья / LOD / прочее; динамика). Семьи gd0 (G-буфер) и
// gd0_smap (тени). Только при -frame_diag
namespace
{
struct Gd0Acc
{
    u32 calls[7]{}, polys[7]{};
    u64 ns[7]{};
    u64 gd2[5]{}; // net884: GD2 по частям - проход (set_Pass), сбор, геометрия, состояние, вызов
    u32 gd2_passes{};
    u32 gd2_bpasses{}, gd2_bdraws{}; // net889: bindless-проходы программ и их вызовы
    u64 gd3_ns{}; // net891: рисование корзин отбора на GPU
    u32 gd3_buckets{};
};
enum : int { kGdNormal, kGdProgressive, kGdTree, kGdLod, kGdStaticOther, kGdDynamic, kGdCount };
int gd0_kind(const dxRender_Visual* v)
{
    switch (v->Type)
    {
    case MT_NORMAL: return kGdNormal;
    case MT_PROGRESSIVE: return kGdProgressive;
    case MT_TREE_ST:
    case MT_TREE_PM: return kGdTree;
    case MT_LOD: return kGdLod;
    default: return kGdStaticOther;
    }
}
void gd0_flush(const Gd0Acc& a, bool smap)
{
    static const char* const calls[2][6] = {
        {"normal_calls", "progressive_calls", "tree_calls", "lod_calls", "static_other_calls", "dynamic_calls"},
        {"normal_calls", "progressive_calls", "tree_calls", "lod_calls", "static_other_calls", "dynamic_calls"}};
    static const char* const polys[6] = {"normal_tris", "progressive_tris", "tree_tris", "lod_tris", "static_other_tris",
        "dynamic_tris"};
    static const char* const times[6] = {"normal", "progressive", "tree", "lod", "static_other", "dynamic"};
    const char* fam = smap ? "gd0_smap" : "gd0";
    for (int k = 0; k < kGdCount; ++k)
    {
        if (!a.calls[k] && !a.ns[k])
            continue;
        frame_census::add_count(fam, calls[smap][k], a.calls[k]);
        frame_census::add_count(fam, polys[k], a.polys[k]);
        frame_census::add_time(fam, times[k], a.ns[k]);
    }
    if (a.gd2_passes || a.gd2_bpasses || a.gd3_buckets) // net884, net889, net891
    {
        static const char* const parts[5] = {"pass", "collect", "geom", "apply", "submit"};
        for (int k = 0; k < 5; ++k)
            frame_census::add_time("gd2", parts[k], a.gd2[k]);
        frame_census::add_count("gd2", "passes", a.gd2_passes);
        frame_census::add_count("gd2", "bindless_passes", a.gd2_bpasses); // net889
        frame_census::add_count("gd2", "bindless_draws", a.gd2_bdraws);
        if (a.gd3_buckets) // net891
        {
            frame_census::add_time("gd2", "gpu_cull_draw", a.gd3_ns);
            frame_census::add_count("gd2", "gpu_cull_buckets", a.gd3_buckets);
        }
    }
}
} // namespace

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

    // net880 (GD0): разбор по видам - основной проход (приоритет 0) и карты теней
    const bool gd0 = frame_census::enabled() && _priority == 0 &&
        ((o.phase == CRender::PHASE_NORMAL && o.is_main_pass) || o.phase == CRender::PHASE_SMAP);
    Gd0Acc gd0_acc;
#ifdef XR_RENDER_DG
    // net882 (GD2): статика основного прохода - по геометрии (буфер вершин/индексов) одним multi-draw indirect;
    // шейдеры и состояние прохода - те же (вызовы статики уровня различаются только окном индексов)
    // net899: корзины GD3/GD5 (их статику обход уже пропустил) - и при разбивке по проходам (r__gpu_passes 1, СДК):
    // иначе статика и деревья пропадали. Разбивка остаётся только для старого пути
    const bool gd_main = ps_dg_gd > 0 && o.phase == CRender::PHASE_NORMAL && o.is_main_pass && _priority == 0;
    const bool gd2 = gd_main && !gpu_split;
    if (gd_main)
        RImplementation.GdMaterialsSync(); // net888 (GD2.3): виды текстур -> слоты bindless, раз в кадр
#endif
    const auto gd0_take = [&](int kind, u32 c0, u32 p0, u64 t0) {
        gd0_acc.calls[kind] += cmd_list.stat.render.calls - c0;
        gd0_acc.polys[kind] += cmd_list.stat.render.polys - p0;
        gd0_acc.ns[kind] += frame_census::now_ns() - t0;
    };
#ifdef XR_RENDER_DG
    // net882 (GD2): вызовы статики прохода (normal, progressive) - аргументы {индексов, 1, первый индекс, база вершин, 0}
    // по геометрии; одна геометрия - один multi-draw indirect. Порядок внутри геометрии - по SSA, как раньше
    const auto gd2_render = [&](mapNormalItems& items) -> bool {
        struct GdItem
        {
            SGeometry* geom;
            u32 args[5];
            u32 polys, verts;
        };
        static thread_local xr_vector<GdItem> batch;
        static thread_local xr_vector<u32> args;
        batch.clear();
        const u32 gc0 = cmd_list.stat.render.calls, gp0 = cmd_list.stat.render.polys;
        const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
        for (const auto& item : items)
        {
            const float LOD = calcLOD(item.ssa, item.pVisual->vis.sphere.R);
            Fvisual* fv = item.pVisual->Type == MT_NORMAL || item.pVisual->Type == MT_PROGRESSIVE ?
                dynamic_cast<Fvisual*>(item.pVisual) : nullptr;
            if (!fv) // не статика уровня - как раньше
            {
#ifdef USE_DX11
                cmd_list.LOD.set_LOD(LOD);
#endif
                item.pVisual->Render(cmd_list, LOD, false);
                continue;
            }
            GdItem g{};
            g.geom = fv->DrawArgs(LOD, g.args, g.polys, g.verts);
            if (g.geom && g.args[0])
                batch.push_back(g);
        }
        std::stable_sort(batch.begin(), batch.end(), [](const GdItem& a, const GdItem& b) { return a.geom < b.geom; });
        if (gd0)
        {
            gd0_acc.gd2[1] += frame_census::now_ns() - gt0;
            ++gd0_acc.gd2_passes;
        }
        for (size_t i = 0; i < batch.size();)
        {
            size_t j = i;
            u32 polys = 0, verts = 0;
            args.clear();
            for (; j < batch.size() && batch[j].geom == batch[i].geom; ++j)
            {
                args.insert(args.end(), batch[j].args, batch[j].args + 5);
                polys += batch[j].polys;
                verts += batch[j].verts;
            }
            const u64 tg = gd0 ? frame_census::now_ns() : 0;
            cmd_list.set_Geometry(batch[i].geom);
            if (gd0)
                gd0_acc.gd2[2] += frame_census::now_ns() - tg;
            if (!cmd_list.RenderMultiDG(args.data(), u32(j - i), polys, verts, gd0 ? gd0_acc.gd2 + 3 : nullptr))
                for (size_t k = i; k < j; ++k) // multi-draw нет (D3D11, тесселяция) - по одному
                {
                    const GdItem& g = batch[k];
                    cmd_list.Render(D3DPT_TRIANGLELIST, g.args[3], 0, g.verts, g.args[2], g.args[0] / 3);
                }
            cmd_list.stat.r.s_static.add(verts);
            i = j;
        }
        if (gd0)
            gd0_take(kGdNormal, gc0, gp0, gt0);
        return true;
    };
    // net889 (GD2.3): bindless - проходы статики с материалом собираются по программе (один bindless-проход на
    // программу), номер материала - в аргументе StartInstanceLocation; рисуются после всех проходов приоритета
    struct GdBItem
    {
        SPass* bp;
        SGeometry* geom;
        u32 args[5];
        u32 polys, verts;
    };
    static thread_local xr_vector<GdBItem> gd_bitems;
    gd_bitems.clear();
    const bool gd3b = gd2 && ps_dg_gd >= 2;
    const auto gd3_collect = [&](mapNormalItems& items, u32 material, SPass* bp) -> bool {
        for (const auto& item : items)
            if ((item.pVisual->Type != MT_NORMAL && item.pVisual->Type != MT_PROGRESSIVE) ||
                !dynamic_cast<Fvisual*>(item.pVisual))
                return false;
        const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
        for (const auto& item : items)
        {
            GdBItem g{bp};
            g.geom = static_cast<Fvisual*>(item.pVisual)->DrawArgs(calcLOD(item.ssa, item.pVisual->vis.sphere.R), g.args,
                g.polys, g.verts);
            if (!g.geom || !g.args[0])
                continue;
            g.args[4] = material;
            gd_bitems.push_back(g);
        }
        if (gd0)
            gd0_acc.gd2[1] += frame_census::now_ns() - gt0;
        return true;
    };
#endif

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
#ifdef XR_RENDER_DG
                {
                    u32 bmat = 0;
                    SPass* bpass = nullptr;
                    if (gd3b && !it->second.empty() && !dg_is_tree(it->second.front().pVisual) &&
                        RImplementation.GdBindless(it->first, bmat, bpass) && gd3_collect(it->second, bmat, bpass))
                    {
                        it->second.clear();
                        continue; // net889: нарисуется bindless-проходом программы
                    }
                }
#endif
                const u64 tp = gd0 ? frame_census::now_ns() : 0; // net884
                cmd_list.set_Pass(it->first);
                cmd_list.apply_lmaterial();
                if (gd0)
                    gd0_acc.gd2[0] += frame_census::now_ns() - tp;

                mapNormalItems& items = it->second;
                items.ssa = 0;

                std::sort(items.begin(), items.end(), cmp_ssa<_NormalItem>);
#ifdef XR_RENDER_DG
                if (gd2 && !items.empty() && !dg_is_tree(items.front().pVisual) && gd2_render(items))
                {
                }
                else if (ps_dg_tree_inst && !items.empty() && dg_is_tree(items.front().pVisual))
                {
                    const u32 gc0 = cmd_list.stat.render.calls, gp0 = cmd_list.stat.render.polys;
                    const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
                    dg_render_trees(cmd_list, items, o.phase == CRender::PHASE_SMAP); // net471
                    if (gd0)
                        gd0_take(kGdTree, gc0, gp0, gt0);
                }
                else
#endif
                for (const auto& item : items)
                {
                    const u32 gc0 = cmd_list.stat.render.calls, gp0 = cmd_list.stat.render.polys; // net880
                    const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
                    const float LOD = calcLOD(item.ssa, item.pVisual->vis.sphere.R);
#ifdef USE_DX11
                    cmd_list.LOD.set_LOD(LOD);
#endif
                    // --#SM+#-- Обновляем шейдерные данные модели [update shader values for this model]
                    // RCache.hemi.c_update(item.pVisual);

                    item.pVisual->Render(cmd_list, LOD, o.phase == CRender::PHASE_SMAP);
                    if (gd0)
                        gd0_take(gd0_kind(item.pVisual), gc0, gp0, gt0);
                }
                items.clear();
                if (gpu_split)
                    RImplementation.MarkerEnd();
            }
            nrmPasses.clear();
            map.clear();
        }
#ifdef XR_RENDER_DG
        if (!gd_bitems.empty()) // net889 (GD2.3): bindless-проходы программ
        {
            const u32 gc0 = cmd_list.stat.render.calls, gp0 = cmd_list.stat.render.polys;
            const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
            std::stable_sort(gd_bitems.begin(), gd_bitems.end(), [](const GdBItem& a, const GdBItem& b) {
                return a.bp != b.bp ? a.bp < b.bp : a.geom < b.geom;
            });
            static thread_local xr_vector<u32> bargs;
            SPass* cur = nullptr;
            for (size_t i = 0; i < gd_bitems.size();)
            {
                if (gd_bitems[i].bp != cur)
                {
                    cur = gd_bitems[i].bp;
                    const u64 tp = gd0 ? frame_census::now_ns() : 0;
                    cmd_list.set_Pass(cur);
                    if (gd0)
                    {
                        gd0_acc.gd2[0] += frame_census::now_ns() - tp;
                        ++gd0_acc.gd2_bpasses;
                    }
                }
                size_t j = i;
                u32 polys = 0, verts = 0;
                bargs.clear();
                for (; j < gd_bitems.size() && gd_bitems[j].bp == cur && gd_bitems[j].geom == gd_bitems[i].geom; ++j)
                {
                    bargs.insert(bargs.end(), gd_bitems[j].args, gd_bitems[j].args + 5);
                    polys += gd_bitems[j].polys;
                    verts += gd_bitems[j].verts;
                }
                const u64 tg = gd0 ? frame_census::now_ns() : 0;
                cmd_list.set_Geometry(gd_bitems[i].geom);
                if (gd0)
                    gd0_acc.gd2[2] += frame_census::now_ns() - tg;
                cmd_list.RenderMultiDG(bargs.data(), u32(j - i), polys, verts, gd0 ? gd0_acc.gd2 + 3 : nullptr);
                cmd_list.stat.r.s_static.add(verts);
                if (gd0)
                    gd0_acc.gd2_bdraws += u32(j - i);
                i = j;
            }
            gd_bitems.clear();
            if (gd0)
                gd0_take(kGdNormal, gc0, gp0, gt0);
        }
#endif
#ifdef XR_RENDER_DG
        // net891 (GD3): корзины отбора на GPU - раз в кадр (аргументы и счётчики записал cs_gd3_cull в rp_gbuffer)
        if (gd_main && RImplementation.gd3_on() && RImplementation.gd3_frame != RHost().Frame().dwFrame)
        {
            RImplementation.gd3_frame = RHost().Frame().dwFrame;
            RImplementation.HorizonDraw(cmd_list); // net954 (FP6.2): дальний террейн - раз в кадр, с корзинами GD3
            rhi::Buffer* gargs = nullptr;
            rhi::Buffer* gcounts = nullptr;
            if (dg::gd3_buffers(gargs, gcounts))
            {
                const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
                const auto& buckets = RImplementation.gd3_buckets;
                RImplementation.Gd3Draw(cmd_list, 0); // net904: область 0 - проход 1 (область 1 - после Hi-Z, rp_gbuffer)
                if (gd0)
                {
                    gd0_acc.gd3_ns += frame_census::now_ns() - gt0;
                    gd0_acc.gd3_buckets += u32(buckets.size());
                }
            }
        }
#endif
#ifdef XR_RENDER_DG
        // net899 (GD5): деревья G-буфера - раз в кадр, как корзины GD3
        if (gd_main && RImplementation.gd5_main_on() && RImplementation.gd5_frame != RHost().Frame().dwFrame)
        {
            RImplementation.gd5_frame = RHost().Frame().dwFrame;
            const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
            dg_render_gd5(cmd_list, 0, false);
            RImplementation.Fp4Draw(cmd_list); // net942 (FP4.2): импосторы дальних групп
            if (gd0)
                gd0_acc.gd3_ns += frame_census::now_ns() - gt0;
        }
        // net899 (GD5): деревья каскада солнца
        if (o.phase == CRender::PHASE_SMAP && _priority == 0 && o.gd4_cascade >= 0 && RImplementation.gd5_sun_on())
        {
            dg_render_gd5(cmd_list, 1 + u32(o.gd4_cascade), true);
            RImplementation.Fp4Draw(cmd_list, 1 + u32(o.gd4_cascade)); // net944 (FP4.3): тени дальних групп
        }
        // net896 (GD4): каскад солнца - корзины отбора на GPU (аргументы и счётчики - область каскада)
        if (o.phase == CRender::PHASE_SMAP && _priority == 0 && o.gd4_cascade >= 0 && RImplementation.gd4_on())
        {
            rhi::Buffer* sargs = nullptr;
            rhi::Buffer* scounts = nullptr;
            u32 sdraws = 0, sbuckets = 0;
            if (dg::gd4_buffers(sargs, scounts, sdraws, sbuckets))
            {
                const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
                const u32 c = u32(o.gd4_cascade);
                SPass* cur = nullptr;
                const auto& buckets = RImplementation.gd4_buckets;
                for (u32 b = 0; b < u32(buckets.size()) && b < sbuckets; ++b)
                {
                    if (buckets[b].pass != cur)
                    {
                        cur = buckets[b].pass;
                        cmd_list.set_Pass(cur);
                    }
                    cmd_list.set_Geometry(buckets[b].geom);
                    cmd_list.RenderCountDG(sargs, c * sdraws + buckets[b].base, buckets[b].cap, scounts, (c * sbuckets + b) * 4);
                }
                if (gd0)
                {
                    gd0_acc.gd3_ns += frame_census::now_ns() - gt0;
                    gd0_acc.gd3_buckets += u32(buckets.size());
                }
            }
        }
#endif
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
                    const u32 gc0 = cmd_list.stat.render.calls, gp0 = cmd_list.stat.render.polys; // net880
                    const u64 gt0 = gd0 ? frame_census::now_ns() : 0;
                    cmd_list.set_xform_world(item.Matrix);
#ifdef XR_RENDER_DG
                    RImplementation.dg_object_prev(cmd_list, item.pVisual, item.pObject); // net441
#endif
                    // net451: тело от первого лица - в основном проходе голова и руки свёрнуты (CSkeletonX)
                    cmd_list.body_hide = o.phase == CRender::PHASE_NORMAL && item.pObject ?
                        item.pObject->GetRenderData().first_person_body : u8(0);
                    cmd_list.body_hide_owner = cmd_list.body_hide ?
                        (const dxRender_Visual*)item.pObject->GetRenderData().visual : nullptr; // net917
                    RImplementation.apply_object(cmd_list, item.pObject);
                    cmd_list.apply_lmaterial();

                    const float LOD = calcLOD(item.ssa, item.pVisual->vis.sphere.R);
#ifdef USE_DX11
                    cmd_list.LOD.set_LOD(LOD);
#endif
                    // --#SM+#-- Обновляем шейдерные данные модели [update shader values for this model]
                    // RCache.hemi.c_update(item.pVisual);

                    item.pVisual->Render(cmd_list, LOD, o.phase == CRender::PHASE_SMAP);
                    if (gd0)
                        gd0_take(kGdDynamic, gc0, gp0, gt0);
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
    if (gd0)
        gd0_flush(gd0_acc, o.phase == CRender::PHASE_SMAP); // net880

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
    dsgraph.cmd_list.body_hide_owner = dsgraph.cmd_list.body_hide ?
        (const dxRender_Visual*)item.second.pObject->GetRenderData().visual : nullptr; // net917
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
#ifdef XR_RENDER_DG
    if (item.second.se && item.second.se->flags.bDgGlass) // net1065: разбор - дошёл ли прозрачный проход стеклоблока до отрисовки
    {
        static std::atomic<int> s_gb_draw{ 0 };
        if (s_gb_draw.fetch_add(1) < 4)
            Msg("* dg: glassblock draw: visual %p, passes %u, phase %d, rt %p", static_cast<void*>(V),
                u32(item.second.se->passes.size()), int(dsgraph.o.phase), (void*)nullptr);
    }
#endif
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
