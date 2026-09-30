#include "stdafx.h"
#include "Layers/xrRender/DetailManager.h"
#include "Layers/xrRender/BufferUtils.h"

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
    S.create("details" DELIMITER "set");
    R_constant_table& T0 = *S->E[0]->passes[0]->constants;
    R_constant_table& T1 = *S->E[1]->passes[0]->constants;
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
    using namespace detail_manager;

    // Render-prepare
    //	Update timer
    //	Can't use RHost().Frame().fTimeDelta since it is smoothed! Don't know why, but smoothed value looks more choppy!
    float fDelta = RHost().Frame().fTimeGlobal - m_global_time_old;
    if (fDelta < 0 || fDelta > 1)
        fDelta = 0.03f;
    m_global_time_old = RHost().Frame().fTimeGlobal;

    m_time_rot_1 += PI_MUL_2 * fDelta / swing_current.rot1;
    m_time_rot_2 += PI_MUL_2 * fDelta / swing_current.rot2;
    m_time_pos += fDelta * swing_current.speed * m_wind_tempo; // net376: чаще при сильном ветре

    //float		tm_rot1		= (PI_MUL_2*RHost().Frame().fTimeGlobal/swing_current.rot1);
    //float		tm_rot2		= (PI_MUL_2*RHost().Frame().fTimeGlobal/swing_current.rot2);
    float tm_rot1 = m_time_rot_1;
    float tm_rot2 = m_time_rot_2;

    Fvector4 dir1, dir2;
    hw_Wind(tm_rot1, tm_rot2, dir1, dir2); // net375 (W3): по ветру мира, примятие

    // Setup geometry and DMA
    cmd_list.set_Geometry(hw_Geom);

    // Wave0
    float scale = 1.f / float(quant);
    Fvector4 wave;
    Fvector4 consts;
    consts.set(scale, scale, ps_r__Detail_l_aniso, ps_r__Detail_l_ambient);
    //wave.set				(1.f/5.f,		1.f/7.f,	1.f/3.f,	RHost().Frame().fTimeGlobal*swing_current.speed);
    wave.set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, m_time_pos);
    //RCache.set_c			(&*hwc_consts,	scale,		scale,		ps_r__Detail_l_aniso,	ps_r__Detail_l_ambient);				// consts
    //RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
    //RCache.set_c			(&*hwc_wind,	dir1);																					// wind-dir
    //hw_Render_dump			(&*hwc_array,	1, 0, c_hdr );
    hw_Render_dump(cmd_list, consts, wave.div(PI_MUL_2), dir1, 1, 0);

    // Wave1
    //wave.set				(1.f/3.f,		1.f/7.f,	1.f/5.f,	RHost().Frame().fTimeGlobal*swing_current.speed);
    wave.set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, m_time_pos);
    //RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
    //RCache.set_c			(&*hwc_wind,	dir2);																					// wind-dir
    //hw_Render_dump			(&*hwc_array,	2, 0, c_hdr );
    hw_Render_dump(cmd_list, consts, wave.div(PI_MUL_2), dir2, 2, 0);

    // Still
    consts.set(scale, scale, scale, 1.f);
    //RCache.set_c			(&*hwc_s_consts,scale,		scale,		scale,				1.f);
    //RCache.set_c			(&*hwc_s_xform,	RHost().View().mFullTransform);
    //hw_Render_dump			(&*hwc_s_array,	0, 1, c_hdr );
    hw_Render_dump(cmd_list, consts, wave.div(PI_MUL_2), dir2, 0, 1);
}

// net353: пачка не больше массива uniform `array` шейдера. Старый шейдер (array[61*4]) при пачке
// 240 получил бы лишние элементы молча (GL их отбрасывает), а кусты за 61-м читали бы мусор.
// Размер - один раз на программу: glGet* в драйвере с потоковой оптимизацией ждёт его поток.
void CDetailManager::gl_check_batch(const R_constant& C)
{
    // та же загрузка, что выбирает R_constants::seta
    const R_constant_load* L = &C.ps;
    if (C.destination & RC_dest_vertex) L = &C.vs;
    if (C.destination & RC_dest_geometry) L = &C.gs;
    if (C.destination & RC_dest_all) L = &C.pp;

    const u32 program = L->program;
    if (std::find(m_gl_checked.begin(), m_gl_checked.end(), program) != m_gl_checked.end())
        return;
    m_gl_checked.push_back(program);

    const GLuint index = L->index;
    GLint size = 0;
    CHK_GL(glGetActiveUniformsiv(program, 1, &index, GL_UNIFORM_SIZE, &size));
    const size_t fits = size_t(size) / 4;
    if (size > 0 && fits < hw_BatchLive)
    {
        Msg("! [DETAILS] shader constant 'array' holds %zu instances, batch %zu -> %zu "
            "(update shaders gl/deffer_detail_*_flat.vs: array[240*4])", fits, hw_BatchLive, fits);
        hw_BatchLive = fits;
    }
}

