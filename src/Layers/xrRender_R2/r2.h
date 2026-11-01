#pragma once

#include "Layers/xrRender/D3DXRenderBase.h"
#include "Layers/xrRender/r__occlusion.h"
#include "Layers/xrRender/r__sync_point.h"

#include "Layers/xrRender/PSLibrary.h"

#include "r2_types.h"

#include "Layers/xrRender/HOM.h"
#include "Layers/xrRender/DetailManager.h"
#include "Layers/xrRender/ModelPool.h"
#include "Layers/xrRender/WallmarksEngine.h"

#include "SMAP_Allocator.h"

#include <mutex> // net441: прошлые матрицы объектов (CRender::dg_object_prev)
#include "Layers/xrRender/Light_DB.h"
#include "Layers/xrRender/Light_Render_Direct.h"
#include "Layers/xrRender/LightTrack.h"
#include "Layers/xrRender/r_sun_cascades.h"

#include "Include/xrEngine/IRenderable.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "Layers/xrRender/RenderPhaseCensus.h" // net335: ожидание задач отсечения по фазам
#include "Layers/xrRender/logic/SunFarCache.h" // net420: решение кэша дальнего каскада (xrTests)
#include "xrCore/FMesh.hpp"
#include "Common/VgFormat.hpp" // net1085 (VG2a)
#include "Common/B3Format.hpp"
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_passes.h" // net896: dg::Gd4Frame
#endif

namespace xray::render::RENDER_NAMESPACE
{
class CRenderTarget;
class dxRender_Visual;

// TODO: move it into separate file.
struct i_render_phase
{
    explicit i_render_phase(const xr_string& name_in)
        : name(name_in)
    {
        o.active = false;
        o.mt_calc_enabled = false;
        o.mt_draw_enabled = false;
    }

    virtual ~i_render_phase() = default;

    ICF void run()
    {
        if (!o.active)
            return;

        main_task = &TaskScheduler->CreateTask([this]
        {
            calculate();

            if (o.mt_draw_enabled)
            {
                draw_task = &TaskScheduler->AddTask(*main_task, [this]
                {
                    render();
                });
            }
        });

        if (o.mt_calc_enabled)
        {
            TaskScheduler->PushTask(*main_task);
        }
        else
        {
            TaskScheduler->RunTask(*main_task);
        }
    }

    ICF void sync()
    {
        if (main_task)
        {
            RPHASE_CENSUS("task_wait"); // net335: главный поток ждёт отсечение на воркерах
            TaskScheduler->Wait(*main_task);
        }
        main_task = nullptr;

        if (o.mt_draw_enabled && draw_task)
        {
            // draw task should be finished as sub task of main
            VERIFY(draw_task->IsFinished());
            draw_task = nullptr;
        }
        else
        {
            render();
        }

        flush();

        o.active = false;
    }

    virtual void init() = 0;
    virtual void calculate() = 0;
    virtual void render() = 0;
    virtual void flush() {}

    struct options_t
    {
        u32 active : 1;
        u32 mt_calc_enabled : 1;
        u32 mt_draw_enabled : 1;
    } o;
    Task* main_task{ nullptr };
    Task* draw_task{ nullptr };
    xr_string name{ "<UNKNOWN>" };
};

struct render_main : public i_render_phase
{
    render_main() : i_render_phase("main_render") {}

    void init() override;
    void calculate() override;
    void render() override;
};

#ifdef XR_RENDER_DG
extern float g_dg_wet, g_dg_puddle, g_dg_rain_now; // net614: r3_R_rain.cpp
extern float g_dg_dew, g_dg_frost, g_dg_dew_base; // net640: роса (0..1), иней (0..1), низ слоя тумана (м)
extern float g_dg_mist; // net643: дымка над водой - сила по условиям (0..1, сглажена)
extern Fmatrix g_dg_rain_proj; // net624: мир -> карта дождя (r3_rendertarget_draw_rain.cpp)
extern bool g_dg_rain_valid;
// net1038: мир по времени суток и погоде - веса слотов кадра (день, рассвет, закат, ночь по высоте солнца;
// пасмурно, дождь, туман, гроза по погоде) и итоговый множитель параметра (p - слот 0, шаг stride)
void dg_world_weights(float time_w[4], float event_w[4]);
float dg_world_mult(const float* p, int stride);
#endif

struct render_rain : public i_render_phase
{
    render_rain() : i_render_phase("rain_render") {}

    void init() override;
    void calculate() override;
    void render() override;
    void flush() override;

    light RainLight;
    u32 context_id{ R_dsgraph_structure::INVALID_CONTEXT_ID };
    float rain_factor{ 0.0f };
#ifdef XR_RENDER_DG
    ref_shader dg_sorted_smap; // net617: элемент глубины для воды и стёкол в карте дождя (освобождается в level_Unload)
#endif
};

// Почему солнце выключено или включено - одной строкой и только на изменение.
//
// После смены рендера сцена теряет прямой солнечный свет: небо, туман и рассеянный
// свет на месте, теней нет, всё выглядит так, будто мир целиком в тени. Отсюда до
// причины три развилки, и все три - обычные значения, которые дешевле напечатать,
// чем угадывать (правило 6):
//   R2FLAG_SUN  - консольный флаг мог не пережить перерегистрацию команд;
//   sunstatic   - режим рендера мог включить статическое солнце (его ставит r2a);
//   color       - светобаза берёт цвет из окружения, и ноль здесь гасит солнце.
// Плюс номера контекстов: alloc_context() при исчерпании отдаёт INVALID_CONTEXT_ID,
// а проверка на него - VERIFY, которого в релизе нет.
//
// Каскады бывают старые и новые (o.oldshadowcascades зависит от набора шейдеров,
// то есть от режима), поэтому зовут её обе фазы - иначе прибор мог бы оказаться в
// той, которая на этом режиме не работает.
void report_sun_state(pcstr who, bool active, const Fcolor& sun_color, const u32* contexts, u32 context_count);

struct render_sun : public i_render_phase
{
    render_sun() : i_render_phase("sun_render") {}

    void init() override;
    void calculate() override;
    void render() override;
    void flush() override;

    void accumulate_cascade(u32 cascade_ind);

