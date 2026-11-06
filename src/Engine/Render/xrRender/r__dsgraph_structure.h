#pragma once

#include "r__sector.h"
#include <atomic> // net460
#include "Core/xrCore/Threading/Guards.h" // net770 (E5)

#include "Engine/Render/xrRender/logic/SceneSplit.h" // net420: доля подпространства (xrTests)

namespace xray::render::RENDER_NAMESPACE
{
// feedback	for receiving visuals
class R_feedback
{
public:
    virtual void rfeedback_static(dxRender_Visual* V) = 0;
};

// net680: замер определения сектора камеры (r__sector_detect.cpp)
struct SectorDetectInfo
{
    int id_portal{-1}, id_geom{-1};
    float range_portal{}, range_geom{}, dir_y{};
    bool by_portal{};
};
extern SectorDetectInfo g_sector_detect;

struct R_dsgraph_structure
{
    static constexpr auto INVALID_CONTEXT_ID = static_cast<u32>(-1);
#if RENDER == R_R1
    static constexpr auto IMM_CTX_ID = 0; // TODO: to remove this ugly #ifdef we need to introduce per-render configuration
#else
    static constexpr auto IMM_CTX_ID = R__NUM_PARALLEL_CONTEXTS; // the next after pooled
#endif

    R_feedback* val_feedback{}; // feedback for geometry being rendered
    u32 val_feedback_breakp{}; // breakpoint
    xr_vector<Fbox3>* val_recorder; // coarse structure recorder
    u32 marker{};
    u32 context_id{ INVALID_CONTEXT_ID };
    // net460: разбор вылета в insert_static (порча кучи mimalloc): сборка контекста идёт - 1; второй поток в той же
    // сборке или reset() посреди неё - сообщение в лог (контекст, фаза)
    std::atomic<int> dbg_building{ 0 };

    struct options_t
    {
        u32 phase{};
        u32 portal_traverse_flags{};
        u32 spatial_traverse_flags{};
        u32 spatial_types{ STYPE_RENDERABLE };
        float query_box_side{ EPS_L * 20.0f };
        Fvector view_pos{};
        Fmatrix xform{};
        CFrustum view_frustum{};
        IRender_Sector::sector_id_t sector_id;
        bool pmask[2];
        bool pmask_wmark;
        bool use_hom{ false };
        bool precise_portals{ false };
        bool is_main_pass{ false };
        bool mt_calculate{ false };
        // net339: доля подпространства - в карты попадают только видимые, у которых
        // hash(адрес) % split_count == split_index (дальний каскад солнца по частям за N кадров)
        u32 split_count{ 1 };
        u32 split_index{ 0 };
        // net379 (B3.2): статика - по прокси level.b3 (каскады солнца, r2_sun_proxy)
        bool proxy_geo{ false };
        // net456: без обхода порталов - статика всех секторов и динамика по одной пирамиде o.view_frustum
        // (каскады солнца: солнцу стены не преграда, ортопирамида и так режет всё)
        bool no_portals{ false };
        // net896 (GD4): каскад солнца, чью статику рисует отбор на GPU (-1 - не каскад солнца)
        int gd4_cascade{ -1 };
        // net617: карта дождя DG - статика без элемента теней, но с прозрачным сортируемым (вода, стёкла) рисуется этим
        // элементом глубины: вода - крыша для дна (лужи не ложатся под воду), стекло - для дождя преграда
        ShaderElement* sorted_smap{ nullptr };
        u32 sorted_smap_count{}; // net620: разбор
        bool sorted_smap_log{}; // net621: разбор - в лог каждую
    } o;

    // net339: видимое - из чужой доли. Адрес видимого постоянен, пока объект жив, поэтому
    // за N кадров с split_index 0..N-1 каждое попадает ровно в одну долю
    // net420: решение - logic/SceneSplit.h (проверяется в xrTests)
    bool split_skip(const void* visual) const
    {
        return logic::split_skip(visual, o.split_count, o.split_index);
    }

    // Dynamic scene graph
    // R_dsgraph::mapNormal_T										mapNormal	[2]		;	// 2==(priority/2)
    R_dsgraph::mapNormalPasses_T mapNormalPasses[2]; // 2==(priority/2)
    // R_dsgraph::mapMatrix_T										mapMatrix	[2]		;
    R_dsgraph::mapMatrixPasses_T mapMatrixPasses[2];
    R_dsgraph::mapSorted_T mapSorted;
    R_dsgraph::mapHUD_T mapHUD;
    R_dsgraph::mapLOD_T mapLOD;
    R_dsgraph::mapSorted_T mapDistort;
    R_dsgraph::mapHUD_T    mapHUDSorted;

#if RENDER != R_R1
    R_dsgraph::mapSorted_T mapWmark; // sorted
    R_dsgraph::mapSorted_T mapEmissive;
    R_dsgraph::mapSorted_T mapHUDEmissive;
#endif

