// net965 (U2, doc/ui_plan.md): новый интерфейс (RmlUi, модуль xrUI) через Diligent - как ImGui (dg_imgui.cpp):
// свои PSO, буферы, текстуры; рисуется в оверлее кадра поверх игры (цель - та, что стоит у ImGui).
// Сетки RmlUi - неизменяемые буферы на сетку (RmlUi компилирует их один раз и рисует много кадров);
// цвет и альфа - с умножением (RmlUi 6), смешивание ONE / INV_SRC_ALPHA; текстуры движка (DDS) - без умножения,
// шейдер умножает сам. Ножницы и преобразование (transform RCSS) - есть; маски обрезки и слои фильтров - нет (позже).
// Без предкомпилированного заголовка - как dg_diligent.cpp.
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/frame_census.h" // net1364: замер RmlUi

#include <d3d11.h>

#undef VERIFY
#include "RenderDevice.h"
#include "DeviceContext.h"
#include "DeviceContextD3D11.h"
#include "RefCntAutoPtr.hpp"

#include "dg_diligent.h"
#include "dg_internal.h"

#include <cstring>
#include <unordered_set>

namespace xray::render::dg
{
namespace
{
using namespace Diligent;

constexpr Uint64 kRingVB = 4u << 20, kRingIB = 2u << 20;

constexpr const char* kRmlVS = R"(
cbuffer RmlConstants
{
    float4x4 Transform; // проекция x преобразование, по столбцам
    float4 Params;      // xy - сдвиг сетки (пиксели), z - 1: текстура с умноженной альфой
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
    float  pre : TEXCOORD1;
};
PS_INPUT main(VS_INPUT input)
{
    PS_INPUT o;
    o.pos = mul(Transform, float4(input.pos + Params.xy, 0.f, 1.f));
    o.col = input.col;
    o.uv = input.uv;
    o.pre = Params.z;
    return o;
}
)";

constexpr const char* kRmlPS = R"(
struct PS_INPUT
{
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
    float  pre : TEXCOORD1;
};
SamplerState sampler0;
Texture2D texture0;
float4 main(PS_INPUT i) : SV_Target
{
    float4 t = texture0.Sample(sampler0, i.uv);
    if (i.pre < 0.5f)
        t.rgb *= t.a; // текстура движка - альфа не умножена
    return i.col * t;
}
)";

// net1365: сетка - копия в памяти; на GPU уходит при рисовании через общее кольцо динамических буферов
// (CreateBuffer на сетку стоил ~1.3 мс - до 6 мс/кадр на HUD, замер geom_create)
struct Geometry
{
    xr_vector<u8> vtx;
    xr_vector<u32> idx;
};

struct Texture
{
    RefCntAutoPtr<ITexture> own; // своя (RGBA RmlUi); у текстуры движка - пусто
    ITextureView* view{};
    bool premultiplied{};
};

struct Rml
{
    bool tried{}, on{};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    IShaderResourceVariable* tex_var{};
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IBuffer> ring_vb, ring_ib;
    Uint64 vb_pos{}, ib_pos{};
    bool vb_fresh{}, ib_fresh{}; // первый Map кадра - DISCARD
    Texture white; // для сеток без текстуры
    std::unordered_set<Geometry*> geometries;
    std::unordered_set<Texture*> textures;
    float proj[16]{}, xform[16]{}; // по столбцам
    bool has_xform{};
    Uint32 w{}, h{};
    bool frame{};
    u64 draws{};
};
Rml g_rml;

RESOURCE_STATE_TRANSITION_MODE rml_tm()
{
    return api_d3d11() ? RESOURCE_STATE_TRANSITION_MODE_NONE : RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
}

// C = A x B, все по столбцам
void mul(const float* a, const float* b, float* c)
{
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
        {
            float s = 0.f;
            for (int k = 0; k < 4; ++k)
                s += a[k * 4 + row] * b[col * 4 + k];
            c[col * 4 + row] = s;
        }
}

