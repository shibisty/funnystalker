#include "stdafx.h"
#include "Layers/xrRender/DetailManager.h"
#include "Layers/xrRender/BufferUtils.h"

#include <mutex> // net502
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_passes.h" // net508
#endif

namespace xray::render::RENDER_NAMESPACE
{
namespace detail_manager
{
extern const int quant;
//extern const int c_hdr;
}

void CDetailManager::hw_Load_Shaders()
{
    // Create shader to access constant storage
    ref_shader S;
    S.create("details\\set");
    R_constant_table& T0 = *(S->E[0]->passes[0]->constants);
    R_constant_table& T1 = *(S->E[1]->passes[0]->constants);
    hwc_consts = T0.get("consts");
    hwc_wave = T0.get("wave");
    hwc_wind = T0.get("dir2D");
    hwc_array = T0.get("array");
    hwc_s_consts = T1.get("consts");
    hwc_s_xform = T1.get("xform");
    hwc_s_array = T1.get("array");
}

void CDetailManager::hw_Render(CBackend& cmd_list)
{
    ZoneScoped;
    using namespace detail_manager;

    // Render-prepare
    //	Update timer
    //	Can't use RHost().Frame().fTimeDelta since it is smoothed! Don't know why, but smoothed value looks more choppy!
    // net502: время травы - один раз за кадр под замком: проход может идти из нескольких потоков (каскады солнца
    // параллельно) - два потока разом брали полный шаг и сдвигали фазу дважды (трава дёргалась кадрами)
    static std::mutex s_lock;
    std::unique_lock lock(s_lock); // до конца расчёта констант кадра (ниже, после net439)
    {
        float fDelta = RHost().Frame().fTimeGlobal - m_global_time_old;
        if ((fDelta < 0) || (fDelta > 1))
            fDelta = 0.03f;
        m_global_time_old = RHost().Frame().fTimeGlobal;

        m_time_rot_1 += (PI_MUL_2 * fDelta / swing_current.rot1);
        m_time_rot_2 += (PI_MUL_2 * fDelta / swing_current.rot2);
        m_time_pos += fDelta * swing_current.speed * m_wind_tempo; // net376: чаще при сильном ветре
    }

    // float		tm_rot1		= (PI_MUL_2*RHost().Frame().fTimeGlobal/swing_current.rot1);
    // float		tm_rot2		= (PI_MUL_2*RHost().Frame().fTimeGlobal/swing_current.rot2);
    float tm_rot1 = m_time_rot_1;
    float tm_rot2 = m_time_rot_2;

    Fvector4 dir1, dir2;
    hw_Wind(tm_rot1, tm_rot2, dir1, dir2); // net375 (W3): по ветру мира, примятие
#ifdef XR_RENDER_DG
    // net439: прошлый кадр - то, что было в нём; пропуск кадров - без прошлого (вектор 0)
    {
        const u32 frame = RHost().Frame().dwFrame;
        if (frame != m_dg_frame)
        {
            const bool next = m_dg_frame != u32(-1) && frame == m_dg_frame + 1;
            m_dg_time_pos_prev = next ? m_dg_time_pos : m_time_pos;
            m_dg_dir1_prev = next ? m_dg_dir1 : dir1;
            m_dg_dir2_prev = next ? m_dg_dir2 : dir2;
            m_dg_bias_prev = next ? m_dg_bias : m_wind_bias;
            m_dg_frame = frame;
        }
        m_dg_time_pos = m_time_pos;
        m_dg_dir1 = dir1;
        m_dg_dir2 = dir2;
        m_dg_bias = m_wind_bias;
    }
#endif
    lock.unlock(); // net502

    // Setup geometry and DMA
    cmd_list.set_Geometry(hw_Geom);
#ifdef XR_RENDER_DG
    // net508 (G4.2): экземпляры этого кадра посчитаны на GPU (dg_gpu_generate) - косвенные вызовы по видам
    dg::GrassGpuDraw gdraw;
    const bool gpu = dg_gpu_drawing() && dg::grass_gpu_draw_info(gdraw);
#define DG_GRASS_DUMP(consts_, wave_, wind_, var_, lod_)                                                            \
    (gpu ? hw_Render_gpu(cmd_list, consts_, wave_, wind_, var_, lod_, &gdraw)                                      \
         : hw_Render_dump(cmd_list, consts_, wave_, wind_, var_, lod_))
#else
#define DG_GRASS_DUMP(consts_, wave_, wind_, var_, lod_) hw_Render_dump(cmd_list, consts_, wave_, wind_, var_, lod_)
#endif

    // Wave0
    float scale = 1.f / float(quant);
    Fvector4 wave;
    Fvector4 consts;
    consts.set(scale, scale, ps_r__Detail_l_aniso, ps_r__Detail_l_ambient);
    // wave.set				(1.f/5.f,		1.f/7.f,	1.f/3.f,	RHost().Frame().fTimeGlobal*swing_current.speed);
    wave.set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, m_time_pos);
    m_dg_wave_prev.set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, m_dg_time_pos_prev).div(PI_MUL_2); // net439
    m_dg_dir_prev = m_dg_dir1_prev;
    // RCache.set_c			(&*hwc_consts,	scale,		scale,		ps_r__Detail_l_aniso,	ps_r__Detail_l_ambient);
    // //
    // consts
    // RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
    // RCache.set_c			(&*hwc_wind,	dir1); //
    // wind-dir
    // hw_Render_dump			(&*hwc_array,	1, 0, c_hdr );
    DG_GRASS_DUMP(consts, wave.div(PI_MUL_2), dir1, 1, 0);

    // Wave1
    // wave.set				(1.f/3.f,		1.f/7.f,	1.f/5.f,	RHost().Frame().fTimeGlobal*swing_current.speed);
    wave.set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, m_time_pos);
    m_dg_wave_prev.set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, m_dg_time_pos_prev).div(PI_MUL_2); // net439
    m_dg_dir_prev = m_dg_dir2_prev;
    // RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
    // RCache.set_c			(&*hwc_wind,	dir2); //
    // wind-dir
    // hw_Render_dump			(&*hwc_array,	2, 0, c_hdr );
    DG_GRASS_DUMP(consts, wave.div(PI_MUL_2), dir2, 2, 0);

    // Still
    consts.set(scale, scale, scale, 1.f);
    // RCache.set_c			(&*hwc_s_consts,scale,		scale,		scale,				1.f);
    // RCache.set_c			(&*hwc_s_xform,	RHost().View().mFullTransform);
    // hw_Render_dump			(&*hwc_s_array,	0, 1, c_hdr );
    DG_GRASS_DUMP(consts, wave.div(PI_MUL_2), dir2, 0, 1);