    sun::cascade m_sun_cascades[R__NUM_SUN_CASCADES];
    light* sun{ nullptr };
    bool need_to_render_sunshafts{ false };
    bool last_cascade_chain_mode{ false };

    u32 contexts_ids[R__NUM_SUN_CASCADES];
    const void* m_cache_smap{}; // net453: цель карт солнца, под которую набран кэш каскадов
#ifdef XR_RENDER_DG
    dg::Gd4Frame gd4_frame{}; // net896 (GD4): пирамиды каскадов этого кадра (calculate) - отбор на GPU
    bool gd4_pending{}; // отбор этого кадра ещё не запущен
    void gd4_dispatch(); // главный поток
#endif
};

struct render_sun_old : public i_render_phase
{
    render_sun_old() : i_render_phase("sun_render_old") {}

    void init() override;
    void calculate() override {}
    void render() override;
    void flush() override;

    void render_sun();
    void render_sun_near();
    void render_sun_filtered() const;

    // net348: запись и накопление разделены. record() - отсечение и карты ближнего и дальнего
    // каскадов в отложенный контекст (context_id); при r2_sun_old_mt 1 и r2_mt_render 1 её
    // запускает start_async() из rp_sync задачей на воркере, и она идёт параллельно с G-буфером.
    // accumulate() - на основном потоке, в rp_sun: трава в карту ближнего (DetailManager не
    // потокобезопасен), накопление света каскадов (динамический буфер вершин и цели - общие),
    // фильтр; flush() отдаёт список команд.
    void start_async();
    void record();
    void accumulate();
    void accumulate_near(R_dsgraph_structure& dsgraph);
    void accumulate_far(R_dsgraph_structure& dsgraph);
    Task* record_task{};
    bool near_rendered{}; // карта ближнего каскада в этом кадре очищена и нарисована

    // net337 (doc/render_plan.md, B3): кэш дальнего каскада. Карта дальнего каскада (слой
    // SE_SUN_FAR массива rt_smap_depth, кроме него туда никто не пишет) и её матрица
    // (sun->X.D[SE_SUN_FAR].combine - из мира в карту) переживают кадр; при r2_sun_far_interval
    // N > 1 карта перерисовывается раз в N кадров, в остальных - только накопление по прошлой.
    // Сброс: камера сдвинулась/повернулась больше порога, сменились солнце, FOV, дальность,
    // флаги теней, цель карты; в прошлом кадре солнца не было (молнии, ночь).
    //
    // net339: пики. Промах кэша рисовал всю карту в одном кадре (2,7-3,0 мс против ~0 в
    // остальных). При r2_sun_far_split 1 новая карта строится по частям во втором слое
    // (SE_SUN_MIDDLE - в старых каскадах свободен): кадр 0 цикла - отсечение, запись всех
    // отбрасывателей и матрица, кадры 0..N-1 - каждый рисует свою долю видимых
    // (R_dsgraph_structure::split_skip); после N-го кадра слои меняются местами. Всю карту
    // сразу рисует только сброс (камера, солнце, состояние, пропуск кадра).
    // net420: состояние и решение - logic/SunFarCache.h (проверяются в xrTests)
    using far_state_t = logic::FarState<Fvector>;
    void far_state_capture(far_state_t& s) const;
    static logic::FarCacheParams far_params();
    float far_cover_extent(const Fmatrix& combine) const; // net341: > 1 - край вида за картой
    pcstr far_state_miss(const far_state_t& was, const far_state_t& now) const; // nullptr - годится
    pcstr far_cache_miss(u32 frame, const far_state_t& now, bool split);
    void far_cull_volume(CFrustum& frustum, Fvector3& cop, Fmatrix& xform) const;
    void far_build(R_dsgraph_structure& dsgraph, const CFrustum& frustum, const Fvector3& cop, const Fmatrix& xform,
        bool record, u32 split_count, u32 split_index);
    void far_matrix(const Fmatrix& cull_xform, Fmatrix& combine); // по s_casters и приёмникам; списки очищает
    enum class far_draw_mode { full, first, next };
    void far_draw(R_dsgraph_structure& dsgraph, u32 slice, far_draw_mode mode, const Fmatrix& combine, BOOL& transluent);
    void far_render_full(R_dsgraph_structure& dsgraph, u32 frame, const far_state_t& now);
    void far_cycle_step(R_dsgraph_structure& dsgraph, u32 frame, const far_state_t& now, u32 count);
    struct far_cache_t
    {
        bool valid{};
        u32 rendered_frame{}; // кадр, когда карта нарисована
        u32 last_frame{}; // последний кадр с солнцем
        u32 slice{ SE_SUN_FAR }; // net339: слой rt_smap_depth, из которого читает накопление
        far_state_t state{}; // камера и прочее, для которых строилась карта
    } far_cache;
    struct far_cycle_t // net339: карта, которая строится по частям
    {
        bool active{};
        u32 phase{}, count{};
        u32 slice{};
        u32 started_frame{};
        far_state_t state{};
        CFrustum frustum{};
        Fvector3 cop{};
        Fmatrix xform{}, combine{};
        BOOL transluent{};
    } far_cycle;

    xr_vector<sun::cascade> m_sun_cascades;
    xr_vector<Fbox> s_casters;
    light* sun{ nullptr };
    u32 context_id{ R_dsgraph_structure::INVALID_CONTEXT_ID };

    // Замер: чистый r3 рисует солнце, r3 после свопа - нет, при том что фаза
    // включена и карта теней наполняется. Значит теряется не свет, а его
    // геометрия: матрица каскада строится из грубых коробок приёмников и
    // отбрасывателей, и пустой список даёт невалидную матрицу молча.
    u32 dbg_receivers{ 0 };
    u32 dbg_casters{ 0 };
};
//----

// definition
class CRender final : public D3DXRenderBase
{
public:
    enum
    {
        PHASE_NORMAL = 0, // E[0]
        PHASE_SMAP = 1, // E[1]
    };

    enum
    {
        MSAA_ATEST_NONE = 0x0, //	Hi bit - DX10.1 mode
        MSAA_ATEST_DX10_0_ATOC = 0x1, //	Lo bit - ATOC mode
        MSAA_ATEST_DX10_1_NATIVE = 0x2,
        MSAA_ATEST_DX10_1_ATOC = 0x3,
    };

