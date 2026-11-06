#pragma once

namespace xray::render::RENDER_NAMESPACE
{
void uber_deffer(CBlender_Compile& C, bool hq, LPCSTR _vspec, LPCSTR _pspec, BOOL _aref, LPCSTR _detail_replace = 0,
    bool DO_NOT_FINISH = false);
void uber_shadow(CBlender_Compile& C, LPCSTR _vspec);
bool uber_shadow_model(CBlender_Compile& C); // net1058 (T2б)
bool dg_glassblock_forward(CBlender_Compile& C); // net1062 (GB2): компиляция элемента 4 стеклоблока
} // namespace xray::render::RENDER_NAMESPACE
