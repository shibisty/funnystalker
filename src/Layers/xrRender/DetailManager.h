// DetailManager.h: interface for the CDetailManager class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCore/xrPool.h"
#include <atomic>
#include "DetailFormat.h"
#include "DetailModel.h"

namespace xray::render::RENDER_NAMESPACE
{
#ifdef _EDITOR
//.	#include	"ESceneClassList.h"
const int dm_max_decompress = 14;
class CCustomObject;
typedef u32 ObjClassID;

typedef xr_list<CCustomObject*> ObjectList;
typedef ObjectList::iterator ObjectIt;
typedef xr_map<ObjClassID, ObjectList> ObjectMap;
typedef ObjectMap::iterator ObjectPairIt;

#else
const int dm_max_decompress = 7;
#endif
//const int dm_size = 24;
const int dm_cache1_count = 4;
//const int dm_cache1_line = dm_size * 2 / dm_cache1_count; //! dm_size*2 must be div dm_cache1_count
const int dm_max_objects = 64;
const int dm_obj_in_slot = 4;
//const int dm_cache_line = dm_size + 1 + dm_size;
//const int dm_cache_size = dm_cache_line * dm_cache_line;
//const float dm_fade = float(2 * dm_size) - .5f;
const float dm_slot_size = DETAIL_SLOT_SIZE;

//AVO: detail radius
//const u32 dm_max_cache_size = 62001; // assuming max dm_size = 124
constexpr auto dm_max_cache_size = 62001 * 2; // assuming max dm_size = 248
extern u32 dm_size;
extern u32 dm_cache1_line;
extern u32 dm_cache_line;
extern u32 dm_cache_size;
extern float dm_fade;
extern u32 dm_current_size;// = iFloor((float)ps_r__detail_radius/4)*2; //!
extern u32 dm_current_cache1_line;// = dm_current_size*2/dm_cache1_count; //! dm_current_size*2 must be div dm_cache1_count
extern u32 dm_current_cache_line;// = dm_current_size+1+dm_current_size;
extern u32 dm_current_cache_size;// = dm_current_cache_line*dm_current_cache_line;
extern float dm_current_fade;// = float(2*dm_current_size)-.5f;
extern float ps_current_detail_density;
extern float ps_current_detail_height;

#ifdef XR_RENDER_DG
// net459 (G2): мир -> uv текстуры $user$grass_far (u = x * su + ou, v = z * sv + ov); valid - текстура есть
struct DgGrassFar
{
    float su{}, ou{}, sv{}, ov{};
    bool valid{};
};
extern DgGrassFar dg_grass_far_params;
// net1053: карта высот земли уровня ($user$ground_h, R16_UNORM, мипы): мир -> uv (u = x * su + ou, v = z * sv + ov),
// высота = ymin + texel * yrange; valid - карта построена. Читают шейдеры луж (низины: высота минус сглаженная)
struct DgGroundH
{
    float su{}, ou{}, sv{}, ov{};
    float ymin{}, yrange{1.f};
    float cell{1.f}; // м на тексель
    bool valid{};
};
extern DgGroundH dg_ground_h_params;
#endif

class ECORE_API CDetailManager
{
public:
    struct SlotItem
    { // один кустик
        float scale;
        float scale_calculated;
        Fmatrix mRotY;
        u32 vis_ID; // индекс в visibility списке он же тип [не качается, качается1, качается2]
        float c_hemi;
        float c_sun;
#if RENDER == R_R1
        Fvector c_rgb;
#endif
    };

    using SlotItemVec = xr_vector<SlotItem*>;

    struct SlotPart
    { //
        u32 id; // ID модельки
        SlotItemVec items; // список кустиков
        SlotItemVec r_items[3]; // список кустиков for render
        // net345: те же кусты r_items[k] подряд - готовые константы экземпляра, 4 float4 на
        // куст (строки матрицы с масштабом, цвет), как их пишет hw_Render_dump. Считаются на
        // воркере вместе с r_items (раз в 15-30 кадров на слот), отправка их только копирует
        xr_vector<Fvector4> r_packed[3];
    };

    enum SlotType : u32
    {
        stReady = 0, // Ready to use
        stPending, // Pending for decompression
    };

    struct Slot
    { // распакованый слот размером DETAIL_SLOT_SIZE
        struct
        {
            u32 empty : 1;
            u32 type : 1;
            u32 frame : 30;
        };
        int sx, sz; // координаты слота X x Y
        vis_data vis; //
        SlotPart G[dm_obj_in_slot]; //

        Slot()
        {
            frame = 0;
            empty = 1;
            type = stReady;
            sx = sz = 0;
            vis.clear();
        }
    };

