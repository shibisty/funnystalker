// net830 (A3.5.3.4, doc/architecture_plan.md): ImGui через Diligent - свой бэкенд рендера (как imgui_impl_dx11, но
// PSO/буферы/текстуры/цепочки окон - объекты Diligent, вызовы - контекст Diligent). ImTextureID - как у бэкенда D3D11:
// родной SRV (CTexture::GetImTextureID); вид Diligent - реестр текстур (или свои текстуры ImGui). Окна вне главного
// (multi-viewport) - цепочки обмена Diligent. -dg_native_imgui - прежний imgui_impl_dx11.
// Без предкомпилированного заголовка - как dg_diligent.cpp.
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <d3d11.h>
#include "Engine/Render/xrRender/RhiMiscDesc.h" // net860
#include <imgui.h>

#undef VERIFY
#include "RenderDevice.h"
#include "DeviceContext.h"
#include "DeviceContextD3D11.h"
#include "EngineFactoryD3D11.h"
#include "SwapChainD3D11.h"
#include "TextureViewD3D11.h"
#include "RefCntAutoPtr.hpp"

#include "dg_diligent.h"
#include "dg_internal.h"
#include "dg_textures.h"

#include <cstddef>
#include <cstring>
#include <unordered_map>

namespace xray::render::dg
{
namespace
{
// net851 (A3.5.4.4b): переходы состояний - D3D11 без них, D3D12/Vulkan - Diligent отслеживает
Diligent::RESOURCE_STATE_TRANSITION_MODE imgui_tm()
{
    return api_d3d11() ? Diligent::RESOURCE_STATE_TRANSITION_MODE_NONE : Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
}
} // namespace

namespace
{
using namespace Diligent;

constexpr const char* kVS = R"(
cbuffer vertexBuffer
{
    float4x4 ProjectionMatrix;
};
struct VS_INPUT
{
    float2 pos : POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
struct PS_INPUT
{
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
PS_INPUT main(VS_INPUT input)
{
    PS_INPUT output;
    output.pos = mul(ProjectionMatrix, float4(input.pos.xy, 0.f, 1.f));
    output.col = input.col;
    output.uv  = input.uv;
    return output;
}
)";

constexpr const char* kPS = R"(
struct PS_INPUT
{
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
SamplerState sampler0;
Texture2D texture0;
float4 main(PS_INPUT input) : SV_Target
{
    return input.col * texture0.Sample(sampler0, input.uv);
}
)";

struct ImTex // своя текстура ImGui (атлас шрифтов)
{
    RefCntAutoPtr<ITexture> tex;
    ITextureView* srv{};
};

struct Backend
{
    bool on{};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    IShaderResourceVariable* tex_var{};
    RefCntAutoPtr<IBuffer> cb, vb, ib;
    Uint32 vb_size{}, ib_size{};
    std::unordered_map<const void*, ITextureView*> own; // родной SRV своих текстур -> вид
    u64 draws{}, foreign{}; // вызовов; текстур не из Diligent (родной SRV после коммита)
};
Backend g_im;

struct ViewportData
{
    RefCntAutoPtr<ISwapChain> sc; // net852: любого API
};

// net847: ImTextureID - сам вид Diligent (rhi::SRV движка или вид своей текстуры ImGui)
ITextureView* view_for(ImTextureID id)
{
    return reinterpret_cast<ITextureView*>(static_cast<intptr_t>(id));
}

bool imgui_create_objects()
{
    IRenderDevice* dev = diligent_device();
    if (!dev)
        return false;
    ShaderCreateInfo sci;
    sci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    if (diligent_device()->GetDeviceInfo().IsVulkanDevice()) // net1138: у Vulkan нет glslang - HLSL только через DXC
    {
        sci.ShaderCompiler = SHADER_COMPILER_DXC;
        sci.HLSLVersion = {6, 0};
    }
    sci.EntryPoint = "main";
    RefCntAutoPtr<IShader> vs, ps;
    sci.Desc.ShaderType = SHADER_TYPE_VERTEX;
    sci.Desc.Name = "dg imgui vs";
    sci.Source = kVS;
    dev->CreateShader(sci, &vs);
    sci.Desc.ShaderType = SHADER_TYPE_PIXEL;
    sci.Desc.Name = "dg imgui ps";
    sci.Source = kPS;
    dev->CreateShader(sci, &ps);
    if (!vs || !ps)
        return false;

    GraphicsPipelineStateCreateInfo ci;
    ci.PSODesc.Name = "dg imgui";
    ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    ci.pVS = vs;
    ci.pPS = ps;
    GraphicsPipelineDesc& g = ci.GraphicsPipeline;
    g.NumRenderTargets = 1;
    g.RTVFormats[0] = TEX_FORMAT_RGBA8_UNORM;
    g.DSVFormat = TEX_FORMAT_UNKNOWN;
    // net1141/1144: на Vulkan проход PSO сверяется с целями - интерфейс привязывает цель без глубины сам (ui_bind_target)
    g.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    g.RasterizerDesc.CullMode = CULL_MODE_NONE;
    g.RasterizerDesc.ScissorEnable = True;
    g.RasterizerDesc.DepthClipEnable = True;
    g.DepthStencilDesc.DepthEnable = False;
    g.DepthStencilDesc.DepthWriteEnable = False;
    RenderTargetBlendDesc& b = g.BlendDesc.RenderTargets[0];
    b.BlendEnable = True;
    b.SrcBlend = BLEND_FACTOR_SRC_ALPHA;
    b.DestBlend = BLEND_FACTOR_INV_SRC_ALPHA;
    b.BlendOp = BLEND_OPERATION_ADD;
    b.SrcBlendAlpha = BLEND_FACTOR_ONE;
    b.DestBlendAlpha = BLEND_FACTOR_INV_SRC_ALPHA;
    b.BlendOpAlpha = BLEND_OPERATION_ADD;
    b.RenderTargetWriteMask = COLOR_MASK_ALL;

    LayoutElement el[3];
    el[0].HLSLSemantic = "POSITION";
    el[0].NumComponents = 2;
    el[0].ValueType = VT_FLOAT32;
    el[0].IsNormalized = False;
    el[0].RelativeOffset = Uint32(offsetof(ImDrawVert, pos));
    el[1].HLSLSemantic = "TEXCOORD";
    el[1].NumComponents = 2;
    el[1].ValueType = VT_FLOAT32;
    el[1].IsNormalized = False;
    el[1].RelativeOffset = Uint32(offsetof(ImDrawVert, uv));
    el[2].HLSLSemantic = "COLOR";
    el[2].NumComponents = 4;
    el[2].ValueType = VT_UINT8;
    el[2].IsNormalized = True;
    el[2].RelativeOffset = Uint32(offsetof(ImDrawVert, col));
    for (LayoutElement& e : el)
        e.Stride = sizeof(ImDrawVert);
    if (diligent_device()->GetDeviceInfo().IsVulkanDevice()) // net1138: location по таблице семантик (dg_pso.cpp vk_input_location)
    {
        el[0].InputIndex = 0; // POSITION
        el[1].InputIndex = 10; // TEXCOORD0
        el[2].InputIndex = 8; // COLOR0
    }
    g.InputLayout.LayoutElements = el;
    g.InputLayout.NumElements = 3;

    ShaderResourceVariableDesc vars[] = {{SHADER_TYPE_PIXEL, "texture0", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC}};
    SamplerDesc smp;
    smp.MinFilter = smp.MagFilter = smp.MipFilter = FILTER_TYPE_LINEAR;
    smp.AddressU = smp.AddressV = smp.AddressW = TEXTURE_ADDRESS_CLAMP;
    ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "sampler0", smp}};
    ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
    ci.PSODesc.ResourceLayout.Variables = vars;
    ci.PSODesc.ResourceLayout.NumVariables = 1;
    ci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    ci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    dev->CreateGraphicsPipelineState(ci, &g_im.pso);
    if (!g_im.pso)
        return false;

