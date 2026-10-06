#include "stdafx.h"
// net418 (B4, DG фаза 1, doc/render_plan.md): модуль рендера DG. Сейчас - R4 под своим именем: те же исходники,
// режим renderer_dg (ключ -rdg), смена R4 <-> DG на лету (renderer_switch). Дальше DG расходится с R4: слой
// устройства на Diligent (фаза 2), своё устройство и DX12/Vulkan (фаза 3), PBR, RT.

#include "Layers/xrRender/dxRenderFactory.h"
#include "Layers/xrRender/dxUIRender.h"
#include "Layers/xrRender/dxDebugRender.h"
#include "Layers/xrRender/D3DUtils.h"

#include "Include/xrRender/xrRender.h"

namespace xray::render::RENDER_NAMESPACE
{
constexpr pcstr RENDERER_DG_MODE = "renderer_dg"; // id 8 (R4: 1-5, GL: 6, null: 7)

class DGRendererModule final : public RendererModule
{
    xr_vector<std::pair<pcstr, int>> modes;

public:
    const xr_vector<std::pair<pcstr, int>>& ObtainSupportedModes() override
    {
        ZoneScoped;
        // как R4: нужен уровень DX11 (xrRender_test_hw: TRUE+TRUE); повторно не добавлять
        if (modes.empty() && xrRender_test_hw() == TRUE + TRUE)
            modes.emplace_back(RENDERER_DG_MODE, 8);
        return modes;
    }

    bool CheckGameRequirements() override
    {
        if (!FS.exist("$game_shaders$", RImplementation.getShaderPath()))
        {
            Log("~ No shaders found for xrRender_DG");
            return false;
        }
        return true;
    }

    void SetupEnv(pcstr /*mode*/) override
    {
        ZoneScoped;
        // флаги - целиком, как у режима renderer_r4 (см. xrRender_R4.cpp: SetupEnv зовётся и при смене на лету)
        ps_r2_sun_static = false;
        ps_r2_advanced_pp = true;
        HW.DX10Only = false;

        GEnv.Render = &RImplementation;
        GEnv.RenderFactory = &RenderFactoryImpl;
        GEnv.DU = &DUImpl;
        GEnv.UIRender = &UIRenderImpl;
#ifdef DEBUG
        GEnv.DRender = &DebugRenderImpl;
        rdebug_render->Register();
#endif
        xrRender_initconsole();
    }

    void ClearEnv() override
    {
        modes.clear();

        if (GEnv.Render == &RImplementation)
        {
            GEnv.Render = nullptr;
            GEnv.RenderFactory = nullptr;
            GEnv.DU = nullptr;
            GEnv.UIRender = nullptr;
            GEnv.DRender = nullptr;
#ifdef DEBUG
            rdebug_render->Unregister();
#endif
        }
    }
} static s_dg_module;

RendererModule* GetRendererModule()
{
    return &s_dg_module;
}
} // namespace xray::render::RENDER_NAMESPACE