    struct CacheSlot1
    {
        u32 empty;
        vis_data vis;
        Slot** slots[dm_cache1_count * dm_cache1_count];
        CacheSlot1()
        {
            empty = 1;
            vis.clear();
        }
    };

    typedef xr_vector<xr_vector<SlotItemVec*>> vis_list;
    typedef svector<CDetail*, dm_max_objects> DetailVec;
    typedef DetailVec::iterator DetailIt;
    typedef poolSS<SlotItem, 4096> PSS;

    int dither[16][16];

    // swing values
    struct SSwingValue
    {
        float rot1;
        float rot2;
        float amp1;
        float amp2;
        float speed;
        void lerp(const SSwingValue& v1, const SSwingValue& v2, float factor);
    };
    SSwingValue swing_desc[2];
    SSwingValue swing_current;
    float m_time_rot_1;
    float m_time_rot_2;
    float m_time_pos;
    float m_global_time_old;

    // net375 (W3): ветер мира и примятие - константы шейдера травы (deffer_detail_w_flat.vs):
    // wind_bias - наклон по ветру (xz) и сила примятия (w); benders - кто приминает (xyz - ноги,
    // w - радиус, 0 - пусто). Старый шейдер их не знает - set_c молча пропускает.
    static constexpr u32 detail_benders = 8;
    Fvector4 m_wind_bias{};
    float m_wind_tempo{ 1.f }; // net376: частота качания от силы ветра (считает hw_Wind, берёт следующий кадр)
    Fvector4 m_benders[detail_benders]{};
    void hw_Wind(float tm_rot1, float tm_rot2, Fvector4& dir1, Fvector4& dir2);
    void hw_SetWind(CBackend& cmd_list) const;
    // net439 (DG): прошлый кадр травы - векторы движения (wave_prev, dir2D_prev, wind_bias_prev в
    // deffer_detail_w_flat.vs набора dg); m_dg_*_prev - на кадр, m_dg_wave_prev / m_dg_dir_prev - для пачки
    u32 m_dg_frame{ u32(-1) };
    float m_dg_time_pos{}, m_dg_time_pos_prev{};
    Fvector4 m_dg_dir1{}, m_dg_dir2{}, m_dg_bias{};
    Fvector4 m_dg_dir1_prev{}, m_dg_dir2_prev{}, m_dg_bias_prev{};
    Fvector4 m_dg_wave_prev{}, m_dg_dir_prev{};
#ifdef XR_RENDER_DG
    // net459 (G2): трава в цвете земли - текстура уровня по слотам (rgb - средний цвет травы слота, a - плотность),
    // $user$grass_far; читает шейдер террейна (deffer_impl_flat.ps набора dg) за радиусом травы
    ref_texture m_dg_grass_far;
    void dg_grass_far_build();
    // net1053: карта высот земли (растр вверх обращённых треугольников коллизии, самый низкий в тексселе) - строится в
    // первом кадре со статикой; без неё (или при ошибке) - текстура 1x1, valid = false
    ref_texture m_dg_ground_h;
    bool m_dg_ground_tried{};
    void dg_ground_h_build();
    void dg_ground_h_frame(); // вызывает r2_R_render.cpp
    // net503 (G4.1): трава на GPU - данные уровня (карта высот строится при первом кадре со статикой) и сверка
    // net513: низины уровня - 10-я перцентиль высоты основания слотов с травой (для тумана)
    float dg_ground_low{};
    bool dg_ground_valid{};
    bool m_dg_gpu_tried{};
    bool m_dg_gpu_ok{};
    u32 m_dg_gpu_time{};
    bool dg_gpu_build();
    void dg_gpu_frame(); // основной поток, после травы кадра (phase_combine)
    // net508 (G4.2): трава рисуется с GPU (r__detail_gpu 2): экземпляры кадра - вычислительным шейдером до фаз
    // рендера (основной поток), ЦП-кэш и видимость не считаются
    bool dg_gpu_drawing() const;
    void dg_gpu_generate();
    void hw_Render_gpu(CBackend& cmd_list, const Fvector4& consts, const Fvector4& wave, const Fvector4& wind,
        u32 var_id, u32 lod_id, const void* draw);
#endif

    IReader* dtFS;
    DetailHeader dtH;
    DetailSlot* dtSlots; // note: pointer into VFS
    DetailSlot DS_empty;