#undef DG_GRASS_DUMP
}

void CDetailManager::hw_Render_dump(CBackend& cmd_list,
    const Fvector4& consts, const Fvector4& wave, const Fvector4& wind, u32 var_id, u32 lod_id)
{
    ZoneScoped;

    static shared_str strConsts("consts");
    static shared_str strWave("wave");
    static shared_str strDir2D("dir2D");
    static shared_str strArray("array");
    static shared_str strXForm("xform");

    RImplementation.BasicStats.DetailCount = 0;

    // Matrices and offsets
    u32 vOffset = 0;
    u32 iOffset = 0;

    vis_list& list = m_visibles[var_id];

    const auto& desc = RHost().Environment().Descriptor();
    Fvector c_sun, c_ambient, c_hemi;
    c_sun.set(desc.sun_color.x, desc.sun_color.y, desc.sun_color.z);
    c_sun.mul(.5f);
    c_ambient.set(desc.ambient.x, desc.ambient.y, desc.ambient.z);
    c_hemi.set(desc.hemi_color.x, desc.hemi_color.y, desc.hemi_color.z);

    // Iterate
    for (u32 O = 0; O < objects.size(); O++)
    {
        CDetail& Object = *objects[O];
        xr_vector<SlotItemVec*>& vis = list[O];
        if (!vis.empty())
        {
            for (u32 iPass = 0; iPass < Object.shader->E[lod_id]->passes.size(); ++iPass)
            {
                // Setup matrices + colors (and flush it as necessary)
                // RCache.set_Element				(Object.shader->E[lod_id]);
                cmd_list.set_Element(Object.shader->E[lod_id], iPass);
                cmd_list.apply_lmaterial();

                //	This could be cached in the corresponding consatant buffer
                //	as it is done for DX9
                cmd_list.set_c(strConsts, consts);
                cmd_list.set_c(strWave, wave);
                cmd_list.set_c(strDir2D, wind);
                hw_SetWind(cmd_list); // net375
#ifdef XR_RENDER_DG
                {
                    // net439: прошлый кадр - векторы движения травы
                    static shared_str strWavePrev("wave_prev");
                    static shared_str strDirPrev("dir2D_prev");
                    static shared_str strBiasPrev("wind_bias_prev");
                    cmd_list.set_c(strWavePrev, m_dg_wave_prev);
                    cmd_list.set_c(strDirPrev, m_dg_dir_prev);
                    cmd_list.set_c(strBiasPrev, m_dg_bias_prev);
                }
#endif
                cmd_list.set_c(strXForm, RHost().View().mFullTransform);
#ifdef XR_RENDER_DG
                {
                    static shared_str strDgGrass("dg_grass"); // net508: экземпляры из массива констант, не из буфера
                    cmd_list.set_c(strDgGrass, Fvector4{0.f, 0.f, 0.f, 0.f});
                }
#endif

                // ref_constant constArray = RCache.get_c(strArray);
                // VERIFY(constArray);

                // u32			c_base				= x_array->vs.index;
                // Fvector4*	c_storage			= RCache.get_ConstantCache_Vertex().get_array_f().access(c_base);
                Fvector4* c_storage = 0;
                //	Map constants to memory directly
                {
                    void* pVData;
                    cmd_list.get_ConstantDirect(strArray, hw_BatchLive * sizeof(Fvector4) * 4, &pVData, 0, 0);
                    c_storage = (Fvector4*)pVData;
                    // net344: массив шейдера меньше пачки (старый шейдер, 61*4) - AccessDirect вернул
                    // null. Сужаем пачку до 61, как было; раскладка VB (hw_BatchSize) та же.
                    if (!c_storage && hw_BatchLive > 61)
                    {
                        Msg("! [DETAILS] shader constant 'array' is smaller than %zu instances - using 61 "
                            "(update shaders r3/deffer_detail_*_flat.vs: array[256*4])", hw_BatchLive);
                        hw_BatchLive = std::min<size_t>(hw_BatchSize, 61);
                        cmd_list.get_ConstantDirect(strArray, hw_BatchLive * sizeof(Fvector4) * 4, &pVData, 0, 0);
                        c_storage = (Fvector4*)pVData;
                    }
                }
                if (!c_storage)
                    continue; // шейдер без массива - рисовать нечем

                u32 dwBatch = 0;

                // net345: константы экземпляров уже посчитаны воркером подряд (SlotPart::r_packed) -
                // копируем кусками по свободному месту в пачке. Раньше здесь на каждый куст
                // (36 тыс. на радиусе 200) - переход по указателю на SlotItem, умножения и запись:
                // ~64 нс на куст, 2,2-2,6 мс на кадр независимо от числа вызовов (net344)
                for (const xr_vector<Fvector4>* packed : m_visibles_packed[var_id][O])
                {
                    const Fvector4* src = packed->data();
                    u32 left = u32(packed->size() / 4);
                    while (left)
                    {
                        const u32 n = std::min(left, u32(hw_BatchLive) - dwBatch);
                        CopyMemory(c_storage + dwBatch * 4, src, n * 4 * sizeof(Fvector4));
                        src += n * 4;
                        left -= n;
                        dwBatch += n;
                        if (dwBatch == hw_BatchLive)
                        {
                            // flush
                            RImplementation.BasicStats.DetailCount += dwBatch;
                            m_frame_instances += dwBatch;
                            u32 dwCNT_verts = dwBatch * Object.number_vertices;
                            u32 dwCNT_prims = (dwBatch * Object.number_indices) / 3;
                            // RCache.get_ConstantCache_Vertex().b_dirty				=	TRUE;
                            // RCache.get_ConstantCache_Vertex().get_array_f().dirty	(c_base,c_base+dwBatch*4);
                            cmd_list.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
                            cmd_list.stat.r.s_details.add(dwCNT_verts);

                            // restart
                            dwBatch = 0;

                            //	Remap constants to memory directly (just in case anything goes wrong)
                            {
                                void* pVData;
                                cmd_list.get_ConstantDirect(strArray, hw_BatchLive * sizeof(Fvector4) * 4, &pVData, 0, 0);
                                c_storage = (Fvector4*)pVData;
                            }
                            VERIFY(c_storage);
                        }
                    }
                }
                // flush if necessary
                if (dwBatch)
                {
                    RImplementation.BasicStats.DetailCount += dwBatch;
                    m_frame_instances += dwBatch;
                    u32 dwCNT_verts = dwBatch * Object.number_vertices;
                    u32 dwCNT_prims = (dwBatch * Object.number_indices) / 3;
                    // RCache.get_ConstantCache_Vertex().b_dirty				=	TRUE;
                    // RCache.get_ConstantCache_Vertex().get_array_f().dirty	(c_base,c_base+dwBatch*4);
                    cmd_list.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
                    cmd_list.stat.r.s_details.add(dwCNT_verts);
                }
            }
        }
        vOffset += hw_BatchSize * Object.number_vertices;
        iOffset += hw_BatchSize * Object.number_indices;
    }
}