    xr_vector<CSector*> Sectors;
    xr_vector<CPortal*> Portals;
    CPortalTraverser PortalTraverser;
    xrXRC Sectors_xrc;

    // Runtime structures
    xr_vector<R_dsgraph::mapNormal_T::value_type*> nrmPasses;
    xr_vector<R_dsgraph::mapMatrix_T::value_type*> matPasses;
    xr_vector<R_dsgraph::_LodItem> lstLODs;
    xr_vector<int> lstLODgroups;
    xr_vector<ISpatial*> lstRenderables;
    xr_vector<ISpatial*> lstSpatial;
    xr_vector<dxRender_Visual*> lstVisuals;

    CBackend cmd_list{};

    // net770 (E5): построение и рисование контекста - одним потоком за раз; второй поток в контексте (каскады солнца
    // на общем контексте, net763) - FATAL с обоими потоками, а не порча списков проходов (Debug/Mixed)
    Threading::ExclusiveGuard m_excl;

    u32 counter_S{};
    u32 counter_D{};

    void set_Feedback(R_feedback* V, u32 id)
    {
        val_feedback_breakp = id;
        val_feedback = V;
    }
    void set_Recorder(xr_vector<Fbox3>* dest)
    {
        val_recorder = dest;
        if (dest)
            dest->clear();
    }
    void get_Counters(u32& s, u32& d)
    {
        s = counter_S;
        d = counter_D;
    }
    void clear_Counters() { counter_S = counter_D = 0; }

    R_dsgraph_structure() : Sectors_xrc("dsgraph")
    {
        r_pmask(true, true);
    };

    void reset()
    {
        if (dbg_building.load() != 0) // net460
            Msg("! render: context %u reset while it is being built (phase %u)", context_id, o.phase);
        //marker = 0;
        context_id = INVALID_CONTEXT_ID;

        o.query_box_side = EPS_L * 20;
        o.use_hom = false;
        o.precise_portals = false;
        o.is_main_pass = false;
        o.spatial_traverse_flags = 0;
        o.portal_traverse_flags = 0;
        o.spatial_types = STYPE_RENDERABLE;
        o.split_count = 1;
        o.split_index = 0;
        o.proxy_geo = false; // net379
        o.no_portals = false; // net456
        o.gd4_cascade = -1; // net896
        o.sorted_smap = nullptr; // net617
        o.sorted_smap_count = 0; // net620
        o.sorted_smap_log = false; // net621

        val_recorder = nullptr;
        val_feedback = nullptr;

        nrmPasses.clear();
        matPasses.clear();

        lstLODs.clear();
        lstLODgroups.clear();
        lstRenderables.clear();
        lstSpatial.clear();
        lstVisuals.clear();

        for (int i = 0; i < SHADER_PASSES_MAX; ++i)
        {
            mapNormalPasses[0][i].destroy();
            mapNormalPasses[1][i].destroy();
            mapMatrixPasses[0][i].destroy();
            mapMatrixPasses[1][i].destroy();
        }
        mapSorted.destroy();
        mapHUD.destroy();
        mapLOD.destroy();
        mapDistort.destroy();
        mapHUDSorted.destroy();

#if RENDER != R_R1
        mapWmark.destroy();
        mapEmissive.destroy();
        mapHUDEmissive.destroy();
#endif
        cmd_list.Invalidate();
    }

    void r_pmask(bool _1, bool _2, bool _wm = false)
    {
        o.pmask[0] = _1;
        o.pmask[1] = _2;
        o.pmask_wmark = _wm;
    }

    void load(const xr_vector<CSector::level_sector_data_t> &sectors, const xr_vector<CPortal::level_portal_data_t> &portals);
    void unload();

    ICF IRender_Portal* get_portal(size_t id) const
    {
        VERIFY(id < Portals.size());
        return Portals[id];
    }
    ICF IRender_Sector* get_sector(size_t id) const
    {
        VERIFY(id < Sectors.size());
        return Sectors[id];
    }
    IRender_Sector::sector_id_t detect_sector(const Fvector& P);
    IRender_Sector::sector_id_t detect_sector(const Fvector& P, Fvector& D);

    void add_static(dxRender_Visual* pVisual, const CFrustum& view, u32 planes);
    void add_leafs_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform); // if detected node's full visibility
    void add_leafs_static(dxRender_Visual* pVisual); // if detected node's full visibility

    void insert_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform, Fvector& Center);
    void insert_static(dxRender_Visual* pVisual);

    // render primitives
    void render_graph(u32 _priority);
    void render_hud();
    void render_hud_ui();
    void render_lods(bool _setup_zb, bool _clear);
    void render_sorted();
    void render_emissive();
    void render_wmarks();
    void render_distort();
    void render_R1_box(IRender_Sector::sector_id_t sector_id, Fbox& _bb, int _element);

    void build_subspace();
};
} // namespace xray::render::RENDER_NAMESPACE
