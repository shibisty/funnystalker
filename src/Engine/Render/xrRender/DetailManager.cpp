// DetailManager.cpp: implementation of the CDetailManager class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "Engine/Render/xrRender/RenderPhaseCensus.h" // net335
#pragma hdrstop

#include "DetailManager.h"
#include "Core/xrCore/cdb/Intersect.hpp"
#include <DirectXTex.h> // net459: цвет травы по текстурам деталей
#include "Engine/Render/xrRender/dg/dg_diligent.h"
#include "Engine/Render/xrRender/rhi/dx11ResourceCreateImage.h" // net797
#include "Engine/Render/xrRender/dg/dg_passes.h" // net503
#include "Engine/Render/xrRender/dg/dg_library.h" // mm11 (LW7a): lw::level_hidden
#include "Engine/xrEngine/materials/GameMtlLib.h" // net503: проходимые материалы - мимо, как в cache_Decompress
#include <atomic>
#include <chrono>

#ifdef _EDITOR
#include "ESceneClassList.h"
#include "Scene.h"
#include "SceneObject.h"
#else

#include "Core/xrCore/Threading/TaskManager.hpp"
#include "Core/xrCore/Threading/ParallelFor.hpp" // net346
#include "Core/xrCore/Math/PriorityFlood.hpp" // net1371: заполнение впадин для карты земли

#if defined(XR_ARCHITECTURE_X86) || defined(XR_ARCHITECTURE_X64) || defined(XR_ARCHITECTURE_E2K) || defined(XR_ARCHITECTURE_PPC64)
#include <xmmintrin.h>
#elif defined(XR_ARCHITECTURE_ARM) || defined(XR_ARCHITECTURE_ARM64)
#include "sse2neon/sse2neon.h"
#elif defined(XR_ARCHITECTURE_RISCV)
#include "sse2rvv/sse2rvv.h"
#else
#error Add your platform here
#endif
#endif