bool rml_create_objects()
{
    IRenderDevice* dev = diligent_device();
    if (!dev)
        return false;
    ShaderCreateInfo sci;
    sci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    if (diligent_device()->GetDeviceInfo().IsVulkanDevice()) // net1139: у Vulkan нет glslang - HLSL только через DXC
    {
        sci.ShaderCompiler = SHADER_COMPILER_DXC;
        sci.HLSLVersion = {6, 0};
    }
    sci.EntryPoint = "main";
    RefCntAutoPtr<IShader> vs, ps;
    sci.Desc.ShaderType = SHADER_TYPE_VERTEX;
    sci.Desc.Name = "dg rml vs";
    sci.Source = kRmlVS;
    dev->CreateShader(sci, &vs);
    sci.Desc.ShaderType = SHADER_TYPE_PIXEL;
    sci.Desc.Name = "dg rml ps";
    sci.Source = kRmlPS;
    dev->CreateShader(sci, &ps);
    if (!vs || !ps)
        return false;

    GraphicsPipelineStateCreateInfo ci;
    ci.PSODesc.Name = "dg rml";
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
    b.SrcBlend = BLEND_FACTOR_ONE; // умноженная альфа (RmlUi 6)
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
    el[0].RelativeOffset = 0;
    el[1].HLSLSemantic = "COLOR";
    el[1].NumComponents = 4;
    el[1].ValueType = VT_UINT8;
    el[1].IsNormalized = True;
    el[1].RelativeOffset = 8;
    el[2].HLSLSemantic = "TEXCOORD";
    el[2].NumComponents = 2;
    el[2].ValueType = VT_FLOAT32;
    el[2].IsNormalized = False;
    el[2].RelativeOffset = 12;
    for (LayoutElement& e : el)
        e.Stride = 20;
    if (diligent_device()->GetDeviceInfo().IsVulkanDevice()) // net1139: location по таблице семантик (net1133)
    {
        el[0].InputIndex = 0; // POSITION
        el[1].InputIndex = 8; // COLOR0
        el[2].InputIndex = 10; // TEXCOORD0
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
    dev->CreateGraphicsPipelineState(ci, &g_rml.pso);
    if (!g_rml.pso)
        return false;

    BufferDesc cbd;
    cbd.Name = "dg rml constants";
    cbd.Size = sizeof(float) * 20;
    cbd.Usage = USAGE_DYNAMIC;
    cbd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    cbd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(cbd, nullptr, &g_rml.cb);
    {
        BufferDesc rb;
        rb.Name = "dg rml ring vb";
        rb.Usage = USAGE_DYNAMIC;
        rb.BindFlags = Diligent::BIND_VERTEX_BUFFER;
        rb.CPUAccessFlags = CPU_ACCESS_WRITE;
        rb.Size = kRingVB;
        dev->CreateBuffer(rb, nullptr, &g_rml.ring_vb);
        rb.Name = "dg rml ring ib";
        rb.BindFlags = Diligent::BIND_INDEX_BUFFER;
        rb.Size = kRingIB;
        dev->CreateBuffer(rb, nullptr, &g_rml.ring_ib);
        if (!g_rml.ring_vb || !g_rml.ring_ib)
            return false;
    }
    if (!g_rml.cb)
        return false;
    if (IShaderResourceVariable* v = g_rml.pso->GetStaticVariableByName(SHADER_TYPE_VERTEX, "RmlConstants"))
        v->Set(g_rml.cb);
    g_rml.pso->CreateShaderResourceBinding(&g_rml.srb, true);
    if (!g_rml.srb)
        return false;
    g_rml.tex_var = g_rml.srb->GetVariableByName(SHADER_TYPE_PIXEL, "texture0");

    // белая 1x1 - сетки без текстуры (цвет вершины x 1)
    const u32 white = 0xFFFFFFFFu;
    TextureDesc td;
    td.Name = "dg rml white";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = td.Height = 1;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_RGBA8_UNORM;
    td.Usage = USAGE_IMMUTABLE;
    td.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    TextureSubResData sub;
    sub.pData = &white;
    sub.Stride = 4;
    TextureData data{&sub, 1};
    dev->CreateTexture(td, &data, &g_rml.white.own);
    g_rml.white.view = g_rml.white.own ? g_rml.white.own->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
    g_rml.white.premultiplied = true;
    return g_rml.tex_var && g_rml.white.view;
}

void update_constants(IDeviceContext* ctx, float tx, float ty, bool premultiplied)
{
    void* p = nullptr;
    ctx->MapBuffer(g_rml.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
    if (!p)
        return;
    float* f = static_cast<float*>(p);
    if (g_rml.has_xform)
        mul(g_rml.proj, g_rml.xform, f);
    else
        std::memcpy(f, g_rml.proj, sizeof(g_rml.proj));
    f[16] = tx;
    f[17] = ty;
    f[18] = premultiplied ? 1.f : 0.f;
    f[19] = 0.f;
    ctx->UnmapBuffer(g_rml.cb, MAP_WRITE);
}

// копирует данные в кольцо; возвращает смещение или ~0
Uint64 ring_put(IDeviceContext* ctx, IBuffer* buf, Uint64 cap, Uint64& pos, bool& fresh, const void* data, Uint64 size)
{
    if (size > cap)
        return ~Uint64(0);
    pos = (pos + 15) & ~Uint64(15);
    MAP_FLAGS fl = MAP_FLAG_NO_OVERWRITE;
    if (fresh || pos + size > cap)
    {
        fl = MAP_FLAG_DISCARD;
        pos = 0;
        fresh = false;
    }
    void* p = nullptr;
    ctx->MapBuffer(buf, MAP_WRITE, fl, p);
    if (!p)
        return ~Uint64(0);
    std::memcpy(static_cast<u8*>(p) + pos, data, size);
    ctx->UnmapBuffer(buf, MAP_WRITE);
    Uint64 at = pos;
    pos += size;
    return at;
}

void full_scissor(IDeviceContext* ctx)
{
    Rect r{0, 0, Int32(g_rml.w), Int32(g_rml.h)};
    ctx->SetScissorRects(1, &r, g_rml.w, g_rml.h);
}
} // namespace

bool rml_init()
{
    if (g_rml.on)
        return true;
    if (g_rml.tried || !diligent_device() || !diligent_context())
        return false;
    g_rml.tried = true;
    g_rml.on = rml_create_objects();
    Msg(g_rml.on ? "* dg: new UI (RmlUi) is rendered by Diligent (dg_rml)" : "! dg: RmlUi objects were not created by Diligent");
    return g_rml.on;
}

void rml_shutdown()
{
    for (Geometry* g : g_rml.geometries)
        delete g;
    for (Texture* t : g_rml.textures)
        delete t;
    if (g_rml.on)
        Msg("* dg: RmlUi via Diligent - draws %llu", (unsigned long long)g_rml.draws);
    g_rml = Rml{};
}

u64 rml_geometry(const void* vertices, u32 vertex_count, const int* indices, u32 index_count)
{
    if (!g_rml.on || !vertex_count || !index_count)
        return 0;
    frame_census::Scope zgeom("rml", "geom_create"); // net1364/1365: теперь только копия в памяти
    Geometry* g = new Geometry;
    g->vtx.assign(static_cast<const u8*>(vertices), static_cast<const u8*>(vertices) + size_t(vertex_count) * 20);
    g->idx.assign(reinterpret_cast<const u32*>(indices), reinterpret_cast<const u32*>(indices) + index_count);
    g_rml.geometries.insert(g);
    return reinterpret_cast<u64>(g);
}

void rml_release_geometry(u64 geometry)
{
    Geometry* g = reinterpret_cast<Geometry*>(geometry);
    if (g && g_rml.geometries.erase(g))
        delete g;
}

u64 rml_texture_rgba(const u8* rgba, int width, int height)
{
    IRenderDevice* dev = diligent_device();
    if (!g_rml.on || !dev || width <= 0 || height <= 0)
        return 0;
    Texture* t = new Texture;
    TextureDesc td;
    td.Name = "dg rml texture";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = Uint32(width);
    td.Height = Uint32(height);
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_RGBA8_UNORM;
    td.Usage = USAGE_IMMUTABLE;
    td.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    TextureSubResData sub;
    sub.pData = rgba;
    sub.Stride = Uint64(width) * 4;
    TextureData data{&sub, 1};
    dev->CreateTexture(td, &data, &t->own);
    t->view = t->own ? t->own->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
    t->premultiplied = true;
    if (!t->view)
    {
        delete t;
        return 0;
    }
    g_rml.textures.insert(t);
    return reinterpret_cast<u64>(t);
}

u64 rml_texture_view(void* view, bool premultiplied)
{
    if (!g_rml.on || !view)
        return 0;
    Texture* t = new Texture;
    t->view = static_cast<ITextureView*>(view);
    t->premultiplied = premultiplied;
    g_rml.textures.insert(t);
    return reinterpret_cast<u64>(t);
}

void rml_release_texture(u64 texture)
{
    Texture* t = reinterpret_cast<Texture*>(texture);
    if (t && g_rml.textures.erase(t))
        delete t;
}

void rml_begin(int width, int height)
{
    frame_census::Scope zbegin("rml", "begin"); // net1364
    IDeviceContext* ctx = diligent_context();
    g_rml.frame = g_rml.on && ctx && width > 0 && height > 0;
    if (!g_rml.frame)
        return;
    g_rml.w = Uint32(width);
    g_rml.h = Uint32(height);
    // орто: (0,0) - левый верхний угол, y вниз; по столбцам
    std::memset(g_rml.proj, 0, sizeof(g_rml.proj));
    g_rml.proj[0] = 2.f / float(width);
    g_rml.proj[5] = -2.f / float(height);
    g_rml.proj[10] = 1.f;
    g_rml.proj[12] = -1.f;
    g_rml.proj[13] = 1.f;
    g_rml.proj[15] = 1.f;
    g_rml.has_xform = false;
    g_rml.vb_fresh = g_rml.ib_fresh = true;

    // движок ставил состояние D3D11 напрямую - кэш Diligent забыть
    RefCntAutoPtr<IDeviceContextD3D11> d11(ctx, IID_DeviceContextD3D11);
    static const float blend_factor[4] = {0.f, 0.f, 0.f, 0.f};
    if (d11)
        d11->ForgetCachedState(blend_factor, 0);
    Viewport vp;
    vp.Width = float(width);
    vp.Height = float(height);
    vp.MinDepth = 0.f;
    vp.MaxDepth = 1.f;
    ctx->SetViewports(1, &vp, g_rml.w, g_rml.h);
    (state_foreign(), ctx)->SetPipelineState(g_rml.pso);
    full_scissor(ctx);
}

void rml_transform(const float* m)
{
    g_rml.has_xform = m != nullptr;
    if (m)
        std::memcpy(g_rml.xform, m, sizeof(g_rml.xform));
}

void rml_scissor(bool enable, int x, int y, int width, int height)
{
    IDeviceContext* ctx = diligent_context();
    if (!g_rml.frame || !ctx)
        return;
    if (!enable)
    {
        full_scissor(ctx);
        return;
    }
    Rect r{Int32(std::max(x, 0)), Int32(std::max(y, 0)), Int32(std::max(x + width, 0)), Int32(std::max(y + height, 0))};
    ctx->SetScissorRects(1, &r, g_rml.w, g_rml.h);
}

void rml_draw(u64 geometry, float tx, float ty, u64 texture)
{
    IDeviceContext* ctx = diligent_context();
    Geometry* g = reinterpret_cast<Geometry*>(geometry);
    if (!g_rml.frame || !ctx || !g || !g_rml.geometries.count(g))
        return;
    Texture* t = reinterpret_cast<Texture*>(texture);
    if (!t || !g_rml.textures.count(t))
        t = &g_rml.white;
    {
        frame_census::Scope z("rml", "draw_cb"); // net1364: константы (Map DISCARD)
        update_constants(ctx, tx, ty, t->premultiplied);
    }
    {
        frame_census::Scope z("rml", "draw_state"); // net1364: буферы, текстура, SRB
        const Uint64 vo = ring_put(ctx, g_rml.ring_vb, kRingVB, g_rml.vb_pos, g_rml.vb_fresh, g->vtx.data(), g->vtx.size());
        const Uint64 io = ring_put(ctx, g_rml.ring_ib, kRingIB, g_rml.ib_pos, g_rml.ib_fresh, g->idx.data(), g->idx.size() * 4);
        if (vo == ~Uint64(0) || io == ~Uint64(0))
            return;
        IBuffer* vbs[] = {g_rml.ring_vb};
        const Uint64 offs[] = {vo};
        (state_foreign(), ctx)->SetVertexBuffers(0, 1, vbs, offs, rml_tm(), SET_VERTEX_BUFFERS_FLAG_RESET);
        (state_foreign(), ctx)->SetIndexBuffer(g_rml.ring_ib, io, rml_tm());
        g_rml.tex_var->Set(t->view, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
        (state_foreign(), ctx)->CommitShaderResources(g_rml.srb, rml_tm());
    }
    DrawIndexedAttribs a;
    a.NumIndices = Uint32(g->idx.size());
    a.IndexType = VT_UINT32;
    a.Flags = DRAW_FLAG_NONE;
    {
        frame_census::Scope z("rml", "draw_call"); // net1364: DrawIndexed
        ctx->DrawIndexed(a);
    }
    ++g_rml.draws;
}

void rml_end()
{
    frame_census::Scope zend("rml", "end"); // net1364
    IDeviceContext* ctx = diligent_context();
    if (g_rml.frame && ctx)
    {
        RefCntAutoPtr<IDeviceContextD3D11> d11(ctx, IID_DeviceContextD3D11);
        static const float blend_factor[4] = {0.f, 0.f, 0.f, 0.f};
        if (d11)
            d11->ForgetCachedState(blend_factor, 0); // и движку следом - CBackend::Invalidate (dxRmlRender)
    }
    g_rml.frame = false;
}
} // namespace xray::render::dg
