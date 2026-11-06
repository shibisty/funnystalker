// net421 (RT2, doc/render_plan.md «Тесты рендера»): устройство без окна - D3D11 на WARP (программный адаптер, есть
// на любой Windows и в CI) и Diligent поверх него, как в модуле DG (фаза 2.1, dg_diligent.cpp). Проверяется то, на
// чём стоит переезд обёрток DG на Diligent (фаза 2.2): подключение к чужому устройству, очистка цели Diligent и
// чтение через D3D11, текстура D3D11 в обёртке Diligent, работа вперемешку с прямыми вызовами D3D11.
// Только Windows; без WARP случаи пропускаются с сообщением.
#include "tests.h"

#if defined(_WIN32)

#    include <d3d11.h>

// VERIFY есть и у xrCore, и у Diligent (DebugUtilities.hpp): ниже xrCore-версия не нужна
#    undef VERIFY
#    include "DeviceContextD3D11.h"
#    include "EngineFactoryD3D11.h"
#    include "RefCntAutoPtr.hpp"
#    include "RenderDeviceD3D11.h"
#    include "TextureD3D11.h"
#    include "TextureViewD3D11.h"

#    include "../../Engine/Render/xrRender/dg/dg_buffers.h"  // net422
#    include "../../Engine/Render/xrRender/dg/dg_textures.h" // net424

#    include <d3dcompiler.h>

#    include <cstdint>
#    include <cstdlib>
#    include <cstring>
#    include <string>
#    include <thread>
#    include <vector>

using namespace Diligent;

namespace
{
struct Warp
{
    ID3D11Device* device{};
    ID3D11DeviceContext* context{};

    Warp()
    {
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0 };
        D3D_FEATURE_LEVEL got{};
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 1, D3D11_SDK_VERSION, &device, &got, &context)))
            device = nullptr, context = nullptr;
    }

    ~Warp()
    {
        if (context)
            context->Release();
        if (device)
            device->Release();
    }

    explicit operator bool() const
    {
        return device && context;
    }
};

struct Attached
{
    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;

    explicit Attached(const Warp& w)
    {
        IEngineFactoryD3D11* factory = GetEngineFactoryD3D11();
        if (!factory)
            return;
        EngineD3D11CreateInfo ci;
        IRenderDevice* dev = nullptr;
        IDeviceContext* ctx = nullptr;
        factory->AttachToD3D11Device(w.device, w.context, ci, &dev, &ctx);
        device.Attach(dev);
        context.Attach(ctx);
    }

    explicit operator bool() const
    {
        return device && context;
    }
};

// Пиксель (x, y) текстуры RGBA8 - через D3D11: копия в промежуточную и Map
std::uint32_t read_pixel(const Warp& w, ID3D11Resource* tex, UINT x, UINT y)
{
    ID3D11Texture2D* src = nullptr;
    tex->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&src));
    D3D11_TEXTURE2D_DESC d{};
    src->GetDesc(&d);
    src->Release();
    d.BindFlags = 0;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    ID3D11Texture2D* staging = nullptr;
    if (FAILED(w.device->CreateTexture2D(&d, nullptr, &staging)))
        return 0;
    w.context->CopyResource(staging, tex);
    D3D11_MAPPED_SUBRESOURCE m{};
    std::uint32_t px = 0;
    if (SUCCEEDED(w.context->Map(staging, 0, D3D11_MAP_READ, 0, &m)))
    {
        px = *reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(m.pData) + y * m.RowPitch + x * 4);
        w.context->Unmap(staging, 0);
    }
    staging->Release();
    return px;
}

// RGBA8 в памяти: R - младший байт
bool near_rgba(std::uint32_t px, int r, int g, int b, int a)
{
    const int c[4] = { int(px & 0xff), int((px >> 8) & 0xff), int((px >> 16) & 0xff), int(px >> 24) };
    const int e[4] = { r, g, b, a };
    for (int i = 0; i < 4; ++i)
        if (std::abs(c[i] - e[i]) > 1)
            return false;
    return true;
}

RefCntAutoPtr<ITexture> make_target(IRenderDevice* device, const char* name)
{
    TextureDesc desc;
    desc.Name = name;
    desc.Type = RESOURCE_DIM_TEX_2D;
    desc.Width = 4;
    desc.Height = 4;
    desc.Format = TEX_FORMAT_RGBA8_UNORM;
    desc.BindFlags = BIND_RENDER_TARGET | BIND_SHADER_RESOURCE;
    desc.Usage = USAGE_DEFAULT;
    RefCntAutoPtr<ITexture> tex;
    device->CreateTexture(desc, nullptr, &tex);
    return tex;
}