    DetailVec objects;
    vis_list m_visibles[3]; // 0=still, 1=Wave1, 2=Wave2
    // net345: параллельно m_visibles - указатели на SlotPart::r_packed (DX11 hw_Render_dump)
    xr_vector<xr_vector<const xr_vector<Fvector4>*>> m_visibles_packed[3];
    // net346: видимые части слотов по строкам кэша - строки считаются параллельно, затем
    // сливаются в m_visibles по порядку строк (тот же порядок, что и в прежнем цикле)
    xr_vector<xr_vector<SlotPart*>> m_vis_rows;

#ifndef _EDITOR
    xrXRC xrc;
#endif
    //AVO: detail draw radius
    CacheSlot1** cache_level1;
    Slot*** cache; // grid-cache itself
    svector<Slot*, dm_max_cache_size> cache_task; // non-unpacked slots
    xr_vector<std::pair<float, u32>> m_decompress_order; // net455: выбор ближних из большой очереди
    Slot* cache_pool; // just memory for slots

    int cache_cx;
    int cache_cz;

    PSS poolSI; // pool из которого выделяются SlotItem

    Fvector EYE;

    void UpdateVisibleM();
    void UpdateVisibleS();

#ifdef _EDITOR
    virtual ObjectList* GetSnapList() = 0;
#endif

    bool UseVS() const;

    // Software processor
    ref_geom soft_Geom;
    void soft_Load();
    void soft_Unload();
    void soft_Render();

    // Hardware processor
    ref_geom hw_Geom;
    size_t hw_BatchSize; // экземпляров в копиях модели в VB (раскладка буферов)
    // net344: сколько экземпляров реально кладём в один вызов - не больше, чем вмещает массив
    // констант `array` шейдера (старые шейдеры - 61*4); подбирается при первой отрисовке
    size_t hw_BatchLive{};
    u32 m_frame_instances{}; // net344: кустов за кадр (перепись details_inst)
#if defined(USE_OGL)
    xr_vector<Fvector4> m_gl_batch; // net352: константы пачки для glProgramUniform4fv (GL hw_Render_dump)
    xr_vector<u32> m_gl_checked; // net353: программы GL, у которых размер array уже сверен с пачкой
    void gl_check_batch(const R_constant& C);
    bool m_gl_no_array{}; // net354: о шейдере без array (не собрался - заглушка) сказано в лог
#endif

    VertexStagingBuffer hw_VB;
    IndexStagingBuffer hw_IB;

    ref_constant hwc_consts;
    ref_constant hwc_wave;
    ref_constant hwc_wind;
    ref_constant hwc_array;
    ref_constant hwc_s_consts;
    ref_constant hwc_s_xform;
    ref_constant hwc_s_array;
    void hw_Load();
    void hw_Load_Geom();
    void hw_Load_Shaders();
    void hw_Unload();
    void hw_Render(CBackend& cmd_list);
    void hw_Render_dump(CBackend& cmd_list, const Fvector4& consts, const Fvector4& wave, const Fvector4& wind, u32 var_id, u32 lod_id);

    // get unpacked slot
    DetailSlot& QueryDB(int sx, int sz);

    void cache_Initialize();
    void cache_Update(int sx, int sz, Fvector& view);
    void cache_Task(int gx, int gz, Slot* D);
    Slot* cache_Query(int sx, int sz);
    void cache_Decompress(Slot* D);
    BOOL cache_Validate();
    // cache grid to world
    int cg2w_X(int x) { return cache_cx - dm_size + x; }
    int cg2w_Z(int z) { return cache_cz - dm_size + (dm_cache_line - 1 - z); }
    // world to cache grid
    int w2cg_X(int x) { return x - cache_cx + dm_size; }
    int w2cg_Z(int z) { return cache_cz - dm_size + (dm_cache_line - 1 - z); }
    void Load();
    void Unload();
    void Render(CBackend& cmd_list);

    /// MT stuff
    // net802: атомарный - ждут и главный поток (G-буфер), и воркеры каскадов солнца
    std::atomic<Task*> m_calc_task{};

    void DispatchMTCalc();
    // Дождаться задачи кэша, если она в полёте, и забыть её. Зовётся перед
    // рендером, перед новой задачей и перед выгрузкой: задача читает данные
    // менеджера на рабочем потоке, и разбирать их под ней нельзя.
    // net802: false - ждать нельзя: этот поток сам внутри задачи кэша (её parallel_for, ожидая свои
    // части, украл чужую задачу - каскад солнца - а та пришла сюда за травой). Ожидание = взаимная
    // блокировка; вызывающий пропускает траву в этом проходе
    bool WaitCalc();

    CDetailManager();
    virtual ~CDetailManager();
};
} // namespace xray::render::RENDER_NAMESPACE
