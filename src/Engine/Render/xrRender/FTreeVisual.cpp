#include "stdafx.h"

#include "Core/xrCore/FMesh.hpp"
#include "FTreeVisual.h"
#include "Core/xrCore/common/OGF_GContainer_Vertices.hpp"

#include <atomic> // net502
#include <mutex>

namespace xray::render::RENDER_NAMESPACE
{
shared_str m_xform;
shared_str m_xform_v;
shared_str c_consts;
shared_str c_wave;
shared_str c_wind;
shared_str c_c_bias;
shared_str c_c_scale;
shared_str c_c_sun;

FTreeVisual::FTreeVisual(void) {}
FTreeVisual::~FTreeVisual(void) {}
void FTreeVisual::Release() { dxRender_Visual::Release(); }
void FTreeVisual::Load(const char* N, IReader* data, u32 dwFlags)
{
    dxRender_Visual::Load(N, data, dwFlags);

    const VertexElement* vFormat = nullptr;

    // read vertices
    R_ASSERT(data->find_chunk(OGF_GCONTAINER));
    {
        // verts
        u32 ID = data->r_u32();
        vBase = data->r_u32();
        vCount = data->r_u32();
        vFormat = RImplementation.getVB_Format(ID);

        VERIFY(nullptr == p_rm_Vertices);
        p_rm_Vertices = RImplementation.getVB(ID);
        p_rm_Vertices->AddRef();
        vBase += RImplementation.getVB_Offset(ID); // net883: страница геометрии

        // indices
        dwPrimitives = 0;
        ID = data->r_u32();
        iBase = data->r_u32();
        iCount = data->r_u32();
        dwPrimitives = iCount / 3;

        VERIFY(nullptr == p_rm_Indices);
        p_rm_Indices = RImplementation.getIB(ID);
        p_rm_Indices->AddRef();
        iBase += RImplementation.getIB_Offset(ID); // net883
    }

    // load tree-def
    R_ASSERT(data->find_chunk(OGF_TREEDEF2));
    {
        data->r(&xform, sizeof(xform));
        data->r(&c_scale, sizeof(c_scale));
        c_scale.rgb.mul(.5f);
        c_scale.hemi *= .5f;
        c_scale.sun *= .5f;
        data->r(&c_bias, sizeof(c_bias));
        c_bias.rgb.mul(.5f);
        c_bias.hemi *= .5f;
        c_bias.sun *= .5f;
        // Msg				("hemi[%f / %f], sun[%f / %f]",c_scale.hemi,c_bias.hemi,c_scale.sun,c_bias.sun);
    }

    /*if (RImplementation.o.ffp && dcl_equal(vFormat, mu_model_decl_unpacked))
    {
        const size_t vertices_size = vCount * sizeof(mu_model_vert_unpacked);

        const auto new_buffer = xr_new<VertexStagingBuffer>();
        new_buffer->Create(vertices_size);

        auto vert_new = static_cast<mu_model_vert_unpacked*>(new_buffer->Map());
        const auto vert_orig = static_cast<mu_model_vert_unpacked*>(p_rm_Vertices->Map(vBase, vertices_size, true)); // read-back
        CopyMemory(vert_new, vert_orig, vertices_size);

        for (size_t i = 0; i < vCount; ++i)
        {
            //vert_new->P.mul(xform.j);
            ++vert_new;
        }

        new_buffer->Unmap(true);
        p_rm_Vertices->Unmap(false);
        _RELEASE(p_rm_Vertices);
        p_rm_Vertices = new_buffer;
        vBase = 0;
    }*/

    // Geom
    rm_geom.create(vFormat, *p_rm_Vertices, *p_rm_Indices);

    // Get constants
    m_xform = "m_xform";
    m_xform_v = "m_xform_v";
    c_consts = "consts";
    c_wave = "wave";
    c_wind = "wind";
    c_c_bias = "c_bias";
    c_c_scale = "c_scale";
    c_c_sun = "c_sun";
}

struct FTreeVisual_setup
{
    u32 dwFrame;
    float scale;
    Fvector4 wave;
    Fvector4 wind;
    float phase{}; // net376: фаза волны - копится (частота меняется с ветром без скачков)
    // net439 (DG): прошлый кадр - для векторов движения листвы (wave_prev, wind_prev в deffer_tree_*.vs)
    Fvector4 wave_prev{};
    Fvector4 wind_prev{};
    bool has_prev{};

    FTreeVisual_setup(): dwFrame(0), scale(0) {}

