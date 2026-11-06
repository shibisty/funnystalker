#pragma once

#include "Core/xrCore/ModuleLookup.hpp"

#include "Engine/Render/xrRender/HWCaps.h"
#include "Engine/Render/xrRender/stats_manager.h"

#include <SDL.h>

namespace xray::render::RENDER_NAMESPACE
{
class CHW
    : public pureAppActivate,
      public pureAppDeactivate
{
public:
    CHW();
    ~CHW();

    void CreateD3D();
    void DestroyD3D();

    void CreateDevice(SDL_Window* sdlWnd);
    void DestroyDevice();

    // Перепись живых объектов устройства - поимённо, в наш лог.
    //
    // Собственные счётчики только считают создания и для поиска утечки
    // бесполезны. Единственный, кто знает, ЧТО осталось живым, - слой отладки
    // D3D11: ReportLiveDeviceObjects перечисляет уцелевшие объекты с типом и
    // числом ссылок. Пишет он в отладочный вывод, которого у нас нет, зато те
    // же сообщения попадают в ID3D11InfoQueue - оттуда мы их и забираем.
    //
    // Работает только при слое отладки, то есть при запуске с -d3d_debug.
    void ReportLiveObjects(pcstr when);

    void Reset();

    void SetPrimaryAttributes(u32& windowFlags);

    std::pair<u32, u32> GetSurfaceSize() const;

    bool CheckFormatSupport(DXGI_FORMAT format, u32 feature) const;
    DXGI_FORMAT SelectFormat(D3D_FORMAT_SUPPORT feature, const DXGI_FORMAT formats[], size_t count) const;
    template <size_t count>
    inline DXGI_FORMAT SelectFormat(D3D_FORMAT_SUPPORT feature, const DXGI_FORMAT (&formats)[count]) const
    {
        return SelectFormat(feature, formats, count);
    }
    bool UsingFlipPresentationModel() const;
    DeviceState GetDeviceState();

public:
    void BeginScene();
    void EndScene();
    void Present();

public:
    void OnAppActivate() override;
    void OnAppDeactivate() override;

private:
    bool CreateSwapChainDG(void* hwnd); // net827 (A3.5.3.2); net861: CHW модуля DG - dg_hw.cpp

    bool ThisInstanceIsGlobal() const;

public:
    ICF ID3DDeviceContext* get_context(u32 context_id)
    {
        VERIFY(context_id < R__NUM_CONTEXTS);
        return d3d_contexts_pool[context_id];
    }

public:
    static constexpr auto IMM_CTX_ID = R__NUM_PARALLEL_CONTEXTS;

    CHWCaps Caps;

    u32 BackBufferCount{};
    u32 CurrentBackBuffer{};

    ID3DDevice* pDevice = nullptr; // render device

    D3D_FEATURE_LEVEL FeatureLevel{};
    bool Valid = true;
    bool ComputeShadersSupported;
    bool DoublePrecisionFloatShaderOps;
    bool SAD4ShaderInstructions;
    bool ExtendedDoublesShaderInstructions;

    ID3DDeviceContext* d3d_contexts_pool[R__NUM_CONTEXTS]{};

    bool DX10Only = false;


#if !defined(_MAYA_EXPORT)
    stats_manager stats_manager;
#endif
private:
    bool doPresentTest{};
    // net861: режим и размер цепочки обмена бэкенда (dg::swapchain_info) - для GetSurfaceSize и активации окна
    SDL_Window* m_window{};
    bool m_windowed{true};
    u32 m_width{};
    u32 m_height{};
    void UpdateSwapchainInfo();
};

extern ECORE_API CHW HW;
} // namespace xray::render::RENDER_NAMESPACE