namespace xray::render::RENDER_NAMESPACE
{
const float dbgOffset = 0.f;
const int dbgItems = 128;

//--------------------------------------------------- Decompression
static int magic4x4[4][4] = {{0, 14, 3, 13}, {11, 5, 8, 6}, {12, 2, 15, 1}, {7, 9, 4, 10}};

void bwdithermap(int levels, int magic[16][16])
{
    /* Get size of each step */
    float N = 255.0f / (levels - 1);

    /*
     * Expand 4x4 dither pattern to 16x16.  4x4 leaves obvious patterning,
     * and doesn't give us full intensity range (only 17 sublevels).
     *
     * magicfact is (N - 1)/16 so that we get numbers in the matrix from 0 to
     * N - 1: mod N gives numbers in 0 to N - 1, don't ever want all
     * pixels incremented to the next level (this is reserved for the
     * pixel value with mod N == 0 at the next level).
     */

    float magicfact = (N - 1) / 16;
    for (int i = 0; i < 4; i++)
    {
        for (int j = 0; j < 4; j++)
        {
            for (int k = 0; k < 4; k++)
            {
                for (int l = 0; l < 4; l++)
                {
                    magic[4 * k + i][4 * l + j] =
                        (int)(0.5 + magic4x4[i][j] * magicfact + (magic4x4[k][l] / 16.) * magicfact);
                }
            }
        }
    }
}
//--------------------------------------------------- Decompression

void CDetailManager::SSwingValue::lerp(const SSwingValue& A, const SSwingValue& B, float f)
{
    float fi = 1.f - f;
    amp1 = fi * A.amp1 + f * B.amp1;
    amp2 = fi * A.amp2 + f * B.amp2;
    rot1 = fi * A.rot1 + f * B.rot1;
    rot2 = fi * A.rot2 + f * B.rot2;
    speed = fi * A.speed + f * B.speed;
}

// net375 (W3): трава по ветру мира. Было: dir1/dir2 крутятся по кругу (swing_*_rot), размах - от
// WindStrengthFactor (выброс - swing_fast). Стало: качание - вдоль ветра мира, размах - от его силы
// (3 м/с - как было, 15 м/с - втрое), чуть кругового - чтобы трава не ходила строем; наклон по
// ветру (wind_bias) - от силы с порывом (порыв клонит). Выброс - сверху, как было.
// r__detail_wind 0 - как было (и без примятия - r__detail_trample).
void CDetailManager::hw_Wind(float tm_rot1, float tm_rot2, Fvector4& dir1, Fvector4& dir2)
{
    Fvector4 c1, c2;
    c1.set(_sin(tm_rot1), 0, _cos(tm_rot1), 0);
    c2.set(_sin(tm_rot2), 0, _cos(tm_rot2), 0);
    m_wind_bias.set(0, 0, 0, 0);
    m_wind_tempo = 1.f;
    for (Fvector4& b : m_benders)
        b.set(0, 0, 0, 0);
#ifndef _EDITOR
    const RenderWind w = RHost().WorldWind();
    if (ps_r__detail_wind > 0.f && w.valid)
    {
        const float scale = std::clamp(0.35f + 0.65f * w.speed / 3.f, 0.35f, 3.f) * ps_r__detail_wind;
        const auto along = [&](const Fvector4& circle, float amp) {
            Fvector d;
            d.set(w.dir.x + 0.35f * circle.x, 0.f, w.dir.z + 0.35f * circle.z);
            d.normalize_safe();
            return Fvector4().set(d.x * amp * scale, 0.f, d.z * amp * scale, 0.f);
        };
        dir1 = along(c1, swing_current.amp1);
        dir2 = along(c2, swing_current.amp2);
        // наклон: 2 м/с - 1 см на метр высоты, 10 м/с - 12 см, 20 м/с - 40 см (предел)
        const float lean = std::min(0.004f * w.speed + 0.0008f * w.speed * w.speed, 0.4f) * ps_r__detail_wind;
        m_wind_bias.set(w.dir.x * lean, 0.f, w.dir.z * lean, 0.f);
        // net376: и частота - прогон 30.09: «колышется, но на скорость не влияет, только на размах».
        // 2 м/с - x0.84 (как было), 10 м/с - x1.8, 20 м/с - x3; порыв ускоряет
        m_wind_tempo = w.tempo();
    }
    else
#endif
    {
        dir1 = c1.normalize().mul(swing_current.amp1);
        dir2 = c2.normalize().mul(swing_current.amp2);
    }
#ifndef _EDITOR
    // примятие: кто рядом с камерой (дальше 40 м не видно)
    if (ps_r__detail_trample > 0.f)
    {
        m_wind_bias.w = ps_r__detail_trample;
        RHost().GrassBenders(RHost().View().vCameraPosition, 40.f, m_benders, detail_benders);
    }
#endif
}

void CDetailManager::hw_SetWind(CBackend& cmd_list) const
{
    static shared_str strWindBias("wind_bias");
    static shared_str strBenders("benders");
    cmd_list.set_c(strWindBias, m_wind_bias);
    for (u32 i = 0; i < detail_benders; ++i)
        cmd_list.set_ca(strBenders, i, m_benders[i]);
}
//---------------------------------------------------

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
// XXX stats: add to statistics
CDetailManager::CDetailManager() : xrc("detail manager")
{
    ZoneScoped;

    dtFS = nullptr;
    dtSlots = nullptr;
    soft_Geom = nullptr;
    hw_Geom = nullptr;
    hw_BatchSize = 0;
    m_time_rot_1 = 0;
    m_time_rot_2 = 0;
    m_time_pos = 0;
    m_global_time_old = 0;

    // KD: variable detail radius
    dm_size = dm_current_size;
    dm_cache_line = dm_current_cache_line;
    dm_cache1_line = dm_current_cache1_line;
    dm_cache_size = dm_current_cache_size;
    dm_fade = dm_current_fade;
    ps_r__Detail_density = ps_current_detail_density;
    ps_current_detail_height = ps_r__Detail_height;
    cache_level1 = (CacheSlot1**)xr_malloc(dm_cache1_line * sizeof(CacheSlot1*));
    for (u32 i = 0; i < dm_cache1_line; ++i)
    {
        cache_level1[i] = (CacheSlot1*)xr_malloc(dm_cache1_line * sizeof(CacheSlot1));
        for (u32 j = 0; j < dm_cache1_line; ++j)
            new(&cache_level1[i][j]) CacheSlot1();
    }
    cache = (Slot***)xr_malloc(dm_cache_line * sizeof(Slot**));
    for (u32 i = 0; i < dm_cache_line; ++i)
        cache[i] = (Slot**)xr_malloc(dm_cache_line * sizeof(Slot*));

    cache_pool = (Slot *)xr_malloc(dm_cache_size * sizeof(Slot));

    for (u32 i = 0; i < dm_cache_size; ++i)
        new(&cache_pool[i]) Slot();
    /*
    CacheSlot1 cache_level1[dm_cache1_line][dm_cache1_line];
    Slot* cache [dm_cache_line][dm_cache_line]; // grid-cache itself
    Slot cache_pool [dm_cache_size]; // just memory for slots
    */
}

CDetailManager::~CDetailManager()
{
    ZoneScoped;

    for (u32 i = 0; i < dm_cache_size; ++i)
        cache_pool[i].~Slot();
    xr_free(cache_pool);

    for (u32 i = 0; i < dm_cache_line; ++i)
        xr_free(cache[i]);
    xr_free(cache);

    for (u32 i = 0; i < dm_cache1_line; ++i)
    {
        for (u32 j = 0; j < dm_cache1_line; ++j)
            cache_level1[i][j].~CacheSlot1();
        xr_free(cache_level1[i]);
    }
    xr_free(cache_level1);
}

#ifndef _EDITOR

/*
void dump(CDetailManager::vis_list& lst)
{
    for (int i = 0; i<lst.size(); i++)
    {
        Msg("%8x / %8x / %8x",  lst[i]._M_start, lst[i]._M_finish, lst[i]._M_end_of_storage._M_data);
    }
}
*/
void CDetailManager::Load()
{
    ZoneScoped;

    // Open file stream
    if (!FS.exist("$level$", "level.details"))
    {
        dtFS = nullptr;
        return;
    }

    string_path fn;
    FS.update_path(fn, "$level$", "level.details");
    dtFS = FS.r_open(fn);

    // Header
    dtFS->r_chunk_safe(0, &dtH, sizeof(dtH));
    R_ASSERT(dtH.version() == DETAIL_VERSION);
    u32 m_count = dtH.object_count();
    objects.reserve(m_count);

    // Models
    IReader* m_fs = dtFS->open_chunk(1);
    for (u32 m_id = 0; m_id < m_count; m_id++)
    {
        CDetail* dt = xr_new<CDetail>();
        IReader* S = m_fs->open_chunk(m_id);
        dt->Load(S);
        objects.push_back(dt);
        S->close();
    }
    m_fs->close();

    // Get pointer to database (slots)
    IReader* m_slots = dtFS->open_chunk(2);
    dtSlots = (DetailSlot*)m_slots->pointer();
    m_slots->close();

    // Initialize 'vis' and 'cache'
    for (u32 i = 0; i < 3; ++i)
    {
        m_visibles[i].resize(objects.size());
        m_visibles_packed[i].resize(objects.size());
    }
    cache_Initialize();

    // Make dither matrix
    bwdithermap(2, dither);

    // net780: карта травы вдали - ресурс уровня, строится всегда (общий набор ресурсов: конвейер меняется на лету,
    // читают её только шейдеры «нового»)
    dg_grass_far_build(); // net459
    {
        // net513: низины уровня для тумана - 10-я перцентиль основания слотов с травой (вода и берега, без крыш)
        dg_ground_valid = false;
        xr_vector<float> ys;
        const u32 n = dtH.x_size() * dtH.z_size();
        ys.reserve(n / 4);
        for (u32 i = 0; i < n; ++i)
        {
            const DetailSlot& DS = dtSlots[i];
            if (DS.id0 != DetailSlot::ID_Empty || DS.id1 != DetailSlot::ID_Empty || DS.id2 != DetailSlot::ID_Empty ||
                DS.id3 != DetailSlot::ID_Empty)
                ys.push_back(DS.r_ybase());
        }
        if (ys.size() > 16)
        {
            const size_t k = ys.size() / 10;
            std::nth_element(ys.begin(), ys.begin() + k, ys.end());
            dg_ground_low = ys[k];
            dg_ground_valid = true;
            Msg("* dg: ground low (fog base) %.1f m over %zu grass slots", dg_ground_low, ys.size());
        }
    }

    // Hardware specific optimizations
    if (UseVS())
        hw_Load();
    else
        soft_Load();

    // swing desc
    // normal
    swing_desc[0].amp1 = pSettings->r_float("details", "swing_normal_amp1");
    swing_desc[0].amp2 = pSettings->r_float("details", "swing_normal_amp2");
    swing_desc[0].rot1 = pSettings->r_float("details", "swing_normal_rot1");
    swing_desc[0].rot2 = pSettings->r_float("details", "swing_normal_rot2");
    swing_desc[0].speed = pSettings->r_float("details", "swing_normal_speed");
    // fast
    swing_desc[1].amp1 = pSettings->r_float("details", "swing_fast_amp1");
    swing_desc[1].amp2 = pSettings->r_float("details", "swing_fast_amp2");
    swing_desc[1].rot1 = pSettings->r_float("details", "swing_fast_rot1");
    swing_desc[1].rot2 = pSettings->r_float("details", "swing_fast_rot2");
    swing_desc[1].speed = pSettings->r_float("details", "swing_fast_speed");
}
#endif
namespace
{
// net802: >0 - поток исполняет задачу кэша/видимости травы (с вложенными украденными задачами)
thread_local int s_in_detail_calc = 0;
struct DetailCalcScope
{
    DetailCalcScope() { ++s_in_detail_calc; }
    ~DetailCalcScope() { --s_in_detail_calc; }
};
}

bool CDetailManager::WaitCalc()
{
    // После ожидания указатель обнуляем: объект задачи планировщик
    // переиспользует, и второй Wait по нему ждал бы чужую.
    Task* task = m_calc_task.load(std::memory_order_acquire);
    if (!task)
        return true;
    if (s_in_detail_calc > 0)
    {
        // net802: зависание 13.10 (кадр 34391): UpdateVisibleM ждёт свой parallel_for, Wait крадёт
        // каскад солнца, тот в Render ждёт эту же задачу - она выше по стеку этого же потока
        static bool s_logged = false;
        if (!s_logged)
        {
            s_logged = true;
            Msg("! details: Render() inside own calc task (stolen sun cascade) - grass skipped in this pass");
        }
        return false;
    }
    TaskScheduler->Wait(*task);
    // обнуляет только тот, кто ждал именно эту задачу: иначе мог бы стереть уже новую
    m_calc_task.compare_exchange_strong(task, nullptr, std::memory_order_acq_rel);
    return true;
}

void CDetailManager::Unload()
{
    ZoneScoped;
    // Задача кэша могла быть раздана этим же кадром - Device.OnCameraUpdated
    // зовётся и из актёра посреди FrameMove, - а смена уровня разбирает
    // менеджер до того, как Render() её дождётся: ACCESS_VIOLATION в
    // cache_Decompress на рабочем потоке при jump_to_level.
    WaitCalc();
    if (m_dg_grass_far._get())
        m_dg_grass_far->surface_set(nullptr); // net459
    m_dg_grass_far = nullptr;
    dg_grass_far_params = {};
    if (m_dg_ground_h._get())
        m_dg_ground_h->surface_set(nullptr); // net1053
    m_dg_ground_h = nullptr;
    m_dg_ground_tried = false;
    dg_ground_h_params = {};
    dg::grass_gpu_release(); // net503
    m_dg_gpu_tried = m_dg_gpu_ok = false;
    dg_ground_valid = false; // net513
    m_dg_gpu_time = 0;
    if (UseVS())
        hw_Unload();
    else
        soft_Unload();

    for (CDetail* detailObject : objects)
    {
        detailObject->Unload();
        xr_delete(detailObject);
    }

    objects.clear();
    m_visibles[0].clear();
    m_visibles[1].clear();
    m_visibles[2].clear();
    for (auto& packed : m_visibles_packed)
        packed.clear();
    FS.r_close(dtFS);
}

extern ECORE_API float r_ssaDISCARD;

namespace
{
// net455: устойчивый хэш куста по его позиции (0..1) - один и тот же куст остаётся/уходит при прореживании
float detail_lod_hash(float x, float z)
{
    u32 a = u32(s32(floorf(x * 16.f))) * 73856093u ^ u32(s32(floorf(z * 16.f))) * 19349663u;
    a ^= a >> 13;
    a *= 0x5bd1e995u;
    a ^= a >> 15;
    return float(a & 0xffffffu) / 16777216.f;
}
} // namespace

void CDetailManager::UpdateVisibleM()
{
    ZoneScoped;

    for (int i = 0; i != 3; ++i)
    {
        for (auto& vis : m_visibles[i])
            vis.clear();
        for (auto& packed : m_visibles_packed[i])
            packed.clear();
    }

    CFrustum View;
    View.CreateFromMatrix(RHost().View().mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    float fade_limit = dm_fade;
    fade_limit = fade_limit * fade_limit;
    float fade_start = 1.f;
    fade_start = fade_start * fade_start;
    float fade_range = fade_limit - fade_start;
    float r_ssaCHEAP = 16 * r_ssaDISCARD;

    // net455: прореживание вдали
    const float lod_dist = ps_r__detail_lod_dist;
    const float lod_dist2 = lod_dist * lod_dist;
    const float lod_widen = std::max(ps_r__detail_lod_widen, 1.f);
    const float lod_min = std::clamp(ps_r__detail_lod_min, 0.01f, 1.f);

    // Initialize 'vis' and 'cache'
    // Collect objects for rendering
    RImplementation.BasicStats.DetailVisibility.Begin();

    // net346: строки кэша (_mz) - параллельно на воркерах. На радиусе 200 этот обход -
    // ~1,5 мс одного воркера (десятки тысяч слотов: отсечение, HOM, раскладка кустов), и при
    // 140-160 fps основной поток ждал его в Render (details_wait 0,3-0,6 мс). Слоты у строк
    // свои, пишет каждая только в свои слоты и в свою строку m_vis_rows.
    const u32 frame = RHost().Frame().dwFrame;
    m_vis_rows.resize(dm_cache1_line);
    xr_parallel_for(TaskRange<u32>(0, dm_cache1_line), [&](const TaskRange<u32>& range)
    {
        for (u32 _mz = range.begin(); _mz != range.end(); ++_mz)
        {
            auto& row = m_vis_rows[_mz];
            row.clear();
            for (u32 _mx = 0; _mx < dm_cache1_line; _mx++)
            {
                CacheSlot1& MS = cache_level1[_mz][_mx];
                if (MS.empty)
                {
                    continue;
                }
                u32 mask = 0xff;
                u32 res = View.testSAABB(MS.vis.sphere.P, MS.vis.sphere.R, MS.vis.box.data(), mask);
                if (fcvNone == res)
                {
                    continue; // invisible-view frustum
                }
                // test slots

                u32 dwCC = dm_cache1_count * dm_cache1_count;

                for (u32 _i = 0; _i < dwCC; _i++)
                {
                    Slot* PS = *MS.slots[_i];
                    Slot& S = *PS;

                    //if (_i+1<dwCC);
                    //    _mm_prefetch((char*)*MS.slots[_i+1], _MM_HINT_T1);

                    // if slot empty - continue
                    if (S.empty)
                    {
                        continue;
                    }

                    // if upper test = fcvPartial - test inner slots
                    if (fcvPartial == res)
                    {
                        u32 _mask = mask;
                        u32 _res = View.testSAABB(S.vis.sphere.P, S.vis.sphere.R, S.vis.box.data(), _mask);
                        if (fcvNone == _res)
                        {
                            continue; // invisible-view frustum
                        }
                    }
#ifndef _EDITOR
                    if (!RImplementation.HOM.visible(S.vis))
                    {
                        continue; // invisible-occlusion
                    }
#endif
                    // Add to visibility structures
                    if (frame > S.frame)
                    {
                        // Calc fade factor (per slot)
                        float dist_sq = EYE.distance_to_sqr(S.vis.sphere.P);
                        if (dist_sq > fade_limit)
                            continue;
                        float alpha = (dist_sq < fade_start) ? 0.f : (dist_sq - fade_start) / fade_range;
                        float alpha_i = 1.f - alpha;
                        float dist_sq_rcp = 1.f / dist_sq;

                        // net455: доля оставляемых кустов слота и расширение оставшихся (покрытие ~ keep * widen^2)
                        const float keep = (lod_dist > 0.f && dist_sq > lod_dist2) ?
                            std::max(lod_dist2 * dist_sq_rcp, lod_min) : 1.f;
                        const float widen = keep < 1.f ? std::min(1.f / _sqrt(keep), lod_widen) : 1.f;

                        // net346: строки идут параллельно, общий ::Random не потокобезопасен -
                        // тот же разброс 15..30 кадров из координат слота и кадра
                        const u32 jitter = (u32(S.sx) * 73856093u ^ u32(S.sz) * 19349663u ^ frame) % 16u;
                        S.frame = frame + 15 + jitter;
                        for (int sp_id = 0; sp_id < dm_obj_in_slot; sp_id++)
                        {
                            SlotPart& sp = S.G[sp_id];
                            if (sp.id == DetailSlot::ID_Empty)
                                continue;

                            sp.r_items[0].clear();
                            sp.r_items[1].clear();
                            sp.r_items[2].clear();
                            sp.r_packed[0].clear();
                            sp.r_packed[1].clear();
                            sp.r_packed[2].clear();

                            float R = objects[sp.id]->bv_sphere.R;
                            float Rq_drcp = R * R * dist_sq_rcp; // reordered expression for 'ssa' calc

                            // net506: у вида в слоте всегда остаётся куст с наименьшим хэшем - мелкое пятно (3-5
                            // кустов) вдали не пропадает целиком; остальное прореживание - как в net455
                            float h_min = 2.f;
                            if (keep < 1.f && ps_r__detail_lod_keep_one)
                                for (const auto* it : sp.items)
                                    h_min = std::min(h_min, detail_lod_hash(it->mRotY._41, it->mRotY._43));

                            for(auto& siIT : sp.items)
                            {
                                SlotItem& Item = *siIT;
                                float lod_k = 1.f;
                                if (keep < 1.f)
                                {
                                    // куст уходит, когда хэш выше доли; у порога (нижние 20% доли) - сжимается к нулю,
                                    // а не пропадает разом
                                    const float h = detail_lod_hash(Item.mRotY._41, Item.mRotY._43);
                                    if (h == h_min)
                                        lod_k = 1.f; // net506: представитель вида в слоте
                                    else if (h >= keep)
                                        continue;
                                    else
                                        lod_k = std::min((keep - h) / (0.2f * keep), 1.f);
                                }
                                float scale = Item.scale_calculated = Item.scale * alpha_i * lod_k;
                                const float scale_w = scale * widen; // net455: ширина (x, z), высота - scale
                                float ssa = scale_w * scale * Rq_drcp;
                                if (ssa < r_ssaDISCARD)
                                {
                                    continue;
                                }
                                u32 vis_id = 0;
                                if (ssa > r_ssaCHEAP)
                                    vis_id = Item.vis_ID;

                                sp.r_items[vis_id].push_back(siIT);

                                // net345: константы экземпляра - как в hw_Render_dump (3x4 матрица с
                                // масштабом, затем цвет: солнце x3, полусфера)
                                const Fmatrix& M = Item.mRotY;
                                auto& packed = sp.r_packed[vis_id];
                                // net455: локальные x, z (столбцы 1, 3) - шире на widen, y - как было
                                packed.push_back({ M._11 * scale_w, M._21 * scale, M._31 * scale_w, M._41 });
                                packed.push_back({ M._12 * scale_w, M._22 * scale, M._32 * scale_w, M._42 });
                                packed.push_back({ M._13 * scale_w, M._23 * scale, M._33 * scale_w, M._43 });
                                packed.push_back({ Item.c_sun, Item.c_sun, Item.c_sun, Item.c_hemi });

                                // 2 visible[vis_id][sp.id].push_back(&Item);
                            }
                        }
                    }
                    for (int sp_id = 0; sp_id < dm_obj_in_slot; sp_id++)
                    {
                        SlotPart& sp = S.G[sp_id];
                        if (sp.id != DetailSlot::ID_Empty)
                            row.push_back(&sp); // net346: в m_visibles - после всех строк, по порядку
                    }
                }
            }
        }
    });

    for (u32 _mz = 0; _mz < dm_cache1_line; _mz++)
    {
        for (SlotPart* sp : m_vis_rows[_mz])
        {
            for (int k = 0; k < 3; ++k)
            {
                if (sp->r_items[k].empty())
                    continue;
                m_visibles[k][sp->id].push_back(&sp->r_items[k]);
                m_visibles_packed[k][sp->id].push_back(&sp->r_packed[k]); // net345
            }
        }
    }
    RImplementation.BasicStats.DetailVisibility.End();
}

bool CDetailManager::UseVS() const
{
    return HW.Caps.geometry_major >= 1 && !RImplementation.o.ffp;
}

void CDetailManager::Render(CBackend& cmd_list)
{
    RPHASE_CENSUS_DRAW("details", cmd_list); // net335, net336: + вызовы
    if (lw::level_hidden()) // mm11 (LW7a): мир библиотеки - локация, травы уровня игры под ним нет
        return;
#ifndef _EDITOR
    if (nullptr == dtFS)
        return;
    if (!RHost().DeviceFlags().is(rsDrawDetails))
        return;
#endif

    ZoneScoped;

    // net343: трава по частям - ожидание расчёта видимости на воркере и отправка
    {
        RPHASE_CENSUS("details_wait");
        if (!WaitCalc())
            return; // net802
    }

    RImplementation.BasicStats.DetailRender.Begin();
    RHost().ShaderConstants().m_blender_mode.w = 1.0f; //--#SM+#-- Флаг начала рендера травы [begin of grass render]

#ifndef _EDITOR
    float factor = RHost().Environment().WindStrengthFactor();
#else
    float factor = 0.3f;
#endif
    swing_current.lerp(swing_desc[0], swing_desc[1], factor);

    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_xform_world(Fidentity);
    {
        RPHASE_CENSUS("details_submit");
        // net344: BasicStats.DetailCount обнуляется в каждом hw_Render_dump - считаем сами (DX11)
        m_frame_instances = 0;
        if (UseVS())
            hw_Render(cmd_list);
        else
            soft_Render();
        if (frame_census::enabled()) // net343: кустов травы за кадр
            frame_census::add_count(g_rphase ? g_rphase : "rp_none", "details_inst", m_frame_instances);
    }
    cmd_list.set_CullMode(CULL_CCW);

    RHost().ShaderConstants().m_blender_mode.w = 0.0f; //--#SM+#-- Флаг конца рендера травы [end of grass render]
    RImplementation.BasicStats.DetailRender.End();
}

void CDetailManager::DispatchMTCalc()
{
    // Одна задача в полёте: вторая раздача до Render() (камеру обновляют и
    // актёр, и кадр) иначе теряла бы указатель на первую.
    WaitCalc();
    if (dg_gpu_drawing())
        return; // net508: трава с GPU - кэш и видимость на ЦП не нужны
    // net802: создаём, запоминаем, потом ставим в очередь - иначе воркер мог бы прийти в Render
    // раньше, чем указатель записан, и не дождаться
    Task& calc = TaskScheduler->CreateTask([this]
    {
        DetailCalcScope calc_scope; // net802
#ifndef _EDITOR
        if (nullptr == RImplementation.Details)
            return; // possibly deleted
        if (nullptr == dtFS)
            return;
        if (!RHost().DeviceFlags().is(rsDrawDetails))
            return;
#endif

        ZoneScoped;

        EYE = RHost().View().vCameraPosition;

        const int s_x = iFloor(EYE.x / dm_slot_size + .5f);
        const int s_z = iFloor(EYE.z / dm_slot_size + .5f);

        // net343: на воркере - в перепись семьёй details (+w)
        {
            frame_census::Scope census("details", "cache_update");
            RImplementation.BasicStats.DetailCache.Begin();
            cache_Update(s_x, s_z, EYE);
            RImplementation.BasicStats.DetailCache.End();
        }
        {
            frame_census::Scope census("details", "visible");
            UpdateVisibleM();
        }
    });
    m_calc_task.store(&calc, std::memory_order_release);
    TaskScheduler->PushTask(calc);
}
// net459 (G2): трава в цвете земли
DgGrassFar dg_grass_far_params;
DgGroundH dg_ground_h_params; // net1053

namespace
{
// средний цвет куста по его текстуре: мип до 512 (атлас уровня - вырезки малые), только в uv-прямоугольнике модели, вес - альфа (прозрачное
// вокруг травинок не в счёт). false - не вышло (нет файла, формат)
bool dg_detail_color(const CDetail& d, Fvector& out, string256& why)
{
    why[0] = 0;
    pcstr tex_name = nullptr;
    // первая «настоящая» текстура в любом элементе/проходе шейдера (не $user$ и не цели)
    for (u32 e = 0; d.shader._get() && e < std::size(d.shader->E) && !tex_name; ++e)
    {
        const ShaderElement* E = d.shader->E[e]._get();
        if (!E)
            continue;
        for (u32 p = 0; p < E->passes.size() && !tex_name; ++p)
        {
            const auto& T = E->passes[p]->T;
            if (!T._get())
                continue;
            for (const auto& [stage, tex] : *T)
            {
                if (tex._get() && tex->cName.size() && tex->cName.c_str()[0] != '$')
                {
                    tex_name = tex->cName.c_str();
                    break;
                }
            }
        }
    }
    if (!tex_name)
    {
        xr_strcpy(why, "no texture in shader pass");
        return false;
    }
    string_path fn;
    // атлас деталей - текстура уровня (levels\<уровень>\build_details.dds), иначе - общие текстуры
    if (!FS.exist(fn, "$level$", tex_name, ".dds") && !FS.exist(fn, "$game_textures$", tex_name, ".dds"))
    {
        xr_sprintf(why, "'%s.dds' not found ($level$, $game_textures$)", tex_name);
        return false;
    }
    IReader* S = FS.r_open(fn);
    if (!S)
    {
        xr_sprintf(why, "'%s' not opened", fn);
        return false;
    }
    DirectX::TexMetadata meta;
    DirectX::ScratchImage img;
    const HRESULT hr = DirectX::LoadFromDDSMemory(static_cast<const u8*>(S->pointer()), S->length(),
        DirectX::DDS_FLAGS_PERMISSIVE, &meta, img);
    FS.r_close(S);
    if (FAILED(hr))
    {
        xr_sprintf(why, "'%s' DDS load failed 0x%08x", tex_name, u32(hr));
        return false;
    }
    size_t mip = 0;
    while (mip + 1 < meta.mipLevels && std::max(meta.width >> mip, meta.height >> mip) > 512)
        ++mip;
    const DirectX::Image* src = img.GetImage(mip, 0, 0);
    if (!src)
        return false;
    DirectX::ScratchImage rgba;
    HRESULT cr = DirectX::IsCompressed(src->format) ?
        DirectX::Decompress(*src, DXGI_FORMAT_R8G8B8A8_UNORM, rgba) :
        DirectX::Convert(*src, DXGI_FORMAT_R8G8B8A8_UNORM, DirectX::TEX_FILTER_DEFAULT, 0.5f, rgba);
    if (FAILED(cr) || !rgba.GetImage(0, 0, 0))
    {
        xr_sprintf(why, "'%s' decode failed 0x%08x (format %u)", tex_name, u32(cr), u32(src->format));
        return false;
    }
    const DirectX::Image& im = *rgba.GetImage(0, 0, 0);

    // uv-прямоугольник модели (детали - вырезка из атласа)
    float u0 = 1.f, v0 = 1.f, u1 = 0.f, v1 = 0.f;
    for (u32 i = 0; i < d.number_vertices; ++i)
    {
        u0 = std::min(u0, d.vertices[i].u); u1 = std::max(u1, d.vertices[i].u);
        v0 = std::min(v0, d.vertices[i].v); v1 = std::max(v1, d.vertices[i].v);
    }
    if (u1 <= u0 || v1 <= v0)
        u0 = v0 = 0.f, u1 = v1 = 1.f;
    const auto wrap = [](float t) { return t - std::floor(t); };
    const int W = int(im.width), H = int(im.height);
    const int x0 = std::clamp(int(wrap(u0) * W), 0, W - 1), y0 = std::clamp(int(wrap(v0) * H), 0, H - 1);
    const int nx = std::clamp(int((u1 - u0) * W + 0.5f), 1, W), ny = std::clamp(int((v1 - v0) * H + 0.5f), 1, H);
    double r = 0, g = 0, b = 0, w = 0;
    for (int y = 0; y < ny; ++y)
    {
        const u8* row = im.pixels + size_t((y0 + y) % H) * im.rowPitch;
        for (int x = 0; x < nx; ++x)
        {
            const u8* p = row + size_t((x0 + x) % W) * 4;
            // только непрозрачное: края травинок (полупрозрачные) в атласе тёмные и тянут цвет вниз
            const double a = p[3] >= 128 ? 1.0 : 0.0;
            r += p[0] * a; g += p[1] * a; b += p[2] * a; w += a;
        }
    }
    if (w < 1.0)
    {
        xr_sprintf(why, "'%s' uv box %.2f..%.2f x %.2f..%.2f fully transparent", tex_name, u0, u1, v0, v1);
        return false;
    }
    out.set(float(r / w / 255.0), float(g / w / 255.0), float(b / w / 255.0));
    return true;
}
} // namespace

void CDetailManager::dg_grass_far_build()
{
    dg_grass_far_params = {};
    if (!dtSlots || objects.empty())
        return;
    const u32 sx = dtH.x_size(), sz = dtH.z_size();
    if (!sx || !sz || sx > 8192 || sz > 8192)
        return;

    // цвет каждого вида травы
    xr_vector<Fvector> colors(objects.size());
    xr_vector<u8> has(objects.size(), 0);
    u32 got = 0;
    for (u32 i = 0; i < objects.size(); ++i)
    {
        string256 why;
        if (objects[i] && dg_detail_color(*objects[i], colors[i], why))
        {
            has[i] = 1;
            ++got;
        }
        else if (i < 4)
            Msg("! dg: grass far - detail %u: %s", i, why[0] ? why : "no object");
    }
    if (!got)
    {
        Msg("! dg: grass far - no detail colors (textures not read)");
        return;
    }

    // слот -> rgb (средний по видам с весом плотности), a - плотность (сумма долей видов, до 1)
    DirectX::ScratchImage img;
    if (FAILED(img.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, sx, sz, 1, 1)))
        return;
    const DirectX::Image& im = *img.GetImage(0, 0, 0);
    u32 filled = 0;
    double sum_a = 0, sum_r = 0, sum_g = 0, sum_b = 0;
    for (u32 z = 0; z < sz; ++z)
    {
        u8* row = im.pixels + size_t(z) * im.rowPitch;
        for (u32 x = 0; x < sx; ++x)
        {
            DetailSlot& DS = dtSlots[z * sx + x];
            float r = 0, g = 0, b = 0, w = 0;
            for (u32 k = 0; k < 4; ++k)
            {
                const u32 id = DS.r_id(k);
                if (id == DetailSlot::ID_Empty || id >= objects.size() || !has[id])
                    continue;
                const DetailPalette& P = DS.palette[k];
                const float dens = float(P.a0 + P.a1 + P.a2 + P.a3) / 60.f;
                r += colors[id].x * dens; g += colors[id].y * dens; b += colors[id].z * dens; w += dens;
            }
            u8* p = row + size_t(x) * 4;
            if (w > 0.f)
            {
                p[0] = u8(std::clamp(r / w, 0.f, 1.f) * 255.f + 0.5f);
                p[1] = u8(std::clamp(g / w, 0.f, 1.f) * 255.f + 0.5f);
                p[2] = u8(std::clamp(b / w, 0.f, 1.f) * 255.f + 0.5f);
                p[3] = u8(std::clamp(w, 0.f, 1.f) * 255.f + 0.5f);
                ++filled;
                sum_a += std::min(w, 1.f);
                sum_r += r / w; sum_g += g / w; sum_b += b / w;
            }
            else
                p[0] = p[1] = p[2] = p[3] = 0;
        }
    }
    DirectX::ScratchImage mips;
    const bool with_mips = SUCCEEDED(DirectX::GenerateMipMaps(*img.GetImage(0, 0, 0), DirectX::TEX_FILTER_BOX, 0, mips));
    const DirectX::ScratchImage& use = with_mips ? mips : img;
    rhi::Resource* tex = nullptr;
    // net797 (A3.5.1): через общее создание (Diligent)
    if (FAILED(CreateTextureFromImage(use, &tex, "$user$grass_far")) || !tex)
    {
        Msg("! dg: grass far - texture %ux%u not created", sx, sz);
        return;
    }
    m_dg_grass_far.create("$user$grass_far");
    m_dg_grass_far->surface_set(static_cast<rhi::Texture*>(tex));
    _RELEASE(tex);

    // мир -> uv: слот sx_w покрывает [sx_w*2, sx_w*2+2), индекс в базе = sx_w + offs (QueryDB)
    dg_grass_far_params.su = 1.f / (dm_slot_size * float(sx));
    dg_grass_far_params.ou = float(dtH.x_offs()) / float(sx);
    dg_grass_far_params.sv = 1.f / (dm_slot_size * float(sz));
    dg_grass_far_params.ov = float(dtH.z_offs()) / float(sz);
    dg_grass_far_params.valid = true;
    Msg("* dg: grass far %ux%u slots, %u with grass, %u/%u detail colors", sx, sz, filled, got, u32(objects.size()));
    if (filled)
        Msg("* dg: grass far mean density %.3f, mean color %.2f %.2f %.2f", sum_a / filled, sum_r / filled,
            sum_g / filled, sum_b / filled);
    for (u32 i = 0; i < objects.size(); ++i)
        if (has[i])
            Msg("* dg: grass far detail %u color %.2f %.2f %.2f", i, colors[i].x, colors[i].y, colors[i].z);
}

// net1053: карта высот земли уровня для луж: растр обращённых вверх (|n.y| > 0,6) непроходимых треугольников коллизии на
// сетку 1 м (слот 2 м x 2); в тексселе - самый низкий (пол под крышей и потолком - ниже; шейдер сверяет с высотой точки,
// чужие высоты отбрасывает). Пустые тексели - от соседей. R16_UNORM по [ymin, ymax], мипы - сглаженная земля
void CDetailManager::dg_ground_h_frame()
{
    if (m_dg_ground_tried || !dtSlots || !RHost().ObjectSpace().GetStaticModel())
        return;
    m_dg_ground_tried = true;
    dg_ground_h_build();
}

void CDetailManager::dg_ground_h_build()
{
    ZoneScopedN("dg_ground_h_build");
    const auto t0 = std::chrono::steady_clock::now();
    dg_ground_h_params = {};
    auto make = [&](const DirectX::ScratchImage& img) {
        rhi::Resource* tex = nullptr;
        if (FAILED(CreateTextureFromImage(img, &tex, "$user$ground_h")) || !tex)
            return false;
        m_dg_ground_h.create("$user$ground_h");
        m_dg_ground_h->surface_set(static_cast<rhi::Texture*>(tex));
        _RELEASE(tex);
        return true;
    };
    auto fallback = [&](const char* why) {
        Msg("! dg: ground height - %s", why);
        DirectX::ScratchImage img;
        if (SUCCEEDED(img.Initialize2D(DXGI_FORMAT_R16_UNORM, 1, 1, 1, 1)))
        {
            *reinterpret_cast<u16*>(img.GetImage(0, 0, 0)->pixels) = 0;
            make(img);
        }
    };
    const u32 sx = dtH.x_size(), sz = dtH.z_size();
    const CDB::MODEL* model = RHost().ObjectSpace().GetStaticModel();
    CDB::TRI* tris = RHost().ObjectSpace().GetStaticTris();
    Fvector* verts = RHost().ObjectSpace().GetStaticVerts();
    if (!sx || !sz || sx > 4096 || sz > 4096 || !model || !tris || !verts)
    {
        fallback("no level data");
        return;
    }
    const float cell = dm_slot_size * 0.5f;
    const u32 W = sx * 2, H = sz * 2;
    const float x0 = -float(dtH.x_offs()) * dm_slot_size, z0 = -float(dtH.z_offs()) * dm_slot_size;
    constexpr float kEmpty = 1e9f;
    xr_vector<float> hm(size_t(W) * H, kEmpty);
    const u32 n_tris = u32(model->get_tris_count());
    u32 used = 0;
    for (u32 t = 0; t < n_tris; ++t)
    {
        const CDB::TRI& T = tris[t];
        if (GMLib.GetMaterialByIdx(T.material)->Flags.test(SGameMtl::flPassable))
            continue;
        const Fvector& a = verts[T.verts[0]];
        const Fvector& b = verts[T.verts[1]];
        const Fvector& c = verts[T.verts[2]];
        const Fvector e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        const float nx = e1.y * e2.z - e1.z * e2.y, ny = e1.z * e2.x - e1.x * e2.z, nz = e1.x * e2.y - e1.y * e2.x;
        const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (nl < 1e-9f || std::abs(ny) < 0.6f * nl)
            continue; // стены и крутое - не земля
        const float den = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
        if (std::abs(den) < 1e-9f)
            continue;
        const float minx = std::min({a.x, b.x, c.x}), maxx = std::max({a.x, b.x, c.x});
        const float minz = std::min({a.z, b.z, c.z}), maxz = std::max({a.z, b.z, c.z});
        const int i0 = std::max(0, int(std::floor((minx - x0) / cell - 0.5f))), i1 = std::min(int(W) - 1, int(std::ceil((maxx - x0) / cell - 0.5f)));
        const int j0 = std::max(0, int(std::floor((minz - z0) / cell - 0.5f))), j1 = std::min(int(H) - 1, int(std::ceil((maxz - z0) / cell - 0.5f)));
        bool any = false;
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i)
            {
                const float px = x0 + (float(i) + 0.5f) * cell, pz = z0 + (float(j) + 0.5f) * cell;
                const float l1 = ((b.z - c.z) * (px - c.x) + (c.x - b.x) * (pz - c.z)) / den;
                const float l2 = ((c.z - a.z) * (px - c.x) + (a.x - c.x) * (pz - c.z)) / den;
                const float l3 = 1.f - l1 - l2;
                if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f)
                    continue;
                const float y = l1 * a.y + l2 * b.y + l3 * c.y;
                float& dst = hm[size_t(j) * W + i];
                dst = std::min(dst, y);
                any = true;
            }
        used += any ? 1 : 0;
    }
    // пустые тексели - от соседей (несколько проходов), остаток - средняя высота
    double sum = 0;
    size_t cnt = 0;
    for (float v : hm)
        if (v < kEmpty * 0.5f)
        {
            sum += v;
            ++cnt;
        }
    if (!cnt)
    {
        fallback("no ground triangles");
        return;
    }
    for (int pass = 0; pass < 8; ++pass)
    {
        xr_vector<float> nxt = hm;
        bool changed = false;
        for (u32 j = 0; j < H; ++j)
            for (u32 i = 0; i < W; ++i)
            {
                if (hm[size_t(j) * W + i] < kEmpty * 0.5f)
                    continue;
                float s = 0.f;
                int k = 0;
                for (int dj = -1; dj <= 1; ++dj)
                    for (int di = -1; di <= 1; ++di)
                    {
                        const int ii = int(i) + di, jj = int(j) + dj;
                        if (ii < 0 || jj < 0 || ii >= int(W) || jj >= int(H))
                            continue;
                        const float v = hm[size_t(jj) * W + ii];
                        if (v < kEmpty * 0.5f)
                        {
                            s += v;
                            ++k;
                        }
                    }
                if (k)
                {
                    nxt[size_t(j) * W + i] = s / float(k);
                    changed = true;
                }
            }
        hm.swap(nxt);
        if (!changed)
            break;
    }
    const float mean = float(sum / double(cnt));
    float ymin = 1e9f, ymax = -1e9f;
    for (float& v : hm)
    {
        if (v >= kEmpty * 0.5f)
            v = mean;
        ymin = std::min(ymin, v);
        ymax = std::max(ymax, v);
    }
    const float yr = std::max(ymax - ymin, 1.f);
    // net1371: заполнение впадин (Priority-Flood, Barnes 2014): глубина = уровень перелива - высота; лужи собираются только в
    // настоящих впадинах (вода из них некуда стечь), а не везде, где ниже сглаженной земли. Край карты - выход воды
    const auto tf = std::chrono::steady_clock::now();
    const xr::terrain::FloodResult flood = xr::terrain::priority_flood(hm.data(), int(W), int(H));
    const double flood_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tf).count();
    size_t wet = 0;
    float depth_top = 0.f;
    for (float d : flood.depth)
    {
        wet += d > 0.01f ? 1 : 0;
        depth_top = std::max(depth_top, d);
    }
    DirectX::ScratchImage img;
    if (FAILED(img.Initialize2D(DXGI_FORMAT_R16G16_UNORM, W, H, 1, 1)))
    {
        fallback("image not created");
        return;
    }
    const DirectX::Image& im = *img.GetImage(0, 0, 0);
    for (u32 j = 0; j < H; ++j)
    {
        u16* row = reinterpret_cast<u16*>(im.pixels + size_t(j) * im.rowPitch);
        for (u32 i = 0; i < W; ++i)
        {
            const size_t k = size_t(j) * W + i;
            row[i * 2] = u16(std::clamp((hm[k] - ymin) / yr, 0.f, 1.f) * 65535.f + 0.5f);
            row[i * 2 + 1] = u16(std::clamp(flood.depth[k] / kDgGroundDepthMax, 0.f, 1.f) * 65535.f + 0.5f);
        }
    }
    DirectX::ScratchImage mips;
    const bool with_mips = SUCCEEDED(DirectX::GenerateMipMaps(*img.GetImage(0, 0, 0), DirectX::TEX_FILTER_BOX, 0, mips));
    if (!make(with_mips ? mips : img))
    {
        fallback("texture not created");
        return;
    }
    dg_ground_h_params.su = 1.f / (dm_slot_size * float(sx));
    dg_ground_h_params.ou = float(dtH.x_offs()) / float(sx);
    dg_ground_h_params.sv = 1.f / (dm_slot_size * float(sz));
    dg_ground_h_params.ov = float(dtH.z_offs()) / float(sz);
    dg_ground_h_params.ymin = ymin;
    dg_ground_h_params.yrange = yr;
    dg_ground_h_params.cell = cell;
    dg_ground_h_params.valid = true;
    dg_ground_h_params.has_depth = true;
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    Msg("* dg: ground height %ux%u (%.1f m), %u triangles, y %.1f..%.1f, %.0f ms", W, H, cell, used, ymin, ymax, ms);
    Msg("* dg: ground depressions (Priority-Flood) %.1f%% of cells filled, deepest %.2f m (map keeps up to %.1f m), %.0f ms", 100.0 * double(wet) / double(hm.size()),
        depth_top, kDgGroundDepthMax, flood_ms);
}