    enum
    {
        MMSM_OFF = 0,
        MMSM_ON,
        MMSM_AUTO,
        MMSM_AUTODETECT
    };

public:
    struct _options
    {
        u32 bug : 1;

        u32 ssao_blur_on : 1;
        u32 ssao_opt_data : 1;
        u32 ssao_half_data : 1;
        u32 ssao_hbao : 1;
        u32 ssao_hdao : 1;
        u32 ssao_ultra : 1;
        u32 hbao_vectorized : 1;
        u32 dg_gtao : 2; // net448 (DG): 1 - GTAO на Diligent (rt_ssao_temp), 2 - то же с показом AO; иначе 0
        u32 dg_gbuffer : 1; // net467 (DG): G-буфер 2 - rt_Position R32F (z), rt_Normal RGBA16 (октаэдр, hemi/материал)

        u32 rain_smapsize : 16;
        u32 smapsize : 16;
        u32 depth16 : 1;
        u32 mrt : 1;
        u32 mrtmixdepth : 1;
        u32 fp16_filter : 1;
        u32 fp16_blend : 1;
        u32 albedo_wo : 1; // work-around albedo on less capable HW
        u32 HW_smap : 1;
        u32 HW_smap_PCF : 1;
        u32 HW_smap_FETCH4 : 1;

        u32 HW_smap_FORMAT : 32;

        u32 nvstencil : 1;
        u32 nvdbt : 1;

        u32 nullrt : 1;
        u32 ffp : 1; // don't use shaders, only fixed-function pipeline or software processing

        u32 distortion : 1;
        u32 distortion_enabled : 1;
        u32 mblur : 1;

        u32 sunfilter : 1;
        u32 sunstatic : 1;
        u32 sjitter : 1;
        u32 noshadows : 1;
        u32 Tshadows : 1; // transluent shadows
        u32 oldshadowcascades : 1;
        u32 disasm : 1;
        u32 advancedpp : 1; //	advanced post process (DOF, SSAO, volumetrics, etc.)
        u32 volumetricfog : 1;

        u32 msaa : 1; // DX10.0 path
        u32 msaa_hybrid : 1; // DX10.0 main path with DX10.1 A-test msaa allowed
        u32 msaa_opt : 1; // DX10.1 path
        u32 gbuffer_opt : 1;
        u32 dx11_sm4_1 : 1; // DX10.1 path
        u32 msaa_alphatest : 2; //	A-test mode
        u32 msaa_samples : 4;

        u32 minmax_sm : 2;
        u32 minmax_sm_screenarea_threshold;

        u32 tessellation : 1;

        u32 forcegloss : 1;
        u32 forceskinw : 1;

        u32 mt_calculate : 1;
        u32 mt_render : 1;

        u32 support_rt_arrays : 1;

        float forcegloss_v;
    } o;

    struct RenderR2Statistics
    {
        u32 l_total;
        u32 l_visible;
        u32 l_shadowed;
        u32 l_unshadowed;
        s32 s_used;
        s32 s_merged;
        s32 s_finalclip;
        u32 ic_total;
        u32 ic_culled;

        RenderR2Statistics() { FrameStart(); }
        void FrameStart()
        {
            l_total = 0;
            l_visible = 0;
            l_shadowed = 0;
            l_unshadowed = 0;
            s_used = 0;
            s_merged = 0;
            s_finalclip = 0;
            ic_total = 0;
            ic_culled = 0;
        }

        void FrameEnd() {}
    };

public:
    RenderR2Statistics Stats;
    // Sector detection and visibility
    IRender_Sector::sector_id_t last_sector_id{IRender_Sector::INVALID_SECTOR_ID};
    u32 uLastLTRACK;
    xrXRC Sectors_xrc;
    CDB::MODEL* rmPortals;
    CHOM HOM;
    Task* ProcessHOMTask{};   // одна задача HOM в полёте; ноль - нет
    R_occlusion HWOCC;