ID3D11Resource* native(ITexture* tex)
{
    RefCntAutoPtr<ITextureD3D11> t11(tex, IID_TextureD3D11);
    return t11 ? t11->GetD3D11Texture() : nullptr;
}
} // namespace

TEST_CASE("render device: Diligent attaches to a WARP D3D11 device and lets it go (net421)")
{
    Warp w;
    if (!w)
    {
        MESSAGE("no WARP D3D11 device - skipped");
        return;
    }
    // число ссылок до Diligent: наша и немедленного контекста (он держит устройство) - сравниваем с ним, а не с 1
    const auto refs = [](IUnknown* u)
    {
        u->AddRef();
        return u->Release();
    };
    const ULONG device_refs = refs(w.device), context_refs = refs(w.context);
    {
        Attached dg(w);
        REQUIRE(dg);
        CHECK(dg.device->GetDeviceInfo().Type == RENDER_DEVICE_TYPE_D3D11);
        MESSAGE("adapter: " << dg.device->GetAdapterInfo().Description << ", device refs before " << device_refs << ", with Diligent " << refs(w.device));
        CHECK(refs(w.device) > device_refs); // Diligent держит устройство
    }
    // Diligent отпустил устройство и контекст
    CHECK(refs(w.device) == device_refs);
    CHECK(refs(w.context) == context_refs);
}