// net503 (G4.1): карта высот земли под травой - 4x4 текселя на слот (0,5 м), высота - как луч cache_Decompress:
// сверху слота вниз, самый высокий непроходимый треугольник статики, не ниже основания слота; иначе -10000.
// Только слоты с травой; строки слотов - параллельно (свой xrXRC на задачу)
bool CDetailManager::dg_gpu_build()
{
    ZoneScopedN("dg_gpu_build");
    const auto t0 = std::chrono::steady_clock::now();
    const u32 sx = dtH.x_size(), sz = dtH.z_size();
    if (!dtSlots || !sx || !sz || sx * 4 > 16384 || sz * 4 > 16384)
        return false;
    const CDB::MODEL* model = RHost().ObjectSpace().GetStaticModel();
    CDB::TRI* tris = RHost().ObjectSpace().GetStaticTris();
    Fvector* verts = RHost().ObjectSpace().GetStaticVerts();
    if (!model || !tris || !verts)
        return false;
    const u32 hw = sx * 4;
    xr_vector<float> height(size_t(hw) * sz * 4, -10000.f);
    std::atomic<u32> slots_used{0}, texels_ok{0};
    const int offs_x = int(dtH.x_offs()), offs_z = int(dtH.z_offs());
    xr_parallel_for(TaskRange<u32>(0, sz), [&](const TaskRange<u32>& range) {
        xrXRC xrc("dg grass height");
        u32 used = 0, ok = 0;
        for (u32 z = range.begin(); z != range.end(); ++z)
        {
            for (u32 x = 0; x < sx; ++x)
            {
                const DetailSlot& DS = dtSlots[z * sx + x];
                if (DS.id0 == DetailSlot::ID_Empty && DS.id1 == DetailSlot::ID_Empty &&
                    DS.id2 == DetailSlot::ID_Empty && DS.id3 == DetailSlot::ID_Empty)
                    continue;
                ++used;
                const float x0 = float(int(x) - offs_x) * dm_slot_size;
                const float z0 = float(int(z) - offs_z) * dm_slot_size;
                const float y0 = DS.r_ybase();
                const float y1 = y0 + DS.r_yheight();
                // коробка чуть шире слота: кусты с джиттером и билинейная выборка заходят за край
                const Fvector bC{x0 + dm_slot_size * 0.5f, (y0 + y1) * 0.5f, z0 + dm_slot_size * 0.5f};
                const Fvector bD{dm_slot_size * 0.5f + 0.25f, (y1 - y0) * 0.5f + 0.1f, dm_slot_size * 0.5f + 0.25f};
                xrc.box_query(CDB::OPT_FULL_TEST, model, bC, bD);
                const size_t n = xrc.r_count();
                if (!n)
                    continue;
                for (u32 ty = 0; ty < 4; ++ty)
                    for (u32 tx = 0; tx < 4; ++tx)
                    {
                        const Fvector P{x0 + (float(tx) + 0.5f) * 0.5f, y1, z0 + (float(ty) + 0.5f) * 0.5f};
                        const Fvector dir{0.f, -1.f, 0.f};
                        float y = y0 - 5.f;
                        for (size_t t = 0; t < n; ++t)
                        {
                            const CDB::TRI& T = tris[xrc.r_begin()[t].id];
                            if (GMLib.GetMaterialByIdx(T.material)->Flags.test(SGameMtl::flPassable))
                                continue;
                            Fvector Tv[3] = {verts[T.verts[0]], verts[T.verts[1]], verts[T.verts[2]]};
                            float u, v, range_t;
                            if (CDB::TestRayTri(P, dir, Tv, u, v, range_t, TRUE) && range_t >= 0.f)
                                y = std::max(y, P.y - range_t);
                        }
                        if (y >= y0)
                        {
                            height[size_t(z * 4 + ty) * hw + x * 4 + tx] = y;
                            ++ok;
                        }
                    }
            }
        }
        slots_used += used;
        texels_ok += ok;
    });

    const u32 n_obj = std::min(u32(objects.size()), 64u);
    float min_s[64]{}, max_s[64]{}, radius[64]{};
    unsigned char no_wave[64]{};
    unsigned idx_count[64]{}, first_index[64]{}, first_vertex[64]{};
    // net508: копия 0 модели в VB/IB деталей - раскладка как в hw_Render_dump (hw_BatchSize копий на модель)
    u32 v_off = 0, i_off = 0;
    for (u32 i = 0; i < u32(objects.size()); ++i)
    {
        const CDetail& D = *objects[i];
        if (i < n_obj)
        {
            min_s[i] = D.m_fMinScale * 0.5f;
            max_s[i] = D.m_fMaxScale * 0.9f;
            no_wave[i] = D.m_Flags.is(DO_NO_WAVING) ? 1 : 0;
            radius[i] = D.bv_sphere.R;
            idx_count[i] = D.number_indices;
            first_index[i] = i_off;
            first_vertex[i] = v_off;
        }
        v_off += u32(hw_BatchSize) * D.number_vertices;
        i_off += u32(hw_BatchSize) * D.number_indices;
    }
    dg::GrassGpuInit in;
    in.slots = dtSlots;
    in.sx = sx;
    in.sz = sz;
    in.offs_x = offs_x;
    in.offs_z = offs_z;
    in.height = height.data();
    in.dither = &dither[0][0];
    in.objects = n_obj;
    in.min_scale = min_s;
    in.max_scale = max_s;
    in.no_wave = no_wave;
    in.radius = radius;
    in.index_count = idx_count;
    in.first_index = first_index;
    in.first_vertex = first_vertex;
    const bool ok = dg::grass_gpu_init(in);
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    Msg("%s dg: grass gpu height: %u slots with grass, %u/%u texels on ground, %.0f ms", ok ? "*" : "!",
        slots_used.load(), texels_ok.load(), slots_used.load() * 16, ms);
    return ok;
}

