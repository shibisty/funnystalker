// net805 (A3.5.2.1, doc/architecture_plan.md): теневой кэш PSO - см. dg_diligent.h (PsoState).
// Перепись net800 дала 289 наборов состояний на сессию: строим объект конвейера Diligent на каждый новый набор
// прямо из состояния D3D11 и ничего им не рисуем. Что проверяем: каждый набор игры переводится (шейдеры есть у
// Diligent, входной формат и форматы целей знакомы, Diligent принимает описание); сколько стоит создание. Кэш -
// заготовка A3.5.2.2 (CBackend рисует через PSO и SRB).
// Без предкомпилированного заголовка - как dg_diligent.cpp.
#include "Common/Common.hpp"
#include "xrCore/xrCore.h"

#include <d3d11.h>
#include <d3dcompiler.h> // net809: отражение шейдера - регистры ресурсов

#undef VERIFY
#include "RenderDevice.h"
#include "PipelineResourceSignature.h" // PipelineState.h, Shader.h - через него (имя Shader.h есть и у движка)
#include "RefCntAutoPtr.hpp"
#include "PipelineStateD3D11.h" // net810: объекты D3D11 у PSO
#include "DeviceContextD3D11.h" // net811: ForgetCachedState

#include "dg_diligent.h"
#include "dg_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace xray::render::dg
{
namespace
{
using namespace Diligent;

ULONG refs(IUnknown* u)
{
    u->AddRef();
    return u->Release();
}

struct ShaderEntry
{
    RefCntAutoPtr<IShader> shader;
    ULONG own{}; // ссылок на родной объект у самого Diligent
};

struct PsoEntry
{
    RefCntAutoPtr<IPipelineState> pso; // пусто - не построился (повторно не пробуем)
    ID3D11DeviceChild* shaders[6]{};
    // net810: объекты D3D11 PSO (живут, пока жив pso), сверка - один раз на запись
    ID3D11InputLayout* layout{};
    ID3D11BlendState* blend{};
    ID3D11RasterizerState* raster{};
    ID3D11DepthStencilState* depth{};
    bool d3d11{}, verified{};
};

struct DrawStats
{
    u64 applied{}, checked{}, no_pso{}, mismatched{};
    u64 via_context{}, deferred{}, mask_fix{}; // net811
};
std::atomic<int> g_draw{}; // net810: 0 выкл, 1 подмена, 2 сверка; net811: 3 - через контекст Diligent
DrawStats g_draw_stats;
std::vector<std::string> g_mismatch_notes;

struct Stats
{
    u64 notes{}, hits{}, created{}, failed{};
    u64 no_shader{}, bad_layout{}, bad_format{}, rejected{}; // причины отказа
    u64 evicted{};
    double ms_total{}, ms_max{};
};

std::atomic<bool> g_on{};
int g_mode{1}; // net808: 1 - Diligent перенумеровывает привязки, 2 - исходные слоты шейдеров (PSO_CREATE_FLAG_DONT_REMAP_SHADER_RESOURCES)
std::mutex g_lock; // реестр шейдеров и кэш: шейдеры создаются и в потоках загрузки, рисование - и на воркерах
std::unordered_map<ID3D11DeviceChild*, ShaderEntry> g_shaders;
std::unordered_map<unsigned long long, PsoEntry> g_cache;
Stats g_stats;
std::vector<std::string> g_fail_notes; // первые причины отказа - в итог
size_t g_sweep_pos{};

void fail_note(const char* what)
{
    if (g_fail_notes.size() < 8)
        g_fail_notes.emplace_back(what);
}

IShader* find_shader(ID3D11DeviceChild* native)
{
    if (!native)
        return nullptr;
    const auto it = g_shaders.find(native);
    return it == g_shaders.end() ? nullptr : it->second.shader.RawPtr();
}

BLEND_FACTOR blend_factor(D3D11_BLEND b)
{
    const int v = int(b);
    if (v >= 1 && v <= 11) // ZERO .. SRC_ALPHA_SAT - тот же порядок
        return static_cast<BLEND_FACTOR>(v);
    if (v >= 14 && v <= 19) // BLEND_FACTOR .. INV_SRC1_ALPHA (у D3D11 12-13 пропущены)
        return static_cast<BLEND_FACTOR>(v - 2);
    return BLEND_FACTOR_UNDEFINED;
}

PRIMITIVE_TOPOLOGY topology(int t)
{
    switch (t)
    {
    case D3D11_PRIMITIVE_TOPOLOGY_POINTLIST: return PRIMITIVE_TOPOLOGY_POINT_LIST;
    case D3D11_PRIMITIVE_TOPOLOGY_LINELIST: return PRIMITIVE_TOPOLOGY_LINE_LIST;
    case D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP: return PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST: return PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP: return PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ: return PRIMITIVE_TOPOLOGY_LINE_LIST_ADJ;
    case D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ: return PRIMITIVE_TOPOLOGY_LINE_STRIP_ADJ;
    case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ: return PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_ADJ;
    case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ: return PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_ADJ;
    default:
        if (t >= D3D11_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST && t <= D3D11_PRIMITIVE_TOPOLOGY_32_CONTROL_POINT_PATCHLIST)
            return static_cast<PRIMITIVE_TOPOLOGY>(
                PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST + (t - D3D11_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST));
        return PRIMITIVE_TOPOLOGY_UNDEFINED;
    }
}

// формат элемента вершины -> тип, число компонент, нормализация (обратное TypeToDXGI_Format Diligent)
bool vertex_format(DXGI_FORMAT f, LayoutElement& e)
{
    struct Row { DXGI_FORMAT f; VALUE_TYPE vt; Uint32 n; bool norm; };
    static constexpr Row rows[] = {
        {DXGI_FORMAT_R32_FLOAT, VT_FLOAT32, 1, false}, {DXGI_FORMAT_R32G32_FLOAT, VT_FLOAT32, 2, false},
        {DXGI_FORMAT_R32G32B32_FLOAT, VT_FLOAT32, 3, false}, {DXGI_FORMAT_R32G32B32A32_FLOAT, VT_FLOAT32, 4, false},
        {DXGI_FORMAT_R16G16_FLOAT, VT_FLOAT16, 2, false}, {DXGI_FORMAT_R16G16B16A16_FLOAT, VT_FLOAT16, 4, false},
        {DXGI_FORMAT_R8G8B8A8_UNORM, VT_UINT8, 4, true}, {DXGI_FORMAT_R8G8B8A8_UINT, VT_UINT8, 4, false},
        {DXGI_FORMAT_R8G8B8A8_SNORM, VT_INT8, 4, true}, {DXGI_FORMAT_R8G8B8A8_SINT, VT_INT8, 4, false},
        {DXGI_FORMAT_R16G16_SINT, VT_INT16, 2, false}, {DXGI_FORMAT_R16G16B16A16_SINT, VT_INT16, 4, false},
        {DXGI_FORMAT_R16G16_SNORM, VT_INT16, 2, true}, {DXGI_FORMAT_R16G16B16A16_SNORM, VT_INT16, 4, true},
        {DXGI_FORMAT_R16G16_UNORM, VT_UINT16, 2, true}, {DXGI_FORMAT_R16G16B16A16_UNORM, VT_UINT16, 4, true},
        {DXGI_FORMAT_R16G16_UINT, VT_UINT16, 2, false}, {DXGI_FORMAT_R16G16B16A16_UINT, VT_UINT16, 4, false},
        {DXGI_FORMAT_R32_UINT, VT_UINT32, 1, false}, {DXGI_FORMAT_R32G32_UINT, VT_UINT32, 2, false},
        {DXGI_FORMAT_R32G32B32A32_UINT, VT_UINT32, 4, false}, {DXGI_FORMAT_R32_SINT, VT_INT32, 1, false},
    };
    for (const Row& r : rows)
        if (r.f == f)
        {
            e.ValueType = r.vt;
            e.NumComponents = r.n;
            e.IsNormalized = r.norm;
            return true;
        }
    return false;
}

void evict_shader(ID3D11DeviceChild* native)
{
    for (auto it = g_cache.begin(); it != g_cache.end();)
    {
        bool uses = false;
        for (ID3D11DeviceChild* s : it->second.shaders)
            uses |= s == native;
        if (uses)
        {
            it = g_cache.erase(it);
            ++g_stats.evicted;
        }
        else
            ++it;
    }
}


// net809 (A3.5.2.2): явная сигнатура с исходными регистрами шейдеров. Diligent D3D11 раздаёт регистры подряд
// (AllocBindPoints: по стадии и диапазону CB/SRV/сэмплер/UAV, в порядке ресурсов сигнатуры - сортировка по типу
// переменной устойчивая, тип у всех MUTABLE). Ресурсы стадии кладутся по возрастанию регистра, пропуски
// закрываются заглушками-массивами нужной длины - выданные номера совпадают с регистрами шейдера, и PSO
// с PSO_CREATE_FLAG_DONT_REMAP_SHADER_RESOURCES проходит сверку (у net808 не проходили dg_grass_inst в t8, s_position в t1).
struct SigRes
{
    int range; // 0 CB, 1 SRV, 2 сэмплер, 3 UAV
    UINT reg, count;
    std::string name;
    SHADER_RESOURCE_TYPE type;
    PIPELINE_RESOURCE_FLAGS flags;
};

bool reflect_stage(IShader* sh, std::vector<SigRes>& out, std::string& why)
{
    const void* code = nullptr;
    Uint64 size = 0;
    sh->GetBytecode(&code, size);
    if (!code || !size)
    {
        why = "no bytecode";
        return false;
    }
    ID3D11ShaderReflection* refl = nullptr;
    if (FAILED(D3DReflect(code, SIZE_T(size), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&refl))) || !refl)
    {
        why = "D3DReflect failed";
        return false;
    }
    D3D11_SHADER_DESC sd{};
    refl->GetDesc(&sd);
    bool ok = true;
    for (UINT i = 0; i < sd.BoundResources && ok; ++i)
    {
        D3D11_SHADER_INPUT_BIND_DESC bd{};
        refl->GetResourceBindingDesc(i, &bd);
        SigRes r{};
        r.reg = bd.BindPoint;
        r.count = bd.BindCount ? bd.BindCount : 1;
        r.flags = PIPELINE_RESOURCE_FLAG_NONE;
        switch (bd.Type)
        {
        case D3D_SIT_CBUFFER: r.range = 0; r.type = SHADER_RESOURCE_TYPE_CONSTANT_BUFFER; break;
        case D3D_SIT_TEXTURE:
            r.range = 1;
            if (bd.Dimension == D3D_SRV_DIMENSION_BUFFER)
            {
                r.type = SHADER_RESOURCE_TYPE_BUFFER_SRV;
                r.flags = PIPELINE_RESOURCE_FLAG_FORMATTED_BUFFER;
            }
            else
                r.type = SHADER_RESOURCE_TYPE_TEXTURE_SRV;
            break;
        case D3D_SIT_STRUCTURED:
        case D3D_SIT_BYTEADDRESS: r.range = 1; r.type = SHADER_RESOURCE_TYPE_BUFFER_SRV; break;
        case D3D_SIT_SAMPLER: r.range = 2; r.type = SHADER_RESOURCE_TYPE_SAMPLER; break;
        case D3D_SIT_UAV_RWTYPED:
            r.range = 3;
            if (bd.Dimension == D3D_SRV_DIMENSION_BUFFER)
            {
                r.type = SHADER_RESOURCE_TYPE_BUFFER_UAV;
                r.flags = PIPELINE_RESOURCE_FLAG_FORMATTED_BUFFER;
            }
            else
                r.type = SHADER_RESOURCE_TYPE_TEXTURE_UAV;
            break;
        case D3D_SIT_UAV_RWSTRUCTURED:
        case D3D_SIT_UAV_RWBYTEADDRESS: r.range = 3; r.type = SHADER_RESOURCE_TYPE_BUFFER_UAV; break;
        default:
            why = std::string("unsupported resource type of ") + (bd.Name ? bd.Name : "?");
            ok = false;
            continue;
        }
        // массивы SM5: элементы перечисляются по одному - "name[i]"; имя без индекса, как у Diligent
        std::string nm = bd.Name ? bd.Name : "";
        const size_t br = nm.find('[');
        if (br != std::string::npos)
        {
            const UINT idx = UINT(atoi(nm.c_str() + br + 1));
            nm.resize(br);
            while (!nm.empty() && (nm.back() == ' ' || nm.back() == '\t'))
                nm.pop_back();
            if (!out.empty() && out.back().name == nm && out.back().range == r.range)
            {
                out.back().count = std::max(out.back().count, idx + 1);
                continue;
            }
            r.reg = bd.BindPoint >= idx ? bd.BindPoint - idx : bd.BindPoint;
            r.count = idx + 1;
        }
        r.name = nm;
        out.push_back(std::move(r));
    }
    refl->Release();
    return ok;
}

// stages[i] - шейдер и его стадия; num_rt - UAV пиксельного шейдера у D3D11 начинаются после целей
bool build_signature(IRenderDevice* device, const char* name, IShader* const* shaders, const SHADER_TYPE* types,
    int count, Uint32 num_rt, RefCntAutoPtr<IPipelineResourceSignature>& sig, std::string& why)
{
    std::deque<std::string> names; // имена до создания сигнатуры (deque - адреса строк не переезжают)
    std::vector<PipelineResourceDesc> res;
    for (int st = 0; st < count; ++st)
    {
        if (!shaders[st])
            continue;
        std::vector<SigRes> list;
        if (!reflect_stage(shaders[st], list, why))
            return false;
        for (int range = 0; range < 4; ++range)
        {
            std::vector<const SigRes*> in_range;
            for (const SigRes& r : list)
                if (r.range == range)
                    in_range.push_back(&r);
            std::sort(in_range.begin(), in_range.end(), [](const SigRes* a, const SigRes* b) { return a->reg < b->reg; });
            UINT cursor = (range == 3 && types[st] == SHADER_TYPE_PIXEL) ? num_rt : 0;
            static constexpr SHADER_RESOURCE_TYPE pad_type[] = {SHADER_RESOURCE_TYPE_CONSTANT_BUFFER,
                SHADER_RESOURCE_TYPE_TEXTURE_SRV, SHADER_RESOURCE_TYPE_SAMPLER, SHADER_RESOURCE_TYPE_TEXTURE_UAV};
            for (const SigRes* r : in_range)
            {
                if (r->reg < cursor)
                {
                    why = "register overlap at " + r->name;
                    return false;
                }
                if (r->reg > cursor)
                {
                    names.push_back("__xr_pad_" + std::to_string(int(types[st])) + "_" + std::to_string(range) + "_" +
                        std::to_string(cursor));
                    res.push_back(PipelineResourceDesc{types[st], names.back().c_str(), r->reg - cursor, pad_type[range],
                        SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE});
                }
                names.push_back(r->name);
                res.push_back(PipelineResourceDesc{types[st], names.back().c_str(), r->count, r->type,
                    SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE, r->flags});
                cursor = r->reg + r->count;
            }
        }
    }
    PipelineResourceSignatureDesc sd;
    sd.Name = name;
    sd.Resources = res.data();
    sd.NumResources = Uint32(res.size());
    sd.BindingIndex = 0;
    device->CreatePipelineResourceSignature(sd, &sig);
    if (!sig)
    {
        why = "signature rejected by Diligent";
        return false;
    }
    return true;
}

// под g_lock
void build(unsigned long long key, const PsoState& s)
{
    PsoEntry& entry = g_cache[key]; // запись и при отказе: тот же набор не пробуем каждый вызов
    ID3D11DeviceChild* natives[6] = {s.vs, s.ps, s.gs, s.hs, s.ds, s.cs};
    for (int i = 0; i < 6; ++i)
        entry.shaders[i] = natives[i];
    IRenderDevice* device = diligent_device();
    if (!device)
        return;

    const auto t0 = std::chrono::steady_clock::now();
    const auto finish = [&](bool ok) {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        g_stats.ms_total += ms;
        g_stats.ms_max = std::max(g_stats.ms_max, ms);
        ++(ok ? g_stats.created : g_stats.failed);
    };

    for (ID3D11DeviceChild* n : natives)
        if (n && !find_shader(n))
        {
            ++g_stats.no_shader;
            fail_note("shader not created by Diligent (-dg_native_shaders or fallback)");
            finish(false);
            return;
        }

    char name[48];
    xr_sprintf(name, "xr_pso_%016llx", key);

    if (s.cs)
    {
        ComputePipelineStateCreateInfo ci;
        ci.PSODesc.Name = name;
        ci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
        ci.pCS = find_shader(s.cs);
        RefCntAutoPtr<IPipelineResourceSignature> sig; // net809
        IPipelineResourceSignature* sigs[1]{};
        if (g_mode == 2)
        {
            ci.Flags |= PSO_CREATE_FLAG_DONT_REMAP_SHADER_RESOURCES; // net808
            IShader* sh[1] = {ci.pCS};
            const SHADER_TYPE ty[1] = {SHADER_TYPE_COMPUTE};
            std::string why;
            if (!build_signature(device, name, sh, ty, 1, 0, sig, why))
            {
                ++g_stats.rejected;
                fail_note(("signature: " + why).c_str());
                finish(false);
                return;
            }
            sigs[0] = sig;
            ci.ppResourceSignatures = sigs;
            ci.ResourceSignaturesCount = 1;
            ci.PSODesc.ResourceLayout = PipelineResourceLayoutDesc{};
        }
        device->CreateComputePipelineState(ci, &entry.pso);
        if (!entry.pso)
        {
            ++g_stats.rejected;
            fail_note("compute PSO rejected by Diligent (see dg: Diligent messages above)");
        }
        finish(entry.pso != nullptr);
        return;
    }

    GraphicsPipelineStateCreateInfo ci;
    ci.PSODesc.Name = name;
    ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    // привязки - как у D3D11: у каждой стадии свои ресурсы (DefaultVariableMergeStages не задан), меняются между
    // вызовами (MUTABLE) - SRB на материал, A3.5.2.2
    ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    if (g_mode == 2)
        ci.Flags |= PSO_CREATE_FLAG_DONT_REMAP_SHADER_RESOURCES; // net808: шейдеры как есть, слоты сверяются с сигнатурой
    ci.pVS = find_shader(s.vs);
    ci.pPS = find_shader(s.ps);
    ci.pGS = find_shader(s.gs);
    ci.pHS = find_shader(s.hs);
    ci.pDS = find_shader(s.ds);
    GraphicsPipelineDesc& g = ci.GraphicsPipeline;

    // входной формат
    std::vector<LayoutElement> elements(s.layout_count);
    for (unsigned i = 0; i < s.layout_count; ++i)
    {
        const D3D11_INPUT_ELEMENT_DESC& d = s.layout[i];
        LayoutElement& e = elements[i];
        e.HLSLSemantic = d.SemanticName;
        e.InputIndex = d.SemanticIndex;
        e.BufferSlot = d.InputSlot;
        e.RelativeOffset = d.AlignedByteOffset == D3D11_APPEND_ALIGNED_ELEMENT ? LAYOUT_ELEMENT_AUTO_OFFSET : d.AlignedByteOffset;
        e.Frequency = d.InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA ? INPUT_ELEMENT_FREQUENCY_PER_INSTANCE :
                                                                          INPUT_ELEMENT_FREQUENCY_PER_VERTEX;
        e.InstanceDataStepRate = d.InstanceDataStepRate;
        if (!vertex_format(d.Format, e))
        {
            ++g_stats.bad_layout;
            fail_note("vertex element format not mapped");
            finish(false);
            return;
        }
    }
    g.InputLayout.LayoutElements = elements.data();
    g.InputLayout.NumElements = Uint32(elements.size());
    g.PrimitiveTopology = topology(s.topology);

    // смешивание
    if (s.blend)
    {
        D3D11_BLEND_DESC d{};
        s.blend->GetDesc(&d);
        g.BlendDesc.AlphaToCoverageEnable = d.AlphaToCoverageEnable != FALSE;
        g.BlendDesc.IndependentBlendEnable = d.IndependentBlendEnable != FALSE;
        for (int i = 0; i < 8; ++i)
        {
            const D3D11_RENDER_TARGET_BLEND_DESC& r = d.RenderTarget[i];
            RenderTargetBlendDesc& o = g.BlendDesc.RenderTargets[i];
            o.BlendEnable = r.BlendEnable != FALSE;
            o.SrcBlend = blend_factor(r.SrcBlend);
            o.DestBlend = blend_factor(r.DestBlend);
            o.BlendOp = static_cast<BLEND_OPERATION>(r.BlendOp); // ADD..MAX - тот же порядок (1..5)
            o.SrcBlendAlpha = blend_factor(r.SrcBlendAlpha);
            o.DestBlendAlpha = blend_factor(r.DestBlendAlpha);
            o.BlendOpAlpha = static_cast<BLEND_OPERATION>(r.BlendOpAlpha);
            o.RenderTargetWriteMask = static_cast<COLOR_MASK>(r.RenderTargetWriteMask); // биты те же
        }
    }
    // растеризация (нет состояния - умолчания D3D11: заливка, отсечение задних, обрезка по глубине)
    if (s.raster)
    {
        D3D11_RASTERIZER_DESC d{};
        s.raster->GetDesc(&d);
        RasterizerStateDesc& r = g.RasterizerDesc;
        r.FillMode = d.FillMode == D3D11_FILL_WIREFRAME ? FILL_MODE_WIREFRAME : FILL_MODE_SOLID;
        r.CullMode = static_cast<CULL_MODE>(d.CullMode); // NONE, FRONT, BACK - 1..3
        r.FrontCounterClockwise = d.FrontCounterClockwise != FALSE;
        r.DepthBias = d.DepthBias;
        r.DepthBiasClamp = d.DepthBiasClamp;
        r.SlopeScaledDepthBias = d.SlopeScaledDepthBias;
        r.DepthClipEnable = d.DepthClipEnable != FALSE;
        r.ScissorEnable = d.ScissorEnable != FALSE;
        r.AntialiasedLineEnable = d.AntialiasedLineEnable != FALSE;
    }
    // глубина и трафарет: сравнения и операции - тот же порядок (1..8)
    if (s.depth)
    {
        D3D11_DEPTH_STENCIL_DESC d{};
        s.depth->GetDesc(&d);
        DepthStencilStateDesc& z = g.DepthStencilDesc;
        z.DepthEnable = d.DepthEnable != FALSE;
        z.DepthWriteEnable = d.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
        z.DepthFunc = static_cast<COMPARISON_FUNCTION>(d.DepthFunc);
        z.StencilEnable = d.StencilEnable != FALSE;
        z.StencilReadMask = d.StencilReadMask;
        z.StencilWriteMask = d.StencilWriteMask;
        const auto face = [](const D3D11_DEPTH_STENCILOP_DESC& f, StencilOpDesc& o) {
            o.StencilFailOp = static_cast<STENCIL_OP>(f.StencilFailOp);
            o.StencilDepthFailOp = static_cast<STENCIL_OP>(f.StencilDepthFailOp);
            o.StencilPassOp = static_cast<STENCIL_OP>(f.StencilPassOp);
            o.StencilFunc = static_cast<COMPARISON_FUNCTION>(f.StencilFunc);
        };
        face(d.FrontFace, z.FrontFace);
        face(d.BackFace, z.BackFace);
    }
    else
    {
        g.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_LESS; // умолчание D3D11
    }

    // цели: форматы видов, число выборок - у ресурса
    Uint32 samples = 1;
    const auto samples_of = [&samples](ID3D11View* v) {
        ID3D11Resource* res = nullptr;
        v->GetResource(&res);
        if (!res)
            return;
        ID3D11Texture2D* t2 = nullptr;
        if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&t2))) && t2)
        {
            D3D11_TEXTURE2D_DESC td{};
            t2->GetDesc(&td);
            samples = std::max<Uint32>(samples, td.SampleDesc.Count);
            t2->Release();
        }
        res->Release();
    };
    Uint8 n_rt = 0;
    for (unsigned i = 0; i < s.rt_count && i < 8; ++i)
    {
        ID3D11RenderTargetView* rtv = s.rt[i];
        if (!rtv)
            continue;
        D3D11_RENDER_TARGET_VIEW_DESC d{};
        rtv->GetDesc(&d);
        const auto f = static_cast<TEXTURE_FORMAT>(tex_format_from_dxgi(int(d.Format)));
        if (f == TEX_FORMAT_UNKNOWN)
        {
            ++g_stats.bad_format;
            fail_note("render target format not mapped");
            finish(false);
            return;
        }
        g.RTVFormats[i] = f;
        n_rt = Uint8(i + 1);
        samples_of(rtv);
    }
    g.NumRenderTargets = n_rt;
    if (s.zb)
    {
        D3D11_DEPTH_STENCIL_VIEW_DESC d{};
        s.zb->GetDesc(&d);
        g.DSVFormat = static_cast<TEXTURE_FORMAT>(tex_format_from_dxgi(int(d.Format)));
        if (g.DSVFormat == TEX_FORMAT_UNKNOWN)
        {
            ++g_stats.bad_format;
            fail_note("depth format not mapped");
            finish(false);
            return;
        }
        samples_of(s.zb);
    }
    g.SmplDesc.Count = Uint8(samples);

    RefCntAutoPtr<IPipelineResourceSignature> sig; // net809: исходные регистры шейдеров
    IPipelineResourceSignature* sigs[1]{};
    if (g_mode == 2)
    {
        IShader* sh[5] = {ci.pVS, ci.pPS, ci.pGS, ci.pHS, ci.pDS};
        const SHADER_TYPE ty[5] = {SHADER_TYPE_VERTEX, SHADER_TYPE_PIXEL, SHADER_TYPE_GEOMETRY, SHADER_TYPE_HULL,
            SHADER_TYPE_DOMAIN};
        std::string why;
        if (!build_signature(device, name, sh, ty, 5, n_rt, sig, why))
        {
            ++g_stats.rejected;
            fail_note(("signature: " + why).c_str());
            finish(false);
            return;
        }
        sigs[0] = sig;
        ci.ppResourceSignatures = sigs;
        ci.ResourceSignaturesCount = 1;
        ci.PSODesc.ResourceLayout = PipelineResourceLayoutDesc{}; // с явной сигнатурой раскладка не задаётся
    }

    device->CreateGraphicsPipelineState(ci, &entry.pso);
    if (!entry.pso)
    {
        ++g_stats.rejected;
        // net807: какие шейдеры - причину Diligent пишет выше строками «! dg: Diligent:»
        const auto nm = [](IShader* sh) { return sh && sh->GetDesc().Name ? sh->GetDesc().Name : "-"; };
        string512 what;
        xr_sprintf(what, "graphics PSO rejected by Diligent: vs %s, ps %s, gs %s", nm(ci.pVS), nm(ci.pPS), nm(ci.pGS));
        fail_note(what);
    }
    finish(entry.pso != nullptr);
}