    BufferDesc cbd;
    cbd.Name = "dg imgui constants";
    cbd.Size = sizeof(float) * 16;
    cbd.Usage = USAGE_DYNAMIC;
    cbd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    cbd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(cbd, nullptr, &g_im.cb);
    if (!g_im.cb)
        return false;
    if (IShaderResourceVariable* v = g_im.pso->GetStaticVariableByName(SHADER_TYPE_VERTEX, "vertexBuffer"))
        v->Set(g_im.cb);
    g_im.pso->CreateShaderResourceBinding(&g_im.srb, true);
    if (!g_im.srb)
        return false;
    g_im.tex_var = g_im.srb->GetVariableByName(SHADER_TYPE_PIXEL, "texture0");
    return g_im.tex_var != nullptr;
}

void destroy_texture(ImTextureData* tex)
{
    if (ImTex* t = static_cast<ImTex*>(tex->BackendUserData))
    {
        g_im.own.erase(reinterpret_cast<const void*>(static_cast<intptr_t>(tex->TexID)));
        IM_DELETE(t);
        tex->SetTexID(ImTextureID_Invalid);
        tex->BackendUserData = nullptr;
    }
    tex->SetStatus(ImTextureStatus_Destroyed);
}

void update_texture(ImTextureData* tex, IDeviceContext* ctx)
{
    IRenderDevice* dev = diligent_device();
    if (tex->Status == ImTextureStatus_WantCreate && dev)
    {
        TextureDesc td;
        td.Name = "dg imgui texture";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = Uint32(tex->Width);
        td.Height = Uint32(tex->Height);
        td.MipLevels = 1;
        td.Format = TEX_FORMAT_RGBA8_UNORM;
        td.Usage = USAGE_DEFAULT;
        td.BindFlags = Diligent::BIND_SHADER_RESOURCE;
        TextureSubResData sub;
        sub.pData = tex->GetPixels();
        sub.Stride = Uint64(tex->Width) * 4;
        TextureData data{&sub, 1};
        ImTex* t = IM_NEW(ImTex)();
        dev->CreateTexture(td, &data, &t->tex);
        t->srv = t->tex ? t->tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
        if (!t->srv)
        {
            IM_DELETE(t);
            tex->SetStatus(ImTextureStatus_Destroyed);
            return;
        }
        g_im.own[t->srv] = t->srv;
        tex->SetTexID(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(t->srv))); // net847
        tex->BackendUserData = t;
        tex->SetStatus(ImTextureStatus_OK);
    }
    else if (tex->Status == ImTextureStatus_WantUpdates)
    {
        ImTex* t = static_cast<ImTex*>(tex->BackendUserData);
        if (t && t->tex)
            for (const ImTextureRect& r : tex->Updates)
            {
                Box box;
                box.MinX = r.x;
                box.MaxX = Uint32(r.x + r.w);
                box.MinY = r.y;
                box.MaxY = Uint32(r.y + r.h);
                TextureSubResData sub;
                sub.pData = tex->GetPixelsAt(r.x, r.y);
                sub.Stride = Uint64(tex->GetPitch());
                (::xray::render::dg::state_foreign(), ctx)->UpdateTexture(t->tex, 0, 0, box, sub, imgui_tm(),
                    imgui_tm());
            }
        tex->SetStatus(ImTextureStatus_OK);
    }
    if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0)
        destroy_texture(tex);
}