void CDetailManager::hw_Render_dump(CBackend& cmd_list, const Fvector4& consts, const Fvector4& wave, const Fvector4& wind, u32 var_id,
                                    u32 lod_id)
{
    static shared_str strConsts("consts");
    static shared_str strWave("wave");
    static shared_str strDir2D("dir2D");
    static shared_str strArray("array");
    static shared_str strXForm("xform");

    RImplementation.BasicStats.DetailCount = 0;
    m_gl_batch.resize(hw_BatchSize * 4); // net352: пачка констант экземпляров

    // Matrices and offsets
    u32 vOffset = 0;
    u32 iOffset = 0;

    vis_list& list = m_visibles [var_id];

    const auto& desc = RHost().Environment().Descriptor();
    Fvector c_sun, c_ambient, c_hemi;
    c_sun.set(desc.sun_color.x, desc.sun_color.y, desc.sun_color.z);
    c_sun.mul(.5f);
    c_ambient.set(desc.ambient.x, desc.ambient.y, desc.ambient.z);
    c_hemi.set(desc.hemi_color.x, desc.hemi_color.y, desc.hemi_color.z);

    // Iterate
    for (u32 O = 0; O < objects.size(); O++)
    {
        CDetail& Object = *objects [O];
        xr_vector<SlotItemVec*>& vis = list [O];
        if (!vis.empty())
        {
            for (u32 iPass = 0; iPass < Object.shader->E[lod_id]->passes.size(); ++iPass)
            {
                // Setup matrices + colors (and flush it as necessary)
                //RCache.set_Element				(Object.shader->E[lod_id]);
                cmd_list.set_Element(Object.shader->E[lod_id], iPass);
                cmd_list.apply_lmaterial();

                //	This could be cached in the corresponding consatant buffer
                //	as it is done for DX9
                cmd_list.set_c(strConsts, consts);
                cmd_list.set_c(strWave, wave);
                cmd_list.set_c(strDir2D, wind);
                hw_SetWind(cmd_list); // net375
                cmd_list.set_c(strXForm, RHost().View().mFullTransform);

                ref_constant constArray = cmd_list.get_c(strArray);
                VERIFY(constArray);
                if (constArray)
                    gl_check_batch(*constArray);
                else if (!m_gl_no_array)
                {
                    // net354: шейдер травы не собрался и заменён заглушкой - рисовать нечем
                    m_gl_no_array = true;
                    Msg("! [DETAILS] shader constant 'array' not found - grass is not drawn "
                        "(check shader compile errors for gl/deffer_detail_*_flat.vs)");
                }

                //u32			c_base				= x_array->vs.index;
                //Fvector4*	c_storage			= RCache.get_ConstantCache_Vertex().get_array_f().access(c_base);
                // TODO: OGL: Implement a constants buffer.
                /*Fvector4*	c_storage=0;
                //	Map constants to memory directly
                {
                    void*	pVData;
                    RCache.get_ConstantDirect( strArray,
                        hw_BatchSize*sizeof(Fvector4)*4,
                        &pVData, 0, 0);
                    c_storage = (Fvector4*) pVData;
                }
                VERIFY(c_storage);*/

                u32 dwBatch = 0;

                // net352: константы экземпляров уже посчитаны воркером подряд (SlotPart::r_packed,
                // net345) - отдаём в GL кусками по пачке, одним glProgramUniform4fv на пачку. Раньше
                // здесь 4 set_ca на куст, каждый - отдельный glProgramUniform4f в драйвер: ~160 тыс.
                // вызовов GL и ~28 мс ЦП на кадр (details_submit) на радиусе 200.
                const u32 batch_max = u32(hw_BatchLive); // net353: 240 или меньше (старый шейдер)
                for (const xr_vector<Fvector4>* packed : m_visibles_packed[var_id][O])
                {
                    const Fvector4* src = packed->data();
                    u32 left = u32(packed->size() / 4);
                    while (left)
                    {
                        const u32 n = std::min(left, batch_max - dwBatch);
                        std::memcpy(m_gl_batch.data() + dwBatch * 4, src, n * 4 * sizeof(Fvector4));
                        src += n * 4;
                        left -= n;
                        dwBatch += n;
                        if (dwBatch == batch_max)
                        {
                            // flush
                            cmd_list.set_ca(&*constArray, 0, (const Fvector4*)m_gl_batch.data(), dwBatch * 4);
                            RImplementation.BasicStats.DetailCount += dwBatch;
                            m_frame_instances += dwBatch;
                            u32 dwCNT_verts = dwBatch * Object.number_vertices;
                            u32 dwCNT_prims = dwBatch * Object.number_indices / 3;
                            cmd_list.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
                            cmd_list.stat.r.s_details.add(dwCNT_verts);

                            // restart
                            dwBatch = 0;
                        }
                    }
                }
                // flush if nessecary
                if (dwBatch)
                {
                    cmd_list.set_ca(&*constArray, 0, (const Fvector4*)m_gl_batch.data(), dwBatch * 4);
                    RImplementation.BasicStats.DetailCount += dwBatch;
                    m_frame_instances += dwBatch;
                    u32 dwCNT_verts = dwBatch * Object.number_vertices;
                    u32 dwCNT_prims = dwBatch * Object.number_indices / 3;
                    //RCache.get_ConstantCache_Vertex().b_dirty				=	TRUE;
                    //RCache.get_ConstantCache_Vertex().get_array_f().dirty	(c_base,c_base+dwBatch*4);
                    cmd_list.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
                    cmd_list.stat.r.s_details.add(dwCNT_verts);
                }
            }
        }
        vOffset += hw_BatchSize * Object.number_vertices;
        iOffset += hw_BatchSize * Object.number_indices;
    }
}
} // namespace xray::render::RENDER_NAMESPACE