TEST_CASE("render device: target cleared by Diligent reads back through D3D11 (net421)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    RefCntAutoPtr<ITexture> tex = make_target(dg.device, "rt2 clear");
    REQUIRE(tex);
    ITextureView* rtv = tex->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    dg.context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    const float color[4] = { 0.25f, 0.5f, 0.75f, 1.f };
    dg.context->ClearRenderTarget(rtv, color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    dg.context->Flush();
    const std::uint32_t px = read_pixel(w, native(tex), 2, 3);
    INFO("pixel 0x" << std::hex << px);
    CHECK(near_rgba(px, 64, 128, 191, 255));
}

TEST_CASE("render device: D3D11 texture wrapped in Diligent, copied and mapped by Diligent (net421)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    // текстура «старого» рендера: создана и очищена прямо через D3D11
    D3D11_TEXTURE2D_DESC d{};
    d.Width = d.Height = 4;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* raw = nullptr;
    REQUIRE(SUCCEEDED(w.device->CreateTexture2D(&d, nullptr, &raw)));
    ID3D11RenderTargetView* raw_rtv = nullptr;
    REQUIRE(SUCCEEDED(w.device->CreateRenderTargetView(raw, nullptr, &raw_rtv)));
    const float red[4] = { 1.f, 0.f, 0.f, 1.f };
    w.context->ClearRenderTargetView(raw_rtv, red);

    RefCntAutoPtr<IRenderDeviceD3D11> dev11(dg.device, IID_RenderDeviceD3D11);
    REQUIRE(dev11);
    RefCntAutoPtr<ITexture> wrapped;
    dev11->CreateTexture2DFromD3DResource(raw, RESOURCE_STATE_UNDEFINED, &wrapped);
    REQUIRE(wrapped);
    CHECK(wrapped->GetDesc().Width == 4);
    CHECK(wrapped->GetDesc().Format == TEX_FORMAT_RGBA8_UNORM);

    TextureDesc sd = wrapped->GetDesc();
    sd.Name = "rt2 staging";
    sd.BindFlags = BIND_NONE;
    sd.Usage = USAGE_STAGING;
    sd.CPUAccessFlags = CPU_ACCESS_READ;
    RefCntAutoPtr<ITexture> staging;
    dg.device->CreateTexture(sd, nullptr, &staging);
    REQUIRE(staging);
    CopyTextureAttribs copy(wrapped, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, staging, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    dg.context->CopyTexture(copy);
    dg.context->WaitForIdle();
    MappedTextureSubresource m;
    dg.context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, m);
    REQUIRE(m.pData != nullptr);
    const std::uint32_t px = *static_cast<const std::uint32_t*>(m.pData);
    dg.context->UnmapTextureSubresource(staging, 0, 0);
    INFO("pixel 0x" << std::hex << px);
    CHECK(near_rgba(px, 255, 0, 0, 255));

    raw_rtv->Release();
    raw->Release();
}

// Правило фазы 2.2: после прямых вызовов D3D11 (старый код DG) - InvalidateState, иначе кэш привязок Diligent врёт
TEST_CASE("render device: Diligent and raw D3D11 interleaved with InvalidateState (net421)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    RefCntAutoPtr<ITexture> a = make_target(dg.device, "rt2 a");
    RefCntAutoPtr<ITexture> b = make_target(dg.device, "rt2 b");
    REQUIRE((a && b));
    ITextureView* rtv_a = a->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    dg.context->SetRenderTargets(1, &rtv_a, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    // «старый» код ставит свою цель напрямую
    RefCntAutoPtr<ITextureViewD3D11> rtv_b11(b->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET), IID_TextureViewD3D11);
    REQUIRE(rtv_b11);
    ID3D11RenderTargetView* raw_b = static_cast<ID3D11RenderTargetView*>(rtv_b11->GetD3D11View());
    w.context->OMSetRenderTargets(1, &raw_b, nullptr);
    const float green[4] = { 0.f, 1.f, 0.f, 1.f };
    w.context->ClearRenderTargetView(raw_b, green);

    // Diligent снова за работой: сначала сбросить кэш, потом очистить свою цель
    dg.context->InvalidateState();
    dg.context->SetRenderTargets(1, &rtv_a, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    const float blue[4] = { 0.f, 0.f, 1.f, 1.f };
    dg.context->ClearRenderTarget(rtv_a, blue, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    dg.context->Flush();

    CHECK(near_rgba(read_pixel(w, native(a), 0, 0), 0, 0, 255, 255));
    CHECK(near_rgba(read_pixel(w, native(b), 0, 0), 0, 255, 0, 255));
    // цель D3D11 после Diligent - его, a
    ID3D11RenderTargetView* bound = nullptr;
    w.context->OMGetRenderTargets(1, &bound, nullptr);
    RefCntAutoPtr<ITextureViewD3D11> rtv_a11(rtv_a, IID_TextureViewD3D11);
    CHECK(bound == rtv_a11->GetD3D11View());
    if (bound)
        bound->Release();
}

// ---- net422 (DG фаза 2.2): буферы движка через Diligent (dg_buffers.h) ----
namespace
{
using xray::render::dg::buffer_kind;
using xray::render::dg::BufferRegistry;

// Содержимое буфера - через D3D11: копия в промежуточный и Map
std::vector<std::uint8_t> read_buffer(const Warp& w, ID3D11Buffer* buffer)
{
    D3D11_BUFFER_DESC d{};
    buffer->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    ID3D11Buffer* staging = nullptr;
    std::vector<std::uint8_t> out;
    if (FAILED(w.device->CreateBuffer(&d, nullptr, &staging)))
        return out;
    w.context->CopyResource(staging, buffer);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (SUCCEEDED(w.context->Map(staging, 0, D3D11_MAP_READ, 0, &m)))
    {
        out.assign(static_cast<const std::uint8_t*>(m.pData), static_cast<const std::uint8_t*>(m.pData) + d.ByteWidth);
        w.context->Unmap(staging, 0);
    }
    staging->Release();
    return out;
}

D3D11_BUFFER_DESC desc_of(ID3D11Buffer* b)
{
    D3D11_BUFFER_DESC d{};
    b->GetDesc(&d);
    return d;
}

// как Map у VertexStreamBuffer: запись мимо Diligent
void write_dynamic(const Warp& w, ID3D11Buffer* b, const void* data, std::size_t size)
{
    D3D11_MAPPED_SUBRESOURCE m{};
    REQUIRE(SUCCEEDED(w.context->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)));
    std::memcpy(m.pData, data, size);
    w.context->Unmap(b, 0);
}
} // namespace

TEST_CASE("render device: engine buffers are created by Diligent, used as native D3D11 (net422)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    BufferRegistry reg(dg.device);

    // статический буфер вершин с данными (как VertexStagingBuffer::Unmap)
    float verts[16];
    for (int i = 0; i < 16; ++i)
        verts[i] = float(i) * 0.5f;
    ID3D11Buffer* vb = reg.create(buffer_kind::vertex, sizeof(verts), false, verts);
    REQUIRE(vb);
    CHECK(reg.owns(vb));
    D3D11_BUFFER_DESC d = desc_of(vb);
    CHECK(d.ByteWidth == sizeof(verts));
    CHECK(d.Usage == D3D11_USAGE_DEFAULT);
    CHECK(d.BindFlags == D3D11_BIND_VERTEX_BUFFER);
    CHECK(d.CPUAccessFlags == 0);
    std::vector<std::uint8_t> got = read_buffer(w, vb);
    REQUIRE(got.size() == sizeof(verts));
    CHECK(std::memcmp(got.data(), verts, sizeof(verts)) == 0);

    // статический буфер индексов
    const std::uint16_t idx[6] = { 0, 1, 2, 2, 1, 3 };
    ID3D11Buffer* ib = reg.create(buffer_kind::index, sizeof(idx), false, idx);
    REQUIRE(ib);
    CHECK(desc_of(ib).BindFlags == D3D11_BIND_INDEX_BUFFER);
    got = read_buffer(w, ib);
    REQUIRE(got.size() == sizeof(idx));
    CHECK(std::memcmp(got.data(), idx, sizeof(idx)) == 0);

    // динамический (как VertexStreamBuffer): запись через Map D3D11
    ID3D11Buffer* dyn = reg.create(buffer_kind::vertex, 256, true, nullptr);
    REQUIRE(dyn);
    d = desc_of(dyn);
    CHECK(d.Usage == D3D11_USAGE_DYNAMIC);
    CHECK(d.CPUAccessFlags == D3D11_CPU_ACCESS_WRITE);
    std::uint8_t pattern[256];
    for (int i = 0; i < 256; ++i)
        pattern[i] = std::uint8_t(i * 7 + 3);
    write_dynamic(w, dyn, pattern, sizeof(pattern));
    got = read_buffer(w, dyn);
    REQUIRE(got.size() == sizeof(pattern));
    CHECK(std::memcmp(got.data(), pattern, sizeof(pattern)) == 0);

    // буфер констант (как dx11ConstantBuffer): динамический, размер кратен 16
    ID3D11Buffer* cb = reg.create(buffer_kind::constant, 48, true, nullptr);
    REQUIRE(cb);
    d = desc_of(cb);
    CHECK(d.BindFlags == D3D11_BIND_CONSTANT_BUFFER);
    CHECK(d.ByteWidth == 48);
    CHECK(d.Usage == D3D11_USAGE_DYNAMIC);

    // net423: группы живых - по виду и размеру
    const std::vector<xray::render::dg::BufferGroup> groups = reg.alive_groups();
    REQUIRE(groups.size() == 4);
    bool const_found = false;
    for (const xray::render::dg::BufferGroup& g : groups)
        if (g.kind == buffer_kind::constant)
            const_found = g.size == 48 && g.dynamic && g.count == 1;
    CHECK(const_found);

    const xray::render::dg::BufferStats st = reg.stats();
    CHECK(st.created == 4);
    CHECK(st.alive == 4);
    CHECK(st.alive_dynamic == 2);
    CHECK(st.alive_bytes == sizeof(verts) + sizeof(idx) + 256 + 48);
    for (ID3D11Buffer* b : { vb, ib, dyn, cb })
        CHECK(reg.release(b));
    CHECK(reg.stats().alive == 0);
    CHECK(reg.stats().released == 4);
}

TEST_CASE("render device: DG buffer release drops both references, foreign buffers untouched (net422)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    BufferRegistry reg(dg.device);

    // своя ссылка теста сверху: после release() остаётся только она - ни движка, ни Diligent
    ID3D11Buffer* vb = reg.create(buffer_kind::vertex, 64, false, nullptr);
    REQUIRE(vb);
    vb->AddRef();
    CHECK(reg.release(vb));
    CHECK_FALSE(reg.owns(vb));
    CHECK(vb->Release() == 0);

    // буфер не из реестра (создан движком напрямую) - release() его не трогает
    D3D11_BUFFER_DESC d{};
    d.ByteWidth = 64;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ID3D11Buffer* foreign = nullptr;
    REQUIRE(SUCCEEDED(w.device->CreateBuffer(&d, nullptr, &foreign)));
    CHECK_FALSE(reg.release(foreign));
    CHECK_FALSE(reg.release(nullptr));
    CHECK(foreign->Release() == 0);

    // конец устройства раньше буферов: clear() отпускает объекты Diligent, родные живут на ссылке движка
    ID3D11Buffer* a = reg.create(buffer_kind::index, 32, false, nullptr);
    ID3D11Buffer* b = reg.create(buffer_kind::constant, 16, true, nullptr);
    REQUIRE((a && b));
    CHECK(reg.clear() == 2);
    CHECK(reg.stats().alive == 0);
    CHECK_FALSE(reg.release(a)); // реестр его уже не знает - движок отпускает сам
    CHECK(a->Release() == 0);
    CHECK(b->Release() == 0);
}

TEST_CASE("render device: DG buffers created and released from several threads (net422)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    BufferRegistry reg(dg.device);
    constexpr int threads = 4, per_thread = 100;
    std::vector<std::vector<ID3D11Buffer*>> made(threads);
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t)
        pool.emplace_back(
            [&, t]
            {
                std::uint32_t data[16];
                for (int i = 0; i < per_thread; ++i)
                {
                    for (std::uint32_t& v : data)
                        v = std::uint32_t(t * 1000 + i);
                    made[t].push_back(reg.create(i & 1 ? buffer_kind::index : buffer_kind::vertex, sizeof(data), false, data));
                    // половину - сразу назад, как выгрузка вперемешку с загрузкой
                    if (i % 2 == 0 && made[t].back() && reg.release(made[t].back()))
                        made[t].back() = nullptr;
                }
            });
    for (std::thread& t : pool)
        t.join();
    const xray::render::dg::BufferStats st = reg.stats();
    CHECK(st.failed == 0);
    CHECK(st.created == threads * per_thread);
    CHECK(st.alive == threads * per_thread / 2);
    // содержимое не перепуталось
    std::vector<std::uint8_t> got = read_buffer(w, made[2][1]);
    REQUIRE(got.size() == 64);
    std::uint32_t first = 0;
    std::memcpy(&first, got.data(), 4);
    CHECK(first == 2001u);
    for (auto& v : made)
        for (ID3D11Buffer* b : v)
            if (b)
                CHECK(reg.release(b));
    CHECK(reg.stats().alive == 0);
}

// Рисование старым путём (привязка и Map D3D11) буферами Diligent: треугольник на всю цель, цвет из буфера констант
TEST_CASE("render device: raw D3D11 draw with buffers created by Diligent (net422)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    BufferRegistry reg(dg.device);

    static const char* src = R"(
cbuffer c : register(b0) { float4 color; };
float4 vs(float2 p : POSITION) : SV_Position { return float4(p, 0, 1); }
float4 ps() : SV_Target { return color; }
)";
    ID3DBlob* vs_blob = nullptr;
    ID3DBlob* ps_blob = nullptr;
    REQUIRE(SUCCEEDED(D3DCompile(src, std::strlen(src), "rt2", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vs_blob, nullptr)));
    REQUIRE(SUCCEEDED(D3DCompile(src, std::strlen(src), "rt2", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &ps_blob, nullptr)));
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11InputLayout* layout = nullptr;
    REQUIRE(SUCCEEDED(w.device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs)));
    REQUIRE(SUCCEEDED(w.device->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps)));
    const D3D11_INPUT_ELEMENT_DESC el = { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    REQUIRE(SUCCEEDED(w.device->CreateInputLayout(&el, 1, vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), &layout)));

    // вершины - динамический (поток, Map D3D11), индексы - статический, цвет - буфер констант (Map D3D11)
    const float tri[6] = { -1.f, -1.f, -1.f, 3.f, 3.f, -1.f };
    const std::uint16_t idx[3] = { 0, 1, 2 };
    const float color[4] = { 0.25f, 0.75f, 0.5f, 1.f };
    ID3D11Buffer* vb = reg.create(buffer_kind::vertex, sizeof(tri), true, nullptr);
    ID3D11Buffer* ib = reg.create(buffer_kind::index, sizeof(idx), false, idx);
    ID3D11Buffer* cb = reg.create(buffer_kind::constant, sizeof(color), true, nullptr);
    REQUIRE((vb && ib && cb));
    write_dynamic(w, vb, tri, sizeof(tri));
    write_dynamic(w, cb, color, sizeof(color));

    RefCntAutoPtr<ITexture> target = make_target(dg.device, "rt2 draw");
    REQUIRE(target);
    RefCntAutoPtr<ITextureViewD3D11> rtv11(target->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET), IID_TextureViewD3D11);
    ID3D11RenderTargetView* rtv = static_cast<ID3D11RenderTargetView*>(rtv11->GetD3D11View());
    const float black[4] = { 0.f, 0.f, 0.f, 0.f };
    w.context->ClearRenderTargetView(rtv, black);
    w.context->OMSetRenderTargets(1, &rtv, nullptr);
    D3D11_VIEWPORT vp{ 0.f, 0.f, 4.f, 4.f, 0.f, 1.f };
    w.context->RSSetViewports(1, &vp);
    const UINT stride = 8, offset = 0;
    w.context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    w.context->IASetIndexBuffer(ib, DXGI_FORMAT_R16_UINT, 0);
    w.context->IASetInputLayout(layout);
    w.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    w.context->VSSetShader(vs, nullptr, 0);
    w.context->PSSetShader(ps, nullptr, 0);
    w.context->PSSetConstantBuffers(0, 1, &cb);
    w.context->DrawIndexed(3, 0, 0);
    w.context->ClearState(); // как будто кадр R4 кончился - привязки не держат буферы

    for (UINT y = 0; y < 4; y += 3)
        for (UINT x = 0; x < 4; x += 3)
        {
            const std::uint32_t px = read_pixel(w, native(target), x, y);
            INFO("pixel (" << x << ", " << y << ") 0x" << std::hex << px);
            CHECK(near_rgba(px, 64, 191, 128, 255));
        }

    for (ID3D11Buffer* b : { vb, ib, cb })
        CHECK(reg.release(b));
    layout->Release();
    ps->Release();
    vs->Release();
    ps_blob->Release();
    vs_blob->Release();
}

