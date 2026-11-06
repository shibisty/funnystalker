#pragma once
// net840 (A3.5.4, doc/architecture_plan.md): типы объектов RHI, которыми говорит движок (общий код xrRender,
// xrRender_R2, xrRenderDX11). Сейчас в обоих модулях (R4 и DG) это интерфейсы D3D11 - замена имён без смены поведения.
// Дальше в модуле DG группы типов по одной переводятся на объекты Diligent (запросы, сэмплеры, шейдеры, буферы,
// текстуры и виды, устройство и контекст) - тогда реестры «родной указатель -> Diligent» не нужны, а D3D12/Vulkan -
// выбор бэкенда Diligent (-r_api). Модуль R4 остаётся на D3D11.
// Код бэкенда (dg_*.cpp, dx11HW) по-прежнему пишет типы D3D11 явно.
#include <atomic>
#include "Engine/Render/xrRender/RhiStateDesc.h" // net857
#include "Engine/Render/xrRender/RhiResourceDesc.h" // net858
#include "Engine/Render/xrRender/RhiMiscDesc.h" // net860
// net847 (A3.5.4.3e2): текстуры и виды движка - объекты Diligent; их интерфейсы движку видны целиком (AddRef/Release,
// _RELEASE как у COM). Путь - от корня репозитория (у движка свои Texture.h/Buffer.h); определения платформы Diligent -
// у проекта (vcxproj / xrDiligent в CMake)
#include "../../../Externals/DiligentCore/Graphics/GraphicsEngine/interface/Texture.h"
#include "../../../Externals/DiligentCore/Graphics/GraphicsEngine/interface/TextureView.h"
#include "../../../Externals/DiligentCore/Graphics/GraphicsEngine/interface/BufferView.h"
// net849 (A3.5.4.4a): устройство движка - IRenderDevice Diligent (ссылки - _RELEASE/_SHOW_REF)
#include "../../../Externals/DiligentCore/Graphics/GraphicsEngine/interface/RenderDevice.h"
// net842 (A3.5.4.3): группы, уже переведённые на объекты Diligent (у них AddRef/Release, как у COM); тип - только
// указатель, вызовы - через функции слоя DG (dg_diligent.h), ссылки - rhi::add_ref/rhi::release (заголовки Diligent
// движку не нужны)
namespace Diligent
{
struct IQuery;
struct ISampler; // net843
struct IShader; // net844
struct IBuffer; // net845
struct IDeviceContext; // net848
} // namespace Diligent

namespace xray::render::rhi
{
// net843 (A3.5.4.3): смешивание, растеризация, глубина - объект движка с описанием (PSO Diligent строится из него);
// объекта API нет. Ссылки - как у COM (кэши состояний отпускают через _RELEASE)
template <class Desc>
class StateObject
{
public:
    explicit StateObject(const Desc& d) : m_desc(d) {}
    unsigned long AddRef() { return ++m_refs; }
    unsigned long Release()
    {
        const unsigned long r = --m_refs;
        if (!r)
            delete this;
        return r;
    }
    void GetDesc(Desc* d) const { *d = m_desc; }
    const Desc& desc() const { return m_desc; }

private:
    Desc m_desc;
    std::atomic<unsigned long> m_refs{1};
};
// ссылки объектов Diligent (определения - dg_diligent.cpp)
void add_ref(Diligent::ISampler* s);
void release(Diligent::ISampler* s);
// net844: шейдер - движок держит одну ссылку на объект (SVS/SPS/...); отпускание - через слой DG: PSO с этим шейдером
// снимаются в конце кадра (pso_frame_end), затем ссылка отпускается
void add_ref(Diligent::IShader* s);
void release(Diligent::IShader* s);
// net845: буферы - ссылки (таблица привязок и т.п.); владелец отпускает через dg::release_buffer (снимает учёт)
void add_ref(Diligent::IBuffer* b);
void release(Diligent::IBuffer* b);
unsigned long refs(Diligent::IBuffer* b); // число ссылок (для учёта stats_manager)
// ссылки объектов движка/D3D11 (у них AddRef/Release); для объектов Diligent - перегрузки выше
template <class T>
inline void add_ref(T* p)
{
    if (p)
        p->AddRef();
}
template <class T>
inline void release(T* p)
{
    if (p)
        p->Release();
}
template <class T>
inline unsigned long refs(T* p)
{
    if (!p)
        return 0;
    p->AddRef();
    return static_cast<unsigned long>(p->Release());
}

// net847: текстура любой размерности - ITexture (размерность - в описании); вид - ITextureView (тип - в описании)
using Resource = Diligent::ITexture;
using Texture = Diligent::ITexture;
using Texture1D = Diligent::ITexture;
using Texture2D = Diligent::ITexture;
using Texture3D = Diligent::ITexture;
using Buffer = Diligent::IBuffer; // net845: вершины, индексы, константы

using View = Diligent::ITextureView;
using SRV = Diligent::ITextureView;
using RTV = Diligent::ITextureView;
using DSV = Diligent::ITextureView;
using UAV = Diligent::ITextureView;
using BufferSRV = Diligent::IBufferView; // net847: вид буфера прохода (трава GPU t8/t9)

// net844 (A3.5.4.3): шейдеры - IShader Diligent (стадия - в его описании); входного формата как объекта нет - он
// в PSO (из dx11_dcl_code объявления), тип не определён: любое обращение - ошибка сборки
using VertexShader = Diligent::IShader;
using PixelShader = Diligent::IShader;
using GeometryShader = Diligent::IShader;
using HullShader = Diligent::IShader;
using DomainShader = Diligent::IShader;
using ComputeShader = Diligent::IShader;
struct InputLayout;

using SamplerState = Diligent::ISampler; // net843
// net857 (G.3 d): описания - свои (RhiStateDesc.h), без d3d11.h
using BlendState = StateObject<BlendDesc>;
using RasterizerState = StateObject<RasterizerDesc>;
using DepthStencilState = StateObject<DepthStencilDesc>;

using Query = Diligent::IQuery; // net842
// net848 (A3.5.4.3f): контексты движка (CHW::d3d_contexts_pool) - контексты Diligent; вызовы - только через слой DG.
// net849 (A3.5.4.4a): устройство - IRenderDevice Diligent; возможности, форматы, снимок экрана - через слой DG
using Device = Diligent::IRenderDevice;
using Context = Diligent::IDeviceContext;
} // namespace xray::render::rhi