    // Global vertex-buffer container
    xr_vector<FSlideWindowItem> SWIs;
    xr_vector<ref_shader> Shaders;
    typedef svector<VertexElement, MAXD3DDECLLENGTH + 1> VertexDeclarator;
    xr_vector<VertexDeclarator> nDC, xDC;
    xr_vector<VertexStagingBuffer> nVB, xVB;
    xr_vector<IndexStagingBuffer> nIB, xIB;
    // net883 (GD2, doc/gpu_driven_plan.md): страницы геометрии - буферы level.geom(x) одного формата склеены в
    // страницы; номер буфера из файла -> (страница, смещение в вершинах/индексах). Без страниц - один к одному
    struct GeomPageRef
    {
        u32 page{};
        u32 offset{};
    };
    xr_vector<GeomPageRef> nVBref, xVBref, nIBref, xIBref;
    xr_vector<IndexStagingBuffer> pIB; // net379 (B3.2): прокси статики из level.b3 (один буфер или пусто)
    // net949 (FP5.2): LOD статики из level.b3 - пул индексов (один буфер или пусто), окна видимого
    struct LodInfo
    {
        ref_geom geom; // вершины видимого + пул LOD
        u32 levels{};
        u32 first[3]{}, count[3]{};
        float error[3]{};
    };
    xr_vector<IndexStagingBuffer> lodIB;
    xr_unordered_map<const dxRender_Visual*, LodInfo> lod_of;
    void LoadLods();
    // net1085 (VG2a, gpu_driven_plan.md 3d): запечённая статика из level.vg (xrAssetsBuild -vg_edge, dg_vg) - вершины
    // записей (плотная сетка вместо тесселяции HS/DS) и кластеры с DAG. vg_active - файл выбран и найден: статика
    // уровня компилируется без тесселяции (смещение запечено). Рисование - VG2b/VG3 (пока только загрузка и лог)
    struct VgCluster
    {
        u32 first_index; // net1095 (VG5): положение в пулах - в GPU-таблице loc (здесь 0), строка LOD держит только число индексов
        u32 index_count;
        int base_vertex;
        u32 record;      // запись vg_records
    };
    bool vg_active{};
    xr_vector<xray::assets::VgVisual> vg_records;
    xr_vector<u32> vg_record_group; // запись -> группа вершин
    xr_vector<xray::assets::VgPageCluster> vg_b3; // net1095: все кластеры уровня (граница, DAG, группа, страница)
    xr_vector<VgCluster> vg_clusters;
    xr_vector<VertexStagingBuffer> vgVB; // пул вершин по группе (одинаковые объявление и шаг); страницы пишутся участками
    xr_vector<ref_geom> vg_geom; // по группе
    xr_vector<IndexStagingBuffer> vgIB; // пул индексов страниц (u16, от первой вершины страницы)
    xr_unordered_map<const dxRender_Visual*, u32> vg_of; // видимое -> запись
    // net1095 (VG5): потоковая подгрузка страниц (r2_loader.cpp). Корневые страницы всегда в памяти, остальные приходят по
    // запросам GPU (кластер не уточняется - запрашивается страница его детей) и вытесняются по давности
    struct VgStream;
    VgStream* vg_stream{};
    bool VgPageIn(u32 page, const u8* blob);
    void VgPageOut(u32 page);
    bool VgEvict(u32 group);
    void VgStreamFrame(); // раз в кадр, до отбора GD3
    void LoadVg();
    void UnloadVg();
    void GiBuild(); // net1098 (GI G1): ресурсы SDF-каскадов по запечённой статике (после LoadVg)
    void GiFrame(); // net1099 (GI G2a): раз в кадр - первый сбор треугольников статики вокруг камеры
    void GiGather(const Fvector& cam, u32 only); // only - один каскад, иначе все
    bool gi_gathered{};
    // net954 (FP6.2): дальний террейн - сетка вокруг уровня по карте высот level.b3 (B3_HEIGHTMAP), рисуется в G-буфер
    VertexStagingBuffer horizon_vb;
    IndexStagingBuffer horizon_ib;
    ref_geom horizon_geom;
    u32 horizon_verts{}, horizon_tris{};
    // net958 (FP6.3): дальний лес на кольце - точки (основание), поворот, масштаб; породы - при сборке GD5 (FP4)
    struct FarTree
    {
        Fvector p;
        float yaw{}, scale{1.f}, pick{};
    };
    xr_vector<FarTree> far_trees;
    void LoadHorizon();
    void HorizonDraw(CBackend& cmd_list);
    void OceanDraw(CBackend& cmd_list); // net957: мировой океан (тест) - xrOcean, проход прозрачного
    xr_vector<dxRender_Visual*> Visuals;
    CPSLibrary PSLibrary;

    CDetailManager* Details;
    CModelPool* Models;
    CWallmarksEngine* Wallmarks;

    CRenderTarget* Target; // Render-target

    CLight_DB Lights;
    CLight_Compute_XFORM_and_VIS LR;
    xr_vector<light*> Lights_LastFrame;
    SMAP_Allocator LP_smap_pool;
    light_Package LP_normal;
    light_Package LP_pending;

    xr_vector<Fbox3> main_coarse_structure;

    R_sync_point q_sync_point;

    bool m_bFirstFrameAfterReset{}; // Determines weather the frame is the first after resetting device.

    bool m_fast_geom_loaded{};

private:
    // Loading / Unloading
    void LoadBuffers(CStreamReader* fs, bool alternative);
    // Опись настроек рендера - см. определение.
    void report_options();

    void LoadVisuals(IReader* fs);
    void LoadLights(IReader* fs);
    void LoadSectors(IReader* fs);
    void LoadSWIs(CStreamReader* fs);
    void LoadProxies(); // net379 (B3.2)
#if RENDER != R_R2
    void Load3DFluid();
#endif

public:
    void render_forward();
    void render_indirect(light* L) const;
    void render_lights(light_Package& LP);

    render_main r_main;
#if RENDER != R_R2
    render_rain r_rain;
#endif