// ---- net847 (A3.5.4.3e2): реестр текстур DG создаёт ITexture/ITextureView и описывает их в виде D3D11 ----
// (прежние проверки обёрток родных текстур net424/425 - wrap/sweep/forget - сняты вместе с самими обёртками)
namespace
{
using xray::render::dg::NativeTexInfo;
using xray::render::dg::NativeViewInfo;
using xray::render::dg::TextureCreate;
using xray::render::dg::TextureRegistry;
using xray::render::dg::ViewCreate;
} // namespace

TEST_CASE("render device: DG texture registry creates Diligent textures and describes them as D3D11 (net847)")
{
    Warp w;
    if (!w)
        return;
    Attached dg(w);
    REQUIRE(dg);
    TextureRegistry reg(dg.device);

    // цель кадра RGBA16F с SRV/RTV
    TextureCreate c;
    c.dimension = 2;
    c.width = 64;
    c.height = 32;
    c.dxgi_format = int(DXGI_FORMAT_R16G16B16A16_FLOAT);
    c.usage = int(D3D11_USAGE_DEFAULT);
    c.bind = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    ITexture* t = reg.create(c, "test target");
    REQUIRE(t);
    NativeTexInfo i;
    REQUIRE(reg.info(t, i));
    CHECK(i.dim == 2);
    CHECK(i.width == 64);
    CHECK(i.height == 32);
    CHECK(i.format == std::uint32_t(DXGI_FORMAT_R16G16B16A16_FLOAT));
    CHECK((i.bind & D3D11_BIND_RENDER_TARGET) != 0);
    CHECK((i.bind & D3D11_BIND_SHADER_RESOURCE) != 0);

    ViewCreate rv;
    rv.kind = 1; // RTV
    ITextureView* rtv = reg.create_view(t, rv);
    REQUIRE(rtv);
    NativeViewInfo vi;
    REQUIRE(reg.view_info(rtv, vi));
    CHECK(vi.kind == 1);
    CHECK(vi.texture == t);
    CHECK(vi.format == std::uint32_t(DXGI_FORMAT_R16G16B16A16_FLOAT));
    CHECK(vi.dimension == 4); // D3D11_RTV_DIMENSION_TEXTURE2D

    // глубина typeless + DSV/SRV с типизированными форматами (как CRT::create)
    TextureCreate z;
    z.dimension = 2;
    z.width = 64;
    z.height = 32;
    z.dxgi_format = int(DXGI_FORMAT_R24G8_TYPELESS);
    z.bind = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL;
    ITexture* zt = reg.create(z, "test depth");
    REQUIRE(zt);
    ViewCreate dv;
    dv.kind = 2;
    dv.dxgi_format = int(DXGI_FORMAT_D24_UNORM_S8_UINT);
    ITextureView* dsv = reg.create_view(zt, dv);
    REQUIRE(dsv);
    REQUIRE(reg.view_info(dsv, vi));
    CHECK(vi.kind == 2);
    CHECK(vi.format == std::uint32_t(DXGI_FORMAT_D24_UNORM_S8_UINT));
    CHECK(vi.dimension == 3); // D3D11_DSV_DIMENSION_TEXTURE2D

    // тождества для проходов DG и PSO
    CHECK(reg.find(t) == t);
    CHECK(reg.find_view(rtv) == rtv);
    CHECK(reg.stats().created == 2);
    CHECK(reg.stats().views == 2);

    dsv->Release();
    zt->Release();
    rtv->Release();
    t->Release();
}

#endif // _WIN32