bool grow(RefCntAutoPtr<IBuffer>& buf, Uint32& cap, Uint32 need, Uint32 elem, Diligent::BIND_FLAGS bind, Uint32 extra)
{
    if (buf && cap >= need)
        return true;
    buf.Release();
    cap = need + extra;
    BufferDesc bd;
    bd.Name = bind == Diligent::BIND_VERTEX_BUFFER ? "dg imgui vertices" : "dg imgui indices";
    bd.Size = Uint64(cap) * elem;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = bind;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    if (IRenderDevice* dev = diligent_device())
        dev->CreateBuffer(bd, nullptr, &buf);
    return buf != nullptr;
}

void setup_state(ImDrawData* dd, IDeviceContext* ctx, Uint32 fb_w, Uint32 fb_h)
{
    Viewport vp;
    vp.Width = dd->DisplaySize.x * dd->FramebufferScale.x;
    vp.Height = dd->DisplaySize.y * dd->FramebufferScale.y;
    vp.MinDepth = 0.f;
    vp.MaxDepth = 1.f;
    ctx->SetViewports(1, &vp, fb_w, fb_h);
    void* p = nullptr;
    ctx->MapBuffer(g_im.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
    if (p)
    {
        const float L = dd->DisplayPos.x, R = dd->DisplayPos.x + dd->DisplaySize.x;
        const float T = dd->DisplayPos.y, B = dd->DisplayPos.y + dd->DisplaySize.y;
        const float mvp[4][4] = {
            {2.0f / (R - L), 0.0f, 0.0f, 0.0f},
            {0.0f, 2.0f / (T - B), 0.0f, 0.0f},
            {0.0f, 0.0f, 0.5f, 0.0f},
            {(R + L) / (L - R), (T + B) / (B - T), 0.5f, 1.0f},
        };
        std::memcpy(p, mvp, sizeof(mvp));
        ctx->UnmapBuffer(g_im.cb, MAP_WRITE);
    }
    IBuffer* vbs[] = {g_im.vb};
    const Uint64 offs[] = {0};
    (::xray::render::dg::state_foreign(), ctx)->SetVertexBuffers(0, 1, vbs, offs, imgui_tm(), SET_VERTEX_BUFFERS_FLAG_RESET);
    (::xray::render::dg::state_foreign(), ctx)->SetIndexBuffer(g_im.ib, 0, imgui_tm());
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_im.pso);
}