    render_sun r_sun;
    render_sun_old r_sun_old;

public:
    auto get_largest_sector() const { return largest_sector_id; }
    ShaderElement* rimp_select_sh_static(dxRender_Visual* pVisual, float cdist_sq, u32 phase);
    ShaderElement* rimp_select_sh_dynamic(dxRender_Visual* pVisual, float cdist_sq, u32 phase);
    VertexElement* getVB_Format(int id, bool alternative = false);
    VertexStagingBuffer* getVB(int id, bool alternative = false);
    IndexStagingBuffer* getIB(int id, bool alternative = false);
    u32 getVB_Offset(int id, bool alternative = false) const; // net883: база вершин буфера id в его странице
    u32 getIB_Offset(int id, bool alternative = false) const; // net883: первый индекс буфера id в его странице
#ifdef XR_RENDER_DG
    void dg_pom_pick(); // net1017 (§3.20 6г): r_pom_pick - статика под прицелом: текстуры и класс параллакса
    void LogGdBuckets(); // net885 (GD3): перепись корзин статики уровня
    // net888 (GD2.3): таблица материалов статики (bindless)
    struct GdMat
    {
        u32 tex[7]{}; // номер в gd_textures, u32(-1) - нет
        float dt_scale{1.f};
        float mtl{};
        u32 bpass{u32(-1)}; // net889: bindless-проход программы (gd_bpasses), u32(-1) - нет
        bool ready{}; // net889: у всех текстур есть слот (GdMaterialsSync)
    };
    struct GdTex
    {
        CTexture* tex{};
        rhi::SRV* view{};
        u32 slot{u32(-1)};
    };
    xr_vector<GdMat> gd_mats;
    xr_vector<GdTex> gd_textures;
    xr_unordered_map<const SPass*, u32> gd_mat_of_pass;
    u32 gd_mat_frame{u32(-1)};
    xr_vector<ref_pass> gd_bpasses; // net889 (GD2.3): bindless-проход на программу
    void GdMaterialsBuild();
    void GdMaterialsSync();
    void GdBindlessPasses(); // net889
    // net891 (GD3): отбор статики на GPU - корзина (bindless-проход, страница геометрии), ёмкость и начало слотов
    struct Gd3Bucket
    {
        SPass* bp{};
        SGeometry* geom{};
        u32 base{}, cap{};
    };
    xr_vector<Gd3Bucket> gd3_buckets;
    u32 gd3_instances{};
    bool gd3_active{}; // экземпляры загружены на GPU
    u32 gd3_frame{u32(-1)}; // кадр, в котором корзины уже нарисованы
    void Gd3Build();
    void Gd3Cull(CBackend& cmd_list); // начало G-буфера (rp_gbuffer)
    bool gd3_on() const;
    // net904 (Hi-Z в два прохода): корзины области (0 - проход 1, 1 - проход 2); проход 2 - после рисования G-буфера
    void Gd3Draw(CBackend& cmd_list, u32 region);
    void Gd5Draw(CBackend& cmd_list, u32 region, bool shadow); // net906: 0 - G-буфер, 1..4 - каскады; net908: 5 - тень источника, 6 - Hi-Z проход 2
    void Gd3HizPass2(CBackend& cmd_list);
    float gd3_prev_view[3][4]{};
    float gd3_prev_proj[4]{};
    Fvector gd3_prev_cam{};
    bool gd3_prev_valid{};
    // net896 (GD4): тени солнца - корзина (проход теней, геометрия); экземпляры у DG (gd4_upload)
    struct Gd4Bucket
    {
        SPass* pass{};
        SGeometry* geom{};
        u32 base{}, cap{};
    };
    xr_vector<Gd4Bucket> gd4_buckets;
    bool gd4_active{};
    bool gd4_on() const;
#ifdef XR_RENDER_DG
    void Gd4Build();
    void Gd4SunCull(const dg::Gd4Frame& f); // главный поток, до исполнения списков каскадов
    bool gd_lights_on() const; // net908: тени источников - корзины GD4/GD5
    void Gd4LightCull(const Fmatrix& combine); // net908: немедленный контекст, перед картой источника
#endif
    // net899 (GD5): деревья - корзина (проход с DG_GD_TREE, геометрия); tree - дерево-образец: общие константы
    // прохода (ветер, волна, consts) ставит его FTreeVisual::Render. shadow - корзина каскадов солнца
    struct Gd5Bucket
    {
        SPass* pass{};
        SGeometry* geom{};
        dxRender_Visual* tree{};
        u32 base{}, cap{};
        bool shadow{};
    };
    xr_vector<Gd5Bucket> gd5_buckets;
    xr_vector<ref_pass> gd5_passes;
    xr_unordered_map<const SPass*, SPass*> gd5_made;
    bool gd5_active{};
    u32 gd5_frame{u32(-1)}; // кадр, в котором корзины G-буфера уже нарисованы
    bool gd5_main_on() const { return gd5_active && gd3_on(); }
    bool gd5_sun_on() const { return gd5_active && gd4_on(); }
#ifdef XR_RENDER_DG
    // net942 (FP4.2): импосторы в G-буфере - группы (отбор GD5, вид 0), запекание готово
    u32 fp4_group_count{};
    bool fp4_on() const;
    void Fp4Draw(CBackend& cmd_list, u32 region = 0); // net944: 1..4 - каскады солнца (тень)
#endif
#ifdef XR_RENDER_DG
    void Gd5Build();
    SPass* Gd5Pass(SPass* p); // проход-образец -> проход с DG_GD_TREE (nullptr - не вышло)
#endif
    // net889: проход статики -> номер материала и bindless-проход его программы; false - старым путём
    bool GdBindless(const SPass* p, u32& material, SPass*& bpass) const
    {
        const auto it = gd_mat_of_pass.find(p);
        if (it == gd_mat_of_pass.end() || gd_mats[it->second].bpass == u32(-1) || !gd_mats[it->second].ready)
            return false;
        material = it->second;
        bpass = gd_bpasses[gd_mats[it->second].bpass]._get();
        return true;
    }
#endif
    FSlideWindowItem* getSWI(int id);
    IRenderVisual* model_CreatePE(LPCSTR name);

    // HW-occlusion culling
    u32 occq_begin(u32& ID) { return HWOCC.occq_begin(ID); }
    void occq_end(u32& ID) { HWOCC.occq_end(ID); }
    auto occq_get(u32& ID) { return HWOCC.occq_get(ID); }
    bool occq_try(u32& ID, R_occlusion::occq_result& out) { return HWOCC.occq_try(ID, out); } // net900
    void occq_cancel(u32& ID) { HWOCC.occq_cancel(ID); }

    ICF void apply_object(CBackend& cmd_list, IRenderable* O)
    {
        if (!O || !O->renderable_ROS())
            return;

        CROS_impl& LT = *(CROS_impl*)O->renderable_ROS();
        LT.update_smooth(O);
        cmd_list.o_hemi = 0.75f * LT.get_hemi();
        // o_hemi						= 0.5f*LT.get_hemi			()	;
        cmd_list.o_sun = 0.75f * LT.get_sun();
        CopyMemory(cmd_list.o_hemi_cube, LT.get_hemi_cube(), CROS_impl::NUM_FACES * sizeof(float));
    }

public:
    // feature level
    GenerationLevel GetGeneration() const override { return IRender::GENERATION_R2; }
    bool is_sun_static() override { return o.sunstatic; }

#if defined(USE_DX11)
    BackendAPI GetBackendAPI() const override { return IRender::BackendAPI::D3D11; }
    u32 get_dx_level() override { return HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1 ? 0x000A0001 : 0x000A0000; }
#ifdef XR_RENDER_DG
    // net438: у DG свой набор шейдеров (gamedata/shaders/dg - вырос из r3); моды на r3 его не затрагивают.
    // net776: конвейер «классика» - шейдеры R4 (r3)
    pcstr getShaderPath() override { return m_pipeline_new ? "dg\\" : "r3\\"; }
#else
    pcstr getShaderPath() override { return "r3\\"; }
#endif
#elif defined(USE_OGL)
    BackendAPI GetBackendAPI() const override { return IRender::BackendAPI::OpenGL; }
    u32 get_dx_level() override { return /*HW.pDevice1?0x000A0001:*/0x000A0000; }
    pcstr getShaderPath() override { return "gl\\"; }
#else
#   error No graphics API selected or enabled!
#endif

    [[nodiscard]]
    bool IsFastGeomSupported() const
    {
        return m_fast_geom_loaded;
    }

    // Loading / Unloading
    void create() override;
    void destroy() override;
    void reset_begin() override;
    void reset_end() override;

