#pragma once

#include "FBasicVisual.h"

struct FSlideWindowItem;

namespace xray::render::RENDER_NAMESPACE
{
class FTreeVisual : public dxRender_Visual, public IRender_Mesh
{
private:
    struct _5color
    {
        Fvector rgb; // - all static lighting
        float hemi; // - hemisphere
        float sun; // - sun
    };

protected:
    _5color c_scale;
    _5color c_bias;
    Fmatrix xform;

public:
    virtual void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override; // LOD - Level Of Detail  [0.0f - min, 1.0f - max], Ignored
    virtual void Load(LPCSTR N, IReader* data, u32 dwFlags);
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();

    // net471 (DG): деревья экземплярами - данные дерева строкой массива tree_inst (dg_tree_inst.h, 9 float4 на
    // дерево); RenderBatch - до kInstMax деревьев одной сетки и одного LOD одним вызовом
    static constexpr u32 kInstMax = 64;
    static constexpr u32 kInstStride = 9;
    struct DrawRange
    {
        u32 vBase{}, vCount{}, iBase{}, prims{};
        bool operator==(const DrawRange& o) const
        {
            return vBase == o.vBase && vCount == o.vCount && iBase == o.iBase && prims == o.prims;
        }
    };
    virtual DrawRange draw_range(float LOD) { return {vBase, vCount, iBase, dwPrimitives}; }
    const ref_geom& geom() const { return rm_geom; }
    // строка i массива; false - у шейдера массива нет (не набор dg)
    bool fill_instance(CBackend& cmd_list, u32 i) const;
    static void RenderBatch(CBackend& cmd_list, FTreeVisual* const* list, u32 count, const DrawRange& range, float LOD);
    // net899 (GD5): строка таблицы g_tree - 24 float: m_xform (3 строки, как fill_instance), c_scale, c_bias,
    // c_sun (xy) - без множителя ps_r__Tree_SBC (он - consts.z прохода); уровни LOD - куски сетки
    void gd_tree_data(float* out) const;
    const Fmatrix& gd_xform() const { return xform; } // net942 (FP4.2): поворот группы импостора
    virtual u32 gd_levels() const { return 1; }
    virtual DrawRange gd_level(u32 /*level*/) const { return {vBase, vCount, iBase, dwPrimitives}; }

    FTreeVisual(void);
    virtual ~FTreeVisual(void);
};

class FTreeVisual_ST : public FTreeVisual
{
    typedef FTreeVisual inherited;

public:
    FTreeVisual_ST(void);
    virtual ~FTreeVisual_ST(void);

    virtual void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override; // LOD - Level Of Detail  [0.0f - min, 1.0f - max], Ignored
    virtual void Load(LPCSTR N, IReader* data, u32 dwFlags);
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();

private:
    FTreeVisual_ST(const FTreeVisual_ST& other);
    void operator=(const FTreeVisual_ST& other);
};

class FTreeVisual_PM : public FTreeVisual
{
    typedef FTreeVisual inherited;

private:
    FSlideWindowItem* pSWI;
    u32 last_lod;

public:
    DrawRange draw_range(float LOD) override; // net471: LOD -> кусок сетки (как Render)
    u32 gd_levels() const override; // net899
    DrawRange gd_level(u32 level) const override;

private:

public:
    FTreeVisual_PM(void);
    virtual ~FTreeVisual_PM(void);

    virtual void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override; // LOD - Level Of Detail  [0.0f - min, 1.0f - max], Ignored
    virtual void Load(LPCSTR N, IReader* data, u32 dwFlags);
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();

private:
    FTreeVisual_PM(const FTreeVisual_PM& other);
    void operator=(const FTreeVisual_PM& other);
};

const int FTreeVisual_tile = 16;
// net439 (DG): волна и ветер листвы прошлого кадра (векторы движения; константы wave_prev, wind_prev)
void tree_wind_prev(Fvector4& wave_prev, Fvector4& wind_prev);
const int FTreeVisual_quant = 32768 / FTreeVisual_tile;
} // namespace xray::render::RENDER_NAMESPACE