void render(ImDrawData* dd, IDeviceContext* ctx)
{
    if (!dd || dd->DisplaySize.x <= 0.f || dd->DisplaySize.y <= 0.f || !g_im.pso)
        return;
    if (dd->Textures)
        for (ImTextureData* tex : *dd->Textures)
            if (tex->Status != ImTextureStatus_OK)
                update_texture(tex, ctx);
    if (dd->TotalVtxCount <= 0)
        return;
    if (!grow(g_im.vb, g_im.vb_size, Uint32(dd->TotalVtxCount), sizeof(ImDrawVert), Diligent::BIND_VERTEX_BUFFER, 5000) ||
        !grow(g_im.ib, g_im.ib_size, Uint32(dd->TotalIdxCount), sizeof(ImDrawIdx), Diligent::BIND_INDEX_BUFFER, 10000))
        return;
    void* vp = nullptr;
    void* ip = nullptr;
    ctx->MapBuffer(g_im.vb, MAP_WRITE, MAP_FLAG_DISCARD, vp);
    ctx->MapBuffer(g_im.ib, MAP_WRITE, MAP_FLAG_DISCARD, ip);
    if (vp && ip)
    {
        ImDrawVert* vd = static_cast<ImDrawVert*>(vp);
        ImDrawIdx* id = static_cast<ImDrawIdx*>(ip);
        for (const ImDrawList* dl : dd->CmdLists)
        {
            std::memcpy(vd, dl->VtxBuffer.Data, dl->VtxBuffer.Size * sizeof(ImDrawVert));
            std::memcpy(id, dl->IdxBuffer.Data, dl->IdxBuffer.Size * sizeof(ImDrawIdx));
            vd += dl->VtxBuffer.Size;
            id += dl->IdxBuffer.Size;
        }
    }
    if (vp)
        ctx->UnmapBuffer(g_im.vb, MAP_WRITE);
    if (ip)
        ctx->UnmapBuffer(g_im.ib, MAP_WRITE);
    if (!vp || !ip)
        return;

    // движок ставил состояние D3D11 напрямую - кэш Diligent забыть
    RefCntAutoPtr<IDeviceContextD3D11> d11(ctx, IID_DeviceContextD3D11);
    static const float blend_factor[4] = {0.f, 0.f, 0.f, 0.f};
    if (d11)
        d11->ForgetCachedState(blend_factor, 0);
    const Uint32 fb_w = Uint32(dd->DisplaySize.x * dd->FramebufferScale.x);
    const Uint32 fb_h = Uint32(dd->DisplaySize.y * dd->FramebufferScale.y);
    setup_state(dd, ctx, fb_w, fb_h);

    int idx_off = 0, vtx_off = 0;
    const ImVec2 clip_off = dd->DisplayPos, clip_scale = dd->FramebufferScale;
    for (const ImDrawList* dl : dd->CmdLists)
    {
        for (int c = 0; c < dl->CmdBuffer.Size; ++c)
        {
            const ImDrawCmd* cmd = &dl->CmdBuffer[c];
            if (cmd->UserCallback)
            {
                if (cmd->UserCallback == ImDrawCallback_ResetRenderState)
                    setup_state(dd, ctx, fb_w, fb_h);
                else
                    cmd->UserCallback(dl, cmd);
                continue;
            }
            const ImVec2 cmin((cmd->ClipRect.x - clip_off.x) * clip_scale.x, (cmd->ClipRect.y - clip_off.y) * clip_scale.y);
            const ImVec2 cmax((cmd->ClipRect.z - clip_off.x) * clip_scale.x, (cmd->ClipRect.w - clip_off.y) * clip_scale.y);
            if (cmax.x <= cmin.x || cmax.y <= cmin.y)
                continue;
            Rect r{Int32(cmin.x), Int32(cmin.y), Int32(cmax.x), Int32(cmax.y)};
            ctx->SetScissorRects(1, &r, fb_w, fb_h);
            ITextureView* view = view_for(cmd->GetTexID());
            g_im.tex_var->Set(view, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
            (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_im.srb, imgui_tm());
            DrawIndexedAttribs a;
            a.NumIndices = cmd->ElemCount;
            a.IndexType = sizeof(ImDrawIdx) == 2 ? VT_UINT16 : VT_UINT32;
            a.FirstIndexLocation = cmd->IdxOffset + idx_off;
            a.BaseVertex = cmd->VtxOffset + vtx_off;
            a.Flags = DRAW_FLAG_NONE;
            ctx->DrawIndexed(a);
            ++g_im.draws;
        }
        idx_off += dl->IdxBuffer.Size;
        vtx_off += dl->VtxBuffer.Size;
    }
    if (d11)
        d11->ForgetCachedState(blend_factor, 0); // и движку следом - CBackend::Invalidate (dxImGuiRender)
}

// окна вне главного (multi-viewport): цепочки обмена Diligent
void vp_create(ImGuiViewport* viewport)
{
    ViewportData* vd = IM_NEW(ViewportData)();
    viewport->RendererUserData = vd;
    void* hwnd = viewport->PlatformHandleRaw ? viewport->PlatformHandleRaw : viewport->PlatformHandle;
    if (!hwnd)
        return;
    vd->sc.Attach(new_swapchain(hwnd, Uint32(viewport->Size.x), Uint32(viewport->Size.y), false)); // net852
}

void vp_destroy(ImGuiViewport* viewport)
{
    if (ViewportData* vd = static_cast<ViewportData*>(viewport->RendererUserData))
    {
        release_bound_targets();
        IM_DELETE(vd);
    }
    viewport->RendererUserData = nullptr;
}

void vp_set_size(ImGuiViewport* viewport, ImVec2 size)
{
    ViewportData* vd = static_cast<ViewportData*>(viewport->RendererUserData);
    if (vd && vd->sc)
    {
        release_bound_targets();
        vd->sc->Resize(Uint32(size.x), Uint32(size.y), SURFACE_TRANSFORM_OPTIMAL);
    }
}

void vp_render(ImGuiViewport* viewport, void*)
{
    ViewportData* vd = static_cast<ViewportData*>(viewport->RendererUserData);
    IDeviceContext* ctx = diligent_context();
    if (!vd || !vd->sc || !ctx)
        return;
    ITextureView* rtv = vd->sc->GetCurrentBackBufferRTV();
    RefCntAutoPtr<IDeviceContextD3D11> d11(ctx, IID_DeviceContextD3D11);
    if (!rtv)
        return;
    if (d11)
        d11->SetRenderTargetsKeepViewport(1, &rtv, nullptr);
    else
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, imgui_tm()); // net851: область вывода ставит render

    if (!(viewport->Flags & ImGuiViewportFlags_NoRendererClear))
    {
        const float clear[4] = {0.f, 0.f, 0.f, 1.f};
        ctx->ClearRenderTarget(rtv, clear, imgui_tm());
    }
    render(viewport->DrawData, ctx);
}