    void level_Load(IReader*) override;
    void level_Unload() override;

    void renderer_detach() override;
    void renderer_attach() override;

#if defined(USE_DX11)
    rhi::Texture* texture_load(pcstr fname, u32& msize);
#elif defined(USE_OGL)
    GLuint           texture_load(pcstr fname, u32& msize, GLenum& ret_desc);
#else
#   error No graphics API selected or enabled!
#endif

    HRESULT shader_compile(pcstr name, IReader* fs,
        pcstr pFunctionName, pcstr pTarget, u32 Flags, void*& result) override;

    // Information
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;
    ref_shader getShader(int id);
    IRenderVisual* getVisual(int id) override;

    // Main
    void add_Visual(u32 context_id, IRenderable* root, IRenderVisual* V, Fmatrix& m) override; // add visual leaf	(no culling performed at all)
    // wallmarks
    void add_StaticWallmark(ref_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V);
    void add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T, Fvector* V) override;
    void add_StaticWallmark(const wm_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V) override;
    void clear_static_wallmarks() override;
    void add_SkeletonWallmark(intrusive_ptr<CSkeletonWallmark> wm);
    void add_SkeletonWallmark(const Fmatrix* xf, CKinematics* obj, ref_shader& sh, const Fvector& start,
                              const Fvector& dir, float size);
    void add_SkeletonWallmark(const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray, const Fvector& start,
                              const Fvector& dir, float size) override;

    //
    IBlender* blender_create(CLASS_ID cls);
    void blender_destroy(IBlender*&);

    //
    IRender_ObjectSpecific* ros_create(IRenderable* parent) override;
    void ros_destroy(IRender_ObjectSpecific*&) override;

    // Lighting
    IRender_Light* light_create() override;
    IRender_Glow* glow_create() override;

    // Models
    IRenderVisual* model_CreateParticles(LPCSTR name) override;
    IRender_DetailModel* model_CreateDM(IReader* F);
    IRenderVisual* model_Create(LPCSTR name, IReader* data = nullptr) override;
    IRenderVisual* model_CreateChild(LPCSTR name, IReader* data) override;
    bool model_AsyncReady(pcstr name) override; // net934
    IRenderVisual* model_Duplicate(IRenderVisual* V) override;
    void model_Delete(IRenderVisual*& V, bool bDiscard) override;
    void model_Delete(IRender_DetailModel*& F);
    void model_Logging(bool bEnable) override { Models->Logging(bEnable); }
    void models_Prefetch() override;
    void models_Clear(bool b_complete) override;

    // Occlusion culling
    bool occ_visible(vis_data& V) override;
    bool occ_visible(Fbox& B) override;
    bool occ_visible(sPoly& P) override;

    // Main
    void OnCameraUpdated() override;

    void Calculate() override;
    void Render() override;
    void RenderMenu() override;

    void Screenshot(ScreenshotMode mode = SM_NORMAL, pcstr name = nullptr) override;
    void OnFrame() override;

    void BeforeWorldRender() override; //--#SM+#-- +SecondVP+ Procedure is called before world render and post-effects
    void AfterWorldRender() override;  //--#SM+#-- +SecondVP+ Procedure is called after world render and before UI

    void SetPostProcessParams(const SPPInfo& ppi) override;

#ifdef USE_OGL
    RenderContext GetCurrentContext() const override;
    void MakeContextCurrent(RenderContext context) override;
#endif

    // Render mode
    void rmNear(CBackend& cmd_list);
    void rmFar(CBackend& cmd_list);
    void rmNormal(CBackend& cmd_list);

    // Constructor/destructor/loader
    CRender();
    ~CRender() override;

    void addShaderOption(pcstr name, pcstr value);
    void clearAllShaderOptions() { m_ShaderOptions.clear(); }

private:
#if defined(USE_DX11)
    xr_vector<D3D_SHADER_MACRO> m_ShaderOptions;
#elif defined(USE_OGL)
    xr_string m_ShaderOptions;
#else
#   error No graphics API selected or enabled!
#endif

    IRender_Sector::sector_id_t largest_sector_id{ IRender_Sector::INVALID_SECTOR_ID };

    // net334 (B2.2, doc/render_plan.md): фазы кадра - Calculate и Render как списки фаз с общим
    // исполнителем (маркер GPU + время ЦП в перепись). Порядок и условия - прежние.
    struct frame_phase
    {
        pcstr name; // маркер и ведро переписи "rphase"
        bool (CRender::*enabled)() const; // nullptr - всегда
        void (CRender::*execute)();
    };
    void run_frame_phases(const frame_phase* phases, size_t count);

    // net355 (B2.4 ч.2): r__step - снимок целей фазы в файл (r2_R_render.cpp). Чтение цели -
    // своё у API (dx11r_screenshot.cpp / glr_screenshot.cpp): RGBA16F, строки сверху вниз.
    string64 m_step{}; // фаза этого кадра или "all"; пусто - выключено
    u32 m_step_index{}; // номер фазы в кадре (порядок файлов)
    // net428/429 (RT3): r__step_pair - обычный кадр П, затем два кадра-повтора (frame_hold: тот же мир) А и Б со
    // снимками и сравнение. m_step_variant - какой путь рисует кадр: 0 - А, 1 - Б (шаг (д) DG: «прежний путь /
    // Diligent»)
    u32 m_step_pair{}; // 0 - нет; 5 - П рисуется; 4 - повтор без снимка (net432); 3 - ждём А; 2 - ждём Б
    string64 m_step_pair_phase{};
    string_path m_step_pair_dir{}; // папка снимка А (captures/...)
    u32 m_step_variant{};
    bool m_step_failed{}; // net435: снимок этого кадра не записался (место)
public:
    [[nodiscard]] u32 step_variant() const { return m_step_variant; }
    [[nodiscard]] bool step_pair_active() const { return m_step_pair != 0; } // net431
    bool model_ParticlesExist(pcstr name) override; // net628
    float PuddleAt(const Fvector& world_pos) override; // net625: r3_R_rain.cpp (вне XR_RENDER_DG: R4/GL - 0)
    int DgSurfaceState(float* out4) override; // net640: r3_R_rain.cpp

