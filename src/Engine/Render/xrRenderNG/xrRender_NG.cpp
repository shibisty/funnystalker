#include "stdafx.h"
// net1372 (NG0, doc/ng_plan.md, doc/render_plan.md B6): модуль рендера NG - рендер нового поколения по образцу
// Godot-форка Mariner (Clustered Forward+, тонкий G-буфер) и Spartan. Сейчас - DG под своим именем: те же исходники
// (Engine/Render/xrRender), своя DLL, RENDER_NAMESPACE=render_ng, режим renderer_ng (id 9, ключ -rng). Файл копируется
// из xrRender в xrRenderNG только при первом расхождении с DG. Устройство - то же, что у DG (Diligent, D3D12/Vulkan).

#include "Engine/Render/xrRender/dxRenderFactory.h"
#include "Engine/Render/xrRender/dxUIRender.h"
#include "Engine/Render/xrRender/dxDebugRender.h"
#include "Engine/Render/xrRender/D3DUtils.h"

#include "Engine/xrEngine/api/render/xrRender.h"
#include "ng_frame_graph.h"

namespace xray::render::RENDER_NAMESPACE
{
constexpr pcstr RENDERER_NG_MODE = "renderer_ng"; // id 9 (DG: 8, R4: 1-5, GL: 6, null: 7)

class NGRendererModule final : public RendererModule
{
    xr_vector<std::pair<pcstr, int>> modes;

public:
    const xr_vector<std::pair<pcstr, int>>& ObtainSupportedModes() override
    {
        ZoneScoped;
        // как DG: нужен уровень DX11 (xrRender_test_hw: TRUE+TRUE); повторно не добавлять. renderer_r4 даёт модуль DG
        if (modes.empty() && xrRender_test_hw() == TRUE + TRUE)
            modes.emplace_back(RENDERER_NG_MODE, 9);
        return modes;
    }

    bool CheckGameRequirements() override
    {
        // NG0: шейдеры - те же, что у DG (gamedata/shaders/dg); своя папка ng\ - при первом расхождении
        if (!FS.exist("$game_shaders$", RImplementation.getShaderPath()))
        {
            Log("~ No shaders found for xrRender_NG");
            return false;
        }
        return true;
    }

    // NG всегда на «новом» конвейере (у DG режим renderer_r4 - «классика»)
    bool SwitchModeInPlace(pcstr /*mode*/) override
    {
        ps_r_pipeline = 1;
        return true;
    }

    void SetupEnv(pcstr /*mode*/) override
    {
        ZoneScoped;
        ps_r_pipeline_start = 1;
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
        ng::register_builtin_nodes(); // net1374 (NG1b)
        Msg("* renderer NG: DG pipeline under its own module (NG0)");
    }

    void ClearEnv() override
    {
        modes.clear();
        ng::clear_nodes();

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
} static s_ng_module;

RendererModule* GetRendererModule()
{
    return &s_ng_module;
}
} // namespace xray::render::RENDER_NAMESPACE
