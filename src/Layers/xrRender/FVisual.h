// FVisual.h: interface for the FVisual class.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "FBasicVisual.h"

namespace xray::render::RENDER_NAMESPACE
{
class Fvisual : public dxRender_Visual, public IRender_Mesh
{
public:
    IRender_Mesh* m_fast;
    // net379 (B3.2, doc/assets_plan.md): прокси из level.b3 - свои индексы поверх вершин быстрого пути;
    // тени рисуют его там, где просили (CBackend::proxy_geo, r2_sun_proxy). Нет - как раньше.
    IRender_Mesh* m_proxy{};
    // Окно быстрого пути, из которого xrAssetsBuild строил прокси (у progressive - полное окно SWI):
    // загрузчик сверяет его с записью level.b3. false - быстрого пути нет.
    virtual bool ProxyWindow(u32& iBase, u32& iCount, u32& vCount) const;

public:
    virtual void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override; // LOD - Level Of Detail  [0.0f - min, 1.0f - max], Ignored ?
    virtual void Load(LPCSTR N, IReader* data, u32 dwFlags);
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();

    Fvisual();
    virtual ~Fvisual();
};
} // namespace xray::render::RENDER_NAMESPACE