    // net776 (A3.2a, doc/architecture_plan.md A.5): конвейер кадра. В модуле DG - «новый» (DG) или «классика»
    // (картинка R4: корни фич DG выключены, шейдеры r3); выбор - r_pipeline при создании рендера. В R4/GL - всегда
    // «классика». Мгновенная смена - A3.2b.
    [[nodiscard]] bool pipeline_new() const { return m_pipeline_new; }
    void options_pipeline(); // net780: опции, зависящие от конвейера (r2.cpp)
#ifdef XR_RENDER_DG
    void apply_pipeline();
    void switch_pipeline(); // net780 (A3.2b): смена конвейера между кадрами (OnFrame по r_pipeline)
    // net784 (A3.4): элементы шейдеров целей кадра каждого конвейера, удержанные после сноса его CRenderTarget -
    // новый CRenderTarget того же конвейера находит их (и программы) готовыми, без создания шейдеров D3D
    xr_vector<ref_selement> m_target_elements[2];
    // net788: цели кадра спящего конвейера (r_keep_inactive 1) - у «нового» свои имена целей ($user$dg|…)
    CRenderTarget* m_targets[2]{};
    CRenderTarget* make_target(); // CRenderTarget под отметкой «идёт конструктор целей» (имена целей «нового»)
    // net785 (A3.4b): шторка - тот же кадр двумя конвейерами рядом. r_compare: снимок итога в текущем конвейере (А),
    // смена конвейера с удержанием мира (frame_hold), после установки TAA/экспозиции - снимок (Б), возврат; дальше
    // каждый кадр поверх итога - А слева от r_compare_split, Б справа, между ними полоса. Повтор r_compare - выход
    struct pipeline_compare
    {
        int state{}; // 0 выкл, 1 снять А, 2 ждём Б, 3 показ
        int wait{};
        int start{}; // конвейер А
        rhi::Texture2D* img[2]{};
        rhi::Texture2D* bar{};
        u32 w{}, h{};
    } m_cmp;
    void compare_frame(); // r2_R_render.cpp, конец Render
    void dg_capture_release(); // net796: цели захвата зондов (статические) - до менеджера ресурсов
    void compare_release();
    void compare_on_frame(); // OnFrame: удержание мира на время снимков
    bool m_pipeline_new{true};
#else
    static constexpr bool m_pipeline_new = false;
#endif
#ifdef XR_RENDER_DG
    // net437 (B4, DG (д'), dg_plan.md 3.8): TAA. taa_begin (rp_sync, после отсечения) сдвигает проекцию вида на
    // долю пикселя (Холтон 2, 3 по 8 кадрам), taa_end (конец Render) возвращает её и запоминает прошлый кадр.
    // Проход - dg::taa в phase_combine перед bloom; с неба и худа векторы движения - свои (dg_passes.cpp).
    struct taa_frame
    {
        bool on{}; // дрожание этого кадра стоит, проход ждут
        bool done{}; // проход сделан
        bool prev_valid{}; // прошлый кадр с TAA есть
        bool reset{}; // историю не брать (первый кадр, разрыв камеры)
        u32 index{}; // номер в последовательности дрожания
        float jitter[2]{}; // сдвиг, пиксели
        Fmatrix project{}; // проекция без дрожания
        Fmatrix prev_viewproj{}; // прошлый кадр, без дрожания
        Fmatrix prev_view{}; // net447: вид прошлого кадра
        Fmatrix hud_shift{}; // net447: вид⁻¹ · прошлый вид - прошлая матрица худа относительно камеры
        float hud_proj[4]{}; // net447: _11, _22, _31, _32 проекции худа (с дрожанием); _11 = 0 - худа не было
        Fvector prev_camera{};
        float prev_fov{};
    };
    [[nodiscard]] const taa_frame& taa() const { return m_taa; }
    void taa_done() { m_taa.done = true; }
    // net441: прошлая мировая матрица объекта (визуала) - константа m_W_prev шейдеров моделей DG. Зовут списки
    // dsgraph после set_xform_world; без константы у шейдера (тени, R4-набор) - ничего не делает
    void dg_object_prev(CBackend& cmd_list, const void* visual, const IRenderable* object);
    // net447: проекция худа (hud_transform_helper) - добавить дрожание кадра и запомнить для прохода
    void dg_hud_project(Fmatrix& project);
    float m_dg_hud_z[2]{}; // net468: _33, _43 проекции худа (линеаризация глубины, GB2)
    u32 m_dg_hud_frame{u32(-1)}; // кадр, в котором худ рисовался
    void dg_gtao_options(); // net448: o.dg_gtao по dg_gtao (создание и vid_restart)