// net810: сверка описаний D3D11 - объект движка (nullptr - умолчание D3D11) против объекта PSO; значимые поля
void mismatch(const char* what)
{
    if (g_mismatch_notes.size() < 16)
        g_mismatch_notes.emplace_back(what);
}

bool same_blend(ID3D11BlendState* eng, ID3D11BlendState* pso, std::string& why)
{
    D3D11_BLEND_DESC a{}, b{};
    if (eng)
        eng->GetDesc(&a);
    else
        for (auto& rt : a.RenderTarget)
            rt = {FALSE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO,
                D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    if (pso)
        pso->GetDesc(&b);
    if (a.AlphaToCoverageEnable != b.AlphaToCoverageEnable)
        return why = "blend.AlphaToCoverage", false;
    const int n = a.IndependentBlendEnable ? 8 : 1;
    for (int i = 0; i < n; ++i)
    {
        const auto& x = a.RenderTarget[i];
        const auto& y = b.RenderTarget[b.IndependentBlendEnable ? i : 0];
        if (x.RenderTargetWriteMask != y.RenderTargetWriteMask)
            return why = "blend.WriteMask rt" + std::to_string(i), false;
        if (!!x.BlendEnable != !!y.BlendEnable)
            return why = "blend.Enable rt" + std::to_string(i), false;
        if (x.BlendEnable &&
            (x.SrcBlend != y.SrcBlend || x.DestBlend != y.DestBlend || x.BlendOp != y.BlendOp ||
                x.SrcBlendAlpha != y.SrcBlendAlpha || x.DestBlendAlpha != y.DestBlendAlpha || x.BlendOpAlpha != y.BlendOpAlpha))
            return why = "blend.factors rt" + std::to_string(i), false;
    }
    return true;
}

bool same_raster(ID3D11RasterizerState* eng, ID3D11RasterizerState* pso, std::string& why)
{
    D3D11_RASTERIZER_DESC a{D3D11_FILL_SOLID, D3D11_CULL_BACK, FALSE, 0, 0.f, 0.f, TRUE, FALSE, FALSE, FALSE}, b{};
    if (eng)
        eng->GetDesc(&a);
    if (pso)
        pso->GetDesc(&b);
    if (a.FillMode != b.FillMode) return why = "raster.FillMode", false;
    if (a.CullMode != b.CullMode) return why = "raster.CullMode", false;
    if (!!a.FrontCounterClockwise != !!b.FrontCounterClockwise) return why = "raster.FrontCCW", false;
    if (a.DepthBias != b.DepthBias || a.DepthBiasClamp != b.DepthBiasClamp || a.SlopeScaledDepthBias != b.SlopeScaledDepthBias)
        return why = "raster.DepthBias", false;
    if (!!a.DepthClipEnable != !!b.DepthClipEnable) return why = "raster.DepthClip", false;
    if (!!a.ScissorEnable != !!b.ScissorEnable) return why = "raster.Scissor", false;
    if (!!a.AntialiasedLineEnable != !!b.AntialiasedLineEnable) return why = "raster.AALine", false;
    if (!!a.MultisampleEnable != !!b.MultisampleEnable) return why = "raster.MultisampleEnable (Diligent = AALine)", false;
    return true;
}

bool same_depth(ID3D11DepthStencilState* eng, ID3D11DepthStencilState* pso, std::string& why)
{
    D3D11_DEPTH_STENCIL_DESC a{TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS, FALSE, 0xFF, 0xFF,
        {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS},
        {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS}}, b{};
    if (eng)
        eng->GetDesc(&a);
    if (pso)
        pso->GetDesc(&b);
    if (!!a.DepthEnable != !!b.DepthEnable) return why = "depth.Enable", false;
    if (a.DepthEnable && (a.DepthWriteMask != b.DepthWriteMask || a.DepthFunc != b.DepthFunc))
        return why = "depth.Write/Func", false;
    if (!!a.StencilEnable != !!b.StencilEnable) return why = "stencil.Enable", false;
    if (a.StencilEnable)
    {
        if (a.StencilReadMask != b.StencilReadMask || a.StencilWriteMask != b.StencilWriteMask)
            return why = "stencil.Masks", false;
        const auto eq = [](const D3D11_DEPTH_STENCILOP_DESC& x, const D3D11_DEPTH_STENCILOP_DESC& y) {
            return x.StencilFailOp == y.StencilFailOp && x.StencilDepthFailOp == y.StencilDepthFailOp &&
                x.StencilPassOp == y.StencilPassOp && x.StencilFunc == y.StencilFunc;
        };
        if (!eq(a.FrontFace, b.FrontFace)) return why = "stencil.FrontFace", false;
        if (!eq(a.BackFace, b.BackFace)) return why = "stencil.BackFace", false;
    }
    return true;
}

// под g_lock
void draw_entry_d3d11(PsoEntry& e)
{
    e.d3d11 = true;
    if (!e.pso)
        return;
    RefCntAutoPtr<IPipelineStateD3D11> p11(e.pso, IID_PipelineStateD3D11);
    if (!p11)
        return;
    e.layout = p11->GetD3D11InputLayout();
    e.blend = p11->GetD3D11BlendState();
    e.raster = p11->GetD3D11RasterizerState();
    e.depth = p11->GetD3D11DepthStencilState();
}

void log_stats(const char* tag)
{
    const Stats& st = g_stats;
    Msg("* %s: notes %llu, hits %llu; PSO built %llu, failed %llu (no Diligent shader %llu, vertex format %llu, "
        "target format %llu, rejected %llu); in cache %u, evicted %llu; build %.1f ms total, max %.2f ms; "
        "shaders in registry %u; mode %d (%s)%s",
        tag, (unsigned long long)st.notes, (unsigned long long)st.hits, (unsigned long long)st.created,
        (unsigned long long)st.failed, (unsigned long long)st.no_shader, (unsigned long long)st.bad_layout,
        (unsigned long long)st.bad_format, (unsigned long long)st.rejected, unsigned(g_cache.size()),
        (unsigned long long)st.evicted, st.ms_total, st.ms_max, unsigned(g_shaders.size()), g_mode,
        g_mode == 2 ? "original shader slots" : "remapped bindings", g_on ? "" : " - off");
    for (const std::string& n : g_fail_notes)
        Msg("~ %s: failed - %s", tag, n.c_str());
}
} // namespace

