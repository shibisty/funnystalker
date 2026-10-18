#include "stdafx.h"

#include "dxImGuiRender.h"

#if defined(USE_DX11)
#include <backends/imgui_impl_dx11.h>
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h" // net830 (A3.5.3.4): ImGui через Diligent
#endif
#elif defined(USE_OGL)
#include <backends/imgui_impl_opengl3.h>
#endif

namespace xray::render::RENDER_NAMESPACE
{
void dxImGuiRender::Copy(IImGuiRender& _in)
{
    *this = *dynamic_cast<dxImGuiRender*>(&_in);
}

void dxImGuiRender::SetState(ImDrawData* data)
{
    RCache.SetViewport({ 0.f, 0.f, data->DisplaySize.x, data->DisplaySize.y, 0.f, 1.f });

    // Setup shader and vertex buffers
    /*unsigned int stride = sizeof(ImDrawVert);
    unsigned int offset = 0;
    ctx->IASetInputLayout(bd->pInputLayout);
    ctx->IASetVertexBuffers(0, 1, &bd->pVB, &stride, &offset);
    ctx->IASetIndexBuffer(bd->pIB, sizeof(ImDrawIdx) == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT, 0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(bd->pVertexShader, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &bd->pVertexConstantBuffer);
    ctx->PSSetShader(bd->pPixelShader, nullptr, 0);
    ctx->PSSetSamplers(0, 1, &bd->pFontSampler);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->HSSetShader(nullptr, nullptr, 0); // In theory we should backup and restore this as well.. very infrequently used..
    ctx->DSSetShader(nullptr, nullptr, 0); // In theory we should backup and restore this as well.. very infrequently used..
    ctx->CSSetShader(nullptr, nullptr, 0); // In theory we should backup and restore this as well.. very infrequently used..

    // Setup blend state
    const float blend_factor[4] = { 0.f, 0.f, 0.f, 0.f };
    ctx->OMSetBlendState(bd->pBlendState, blend_factor, 0xffffffff);
    ctx->OMSetDepthStencilState(bd->pDepthStencilState, 0);
    ctx->RSSetState(bd->pRasterizerState);*/
}

void dxImGuiRender::Frame()
{
#if defined(USE_DX11)
#ifdef XR_RENDER_DG
    if (dg::imgui_on())
    {
        dg::imgui_new_frame();
        return;
    }
#else // net848: в модуле DG ImGui рисует только Diligent
    ImGui_ImplDX11_NewFrame();
#endif
#elif defined(USE_OGL)
    ImGui_ImplOpenGL3_NewFrame();
#endif
}

void dxImGuiRender::Render(ImDrawData* data)
{
#if defined(USE_DX11)
#ifdef XR_RENDER_DG
    if (dg::imgui_on())
    {
        // net830: состояние D3D11 меняет Diligent - кэши CBackend сбросить, цели вернуть
        rhi::RTV* rt[4] = {RCache.get_RT(0), RCache.get_RT(1), RCache.get_RT(2), RCache.get_RT(3)};
        rhi::DSV* zb = RCache.get_ZB();
        dg::imgui_render(data);
        RCache.Invalidate();
        for (u32 i = 0; i < 4; ++i)
            RCache.set_RT(rt[i], i);
        RCache.set_ZB(zb);
        return;
    }
#else // net848: в модуле DG ImGui рисует только Diligent
    ImGui_ImplDX11_RenderDrawData(data);
#endif
#elif defined(USE_OGL)
    ImGui_ImplOpenGL3_RenderDrawData(data);
#endif
}

void dxImGuiRender::OnDeviceCreate(ImGuiContext* context)
{
    ImGui::SetAllocatorFunctions(
        [](size_t size, void* /*user_data*/)
        {
            return xr_malloc(size);
        },
        [](void* ptr, void* /*user_data*/)
        {
            xr_free(ptr);
        }
    );
    ImGui::SetCurrentContext(context);

    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = "xrRender";

#if defined(USE_DX11)
#ifdef XR_RENDER_DG
    if (!dg::imgui_init()) // net830; net848: родного запасного пути нет (контекст движка - контекст Diligent)
        Msg("! dg: ImGui renderer is not available");
#else
    ImGui_ImplDX11_Init(HW.pDevice, HW.get_context(CHW::IMM_CTX_ID));
#endif
#elif defined(USE_OGL)
    ImGui_ImplOpenGL3_Init();
#endif
}
void dxImGuiRender::OnDeviceDestroy()
{
#if defined(USE_DX11)
#ifdef XR_RENDER_DG
    if (dg::imgui_on())
    {
        dg::imgui_shutdown();
        return;
    }
#else // net848: в модуле DG ImGui рисует только Diligent
    ImGui_ImplDX11_Shutdown();
#endif
#elif defined(USE_OGL)
    ImGui_ImplOpenGL3_Shutdown();
#endif
}

void dxImGuiRender::OnDeviceResetBegin()
{
#if defined(USE_DX11)
#ifdef XR_RENDER_DG
    if (dg::imgui_on())
    {
        dg::imgui_invalidate();
        return;
    }
#else // net848: в модуле DG ImGui рисует только Diligent
    ImGui_ImplDX11_InvalidateDeviceObjects();
#endif
#elif defined(USE_OGL)
    ImGui_ImplOpenGL3_DestroyDeviceObjects();
#endif
}

void dxImGuiRender::OnDeviceResetEnd()
{
#if defined(USE_DX11)
#ifdef XR_RENDER_DG
    if (dg::imgui_on())
        return; // net830: объекты - в следующем dg::imgui_new_frame
#else // net848: в модуле DG ImGui рисует только Diligent
    ImGui_ImplDX11_CreateDeviceObjects();
#endif
#elif defined(USE_OGL)
    ImGui_ImplOpenGL3_CreateDeviceObjects();
#endif
}
} // namespace xray::render::RENDER_NAMESPACE
