#include "stdafx.h"

#include "dxImGuiRender.h"
#include "xrRender_console.h" // net979: ps_r__tex_async
#include <chrono>
#include <thread>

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
        dg::ui_bind_target(rt[0]); // net1144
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

// net965 (U2): новый интерфейс. DG - Diligent (dg_rml.cpp); в R4/GL Available() == false - xrUI не рисует.
#ifdef XR_RENDER_DG
dxRmlRender::~dxRmlRender()
{
    for (auto& [h, t] : m_engine_textures)
        dg::rml_release_texture(h);
    m_engine_textures.clear();
    dg::rml_shutdown(); // объекты Diligent - до сноса устройства (движок уничтожает этот объект раньше рендера)
}
bool dxRmlRender::Available() { return dg::rml_init(); }
u64 dxRmlRender::CreateGeometry(const RmlVertex* v, u32 nv, const int* idx, u32 ni)
{
    static_assert(sizeof(RmlVertex) == 20, "RmlVertex = Rml::Vertex");
    return dg::rml_geometry(v, nv, idx, ni);
}
void dxRmlRender::ReleaseGeometry(u64 g) { dg::rml_release_geometry(g); }
u64 dxRmlRender::LoadTexture(pcstr name, int& w, int& h)
{
    w = h = 0;
    string_path tex_file;
    if (!FS.exist(tex_file, "$game_textures$", name, ".dds") && !FS.exist(tex_file, "$level$", name, ".dds") &&
        !FS.exist(tex_file, "$game_saves$", name, ".dds")) // net981: снимок сохранения
        return 0;
    ref_texture t;
    t.create(name);
    if (!t._get())
        return 0;
#if defined(USE_DX11)
    // net979: асинхронная загрузка (net919) ставит заглушку 1x1 - RmlUi запомнил бы её вид и размеры (картинки
    // серые, прямоугольники атласа мимо). Интерфейсу - сразу настоящая: без асинхронной, а уже начатую - дождаться.
    {
        const int async = ps_r__tex_async;
        ps_r__tex_async = 0;
        std::ignore = t->GetImTextureID();
        ps_r__tex_async = async;
        for (int i = 0; i < 2000 && t->IsAsyncPending(); ++i)
        {
            CTexture::AsyncPoll();
            if (t->IsAsyncPending())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (t->IsAsyncPending())
            Msg("! [ui] texture '%s' is still loading - shown as a placeholder", name);
    }
#endif
    void* view = reinterpret_cast<void*>(t->GetImTextureID()); // загружает; в DG - вид Diligent
    if (!view)
        return 0;
    w = int(t->get_Width());
    h = int(t->get_Height());
    const u64 handle = dg::rml_texture_view(view, false);
    if (handle)
        m_engine_textures[handle] = t;
    return handle;
}
u64 dxRmlRender::CreateTexture(const u8* rgba, int w, int h) { return dg::rml_texture_rgba(rgba, w, h); }
void dxRmlRender::ReleaseTexture(u64 t)
{
    dg::rml_release_texture(t);
    m_engine_textures.erase(t);
}
void dxRmlRender::BeginFrame(int w, int h)
{
    dg::ui_bind_target(RCache.get_RT(0)); // net1144
    dg::rml_begin(w, h);
}
void dxRmlRender::SetTransform(const float* m) { dg::rml_transform(m); }
void dxRmlRender::SetScissor(bool on, int x, int y, int w, int h) { dg::rml_scissor(on, x, y, w, h); }
void dxRmlRender::Draw(u64 g, float tx, float ty, u64 tex) { dg::rml_draw(g, tx, ty, tex); }
void dxRmlRender::EndFrame()
{
    // как ImGui: состояние меняет Diligent - кэши CBackend сбросить, цели вернуть
    rhi::RTV* rt[4] = {RCache.get_RT(0), RCache.get_RT(1), RCache.get_RT(2), RCache.get_RT(3)};
    rhi::DSV* zb = RCache.get_ZB();
    dg::rml_end();
    RCache.Invalidate();
    for (u32 i = 0; i < 4; ++i)
        RCache.set_RT(rt[i], i);
    RCache.set_ZB(zb);
}
#else
dxRmlRender::~dxRmlRender() = default;
bool dxRmlRender::Available() { return false; }
u64 dxRmlRender::CreateGeometry(const RmlVertex*, u32, const int*, u32) { return 0; }
void dxRmlRender::ReleaseGeometry(u64) {}
u64 dxRmlRender::LoadTexture(pcstr, int& w, int& h) { w = h = 0; return 0; }
u64 dxRmlRender::CreateTexture(const u8*, int, int) { return 0; }
void dxRmlRender::ReleaseTexture(u64) {}
void dxRmlRender::BeginFrame(int, int) {}
void dxRmlRender::SetTransform(const float*) {}
void dxRmlRender::SetScissor(bool, int, int, int, int) {}
void dxRmlRender::Draw(u64, float, float, u64) {}
void dxRmlRender::EndFrame() {}
#endif
} // namespace xray::render::RENDER_NAMESPACE