void pso_register_shader(ID3D11DeviceChild* native, IShader* shader)
{
    if (!native || !shader)
        return;
    std::lock_guard guard(g_lock);
    ShaderEntry& e = g_shaders[native];
    e.shader = shader;
    e.own = refs(native);
}

void pso_frame_end()
{
    // шейдер, у которого остались только ссылки Diligent, движок отпустил: снять его и PSO с ним (адрес может
    // достаться новому шейдеру - ключ кэша на указателях). Часть реестра за кадр
    std::lock_guard guard(g_lock);
    if (g_shaders.empty())
        return;
    const size_t budget = std::max<size_t>(16, g_shaders.size() / 64);
    if (g_sweep_pos >= g_shaders.size())
        g_sweep_pos = 0;
    auto it = g_shaders.begin();
    std::advance(it, g_sweep_pos);
    for (size_t n = 0; n < budget && it != g_shaders.end(); ++n)
    {
        if (refs(it->first) <= it->second.own)
        {
            evict_shader(it->first);
            it = g_shaders.erase(it);
        }
        else
        {
            ++it;
            ++g_sweep_pos;
        }
    }
    if (it == g_shaders.end())
        g_sweep_pos = 0;
}

void pso_release()
{
    std::lock_guard guard(g_lock);
    if (g_stats.notes)
        log_stats("dg: pso shadow");
    if (g_draw || g_draw_stats.applied || g_draw_stats.checked) // net812: итог r_pso_draw и при выходе без «r_pso_draw 0»
    {
        const DrawStats& d = g_draw_stats;
        Msg("* dg: pso draw (mode %d): applied %llu (via Diligent context %llu, deferred %llu, sample mask fixed %llu), "
            "checked %llu, no PSO %llu, mismatched sets %llu",
            g_draw.load(), (unsigned long long)d.applied, (unsigned long long)d.via_context,
            (unsigned long long)d.deferred, (unsigned long long)d.mask_fix, (unsigned long long)d.checked,
            (unsigned long long)d.no_pso, (unsigned long long)d.mismatched);
        g_draw = 0;
    }
    g_cache.clear();
    g_shaders.clear();
    g_on = false;
}