bool CDetailManager::dg_gpu_drawing() const
{
    // net776: трава с GPU - путь DG; «классика» рисует траву путём R4
    return ps_r__detail_gpu >= 2 && m_dg_gpu_ok && UseVS() && RImplementation.pipeline_new();
}

// net508 (G4.2): экземпляры кадра на GPU - основной поток, до фаз рендера (камера кадра, пирамида без дрожания TAA)
void CDetailManager::dg_gpu_generate()
{
    if (ps_r__detail_gpu < 2 || !dtFS || !dtSlots || !RHost().DeviceFlags().is(rsDrawDetails))
        return;
    if (!m_dg_gpu_tried)
    {
        if (!RHost().ObjectSpace().GetStaticModel())
            return;
        m_dg_gpu_tried = true;
        m_dg_gpu_ok = dg_gpu_build();
    }
    if (!m_dg_gpu_ok)
        return;
    const auto& view = RHost().View();
    dg::GrassGpuFrame f;
    f.cam_x = view.vCameraPosition.x;
    f.cam_y = view.vCameraPosition.y;
    f.cam_z = view.vCameraPosition.z;
    f.half_slots = int(dm_current_size);
    f.density = ps_r__Detail_density;
    f.height_scale = ps_current_detail_height;
    f.fade = dm_fade;
    f.lod_dist = ps_r__detail_lod_dist;
    f.lod_min = std::clamp(ps_r__detail_lod_min, 0.01f, 1.f);
    f.lod_widen = std::max(ps_r__detail_lod_widen, 1.f);
    f.ssa_discard = r_ssaDISCARD;
    f.ssa_cheap = 16.f * r_ssaDISCARD;
    f.edge_dither = ps_r__detail_edge > 0.f; // net511
    f.edge_start = ps_r__detail_edge;
    f.shadow_keep = ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS) ? 15.f : 0.f; // net512
    f.far_radius = ps_r__detail_clump_radius; // net909 (FP1): дальние кусты
    f.far_count = ps_r__detail_clump_count;
    f.far_width = ps_r__detail_clump_width;
    f.far_height = ps_r__detail_clump_height;
    CFrustum fr;
    Fmatrix vp = view.mFullTransform;
    fr.CreateFromMatrix(vp, FRUSTUM_P_ALL);
    f.planes = u32(std::min<size_t>(fr.p_count, 6));
    for (u32 i = 0; i < f.planes; ++i)
    {
        f.plane[i][0] = fr.planes[i].n.x;
        f.plane[i][1] = fr.planes[i].n.y;
        f.plane[i][2] = fr.planes[i].n.z;
        f.plane[i][3] = fr.planes[i].d;
    }
    dg::grass_gpu_generate(f);
}