#ifdef XR_RENDER_DG
// net508 (G4.2): трава на GPU - по виду и качанию один косвенный вызов (число экземпляров, первый индекс и вершина -
// в args от вычислительного шейдера); константы - как hw_Render_dump, экземпляр - из буфера (dg_grass.x = 1)
void CDetailManager::hw_Render_gpu(CBackend& cmd_list, const Fvector4& consts, const Fvector4& wave,
    const Fvector4& wind, u32 var_id, u32 lod_id, const void* draw)
{
    ZoneScoped;
    const auto& gd = *static_cast<const dg::GrassGpuDraw*>(draw);
    static shared_str strConsts("consts");
    static shared_str strWave("wave");
    static shared_str strDir2D("dir2D");
    static shared_str strXForm("xform");
    static shared_str strWavePrev("wave_prev");
    static shared_str strDirPrev("dir2D_prev");
    static shared_str strBiasPrev("wind_bias_prev");
    static shared_str strDgGrass("dg_grass");
    const u32 kinds = std::min(u32(objects.size()), 64u);
    for (u32 O = 0; O < kinds; O++)
    {
        CDetail& Object = *objects[O];
        const u32 region = O * 3 + var_id;
        for (u32 iPass = 0; iPass < Object.shader->E[lod_id]->passes.size(); ++iPass)
        {
            cmd_list.set_Element(Object.shader->E[lod_id], iPass);
            cmd_list.apply_lmaterial();
            cmd_list.set_c(strConsts, consts);
            cmd_list.set_c(strWave, wave);
            cmd_list.set_c(strDir2D, wind);
            hw_SetWind(cmd_list);
            cmd_list.set_c(strWavePrev, m_dg_wave_prev);
            cmd_list.set_c(strDirPrev, m_dg_dir_prev);
            cmd_list.set_c(strBiasPrev, m_dg_bias_prev);
            cmd_list.set_c(strXForm, RHost().View().mFullTransform);
            cmd_list.set_c(strDgGrass, Fvector4{1.f, float(region), 0.f, 0.f});
            cmd_list.RenderIndirectDG(gd.args, region * 20, gd.inst, gd.base);
        }
    }
}
#endif
} // namespace xray::render::RENDER_NAMESPACE