void pso_log()
{
    std::lock_guard guard(g_lock);
    log_stats("dg_resources: pso shadow");
}

bool pso_shadow_on()
{
    static const bool from_cmdline = [] {
        if (strstr(Core.Params, "-dg_pso_shadow"))
            g_on = true;
        return true;
    }();
    (void)from_cmdline;
    return g_on.load(std::memory_order_relaxed);
}

void pso_shadow_set(int mode)
{
    std::lock_guard guard(g_lock);
    const bool on = mode != 0;
    if (on && (!g_on || mode != g_mode))
    {
        g_mode = (mode == 2 || g_draw) ? 2 : 1; // net810: при r_pso_draw - только исходные слоты
        g_stats = Stats{};
        g_fail_notes.clear();
        g_cache.clear(); // заново: построить и посчитать с нуля
        g_on = true;
        Msg("* r_pso_shadow: on, mode %d (building a Diligent PSO for every new state set, nothing is drawn with it)", g_mode);
        return;
    }
    g_on = on;
    log_stats("r_pso_shadow");
}


int pso_draw_mode() { return g_draw.load(std::memory_order_relaxed); }

void pso_draw_set(int mode)
{
    std::lock_guard guard(g_lock);
    mode = mode < 0 ? 0 : mode > 3 ? 3 : mode;
    if (mode && g_mode != 2)
    {
        g_mode = 2; // подмена - только PSO с исходными слотами (net809)
        g_cache.clear();
    }
    if (mode && !g_draw)
    {
        g_draw_stats = DrawStats{};
        g_mismatch_notes.clear();
        for (auto& [k, e] : g_cache)
            e.verified = false;
    }
    const int was = g_draw.exchange(mode);
    if (mode)
    {
        Msg("* r_pso_draw: %s", mode == 1 ? "on - draw state (input layout, blend, raster, depth) from Diligent PSO" :
                mode == 2 ? "check - compare engine state objects with PSO ones, no substitution" :
                            "on - Diligent context sets the PSO (SetPipelineState), deferred contexts as mode 1");
        return;
    }
    const DrawStats& d = g_draw_stats;
    Msg("* r_pso_draw: applied %llu (via Diligent context %llu, deferred %llu, sample mask fixed %llu), checked %llu, "
        "no PSO %llu, mismatched sets %llu (was mode %d) - off",
        (unsigned long long)d.applied, (unsigned long long)d.via_context, (unsigned long long)d.deferred,
        (unsigned long long)d.mask_fix, (unsigned long long)d.checked, (unsigned long long)d.no_pso,
        (unsigned long long)d.mismatched, was);
    for (const std::string& n : g_mismatch_notes)
        Msg("~ r_pso_draw: mismatch - %s", n.c_str());
}

