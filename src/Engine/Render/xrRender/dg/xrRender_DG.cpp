#include "stdafx.h"
// net418 (B4, DG фаза 1, doc/render_plan.md): модуль рендера DG. Сейчас - R4 под своим именем: те же исходники,
// режим renderer_dg (ключ -rdg), смена R4 <-> DG на лету (renderer_switch). Дальше DG расходится с R4: слой
// устройства на Diligent (фаза 2), своё устройство и DX12/Vulkan (фаза 3), PBR, RT.

#include "Engine/Render/xrRender/dxRenderFactory.h"
#include "Engine/Render/xrRender/dxUIRender.h"
#include "Engine/Render/xrRender/dxDebugRender.h"
#include "Engine/Render/xrRender/D3DUtils.h"

#include "Engine/xrEngine/api/render/xrRender.h"

namespace xray::render::RENDER_NAMESPACE
{
constexpr pcstr RENDERER_DG_MODE = "renderer_dg"; // id 8 (R4: 1-5, GL: 6, null: 7)
// net782 (A3.3, doc/architecture_plan.md): режим R4 - этот же модуль с конвейером «классика» (картинка R4). Собран и
// старый модуль R4 (XR_RENDERERS с R4) - режим за ним (он первый в списке), этот пропускается
constexpr pcstr RENDERER_R4_MODE = "renderer_r4"; // id 5

class DGRendererModule final : public RendererModule
{
    xr_vector<std::pair<pcstr, int>> modes;

public:
    const xr_vector<std::pair<pcstr, int>>& ObtainSupportedModes() override
    {
        ZoneScoped;
        // как R4: нужен уровень DX11 (xrRender_test_hw: TRUE+TRUE); повторно не добавлять
        if (modes.empty() && xrRender_test_hw() == TRUE + TRUE)
        {
            modes.emplace_back(RENDERER_R4_MODE, 5);
            modes.emplace_back(RENDERER_DG_MODE, 8);
        }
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

    // net782: режим задаёт конвейер на старте (user.ltx r_pipeline на старте не действует - CRender::OnFrame)
    static int pipeline_of(pcstr mode) { return mode && 0 == xr_strcmp(mode, RENDERER_R4_MODE) ? 0 : 1; }

    bool SwitchModeInPlace(pcstr mode) override
    {
        // net782: renderer_r4 <-> renderer_dg - смена конвейера на лету (CRender::switch_pipeline в начале кадра)
        ps_r_pipeline = pipeline_of(mode);
        return true;
    }

    void SetupEnv(pcstr mode) override
    {
        ZoneScoped;
        ps_r_pipeline_start = pipeline_of(mode); // net782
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