void vp_swap(ImGuiViewport* viewport, void*)
{
    ViewportData* vd = static_cast<ViewportData*>(viewport->RendererUserData);
    if (vd && vd->sc)
        vd->sc->Present(0);
}
} // namespace

bool imgui_init()
{
    if (!diligent_device() || !diligent_context() || strstr(Core.Params, "-dg_native_imgui"))
        return false;
    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = "dg_imgui (Diligent)";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures |
        ImGuiBackendFlags_RendererHasViewports;
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    pio.Renderer_TextureMaxWidth = pio.Renderer_TextureMaxHeight = xray::render::rhi::REQ_TEXTURE2D_U_OR_V_DIMENSION; // net860
    pio.Renderer_CreateWindow = vp_create;
    pio.Renderer_DestroyWindow = vp_destroy;
    pio.Renderer_SetWindowSize = vp_set_size;
    pio.Renderer_RenderWindow = vp_render;
    pio.Renderer_SwapBuffers = vp_swap;
    g_im = Backend{};
    g_im.on = true;
    Msg("* dg: ImGui is rendered by Diligent (dg_imgui)");
    return true;
}

bool imgui_on() { return g_im.on; }

void imgui_invalidate()
{
    if (!g_im.on)
        return;
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        if (tex->RefCount == 1)
            destroy_texture(tex);
    g_im.tex_var = nullptr;
    g_im.srb.Release();
    g_im.pso.Release();
    g_im.cb.Release();
    g_im.vb.Release();
    g_im.ib.Release();
    g_im.vb_size = g_im.ib_size = 0;
}

void imgui_shutdown()
{
    if (!g_im.on)
        return;
    ImGui::DestroyPlatformWindows();
    imgui_invalidate();
    Msg("* dg: ImGui via Diligent - draws %llu, textures not from Diligent %llu", (unsigned long long)g_im.draws,
        (unsigned long long)g_im.foreign);
    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = nullptr;
    io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures |
        ImGuiBackendFlags_RendererHasViewports);
    ImGui::GetPlatformIO().ClearRendererHandlers();
    g_im = Backend{};
}

void imgui_new_frame()
{
    if (g_im.on && !g_im.pso && !imgui_create_objects())
        Msg("! dg: ImGui objects were not created by Diligent");
}

void imgui_render(ImDrawData* data)
{
    if (IDeviceContext* ctx = diligent_context())
        render(data, ctx);
}
} // namespace xray::render::dg