void pso_draw_apply(unsigned long long key, const PsoState& s, ID3D11DeviceContext* ctx, unsigned stencil_ref,
    unsigned sample_mask)
{
    const int mode = g_draw.load(std::memory_order_relaxed);
    if (!mode || !ctx)
        return;
    std::lock_guard guard(g_lock);
    auto it = g_cache.find(key);
    if (it == g_cache.end())
    {
        build(key, s);
        it = g_cache.find(key);
    }
    PsoEntry& e = it->second;
    if (!e.d3d11)
        draw_entry_d3d11(e);
    if (!e.pso || !e.blend || !e.raster || !e.depth)
    {
        ++g_draw_stats.no_pso;
        return;
    }
    if (!e.verified)
    {
        e.verified = true;
        std::string why;
        if (!same_blend(s.blend, e.blend, why) || !same_raster(s.raster, e.raster, why) || !same_depth(s.depth, e.depth, why))
        {
            ++g_draw_stats.mismatched;
            const char* n = e.pso->GetDesc().Name;
            mismatch((std::string(n ? n : "?") + ": " + why).c_str());
        }
    }
    if (mode == 2)
    {
        ++g_draw_stats.checked;
        return;
    }
    static const float blend_factor[4] = {0.f, 0.f, 0.f, 0.f}; // как у StateManager
    if (mode == 3)
    {
        // net811: состояние ставит сам контекст Diligent (SetPipelineState); контекст движка без Diligent за ним
        // (-dg_native_contexts) - по-старому, как в режиме 1
        // net813: и отложенные - у каждого контекста движка свой контекст Diligent (dg_diligent.cpp)
        IDeviceContext* dctx = diligent_context_for(ctx);
        RefCntAutoPtr<IDeviceContextD3D11> d11(dctx, IID_DeviceContextD3D11);
        if (d11)
        {
            // движок менял контекст в обход Diligent - кэш Diligent забыть, коэффициенты и трафарет - движка
            d11->ForgetCachedState(blend_factor, stencil_ref);
            dctx->SetPipelineState(e.pso);
            if (sample_mask != 0xFFFFFFFFu) // у PSO маска выборок - из описания (0xFFFFFFFF), у движка своя
            {
                ctx->OMSetBlendState(e.blend, blend_factor, sample_mask);
                ++g_draw_stats.mask_fix;
            }
            ++g_draw_stats.via_context;
            ++g_draw_stats.applied;
            return;
        }
        ++g_draw_stats.deferred;
    }
    ctx->IASetInputLayout(e.layout);
    ctx->OMSetBlendState(e.blend, blend_factor, sample_mask);
    ctx->RSSetState(e.raster);
    ctx->OMSetDepthStencilState(e.depth, stencil_ref);
    ++g_draw_stats.applied;
}

void pso_shadow_note(unsigned long long key, const PsoState& s)
{
    std::lock_guard guard(g_lock);
    ++g_stats.notes;
    if (g_cache.find(key) != g_cache.end())
    {
        ++g_stats.hits;
        return;
    }
    build(key, s);
}
} // namespace xray::render::dg