    void calculate()
    {
        // net439: прошлый - тот, что был; пропуск кадров (меню, загрузка) - без прошлого (вектор 0)
        const bool next = has_prev && RHost().Frame().dwFrame == dwFrame + 1;
        wave_prev = wave;
        wind_prev = wind;
        dwFrame = RHost().Frame().dwFrame;
        EnvDescriptorData& desc = RHost().Environment().Descriptor();

        // Calc wind-vector3, scale
        float tm_rot = PI_MUL_2 * RHost().Frame().fTimeGlobal / desc.m_fTreeRotation;

        wind.set(_sin(tm_rot), 0, _cos(tm_rot), 0);
        wind.normalize();
        wind.mul(desc.m_fTreeAmplitude); // dir1*amplitude
        // net375 (W3): листва - вдоль ветра мира (чуть кругового, чтобы не строем), размах - от его
        // силы. net376: прогон 30.09 - при 20 м/с качания не видно (trees_amplitude 0.005: верх 15-
        // метрового дерева ходил на 7 см, x3 - на 22): размах ~ скорость² (RenderWind::sway, 20 м/с -
        // x11.4: ~0.85 м), и частота (tempo). r__tree_wind 0 - как было.
        const RenderWind w = RHost().WorldWind();
        const bool world_wind = ps_r__tree_wind > 0.f && w.valid;
        float dt = RHost().Frame().fTimeDelta;
        if (dt < 0.f || dt > 1.f)
            dt = 0.03f;
        phase += dt * desc.m_fTreeSpeed * (world_wind ? w.tempo() : 1.f);
        if (phase > 1000.f * PI_MUL_2) // точность float; ниже фаза делится на 2π - шаг ровно 1000 периодов
            phase -= 1000.f * PI_MUL_2;
        if (world_wind)
        {
            const float k = w.sway() * ps_r__tree_wind;
            Fvector d;
            d.set(w.dir.x + 0.35f * _sin(tm_rot), 0.f, w.dir.z + 0.35f * _cos(tm_rot));
            d.normalize_safe();
            wind.set(d.x, 0.f, d.z, 0.f).mul(desc.m_fTreeAmplitude * k);
        }

        scale = 1.f / float(FTreeVisual_quant);

        // setup constants
        wave.set(desc.m_fTreeWave.x, desc.m_fTreeWave.y, desc.m_fTreeWave.z, phase); // wave; net376: было fTimeGlobal * trees_speed
        wave.div(PI_MUL_2);
        if (!next)
        {
            wave_prev = wave;
            wind_prev = wind;
        }
        has_prev = true;
    }
};

// net439: одна на кадр - и для Render, и для привязки констант прошлого кадра (идёт раньше Render первого дерева)
// net502: каскады солнца рисуются параллельно (r2_mt_render) - первое дерево кадра звали 2-4 потока разом: фаза волны
// уходила вперёд на 2-4 шага (листва дёргалась кадрами, сильнее при сильном ветре), прошлое = текущему (вектор 0),
// а читавшие во время записи брали полузаписанные константы. Теперь расчёт - один раз за кадр под замком
static FTreeVisual_setup& tree_setup()
{
    static FTreeVisual_setup tvs;
    static std::atomic<u32> s_ready{u32(-1)};
    static std::mutex s_lock;
    const u32 frame = RHost().Frame().dwFrame;
    if (s_ready.load(std::memory_order_acquire) == frame)
        return tvs;
    std::scoped_lock lock(s_lock);
    if (s_ready.load(std::memory_order_relaxed) != frame)
    {
        tvs.calculate();
        s_ready.store(frame, std::memory_order_release);
    }
    return tvs;
}

void tree_wind_prev(Fvector4& wave_prev, Fvector4& wind_prev)
{
    FTreeVisual_setup& tvs = tree_setup();
    wave_prev = tvs.wave_prev;
    wind_prev = tvs.wind_prev;
}

void FTreeVisual::Render(CBackend& cmd_list, float /*LOD*/, bool use_fast_geo)
{
    FTreeVisual_setup& tvs = tree_setup();
// setup constants
#if RENDER != R_R1
    Fmatrix xform_v;
    xform_v.mul_43(cmd_list.get_xform_view(), xform);
    cmd_list.tree.set_m_xform_v(xform_v); // matrix
#endif
    float s = ps_r__Tree_SBC;
    cmd_list.tree.set_m_xform(xform); // matrix
#if RENDER != R_R1
    // net899 (GD5): z - множитель света дерева (шейдеры с DG_GD_TREE берут c_scale/c_bias/c_sun без него)
    cmd_list.tree.set_consts(tvs.scale, tvs.scale, s * 1.3333f, 0); // consts/scale
#else
    cmd_list.tree.set_consts(tvs.scale, tvs.scale, 0, 0); // consts/scale
#endif
    cmd_list.tree.set_wave(tvs.wave); // wave
    cmd_list.tree.set_wind(tvs.wind); // wind
#if RENDER != R_R1
    s *= 1.3333f;
    cmd_list.tree.set_c_scale(s * c_scale.rgb.x, s * c_scale.rgb.y, s * c_scale.rgb.z, s * c_scale.hemi); // scale
    cmd_list.tree.set_c_bias(s * c_bias.rgb.x, s * c_bias.rgb.y, s * c_bias.rgb.z, s * c_bias.hemi); // bias
#else
    const auto& desc = RHost().Environment().Descriptor();
    cmd_list.tree.set_c_scale(s * c_scale.rgb.x, s * c_scale.rgb.y, s * c_scale.rgb.z, s * c_scale.hemi); // scale
    cmd_list.tree.set_c_bias(s * c_bias.rgb.x + desc.ambient.x, s * c_bias.rgb.y + desc.ambient.y,
        s * c_bias.rgb.z + desc.ambient.z, s * c_bias.hemi); // bias
#endif
    cmd_list.tree.set_c_sun(s * c_scale.sun, s * c_bias.sun, 0, 0); // sun
    fill_instance(cmd_list, 0); // net471: шейдеры dg берут данные дерева из tree_inst[0..8]
}

// net471: см. FTreeVisual.h. Строки - как у костей скиннинга (столбцы Fmatrix): mul(float3x4, P) - мировая точка;
// _24 строки 1 - высота основания (xform._42)
bool FTreeVisual::fill_instance(CBackend& cmd_list, u32 i) const
{
    static const shared_str s_tree_inst("tree_inst");
    R_constant* C = cmd_list.get_c(s_tree_inst)._get();
    if (!C || i >= kInstMax)
        return false;
    const u32 b = i * kInstStride;
    const Fmatrix& X = xform;
    cmd_list.set_ca(C, b + 0, X._11, X._21, X._31, X._41);
    cmd_list.set_ca(C, b + 1, X._12, X._22, X._32, X._42);
    cmd_list.set_ca(C, b + 2, X._13, X._23, X._33, X._43);
    Fmatrix V;
    V.mul_43(cmd_list.get_xform_view(), xform);
    cmd_list.set_ca(C, b + 3, V._11, V._21, V._31, V._41);
    cmd_list.set_ca(C, b + 4, V._12, V._22, V._32, V._42);
    cmd_list.set_ca(C, b + 5, V._13, V._23, V._33, V._43);
#if RENDER != R_R1
    const float s = ps_r__Tree_SBC * 1.3333f;
#else
    const float s = ps_r__Tree_SBC;
#endif
    cmd_list.set_ca(C, b + 6, s * c_scale.rgb.x, s * c_scale.rgb.y, s * c_scale.rgb.z, s * c_scale.hemi);
    cmd_list.set_ca(C, b + 7, s * c_bias.rgb.x, s * c_bias.rgb.y, s * c_bias.rgb.z, s * c_bias.hemi);
    cmd_list.set_ca(C, b + 8, s * c_scale.sun, s * c_bias.sun, 0.f, 0.f);
    return true;
}

void FTreeVisual::gd_tree_data(float* out) const
{
    const Fmatrix& X = xform;
    const float rows[24] = {X._11, X._21, X._31, X._41, X._12, X._22, X._32, X._42, X._13, X._23, X._33, X._43,
        c_scale.rgb.x, c_scale.rgb.y, c_scale.rgb.z, c_scale.hemi, c_bias.rgb.x, c_bias.rgb.y, c_bias.rgb.z, c_bias.hemi,
        c_scale.sun, c_bias.sun, 0.f, 0.f};
    std::memcpy(out, rows, sizeof(rows));
}

void FTreeVisual::RenderBatch(
    CBackend& cmd_list, FTreeVisual* const* list, u32 count, const DrawRange& range, float LOD)
{
    if (!count)
        return;
    list[0]->FTreeVisual::Render(cmd_list, LOD, false); // общие константы (ветер, волна) и строка 0
    u32 n = 1;
    bool ok = true;
    for (; n < count && n < kInstMax; ++n)
        ok = ok && list[n]->fill_instance(cmd_list, n);
    if (!ok || count == 1)
    {
        // массива нет (не набор dg) или одно дерево - по одному, как раньше
        for (u32 i = 0; i < count; ++i)
            list[i]->Render(cmd_list, LOD, false);
        return;
    }
#ifdef USE_DX11
    cmd_list.set_Geometry(list[0]->rm_geom);
    cmd_list.RenderInstanced(D3DPT_TRIANGLELIST, range.vBase, 0, range.vCount, range.iBase, range.prims, n);
    cmd_list.stat.r.s_flora.add(range.vCount * n);
#else
    n = 0; // GL: экземпляров нет - все по одному ниже
#endif
    for (u32 i = n; i < count; ++i) // сверх kInstMax зовущий не даёт, но на всякий случай
        list[i]->Render(cmd_list, LOD, false);
}

#define PCOPY(a) a = pFrom->a
void FTreeVisual::Copy(dxRender_Visual* pSrc)
{
    dxRender_Visual::Copy(pSrc);

    FTreeVisual* pFrom = dynamic_cast<FTreeVisual*>(pSrc);

    PCOPY(rm_geom);
    PCOPY(p_rm_Vertices);
    if (p_rm_Vertices)
        p_rm_Vertices->AddRef();
    PCOPY(vBase);
    PCOPY(vCount);
    PCOPY(vStride);
    PCOPY(p_rm_Indices);
    if (p_rm_Indices)
        p_rm_Indices->AddRef();
    PCOPY(iBase);
    PCOPY(iCount);
    PCOPY(dwPrimitives);

    PCOPY(xform);
    PCOPY(c_scale);
    PCOPY(c_bias);
}

//-----------------------------------------------------------------------------------
// Stripified Tree
//-----------------------------------------------------------------------------------
FTreeVisual_ST::FTreeVisual_ST(void) {}
FTreeVisual_ST::~FTreeVisual_ST(void) {}
void FTreeVisual_ST::Release() { inherited::Release(); }
void FTreeVisual_ST::Load(const char* N, IReader* data, u32 dwFlags) { inherited::Load(N, data, dwFlags); }
void FTreeVisual_ST::Render(CBackend& cmd_list, float LOD, bool use_fast_geo)
{
    inherited::Render(cmd_list, LOD, use_fast_geo);
    cmd_list.set_Geometry(rm_geom);
    cmd_list.Render(D3DPT_TRIANGLELIST, vBase, 0, vCount, iBase, dwPrimitives);
    cmd_list.stat.r.s_flora.add(vCount);
}
void FTreeVisual_ST::Copy(dxRender_Visual* pSrc) { inherited::Copy(pSrc); }
//-----------------------------------------------------------------------------------
// Progressive Tree
//-----------------------------------------------------------------------------------
FTreeVisual_PM::FTreeVisual_PM(void)
{
    pSWI = nullptr;
    last_lod = 0;
}
FTreeVisual_PM::~FTreeVisual_PM(void) {}
void FTreeVisual_PM::Release() { inherited::Release(); }
void FTreeVisual_PM::Load(const char* N, IReader* data, u32 dwFlags)
{
    inherited::Load(N, data, dwFlags);
    R_ASSERT(data->find_chunk(OGF_SWICONTAINER));
    {
        u32 ID = data->r_u32();
        pSWI = RImplementation.getSWI(ID);
    }
}
FTreeVisual::DrawRange FTreeVisual_PM::draw_range(float LOD)
{
    int lod_id = last_lod;
    if (LOD >= 0.f)
    {
        lod_id = iFloor((1.f - LOD) * float(pSWI->count - 1) + 0.5f);
        last_lod = lod_id;
    }
    const FSlideWindow& SW = pSWI->sw[lod_id];
    return {vBase, SW.num_verts, iBase + SW.offset, SW.num_tris};
}

u32 FTreeVisual_PM::gd_levels() const { return pSWI ? pSWI->count : 1; }

FTreeVisual::DrawRange FTreeVisual_PM::gd_level(u32 level) const
{
    if (!pSWI || !pSWI->count)
        return {vBase, vCount, iBase, dwPrimitives};
    const FSlideWindow& SW = pSWI->sw[std::min(level, u32(pSWI->count) - 1)];
    return {vBase, SW.num_verts, iBase + SW.offset, SW.num_tris};
}

void FTreeVisual_PM::Render(CBackend& cmd_list, float LOD, bool use_fast_geo)
{
    inherited::Render(cmd_list, LOD, use_fast_geo);
    int lod_id = last_lod;
    if (LOD >= 0.f)
    {
        lod_id = iFloor((1.f - LOD) * float(pSWI->count - 1) + 0.5f);
        last_lod = lod_id;
    }
    VERIFY(lod_id >= 0 && lod_id < int(pSWI->count));
    FSlideWindow& SW = pSWI->sw[lod_id];
    cmd_list.set_Geometry(rm_geom);
    cmd_list.Render(D3DPT_TRIANGLELIST, vBase, 0, SW.num_verts, iBase + SW.offset, SW.num_tris);
    cmd_list.stat.r.s_flora.add(SW.num_verts);
}
void FTreeVisual_PM::Copy(dxRender_Visual* pSrc)
{
    inherited::Copy(pSrc);
    FTreeVisual_PM* pFrom = dynamic_cast<FTreeVisual_PM*>(pSrc);
    PCOPY(pSWI);
}
} // namespace xray::render::RENDER_NAMESPACE