void CDetailManager::dg_gpu_frame()
{
    if (!ps_r__detail_gpu || !dtFS || !dtSlots || !RHost().DeviceFlags().is(rsDrawDetails))
        return;
    if (!m_dg_gpu_tried)
    {
        if (!RHost().ObjectSpace().GetStaticModel())
            return; // статика ещё не загружена - позже
        m_dg_gpu_tried = true;
        m_dg_gpu_ok = dg_gpu_build();
    }
    if (!m_dg_gpu_ok)
        return;
    const u32 now = RHost().Frame().dwTimeGlobal;
    if (m_dg_gpu_time && now - m_dg_gpu_time < 2000)
        return;
    m_dg_gpu_time = now ? now : 1;

    const Fvector& cam = RHost().View().vCameraPosition;
    dg::GrassGpuFrame f;
    f.cam_x = cam.x;
    f.cam_z = cam.z;
    f.half_slots = int(dm_current_size);
    f.density = ps_r__Detail_density;
    f.height_scale = ps_current_detail_height;
    f.report = true;
    dg::grass_gpu_count(f);

    // сверка: кусты кэша ЦП (распакованные слоты квадрата кэша) - тем же кадром, что запуск на GPU
    u32 bushes = 0, ready = 0, pending = 0;
    int min_x = INT_MAX, max_x = INT_MIN, min_z = INT_MAX, max_z = INT_MIN;
    for (u32 i = 0; i < dm_current_cache_line; ++i)
        for (u32 j = 0; j < dm_current_cache_line; ++j)
        {
            const Slot* S = cache[i][j];
            if (!S || S->empty)
                continue;
            if (S->type != stReady)
            {
                ++pending;
                continue;
            }
            ++ready;
            for (const SlotPart& part : S->G)
                bushes += u32(part.items.size());
            min_x = std::min(min_x, S->sx);
            max_x = std::max(max_x, S->sx);
            min_z = std::min(min_z, S->sz);
            max_z = std::max(max_z, S->sz);
        }
    DiagMsg("~ dg: grass cpu: %u bushes in %u ready slots (%u pending), slots x %d..%d z %d..%d, camera slot (%d,%d)",
        bushes, ready, pending, min_x, max_x, min_z, max_z, int(std::floor(cam.x / dm_slot_size)),
        int(std::floor(cam.z / dm_slot_size)));
}

} // namespace xray::render::RENDER_NAMESPACE
