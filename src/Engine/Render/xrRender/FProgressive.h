// FProgressive.h: interface for the FProgressive class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "FVisual.h"

struct FSlideWindowItem;

namespace xray::render::RENDER_NAMESPACE
{
class FProgressive : public Fvisual
{
protected:
    FSlideWindowItem nSWI;
    FSlideWindowItem* xSWI;
    u32 last_lod;

public:
    FProgressive();
    virtual ~FProgressive();
    virtual void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override; // LOD - Level Of Detail  [0.0f - min, 1.0f - max], -1 = Ignored
    virtual void Load(const char* N, IReader* data, u32 dwFlags);
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();
    bool ProxyWindow(u32& iBase, u32& iCount, u32& vCount) const override; // net379
    SGeometry* DrawArgs(float LOD, u32 args[5], u32& polys, u32& verts) override; // net882
    // net901 (GD3/GD4): уровни SWI строками {индексов, первый индекс} в rows; fast - окна быстрого пути (m_fast,
    // как Render при тени). Возвращает число уровней (0 - нет окон)
    u32 gd_lod_rows(bool fast, xr_vector<u32>& rows) const;

private:
    FProgressive(const FProgressive& other);
    void operator=(const FProgressive& other);
};
} // namespace xray::render::RENDER_NAMESPACE