    // net444: разрешение сцены DG (dg_render_scale, без MSAA). Считается при создании целей (CRenderTarget);
    // в кадре сцена (Render до растяжки в phase_combine) идёт с Frame().dwWidth/dwHeight = сцене - все проходы
    // по пикселям экрана (квады, окна вывода, константы screen_res) берут его сами
    void dg_render_dims_update();
    [[nodiscard]] bool dg_scaled() const { return m_dg_scaled; }
    [[nodiscard]] u32 dg_render_w() const { return m_dg_rw; }
    [[nodiscard]] u32 dg_render_h() const { return m_dg_rh; }
    void dg_scene_frame(bool scene); // true - Frame() = сцена (+ окно вывода), false - вернуть полный
    // net515: источники света кадра для объёмного тумана (снимок в rp_light_vis - дальше пакет разбирается):
    // по источнику 3 x float4 - позиция и дальность, направление и cos половины конуса (-2 - точечный), цвет
    xr_vector<Fvector4> m_dg_fog_lights;
    // net526: тени прожекторов в тумане. want - кандидаты кадра (снимок, по вкладу, до 4); cur - что скопировано в
    // слои в rp_lights этого кадра (источник и его мир -> отсечение); prev - прошлого кадра: их слои читает туман
    struct dg_fog_lsm_slot
    {
        const light* L{}; // только сравнение адреса, не разыменовывать
        Fmatrix m{};
    };
    xr_vector<const light*> m_dg_fog_lsm_want;
    dg_fog_lsm_slot m_dg_fog_lsm_cur[4]{}, m_dg_fog_lsm_prev[4]{};
    u32 m_dg_fog_lsm_cur_n{}, m_dg_fog_lsm_prev_n{};
    float m_dg_fog_lsm_mats[64]{}; // prev - строки для тумана
    // net535: плавность источников в тумане - вес и последние строки по источнику (адрес - только ключ)
    struct dg_fog_fade
    {
        Fvector4 rows[3]{};
        float w{};
        bool seen{};
    };
    xr_unordered_map<const light*, dg_fog_fade> m_dg_fog_fade;
    // net544: пыль от попаданий по статике (следы - add_StaticWallmark, любой поток) - облака для тумана
    struct dg_dust_puff
    {
        Fvector pos;
        float size; // накоплено (размер следов)
        float t0; // RHost().Frame().fTimeGlobal рождения (обновления)
    };
    xr_vector<dg_dust_puff> m_dg_dust;
    std::mutex m_dg_dust_lock;
    float m_dg_dust_rows[32 * 5]{}; // кадр - для тумана
    u32 m_dg_dust_count{};
    void dg_dust_add(const Fvector& P, float s, u16 material); // net598: материал - пыль только от камня
    xr_vector<s8> m_dg_dust_mtl; // net598: по номеру материала: -1 не проверен, 0 нет пыли, 1 пыль
    void dg_dust_frame();
    // net723: попадания по статике для GPU-частиц (осколки, пыль, искры, щепки) - по 8 float: точка, размер; нормаль,
    // класс материала; до 64 за кадр (лишние отбрасываются)
    xr_vector<float> m_dg_fx;
    std::mutex m_dg_fx_lock;
    xr_vector<s8> m_dg_fx_mtl; // по номеру материала: -1 не проверен, 0 нет частиц, 1 камень, 2 металл, 3 дерево, 4 земля
public:
    bool impact_particles(const Fvector& point, const Fvector& axis, float size, u16 material) override; // net724
    // net725: виды частиц и классы материалов (configs\fx\gpu_particles.ltx), перечитываются по дате файла
    void dg_fx_config();
    bool particles_stream(const Fvector& pos, const Fvector& dir, pcstr kind, float rate) override; // net726
    void dg_stream_add(const Fvector& pos, const Fvector& dir, int kind, float rate); // net726: по номеру вида
    u32 dg_stream_take(float* out, u32 max);
    void force_field(const Fvector& pos, float radius, const Fvector& vel, float strength, int type, float height) override; // net727
    u32 dg_field_take(float* out, u32 max);
    xr_vector<float> m_dg_fields; // по 12 float (под m_dg_fx_lock)
    xr_vector<float> m_dg_streams; // по 8 float (под m_dg_fx_lock)
    xr_vector<xr_string> m_dg_pkind_names; // net726: имя вида -> номер (индекс + 2)
    float m_dg_pkinds[112 * 4]{}; // net730: 7 строк на вид
    float m_dg_pclasses[16 * 4]{};
    xr_vector<xr_vector<xr_string>> m_dg_pclass_mtl; // по классу (1..7) - части имён материалов
    xr_vector<xr_string> m_dg_pexclude;
    bool m_dg_pcfg_loaded{};
    u32 m_dg_pcfg_age{};
    float m_dg_pcfg_check{};
    u32 dg_fx_take(float* out, u32 max); // забрать попадания кадра (сведение)
private:
private:
    taa_frame m_taa;
    struct dg_xform
    {
        const IRenderable* object{};
        u32 frame{ u32(-1) };
        Fmatrix cur{};
        Fmatrix prev{};
    };
    xr_unordered_map<const void*, dg_xform> m_dg_xforms; // ключ - визуал (у объекта свой экземпляр)
    bool m_dg_scaled{};
    u32 m_dg_rw{}, m_dg_rh{}; // сцена
    u32 m_dg_fw{}, m_dg_fh{}; // полное (при создании целей)
    bool m_dg_scene_on{};
    std::mutex m_dg_xforms_lock;
    void taa_begin();
    void taa_end();
#endif
private:
    void step_after(pcstr phase);
    bool step_read_rt(CRT& rt, xr_vector<u16>& rgba16f, u32& width, u32& height);

    // условия
    bool rp_zprefill_on() const;
    bool rp_split_on() const;
    bool rp_hud_ui_on() const;
    bool rp_wallmarks_on() const;
    bool rp_gbuffer_depth_on() const; // net468
    bool rp_msaa_on() const;
    bool rp_light_only_on() const;

    // Calculate (r2_R_calculate.cpp)
    void rp_sector_lights();
    void rp_cull_init();
    void rp_cull_main();
#if RENDER != R_R2
    void rp_cull_rain();
#endif
    void rp_cull_sun();

    // Render (r2_R_render.cpp)
    void rp_zprefill();
    void rp_sync();
    void rp_scene_prepare();
    void rp_gbuffer();
    void rp_light_vis();
    void rp_gbuffer_late();
    void rp_hud_ui();
    void rp_wallmarks();
    void rp_gbuffer_depth(); // net468 (GB2): буфер глубины -> линейная z в rt_Position
    void rp_flush_occq();
    void rp_msaa_edges();
    void rp_rain_sync();
#ifdef XR_RENDER_DG
    // net939 (FP4.1): импосторы деревьев - порода = группа FLOD по набору сеток; образец - одна группа уровня
    struct Fp4Species
    {
        xr_vector<dxRender_Visual*> pieces; // куски образца (FTreeVisual), рисуются своими шейдерами HQ
        Fsphere sphere{}; // сфера группы-образца (мир)
        u32 trees{};
    };
    xr_vector<Fp4Species> fp4_species;
    u32 fp4_next{};
    float fp4_ms{};
    void fp4_bake(); // по породе за кадр: 8x8 кадров G-буфера в цели, копия в атласы
    void dg_capture(); // net694: окружение E4.0 - захват граней куба G-буфера (проба); net695 - рабочий (E4.1)
    bool dg_capture_face(const Fvector& at, int face, void* rt, float& calc_ms, float& draw_ms); // net695
#endif
    void rp_light_only();
    void rp_sun();
    void rp_self_illum();
    void rp_lights();
    void rp_combine();
};

extern CRender RImplementation;
} // namespace xray::render::RENDER_NAMESPACE
