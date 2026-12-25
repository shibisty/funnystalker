// net434 (B4, DG фаза 2.2 (д')): проходы DG на Diligent - см. dg_passes.h.
// Файл без предкомпилированного заголовка (определения и пути Diligent - как у dg_diligent.cpp).
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/frame_census.h"
#include "Core/xrCore/Math/Noise.hpp" // net548
#include <chrono> // net529

#include <d3d11.h>
#include <d3d12.h> // net868: интерфейсы Diligent D3D12 (DLSS)

// VERIFY есть и у xrCore, и у Diligent (DebugUtilities.hpp): ниже xrCore-версия не нужна
#undef VERIFY
#include "RenderDeviceD3D11.h"
#include "DeviceContextD3D11.h"
#include "TextureD3D11.h"
#include "BufferD3D11.h" // net508
#include "BufferViewD3D11.h"
#include "RenderDeviceD3D12.h" // net868: DLSS (NGX D3D12)
#include "DeviceContextD3D12.h"
#include "TextureD3D12.h"
#include "RefCntAutoPtr.hpp"
#include "DurationQueryHelper.hpp" // net584

#include "dg_internal.h"
#include "dg_diligent.h" // net867: dxc_mode, ступень шейдеров
#include "dg_passes.h"
#include "dg_gi.h" // net1099: gi_shutdown
#include "dg_library_rt.h" // mm19: lw_rt_release
#include "dg_textures.h"
#include "dg_dlss.h" // net443
#ifdef XR_RENDER_NG
#include "Engine/Render/xrRenderNG/ng_cluster_gpu.h" // net1376
#endif

#include <cstring>
#include <string> // net467
#include <algorithm>
#include <bit> // net478
#include <cmath> // net491
#include <map> // net584
#include <vector> // net585
#include <filesystem> // net590
#include <fstream>
#include <memory>

namespace xray::render::dg
{
thread_local const char* tl_gpu_scope = ""; // net1150: имя текущего прохода DG (GpuScope) - для -dg_gpu_serial в dg_pso.cpp
// net467: G-буфер 2 - z в rt_Position.x, нормаль октаэдром в rt_Normal (set_gbuffer2); префикс исходников TAA и GTAO
static bool s_gbuffer2 = false;
void set_gbuffer2(bool on) { s_gbuffer2 = on; }
static std::string gbuffer_prefix()
{
    return s_gbuffer2 ? "#define DG_GBUFFER2 1\n#define DG_POSZ(v) ((v).x)\n" : "#define DG_POSZ(v) ((v).z)\n";
}
using namespace Diligent;

// net584: время GPU по проходам и метки для RenderDoc/PIX. Метка (BeginDebugGroup) - всегда; время (пара меток
// времени через DurationQueryHelper, ответ - через 2-4 кадра) - только при включённой переписи кадра
// (frame_census, `-frame_census` / консоль), в категорию "dg_gpu" рядом с "dg" (время ЦП вокруг вызова)
namespace
{
// net855: кэш помощников времени GPU - на уровне файла, чистится в passes_release (раньше static внутри
// конструктора жил до выхода из процесса и держал запросы Diligent после сноса устройства)
std::map<std::string, std::unique_ptr<DurationQueryHelper>> g_gpu_helpers;

// net1149: -dg_gpu_serial - после каждого прохода DG дождаться GPU (Flush + WaitForIdle) и записать время ожидания в перепись
// `dg_gpu_serial`: грубая, но прямая цена прохода на GPU, когда метки времени не доезжают (GPU сильно отстаёт)
// net1150: Flush внутри прохода сбрасывает PSO/привязки Diligent (вылет DispatchCompute без конвейера) - ожидание перенесено
// на стыки проходов (invalidate_state в dg_pso.cpp), имя последнего прохода - в tl_gpu_scope

class GpuScope
{
public:
    GpuScope(IDeviceContext* ctx, const char* name) : m_ctx(ctx), m_name(name)
    {
        if (!m_ctx)
            return;
        tl_gpu_scope = name; // net1150
        m_ctx->BeginDebugGroup(name);
        // net1132: на Vulkan запросы времени были выключены (запросы попадали в буферы команд, которые InvalidateState отбрасывал -
        // Begin/End вне записи, GetData по несозданному); net1148: сбросов нет (net1147) - включены, чтобы увидеть цену проходов GPU
        if (frame_census::enabled())
        {
            auto& h = g_gpu_helpers[name];
            if (!h)
                h = std::make_unique<DurationQueryHelper>(diligent_device(), 4, 16);
            m_helper = h.get();
            m_helper->Begin(m_ctx);
        }
    }
    ~GpuScope()
    {
        if (!m_ctx)
            return;
        double sec = 0.0;
        if (m_helper && m_helper->End(m_ctx, sec))
            frame_census::add_time("dg_gpu", m_name, u64(sec * 1e9));
        m_ctx->EndDebugGroup();
    }
    GpuScope(const GpuScope&) = delete;
    GpuScope& operator=(const GpuScope&) = delete;

private:
    IDeviceContext* m_ctx;
    const char* m_name;
    DurationQueryHelper* m_helper{};
};

// net590: кэш байткода шейдеров DG - компиляция исходников (облака - до 8 с) только при первом запуске и после
// правки. Ключ - хеш (FNV-1a 64) исходника, входа, типа, макросов и параметров сборки; файл
// <appdata>/shader_cache/dg/<хеш>.dxbc. Из байткода (с отражением) - те же ресурсы и семплеры; не создалось - заново
// из исходника и перезапись. Выключить - ключ запуска -dg_no_shader_cache; очистить - удалить папку
constexpr char kShaderCacheVersion[] = "dg-shader-cache-1";

struct ShaderCacheStats
{
    unsigned hits{}, misses{};
    double compile_ms{};
    unsigned dxc{}, dxc_fallback{}; // net867: шейдеры проходов через DXC / не собрались DXC - fxc
} g_shader_cache_stats;

Uint64 shader_hash(IRenderDevice* dev, const ShaderCreateInfo& ci)
{
    Uint64 h = 1469598103934665603ull;
    const auto mix = [&](const void* p, size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (size_t i = 0; i < n; ++i)
            h = (h ^ b[i]) * 1099511628211ull;
    };
    const auto mixs = [&](const char* s) {
        if (s)
            mix(s, std::strlen(s));
        mix("\0", 1);
    };
    const auto mixv = [&](auto v) { mix(&v, sizeof(v)); };
    mixs(kShaderCacheVersion);
    mixv(int(dev->GetDeviceInfo().Type));
    mix(ci.Source, ci.SourceLength ? ci.SourceLength : std::strlen(ci.Source));
    mixs(ci.EntryPoint);
    mixv(int(ci.Desc.ShaderType));
    mixv(int(ci.Desc.UseCombinedTextureSamplers));
    mixs(ci.Desc.CombinedSamplerSuffix);
    mixv(int(ci.SourceLanguage));
    mixv(int(ci.ShaderCompiler));
    mixv(ci.HLSLVersion.Major);
    mixv(ci.HLSLVersion.Minor);
    mixv(Uint32(ci.CompileFlags));
    for (Uint32 i = 0; i < ci.Macros.Count; ++i)
    {
        mixs(ci.Macros.Elements[i].Name);
        mixs(ci.Macros.Elements[i].Definition);
    }
    return h;
}

void dg_create_shader(IRenderDevice* dev, const ShaderCreateInfo& ci, IShader** out, IDataBlob** log = nullptr)
{
    // net867 (H.3 шаг 4): на D3D12 с DXC проходы DG - тоже DXC той же ступени (было: компилятор не задан - fxc 5.1);
    // не собралось DXC - прежний fxc (счётчик в итоге кэша)
    if (ci.ShaderCompiler == SHADER_COMPILER_DEFAULT && ci.SourceLanguage == SHADER_SOURCE_LANGUAGE_HLSL &&
        ci.Source && !ci.ByteCode && dxc_mode() && shader_tier().sm)
    {
        std::vector<ShaderMacro> m;
        for (Uint32 i = 0; i < ci.Macros.Count; ++i)
            m.push_back(ci.Macros.Elements[i]);
        for (const auto& [name, value] : shader_tier_macros())
            m.push_back({name.c_str(), value.c_str()});
        ShaderCreateInfo dci = ci;
        dci.ShaderCompiler = SHADER_COMPILER_DXC;
        dci.HLSLVersion = {Uint8(shader_tier().sm >> 4), Uint8(shader_tier().sm & 0xF)};
        dci.Macros = {m.data(), Uint32(m.size())};
        RefCntAutoPtr<IShader> s;
        RefCntAutoPtr<IDataBlob> dlog;
        dg_create_shader(dev, dci, &s, &dlog);
        if (s)
        {
            ++g_shader_cache_stats.dxc;
            *out = s.Detach();
            return;
        }
        ++g_shader_cache_stats.dxc_fallback;
        const char* text = dlog && dlog->GetSize() ? static_cast<const char*>(dlog->GetConstDataPtr()) : "";
        const char* e = strstr(text, "error");
        Msg("! dg: pass shader '%s' - DXC failed, fxc: %.300s", ci.Desc.Name ? ci.Desc.Name : "?", e ? e : text);
    }
    static const bool enabled = !strstr(Core.Params, "-dg_no_shader_cache");
    if (!enabled || !ci.Source || ci.ByteCode || ci.FilePath)
    {
        dev->CreateShader(ci, out, log);
        return;
    }
    char name[64];
    xr_sprintf(name, "shader_cache\\dg\\%016llx.dxbc", static_cast<unsigned long long>(shader_hash(dev, ci)));
    string_path path;
    FS.update_path(path, "$app_data_root$", name, false);
    // есть в кэше - из байткода
    {
        std::ifstream f(path, std::ios::binary);
        if (f)
        {
            std::vector<char> code((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            if (code.size() > 32)
            {
                ShaderCreateInfo bci = ci;
                bci.Source = nullptr;
                bci.ByteCode = code.data();
                bci.ByteCodeSize = code.size();
                RefCntAutoPtr<IShader> s;
                dev->CreateShader(bci, &s);
                if (s)
                {
                    ++g_shader_cache_stats.hits;
                    *out = s.Detach();
                    return;
                }
                Msg("! dg: shader cache: '%s' bytecode rejected, recompiling", ci.Desc.Name ? ci.Desc.Name : "?");
            }
        }
    }
    const auto t0 = std::chrono::steady_clock::now();
    dev->CreateShader(ci, out, log);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ++g_shader_cache_stats.misses;
    g_shader_cache_stats.compile_ms += ms;
    if (!*out)
        return;
    const void* code = nullptr;
    Uint64 size = 0;
    (*out)->GetBytecode(&code, size);
    if (!code || size == 0)
        return;
    std::error_code ec;
    const std::filesystem::path p(path);
    std::filesystem::create_directories(p.parent_path(), ec);
    std::filesystem::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f)
            return;
        f.write(static_cast<const char*>(code), std::streamsize(size));
        if (!f)
            return;
    }
    std::filesystem::rename(tmp, p, ec);
    Msg("* dg: shader cache: '%s' compiled in %.0f ms, cached (%llu bytes)", ci.Desc.Name ? ci.Desc.Name : "?", ms,
        static_cast<unsigned long long>(size));
}
} // namespace

namespace
{
// Экспозиция. Точки выборок - как у R4 (r2_rendertarget_phase_luminance.cpp): квад [0, ts] пикселей с uv от a до
// a + 1, но вершинный шейдер R4 (stub_notransform_build/filter) сдвигает квад на +0,5 пикселя («Bugs with
// rasterizer???») при окне вывода во весь экран (screen_res) - центр пикселя i попадает в i / ts, а не (i + 0,5) / ts.
// Повторяем: uv = a + (SV_Position - 0,5) / ts (net434, правка после прогона: без сдвига выборки уходили на полпикселя).
// Проход 1 (bloom -> 64x64): 4 выборки яркости, a = half + {0, one}; LUMINANCE_VECTOR * def_hdr (common_defines.h).
// Проходы 2, 3: 16 выборок, a[k] = ((2k+1) mod 8, 2(k/4)+1) / src, каждая - среднее 4 каналов; итог прохода 2 -
// 4 средних по группам; проход 3 - их среднее, кривая MiddleGray и lerp к прошлой (clamp у R4 ничего не делает -
// результат не присвоен; повторяем как есть).
constexpr char kLumSource[] = R"(
cbuffer DGLum
{
    float4 g_size;     // x - сторона цели (ts), y - сторона источника (src), z, w - 0
    float4 g_halfone;  // half.xy, one.xy прохода 1 (1/256, 2/256)
    float4 g_middle;   // MiddleGray
    float4 g_hist;     // net472: x - экспозиция по гистограмме (1/0), y, z - доли отсечения снизу/сверху, w - ключ
    float4 g_adapt;    // net473: x - привыкание глаза (1/0), y - к свету, с; z - к темноте, с; w - шаг кадра, с
    float4 g_limit;    // net553: x - предел множителя экспозиции (глаз ночью не вытягивает тьму в день), 0 - нет
};
Texture2D    g_image;
Texture2D    g_lum64;  // net472: яркость 64x64 (4 значения в точке) - гистограмма
SamplerState g_image_sampler;
Texture2D    g_prev;
SamplerState g_prev_sampler;

struct VSOut
{
    float4 pos : SV_Position;
};

VSOut vs_main(uint id : SV_VertexID)
{
    // треугольник на весь экран
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float lum(float2 tc)
{
    float3 source = g_image.Sample(g_image_sampler, tc).rgb;
    return dot(source, float3(0.3f, 0.38f, 0.22f) * 9.0f);
}

float4 ps_lum64(VSOut i) : SV_Target
{
    float2 base = (i.pos.xy - 0.5) / g_size.x;
    float2 h = g_halfone.xy;
    float2 one = g_halfone.zw;
    float4 r;
    r.x = lum(base + h);
    r.y = lum(base + h + float2(one.x, 0.0));
    r.z = lum(base + h + float2(0.0, one.y));
    r.w = lum(base + h + one);
    return r;
}

float sample4(float2 tc)
{
    return dot(g_image.Sample(g_image_sampler, tc), 0.25);
}

float2 tap(uint k, float2 base)
{
    float2 a = float2(float((k * 2 + 1) % 8), float((k / 4) * 2 + 1)) / g_size.y;
    return a + base;
}

float4 filter16(float2 base)
{
    float4 acc[4];
    [unroll] for (uint g = 0; g < 4; ++g)
    {
        acc[g].x = sample4(tap(g * 4 + 0, base));
        acc[g].y = sample4(tap(g * 4 + 1, base));
        acc[g].z = sample4(tap(g * 4 + 2, base));
        acc[g].w = sample4(tap(g * 4 + 3, base));
    }
    float4 f;
    f.x = dot(acc[0], 0.25);
    f.y = dot(acc[1], 0.25);
    f.z = dot(acc[2], 0.25);
    f.w = dot(acc[3], 0.25);
    return f;
}

float4 ps_lum8(VSOut i) : SV_Target
{
    return filter16((i.pos.xy - 0.5) / g_size.x);
}

// net472: экспозиция по гистограмме - 4096 точек 64x64 (среднее 4 значений точки), 32 корзины по log2 яркости;
// среднее log2 между долями g_hist.y и g_hist.z (тёмное и пересветы - мимо), итог - 2^среднее * ключ.
// Вместо среднего арифметического R4: яркое небо не «гасит» кадр, тёмный угол не «выбеливает»
#define DG_HIST_BINS 32
#define DG_HIST_MIN  (-10.0)
#define DG_HIST_MAX  (6.0)
float dg_histogram_lum()
{
    float h[DG_HIST_BINS];
    [unroll] for (int k = 0; k < DG_HIST_BINS; ++k)
        h[k] = 0.0;
    [loop] for (int y = 0; y < 64; ++y)
    {
        [loop] for (int x = 0; x < 64; ++x)
        {
            float v = max(dot(g_lum64.Load(int3(x, y, 0)), 0.25), 1e-6);
            float b = saturate((log2(v) - DG_HIST_MIN) / (DG_HIST_MAX - DG_HIST_MIN)) * (DG_HIST_BINS - 1);
            h[int(b + 0.5)] += 1.0;
        }
    }
    const float total = 64.0 * 64.0;
    const float lo = g_hist.y * total;
    const float hi = g_hist.z * total;
    float acc = 0.0, sum = 0.0, cnt = 0.0;
    [unroll] for (int j = 0; j < DG_HIST_BINS; ++j)
    {
        // доля корзины внутри [lo, hi]
        float a = max(acc, lo);
        float e = min(acc + h[j], hi);
        float w = max(e - a, 0.0);
        float l = DG_HIST_MIN + (DG_HIST_MAX - DG_HIST_MIN) * (float(j) / (DG_HIST_BINS - 1));
        sum += w * l;
        cnt += w;
        acc += h[j];
    }
    return exp2(cnt > 0.0 ? sum / cnt : 0.0) * g_hist.w;
}

float4 ps_lum1(VSOut i) : SV_Target
{
    float2 base = (i.pos.xy - 0.5) / g_size.x;
    float result = g_hist.x > 0.5 ? dg_histogram_lum() : dot(filter16(base), 0.25);
    float scale = g_middle.x / (result * g_middle.y + g_middle.z);
    if (g_limit.x > 0.0)
        scale = min(scale, g_limit.x); // net553
    float prev = g_prev.Sample(g_prev_sampler, tap(0, base)).x;
    float r = lerp(prev, scale, g_middle.w);
    // net473: привыкание глаза - к свету быстро (вышел из помещения на солнце: сначала слепит), к темноте медленно
    // (зашёл в тёмное: сначала ничего не видно, глаза привыкают). scale - множитель экспозиции: меньше - кадр ярче
    // (глаз «закрывается»). Подстройка по времени (1 - e^(-dt/t)) и в log2 - ровно на любом fps и любом перепаде
    if (g_adapt.x > 0.5)
    {
        if (!(prev > 0.0) || prev > 1e6) // первый кадр, мусор в пуле
            return scale;
        float tau = scale < prev ? g_adapt.y : g_adapt.z;
        float k = g_adapt.w > 0.0 ? 1.0 - exp(-g_adapt.w / max(tau, 0.01)) : 0.0;
        r = exp2(lerp(log2(prev), log2(max(scale, 1e-6)), k));
    }
    return r;
}
)";

struct LumConstants
{
    float size[4];
    float halfone[4];
    float middle[4];
    float hist[4]; // net472
    float adapt[4]; // net473
    float limit[4]; // net553
};

struct LumPass
{
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
};

struct LumState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IBuffer> cb;
    LumPass pass[3];
};
LumState g_lum;

bool lum_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kLumSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    RefCntAutoPtr<IShader> vs, ps[3];
    if (!make(SHADER_TYPE_VERTEX, "vs_main", vs) || !make(SHADER_TYPE_PIXEL, "ps_lum64", ps[0]) ||
        !make(SHADER_TYPE_PIXEL, "ps_lum8", ps[1]) || !make(SHADER_TYPE_PIXEL, "ps_lum1", ps[2]))
        return false;

    BufferDesc bd;
    bd.Name = "dg lum constants";
    bd.Size = sizeof(LumConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_lum.cb);
    if (!g_lum.cb)
        return false;

    // как smp_rtlinear и smp_nofilter R4: зажим по краю, линейная / точечная
    SamplerDesc linear;
    linear.MinFilter = linear.MagFilter = linear.MipFilter = FILTER_TYPE_LINEAR;
    linear.AddressU = linear.AddressV = linear.AddressW = TEXTURE_ADDRESS_CLAMP;
    SamplerDesc point = linear;
    point.MinFilter = point.MagFilter = point.MipFilter = FILTER_TYPE_POINT;
    // g_prev - только у прохода 3 (иначе Diligent предупреждает: сэмплер ни к чему не привязан)
    const ImmutableSamplerDesc samplers[] = {
        {SHADER_TYPE_PIXEL, "g_image", linear},
        {SHADER_TYPE_PIXEL, "g_prev", point},
    };
    const TEXTURE_FORMAT formats[3] = {TEX_FORMAT_RGBA16_FLOAT, TEX_FORMAT_RGBA16_FLOAT, TEX_FORMAT_R32_FLOAT};
    const char* names[3] = {"dg lum 64", "dg lum 8", "dg lum 1"};
    for (int i = 0; i < 3; ++i)
    {
        GraphicsPipelineStateCreateInfo pci;
        pci.PSODesc.Name = names[i];
        pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
        pci.GraphicsPipeline.NumRenderTargets = 1;
        pci.GraphicsPipeline.RTVFormats[0] = formats[i];
        pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
        pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
        pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
        pci.pVS = vs;
        pci.pPS = ps[i];
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = i == 2 ? 2 : 1;
        dev->CreateGraphicsPipelineState(pci, &g_lum.pass[i].pso);
        if (!g_lum.pass[i].pso)
            return false;
        g_lum.pass[i].pso->CreateShaderResourceBinding(&g_lum.pass[i].srb, true);
        if (!g_lum.pass[i].srb)
            return false;
        if (IShaderResourceVariable* v = g_lum.pass[i].srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGLum"))
            v->Set(g_lum.cb);
    }
    return true;
}

ITextureView* view(TextureRegistry* reg, ITexture* native, TEXTURE_VIEW_TYPE type)
{
    ITexture* t = native ? reg->find(native) : nullptr;
    return t ? t->GetDefaultView(type) : nullptr;
}
// net436: окно вывода и прямоугольники отсечения D3D11 - Diligent их ставит под свои цели, а R4 их не кэширует и
// не восстанавливает (u_setrt окно не трогает - оно во весь экран с начала кадра). Без возврата всё после прохода
// (сборка, постобработка, интерфейс) рисовалось в окно 1x1 последнего прохода экспозиции.
class NativeRasterGuard
{
public:
    explicit NativeRasterGuard(IDeviceContext* ctx) : m_dctx(ctx)
    {
        RefCntAutoPtr<IDeviceContextD3D11> d3d(ctx, IID_DeviceContextD3D11);
        m_ctx = d3d ? d3d->GetD3D11DeviceContext() : nullptr;
        if (!m_ctx)
            return;
        m_viewports = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        m_ctx->RSGetViewports(&m_viewports, m_vp);
        m_scissors = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        m_ctx->RSGetScissorRects(&m_scissors, m_sr);
    }
    ~NativeRasterGuard()
    {
        if (!m_ctx)
        {
            pso_raster_restore(m_dctx); // net851: D3D12/Vulkan - область вывода движка, запомненная слоем DG
            return;
        }
        m_ctx->RSSetViewports(m_viewports, m_viewports ? m_vp : nullptr);
        m_ctx->RSSetScissorRects(m_scissors, m_scissors ? m_sr : nullptr);
    }
    NativeRasterGuard(const NativeRasterGuard&) = delete;
    NativeRasterGuard& operator=(const NativeRasterGuard&) = delete;

private:
    IDeviceContext* m_dctx{};
    ID3D11DeviceContext* m_ctx{};
    UINT m_viewports{};
    UINT m_scissors{};
    D3D11_VIEWPORT m_vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    D3D11_RECT m_sr[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
};
} // namespace

bool luminance(const LuminanceTargets& t, const float middle_gray[4], float bloom_w, float bloom_h)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    if (!g_lum.tried)
    {
        g_lum.tried = true;
        g_lum.ok = lum_create(dev);
        Msg("%s dg: pass luminance %s", g_lum.ok ? "*" : "!", g_lum.ok ? "ready (Diligent)" : "failed - R4 draws it");
    }
    if (!g_lum.ok)
        return false;

    ITextureView* bloom = view(reg, t.bloom, TEXTURE_VIEW_SHADER_RESOURCE);
    ITextureView* l64_rt = view(reg, t.lum64, TEXTURE_VIEW_RENDER_TARGET);
    ITextureView* l64_sr = view(reg, t.lum64, TEXTURE_VIEW_SHADER_RESOURCE);
    ITextureView* l8_rt = view(reg, t.lum8, TEXTURE_VIEW_RENDER_TARGET);
    ITextureView* l8_sr = view(reg, t.lum8, TEXTURE_VIEW_SHADER_RESOURCE);
    ITextureView* prev = view(reg, t.prev, TEXTURE_VIEW_SHADER_RESOURCE);
    ITextureView* dest = view(reg, t.dest, TEXTURE_VIEW_RENDER_TARGET);
    if (!bloom || !l64_rt || !l64_sr || !l8_rt || !l8_sr || !prev || !dest)
    {
        static bool logged = false;
        if (!logged)
        {
            logged = true;
            Msg("! dg: pass luminance - a target is not wrapped by Diligent (-dg_native_textures?) - R4 draws it");
        }
        return false;
    }

    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_luminance"); // net584
    // стык: D3D11 менял состояние мимо Diligent
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx); // net436: окно вывода D3D11 - вернуть при выходе (после InvalidateState ниже)

    const auto run = [&](int i, ITextureView* rt, ITextureView* image, float ts, float src) {
        {
            void* p = nullptr;
            ctx->MapBuffer(g_lum.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
            if (!p)
                return;
            LumConstants c{};
            c.size[0] = ts;
            c.size[1] = src;
            c.halfone[0] = 1.f / bloom_w;
            c.halfone[1] = 1.f / bloom_h;
            c.halfone[2] = 2.f / bloom_w;
            c.halfone[3] = 2.f / bloom_h;
            std::memcpy(c.middle, middle_gray, sizeof(c.middle));
            std::memcpy(c.hist, t.hist, sizeof(c.hist)); // net472
            std::memcpy(c.adapt, t.adapt, sizeof(c.adapt)); // net473
            c.limit[0] = t.max_scale; // net553
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_lum.cb, MAP_WRITE);
        }
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rt, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->SetViewports(1, nullptr, 0, 0);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_lum.pass[i].pso);
        IShaderResourceBinding* srb = g_lum.pass[i].srb;
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_image"))
            v->Set(image);
        if (i == 2)
        {
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_prev"))
                v->Set(prev);
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_lum64")) // net472
                v->Set(l64_sr);
        }
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        DrawAttribs da;
        da.NumVertices = 3;
        ctx->Draw(da);
    };
    run(0, l64_rt, bloom, 64.f, bloom_w);
    run(1, l8_rt, l64_sr, 8.f, 64.f);
    run(2, dest, l8_sr, 1.f, 8.f);

    // ресурсы прохода - отвязать: дальше D3D11 R4 пишет в них как в цели
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_luminance", frame_census::now_ns() - t0);
    return true;
}

namespace
{
// net437: TAA (см. dg_passes.h). Вход кадра - копия rt_Generic_0 (читать и писать одну цель нельзя); выход - две
// цели: rt_Generic_0 (дальше bloom и сборка R4) и история (RGBA16F - накопление без потерь 8 бит).
constexpr char kTaaSource[] = R"(
cbuffer DGTaa
{
    // вид -> отсечение прошлого кадра: строки Fmatrix (_11.._14, ...), точка - строка (как Fmatrix::transform).
    // Не float4x4: с row_major у Diligent вышло транспонирование (прогон 02.10 - сдвиг 8+ px на месте)
    float4 g_reproject[4];
    float4 g_proj;                  // _11, _22, _31, _32 проекции (с дрожанием)
    float4 g_screen;                // ширина, высота, 1/ширина, 1/высота
    float4 g_params;                // x - доля нового кадра, y - история есть (1/0), z - отладка (dg_taa_debug),
                                    // w - есть векторы движения (g_vel, net439)
    float4 g_params2;               // net442: x - сила реакции на прозрачное, y - есть снимок до прозрачного,
                                    // net494: z - ширина коробки истории на месте (gamma), w - против мерцания (0..1)
    float4 g_hud;                   // net447: _11, _22, _31, _32 проекции худа (с дрожанием); x = 0 - худа нет
    float4 g_jitter;                // net499: xy - дрожание этого кадра (пиксели, x вправо, y вниз), z - снимать (1/0);
                                    // net586: w - маска DLSS на небе (0..1)
};
Texture2D        g_cur;
Texture2D        g_hist;
SamplerState     g_hist_sampler;
Texture2D        g_pos;
Texture2D<float> g_depth;
Texture2D        g_vel;   // net439: смещение точки за кадр (вид, xyz) - листва, трава; нет - 0
Texture2D        g_opaque; // net442: кадр до прозрачного (частицы, вода, дождь) - для маски реакции

struct VSOut
{
    float4 pos : SV_Position;
};

VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

struct PSOut
{
    float4 color : SV_Target0;
    float4 hist  : SV_Target1;
};

float3 to_ycocg(float3 c)
{
    return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0.0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25)));
}

float3 from_ycocg(float3 c)
{
    return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

// Катмулл-Ром по 5 билинейным выборкам (без углов) - история не мылится от кадра к кадру
float3 history(float2 uv)
{
    float2 p = uv * g_screen.xy;
    float2 t1 = floor(p - 0.5) + 0.5;
    float2 f = p - t1;
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    float2 w3 = f * f * (-0.5 + 0.5 * f);
    float2 w12 = w1 + w2;
    float2 t0 = (t1 - 1.0) * g_screen.zw;
    float2 t3 = (t1 + 2.0) * g_screen.zw;
    float2 t12 = (t1 + w2 / w12) * g_screen.zw;
    float3 r = g_hist.SampleLevel(g_hist_sampler, float2(t12.x, t0.y), 0).rgb * (w12.x * w0.y);
    r += g_hist.SampleLevel(g_hist_sampler, float2(t0.x, t12.y), 0).rgb * (w0.x * w12.y);
    r += g_hist.SampleLevel(g_hist_sampler, t12, 0).rgb * (w12.x * w12.y);
    r += g_hist.SampleLevel(g_hist_sampler, float2(t3.x, t12.y), 0).rgb * (w3.x * w12.y);
    r += g_hist.SampleLevel(g_hist_sampler, float2(t12.x, t3.y), 0).rgb * (w12.x * w3.y);
    float w = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(r / w, 0.0);
}

// история - к коробке соседей по лучу от её центра (не по осям - без сдвига цвета)
float3 clip_box(float3 lo, float3 hi, float3 h)
{
    float3 c = 0.5 * (hi + lo);
    float3 e = 0.5 * (hi - lo) + 1e-5;
    float3 v = h - c;
    float3 a = abs(v / e);
    float m = max(a.x, max(a.y, a.z));
    return m > 1.0 ? c + v / m : h;
}

// где точка пикселя p была в прошлом кадре (uv прошлого кадра); d - глубина (худ < 0,02 - на месте)
float2 dg_prev_uv(int2 p, float2 uv, float d)
{
    float2 prev = uv;
    if (d >= 0.02) // не худ (rmNear: 0..0,02)
    {
        // луч через центр пикселя (проекция с дрожанием); точка - луч * z вида. Не xyz из rt_Position: при
        // r3_gbuffer_opt (по умолчанию вкл.) там упакованная нормаль, z, материал - z есть в обоих видах
        float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
        float3 ray = float3((n.x - g_proj.z) / g_proj.x, (n.y - g_proj.w) / g_proj.y, 1.0);
        float4 v = d >= 0.99999 ? float4(ray, 0.0) // небо (rmFar) - направление
                                : float4(ray * DG_POSZ(g_pos.Load(int3(p, 0))), 1.0);
        // net439: своё движение точки (ветер) - в прошлом кадре она была на смещение раньше
        if (g_params.w > 0.5 && v.w > 0.5)
        {
            // net441: больше 2 м за кадр - не движение, а мусор (константа прошлой матрицы не поставлена) - мимо
            float3 dv = g_vel.Load(int3(p, 0)).xyz;
            if (dot(dv, dv) < 4.0)
                v.xyz -= dv;
        }
        float4 c = v.x * g_reproject[0] + v.y * g_reproject[1] + v.z * g_reproject[2] + v.w * g_reproject[3];
        float2 pn = c.xy / c.w;
        prev = float2(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5);
        // net499/500: при dg_taa_unjitter g_proj - проекция без дрожания (ставит ЦП): луч через центр пикселя без
        // дрожания, на месте сдвиг 0 - история не читается каждый кадр в новой доле пикселя
    }
    else if (g_hud.x > 0.0)
    {
        // net447: худ - своя проекция; точка - луч худа * z вида, своё движение - относительно камеры (прошлая
        // матрица худа сдвинута на движение камеры, dg_object_prev); прошлое - проекция худа без дрожания
        float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
        // net500: дрожание худа снимается здесь (проекция худа приходит с ним): _31 -= 2jx/W, _32 += 2jy/H
        float2 hj = float2(g_hud.z - 2.0 * g_jitter.x * g_screen.z * g_jitter.z,
                           g_hud.w + 2.0 * g_jitter.y * g_screen.w * g_jitter.z);
        float3 v = float3((n.x - hj.x) / g_hud.x, (n.y - hj.y) / g_hud.y, 1.0) * DG_POSZ(g_pos.Load(int3(p, 0)));
        if (g_params.w > 0.5)
        {
            float3 dv = g_vel.Load(int3(p, 0)).xyz;
            if (dot(dv, dv) < 4.0)
                v -= dv;
        }
        if (v.z > 1e-4)
        {
            float2 pn = float2(g_hud.x * v.x, g_hud.y * v.y) / v.z;
            prev = float2(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5);
        }
    }
    return prev;
}

// net442: маска реакции (как «auto reactive» FSR2) - где прозрачное (частицы, дым, искры, вода, дождь) изменило
// кадр, своих векторов нет: история там - чужая точка за дымом. Чем сильнее изменение - тем больше нового кадра
float dg_react(int2 p, float3 cur)
{
    float react = 0.0;
    if (g_params2.y > 0.5)
    {
        float3 dd = abs(cur - g_opaque.Load(int3(p, 0)).rgb);
        react = saturate(max(dd.r, max(dd.g, dd.b)) * 4.0) * g_params2.x;
    }
    return react;
}

PSOut ps_taa(VSOut i)
{
    int2 p = int2(i.pos.xy);
    int2 last = int2(g_screen.xy) - 1;
    float2 uv = i.pos.xy * g_screen.zw;
    float4 cur = g_cur.Load(int3(p, 0));

    // соседи 3x3: среднее и разброс в YCoCg
    float3 m1 = 0.0, m2 = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            float3 c = to_ycocg(g_cur.Load(int3(clamp(p + int2(x, y), 0, last), 0)).rgb);
            m1 += c;
            m2 += c * c;
        }
    float3 mean = m1 / 9.0;
    float3 sigma = sqrt(max(m2 / 9.0 - mean * mean, 0.0));

    // где точка была в прошлом кадре; маска реакции на прозрачное (net442)
    float d = g_depth.Load(int3(p, 0));
    float2 prev = dg_prev_uv(p, uv, d);
    // net494: тонкий дальний край (труба, ветка) тоньше пикселя - с дрожанием он то попадает в соседство 3x3, то нет;
    // узкая коробка (1,25 сигмы) срезала историю, где края в этом кадре нет, - край мигал. На месте (сдвиг < 0,5 px)
    // коробка шире (g_params2.z), при движении от 2 px - прежние 1,25 (без шлейфов)
    float motion = length((prev - uv) * g_screen.xy);
    float gamma = lerp(max(g_params2.z, 1.25), 1.25, saturate((motion - 0.5) / 1.5));
    float react = dg_react(p, cur.rgb);

    // net1223: шлейф за идущим НПС на траве - фон за ним стоит (сдвиг 0), коробка широкая (g_params2.z), разброс травы
    // большой - цвета НПС из истории проходят коробку и держатся. Метка в альфе истории: 0 - здесь был свой ход
    // объекта (> 1 см за кадр), растёт на 1/3 за кадр покоя. Где метка свежая, а точка сейчас стоит (раскрытие фона) -
    // коробка узкая (1 сигма) и доля нового кадра больше.
    float own_moving = 0.0;
    if (g_params.w > 0.5 && d >= 0.02 && d < 0.99999)
    {
        float3 dv = g_vel.Load(int3(p, 0)).xyz;
        float l2 = dot(dv, dv);
        own_moving = (l2 > 1e-4 && l2 < 4.0) ? 1.0 : 0.0;
    }
    float hist_mark = 1.0;

    PSOut o;
    bool valid = g_params.y >= 0.5 && all(prev >= 0.0) && all(prev <= 1.0);
    float3 r = cur.rgb;
    float clipped = 0.0;
    if (valid)
    {
        hist_mark = g_hist.SampleLevel(g_hist_sampler, prev, 0).a;
        float ghost = saturate(1.0 - hist_mark) * (1.0 - own_moving);
        gamma = lerp(gamma, 1.0, ghost);
        react = max(react, ghost * 0.5);
        float3 raw = to_ycocg(history(prev));
        float3 h = clip_box(mean - gamma * sigma, mean + gamma * sigma, raw);
        clipped = length(h - raw);
        float a = lerp(g_params.x, 1.0, react);
        // net494: против мерцания (Karis 2014): веса по 1/(1 + яркость) - вспышка одного кадра на краю тянет меньше
        float3 cy = to_ycocg(cur.rgb);
        float wc = a / (1.0 + cy.x * g_params2.w * 4.0);
        float wh = (1.0 - a) / (1.0 + h.x * g_params2.w * 4.0);
        r = from_ycocg((h * wh + cy * wc) / max(wc + wh, 1e-5));
    }
    o.color = float4(r, cur.a);
    o.hist = float4(r, own_moving > 0.5 ? 0.0 : saturate(hist_mark + 0.34)); // net1223: метка своего хода

    // net437: отладка (история копится как обычно, меняется только показ)
    int mode = int(g_params.z + 0.5);
    if (mode == 1) // сдвиг с прошлого кадра, пиксели: R/G - x/y (0,5 - на месте, 1 - +8), B - худ 1 / небо 0,5
    {
        float2 m = (prev - uv) * g_screen.xy;
        float b = d < 0.02 ? 1.0 : (d >= 0.99999 ? 0.5 : 0.0);
        o.color = float4(saturate(0.5 + m / 16.0), b, cur.a);
    }
    else if (mode == 2) // вклад TAA: |итог - кадр| x8 (R), ограничение истории x8 (G), истории нет - синий
        o.color = valid ? float4(saturate(dot(abs(r - cur.rgb), 1.0 / 3.0) * 8.0), saturate(clipped * 8.0), 0.0, cur.a)
                        : float4(0.0, 0.0, 1.0, cur.a);
    else if (mode == 3) // точка в прошлом кадре: R/G - prev.xy (0..1), B - uv.x (на месте R = B)
        o.color = float4(saturate(prev), uv.x, cur.a);
    else if (mode == 5) // net439: своё движение точки за кадр (ветер): R - |смещение| x20 (5 см - 1), G - есть запись
    {
        float4 vel = g_params.w > 0.5 ? g_vel.Load(int3(p, 0)) : 0.0;
        o.color = float4(saturate(length(vel.xyz) * 20.0), vel.w * 0.25, 0.0, cur.a);
    }
    else if (mode == 6) // net442: маска реакции на прозрачное: R - доля нового кадра сверх обычной
        o.color = float4(react, 0.0, 0.0, cur.a);
    else if (mode == 4) // rt_Position как есть: R/G - x/y (0,5 + значение/20), B - z/100 м
    {
        float3 pv = g_pos.Load(int3(p, 0)).xyz;
        o.color = float4(saturate(0.5 + pv.xy / 20.0), saturate(pv.z / 100.0), cur.a);
    }
    return o;
}

// net443 (DLSS): входы DLSS - сдвиг в прошлый кадр (пиксели, prev - сейчас, без дрожания), глубина (как есть,
// R32F - у R24G8 обёртки нет видов), маска «смещения к текущему» (реакция на прозрачное)
struct MVOut
{
    float2 mv    : SV_Target0;
    float  depth : SV_Target1;
    float  bias  : SV_Target2;
};

MVOut ps_mv(VSOut i)
{
    int2 p = int2(i.pos.xy);
    float2 uv = i.pos.xy * g_screen.zw;
    float d = g_depth.Load(int3(p, 0));
    MVOut o;
    o.mv = (dg_prev_uv(p, uv, d) - uv) * g_screen.xy;
    o.depth = d;
    o.bias = dg_react(p, g_cur.Load(int3(p, 0)).rgb);
    // net586: небо (облака, звёзды, луна) - DLSS берёт текущий кадр: облака уже накоплены своим проходом (шахматка,
    // история) - второе накопление DLSS их мазало и мерцало; звёзды (1-2 пикселя) он гасил как шум
    if (d >= 0.99999)
        o.bias = max(o.bias, g_jitter.w);
    return o;
}
)";

struct TaaConstants
{
    float reproject[16];
    float proj[4];
    float screen[4];
    float params[4];
    float params2[4]; // net442
    float hud[4]; // net447
    float jitter[4]; // net499
};

struct TaaState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    RefCntAutoPtr<IShader> ps_mv; // net443: входы DLSS
    RefCntAutoPtr<IBuffer> cb;
    // от формата rt_Generic_0
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    // от размера кадра
    Uint32 width{};
    Uint32 height{};
    RefCntAutoPtr<ITexture> input; // копия кадра
    RefCntAutoPtr<ITexture> opaque; // net442: кадр до прозрачного (taa_opaque)
    bool opaque_fresh{}; // снимок этого кадра есть (ставит taa_opaque, снимает taa)
    bool targets_new{}; // net442: цели пересозданы (в т.ч. из taa_opaque) - история пустая
    // net443: DLSS - проход входов (векторы RG16F в пикселях, глубина R32F, маска R8) и итог (как кадр + UAV)
    RefCntAutoPtr<IPipelineState> mv_pso;
    RefCntAutoPtr<IShaderResourceBinding> mv_srb;
    RefCntAutoPtr<ITexture> mv;
    RefCntAutoPtr<ITexture> mv_depth;
    RefCntAutoPtr<ITexture> mv_bias;
    RefCntAutoPtr<ITexture> dlss_out;
    Uint32 dlss_w{};
    Uint32 dlss_h{};
    Uint32 dlss_ow{}; // net445: выход (может быть больше входа)
    Uint32 dlss_oh{};
    TEXTURE_FORMAT dlss_format{TEX_FORMAT_UNKNOWN};
    bool dlss_logged{};
    RefCntAutoPtr<ITexture> hist[2];
    Uint32 cur{}; // пишем в hist[cur], читаем hist[cur ^ 1]
    // вид глубины (R24G8 без видов по умолчанию) - держит обёртку; сменилась обёртка (разрешение) - новый
    ITexture* depth_tex{};
    RefCntAutoPtr<ITextureView> depth_srv;
};
TaaState g_taa;

bool taa_shaders(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    const std::string src = gbuffer_prefix() + kTaaSource; // net467
    ci.Source = src.c_str();
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_taa.vs) || !make(SHADER_TYPE_PIXEL, "ps_taa", g_taa.ps) ||
        !make(SHADER_TYPE_PIXEL, "ps_mv", g_taa.ps_mv))
        return false;
    BufferDesc bd;
    bd.Name = "dg taa constants";
    bd.Size = sizeof(TaaConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_taa.cb);
    return g_taa.cb != nullptr;
}

bool taa_pipeline(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_taa.pso && g_taa.format == format)
        return true;
    g_taa.pso.Release();
    g_taa.srb.Release();
    g_taa.format = format;

    SamplerDesc linear;
    linear.MinFilter = linear.MagFilter = linear.MipFilter = FILTER_TYPE_LINEAR;
    linear.AddressU = linear.AddressV = linear.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "g_hist", linear}};

    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg taa";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 2;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.RTVFormats[1] = TEX_FORMAT_RGBA16_FLOAT;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    pci.pVS = g_taa.vs;
    pci.pPS = g_taa.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    dev->CreateGraphicsPipelineState(pci, &g_taa.pso);
    if (!g_taa.pso)
        return false;
    g_taa.pso->CreateShaderResourceBinding(&g_taa.srb, true);
    if (!g_taa.srb)
        return false;
    if (IShaderResourceVariable* v = g_taa.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGTaa"))
        v->Set(g_taa.cb);
    return true;
}

// true - цели пересозданы (истории нет)
bool taa_targets(IRenderDevice* dev, const TextureDesc& color, bool& failed)
{
    failed = false;
    if (g_taa.input && g_taa.width == color.Width && g_taa.height == color.Height &&
        g_taa.input->GetDesc().Format == color.Format)
        return false;
    g_taa.input.Release();
    g_taa.opaque.Release();
    g_taa.opaque_fresh = false;
    g_taa.hist[0].Release();
    g_taa.hist[1].Release();
    g_taa.width = color.Width;
    g_taa.height = color.Height;

    TextureDesc td;
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = color.Width;
    td.Height = color.Height;
    td.MipLevels = 1;
    td.Usage = USAGE_DEFAULT;
    td.Name = "dg taa input";
    td.Format = color.Format;
    td.BindFlags = BIND_SHADER_RESOURCE;
    dev->CreateTexture(td, nullptr, &g_taa.input);
    td.Name = "dg taa opaque";
    dev->CreateTexture(td, nullptr, &g_taa.opaque); // net442
    td.Format = TEX_FORMAT_RGBA16_FLOAT;
    td.BindFlags = BIND_SHADER_RESOURCE | BIND_RENDER_TARGET;
    td.Name = "dg taa history 0";
    dev->CreateTexture(td, nullptr, &g_taa.hist[0]);
    td.Name = "dg taa history 1";
    dev->CreateTexture(td, nullptr, &g_taa.hist[1]);
    g_taa.targets_new = true;
    failed = !g_taa.input || !g_taa.opaque || !g_taa.hist[0] || !g_taa.hist[1];
    if (!failed)
        Msg("* dg: taa targets %ux%u (history RGBA16F x2, input + opaque, %u KB)", color.Width, color.Height,
            color.Width * color.Height * (8 * 2 + 4 * 2) / 1024);
    return true;
}

ITextureView* taa_depth_view(ITexture* depth)
{
    if (depth != g_taa.depth_tex)
    {
        g_taa.depth_srv.Release();
        g_taa.depth_tex = depth;
        TextureViewDesc vd;
        vd.Name = "dg taa depth";
        vd.ViewType = TEXTURE_VIEW_SHADER_RESOURCE;
        vd.TextureDim = RESOURCE_DIM_TEX_2D;
        vd.Format = TEX_FORMAT_R24_UNORM_X8_TYPELESS;
        vd.MostDetailedMip = 0;
        vd.NumMipLevels = 1;
        depth->CreateView(vd, &g_taa.depth_srv);
    }
    return g_taa.depth_srv;
}
} // namespace

bool taa(const TaaInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    const auto once = [](bool& flag, const char* text) {
        if (!flag)
        {
            flag = true;
            Msg("! dg: pass taa - %s - frame without taa", text);
        }
    };
    if (!g_taa.tried)
    {
        g_taa.tried = true;
        g_taa.ok = taa_shaders(dev);
        Msg("%s dg: pass taa %s", g_taa.ok ? "*" : "!", g_taa.ok ? "ready (Diligent)" : "failed - frames without taa");
    }
    if (!g_taa.ok)
        return false;

    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* depth = in.depth ? reg->find(in.depth) : nullptr;
    ITexture* velocity = in.velocity ? reg->find(in.velocity) : nullptr; // net439
    if (!color || !position || !depth)
    {
        static bool logged = false;
        once(logged, "a target is not wrapped by Diligent (-dg_native_textures?)");
        return false;
    }
    const TextureDesc& cd = color->GetDesc();
    bool failed = false;
    bool fresh = taa_targets(dev, cd, failed);
    fresh = fresh || g_taa.targets_new; // net442: пересоздал и taa_opaque
    g_taa.targets_new = false;
    if (failed)
    {
        static bool logged = false;
        once(logged, "can't create history targets");
        return false;
    }
    if (!taa_pipeline(dev, cd.Format))
    {
        static bool logged = false;
        once(logged, "pipeline failed");
        return false;
    }
    ITextureView* depth_srv = taa_depth_view(depth);
    ITextureView* color_rt = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    ITextureView* pos_srv = position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    if (!depth_srv || !color_rt || !pos_srv)
    {
        static bool logged = false;
        once(logged, "no view of a target (depth R24G8?)");
        return false;
    }

    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_taa"); // net584
    invalidate_state(ctx); // стык: D3D11 менял состояние мимо Diligent
    const NativeRasterGuard raster(ctx); // net436: окно вывода D3D11 - вернуть при выходе

    // кадр -> вход (одну цель читать и писать нельзя)
    CopyTextureAttribs copy(color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_taa.input,
        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    (::xray::render::dg::state_foreign(), ctx)->CopyTexture(copy);

    {
        void* p = nullptr;
        ctx->MapBuffer(g_taa.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            TaaConstants c{};
            std::memcpy(c.reproject, in.reproject, sizeof(c.reproject));
            std::memcpy(c.proj, in.proj, sizeof(c.proj));
            std::memcpy(c.hud, in.hud_proj, sizeof(c.hud)); // net447
            c.screen[0] = float(cd.Width);
            c.screen[1] = float(cd.Height);
            c.screen[2] = 1.f / float(cd.Width);
            c.screen[3] = 1.f / float(cd.Height);
            c.params[0] = in.blend;
            c.params[1] = in.reset || fresh ? 0.f : 1.f;
            c.params[2] = float(in.debug);
            c.params[3] = velocity ? 1.f : 0.f;
            c.params2[0] = in.reactive; // net442
            c.params2[1] = g_taa.opaque_fresh ? 1.f : 0.f;
            c.params2[2] = in.clip_static; // net494
            c.params2[3] = in.antiflicker;
            c.jitter[0] = in.jitter[0]; // net499
            c.jitter[1] = in.jitter[1];
            c.jitter[2] = in.unjitter ? 1.f : 0.f;
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_taa.cb, MAP_WRITE);
        }
    }

    ITexture* hist_out = g_taa.hist[g_taa.cur];
    ITexture* hist_in = g_taa.hist[g_taa.cur ^ 1];
    ITextureView* rts[2] = {color_rt, hist_out->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET)};
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(2, rts, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_taa.pso);
    IShaderResourceBinding* srb = g_taa.srb;
    const auto bind = [srb](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object);
    };
    bind("g_cur", g_taa.input->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_hist", hist_in->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_pos", pos_srv);
    bind("g_depth", depth_srv);
    // net439: векторов нет (MSAA, обёртки нет) - на место ставим позицию, шейдер её не читает (g_params.w = 0)
    bind("g_vel", velocity ? velocity->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : pos_srv);
    bind("g_opaque", g_taa.opaque->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE)); // net442
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);

    // цели отвязать: дальше R4 пишет в rt_Generic_0 и глубину через D3D11
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    g_taa.cur ^= 1;
    g_taa.opaque_fresh = false; // net442: снимок - на один кадр
    if (t0)
        frame_census::add_time("dg", "pass_taa", frame_census::now_ns() - t0);
    return true;
}

namespace
{
// net443: проход входов DLSS (ps_mv) и цели
bool dlss_targets(IRenderDevice* dev, const TextureDesc& cd, const TextureDesc& od)
{
    if (g_taa.mv && g_taa.dlss_w == cd.Width && g_taa.dlss_h == cd.Height && g_taa.dlss_ow == od.Width &&
        g_taa.dlss_oh == od.Height && g_taa.dlss_format == od.Format)
        return true;
    g_taa.mv.Release();
    g_taa.mv_depth.Release();
    g_taa.mv_bias.Release();
    g_taa.dlss_out.Release();
    g_taa.dlss_w = cd.Width;
    g_taa.dlss_h = cd.Height;
    g_taa.dlss_ow = od.Width;
    g_taa.dlss_oh = od.Height;
    g_taa.dlss_format = od.Format;
    TextureDesc td;
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = cd.Width;
    td.Height = cd.Height;
    td.MipLevels = 1;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE | BIND_RENDER_TARGET;
    td.Name = "dg dlss motion";
    td.Format = TEX_FORMAT_RG16_FLOAT;
    dev->CreateTexture(td, nullptr, &g_taa.mv);
    td.Name = "dg dlss depth";
    td.Format = TEX_FORMAT_R32_FLOAT;
    dev->CreateTexture(td, nullptr, &g_taa.mv_depth);
    td.Name = "dg dlss bias";
    td.Format = TEX_FORMAT_R8_UNORM;
    dev->CreateTexture(td, nullptr, &g_taa.mv_bias);
    td.Name = "dg dlss output";
    td.Width = od.Width; // net445: размер выхода
    td.Height = od.Height;
    td.Format = od.Format;
    td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
    dev->CreateTexture(td, nullptr, &g_taa.dlss_out);
    const bool ok = g_taa.mv && g_taa.mv_depth && g_taa.mv_bias && g_taa.dlss_out;
    if (ok)
        Msg("* dg: dlss targets %ux%u (motion RG16F, depth R32F, bias R8), output %ux%u + UAV", cd.Width, cd.Height,
            od.Width, od.Height);
    return ok;
}

bool dlss_pipeline(IRenderDevice* dev)
{
    if (g_taa.mv_pso)
        return true;
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg dlss inputs";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 3;
    pci.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RG16_FLOAT;
    pci.GraphicsPipeline.RTVFormats[1] = TEX_FORMAT_R32_FLOAT;
    pci.GraphicsPipeline.RTVFormats[2] = TEX_FORMAT_R8_UNORM;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    pci.pVS = g_taa.vs;
    pci.pPS = g_taa.ps_mv;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_taa.mv_pso);
    if (!g_taa.mv_pso)
        return false;
    g_taa.mv_pso->CreateShaderResourceBinding(&g_taa.mv_srb, true);
    if (!g_taa.mv_srb)
        return false;
    if (IShaderResourceVariable* v = g_taa.mv_srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGTaa"))
        v->Set(g_taa.cb);
    return true;
}

// бэкенд D3D11/D3D12: родной ресурс (NGX); net868 - и D3D12
void* native_tex(ITexture* t)
{
    if (!t)
        return nullptr;
    if (RefCntAutoPtr<ITextureD3D11> d3d{t, IID_TextureD3D11})
        return d3d->GetD3D11Texture();
    if (RefCntAutoPtr<ITextureD3D12> d12{t, IID_TextureD3D12})
        return d12->GetD3D12Texture();
    return nullptr;
}

// net841 (A3.5.4.2): текстура прохода, которую берёт движок (CTexture) - в реестр текстур: виды движка создаёт Diligent
ITexture* exported(ITexture* t) // net847: движку - сам ITexture
{
    if (TextureRegistry* reg = texture_registry())
        reg->adopt(t);
    return t;
}
} // namespace

bool dlss(const TaaInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !g_taa.ok) // шейдеры - общие с TAA (их собирает первый вызов taa)
        return false;
    // net868: NGX D3D11 или D3D12 (по устройству Diligent)
    RefCntAutoPtr<IRenderDeviceD3D11> dev11(dev, IID_RenderDeviceD3D11);
    RefCntAutoPtr<IDeviceContextD3D11> ctx11(ctx, IID_DeviceContextD3D11);
    RefCntAutoPtr<IRenderDeviceD3D12> dev12(dev, IID_RenderDeviceD3D12);
    RefCntAutoPtr<IDeviceContextD3D12> ctx12(ctx, IID_DeviceContextD3D12);
    const bool d3d12 = !dev11 && dev12 && ctx12;
    if (!(dev11 && ctx11) && !d3d12)
        return false;
    if (!ngx::available(d3d12 ? static_cast<void*>(dev12->GetD3D12Device()) : static_cast<void*>(dev11->GetD3D11Device()),
            d3d12))
        return false;

    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* depth = in.depth ? reg->find(in.depth) : nullptr;
    ITexture* velocity = in.velocity ? reg->find(in.velocity) : nullptr;
    ITexture* output = in.output ? reg->find(in.output) : color; // net445
    if (!color || !position || !depth || !output)
        return false;
    const TextureDesc& cd = color->GetDesc();
    const TextureDesc& od = output->GetDesc();
    bool failed = false;
    taa_targets(dev, cd, failed); // g_opaque, общие цели
    if (failed || !dlss_targets(dev, cd, od) || !dlss_pipeline(dev))
    {
        if (!g_taa.dlss_logged)
        {
            g_taa.dlss_logged = true;
            Msg("! dg: dlss - can't create inputs - frames with taa");
        }
        return false;
    }
    ITextureView* depth_srv = taa_depth_view(depth);
    ITextureView* pos_srv = position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    ITextureView* color_srv = color->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    if (!depth_srv || !pos_srv || !color_srv)
        return false;

    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_dlss"); // net584
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);

    {
        void* p = nullptr;
        ctx->MapBuffer(g_taa.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            TaaConstants c{};
            std::memcpy(c.reproject, in.reproject, sizeof(c.reproject));
            std::memcpy(c.proj, in.proj, sizeof(c.proj));
            std::memcpy(c.hud, in.hud_proj, sizeof(c.hud)); // net447
            c.screen[0] = float(cd.Width);
            c.screen[1] = float(cd.Height);
            c.screen[2] = 1.f / float(cd.Width);
            c.screen[3] = 1.f / float(cd.Height);
            c.params[3] = velocity ? 1.f : 0.f;
            c.params2[0] = in.reactive;
            c.params2[1] = g_taa.opaque_fresh ? 1.f : 0.f;
            c.params2[2] = in.clip_static; // net494
            c.params2[3] = in.antiflicker;
            c.jitter[0] = in.jitter[0]; // net499
            c.jitter[1] = in.jitter[1];
            c.jitter[2] = in.unjitter ? 1.f : 0.f;
            c.jitter[3] = std::clamp(in.sky_bias, 0.f, 1.f); // net586
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_taa.cb, MAP_WRITE);
        }
    }
    ITextureView* rts[3] = {g_taa.mv->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET),
        g_taa.mv_depth->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET), g_taa.mv_bias->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET)};
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(3, rts, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_taa.mv_pso);
    IShaderResourceBinding* srb = g_taa.mv_srb;
    const auto bind = [srb](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object);
    };
    bind("g_cur", color_srv);
    bind("g_pos", pos_srv);
    bind("g_depth", depth_srv);
    bind("g_vel", velocity ? velocity->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : pos_srv);
    bind("g_opaque", g_taa.opaque->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx); // дальше NGX ставит своё прямо в D3D11

    // NGX: дрожание - как у проекции (пиксели); dg_dlss_jitter - перевернуть x (1), y (2)
    ngx::Eval e;
    if (d3d12)
    {
        // net868: состояния для NGX D3D12 - входы на чтение шейдером, выход - UAV; NGX их не меняет
        std::vector<StateTransitionDesc> tr;
        const auto want = [&tr](ITexture* t, RESOURCE_STATE s) {
            if (t)
                tr.emplace_back(t, RESOURCE_STATE_UNKNOWN, s, STATE_TRANSITION_FLAG_UPDATE_STATE);
        };
        want(color, RESOURCE_STATE_SHADER_RESOURCE);
        want(g_taa.mv_depth, RESOURCE_STATE_SHADER_RESOURCE);
        want(g_taa.mv, RESOURCE_STATE_SHADER_RESOURCE);
        want(g_taa.mv_bias, RESOURCE_STATE_SHADER_RESOURCE);
        want(g_taa.dlss_out, RESOURCE_STATE_UNORDERED_ACCESS);
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(Uint32(tr.size()), tr.data());
        e.ctx = ctx12->GetD3D12CommandList(); // сбрасывает отложенные барьеры Diligent
    }
    else
        e.ctx = ctx11->GetD3D11DeviceContext();
    e.color = native_tex(in.color);
    e.output = native_tex(g_taa.dlss_out);
    e.depth = native_tex(g_taa.mv_depth);
    e.motion = native_tex(g_taa.mv);
    // net586: маска - и для неба (dg_dlss_sky), не только для прозрачного
    e.bias = (g_taa.opaque_fresh && in.reactive > 0.f) || in.sky_bias > 0.f ? native_tex(g_taa.mv_bias) : nullptr;
    e.width = cd.Width;
    e.height = cd.Height;
    e.out_width = od.Width;
    e.out_height = od.Height;
    e.mode = in.dlss_mode;
    e.jitter_x = (in.dlss_jitter & 1) ? -in.jitter[0] : in.jitter[0];
    e.jitter_y = (in.dlss_jitter & 2) ? -in.jitter[1] : in.jitter[1];
    e.reset = in.reset;
    e.preset = in.dlss_preset;
    const bool ok = ngx::evaluate(e);
    // net868: D3D12 - NGX ставил в список свои кучи дескрипторов и корневую сигнатуру; кэш их у Diligent (кучи) так не
    // сбросить - список исполнить и начать новый
    if (d3d12)
        (::xray::render::dg::state_foreign(), ctx)->Flush();
    invalidate_state(ctx);
    if (ok)
    {
        CopyTextureAttribs copy(g_taa.dlss_out, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, output,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        (::xray::render::dg::state_foreign(), ctx)->CopyTexture(copy);
        invalidate_state(ctx);
    }
    g_taa.opaque_fresh = false;
    if (t0)
        frame_census::add_time("dg", "pass_dlss", frame_census::now_ns() - t0);
    return ok;
}

namespace
{
// net444: растяжка кадра (пониженное разрешение сцены -> полное), билинейно. Временная - до DLSS-SR (net445)
constexpr char kBlitSource[] = R"(
Texture2D    g_src;
SamplerState g_src_sampler;
struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = t;
    return o;
}
float4 ps_blit(VSOut i) : SV_Target
{
    return g_src.SampleLevel(g_src_sampler, i.uv, 0);
}
)";

struct BlitState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    struct Pso
    {
        TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
        RefCntAutoPtr<IPipelineState> pso;
        RefCntAutoPtr<IShaderResourceBinding> srb;
    };
    Pso pso[4];
};
BlitState g_blit;

BlitState::Pso* blit_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    for (auto& p : g_blit.pso)
        if (p.pso && p.format == format)
            return &p;
    for (auto& p : g_blit.pso)
    {
        if (p.pso)
            continue;
        SamplerDesc linear;
        linear.MinFilter = linear.MagFilter = linear.MipFilter = FILTER_TYPE_LINEAR;
        linear.AddressU = linear.AddressV = linear.AddressW = TEXTURE_ADDRESS_CLAMP;
        const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "g_src", linear}};
        GraphicsPipelineStateCreateInfo pci;
        pci.PSODesc.Name = "dg blit";
        pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
        pci.GraphicsPipeline.NumRenderTargets = 1;
        pci.GraphicsPipeline.RTVFormats[0] = format;
        pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
        pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
        pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
        pci.pVS = g_blit.vs;
        pci.pPS = g_blit.ps;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
        dev->CreateGraphicsPipelineState(pci, &p.pso);
        if (!p.pso)
            return nullptr;
        p.pso->CreateShaderResourceBinding(&p.srb, true);
        if (!p.srb)
        {
            p.pso.Release();
            return nullptr;
        }
        p.format = format;
        return &p;
    }
    return nullptr;
}
} // namespace

bool blit(ITexture* src_native, ITexture* dst_native)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    if (!g_blit.tried)
    {
        g_blit.tried = true;
        ShaderCreateInfo ci;
        ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ci.Source = kBlitSource;
        ci.Desc.UseCombinedTextureSamplers = true;
        ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
        ci.Desc.Name = "dg blit vs";
        ci.EntryPoint = "vs_main";
        dg_create_shader(dev, ci, &g_blit.vs);
        ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
        ci.Desc.Name = "dg blit ps";
        ci.EntryPoint = "ps_blit";
        dg_create_shader(dev, ci, &g_blit.ps);
        g_blit.ok = g_blit.vs && g_blit.ps;
        if (!g_blit.ok)
            Msg("! dg: pass blit - shaders failed");
    }
    if (!g_blit.ok)
        return false;
    ITexture* src = src_native ? reg->find(src_native) : nullptr;
    ITexture* dst = dst_native ? reg->find(dst_native) : nullptr;
    if (!src || !dst)
        return false;
    BlitState::Pso* p = blit_pso(dev, dst->GetDesc().Format);
    ITextureView* rtv = dst->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    ITextureView* srv = src->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    if (!p || !rtv || !srv)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_blit"); // net584
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(p->pso);
    if (IShaderResourceVariable* v = p->srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_src"))
        v->Set(srv);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(p->srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_blit", frame_census::now_ns() - t0);
    return true;
}

// net1409: разбор кадра - см. dg_passes.h (frame_view)
namespace
{
constexpr char kFrameViewSource[] = R"(
Texture2D g_color;
Texture2D g_pos;
Texture2D g_normal;
Texture2D g_accum;
Texture2D g_ao;
struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = t;
    return o;
}
// Буферы сцены могут быть меньше итога (dg_render_scale): точка буфера по доле экрана, без сэмплера.
int3 dg_at(Texture2D t, float2 uv)
{
    uint w, h;
    t.GetDimensions(w, h);
    int2 size = int2(w, h);
    return int3(clamp(int2(uv * float2(size)), int2(0, 0), size - 1), 0);
}
// Нормаль вида - те же три раскладки, что читает GTAO (dg_normal).
float3 dg_view_normal(float2 uv)
{
#ifdef DG_GBUFFER2
    float2 f = g_normal.Load(dg_at(g_normal, uv)).xy * 2.0 - 1.0;
    float3 o = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-o.z);
    o.x += o.x >= 0.0 ? -t : t;
    o.y += o.y >= 0.0 ? -t : t;
    return o;
#elif defined(DG_VIEW_OPT)
    float2 e = g_pos.Load(dg_at(g_pos, uv)).xy;
    float3 packed;
    packed.z = e.x;
    packed.x = 2.0 * abs(e.y) - 1.0;
    packed.y = (e.y < 0.0 ? -1.0 : 1.0) * sqrt(abs(1.0 - packed.x * packed.x - packed.z * packed.z));
    return packed;
#else
    return g_normal.Load(dg_at(g_normal, uv)).xyz;
#endif
}
float4 ps_view_albedo(VSOut i) : SV_Target
{
    return float4(g_color.Load(dg_at(g_color, i.uv)).rgb, 1.0);
}
float4 ps_view_normal(VSOut i) : SV_Target
{
    float3 n = dg_view_normal(i.uv);
    float len = length(n);
    n = len > 1e-4 ? n / len : float3(0.0, 0.0, 0.0); // небо: нормали нет
    return float4(n * 0.5 + 0.5, 1.0);
}
float4 ps_view_depth(VSOut i) : SV_Target
{
    float z = max(DG_POSZ(g_pos.Load(dg_at(g_pos, i.uv))), 0.0);
    float d = saturate(log2(1.0 + z) / log2(501.0));
    return float4(d, d, d, 1.0);
}
float4 ps_view_gloss(VSOut i) : SV_Target
{
    float g = g_color.Load(dg_at(g_color, i.uv)).a;
    return float4(g, g, g, 1.0);
}
float4 ps_view_light(VSOut i) : SV_Target
{
    float3 c = max(g_accum.Load(dg_at(g_accum, i.uv)).rgb, 0.0);
    c = c / (1.0 + c);
    return float4(pow(c, 1.0 / 2.2), 1.0);
}
float4 ps_view_ao(VSOut i) : SV_Target
{
    float a = saturate(g_ao.Load(dg_at(g_ao, i.uv)).r);
    return float4(a, a, a, 1.0);
}
)";

struct FrameViewState
{
    bool tried{};
    bool ok{};
    bool gbuffer2{};
    bool opt{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps[kFrameViewModes];
    struct Pso
    {
        TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
        RefCntAutoPtr<IPipelineState> pso;
        RefCntAutoPtr<IShaderResourceBinding> srb;
    };
    Pso pso[kFrameViewModes];
};
FrameViewState g_frame_view;

FrameViewState::Pso* frame_view_pso(IRenderDevice* dev, int index, TEXTURE_FORMAT format)
{
    FrameViewState::Pso& p = g_frame_view.pso[index];
    if (p.pso && p.format == format)
        return &p;
    p = FrameViewState::Pso{};
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg frame view";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    pci.pVS = g_frame_view.vs;
    pci.pPS = g_frame_view.ps[index];
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &p.pso);
    if (!p.pso)
        return nullptr;
    p.pso->CreateShaderResourceBinding(&p.srb, true);
    if (!p.srb)
    {
        p.pso.Release();
        return nullptr;
    }
    p.format = format;
    return &p;
}
} // namespace

bool frame_view(const FrameViewInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || in.mode < 1 || in.mode > kFrameViewModes)
        return false;
    // раскладка G-буфера сменилась (конвейер, gbuffer_opt) - шейдеры собрать заново
    if (g_frame_view.tried && (g_frame_view.gbuffer2 != s_gbuffer2 || g_frame_view.opt != in.gbuffer_opt))
        g_frame_view = FrameViewState{};
    if (!g_frame_view.tried)
    {
        g_frame_view.tried = true;
        g_frame_view.gbuffer2 = s_gbuffer2;
        g_frame_view.opt = in.gbuffer_opt;
        const std::string src =
            gbuffer_prefix() + (in.gbuffer_opt ? "#define DG_VIEW_OPT 1\n" : "") + kFrameViewSource;
        ShaderCreateInfo ci;
        ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ci.Source = src.c_str();
        ci.Desc.UseCombinedTextureSamplers = true;
        ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
        ci.Desc.Name = "dg frame view vs";
        ci.EntryPoint = "vs_main";
        dg_create_shader(dev, ci, &g_frame_view.vs);
        static const char* const entries[kFrameViewModes] = {"ps_view_albedo", "ps_view_normal", "ps_view_depth",
            "ps_view_gloss", "ps_view_light", "ps_view_ao"};
        g_frame_view.ok = g_frame_view.vs != nullptr;
        ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
        for (int i = 0; i < kFrameViewModes; ++i)
        {
            ci.Desc.Name = entries[i];
            ci.EntryPoint = entries[i];
            dg_create_shader(dev, ci, &g_frame_view.ps[i]);
            g_frame_view.ok = g_frame_view.ok && g_frame_view.ps[i] != nullptr;
        }
        if (!g_frame_view.ok)
            Msg("! dg: pass frame view - shaders failed");
    }
    if (!g_frame_view.ok)
        return false;

    ITexture* dst = in.output ? reg->find(in.output) : nullptr;
    if (!dst)
        return false;
    FrameViewState::Pso* p = frame_view_pso(dev, in.mode - 1, dst->GetDesc().Format);
    ITextureView* rtv = dst->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!p || !rtv)
        return false;

    // Привязываем то, что шейдер этого вида читает; чего в шейдере нет (выброшено компилятором) - переменной нет.
    // Буфера, который шейдер читает, в кадре нет (AO выключен, rt_Normal при gbuffer_opt) - вид не рисуем.
    const struct
    {
        const char* name;
        ITexture* native;
    } sources[] = {{"g_color", in.color}, {"g_pos", in.position}, {"g_normal", in.normal}, {"g_accum", in.accum},
        {"g_ao", in.ao}};
    for (const auto& source : sources)
    {
        IShaderResourceVariable* v = p->srb->GetVariableByName(SHADER_TYPE_PIXEL, source.name);
        if (!v)
            continue;
        ITexture* texture = source.native ? reg->find(source.native) : nullptr;
        ITextureView* srv = texture ? texture->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
        if (!srv)
            return false;
        v->Set(srv);
    }

    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_frame_view");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(p->pso);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(p->srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_frame_view", frame_census::now_ns() - t0);
    return true;
}

// net442: см. dg_passes.h
bool taa_opaque(ITexture* color_native)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !color_native || !g_taa.ok)
        return false;
    ITexture* color = reg->find(color_native);
    if (!color)
        return false;
    bool failed = false;
    taa_targets(dev, color->GetDesc(), failed); // размер сменился - цели новые (история и так сбросится)
    if (failed)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "taa_opaque"); // net584
    invalidate_state(ctx);
    CopyTextureAttribs copy(color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_taa.opaque,
        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    (::xray::render::dg::state_foreign(), ctx)->CopyTexture(copy);
    invalidate_state(ctx);
    g_taa.opaque_fresh = true;
    if (t0)
        frame_census::add_time("dg", "taa_opaque", frame_census::now_ns() - t0);
    return true;
}

namespace
{
// net448: GTAO (по XeGTAO, Intel: «Practical Realtime Strategies for Accurate Indirect Occlusion») - срезы вокруг
// пикселя, в каждом - горизонты по обе стороны и интеграл видимости с косинусом по проекции нормали на срез. Точки -
// луч (проекция с дрожанием) * z из rt_Position, нормаль - G-буфер (вид). Шум срезов и шагов меняется по кадрам -
// остаток сглаживает TAA/DLSS; проход 2 - размытие 3x3 с весом по глубине. Худ и небо - 1 (без затенения).
constexpr char kGtaoSource[] = R"(
cbuffer DGGtao
{
    float4 g_proj;    // _11, _22, _31, _32 проекции (с дрожанием)
    float4 g_screen;  // ширина, высота, 1/ширина, 1/высота
    float4 g_params;  // x - радиус (м, уже с множителем), y - степень итога, z - кадр (шум), w - gbuffer_opt
    float4 g_params2; // x - срезов, y - шагов на сторону, z - предел радиуса в пикселях
    float4 g_reproject[4]; // net449: вид -> отсечение прошлого кадра (строки Fmatrix, как у TAA)
    float4 g_params3; // net449: x - доля нового кадра, y - история есть, z - есть векторы (rt_Velocity)
};
Texture2D g_pos;
Texture2D g_normal;
Texture2D g_depth;
Texture2D g_ao;
Texture2D g_vel; // net449
Texture2D g_hist; // net449: RG16F - AO, z вида
SamplerState g_hist_sampler;

struct VSOut
{
    float4 pos : SV_Position;
};

VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float3 dg_view_pos(int2 p, float z)
{
    float2 uv = (float2(p) + 0.5) * g_screen.zw;
    float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return float3((n.x - g_proj.z) / g_proj.x, (n.y - g_proj.w) / g_proj.y, 1.0) * z;
}

float3 dg_normal(int2 p)
{
    // gbuf_unpack_normal (common_functions.h): x - n.z, y - (n.x + 1) / 2 со знаком n.y; без gbuffer_opt - rt_Normal.
    // Одна точка выхода: с ранним return внутри if fxc ругался (X4000) на неинициализированный итог
#ifdef DG_GBUFFER2
    // net467: G-буфер 2 - октаэдр в rt_Normal.xy ([0, 1], common_functions.h gbuf_unpack_normal)
    float2 f = g_normal.Load(int3(p, 0)).xy * 2.0 - 1.0;
    float3 o = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-o.z);
    o.x += o.x >= 0.0 ? -t : t;
    o.y += o.y >= 0.0 ? -t : t;
    return o;
#else
    float2 e = g_pos.Load(int3(p, 0)).xy;
    float3 packed;
    packed.z = e.x;
    packed.x = 2.0 * abs(e.y) - 1.0;
    packed.y = (e.y < 0.0 ? -1.0 : 1.0) * sqrt(abs(1.0 - packed.x * packed.x - packed.z * packed.z));
    float3 plain = g_normal.Load(int3(p, 0)).xyz;
    return g_params.w > 0.5 ? packed : plain;
#endif
}

// шум с перемешиванием по кадрам (interleaved gradient noise, Jimenez)
float dg_ign(float2 p)
{
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

bool dg_skip(int2 p, out float z)
{
    float d = g_depth.Load(int3(p, 0)).r;
    z = DG_POSZ(g_pos.Load(int3(p, 0)));
    return d < 0.02 || d >= 0.99999 || z <= 0.01; // худ (rmNear), небо (rmFar)
}

float ps_gtao(VSOut i) : SV_Target
{
    const float PI = 3.14159265;
    int2 p = int2(i.pos.xy);
    float z;
    if (dg_skip(p, z))
        return 1.0;
    float3 P = dg_view_pos(p, z);
    float3 V = normalize(-P);
    float3 N = normalize(dg_normal(p));

    const float R = g_params.x;
    const float falloff_range = 0.615 * R;
    const float falloff_mul = -1.0 / falloff_range;
    const float falloff_add = R * (1.0 - 0.615) / falloff_range + 1.0;
    // радиус на экране: R * _11 / z - доля половины ширины
    float radius_px = min(R * g_proj.x / z * 0.5 * g_screen.x, g_params2.z);
    if (radius_px < 1.0)
        return 1.0;
    float min_s = 1.3 / radius_px; // ближе 1,3 пикселя - своя же точка

    float2 pf = float2(p) + 5.588238 * fmod(g_params.z, 64.0);
    float noise_slice = dg_ign(pf);
    float noise_step = dg_ign(pf + float2(47.0, 17.0));
    int2 last = int2(g_screen.xy) - 1;
    int slices = int(g_params2.x);
    int steps = int(g_params2.y);

    float vis = 0.0;
    [loop] for (int s = 0; s < slices; ++s)
    {
        float phi = (float(s) + noise_slice) / float(slices) * PI;
        float2 omega = float2(cos(phi), -sin(phi)); // экран (y вниз)
        float3 dir = float3(omega.x, -omega.y, 0.0); // вид (y вверх)
        float3 ortho = dir - dot(dir, V) * V;
        float3 axis = normalize(cross(ortho, V));
        float3 pn = N - axis * dot(N, axis);
        float pn_len = length(pn);
        float sign_n = sign(dot(ortho, pn));
        float cos_n = saturate(dot(pn, V) / max(pn_len, 1e-4));
        float n = sign_n * acos(cos_n);
        float low0 = cos(n + PI * 0.5);
        float low1 = cos(n - PI * 0.5);
        float hc0 = low0;
        float hc1 = low1;
        [loop] for (int k = 0; k < steps; ++k)
        {
            float t = (float(k) + noise_step) / float(steps);
            t = t * t + min_s;
            int2 off = int2(round(t * omega * radius_px));
            int2 p0 = clamp(p + off, int2(0, 0), last);
            int2 p1 = clamp(p - off, int2(0, 0), last);
            float3 d0 = dg_view_pos(p0, DG_POSZ(g_pos.Load(int3(p0, 0)))) - P;
            float3 d1 = dg_view_pos(p1, DG_POSZ(g_pos.Load(int3(p1, 0)))) - P;
            float l0 = max(length(d0), 1e-4);
            float l1 = max(length(d1), 1e-4);
            float w0 = saturate(l0 * falloff_mul + falloff_add);
            float w1 = saturate(l1 * falloff_mul + falloff_add);
            hc0 = max(hc0, lerp(low0, dot(d0 / l0, V), w0));
            hc1 = max(hc1, lerp(low1, dot(d1 / l1, V), w1));
        }
        float h0 = -acos(clamp(hc1, -1.0, 1.0));
        float h1 = acos(clamp(hc0, -1.0, 1.0));
        float sin_n = sin(n);
        float a0 = (cos_n + 2.0 * h0 * sin_n - cos(2.0 * h0 - n)) * 0.25;
        float a1 = (cos_n + 2.0 * h1 * sin_n - cos(2.0 * h1 - n)) * 0.25;
        vis += pn_len * (a0 + a1);
    }
    vis = pow(saturate(vis / float(slices)), g_params.y);
    return max(0.03, vis);
}

// net449: размытие 3x3 с весом по глубине (края предметов не размазывает) + накопление по кадрам: история (AO, z
// вида) - по векторам движения (камера, rt_Velocity), отказ при разрыве глубины (открылось из-за предмета) и
// ограничение по разбросу соседей (движущееся). Выход 0 - AO (rt_ssao_temp), 1 - новая история
struct ResolveOut
{
    float  ao   : SV_Target0;
    float2 hist : SV_Target1;
};

ResolveOut ps_gtao_resolve(VSOut i)
{
    ResolveOut o;
    int2 p = int2(i.pos.xy);
    float z;
    if (dg_skip(p, z))
    {
        o.ao = 1.0;
        o.hist = float2(1.0, 0.0);
        return o;
    }
    int2 last = int2(g_screen.xy) - 1;
    float sum = 0.0;
    float wsum = 0.0;
    float m1 = 0.0;
    float m2 = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
    [unroll] for (int x = -1; x <= 1; ++x)
    {
        int2 q = clamp(p + int2(x, y), int2(0, 0), last);
        float zq = DG_POSZ(g_pos.Load(int3(q, 0)));
        float a = g_ao.Load(int3(q, 0)).r;
        float w = saturate(1.0 - abs(zq - z) / (0.03 * z)) * ((x == 0 && y == 0) ? 2.0 : 1.0);
        sum += a * w;
        wsum += w;
        m1 += a;
        m2 += a * a;
    }
    float ao = wsum > 0.0 ? sum / wsum : g_ao.Load(int3(p, 0)).r;

    if (g_params3.y > 0.5)
    {
        float3 v = dg_view_pos(p, z);
        if (g_params3.z > 0.5)
        {
            float3 dv = g_vel.Load(int3(p, 0)).xyz;
            if (dot(dv, dv) < 4.0)
                v -= dv;
        }
        float4 c = v.x * g_reproject[0] + v.y * g_reproject[1] + v.z * g_reproject[2] + g_reproject[3];
        if (c.w > 0.01)
        {
            float2 pn = c.xy / c.w;
            float2 puv = float2(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5);
            if (all(puv > 0.0) && all(puv < 1.0))
            {
                float hz = g_hist.Load(int3(int2(puv * g_screen.xy), 0)).y; // z вида прошлого кадра
                if (abs(hz - c.w) < 0.05 * c.w + 0.05)
                {
                    float h = g_hist.SampleLevel(g_hist_sampler, puv, 0).x;
                    float mean = m1 / 9.0;
                    float sd = sqrt(max(m2 / 9.0 - mean * mean, 0.0));
                    h = clamp(h, mean - 1.5 * sd - 0.02, mean + 1.5 * sd + 0.02);
                    ao = lerp(h, ao, g_params3.x);
                }
            }
        }
    }
    o.ao = ao;
    o.hist = float2(ao, z);
    return o;
}
)";

struct GtaoConstants
{
    float proj[4];
    float screen[4];
    float params[4];
    float params2[4];
    float reproject[16]; // net449
    float params3[4]; // net449
};

struct GtaoState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    RefCntAutoPtr<IShader> ps_blur;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IPipelineState> pso; // R16F
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IPipelineState> blur_pso; // net449: размытие + история - формат выхода и RG16F
    RefCntAutoPtr<IShaderResourceBinding> blur_srb;
    TEXTURE_FORMAT blur_format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<ITexture> hist[2]; // net449: AO, z вида (RG16F); пишем hist[cur], читаем hist[cur ^ 1]
    Uint32 cur{};
    bool hist_valid{};
    RefCntAutoPtr<ITexture> raw; // сырое AO (R16F)
    Uint32 width{};
    Uint32 height{};
    ITexture* depth_tex{};
    RefCntAutoPtr<ITextureView> depth_srv;
    bool logged{};
};
GtaoState g_gtao;

bool gtao_pso(IRenderDevice* dev, TEXTURE_FORMAT format, IShader* ps, const char* name,
    RefCntAutoPtr<IPipelineState>& pso, RefCntAutoPtr<IShaderResourceBinding>& srb, bool resolve = false)
{
    pso.Release();
    srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = name;
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = resolve ? 2 : 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.RTVFormats[1] = resolve ? TEX_FORMAT_RG16_FLOAT : TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    pci.pVS = g_gtao.vs;
    pci.pPS = ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    SamplerDesc linear;
    linear.MinFilter = linear.MagFilter = linear.MipFilter = FILTER_TYPE_LINEAR;
    linear.AddressU = linear.AddressV = linear.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "g_hist", linear}};
    if (resolve)
    {
        pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    }
    dev->CreateGraphicsPipelineState(pci, &pso);
    if (!pso)
        return false;
    pso->CreateShaderResourceBinding(&srb, true);
    if (!srb)
        return false;
    if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGGtao"))
        v->Set(g_gtao.cb);
    return true;
}

bool gtao_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    const std::string src = gbuffer_prefix() + kGtaoSource; // net467
    ci.Source = src.c_str();
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_gtao.vs) || !make(SHADER_TYPE_PIXEL, "ps_gtao", g_gtao.ps) ||
        !make(SHADER_TYPE_PIXEL, "ps_gtao_resolve", g_gtao.ps_blur))
        return false;
    BufferDesc bd;
    bd.Name = "dg gtao constants";
    bd.Size = sizeof(GtaoConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_gtao.cb);
    return g_gtao.cb && gtao_pso(dev, TEX_FORMAT_R16_FLOAT, g_gtao.ps, "dg gtao", g_gtao.pso, g_gtao.srb);
}

bool gtao_targets(IRenderDevice* dev, Uint32 w, Uint32 h)
{
    if (g_gtao.raw && g_gtao.width == w && g_gtao.height == h)
        return true;
    g_gtao.raw.Release();
    g_gtao.hist[0].Release();
    g_gtao.hist[1].Release();
    g_gtao.hist_valid = false;
    g_gtao.width = w;
    g_gtao.height = h;
    TextureDesc td;
    td.Name = "dg gtao raw";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_R16_FLOAT;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE | BIND_RENDER_TARGET;
    dev->CreateTexture(td, nullptr, &g_gtao.raw);
    td.Format = TEX_FORMAT_RG16_FLOAT;
    td.Name = "dg gtao history 0";
    dev->CreateTexture(td, nullptr, &g_gtao.hist[0]);
    td.Name = "dg gtao history 1";
    dev->CreateTexture(td, nullptr, &g_gtao.hist[1]);
    const bool ok = g_gtao.raw && g_gtao.hist[0] && g_gtao.hist[1];
    if (ok)
        Msg("* dg: gtao targets %ux%u (raw R16F, history RG16F x2)", w, h);
    return ok;
}

// вид глубины R24 (у обёртки глубины видов по умолчанию нет) - свой, как у TAA
ITextureView* gtao_depth_view(ITexture* depth)
{
    if (depth != g_gtao.depth_tex)
    {
        g_gtao.depth_srv.Release();
        g_gtao.depth_tex = depth;
        TextureViewDesc vd;
        vd.Name = "dg gtao depth";
        vd.ViewType = TEXTURE_VIEW_SHADER_RESOURCE;
        vd.TextureDim = RESOURCE_DIM_TEX_2D;
        vd.Format = TEX_FORMAT_R24_UNORM_X8_TYPELESS;
        vd.MostDetailedMip = 0;
        vd.NumMipLevels = 1;
        depth->CreateView(vd, &g_gtao.depth_srv);
    }
    return g_gtao.depth_srv;
}
} // namespace

bool gtao(const GtaoInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    if (!g_gtao.tried)
    {
        g_gtao.tried = true;
        g_gtao.ok = gtao_create(dev);
        Msg(g_gtao.ok ? "* dg: pass gtao ready (Diligent)" : "! dg: pass gtao - shaders or pipeline failed");
    }
    if (!g_gtao.ok)
        return false;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* normal = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* depth = in.depth ? reg->find(in.depth) : nullptr;
    ITexture* output = in.output ? reg->find(in.output) : nullptr;
    ITexture* velocity = in.velocity ? reg->find(in.velocity) : nullptr; // net449
    if (!position || !depth || !output || (!in.gbuffer_opt && !normal))
    {
        if (!g_gtao.logged)
        {
            g_gtao.logged = true;
            Msg("! dg: gtao - a target is not wrapped by Diligent - ao 1");
        }
        return false;
    }
    const TextureDesc& od = output->GetDesc();
    if (!gtao_targets(dev, od.Width, od.Height))
        return false;
    if (g_gtao.blur_format != od.Format || !g_gtao.blur_pso)
    {
        g_gtao.blur_format = od.Format;
        if (!gtao_pso(dev, od.Format, g_gtao.ps_blur, "dg gtao resolve", g_gtao.blur_pso, g_gtao.blur_srb, true))
        {
            g_gtao.ok = false;
            Msg("! dg: pass gtao - blur pipeline failed");
            return false;
        }
    }
    ITextureView* depth_srv = gtao_depth_view(depth);
    ITextureView* pos_srv = position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    ITextureView* out_rt = output->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!depth_srv || !pos_srv || !out_rt)
        return false;
    ITextureView* normal_srv = normal ? normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : pos_srv;

    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_gtao"); // net584
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_gtao.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            static constexpr float slices[] = {1.f, 2.f, 3.f, 4.f};
            static constexpr float steps[] = {2.f, 2.f, 3.f, 4.f};
            const int q = in.quality < 0 ? 0 : (in.quality > 3 ? 3 : in.quality);
            GtaoConstants c{};
            std::memcpy(c.proj, in.proj, sizeof(c.proj));
            c.screen[0] = float(od.Width);
            c.screen[1] = float(od.Height);
            c.screen[2] = 1.f / float(od.Width);
            c.screen[3] = 1.f / float(od.Height);
            c.params[0] = in.radius * 1.457f; // XeGTAO: множитель радиуса по умолчанию
            c.params[1] = in.power;
            c.params[2] = float(in.frame % 64);
            c.params[3] = in.gbuffer_opt ? 1.f : 0.f;
            c.params2[0] = slices[q];
            c.params2[1] = steps[q];
            c.params2[2] = float(od.Height) * 0.25f; // предел радиуса - четверть высоты
            std::memcpy(c.reproject, in.reproject, sizeof(c.reproject)); // net449
            c.params3[0] = in.blend;
            c.params3[1] = in.history && g_gtao.hist_valid && in.blend < 0.999f ? 1.f : 0.f;
            c.params3[2] = velocity ? 1.f : 0.f;
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_gtao.cb, MAP_WRITE);
        }
    }
    ITexture* hist_out = g_gtao.hist[g_gtao.cur];
    ITexture* hist_in = g_gtao.hist[g_gtao.cur ^ 1];
    const auto run = [&](IPipelineState* pso, IShaderResourceBinding* srb, ITextureView* rt, ITextureView* ao) {
        ITextureView* rts[2] = {rt, hist_out->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET)};
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(ao ? 2 : 1, rts, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->SetViewports(1, nullptr, 0, 0);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(pso);
        const auto bind = [srb](const char* name, IDeviceObject* object) {
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
                v->Set(object);
        };
        bind("g_pos", pos_srv);
        bind("g_normal", normal_srv);
        bind("g_depth", depth_srv);
        bind("g_ao", ao ? ao : pos_srv);
        bind("g_vel", velocity ? velocity->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : pos_srv); // net449
        bind("g_hist", hist_in->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        DrawAttribs da;
        da.NumVertices = 3;
        ctx->Draw(da);
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    };
    run(g_gtao.pso, g_gtao.srb, g_gtao.raw->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET), nullptr);
    run(g_gtao.blur_pso, g_gtao.blur_srb, out_rt, g_gtao.raw->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    g_gtao.cur ^= 1; // net449
    g_gtao.hist_valid = true;
    invalidate_state(ctx); // дальше R4 через D3D11
    if (t0)
        frame_census::add_time("dg", "pass_gtao", frame_census::now_ns() - t0);
    return true;
}

// net468 (GB2): см. dg_passes.h
namespace
{
constexpr char kLinDepthSource[] = R"(
cbuffer DGLinDepth
{
    float4 g_p; // _33, _43 сцены; _33, _43 худа (w = 0 - худа нет)
};
Texture2D<float> g_depth;
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
float ps_lin(VSOut i) : SV_Target
{
    float d = g_depth.Load(int3(int2(i.pos.xy), 0));
    // net469: небо - только очищенная глубина 1 (небо рисуется позже, в сборке). Не >= 0,99999 (окно rmFar): дальняя
    // плоскость - у тумана (~300 м), и d = f/(f-n)*(1-n/z) доходит до 0,99999 уже на ~295 м - последние метры
    // получали z = 0 («небо»): без тумана и света, «островки» над горизонтом
    if (d >= 0.99999994)
        return 0.0;
    if (d < 0.02 && g_p.w != 0.0) // худ: окно глубины 0..0,02
        return g_p.w / (d / 0.02 - g_p.z);
    return g_p.y / (d - g_p.x);
}
)";

struct LinDepthState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    ITexture* depth_tex{};
    RefCntAutoPtr<ITextureView> depth_srv;
};
LinDepthState g_lin;

bool lin_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kLinDepthSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_lin.vs) || !make(SHADER_TYPE_PIXEL, "ps_lin", g_lin.ps))
        return false;
    BufferDesc bd;
    bd.Name = "dg linear depth constants";
    bd.Size = sizeof(float) * 4;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_lin.cb);
    if (!g_lin.cb)
        return false;
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg linear depth";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_R32_FLOAT;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    pci.pVS = g_lin.vs;
    pci.pPS = g_lin.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_lin.pso);
    if (!g_lin.pso)
        return false;
    g_lin.pso->CreateShaderResourceBinding(&g_lin.srb, true);
    if (!g_lin.srb)
        return false;
    if (IShaderResourceVariable* v = g_lin.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGLinDepth"))
        v->Set(g_lin.cb);
    return true;
}
} // namespace

bool linear_depth(const LinearDepthInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    if (!g_lin.tried)
    {
        g_lin.tried = true;
        g_lin.ok = lin_create(dev);
        if (!g_lin.ok)
            Msg("! dg: pass linear depth - create failed");
    }
    if (!g_lin.ok)
        return false;
    ITexture* depth = in.depth ? reg->find(in.depth) : nullptr;
    ITexture* output = in.output ? reg->find(in.output) : nullptr;
    if (!depth || !output)
        return false;
    if (depth != g_lin.depth_tex)
    {
        g_lin.depth_srv.Release();
        g_lin.depth_tex = depth;
        TextureViewDesc vd;
        vd.Name = "dg linear depth src";
        vd.ViewType = TEXTURE_VIEW_SHADER_RESOURCE;
        vd.TextureDim = RESOURCE_DIM_TEX_2D;
        vd.Format = TEX_FORMAT_R24_UNORM_X8_TYPELESS;
        vd.MostDetailedMip = 0;
        vd.NumMipLevels = 1;
        depth->CreateView(vd, &g_lin.depth_srv);
    }
    ITextureView* rtv = output->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!g_lin.depth_srv || !rtv)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_linear_depth"); // net584
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_lin.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            const float c[4] = {in.proj[0], in.proj[1], in.hud[0], in.hud[1]};
            std::memcpy(p, c, sizeof(c));
            ctx->UnmapBuffer(g_lin.cb, MAP_WRITE);
        }
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_lin.pso);
    if (IShaderResourceVariable* v = g_lin.srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_depth"))
        v->Set(g_lin.depth_srv);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_lin.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_linear_depth", frame_census::now_ns() - t0);
    return true;
}

// net478: SSR - см. dg_passes.h
namespace
{
constexpr char kSsrSource[] = R"(
cbuffer DGSsr
{
    float4 g_proj;   // _11, _22, _31, _32
    float4 g_screen; // ширина, высота, 1/ширина, 1/высота
    float4 g_p;      // x - сила, y - предел шероховатости, z - длина луча, м, w - шагов
    float4 g_p2;     // x - толщина, м, y - кадр, z - сила металла, w - мокрое (net482: dg_ssr_wet)
    float4 g_p4;     // net483: x - усиление доли отражения на мокром (dg_ssr_wet_boost); net603: y - блеск по GGX (0/1),
                     // z - доля хвоста GGX (меньше - лепесток уже, меньше шума); net604: w - мипов Hi-Z (0 - обычный марш)
    float4 g_p3;     // x, y - шероховатость при блеске 0/1, z - отладка (net479: 1 маска, 2 цвет, 3 блеск), w - множитель блеска (net481)
    float4 g_p5;     // net1030: x - шероховатость мокрого / сухая (dg_wet_rough)
};
Texture2D g_color;
SamplerState g_color_sampler;
Texture2D g_pos;
Texture2D g_nrm;
Texture2D g_alb;
// net604: пирамида ближней z вида - уровни отдельными текстурами (мипы одной текстуры D3D11 Diligent как SRV и UAV
// разом не держит); уровень 0 - полное разрешение, небо и худ - 1e6
Texture2D<float> g_hiz0;
Texture2D<float> g_hiz1;
Texture2D<float> g_hiz2;
Texture2D<float> g_hiz3;
Texture2D<float> g_hiz4;
Texture2D<float> g_hiz5;
Texture2D<float> g_hiz6;
Texture2D<float> g_hiz7;
float hiz_at(int2 q, int L)
{
    [branch] switch (L)
    {
    case 0: return g_hiz0.Load(int3(q, 0));
    case 1: return g_hiz1.Load(int3(q, 0));
    case 2: return g_hiz2.Load(int3(q, 0));
    case 3: return g_hiz3.Load(int3(q, 0));
    case 4: return g_hiz4.Load(int3(q, 0));
    case 5: return g_hiz5.Load(int3(q, 0));
    case 6: return g_hiz6.Load(int3(q, 0));
    default: return g_hiz7.Load(int3(q, 0));
    }
}
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
float3 view_pos(float2 uv, float z)
{
    float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return float3((n.x - g_proj.z) / g_proj.x, (n.y - g_proj.w) / g_proj.y, 1.0) * z;
}
float2 to_uv(float3 q)
{
    float2 n = float2(q.x / q.z * g_proj.x + g_proj.z, q.y / q.z * g_proj.y + g_proj.w);
    return float2(n.x * 0.5 + 0.5, 0.5 - n.y * 0.5);
}
float depth_at(float2 uv)
{
    return g_pos.Load(int3(int2(uv * g_screen.xy), 0)).x;
}
float3 oct_decode(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
float3 env_brdf(float3 F0, float rough, float nv)
{
    const float4 c0 = float4(-1, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1, 0.0425, 1.04, -0.04);
    float4 r = rough * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    float2 AB = float2(-1.04, 1.04) * a004 + r.zw;
    return F0 * AB.x + AB.y;
}
float4 ps_ssr(VSOut i) : SV_Target
{
    int2 p = int2(i.pos.xy);
    float z = g_pos.Load(int3(p, 0)).x;
    if (z < 0.3) // небо (0), худ - мимо
        discard;
    const float dbg = g_p3.z;
    float4 alb = g_alb.Load(int3(p, 0));
    if (dbg > 2.5 && dbg < 3.5) // net481: блеск как есть (rt_Color.a, с дождём) - серым
        return float4(alb.www, 1.0);
    // net481: блеск X-Ray мал (сухой асфальт ~0,1, дождь прибавляет до 0,5) - для SSR растягиваем (dg_ssr_gloss)
    float rough = clamp(lerp(g_p3.x, g_p3.y, saturate(alb.w * g_p3.w)), 0.04, 1.0);
    float4 nw = g_nrm.Load(int3(p, 0));
    nw.z = floor(round(nw.z * 65535.0) / 256.0) / 255.0; // net1033: z - блеск (старшие 8 бит) + впадина (младшие)
    // net482: мокрое - прибавка дождя к блеску (rt_Color.a после дождя минус rt_Normal.z до него, до 0,5) -
    // плёнка воды гладкая: шероховатость к 0,05
    float wet = saturate((alb.w - nw.z) * 2.0) * g_p2.w;
    // net1030: мокрое - не зеркало: по сухой шероховатости (блеск до дождя - rt_Normal.z) x dg_wet_rough, не ниже 0,05;
    // лужа (блеск ~1) - 0,03. Как dg_wet_roughness (common_functions.h)
    if (wet > 0.0)
    {
        // net1034: цель 0,06..0,25 (мокрый асфальт - отражение пятном, не пропадает); к горизонту - гладь воды
        const float dry = clamp(lerp(g_p3.x, g_p3.y, saturate(nw.z * g_p3.w)), 0.04, 1.0);
        float target = clamp(dry * g_p5.x, 0.06, 0.25);
        target = lerp(target, 0.03, saturate((alb.w - 0.97) * 33.0));
        rough = lerp(dry, target, wet);
        const float3 Nw = oct_decode(nw.xy);
        const float3 Vw = normalize(view_pos((float2(p) + 0.5) * g_screen.zw, z));
        const float gz = 1.0 - saturate(dot(Nw, -Vw));
        rough = lerp(rough, 0.04, wet * gz * gz * gz * g_p5.y);
    }
    if (dbg > 3.5) // net482: мокрое серым
        return float4(wet.xxx, 1.0);
    if (rough > g_p.y)
    {
        if (dbg > 0.5) // net479: отладка - красный: шероховато
            return float4(0.35, 0.0, 0.0, 1.0);
        discard;
    }
    float3 N = oct_decode(nw.xy);
    uint packed = uint(nw.w * 65535.0 + 0.5);
    float mtl = float((packed >> 8) & 31u) / 31.0 * 1.333333;
    float metal = saturate(1.0 - abs(mtl * 4.0 - 0.5 - 3.0)) * g_p2.z;
    float2 uv0 = (float2(p) + 0.5) * g_screen.zw;
    float3 P = view_pos(uv0, z);
    float3 V = normalize(P);
    float3 R = reflect(V, N);
    // net603 (по SSSR, AMD FidelityFX): матовое отражение - луч не зеркальный, а по распределению GGX шероховатости:
    // полу-вектор - выборка GGX (своя на пиксель и кадр), TAA кадров сводит выборки в размытое отражение. Было - одно
    // зеркальное направление на любой шероховатости, только ослабленное: на матовом - резкое «зеркало», без размытия
    if (g_p4.y > 0.5 && rough > 0.08)
    {
        const float x1 = frac(52.9829189 * frac(dot(float2(p) + 3.1 + 7.13 * g_p2.y, float2(0.06711056, 0.00583715))));
        const float x2 = frac(52.9829189 * frac(dot(float2(p) + 11.7 + 3.71 * g_p2.y, float2(0.00583715, 0.06711056)))) *
                         g_p4.z;
        const float al = rough * rough;
        const float cos_t = sqrt((1.0 - x2) / (1.0 + (al * al - 1.0) * x2));
        const float sin_t = sqrt(max(1.0 - cos_t * cos_t, 0.0));
        const float phi = 6.2831853 * x1;
        const float3 up = abs(N.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0);
        const float3 T = normalize(cross(up, N));
        const float3 B = cross(N, T);
        const float3 H = normalize(T * (sin_t * cos(phi)) + B * (sin_t * sin(phi)) + N * cos_t);
        const float3 Rg = reflect(V, H);
        if (dot(Rg, N) > 0.05)
            R = Rg;
    }
    if (R.z < -0.2) // к камере - на экране того, что отражается, нет
    {
        if (dbg > 0.5) // фиолетовый: луч к камере
            return float4(0.3, 0.0, 0.3, 1.0);
        discard;
    }
    float j = frac(52.9829189 * frac(dot(float2(p) + 5.588238 * g_p2.y, float2(0.06711056, 0.00583715))));
    float3 O = P + N * (0.02 + 0.002 * z);
    const int steps = int(g_p.w);
    float hit_t = -1.0;
    float2 hit_uv = 0;
    float prev_t = 0.0;
    // net604: обход по Hi-Z (McGuire-Mara 2014 + пирамида ближней z): шаги по пикселям экрана вдоль проекции луча, 1/z -
    // линейно по пути; шаг 2^L пикселей, если весь шаг перед ближайшей поверхностью клеток уровня L - дальше и крупнее,
    // иначе мельче; на уровне 0 - попадание с толщиной. Дальние лучи (лужи, мокрый асфальт) - за ~десятки обращений вместо
    // 24 равных шагов по 40 м (пропуски тонкого, «лесенка» вдали)
    const int hiz_levels = int(g_p4.w + 0.5);
    if (hiz_levels > 0)
    {
        float tmax = g_p.z;
        if (R.z < 0.0)
            tmax = min(tmax, (O.z - 0.25) / -R.z);
        const float3 E = O + R * tmax;
        const float k0 = 1.0 / O.z, k1 = 1.0 / E.z;
        const float2 P0 = to_uv(O) * g_screen.xy;
        const float2 dP = to_uv(E) * g_screen.xy - P0;
        const float plen = max(abs(dP.x), abs(dP.y));
        if (plen >= 1.0 && tmax > 0.1)
        {
            const float2 sP = dP / plen;
            const float sk = (k1 - k0) / plen;
            const int maxL = hiz_levels - 1;
            float d = 1.0 + j;
            int L = 0;
            [loop] for (int it = 0; it < 128 && d < plen; ++it)
            {
                const float dn = min(d + float(1 << L), plen);
                const float2 Pc = P0 + sP * d, Pn = P0 + sP * dn;
                if (any(Pn < 0.0) || any(Pn >= g_screen.xy))
                    break;
                const float zc = 1.0 / (k0 + sk * d), zn = 1.0 / (k0 + sk * dn);
                const float zfar = max(zc, zn), znear = min(zc, zn);
                if (L > 0)
                {
                    const float zmin = min(hiz_at(int2(Pc) >> L, L), hiz_at(int2(Pn) >> L, L));
                    if (zfar < zmin)
                    {
                        d = dn;
                        L = min(L + 1, maxL);
                    }
                    else
                        --L;
                    continue;
                }
                const float zs = g_hiz0.Load(int3(int2(Pn), 0));
                if (zs < 1e5 && zfar >= zs && znear - zs < g_p2.x * (1.0 + 0.02 * zs))
                {
                    hit_uv = Pn * g_screen.zw;
                    hit_t = length(view_pos(hit_uv, zn) - O);
                    break;
                }
                d = dn;
                if (zfar < zs)
                    L = min(1, maxL);
            }
        }
    }
    [loop] for (int s = 1; s <= steps && hiz_levels == 0; ++s)
    {
        float k = (float(s) - 1.0 + j) / float(steps);
        float t = k * k * g_p.z; // чаще у начала
        float3 Q = O + R * t;
        if (Q.z <= 0.2)
            break;
        float2 uv = to_uv(Q);
        if (any(uv < 0.0) || any(uv > 1.0))
            break;
        float d = depth_at(uv);
        float dz = Q.z - d;
        if (d > 0.01 && dz > 0.0 && dz < g_p2.x * (1.0 + 0.02 * Q.z))
        {
            // уточнение - 4 половинки между прошлым и этим шагом
            float a = prev_t, b = t;
            [unroll] for (int r = 0; r < 4; ++r)
            {
                float m = 0.5 * (a + b);
                float3 Qm = O + R * m;
                float dm = depth_at(to_uv(Qm));
                if (dm > 0.01 && Qm.z > dm)
                    b = m;
                else
                    a = m;
            }
            hit_t = b;
            hit_uv = to_uv(O + R * b);
            break;
        }
        prev_t = t;
    }
    if (hit_t < 0.0)
    {
        if (dbg > 0.5) // синий: промах
            return float4(0.0, 0.0, 0.4, 1.0);
        discard;
    }
    float2 e = min(hit_uv, 1.0 - hit_uv);
    float edge = saturate(min(e.x, e.y) * 10.0);
    float len = 1.0 - saturate(hit_t / g_p.z);
    // net479: затухание только у порога (было (1 - r/порог)^2 - при блеске 1 оставалась треть)
    float rf = saturate((g_p.y - rough) / (0.25 * g_p.y));
    float facing = saturate(1.0 + R.z * 4.0);
    float w = edge * len * rf * facing;
    float nv = saturate(dot(N, -V));
    float3 brdf = env_brdf(lerp(0.04, 1.0, metal).xxx, rough, nv);
    brdf *= lerp(float3(1, 1, 1), alb.rgb, metal);
    float3 c = g_color.SampleLevel(g_color_sampler, hit_uv, 0).rgb;
    if (dbg > 1.5) // цвет отражения с весом
        return float4(c * w, 1.0);
    if (dbg > 0.5) // зелёный: попадание, яркость - вес
        return float4(0.0, 0.15 + 0.85 * w, 0.0, 1.0);
    // net479: замещение, а не прибавка - отражение окружения (небо) в кадре уже есть с той же долей Френеля:
    // кадр * (1 - a) + отражение * a; цвет металла - в оттенке
    float f = max(dot(brdf, float3(0.3333, 0.3333, 0.3333)), 1e-4);
    // net483: мокрое - сильнее; net615: усиление - для плёнки (частично мокрое), у лужи (мокрое 1) - без усиления:
    // вода - Френель 0,02-0,04, иначе лужа светлая, как зеркало при ярком свете
    float a = saturate(f * w * g_p.x * (1.0 + wet * (1.0 - wet) * 4.0 * g_p4.x));
    return float4(c * (brdf / f), a);
}
)";

// net604: пирамида Hi-Z для SSR - ближняя z вида (min) по 2x2; мип 0 - из rt_Position (небо 0 и худ < 0,3 - 1e6:
// луч над ними проходит)
constexpr char kHizSource[] = R"(
cbuffer DGHiz
{
    uint4 g_hz; // xy - размер приёмника
};
Texture2D<float>   g_hsrc;
RWTexture2D<float> g_hdst;
[numthreads(8, 8, 1)]
void cs_hiz0(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= g_hz.xy))
        return;
    const float z = g_hsrc.Load(int3(id.xy, 0));
    g_hdst[id.xy] = z < 0.3 ? 1e6 : z;
}
[numthreads(8, 8, 1)]
void cs_hiz_down(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= g_hz.xy))
        return;
    uint w, h;
    g_hsrc.GetDimensions(w, h);
    const int2 lim = int2(w, h) - 1;
    const int2 s = int2(id.xy) * 2;
    float z = min(min(g_hsrc.Load(int3(min(s, lim), 0)), g_hsrc.Load(int3(min(s + int2(1, 0), lim), 0))),
                  min(g_hsrc.Load(int3(min(s + int2(0, 1), lim), 0)), g_hsrc.Load(int3(min(s + int2(1, 1), lim), 0))));
    // нечётный край источника - и третий ряд/столбец (иначе он не попадёт ни в одну клетку)
    if ((w & 1u) && id.x == g_hz.x - 1u)
        z = min(z, min(g_hsrc.Load(int3(min(s + int2(2, 0), lim), 0)), g_hsrc.Load(int3(min(s + int2(2, 1), lim), 0))));
    if ((h & 1u) && id.y == g_hz.y - 1u)
        z = min(z, min(g_hsrc.Load(int3(min(s + int2(0, 2), lim), 0)), g_hsrc.Load(int3(min(s + int2(1, 2), lim), 0))));
    g_hdst[id.xy] = z;
}
)";

struct HizState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IPipelineState> pso0, pso_down;
    RefCntAutoPtr<IShaderResourceBinding> srb0, srb_down;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<ITexture> tex[8]; // уровень - своя текстура
    Uint32 w{}, h{}, levels{};
    // net906: SRB на уровень (как у GD3, net905): одна таблица дескрипторов на все уровни - все спуски писали последний
    RefCntAutoPtr<IShaderResourceBinding> lvl[8];
    ITexture* lvl_src{};
};
HizState g_hiz;

bool hiz_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kHizSource;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    const auto make = [&](const char* entry, RefCntAutoPtr<IPipelineState>& pso, RefCntAutoPtr<IShaderResourceBinding>& srb) {
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IShader> cs;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &cs, &log);
        if (!cs)
        {
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return false;
        }
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = entry;
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.pCS = cs;
        dev->CreateComputePipelineState(pci, &pso);
        if (pso)
            pso->CreateShaderResourceBinding(&srb, true);
        return pso && srb;
    };
    BufferDesc bd;
    bd.Name = "dg hiz constants";
    bd.Size = 16;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_hiz.cb);
    return g_hiz.cb && make("cs_hiz0", g_hiz.pso0, g_hiz.srb0) && make("cs_hiz_down", g_hiz.pso_down, g_hiz.srb_down);
}

// пирамида этого кадра из rt_Position; 0 - нет (SSR - обычным маршем)
Uint32 hiz_build(IRenderDevice* dev, IDeviceContext* ctx, ITexture* position)
{
    if (!g_hiz.tried)
    {
        g_hiz.tried = true;
        g_hiz.ok = hiz_create(dev);
        Msg("%s dg: pass hi-z %s", g_hiz.ok ? "*" : "!", g_hiz.ok ? "ready" : "failed");
    }
    if (!g_hiz.ok)
        return 0;
    const TextureDesc& pd = position->GetDesc();
    if (!g_hiz.tex[0] || g_hiz.w != pd.Width || g_hiz.h != pd.Height)
    {
        for (auto& t : g_hiz.tex)
            t.Release();
        Uint32 levels = 1;
        while (levels < 8 && (std::max(pd.Width, pd.Height) >> levels) >= 8)
            ++levels;
        for (Uint32 i = 0; i < levels; ++i)
        {
            TextureDesc td;
            td.Name = "dg hi-z level";
            td.Type = RESOURCE_DIM_TEX_2D;
            td.Width = std::max(pd.Width >> i, 1u);
            td.Height = std::max(pd.Height >> i, 1u);
            td.MipLevels = 1;
            td.Format = TEX_FORMAT_R32_FLOAT;
            td.Usage = USAGE_DEFAULT;
            td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
            dev->CreateTexture(td, nullptr, &g_hiz.tex[i]);
            if (!g_hiz.tex[i])
            {
                g_hiz.tex[0].Release();
                return 0;
            }
        }
        g_hiz.w = pd.Width, g_hiz.h = pd.Height, g_hiz.levels = levels;
        for (auto& l : g_hiz.lvl)
            l.Release();
        Msg("* dg: hi-z %ux%u, %u levels", pd.Width, pd.Height, levels);
    }
    if (!g_hiz.lvl[0] || g_hiz.lvl_src != position)
    {
        for (Uint32 i = 0; i < g_hiz.levels; ++i)
        {
            g_hiz.lvl[i].Release();
            (i == 0 ? g_hiz.pso0 : g_hiz.pso_down)->CreateShaderResourceBinding(&g_hiz.lvl[i], true);
            if (!g_hiz.lvl[i])
                return 0;
            if (IShaderResourceVariable* v = g_hiz.lvl[i]->GetVariableByName(SHADER_TYPE_COMPUTE, "DGHiz"))
                v->Set(g_hiz.cb);
            if (IShaderResourceVariable* v = g_hiz.lvl[i]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_hsrc"))
                v->Set(i == 0 ? position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) :
                                g_hiz.tex[i - 1]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            if (IShaderResourceVariable* v = g_hiz.lvl[i]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_hdst"))
                v->Set(g_hiz.tex[i]->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
        }
        g_hiz.lvl_src = position;
    }
    const auto run = [&](IPipelineState* pso, Uint32 lvl) {
        const TextureDesc& d = g_hiz.tex[lvl]->GetDesc();
        void* p = nullptr;
        ctx->MapBuffer(g_hiz.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        const Uint32 c[4] = {d.Width, d.Height, lvl, 0};
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_hiz.cb, MAP_WRITE);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(pso);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_hiz.lvl[lvl], RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{(d.Width + 7) / 8, (d.Height + 7) / 8, 1});
        return true;
    };
    if (!run(g_hiz.pso0, 0))
        return 0;
    for (Uint32 i = 1; i < g_hiz.levels; ++i)
        if (!run(g_hiz.pso_down, i))
            return 0;
    for (Uint32 i = 0; i < g_hiz.levels; ++i)
    {
        StateTransitionDesc b{g_hiz.tex[i].RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
            STATE_TRANSITION_FLAG_UPDATE_STATE};
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &b);
    }
    return g_hiz.levels;
}

struct SsrState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    RefCntAutoPtr<IBuffer> cb;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<ITexture> copy;
};
SsrState g_ssr;

struct SsrConstants
{
    float proj[4];
    float screen[4];
    float p[4];
    float p2[4];
    float p4[4]; // net483
    float p3[4];
    float p5[4]; // net1030
};

bool ssr_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kSsrSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_ssr.vs) || !make(SHADER_TYPE_PIXEL, "ps_ssr", g_ssr.ps))
        return false;
    BufferDesc bd;
    bd.Name = "dg ssr constants";
    bd.Size = sizeof(SsrConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_ssr.cb);
    return g_ssr.cb != nullptr;
}

bool ssr_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_ssr.pso && g_ssr.format == format)
        return true;
    g_ssr.pso.Release();
    g_ssr.srb.Release();
    SamplerDesc linear;
    linear.MinFilter = linear.MagFilter = linear.MipFilter = FILTER_TYPE_LINEAR;
    linear.AddressU = linear.AddressV = linear.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "g_color", linear}};
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg ssr";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // net479: смешение по альфе (доле отражения); отладка - альфа 1
    bl.SrcBlend = BLEND_FACTOR_SRC_ALPHA;
    bl.DestBlend = BLEND_FACTOR_INV_SRC_ALPHA;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_ssr.vs;
    pci.pPS = g_ssr.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    dev->CreateGraphicsPipelineState(pci, &g_ssr.pso);
    if (!g_ssr.pso)
        return false;
    g_ssr.pso->CreateShaderResourceBinding(&g_ssr.srb, true);
    if (!g_ssr.srb)
        return false;
    if (IShaderResourceVariable* v = g_ssr.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGSsr"))
        v->Set(g_ssr.cb);
    g_ssr.format = format;
    return true;
}
} // namespace

bool ssr(const SsrInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    if (!g_ssr.tried)
    {
        g_ssr.tried = true;
        g_ssr.ok = ssr_create(dev);
        Msg("%s dg: pass ssr %s", g_ssr.ok ? "*" : "!", g_ssr.ok ? "ready" : "failed");
    }
    if (!g_ssr.ok)
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* normal = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* albedo = in.albedo ? reg->find(in.albedo) : nullptr;
    if (!color || !position || !normal || !albedo)
        return false;
    const TextureDesc& cd = color->GetDesc();
    if (!g_ssr.copy || g_ssr.copy->GetDesc().Width != cd.Width || g_ssr.copy->GetDesc().Height != cd.Height ||
        g_ssr.copy->GetDesc().Format != cd.Format)
    {
        g_ssr.copy.Release();
        TextureDesc td;
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = cd.Width;
        td.Height = cd.Height;
        td.MipLevels = 1;
        td.Usage = USAGE_DEFAULT;
        td.Name = "dg ssr source";
        td.Format = cd.Format;
        td.BindFlags = BIND_SHADER_RESOURCE;
        dev->CreateTexture(td, nullptr, &g_ssr.copy);
        if (!g_ssr.copy)
            return false;
    }
    if (!ssr_pso(dev, cd.Format))
        return false;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_ssr"); // net584
    // net604: пирамида Hi-Z (вычислительный проход до рисования SSR)
    const Uint32 hiz_levels = in.hiz ? hiz_build(dev, ctx, position) : 0;
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        CopyTextureAttribs copy(color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_ssr.copy,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        (::xray::render::dg::state_foreign(), ctx)->CopyTexture(copy);
    }
    {
        void* p = nullptr;
        ctx->MapBuffer(g_ssr.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            SsrConstants c{};
            std::memcpy(c.proj, in.proj, sizeof(c.proj));
            const TextureDesc& pd = position->GetDesc();
            c.screen[0] = float(pd.Width);
            c.screen[1] = float(pd.Height);
            c.screen[2] = 1.f / float(pd.Width);
            c.screen[3] = 1.f / float(pd.Height);
            c.p[0] = in.strength;
            c.p[1] = std::max(in.max_rough, 0.05f);
            c.p[2] = std::max(in.distance, 1.f);
            c.p[3] = std::clamp(in.steps, 4.f, 96.f);
            c.p2[0] = std::max(in.thickness, 0.01f);
            c.p2[1] = float(in.frame & 63);
            c.p2[2] = in.metal;
            c.p2[3] = in.wet;
            c.p3[0] = in.rough0;
            c.p3[1] = in.rough1;
            c.p3[2] = in.debug;
            c.p3[3] = in.gloss;
            c.p4[0] = in.wet_boost;
            c.p4[1] = in.glossy ? 1.f : 0.f; // net603
            c.p4[2] = std::clamp(in.glossy_bias, 0.1f, 1.f);
            c.p4[3] = float(hiz_levels); // net604
            c.p5[0] = std::clamp(in.wet_rough, 0.f, 1.f); // net1030
            c.p5[1] = std::clamp(in.wet_film, 0.f, 2.f); // net1034
            c.p5[2] = c.p5[3] = 0.f;
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_ssr.cb, MAP_WRITE);
        }
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_ssr.pso);
    const auto bind = [](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = g_ssr.srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object);
    };
    bind("g_color", g_ssr.copy->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    // net604: уровни Hi-Z (без пирамиды - любая текстура: шейдер не читает)
    for (Uint32 i = 0; i < 8; ++i)
    {
        char name[16];
        xr_sprintf(name, "g_hiz%u", i);
        ITexture* t = hiz_levels ? g_hiz.tex[std::min(i, hiz_levels - 1)].RawPtr() : position;
        bind(name, t->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    }
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_ssr.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_ssr", frame_census::now_ns() - t0);
    return true;
}

// net630: SSGI - отражённый свет в экранном пространстве (dg_plan 3.2 п.3). В закрытом помещении свет, вошедший через
// проём, не расходился: у X-Ray окружающий - только запечённая видимость неба (внутри ~0) и ровная добавка погоды.
// Здесь: на пиксель - dg_ssgi_rays лучей по косинусу в полусфере нормали (поворот - шум по пикселю и кадру, TAA
// сводит), марш по z вида на dg_ssgi_radius м; попадание - цвет кадра в точке попадания (уже освещённая поверхность:
// солнце, источники, окружающий) - свет, пришедший с этого направления. Итог - альбедо x среднее x сила, прибавкой к
// кадру (сложение) до SSR и прозрачного
namespace
{
constexpr char kSsgiSource[] = R"(
cbuffer DGSsgi
{
    float4 g_proj;   // _11, _22, _31, _32
    float4 g_screen; // ширина, высота, 1/ширина, 1/высота
    float4 g_p;      // x - сила, y - радиус, м, z - лучей, w - шагов
    float4 g_p2;     // x - толщина, м, y - кадр, z - отладка (1 - только GI), w - предел яркости попадания
};
Texture2D g_color;
Texture2D g_pos;
Texture2D g_nrm;
Texture2D g_alb;
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
float3 view_pos(float2 uv, float z)
{
    float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return float3((n.x - g_proj.z) / g_proj.x, (n.y - g_proj.w) / g_proj.y, 1.0) * z;
}
float2 to_uv(float3 q)
{
    float2 n = float2(q.x / q.z * g_proj.x + g_proj.z, q.y / q.z * g_proj.y + g_proj.w);
    return float2(n.x * 0.5 + 0.5, 0.5 - n.y * 0.5);
}
float3 oct_decode(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
float ign(float2 p, float k)
{
    return frac(52.9829189 * frac(dot(p + k, float2(0.06711056, 0.00583715))));
}
// net634: трассировка вынесена - её зовут полный (ps_ssgi) и половинный (ps_ssgi_half) проходы
float3 ssgi_trace(int2 p, float z)
{
    const float3 N = oct_decode(g_nrm.Load(int3(p, 0)).xy);
    const float2 uv0 = (float2(p) + 0.5) * g_screen.zw;
    const float3 P = view_pos(uv0, z) + N * (0.02 + z * 0.002);
    const float3 up = abs(N.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0);
    const float3 T = normalize(cross(up, N));
    const float3 B = cross(N, T);
    const int rays = int(g_p.z);
    const int steps = int(g_p.w);
    const float fr = g_p2.y;
    const float r0 = ign(float2(p), 7.13 * fr);
    const float r1 = ign(float2(p).yx, 3.71 * fr + 11.7);
    float3 sum = 0;
    [loop] for (int r = 0; r < rays; ++r)
    {
        // косинусное распределение: равномерно по диску, подъём sqrt(1 - u)
        const float u = frac(r1 + (r + 0.5) / rays);
        const float a = 6.2831853 * frac(r0 + r * 0.618034);
        const float sr = sqrt(u);
        const float3 D = normalize(T * (sr * cos(a)) + B * (sr * sin(a)) + N * sqrt(max(1.0 - u, 0.0)));
        const float jit = frac(r0 * 1.618 + r * 0.371);
        [loop] for (int s = 0; s < steps; ++s)
        {
            const float f = (s + jit) / steps;
            const float3 X = P + D * (g_p.y * f * f + 0.05);
            if (X.z < 0.1)
                break;
            const float2 uv = to_uv(X);
            if (any(uv < 0.0) || any(uv > 1.0))
                break;
            const int2 q = int2(uv * g_screen.xy);
            const float sz = g_pos.Load(int3(q, 0)).x;
            if (sz < 0.3)
                continue; // небо или худ - дальше
            const float dz = X.z - sz;
            if (dz > 0.02 && dz < g_p2.x)
            {
                const float3 Nh = oct_decode(g_nrm.Load(int3(q, 0)).xy);
                if (dot(Nh, D) < 0.0) // лицевая сторона к лучу - свет пришёл оттуда
                    sum += min(g_color.Load(int3(q, 0)).rgb, g_p2.w);
                break;
            }
        }
    }
    return sum / max(rays, 1);
}
float4 ps_ssgi(VSOut i) : SV_Target
{
    const int2 p = int2(i.pos.xy);
    const float z = g_pos.Load(int3(p, 0)).x;
    if (z < 0.3 || z > 120.0) // небо, худ, даль - мимо
        discard;
    const float3 E = ssgi_trace(p, z) * saturate((120.0 - z) / 50.0); // net637: вдали - плавно на нет (не обрывом)
    const float3 alb = g_alb.Load(int3(p, 0)).rgb;
    if (g_p2.z > 0.5)
        return float4(E * g_p.x, 0.0); // отладка: только отражённый свет (без альбедо), кадр стёрт ниже
    return float4(alb * E * g_p.x, 0.0);
}
// net634: половинное разрешение - пиксель половины берёт один из 4 полных (смена по кадру, TAA сводит);
// выход: rgb - свет, a - z вида этого пикселя (для апскейла), -1 - пусто
float4 ps_ssgi_half(VSOut i) : SV_Target
{
    const uint f = uint(g_p2.y);
    const int2 p = int2(i.pos.xy) * 2 + int2(f & 1, (f >> 1) & 1);
    const float z = g_pos.Load(int3(min(p, int2(g_screen.xy) - 1), 0)).x;
    if (z < 0.3 || z > 120.0)
        return float4(0.0, 0.0, 0.0, -1.0);
    return float4(ssgi_trace(p, z), z);
}
// net634: апскейл - 4 ближних пикселя половины, вес билинейный x близость по z (края не размазываются)
Texture2D g_half;
float4 ps_ssgi_up(VSOut i) : SV_Target
{
    const int2 p = int2(i.pos.xy);
    const float z = g_pos.Load(int3(p, 0)).x;
    if (z < 0.3 || z > 120.0)
        discard;
    float hw, hh;
    g_half.GetDimensions(hw, hh);
    const float2 hc = (float2(p) + 0.5) * 0.5 - 0.5;
    const int2 b = int2(floor(hc));
    const float2 fr = hc - float2(b);
    float3 sum = 0;
    float wsum = 0, best = 1e9;
    float3 nearest = 0;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        const int2 o = int2(k & 1, k >> 1);
        const int2 q = clamp(b + o, int2(0, 0), int2(hw, hh) - 1);
        const float4 s = g_half.Load(int3(q, 0));
        if (s.a < 0.0)
            continue;
        const float dz = abs(s.a - z);
        const float2 bw = lerp(1.0 - fr, fr, float2(o));
        const float w = bw.x * bw.y * exp(-dz / (0.03 * z + 0.02));
        sum += s.rgb * w;
        wsum += w;
        if (dz < best)
        {
            best = dz;
            nearest = s.rgb;
        }
    }
    const float3 E = (wsum > 1e-4 ? sum / wsum : nearest) * saturate((120.0 - z) / 50.0); // net637
    if (g_p2.z > 0.5)
        return float4(E * g_p.x, 0.0);
    return float4(g_alb.Load(int3(p, 0)).rgb * E * g_p.x, 0.0);
}
)";

struct SsgiState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    RefCntAutoPtr<IBuffer> cb;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<ITexture> copy;
    RefCntAutoPtr<IShader> ps_half, ps_up; // net634: половинное разрешение
    RefCntAutoPtr<IPipelineState> pso_half, pso_up;
    RefCntAutoPtr<IShaderResourceBinding> srb_half, srb_up;
    RefCntAutoPtr<ITexture> half;
    bool half_ok{};
};
SsgiState g_ssgi;

struct SsgiConstants
{
    float proj[4];
    float screen[4];
    float p[4];
    float p2[4];
};

constexpr char kGiViewHead[] = R"(
cbuffer DGGiView
{
    float4 g_proj;       // _11, _22, _31, _32
    float4 g_screen;     // ширина, высота, 1/ширина, 1/высота
    float4 g_right;
    float4 g_up;
    float4 g_fwd;
    float4 g_cam;
    float4 g_corner[4];  // xyz - угол куба каскада, w - воксель
    float4 g_p;          // x - каскадов, y - режим
};
Texture2D g_pos;
Texture3D<float4> g_alb; // net1105: альбедо ячеек
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
)";

constexpr char kGiViewTail[] = R"(
// ближайшее попадание: x - t (<0 нет), y - каскад, z - шагов, w - номер кирпича (режим 1)
float4 gi_trace(float3 o, float3 d, float tmax, bool bricks)
{
    float t = 0.0;
    int n = int(g_p.x);
    [loop] for (int i = 0; i < 400; ++i)
    {
        if (t > tmax) break;
        float3 p = o + d * t;
        int c = cascade_of(p);
        if (c < 0)
        {
            // вне каскадов: к ближайшему входу в куб впереди
            float tn = 1e30;
            [loop] for (int k = 0; k < n; ++k)
            {
                float3 lo = g_corner[k].xyz, hi = lo + 512.0 * g_corner[k].w;
                float3 inv = float3(1.0 / (abs(d.x) < 1e-6 ? 1e-6 : d.x), 1.0 / (abs(d.y) < 1e-6 ? 1e-6 : d.y), 1.0 / (abs(d.z) < 1e-6 ? 1e-6 : d.z));
                float3 t0 = (lo - o) * inv, t1 = (hi - o) * inv;
                float tin = max(max(min(t0.x, t1.x), min(t0.y, t1.y)), min(t0.z, t1.z));
                float tout = min(min(max(t0.x, t1.x), max(t0.y, t1.y)), max(t0.z, t1.z));
                if (tout > t && tin <= tout)
                    tn = min(tn, max(tin, t) + 1e-3);
            }
            if (tn > 1e29) break;
            t = tn;
            continue;
        }
        float v = g_corner[c].w;
        float B = 8.0 * v;
        float3 l = (p - g_corner[c].xyz) / v;
        int3 vox = int3(floor(l));
        int3 cell = vox >> 3;
        uint lin = uint(cell.x) + 64u * (uint(cell.y) + 64u * uint(cell.z));
        uint bid = map_at(c, lin);
        bool skip = bid == 0xffffffffu;
        if (bricks && !skip && i > 0)
        {
            // режим 1: рёбра непустых кирпичей (точка входа у ребра - две оси у границы кирпича)
            float3 lp = (p - (g_corner[c].xyz + float3(cell) * B)) / B;
            float3 ed = min(lp, 1.0 - lp);
            if (int(ed.x < 0.035) + int(ed.y < 0.035) + int(ed.z < 0.035) >= 2)
                return float4(t, c, i, lin);
        }
        if (bricks)
            skip = true;   // кирпичи не загораживают друг друга
        if (skip)
        {
            float3 bmin = g_corner[c].xyz + float3(cell) * B;
            float3 e = float3(d.x > 0.0 ? (bmin.x + B - p.x) / d.x : (d.x < 0.0 ? (bmin.x - p.x) / d.x : 1e30),
                              d.y > 0.0 ? (bmin.y + B - p.y) / d.y : (d.y < 0.0 ? (bmin.y - p.y) / d.y : 1e30),
                              d.z > 0.0 ? (bmin.z + B - p.z) / d.z : (d.z < 0.0 ? (bmin.z - p.z) / d.z : 1e30));
            t += max(min(e.x, min(e.y, e.z)), 1e-3 * v) + 1e-3 * v;
            continue;
        }
        float dist = sdf_world(p);
        if (dist < 0.6 * v)
            return float4(t, c, i, lin);
        t += max(dist - 0.87 * v, 0.2 * v);
    }
    return float4(-1.0, 0.0, 400.0, 0.0);
}
float3 hash_col(uint h)
{
    h = h * 747796405u + 2891336453u;
    h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
    h = (h >> 22u) ^ h;
    return float3(float(h & 255u), float((h >> 8u) & 255u), float((h >> 16u) & 255u)) / 255.0 * 0.6 + 0.3;
}
float4 ps_gi_view(VSOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    float2 uv = (float2(px) + 0.5) * g_screen.zw;
    float2 nd = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float3 vd = float3((nd.x - g_proj.z) / g_proj.x, (nd.y - g_proj.w) / g_proj.y, 1.0);
    float3 d = normalize(g_right.xyz * vd.x + g_up.xyz * vd.y + g_fwd.xyz * vd.z);
    int mode = int(g_p.y);
    float sz = g_pos.Load(int3(px, 0)).x;
    float tmax = mode == 4 && sz > 0.3 ? (sz * 1.5 + 5.0) / max(dot(d, g_fwd.xyz), 0.1) : 1500.0;
    float4 h = gi_trace(g_cam.xyz, d, tmax, mode == 1);
    int c = int(h.y);
    float3 tint = c == 0 ? float3(1.0, 0.85, 0.7) : (c == 1 ? float3(0.7, 0.85, 1.0) : (c == 2 ? float3(0.75, 1.0, 0.75) : float3(1.0, 0.8, 1.0)));
    if (mode == 3)
        return float4(float3(h.z / 400.0, 1.0 - h.z / 400.0, 0.2), 0.8);
    if (mode == 4)
    {
        // расстояние SDF в точке поверхности из G-буфера (не зависит от угла луча): зелёный - до 1 вокселя, жёлтый - до 3, красный - дальше
        // (поверхности нет в SDF или смещена), синий - вне каскадов; небо - ничего (оранжевый - SDF нашёл поверхность там, где небо)
        if (sz < 0.3)
            return h.x >= 0.0 ? float4(1.0, 0.6, 0.0, 0.5) : float4(0, 0, 0, 0);
        float3 ps = g_cam.xyz + d * (sz / max(dot(d, g_fwd.xyz), 0.05));
        int cs = cascade_of(ps);
        if (cs < 0)
            return float4(0.0, 0.3, 1.0, 0.35);
        float vs = g_corner[cs].w;
        float s = sdf_world(ps) / vs;
        float3 col = s <= 1.0 ? float3(0.0, 1.0, 0.0) : (s <= 3.0 ? float3(1.0, 0.9, 0.0) : float3(1.0, 0.0, 0.0));
        return float4(col, 0.55);
    }
    if (h.x < 0.0 && mode < 5)
        return float4(0, 0, 0, 0);
    if (mode >= 5)
    {
        // net1105 (G4): кэш в точке поверхности из G-буфера: 5 - излучение (albedo * свет), 6 - снятое альбедо;
        // пурпурный - кирпича нет или ячейка ещё не освещена/не снята
        if (sz < 0.3)
            return float4(0, 0, 0, 0);
        float3 ps = g_cam.xyz + d * (sz / max(dot(d, g_fwd.xyz), 0.05));
        int cs = cascade_of(ps);
        if (cs < 0)
            return float4(0, 0, 0, 0);
        float vs = g_corner[cs].w;
        int3 cl = int3(floor((ps - g_corner[cs].xyz) / (2.0 * vs)));
        int3 bc = cl >> 2;
        uint bid = map_at(cs, uint(bc.x) + 64u * (uint(bc.y) + 64u * uint(bc.z)));
        if (bid == 0xffffffffu)
            return float4(0.5, 0.0, 0.5, 0.35);
        uint3 ab = uint3(bid & 63u, (bid >> 6u) & 63u, bid >> 12u);
        int4 tc = int4(int3(ab * 4u) + (cl & 3), 0);
        float4 r = mode == 5 ? g_rad.Load(tc) : g_alb.Load(tc);
        if (r.a < 0.5)
            return float4(0.5, 0.0, 0.5, 0.5);
        return float4(r.rgb, 0.95);
    }
    if (mode == 1)
        return float4(hash_col(uint(h.w)) * tint, 0.75);
    float3 p = g_cam.xyz + d * h.x;
    float e = g_corner[c].w;
    float3 n = normalize(float3(sdf_world(p + float3(e, 0, 0)) - sdf_world(p - float3(e, 0, 0)),
                                sdf_world(p + float3(0, e, 0)) - sdf_world(p - float3(0, e, 0)),
                                sdf_world(p + float3(0, 0, e)) - sdf_world(p - float3(0, 0, e))) + 1e-5);
    float sh = 0.25 + 0.75 * saturate(dot(n, normalize(float3(0.4, 0.8, 0.3))));
    return float4(sh * tint, 0.85);
}
)";

struct GiViewState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> vs, ps;
    RefCntAutoPtr<IBuffer> cb;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
};
GiViewState g_giv;

bool gi_view_create(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (!g_giv.tried)
    {
        g_giv.tried = true;
        ShaderCreateInfo ci;
        ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        const std::string src = std::string(kGiViewHead) + ::xray::render::dg::gi_sdf_hlsl() + kGiViewTail;
        ci.Source = src.c_str();
        ci.Desc.UseCombinedTextureSamplers = true;
        const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
            ci.Desc.ShaderType = type;
            ci.Desc.Name = entry;
            ci.EntryPoint = entry;
            RefCntAutoPtr<IDataBlob> log;
            dg_create_shader(dev, ci, &out, &log);
            if (!out)
                Msg("! dg: shader '%s' failed: %s", entry, log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return out != nullptr;
        };
        BufferDesc bd;
        bd.Name = "dg gi view constants";
        bd.Size = sizeof(float) * 4 * (6 + 4 + 1);
        bd.Usage = USAGE_DYNAMIC;
        bd.BindFlags = BIND_UNIFORM_BUFFER;
        bd.CPUAccessFlags = CPU_ACCESS_WRITE;
        dev->CreateBuffer(bd, nullptr, &g_giv.cb);
        g_giv.ok = g_giv.cb && make(SHADER_TYPE_VERTEX, "vs_main", g_giv.vs) && make(SHADER_TYPE_PIXEL, "ps_gi_view", g_giv.ps);
        Msg("%s dg: pass gi view %s", g_giv.ok ? "*" : "!", g_giv.ok ? "ready" : "failed");
    }
    if (!g_giv.ok)
        return false;
    if (g_giv.pso && g_giv.format == format)
        return true;
    g_giv.pso.Release();
    g_giv.srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg gi view";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True;
    bl.SrcBlend = BLEND_FACTOR_SRC_ALPHA;
    bl.DestBlend = BLEND_FACTOR_INV_SRC_ALPHA;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_giv.vs;
    pci.pPS = g_giv.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_giv.pso);
    if (!g_giv.pso)
        return false;
    g_giv.pso->CreateShaderResourceBinding(&g_giv.srb, true);
    if (!g_giv.srb)
        return false;
    if (IShaderResourceVariable* v = g_giv.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGGiView"))
        v->Set(g_giv.cb);
    g_giv.format = format;
    return true;
}

// net1106 (GI G5): диффузный свет экранных зондов в кадр
constexpr char kGiApplySource[] = R"(
cbuffer DGGiApply
{
    float4 g_screen;  // ширина, высота, 1/ширина, 1/высота
    float4 g_right;
    float4 g_up;
    float4 g_fwd;
    float4 g_p;       // x - множитель, y - режим, zw - зондов по x, y
};
Texture2D g_pos;
Texture2D g_nrm;
Texture2D g_alb;
Texture2D<float4> g_pe;
Texture2D<float4> g_pg;
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
float3 oct_decode(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
float4 ps_gi_apply(VSOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    float z = g_pos.Load(int3(px, 0)).x;
    if (z < 0.3 || z > 150.0)
        return float4(0, 0, 0, 0);
    float3 Nv = oct_decode(g_nrm.Load(int3(px, 0)).xy);
    float3 N = normalize(g_right.xyz * Nv.x + g_up.xyz * Nv.y + g_fwd.xyz * Nv.z);
    float2 t = (float2(px) + 0.5) / 8.0 - 0.5;
    int2 i0 = int2(floor(t));
    float2 f = t - float2(i0);
    int2 dims = int2(g_p.zw);
    float3 acc = 0.0;
    float ws = 0.0;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        int2 o = int2(k & 1, k >> 1);
        int2 tile = clamp(i0 + o, int2(0, 0), dims - 1);
        float4 pg = g_pg.Load(int3(tile, 0));
        if (pg.w < 0.0) continue;
        float2 b = lerp(1.0 - f, f, float2(o));
        float w = b.x * b.y * pow(saturate(dot(pg.xyz, N)), 4.0) * exp(-8.0 * abs(pg.w - z) / z);
        acc += g_pe.Load(int3(tile, 0)).rgb * w;
        ws += w;
    }
    if (ws < 1e-3)
        return float4(0, 0, 0, 0);
    float3 E = acc / ws * g_p.x;
    int mode = int(g_p.y);
    if (mode == 3)
        return float4(E, 1.0);
    float3 c = g_alb.Load(int3(px, 0)).rgb * E;
    return mode == 2 ? float4(c, 1.0) : float4(c, 0.0);
}
)";

struct GiApplyState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> vs, ps;
    RefCntAutoPtr<IBuffer> cb;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
};
GiApplyState g_gia;

struct GiSpecState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> vs, ps;
    RefCntAutoPtr<IBuffer> cb;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
};
GiSpecState g_gis;

bool gi_apply_create(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (!g_gia.tried)
    {
        g_gia.tried = true;
        ShaderCreateInfo ci;
        ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ci.Source = kGiApplySource;
        ci.Desc.UseCombinedTextureSamplers = true;
        const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
            ci.Desc.ShaderType = type;
            ci.Desc.Name = entry;
            ci.EntryPoint = entry;
            RefCntAutoPtr<IDataBlob> log;
            dg_create_shader(dev, ci, &out, &log);
            if (!out)
                Msg("! dg: shader '%s' failed: %s", entry, log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return out != nullptr;
        };
        BufferDesc bd;
        bd.Name = "dg gi apply constants";
        bd.Size = sizeof(float) * 4 * 5;
        bd.Usage = USAGE_DYNAMIC;
        bd.BindFlags = BIND_UNIFORM_BUFFER;
        bd.CPUAccessFlags = CPU_ACCESS_WRITE;
        dev->CreateBuffer(bd, nullptr, &g_gia.cb);
        g_gia.ok = g_gia.cb && make(SHADER_TYPE_VERTEX, "vs_main", g_gia.vs) && make(SHADER_TYPE_PIXEL, "ps_gi_apply", g_gia.ps);
        Msg("%s dg: pass gi apply %s", g_gia.ok ? "*" : "!", g_gia.ok ? "ready" : "failed");
    }
    if (!g_gia.ok)
        return false;
    if (g_gia.pso && g_gia.format == format)
        return true;
    g_gia.pso.Release();
    g_gia.srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg gi apply";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // прибавка (a = 0) или замена (a = 1)
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_INV_SRC_ALPHA;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_gia.vs;
    pci.pPS = g_gia.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_gia.pso);
    if (!g_gia.pso)
        return false;
    g_gia.pso->CreateShaderResourceBinding(&g_gia.srb, true);
    if (!g_gia.srb)
        return false;
    if (IShaderResourceVariable* v = g_gia.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGGiApply"))
        v->Set(g_gia.cb);
    g_gia.format = format;
    return true;
}

bool ssgi_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kSsgiSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_ssgi.vs) || !make(SHADER_TYPE_PIXEL, "ps_ssgi", g_ssgi.ps))
        return false;
    // net634: половинное - не вышло, считаем полным
    g_ssgi.half_ok = make(SHADER_TYPE_PIXEL, "ps_ssgi_half", g_ssgi.ps_half) && make(SHADER_TYPE_PIXEL, "ps_ssgi_up", g_ssgi.ps_up);
    BufferDesc bd;
    bd.Name = "dg ssgi constants";
    bd.Size = sizeof(SsgiConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_ssgi.cb);
    return g_ssgi.cb != nullptr;
}

bool ssgi_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_ssgi.pso && g_ssgi.format == format)
        return true;
    g_ssgi.pso.Release();
    g_ssgi.srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg ssgi";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // прибавка к кадру
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_ONE;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_ssgi.vs;
    pci.pPS = g_ssgi.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_ssgi.pso);
    if (!g_ssgi.pso)
        return false;
    g_ssgi.pso->CreateShaderResourceBinding(&g_ssgi.srb, true);
    if (!g_ssgi.srb)
        return false;
    if (IShaderResourceVariable* v = g_ssgi.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGSsgi"))
        v->Set(g_ssgi.cb);
    // net634: половинный проход (без смешения, RGBA16F) и апскейл (прибавка, как полный)
    g_ssgi.pso_half.Release();
    g_ssgi.pso_up.Release();
    g_ssgi.srb_half.Release();
    g_ssgi.srb_up.Release();
    if (g_ssgi.half_ok)
    {
        pci.pPS = g_ssgi.ps_up;
        pci.PSODesc.Name = "dg ssgi up";
        dev->CreateGraphicsPipelineState(pci, &g_ssgi.pso_up);
        pci.pPS = g_ssgi.ps_half;
        pci.PSODesc.Name = "dg ssgi half";
        pci.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA16_FLOAT;
        bl.BlendEnable = False;
        dev->CreateGraphicsPipelineState(pci, &g_ssgi.pso_half);
        if (g_ssgi.pso_up)
            g_ssgi.pso_up->CreateShaderResourceBinding(&g_ssgi.srb_up, true);
        if (g_ssgi.pso_half)
            g_ssgi.pso_half->CreateShaderResourceBinding(&g_ssgi.srb_half, true);
        for (IShaderResourceBinding* s : {g_ssgi.srb_up.RawPtr(), g_ssgi.srb_half.RawPtr()})
            if (s)
                if (IShaderResourceVariable* v = s->GetVariableByName(SHADER_TYPE_PIXEL, "DGSsgi"))
                    v->Set(g_ssgi.cb);
        if (!g_ssgi.srb_up || !g_ssgi.srb_half)
        {
            Msg("! dg: ssgi half-res pipelines failed - full res");
            g_ssgi.half_ok = false;
        }
    }
    g_ssgi.format = format;
    return true;
}
} // namespace

bool ssgi(const SsgiInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    if (!g_ssgi.tried)
    {
        g_ssgi.tried = true;
        g_ssgi.ok = ssgi_create(dev);
        Msg("%s dg: pass ssgi %s", g_ssgi.ok ? "*" : "!", g_ssgi.ok ? "ready" : "failed");
    }
    if (!g_ssgi.ok)
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* normal = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* albedo = in.albedo ? reg->find(in.albedo) : nullptr;
    if (!color || !position || !normal || !albedo)
        return false;
    const TextureDesc& cd = color->GetDesc();
    if (!g_ssgi.copy || g_ssgi.copy->GetDesc().Width != cd.Width || g_ssgi.copy->GetDesc().Height != cd.Height ||
        g_ssgi.copy->GetDesc().Format != cd.Format)
    {
        g_ssgi.copy.Release();
        TextureDesc td;
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = cd.Width;
        td.Height = cd.Height;
        td.MipLevels = 1;
        td.Usage = USAGE_DEFAULT;
        td.Name = "dg ssgi source";
        td.Format = cd.Format;
        td.BindFlags = BIND_SHADER_RESOURCE;
        dev->CreateTexture(td, nullptr, &g_ssgi.copy);
        if (!g_ssgi.copy)
            return false;
    }
    if (!ssgi_pso(dev, cd.Format))
        return false;
    // net634: цель половины - RGBA16F (свет, z), по размеру кадра
    const Uint32 hw = (cd.Width + 1) / 2, hh = (cd.Height + 1) / 2;
    bool half = in.half && g_ssgi.half_ok;
    if (half && (!g_ssgi.half || g_ssgi.half->GetDesc().Width != hw || g_ssgi.half->GetDesc().Height != hh))
    {
        g_ssgi.half.Release();
        TextureDesc td;
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = hw;
        td.Height = hh;
        td.MipLevels = 1;
        td.Usage = USAGE_DEFAULT;
        td.Name = "dg ssgi half";
        td.Format = TEX_FORMAT_RGBA16_FLOAT;
        td.BindFlags = BIND_SHADER_RESOURCE | BIND_RENDER_TARGET;
        dev->CreateTexture(td, nullptr, &g_ssgi.half);
        if (!g_ssgi.half)
            half = false;
    }
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_ssgi");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        CopyTextureAttribs copy(color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_ssgi.copy,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        (::xray::render::dg::state_foreign(), ctx)->CopyTexture(copy);
    }
    {
        void* p = nullptr;
        ctx->MapBuffer(g_ssgi.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            SsgiConstants c{};
            std::memcpy(c.proj, in.proj, sizeof(c.proj));
            const TextureDesc& pd = position->GetDesc();
            c.screen[0] = float(pd.Width);
            c.screen[1] = float(pd.Height);
            c.screen[2] = 1.f / float(pd.Width);
            c.screen[3] = 1.f / float(pd.Height);
            c.p[0] = in.strength;
            c.p[1] = std::clamp(in.radius, 0.2f, 20.f);
            c.p[2] = float(std::clamp(in.rays, 1, 32));
            c.p[3] = float(std::clamp(in.steps, 2, 64));
            c.p2[0] = std::max(in.thickness, 0.02f);
            c.p2[1] = float(in.frame & 63);
            c.p2[2] = in.debug;
            c.p2[3] = std::max(in.clamp, 0.1f);
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_ssgi.cb, MAP_WRITE);
        }
    }
    if (half) // net634: проход 1 - половина
    {
        ITextureView* hrtv = g_ssgi.half->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &hrtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->SetViewports(1, nullptr, 0, 0);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_ssgi.pso_half);
        const auto bindh = [](const char* name, IDeviceObject* object) {
            if (IShaderResourceVariable* v = g_ssgi.srb_half->GetVariableByName(SHADER_TYPE_PIXEL, name))
                v->Set(object);
        };
        bindh("g_color", g_ssgi.copy->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        bindh("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        bindh("g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        bindh("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_ssgi.srb_half, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        DrawAttribs dh;
        dh.NumVertices = 3;
        ctx->Draw(dh);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (in.debug > 0.5f) // отладка: только отражённый свет
    {
        const float black[4] = {0.f, 0.f, 0.f, 1.f};
        ctx->ClearRenderTarget(rtv, black, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    ctx->SetViewports(1, nullptr, 0, 0);
    if (half) // net634: проход 2 - апскейл с прибавкой к кадру
    {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_ssgi.pso_up);
        const auto bindu = [](const char* name, IDeviceObject* object) {
            if (IShaderResourceVariable* v = g_ssgi.srb_up->GetVariableByName(SHADER_TYPE_PIXEL, name))
                v->Set(object);
        };
        bindu("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        bindu("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        bindu("g_half", g_ssgi.half->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_ssgi.srb_up, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        DrawAttribs du;
        du.NumVertices = 3;
        ctx->Draw(du);
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
        invalidate_state(ctx);
        if (t0)
            frame_census::add_time("dg", "pass_ssgi", frame_census::now_ns() - t0);
        return true;
    }
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_ssgi.pso);
    const auto bind = [](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = g_ssgi.srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object);
    };
    bind("g_color", g_ssgi.copy->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_ssgi.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_ssgi", frame_census::now_ns() - t0);
    return true;
}

// net632: зонды отражённого света (dg_plan 3.2 п.2, первый вариант без захвата альбедо). Сетку вокруг камеры считает
// CPU (phase_combine: лучи по статике - солнце с тенью и небо в точках попадания, альбедо стен - dg_probe_albedo),
// здесь - только чтение: на пиксель 8 соседних зондов (трилинейно, вес годности и стороны: зонд за спиной нормали
// почти не светит - меньше протечек сквозь стены), свет = солнце x передача + небо x передача + окружающий x
// замкнутость x альбедо; итог - альбедо пикселя x свет x AO x сила, прибавкой к кадру до SSGI
namespace
{
constexpr char kProbeSource[] = R"(
cbuffer DGProbe
{
    float4 g_proj;   // _11, _22, _31, _32
    float4 g_screen; // ширина, высота, 1/ширина, 1/высота
    float4 g_iv0;    // обратный вид, строки: мир = dot(g_ivN, float4(вид, 1))
    float4 g_iv1;
    float4 g_iv2;
    float4 g_grid;   // xyz - центр зонда [0,0,0] (мир), w - 1/шаг
    float4 g_dims;   // x - зондов по x и z, y - по высоте, z - шаг, м, w - AO есть (1/0)
    float4 g_sun;    // rgb - цвет солнца, w - сила
    float4 g_sky;    // rgb - цвет неба (hemi), w - отладка
    float4 g_amb;    // rgb - окружающий, w - альбедо стен
    float4 g_lit;    // net633: x - сила источников
    float4 g_grid1;  // net637: дальний каскад - xyz центр зонда [0,0,0], w - 1/шаг (0 - нет)
    float4 g_dims1;  // net637: x - шаг дальнего, м
};
Texture3D<float4> g_tsun;
Texture3D<float4> g_tla; // net633: свет источников a.rgb
Texture3D<float4> g_tlb; // net633: b.xyz по яркости, w - яркость a
Texture3D<float4> g_tsky;
Texture3D<float2> g_info;
Texture3D<float4> g_ttint; // net685: rgb - оттенок отражённого (альбедо стен / его яркость), w - альбедо стен (0 - нет данных)
Texture3D<float4> g_tvis0; // net690: дальности лучей 0-3
Texture3D<float4> g_tvis1; // лучи 4-7
Texture3D<float4> g_tvis2; // лучи 8-11
Texture3D<float4> g_tvis3; // лучи 12-15
// net689 (E3) / net690: видимость точки из зонда - по дальностям его 16 лучей (спираль, как kPrRays в phase_combine):
// дальность в сторону точки - среднее ближайших лучей (вес cos^8); точка дальше этой стены - зонд её почти не видит.
// Было (net689) - средние по 6 сторонам: в стороне с проёмом среднее уходило за стену, свет протекал вдали
static const float3 k_probe_rays[16] = {
    float3(0.347985, 0.937500, 0.000000), float3(-0.429857, 0.812500, 0.393785),
    float3(0.063487, 0.687500, -0.723404), float3(0.503056, 0.562500, 0.656147),
    float3(-0.885473, 0.437500, -0.156628), float3(0.801498, 0.312500, -0.509848),
    float3(-0.255000, 0.187500, 0.948588), float3(-0.460006, 0.062500, -0.885713),
    float3(0.937485, -0.062500, 0.342368), float3(-0.907952, -0.187500, 0.374790),
    float3(0.402619, -0.312500, -0.860373), float3(0.269122, -0.437500, 0.858002),
    float3(-0.715354, -0.562500, -0.414562), float3(0.709247, -0.687500, -0.155926),
    float3(-0.335278, -0.812500, 0.476899), float3(-0.044720, -0.937500, -0.345100)};
float probe_visibility(int4 t, float3 dir, float dist, float step)
{
    const float4 v[4] = {g_tvis0.Load(t), g_tvis1.Load(t), g_tvis2.Load(t), g_tvis3.Load(t)};
    float ds = 0.0, ws = 0.0;
    [unroll] for (int i = 0; i < 16; ++i)
    {
        const float c = saturate(dot(dir, k_probe_rays[i]));
        const float c2 = c * c, c4 = c2 * c2;
        const float w = c4 * c4 + 1e-4;
        ds += v[i >> 2][i & 3] * w;
        ws += w;
    }
    const float wall = ds / ws;
    if (wall <= 0.0 || dist <= wall)
        return 1.0;
    const float s = 0.15 * step; // мягкость края: доля шага сетки
    const float d = (dist - wall) / s;
    return 1.0 / (1.0 + d * d * d);
}
Texture2D g_pos;
Texture2D g_nrm;
Texture2D g_alb;
Texture2D<float> g_ao;
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
float3 view_pos(float2 uv, float z)
{
    float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return float3((n.x - g_proj.z) / g_proj.x, (n.y - g_proj.w) / g_proj.y, 1.0) * z;
}
float3 oct_decode(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
// net637: один каскад - 8 соседних зондов; y текстуры - со смещением каскада (yo); edge - доля «внутри» сетки
float3 probe_cascade(float3 Pw, float3 Nw, float3 org, float inv_step, float step, int yo, float edge_cells,
                     out float edge, out float closed, out float valid)
{
    const int W = int(g_dims.x), H = int(g_dims.y);
    const float3 g = (Pw + Nw * (0.25 * step) - org) * inv_step; // точка чуть от стены по нормали
    const int3 b = int3(floor(g));
    const float3 f = g - float3(b);
    float3 sum = 0;
    float wsum = 0;
    closed = 0;
    valid = 0;
    [unroll] for (int c = 0; c < 8; ++c)
    {
        const int3 o = int3(c & 1, (c >> 1) & 1, c >> 2);
        const int3 q = b + o;
        if (any(q < 0) || q.x >= W || q.y >= H || q.z >= W)
            continue;
        const int4 t = int4(q.x, q.y + yo, q.z, 0);
        const float2 inf = g_info.Load(t).xy;
        const float3 tw = lerp(1.0 - f, f, float3(o));
        float w = tw.x * tw.y * tw.z;
        // net636: inf.x - вес зонда: -1 в стене (мимо), 0..1 - проявление (0 - ещё не посчитан: в среднем как тёмный)
        if (inf.x < 0.0)
            continue;
        valid += w * inf.x;
        const float3 to = (float3(q) * step + org) - Pw;
        const float side = (dot(to, Nw) * rsqrt(max(dot(to, to), 1e-4)) + 1.0) * 0.5;
        w *= side * side + 0.05;
        if (g_lit.y > 0.5) // net689: видимость точки из зонда; net690: сдвиг от стены 0,1 м (было ¼ шага - 1,5 м у
        {                   // дальнего каскада проходили сквозь тонкие переборки)
            const float3 fromp = (Pw + Nw * 0.1) - (float3(q) * step + org);
            const float dl = length(fromp);
            w *= max(probe_visibility(t, fromp / max(dl, 1e-4), dl, step), 0.002);
        }
        const float4 ts = g_tsun.Load(t);
        const float4 tk = g_tsky.Load(t);
        const float4 la = g_tla.Load(t);
        const float4 lb = g_tlb.Load(t);
        // net685: свет солнца и неба, отражённый стенами, - в цвете их альбедо (выучено с экрана); окружающий - по
        // альбедо стен вокруг зонда. Нет данных (w = 0) - как было: серый и dg_probe_albedo
        const float4 tt = g_ttint.Load(t);
        const float3 tint = tt.w > 0.0 ? tt.rgb : 1.0;
        const float wall = tt.w > 0.0 ? tt.w : g_amb.w;
        const float3 L = (g_sun.rgb * max(ts.x + dot(ts.yzw, Nw), 0.0) + g_sky.rgb * max(tk.x + dot(tk.yzw, Nw), 0.0)) * tint +
                         g_amb.rgb * (wall * inf.y) +
                         la.rgb * (max(1.0 + dot(lb.xyz, Nw) / max(lb.w, 1e-5), 0.0) * g_lit.x); // net633
        sum += L * (w * inf.x);
        closed += inf.y * w * inf.x;
        wsum += w;
    }
    const float3 e = min(g, float3(W - 1, H - 1, W - 1) - g);
    edge = smoothstep(0.0, 1.0, saturate(min(min(e.x, e.y), e.z) / edge_cells)); // net637: к краю - плавно на нет
    if (wsum < 1e-4)
    {
        edge = 0.0;
        return 0;
    }
    closed /= wsum;
    return sum / wsum;
}
float4 ps_probe(VSOut i) : SV_Target
{
    const int2 p = int2(i.pos.xy);
    const float z = g_pos.Load(int3(p, 0)).x;
    if (z < 0.3 || z > 200.0) // небо, худ - мимо
        discard;
    const float3 Nv = oct_decode(g_nrm.Load(int3(p, 0)).xy);
    const float3 Pv = view_pos((float2(p) + 0.5) * g_screen.zw, z);
    const float3 Pw = float3(dot(g_iv0, float4(Pv, 1.0)), dot(g_iv1, float4(Pv, 1.0)), dot(g_iv2, float4(Pv, 1.0)));
    const float3 Nw = normalize(float3(dot(g_iv0.xyz, Nv), dot(g_iv1.xyz, Nv), dot(g_iv2.xyz, Nv)));
    const int W = int(g_dims.x), H = int(g_dims.y);
    if (g_sky.w > 2.5) // отладка 3: точки ближнего каскада (зелёный - годен, красный - в стене, жёлтый - ещё нет)
    {                  // net638: поверх обычного света зондов (раньше вместо - свет зондов в отладке 3 пропадал)
        const float3 g = (Pw - g_grid.xyz) * g_grid.w;
        const float3 r = abs(frac(g + 0.5) - 0.5) * g_dims.z;
        const int3 q = int3(floor(g + 0.5));
        if (length(r) <= 0.12 && all(q >= 0) && q.x < W && q.y < H && q.z < W)
        {
            const float iv = g_info.Load(int4(q, 0)).x; // net636: жёлтый - ещё не посчитан / проявляется
            return float4(iv < 0.0 ? float3(4, 0, 0) : (iv < 0.99 ? float3(4, 4, 0) : float3(0, 4, 0)), 0.0);
        }
    }
    // net637: ближний (края - 4 ячейки, 8 м) поверх дальнего (края - 2 ячейки, 12 м)
    float e0, c0, v0, e1 = 0, c1 = 0, v1 = 0;
    const float3 L0 = probe_cascade(Pw, Nw, g_grid.xyz, g_grid.w, g_dims.z, 0, 4.0, e0, c0, v0);
    float3 L1 = 0;
    if (g_grid1.w > 0.0)
        L1 = probe_cascade(Pw, Nw, g_grid1.xyz, g_grid1.w, g_dims1.x, H, 2.0, e1, c1, v1);
    if (g_sky.w > 1.5 && g_sky.w < 2.5) // отладка 2: r - замкнутость, g - доля годных (ближний), b - вес ближнего / дальнего (0.5 x)
        return float4(lerp(c1, c0, e0), v0, e0 + e1 * 0.5 * (1.0 - e0), 0.0);
    const float wfar = e1 * (1.0 - e0);
    if (e0 + wfar < 1e-4)
        discard;
    const float3 L = (L0 * e0 + L1 * wfar) * g_sun.w;
    if (g_sky.w > 0.5 && g_sky.w < 1.5) // отладка 1: только свет зондов (без альбедо)
        return float4(L, 0.0);
    float ao = 1.0;
    if (g_dims.w > 0.5)
    {
        float aw, ah;
        g_ao.GetDimensions(aw, ah);
        ao = g_ao.Load(int3(int2(float2(p) * float2(aw, ah) * g_screen.zw), 0));
    }
    return float4(g_alb.Load(int3(p, 0)).rgb * L * ao, 0.0);
}
)";

struct ProbeState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    RefCntAutoPtr<IBuffer> cb;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<ITexture> tsun, tsky, tla, tlb, info, dummy_ao; // tla, tlb - net633
    RefCntAutoPtr<ITexture> ttint; // net685: оттенок и альбедо стен вокруг зонда
    RefCntAutoPtr<ITexture> tvis[4]; // net689/690: дальности 16 лучей (видимость)
    unsigned w{}, h{};
};
ProbeState g_probe;

struct ProbeConstants
{
    float proj[4];
    float screen[4];
    float iv[12];
    float grid[4];
    float dims[4];
    float sun[4];
    float sky[4];
    float amb[4];
    float lit[4]; // net633
    float grid1[4]; // net637
    float dims1[4];
};

bool probe_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kProbeSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_probe.vs) || !make(SHADER_TYPE_PIXEL, "ps_probe", g_probe.ps))
        return false;
    BufferDesc bd;
    bd.Name = "dg probe constants";
    bd.Size = sizeof(ProbeConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_probe.cb);
    {
        TextureDesc td; // AO нет - единица
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = td.Height = 1;
        td.MipLevels = 1;
        td.Format = TEX_FORMAT_R32_FLOAT;
        td.Usage = USAGE_IMMUTABLE;
        td.BindFlags = BIND_SHADER_RESOURCE;
        td.Name = "dg probe ao dummy";
        const float one = 1.f;
        TextureSubResData sub{&one, 4, 4};
        TextureData data;
        data.pSubResources = &sub;
        data.NumSubresources = 1;
        dev->CreateTexture(td, &data, &g_probe.dummy_ao);
    }
    return g_probe.cb != nullptr && g_probe.dummy_ao != nullptr;
}

bool probe_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_probe.pso && g_probe.format == format)
        return true;
    g_probe.pso.Release();
    g_probe.srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg probe";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // прибавка к кадру
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_ONE;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_probe.vs;
    pci.pPS = g_probe.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_probe.pso);
    if (!g_probe.pso)
        return false;
    g_probe.pso->CreateShaderResourceBinding(&g_probe.srb, true);
    if (!g_probe.srb)
        return false;
    if (IShaderResourceVariable* v = g_probe.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGProbe"))
        v->Set(g_probe.cb);
    g_probe.format = format;
    return true;
}

bool probe_textures(IRenderDevice* dev, unsigned w, unsigned h)
{
    if (g_probe.tsun && g_probe.w == w && g_probe.h == h)
        return true;
    g_probe.tsun.Release();
    g_probe.tsky.Release();
    g_probe.tla.Release();
    g_probe.tlb.Release();
    g_probe.info.Release();
    g_probe.ttint.Release(); // net685
    for (auto& t : g_probe.tvis) // net689
        t.Release();
    TextureDesc td;
    td.Type = RESOURCE_DIM_TEX_3D;
    td.Width = w;
    td.Height = h; // net637: h - все каскады (h каскада x каскадов)
    td.Depth = w;
    td.MipLevels = 1;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE;
    td.Format = TEX_FORMAT_RGBA32_FLOAT;
    td.Name = "dg probe sun";
    dev->CreateTexture(td, nullptr, &g_probe.tsun);
    td.Name = "dg probe sky";
    dev->CreateTexture(td, nullptr, &g_probe.tsky);
    td.Name = "dg probe lights a";
    dev->CreateTexture(td, nullptr, &g_probe.tla);
    td.Name = "dg probe lights b";
    dev->CreateTexture(td, nullptr, &g_probe.tlb);
    td.Name = "dg probe tint"; // net685
    dev->CreateTexture(td, nullptr, &g_probe.ttint);
    td.Name = "dg probe vis 0"; // net689
    dev->CreateTexture(td, nullptr, &g_probe.tvis[0]);
    td.Name = "dg probe vis 1";
    dev->CreateTexture(td, nullptr, &g_probe.tvis[1]);
    td.Name = "dg probe vis 2";
    dev->CreateTexture(td, nullptr, &g_probe.tvis[2]);
    td.Name = "dg probe vis 3"; // net690
    dev->CreateTexture(td, nullptr, &g_probe.tvis[3]);
    td.Format = TEX_FORMAT_RG32_FLOAT;
    td.Name = "dg probe info";
    dev->CreateTexture(td, nullptr, &g_probe.info);
    g_probe.w = w;
    g_probe.h = h;
    if (!g_probe.tsun || !g_probe.tsky || !g_probe.tla || !g_probe.tlb || !g_probe.info || !g_probe.ttint ||
        !g_probe.tvis[0] || !g_probe.tvis[1] || !g_probe.tvis[2] || !g_probe.tvis[3])
    {
        Msg("! dg: probe grid %ux%ux%u not created", w, h, w);
        g_probe.tsun.Release();
        return false;
    }
    return true;
}
} // namespace

bool probes(const ProbeInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !in.sun || !in.sky || !in.la || !in.lb || !in.info || !in.tint || !in.vis0 || !in.vis1 ||
        !in.vis2 || !in.vis3 || !in.w || !in.h)
        return false;
    if (!g_probe.tried)
    {
        g_probe.tried = true;
        g_probe.ok = probe_create(dev);
        Msg("%s dg: pass probe %s", g_probe.ok ? "*" : "!", g_probe.ok ? "ready" : "failed");
    }
    if (!g_probe.ok)
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* normal = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* albedo = in.albedo ? reg->find(in.albedo) : nullptr;
    ITexture* ao = in.ao ? reg->find(in.ao) : nullptr;
    if (!color || !position || !normal || !albedo)
        return false;
    const unsigned th = in.h * std::max(in.cascades, 1u); // net637: каскады друг над другом
    const bool fresh = !g_probe.tsun || g_probe.w != in.w || g_probe.h != th;
    if (!probe_textures(dev, in.w, th) || !probe_pso(dev, color->GetDesc().Format))
        return false;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_probe");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    if (in.dirty || fresh)
    {
        const Box box{0, in.w, 0, th, 0, in.w};
        const auto upload = [&](ITexture* t, const float* data, unsigned comps) {
            TextureSubResData sub;
            sub.pData = data;
            sub.Stride = Uint64(in.w) * comps * sizeof(float);
            sub.DepthStride = sub.Stride * th;
            (::xray::render::dg::state_foreign(), ctx)->UpdateTexture(t, 0, 0, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        };
        upload(g_probe.tsun, in.sun, 4);
        upload(g_probe.tsky, in.sky, 4);
        upload(g_probe.tla, in.la, 4);
        upload(g_probe.tlb, in.lb, 4);
        upload(g_probe.info, in.info, 2);
        upload(g_probe.ttint, in.tint, 4); // net685
        upload(g_probe.tvis[0], in.vis0, 4); // net689
        upload(g_probe.tvis[1], in.vis1, 4);
        upload(g_probe.tvis[2], in.vis2, 4);
        upload(g_probe.tvis[3], in.vis3, 4); // net690
    }
    {
        void* p = nullptr;
        ctx->MapBuffer(g_probe.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            ProbeConstants c{};
            std::memcpy(c.proj, in.proj, sizeof(c.proj));
            const TextureDesc& pd = position->GetDesc();
            c.screen[0] = float(pd.Width);
            c.screen[1] = float(pd.Height);
            c.screen[2] = 1.f / float(pd.Width);
            c.screen[3] = 1.f / float(pd.Height);
            std::memcpy(c.iv, in.inv_view, sizeof(c.iv));
            const float sp = std::max(in.spacing, 0.1f);
            c.grid[0] = in.origin[0];
            c.grid[1] = in.origin[1];
            c.grid[2] = in.origin[2];
            c.grid[3] = 1.f / sp;
            c.dims[0] = float(in.w);
            c.dims[1] = float(in.h);
            c.dims[2] = sp;
            c.dims[3] = ao ? 1.f : 0.f;
            std::memcpy(c.sun, in.sun_color, sizeof(in.sun_color));
            c.sun[3] = in.strength;
            std::memcpy(c.sky, in.sky_color, sizeof(in.sky_color));
            c.sky[3] = in.debug;
            std::memcpy(c.amb, in.amb_color, sizeof(in.amb_color));
            c.amb[3] = in.wall_albedo;
            c.lit[0] = in.light_strength;
            c.lit[1] = in.vis_on ? 1.f : 0.f; // net689
            if (in.cascades > 1) // net637
            {
                c.grid1[0] = in.origin1[0];
                c.grid1[1] = in.origin1[1];
                c.grid1[2] = in.origin1[2];
                c.grid1[3] = 1.f / std::max(in.spacing1, 0.1f);
                c.dims1[0] = std::max(in.spacing1, 0.1f);
            }
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_probe.cb, MAP_WRITE);
        }
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (in.debug > 0.5f && in.debug < 2.5f) // отладка 1-2: только зонды
    {
        const float black[4] = {0.f, 0.f, 0.f, 1.f};
        ctx->ClearRenderTarget(rtv, black, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_probe.pso);
    const auto bind = [](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = g_probe.srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object);
    };
    bind("g_tsun", g_probe.tsun->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_tsky", g_probe.tsky->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_tla", g_probe.tla->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_tlb", g_probe.tlb->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_info", g_probe.info->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_ttint", g_probe.ttint->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE)); // net685
    bind("g_tvis0", g_probe.tvis[0]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE)); // net689
    bind("g_tvis1", g_probe.tvis[1]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_tvis2", g_probe.tvis[2]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_tvis3", g_probe.tvis[3]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE)); // net690
    bind("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_ao", (ao ? ao : g_probe.dummy_ao.RawPtr())->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_probe.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_probe", frame_census::now_ns() - t0);
    return true;
}

// net686: локальные кубы отражений (окружение E2, dg_plan «Окружение»). Пиксель: ячейка мира -> слот (по модулю
// сетки), бокс слота - параллакс (луч отражения до стены бокса -> направление из центра куба), выборка по мипу
// шероховатости; цвет = солнце x передача + небо x передача + источники; доля - env_brdf x (1 - hemi) (снаружи - небо P3)
namespace
{
constexpr char kRCubeSource[] = R"(
cbuffer DGRCube
{
    float4 g_proj;
    float4 g_screen;
    float4 g_iv0;
    float4 g_iv1;
    float4 g_iv2;
    float4 g_grid;  // x - шаг xz, y - шаг y, z - слотов по x/z, w - по y
    float4 g_sun;   // rgb - цвет солнца, w - сила
    float4 g_sky;   // rgb - цвет неба, w - отладка
    float4 g_p;     // x, y - шероховатость при блеске 0/1, z - множитель блеска, w - сила металла
    float4 g_p2;    // x - мипов
    float4 g_sdir;  // net699: xyz - направление лучей солнца (мир), w - каскадов тени (0 - свет захвата с ЦП)
    float4 g_shadow[16]; // net699: по каскаду строки Fmatrix мир -> (u, v, глубина карты)
};
TextureCubeArray g_rc0;
SamplerState g_rc0_sampler;
TextureCubeArray g_rc1;
TextureCubeArray g_rc2;
TextureCubeArray g_rc3;  // net695: альбедо попадания с ЦП (лучи E2, 16²)
TextureCubeArray g_rcap; // net695: альбедо захвата G-буфера (E4, 64², как в rt_Color)
TextureCubeArray g_rcn;  // net699: нормаль захвата (как rt_Normal: окт. в виде грани, w - hemi и материал)
SamplerState g_rcn_sampler; // точечный (упакованное w не смешивать)
TextureCubeArray g_rcz;  // net699: z в виде грани (0 - промах)
Texture2DArray<float> g_smap;
SamplerComparisonState g_smap_sampler;
StructuredBuffer<float4> g_meta;
Texture2D g_pos;
Texture2D g_nrm;
Texture2D g_alb;
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
float3 view_pos(float2 uv, float z)
{
    float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return float3((n.x - g_proj.z) / g_proj.x, (n.y - g_proj.w) / g_proj.y, 1.0) * z;
}
float3 oct_decode(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
float3 env_brdf(float3 F0, float rough, float nv)
{
    const float4 c0 = float4(-1, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1, 0.0425, 1.04, -0.04);
    float4 r = rough * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    float2 AB = float2(-1.04, 1.04) * a004 + r.zw;
    return F0 * AB.x + AB.y;
}
// net699: видимость солнца по каскадам кадра; -1 - точка вне каскадов (тогда солнце - передача ЦП)
float sun_vis(float3 w)
{
    const uint n = uint(g_sdir.w);
    // каскад 0 к сведению уже затёрт тенями прожекторов (rp_lights пишет слой 0, туман берёт его до них) - с 1
    [loop] for (uint k = 1; k < n; ++k)
    {
        const float3 s = (w.x * g_shadow[k * 4] + w.y * g_shadow[k * 4 + 1] + w.z * g_shadow[k * 4 + 2] + g_shadow[k * 4 + 3]).xyz;
        if (all(s.xy > 0.01) && all(s.xy < 0.99) && s.z > 0.0 && s.z < 1.0)
            return g_smap.SampleCmpLevelZero(g_smap_sampler, float3(s.xy, float(k)), s.z - 0.0015);
    }
    return -1.0;
}
// net699 (E4.3): свет точки захвата - точка и нормаль из куба G-буфера (64²): солнце с тенью каскадов, небо - hemi
// захвата, источники - передача ЦП; промах (z = 0) - 0 (небо даёт P3), вне каскадов - солнце ЦП
float3 cap_light(float3 dir, float slot, float3 center, float3 cpu_sun, float3 local)
{
    const float4 q = float4(dir, slot);
    const float z = g_rcz.SampleLevel(g_rcn_sampler, q, 0).x;
    if (z <= 0.0)
        return 0.0.xxx;
    const float3 a = abs(dir);
    const float3 fd = a.x >= a.y && a.x >= a.z ? float3(sign(dir.x), 0, 0) :
                      (a.y >= a.z ? float3(0, sign(dir.y), 0) : float3(0, 0, sign(dir.z)));
    const float3 up = abs(fd.y) > 0.5 ? float3(0, 0, -fd.y) : float3(0, 1, 0); // как ups[] захвата
    const float3 rt = cross(up, fd); // build_camera_dir: right = up x view
    const float3 P = center + dir * (z / max(dot(dir, fd), 1e-3));
    const float4 n4 = g_rcn.SampleLevel(g_rcn_sampler, q, 0);
    const float3 nv = oct_decode(n4.xy);
    const float3 N = normalize(nv.x * rt + nv.y * up + nv.z * fd);
    const uint packed = uint(n4.w * 65535.0 + 0.5);
    const float hemi = float(packed & 255u) / 255.0;
    const float vis = sun_vis(P + N * 0.08);
    const float3 sun = vis < 0.0 ? cpu_sun * g_sun.rgb : saturate(dot(N, -g_sdir.xyz)) * vis * g_sun.rgb;
    return sun + hemi * g_sky.rgb + local;
}
int pmod(int a, int m)
{
    int r = a % m;
    return r < 0 ? r + m : r;
}
float4 ps_rcube(VSOut i) : SV_Target
{
    const int2 p = int2(i.pos.xy);
    const float z = g_pos.Load(int3(p, 0)).x;
    if (z < 0.3 || z > 120.0)
        discard;
    const float4 nw = g_nrm.Load(int3(p, 0));
    const float4 alb = g_alb.Load(int3(p, 0));
    const uint packed = uint(nw.w * 65535.0 + 0.5);
    const float hemi = float(packed & 255u) / 255.0;
    const float mtl = float((packed >> 8) & 31u) / 31.0 * 1.333333;
    const float metal = saturate(1.0 - abs(mtl * 4.0 - 0.5 - 3.0)) * g_p.w;
    const float rough = clamp(lerp(g_p.x, g_p.y, saturate(alb.w * g_p.z)), 0.04, 1.0);
    const float3 Nv = oct_decode(nw.xy);
    const float3 Pv = view_pos((float2(p) + 0.5) * g_screen.zw, z);
    const float3 Vv = normalize(Pv);
    const float3 Pw = float3(dot(g_iv0, float4(Pv, 1.0)), dot(g_iv1, float4(Pv, 1.0)), dot(g_iv2, float4(Pv, 1.0)));
    const float3 Nw = normalize(float3(dot(g_iv0.xyz, Nv), dot(g_iv1.xyz, Nv), dot(g_iv2.xyz, Nv)));
    const float3 Vw = normalize(float3(dot(g_iv0.xyz, Vv), dot(g_iv1.xyz, Vv), dot(g_iv2.xyz, Vv)));
    const float3 Rw = reflect(Vw, Nw);
    const float3 step3 = float3(g_grid.x, g_grid.y, g_grid.x);
    const float3 Q = Pw + Nw * 0.1;
    const int3 cell = int3(floor(Q / step3));
    const int W = int(g_grid.z), H = int(g_grid.w);
    const int slot = pmod(cell.x, W) + pmod(cell.y, H) * W + pmod(cell.z, W) * W * H;
    const float4 c = g_meta[slot * 3];
    const float3 expect = (float3(cell) + 0.5) * step3;
    const bool ok = c.w > 0.5 && all(abs(c.xyz - expect) < 0.05);
    if (g_sky.w > 1.5 && g_sky.w < 2.5) // отладка 2: слоты - цвет по номеру, красный - не готов (net698: 3 сюда не попадает)
        return float4(ok ? frac(float3(slot * 0.137, slot * 0.311, slot * 0.533)) * 0.5 : float3(0.5, 0, 0), 0.0);
    if (!ok)
        discard;
    const float3 bmin = g_meta[slot * 3 + 1].xyz, bmax = g_meta[slot * 3 + 2].xyz;
    // параллакс: луч отражения до выхода из бокса
    const float3 inv = 1.0 / (abs(Rw) < 1e-4 ? (Rw < 0 ? -1e-4 : 1e-4) : Rw);
    const float3 t0 = (bmin - Pw) * inv, t1 = (bmax - Pw) * inv;
    const float3 tf = max(t0, t1);
    const float t = max(min(min(tf.x, tf.y), tf.z), 0.0);
    const float3 dir = normalize(Pw + Rw * t - c.xyz);
    const float lod = rough * (g_p2.x - 1.0);
    const float4 s0 = g_rc0.SampleLevel(g_rc0_sampler, float4(dir, slot), lod);
    const float4 s1 = g_rc1.SampleLevel(g_rc0_sampler, float4(dir, slot), lod);
    const float4 s2 = g_rc2.SampleLevel(g_rc0_sampler, float4(dir, slot), lod);
    // net695: свет - передачи E2 без альбедо (ЦП, 16²), альбедо - захват G-буфера (E4, 64²; на шероховатом - к ЦП)
    // или лучи ЦП, если куб ещё не захвачен (meta[1].w)
    float3 ralb = g_rc3.SampleLevel(g_rc0_sampler, float4(dir, slot), lod).rgb; // net697: ralb - альбедо отражения, имя alb занято G-буфером
    if (g_meta[slot * 3 + 1].w > 0.5)
    {
        const float3 cap = pow(saturate(g_rcap.SampleLevel(g_rc0_sampler, float4(dir, slot), 0).rgb), 2.2);
        ralb = lerp(cap, ralb, saturate(rough * 1.5));
    }
    if (g_sky.w > 2.5) // net696: отладка 3 - только альбедо отражения (захват E4 или ЦП)
        return float4(ralb, 0.0);
    float3 L = (s0.rgb * g_sun.rgb + s1.rgb * g_sky.rgb + s2.rgb) * ralb * (1.0 - s0.a); // s0.a - доля промаха
    if (g_sdir.w > 0.5 && g_meta[slot * 3 + 1].w > 0.5) // net699: захвачен - свет по точкам захвата
        L = cap_light(dir, float(slot), c.xyz, s0.rgb, s2.rgb) * ralb;
    if (g_sky.w > 0.5) // отладка 1: только отражение кубов (без доли)
        return float4(L, 0.0);
    const float3 F0 = lerp(0.04.xxx, alb.rgb, metal);
    const float nv = saturate(dot(Nw, -Vw));
    const float3 F = env_brdf(F0, rough, nv);
    return float4(L * F * (1.0 - hemi) * g_sun.w, 0.0);
}
)";
struct RCubeState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> vs, ps;
    RefCntAutoPtr<IBuffer> cb, meta;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<ITexture> tex[4]; // net695: + альбедо ЦП
    RefCntAutoPtr<ITexture> cap; // net695: альбедо захвата G-буфера (RGBA8, грань - срез слот * 6 + грань)
    RefCntAutoPtr<ITexture> capn, capz; // net699: нормаль (RGBA16 UNORM) и z (R32F) захвата
    RefCntAutoPtr<ITexture> dummy_smap; // net699: 1x1, пока нет карты солнца
    unsigned slots{}, res{}, mips{};
    std::vector<u16> half;
    std::vector<float> mip_a, mip_b; // net687
};
RCubeState g_rc;
struct RCubeConstants
{
    float proj[4], screen[4], iv[12], grid[4], sun[4], sky[4], p[4], p2[4];
    float sdir[4], shadow[64]; // net699
};

u16 to_half(float f)
{
    u32 x;
    std::memcpy(&x, &f, 4);
    const u32 sign = (x >> 16) & 0x8000u;
    int e = int((x >> 23) & 0xff) - 127 + 15;
    u32 m = x & 0x7fffffu;
    if (e <= 0)
        return u16(sign); // слишком мало - ноль
    if (e >= 31)
        return u16(sign | 0x7bffu); // насыщение
    return u16(sign | (u32(e) << 10) | (m >> 13));
}

bool rcube_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kRCubeSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_rc.vs) || !make(SHADER_TYPE_PIXEL, "ps_rcube", g_rc.ps))
        return false;
    BufferDesc bd;
    bd.Name = "dg rcube constants";
    bd.Size = sizeof(RCubeConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_rc.cb);
    return g_rc.cb != nullptr;
}

bool rcube_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_rc.pso && g_rc.format == format)
        return true;
    g_rc.pso.Release();
    g_rc.srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg rcube";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True;
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_ONE;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_rc.vs;
    pci.pPS = g_rc.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    SamplerDesc linear;
    linear.MinFilter = linear.MagFilter = linear.MipFilter = FILTER_TYPE_LINEAR;
    linear.AddressU = linear.AddressV = linear.AddressW = TEXTURE_ADDRESS_CLAMP;
    SamplerDesc point; // net699
    point.MinFilter = point.MagFilter = point.MipFilter = FILTER_TYPE_POINT;
    point.AddressU = point.AddressV = point.AddressW = TEXTURE_ADDRESS_CLAMP;
    SamplerDesc cmp;
    cmp.MinFilter = cmp.MagFilter = cmp.MipFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp.AddressU = cmp.AddressV = cmp.AddressW = TEXTURE_ADDRESS_CLAMP;
    cmp.ComparisonFunc = COMPARISON_FUNC_LESS_EQUAL;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "g_rc0", linear}, {SHADER_TYPE_PIXEL, "g_rcn", point},
        {SHADER_TYPE_PIXEL, "g_smap", cmp}};
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 3;
    dev->CreateGraphicsPipelineState(pci, &g_rc.pso);
    if (!g_rc.pso)
        return false;
    g_rc.pso->CreateShaderResourceBinding(&g_rc.srb, true);
    if (!g_rc.srb)
        return false;
    if (IShaderResourceVariable* v = g_rc.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGRCube"))
        v->Set(g_rc.cb);
    g_rc.format = format;
    return true;
}

bool rcube_textures(IRenderDevice* dev, unsigned slots, unsigned res)
{
    if (g_rc.tex[0] && g_rc.slots == slots && g_rc.res == res)
        return true;
    for (auto& t : g_rc.tex)
        t.Release();
    g_rc.meta.Release();
    TextureDesc td;
    td.Type = RESOURCE_DIM_TEX_CUBE_ARRAY;
    td.Width = td.Height = res;
    td.ArraySize = slots * 6;
    // net687: мипы считает ЦП при заливке слота (GenerateMips по всему массиву 1152 граней x 3 стоил 6-15 мс GPU на
    // каждый готовый куб, лог 07.10 19:17)
    unsigned mips = 1;
    while ((res >> mips) > 0)
        ++mips;
    td.MipLevels = mips;
    td.Format = TEX_FORMAT_RGBA16_FLOAT;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE;
    static const char* names[4] = {"dg rcube sun", "dg rcube sky", "dg rcube lights", "dg rcube albedo"};
    for (int k = 0; k < 4; ++k)
    {
        td.Name = names[k];
        dev->CreateTexture(td, nullptr, &g_rc.tex[k]);
        if (!g_rc.tex[k])
        {
            Msg("! dg: rcube array %ux%u x %u not created", res, res, slots * 6);
            return false;
        }
    }
    g_rc.mips = g_rc.tex[0]->GetDesc().MipLevels;
    BufferDesc md;
    md.Name = "dg rcube meta";
    md.Size = Uint64(slots) * 3 * 16;
    md.Usage = USAGE_DEFAULT;
    md.BindFlags = BIND_SHADER_RESOURCE;
    md.Mode = BUFFER_MODE_STRUCTURED;
    md.ElementByteStride = 16;
    dev->CreateBuffer(md, nullptr, &g_rc.meta);
    if (!g_rc.meta)
        return false;
    if (!g_rc.dummy_smap) // net699
    {
        TextureDesc sd;
        sd.Name = "dg rcube dummy smap";
        sd.Type = RESOURCE_DIM_TEX_2D_ARRAY;
        sd.Width = sd.Height = 1;
        sd.ArraySize = 1;
        sd.MipLevels = 1;
        sd.Format = TEX_FORMAT_R32_FLOAT;
        sd.Usage = USAGE_DEFAULT;
        sd.BindFlags = BIND_SHADER_RESOURCE;
        dev->CreateTexture(sd, nullptr, &g_rc.dummy_smap);
        if (!g_rc.dummy_smap)
            return false;
    }
    g_rc.slots = slots;
    g_rc.res = res;
    return true;
}
} // namespace

// net699: вид карты солнца - у тумана (ниже в файле)
namespace
{
ITextureView* fog_smap_view(ITexture* smap);
}

// net695: массив альбедо захвата (E4) - родная текстура D3D11 для CopySubresourceRegion из цели захвата
ITexture* rcube_capture_array(unsigned slots, unsigned res, unsigned kind)
{
    IRenderDevice* dev = diligent_device();
    if (!dev)
        return nullptr;
    // net699: kind 0 - альбедо (RGBA8), 1 - нормаль (RGBA16 UNORM, как rt_Normal), 2 - z (R32F, как rt_Position)
    RefCntAutoPtr<ITexture>& tex = kind == 1 ? g_rc.capn : kind == 2 ? g_rc.capz : g_rc.cap;
    if (!tex || tex->GetDesc().ArraySize != slots * 6 || tex->GetDesc().Width != res)
    {
        tex.Release();
        TextureDesc td;
        td.Name = kind == 1 ? "dg rcube capture normal" : kind == 2 ? "dg rcube capture z" : "dg rcube capture albedo";
        td.Type = RESOURCE_DIM_TEX_CUBE_ARRAY;
        td.Width = td.Height = res;
        td.ArraySize = slots * 6;
        td.MipLevels = 1;
        td.Format = kind == 1 ? TEX_FORMAT_RGBA16_UNORM : kind == 2 ? TEX_FORMAT_R32_FLOAT : TEX_FORMAT_RGBA8_UNORM;
        td.Usage = USAGE_DEFAULT;
        td.BindFlags = BIND_SHADER_RESOURCE;
        dev->CreateTexture(td, nullptr, &tex);
        if (!tex)
        {
            Msg("! dg: rcube capture array %u %ux%u x %u not created", kind, res, res, slots * 6);
            return nullptr;
        }
    }
    return exported(tex);
}

// net939 (FP4.1): атласы импосторов (см. dg_passes.h)
namespace
{
RefCntAutoPtr<ITexture> g_fp4_atlas[3];
}
ITexture* fp4_atlas_array(unsigned slices, unsigned res, unsigned kind)
{
    IRenderDevice* dev = diligent_device();
    if (!dev || kind > 2 || !slices || !res)
        return nullptr;
    RefCntAutoPtr<ITexture>& tex = g_fp4_atlas[kind];
    if (!tex || tex->GetDesc().ArraySize != slices || tex->GetDesc().Width != res)
    {
        tex.Release();
        TextureDesc td;
        td.Name = kind == 1 ? "dg fp4 atlas normal" : kind == 2 ? "dg fp4 atlas z" : "dg fp4 atlas albedo";
        td.Type = RESOURCE_DIM_TEX_2D_ARRAY;
        td.Width = td.Height = res;
        td.ArraySize = slices;
        td.MipLevels = 1;
        td.Format = kind == 1 ? TEX_FORMAT_RGBA16_UNORM : kind == 2 ? TEX_FORMAT_R32_FLOAT : TEX_FORMAT_RGBA8_UNORM;
        td.Usage = USAGE_DEFAULT;
        td.BindFlags = BIND_SHADER_RESOURCE;
        dev->CreateTexture(td, nullptr, &tex);
        if (!tex)
        {
            Msg("! dg: fp4 atlas %u %ux%u x %u not created", kind, res, res, slices);
            return nullptr;
        }
    }
    return exported(tex);
}
void fp4_atlas_release()
{
    for (auto& t : g_fp4_atlas)
        t.Release();
}

bool rcubes(const RCubeInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !in.data || !in.meta || !in.slots || !in.res)
        return false;
    if (!g_rc.tried)
    {
        g_rc.tried = true;
        g_rc.ok = rcube_create(dev);
        Msg("%s dg: pass rcube %s", g_rc.ok ? "*" : "!", g_rc.ok ? "ready" : "failed");
    }
    if (!g_rc.ok)
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* normal = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* albedo = in.albedo ? reg->find(in.albedo) : nullptr;
    if (!color || !position || !normal || !albedo)
        return false;
    const bool fresh = !g_rc.tex[0] || g_rc.slots != in.slots || g_rc.res != in.res;
    if (!rcube_textures(dev, in.slots, in.res) || !rcube_pso(dev, color->GetDesc().Format))
        return false;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    // net699: карта солнца кадра (вид - общий с туманом); свет на GPU - только при захвате нормали и z
    ITexture* smap = in.gpu_light && in.smap && in.cascades && g_rc.capn && g_rc.capz ? reg->find(in.smap) : nullptr;
    ITextureView* smap_srv = smap ? fog_smap_view(smap) : nullptr;
    const unsigned cascades = smap_srv ? std::min(in.cascades, 4u) : 0u;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_rcube");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    // заливка слотов: грань - срез массива (слот * 6 + грань), в половинной точности
    const unsigned texels = in.res * in.res;
    if (in.upload_count || fresh)
    {
        g_rc.half.resize(size_t(texels) * 4);
        g_rc.mip_a.resize(size_t(texels) * 4);
        g_rc.mip_b.resize(size_t(texels) * 4);
        for (unsigned u = 0; u < in.upload_count; ++u)
        {
            const unsigned slot = in.upload[u];
            if (slot >= in.slots)
                continue;
            for (unsigned k = 0; k < 4; ++k) // net695: + альбедо ЦП
                for (unsigned f = 0; f < 6; ++f)
                {
                    const float* src = in.data + ((size_t(slot) * 4 + k) * 6 + f) * texels * 4;
                    std::memcpy(g_rc.mip_a.data(), src, size_t(texels) * 4 * sizeof(float));
                    unsigned sz = in.res;
                    for (unsigned m = 0; m < g_rc.mips && sz; ++m)
                    {
                        if (m) // 2 x 2 -> 1 (грань отдельно - швы граней на мутном не видны)
                        {
                            const unsigned ps = sz * 2;
                            for (unsigned y = 0; y < sz; ++y)
                                for (unsigned x = 0; x < sz; ++x)
                                    for (unsigned ch = 0; ch < 4; ++ch)
                                    {
                                        const float* a = g_rc.mip_a.data();
                                        g_rc.mip_b[(y * sz + x) * 4 + ch] = 0.25f *
                                            (a[((2 * y) * ps + 2 * x) * 4 + ch] + a[((2 * y) * ps + 2 * x + 1) * 4 + ch] +
                                                a[((2 * y + 1) * ps + 2 * x) * 4 + ch] + a[((2 * y + 1) * ps + 2 * x + 1) * 4 + ch]);
                                    }
                            std::swap(g_rc.mip_a, g_rc.mip_b);
                        }
                        for (unsigned q = 0; q < sz * sz * 4; ++q)
                            g_rc.half[q] = to_half(g_rc.mip_a[q]);
                        const Box box{0, sz, 0, sz, 0, 1};
                        TextureSubResData sub;
                        sub.pData = g_rc.half.data();
                        sub.Stride = Uint64(sz) * 4 * sizeof(u16);
                        (::xray::render::dg::state_foreign(), ctx)->UpdateTexture(g_rc.tex[k], m, slot * 6 + f, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        sz >>= 1;
                    }
                }
        }
    }
    // net696: мета каждый кадр (9 КБ): флаг захвата E4 и dg_rcube_capture меняются без заливки слотов
    (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g_rc.meta, 0, Uint64(in.slots) * 3 * 16, in.meta, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_rc.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        RCubeConstants c{};
        std::memcpy(c.proj, in.proj, sizeof(c.proj));
        const TextureDesc& pd = position->GetDesc();
        c.screen[0] = float(pd.Width);
        c.screen[1] = float(pd.Height);
        c.screen[2] = 1.f / float(pd.Width);
        c.screen[3] = 1.f / float(pd.Height);
        std::memcpy(c.iv, in.inv_view, sizeof(c.iv));
        std::memcpy(c.grid, in.grid, sizeof(c.grid));
        std::memcpy(c.sun, in.sun_color, sizeof(in.sun_color));
        c.sun[3] = in.strength;
        std::memcpy(c.sky, in.sky_color, sizeof(in.sky_color));
        c.sky[3] = in.debug;
        c.p[0] = in.rough0;
        c.p[1] = in.rough1;
        c.p[2] = in.gloss;
        c.p[3] = in.metal;
        c.p2[0] = float(g_rc.mips);
        std::memcpy(c.sdir, in.sun_dir, sizeof(in.sun_dir)); // net699
        c.sdir[3] = float(cascades);
        std::memcpy(c.shadow, in.shadow, sizeof(c.shadow));
        std::memcpy(p, &c, sizeof(c));
        ctx->UnmapBuffer(g_rc.cb, MAP_WRITE);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (in.debug > 0.5f)
    {
        const float black[4] = {0.f, 0.f, 0.f, 1.f};
        ctx->ClearRenderTarget(rtv, black, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_rc.pso);
    const auto bind = [](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = g_rc.srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object);
    };
    bind("g_rc0", g_rc.tex[0]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_rc1", g_rc.tex[1]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_rc2", g_rc.tex[2]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_rc3", g_rc.tex[3]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE)); // net695
    bind("g_rcap", (g_rc.cap ? g_rc.cap : g_rc.tex[3])->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_rcn", (g_rc.capn ? g_rc.capn : g_rc.tex[3])->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE)); // net699
    bind("g_rcz", (g_rc.capz ? g_rc.capz : g_rc.tex[3])->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_smap", smap_srv ? smap_srv : g_rc.dummy_smap->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_meta", g_rc.meta->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    bind("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_rc.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_rcube", frame_census::now_ns() - t0);
    return true;
}

// net685: альбедо с экрана для зондов (окружение E1). Точки - по хешу метки кадра (тот же хеш на ЦП восстанавливает
// пиксель), в буфер float4(альбедо rgb, z вида), копия в кольцо из 6 буферов чтения, читается через 4 кадра (Map не ждёт
// GPU). ЦП лучом от камеры находит треугольник статики в этой точке и копит его альбедо
namespace
{
constexpr char kAlbGatherSource[] = R"(
cbuffer DGAlbGather
{
    uint4 g_p; // x - точек, y - метка, z - ширина, w - высота
};
Texture2D<float4> g_alb;
Texture2D<float4> g_pos;
RWStructuredBuffer<float4> g_out;
uint hash_u(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
[numthreads(64, 1, 1)]
void cs_gather(uint3 id : SV_DispatchThreadID)
{
    const uint i = id.x;
    if (i >= g_p.x)
        return;
    const uint s = g_p.y * 0x9E3779B9u;
    const uint px = hash_u(i * 2u + s) % g_p.z;
    const uint py = hash_u(i * 2u + 1u + s) % g_p.w;
    g_out[i] = float4(g_alb.Load(int3(px, py, 0)).rgb, g_pos.Load(int3(px, py, 0)).x);
}
)";
constexpr unsigned kAgMax = 2048, kAgRing = 6, kAgDelay = 4;
struct AlbGatherState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs;
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IBuffer> cb, out, rb[kAgRing];
    unsigned tag[kAgRing]{}, n[kAgRing]{}, w[kAgRing]{}, h[kAgRing]{}, age[kAgRing]{};
    std::vector<float> cpu;
};
AlbGatherState g_ag;

bool alb_gather_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kAlbGatherSource;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.Name = "cs_alb_gather";
    ci.EntryPoint = "cs_gather";
    RefCntAutoPtr<IDataBlob> log;
    dg_create_shader(dev, ci, &g_ag.cs, &log);
    if (!g_ag.cs)
    {
        Msg("! dg: shader 'cs_alb_gather' failed: %s",
            log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg albedo gather";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.pCS = g_ag.cs;
    dev->CreateComputePipelineState(pci, &g_ag.pso);
    if (!g_ag.pso)
        return false;
    g_ag.pso->CreateShaderResourceBinding(&g_ag.srb, true);
    BufferDesc bd;
    bd.Name = "dg albedo gather constants";
    bd.Size = 16;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_ag.cb);
    BufferDesc od;
    od.Name = "dg albedo gather out";
    od.Size = kAgMax * 16;
    od.Usage = USAGE_DEFAULT;
    od.BindFlags = BIND_UNORDERED_ACCESS;
    od.Mode = BUFFER_MODE_STRUCTURED;
    od.ElementByteStride = 16;
    dev->CreateBuffer(od, nullptr, &g_ag.out);
    for (auto& rb : g_ag.rb)
    {
        BufferDesc rd;
        rd.Name = "dg albedo gather readback";
        rd.Size = kAgMax * 16;
        rd.Usage = USAGE_STAGING;
        rd.CPUAccessFlags = CPU_ACCESS_READ;
        dev->CreateBuffer(rd, nullptr, &rb);
        if (!rb)
            return false;
    }
    if (!g_ag.srb || !g_ag.cb || !g_ag.out)
        return false;
    if (IShaderResourceVariable* v = g_ag.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGAlbGather"))
        v->Set(g_ag.cb);
    g_ag.cpu.resize(kAgMax * 4);
    return true;
}
} // namespace

bool albedo_gather(const AlbedoGatherInputs& in, const float*& out, unsigned& n, unsigned& tag_out, unsigned& out_w,
    unsigned& out_h)
{
    out = nullptr;
    n = tag_out = out_w = out_h = 0;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !in.albedo || !in.position)
        return false;
    if (!g_ag.tried)
    {
        g_ag.tried = true;
        g_ag.ok = alb_gather_create(dev);
        Msg("%s dg: pass albedo gather %s", g_ag.ok ? "*" : "!", g_ag.ok ? "ready" : "failed");
    }
    if (!g_ag.ok)
        return false;
    ITexture* alb = reg->find(in.albedo);
    ITexture* pos = reg->find(in.position);
    if (!alb || !pos)
        return false;
    // готовое: старейший буфер, которому не меньше kAgDelay кадров
    int ready = -1;
    for (unsigned k = 0; k < kAgRing; ++k)
        if (g_ag.tag[k] && ++g_ag.age[k] >= kAgDelay && (ready < 0 || g_ag.age[k] > g_ag.age[ready]))
            ready = int(k);
    if (ready >= 0)
    {
        void* p = nullptr;
        ctx->MapBuffer(g_ag.rb[ready], MAP_READ, MAP_FLAG_NONE, p);
        if (p)
        {
            std::memcpy(g_ag.cpu.data(), p, size_t(g_ag.n[ready]) * 16);
            ctx->UnmapBuffer(g_ag.rb[ready], MAP_READ);
            out = g_ag.cpu.data();
            n = g_ag.n[ready];
            tag_out = g_ag.tag[ready];
            out_w = g_ag.w[ready];
            out_h = g_ag.h[ready];
        }
        g_ag.tag[ready] = 0;
    }
    int slot = -1;
    for (unsigned k = 0; k < kAgRing && slot < 0; ++k)
        if (!g_ag.tag[k])
            slot = int(k);
    const unsigned count = std::clamp(in.count, 1u, kAgMax);
    if (slot < 0 || !in.tag)
        return true;
    const TextureDesc& pd = pos->GetDesc();
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_albedo_gather");
    invalidate_state(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_ag.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        const u32 c[4] = {count, in.tag, u32(pd.Width), u32(pd.Height)};
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_ag.cb, MAP_WRITE);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_ag.pso);
    const auto set = [](const char* name, IDeviceObject* o) {
        if (IShaderResourceVariable* v = g_ag.srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            v->Set(o);
    };
    set("g_alb", alb->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_pos", pos->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_out", g_ag.out->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_ag.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(count + 63) / 64, 1, 1});
    (::xray::render::dg::state_foreign(), ctx)->CopyBuffer(g_ag.out, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_ag.rb[slot], 0, count * 16,
        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    invalidate_state(ctx);
    g_ag.tag[slot] = in.tag;
    g_ag.n[slot] = count;
    g_ag.w[slot] = pd.Width;
    g_ag.h[slot] = pd.Height;
    g_ag.age[slot] = 0;
    if (t0)
        frame_census::add_time("dg", "pass_albedo_gather", frame_census::now_ns() - t0);
    return true;
}

// net644: искры в луче - пылинки и капли тумана, видимые только в конусе фонаря или у лампы (как на видео «туман в
// свете фонарика»). Без системы частиц: процедурное поле в мире - решётка ячеек dg_motes_cell м, в доле ячеек
// (dg_motes_density) - пылинка в случайной точке ячейки; поле сносит ветром и слегка колышет. На пиксель: для
// каждого источника кадра (список тумана, net515) - отрезок луча взгляда внутри сферы источника (до сцены и не
// дальше dg_motes_dist), обход ячеек по лучу (3D DDA, до 64); пылинка рядом с лучом - точка (не меньше ~0,7
// пикселя, энергия сохраняется) x свет источника в ней (затухание, конус) x фаза Хеньи-Гринстейна (ярко против
// света) x мерцание. Прибавкой к кадру после TAA (TAA стёр бы редкие подвижные точки); светлее вокруг - слабее
namespace
{
// net869: волновые помощники атомиков (net873: выше - их берут и пылинки)
#define DG_WAVE_HLSL R"(
#if defined(DG_WAVE) && DG_WAVE
// b[i] += 1 для каждого потока; возвращает место потока (прежнее значение + номер среди потоков волны).
// net870: без цикла по значениям индекса (net869: мерцание травы на D3D12 - счёт по областям расходился с записью).
// i одинаков на волне - одна операция на волну; разный - обычный атомик на поток
uint dg_add(RWStructuredBuffer<uint> b, uint i)
{
    uint r = 0;
    if (WaveActiveAllEqual(i))
    {
        const uint cnt = WaveActiveCountBits(true);
        const uint rank = WavePrefixCountBits(true);
        uint base = 0;
        if (WaveIsFirstLane())
            InterlockedAdd(b[i], cnt, base);
        r = WaveReadLaneFirst(base) + rank;
    }
    else
        InterlockedAdd(b[i], 1u, r);
    return r;
}
// i - один на волну (постоянный)
void dg_count(RWStructuredBuffer<uint> b, uint i)
{
    const uint cnt = WaveActiveCountBits(true);
    if (WaveIsFirstLane())
        InterlockedAdd(b[i], cnt);
}
void dg_min(RWStructuredBuffer<uint> b, uint i, uint v)
{
    const uint m = WaveActiveMin(v);
    if (WaveIsFirstLane())
        InterlockedMin(b[i], m);
}
void dg_max(RWStructuredBuffer<uint> b, uint i, uint v)
{
    const uint m = WaveActiveMax(v);
    if (WaveIsFirstLane())
        InterlockedMax(b[i], m);
}
#else
uint dg_add(RWStructuredBuffer<uint> b, uint i)
{
    uint r;
    InterlockedAdd(b[i], 1u, r);
    return r;
}
void dg_count(RWStructuredBuffer<uint> b, uint i) { InterlockedAdd(b[i], 1u); }
void dg_min(RWStructuredBuffer<uint> b, uint i, uint v) { InterlockedMin(b[i], v); }
void dg_max(RWStructuredBuffer<uint> b, uint i, uint v) { InterlockedMax(b[i], v); }
#endif
)"

constexpr char kMotesSource[] = R"(
cbuffer DGMotes
{
    float4 g_proj;   // _11, _22 (без дрожания), zw - 0
    float4 g_screen; // ширина, высота, 1/ширина, 1/высота (цель)
    float4 g_iv0;    // вид -> мир, строки (xyz - поворот, w - сдвиг)
    float4 g_iv1;
    float4 g_iv2;
    float4 g_cam;    // xyz - камера (мир), w - время, с
    float4 g_p;      // x - сила (с контрастом), y - ячейка, м, z - доля ячеек с пылинкой, w - дальность, м
    float4 g_p2;     // x - радиус пылинки, м, y - мерцание 0..1, z - анизотропия g, w - источников
    float4 g_wind;   // xyz - снос поля (м, ветер x время), w - колыхание (доля ячейки)
    float4 g_lights[24]; // по источнику 3 строки: позиция и дальность, направление и cos конуса (-2 точечный), цвет
    float4 g_in;     // net646: карта «под крышей» (net523) - xyz угол (мир), w - 1/размер по xz
    float4 g_in2;    // net646: x - 1/высота карты, y - карта есть, z - туманность снаружи (0..1), w - предел яркости пылинки
    float4 g_sun_d;  // net719: xyz - направление лучей солнца, w - дальность пылинок солнца, м
    float4 g_sun_c;  // net719: rgb - цвет солнца, w - вкл
    float4 g_fogp;   // net719: x - near сетки тумана, y - 1/ln(far/near), z - сила пылинок солнца
};
Texture2D g_pos;
Texture3D<float4> g_plight; // net719: свет частиц сетки тумана (a - видимость солнца)
SamplerState g_plight_sampler;
Texture3D<float> g_inmap; // net646: доля «под крышей»
SamplerState g_inmap_sampler;
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
float4 hash4(int3 c)
{
    uint3 v = uint3(c + 4096);
    uint h = v.x * 73856093u ^ v.y * 19349663u ^ v.z * 83492791u;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    const uint a = h, b = h * 1664525u + 1013904223u, c2 = b * 1664525u + 1013904223u, d = c2 * 1664525u + 1013904223u;
    return float4(a & 0xffffu, b & 0xffffu, c2 & 0xffffu, d & 0xffffu) / 65535.0;
}
// net719: видимость солнца в точке мира - альфа света частиц сетки тумана (g_plight.a = sun_vis, net718)
float sun_vis_at(float3 q)
{
    const float3 rel = q - g_cam.xyz;
    const float vz = dot(float3(g_iv0.z, g_iv1.z, g_iv2.z), rel);
    if (vz < g_fogp.x)
        return 0.0;
    const float vx = dot(float3(g_iv0.x, g_iv1.x, g_iv2.x), rel);
    const float vy = dot(float3(g_iv0.y, g_iv1.y, g_iv2.y), rel);
    const float2 uv = float2(vx / vz * g_proj.x * 0.5 + 0.5, 0.5 - vy / vz * g_proj.y * 0.5);
    const float fw = log(vz / g_fogp.x) * g_fogp.y - 0.5 / 64.0;
    if (any(uv < 0.0) || any(uv > 1.0) || fw > 1.0)
        return 0.0;
    return g_plight.SampleLevel(g_plight_sampler, float3(uv, clamp(fw, 0.5 / 64.0, 1.0 - 0.5 / 64.0)), 0).a;
}
// доля «где пылинки» в ячейке: в помещении (карта «под крышей») и в тумане
float mote_local(int3 cell, float4 h)
{
    float local = g_in2.z;
    if (g_in2.y > 0.5 && h.x < g_p.z)
    {
        const float3 cw = (float3(cell) + 0.5) * g_p.y + g_wind.xyz;
        const float3 iuvw = float3((cw.x - g_in.x) * g_in.w, (cw.y - g_in.y) * g_in2.x, (cw.z - g_in.z) * g_in.w);
        if (all(iuvw > 0.0) && all(iuvw < 1.0))
            local = max(local, g_inmap.SampleLevel(g_inmap_sampler, iuvw, 0));
    }
    return local;
}
// обход ячеек поля по лучу на [t0, t1] (3D DDA, до 64): li >= 0 - источник кадра, li < 0 - солнце (net719)
float3 march(float3 cam, float3 D, float t0, float t1, float tlim, int li, float pix)
{
    const float s = g_p.y;
    const float gg = g_p2.z;
    float4 l0 = 0, l1 = float4(0, 0, 0, -2), l2 = 0;
    if (li >= 0)
    {
        l0 = g_lights[li * 3];
        l1 = g_lights[li * 3 + 1];
        l2 = g_lights[li * 3 + 2];
    }
    float3 sum = 0;
    const float3 org = cam - g_wind.xyz;
    float3 pc = (org + D * t0) / s;
    int3 cell = int3(floor(pc));
    const int3 st = int3(D.x > 0.0 ? 1 : -1, D.y > 0.0 ? 1 : -1, D.z > 0.0 ? 1 : -1);
    const float3 ad = max(abs(D), 1e-5);
    const float3 tdel = s / ad;
    float3 tmax = t0 + (float3(cell) + float3(st > 0) - pc) * s / (D + (D >= 0.0 ? 1e-7 : -1e-7));
    [loop] for (int k = 0; k < 64; ++k)
    {
        const float4 h = hash4(cell);
        if (h.x < g_p.z * mote_local(cell, h))
        {
            const float3 wob = sin(g_cam.w * (0.7 + h.yzw * 1.3) + h.wzy * 37.0) * g_wind.w;
            const float3 q = (float3(cell) + 0.15 + 0.7 * h.yzw + wob) * s + g_wind.xyz;
            const float3 v = q - cam;
            const float tq = dot(v, D);
            if (tq > 0.2 && tq < tlim)
            {
                const float d = length(v - D * tq);
                const float r = max(g_p2.x, pix * tq * 1.0);
                if (d < r)
                {
                    float w = 1.0 - d / r;
                    w *= w * (g_p2.x / r) * (g_p2.x / r);
                    float att;
                    float3 Lh, col;
                    if (li >= 0)
                    {
                        const float3 L = q - l0.xyz;
                        const float ld2 = dot(L, L);
                        att = saturate(1.0 - ld2 / (l0.w * l0.w));
                        Lh = L * rsqrt(max(ld2, 1e-6));
                        if (l1.w > -1.5)
                            att *= saturate((dot(Lh, l1.xyz) - l1.w) / max(1.0 - l1.w, 0.02) * 4.0);
                        att *= att;
                        col = l2.rgb;
                    }
                    else
                    {
                        att = sun_vis_at(q); // солнце: только в луче (тень каскадов)
                        Lh = g_sun_d.xyz;
                        col = g_sun_c.rgb;
                    }
                    if (att > 0.0)
                    {
                        const float cs = dot(Lh, -D);
                        const float hg = (1.0 - gg * gg) / pow(max(1.0 + gg * gg - 2.0 * gg * cs, 1e-4), 1.5);
                        const float tw = 1.0 - g_p2.y + g_p2.y * (0.5 + 0.5 * sin(g_cam.w * (2.0 + 7.0 * h.y) + h.z * 60.0));
                        const float3 add = col * (att * hg * tw * w);
                        sum += add * min(1.0, g_in2.w / max(dot(add, float3(0.3, 0.59, 0.11)), 1e-4));
                    }
                }
            }
        }
        if (tmax.x < tmax.y && tmax.x < tmax.z)
        {
            if (tmax.x > t1) break;
            cell.x += st.x; tmax.x += tdel.x;
        }
        else if (tmax.y < tmax.z)
        {
            if (tmax.y > t1) break;
            cell.y += st.y; tmax.y += tdel.y;
        }
        else
        {
            if (tmax.z > t1) break;
            cell.z += st.z; tmax.z += tdel.z;
        }
    }
    return sum;
}
float4 ps_motes(VSOut i) : SV_Target
{
    const float2 uv = i.pos.xy * g_screen.zw;
    float pw, ph;
    g_pos.GetDimensions(pw, ph);
    const float z = g_pos.Load(int3(int2(uv * float2(pw, ph)), 0)).x;
    if (z > 1e-4 && z < 0.3)
        discard; // худ
    const float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 vv = float3(n.x / g_proj.x, n.y / g_proj.y, 1.0);
    const float3 D = normalize(float3(dot(g_iv0.xyz, vv), dot(g_iv1.xyz, vv), dot(g_iv2.xyz, vv)));
    const float tscene = z > 1e-4 ? z * length(vv) - 0.05 : 1e6;
    const float tlim = min(tscene, g_p.w);
    const float3 cam = g_cam.xyz;
    const float pix = 1.0 / (g_proj.y * g_screen.y * 0.5); // угол пикселя, рад
    float3 sum = 0;
    const int nl = int(g_p2.w);
    [loop] for (int li = 0; li < nl; ++li)
    {
        const float4 l0 = g_lights[li * 3];
        // отрезок луча в сфере источника
        const float3 oc = cam - l0.xyz;
        const float b = dot(oc, D), c = dot(oc, oc) - l0.w * l0.w;
        const float disc = b * b - c;
        if (disc <= 0.0)
            continue;
        const float sq = sqrt(disc);
        const float t0 = max(-b - sq, 0.2), t1 = min(-b + sq, tlim);
        if (t1 <= t0)
            continue;
        sum += march(cam, D, t0, t1, tlim, li, pix);
    }
    sum *= g_p.x;
    // net719: пылинки в лучах солнца - в помещении (и в тумане), только где солнце видно (тень каскадов); своя сила
    // (без ослабления окружением - луч в тёмном зале), своя дальность
    if (g_sun_c.w > 0.5)
    {
        const float ts = min(tlim, g_sun_d.w);
        if (ts > 0.2)
            sum += march(cam, D, 0.2, ts, ts, -1, pix) * g_fogp.z;
    }
    return float4(sum, 0.0);
}
)" DG_WAVE_HLSL R"(
// net873: пылинки отпечатками - ячейки поля один раз на кадр (а не марш по лучу в каждом пикселе для каждого источника:
// до 8 x 64 шагов на пиксель полного кадра, 3-6 мс). Список видимых освещённых пылинок (cs_motes_gen), косвенный вызов,
// квадрат на пылинку, вес в пикселе - как у марша (расстояние от луча пикселя до точки, радиус по пикселю)
cbuffer DGMotesGen
{
    float4 g_gen;  // xyz - первая ячейка коробки (в осях поля, со сносом ветром), w - ячеек по стороне
    float4 g_gen2; // x - предел списка (пылинок), y - net894: наименьшая яркость пылинки (тусклее - не рисуется)
};
RWStructuredBuffer<uint>   g_mcount;  // [0] - число пылинок
RWStructuredBuffer<float4> g_mlist_w; // по пылинке 2: xyz - точка, w - радиус (м); rgb - свет (вес 1)
RWByteAddressBuffer        g_margs;   // вызов: 6 вершин, пылинок, 0, 0
StructuredBuffer<float4>   g_mlist;

// свет пылинки q (луч с камеры D, дальность tq) - как в march: источники (до dg_motes_dist) и солнце (до
// dg_motes_sun_dist), предел яркости на источник; марш шёл не дальше 64 ячеек от входа в шар источника (солнце - от
// 0,2 м) - так же и здесь, вид прежний
float3 mote_light(float3 q, float3 D, float tq, float4 h)
{
    const float gg = g_p2.z;
    const float tw = 1.0 - g_p2.y + g_p2.y * (0.5 + 0.5 * sin(g_cam.w * (2.0 + 7.0 * h.y) + h.z * 60.0));
    const float reach = 64.0 * g_p.y / max(abs(D.x) + abs(D.y) + abs(D.z), 1e-3);
    float3 sum = 0;
    const int nl = int(g_p2.w);
    [loop] for (int li = 0; li < nl; ++li)
    {
        const float4 l0 = g_lights[li * 3];
        const float4 l1 = g_lights[li * 3 + 1];
        const float4 l2 = g_lights[li * 3 + 2];
        const float3 L = q - l0.xyz;
        const float ld2 = dot(L, L);
        float att = saturate(1.0 - ld2 / (l0.w * l0.w));
        if (att <= 0.0)
            continue;
        const float3 oc = g_cam.xyz - l0.xyz;
        const float b = dot(oc, D), c = dot(oc, oc) - l0.w * l0.w;
        const float t0 = max(-b - sqrt(max(b * b - c, 0.0)), 0.2);
        if (tq - t0 > reach)
            continue;
        const float3 Lh = L * rsqrt(max(ld2, 1e-6));
        if (l1.w > -1.5)
            att *= saturate((dot(Lh, l1.xyz) - l1.w) / max(1.0 - l1.w, 0.02) * 4.0);
        att *= att;
        if (att <= 0.0)
            continue;
        const float cs = dot(Lh, -D);
        const float hg = (1.0 - gg * gg) / pow(max(1.0 + gg * gg - 2.0 * gg * cs, 1e-4), 1.5);
        const float3 add = l2.rgb * (att * hg * tw);
        sum += add * min(1.0, g_in2.w / max(dot(add, float3(0.3, 0.59, 0.11)), 1e-4)) * g_p.x;
    }
    if (g_sun_c.w > 0.5 && tq < g_sun_d.w && tq - 0.2 <= reach)
    {
        const float att = sun_vis_at(q);
        if (att > 0.0)
        {
            const float cs = dot(g_sun_d.xyz, -D);
            const float hg = (1.0 - gg * gg) / pow(max(1.0 + gg * gg - 2.0 * gg * cs, 1e-4), 1.5);
            const float3 add = g_sun_c.rgb * (att * hg * tw);
            sum += add * min(1.0, g_in2.w / max(dot(add, float3(0.3, 0.59, 0.11)), 1e-4)) * g_fogp.z;
        }
    }
    return sum;
}

[numthreads(4, 4, 4)]
void cs_motes_gen(uint3 id : SV_DispatchThreadID)
{
    const uint n = uint(g_gen.w);
    if (any(id >= n))
        return;
    const int3 cell = int3(g_gen.xyz) + int3(id);
    const float4 h = hash4(cell);
    if (h.x >= g_p.z)
        return;
    const float s = g_p.y;
    const float3 wob = sin(g_cam.w * (0.7 + h.yzw * 1.3) + h.wzy * 37.0) * g_wind.w;
    const float3 q = (float3(cell) + 0.15 + 0.7 * h.yzw + wob) * s + g_wind.xyz;
    const float3 v = q - g_cam.xyz;
    const float tq = length(v);
    if (tq <= 0.2 || tq >= g_p.w)
        return;
    const float vz = dot(float3(g_iv0.z, g_iv1.z, g_iv2.z), v);
    if (vz < 0.1)
        return;
    const float vx = dot(float3(g_iv0.x, g_iv1.x, g_iv2.x), v);
    const float vy = dot(float3(g_iv0.y, g_iv1.y, g_iv2.y), v);
    const float pix = 1.0 / (g_proj.y * g_screen.y * 0.5);
    const float r = max(g_p2.x, pix * tq);
    const float m = 2.0 * r / vz;
    if (abs(vx / vz) * g_proj.x > 1.0 + m * g_proj.x || abs(vy / vz) * g_proj.y > 1.0 + m * g_proj.y)
        return;
    if (!(h.x < g_p.z * mote_local(cell, h))) // net894: выборка карты - после дешёвых отсечений
        return;
    const float3 c = mote_light(q, v / tq, tq, h);
    // net894: вклад в центре отпечатка - свет * (размер / радиус)^2 (ps_splat); незаметные не рисуются
    const float wpk = (g_p2.x / r) * (g_p2.x / r);
    if (max(c.r, max(c.g, c.b)) * wpk < g_gen2.y)
        return;
    const uint k = dg_add(g_mcount, 0u);
    if (k >= uint(g_gen2.x))
        return;
    g_mlist_w[k * 2u] = float4(q, r);
    g_mlist_w[k * 2u + 1u] = float4(c, tq);
}

[numthreads(1, 1, 1)]
void cs_motes_args(uint3 id : SV_DispatchThreadID)
{
    g_margs.Store4(0u, uint4(6u, min(g_mcount[0], uint(g_gen2.x)), 0u, 0u));
}

struct SplatOut
{
    float4 pos : SV_Position;
    nointerpolation uint id : MOTE;
};
SplatOut vs_splat(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    const float4 a = g_mlist[iid * 2u];
    const float3 v = a.xyz - g_cam.xyz;
    const float vx = dot(float3(g_iv0.x, g_iv1.x, g_iv2.x), v);
    const float vy = dot(float3(g_iv0.y, g_iv1.y, g_iv2.y), v);
    const float vz = max(dot(float3(g_iv0.z, g_iv1.z, g_iv2.z), v), 0.1);
    // квадрат 2 треугольника: (0,0)(1,0)(0,1) (1,0)(1,1)(0,1); net895: сторона - 2,6 радиуса (было 4: при
    // радиусе в пиксель квадрат в 16 пикселей, а след - круг радиуса r; запас 30% - наклон луча у края кадра)
    const uint c = vid < 3u ? vid : vid - 2u;
    const float2 k = float2(float(c & 1u), float(c >> 1)) * 2.0 - 1.0;
    const float e = 1.3 * a.w;
    SplatOut o;
    o.pos = float4((vx + k.x * e) * g_proj.x, (vy + k.y * e) * g_proj.y, 0.0, vz);
    o.id = iid;
    return o;
}
float4 ps_splat(SplatOut i) : SV_Target
{
    const float2 uv = i.pos.xy * g_screen.zw;
    float pw, ph;
    g_pos.GetDimensions(pw, ph);
    const float z = g_pos.Load(int3(int2(uv * float2(pw, ph)), 0)).x;
    if (z > 1e-4 && z < 0.3)
        discard; // худ
    const float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 vv = float3(n.x / g_proj.x, n.y / g_proj.y, 1.0);
    const float3 D = normalize(float3(dot(g_iv0.xyz, vv), dot(g_iv1.xyz, vv), dot(g_iv2.xyz, vv)));
    const float tscene = z > 1e-4 ? z * length(vv) - 0.05 : 1e6;
    const float4 a = g_mlist[i.id * 2u];
    const float4 b = g_mlist[i.id * 2u + 1u];
    const float3 v = a.xyz - g_cam.xyz;
    const float tq = dot(v, D);
    if (tq <= 0.2 || tq >= tscene)
        discard;
    const float d = length(v - D * tq);
    const float r = a.w;
    if (d >= r)
        discard;
    float w = 1.0 - d / r;
    w *= w * (g_p2.x / r) * (g_p2.x / r);
    return float4(b.rgb * w, 0.0);
}
)";

ITexture* fog_indoor_texture(bool want); // net646: ниже, у тумана
ITexture* fog_plight_texture(); // net719: ниже, у тумана - свет частиц этого кадра (nullptr - нет)

struct MotesState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> vs, ps;
    RefCntAutoPtr<IBuffer> cb;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    // net873: отпечатки - список пылинок кадра (cs_motes_gen), аргументы, квадраты; нет - прежний марш (-dg_motes_march)
    bool splat_ok{};
    RefCntAutoPtr<IShader> vs_splat, ps_splat;
    RefCntAutoPtr<IBuffer> gen_cb, count, list, args;
    RefCntAutoPtr<IPipelineState> pso_gen, pso_args, pso_splat;
    RefCntAutoPtr<IShaderResourceBinding> srb_gen, srb_args, srb_splat;
    TEXTURE_FORMAT splat_format{TEX_FORMAT_UNKNOWN};
};
MotesState g_motes;
constexpr Uint32 kMoteCap = 262144; // net873: пылинок в списке кадра

struct MotesConstants
{
    float proj[4];
    float screen[4];
    float iv[12];
    float cam[4];
    float p[4];
    float p2[4];
    float wind[4];
    float lights[24 * 4];
    float in[4]; // net646
    float in2[4];
    float sun_d[4], sun_c[4], fogp[4]; // net719
};

bool motes_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kMotesSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_VERTEX, "vs_main", g_motes.vs) || !make(SHADER_TYPE_PIXEL, "ps_motes", g_motes.ps))
        return false;
    BufferDesc bd;
    bd.Name = "dg motes constants";
    bd.Size = sizeof(MotesConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_motes.cb);
    if (!g_motes.cb)
        return false;
    // net873: отпечатки (не вышло - прежний марш)
    g_motes.splat_ok = [&] {
        if (strstr(Core.Params, "-dg_motes_march"))
            return false;
        RefCntAutoPtr<IShader> cs_gen, cs_args;
        if (!make(SHADER_TYPE_COMPUTE, "cs_motes_gen", cs_gen) || !make(SHADER_TYPE_COMPUTE, "cs_motes_args", cs_args) ||
            !make(SHADER_TYPE_VERTEX, "vs_splat", g_motes.vs_splat) || !make(SHADER_TYPE_PIXEL, "ps_splat", g_motes.ps_splat))
            return false;
        BufferDesc gb;
        gb.Name = "dg motes gen constants";
        gb.Size = 32;
        gb.Usage = USAGE_DYNAMIC;
        gb.BindFlags = BIND_UNIFORM_BUFFER;
        gb.CPUAccessFlags = CPU_ACCESS_WRITE;
        dev->CreateBuffer(gb, nullptr, &g_motes.gen_cb);
        BufferDesc b;
        b.Usage = USAGE_DEFAULT;
        b.Name = "dg motes count";
        b.Size = 4;
        b.BindFlags = BIND_UNORDERED_ACCESS;
        b.Mode = BUFFER_MODE_STRUCTURED;
        b.ElementByteStride = 4;
        dev->CreateBuffer(b, nullptr, &g_motes.count);
        b.Name = "dg motes list";
        b.Size = Uint64(kMoteCap) * 2 * 16;
        b.BindFlags = static_cast<Diligent::BIND_FLAGS>(Diligent::BIND_UNORDERED_ACCESS | Diligent::BIND_SHADER_RESOURCE);
        b.ElementByteStride = 16;
        dev->CreateBuffer(b, nullptr, &g_motes.list);
        b.Name = "dg motes args";
        b.Size = 16;
        b.BindFlags = static_cast<Diligent::BIND_FLAGS>(Diligent::BIND_UNORDERED_ACCESS | Diligent::BIND_INDIRECT_DRAW_ARGS);
        b.Mode = BUFFER_MODE_RAW;
        b.ElementByteStride = 4;
        dev->CreateBuffer(b, nullptr, &g_motes.args);
        if (!g_motes.gen_cb || !g_motes.count || !g_motes.list || !g_motes.args)
            return false;
        SamplerDesc lin;
        lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
        lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
        const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_COMPUTE, "g_inmap", lin}, {SHADER_TYPE_COMPUTE, "g_plight", lin}};
        const auto cpso = [&](IShader* cs, const char* name, RefCntAutoPtr<IPipelineState>& pso,
                              RefCntAutoPtr<IShaderResourceBinding>& srb) {
            ComputePipelineStateCreateInfo pci;
            pci.PSODesc.Name = name;
            pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
            pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
            pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
            pci.PSODesc.ResourceLayout.NumImmutableSamplers = 2;
            pci.pCS = cs;
            dev->CreateComputePipelineState(pci, &pso);
            if (pso)
                pso->CreateShaderResourceBinding(&srb, true);
            return pso && srb;
        };
        return cpso(cs_gen, "dg motes gen", g_motes.pso_gen, g_motes.srb_gen) &&
               cpso(cs_args, "dg motes args", g_motes.pso_args, g_motes.srb_args);
    }();
    Msg("* dg: motes - %s", g_motes.splat_ok ? "splats (net873)" : "per-pixel march");
    return true;
}

// net873: квадраты пылинок - под формат кадра
bool motes_splat_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_motes.pso_splat && g_motes.splat_format == format)
        return true;
    g_motes.pso_splat.Release();
    g_motes.srb_splat.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg motes splat";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // прибавка к кадру
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_ONE;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_motes.vs_splat;
    pci.pPS = g_motes.ps_splat;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_motes.pso_splat);
    if (!g_motes.pso_splat)
        return false;
    g_motes.pso_splat->CreateShaderResourceBinding(&g_motes.srb_splat, true);
    if (!g_motes.srb_splat)
        return false;
    g_motes.splat_format = format;
    return true;
}

bool motes_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_motes.pso && g_motes.format == format)
        return true;
    g_motes.pso.Release();
    g_motes.srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg motes";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // прибавка к кадру
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_ONE;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_motes.vs;
    pci.pPS = g_motes.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    SamplerDesc lin; // net646: карта «под крышей»
    lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
    lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "g_inmap", lin}, {SHADER_TYPE_PIXEL, "g_plight", lin}}; // net719
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 2;
    dev->CreateGraphicsPipelineState(pci, &g_motes.pso);
    if (!g_motes.pso)
        return false;
    g_motes.pso->CreateShaderResourceBinding(&g_motes.srb, true);
    if (!g_motes.srb)
        return false;
    if (IShaderResourceVariable* v = g_motes.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGMotes"))
        v->Set(g_motes.cb);
    g_motes.format = format;
    return true;
}
} // namespace

bool motes(const MotesInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !in.lights || !in.light_count)
        return false;
    if (!g_motes.tried)
    {
        g_motes.tried = true;
        g_motes.ok = motes_create(dev);
        Msg("%s dg: pass motes %s", g_motes.ok ? "*" : "!", g_motes.ok ? "ready" : "failed");
    }
    if (!g_motes.ok)
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    if (!color || !position || !motes_pso(dev, color->GetDesc().Format))
        return false;
    ITexture* inmap = fog_indoor_texture(in.indoor != nullptr); // net646: нет и пустой (туман не создан) - без искр
    if (!inmap)
        return false;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_motes");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_motes.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (p)
        {
            MotesConstants c{};
            c.proj[0] = in.proj[0];
            c.proj[1] = in.proj[1];
            const TextureDesc& cd = color->GetDesc();
            c.screen[0] = float(cd.Width);
            c.screen[1] = float(cd.Height);
            c.screen[2] = 1.f / float(cd.Width);
            c.screen[3] = 1.f / float(cd.Height);
            std::memcpy(c.iv, in.inv_view, sizeof(c.iv));
            c.cam[0] = in.cam[0];
            c.cam[1] = in.cam[1];
            c.cam[2] = in.cam[2];
            c.cam[3] = in.time;
            c.p[0] = in.strength;
            c.p[1] = std::max(in.cell, 0.02f);
            c.p[2] = std::clamp(in.density, 0.f, 1.f);
            c.p[3] = std::max(in.distance, 1.f);
            c.p2[0] = std::max(in.size, 0.0005f);
            c.p2[1] = std::clamp(in.twinkle, 0.f, 1.f);
            c.p2[2] = std::clamp(in.anisotropy, -0.9f, 0.95f);
            const unsigned n = std::min(in.light_count, 8u);
            c.p2[3] = float(n);
            std::memcpy(c.wind, in.wind, sizeof(c.wind));
            if (in.lights && n) // net719: источников может не быть (только солнце)
                std::memcpy(c.lights, in.lights, sizeof(float) * 12 * n);
            if (in.indoor && in.indoor_w && in.indoor_h) // net646
            {
                c.in[0] = in.indoor_origin[0];
                c.in[1] = in.indoor_origin[1];
                c.in[2] = in.indoor_origin[2];
                c.in[3] = 1.f / (float(in.indoor_w) * in.indoor_cell);
                c.in2[0] = 1.f / (float(in.indoor_h) * in.indoor_cell);
                c.in2[1] = 1.f;
            }
            c.in2[2] = std::clamp(in.fogness, 0.f, 1.f);
            c.in2[3] = std::max(in.cap, 0.01f);
            // net719: пылинки солнца - нужен свет частиц тумана этого кадра (видимость солнца в альфе)
            ITexture* pl = fog_plight_texture();
            if (pl && in.sun_strength > 0.f && in.fog_k > 0.f)
            {
                c.sun_d[0] = in.sun_dir[0];
                c.sun_d[1] = in.sun_dir[1];
                c.sun_d[2] = in.sun_dir[2];
                c.sun_d[3] = std::max(in.sun_distance, 0.5f);
                c.sun_c[0] = in.sun_color[0];
                c.sun_c[1] = in.sun_color[1];
                c.sun_c[2] = in.sun_color[2];
                c.sun_c[3] = 1.f;
                c.fogp[0] = in.fog_near;
                c.fogp[1] = in.fog_k;
                c.fogp[2] = in.sun_strength;
            }
            std::memcpy(p, &c, sizeof(c));
            ctx->UnmapBuffer(g_motes.cb, MAP_WRITE);
        }
    }
    // net873: отпечатки - список пылинок кадра в коробке ячеек вокруг камеры (до 32 млн ячеек, иначе - марш)
    const float m_dist = std::max(in.distance, 1.f), m_cell = std::max(in.cell, 0.02f);
    const Uint32 m_side = Uint32(std::ceil(2.f * m_dist / m_cell)) + 2;
    if (g_motes.splat_ok && Uint64(m_side) * m_side * m_side <= (Uint64(1) << 25) &&
        motes_splat_pso(dev, color->GetDesc().Format))
    {
        {
            void* p = nullptr;
            ctx->MapBuffer(g_motes.gen_cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
            if (!p)
                return false;
            float g[8] = {};
            for (int a = 0; a < 3; ++a)
                g[a] = std::floor((in.cam[a] - in.wind[a] - m_dist) / m_cell);
            g[3] = float(m_side);
            g[4] = float(kMoteCap);
            g[5] = std::max(in.min_light, 0.f); // net894
            std::memcpy(p, g, sizeof(g));
            ctx->UnmapBuffer(g_motes.gen_cb, MAP_WRITE);
        }
        static const Uint32 zero = 0;
        (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g_motes.count, 0, 4, &zero, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ITexture* pl = fog_plight_texture();
        const auto set = [](IShaderResourceBinding* srb, SHADER_TYPE st, const char* name, IDeviceObject* o) {
            if (IShaderResourceVariable* v = srb->GetVariableByName(st, name))
                v->Set(o);
        };
        IBufferView* count_uav = g_motes.count->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_motes.pso_gen);
        set(g_motes.srb_gen, SHADER_TYPE_COMPUTE, "DGMotes", g_motes.cb);
        set(g_motes.srb_gen, SHADER_TYPE_COMPUTE, "DGMotesGen", g_motes.gen_cb);
        set(g_motes.srb_gen, SHADER_TYPE_COMPUTE, "g_inmap", inmap->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set(g_motes.srb_gen, SHADER_TYPE_COMPUTE, "g_plight", (pl ? pl : inmap)->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set(g_motes.srb_gen, SHADER_TYPE_COMPUTE, "g_mcount", count_uav);
        set(g_motes.srb_gen, SHADER_TYPE_COMPUTE, "g_mlist_w", g_motes.list->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_motes.srb_gen, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        {
            GpuScope gpu_scope_gen_(ctx, "motes_gen");
            const Uint32 gs = (m_side + 3) / 4;
            ctx->DispatchCompute(DispatchComputeAttribs{gs, gs, gs});
        }
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_motes.pso_args);
        set(g_motes.srb_args, SHADER_TYPE_COMPUTE, "DGMotesGen", g_motes.gen_cb);
        set(g_motes.srb_args, SHADER_TYPE_COMPUTE, "g_mcount", count_uav);
        set(g_motes.srb_args, SHADER_TYPE_COMPUTE, "g_margs", g_motes.args->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_motes.srb_args, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{1, 1, 1});
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->SetViewports(1, nullptr, 0, 0);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_motes.pso_splat);
        IBufferView* list_srv = g_motes.list->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE);
        for (SHADER_TYPE st : {SHADER_TYPE_VERTEX, SHADER_TYPE_PIXEL})
        {
            set(g_motes.srb_splat, st, "DGMotes", g_motes.cb);
            set(g_motes.srb_splat, st, "g_mlist", list_srv);
        }
        set(g_motes.srb_splat, SHADER_TYPE_PIXEL, "g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_motes.srb_splat, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        DrawIndirectAttribs da;
        da.pAttribsBuffer = g_motes.args;
        da.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        ctx->DrawIndirect(da);
        (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
        invalidate_state(ctx);
        if (t0)
            frame_census::add_time("dg", "pass_motes", frame_census::now_ns() - t0);
        return true;
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_motes.pso);
    if (IShaderResourceVariable* v = g_motes.srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_pos"))
        v->Set(position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (IShaderResourceVariable* v = g_motes.srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_inmap")) // net646
        v->Set(inmap->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (IShaderResourceVariable* v = g_motes.srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_plight")) // net719
    {
        ITexture* pl = fog_plight_texture();
        v->Set((pl ? pl : inmap)->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    }
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_motes.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_motes", frame_census::now_ns() - t0);
    return true;
}



// net721 (F4.0): брызги дождя - первые GPU-частицы DG; net723 (F4.1): общий буфер частиц, частицы попаданий;
// net725: виды частиц и классы материалов - из configs\fx\gpu_particles.ltx (таблица в константах), без пересборки;
// net726 (A1): постоянные источники (огонь, дым, аномалии...) - запросы кадра того же вида, число - от частоты;
// net727 (A2): ветер мира с порывами и силовые поля (аномалии, тела персонажей) - движение частиц;
// net729 (A3): клубы - объёмный вид (шар с клубящимся краем, свет к солнцу и снизу темнее) и сортировка по глубине;
// net730 (A4): пламя (язык с температурой, прибавкой) и марево (смещение кадра над пламенем);
// net734 (C): падающий дождь - третье кольцо (32768), капли по погоде, гаснут по карте дождя (крыша, земля);
// net735 (C): капель и струи с краёв крыш (край - по карте дождя), в дождь и после по мокрости - последние 4096 кольца;
// net736 (C): круги на воде вместо корон (карта воды 64 x 64 по 4 м, как у дымки над водой).
// Буфер частиц в мире (по 3 x float4: позиция и срок; скорость и вид; размер, начальный срок, зерно, отскоки) - два
// кольца: дождь [0, 65536) и попадания [65536, 81920) (дождь не вытесняет осколки). Рождение: брызги (cs_spawn) -
// точки в секторе обзора, высота по карте дождя и уточнение по кадру (корона 0,12 с и 3 капли); попадания (cs_emit) -
// запросы кадра (точка следа на стене, нормаль, размер, класс материала): камень - осколки и пыль, металл - искры и
// дымок, дерево - щепки и пыль, земля - комья и бурая пыль. Движение (cs_update): тяжесть, сопротивление; пыль
// всплывает и тормозит; осколки, щепки, искры - отскок от глубины кадра (нормаль по соседним пикселям rt_Position),
// после 4 отскоков или медленно - лежат до конца срока; капля дождя при касании гаснет. Отрисовка - после TAA (как
// пылинки), одно смешивание с предумноженной альфой (искры - чистая прибавка), не меньше ~0,7 пикселя с сохранением
// энергии; свет - сетка тумана (свет частиц net718), иначе - цвет тумана погоды
namespace
{
constexpr unsigned kRainParts = 65536; // кольцо брызг дождя
constexpr unsigned kHitParts = 32768; // net723: кольцо частиц попаданий; net726: и постоянных источников (x2)
constexpr unsigned kFallParts = 32768; // net734 (C): кольцо падающих капель дождя
constexpr unsigned kGpuParts = kRainParts + kHitParts + kFallParts;
constexpr unsigned kEmitMax = 128; // net726: запросов рождения в кадре (вид, число, место в кольце)
// net869 (H.3 шаг 6): атомики проходов через волны (ступень A, DG_WAVE - D3D12 + DXC): одна атомарная операция на
// волну (или на группу её потоков с одним индексом - цикл по значениям) вместо одной на поток. Без DG_WAVE (fxc,
// D3D11) - прежние атомики. Вставляется в источник прохода литералом после объявления буферов

constexpr char kGpuPartSource[] = R"(
cbuffer DGSplash
{
    float4 g_proj;   // _11, _22
    float4 g_screen; // ширина, высота, 1/ширина, 1/высота (цель)
    float4 g_iv0;    // вид -> мир, строки
    float4 g_iv1;
    float4 g_iv2;
    float4 g_cam;    // xyz - камера, w - время, с
    float4 g_rain0;  // мир -> карта дождя (uv, глубина), строки
    float4 g_rain1;
    float4 g_rain2;
    float4 g_p;      // x - групп рождения брызг в кадре, y - дальность, м, z - шаг времени, с, w - дождь 0..1
    float4 g_p2;     // x - сила брызг, y - размер, z - начало кольца брызг, w - отладка
    float4 g_p3;     // x - частиц в кольце брызг, y - кадр, z - сектор (рад), w - угол взгляда (рад, по xz)
    float4 g_fogp;   // x - near сетки тумана, y - 1/ln(far/near), z - свет сетки есть
    float4 g_fallback; // rgb - свет без сетки тумана
    float4 g_p4;     // net723: x - начало кольца попаданий (в кольце), y - его первая частица, z - его размер, w - запросов
    float4 g_p5;     // net723: x - сила попаданий (число частиц), y - всего частиц; net727: z - силовых полей
    float4 g_wind;   // net727 (A2): xyz - ветер мира, м/с, w - порывистость 0..1
    float4 g_sun;    // net729 (A3): xyz - направление на солнце (мир), w - сила подсветки клубов
    float4 g_fall;   // net734 (C): x - радиус капли, м, y - скорость падения, м/с, z - рождается в кадре, w - начало кольца
    float4 g_fall2;  // net734: x - первая частица кольца, y - его размер, z - заполнить столб (1 - рождать по высоте), w - карта дождя есть
    float4 g_drip;   // net735: x - проб края в кадре, y - первая частица кольца капели, z - радиус капли, м, w - доля струй
    float4 g_water;  // net736: карта воды вокруг камеры - xy угол (мир xz), z 1/размер (1/м), w - есть
    // net726: запрос - 3 строки: (точка, число), (ось разлёта, вид), (сдвиг в кольце, -, -, -); попадания разложены
    // по видам класса на ЦП (число - от размера следа), постоянные источники - число за кадр от частоты
    float4 g_emit[384];
    // net725: виды из configs\fx\gpu_particles.ltx - по 7 строк (см. kp), виды 0 и 1 - корона и капля дождя
    float4 g_kind[112];
    // net727 (A2): силовые поля кадра - по 3 строки: (центр, радиус), (скорость тела, сила), (тип, высота, -, -);
    // тип 0 - отталкивает, 1 - притягивает, 2 - воронка (притяжение + вихрь), 3 - тело (капсула: раздвигает, тянет за собой)
    float4 g_field[96];
};
RWStructuredBuffer<float4> g_rw;
StructuredBuffer<float4> g_parts;
// net729 (A3): сортировка клубов по глубине (корзины): [0, 256) - число в корзине, [256, 512) - начало/счётчик
// записи, [512] - всего, [513, 513 + 8192) - номера частиц от дальних к ближним
RWStructuredBuffer<uint> g_sort;
StructuredBuffer<uint> g_sorted;
)" DG_WAVE_HLSL R"(
#define SORT_BINS 256
#define SORT_MAX 8192
#define SORT_LIST 513
#define DRIP_COUNTER (SORT_LIST + SORT_MAX) // net735: счётчик капели (не сбрасывается - кольцо 4096)
#define DRIP_RING 4096
Texture2D<float> g_rmap;
Texture2D<float2> g_wmap; // net736: вода (x - доля ячейки, y - высота x доля), 64 x 64 по 4 м (как у дымки над водой)
Texture2D g_pos;
Texture3D<float4> g_plight;
SamplerState g_plight_sampler;

// виды 0 и 1 - корона и капля дождя (свой код); остальные - из таблицы g_kind (net725), строки вида:
//   0: rgb цвет, w форма (0 корона, 1 штрих, 2 клуб, 3 ромб)
//   1: x,y срок мин/макс, с; z,w размер мин/макс, м
//   2: x тяжесть, м/с², y сопротивление, 1/с, z всплытие, м/с², w рост клуба (раз) / вытянутость ромба
//   3: x отскок (< 0 - без столкновений), y доля касательной скорости, z отскоков до остановки, w свечение (0 - нет)
//   4: x конус (cos мин), y,z скорость мин/макс, м/с, w случайная добавка скорости, м/с
//   5: x непрозрачность, y смаз штриха, с, z сдвиг рождения от поверхности, м, w вращение (доля)
//   6: x марево (сила дрожания воздуха над частицей, net730), yzw - запас
#define K_CROWN 0
#define K_DROP 1
#define S_CROWN 0
#define S_STREAK 1
#define S_PUFF 2
#define S_DIAMOND 3
#define S_FLAME 4
#define S_RING 5 // net736: круг на воде от капли
float4 kp(uint k, uint r) { return g_kind[min(k, 15u) * 7 + r]; }

uint hash1(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float rnd(inout uint s) { s = hash1(s + 0x9e3779b9u); return float(s & 0xffffffu) / 16777216.0; }
float3 to_view(float3 w)
{
    const float3 rel = w - g_cam.xyz;
    return float3(dot(float3(g_iv0.x, g_iv1.x, g_iv2.x), rel), dot(float3(g_iv0.y, g_iv1.y, g_iv2.y), rel),
        dot(float3(g_iv0.z, g_iv1.z, g_iv2.z), rel));
}
float3 to_world_dir(float3 v) { return float3(dot(g_iv0.xyz, v), dot(g_iv1.xyz, v), dot(g_iv2.xyz, v)); }
float2 view_uv(float3 v) { return float2(v.x / v.z * g_proj.x * 0.5 + 0.5, 0.5 - v.y / v.z * g_proj.y * 0.5); }
// z сцены (вида) в точке экрана; 0 - вне экрана
float scene_z(float2 uv)
{
    if (any(uv < 0.0) || any(uv > 1.0))
        return 0.0;
    uint pw, ph;
    g_pos.GetDimensions(pw, ph);
    return g_pos.Load(int3(int2(uv * float2(pw, ph)), 0)).x;
}
float3 view_at(float2 uv, float z) { return float3((uv.x * 2.0 - 1.0) / g_proj.x * z, (1.0 - uv.y * 2.0) / g_proj.y * z, z); }
// нормаль поверхности кадра (мир) по соседним пикселям глубины, к камере
float3 scene_normal(float2 uv, float z0)
{
    uint pw, ph;
    g_pos.GetDimensions(pw, ph);
    const float2 du = float2(1.0 / pw, 0), dv = float2(0, 1.0 / ph);
    const float zx = scene_z(uv + du), zy = scene_z(uv + dv);
    const float zx2 = scene_z(uv - du), zy2 = scene_z(uv - dv);
    // ближний к z0 сосед с каждой стороны - не через край предмета
    const bool px = abs(zx - z0) < abs(zx2 - z0), py = abs(zy - z0) < abs(zy2 - z0);
    const float3 p0 = view_at(uv, z0);
    const float3 ax = px ? view_at(uv + du, zx) - p0 : p0 - view_at(uv - du, zx2);
    const float3 ay = py ? view_at(uv + dv, zy) - p0 : p0 - view_at(uv - dv, zy2);
    float3 n = normalize(cross(ax, ay));
    if (dot(n, p0) > 0.0)
        n = -n;
    return normalize(to_world_dir(n));
}
float3 cone_dir(float3 n, float cmin, inout uint s)
{
    const float3 t = normalize(abs(n.y) < 0.9 ? cross(n, float3(0, 1, 0)) : cross(n, float3(1, 0, 0)));
    const float3 b = cross(n, t);
    const float ct = lerp(cmin, 1.0, rnd(s));
    const float st = sqrt(saturate(1.0 - ct * ct));
    const float ph = rnd(s) * 6.2831853;
    return n * ct + (t * cos(ph) + b * sin(ph)) * st;
}
void put(uint i, float3 p, float life, float3 v, float kind, float size, float seed)
{
    g_rw[i * 3] = float4(p, life);
    g_rw[i * 3 + 1] = float4(v, kind);
    g_rw[i * 3 + 2] = float4(size, life, seed, 0);
}

[numthreads(64, 1, 1)]
void cs_spawn(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_p.x))
        return;
    uint s = hash1(id.x * 747796405u + uint(g_p3.y) * 2891336453u);
    // точка в секторе обзора, равномерно по площади (r ~ sqrt), не ближе 0,6 м
    const float a = g_p3.w + (rnd(s) - 0.5) * g_p3.z;
    const float r = max(g_p.y * sqrt(rnd(s)), 0.6);
    float3 P = float3(g_cam.x + sin(a) * r, g_cam.y, g_cam.z + cos(a) * r);
    const float3 q = float3(dot(g_rain0, float4(P, 1)), dot(g_rain1, float4(P, 1)), dot(g_rain2, float4(P, 1)));
    if (any(q.xy <= 0.0) || any(q.xy >= 1.0) || abs(g_rain2.y) < 1e-9)
        return;
    uint mw, mh;
    g_rmap.GetDimensions(mw, mh);
    const float d = g_rmap.Load(int3(int2(q.xy * float2(mw, mh)), 0));
    if (d >= 0.99999)
        return; // в карте ничего (небо, край)
    P.y = (d - (g_rain2.x * P.x + g_rain2.z * P.z + g_rain2.w)) / g_rain2.y;
    // уточнение по кадру: поверхность видна и рядом - точно на неё (карта дождя грубая: при r3_dynamic_wet_surfaces_far
    // 100 и 256² тексель ~0,9 м) - допуск 0,3 м + тексель
    const float3 v = to_view(P);
    const float texel = 1.0 / max(length(g_rain0.xz) * float(mw), 1e-6);
    if (v.z > 0.2)
    {
        const float zs = scene_z(view_uv(v));
        if (zs > 0.0 && abs(zs - v.z) < 0.3 + texel)
            P = g_cam.xyz + (P - g_cam.xyz) * (zs / v.z);
    }
    const uint n = uint(g_p3.x);
    const uint base = uint(g_p2.z) + id.x * 4;
    const float rain = g_p.w;
    // net736: на воде (карта воды: ячейка - вода и высота рядом) - круг и одна капля вверх вместо короны и брызг
    if (g_water.w > 0.5)
    {
        const float2 wuv = (P.xz - g_water.xy) * g_water.z;
        if (all(wuv > 0.0) && all(wuv < 1.0))
        {
            uint ww, wh;
            g_wmap.GetDimensions(ww, wh);
            const float2 w = g_wmap.Load(int3(int2(wuv * float2(ww, wh)), 0));
            if (w.x > 0.5 && abs(P.y - w.y / w.x) < 0.4)
            {
                const uint i0 = base % n, i1 = (base + 1) % n;
                put(i0, P + float3(0, 0.004, 0), lerp(0.5, 0.8, rnd(s)), 0, K_DROP, lerp(0.10, 0.2, rnd(s)) * g_p2.y, rnd(s));
                g_rw[i0 * 3 + 2].w = 3.0; // круг
                put(i1, P + float3(0, 0.01, 0), 0.35, float3(0, lerp(0.6, 1.2, rnd(s)), 0), K_DROP, 1.0, rnd(s));
                g_rw[((base + 2) % n) * 3].w = 0.0;
                g_rw[((base + 3) % n) * 3].w = 0.0;
                return;
            }
        }
    }
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const uint i = (base + k) % n;
        if (k == 0)
        {
            const float life = 0.12 + 0.05 * rnd(s);
            put(i, P + float3(0, 0.003, 0), life, 0, K_CROWN, 1.0, rnd(s));
        }
        else
        {
            const float ang = rnd(s) * 6.2831853;
            const float h = lerp(0.15, 0.55, rnd(s));
            const float up = lerp(0.5, 1.4, rnd(s)) * lerp(0.7, 1.0, rain);
            put(i, P + float3(0, 0.01, 0), 0.5, float3(cos(ang) * h, up, sin(ang) * h), K_DROP, 1.0, rnd(s));
        }
    }
}

)" // net723: литерал по частям - предел MSVC ~16 КБ на строку
    R"(// net734 (C): падающие капли дождя - в секторе обзора до 25 м (и 20 % - вокруг), сверху (или по всей высоте столба,
// когда дождь только начался); скорость - падение и снос ветром; срок - до земли под камерой
[numthreads(64, 1, 1)]
void cs_fall(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_fall.z))
        return;
    uint s = hash1(id.x * 2654435761u + uint(g_p3.y) * 40503u + 17u);
    const bool around = rnd(s) < 0.2;
    const float a = around ? rnd(s) * 6.2831853 : g_p3.w + (rnd(s) - 0.5) * g_p3.z;
    const float r = max(25.0 * sqrt(rnd(s)), 0.5);
    float3 P = float3(g_cam.x + sin(a) * r, g_cam.y, g_cam.z + cos(a) * r);
    P.y += g_fall2.z > 0.5 ? lerp(-2.0, 13.0, rnd(s)) : 12.0 + rnd(s);
    const float3 v = float3(g_wind.x * 0.7, -g_fall.y, g_wind.z * 0.7) * lerp(0.85, 1.15, rnd(s));
    P -= v * (12.0 / g_fall.y) * 0.5 * float3(1, 0, 1); // снос: рождать против ветра, чтобы падали в обзор
    const float life = (P.y - (g_cam.y - 4.0)) / g_fall.y;
    if (life <= 0.0)
        return;
    const uint i = uint(g_fall2.x) + (uint(g_fall.w) + id.x) % uint(g_fall2.y);
    put(i, P, life, v, K_DROP, g_fall.x * lerp(0.7, 1.3, rnd(s)), rnd(s));
    g_rw[i * 3 + 2].w = 1.0; // падающая (не брызга)
}

// net735 (C): капель с краёв крыш - проба точки рядом (до 15 м, по сетке 0,2 м: капли одной ячейки - струя), край -
// по карте дождя: сосед в 2 текселях ниже на 1,2..30 м; доля ячеек течёт (шум), капля - чуть за краем, под крышей,
// падает с тяжестью; в дождь и после (по мокрости)
[numthreads(64, 1, 1)]
void cs_drip(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_drip.x))
        return;
    uint s = hash1(id.x * 1597334677u + uint(g_p3.y) * 3812015801u + 5u);
    const float a = g_p3.w + (rnd(s) - 0.5) * g_p3.z * 1.2;
    const float r = 1.0 + 14.0 * sqrt(rnd(s));
    float2 xz = float2(g_cam.x + sin(a) * r, g_cam.z + cos(a) * r);
    xz = floor(xz / 0.2) * 0.2 + 0.1;
    const uint cell = hash1(asuint(xz.x * 5.0) * 73856093u ^ asuint(xz.y * 5.0) * 19349663u);
    if (float(cell & 0xffffu) / 65535.0 > g_drip.w)
        return; // не течёт
    const float3 q = float3(dot(g_rain0.xz, xz) + g_rain0.y * g_cam.y + g_rain0.w,
        dot(g_rain1.xz, xz) + g_rain1.y * g_cam.y + g_rain1.w, 0);
    if (any(q.xy <= 0.01) || any(q.xy >= 0.99) || abs(g_rain2.y) < 1e-9)
        return;
    uint mw, mh;
    g_rmap.GetDimensions(mw, mh);
    const int2 t = int2(q.xy * float2(mw, mh));
    const float d0 = g_rmap.Load(int3(t, 0));
    if (d0 >= 0.99999)
        return;
    const float y0 = (d0 - (g_rain2.x * xz.x + g_rain2.z * xz.y + g_rain2.w)) / g_rain2.y;
    // uv -> мир (xz): обратная 2x2 к строкам карты
    const float det = g_rain0.x * g_rain1.z - g_rain0.z * g_rain1.x;
    if (abs(det) < 1e-12)
        return;
    const int2 dirs[4] = {int2(2, 0), int2(-2, 0), int2(0, 2), int2(0, -2)};
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const float d1 = g_rmap.Load(int3(t + dirs[k], 0));
        const float drop = (d0 - d1) / g_rain2.y; // насколько сосед ниже, м (знак - по оси глубины карты)
        if (abs(drop) > 1.2 && abs(drop) < 30.0 && (d1 - d0) * sign(g_rain2.y) < 0.0)
        {
            const float2 duv = float2(dirs[k]) / float2(mw, mh);
            const float2 dxz = float2(g_rain1.z * duv.x - g_rain0.z * duv.y, -g_rain1.x * duv.x + g_rain0.x * duv.y) / det;
            const float2 outd = normalize(dxz);
            const float3 P = float3(xz.x + dxz.x * 0.9, y0 - 0.03, xz.y + dxz.y * 0.9);
            const uint n = dg_add(g_sort, DRIP_COUNTER); // net869
            const uint i = uint(g_drip.y) + n % DRIP_RING;
            put(i, P, 4.0, float3(outd.x * 0.15, -0.2, outd.y * 0.15), K_DROP, g_drip.z * lerp(0.8, 1.4, rnd(s)), rnd(s));
            g_rw[i * 3 + 2].w = 2.0; // капель: падает с тяжестью
            return;
        }
    }
}

// net723: попадания - группа на запрос, поток на частицу; net726: запрос - один вид, число и место в кольце - с ЦП
// (кольцо не прокручивается на 64 за запрос), так же - постоянные источники (A1)
[numthreads(64, 1, 1)]
void cs_emit(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID)
{
    const uint r = gid.x;
    if (r >= uint(g_p4.w))
        return;
    const float4 e0 = g_emit[r * 3], e1 = g_emit[r * 3 + 1], e2 = g_emit[r * 3 + 2];
    const uint t = gt.x;
    if (t >= uint(e0.w))
        return;
    const float3 n = normalize(e1.xyz);
    const uint kind = uint(e1.w + 0.5);
    uint s = hash1(r * 977u + t * 131u + uint(g_p3.y) * 7919u);
    const uint i = uint(g_p4.y) + (uint(g_p4.x) + uint(e2.x) + t) % uint(g_p4.z);
    const float4 k1 = kp(kind, 1), k4 = kp(kind, 4), k5 = kp(kind, 5);
    const float3 jit = float3(rnd(s), rnd(s), rnd(s)) - 0.5;
    const float3 v = cone_dir(n, k4.x, s) * lerp(k4.y, k4.z, rnd(s)) + jit * k4.w;
    const float3 P = e0.xyz + n * k5.z + jit * k5.z * 2.0;
    put(i, P, lerp(k1.x, k1.y, rnd(s)), v, float(kind), lerp(k1.z, k1.w, rnd(s)), rnd(s));
}

[numthreads(64, 1, 1)]
void cs_update(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_p5.y))
        return;
    const uint i = id.x * 3;
    float4 a = g_rw[i];
    if (a.w <= 0.0)
        return;
    float4 b = g_rw[i + 1];
    float4 c = g_rw[i + 2];
    const float dt = g_p.z;
    const uint kind = uint(b.w + 0.5);
    a.w -= dt;
    if (kind == K_DROP && c.w > 2.5)
    {
        // net736: круг на воде - на месте, только срок
    }
    else if (kind == K_DROP && c.w > 0.5)
    {
        // net734: падающая капля - ровно (скорость падения уже предельная), гаснет под крышей/на земле по карте дождя;
        // net735: капель с края (c.w = 2) - разгоняется тяжестью до предельной ~9 м/с
        if (c.w > 1.5)
            b.y = max(b.y - 9.8 * dt, -9.0);
        a.xyz += b.xyz * dt;
        if (g_fall2.w > 0.5)
        {
            const float3 q = float3(dot(g_rain0, float4(a.xyz, 1)), dot(g_rain1, float4(a.xyz, 1)), dot(g_rain2, float4(a.xyz, 1)));
            if (all(q.xy > 0.0) && all(q.xy < 1.0))
            {
                uint mw, mh;
                g_rmap.GetDimensions(mw, mh);
                if (q.z > g_rmap.Load(int3(int2(q.xy * float2(mw, mh)), 0)) + 1e-5)
                    a.w = 0.0; // ниже первой поверхности сверху
            }
        }
        const float3 v = to_view(a.xyz);
        if (v.z > 0.05)
        {
            const float zs = scene_z(view_uv(v));
            if (zs > 0.0 && v.z > zs + 0.01 && v.z < zs + 0.3)
                a.w = 0.0;
        }
    }
    else if (kind == K_DROP)
    {
        b.y -= 9.8 * dt;
        a.xyz += b.xyz * dt;
        // касание глубины кадра: капля ушла за поверхность (не дальше 0,3 м - иначе просто заслонена) - гаснет
        const float3 v = to_view(a.xyz);
        if (v.z > 0.05 && b.y < 0.0)
        {
            const float zs = scene_z(view_uv(v));
            if (zs > 0.0 && v.z > zs + 0.01 && v.z < zs + 0.3)
                a.w = 0.0;
        }
    }
    else if (kind != K_CROWN) // net725: по таблице вида; net727: ветер и силовые поля
    {
        const float4 k2 = kp(kind, 2), k3 = kp(kind, 3);
        // поток воздуха: ветер с порывами (сопротивление тянет скорость к нему - лёгкое уносит, тяжёлое - нет)
        const float gust = sin(g_cam.w * 1.3 + dot(a.xz, float2(0.11, 0.07))) * 0.5 + sin(g_cam.w * 0.37 + a.x * 0.05) * 0.5;
        float3 flow = g_wind.xyz * (1.0 + g_wind.w * gust);
        float3 facc = 0;
        [loop] for (uint f = 0; f < uint(g_p5.z); ++f)
        {
            const float4 f0 = g_field[f * 3], f1 = g_field[f * 3 + 1], f2 = g_field[f * 3 + 2];
            const float3 d = a.xyz - f0.xyz;
            const uint ft = uint(f2.x + 0.5);
            if (ft == 3)
            {
                // тело: капсула от ног до f2.y; в ней - раздвигает по горизонтали и тянет за собой
                if (d.y > -0.1 && d.y < f2.y)
                {
                    const float r = length(d.xz);
                    if (r < f0.w)
                    {
                        const float w = 1.0 - r / f0.w;
                        facc.xz += d.xz / max(r, 1e-3) * f1.w * w * w;
                        flow = lerp(flow, f1.xyz, w);
                    }
                }
            }
            else
            {
                const float r = length(d);
                if (r < f0.w && r > 1e-3)
                {
                    const float w = (1.0 - r / f0.w) * (1.0 - r / f0.w);
                    const float3 dir = d / r;
                    if (ft == 0)
                        facc += dir * f1.w * w;
                    else if (ft == 1)
                        facc -= dir * f1.w * w;
                    else
                    {
                        const float3 tg = cross(float3(0, 1, 0), d);
                        facc += (-dir * 0.6 + (dot(tg, tg) > 1e-8 ? normalize(tg) : 0) + float3(0, 0.3, 0)) * f1.w * w;
                    }
                }
            }
        }
        if (c.w > 8.5)
        {
            // лежит: сдвинет только сильное поле (аномалия поднимает обломки)
            if (dot(facc, facc) < 144.0)
            {
                g_rw[i] = a;
                return;
            }
            c.w = 0.0;
        }
        b.y -= (k2.x - k2.z) * dt;
        b.xyz += facc * dt;
        b.xyz = flow + (b.xyz - flow) * exp(-k2.y * dt);
        a.xyz += b.xyz * dt;
        const float3 v = to_view(a.xyz);
        if (k3.x >= 0.0 && v.z > 0.05)
        {
            const float2 uv = view_uv(v);
            const float zs = scene_z(uv);
            if (zs > 0.0 && v.z > zs + 0.003 && v.z < zs + 0.25)
            {
                // отскок: на поверхность по лучу взгляда, отражение по нормали кадра; потеря скорости
                const float3 nw = scene_normal(uv, zs);
                a.xyz = g_cam.xyz + (a.xyz - g_cam.xyz) * ((zs - 0.002) / v.z);
                const float vn = dot(b.xyz, nw);
                if (vn < 0.0)
                {
                    const float3 vt = b.xyz - vn * nw;
                    b.xyz = vt * k3.y - vn * k3.x * nw;
                }
                c.w += 1.0;
                if (c.w >= k3.z || dot(b.xyz, b.xyz) < 0.09)
                {
                    b.xyz = 0;
                    c.w = 9.0; // лежит
                    if (k3.w > 0.0)
                        a.w = min(a.w, 0.05); // светящееся (искра) гаснет
                }
            }
        }
    }
    g_rw[i] = a;
    g_rw[i + 1] = b;
    g_rw[i + 2] = c;
}

// net729 (A3): клуб ли (дым, пыль, пар) - форма вида 2
bool is_puff(float4 a, float4 b)
{
    const uint kind = uint(b.w + 0.5);
    return a.w > 0.0 && kind > K_DROP && uint(kp(kind, 0).w + 0.5) == S_PUFF;
}
uint sort_bin(float vz) { return uint(clamp(log2(max(vz, 0.25) / 0.25) * (SORT_BINS / 10.0), 0.0, SORT_BINS - 1.0)); }
[numthreads(64, 1, 1)]
void cs_sort_clear(uint3 id : SV_DispatchThreadID)
{
    if (id.x <= 512)
        g_sort[id.x] = 0;
}
[numthreads(64, 1, 1)]
void cs_sort_count(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_p5.y))
        return;
    const float4 a = g_parts[id.x * 3], b = g_parts[id.x * 3 + 1];
    if (!is_puff(a, b))
        return;
    const float vz = to_view(a.xyz).z;
    if (vz < 0.1)
        return;
    dg_add(g_sort, sort_bin(vz)); // net869
}
groupshared uint gs_scan[SORT_BINS];
[numthreads(SORT_BINS, 1, 1)]
void cs_sort_scan(uint3 gt : SV_GroupThreadID)
{
    // от дальних к ближним: начало корзины b - сумма корзин дальше b
    const uint b = gt.x;
    gs_scan[b] = g_sort[SORT_BINS - 1 - b];
    GroupMemoryBarrierWithGroupSync();
    for (uint off = 1; off < SORT_BINS; off <<= 1)
    {
        const uint v = b >= off ? gs_scan[b - off] : 0u;
        GroupMemoryBarrierWithGroupSync();
        gs_scan[b] += v;
        GroupMemoryBarrierWithGroupSync();
    }
    const uint bin = SORT_BINS - 1 - b;
    g_sort[SORT_BINS + bin] = gs_scan[b] - g_sort[bin]; // исключающая сумма
    if (b == SORT_BINS - 1)
        g_sort[512] = min(gs_scan[b], (uint)SORT_MAX);
}
[numthreads(64, 1, 1)]
void cs_sort_scatter(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_p5.y))
        return;
    const float4 a = g_parts[id.x * 3], b = g_parts[id.x * 3 + 1];
    if (!is_puff(a, b))
        return;
    const float vz = to_view(a.xyz).z;
    if (vz < 0.1)
        return;
    const uint slot = dg_add(g_sort, SORT_BINS + sort_bin(vz)); // net869
    if (slot < SORT_MAX)
        g_sort[SORT_LIST + slot] = id.x;
}

)" // net723: литерал по частям - предел MSVC ~16 КБ на строку
    R"(struct VSOut
{
    float4 pos : SV_Position;
    float4 uv : TEXCOORD0;   // xy - угол квада (-1..1; у короны y 0..1), z - вид, w - доля жизни
    float4 col : TEXCOORD1;  // rgb - свет x цвет (искра - излучение), a - покрытие (энергия при растяжке до пикселя)
    float2 ex : TEXCOORD2;   // x - z вида, y - зерно
    float4 ex2 : TEXCOORD3;  // net729: x - видимость солнца, y - возраст, z - поворот шума клуба
};
// свет частиц сетки тумана: rgb - свет, a - видимость солнца (net718/719)
float4 light_at4(float3 v)
{
    if (g_fogp.z > 0.5 && v.z > g_fogp.x)
    {
        const float2 uv = view_uv(v);
        const float fw = log(v.z / g_fogp.x) * g_fogp.y;
        if (all(uv >= 0.0) && all(uv <= 1.0) && fw < 1.0)
            return g_plight.SampleLevel(g_plight_sampler, float3(uv, clamp(fw, 0.5 / 64.0, 1.0 - 0.5 / 64.0)), 0);
    }
    return float4(g_fallback.rgb, 0.5);
}
float3 light_at(float3 v) { return light_at4(v).rgb; }
VSOut vs_main(uint vid : SV_VertexID, uint inst : SV_InstanceID)
{
    VSOut o;
    o.pos = float4(2, 2, 2, 1);
    o.uv = 0;
    o.col = 0;
    o.ex = 0;
    o.ex2 = 0;
    // net729: экземпляры [0, всего) - все, кроме клубов; [всего, всего + SORT_MAX) - клубы по списку (дальние первыми)
    uint pi = inst;
    const uint total = uint(g_p5.y);
    if (inst >= total)
    {
        if (inst - total >= g_sorted[512])
            return o;
        pi = g_sorted[SORT_LIST + inst - total];
    }
    const float4 a = g_parts[pi * 3];
    if (a.w <= 0.0)
        return o;
    const float4 b = g_parts[pi * 3 + 1];
    const float4 c = g_parts[pi * 3 + 2];
    if (inst < total && is_puff(a, b))
        return o; // клуб - во второй части, по порядку
    const float3 v = to_view(a.xyz);
    if (v.z < 0.1)
        return o;
    const uint kind = uint(b.w + 0.5);
    const float age = saturate(1.0 - a.w / max(c.y, 1e-3));
    const uint cv[6] = {0, 1, 2, 2, 1, 3};
    const uint cc = cv[vid];
    const float2 k = float2((cc & 1) ? 1.0 : -1.0, (cc & 2) ? 1.0 : -1.0);
    const float pix = v.z * 2.0 / (g_proj.y * g_screen.y); // м на пиксель на этой глубине
    float3 p = v;
    float cover = 1.0;
    const float4 k0 = kp(kind, 0), k2 = kp(kind, 2), k3 = kp(kind, 3), k5 = kp(kind, 5);
    const uint shape = kind == K_CROWN ? S_CROWN : kind == K_DROP ? (c.w > 2.5 ? S_RING : S_STREAK) : uint(k0.w + 0.5);
    const float4 L = light_at4(v);
    float3 col = L.rgb * (kind <= K_DROP ? float3(1, 1, 1) : k0.rgb);
    o.uv = float4(k, shape, age);
    if (kind == K_CROWN)
    {
        // корона: растёт 2 -> 7 см, высота - 0,6 ширины, низ - на поверхности
        const float t = saturate(1.0 - a.w / 0.14);
        const float wr = (0.01 + 0.025 * t) * g_p2.y;
        const float hr = wr * 0.6;
        const float wd = max(wr, pix * 1.5), hd = max(hr, pix * 1.5);
        cover = (wr / wd) * (hr / hd);
        p += float3(k.x * wd, (k.y * 0.5 + 0.5) * hd * 2.0, 0);
        o.uv = float4(k.x, k.y * 0.5 + 0.5, S_CROWN, t);
    }
    else if (shape == S_RING)
    {
        // net736: круг лежит на воде - углы в мире (плоскость xz), радиус растёт по корню от возраста
        const float r = c.x * (0.15 + 0.85 * sqrt(age));
        p = to_view(a.xyz + float3(k.x * r, 0.0, k.y * r));
        const float rpix = r / max(pix, 1e-5);
        cover = saturate(rpix / 3.0); // меньше 3 пикселей - тает (вдали не рябит)
    }
    else if (shape == S_STREAK)
    {
        // капля и искра: штрих по скорости (смаз - из вида; капля - 1/60 с)
        const bool fall = kind == K_DROP && c.w > 0.5; // net734: падающая капля - смаз длиннее, толщина - по погоде
        const float smear = fall ? 0.02 : kind == K_DROP ? 0.016 : k5.y;
        float3 dv = to_view(a.xyz + b.xyz * smear) - v;
        float3 ax = float3(dv.xy, 0);
        const float len = max(length(ax), 1e-5);
        ax /= len;
        const float3 side = float3(-ax.y, ax.x, 0);
        const float rr = fall ? c.x : kind == K_DROP ? 0.0015 * g_p2.y : c.x;
        const float hl = max(len * 0.5 + rr, pix * 0.8);
        const float wd = max(rr, pix * 0.7);
        cover = (rr / wd) * saturate((len * 0.5 + rr) / hl);
        p += ax * (k.y * hl) + side * (k.x * wd) + float3(0, 0, dv.z * 0.5);
        if (kind != K_DROP)
            cover *= k5.x;
    }
    else if (shape == S_PUFF)
    {
        // клуб: растёт в k2.w раз по корню от возраста, к краю жизни тает (net729: тает дольше - объём держится)
        const float r = c.x * (1.0 + (max(k2.w, 1.0) - 1.0) * sqrt(age));
        p += float3(k * r, 0);
        cover = k5.x * (1.0 - age * age) * saturate((v.z - 0.3) / 0.7);
        o.ex2 = float4(L.a, age, c.z * 6.2831853 + age * (c.z - 0.5) * 4.0, 0);
    }
    else if (shape == S_FLAME)
    {
        // net730 (A4): язык пламени - ось по скорости на экране (иначе вверх), длина = размер x вытянутость, к концу
        // жизни уже и короче; основание - у точки частицы
        const float3 dv = to_view(a.xyz + b.xyz * 0.05) - v;
        const float l = length(dv.xy);
        const float2 ax = l > 1e-4 ? dv.xy / l : float2(0, 1);
        const float2 side = float2(-ax.y, ax.x);
        const float wr = c.x * (1.0 - 0.4 * age), hl = c.x * max(k2.w, 1.0) * (1.0 - 0.3 * age);
        const float wd = max(wr, pix * 0.7), hd = max(hl, pix * 0.7);
        cover = (wr / wd) * (hl / hd) * k5.x;
        p += float3(ax * (k.y * hd + hd * 0.6) + side * (k.x * wd), 0);
    }
    else
    {
        // осколок, комок - ромб, щепка - вытянутый; вертится в полёте (лежит - нет)
        const float spin = c.w > 8.5 ? 0.0 : g_cam.w * (c.z - 0.5) * 30.0 * k5.w;
        const float ang = c.z * 6.2831853 + spin;
        const float2 cs = float2(cos(ang), sin(ang));
        const float len = max(k2.w, 1.0);
        const float rx = c.x * len, ry = c.x;
        const float wx = max(rx, pix * 0.7), wy = max(ry, pix * 0.7);
        cover = (rx / wx) * (ry / wy);
        const float2 q = float2(k.x * wx, k.y * wy);
        p += float3(q.x * cs.x - q.y * cs.y, q.x * cs.y + q.y * cs.x, 0);
        col *= 0.6 + 0.4 * abs(sin(ang * 1.7 + c.z * 5.0)); // грани ловят свет
        cover *= k5.x;
    }
    // светящееся: цвет вида x свечение, к концу краснеет и гаснет (свет сцены не нужен)
    float emis = 0.0;
    if (kind > K_DROP && k3.w > 0.0)
    {
        col = shape == S_FLAME ? k0.rgb * k3.w : // net730: пламя - цвет по температуре в PS
            lerp(k0.rgb, k0.rgb * float3(1.0, 0.4, 0.15), age) * k3.w * (1.0 - age * age);
        emis = 1.0;
    }
    o.pos = float4(p.x * g_proj.x, p.y * g_proj.y, 0.5 * p.z, p.z); // глубина не проверяется (по g_pos в PS)
    o.col = float4(col, cover);
    o.ex = float2(p.z, frac(c.z) + emis * 2.0 + (kind <= K_DROP ? 4.0 : 0.0)); // зерно; +2 светится; +4 дождь
    return o;
}
float vnoise(float2 x)
{
    const float2 i = floor(x), f = frac(x);
    const float2 u = f * f * (3.0 - 2.0 * f);
    const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
    const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
    const float d = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}
float4 ps_main(VSOut i) : SV_Target
{
    const uint shape = uint(i.uv.z + 0.5);
    float fl = i.ex.y;
    const bool rain = fl >= 4.0;
    fl -= rain ? 4.0 : 0.0;
    const bool emis = fl >= 2.0;
    const float seed = frac(fl);
    uint pw, ph;
    g_pos.GetDimensions(pw, ph);
    const float zs = g_pos.Load(int3(int2(i.pos.xy * g_screen.zw * float2(pw, ph)), 0)).x;
    const float dz = zs > 0.0 ? zs - i.ex.x : 1e3;
    float a;
    float puff_shade = 1.0; // net729
    float flame_t = 0.0; // net730
    if (shape == S_CROWN)
    {
        // стенки короны расходятся кверху, к краю и к концу жизни - прозрачнее
        const float w = 0.35 + 0.55 * i.uv.y;
        const float dw = (abs(i.uv.x) - w) / 0.16, dy = i.uv.y / 0.12; // pow от отрицательного - NaN
        const float wall = exp(-dw * dw);
        const float base = exp(-dy * dy) * (1.0 - abs(i.uv.x)) * 0.6;
        a = saturate(wall * (1.0 - i.uv.y) + base) * (1.0 - i.uv.w * i.uv.w) * saturate(dz / 0.03 + 0.5);
    }
    else if (shape == S_RING)
    {
        // net736: кольцо (и второе, внутреннее, в начале), к концу жизни тает
        const float d = length(i.uv.xy);
        const float t = i.uv.w;
        const float r1 = (d - 0.85) / 0.1, r2 = (d - 0.45) / 0.09;
        a = (exp(-r1 * r1) + 0.5 * exp(-r2 * r2) * saturate(1.0 - t * 1.6)) * pow(1.0 - t, 1.5) * saturate(dz / 0.05 + 0.7);
    }
    else if (shape == S_STREAK)
        a = saturate(1.0 - i.uv.x * i.uv.x) * saturate(1.0 - pow(abs(i.uv.y), 4.0)) * saturate(dz / 0.03 + 0.5);
    else if (shape == S_PUFF)
    {
        // net729 (A3): клуб - шар с клубящимся краем: шум (4 октавы) повёрнут и закручен с возрастом, край рваный;
        // свет - нормаль шара (к солнцу ярче, снизу темнее), складки темнее; видимость солнца - из сетки тумана
        const float2 cs = float2(cos(i.ex2.z), sin(i.ex2.z));
        const float2 q = float2(i.uv.x * cs.x - i.uv.y * cs.y, i.uv.x * cs.y + i.uv.y * cs.x);
        float nz = 0.0, amp = 0.5, fr = 1.3;
        [unroll] for (int o = 0; o < 4; ++o)
        {
            nz += vnoise(q * fr + seed * 37.0 + o * 7.1 + i.ex2.y * 0.6) * amp;
            amp *= 0.5;
            fr *= 2.1;
        }
        const float d = length(i.uv.xy) + (nz - 0.47) * 0.55;
        a = smoothstep(1.0, 0.35, d) * (0.55 + 0.45 * nz) * saturate(dz / 0.25);
        const float rr = saturate(dot(i.uv.xy, i.uv.xy));
        const float3 nv = normalize(float3(i.uv.x, i.uv.y, -sqrt(1.0 - rr) - 0.2));
        const float3 nw = normalize(to_world_dir(nv));
        const float face = saturate(dot(nw, g_sun.xyz) * 0.5 + 0.5);
        const float shade = (0.55 + g_sun.w * face * i.ex2.x) * (0.8 + 0.2 * saturate(nw.y + 0.5)) * (0.75 + 0.45 * nz);
        puff_shade = shade;
    }
    else if (shape == S_FLAME)
    {
        // net730 (A4): язык - сужается к кончику, колышется шумом, бегущим вверх; температура - от основания к
        // кончику и с возрастом падает (белый -> жёлтый -> оранжевый -> красный)
        const float t = i.uv.y * 0.5 + 0.5;
        const float x = i.uv.x + (vnoise(float2(i.uv.y * 2.0 - g_cam.w * 3.0, seed * 13.0)) - 0.5) * 0.7 * t;
        const float w = pow(saturate(1.0 - t), 0.6) * (0.55 + 0.45 * (1.0 - t));
        const float m = smoothstep(w, w * 0.35, abs(x)) * smoothstep(0.0, 0.12, t);
        const float n = vnoise(float2(x * 3.0, t * 4.0 - g_cam.w * 5.0) + seed * 7.0);
        flame_t = m * (1.0 - t * 0.75) * (0.7 + 0.6 * n) * (1.0 - i.uv.w * 0.6);
        a = saturate(flame_t) * saturate(dz / 0.05 + 0.5);
    }
    else
        a = smoothstep(1.0, 0.8, abs(i.uv.x) + abs(i.uv.y)) * saturate(dz / 0.01 + 0.5);
    a *= i.col.a;
    if (a <= 0.002)
        discard;
    if (g_p2.w > 0.5)
        return float4(a * 4.0, rain ? 0.0 : a * 4.0, 0, 0);
    if (shape == S_FLAME)
    {
        const float T = saturate(flame_t);
        const float3 ramp = float3(1.0, saturate(T * 1.1 - 0.1), saturate(T * 1.4 - 0.7)) * T * 1.4;
        return float4(i.col.rgb * ramp * i.col.a * saturate(dz / 0.05 + 0.5), 0.0); // прибавка
    }
    if (emis)
        return float4(i.col.rgb * a, 0.0); // прибавка
    if (rain)
    {
        // вода: свет точки x 0,35 (отражение и преломление), полупрозрачно
        const float s = saturate(a * g_p2.x);
        return float4(i.col.rgb * 0.35 * s, s * 0.5);
    }
    return float4(i.col.rgb * puff_shade * a, a);
}
)" // net723: литерал по частям - предел MSVC ~16 КБ на строку
    R"(// net730 (A4): марево - смещение кадра (в пикселях) над частицами с маревом (пламя): шум, бегущий вверх
struct HOut
{
    float4 pos : SV_Position;
    float4 uv : TEXCOORD0; // xy - угол квада, z - сила (пиксели), w - зерно
};
HOut vs_haze(uint vid : SV_VertexID, uint inst : SV_InstanceID)
{
    HOut o;
    o.pos = float4(2, 2, 2, 1);
    o.uv = 0;
    const float4 a = g_parts[inst * 3];
    if (a.w <= 0.0)
        return o;
    const float4 b = g_parts[inst * 3 + 1];
    const float4 c = g_parts[inst * 3 + 2];
    const uint kind = uint(b.w + 0.5);
    if (kind <= K_DROP)
        return o;
    const float h = kp(kind, 6).x;
    if (h <= 0.0)
        return o;
    const float r = c.x * (max(kp(kind, 2).w, 1.0) + 1.0) * 1.5;
    const float3 v = to_view(a.xyz + float3(0, r * 0.8, 0));
    if (v.z < 0.2)
        return o;
    const float age = saturate(1.0 - a.w / max(c.y, 1e-3));
    const uint cv[6] = {0, 1, 2, 2, 1, 3};
    const uint cc = cv[vid];
    const float2 k = float2((cc & 1) ? 1.0 : -1.0, (cc & 2) ? 1.0 : -1.0);
    const float3 p = v + float3(k * r, 0);
    o.pos = float4(p.x * g_proj.x, p.y * g_proj.y, 0.5 * p.z, p.z);
    o.uv = float4(k, h * g_p5.w * (1.0 - age) * 30.0 / v.z, frac(c.z)); // g_p5.w - dg_particles_haze
    return o;
}
float4 ps_haze(HOut i) : SV_Target
{
    const float d = length(i.uv.xy);
    float m = saturate(1.0 - d);
    m *= m;
    const float2 q = i.uv.xy * 2.0 + float2(i.uv.w * 17.0, -g_cam.w * 2.5);
    const float2 n = float2(vnoise(q), vnoise(q + float2(5.2, 1.3))) - 0.5;
    return float4(n * 2.0 * m * i.uv.z, 0, 0);
}
Texture2D<float2> g_haze;
Texture2D g_scene;
SamplerState g_scene_sampler;
float4 vs_full(uint id : SV_VertexID) : SV_Position
{
    const float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 ps_distort(float4 pos : SV_Position) : SV_Target
{
    const float2 off = g_haze.Load(int3(int2(pos.xy), 0));
    return g_scene.SampleLevel(g_scene_sampler, (pos.xy + off) * g_screen.zw, 0);
}
)";

struct GpuPartConstants
{
    float proj[4];
    float screen[4];
    float iv[12];
    float cam[4];
    float rain[12];
    float p[4], p2[4], p3[4], fogp[4], fallback[4];
    float p4[4], p5[4]; // net723
    float wind[4]; // net727
    float sun[4]; // net729
    float fall[4], fall2[4]; // net734
    float drip[4]; // net735
    float water[4]; // net736
    float emit[kEmitMax * 12]; // net726
    float kind[112 * 4]; // net725: виды (16 x 7 строк, net730)
    float field[96 * 4]; // net727: силовые поля (32 x 3 строки)
};

struct GpuPartState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs_spawn, cs_emit, cs_update, vs, ps;
    RefCntAutoPtr<IShader> cs_sclear, cs_scount, cs_sscan, cs_sscatter; // net729
    RefCntAutoPtr<IShader> vs_haze, ps_haze, vs_full, ps_distort; // net730: марево
    RefCntAutoPtr<IPipelineState> pso_haze, pso_distort;
    RefCntAutoPtr<IShaderResourceBinding> srb_haze, srb_distort;
    RefCntAutoPtr<ITexture> haze_tex, scene_tex;
    float haze_alive{}; // с: есть частицы с маревом
    RefCntAutoPtr<IBuffer> cb, parts, sort; // net729: sort - корзины и список клубов
    RefCntAutoPtr<IPipelineState> pso_spawn, pso_emit, pso_update, pso_draw;
    RefCntAutoPtr<IPipelineState> pso_sclear, pso_scount, pso_sscan, pso_sscatter;
    RefCntAutoPtr<IShaderResourceBinding> srb_spawn, srb_emit, srb_update, srb_draw;
    RefCntAutoPtr<IShaderResourceBinding> srb_sclear, srb_scount, srb_sscan, srb_sscatter;
    TEXTURE_FORMAT format{TEX_FORMAT_UNKNOWN};
    ITexture* rmap_tex{};
    RefCntAutoPtr<ITextureView> rmap_srv;
    unsigned head{}, hit_head{}, frame{};
    unsigned fall_head{}; // net734
    float fall_on{}; // net734: с - сколько идёт дождь частицами (столб заполняется в первую секунду)
    RefCntAutoPtr<IShader> cs_fall, cs_drip; // net735: капель
    RefCntAutoPtr<IPipelineState> pso_fall, pso_drip;
    RefCntAutoPtr<IShaderResourceBinding> srb_fall, srb_drip;
    RefCntAutoPtr<ITexture> dummy_rmap; // net734: карты дождя нет - заглушка 1x1 (у прохода движения она нужна всегда)
    RefCntAutoPtr<ITexture> water_tex; // net736: карта воды RG32F (с ЦП каждый кадр в дождь)
    unsigned water_dim{};
    float alive{}; // сек: пока > 0 - частицы ещё живы (дождь кончился, попаданий нет - доиграть)
};
GpuPartState g_gpup;

bool gpup_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kGpuPartSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = type;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader 'gpu particles %s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make(SHADER_TYPE_COMPUTE, "cs_spawn", g_gpup.cs_spawn) || !make(SHADER_TYPE_COMPUTE, "cs_emit", g_gpup.cs_emit) ||
        !make(SHADER_TYPE_COMPUTE, "cs_update", g_gpup.cs_update) || !make(SHADER_TYPE_VERTEX, "vs_main", g_gpup.vs) ||
        !make(SHADER_TYPE_PIXEL, "ps_main", g_gpup.ps) || !make(SHADER_TYPE_COMPUTE, "cs_sort_clear", g_gpup.cs_sclear) ||
        !make(SHADER_TYPE_COMPUTE, "cs_sort_count", g_gpup.cs_scount) ||
        !make(SHADER_TYPE_COMPUTE, "cs_sort_scan", g_gpup.cs_sscan) ||
        !make(SHADER_TYPE_COMPUTE, "cs_sort_scatter", g_gpup.cs_sscatter) ||
        !make(SHADER_TYPE_VERTEX, "vs_haze", g_gpup.vs_haze) || !make(SHADER_TYPE_PIXEL, "ps_haze", g_gpup.ps_haze) ||
        !make(SHADER_TYPE_VERTEX, "vs_full", g_gpup.vs_full) || !make(SHADER_TYPE_PIXEL, "ps_distort", g_gpup.ps_distort) ||
        !make(SHADER_TYPE_COMPUTE, "cs_fall", g_gpup.cs_fall) || !make(SHADER_TYPE_COMPUTE, "cs_drip", g_gpup.cs_drip))
        return false;
    {
        TextureDesc td; // net734
        td.Name = "dg gpu particles dummy rain map";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = td.Height = 1;
        td.Format = TEX_FORMAT_R32_FLOAT;
        td.BindFlags = BIND_SHADER_RESOURCE;
        const float one = 1.f;
        TextureSubResData sub{&one, 4};
        TextureData data{&sub, 1};
        dev->CreateTexture(td, &data, &g_gpup.dummy_rmap);
    }
    BufferDesc bd;
    bd.Name = "dg gpu particles constants";
    bd.Size = sizeof(GpuPartConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_gpup.cb);
    BufferDesc pd;
    pd.Name = "dg gpu particles";
    pd.Size = kGpuParts * 48;
    pd.Usage = USAGE_DEFAULT;
    pd.BindFlags = BIND_UNORDERED_ACCESS | BIND_SHADER_RESOURCE;
    pd.Mode = BUFFER_MODE_STRUCTURED;
    pd.ElementByteStride = 16;
    std::vector<float> zero(kGpuParts * 12, 0.f); // срок 0 - все мертвы
    BufferData init{zero.data(), pd.Size};
    dev->CreateBuffer(pd, &init, &g_gpup.parts);
    BufferDesc sd; // net729: 513 + 8192 uint
    sd.Name = "dg gpu particles sort";
    sd.Size = (513 + 8192 + 1) * 4; // net735: + счётчик капели
    sd.Usage = USAGE_DEFAULT;
    sd.BindFlags = BIND_UNORDERED_ACCESS | BIND_SHADER_RESOURCE;
    sd.Mode = BUFFER_MODE_STRUCTURED;
    sd.ElementByteStride = 4;
    std::vector<u32> zs((513 + 8192 + 1), 0u);
    BufferData sinit{zs.data(), sd.Size};
    dev->CreateBuffer(sd, &sinit, &g_gpup.sort);
    if (!g_gpup.cb || !g_gpup.parts || !g_gpup.sort)
        return false;
    const auto comp = [&](IShader* cs, const char* name, RefCntAutoPtr<IPipelineState>& pso,
                          RefCntAutoPtr<IShaderResourceBinding>& srb) {
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = name;
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.pCS = cs;
        dev->CreateComputePipelineState(pci, &pso);
        if (!pso)
            return false;
        pso->CreateShaderResourceBinding(&srb, true);
        if (!srb)
            return false;
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGSplash"))
            v->Set(g_gpup.cb);
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_rw"))
            v->Set(g_gpup.parts->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_parts")) // net729
            v->Set(g_gpup.parts->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_sort"))
            v->Set(g_gpup.sort->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        return true;
    };
    return comp(g_gpup.cs_spawn, "dg gpu particles spawn", g_gpup.pso_spawn, g_gpup.srb_spawn) &&
        comp(g_gpup.cs_emit, "dg gpu particles emit", g_gpup.pso_emit, g_gpup.srb_emit) &&
        comp(g_gpup.cs_update, "dg gpu particles update", g_gpup.pso_update, g_gpup.srb_update) &&
        comp(g_gpup.cs_fall, "dg gpu particles rain fall", g_gpup.pso_fall, g_gpup.srb_fall) &&
        comp(g_gpup.cs_drip, "dg gpu particles rain drip", g_gpup.pso_drip, g_gpup.srb_drip) &&
        comp(g_gpup.cs_sclear, "dg gpu particles sort clear", g_gpup.pso_sclear, g_gpup.srb_sclear) &&
        comp(g_gpup.cs_scount, "dg gpu particles sort count", g_gpup.pso_scount, g_gpup.srb_scount) &&
        comp(g_gpup.cs_sscan, "dg gpu particles sort scan", g_gpup.pso_sscan, g_gpup.srb_sscan) &&
        comp(g_gpup.cs_sscatter, "dg gpu particles sort scatter", g_gpup.pso_sscatter, g_gpup.srb_sscatter);
}

bool gpup_pso(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (g_gpup.pso_draw && g_gpup.format == format)
        return true;
    g_gpup.pso_draw.Release();
    g_gpup.srb_draw.Release();
    g_gpup.pso_haze.Release(); // net730
    g_gpup.srb_haze.Release();
    g_gpup.pso_distort.Release();
    g_gpup.srb_distort.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg gpu particles draw";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.RasterizerDesc.DepthClipEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // предумноженное: цвет + кадр x (1 - покрытие); искры - альфа 0 (прибавка)
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_INV_SRC_ALPHA;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_gpup.vs;
    pci.pPS = g_gpup.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    SamplerDesc lin;
    lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
    lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_VERTEX, "g_plight", lin}};
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    dev->CreateGraphicsPipelineState(pci, &g_gpup.pso_draw);
    if (!g_gpup.pso_draw)
        return false;
    g_gpup.pso_draw->CreateShaderResourceBinding(&g_gpup.srb_draw, true);
    if (!g_gpup.srb_draw)
        return false;
    for (SHADER_TYPE st : {SHADER_TYPE_VERTEX, SHADER_TYPE_PIXEL})
        if (IShaderResourceVariable* v = g_gpup.srb_draw->GetVariableByName(st, "DGSplash"))
            v->Set(g_gpup.cb);
    if (IShaderResourceVariable* v = g_gpup.srb_draw->GetVariableByName(SHADER_TYPE_VERTEX, "g_parts"))
        v->Set(g_gpup.parts->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    if (IShaderResourceVariable* v = g_gpup.srb_draw->GetVariableByName(SHADER_TYPE_VERTEX, "g_sorted")) // net729
        v->Set(g_gpup.sort->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    // net730 (A4): марево - смещения в RG16F (прибавкой), затем кадр со смещением из копии
    {
        GraphicsPipelineStateCreateInfo h = pci;
        h.PSODesc.Name = "dg gpu particles haze";
        h.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RG16_FLOAT;
        auto& hb = h.GraphicsPipeline.BlendDesc.RenderTargets[0];
        hb.BlendEnable = True;
        hb.SrcBlend = BLEND_FACTOR_ONE;
        hb.DestBlend = BLEND_FACTOR_ONE;
        hb.SrcBlendAlpha = BLEND_FACTOR_ONE;
        hb.DestBlendAlpha = BLEND_FACTOR_ONE;
        h.pVS = g_gpup.vs_haze;
        h.pPS = g_gpup.ps_haze;
        h.PSODesc.ResourceLayout.ImmutableSamplers = nullptr;
        h.PSODesc.ResourceLayout.NumImmutableSamplers = 0;
        dev->CreateGraphicsPipelineState(h, &g_gpup.pso_haze);
        GraphicsPipelineStateCreateInfo d = pci;
        d.PSODesc.Name = "dg gpu particles distort";
        d.GraphicsPipeline.BlendDesc.RenderTargets[0].BlendEnable = False;
        d.pVS = g_gpup.vs_full;
        d.pPS = g_gpup.ps_distort;
        const ImmutableSamplerDesc ds[] = {{SHADER_TYPE_PIXEL, "g_scene", lin}};
        d.PSODesc.ResourceLayout.ImmutableSamplers = ds;
        d.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
        dev->CreateGraphicsPipelineState(d, &g_gpup.pso_distort);
        if (!g_gpup.pso_haze || !g_gpup.pso_distort)
            return false;
        g_gpup.pso_haze->CreateShaderResourceBinding(&g_gpup.srb_haze, true);
        g_gpup.pso_distort->CreateShaderResourceBinding(&g_gpup.srb_distort, true);
        if (!g_gpup.srb_haze || !g_gpup.srb_distort)
            return false;
        for (SHADER_TYPE st : {SHADER_TYPE_VERTEX, SHADER_TYPE_PIXEL})
        {
            if (IShaderResourceVariable* v = g_gpup.srb_haze->GetVariableByName(st, "DGSplash"))
                v->Set(g_gpup.cb);
            if (IShaderResourceVariable* v = g_gpup.srb_distort->GetVariableByName(st, "DGSplash"))
                v->Set(g_gpup.cb);
        }
        if (IShaderResourceVariable* v = g_gpup.srb_haze->GetVariableByName(SHADER_TYPE_VERTEX, "g_parts"))
            v->Set(g_gpup.parts->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    }
    g_gpup.format = format;
    return true;
}

ITextureView* gpup_rmap_view(ITexture* t)
{
    if (t != g_gpup.rmap_tex)
    {
        g_gpup.rmap_srv.Release();
        g_gpup.rmap_tex = t;
        const TextureDesc& d = t->GetDesc();
        TextureViewDesc vd;
        vd.Name = "dg gpu particles rain map";
        vd.ViewType = TEXTURE_VIEW_SHADER_RESOURCE;
        vd.TextureDim = RESOURCE_DIM_TEX_2D;
        vd.Format = d.Format == TEX_FORMAT_R32_TYPELESS || d.Format == TEX_FORMAT_D32_FLOAT ? TEX_FORMAT_R32_FLOAT :
            d.Format == TEX_FORMAT_R16_TYPELESS || d.Format == TEX_FORMAT_D16_UNORM ? TEX_FORMAT_R16_UNORM :
                                                                                  TEX_FORMAT_R24_UNORM_X8_TYPELESS;
        vd.MostDetailedMip = 0;
        vd.NumMipLevels = 1;
        t->CreateView(vd, &g_gpup.rmap_srv);
        if (!g_gpup.rmap_srv)
            Msg("! dg: gpu particles - no view of the rain map (format %u)", unsigned(d.Format));
    }
    return g_gpup.rmap_srv;
}
} // namespace

bool gpu_particles(const GpuParticleInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return false;
    const bool spawn = in.rain > 0.02f && in.rate > 0.f && in.strength > 0.f && in.rain_map;
    const bool falling = in.rain > 0.02f && in.fall_count > 0.f && in.rain_map; // net734
    // net735: капель - в дождь и после (по мокрости)
    const float drip_k = std::max(std::clamp(in.rain, 0.f, 1.f), std::clamp(in.wet, 0.f, 1.f) * 0.35f);
    const bool dripping = in.rain_map && in.drip_rate > 0.f && drip_k > 0.02f;
    // net726: запросы рождения - попадания (по видам класса, число от размера следа) и постоянные источники
    static float req[kEmitMax * 12];
    unsigned emits = 0, total = 0;
    const auto add = [&](const float* p, const float* d, float kind, unsigned count) {
        if (!count || emits >= kEmitMax || kind < 2.f)
            return;
        count = std::min(count, 64u);
        float* q = &req[emits * 12];
        q[0] = p[0], q[1] = p[1], q[2] = p[2], q[3] = float(count);
        q[4] = d[0], q[5] = d[1], q[6] = d[2], q[7] = kind;
        q[8] = float(total), q[9] = q[10] = q[11] = 0.f;
        if (in.kinds && in.kinds[unsigned(kind) * 28 + 24] > 0.f) // net730: вид с маревом - проход марева 3 с
            g_gpup.haze_alive = 3.f;
        total += count;
        ++emits;
    };
    if (in.hits && in.hit_scale > 0.f && in.classes)
        for (unsigned h = 0; h < in.hit_count; ++h)
        {
            const float* e = in.hits + h * 8;
            const unsigned cls = std::min(unsigned(e[7] + 0.5f), 7u);
            const float mult = std::clamp(e[3] / 0.08f, 0.5f, 4.f) * in.hit_scale;
            const float* row = in.classes + cls * 8;
            static const unsigned caps[3] = {48, 32, 16};
            for (unsigned k = 0; k < 3; ++k)
                if (row[k * 2] >= 2.f && row[k * 2 + 1] > 0.f)
                    add(e, e + 4, row[k * 2], std::min(unsigned(row[k * 2 + 1] * mult), caps[k]));
        }
    if (in.streams) // net726 (A1): постоянные источники - по 8 float: точка, число; направление, вид
        for (unsigned h = 0; h < in.stream_count; ++h)
        {
            const float* e = in.streams + h * 8;
            add(e, e + 4, e[7], unsigned(e[3]));
        }
    if (spawn || emits || falling || dripping)
        g_gpup.alive = 4.5f; // самый долгий срок частицы (пыль 4 с)
    else if ((g_gpup.alive -= in.dt) <= 0.f)
        return false; // рождать нечего и всё доиграно
    if (!g_gpup.tried)
    {
        g_gpup.tried = true;
        g_gpup.ok = gpup_create(dev);
        Msg("%s dg: pass gpu particles %s", g_gpup.ok ? "*" : "!", g_gpup.ok ? "ready" : "failed");
    }
    if (!g_gpup.ok)
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    if (!color || !position || !gpup_pso(dev, color->GetDesc().Format))
        return false;
    ITexture* rmap = spawn ? reg->find(in.rain_map) : nullptr;
    ITextureView* rmap_srv = rmap ? gpup_rmap_view(rmap) : nullptr;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    ITexture* plt = fog_plight_texture();
    if (!plt)
        plt = fog_indoor_texture(false); // заглушка 3D (свет сетки не читается: g_fogp.z = 0)
    if (!rtv || !plt)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_gpu_particles");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    // групп брызг: частота (1/м²/с) x площадь сектора x шаг x дождь; не больше 1/4 кольца за 0,7 с жизни
    const float dt = std::clamp(in.dt, 0.f, 0.1f);
    const float sector = std::min(2.f * std::atan(1.f / std::max(in.proj[0], 0.05f)) * 1.15f, 6.2831853f);
    const float area = 0.5f * sector * in.distance * in.distance;
    static float carry = 0.f;
    float want = rmap_srv ? in.rate * area * dt * std::clamp(in.rain, 0.f, 1.f) + carry : 0.f;
    const unsigned cap = kRainParts / 4 / 48;
    unsigned groups = std::min(unsigned(want), cap);
    carry = groups < cap ? want - float(groups) : 0.f;
    {
        void* p = nullptr;
        ctx->MapBuffer(g_gpup.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        auto& c = *static_cast<GpuPartConstants*>(p);
        std::memset(&c, 0, sizeof(c));
        c.proj[0] = in.proj[0];
        c.proj[1] = in.proj[1];
        const TextureDesc& cd = color->GetDesc();
        c.screen[0] = float(cd.Width);
        c.screen[1] = float(cd.Height);
        c.screen[2] = 1.f / float(cd.Width);
        c.screen[3] = 1.f / float(cd.Height);
        std::memcpy(c.iv, in.inv_view, sizeof(c.iv));
        c.cam[0] = in.cam[0];
        c.cam[1] = in.cam[1];
        c.cam[2] = in.cam[2];
        c.cam[3] = in.time;
        std::memcpy(c.rain, in.rain_proj, sizeof(c.rain));
        c.p[0] = float(groups);
        c.p[1] = std::max(in.distance, 1.f);
        c.p[2] = dt;
        c.p[3] = std::clamp(in.rain, 0.f, 1.f);
        c.p2[0] = in.strength;
        c.p2[1] = std::max(in.size, 0.1f);
        c.p2[2] = float(g_gpup.head);
        c.p2[3] = float(in.debug);
        c.p3[0] = float(kRainParts);
        c.p3[1] = float(g_gpup.frame++);
        c.p3[2] = sector;
        c.p3[3] = std::atan2(in.view_dir[0], in.view_dir[2]);
        if (fog_plight_texture() && in.fog_k > 0.f)
        {
            c.fogp[0] = in.fog_near;
            c.fogp[1] = in.fog_k;
            c.fogp[2] = 1.f;
        }
        c.fallback[0] = in.fallback[0];
        c.fallback[1] = in.fallback[1];
        c.fallback[2] = in.fallback[2];
        c.p4[0] = float(g_gpup.hit_head);
        c.p4[1] = float(kRainParts);
        c.p4[2] = float(kHitParts);
        c.p4[3] = float(emits);
        std::memcpy(c.emit, req, sizeof(float) * 12 * emits);
        c.p5[0] = in.hit_scale;
        c.p5[1] = float(kGpuParts);
        c.p5[2] = float(std::min(in.field_count, 32u)); // net727
        c.p5[3] = in.haze; // net730
        std::memcpy(c.wind, in.wind, sizeof(c.wind));
        std::memcpy(c.sun, in.sun, sizeof(c.sun)); // net729
        // net734 (C): падающий дождь - размер и скорость от силы (морось - мелко и медленно, ливень - крупно и быстро);
        // держим fall_count x дождь капель: рождаем столько, сколько уходит за кадр (срок ~ 13 м / скорость)
        if (falling)
        {
            const float rain = std::clamp(in.rain, 0.f, 1.f);
            const float speed = 4.5f + 4.5f * rain;
            const float target = std::min(in.fall_count * rain, float(kFallParts) * 0.9f);
            static float fcarry = 0.f;
            const float fwant = target * dt / (13.f / speed) + fcarry;
            unsigned n = unsigned(fwant);
            fcarry = fwant - float(n);
            const bool fill = g_gpup.fall_on < 0.05f;
            if (fill)
                n = unsigned(target);
            n = std::min(n, kFallParts / 4);
            g_gpup.fall_on += dt;
            c.fall[0] = (0.0004f + 0.001f * rain) * in.fall_size;
            c.fall[1] = speed;
            c.fall[2] = float(n);
            c.fall[3] = float(g_gpup.fall_head);
            c.fall2[3] = 1.f;
            c.fall2[2] = fill ? 1.f : 0.f;
            g_gpup.fall_head = (g_gpup.fall_head + n) % kFallParts;
        }
        else
            g_gpup.fall_on = 0.f;
        c.fall2[0] = float(kRainParts + kHitParts);
        c.fall2[1] = float(kFallParts - 4096); // net735: последние 4096 - капель
        c.fall2[3] = in.rain_map ? 1.f : 0.f;
        if (in.water && in.water_w) // net736
        {
            c.water[0] = in.water_origin[0];
            c.water[1] = in.water_origin[1];
            c.water[2] = 1.f / (float(in.water_w) * in.water_cell);
            c.water[3] = 1.f;
        }
        if (dripping)
        {
            c.drip[0] = std::min(in.drip_rate * drip_k, 8192.f);
            c.drip[1] = float(kRainParts + kHitParts + kFallParts - 4096);
            c.drip[2] = 0.0011f * in.fall_size;
            c.drip[3] = std::clamp(0.15f + 0.45f * drip_k, 0.f, 1.f);
        }
        if (in.fields && in.field_count)
            std::memcpy(c.field, in.fields, sizeof(float) * 12 * std::min(in.field_count, 32u));
        if (in.kinds) // net725
            std::memcpy(c.kind, in.kinds, sizeof(c.kind));
        ctx->UnmapBuffer(g_gpup.cb, MAP_WRITE);
    }
    ITextureView* pos_srv = position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    // движение, затем рождение (новые - с места, без шага)
    ITextureView* rmap_any = rmap_srv ? rmap_srv : g_gpup.dummy_rmap->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE); // net734
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_update);
    if (IShaderResourceVariable* v = g_gpup.srb_update->GetVariableByName(SHADER_TYPE_COMPUTE, "g_pos"))
        v->Set(pos_srv);
    if (IShaderResourceVariable* v = g_gpup.srb_update->GetVariableByName(SHADER_TYPE_COMPUTE, "g_rmap"))
        v->Set(rmap_any);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_update, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(kGpuParts + 63) / 64, 1, 1});
    // net736: карта воды для кругов (иначе заглушка - та же 1x1, круги выкл: g_water.w = 0)
    ITextureView* wmap_srv = g_gpup.dummy_rmap->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    if (in.water && in.water_w && groups)
    {
        if (!g_gpup.water_tex || g_gpup.water_dim != in.water_w)
        {
            g_gpup.water_tex.Release();
            TextureDesc td;
            td.Name = "dg gpu particles water map";
            td.Type = RESOURCE_DIM_TEX_2D;
            td.Width = td.Height = in.water_w;
            td.Format = TEX_FORMAT_RG32_FLOAT;
            td.Usage = USAGE_DEFAULT;
            td.BindFlags = BIND_SHADER_RESOURCE;
            dev->CreateTexture(td, nullptr, &g_gpup.water_tex);
            g_gpup.water_dim = in.water_w;
        }
        if (g_gpup.water_tex)
        {
            Box box{0, in.water_w, 0, in.water_w};
            TextureSubResData sub{in.water, Uint64(in.water_w) * 8};
            (::xray::render::dg::state_foreign(), ctx)->UpdateTexture(g_gpup.water_tex, 0, 0, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            wmap_srv = g_gpup.water_tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        }
    }
    if (groups && rmap_srv)
    {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_spawn);
        if (IShaderResourceVariable* v = g_gpup.srb_spawn->GetVariableByName(SHADER_TYPE_COMPUTE, "g_wmap")) // net736
            v->Set(wmap_srv);
        if (IShaderResourceVariable* v = g_gpup.srb_spawn->GetVariableByName(SHADER_TYPE_COMPUTE, "g_pos"))
            v->Set(pos_srv);
        if (IShaderResourceVariable* v = g_gpup.srb_spawn->GetVariableByName(SHADER_TYPE_COMPUTE, "g_rmap"))
            v->Set(rmap_srv);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_spawn, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{(groups + 63) / 64, 1, 1});
        g_gpup.head = (g_gpup.head + groups * 4) % kRainParts;
    }
    if (falling && rmap_srv) // net734 (C)
    {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_fall);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_fall, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{(kFallParts / 4 + 63) / 64, 1, 1});
    }
    if (dripping && rmap_srv) // net735
    {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_drip);
        if (IShaderResourceVariable* v = g_gpup.srb_drip->GetVariableByName(SHADER_TYPE_COMPUTE, "g_rmap"))
            v->Set(rmap_srv);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_drip, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{(Uint32(std::min(in.drip_rate, 8192.f)) + 63) / 64, 1, 1});
    }
    if (emits)
    {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_emit);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_emit, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{emits, 1, 1});
        g_gpup.hit_head = (g_gpup.hit_head + total) % kHitParts;
    }
    // net729 (A3): клубы по глубине - корзины (256, лог. шаг 0,25..~250 м), дальние первыми; до 8192 клубов
    {
        const auto run = [&](IPipelineState* pso, IShaderResourceBinding* srb, Uint32 groups_x) {
            (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(pso);
            (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            ctx->DispatchCompute(DispatchComputeAttribs{groups_x, 1, 1});
        };
        run(g_gpup.pso_sclear, g_gpup.srb_sclear, (513 + 63) / 64);
        run(g_gpup.pso_scount, g_gpup.srb_scount, (kGpuParts + 63) / 64);
        run(g_gpup.pso_sscan, g_gpup.srb_sscan, 1);
        run(g_gpup.pso_sscatter, g_gpup.srb_sscatter, (kGpuParts + 63) / 64);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_draw);
    if (IShaderResourceVariable* v = g_gpup.srb_draw->GetVariableByName(SHADER_TYPE_PIXEL, "g_pos"))
        v->Set(pos_srv);
    if (IShaderResourceVariable* v = g_gpup.srb_draw->GetVariableByName(SHADER_TYPE_VERTEX, "g_plight"))
        v->Set(plt->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_draw, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 6;
    da.NumInstances = kGpuParts + 8192; // net729: все, затем клубы по порядку
    ctx->Draw(da);
    // net730 (A4): марево - пока живы частицы с маревом (пламя): смещения в RG16F, копия кадра, кадр со смещением
    if (g_gpup.haze_alive > 0.f && in.haze > 0.f)
    {
        g_gpup.haze_alive -= dt;
        const TextureDesc& cd = color->GetDesc();
        if (!g_gpup.haze_tex || g_gpup.haze_tex->GetDesc().Width != cd.Width || g_gpup.haze_tex->GetDesc().Height != cd.Height ||
            !g_gpup.scene_tex || g_gpup.scene_tex->GetDesc().Format != cd.Format)
        {
            g_gpup.haze_tex.Release();
            g_gpup.scene_tex.Release();
            TextureDesc hd;
            hd.Name = "dg gpu particles haze";
            hd.Type = RESOURCE_DIM_TEX_2D;
            hd.Width = cd.Width;
            hd.Height = cd.Height;
            hd.Format = TEX_FORMAT_RG16_FLOAT;
            hd.BindFlags = BIND_RENDER_TARGET | BIND_SHADER_RESOURCE;
            dev->CreateTexture(hd, nullptr, &g_gpup.haze_tex);
            TextureDesc sd2 = hd;
            sd2.Name = "dg gpu particles scene copy";
            sd2.Format = cd.Format;
            sd2.BindFlags = BIND_SHADER_RESOURCE;
            dev->CreateTexture(sd2, nullptr, &g_gpup.scene_tex);
        }
        if (g_gpup.haze_tex && g_gpup.scene_tex)
        {
            ITextureView* hrtv = g_gpup.haze_tex->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
            (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &hrtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            const float zero[4] = {0, 0, 0, 0};
            ctx->ClearRenderTarget(hrtv, zero, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_haze);
            (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_haze, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            DrawAttribs hda;
            hda.NumVertices = 6;
            hda.NumInstances = kGpuParts;
            ctx->Draw(hda);
            (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
            CopyTextureAttribs cp(color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_gpup.scene_tex,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            (::xray::render::dg::state_foreign(), ctx)->CopyTexture(cp);
            (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gpup.pso_distort);
            if (IShaderResourceVariable* v = g_gpup.srb_distort->GetVariableByName(SHADER_TYPE_PIXEL, "g_haze"))
                v->Set(g_gpup.haze_tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            if (IShaderResourceVariable* v = g_gpup.srb_distort->GetVariableByName(SHADER_TYPE_PIXEL, "g_scene"))
                v->Set(g_gpup.scene_tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gpup.srb_distort, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            DrawAttribs fda;
            fda.NumVertices = 3;
            ctx->Draw(fda);
        }
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_gpu_particles", frame_census::now_ns() - t0);
    return true;
}

// net491: объёмный туман на фрокселях (dg_plan 3.4, Frostbite 2015). Сетка 160x90x64 в пирамиде вида, срезы по
// экспоненте от near до far. Проход 1 (cs_inject): в ячейке плотность (высотный спад от камеры) и свет - солнце с
// тенью каскадов (массив rt_smap_depth, тот же xform, что у карты) по фазе Хеньи-Гринстейна + окружающий. Проход 2
// (cs_integrate): вдоль луча вида - накопленное рассеяние и пропускание (Frostbite: интеграл по срезу аналитически).
// Итог - 3D-текстура RGBA16F; сборка 1 (combine_1.ps, s_dg_fog) - цвет * a + rgb до тонмапа
namespace
{
constexpr char kFogSource[] = R"(
cbuffer DGFog
{
    float4 g_inv_view[4]; // строки Fmatrix: вид -> мир
    float4 g_shadow[16];  // 4 каскада по 4 строки: мир -> uv (xy) и глубина карты (z)
    float4 g_proj;        // _11, _22, _31, _32
    float4 g_sun_dir;     // xyz - направление лучей солнца (мир), w - число каскадов
    float4 g_sun_color;   // rgb, w - сила
    float4 g_ambient;     // rgb (уже со своей силой)
    float4 g_p;           // x - плотность (1/м), y - спад по высоте (1/м), z - анизотропия g, w - дрожание среза 0..1
    float4 g_p2;          // x - near, y - far, z - ln(far/near), w - высота камеры
    float4 g_prev_view[4]; // net498: мир -> вид прошлого кадра (строки Fmatrix)
    float4 g_prev_vp[4];   // net498: мир -> отсечение прошлого кадра (без дрожания)
    float4 g_hist;         // net498: x - история есть, y - доля нового кадра; net515: z - источников, w - их сила
    float4 g_noise;        // net501: xyz - сдвиг ветром (м), w - 1/размер клочьев (1/м)
    float4 g_noise2;       // net501: x - сила шума (0..1)
    float4 g_grid;         // net517: xy - сетка по экрану (ячеек), zw - дрожание ячейки по кадрам (-0,5..0,5)
    float4 g_dbg;          // net518: x - отладка (1 - только тень солнца: белый свет x видимость, плотность ровная);
                           // net522: y - доля изотропного рассеяния (0..1); net525: z - рассеяние на каплях дождя (1/м)
    float4 g_indoor;       // net523: xyz - угол карты «под крышей» (мир, м), w - 1 / (размер карты, м) по x и z
    float4 g_indoor2;      // net523: x - 1/(высота карты, м), y - пыль x, z - свет неба x, w - карта есть (1/0)
    float4 g_lsm_m[16];    // net526: 4 слоя по 4 строки - мир -> отсечение прожектора (тень в тумане)
    float4 g_dust[32];     // net544: облака пыли от попаданий - xyz центр, w радиус (м)
    float4 g_dust_k[8];    // net544: плотность облака (1/м), по 4 на строку; число облаков - g_dbg.w
    float4 g_cshadow;      // net559: тень облаков - xy центр карты (мир xz, м), z 1/размер (1/м), w сила (0 - нет)
    float4 g_epi_flag;     // net583: x - солнце в тумане считает эпиполярный проход (сетка - без солнца)
    float4 g_mist;         // net643: дымка над водой - xy угол карты воды (мир xz), z 1/размер (1/м), w плотность (1/м)
    float4 g_mist2;        // net643: x - 1/толщина слоя (1/м), y - карта есть
    float4 g_move;         // net737: подвижный туман - xyz угол объёма (мир, м), w - 1/размер по xz (1/м)
    float4 g_move2;        // net737: x - 1/высота объёма (1/м), y - объём есть (1/0)
};
Texture3D<float4> g_move_map; // net737: смещение клочьев (xyz, м) и добавка плотности (w) - cs_move
SamplerState g_move_map_sampler;
Texture2D<float2> g_water; // net643: покрытие водой и высота x покрытие по ячейкам ~4 м
SamplerState g_water_sampler;
Texture2D<float> g_cloud_sh; // net559: карта тени облаков (cs_cshadow) - лучи в разрывах облаков
SamplerState g_cloud_sh_sampler;
Texture2DArray<float> g_lsm; // net526: тени прожекторов, 512x512 x 4 (глубина карты, как в rt_smap_depth)
SamplerComparisonState g_lsm_sampler;
Texture2DArray<float> g_smap;
SamplerComparisonState g_smap_sampler;
RWTexture3D<float4> g_out;
RWTexture3D<float4> g_plight; // net718: свет ячейки для частиц (без плотности и фазы, солнце и при эпиполярных лучах)
Texture3D<float4> g_in;
Texture3D<float4> g_prev; // net498: ячейки прошлого кадра
Texture3D<float> g_indoor_map; // net523: доля «под крышей» по ячейкам ~4 м вокруг камеры (0 - открыто, 1 - крыша)
SamplerState g_indoor_map_sampler;
StructuredBuffer<float4> g_lights; // net515: по источнику 3 строки - позиция и дальность, направление и cos конуса, цвет
SamplerState g_prev_sampler;

#define kGrid uint3(uint(g_grid.x), uint(g_grid.y), 64u) // net517: по экрану - dg_fog_res, срезов 64

float3 xf_point(float4 m[4], float3 v) { return (v.x * m[0] + v.y * m[1] + v.z * m[2] + m[3]).xyz; }

// net559: пропускание облаков к свету в точке мира (карта прошлого кадра; у края карты - 1)
float cloud_vis(float3 w)
{
    if (g_cshadow.w <= 0.0)
        return 1.0;
    const float2 uv = (w.xz - g_cshadow.xy) * g_cshadow.z + 0.5;
    const float edge = saturate(min(min(uv.x, uv.y), min(1.0 - uv.x, 1.0 - uv.y)) * 10.0);
    return lerp(1.0, g_cloud_sh.SampleLevel(g_cloud_sh_sampler, uv, 0), edge);
}

float sun_vis(float3 w)
{
    const float cv = cloud_vis(w); // net559: лучи в разрывах облаков
    const uint n = uint(g_sun_dir.w);
    [loop] for (uint c = 0; c < n; ++c)
    {
        float4 m[4] = { g_shadow[c * 4 + 0], g_shadow[c * 4 + 1], g_shadow[c * 4 + 2], g_shadow[c * 4 + 3] };
        float3 s = xf_point(m, w);
        if (all(s.xy > 0.01) && all(s.xy < 0.99) && s.z > 0.0 && s.z < 1.0)
            return g_smap.SampleCmpLevelZero(g_smap_sampler, float3(s.xy, float(c)), s.z - 0.0015) * cv;
    }
    return cv;
}

float slice_z(float s) { return g_p2.x * exp(s / float(kGrid.z) * g_p2.z); }

// net501: шум значений в мире (хеш без текстуры), 3 октавы - клочья тумана
float hash13(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return frac((p.x + p.y) * p.z);
}

float vnoise(float3 x)
{
    float3 i = floor(x);
    float3 f = frac(x);
    f = f * f * (3.0 - 2.0 * f);
    float a = lerp(hash13(i + float3(0, 0, 0)), hash13(i + float3(1, 0, 0)), f.x);
    float b = lerp(hash13(i + float3(0, 1, 0)), hash13(i + float3(1, 1, 0)), f.x);
    float c = lerp(hash13(i + float3(0, 0, 1)), hash13(i + float3(1, 0, 1)), f.x);
    float d = lerp(hash13(i + float3(0, 1, 1)), hash13(i + float3(1, 1, 1)), f.x);
    return lerp(lerp(a, b, f.y), lerp(c, d, f.y), f.z);
}

float fog_noise(float3 w)
{
    // клочья сплюснуты по высоте (туман стелется), октавы сносит быстрее - мелкое «кипит»
    float3 p = (w - g_noise.xyz) * g_noise.w * float3(1.0, 2.5, 1.0);
    float n = 0.5 * vnoise(p);
    n += 0.25 * vnoise(p * 2.03 - g_noise.xyz * g_noise.w * 0.5);
    n += 0.125 * vnoise(p * 4.07 + 17.0);
    return n / 0.875;
}

// net737 (D1): подвижный туман - смещение клочьев (xyz, м) и добавка плотности (w: -0,95..2) у тел и аномалий;
// вне объёма и у его края (4 ячейки) - 0
float4 fog_move(float3 w)
{
    if (g_move2.y < 0.5)
        return 0;
    const float3 uvw = float3((w.x - g_move.x) * g_move.w, (w.y - g_move.y) * g_move2.x, (w.z - g_move.z) * g_move.w);
    if (any(uvw <= 0.0) || any(uvw >= 1.0))
        return 0;
    const float3 e = min(uvw, 1.0 - uvw) * float3(16.0, 4.0, 16.0);
    return g_move_map.SampleLevel(g_move_map_sampler, uvw, 0) * saturate(min(min(e.x, e.y), e.z));
}

)"
// net643: литерал > 16 КБ (C2026 - MSVC обрезает) - на два куска
R"(
[numthreads(8, 8, 1)]
void cs_inject(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= kGrid))
        return;
    // net517: точка ячейки дрожит по кадрам (Хальтон 2, 3) - накопление (net498) усредняет ячейку, тени листвы
    // в лучах без ступенек и мерцания
    float2 uv = (float2(id.xy) + 0.5 + g_grid.zw) / float2(kGrid.xy);
    float z = slice_z(float(id.z) + g_p.w);
    float2 n = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float3 pv = float3((n.x - g_proj.z) / g_proj.x, (n.y - g_proj.w) / g_proj.y, 1.0) * z;
    float3 w = xf_point(g_inv_view, pv);
    float h = w.y - g_p2.w;
    float dens = g_p.x * exp(-g_p.y * clamp(h, -20.0, 200.0));
    // net523: локальный туман помещений - в ячейках под крышей плотность не спадает с высотой (второй этаж, цех на
    // холме) и гуще (пыль), свет неба в воздухе слабее; снаружи - как было
    float indoor = 0.0;
    if (g_indoor2.w > 0.5)
    {
        const float3 iuvw = float3((w.x - g_indoor.x) * g_indoor.w, (w.y - g_indoor.y) * g_indoor2.x,
                                   (w.z - g_indoor.z) * g_indoor.w);
        if (all(iuvw > 0.0) && all(iuvw < 1.0))
            indoor = g_indoor_map.SampleLevel(g_indoor_map_sampler, iuvw, 0);
        dens = lerp(dens, g_p.x, indoor) * lerp(1.0, g_indoor2.y, indoor);
    }
    // net544: пыль от попаданий по стенам - облака растут и оседают (CPU); в помещении гуще, снаружи сносит
    {
        const uint nd = uint(g_dbg.w + 0.5);
        float extra = 0.0;
        [loop] for (uint di = 0; di < nd; ++di)
        {
            const float4 dp = g_dust[di];
            const float3 dv = w - dp.xyz;
            const float q = dot(dv, dv) / max(dp.w * dp.w, 1e-4);
            if (q < 1.0)
                extra += g_dust_k[di >> 2][di & 3] * (1.0 - q) * (1.0 - q);
        }
        dens += extra * indoor; // net598: пыль от попаданий - только в помещении (снаружи было x0,35 - слишком много)
    }
    // net643: дымка над водой - слой у поверхности воды (спад по высоте над ней), у берега - по покрытию; утром
    // (сила - по условиям росы, CPU). Шум ниже делает её клочьями
    float mist_d = 0.0; // net649: доля дымки - ей свой свет (иначе тёмная стена над водой)
    if (g_mist2.y > 0.5 && g_mist.w > 0.0)
    {
        const float2 wuv = (w.xz - g_mist.xy) * g_mist.z;
        if (all(wuv > 0.0) && all(wuv < 1.0))
        {
            const float2 wm = g_water.SampleLevel(g_water_sampler, wuv, 0);
            if (wm.x > 0.01)
            {
                const float rel = w.y - wm.y / wm.x;
                // net649: под поверхностью воды дымки нет (было - полная: взгляд сквозь воду на дно шёл через
                // «туман», тёмная стена у воды)
                mist_d = g_mist.w * wm.x * exp(-max(rel, 0.0) * g_mist2.x) * (1.0 - indoor) * saturate(rel * 4.0 + 1.0);
                dens += mist_d;
            }
        }
    }
    // net737: подвижный туман - клочья сдвинуты (тело раздвинуло, аномалия закрутила), плотность - дыра или сгусток
    const float4 mv = fog_move(w);
    // net501: неоднородность - среднее сохраняется (шум вокруг 0,5), при силе 1 клочья до нуля
    if (g_noise2.x > 0.0)
    {
        const float nk = max(1.0 + g_noise2.x * 2.0 * (fog_noise(w - mv.xyz) - 0.5) * 1.6, 0.0);
        dens *= nk;
        mist_d *= nk;
    }
    {
        const float mk = max(1.0 + mv.w, 0.0); // net737
        dens *= mk;
        mist_d *= mk;
    }
    float3 cam = g_inv_view[3].xyz;
    float3 V = normalize(w - cam);
    // фаза Хеньи-Гринстейна; угол - между взглядом и направлением НА солнце (вперёд-рассеяние при g > 0)
    float g = g_p.z;
    float cosv = dot(V, -g_sun_dir.xyz);
    float hg = (1.0 - g * g) / (4.0 * 3.14159265 * pow(max(1.0 + g * g - 2.0 * g * cosv, 1e-4), 1.5));
    // net522: чистый Хеньи-Гринстейн с g 0,6 - луч виден только против света (сбоку фаза в ~3 раза ниже изотропной);
    // у пыли и дымки есть и широкая часть - доля изотропного (dg_fog_iso): лучи из окна видны и сбоку
    const float iso = saturate(g_dbg.y);
    hg = lerp(hg, 1.0 / (4.0 * 3.14159265), iso);
    // Ламберт X-Ray без 1/pi - свет в той же шкале (x pi)
    // net583: солнце - эпиполярным проходом (резкие длинные лучи), в сетке - только окружающий и источники
    float3 light = g_sun_color.rgb * g_sun_color.w * (1.0 - g_epi_flag.x) * sun_vis(w) * hg * 3.14159265 +
                   g_ambient.rgb * lerp(1.0, g_indoor2.z, indoor); // net523
    float3 lamps = 0.0; // net525: свет источников отдельно - его рассеивает и дождь
    float3 plamp = 0.0; // net718: источники для частиц - без фазы
    // net515: источники света (фонари, лампы, фонарик) - без тени (свет через стены в тумане - известное
    // ограничение), затухание (1 - d²/R²)², у прожектора - конус с мягким краем; фаза - та же, анизотропия вдвое меньше
    {
        const uint nlights = uint(g_hist.z + 0.5);
        const float gl = g * 0.5;
        float3 lsum = 0.0;
        [loop] for (uint li = 0; li < nlights; ++li)
        {
            const float4 pr = g_lights[li * 3 + 0];
            const float3 Lv = w - pr.xyz;
            const float d2 = dot(Lv, Lv);
            const float r2 = pr.w * pr.w;
            if (d2 >= r2)
                continue;
            const float4 dc = g_lights[li * 3 + 1];
            const float3 Ld = Lv * rsqrt(max(d2, 1e-4)); // от источника к точке
            float att = 1.0 - d2 / r2;
            att *= att;
            if (dc.w > -1.5)
                att *= saturate((dot(Ld, dc.xyz) - dc.w) / max(1.0 - dc.w, 1e-3) * 4.0);
            // net526: тень прожектора (слой карты прошлого кадра) - луч не проходит сквозь стены
            const float lslot = g_lights[li * 3 + 2].w;
            if (lslot > 0.5 && att > 0.0)
            {
                const uint sl = uint(lslot - 0.5);
                const float4 lc = w.x * g_lsm_m[sl * 4 + 0] + w.y * g_lsm_m[sl * 4 + 1] + w.z * g_lsm_m[sl * 4 + 2] +
                    g_lsm_m[sl * 4 + 3];
                if (lc.w > 1e-4)
                {
                    const float3 ln = lc.xyz / lc.w;
                    const float2 luv = float2(ln.x * 0.5 + 0.5, 0.5 - ln.y * 0.5);
                    if (all(luv > 0.0) && all(luv < 1.0) && ln.z > 0.0 && ln.z < 1.0)
                        att *= g_lsm.SampleCmpLevelZero(g_lsm_sampler, float3(luv, float(sl)), ln.z - 0.0003);
                }
            }
            const float cl = dot(V, -Ld);
            const float hl = lerp((1.0 - gl * gl) / (4.0 * 3.14159265 * pow(max(1.0 + gl * gl - 2.0 * gl * cl, 1e-4), 1.5)),
                1.0 / (4.0 * 3.14159265), iso); // net522
            lsum += g_lights[li * 3 + 2].rgb * att * hl;
            plamp += g_lights[li * 3 + 2].rgb * att;
        }
        lamps = lsum * 3.14159265 * g_hist.w;
    }
    // net718: свет точки для частиц (дым, пыль, пар - освещённые плоскости): солнце с тенью каскадов и облаков x 0,5
    // (средний наклон), небо по «под крышей», источники с тенью прожекторов; шкала - как у сцены (Ламберт X-Ray без 1/pi)
    const float psv = sun_vis(w); // net719: и в альфу - видимость солнца (пылинки в лучах)
    g_plight[id] = float4(g_sun_color.rgb * psv * 0.5 + g_ambient.rgb * lerp(1.0, g_indoor2.z, indoor) * 2.0 +
        plamp * 0.5, psv);
    // net650: отладка 4 - только дымка над водой, белым (где она и какой плотности)
    if (g_dbg.x > 3.5)
    {
        dens = mist_d;
        light = 4.0;
        lamps = 0.0;
        mist_d = 0.0;
    }
    // net518: отладка - только видимость солнца по каскадам (лучи/тени в тумане видны как есть, без фазы и шума)
    else if (g_dbg.x > 2.5)
    {
        // net528: 3 - только источники (без солнца, неба и дождя), плотность ровная - видны конусы и их тени
        dens = g_p.x;
        light = 0.0;
    }
    else if (g_dbg.x > 0.5)
    {
        dens = g_p.x;
        light = sun_vis(w).xxx;
        lamps = 0.0;
        if (g_dbg.x > 1.5)
        {
            // net519: 2 - какой каскад даёт точку: красный 0, зелёный 1, синий 2, жёлтый 3, белый - ни один
            uint cf = 4;
            const uint ncas = uint(g_sun_dir.w);
            [loop] for (uint c = 0; c < ncas && cf == 4; ++c)
            {
                float4 mm[4] = { g_shadow[c * 4 + 0], g_shadow[c * 4 + 1], g_shadow[c * 4 + 2], g_shadow[c * 4 + 3] };
                float3 sc = xf_point(mm, w);
                if (all(sc.xy > 0.01) && all(sc.xy < 0.99) && sc.z > 0.0 && sc.z < 1.0)
                    cf = c;
            }
            const float3 pal4[5] = { float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1), float3(1, 1, 0), float3(1, 1, 1) };
            light = pal4[cf] * (0.25 + 0.75 * sun_vis(w));
        }
    }
    // net525: капли дождя рассеивают свет фонарей и прожекторов (луч в дождь виден), а на видимость почти не влияют -
    // добавка только к рассеянию источников, без ослабления; свет неба и солнца - по туману, как было
    // net649: дымка - капли, рассеивают свет неба сильно (белёсая): добавка окружающего x dg_fog_mist_light
    float4 v = float4(light * dens + g_ambient.rgb * (mist_d * g_mist2.z) + lamps * (dens + g_dbg.z), dens);
    // net498: накопление по кадрам - ячейка прошлого кадра по этой же точке мира (сетка сдвигается с камерой);
    // срез дрожит по кадрам - накопление сглаживает ступени и мерцание вдали (длинные срезы)
    if (g_hist.x > 0.5)
    {
        float4 c = w.x * g_prev_vp[0] + w.y * g_prev_vp[1] + w.z * g_prev_vp[2] + g_prev_vp[3];
        float zp = xf_point(g_prev_view, w).z;
        if (c.w > 1e-4 && zp > g_p2.x)
        {
            float2 pn = c.xy / c.w;
            float3 puvw = float3(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5, log(zp / g_p2.x) / g_p2.z - 0.5 / float(kGrid.z));
            if (all(puvw >= 0.0) && all(puvw <= 1.0))
                v = lerp(g_prev.SampleLevel(g_prev_sampler, puvw, 0), v, g_hist.y);
        }
    }
    g_out[id] = v;
}

[numthreads(8, 8, 1)]
void cs_integrate(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= kGrid.xy))
        return;
    float3 acc = 0.0;
    float T = 1.0;
    float z0 = 0.0;
    [loop] for (uint s = 0; s < kGrid.z; ++s)
    {
        float z1 = slice_z(float(s) + 1.0);
        float dz = z1 - z0;
        z0 = z1;
        float4 v = g_in.Load(int4(id.xy, s, 0));
        float ext = max(v.a, 1e-6);
        float tr = exp(-ext * dz);
        acc += T * (v.rgb - v.rgb * tr) / ext;
        T *= tr;
        g_out[uint3(id.xy, s)] = float4(acc, T);
    }
}
)";

// net583: эпиполярное рассеяние солнца (Yusov, Intel 2013; dg_plan 3.4) - лучи солнца в тумане и дымке: сквозь
// листву, окна, разрывы облаков. Выборки - вдоль эпиполярных линий: от точки солнца на экране (или антисолнца, если
// солнце за спиной) к краю экрана, N линий по периметру x M точек по линии. Свет вдоль луча взгляда меняется плавно
// ВДОЛЬ линии и резко поперёк неё (тени) - поперёк линий много, вдоль хватает M точек; потом пиксель экрана берёт
// значение из двух соседних линий (с весом по глубине). Исходник - в паре с kFogSource: те же DGFog (тени каскадов,
// тень облаков, плотность, фаза), свои константы DGEpi. Без 1D min/max-деревьев теней (у Юсова - ускорение марша):
// марш по каскадам напрямую, 24-48 шагов на точку линии
constexpr char kEpiSource[] = R"(
cbuffer DGEpi
{
    float4 g_e0; // xy - солнце на экране (uv), z - 1 солнце / -1 антисолнце / 0 выкл, w - сила
    float4 g_e1; // x - линий N, y - точек на линии M, z - дальность марша (м), w - шагов марша
    float4 g_e2; // xy - размер экрана, zw - 1 / размер
    float4 g_e3; // x - кадр, y - доля глубины для веса (0,05), z - небо: дальность (м), w - контраст лучей (net592)
};
Texture2D<float> g_epos;         // rt_Position: z вида (0 - небо)
RWTexture2D<float4> g_ecoord_w;  // M x N: uv, z, 1 - точка есть
Texture2D<float4> g_ecoord;
RWTexture2D<float4> g_escat_w;   // M x N: rgb - рассеянный свет солнца до точки, a - доля без тени (net592)
Texture2D<float4> g_escat;
RWTexture2D<float4> g_eout;      // экран: rgb - добавка к цвету
// net601: источники интерполяции (Yusov 2013, шаг «начальные точки + уточнение»): марш - не в каждой точке линии, а в
// каждой 16-й и по обе стороны разрыва глубины; остальные - линейно между ближайшими источниками слева и справа
RWTexture2D<uint>   g_eint_w;    // M x N: левый | правый << 16 (номер точки); 0xffffffff - точки нет
Texture2D<uint>     g_eint;
// net871: список источников - марш плотно, поток на источник (было: сетка точек, марш в каждой 16-й - в волне 8 из 64
// потоков работали, остальные ждали). [0] - число, [1 + k] - точка (номер | линия << 16)
RWStructuredBuffer<uint> g_esrc_w;
RWByteAddressBuffer      g_eargs; // косвенный запуск марша: ceil(n / 64), 1, 1
static const uint kEpiStep = 16u;
)" DG_WAVE_HLSL R"(

float2 epi_perim(float p)
{
    if (p < 1.0) return float2(p, 0.0);
    if (p < 2.0) return float2(1.0, p - 1.0);
    if (p < 3.0) return float2(3.0 - p, 1.0);
    return float2(0.0, 4.0 - p);
}

// вход линии солнце -> край B в экран; false - линия мимо экрана
bool epi_entry(float2 S, float2 B, out float2 E)
{
    E = S;
    if (all(S >= 0.0) && all(S <= 1.0))
        return true;
    const float2 dv = B - S;
    float t0 = 0.0, t1 = 1.0;
    [unroll] for (int a = 0; a < 2; ++a)
    {
        if (abs(dv[a]) < 1e-6)
        {
            if (S[a] < 0.0 || S[a] > 1.0)
                return false;
            continue;
        }
        float ta = (0.0 - S[a]) / dv[a], tb = (1.0 - S[a]) / dv[a];
        t0 = max(t0, min(ta, tb));
        t1 = min(t1, max(ta, tb));
    }
    if (t0 > t1 - 1e-5)
        return false;
    E = S + dv * t0;
    return true;
}

float epi_slice_param(float s) { return (s + 0.5) / g_e1.x * 4.0; }

// net601: разрыв глубины между соседними точками линии. net602: не 5 % / 0,3 м, как вес развёртки, а 25 % / 1 м - в траве
// и листве почти каждая точка была «разрывом», марш шёл везде, а шагов стало вдвое больше: проход дороже (прогон 04:28:
// 2-3,3 мс против 1-1,6). Рассеяние вдоль луча от дальности меняется плавно - мелкие скачки глубины интерполяция держит
bool epi_break(float za, float zb)
{
    if ((za < 0.01) != (zb < 0.01))
        return true;
    if (za < 0.01)
        return false;
    return abs(za - zb) / max(min(za, zb) * 0.25, 1.0) > 1.0;
}

// источник: каждая kEpiStep-я, крайние и по обе стороны разрыва
bool epi_is_src(uint i, uint s, uint M)
{
    if (i % kEpiStep == 0u || i + 1u >= M)
        return true;
    const float z = g_ecoord.Load(int3(i, s, 0)).z;
    return epi_break(g_ecoord.Load(int3(i - 1u, s, 0)).z, z) || epi_break(z, g_ecoord.Load(int3(i + 1u, s, 0)).z);
}

[numthreads(8, 8, 1)]
void cs_epi_coord(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(g_e1.y) || id.y >= uint(g_e1.x))
        return;
    const float2 B = epi_perim(epi_slice_param(float(id.y)));
    float2 E;
    if (!epi_entry(g_e0.xy, B, E))
    {
        g_ecoord_w[id.xy] = float4(0.0, 0.0, 0.0, 0.0);
        return;
    }
    const float2 uv = lerp(E, B, (float(id.x) + 0.5) / g_e1.y);
    const int2 px = clamp(int2(uv * g_e2.xy), 0, int2(g_e2.xy) - 1);
    g_ecoord_w[id.xy] = float4(uv, g_epos.Load(int3(px, 0)), 1.0);
}

// net872: группа - 64 точки линии (имя line в HLSL занято - тип примитива GS); флаги источников - в общей памяти, поиск соседних источников - по ней (было: каждый
// поток шёл влево и вправо до источника, по 3 чтения g_ecoord на шаг - до ~100 чтений на точку). Точка 64k - источник
// (кратна 16), 64k + 64 - тоже (или за краем линии - тогда раньше встретится последняя точка M - 1)
groupshared uint gs_esrc[65];
[numthreads(64, 1, 1)]
void cs_epi_breaks(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID)
{
    const uint M = uint(g_e1.y);
    const uint s = gid.y;
    const uint base = gid.x * 64u;
    const uint i = base + gtid.x;
    // линия целиком в экране или мимо (cs_epi_coord) - признак по её первой точке
    const bool on_screen = s < uint(g_e1.x) && g_ecoord.Load(int3(0, s, 0)).w > 0.5;
    gs_esrc[gtid.x] = on_screen && i < M && epi_is_src(i, s, M) ? 1u : 0u;
    if (gtid.x == 0u)
        gs_esrc[64] = 1u;
    GroupMemoryBarrierWithGroupSync();
    if (i >= M || s >= uint(g_e1.x))
        return;
    if (!on_screen)
    {
        g_eint_w[uint2(i, s)] = 0xffffffffu;
        return;
    }
    uint l = gtid.x, r = gtid.x;
    [loop] while (gs_esrc[l] == 0u)
        --l;
    [loop] while (gs_esrc[r] == 0u)
        ++r;
    g_eint_w[uint2(i, s)] = (base + l) | ((base + r) << 16);
    if (l == gtid.x) // net871: источник - в список марша
    {
        const uint k = dg_add(g_esrc_w, 0u);
        g_esrc_w[1u + k] = i | (s << 16);
    }
}

[numthreads(1, 1, 1)]
void cs_epi_args(uint3 id : SV_DispatchThreadID)
{
    g_eargs.Store3(0u, uint3((g_esrc_w[0] + 63u) / 64u, 1u, 1u));
}

// net601: рассеяние точки линии - марш в источнике, иначе линейно между источниками слева и справа
float4 epi_scat(int2 tc)
{
    const uint e = g_eint.Load(int3(tc, 0));
    const uint l = e & 0xffffu, r = e >> 16;
    const float4 a = g_escat.Load(int3(int(l), tc.y, 0));
    if (r == l)
        return a;
    const float4 b = g_escat.Load(int3(int(r), tc.y, 0));
    return lerp(a, b, float(uint(tc.x) - l) / float(r - l));
}

// рассеянный свет солнца вдоль луча взгляда через uv до дальности dist (м), с дрожанием j; net592: a - доля света с
// тенью от света без тени (1 - луч весь на солнце)
float4 epi_march(float2 uv, float dist, float j)
{
    const float2 nd = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 rv = float3((nd.x - g_proj.z) / g_proj.x, (nd.y - g_proj.w) / g_proj.y, 1.0);
    const float3 d = normalize(rv.x * g_inv_view[0].xyz + rv.y * g_inv_view[1].xyz + rv.z * g_inv_view[2].xyz);
    const float3 cam = g_inv_view[3].xyz;
    const uint steps = uint(g_e1.w);
    float T = 1.0, prev = 0.0, acc = 0.0, acc_open = 0.0;
    [loop] for (uint k = 0; k < steps; ++k)
    {
        // шаги гуще у камеры (квадрат): тени листвы рядом - мелко, даль - крупно
        const float u = (float(k) + j) / float(steps);
        const float t = dist * u * u;
        const float dt = t - prev;
        prev = t;
        const float3 w = cam + d * t;
        float dens = g_p.x * exp(-g_p.y * clamp(w.y - g_p2.w, -20.0, 200.0));
        const float4 mv = fog_move(w); // net737: как в сетке - лучи солнца не светят в дыре от тела
        if (g_noise2.x > 0.0)
            dens *= max(1.0 + g_noise2.x * 2.0 * (fog_noise(w - mv.xyz) - 0.5) * 1.6, 0.0);
        dens *= max(1.0 + mv.w, 0.0);
        const float vis = sun_vis(w);
        acc += T * dens * dt * vis;
        acc_open += T * dens * dt;
        T *= exp(-dens * dt);
    }
    const float g = g_p.z;
    const float cosv = dot(d, -g_sun_dir.xyz);
    float hg = (1.0 - g * g) / (4.0 * 3.14159265 * pow(max(1.0 + g * g - 2.0 * g * cosv, 1e-4), 1.5));
    hg = lerp(hg, 1.0 / (4.0 * 3.14159265), saturate(g_dbg.y));
    return float4(g_sun_color.rgb * g_sun_color.w * hg * 3.14159265 * acc, acc_open > 1e-8 ? saturate(acc / acc_open) : 1.0);
}

// net871: поток на источник из списка (cs_epi_breaks); точек без источника марш не касается - их берёт epi_scat
[numthreads(64, 1, 1)]
void cs_epi_march(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_esrc_w[0])
        return;
    const uint e = g_esrc_w[1u + id.x];
    const uint2 tc = uint2(e & 0xffffu, e >> 16);
    const float4 c = g_ecoord.Load(int3(tc, 0));
    const float2 nd = float2(c.x * 2.0 - 1.0, 1.0 - c.y * 2.0);
    const float3 rv = float3((nd.x - g_proj.z) / g_proj.x, (nd.y - g_proj.w) / g_proj.y, 1.0);
    // z вида -> длина луча; небо (0) - дальность неба
    const float dist = c.z > 0.01 ? min(c.z * length(rv), g_e1.z) : g_e3.z;
    const float ign = frac(52.9829189 * frac(dot(float2(tc), float2(0.06711056, 0.00583715))));
    const float j = frac(ign + 0.61803399 * float(uint(g_e3.x) & 63u));
    g_escat_w[tc] = epi_march(c.xy, dist, j);
}

// пиксель экрана -> две соседние линии, на каждой две соседние точки; вес - билинейный x близость глубины
[numthreads(8, 8, 1)]
void cs_epi_unwarp(uint3 id : SV_DispatchThreadID)
{
    if (any(float2(id.xy) >= g_e2.xy))
        return;
    if (g_e0.z == 0.0)
    {
        g_eout[id.xy] = 0.0;
        return;
    }
    const float2 p = (float2(id.xy) + 0.5) * g_e2.zw;
    const float zp = g_epos.Load(int3(id.xy, 0));
    const float2 S = g_e0.xy;
    float2 dv = p - S;
    if (dot(dv, dv) < 1e-10)
        dv = float2(1e-5, 0.0);
    // выход луча солнце -> пиксель за край экрана
    float te = 1e9;
    [unroll] for (int a = 0; a < 2; ++a)
        if (abs(dv[a]) > 1e-7)
            te = min(te, ((dv[a] > 0.0 ? 1.0 : 0.0) - S[a]) / dv[a]);
    const float2 B = saturate(S + dv * te);
    float pp;
    if (B.y <= 1e-4) pp = B.x;
    else if (B.x >= 1.0 - 1e-4) pp = 1.0 + B.y;
    else if (B.y >= 1.0 - 1e-4) pp = 2.0 + (1.0 - B.x);
    else pp = 3.0 + (1.0 - B.y);
    const float N = g_e1.x, M = g_e1.y;
    const float sf = pp / 4.0 * N - 0.5;
    const float s0 = floor(sf);
    const float fs = sf - s0;
    float4 sum = 0.0, sum_any = 0.0;
    float wsum = 0.0, wany = 0.0;
    [unroll] for (int k = 0; k < 2; ++k)
    {
        const float s = fmod(s0 + float(k) + N, N);
        const float ws = k == 0 ? 1.0 - fs : fs;
        const float2 Bs = epi_perim(epi_slice_param(s));
        float2 Es;
        if (!epi_entry(S, Bs, Es))
            continue;
        const float2 ev = Bs - Es;
        const float t = saturate(dot(p - Es, ev) / max(dot(ev, ev), 1e-10));
        const float fi = t * M - 0.5;
        const float i0 = clamp(floor(fi), 0.0, M - 1.0);
        const float fi_f = saturate(fi - i0);
        [unroll] for (int m = 0; m < 2; ++m)
        {
            const float ii = min(i0 + float(m), M - 1.0);
            const float wb = ws * (m == 0 ? 1.0 - fi_f : fi_f);
            const int2 tc = int2(ii, s);
            const float4 cc = g_ecoord.Load(int3(tc, 0));
            if (cc.w < 0.5)
                continue;
            const float4 v = epi_scat(tc); // net601
            // глубина: небо с небом, иначе - близость z (доля g_e3.y)
            const float dz = (zp < 0.01 || cc.z < 0.01) ? ((zp < 0.01) == (cc.z < 0.01) ? 0.0 : 1e3) : abs(cc.z - zp) / max(zp * g_e3.y, 0.3);
            const float wz = exp(-dz * dz);
            sum += v * wb * wz;
            wsum += wb * wz;
            sum_any += v * wb;
            wany += wb;
        }
    }
    float4 r = wsum > 1e-3 ? sum / wsum : (wany > 1e-4 ? sum_any / wany : float4(0.0, 0.0, 0.0, 1.0));
    // соседние линии на другой глубине (край листвы, стены) - свой марш в этом пикселе, короткий
    if (wsum <= 1e-3 && wany > 0.0)
    {
        const float2 nd = float2(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0);
        const float3 rv = float3((nd.x - g_proj.z) / g_proj.x, (nd.y - g_proj.w) / g_proj.y, 1.0);
        const float dist = zp > 0.01 ? min(zp * length(rv), g_e1.z) : g_e3.z;
        r = epi_march(p, dist, 0.5);
    }
    // net592: контраст лучей - свет с тенью x (доля)^(k - 1): освещённое - как есть (физично, без пересвета), в тени -
    // темнее. Было: сила x10 на весь свет солнца в воздухе - пересвет тумана днём и на закате
    g_eout[id.xy] = float4(r.rgb * pow(saturate(r.w), max(g_e3.w - 1.0, 0.0)) * g_e0.w, 1.0);
}
)";

struct EpiConstants
{
    float e0[4], e1[4], e2[4], e3[4];
};
struct EpiState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IPipelineState> pso_coord, pso_march, pso_unwarp, pso_breaks; // net601: breaks
    RefCntAutoPtr<IShaderResourceBinding> srb_coord, srb_march, srb_unwarp, srb_breaks;
    RefCntAutoPtr<IPipelineState> pso_args; // net871: аргументы марша по списку источников
    RefCntAutoPtr<IShaderResourceBinding> srb_args;
    RefCntAutoPtr<ITexture> coord, scat, out, eint;
    RefCntAutoPtr<IBuffer> src, args; // net871
    Uint32 n{}, m{}, w{}, h{};
};
EpiState g_epi;

struct FogConstants
{
    float inv_view[16];
    float shadow[64];
    float proj[4];
    float sun_dir[4];
    float sun_color[4];
    float ambient[4];
    float p[4];
    float p2[4];
    float prev_view[16]; // net498
    float prev_vp[16];
    float hist[4];
    float noise[4]; // net501
    float noise2[4];
    float grid[4]; // net517
    float dbg[4]; // net518
    float indoor[4]; // net523
    float indoor2[4];
    float lsm_m[64]; // net526
    float dust[128]; // net544
    float dust_k[32];
    float cshadow[4]; // net559
    float epi_flag[4]; // net583
    float mist[4]; // net643
    float mist2[4];
    float move[4]; // net737
    float move2[4];
};

struct FogState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IShader> cs_inject;
    RefCntAutoPtr<IShader> cs_integrate;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IPipelineState> pso_inject;
    RefCntAutoPtr<IShaderResourceBinding> srb_inject;
    RefCntAutoPtr<IPipelineState> pso_integrate;
    RefCntAutoPtr<IShaderResourceBinding> srb_integrate;
    RefCntAutoPtr<ITexture> media[2]; // ячейки: rgb - свет x плотность, a - плотность; net498: этот и прошлый кадр
    Uint32 cur{};
    bool media_valid{};
    RefCntAutoPtr<ITexture> result; // накопленное: rgb - рассеяние, a - пропускание
    RefCntAutoPtr<ITexture> plight; // net718: свет ячейки для частиц (rgb), та же сетка
    RefCntAutoPtr<IBuffer> lights; // net515: источники (32 x 3 x float4), запись каждый кадр
    Uint32 gw{}, gh{}; // net517: сетка по экрану (0 - целей ещё нет)
    RefCntAutoPtr<ITexture> indoor_tex; // net523: карта «под крышей»
    RefCntAutoPtr<ITexture> dummy_indoor; // net523: 1x1x1 ноль - карты нет
    Uint32 indoor_dims[2]{};
    RefCntAutoPtr<ITexture> water_tex, dummy_water; // net643: карта воды (RG32F), пустая 1x1
    Uint32 water_dim{};
    RefCntAutoPtr<ITexture> dummy_move; // net737: пустой объём подвижного тумана (1x1x1 RGBA16F, ноль)
    ITexture* smap_tex{};
    RefCntAutoPtr<ITextureView> smap_srv;
    RefCntAutoPtr<ITexture> dummy_smap; // нет карты - 1x1x1, тень 1 (каскадов 0)
    RefCntAutoPtr<ITexture> dummy_cloud; // net559: нет тени облаков - 1x1, 1
    // net526: тени прожекторов для тумана - слои 512x512 x 4 (R32F), копия из карты прожекторов
    RefCntAutoPtr<IShader> cs_lsm;
    RefCntAutoPtr<IPipelineState> pso_lsm;
    RefCntAutoPtr<IShaderResourceBinding> srb_lsm;
    RefCntAutoPtr<IBuffer> cb_lsm;
    RefCntAutoPtr<ITexture> lsm;
    bool lsm_tried{};
    RefCntAutoPtr<IBuffer> lsm_stat; // net529: разбор копии (раз в 2 с в лог)
    RefCntAutoPtr<IBuffer> lsm_stat_rb;
    bool lsm_stat_pending{};
    float lsm_stat_rect[4]{};
};
FogState g_fog;

// net646: карта «под крышей» тумана для искр в луче (net644); нет - пустая (ноль)
ITexture* fog_indoor_texture(bool want)
{
    if (want && g_fog.indoor_tex)
        return g_fog.indoor_tex.RawPtr();
    return g_fog.dummy_indoor.RawPtr();
}

bool fog_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kFogSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    const auto make = [&](const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make("cs_inject", g_fog.cs_inject) || !make("cs_integrate", g_fog.cs_integrate))
        return false;
    BufferDesc bd;
    bd.Name = "dg fog constants";
    bd.Size = sizeof(FogConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_fog.cb);
    if (!g_fog.cb)
        return false;

    SamplerDesc cmp;
    cmp.MinFilter = cmp.MagFilter = cmp.MipFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp.AddressU = cmp.AddressV = cmp.AddressW = TEXTURE_ADDRESS_CLAMP;
    cmp.ComparisonFunc = COMPARISON_FUNC_LESS_EQUAL;
    SamplerDesc lin;
    lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
    lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_COMPUTE, "g_smap", cmp}, {SHADER_TYPE_COMPUTE, "g_prev", lin},
        {SHADER_TYPE_COMPUTE, "g_indoor_map", lin}, {SHADER_TYPE_COMPUTE, "g_lsm", cmp}, // net523, net526
        {SHADER_TYPE_COMPUTE, "g_cloud_sh", lin}, {SHADER_TYPE_COMPUTE, "g_water", lin}, // net559, net643
        {SHADER_TYPE_COMPUTE, "g_move_map", lin}}; // net737
    const auto pso = [&](IShader* cs, const char* name, RefCntAutoPtr<IPipelineState>& out,
                         RefCntAutoPtr<IShaderResourceBinding>& srb, bool with_sampler) {
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = name;
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        if (with_sampler)
        {
            pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
            pci.PSODesc.ResourceLayout.NumImmutableSamplers = _countof(samplers); // net655: было 5 - сэмплер g_water (6-й) не попадал, дымка не читала карту воды
        }
        pci.pCS = cs;
        dev->CreateComputePipelineState(pci, &out);
        if (!out)
            return false;
        out->CreateShaderResourceBinding(&srb, true);
        if (!srb)
            return false;
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGFog"))
            v->Set(g_fog.cb);
        return true;
    };
    if (!pso(g_fog.cs_inject, "dg fog inject", g_fog.pso_inject, g_fog.srb_inject, true) ||
        !pso(g_fog.cs_integrate, "dg fog integrate", g_fog.pso_integrate, g_fog.srb_integrate, false))
        return false;


    TextureDesc sd;
    sd.Type = RESOURCE_DIM_TEX_2D_ARRAY;
    sd.Width = sd.Height = 1;
    sd.ArraySize = 1;
    sd.MipLevels = 1;
    sd.Format = TEX_FORMAT_R32_FLOAT;
    sd.Usage = USAGE_IMMUTABLE;
    sd.BindFlags = BIND_SHADER_RESOURCE;
    sd.Name = "dg fog dummy smap";
    const float one = 1.f;
    TextureSubResData sub{&one, sizeof(float)};
    TextureData data;
    data.pSubResources = &sub;
    data.NumSubresources = 1;
    dev->CreateTexture(sd, &data, &g_fog.dummy_smap);
    {
        // net559: заглушка карты тени облаков
        TextureDesc cd;
        cd.Type = RESOURCE_DIM_TEX_2D;
        cd.Width = cd.Height = 1;
        cd.MipLevels = 1;
        cd.Format = TEX_FORMAT_R32_FLOAT;
        cd.Usage = USAGE_IMMUTABLE;
        cd.BindFlags = BIND_SHADER_RESOURCE;
        cd.Name = "dg fog dummy cloud shadow";
        dev->CreateTexture(cd, &data, &g_fog.dummy_cloud);
    }
    {
        // net515: источники света - динамический структурный буфер (32 x 3 строки), запись каждый кадр
        BufferDesc lb;
        lb.Name = "dg fog lights";
        lb.Size = 40 * 3 * 16; // net535: 32 + до 8 угасающих
        lb.Usage = USAGE_DYNAMIC;
        lb.BindFlags = BIND_SHADER_RESOURCE;
        lb.CPUAccessFlags = CPU_ACCESS_WRITE;
        lb.Mode = BUFFER_MODE_STRUCTURED;
        lb.ElementByteStride = 16;
        dev->CreateBuffer(lb, nullptr, &g_fog.lights);
        if (!g_fog.lights)
            Msg("! dg: fog lights buffer not created - fog without lights");
    }
    {
        // net523: пустая карта «под крышей» (ноль) - чтобы ресурс шейдера был всегда
        TextureDesc id;
        id.Type = RESOURCE_DIM_TEX_3D;
        id.Width = id.Height = id.Depth = 1;
        id.MipLevels = 1;
        id.Format = TEX_FORMAT_R8_UNORM;
        id.Usage = USAGE_IMMUTABLE;
        id.BindFlags = BIND_SHADER_RESOURCE;
        id.Name = "dg fog indoor dummy";
        const Uint8 zero = 0;
        TextureSubResData isub{&zero, 1, 1};
        TextureData idata;
        idata.pSubResources = &isub;
        idata.NumSubresources = 1;
        dev->CreateTexture(id, &idata, &g_fog.dummy_indoor);
    }
    {
        // net643: пустая карта воды - чтобы ресурс шейдера был всегда
        TextureDesc wd;
        wd.Type = RESOURCE_DIM_TEX_2D;
        wd.Width = wd.Height = 1;
        wd.MipLevels = 1;
        wd.Format = TEX_FORMAT_RG32_FLOAT;
        wd.Usage = USAGE_IMMUTABLE;
        wd.BindFlags = BIND_SHADER_RESOURCE;
        wd.Name = "dg fog water dummy";
        const float zero2[2] = {0.f, 0.f};
        TextureSubResData wsub{zero2, 8, 8};
        TextureData wdata;
        wdata.pSubResources = &wsub;
        wdata.NumSubresources = 1;
        dev->CreateTexture(wd, &wdata, &g_fog.dummy_water);
    }
    {
        // net737: пустой объём подвижного тумана - чтобы ресурс шейдера был всегда
        TextureDesc md;
        md.Type = RESOURCE_DIM_TEX_3D;
        md.Width = md.Height = md.Depth = 1;
        md.MipLevels = 1;
        md.Format = TEX_FORMAT_RGBA16_FLOAT;
        md.Usage = USAGE_IMMUTABLE;
        md.BindFlags = BIND_SHADER_RESOURCE;
        md.Name = "dg fog move dummy";
        const Uint16 zero4[4] = {0, 0, 0, 0};
        TextureSubResData msub{zero4, 8, 8};
        TextureData mdata;
        mdata.pSubResources = &msub;
        mdata.NumSubresources = 1;
        dev->CreateTexture(md, &mdata, &g_fog.dummy_move);
    }
    return g_fog.dummy_smap != nullptr; // net517: сетка - fog_targets (по dg_fog_res)
}

ITextureView* fog_smap_view(ITexture* smap)
{
    if (smap != g_fog.smap_tex)
    {
        g_fog.smap_srv.Release();
        g_fog.smap_tex = smap;
        const TextureDesc& d = smap->GetDesc();
        TextureViewDesc vd;
        vd.Name = "dg fog smap";
        vd.ViewType = TEXTURE_VIEW_SHADER_RESOURCE;
        vd.TextureDim = RESOURCE_DIM_TEX_2D_ARRAY;
        vd.Format = d.Format == TEX_FORMAT_R32_TYPELESS || d.Format == TEX_FORMAT_D32_FLOAT ? TEX_FORMAT_R32_FLOAT :
                                                                                           TEX_FORMAT_R24_UNORM_X8_TYPELESS;
        vd.MostDetailedMip = 0;
        vd.NumMipLevels = 1;
        vd.FirstArraySlice = 0;
        vd.NumArraySlices = d.ArraySize;
        smap->CreateView(vd, &g_fog.smap_srv);
        if (!g_fog.smap_srv)
            Msg("! dg: fog - no array view of the sun shadow map (format %u)", unsigned(d.Format));
    }
    return g_fog.smap_srv;
}
} // namespace

// net737 (D1): подвижный туман - объём 64 x 16 x 64 ячеек по 1 м вокруг камеры (RGBA16F, два кадра): xyz - смещение
// клочьев шума тумана (м), w - добавка плотности. cs_move: перенос полуЛагранжем (ветер шума + поток от полей кадра),
// тела (капсулы) раздвигают туман и тянут его за собой, дыра затягивается за ~2,5 с; грави-аномалия закручивает и
// сгущает, в выброс - выдувает. Читают cs_inject (сетка) и cs_epi_march (лучи солнца)
namespace
{
constexpr Uint32 kMoveW = 64, kMoveH = 16;
constexpr char kFogMoveSource[] = R"(
cbuffer DGFogMove
{
    float4 g_org;  // xyz - угол объёма (мир, м), w - шаг кадра (с)
    float4 g_org0; // xyz - угол прошлого кадра, w - прошлый кадр есть
    float4 g_wind; // xyz - снос ветром (м/с, как у шума тумана), w - полей
    float4 g_k;    // x - сила (dg_fog_move), y - 1/время затягивания плотности, z - 1/время возврата смещения (1/с)
    float4 g_field[96]; // поля кадра (как у частиц): позиция и радиус, скорость и сила, тип и высота
};
Texture3D<float4> g_src;
SamplerState g_src_sampler;
RWTexture3D<float4> g_dst;

[numthreads(4, 4, 4)]
void cs_move(uint3 id : SV_DispatchThreadID)
{
    const uint3 dim = uint3(64, 16, 64);
    if (any(id >= dim))
        return;
    const float dt = g_org.w;
    const float3 p = g_org.xyz + float3(id) + 0.5;
    float3 u = 0;      // поток воздуха от полей (м/с)
    float hole = 0.0;  // дыра от тел (0..1)
    float thick = 0.0; // сгусток у аномалии (0..1,5)
    float blow = 0.0;  // выдувание (0..1)
    float rate = 0.0;  // как быстро плотность идёт к цели (1/с)
    [loop] for (uint f = 0; f < uint(g_wind.w); ++f)
    {
        const float4 f0 = g_field[f * 3], f1 = g_field[f * 3 + 1], f2 = g_field[f * 3 + 2];
        const float3 d = p - f0.xyz;
        const uint ft = uint(f2.x + 0.5);
        if (ft == 3)
        {
            // тело: капсула от ног до f2.y; туман раздвигается шире тела и тянется за ним
            const float R = f0.w * 1.6 + 0.3;
            if (d.y > -0.5 && d.y < f2.y + 0.4)
            {
                const float r = length(d.xz);
                if (r < R)
                {
                    const float w = 1.0 - r / R;
                    const float sp = length(f1.xyz);
                    u.xz += d.xz / max(r, 1e-3) * (0.5 + sp * 0.6) * w;
                    u += f1.xyz * w * 0.8;
                    hole = max(hole, saturate(w * 2.0) * saturate(0.35 + sp * 0.4));
                    rate = max(rate, 5.0 * w);
                }
            }
        }
        else
        {
            const float r = length(d);
            if (r < f0.w && r > 1e-3)
            {
                const float w = 1.0 - r / f0.w;
                const float w2 = w * w;
                const float3 dir = d / r;
                const float s = f1.w;
                if (ft == 0)
                {
                    u -= dir * s * w2 * 0.5;
                    thick = max(thick, 1.2 * w);
                    rate = max(rate, 0.3 * s * w2);
                }
                else if (ft == 1 || (ft == 2 && s > 12.0))
                {
                    // отталкивание и выброс грави-аномалии - туман выдувает
                    u += dir * s * w2 * 0.4;
                    blow = max(blow, w);
                    rate = max(rate, 4.0 * w);
                }
                else
                {
                    // воронка: втягивает и закручивает, у центра гуще
                    const float3 tg = cross(float3(0, 1, 0), d);
                    u += (-dir * 0.6 + (dot(tg, tg) > 1e-8 ? normalize(tg) : 0) + float3(0, 0.3, 0)) * s * w2 * 0.6;
                    thick = max(thick, 1.5 * w2);
                    rate = max(rate, 0.25 * s * w2);
                }
            }
        }
    }
    u *= g_k.x;
    float4 prev = 0;
    if (g_org0.w > 0.5)
    {
        const float3 src = p - (u + g_wind.xyz) * dt;
        const float3 uvw = (src - g_org0.xyz) / float3(dim);
        if (all(uvw > 0.0) && all(uvw < 1.0))
            prev = g_src.SampleLevel(g_src_sampler, uvw, 0);
    }
    float3 disp = (prev.xyz + u * dt) * exp(-dt * g_k.z);
    const float dl = length(disp);
    if (dl > 6.0)
        disp *= 6.0 / dl;
    float dv = prev.w * exp(-dt * g_k.y);
    const float k = saturate(g_k.x);
    const float target = hole > 0.0 || blow > 0.0 ? -0.95 * max(hole, blow) * k : thick * k;
    if (rate > 0.0)
        dv = lerp(dv, target, saturate(rate * dt));
    g_dst[id] = float4(disp, clamp(dv, -0.95, 2.0));
}
)";

struct FogMoveConstants
{
    float org[4];
    float org0[4];
    float wind[4];
    float k[4];
    float field[384];
};

struct FogMoveState
{
    bool tried{};
    bool ok{};
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<ITexture> tex[2];
    Uint32 cur{};
    bool valid{};
    float org[3]{};
};
FogMoveState g_fmove;
ITextureView* g_fog_move_view{}; // объём этого кадра (nullptr - нет): сетка и эпиполярный проход

bool fog_move_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kFogMoveSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.Name = "cs_move";
    ci.EntryPoint = "cs_move";
    RefCntAutoPtr<IShader> cs;
    RefCntAutoPtr<IDataBlob> log;
    dg_create_shader(dev, ci, &cs, &log);
    if (!cs)
    {
        Msg("! dg: shader 'cs_move' failed: %s",
            log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    BufferDesc bd;
    bd.Name = "dg fog move constants";
    bd.Size = sizeof(FogMoveConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_fmove.cb);
    if (!g_fmove.cb)
        return false;
    SamplerDesc lin;
    lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
    lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_COMPUTE, "g_src", lin}};
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg fog move";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = _countof(samplers);
    pci.pCS = cs;
    dev->CreateComputePipelineState(pci, &g_fmove.pso);
    if (!g_fmove.pso)
        return false;
    g_fmove.pso->CreateShaderResourceBinding(&g_fmove.srb, true);
    if (!g_fmove.srb)
        return false;
    if (IShaderResourceVariable* v = g_fmove.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGFogMove"))
        v->Set(g_fmove.cb);
    TextureDesc td;
    td.Type = RESOURCE_DIM_TEX_3D;
    td.Width = kMoveW;
    td.Height = kMoveH;
    td.Depth = kMoveW;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_RGBA16_FLOAT;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
    for (int i = 0; i < 2; ++i)
    {
        td.Name = i ? "dg fog move 1" : "dg fog move 0";
        dev->CreateTexture(td, nullptr, &g_fmove.tex[i]);
        if (!g_fmove.tex[i])
            return false;
    }
    return true;
}

// шаг объёма; org - угол объёма этого кадра (мир, м). Возврат - вид для чтения (nullptr - нет)
ITextureView* fog_move_run(IDeviceContext* ctx, const FogInputs& in, float org[3])
{
    org[0] = std::floor(in.inv_view[12]) - float(kMoveW / 2);
    org[1] = std::floor(in.inv_view[13]) - 6.f;
    org[2] = std::floor(in.inv_view[14]) - float(kMoveW / 2);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_fmove.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return nullptr;
        FogMoveConstants c{};
        c.org[0] = org[0];
        c.org[1] = org[1];
        c.org[2] = org[2];
        c.org[3] = std::clamp(in.dt, 0.f, 0.1f);
        c.org0[0] = g_fmove.org[0];
        c.org0[1] = g_fmove.org[1];
        c.org0[2] = g_fmove.org[2];
        c.org0[3] = g_fmove.valid ? 1.f : 0.f;
        c.wind[0] = in.move_wind[0];
        c.wind[1] = in.move_wind[1];
        c.wind[2] = in.move_wind[2];
        const unsigned nf = in.fields ? std::min(in.field_count, 32u) : 0u;
        c.wind[3] = float(nf);
        c.k[0] = std::clamp(in.move, 0.f, 2.f);
        c.k[1] = 1.f / 2.5f;
        c.k[2] = 1.f / 6.f;
        if (nf)
            std::memcpy(c.field, in.fields, sizeof(float) * 12 * nf);
        std::memcpy(p, &c, sizeof(c));
        ctx->UnmapBuffer(g_fmove.cb, MAP_WRITE);
    }
    ITexture* dst = g_fmove.tex[g_fmove.cur];
    ITexture* src = g_fmove.tex[g_fmove.cur ^ 1];
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_fmove.pso);
    if (IShaderResourceVariable* v = g_fmove.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_src"))
        v->Set(src->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (IShaderResourceVariable* v = g_fmove.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_dst"))
        v->Set(dst->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_fmove.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{kMoveW / 4, kMoveH / 4, kMoveW / 4});
    StateTransitionDesc b{dst, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE};
    (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &b);
    g_fmove.org[0] = org[0];
    g_fmove.org[1] = org[1];
    g_fmove.org[2] = org[2];
    g_fmove.valid = true;
    g_fmove.cur ^= 1;
    return dst->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
}

ITextureView* fog_move_view_or_dummy()
{
    if (g_fog_move_view)
        return g_fog_move_view;
    return g_fog.dummy_move ? g_fog.dummy_move->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
}
} // namespace

bool clouds_shadow_view(ITextureView*& view, float& cx, float& cz, float& size); // net559: ниже, у облаков

// net583: эпиполярный проход - пайплайны из kFogSource + kEpiSource (DGFog - буфер тумана), цели по размеру
bool epi_create(IRenderDevice* dev)
{
    const std::string src = std::string(kFogSource) + kEpiSource;
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = src.c_str();
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    BufferDesc bd;
    bd.Name = "dg epi constants";
    bd.Size = sizeof(EpiConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_epi.cb);
    if (!g_epi.cb)
        return false;
    SamplerDesc cmp;
    cmp.MinFilter = cmp.MagFilter = cmp.MipFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp.AddressU = cmp.AddressV = cmp.AddressW = TEXTURE_ADDRESS_CLAMP;
    cmp.ComparisonFunc = COMPARISON_FUNC_LESS_EQUAL;
    SamplerDesc lin;
    lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
    lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_COMPUTE, "g_smap", cmp}, {SHADER_TYPE_COMPUTE, "g_cloud_sh", lin},
        {SHADER_TYPE_COMPUTE, "g_move_map", lin}}; // net737
    const auto make = [&](const char* entry, RefCntAutoPtr<IPipelineState>& pso, RefCntAutoPtr<IShaderResourceBinding>& srb) {
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IShader> cs;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &cs, &log);
        if (!cs)
        {
            Msg("! dg: shader '%s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return false;
        }
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = entry;
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = _countof(samplers); // net737: и g_move_map
        pci.pCS = cs;
        dev->CreateComputePipelineState(pci, &pso);
        if (!pso)
            return false;
        pso->CreateShaderResourceBinding(&srb, true);
        return srb != nullptr;
    };
    return make("cs_epi_coord", g_epi.pso_coord, g_epi.srb_coord) && make("cs_epi_march", g_epi.pso_march, g_epi.srb_march) &&
           make("cs_epi_unwarp", g_epi.pso_unwarp, g_epi.srb_unwarp) &&
           make("cs_epi_breaks", g_epi.pso_breaks, g_epi.srb_breaks) && // net601
           make("cs_epi_args", g_epi.pso_args, g_epi.srb_args); // net871
}

// net583: эпиполярные лучи - после записи DGFog этого кадра (буфер тумана, тени). false - прохода нет
bool epi_run(IRenderDevice* dev, IDeviceContext* ctx, const FogInputs& in, ITexture* pos, ITextureView* smap_srv,
    ITextureView* cloud_srv)
{
    const Uint32 n = Uint32(std::clamp(in.epi_slices, 64u, 2048u)), m = Uint32(std::clamp(in.epi_samples, 32u, 1024u));
    const TextureDesc& pd = pos->GetDesc();
    if (!g_epi.coord || g_epi.n != n || g_epi.m != m || g_epi.w != pd.Width || g_epi.h != pd.Height)
    {
        g_epi.coord.Release();
        g_epi.scat.Release();
        g_epi.out.Release();
        g_epi.eint.Release();
        g_epi.src.Release();
        g_epi.args.Release();
        TextureDesc td;
        td.Type = RESOURCE_DIM_TEX_2D;
        td.MipLevels = 1;
        td.Usage = USAGE_DEFAULT;
        td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
        td.Width = m;
        td.Height = n;
        td.Format = TEX_FORMAT_RGBA32_FLOAT;
        td.Name = "dg epi coord";
        dev->CreateTexture(td, nullptr, &g_epi.coord);
        td.Format = TEX_FORMAT_RGBA16_FLOAT;
        td.Name = "dg epi scatter";
        dev->CreateTexture(td, nullptr, &g_epi.scat);
        td.Format = TEX_FORMAT_R32_UINT; // net601
        td.Name = "dg epi interpolation sources";
        dev->CreateTexture(td, nullptr, &g_epi.eint);
        td.Format = TEX_FORMAT_RGBA16_FLOAT;
        td.Width = pd.Width;
        td.Height = pd.Height;
        td.Name = "dg epi out";
        dev->CreateTexture(td, nullptr, &g_epi.out);
        {
            // net871: список источников (1 + m x n) и аргументы косвенного марша
            BufferDesc b;
            b.Name = "dg epi source list";
            b.Size = Uint64(4) * (1 + Uint64(m) * n);
            b.Usage = USAGE_DEFAULT;
            b.BindFlags = BIND_UNORDERED_ACCESS;
            b.Mode = BUFFER_MODE_STRUCTURED;
            b.ElementByteStride = 4;
            dev->CreateBuffer(b, nullptr, &g_epi.src);
            b.Name = "dg epi march args";
            b.Size = 12;
            b.BindFlags = static_cast<Diligent::BIND_FLAGS>(Diligent::BIND_UNORDERED_ACCESS | Diligent::BIND_INDIRECT_DRAW_ARGS);
            b.Mode = BUFFER_MODE_RAW;
            dev->CreateBuffer(b, nullptr, &g_epi.args);
        }
        if (!g_epi.coord || !g_epi.scat || !g_epi.out || !g_epi.eint || !g_epi.src || !g_epi.args)
        {
            g_epi.coord.Release();
            return false;
        }
        g_epi.n = n, g_epi.m = m, g_epi.w = pd.Width, g_epi.h = pd.Height;
        Msg("* dg: epipolar %u lines x %u samples, out %ux%u", n, m, pd.Width, pd.Height);
    }
    {
        void* p = nullptr;
        ctx->MapBuffer(g_epi.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        EpiConstants c{};
        c.e0[0] = in.epi_sun_uv[0];
        c.e0[1] = in.epi_sun_uv[1];
        c.e0[2] = in.epi_sun_side;
        c.e0[3] = std::max(in.epi_strength, 0.f);
        c.e1[0] = float(n);
        c.e1[1] = float(m);
        c.e1[2] = std::max(in.epi_dist, 1.f);
        c.e1[3] = float(std::clamp(in.epi_steps, 8u, 128u));
        c.e2[0] = float(pd.Width);
        c.e2[1] = float(pd.Height);
        c.e2[2] = 1.f / float(pd.Width);
        c.e2[3] = 1.f / float(pd.Height);
        c.e3[0] = float(in.frame & 0xFFFFu);
        c.e3[1] = 0.05f;
        c.e3[2] = std::max(in.epi_sky_dist, 1.f);
        c.e3[3] = std::max(in.epi_contrast, 1.f); // net592
        std::memcpy(p, &c, sizeof(c));
        ctx->UnmapBuffer(g_epi.cb, MAP_WRITE);
    }
    ITextureView* pos_srv = pos->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    const auto bind = [&](IShaderResourceBinding* srb, const char* name, IDeviceObject* o) {
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            v->Set(o);
    };
    const auto common = [&](IShaderResourceBinding* srb) {
        bind(srb, "DGFog", g_fog.cb);
        bind(srb, "DGEpi", g_epi.cb);
        bind(srb, "g_epos", pos_srv);
        bind(srb, "g_smap", smap_srv);
        bind(srb, "g_cloud_sh", cloud_srv);
        if (ITextureView* mv = fog_move_view_or_dummy()) // net737
            bind(srb, "g_move_map", mv);
    };
    const auto to_srv = [&](ITexture* t) {
        StateTransitionDesc b{t, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE};
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &b);
    };
    // 1: точки линий (uv, глубина)
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_epi.pso_coord);
    common(g_epi.srb_coord);
    bind(g_epi.srb_coord, "g_ecoord_w", g_epi.coord->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_epi.srb_coord, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    {
        GpuScope gpu_scope_coord_(ctx, "epi_coord"); // net872
        ctx->DispatchCompute(DispatchComputeAttribs{(m + 7) / 8, (n + 7) / 8, 1});
    }
    to_srv(g_epi.coord);
    // net601: 1б - источники интерполяции (каждая 16-я точка и разрывы глубины); net871: и их список
    {
        static const Uint32 zero = 0;
        (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g_epi.src, 0, 4, &zero, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    IBufferView* src_uav = g_epi.src->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_epi.pso_breaks);
    common(g_epi.srb_breaks);
    bind(g_epi.srb_breaks, "g_ecoord", g_epi.coord->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_epi.srb_breaks, "g_eint_w", g_epi.eint->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    bind(g_epi.srb_breaks, "g_esrc_w", src_uav);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_epi.srb_breaks, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    {
        GpuScope gpu_scope_breaks_(ctx, "epi_breaks"); // net872
        ctx->DispatchCompute(DispatchComputeAttribs{(m + 63) / 64, n, 1}); // net872: группа - 64 точки одной линии
    }
    to_srv(g_epi.eint);
    // net871: аргументы марша по числу источников
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_epi.pso_args);
    bind(g_epi.srb_args, "g_esrc_w", src_uav);
    bind(g_epi.srb_args, "g_eargs", g_epi.args->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_epi.srb_args, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{1, 1, 1});
    // 2: марш в источниках интерполяции (net601; было - в каждой точке линии); net871: поток на источник из списка
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_epi.pso_march);
    common(g_epi.srb_march);
    bind(g_epi.srb_march, "g_ecoord", g_epi.coord->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_epi.srb_march, "g_esrc_w", src_uav);
    bind(g_epi.srb_march, "g_escat_w", g_epi.scat->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_epi.srb_march, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    {
        GpuScope gpu_scope_march_(ctx, "epi_march"); // net871: марш отдельно от прохода
        DispatchComputeIndirectAttribs ia;
        ia.pAttribsBuffer = g_epi.args;
        ia.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        ctx->DispatchComputeIndirect(ia);
    }
    to_srv(g_epi.scat);
    // 3: на экран
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_epi.pso_unwarp);
    common(g_epi.srb_unwarp);
    bind(g_epi.srb_unwarp, "g_ecoord", g_epi.coord->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_epi.srb_unwarp, "g_escat", g_epi.scat->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_epi.srb_unwarp, "g_eint", g_epi.eint->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind(g_epi.srb_unwarp, "g_eout", g_epi.out->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_epi.srb_unwarp, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    {
        GpuScope gpu_scope_unwarp_(ctx, "epi_unwarp"); // net872
        ctx->DispatchCompute(DispatchComputeAttribs{(pd.Width + 7) / 8, (pd.Height + 7) / 8, 1});
    }
    to_srv(g_epi.out);
    return true;
}

static ITexture* g_epi_result = nullptr; // net583: итог кадра (nullptr - нет)

ITexture* fog(const FogInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg)
        return nullptr;
    if (!g_fog.tried)
    {
        g_fog.tried = true;
        g_fog.ok = fog_create(dev);
        Msg("%s dg: pass fog %s", g_fog.ok ? "*" : "!", g_fog.ok ? "ready" : "failed");
    }
    if (!g_fog.ok)
        return nullptr;
    // net517: сетка по экрану - 160x90 / 240x135 / 320x180 (dg_fog_res), срезов 64; смена - новые цели, история заново
    {
        static constexpr Uint32 kW[3] = {160, 240, 320}, kH[3] = {90, 135, 180};
        const unsigned r = std::min(in.res, 2u);
        if (!g_fog.result || g_fog.gw != kW[r] || g_fog.gh != kH[r])
        {
            g_fog.media[0].Release();
            g_fog.media[1].Release();
            g_fog.result.Release();
            g_fog.plight.Release(); // net718
            TextureDesc td;
            td.Type = RESOURCE_DIM_TEX_3D;
            td.Width = kW[r];
            td.Height = kH[r];
            td.Depth = 64;
            td.MipLevels = 1;
            td.Format = TEX_FORMAT_RGBA16_FLOAT;
            td.Usage = USAGE_DEFAULT;
            td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
            td.Name = "dg fog media 0";
            dev->CreateTexture(td, nullptr, &g_fog.media[0]);
            td.Name = "dg fog media 1";
            dev->CreateTexture(td, nullptr, &g_fog.media[1]);
            td.Name = "dg fog result";
            dev->CreateTexture(td, nullptr, &g_fog.result);
            td.Name = "dg fog particle light"; // net718
            dev->CreateTexture(td, nullptr, &g_fog.plight);
            g_fog.media_valid = false;
            if (!g_fog.media[0] || !g_fog.media[1] || !g_fog.result || !g_fog.plight)
            {
                Msg("! dg: fog grid %ux%ux64 not created", kW[r], kH[r]);
                g_fog.result.Release();
                return nullptr;
            }
            g_fog.gw = kW[r];
            g_fog.gh = kH[r];
            Msg("* dg: fog grid %ux%ux64 RGBA16F x3", g_fog.gw, g_fog.gh);
        }
    }
    ITexture* smap = in.smap && in.cascades ? reg->find(in.smap) : nullptr;
    ITextureView* smap_srv = smap ? fog_smap_view(smap) : nullptr;
    const unsigned cascades = smap_srv ? std::min(in.cascades, 4u) : 0u;
    {
        // net519: разбор «тень солнца в тумане не работает» - откуда видимость: карта найдена, вид, каскадов, точка
        // камеры в каскаде 0 (uv, глубина); при первом кадре, при смене состояния и раз в 2 с при dg_fog_debug
        static u32 s_last_ms = 0;
        static int s_last_state = -1;
        const int state = (in.smap ? 1 : 0) | (smap ? 2 : 0) | (smap_srv ? 4 : 0) | (int(cascades) << 3);
        const u32 now_ms = GetTickCount();
        if (state != s_last_state || (in.debug && now_ms - s_last_ms > 2000))
        {
            s_last_state = state;
            s_last_ms = now_ms;
            const float* m = in.shadow; // каскад 0: строки Fmatrix
            const float cx = in.inv_view[12], cy = in.inv_view[13], cz = in.inv_view[14];
            const float u = cx * m[0] + cy * m[4] + cz * m[8] + m[12];
            const float v = cx * m[1] + cy * m[5] + cz * m[9] + m[13];
            const float z = cx * m[2] + cy * m[6] + cz * m[10] + m[14];
            const float w = cx * m[3] + cy * m[7] + cz * m[11] + m[15];
            if (smap)
            {
                const TextureDesc& d = smap->GetDesc();
                DiagMsg("~ dg: fog smap: engine %p, found yes (%ux%u x%u, fmt %u, dim %u), view %s, cascades %u | camera in "
                    "c0: uv (%.3f, %.3f) z %.4f w %.3f",
                    in.smap, d.Width, d.Height, d.ArraySize, unsigned(d.Format), unsigned(d.Type),
                    smap_srv ? "ok" : "none", cascades, u, v, z, w);
            }
            else
                DiagMsg("~ dg: fog smap: engine %p, found %s, cascades %u (in %u) | camera in c0: uv (%.3f, %.3f) z %.4f",
                    in.smap, "no", cascades, in.cascades, u, v, z);
            // net533: докуда хватает тени солнца - по горизонтали вперёд от камеры: дальняя точка в каждом каскаде
            // (шаг 5 м до 1000 м) - граница длинных лучей в тумане
            if (in.debug == 2 && cascades)
            {
                float fx = in.inv_view[8], fz = in.inv_view[10];
                const float fl = std::sqrt(fx * fx + fz * fz);
                if (fl > 1e-3f)
                {
                    fx /= fl;
                    fz /= fl;
                    float reach[4]{};
                    for (float d = 0.f; d <= 1000.f; d += 5.f)
                    {
                        const float px = cx + fx * d, py = cy, pz = cz + fz * d;
                        for (unsigned c = 0; c < cascades; ++c)
                        {
                            const float* s = in.shadow + c * 16;
                            const float su = px * s[0] + py * s[4] + pz * s[8] + s[12];
                            const float sv = px * s[1] + py * s[5] + pz * s[9] + s[13];
                            const float sz = px * s[2] + py * s[6] + pz * s[10] + s[14];
                            if (su > 0.01f && su < 0.99f && sv > 0.01f && sv < 0.99f && sz > 0.f && sz < 1.f)
                                reach[c] = d;
                        }
                    }
                    DiagMsg("~ dg: fog sun shadow reach (forward, m): c0 %.0f, c1 %.0f, c2 %.0f, c3 %.0f | fog far %.0f",
                        reach[0], reach[1], reach[2], reach[3], in.far_dist);
                }
            }
        }
    }
    if (!smap_srv)
        smap_srv = g_fog.dummy_smap->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    // net583: эпиполярные лучи солнца - если включены, солнце (антисолнце) есть и глубина сцены обёрнута Diligent
    g_epi_result = nullptr;
    ITexture* epi_pos = in.epi_strength > 0.f && in.epi_sun_side != 0.f && in.epi_position ? reg->find(in.epi_position) : nullptr;
    if (epi_pos && !g_epi.tried)
    {
        g_epi.tried = true;
        g_epi.ok = epi_create(dev);
        Msg("%s dg: pass epipolar %s", g_epi.ok ? "*" : "!", g_epi.ok ? "ready" : "failed");
    }
    const bool epi_on = epi_pos && g_epi.ok;

    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_fog"); // net584
    invalidate_state(ctx);
    // net737 (D1): подвижный туман - шаг объёма до сетки
    float move_org[3]{};
    g_fog_move_view = nullptr;
    if (in.move > 0.f)
    {
        if (!g_fmove.tried)
        {
            g_fmove.tried = true;
            g_fmove.ok = fog_move_create(dev);
            Msg("%s dg: fog motion %s", g_fmove.ok ? "*" : "!", g_fmove.ok ? "ready" : "failed");
        }
        if (g_fmove.ok)
            g_fog_move_view = fog_move_run(ctx, in, move_org);
    }
    else
        g_fmove.valid = false;
    {
        void* p = nullptr;
        ctx->MapBuffer(g_fog.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return nullptr;
        FogConstants c{};
        std::memcpy(c.inv_view, in.inv_view, sizeof(c.inv_view));
        std::memcpy(c.shadow, in.shadow, sizeof(c.shadow));
        std::memcpy(c.proj, in.proj, sizeof(c.proj));
        c.sun_dir[0] = in.sun_dir[0];
        c.sun_dir[1] = in.sun_dir[1];
        c.sun_dir[2] = in.sun_dir[2];
        c.sun_dir[3] = float(cascades);
        c.sun_color[0] = in.sun_color[0];
        c.sun_color[1] = in.sun_color[1];
        c.sun_color[2] = in.sun_color[2];
        c.sun_color[3] = in.sun_scale;
        c.ambient[0] = in.ambient[0];
        c.ambient[1] = in.ambient[1];
        c.ambient[2] = in.ambient[2];
        c.p[0] = std::max(in.density, 0.f);
        c.p[1] = std::max(in.height_falloff, 0.f);
        c.p[2] = std::clamp(in.anisotropy, -0.95f, 0.95f);
        // дрожание среза по кадрам (Хальтон 2) - TAA сглаживает ступени 64 срезов
        {
            float f = 1.f, r = 0.f;
            for (unsigned i = (in.frame & 15) + 1; i; i /= 2)
            {
                f *= 0.5f;
                r += f * float(i % 2);
            }
            c.p[3] = r;
        }
        const float near_z = std::max(in.near_dist, 0.05f);
        const float far_z = std::max(in.far_dist, near_z * 2.f);
        c.p2[0] = near_z;
        c.p2[1] = far_z;
        c.p2[2] = std::log(far_z / near_z);
        c.p2[3] = in.camera_y;
        std::memcpy(c.prev_view, in.prev_view, sizeof(c.prev_view)); // net498
        std::memcpy(c.prev_vp, in.prev_viewproj, sizeof(c.prev_vp));
        c.hist[0] = in.history && g_fog.media_valid ? 1.f : 0.f;
        c.hist[1] = std::clamp(in.blend, 0.02f, 1.f);
        c.hist[2] = float(g_fog.lights ? std::min(in.light_count, 40u) : 0u); // net515; net535: до 40
        c.hist[3] = std::max(in.light_scale, 0.f);
        c.noise[0] = in.noise_offset[0]; // net501
        c.noise[1] = in.noise_offset[1];
        c.noise[2] = in.noise_offset[2];
        c.noise[3] = 1.f / std::max(in.noise_size, 1.f);
        c.noise2[0] = std::clamp(in.noise, 0.f, 1.f);
        c.dbg[0] = float(in.debug); // net518
        c.dbg[1] = std::clamp(in.iso, 0.f, 1.f); // net522
        c.dbg[2] = std::max(in.rain_scatter, 0.f); // net525
        if (in.dust && in.dust_count) // net544
        {
            const unsigned n = std::min(in.dust_count, 32u);
            for (unsigned i = 0; i < n; ++i)
            {
                std::memcpy(&c.dust[i * 4], in.dust + i * 5, 4 * sizeof(float));
                c.dust_k[i] = in.dust[i * 5 + 4];
            }
            c.dbg[3] = float(n);
        }
        if (in.lsm && in.lsm_count) // net526
            std::memcpy(c.lsm_m, in.lsm, std::min(in.lsm_count, 4u) * 16 * sizeof(float));
        {
            // net559: тень облаков - карта прошлого кадра (лучи солнца в разрывах облаков)
            ITextureView* cv = nullptr;
            float cx = 0.f, cz = 0.f, size = 1.f;
            if (in.cloud_shadow > 0.f && clouds_shadow_view(cv, cx, cz, size))
            {
                c.cshadow[0] = cx;
                c.cshadow[1] = cz;
                c.cshadow[2] = 1.f / std::max(size, 1.f);
                c.cshadow[3] = in.cloud_shadow;
            }
        }
        if (in.indoor && g_fog.indoor_tex) // net523
        {
            c.indoor[0] = in.indoor_origin[0];
            c.indoor[1] = in.indoor_origin[1];
            c.indoor[2] = in.indoor_origin[2];
            c.indoor[3] = 1.f / (float(in.indoor_w) * in.indoor_cell);
            c.indoor2[0] = 1.f / (float(in.indoor_h) * in.indoor_cell);
            c.indoor2[1] = std::max(in.indoor_dust, 0.f);
            c.indoor2[2] = std::clamp(in.indoor_ambient, 0.f, 1.f);
            c.indoor2[3] = 1.f;
        }
        if (in.water && in.water_w && in.mist_density > 0.f) // net643
        {
            c.mist[0] = in.water_origin[0];
            c.mist[1] = in.water_origin[1];
            c.mist[2] = 1.f / (float(in.water_w) * std::max(in.water_cell, 0.1f));
            c.mist[3] = in.mist_density;
            c.mist2[0] = 1.f / std::max(in.mist_height, 0.1f);
            c.mist2[1] = 1.f;
            c.mist2[2] = std::max(in.mist_light, 0.f); // net649
        }
        c.epi_flag[0] = epi_on ? 1.f : 0.f; // net583: солнце - у эпиполярного прохода
        if (g_fog_move_view) // net737
        {
            c.move[0] = move_org[0];
            c.move[1] = move_org[1];
            c.move[2] = move_org[2];
            c.move[3] = 1.f / float(kMoveW);
            c.move2[0] = 1.f / float(kMoveH);
            c.move2[1] = 1.f;
        }
        c.grid[0] = float(g_fog.gw); // net517
        c.grid[1] = float(g_fog.gh);
        {
            const auto halton = [](unsigned i, unsigned b) {
                float f = 1.f, r = 0.f;
                for (; i; i /= b)
                {
                    f /= float(b);
                    r += f * float(i % b);
                }
                return r;
            };
            const unsigned k = (in.frame & 15) + 1;
            const bool jit = in.history && g_fog.media_valid;
            c.grid[2] = jit ? halton(k, 2) - 0.5f : 0.f;
            c.grid[3] = jit ? halton(k, 3) - 0.5f : 0.f;
        }
        std::memcpy(p, &c, sizeof(c));
        ctx->UnmapBuffer(g_fog.cb, MAP_WRITE);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_fog.pso_inject);
    if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_smap"))
        v->Set(smap_srv);
    // net498: пишем media[cur], прошлый кадр - media[cur ^ 1]
    ITexture* media_out = g_fog.media[g_fog.cur];
    ITexture* media_prev = g_fog.media[g_fog.cur ^ 1];
    if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_prev"))
        v->Set(media_prev->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    {
        // net523: карта «под крышей» - R8 w x h x w, создаётся при первом вызове или смене размера, запись каждый кадр
        if (in.indoor && (!g_fog.indoor_tex || g_fog.indoor_dims[0] != in.indoor_w || g_fog.indoor_dims[1] != in.indoor_h))
        {
            g_fog.indoor_tex.Release();
            TextureDesc td;
            td.Type = RESOURCE_DIM_TEX_3D;
            td.Width = in.indoor_w;
            td.Height = in.indoor_h;
            td.Depth = in.indoor_w;
            td.MipLevels = 1;
            td.Format = TEX_FORMAT_R8_UNORM;
            td.Usage = USAGE_DEFAULT;
            td.BindFlags = BIND_SHADER_RESOURCE;
            td.Name = "dg fog indoor";
            dev->CreateTexture(td, nullptr, &g_fog.indoor_tex);
            g_fog.indoor_dims[0] = in.indoor_w;
            g_fog.indoor_dims[1] = in.indoor_h;
            if (!g_fog.indoor_tex)
                Msg("! dg: fog indoor map %ux%ux%u not created", in.indoor_w, in.indoor_h, in.indoor_w);
        }
        ITexture* itex = in.indoor && g_fog.indoor_tex ? g_fog.indoor_tex.RawPtr() : g_fog.dummy_indoor.RawPtr();
        if (in.indoor && g_fog.indoor_tex)
        {
            const Box box{0, in.indoor_w, 0, in.indoor_h, 0, in.indoor_w};
            TextureSubResData sub;
            sub.pData = in.indoor;
            sub.Stride = in.indoor_w;
            sub.DepthStride = Uint64(in.indoor_w) * in.indoor_h;
            (::xray::render::dg::state_foreign(), ctx)->UpdateTexture(g_fog.indoor_tex, 0, 0, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        }
        if (itex)
            if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_indoor_map"))
                v->Set(itex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    }
    {
        // net643: карта воды - RG32F w x w, создаётся при первом вызове или смене размера, запись каждый кадр
        const bool want = in.water && in.water_w && in.mist_density > 0.f;
        if (want && (!g_fog.water_tex || g_fog.water_dim != in.water_w))
        {
            g_fog.water_tex.Release();
            TextureDesc td;
            td.Type = RESOURCE_DIM_TEX_2D;
            td.Width = td.Height = in.water_w;
            td.MipLevels = 1;
            td.Format = TEX_FORMAT_RG32_FLOAT;
            td.Usage = USAGE_DEFAULT;
            td.BindFlags = BIND_SHADER_RESOURCE;
            td.Name = "dg fog water";
            dev->CreateTexture(td, nullptr, &g_fog.water_tex);
            g_fog.water_dim = in.water_w;
        }
        if (want && g_fog.water_tex)
        {
            const Box box{0, in.water_w, 0, in.water_w};
            TextureSubResData sub;
            sub.pData = in.water;
            sub.Stride = Uint64(in.water_w) * 2 * sizeof(float);
            (::xray::render::dg::state_foreign(), ctx)->UpdateTexture(g_fog.water_tex, 0, 0, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        }
        ITexture* wtex = want && g_fog.water_tex ? g_fog.water_tex.RawPtr() : g_fog.dummy_water.RawPtr();
        if (wtex)
            if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_water"))
                v->Set(wtex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    }
    if (g_fog.lights) // net515: источники кадра
    {
        void* lp = nullptr;
        ctx->MapBuffer(g_fog.lights, MAP_WRITE, MAP_FLAG_DISCARD, lp);
        if (lp)
        {
            std::memset(lp, 0, 40 * 3 * 16);
            if (in.lights && in.light_count)
                std::memcpy(lp, in.lights, std::min(in.light_count, 40u) * 3 * 16);
            ctx->UnmapBuffer(g_fog.lights, MAP_WRITE);
        }
        if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_lights"))
            v->Set(g_fog.lights->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    }
    if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_cloud_sh")) // net559
    {
        ITextureView* cv = nullptr;
        float cx = 0.f, cz = 0.f, size = 1.f;
        if (!clouds_shadow_view(cv, cx, cz, size) && g_fog.dummy_cloud)
            cv = g_fog.dummy_cloud->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        if (cv)
            v->Set(cv);
    }
    if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_lsm")) // net526
    {
        ITexture* lt = g_fog.lsm ? g_fog.lsm.RawPtr() : g_fog.dummy_smap.RawPtr();
        v->Set(lt->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    }
    if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_move_map")) // net737
        if (ITextureView* mv = fog_move_view_or_dummy())
            v->Set(mv);
    if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out"))
        v->Set(media_out->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    if (IShaderResourceVariable* v = g_fog.srb_inject->GetVariableByName(SHADER_TYPE_COMPUTE, "g_plight")) // net718
        v->Set(g_fog.plight->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_fog.srb_inject, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(g_fog.gw + 7) / 8, (g_fog.gh + 7) / 8, 64});

    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_fog.pso_integrate);
    if (IShaderResourceVariable* v = g_fog.srb_integrate->GetVariableByName(SHADER_TYPE_COMPUTE, "g_in"))
        v->Set(media_out->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (IShaderResourceVariable* v = g_fog.srb_integrate->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out"))
        v->Set(g_fog.result->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_fog.srb_integrate, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(g_fog.gw + 7) / 8, (g_fog.gh + 7) / 8, 1});
    // итог читает движок (D3D11 напрямую) - в состояние чтения шейдером, UAV снять
    StateTransitionDesc barrier[2]{{g_fog.result.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
        STATE_TRANSITION_FLAG_UPDATE_STATE}, {g_fog.plight.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
        STATE_TRANSITION_FLAG_UPDATE_STATE}}; // net718: и свет для частиц
    (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(2, barrier);
    if (epi_on) // net583
    {
        const u64 te = frame_census::enabled() ? frame_census::now_ns() : 0;
        GpuScope gpu_scope_epi_(ctx, "pass_epipolar"); // net584
        ITextureView* cv = nullptr;
        float cx = 0.f, cz = 0.f, size = 1.f;
        if (!clouds_shadow_view(cv, cx, cz, size) && g_fog.dummy_cloud)
            cv = g_fog.dummy_cloud->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        if (epi_run(dev, ctx, in, epi_pos, smap_srv, cv))
            g_epi_result = exported(g_epi.out);
        if (te)
            frame_census::add_time("dg", "pass_epipolar", frame_census::now_ns() - te);
    }
    invalidate_state(ctx);
    g_fog.cur ^= 1; // net498
    g_fog.media_valid = true;
    if (t0)
        frame_census::add_time("dg", "pass_fog", frame_census::now_ns() - t0);
    return exported(g_fog.result);
}

ITexture* epipolar_result() { return g_epi_result; } // net583
ITexture* fog_particle_light() { return g_fog.plight ? exported(g_fog.plight) : nullptr; } // net718
namespace
{
ITexture* fog_plight_texture() { return g_fog.plight && g_fog.media_valid ? g_fog.plight.RawPtr() : nullptr; } // net719
}

// net526: тень прожектора для тумана - область источника из слоя 0 карты прожекторов (её затрёт следующая группа)
// в свой слой 512x512; из 2x2 точек берётся ближняя (тень не «просачивается» при уменьшении)
namespace
{
constexpr char kLsmSource[] = R"(
cbuffer DGLsm
{
    float4 g_rect; // xy - угол области (доли карты), z - сторона (доли), w - слой назначения
};
Texture2DArray<float> g_src;
RWTexture2DArray<float> g_dst;
RWStructuredBuffer<uint> g_stat; // net529: разбор - мин, макс глубины (asuint), сколько 0 и сколько 1
)" DG_WAVE_HLSL R"(

[numthreads(8, 8, 1)]
void cs_lsm(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= 512u))
        return;
    uint w, h, e;
    g_src.GetDimensions(w, h, e);
    const float2 size = float2(w, h);
    const float2 uv = g_rect.xy + (float2(id.xy) + 0.5) / 512.0 * g_rect.z;
    const float2 q = g_rect.z / 512.0 * 0.25; // четверть текселя назначения
    const int2 lo = int2(g_rect.xy * size), hi = int2((g_rect.xy + g_rect.z) * size) - 1;
    float d = 1.0;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        const float2 o = float2((k & 1) ? q.x : -q.x, (k & 2) ? q.y : -q.y);
        const int2 p = clamp(int2((uv + o) * size), lo, hi);
        d = min(d, g_src.Load(int4(p, 0, 0)));
    }
    g_dst[uint3(id.xy, uint(g_rect.w))] = d;
    dg_min(g_stat, 0, asuint(max(d, 0.0))); // net869
    dg_max(g_stat, 1, asuint(max(d, 0.0)));
    if (d <= 0.0)
        dg_count(g_stat, 2);
    if (d >= 0.99999)
        dg_count(g_stat, 3);
}
)";

bool lsm_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kLsmSource;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.Name = "cs_lsm";
    ci.EntryPoint = "cs_lsm";
    RefCntAutoPtr<IDataBlob> log;
    dg_create_shader(dev, ci, &g_fog.cs_lsm, &log);
    if (!g_fog.cs_lsm)
    {
        Msg("! dg: shader 'cs_lsm' failed: %s",
            log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    BufferDesc bd;
    bd.Name = "dg fog lsm constants";
    bd.Size = 16;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_fog.cb_lsm);
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg fog lsm";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.pCS = g_fog.cs_lsm;
    dev->CreateComputePipelineState(pci, &g_fog.pso_lsm);
    if (!g_fog.cb_lsm || !g_fog.pso_lsm)
        return false;
    g_fog.pso_lsm->CreateShaderResourceBinding(&g_fog.srb_lsm, true);
    if (!g_fog.srb_lsm)
        return false;
    if (IShaderResourceVariable* v = g_fog.srb_lsm->GetVariableByName(SHADER_TYPE_COMPUTE, "DGLsm"))
        v->Set(g_fog.cb_lsm);
    TextureDesc td;
    td.Type = RESOURCE_DIM_TEX_2D_ARRAY;
    td.Width = td.Height = 512;
    td.ArraySize = 4;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_R32_FLOAT;
    td.Usage = USAGE_DEFAULT;
    td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
    td.Name = "dg fog light shadows";
    dev->CreateTexture(td, nullptr, &g_fog.lsm);
    {
        BufferDesc sb;
        sb.Name = "dg fog lsm stat";
        sb.Size = 16;
        sb.Usage = USAGE_DEFAULT;
        sb.BindFlags = BIND_UNORDERED_ACCESS;
        sb.Mode = BUFFER_MODE_STRUCTURED;
        sb.ElementByteStride = 4;
        dev->CreateBuffer(sb, nullptr, &g_fog.lsm_stat);
        BufferDesc rb;
        rb.Name = "dg fog lsm stat readback";
        rb.Size = 16;
        rb.Usage = USAGE_STAGING;
        rb.CPUAccessFlags = CPU_ACCESS_READ;
        dev->CreateBuffer(rb, nullptr, &g_fog.lsm_stat_rb);
    }
    return g_fog.lsm != nullptr;
}
} // namespace

bool fog_light_shadow_copy(ITexture* smap, unsigned slot, const float rect[3])
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !smap || slot > 3 || !g_fog.ok) // туман ещё не создан - тени не нужны
        return false;
    if (!g_fog.lsm_tried)
    {
        g_fog.lsm_tried = true;
        const bool ok = lsm_create(dev);
        Msg("%s dg: fog light shadows %s", ok ? "*" : "!", ok ? "ready (512x512 x4)" : "failed - fog lights without shadows");
        if (!ok)
            g_fog.lsm.Release();
    }
    if (!g_fog.lsm)
        return false;
    ITexture* src = reg->find(smap);
    ITextureView* srv = src ? fog_smap_view(src) : nullptr;
    if (!srv)
        return false;
    const std::uint64_t t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    {
        void* p = nullptr;
        ctx->MapBuffer(g_fog.cb_lsm, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        const float c[4] = {rect[0], rect[1], rect[2], float(slot)};
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_fog.cb_lsm, MAP_WRITE);
    }
    // net529: разбор - раз в 2 с: прошлый замер в лог, этот - в буфер (читаем через 2 с, без ожидания GPU)
    static auto stat_time = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const bool stat = g_fog.lsm_stat && g_fog.lsm_stat_rb && slot == 0 && now - stat_time > std::chrono::seconds(2);
    if (stat)
    {
        stat_time = now;
        if (g_fog.lsm_stat_pending)
        {
            void* rp = nullptr;
            ctx->MapBuffer(g_fog.lsm_stat_rb, MAP_READ, MAP_FLAG_NONE, rp);
            if (rp)
            {
                Uint32 s[4];
                std::memcpy(s, rp, sizeof(s));
                ctx->UnmapBuffer(g_fog.lsm_stat_rb, MAP_READ);
                float mn, mx;
                std::memcpy(&mn, &s[0], 4);
                std::memcpy(&mx, &s[1], 4);
                const TextureDesc& d = src->GetDesc();
                DiagMsg("~ dg: fog lsm: slot0 depth min %.5f max %.5f, zero %u, one %u of 262144 | rect %.4f %.4f %.4f | "
                    "smap %ux%u x%u fmt %u",
                    mn, mx, s[2], s[3], g_fog.lsm_stat_rect[0], g_fog.lsm_stat_rect[1], g_fog.lsm_stat_rect[2], d.Width,
                    d.Height, d.ArraySize, unsigned(d.Format));
            }
        }
        std::memcpy(g_fog.lsm_stat_rect, rect, 3 * sizeof(float));
    }
    if (g_fog.lsm_stat) // каждую копию с нуля - в буфере итог последней копии
    {
        const Uint32 init[4] = {0xFFFFFFFFu, 0u, 0u, 0u};
        (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g_fog.lsm_stat, 0, sizeof(init), init, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_fog.pso_lsm);
    if (IShaderResourceVariable* v = g_fog.srb_lsm->GetVariableByName(SHADER_TYPE_COMPUTE, "g_stat"))
        v->Set(g_fog.lsm_stat->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    if (IShaderResourceVariable* v = g_fog.srb_lsm->GetVariableByName(SHADER_TYPE_COMPUTE, "g_src"))
        v->Set(srv);
    if (IShaderResourceVariable* v = g_fog.srb_lsm->GetVariableByName(SHADER_TYPE_COMPUTE, "g_dst"))
        v->Set(g_fog.lsm->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_fog.srb_lsm, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{512 / 8, 512 / 8, 1});
    if (stat)
    {
        (::xray::render::dg::state_foreign(), ctx)->CopyBuffer(g_fog.lsm_stat, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_fog.lsm_stat_rb, 0, 16,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        g_fog.lsm_stat_pending = true;
    }
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "fog_lsm_copy", frame_census::now_ns() - t0);
    return true;
}

// net537 (dg_plan 3.12): небо - физическая атмосфера (Hillaire 2020, «A Scalable and Production Ready Sky and
// Atmosphere Rendering Technique»). Таблицы: пропускание 256x64 (высота x угол), многократное рассеяние 32x32
// (высота x угол солнца), вид неба 192x108 (азимут от солнца x широта, сжатие к горизонту) - каждый кадр, км.
// Небо (sky2.ps) смешивает вид неба с кубами погоды (dg_sky_mix); облака пока - из кубов
namespace
{
constexpr char kSkySource[] = R"(
cbuffer DGSky
{
    float4 g_sun;   // xyz - направление НА солнце (мир), w - высота камеры над землёй, км
    float4 g_mie;   // x - множитель Ми (дымка погоды), y - альбедо земли, z - множитель Рэлея, w - g Ми (net543)
    float4 g_tone;  // net542: rgb - цвет неба погоды, w - доля куба B (смешение кубов погоды)
    float4 g_tone2; // net542: x - яркость атмосферы (dg_sky_p.x), y - кубы есть; net546: z - доля атмосферы
                    // (dg_sky_mix с ночью), w - тон ЗП (dg_sky_tone)
};
TextureCube<float4> g_env0; // net546: кубы окружения погоды (#small) - окружающий свет и отражения
TextureCube<float4> g_env1;
SamplerState g_env0_sampler;
SamplerState g_env1_sampler;
Texture2D<float4> g_tonelut; // net546: таблица тона (строка 0 - отношение, 1 - средняя атмосфера)
SamplerState g_tonelut_sampler;
RWTexture2DArray<float4> g_env_out;
TextureCube<float4> g_cube0; // net542: кубы неба погоды (A, B) - эталон цвета по высоте
TextureCube<float4> g_cube1;
SamplerState g_cube0_sampler;
SamplerState g_cube1_sampler;
Texture2D<float4> g_view;
SamplerState g_view_sampler;
RWTexture2D<float4> g_out;
RWStructuredBuffer<uint> g_stat; // net538: разбор вида неба - NaN, Inf, макс и мин яркости (asuint)
)" DG_WAVE_HLSL R"(
Texture2D<float4> g_trans;
Texture2D<float4> g_ms;
SamplerState g_trans_sampler;
SamplerState g_ms_sampler;

static const float kPi = 3.14159265;
static const float kBottom = 6360.0;
static const float kTop = 6460.0;
static const float3 kRayleigh = float3(5.802, 13.558, 33.1) * 1e-3;
static const float kMieScat = 3.996e-3;
static const float kMieAbs = 4.40e-3;
static const float3 kOzone = float3(0.650, 1.881, 0.085) * 1e-3;

struct Medium
{
    float3 scat_r;
    float3 scat_m;
    float3 ext;
};

Medium medium(float r)
{
    const float h = max(r - kBottom, 0.0);
    const float dr = exp(-h / 8.0) * g_mie.z;
    const float dm = exp(-h / 1.2) * g_mie.x;
    const float doz = max(0.0, 1.0 - abs(h - 25.0) / 15.0);
    Medium m;
    m.scat_r = kRayleigh * dr;
    m.scat_m = kMieScat * dm;
    m.ext = m.scat_r + m.scat_m + kMieAbs * dm + kOzone * doz;
    return m;
}

// расстояние до сферы радиуса R от точки на высоте r по косинусу зенита mu; < 0 - нет пересечения
float ray_sphere(float r, float mu, float R)
{
    const float d = r * r * (mu * mu - 1.0) + R * R;
    if (d < 0.0)
        return -1.0;
    const float s = sqrt(d);
    const float t1 = -r * mu - s, t2 = -r * mu + s;
    return t1 > 0.0 ? t1 : (t2 > 0.0 ? t2 : -1.0);
}

bool hits_ground(float r, float mu) { return mu < 0.0 && r * r * (mu * mu - 1.0) + kBottom * kBottom >= 0.0; }

// параметризация Брюнетона для таблицы пропускания
float2 trans_uv(float r, float mu)
{
    const float H = sqrt(kTop * kTop - kBottom * kBottom);
    const float rho = sqrt(max(r * r - kBottom * kBottom, 0.0));
    const float d = max(-r * mu + sqrt(max(r * r * (mu * mu - 1.0) + kTop * kTop, 0.0)), 0.0);
    const float dmin = kTop - r, dmax = rho + H;
    return float2((d - dmin) / max(dmax - dmin, 1e-4), rho / H);
}

float3 transmittance(float r, float mu) { return g_trans.SampleLevel(g_trans_sampler, trans_uv(r, mu), 0).rgb; }

float3 multiscatter(float r, float mu_s)
{
    const float2 uv = float2(mu_s * 0.5 + 0.5, (r - kBottom) / (kTop - kBottom));
    return g_ms.SampleLevel(g_ms_sampler, uv, 0).rgb;
}

float phase_r(float c) { return 3.0 / (16.0 * kPi) * (1.0 + c * c); }
float phase_m(float c)
{
    const float g = clamp(g_mie.w, 0.5, 0.98); // net543: dg_sky_glow
    const float k = 3.0 / (8.0 * kPi) * (1.0 - g * g) / (2.0 + g * g);
    return k * (1.0 + c * c) / pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5);
}

// 1) пропускание до верха атмосферы
[numthreads(8, 8, 1)]
void cs_trans(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= uint2(256, 64)))
        return;
    const float2 uv = (float2(id.xy) + 0.5) / float2(256, 64);
    const float H = sqrt(kTop * kTop - kBottom * kBottom);
    const float rho = H * uv.y;
    const float r = sqrt(rho * rho + kBottom * kBottom);
    const float dmin = kTop - r, dmax = rho + H;
    const float d = dmin + uv.x * (dmax - dmin);
    const float mu = d == 0.0 ? 1.0 : clamp((H * H - rho * rho - d * d) / (2.0 * r * d), -1.0, 1.0);
    const int n = 40;
    const float dt = d / n;
    float3 od = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const float t = (i + 0.5) * dt;
        const float ri = sqrt(r * r + t * t + 2.0 * r * mu * t);
        od += medium(ri).ext * dt;
    }
    g_out[id.xy] = float4(exp(-od), 1.0);
}

// 2) многократное рассеяние (приближение Hillaire: 2-й порядок по сфере направлений, ряд 1 / (1 - f_ms))
[numthreads(8, 8, 1)]
void cs_ms(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= uint2(32, 32)))
        return;
    const float2 uv = (float2(id.xy) + 0.5) / 32.0;
    const float mu_s = uv.x * 2.0 - 1.0;
    const float r = kBottom + uv.y * (kTop - kBottom) + 0.01;
    const float3 sun = float3(sqrt(saturate(1.0 - mu_s * mu_s)), mu_s, 0.0);
    float3 L = 0.0, fms = 0.0;
    const int N = 64;
    for (int k = 0; k < N; ++k)
    {
        // сфера Фибоначчи
        const float z = 1.0 - 2.0 * (k + 0.5) / N;
        const float phi = k * 2.39996323;
        const float s = sqrt(saturate(1.0 - z * z));
        const float3 dir = float3(s * cos(phi), z, s * sin(phi));
        const float mu = dir.y;
        const bool ground = hits_ground(r, mu);
        const float tmax = ground ? ray_sphere(r, mu, kBottom) : ray_sphere(r, mu, kTop);
        if (tmax <= 0.0)
            continue;
        const int n = 20;
        const float dt = tmax / n;
        float3 T = 1.0;
        for (int i = 0; i < n; ++i)
        {
            const float t = (i + 0.5) * dt;
            const float3 p = float3(0, r, 0) + dir * t;
            const float ri = length(p);
            const float mus = dot(p, sun) / ri;
            const Medium m = medium(ri);
            const float3 st = exp(-m.ext * dt);
            const float3 scat = m.scat_r + m.scat_m;
            const float3 sunT = hits_ground(ri, mus) ? 0.0 : transmittance(ri, mus);
            const float3 S = sunT * scat / (4.0 * kPi);
            L += T * (S - S * st) / max(m.ext, 1e-6);
            fms += T * (scat - scat * st) / max(m.ext, 1e-6);
            T *= st;
        }
        if (ground)
        {
            const float3 p = float3(0, r, 0) + dir * tmax;
            const float mus = dot(normalize(p), sun);
            L += T * transmittance(kBottom, mus) * saturate(mus) * g_mie.y / kPi;
        }
    }
    L /= N;
    fms /= N;
    g_out[id.xy] = float4(L / max(1.0 - fms, 1e-3), 1.0);
}

// 4) net542: тон ЗП - по высоте (32 пояса, сжатие к горизонту как у вида) средний цвет кубов погоды (в единицах
// неба sky2.ps: куб x цвет неба) против среднего атмосферы (x яркость x среднее цвета неба): отношение по каналам.
// Небо и туман умножают атмосферу на него (доля dg_sky_tone) - цвет поясов как в ЗП, свечение у солнца - атмосферы
[numthreads(32, 1, 1)]
void cs_tone(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= 32)
        return;
    const float c = (id.x + 0.5) / 32.0;
    const float lat = c * c * (kPi * 0.5);
    float3 cube = 0.0, atm = 0.0;
    for (int k = 0; k < 16; ++k)
    {
        const float az = (k + 0.5) / 16.0 * 2.0 * kPi;
        const float3 d = float3(cos(lat) * cos(az), sin(lat), cos(lat) * sin(az));
        const float3 a = g_cube0.SampleLevel(g_cube0_sampler, d, 3).rgb;
        const float3 b = g_cube1.SampleLevel(g_cube1_sampler, d, 3).rgb;
        cube += lerp(a, b, g_tone.w);
        // азимут от солнца - по горизонтальным проекциям
        const float2 sh = g_sun.xz, vh = d.xz;
        const float ls = length(sh), lv = length(vh);
        const float ca = (ls > 1e-4 && lv > 1e-4) ? dot(sh / ls, vh / lv) : 1.0;
        atm += g_view.SampleLevel(g_view_sampler, float2(acos(clamp(ca, -1.0, 1.0)) / kPi, c * 0.5 + 0.5), 0).rgb;
    }
    cube = cube / 16.0 * g_tone.rgb;
    const float3 atm_raw = atm / 16.0;
    atm = atm_raw * g_tone2.x * dot(g_tone.rgb, 1.0 / 3.0);
    float3 r = g_tone2.y > 0.5 ? cube / max(atm, 1e-4) : 1.0;
    // net543: строка 0 - отношение, строка 1 - средняя атмосфера пояса (единицы таблицы вида): светлее кубов
    // атмосфера не умножается (иначе ореол у солнца раздувается во всё небо), а получает прибавку среднего
    g_out[uint2(id.x, 0)] = float4(clamp(r, 0.0, 16.0), 1.0);
    g_out[uint2(id.x, 1)] = float4(atm_raw, 1.0);
}

// 5) net546: куб окружения из атмосферы - 32x32 x 6, в единицах текселя куба погоды (#small): атмосфера с тоном ЗП
// x яркость x среднее цвета неба / цвет неба (обратное к sky2.ps), смешение с кубами погоды по доле. hmodel берёт его
// вместо кубов погоды: окружающий свет и отражения неба - по времени, погоде и стороне солнца каждый кадр
float3 cube_dir(uint3 id)
{
    const float2 uv = (float2(id.xy) + 0.5) / 32.0 * 2.0 - 1.0;
    const float u = uv.x, v = uv.y;
    switch (id.z)
    {
    case 0: return float3(1.0, -v, -u);
    case 1: return float3(-1.0, -v, u);
    case 2: return float3(u, 1.0, v);
    case 3: return float3(u, -1.0, -v);
    case 4: return float3(u, -v, 1.0);
    default: return float3(-u, -v, -1.0);
    }
}

#ifdef DG_ENV_CLOUDS
float4 cl_march(float3 d, uint steps, float jit, bool detail); // net560: облака (kCloudsSource)
#endif
[numthreads(8, 8, 1)]
void cs_env(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= 32u) || id.z >= 6u)
        return;
    const float3 d = normalize(cube_dir(id));
    const float3 w0 = g_env0.SampleLevel(g_env0_sampler, d, 0).rgb;
    const float3 w1 = g_env1.SampleLevel(g_env1_sampler, d, 0).rgb;
    const float3 weather = lerp(w0, w1, g_tone.w);
    // атмосфера в этом направлении (как dg_atmosphere в dg_sky.h: ниже горизонта - горизонт)
    const float lat = asin(clamp(max(d.y, 0.0), 0.0, 1.0));
    const float2 sh = g_sun.xz, vh = d.xz;
    const float ls = length(sh), lv = length(vh);
    const float ca = (ls > 1e-4 && lv > 1e-4) ? dot(sh / ls, vh / lv) : 1.0;
    const float c = sqrt(lat / (kPi * 0.5));
    const float3 atm = g_view.SampleLevel(g_view_sampler, float2(acos(clamp(ca, -1.0, 1.0)) / kPi, c * 0.5 + 0.5), 0).rgb;
    const float3 r = g_tonelut.SampleLevel(g_tonelut_sampler, float2(c, 0.25), 0).rgb;
    const float3 avg = g_tonelut.SampleLevel(g_tonelut_sampler, float2(c, 0.75), 0).rgb;
    float3 toned = lerp(atm, atm * min(r, 1.0) + avg * max(r - 1.0, 0.0), saturate(g_tone2.w));
#ifdef DG_ENV_CLOUDS
    // net560: небо за облаками - окружающий свет в пасмурную погоду серее, в отражениях - облака
    if (d.y > 0.0)
    {
        const float4 cl = cl_march(d, 24u, 0.5, false);
        toned = toned * cl.a + cl.rgb;
    }
#endif
    const float3 sc = max(g_tone.rgb, 1e-3);
    const float3 E = toned * g_tone2.x * dot(sc, 1.0 / 3.0) / sc;
    // ниже горизонта у атмосферы земли нет (горизонт) - снизу свет от земли погоды: к кубу погоды за 15 градусов
    const float k = saturate(g_tone2.z) * saturate(1.0 + d.y * 4.0);
    g_env_out[id] = float4(lerp(weather, E, k), 1.0);
}

// 3) вид неба из точки камеры: u - азимут от солнца (0..pi), v - широта со сжатием к горизонту
[numthreads(8, 8, 1)]
void cs_view(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= uint2(192, 108)))
        return;
    const float2 uv = (float2(id.xy) + 0.5) / float2(192, 108);
    const float az = uv.x * kPi;
    const float c = uv.y * 2.0 - 1.0;
    const float lat = sign(c) * c * c * (kPi * 0.5);
    const float sun_el = asin(clamp(g_sun.y, -1.0, 1.0));
    const float3 sun = float3(cos(sun_el), sin(sun_el), 0.0);
    const float3 dir = float3(cos(lat) * cos(az), sin(lat), cos(lat) * sin(az));
    const float r = kBottom + max(g_sun.w, 0.01);
    const float mu = dir.y;
    const bool ground = hits_ground(r, mu);
    const float tmax = ground ? ray_sphere(r, mu, kBottom) : ray_sphere(r, mu, kTop);
    float3 L = 0.0, T = 1.0;
    if (tmax > 0.0)
    {
        const float cv = dot(dir, sun);
        const float pr = phase_r(cv), pm = phase_m(cv);
        const int n = 32;
        float t0 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            // шаги гуще у камеры (квадратично)
            const float t1 = tmax * pow((i + 1.0) / n, 2.0);
            const float dt = t1 - t0;
            const float t = 0.5 * (t0 + t1);
            t0 = t1;
            const float3 p = float3(0, r, 0) + dir * t;
            const float ri = length(p);
            const float mus = dot(p, sun) / ri;
            const Medium m = medium(ri);
            const float3 st = exp(-m.ext * dt);
            const float3 sunT = hits_ground(ri, mus) ? 0.0 : transmittance(ri, mus);
            const float3 S = sunT * (m.scat_r * pr + m.scat_m * pm) + multiscatter(ri, mus) * (m.scat_r + m.scat_m);
            L += T * (S - S * st) / max(m.ext, 1e-6);
            T *= st;
        }
    }
    g_out[id.xy] = float4(L, dot(T, 1.0 / 3.0));
    const float l = dot(L, 1.0 / 3.0); // net538: разбор
    if (isnan(l)) // net869
        dg_count(g_stat, 0);
    else if (isinf(l))
        dg_count(g_stat, 1);
    else
    {
        dg_max(g_stat, 2, asuint(max(l, 0.0)));
        dg_min(g_stat, 3, asuint(max(l, 0.0)));
    }
}
)";

struct SkyConstants
{
    float sun[4];
    float mie[4];
    float tone[4]; // net542
    float tone2[4];
};

struct SkyState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs[5]; // net542: 3 - тон по кубам; net546: 4 - куб окружения
    RefCntAutoPtr<IPipelineState> pso[5];
    RefCntAutoPtr<IShaderResourceBinding> srb[5];
    RefCntAutoPtr<ITexture> tone; // net542: 32x1 - отношение куб / атмосфера по высоте
    RefCntAutoPtr<ITexture> dummy_cube; // net542: кубов нет - 1x1, тон 1
    RefCntAutoPtr<ITexture> env; // net546: куб окружения 32x32 x 6, мипы
    RefCntAutoPtr<ITextureView> env_uav;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IBuffer> cb_a; // net1117: копия констант неба для очереди compute (динамический буфер действует только в контексте записи)
    unsigned char last[256]{}; // net1117: последние константы неба (байты) - для cb_a
    RefCntAutoPtr<ITexture> trans, ms, view;
    RefCntAutoPtr<IBuffer> stat, stat_rb; // net538: разбор
    bool stat_pending{};
    float stat_in[5]{};
    bool env_ready{}; // net546
    ITexture* env_e0{}; // net560: кубы окружения погоды этого кадра (реестр) - для куба с облаками
    ITexture* env_e1{};
    float last_params[3]{-1.f, -1.f, -1.f}; // пропускание и многократное - только при смене дымки/альбедо
};
SkyState g_sky;

bool sky_create(IRenderDevice* dev)
{
    static const char* names[5] = {"cs_trans", "cs_ms", "cs_view", "cs_tone", "cs_env"};
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kSkySource;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    for (int i = 0; i < 5; ++i)
    {
        ci.Desc.Name = names[i];
        ci.EntryPoint = names[i];
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &g_sky.cs[i], &log);
        if (!g_sky.cs[i])
        {
            Msg("! dg: shader '%s' failed: %s", names[i],
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return false;
        }
    }
    BufferDesc bd;
    bd.Name = "dg sky constants";
    bd.Size = sizeof(SkyConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_sky.cb);
    if (!g_sky.cb)
        return false;
    SamplerDesc lin;
    lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
    lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_COMPUTE, "g_trans", lin}, {SHADER_TYPE_COMPUTE, "g_ms", lin},
        {SHADER_TYPE_COMPUTE, "g_cube0", lin}, {SHADER_TYPE_COMPUTE, "g_cube1", lin}, {SHADER_TYPE_COMPUTE, "g_view", lin},
        {SHADER_TYPE_COMPUTE, "g_env0", lin}, {SHADER_TYPE_COMPUTE, "g_env1", lin}, {SHADER_TYPE_COMPUTE, "g_tonelut", lin}};
    for (int i = 0; i < 5; ++i)
    {
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = names[i];
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
        pci.PSODesc.ResourceLayout.NumImmutableSamplers = 8;
        pci.pCS = g_sky.cs[i];
        dev->CreateComputePipelineState(pci, &g_sky.pso[i]);
        if (!g_sky.pso[i])
            return false;
        g_sky.pso[i]->CreateShaderResourceBinding(&g_sky.srb[i], true);
        if (!g_sky.srb[i])
            return false;
        if (IShaderResourceVariable* v = g_sky.srb[i]->GetVariableByName(SHADER_TYPE_COMPUTE, "DGSky"))
            v->Set(g_sky.cb);
    }
    const auto tex = [&](const char* name, Uint32 w, Uint32 h, RefCntAutoPtr<ITexture>& out) {
        TextureDesc td;
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = w;
        td.Height = h;
        td.MipLevels = 1;
        td.Format = TEX_FORMAT_RGBA16_FLOAT;
        td.Usage = USAGE_DEFAULT;
        td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
        td.Name = name;
        dev->CreateTexture(td, nullptr, &out);
        return out != nullptr;
    };
    {
        BufferDesc sb;
        sb.Name = "dg sky stat";
        sb.Size = 16;
        sb.Usage = USAGE_DEFAULT;
        sb.BindFlags = BIND_UNORDERED_ACCESS;
        sb.Mode = BUFFER_MODE_STRUCTURED;
        sb.ElementByteStride = 4;
        dev->CreateBuffer(sb, nullptr, &g_sky.stat);
        BufferDesc rb;
        rb.Name = "dg sky stat readback";
        rb.Size = 16;
        rb.Usage = USAGE_STAGING;
        rb.CPUAccessFlags = CPU_ACCESS_READ;
        dev->CreateBuffer(rb, nullptr, &g_sky.stat_rb);
    }
    {
        TextureDesc cd;
        cd.Type = RESOURCE_DIM_TEX_CUBE;
        cd.Width = cd.Height = 1;
        cd.ArraySize = 6;
        cd.MipLevels = 1;
        cd.Format = TEX_FORMAT_RGBA8_UNORM;
        cd.Usage = USAGE_IMMUTABLE;
        cd.BindFlags = BIND_SHADER_RESOURCE;
        cd.Name = "dg sky dummy cube";
        const Uint32 px = 0xFFFFFFFFu;
        TextureSubResData sub[6];
        for (auto& s : sub)
            s = TextureSubResData{&px, 4};
        TextureData data;
        data.pSubResources = sub;
        data.NumSubresources = 6;
        dev->CreateTexture(cd, &data, &g_sky.dummy_cube);
    }
    {
        // net546: куб окружения (32x32 x 6, RGBA16F, 6 мипов): запись - вычислительным, мипы - GenerateMips
        TextureDesc ed;
        ed.Type = RESOURCE_DIM_TEX_CUBE;
        ed.Width = ed.Height = 32;
        ed.ArraySize = 6;
        ed.MipLevels = 6;
        ed.Format = TEX_FORMAT_RGBA16_FLOAT;
        ed.Usage = USAGE_DEFAULT;
        ed.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS | BIND_RENDER_TARGET;
        ed.MiscFlags = MISC_TEXTURE_FLAG_GENERATE_MIPS;
        ed.Name = "dg sky env cube";
        dev->CreateTexture(ed, nullptr, &g_sky.env);
        if (g_sky.env)
        {
            TextureViewDesc vd;
            vd.ViewType = TEXTURE_VIEW_UNORDERED_ACCESS;
            vd.TextureDim = RESOURCE_DIM_TEX_2D_ARRAY;
            vd.MostDetailedMip = 0;
            vd.NumMipLevels = 1;
            vd.FirstArraySlice = 0;
            vd.NumArraySlices = 6;
            vd.Name = "dg sky env uav";
            g_sky.env->CreateView(vd, &g_sky.env_uav);
        }
        if (!g_sky.env || !g_sky.env_uav)
            Msg("! dg: sky env cube not created - ambient from weather cubes");
    }
    return tex("dg sky transmittance", 256, 64, g_sky.trans) && tex("dg sky multiscatter", 32, 32, g_sky.ms) &&
        tex("dg sky view", 192, 108, g_sky.view) && tex("dg sky tone", 32, 2, g_sky.tone) && g_sky.dummy_cube;
}
} // namespace

// ---- net548 (3.12/3.13): шум облаков - 3D-текстуры, запекаются один раз (compute, библиотека dg_noise.h) ----
// Форма 128³ RGBA8: r - Перлин-Уорли (fbm Перлина 4 окт. «размыт» Уорли), g/b/a - Уорли (1 - F1, 3 окт.) частот
// 4/8/16. Деталь 32³ RGBA8: r/g/b - Уорли частот 2/4/8. Тайлятся (период = частота). Мипы - GenerateMips.
// Проверка: 16 + 16 текселей читаются обратно и сверяются с тем же расчётом на ЦП (xrCore/Math/Noise.hpp).
namespace
{
constexpr char kCloudNoiseSource[] = R"(
cbuffer DGCloudBake
{
    uint4 g_bake; // x - первый слой z, y - размер, z - зерно
};
RWTexture3D<unorm float4> g_out;
Texture3D<float4> g_shape;
Texture3D<float4> g_detail;
RWStructuredBuffer<float4> g_probe;

float cn_remap(float v, float a, float b, float c, float d) { return c + (v - a) / (b - a) * (d - c); }
float cn_worley(float3 p, int f, uint s) { return 1.0 - xn_fbm3(p * float(f), 3, s, int3(f, f, f), 2u, 0.5); }

float4 cn_shape(uint3 c, uint size, uint s)
{
    const float3 p = (float3(c) + 0.5) / float(size);
    const float pf = saturate(xn_fbm3(p * 4.0, 4, s, int3(4, 4, 4), 1u, 0.5) * 0.5 + 0.5);
    const float w1 = cn_worley(p, 4, s + 10u), w2 = cn_worley(p, 8, s + 20u), w3 = cn_worley(p, 16, s + 30u);
    const float wf = w1 * 0.625 + w2 * 0.25 + w3 * 0.125;
    return float4(saturate(cn_remap(pf, wf - 1.0, 1.0, 0.0, 1.0)), w1, w2, w3);
}

float4 cn_detail(uint3 c, uint size, uint s)
{
    const float3 p = (float3(c) + 0.5) / float(size);
    return float4(cn_worley(p, 2, s + 40u), cn_worley(p, 4, s + 50u), cn_worley(p, 8, s + 60u), 1.0);
}

[numthreads(4, 4, 4)]
void cs_shape(uint3 id : SV_DispatchThreadID)
{
    const uint3 c = id + uint3(0, 0, g_bake.x);
    if (any(c >= g_bake.yyy))
        return;
    g_out[c] = cn_shape(c, g_bake.y, g_bake.z);
}

[numthreads(4, 4, 4)]
void cs_detail(uint3 id : SV_DispatchThreadID)
{
    const uint3 c = id + uint3(0, 0, g_bake.x);
    if (any(c >= g_bake.yyy))
        return;
    g_out[c] = cn_detail(c, g_bake.y, g_bake.z);
}

uint3 cn_probe_texel(uint i, uint size) { return uint3((i * 37u + 5u) % size, (i * 53u + 11u) % size, (i * 71u + 3u) % size); }

[numthreads(32, 1, 1)]
void cs_probe(uint3 id : SV_DispatchThreadID)
{
    const uint i = id.x;
    if (i < 16u)
        g_probe[i] = g_shape.Load(int4(cn_probe_texel(i, 128u), 0));
    else if (i < 32u)
        g_probe[i] = g_detail.Load(int4(cn_probe_texel(i - 16u, 32u), 0));
}
)";

// библиотека шума (shaders\dg\dg_noise.h) - текстом, как префикс вычислительных шейдеров DG
const std::string& noise_library()
{
    static std::string lib;
    static bool tried = false;
    if (!tried)
    {
        tried = true;
        if (IReader* r = FS.r_open("$game_shaders$", "dg\\dg_noise.h"))
        {
            lib.assign(static_cast<const char*>(r->pointer()), r->length());
            FS.r_close(r);
            if (lib.size() >= 3 && static_cast<unsigned char>(lib[0]) == 0xEF) // BOM
                lib.erase(0, 3);
        }
        if (lib.empty())
            Msg("! dg: shaders\\dg\\dg_noise.h not found");
    }
    return lib;
}

struct CloudNoiseState
{
    bool tried{}, ok{}, baked{}, probe_pending{};
    u32 probe_wait{}; // кадров после запекания - чтение без ожидания GPU
    u32 seed{};
    RefCntAutoPtr<IShader> cs[3];
    RefCntAutoPtr<IPipelineState> pso[3];
    RefCntAutoPtr<IShaderResourceBinding> srb[3];
    RefCntAutoPtr<IBuffer> cb, probe, probe_rb;
    RefCntAutoPtr<ITexture> shape, detail;
};
CloudNoiseState g_cnoise;

// тот же расчёт на ЦП - эталон для проверки запечённого
namespace cpu_cn
{
namespace xn = xr::noise;
float worley(const xn::v3& p, int f, u32 s)
{
    return 1.f - xn::fbm3({p.x * float(f), p.y * float(f), p.z * float(f)}, 3, s, {xn::s32(f), xn::s32(f), xn::s32(f)}, xn::kind::worley);
}
void texel(u32 i, u32 size, u32& x, u32& y, u32& z) { x = (i * 37u + 5u) % size, y = (i * 53u + 11u) % size, z = (i * 71u + 3u) % size; }
void shape(u32 i, u32 s, float out[4])
{
    u32 x, y, z;
    texel(i, 128u, x, y, z);
    const xn::v3 p{(float(x) + 0.5f) / 128.f, (float(y) + 0.5f) / 128.f, (float(z) + 0.5f) / 128.f};
    const float pf = std::clamp(xn::fbm3({p.x * 4.f, p.y * 4.f, p.z * 4.f}, 4, s, {4, 4, 4}, xn::kind::perlin) * 0.5f + 0.5f, 0.f, 1.f);
    const float w1 = worley(p, 4, s + 10u), w2 = worley(p, 8, s + 20u), w3 = worley(p, 16, s + 30u);
    const float wf = w1 * 0.625f + w2 * 0.25f + w3 * 0.125f;
    const float a = wf - 1.f;
    out[0] = std::clamp((pf - a) / (1.f - a), 0.f, 1.f);
    out[1] = w1, out[2] = w2, out[3] = w3;
}
void detail(u32 i, u32 s, float out[4])
{
    u32 x, y, z;
    texel(i, 32u, x, y, z);
    const xn::v3 p{(float(x) + 0.5f) / 32.f, (float(y) + 0.5f) / 32.f, (float(z) + 0.5f) / 32.f};
    out[0] = worley(p, 2, s + 40u), out[1] = worley(p, 4, s + 50u), out[2] = worley(p, 8, s + 60u), out[3] = 1.f;
}
} // namespace cpu_cn

bool cloud_noise_create(IRenderDevice* dev)
{
    const std::string& lib = noise_library();
    if (lib.empty())
        return false;
    const std::string src = lib + kCloudNoiseSource;
    static const char* names[3] = {"cs_shape", "cs_detail", "cs_probe"};
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = src.c_str();
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.UseCombinedTextureSamplers = true;
    for (int i = 0; i < 3; ++i)
    {
        ci.Desc.Name = names[i];
        ci.EntryPoint = names[i];
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &g_cnoise.cs[i], &log);
        if (!g_cnoise.cs[i])
        {
            Msg("! dg: shader '%s' failed: %s", names[i],
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return false;
        }
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = names[i];
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.pCS = g_cnoise.cs[i];
        dev->CreateComputePipelineState(pci, &g_cnoise.pso[i]);
        if (!g_cnoise.pso[i])
            return false;
        g_cnoise.pso[i]->CreateShaderResourceBinding(&g_cnoise.srb[i], true);
        if (!g_cnoise.srb[i])
            return false;
    }
    BufferDesc bd;
    bd.Name = "dg cloud noise constants";
    bd.Size = 16;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_cnoise.cb);
    BufferDesc pd;
    pd.Name = "dg cloud noise probe";
    pd.Size = 32 * 16;
    pd.Usage = USAGE_DEFAULT;
    pd.BindFlags = BIND_UNORDERED_ACCESS;
    pd.Mode = BUFFER_MODE_STRUCTURED;
    pd.ElementByteStride = 16;
    dev->CreateBuffer(pd, nullptr, &g_cnoise.probe);
    BufferDesc rd;
    rd.Name = "dg cloud noise probe readback";
    rd.Size = 32 * 16;
    rd.Usage = USAGE_STAGING;
    rd.CPUAccessFlags = CPU_ACCESS_READ;
    dev->CreateBuffer(rd, nullptr, &g_cnoise.probe_rb);
    const auto tex3 = [&](const char* name, Uint32 n, RefCntAutoPtr<ITexture>& out) {
        TextureDesc td;
        td.Name = name;
        td.Type = RESOURCE_DIM_TEX_3D;
        td.Width = td.Height = n;
        td.Depth = n;
        // net854: GenerateMips у D3D12 Diligent - только 2D/куб (3D: «Mipmap generation is currently only supported for
        // 2D and cube textures» - шум облаков не создавался); там - один мип (выборка с LOD берёт мип 0)
        const bool mips = api_d3d11();
        td.MipLevels = mips ? 0 : 1; // полная цепочка
        td.Format = TEX_FORMAT_RGBA8_UNORM;
        td.Usage = USAGE_DEFAULT;
        td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS | BIND_RENDER_TARGET;
        td.MiscFlags = mips ? MISC_TEXTURE_FLAG_GENERATE_MIPS : MISC_TEXTURE_FLAG_NONE;
        dev->CreateTexture(td, nullptr, &out);
        return out != nullptr;
    };
    if (!g_cnoise.cb || !g_cnoise.probe || !g_cnoise.probe_rb || !tex3("dg cloud shape 128", 128, g_cnoise.shape) ||
        !tex3("dg cloud detail 32", 32, g_cnoise.detail))
        return false;
    for (auto& srb : g_cnoise.srb)
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGCloudBake"))
            v->Set(g_cnoise.cb);
    g_cnoise.seed = xr::noise::seed_str(0u, "clouds");
    return true;
}

void cloud_noise_bake(IDeviceContext* ctx)
{
    const auto t0 = std::chrono::steady_clock::now();
    const auto run = [&](int k, ITexture* out, u32 size) {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_cnoise.pso[k]);
        if (IShaderResourceVariable* v = g_cnoise.srb[k]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out"))
            v->Set(out->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
        // по 32 слоя за вызов - не держать GPU одним долгим вызовом
        for (u32 z0 = 0; z0 < size; z0 += 32)
        {
            void* p = nullptr;
            ctx->MapBuffer(g_cnoise.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
            if (!p)
                return;
            const u32 c[4] = {z0, size, g_cnoise.seed, 0u};
            std::memcpy(p, c, sizeof(c));
            ctx->UnmapBuffer(g_cnoise.cb, MAP_WRITE);
            (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_cnoise.srb[k], RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            const u32 depth = std::min(32u, size - z0);
            ctx->DispatchCompute(DispatchComputeAttribs{size / 4, size / 4, (depth + 3) / 4});
        }
        StateTransitionDesc tb{out, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
            STATE_TRANSITION_FLAG_UPDATE_STATE};
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &tb);
        if (out->GetDesc().MipLevels > 1) // net854
            (::xray::render::dg::state_foreign(), ctx)->GenerateMips(out->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    };
    run(0, g_cnoise.shape, 128);
    run(1, g_cnoise.detail, 32);
    // проверка: 32 текселя мипа 0 - в буфер, чтение через кадр
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_cnoise.pso[2]);
    const auto set = [&](const char* n, IDeviceObject* o) {
        if (IShaderResourceVariable* v = g_cnoise.srb[2]->GetVariableByName(SHADER_TYPE_COMPUTE, n))
            v->Set(o);
    };
    set("g_shape", g_cnoise.shape->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_detail", g_cnoise.detail->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_probe", g_cnoise.probe->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_cnoise.srb[2], RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{1, 1, 1});
    (::xray::render::dg::state_foreign(), ctx)->CopyBuffer(g_cnoise.probe, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_cnoise.probe_rb, 0, 32 * 16,
        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    g_cnoise.probe_pending = true;
    g_cnoise.baked = true;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    Msg("* dg: cloud noise baked: shape 128^3, detail 32^3 (RGBA8, mips), seed %08x, submit %.2f ms", g_cnoise.seed, ms);
}

void cloud_noise_check(IDeviceContext* ctx)
{
    void* rp = nullptr;
    if (++g_cnoise.probe_wait < 4)
        return; // через 4 кадра копия уже готова - Map не ждёт GPU
    g_cnoise.probe_pending = false;
    ctx->MapBuffer(g_cnoise.probe_rb, MAP_READ, MAP_FLAG_NONE, rp);
    if (!rp)
        return;
    float gpu[32 * 4];
    std::memcpy(gpu, rp, sizeof(gpu));
    ctx->UnmapBuffer(g_cnoise.probe_rb, MAP_READ);
    float worst = 0.f, mean[8]{};
    for (u32 i = 0; i < 32; ++i)
    {
        float cpu[4];
        if (i < 16)
            cpu_cn::shape(i, g_cnoise.seed, cpu);
        else
            cpu_cn::detail(i - 16, g_cnoise.seed, cpu);
        for (int c = 0; c < 4; ++c)
        {
            worst = std::max(worst, std::fabs(cpu[c] - gpu[i * 4 + c]));
            mean[(i < 16 ? 0 : 4) + c] += gpu[i * 4 + c] / 16.f;
        }
    }
    // RGBA8: шаг 1/255, плюс расхождение float ЦП/GPU
    Msg("%s dg: cloud noise check: max |cpu - gpu| %.4f (%s) | shape mean %.2f %.2f %.2f %.2f, detail mean %.2f %.2f %.2f",
        worst < 0.006f ? "*" : "!", worst, worst < 0.006f ? "ok" : "MISMATCH", mean[0], mean[1], mean[2], mean[3], mean[4],
        mean[5], mean[6]);
}

// раз в жизни устройства: запечь, через кадр - сверить
void cloud_noise_step(IRenderDevice* dev, IDeviceContext* ctx)
{
    if (!g_cnoise.tried)
    {
        g_cnoise.tried = true;
        g_cnoise.ok = cloud_noise_create(dev);
        if (!g_cnoise.ok)
            Msg("! dg: cloud noise not created");
    }
    if (!g_cnoise.ok)
        return;
    if (!g_cnoise.baked)
        cloud_noise_bake(ctx);
    else if (g_cnoise.probe_pending)
        cloud_noise_check(ctx);
}
} // namespace

// ---- net549 (3.12): объёмные облака - луч через слой (сферическая оболочка над планетой), в разрешении 1/2 ----
// Форма - 3D-шум net548 (Перлин-Уорли + Уорли, эрозия деталью), покрытие по месту - тот же шум на очень низкой
// частоте; профиль по высоте - по типу (слоистые .. кучевые .. кучево-дождевые). Свет - солнце через атмосферу
// (таблица пропускания) и луч к солнцу (6 шагов), многократное рассеяние - октавы (Wrenninge), фаза - две
// Хеньи-Гринстейна; небо - средняя таблица вида. Вывод RGBA16F: rgb - свет облаков в единицах таблицы вида (как
// атмосфера), a - пропускание. sky2.ps: атмосфера x a + rgb. Дальние облака гаснут в дымке (40 км)
namespace
{
constexpr char kCloudsSource[] = R"(
cbuffer DGClouds
{
    float4 g_cv[4];   // строки Fmatrix вид -> мир; [3].xyz - камера (м)
    float4 g_cproj;   // _11, _22, _31, _32 проекции (с дрожанием TAA)
    float4 g_cscreen; // xy - размер вывода, zw - 1 / размер
    float4 g_clayer;  // x - низ слоя (км над землёй), y - толщина (км), z - покрытие 0..1, w - тип 0..1
    float4 g_cparam;  // x - плотность (1/км), y - шагов, z - кадр, w - сила неба (окружающий свет)
    float4 g_cwind;   // xz - сдвиг шума ветром (км), y - высота камеры над землёй (км), w - дымка (км)
    float4 g_clayer2; // net550: x - сила солнца в облаках (dg_clouds_sun); net561: y - тайл формы (км), z - тайл
                      // детали (км), w - эрозия краёв деталью (0..1)
    float4 g_cshadow;  // net558: тень облаков - xy центр области (мир xz, км), z размер (км), w сила
    float4 g_cshadow2; // net558: xyz - на источник света сцены (солнце/луна)
    float4 g_cvary;    // net563: x - разброс высоты облаков по месту (0 - все одинаковые)
    float4 g_ccirrus;  // net565: перистые - x высота (км), y покрытие 0..1, zw сдвиг ветром (км, в осях полос)
    float4 g_ccirrus2; // net565: x оптическая толща при плотности 1, y масштаб (км), zw направление полос (мир xz)
    float4 g_cprev[3]; // net566: оси вида прошлого кадра (мир: i, j, k) - перепроекция накопления
    float4 g_cprevp;   // net566: _11, _22, _31, _32 проекции прошлого кадра
    float4 g_ctemp;    // net566: x - вес истории (0 - без накопления), y - история есть (1)
    float4 g_calto;    // net569: средний ярус - x низ (км), y толщина (км), z покрытие 0..1, w тип (0 пелена - 1 барашки)
    float4 g_calto2;   // net569: x плотность (1/км), y масштаб ячеек (км), zw сдвиг ветром (км)
    float4 g_cstorm;   // net571: x гроза 0..1, y толщина слоя с башнями (км, >= толщины), z слоисто-дождевые 0..1,
                       // w полосы дождя под облаками (0..1)
    float4 g_cflash;   // net575: вспышка молнии в облаке - xz от камеры (км), y высота над землёй (км), w сила
    float4 g_cflash2;  // net575: rgb цвет вспышки, w радиус свечения в облаке (км)
    float4 g_ccirrus3; // net570: верхний ярус - x пелена (перисто-слоистые) 0..1, y рябь (перисто-кучевые) 0..1,
                       // z сила гало, w - ярус есть (любой вид > 0)
    float4 g_cshaft;   // net581: сумеречные лучи - x сила (0 - нет)
                       // mm15: y - «потолок темноты» света в облаке (dg_clouds_floor, 0 - нет), z - доля уровня
                       // погоды в свете низа облаков (dg_clouds_tone, 0 - нет), w - свет дня: во сколько раз
                       // свет облаков ярче воздуха под ними (dg_daylight.h; 1 и меньше - как было)
    float4 g_cchk;     // net578: шахматка - x вкл, y смещение 0..3 этого кадра, zw размер сырого кадра (четверть)
    float4 g_ccache;   // net587: кеш неба - x сила (0 нет), y срок (кадров), z номер кадра кеша, w кадр сброса
};
Texture2D<float4> g_craw;  // net566: облака этого кадра (cs_clouds) - вход cs_cresolve
Texture2D<float4> g_chist; // net566: накопленные облака прошлого кадра
SamplerState g_chist_sampler;
SamplerState g_craw_sampler; // net578: билинейная дорисовка шахматки
// net587: кеш неба по направлениям (октаэдр верхней полусферы) - накопленные облака и штамп кадра записи
Texture2D<float4> g_ccache_tex;
Texture2D<float> g_cstamp;
SamplerState g_ccache_tex_sampler;
SamplerState g_cstamp_sampler;
RWTexture2D<float4> g_ccache_out;
RWTexture2D<float> g_cstamp_out;
static const float kCacheSize = 2048.0;
float2 cl_oct_uv(float3 d)
{
    const float2 p = d.xz / (abs(d.x) + abs(d.y) + abs(d.z));
    return float2(p.x + p.y, p.x - p.y) * 0.5 + 0.5;
}
float3 cl_oct_dir(float2 uv)
{
    const float2 a = uv * 2.0 - 1.0;
    const float2 p = float2(a.x + a.y, a.x - a.y) * 0.5;
    return normalize(float3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y));
}
Texture3D<float4> g_cshape;
Texture3D<float4> g_cdetail;
SamplerState g_cshape_sampler;
SamplerState g_cdetail_sampler;

float cl_remap(float v, float a, float b, float c, float d) { return c + (v - a) / (b - a) * (d - c); }

// профиль по высоте h (0 - низ, 1 - верх слоя): тип 0 - тонкий слоистый, 1 - башня кучево-дождевого
float cl_profile(float h, float t)
{
    const float top = lerp(0.3, 1.0, t);
    // net566: низ и верх - плавно (было h / 0,07 - плоское основание полкой)
    return smoothstep(0.0, 0.16, h) * smoothstep(0.0, 1.0, saturate((top - h) / max(0.35 * top, 0.05)));
}

// плотность 0..1 в точке: q - мир (км, xz со сдвигом ветра), alt - высота над землёй (км), h - доля слоя
float cl_density(float3 q, float alt, float h, bool cheap)
{
    const float wm = g_cshape.SampleLevel(g_cshape_sampler, float3(q.x / 48.0, q.z / 48.0, 0.5), 2.0).r;
    // net563: облака разной высоты - тип (верх) и низ по месту (шум ~16 км): одни плоские, другие башнями, низ
    // чуть выше/ниже; иначе вдали все одной толщины
    const float2 v = g_cshape.SampleLevel(g_cshape_sampler, float3(q.x / 16.0, q.z / 16.0, 0.21), 1.0).gb;
    const float vary = g_cvary.x;
    // net571: гроза - очаги (ячейки ~16 км по размытому шуму) сами по себе, не зависят от покрытия и типа слоя:
    // в очаге башня кучево-дождевого выше слоя (до g_cstorm.y км толщины), наковальня - плоская шапка у верха шире
    // башни (по всему очагу)
    const float storm = g_cstorm.x;
    const float top_max = g_cstorm.y / g_clayer.y; // верх грозы в толщинах слоя (>= 1)
    // net573: очаг - по шуму ~40 км без мипа (мип 3 давал «квадратные» очаги: линейная выборка по крупным текселям);
    // башня - по своему шуму, со сдвигом по высоте (наклон ветром) и сужением к верху (купол, не призма)
    // net574: искривление пространства (domain warp) 3D-шумом ±1,5 км - маски очага и башни иначе 2D, вытянутые по
    // высоте: стены ровные, как у призмы; с ним стены гуляют по высоте
    float2 w3 = 0.0;
    if (storm > 0.0)
        w3 = g_cshape.SampleLevel(g_cshape_sampler, float3(q.x / 6.0, q.z / 6.0, alt / 3.0), 1.0).gb - 0.5;
    const float2 wq = q.xz + w3 * 3.0;
    const float vb = g_cshape.SampleLevel(g_cshape_sampler, float3(wq.x / 40.0, wq.y / 40.0, 0.61), 0.0).g;
    const float kb = storm * smoothstep(0.5, 0.75, vb);
    const float hr = saturate(h / max(top_max, 1.0));
    const float vt = kb > 0.0 ? g_cshape.SampleLevel(g_cshape_sampler,
                                    float3((wq.x + hr * 1.6) / 12.0, (wq.y + hr * 0.7) / 12.0, 0.43), 0.0).g
                              : 0.0;
    // net574: мягкая маска башни - край режет 3D-шум формы (клубы), а не контур маски
    const float k = kb * smoothstep(0.3, 0.8, vt);
    const float t_loc = max(saturate(g_clayer.w + (v.x - 0.5) * 2.2 * vary), k);
    // net571: слоисто-дождевые - покрытие почти сплошное (лишь редкие просветы), ровная тёмная пелена; в очагах
    // грозы - нет (там башни)
    const float nimbo = g_cstorm.z * (1.0 - kb);
    float cov = lerp(g_clayer.z + (wm - 0.67) * 1.5, 0.9 + (wm - 0.5) * 0.4, nimbo);
    // сечение башни сужается к верху (купол): у низа - полное покрытие ядра, к верху башни - ноль
    const float top_k = lerp(1.0, top_max, k);
    cov = max(cov, k * 0.8 * saturate(1.0 - pow(saturate(h / top_k), 3.0)));
    const float b_loc = saturate((v.y - 0.35) * 0.6 * vary) * (1.0 - nimbo) * (1.0 - k);
    const float top_x = lerp(1.0, top_max, k);
    const float top_a = lerp(1.0, top_max, kb);
    // net574: низ и верх наковальни - с искривлением (не плоская плита)
    const float h_an = h + w3.x * 0.25 * top_a;
    const float anvil =
        kb * smoothstep(top_a * 0.74, top_a * 0.9, h_an) * (1.0 - smoothstep(top_a * 0.92, top_a, h_an + w3.y * 0.1 * top_a));
    cov = saturate(cov + anvil * 0.55);
    if (cov <= 0.0)
        return 0.0;
    float4 n = g_cshape.SampleLevel(g_cshape_sampler, float3(q.x, q.z, alt) / g_clayer2.y, 0); // net561
    // net573: в башне форма мельче (клубы «цветной капусты», а не гладкие стены) - вторая выборка, смесь по k (не
    // масштаб по месту: он сжимал бы шум на краю башни)
    // net611: «соты» на башнях - мелкие ячейки Уорли (канал r) второй выборки x0,4; теперь x0,7 и только fbm (g/b/a)
    if (k > 0.01)
        n.gba = lerp(n.gba, g_cshape.SampleLevel(g_cshape_sampler, float3(q.x, q.z, alt) / (g_clayer2.y * 0.7), 0).gba, k);
    const float fbm = n.g * 0.625 + n.b * 0.25 + n.a * 0.125;
    // net566: высота в профиле - с шумом формы (±7 % слоя): низ и верх не плоские «полки» (видимая слоистость)
    const float h_loc = (h - b_loc) / max(1.0 - b_loc, 0.1) + (fbm - 0.5) * 0.14;
    // профиль: обычные - по типу; башни - растянуты до top_x; слоисто-дождевые - ровная толща от низа до 0,85 слоя
    float prof = h_loc > 0.0 ? cl_profile(saturate(h_loc / top_x), t_loc) : 0.0;
    const float prof_ns = smoothstep(-0.1, 0.25, h_loc) * smoothstep(0.0, 0.25, 0.85 - h_loc);
    // net573: наковальня - с шумом формы (неровный низ и край), не плоская плита
    prof = max(lerp(prof, prof_ns, nimbo), anvil * saturate(0.3 + fbm * 1.1));
    float base = cl_remap(n.r, fbm - 1.0, 1.0, 0.0, 1.0) * prof;
    base = saturate(cl_remap(base, 1.0 - cov, 1.0, 0.0, 1.0)) * cov;
    if (cheap || base <= 0.0)
        return base;
    const float3 d = g_cdetail.SampleLevel(g_cdetail_sampler, float3(q.x, q.z, alt) / g_clayer2.z, 0).rgb;
    float hf = d.r * 0.625 + d.g * 0.25 + d.b * 0.125;
    hf = lerp(hf, 1.0 - hf, saturate(h * 4.0)); // внизу - клочья, вверху - «вата»
    // net561: эрозия краёв сильнее (было 0,35) и резче переход: края кучевых - чёткие, не «дым»; net571: пелена и
    // наковальня - мягче (размытые, волокнистые края)
    const float soft = max(nimbo * 0.7, anvil * 0.2); // net574: наковальня - почти как кучевые (детали края)
    const float er = saturate(cl_remap(base, hf * g_clayer2.w * (1.0 - soft), 1.0, 0.0, 1.0));
    // net562: резкость края - плотность растёт быстрее порога (настоящий край облака - скачок, а не полкилометра
    // «дымки» малой плотности: при 30/км плотность 0,1 прозрачна на сотни метров)
    const float ks = lerp(g_cshadow2.w, 1.5, soft);
    return saturate((er - 0.04) * ks);
}

float cl_hg(float c, float g) { const float k = 1.0 + g * g - 2.0 * g * c; return (1.0 - g * g) / (4.0 * kPi * k * sqrt(k)); }
float cl_phase(float c, float s) { return lerp(cl_hg(c, 0.8 * s), cl_hg(c, -0.3 * s), 0.25); }

// net569: исходник длиннее 16 КБ - кусками (C2026)
)" R"(
// свет неба для облака - средняя таблица вида на 30° (4 азимута)
float3 cl_sky()
{
    float3 sky = 0.0;
    [unroll] for (int k = 0; k < 4; ++k)
        sky += g_view.SampleLevel(g_view_sampler, float2((k + 0.5) / 4.0, 0.789), 0).rgb;
    return sky * 0.25 * g_cparam.w;
}

// net569: средний ярус (высококучевые / высокослоистые) - тонкий объёмный слой выше кучевых: тип 0 - ровная пелена
// (высокослоистые: солнце как сквозь матовое стекло), 1 - ячейки-«барашки» Уорли (высококучевые), между - смесь.
// Плотность 0..1 в точке (мир xz, км), h - доля толщины слоя
float cl_alto_density(float2 xz, float h)
{
    const float cov = g_calto.z;
    if (cov <= 0.0)
        return 0.0;
    const float2 p = xz + g_calto2.zw;
    const float s = g_calto2.y;
    // крупное покрытие (8 масштабов): поля и разрывы яруса
    const float m = g_cshape.SampleLevel(g_cshape_sampler, float3(p / (s * 8.0), 0.67), 1.0).r;
    const float c = saturate(cov + (m - 0.6) * 1.3);
    if (c <= 0.0)
        return 0.0;
    const float t = g_calto.w;
    const float4 n = g_cshape.SampleLevel(g_cshape_sampler, float3(p / s, 0.29 + h * 0.08), 0);
    const float v = lerp(n.r, n.g * 0.7 + n.b * 0.3, t);
    float base = saturate(cl_remap(v, 1.0 - c, 1.0, 0.0, 1.0));
    // по толщине: барашки - купола (к краю ячейки тоньше), пелена - почти ровная
    const float prof = 4.0 * h * (1.0 - h);
    base = saturate(base * lerp(1.2, 2.2, t) - (1.0 - prof) * lerp(0.25, 1.0, t));
    if (base <= 0.0)
        return 0.0;
    const float er = g_cdetail.SampleLevel(g_cdetail_sampler, float3(p / (s * 0.25), h), 0).r;
    return saturate(cl_remap(base, er * lerp(0.15, 0.4, t), 1.0, 0.0, 1.0));
}

// net569: средний ярус в направлении d - rgb свет, a пропускание; 10 шагов через слой, к свету 2 шага
float4 cl_alto(float3 d, float jit)
{
    const float4 none = float4(0.0, 0.0, 0.0, 1.0);
    if (g_calto.z <= 0.0 || d.y < -0.05)
        return none;
    const float r0 = kBottom + g_cwind.y, rb = kBottom + g_calto.x, rt = rb + g_calto.y;
    if (r0 >= rb)
        return none;
    const float t0 = ray_sphere(r0, d.y, rb);
    float t1 = ray_sphere(r0, d.y, rt);
    if (t0 <= 0.0 || t1 <= t0 || t0 > 150.0)
        return none;
    t1 = min(t1, t0 + 30.0);
    const float ds = (t1 - t0) / 10.0;
    const float3 L = normalize(g_sun.xyz);
    const float cth = dot(d, L);
    const float3 sky = cl_sky();
    const float3 cam = g_cv[3].xyz * 0.001;
    const float mu_h = -sqrt(max(1.0 - (kBottom / rb) * (kBottom / rb), 0.0));
    // к свету - вдоль слоя до верха (косое солнце - длиннее), 2 шага
    const float lpath = min(g_calto.y / max(L.y, 0.12), 6.0);
    float T = 1.0;
    float3 C = 0.0;
    [loop] for (uint i = 0; i < 10; ++i)
    {
        const float t = t0 + (float(i) + jit) * ds;
        const float3 P = float3(0.0, r0, 0.0) + d * t;
        const float rP = length(P);
        const float h = saturate((rP - rb) / g_calto.y);
        const float2 xz = float2(cam.x + d.x * t, cam.z + d.z * t);
        const float dens = cl_alto_density(xz, h);
        if (dens <= 0.002)
            continue;
        const float sig = dens * g_calto2.x;
        float od = 0.0;
        [unroll] for (int j = 0; j < 2; ++j)
        {
            const float lt = lpath * (float(j) + jit) * 0.5;
            const float3 lp = P + L * lt;
            const float lh = (length(lp) - rb) / g_calto.y;
            if (lh > 1.0)
                break;
            od += cl_alto_density(xz + L.xz * lt, saturate(lh)) * lpath * 0.5;
        }
        od *= g_calto2.x;
        const float muL = dot(P / rP, L);
        const float3 sun_atm = transmittance(rP, muL) * smoothstep(mu_h - 0.01, mu_h + 0.01, muL);
        const float ms = exp(-od) * cl_phase(cth, 1.0) + 0.6 * exp(-od * 0.35) * cl_phase(cth, 0.5);
        const float3 S = sig * (sun_atm * ms * g_clayer2.x + sky * lerp(0.5, 1.0, h));
        const float tr = exp(-sig * ds);
        C += T * (S - S * tr) / max(sig, 1e-5);
        T *= tr;
        if (T < 0.01)
            break;
    }
    const float f = exp(-t0 / (g_cwind.w * 1.8));
    return float4(C * f, lerp(1.0, T, f));
}

// net565: перистые - тонкий слой льда на g_ccirrus.x км, 2D: полосы вдоль ветра высоты (крупные «хвосты» - форма,
// волокна - деталь, сильно растянутая поперёк); плотность 0..1 в точке слоя (мир xz, км)
float cl_cirrus_density(float2 xz)
{
    if (g_ccirrus3.w <= 0.0)
        return 0.0;
    const float cov = g_ccirrus.y;
    // оси полос (вдоль, поперёк); сдвиг ветром - уже в этих осях, по модулю периодов (12s, 4s) - без скачков
    const float2 w = g_ccirrus2.zw;
    const float2 uv = float2(dot(xz, w), dot(xz, float2(-w.y, w.x))) + g_ccirrus.zw;
    const float s = g_ccirrus2.y;
    // крупное покрытие (12 x 4 масштаба): где перистых нет совсем
    const float m = g_cshape.SampleLevel(g_cshape_sampler, float3(uv.x / (s * 12.0), uv.y / (s * 4.0), 0.83), 1.0).r;
    float dens = 0.0;
    if (cov > 0.0)
    {
        const float4 n = g_cshape.SampleLevel(g_cshape_sampler, float3(uv.x / (s * 3.0), uv.y / s, 0.37), 0);
        const float big = n.g * 0.6 + n.b * 0.3 + n.a * 0.1;
        const float c = saturate(cov + (m - 0.6) * 1.2);
        const float base = saturate(cl_remap(big, 1.0 - c, 1.0, 0.0, 1.0));
        if (base > 0.0)
        {
            const float3 f =
                g_cdetail.SampleLevel(g_cdetail_sampler, float3(uv.x / (s * 0.5), uv.y / (s * 0.05), 0.61), 0).rgb;
            const float fib = f.r * 0.6 + f.g * 0.3 + f.b * 0.1;
            // волокна: «расчёсывают» край - тонкие нити вдоль ветра, середина плотнее
            dens = saturate(cl_remap(base, (1.0 - fib) * 0.6, 1.0, 0.0, 1.0));
        }
    }
    // net570: перисто-слоистые - ровная полупрозрачная пелена на десятки км (крупный плавный шум), едва видная
    // сама по себе: выдаёт её белёсое небо и гало
    const float veil = g_ccirrus3.x;
    if (veil > 0.0)
    {
        const float vn = g_cshape.SampleLevel(g_cshape_sampler, float3(uv.x / (s * 6.0), uv.y / (s * 6.0), 0.47), 1.0).r;
        dens = max(dens, saturate(cl_remap(vn, 1.0 - veil, 1.0, 0.0, 1.0)) * 0.45);
    }
    // net570: перисто-кучевые - мелкая рябь (ячейки ~0,1 масштаба) полями, «рыбья чешуя»
    const float cc = g_ccirrus3.y;
    if (cc > 0.0)
    {
        const float patch = saturate((m - (0.85 - cc * 0.6)) * 4.0);
        if (patch > 0.0)
        {
            const float4 cn = g_cshape.SampleLevel(g_cshape_sampler, float3(uv.x / (s * 0.15), uv.y / (s * 0.12), 0.13), 0);
            const float cells = cn.g * 0.7 + cn.b * 0.3;
            dens = max(dens, saturate(cl_remap(cells, 0.62, 0.85, 0.0, 1.0)) * patch);
        }
    }
    return dens;
}

// net570: следующий кусок литерала (C2026)
)" R"(
// net570: гало ледяных кристаллов (шестигранные пластинки и столбики в перисто-слоистых): кольцо 22° (красное
// внутри, резкий внутренний край, мягкий наружный), слабое 46°, ложные солнца - на высоте солнца, в стороны на
// ~22° / cos(высоты солнца), при солнце ниже ~45°. Добавка к фазе (1/ср), rgb
float3 cl_halo(float3 d, float3 L)
{
    const float th = degrees(acos(clamp(dot(d, L), -1.0, 1.0)));
    // net577: дисперсия слабее (было 21,7-22,5° - «радуга»): настоящее гало - красноватый внутренний край, дальше
    // белёсое; наружный хвост короче
    const float3 c = float3(21.85, 22.0, 22.2);
    const float3 x = (th - c) / 0.6;
    float3 ring = float3(th < c.x ? exp(-x.x * x.x) : exp(-x.x * 1.3), th < c.y ? exp(-x.y * x.y) : exp(-x.y * 1.3),
        th < c.z ? exp(-x.z * x.z) : exp(-x.z * 1.3));
    ring = lerp(dot(ring, 1.0 / 3.0), ring, 0.55);
    const float x46 = (th - 46.0) / 1.5;
    ring += 0.06 * exp(-x46 * x46);
    // ложные солнца
    const float elS = degrees(asin(clamp(L.y, -1.0, 1.0))), elD = degrees(asin(clamp(d.y, -1.0, 1.0)));
    float daz = abs(atan2(d.x, d.z) - atan2(L.x, L.z));
    daz = degrees(min(daz, 2.0 * kPi - daz));
    const float target = 22.0 / max(cos(radians(elS)), 0.5);
    const float de = (elD - elS) / 0.8;
    const float3 sx = (daz - (target + (c - 22.0))) / 0.9;
    const float3 dog = exp(-sx * sx) * exp(-de * de) * saturate((50.0 - elS) / 25.0) * saturate(elS / 2.0 + 1.0);
    // net577: общая сила ~в 4 раза ниже (кольцо было ярче облака в разы); ложные солнца - пятна, не кольцо
    return (ring + 1.5 * lerp(dot(dog, 1.0 / 3.0), dog, 0.6)) * 0.3;
}

// net565: перистые в направлении d - rgb свет (единицы таблицы вида), a пропускание. Одно рассеяние (слой тонкий),
// фаза льда - вперёд + изотропная часть; освещение солнцем на высоте слоя: после заката на земле ещё розовые
float4 cl_cirrus(float3 d)
{
    if (g_ccirrus3.w <= 0.0 || d.y < -0.05)
        return float4(0.0, 0.0, 0.0, 1.0);
    const float r0 = kBottom + g_cwind.y, rc = kBottom + g_ccirrus.x;
    if (r0 >= rc)
        return float4(0.0, 0.0, 0.0, 1.0);
    const float t = ray_sphere(r0, d.y, rc);
    if (t <= 0.0 || t > 400.0)
        return float4(0.0, 0.0, 0.0, 1.0);
    const float3 P = float3(0.0, r0, 0.0) + d * t;
    const float3 N = P / length(P);
    const float3 cam = g_cv[3].xyz * 0.001;
    const float dens = cl_cirrus_density(float2(cam.x + d.x * t, cam.z + d.z * t));
    if (dens <= 0.001)
        return float4(0.0, 0.0, 0.0, 1.0);
    // косой взгляд - длиннее путь в слое (у горизонта перистые плотнее, как в жизни)
    const float mu = max(dot(d, N), 0.05);
    const float tau = dens * g_ccirrus2.x / mu;
    const float a = 1.0 - exp(-tau);
    const float3 L = normalize(g_sun.xyz);
    const float muL = dot(N, L);
    // солнце за Землёй для точки слоя - тень планеты (мягко)
    const float mu_h = -sqrt(max(1.0 - (kBottom / rc) * (kBottom / rc), 0.0));
    const float lit = smoothstep(mu_h - 0.01, mu_h + 0.01, muL);
    const float3 sun_atm = transmittance(rc, muL) * lit;
    const float cth = dot(d, L);
    float3 ph = lerp(cl_hg(cth, 0.75), 1.0 / (4.0 * kPi), 0.45);
    // net570: гало - сильнее в пелене (там кристаллы ровные), слабое и в волокнистых перистых
    if (g_ccirrus3.z > 0.0)
        ph += cl_halo(d, L) * g_ccirrus3.z * g_ccirrus3.x; // net577: только в пелене (у волокон гало нет)
    const float3 rgb = a * (sun_atm * ph * g_clayer2.x + cl_sky() * 0.6);
    // дальние - в дымку (дальше кучевых: слой выше, воздух на луче к нему реже)
    const float f = exp(-t / (g_cwind.w * 2.5));
    return float4(rgb * f, 1.0 - a * f);
}

// net581: следующий кусок литерала (C2026)
)" R"(
// net571: полосы дождя под облаками (вдали - серые занавеси до земли): слой от земли до низа облаков, 8 шагов от
// 1,5 км (ближний дождь - частицы ЗП); плотность - где над точкой плотное облако (дешёвая плотность у низа слоя),
// вертикальные струи - деталь, растянутая по высоте; свет - небо и немного солнца (серые)
float4 cl_rain(float3 d, float jit)
{
    const float4 none = float4(0.0, 0.0, 0.0, 1.0);
    const float rr = g_cstorm.w;
    const float bottom = g_clayer.x, hc = g_cwind.y;
    if (rr <= 0.0 || hc >= bottom)
        return none;
    float tmax = 30.0;
    if (d.y > 1e-3)
        tmax = min(tmax, (bottom - hc) / d.y);
    else if (d.y < -1e-3)
        tmax = min(tmax, hc / -d.y);
    const float t0 = 1.5;
    if (tmax <= t0)
        return none;
    const float ds = (tmax - t0) / 8.0;
    const float3 cam = g_cv[3].xyz * 0.001;
    const float3 L = normalize(g_sun.xyz);
    const float3 sky = cl_sky();
    const float3 sun = transmittance(kBottom + 0.5, max(L.y, 0.0)) * g_clayer2.x * 0.03 * saturate(L.y * 5.0);
    float T = 1.0;
    float3 C = 0.0;
    [loop] for (uint i = 0; i < 8; ++i)
    {
        const float t = t0 + (float(i) + jit) * ds;
        const float alt = hc + d.y * t;
        const float3 q = float3(cam.x + d.x * t + g_cwind.x, 0.0, cam.z + d.z * t + g_cwind.z);
        const float cb = cl_density(q, bottom + 0.3 * g_clayer.y, 0.3, true);
        if (cb <= 0.01)
            continue;
        const float st = g_cdetail.SampleLevel(g_cdetail_sampler, float3(q.x / 0.6, q.z / 0.6, alt / 4.0), 0).r;
        const float dens = rr * saturate(cb * 3.0) * lerp(0.5, 1.0, st) * smoothstep(0.0, 0.2, bottom - alt + 0.2);
        const float sig = dens * 0.8;
        const float3 S = sig * (sky * 0.8 + sun);
        const float tr = exp(-sig * ds);
        C += T * (S - S * tr) / max(sig, 1e-5);
        T *= tr;
    }
    const float f = exp(-(t0 + tmax) * 0.5 / g_cwind.w);
    return float4(C * f, lerp(1.0, T, f));
}

// net581: сумеречные (crepuscular) лучи в небе: воздух под облаками светится рассеянием солнца (таблица вида
// неба), но там, где на него падает тень облака, - нет. Таблица вида теней облаков не знает, поэтому тень «вычитается»:
// доля затенённого воздуха вдоль луча (10 проб от 0,2 км до низа облаков / 30 км; тень - дешёвая плотность облака по
// лучу к солнцу из точки) с весом фазы Ми (вперёд, к солнцу сильнее) снижает вклад неба за облаками (альфа)
float cl_shafts(float3 d, float jit)
{
    const float k = g_cshaft.x;
    const float bottom = g_clayer.x, hc = g_cwind.y;
    const float3 L = normalize(g_sun.xyz);
    if (k <= 0.0 || hc >= bottom || L.y < 0.03 || d.y < -0.02)
        return 1.0;
    float tmax = 30.0;
    if (d.y > 1e-3)
        tmax = min(tmax, (bottom - hc) / d.y);
    const float t0 = 0.2;
    if (tmax <= t0)
        return 1.0;
    const float ds = (tmax - t0) / 10.0;
    const float3 cam = g_cv[3].xyz * 0.001;
    const float cb_alt = bottom + 0.3 * g_clayer.y;
    float shade = 0.0;
    [loop] for (uint i = 0; i < 10; ++i)
    {
        const float t = t0 + (float(i) + jit) * ds;
        const float alt = hc + d.y * t;
        // точка облака над пробой - по лучу к солнцу
        const float up = (cb_alt - alt) / L.y;
        const float3 q = float3(cam.x + d.x * t + L.x * up + g_cwind.x, 0.0, cam.z + d.z * t + L.z * up + g_cwind.z);
        const float cd = cl_density(q, cb_alt, 0.3, true);
        shade += 1.0 - exp(-cd * g_cparam.x * g_clayer.y * 0.15);
    }
    shade /= 10.0;
    // вес: длина пути в воздухе (у горизонта больше) и фаза Ми к солнцу
    const float cth = dot(d, L);
    const float mie = saturate(cl_hg(cth, 0.7) * 4.0 * kPi * 0.12 + 0.15);
    const float path = saturate((tmax - t0) / 12.0);
    return 1.0 - saturate(k * shade * mie * path * 0.6);
}

// mm15: уровень погоды для низа облаков. Небо без облаков держится за кубы погоды (тон ЗП, cs_tone: отношение «куб /
// атмосфера» по поясам высоты), свет облаков шёл мимо него. x - доля (0 - нет): тон неба включён (ночью он выключен)
// и облачность сплошная (ясное небо не меняется); y - яркость куба погоды в поясе луча, в единицах света точки
// облака (таблица вида до множителя света дня g_cshaft.w)
float2 cl_weather_level(float3 d)
{
    const float k = saturate(g_cshaft.z) * saturate(g_tone2.w * 8.0) * smoothstep(0.35, 0.75, max(g_clayer.z, g_cstorm.z));
    if (k <= 0.0)
        return float2(0.0, 0.0);
    const float lat = asin(clamp(d.y, 0.0, 1.0));
    const float c = sqrt(lat / (kPi * 0.5));
    const float3 r = g_tonelut.SampleLevel(g_tonelut_sampler, float2(c, 0.25), 0).rgb;
    const float3 avg = g_tonelut.SampleLevel(g_tonelut_sampler, float2(c, 0.75), 0).rgb;
    return float2(k, dot(r * avg, float3(0.2126, 0.7152, 0.0722)) / max(g_cshaft.w, 1.0));
}

// mm15: свет дымки под сплошным слоем: яркость - уровень погоды (cl_weather_level().y), цвет - всего света, что упал
// на верх слоя (солнце и небо)
float3 cl_weather_haze(float level)
{
    const float3 L = normalize(g_sun.xyz);
    const float3 top = transmittance(kBottom + g_clayer.x + g_clayer.y, L.y) * max(L.y, 0.0) + kPi * cl_sky();
    return top * (level / max(dot(top, float3(0.2126, 0.7152, 0.0722)), 1e-6));
}

// mm15: следующий кусок литерала (C2026: кусок с cl_march со вставками mm15 вырос бы за 16 КБ)
)" R"(
// net560: луч через слой облаков из камеры в направлении d - rgb свет (единицы таблицы вида), a пропускание;
// cs_clouds (экран) и куб окружения (cs_env с DG_ENV_CLOUDS: окружающий свет и отражения с облаками)
float4 cl_march(float3 d, uint steps, float jit, bool detail)
{
    float4 res = float4(0.0, 0.0, 0.0, 1.0);
    const float2 wlv = cl_weather_level(d); // mm15: уровень погоды для низа облаков и дымки под слоем
    const float bottom = g_clayer.x, thick = g_clayer.y;
    const float r0 = kBottom + g_cwind.y;
    const float rb = kBottom + bottom, rt = rb + max(thick, g_cstorm.y); // net571: башни грозы выше слоя
    if (d.y > -0.03 && r0 < rt)
    {
        float t0 = r0 < rb ? ray_sphere(r0, d.y, rb) : 0.0;
        float t1 = ray_sphere(r0, d.y, rt);
        if (t0 >= 0.0 && t1 > t0 && t0 < 80.0)
        {
            t1 = min(t1, t0 + 25.0);
            const float ds = (t1 - t0) / float(steps);
            const float3 L = normalize(g_sun.xyz);
            const float cth = dot(d, L);
            // свет неба для облака, снизу - слабее (земля)
            const float3 sky = cl_sky();
            const float3 cam = g_cv[3].xyz * 0.001;
            float T = 1.0;
            float3 C = 0.0;
            [loop] for (uint i = 0; i < steps; ++i)
            {
                const float t = t0 + (float(i) + jit) * ds;
                const float3 P = float3(0.0, r0, 0.0) + d * t;
                const float rP = length(P);
                const float alt = rP - kBottom;
                const float h = max((alt - bottom) / thick, 0.0); // net571: > 1 - башни и наковальня грозы
                const float3 q = float3(cam.x + d.x * t + g_cwind.x, 0.0, cam.z + d.z * t + g_cwind.z);
                const float dens = cl_density(q, alt, h, !detail);
                if (dens <= 0.002)
                    continue;
                const float sig = dens * g_cparam.x;
                // net581: к солнцу - 6 шагов, геометрически растущих от 60 м (0,06 x 2,2^j: 0,06 ... 3 км): ближние -
                // мелкая самотень (рельеф «клубов» внутри облака, как на фото), два первых - с деталью; было - ровные
                // шаги толщина/6 (~400 м) по дешёвой плотности: свет внутри облака гладкий, «мыло»
                float od = 0.0;
                float lprev = 0.0;
                [unroll] for (int j = 0; j < 6; ++j)
                {
                    // net566: дрожание и у луча к свету - без него ступени тени внутри облака видны полосами
                    const float lt = 0.06 * pow(2.2, float(j) + jit);
                    const float seg = lt - lprev;
                    lprev = lt;
                    const float3 lp = P + L * lt;
                    const float la = length(lp) - kBottom;
                    const float lh = (la - bottom) / thick;
                    if (lh > g_cstorm.y / thick)
                        break;
                    const float3 lq = q + float3(L.x, 0.0, L.z) * lt;
                    od += cl_density(lq, la, max(lh, 0.0), !(detail && j < 2)) * seg;
                }
                od *= g_cparam.x;
                // net581: окружающий свет неба - по толще облака НАД точкой (две дешёвые пробы вверх 0,25 и 0,8 км),
                // а не по высоте в слое: было lerp(0,35, 1, h) - ровный переход «светлый верх - тёмный низ» у всех
                // облаков; теперь низ тёмный там, где над ним толсто, и светлый у тонких краёв
                float occ = 0.0;
                [unroll] for (int u = 0; u < 2; ++u)
                {
                    const float ut = u == 0 ? 0.25 : 0.8;
                    const float ua = alt + ut;
                    occ += cl_density(q, ua, max((ua - bottom) / thick, 0.0), true) * (u == 0 ? 0.25 : 0.55);
                }
                const float amb = lerp(0.2, 1.0, exp(-occ * g_cparam.x * 0.12));
                const float3 sun_atm = transmittance(rP, dot(P / rP, L));
                // net550: многократное рассеяние - 4 октавы, ослабление по октаве x0,35 (свет проходит глубже), вклад
                // x0,6, фаза размывается x0,5: без этого глубина облака на 30/км чёрная (одно рассеяние гаснет за 100 м)
                float ms = 0.0, a = 1.0, b = 1.0, c = 1.0;
                [unroll] for (int o = 0; o < 4; ++o)
                {
                    ms += b * exp(-od * a) * cl_phase(cth, c);
                    a *= 0.35;
                    b *= 0.6;
                    c *= 0.5;
                }
                // net581: «пудра» (Schneider, Nubis): у самой поверхности, куда свет только вошёл, рассеянного назад
                // меньше - края «клубов» со стороны солнца темнее, впадины между ними светлее: объём читается;
                // сильнее, когда смотрим по солнцу (против - серебряный край не трогаем)
                const float powder = 1.0 - exp(-2.0 * (od + sig * 0.1));
                ms *= lerp(1.0, powder, 0.7 * saturate(0.5 + 0.5 * -cth) + 0.15);
                // net550: небо изотропно - рассеянный им свет = sig x L (фаза интегрируется в 1), без 1/4pi
                float3 S = sig * (sun_atm * ms * g_clayer2.x + sky * amb * lerp(0.6, 1.0, saturate(h)));
                // mm15: под толстым слоем от солнца не оставалось ничего (октавы гаснут экспонентой, самая медленная -
                // exp(-0,043 od)), а от неба - 0,12 его голубого света: низ сплошной облачности тёмный и синий, вместе
                // с ним - куб окружения и свет сцены. Как в облаках Terra (cloud_layers.gdshaderinc): рассеянный свет
                // солнца сквозь толщу спадает степенно, а не экспонентой - добавка там, где октавы уже погасли (толща
                // больше ~40), к солнцу сильнее; и «потолок темноты» на весь свет точки - мягкий максимум (колено 3) с
                // долей изотропно освещённого облака и неба: светлое почти не меняется, тёмное не темнее порога.
                // Цвет потолка и света неба в глубине слоя - цвет всего, что упало на верх слоя (солнце и небо; днём
                // почти белый): свет, прошедший толщу, не голубой. Яркость света неба прежняя
                if (g_cshaft.y > 0.0)
                {
                    const float3 lw = float3(0.2126, 0.7152, 0.0722);
                    const float3 top = sun_atm * max(dot(P / rP, L), 0.0) + kPi * sky;
                    const float topy = max(dot(top, lw), 1e-6);
                    const float3 deep = top * (dot(sky, lw) / topy);
                    const float bare = saturate((amb - 0.2) / 0.8); // 1 - над точкой облака нет, 0 - толща
                    const float fwc = 0.25 * (1.0 + cth) * (1.0 + cth);
                    const float dfw = 0.7 + 1.3 * fwc * fwc * fwc;
                    const float dk = 1.0 + 0.14 * od;
                    const float diff = 0.12 * dfw * od * od / ((od * od + 1600.0) * dk * dk);
                    float3 lit = sun_atm * ((ms + diff) * g_clayer2.x) + lerp(deep, sky, bare) * (amb * lerp(0.6, 1.0, saturate(h)));
                    const float fy = g_cshaft.y * (0.05 * dot(sun_atm, lw) + 0.7 * dot(sky, lw));
                    const float ry = dot(lit, lw) / max(fy, 1e-6);
                    lit += top * (fy / topy) * (pow(ry * ry * ry + 1.0, 1.0 / 3.0) - ry);
                    // уровень погоды: тёмный низ сплошного слоя (свет точки около порога fy) выходит на яркость куба
                    // погоды в этом поясе неба - окружающий свет сцены в пасмурный день тот, под который ключ
                    // погоды писал свой свет неба. Прибавка насыщается (не больше двух разниц): освещённые солнцем
                    // места почти не меняются, порядок яркостей сохраняется, рисунок низа - тоже
                    if (wlv.x > 0.0)
                    {
                        const float ly = dot(lit, lw);
                        const float add = 2.0 * wlv.x * (max(wlv.y, 0.6 * fy) - fy) * ly / max(ly + fy, 1e-8);
                        if (add >= 0.0)
                            lit += top * (add / topy);
                        else
                            lit *= 1.0 + add / max(ly, 1e-8);
                    }
                    S = sig * lit;
                }
                // net575: молния в облаке - точечный источник внутри объёма; свет расходится диффузией (облако
                // оптически толстое): свечение ~ exp(-r / радиус) / (r² + 0,3), изотропно
                if (g_cflash.w > 0.0)
                {
                    const float3 fp = float3(g_cflash.x, kBottom + g_cflash.y, g_cflash.z);
                    const float3 Pc = float3(d.x * t, r0 + d.y * t, d.z * t);
                    const float fr = length(Pc - fp);
                    S += sig * g_cflash2.rgb * (g_cflash.w * exp(-fr / g_cflash2.w) / (fr * fr + 0.3));
                }
                const float tr = exp(-sig * ds);
                C += T * (S - S * tr) / max(sig, 1e-5);
                T *= tr;
                if (T < 0.01)
                    break;
            }
            // дальние облака - в дымку: пропускание к 1, свет к 0
            const float f = exp(-t0 / g_cwind.w);
            res = float4(C * f, lerp(1.0, T, f));
            // mm15: под сплошной облачностью дальние облака уходят не в ясную атмосферу (она за слоем и светит
            // слабее облаков: тёмная полоса у горизонта, пятно к солнцу), а в дымку под слоем - её яркость равна
            // уровню погоды в поясе луча; непрозрачность облака с расстоянием не теряется
            if (wlv.x > 0.0)
                res = float4(res.rgb + cl_weather_haze(wlv.y) * (wlv.x * (1.0 - f) * (1.0 - T)), lerp(res.a, T, wlv.x));
        }
        else if (t0 >= 80.0 && wlv.x > 0.0) // mm15: дальше 80 км облака не считаются - там та же дымка
            res = float4(cl_weather_haze(wlv.y) * wlv.x, 1.0 - wlv.x);
    }
    // net565: перистые - выше, за кучевыми: видны сквозь их пропускание; net569: между ними - средний ярус
    const float4 ci = cl_cirrus(d);
    const float4 al = cl_alto(d, jit);
    const float4 back = float4(al.rgb + al.a * ci.rgb, al.a * ci.a);
    const float4 sky_c = float4(res.rgb + res.a * back.rgb, res.a * back.a);
    // net571: полосы дождя - ближе облаков (под ними)
    const float4 rn = cl_rain(d, jit);
    // net581: сумеречные лучи - затенённый облаками воздух гасит часть неба за собой
    // mm15: свет дня - на свет всех ярусов и полос дождя (пропускание не трогаем): облака освещены солнцем над ними
    if (g_cshaft.w > 1.0)
        return float4((rn.rgb + rn.a * sky_c.rgb) * g_cshaft.w, rn.a * sky_c.a * cl_shafts(d, jit));
    return float4(rn.rgb + rn.a * sky_c.rgb, rn.a * sky_c.a * cl_shafts(d, jit));
}

// mm15: следующий кусок литерала - запас куску с cl_march
)" R"(
[numthreads(8, 8, 1)]
void cs_clouds(uint3 id : SV_DispatchThreadID)
{
    // net578: шахматка 2x2 - за кадр луч в одном пикселе из четырёх (смещение g_cchk.y по кадрам), вывод - в
    // текстуру четверти размера; остальное дорисовывает cs_cresolve из накопления
    const bool chk = g_cchk.x > 0.5;
    if (any(float2(id.xy) >= (chk ? g_cchk.zw : g_cscreen.xy)))
        return;
    const uint oi = uint(g_cchk.y);
    const uint2 pix = chk ? min(id.xy * 2u + uint2(oi & 1u, oi >> 1), uint2(g_cscreen.xy) - 1u) : id.xy;
    const float2 uv = (float2(pix) + 0.5) * g_cscreen.zw;
    const float2 nd = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 rv = float3((nd.x - g_cproj.z) / g_cproj.x, (nd.y - g_cproj.w) / g_cproj.y, 1.0);
    const float3 d = normalize(rv.x * g_cv[0].xyz + rv.y * g_cv[1].xyz + rv.z * g_cv[2].xyz);
    const uint steps = uint(g_cparam.y);
    // net568: дрожание - шум чередующихся градиентов (Jimenez) со сдвигом по кадру на золотое сечение: соседние пиксели
    // получают разные доли шага равномерно, а не белый шум - накопление сходится быстрее, «зерно» мельче
    const float ign = frac(52.9829189 * frac(dot(float2(pix), float2(0.06711056, 0.00583715))));
    const float jit = frac(ign + 0.61803399 * float(uint(g_cparam.z) & 63u));
    g_out[id.xy] = cl_march(d, steps, jit, true);
}
// net566: исходник длиннее 16 КБ - MSVC C2026 «слишком большая строка»: литерал режется на куски (склейка соседних)
)" R"(
// net566: накопление по кадрам - каждый кадр луч с новым дрожанием (шаги, свет), история сглаживает шум и ступени.
// Облака далеко (км): перепроекция только по направлению (поворот камеры), сдвиг камеры не учитывается. История
// зажата в min/max соседей 3x3 этого кадра - без шлейфов при движении облаков и смене погоды
[numthreads(8, 8, 1)]
void cs_cresolve(uint3 id : SV_DispatchThreadID)
{
    if (any(float2(id.xy) >= g_cscreen.xy))
        return;
    const int2 p = int2(id.xy);
    // net578: шахматка - сырой кадр четверти размера: тексель q - пиксель q*2 + o этого кадра
    const bool chk = g_cchk.x > 0.5;
    const uint oi = uint(g_cchk.y);
    const int2 o = chk ? int2(oi & 1u, oi >> 1) : int2(0, 0);
    const int2 q = chk ? p / 2 : p;
    const int2 lastq = chk ? int2(g_cchk.zw) - 1 : int2(g_cscreen.xy) - 1;
    const bool fresh = !chk || all((p & 1) == o);
    const float4 cur = g_craw.Load(int3(min(q, lastq), 0));
    // не посчитанный в этом кадре пиксель - билинейно из соседних свежих (позиции сырых текселей сдвинуты на o)
    const float2 rawsz = chk ? g_cchk.zw : g_cscreen.xy;
    const float4 up = chk ? g_craw.SampleLevel(g_craw_sampler, (float2(p - o) * 0.5 + 0.5) / rawsz, 0) : cur;
    const float4 now = fresh ? cur : up;
    if (g_ctemp.x <= 0.0)
    {
        g_out[id.xy] = now;
        return;
    }
    // net568: соседи 3x3 (в шахматке - сырые, четверть размера) - сглаженный текущий (тент: центр 4, крест 2, углы 1)
    // и среднее/разброс для зажима истории
    float4 m1 = 0.0, m2 = 0.0, smooth = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            const float4 s = g_craw.Load(int3(clamp(q + int2(x, y), 0, lastq), 0));
            m1 += s;
            m2 += s * s;
            smooth += s * float((2 - abs(x)) * (2 - abs(y)));
        }
    m1 /= 9.0;
    smooth /= 16.0;
    const float4 sigma = sqrt(max(m2 / 9.0 - m1 * m1, 0.0));
    // в шахматке коробка шире: соседи - через пиксель, и их набор сдвигается каждый кадр (смещение Байера) - узкая
    // коробка зажимала историю по-разному через кадр: мерцание с периодом 2 кадра (net579)
    const float gk = chk ? 2.5 : 1.25;
    const float4 lo = m1 - gk * sigma, hi = m1 + gk * sigma;
    // свежий - чуть сглажен (шум дрожания), в шахматке меньше (соседи дальше - размыло бы)
    const float4 fresh_s = lerp(cur, smooth, chk ? 0.25 : 0.5);
    // net587: без истории (старт, открывшийся при повороте край) - всем пикселям одна оценка: свежие (резкие, с шумом)
    // рядом с дорисованными (мягкими) давали «линии» на облаках при резком повороте
    const float4 est = chk ? lerp(up, smooth, 0.5) : smooth;
    const float2 uv = (float2(id.xy) + 0.5) * g_cscreen.zw;
    const float2 nd = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 rv = float3((nd.x - g_cproj.z) / g_cproj.x, (nd.y - g_cproj.w) / g_cproj.y, 1.0);
    const float3 d = normalize(rv.x * g_cv[0].xyz + rv.y * g_cv[1].xyz + rv.z * g_cv[2].xyz);
    const float3 v = float3(dot(d, g_cprev[0].xyz), dot(d, g_cprev[1].xyz), dot(d, g_cprev[2].xyz));
    float4 res = est;
    bool have = false;
    if (g_ctemp.y > 0.5 && v.z > 1e-3)
    {
        const float2 pn = float2(v.x / v.z * g_cprevp.x + g_cprevp.z, v.y / v.z * g_cprevp.y + g_cprevp.w);
        const float2 puv = float2(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5);
        if (all(puv > 0.0) && all(puv < 1.0))
        {
            have = true;
            const float4 h0 = g_chist.SampleLevel(g_chist_sampler, puv, 0);
            // net579: в шахматке зажим мягкий (наполовину) - коробка из 1/4 пикселей шумит сама
            const float4 h = lerp(h0, clamp(h0, lo, hi), chk ? 0.5 : 1.0);
            // сильно зажатая история (резкий поворот, быстрые изменения) - доверие ниже, но к сглаженному текущему
            const float cut = saturate(length(h0 - h) * 8.0);
            float w = g_ctemp.x * (1.0 - 0.5 * cut);
            if (chk)
            {
                // net580: шахматка. В покое: свежий - точный (вес истории 1 - 0,7(1-w), меньше скачок раз в 4 кадра -
                // меньше мерцания), прочие держатся на истории (1 - 0,3(1-w)). В движении (сдвиг > ~3 пикс. или
                // история зажата) - всем одна оценка (билинейная + сглаженная) и один вес: иначе свежие (резкие, с
                // шумом) и дорисованные (мягкие) различались - «штриховка» на облаках при резком повороте
                const float shift = length((puv - uv) * g_cscreen.xy);
                const float mot = saturate(max(cut, (shift - 1.0) / 3.0));
                const float4 est = lerp(up, smooth, 0.5);
                const float4 base = lerp(fresh ? fresh_s : up, est, mot);
                const float ws = fresh ? 1.0 - (1.0 - w) * 0.7 : 1.0 - (1.0 - w) * 0.3;
                res = lerp(base, h, lerp(ws, w, mot));
            }
            else
                res = lerp(fresh_s, h, w);
        }
    }
    // net587: истории нет - кеш неба: направление уже было на экране (до поворота) - накопленное оттуда; облака плывут -
    // доверие падает со сроком, зажим по соседям как у истории
    if (!have && g_ccache.x > 0.0 && d.y > 0.0)
    {
        const float2 cuv = cl_oct_uv(d);
        const float4 st = g_cstamp.Gather(g_cstamp_sampler, cuv);
        const float s0 = min(min(st.x, st.y), min(st.z, st.w));
        if (s0 > g_ccache.w && s0 <= g_ccache.z)
        {
            const float trust = saturate(1.0 - (g_ccache.z - s0) / g_ccache.y) * saturate(g_ccache.x);
            const float4 h0 = g_ccache_tex.SampleLevel(g_ccache_tex_sampler, cuv, 0);
            const float4 h = lerp(h0, clamp(h0, lo, hi), chk ? 0.5 : 1.0);
            res = lerp(est, h, g_ctemp.x * trust);
        }
    }
    g_out[id.xy] = res;
}

// net587: кеш неба - направления карты, видимые в этом кадре, берут накопленные облака (история этого кадра - g_chist)
// и штамп кадра; прочие не трогаются (держат прошлое: при повороте назад - уже накоплено)
[numthreads(8, 8, 1)]
void cs_ccache(uint3 id : SV_DispatchThreadID)
{
    if (any(float2(id.xy) >= kCacheSize))
        return;
    const float3 d = cl_oct_dir((float2(id.xy) + 0.5) / kCacheSize);
    const float3 v = float3(dot(d, g_cv[0].xyz), dot(d, g_cv[1].xyz), dot(d, g_cv[2].xyz));
    if (v.z <= 1e-3)
        return;
    const float2 nd = float2(v.x / v.z * g_cproj.x + g_cproj.z, v.y / v.z * g_cproj.y + g_cproj.w);
    const float2 uv = float2(nd.x * 0.5 + 0.5, 0.5 - nd.y * 0.5);
    // край кадра (1 пиксель) - нет: выборка там смешана с краем
    if (any(uv < g_cscreen.zw) || any(uv > 1.0 - g_cscreen.zw))
        return;
    g_ccache_out[id.xy] = g_chist.SampleLevel(g_chist_sampler, uv, 0);
    g_cstamp_out[id.xy] = g_ccache.z;
}


// net587: исходник длиннее 16 КБ (C2026) - ещё кусок
)" R"(
// net558: тень облаков на земле - карта 256x256 вокруг камеры (g_cshadow.z км): от точки земли луч к источнику
// света через слой (16 шагов, плотность без детали), пропускание; sunmask (shadow.h) множит свет солнца/луны
[numthreads(8, 8, 1)]
void cs_cshadow(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= 256u))
        return;
    const float2 uv = (float2(id.xy) + 0.5) / 256.0;
    const float2 xz = g_cshadow.xy + (uv - 0.5) * g_cshadow.z;
    const float3 L = normalize(g_cshadow2.xyz);
    float od = 0.0;
    const float bottom = g_clayer.x, thick = g_clayer.y;
    const float r0 = kBottom + g_cwind.y;
    if (L.y > 0.02 && r0 < kBottom + bottom)
    {
        const float t0 = ray_sphere(r0, L.y, kBottom + bottom);
        float t1 = ray_sphere(r0, L.y, kBottom + bottom + max(thick, g_cstorm.y));
        if (t0 > 0.0 && t1 > t0)
        {
            t1 = min(t1, t0 + 20.0);
            const float ds = (t1 - t0) / 16.0;
            [loop] for (int i = 0; i < 16; ++i)
            {
                const float t = t0 + (float(i) + 0.5) * ds;
                const float3 P = float3(0.0, r0, 0.0) + L * t;
                const float alt = length(P) - kBottom;
                const float h = max((alt - bottom) / thick, 0.0);
                const float3 q = float3(xz.x + L.x * t + g_cwind.x, 0.0, xz.y + L.z * t + g_cwind.z);
                od += cl_density(q, alt, h, true) * ds;
            }
        }
    }
    // многократное рассеяние в облаке: под толстым облаком не чёрное (x0,35 к оптической толще)
    float T = exp(-od * g_cparam.x * 0.35);
    // net569: средний ярус - тень по середине слоя (многократное рассеяние x0,35, как у кучевых)
    if (L.y > 0.02 && g_calto.z > 0.0)
    {
        const float ta = ray_sphere(r0, L.y, kBottom + g_calto.x + g_calto.y * 0.5);
        if (ta > 0.0)
            T *= exp(-cl_alto_density(xz + L.xz * ta, 0.5) * g_calto2.x * g_calto.y / max(L.y, 0.1) * 0.35);
    }
    // net565: перистые - лёгкая тень (лёд рассеивает вперёд: половина толщи)
    if (L.y > 0.02 && g_ccirrus3.w > 0.0)
    {
        const float tc = ray_sphere(r0, L.y, kBottom + g_ccirrus.x);
        if (tc > 0.0)
            T *= exp(-cl_cirrus_density(xz + L.xz * tc) * g_ccirrus2.x * 0.5 / max(L.y, 0.05));
    }
    g_out[id.xy] = float4(lerp(1.0, T, saturate(g_cshadow.w)), 0.0, 0.0, 1.0);
}
)";

struct CloudsState
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs;
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IBuffer> cb_a; // net1116: константы для очереди compute (динамический буфер действует только в контексте, где записан)
    unsigned long long sig{};
    unsigned calls{}; // net1120: вызовов прохода (очередь compute - не раньше kAsyncWarmup)
    bool pending{}; // net1116: на очереди compute запущено, графика ещё не ждала
    RefCntAutoPtr<ITexture> out;
    Uint32 w{}, h{};
    bool chk{}; // net578: сырой кадр - четверть размера (шахматка)
    bool ready{};
    // net558: тень облаков на земле
    RefCntAutoPtr<IShader> cs_sh;
    RefCntAutoPtr<IPipelineState> pso_sh;
    RefCntAutoPtr<IShaderResourceBinding> srb_sh;
    RefCntAutoPtr<ITexture> shadow;
    bool shadow_ready{};
    // net560: куб окружения с облаками - cs_env с DG_ENV_CLOUDS (тот же исходник неба + облака)
    RefCntAutoPtr<IShader> cs_env;
    RefCntAutoPtr<IPipelineState> pso_env;
    RefCntAutoPtr<IShaderResourceBinding> srb_env;
    float shadow_center[2]{}; // net559: центр карты (мир xz, м), размер (м) - для тумана
    float shadow_size{16000.f};
    // net566: накопление по кадрам - cs_clouds пишет raw, cs_cresolve: raw + история -> hist[cur]
    RefCntAutoPtr<IShader> cs_rs;
    RefCntAutoPtr<IPipelineState> pso_rs;
    RefCntAutoPtr<IShaderResourceBinding> srb_rs;
    RefCntAutoPtr<ITexture> hist[2];
    Uint32 cur{};
    bool hist_valid{};
    unsigned last_frame{};
    float prev_view[12]{}; // оси вида прошлого кадра (i, j, k - строки mInvView)
    float prev_proj[4]{};
    // net587: кеш неба по направлениям (октаэдр полусферы kSkyCache^2, RGBA16F) + штамп кадра записи (R32F)
    RefCntAutoPtr<IShader> cs_cc;
    RefCntAutoPtr<IPipelineState> pso_cc;
    RefCntAutoPtr<IShaderResourceBinding> srb_cc;
    RefCntAutoPtr<ITexture> cache, stamp;
    float cache_tick{}, cache_epoch{};
    bool cache_on{};
};
CloudsState g_clouds;
constexpr Uint32 kSkyCache = 2048; // net587: = kCacheSize шейдера

struct CloudsConstants
{
    float cv[16];
    float cproj[4];
    float cscreen[4];
    float clayer[4];
    float cparam[4];
    float cwind[4];
    float clayer2[4]; // net550
    float cshadow[4]; // net558
    float cshadow2[4];
    float cvary[4]; // net563
    float ccirrus[4]; // net565
    float ccirrus2[4];
    float cprev[12]; // net566
    float cprevp[4];
    float ctemp[4];
    float calto[4]; // net569
    float calto2[4];
    // net575: порядок - как в cbuffer DGClouds (в net571-574 cstorm и ccirrus3 были переставлены: гроза брала
    // пелену/рябь/гало перистых, а перистые - параметры грозы)
    float cstorm[4]; // net571
    float cflash[4]; // net575
    float cflash2[4];
    float ccirrus3[4]; // net570
    float cshaft[4]; // net581
    float cchk[4]; // net578
    float ccache[4]; // net587
};

bool clouds_create(IRenderDevice* dev)
{
    const std::string& lib = noise_library();
    if (lib.empty())
        return false;
    const std::string src = lib + kSkySource + kCloudsSource;
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = src.c_str();
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.Name = "cs_clouds";
    ci.EntryPoint = "cs_clouds";
    RefCntAutoPtr<IDataBlob> log;
    dg_create_shader(dev, ci, &g_clouds.cs, &log);
    if (!g_clouds.cs)
    {
        Msg("! dg: shader 'cs_clouds' failed: %s",
            log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    SamplerDesc lin;
    lin.MinFilter = lin.MagFilter = lin.MipFilter = FILTER_TYPE_LINEAR;
    lin.AddressU = lin.AddressV = lin.AddressW = TEXTURE_ADDRESS_CLAMP;
    SamplerDesc wrap = lin;
    wrap.AddressU = wrap.AddressV = wrap.AddressW = TEXTURE_ADDRESS_WRAP;
    const ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_COMPUTE, "g_trans", lin}, {SHADER_TYPE_COMPUTE, "g_view", lin},
        {SHADER_TYPE_COMPUTE, "g_cshape", wrap}, {SHADER_TYPE_COMPUTE, "g_cdetail", wrap}};
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "cs_clouds";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 4;
    pci.pCS = g_clouds.cs;
    // mm15: cs_clouds читает таблицу тона погоды (g_tonelut, cl_weather_level) - ей нужен сэмплер; дальше pci берут
    // другие входы того же исходника, им возвращается прежний набор
    const ImmutableSamplerDesc samplers_tone[] = {{SHADER_TYPE_COMPUTE, "g_trans", lin}, {SHADER_TYPE_COMPUTE, "g_view", lin},
        {SHADER_TYPE_COMPUTE, "g_cshape", wrap}, {SHADER_TYPE_COMPUTE, "g_cdetail", wrap}, {SHADER_TYPE_COMPUTE, "g_tonelut", lin}};
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers_tone;
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 5;
    dev->CreateComputePipelineState(pci, &g_clouds.pso);
    pci.PSODesc.ResourceLayout.ImmutableSamplers = samplers; // mm15
    pci.PSODesc.ResourceLayout.NumImmutableSamplers = 4;
    if (!g_clouds.pso)
        return false;
    g_clouds.pso->CreateShaderResourceBinding(&g_clouds.srb, true);
    {
        // net558: тень облаков - тот же исходник, вход cs_cshadow; карта 256x256 R16F
        ci.Desc.Name = "cs_cshadow";
        ci.EntryPoint = "cs_cshadow";
        RefCntAutoPtr<IDataBlob> log2;
        dg_create_shader(dev, ci, &g_clouds.cs_sh, &log2);
        if (g_clouds.cs_sh)
        {
            pci.PSODesc.Name = "cs_cshadow";
            pci.pCS = g_clouds.cs_sh;
            dev->CreateComputePipelineState(pci, &g_clouds.pso_sh);
            if (g_clouds.pso_sh)
                g_clouds.pso_sh->CreateShaderResourceBinding(&g_clouds.srb_sh, true);
            TextureDesc sd;
            sd.Name = "dg cloud shadow";
            sd.Type = RESOURCE_DIM_TEX_2D;
            sd.Width = sd.Height = 256;
            sd.Format = TEX_FORMAT_R16_FLOAT;
            sd.Usage = USAGE_DEFAULT;
            sd.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
            dev->CreateTexture(sd, nullptr, &g_clouds.shadow);
        }
        else
            Msg("! dg: shader 'cs_cshadow' failed: %s",
                log2 && log2->GetSize() ? static_cast<const char*>(log2->GetConstDataPtr()) : "(no log)");
    }
    {
        // net566: накопление по кадрам - тот же исходник, вход cs_cresolve
        ci.Desc.Name = "cs_cresolve";
        ci.EntryPoint = "cs_cresolve";
        RefCntAutoPtr<IDataBlob> log4;
        dg_create_shader(dev, ci, &g_clouds.cs_rs, &log4);
        if (g_clouds.cs_rs)
        {
            const ImmutableSamplerDesc rs_samplers[] = {{SHADER_TYPE_COMPUTE, "g_chist", lin}, {SHADER_TYPE_COMPUTE, "g_craw", lin},
                {SHADER_TYPE_COMPUTE, "g_ccache_tex", lin}, {SHADER_TYPE_COMPUTE, "g_cstamp", lin}}; // net587
            ComputePipelineStateCreateInfo rci;
            rci.PSODesc.Name = "cs_cresolve";
            rci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
            rci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
            rci.PSODesc.ResourceLayout.ImmutableSamplers = rs_samplers;
            rci.PSODesc.ResourceLayout.NumImmutableSamplers = 4;
            rci.pCS = g_clouds.cs_rs;
            dev->CreateComputePipelineState(rci, &g_clouds.pso_rs);
            if (g_clouds.pso_rs)
                g_clouds.pso_rs->CreateShaderResourceBinding(&g_clouds.srb_rs, true);
        }
        else
            Msg("! dg: shader 'cs_cresolve' failed: %s",
                log4 && log4->GetSize() ? static_cast<const char*>(log4->GetConstDataPtr()) : "(no log)");
    }
    {
        // net587: кеш неба - тот же исходник, вход cs_ccache
        ci.Desc.Name = "cs_ccache";
        ci.EntryPoint = "cs_ccache";
        RefCntAutoPtr<IDataBlob> log5;
        dg_create_shader(dev, ci, &g_clouds.cs_cc, &log5);
        if (g_clouds.cs_cc)
        {
            const ImmutableSamplerDesc cc_samplers[] = {{SHADER_TYPE_COMPUTE, "g_chist", lin}};
            ComputePipelineStateCreateInfo cci;
            cci.PSODesc.Name = "cs_ccache";
            cci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
            cci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
            cci.PSODesc.ResourceLayout.ImmutableSamplers = cc_samplers;
            cci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
            cci.pCS = g_clouds.cs_cc;
            dev->CreateComputePipelineState(cci, &g_clouds.pso_cc);
            if (g_clouds.pso_cc)
                g_clouds.pso_cc->CreateShaderResourceBinding(&g_clouds.srb_cc, true);
            TextureDesc cd;
            cd.Name = "dg clouds sky cache";
            cd.Type = RESOURCE_DIM_TEX_2D;
            cd.Width = cd.Height = kSkyCache;
            cd.Format = TEX_FORMAT_RGBA16_FLOAT;
            cd.Usage = USAGE_DEFAULT;
            cd.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
            dev->CreateTexture(cd, nullptr, &g_clouds.cache);
            // штампы с нуля (0 - не записан): иначе мусор в памяти сошёл бы за свежие
            cd.Name = "dg clouds sky cache stamp";
            cd.Format = TEX_FORMAT_R32_FLOAT;
            std::vector<float> zero(size_t(kSkyCache) * kSkyCache, 0.f);
            TextureSubResData sub{zero.data(), kSkyCache * sizeof(float)};
            TextureData data;
            data.pSubResources = &sub;
            data.NumSubresources = 1;
            dev->CreateTexture(cd, &data, &g_clouds.stamp);
            Msg("%s dg: clouds sky cache %ux%u %s", g_clouds.cache && g_clouds.stamp && g_clouds.srb_cc ? "*" : "!",
                kSkyCache, kSkyCache, g_clouds.cache && g_clouds.stamp && g_clouds.srb_cc ? "ready" : "failed");
        }
        else
            Msg("! dg: shader 'cs_ccache' failed: %s",
                log5 && log5->GetSize() ? static_cast<const char*>(log5->GetConstDataPtr()) : "(no log)");
    }
    {
        // net560: куб окружения с облаками
        const std::string esrc = std::string("#define DG_ENV_CLOUDS\n") + src;
        ShaderCreateInfo eci = ci;
        eci.Source = esrc.c_str();
        eci.Desc.Name = "cs_env (clouds)";
        eci.EntryPoint = "cs_env";
        RefCntAutoPtr<IDataBlob> log3;
        dg_create_shader(dev, eci, &g_clouds.cs_env, &log3);
        if (g_clouds.cs_env)
        {
            const ImmutableSamplerDesc es[] = {{SHADER_TYPE_COMPUTE, "g_trans", lin}, {SHADER_TYPE_COMPUTE, "g_view", lin},
                {SHADER_TYPE_COMPUTE, "g_cshape", wrap}, {SHADER_TYPE_COMPUTE, "g_cdetail", wrap},
                {SHADER_TYPE_COMPUTE, "g_env0", lin}, {SHADER_TYPE_COMPUTE, "g_env1", lin},
                {SHADER_TYPE_COMPUTE, "g_tonelut", lin}};
            ComputePipelineStateCreateInfo epci;
            epci.PSODesc.Name = "cs_env (clouds)";
            epci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
            epci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
            epci.PSODesc.ResourceLayout.ImmutableSamplers = es;
            epci.PSODesc.ResourceLayout.NumImmutableSamplers = 7;
            epci.pCS = g_clouds.cs_env;
            dev->CreateComputePipelineState(epci, &g_clouds.pso_env);
            if (g_clouds.pso_env)
                g_clouds.pso_env->CreateShaderResourceBinding(&g_clouds.srb_env, true);
        }
        else
            Msg("! dg: shader 'cs_env (clouds)' failed: %s",
                log3 && log3->GetSize() ? static_cast<const char*>(log3->GetConstDataPtr()) : "(no log)");
    }
    BufferDesc bd;
    bd.Name = "dg clouds constants";
    bd.Size = sizeof(CloudsConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_clouds.cb);
    bd.Name = "dg clouds constants (compute queue)";
    dev->CreateBuffer(bd, nullptr, &g_clouds.cb_a); // net1116
    return g_clouds.srb && g_clouds.cb;
}
} // namespace

ITexture* sky(const SkyInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx)
        return nullptr;
    if (!g_sky.tried)
    {
        g_sky.tried = true;
        g_sky.ok = sky_create(dev);
        Msg("%s dg: pass sky (atmosphere) %s", g_sky.ok ? "*" : "!", g_sky.ok ? "ready" : "failed");
    }
    if (!g_sky.ok)
        return nullptr;
    cloud_noise_step(dev, ctx); // net548: шум облаков - один раз
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_sky"); // net584
    {
        void* p = nullptr;
        ctx->MapBuffer(g_sky.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return nullptr;
        SkyConstants c{};
        c.sun[0] = in.sun_dir[0];
        c.sun[1] = in.sun_dir[1];
        c.sun[2] = in.sun_dir[2];
        c.sun[3] = std::max(in.camera_height_km, 0.01f);
        c.mie[0] = std::max(in.mie_scale, 0.f);
        c.mie[1] = std::clamp(in.ground_albedo, 0.f, 1.f);
        c.mie[2] = std::max(in.rayleigh_scale, 0.f);
        c.mie[3] = std::clamp(in.mie_g, 0.5f, 0.98f); // net543
        c.tone[0] = in.sky_color[0]; // net542
        c.tone[1] = in.sky_color[1];
        c.tone[2] = in.sky_color[2];
        c.tone[3] = std::clamp(in.cube_weight, 0.f, 1.f);
        c.tone2[0] = in.brightness;
        c.tone2[1] = in.cube0 && in.cube1 ? 1.f : 0.f;
        c.tone2[2] = std::clamp(in.env_mix, 0.f, 1.f); // net546
        c.tone2[3] = std::clamp(in.tone, 0.f, 1.f);
        std::memcpy(p, &c, sizeof(c));
        static_assert(sizeof(SkyConstants) <= sizeof(g_sky.last), "SkyState::last");
        std::memcpy(g_sky.last, &c, sizeof(c)); // net1117
        ctx->UnmapBuffer(g_sky.cb, MAP_WRITE);
    }
    const auto run = [&](int i, ITexture* out, Uint32 w, Uint32 h) {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_sky.pso[i]);
        if (IShaderResourceVariable* v = g_sky.srb[i]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out"))
            v->Set(out->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
        if (IShaderResourceVariable* v = g_sky.srb[i]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_trans"))
            v->Set(g_sky.trans->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        if (IShaderResourceVariable* v = g_sky.srb[i]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_ms"))
            v->Set(g_sky.ms->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_sky.srb[i], RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{(w + 7) / 8, (h + 7) / 8, 1});
    };
    // пропускание и многократное - от среды (дымка, альбедо, Рэлей), не от солнца: только при смене
    const float params[3] = {in.mie_scale, in.ground_albedo, in.rayleigh_scale};
    if (std::abs(params[0] - g_sky.last_params[0]) > 1e-3f || std::abs(params[1] - g_sky.last_params[1]) > 1e-3f ||
        std::abs(params[2] - g_sky.last_params[2]) > 1e-3f)
    {
        std::memcpy(g_sky.last_params, params, sizeof(params));
        run(0, g_sky.trans, 256, 64);
        run(1, g_sky.ms, 32, 32);
    }
    // net538: разбор раз в 2 с - прошлый замер в лог, этот - в буфер
    static auto stat_time = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const bool stat = g_sky.stat && g_sky.stat_rb && now - stat_time > std::chrono::seconds(2);
    if (stat)
    {
        stat_time = now;
        if (g_sky.stat_pending)
        {
            void* rp = nullptr;
            ctx->MapBuffer(g_sky.stat_rb, MAP_READ, MAP_FLAG_NONE, rp);
            if (rp)
            {
                Uint32 s[4];
                std::memcpy(s, rp, sizeof(s));
                ctx->UnmapBuffer(g_sky.stat_rb, MAP_READ);
                float mx, mn;
                std::memcpy(&mx, &s[2], 4);
                std::memcpy(&mn, &s[3], 4);
                DiagMsg("~ dg: sky view: nan %u, inf %u, lum min %.5f max %.5f (2 s) | sun (%.2f %.2f %.2f) h %.3f km, mie %.2f",
                    s[0], s[1], mn, mx, g_sky.stat_in[0], g_sky.stat_in[1], g_sky.stat_in[2], g_sky.stat_in[3],
                    g_sky.stat_in[4]);
            }
        }
        const Uint32 init[4] = {0u, 0u, 0u, 0xFFFFFFFFu};
        (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g_sky.stat, 0, sizeof(init), init, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        g_sky.stat_in[0] = in.sun_dir[0];
        g_sky.stat_in[1] = in.sun_dir[1];
        g_sky.stat_in[2] = in.sun_dir[2];
        g_sky.stat_in[3] = in.camera_height_km;
        g_sky.stat_in[4] = in.mie_scale;
    }
    if (g_sky.stat)
        if (IShaderResourceVariable* v = g_sky.srb[2]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_stat"))
            v->Set(g_sky.stat->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    run(2, g_sky.view, 192, 108);
    if (stat)
    {
        (::xray::render::dg::state_foreign(), ctx)->CopyBuffer(g_sky.stat, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_sky.stat_rb, 0, 16,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        g_sky.stat_pending = true;
    }
    {
        // net542: тон по кубам погоды (если кубы в реестре Diligent; нет - заглушка, отношение 1)
        TextureRegistry* reg = texture_registry();
        ITexture* c0 = reg && in.cube0 ? reg->find(in.cube0) : nullptr;
        ITexture* c1 = reg && in.cube1 ? reg->find(in.cube1) : nullptr;
        ITexture* d = g_sky.dummy_cube;
        const auto cube_view = [&](ITexture* t) -> ITextureView* {
            if (t && t->GetDesc().Type == RESOURCE_DIM_TEX_CUBE)
                return t->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
            return d->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        };
        if (IShaderResourceVariable* v = g_sky.srb[3]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_cube0"))
            v->Set(cube_view(c0));
        if (IShaderResourceVariable* v = g_sky.srb[3]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_cube1"))
            v->Set(cube_view(c1));
        if (IShaderResourceVariable* v = g_sky.srb[3]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_view"))
            v->Set(g_sky.view->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_sky.pso[3]);
        if (IShaderResourceVariable* v = g_sky.srb[3]->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out"))
            v->Set(g_sky.tone->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_sky.srb[3], RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{1, 1, 1});
        StateTransitionDesc tb{g_sky.tone.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
            STATE_TRANSITION_FLAG_UPDATE_STATE};
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &tb);
    }
    g_sky.env_ready = false;
    if (g_sky.env && g_sky.env_uav && in.env0 && in.env1)
    {
        // net546: куб окружения - из кубов окружения погоды и атмосферы
        TextureRegistry* reg = texture_registry();
        ITexture* e0 = reg ? reg->find(in.env0) : nullptr;
        ITexture* e1 = reg ? reg->find(in.env1) : nullptr;
        if (e0 && e1 && e0->GetDesc().Type == RESOURCE_DIM_TEX_CUBE && e1->GetDesc().Type == RESOURCE_DIM_TEX_CUBE)
        {
            g_sky.env_e0 = e0; // net560
            g_sky.env_e1 = e1;
            (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_sky.pso[4]);
            const auto set = [&](const char* n, IDeviceObject* o) {
                if (IShaderResourceVariable* v = g_sky.srb[4]->GetVariableByName(SHADER_TYPE_COMPUTE, n))
                    v->Set(o);
            };
            set("g_env0", e0->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            set("g_env1", e1->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            set("g_view", g_sky.view->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            set("g_tonelut", g_sky.tone->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            set("g_env_out", g_sky.env_uav);
            (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_sky.srb[4], RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            ctx->DispatchCompute(DispatchComputeAttribs{4, 4, 6});
            ITextureView* srv = g_sky.env->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
            StateTransitionDesc eb{g_sky.env.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
                STATE_TRANSITION_FLAG_UPDATE_STATE};
            (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &eb);
            (::xray::render::dg::state_foreign(), ctx)->GenerateMips(srv);
            g_sky.env_ready = true;
        }
    }
    StateTransitionDesc barrier{g_sky.view.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
        STATE_TRANSITION_FLAG_UPDATE_STATE};
    (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &barrier);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_sky", frame_census::now_ns() - t0);
    return exported(g_sky.view);
}

ITexture* sky_tone() { return g_sky.ok && g_sky.tone ? exported(g_sky.tone) : nullptr; } // net542
// net549: облака - после sky() этого кадра (таблицы и константы атмосферы готовы), после запекания шума
// net585: карта тени облаков на ЦП (раз в 16 кадров копия в промежуточную, чтение без ожидания) - движку: где над
// точкой облако (молнии ЗП - только под облаками; было - из ясного неба)
namespace
{
RefCntAutoPtr<ITexture> g_csh_staging;
bool g_csh_pending{};
float g_csh_pending_cx{}, g_csh_pending_cz{}, g_csh_pending_size{};
std::vector<u16> g_csh_cpu; // 256 x 256, half
float g_csh_cx{}, g_csh_cz{}, g_csh_size{};
bool g_csh_valid{};

float half_to_float(u16 h)
{
    const u32 s = (h >> 15) & 1u, e = (h >> 10) & 31u, m = h & 1023u;
    float v = e == 0 ? m / 1024.f * 6.103515625e-5f : (1.f + m / 1024.f) * std::ldexp(1.f, int(e) - 15);
    return s ? -v : v;
}
} // namespace

void cloud_shadow_readback(IRenderDevice* dev, IDeviceContext* ctx, unsigned frame)
{
    if (!g_clouds.shadow)
        return;
    if (!g_csh_staging)
    {
        TextureDesc td = g_clouds.shadow->GetDesc();
        td.Name = "dg cloud shadow readback";
        td.Usage = USAGE_STAGING;
        td.BindFlags = BIND_NONE;
        td.CPUAccessFlags = CPU_ACCESS_READ;
        td.MiscFlags = MISC_TEXTURE_FLAG_NONE;
        dev->CreateTexture(td, nullptr, &g_csh_staging);
        if (!g_csh_staging)
            return;
    }
    if (g_csh_pending)
    {
        MappedTextureSubresource m{};
        ctx->MapTextureSubresource(g_csh_staging, 0, 0, MAP_READ, MAP_FLAG_DO_NOT_WAIT, nullptr, m);
        if (m.pData)
        {
            g_csh_cpu.resize(256 * 256);
            for (Uint32 y = 0; y < 256; ++y)
                std::memcpy(&g_csh_cpu[y * 256], static_cast<const u8*>(m.pData) + y * m.Stride, 256 * sizeof(u16));
            ctx->UnmapTextureSubresource(g_csh_staging, 0, 0);
            g_csh_cx = g_csh_pending_cx, g_csh_cz = g_csh_pending_cz, g_csh_size = g_csh_pending_size;
            g_csh_valid = true;
            g_csh_pending = false;
        }
    }
    if (!g_csh_pending && (frame & 15u) == 0u)
    {
        CopyTextureAttribs ca(g_clouds.shadow, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_csh_staging,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        (::xray::render::dg::state_foreign(), ctx)->CopyTexture(ca);
        g_csh_pending = true;
        g_csh_pending_cx = g_clouds.shadow_center[0];
        g_csh_pending_cz = g_clouds.shadow_center[1];
        g_csh_pending_size = g_clouds.shadow_size;
    }
}

float cloud_shadow_at(float x, float z)
{
    if (!g_csh_valid || g_csh_size <= 0.f)
        return -1.f;
    const float u = (x - g_csh_cx) / g_csh_size + 0.5f, v = (z - g_csh_cz) / g_csh_size + 0.5f;
    if (u < 0.f || u >= 1.f || v < 0.f || v >= 1.f)
        return -1.f;
    const int ix = std::clamp(int(u * 256.f), 0, 255), iy = std::clamp(int(v * 256.f), 0, 255);
    return half_to_float(g_csh_cpu[iy * 256 + ix]);
}

ITexture* clouds(const CloudsInputs& in)
{
    g_clouds.ready = false;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || !g_sky.ok || !g_cnoise.ok || !g_cnoise.baked || in.width == 0 || in.height == 0)
        return nullptr;
    if (!g_clouds.tried)
    {
        g_clouds.tried = true;
        g_clouds.ok = clouds_create(dev);
        Msg("%s dg: pass clouds %s", g_clouds.ok ? "*" : "!", g_clouds.ok ? "ready" : "failed");
        // net590: итог кэша шейдеров к этому моменту (облака - последние и самые тяжёлые)
        Msg("* dg: shader cache: %u from cache, %u compiled (%.0f ms); DXC %u, DXC failed -> fxc %u",
            g_shader_cache_stats.hits, g_shader_cache_stats.misses, g_shader_cache_stats.compile_ms,
            g_shader_cache_stats.dxc, g_shader_cache_stats.dxc_fallback);
    }
    if (!g_clouds.ok)
        return nullptr;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    // net1116: основные проходы (облака, накопление, кеш неба) - на очереди compute; тень облаков и куб окружения (GenerateMips,
    // копия на ЦП) остаются на графике
    IDeviceContext* const ac = in.async ? async_context() : nullptr;
    bool use_async_fail = false; // net1117
    // net1120: первые кадры (запекание импосторов FP4 и др.) - облака на графике: тяжёлая отрисовка рядом с облаками на второй
    // очереди в прогоне net1118 превысила предел TDR (0x887A0006); потом очередь compute включается сама
    constexpr unsigned kAsyncWarmup = 600;
    ++g_clouds.calls;
    const bool use_async0 = ac && g_clouds.cb_a && g_clouds.calls > kAsyncWarmup;
    g_clouds.pending = false;
    GpuScope gpu_scope_(ctx, "pass_clouds"); // net584
    // net578: шахматка - только с накоплением (дорисовка из истории); сырой кадр - четверть размера
    const bool chk = in.checker && in.temporal > 0.f && g_clouds.pso_rs && g_clouds.srb_rs;
    const Uint32 rw = chk ? (in.width + 1) / 2 : in.width, rh = chk ? (in.height + 1) / 2 : in.height;
    if (!g_clouds.out || g_clouds.w != in.width || g_clouds.h != in.height || g_clouds.chk != chk)
    {
        g_clouds.out.Release();
        TextureDesc td;
        td.Name = "dg clouds";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = rw;
        td.Height = rh;
        td.MipLevels = 1;
        td.Format = TEX_FORMAT_RGBA16_FLOAT;
        td.Usage = USAGE_DEFAULT;
        td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
        dev->CreateTexture(td, nullptr, &g_clouds.out);
        if (!g_clouds.out)
            return nullptr;
        // net566: история накопления - две полного размера (по очереди: прошлый кадр / этот)
        td.Width = in.width;
        td.Height = in.height;
        for (auto& h : g_clouds.hist)
        {
            h.Release();
            td.Name = "dg clouds history";
            dev->CreateTexture(td, nullptr, &h);
        }
        g_clouds.hist_valid = false;
        g_clouds.w = in.width;
        g_clouds.h = in.height;
        g_clouds.chk = chk;
        Msg("* dg: clouds target %ux%u%s", in.width, in.height, chk ? " (checkerboard 1/4 per frame)" : "");
    }
    {
        void* p = nullptr;
        ctx->MapBuffer(g_clouds.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return nullptr;
        CloudsConstants c{};
        std::memcpy(c.cv, in.inv_view, sizeof(c.cv));
        std::memcpy(c.cproj, in.proj, sizeof(c.cproj));
        c.cscreen[0] = float(in.width);
        c.cscreen[1] = float(in.height);
        c.cscreen[2] = 1.f / float(in.width);
        c.cscreen[3] = 1.f / float(in.height);
        c.clayer[0] = std::max(in.bottom_km, 0.1f);
        c.clayer[1] = std::max(in.thick_km, 0.1f);
        c.clayer[2] = std::clamp(in.cover, 0.f, 1.f);
        c.clayer[3] = std::clamp(in.type, 0.f, 1.f);
        c.cparam[0] = std::max(in.density, 0.f);
        c.cparam[1] = float(std::clamp(in.steps, 8u, 256u));
        c.cparam[2] = float(in.frame & 0xFFFFu);
        c.cparam[3] = std::max(in.ambient, 0.f);
        c.cwind[0] = in.offset_km[0];
        c.cwind[1] = std::max(in.camera_height_km, 0.f);
        c.cwind[2] = in.offset_km[1];
        c.cwind[3] = std::max(in.haze_km, 1.f);
        c.clayer2[0] = std::max(in.sun, 0.f); // net550
        c.clayer2[1] = std::max(in.shape_km, 0.5f); // net561
        c.clayer2[2] = std::max(in.detail_km, 0.05f);
        c.clayer2[3] = std::clamp(in.erosion, 0.f, 1.f);
        c.cshadow[0] = in.shadow_center_km[0]; // net558
        c.cshadow[1] = in.shadow_center_km[1];
        c.cshadow[2] = std::max(in.shadow_size_km, 1.f);
        c.cshadow[3] = std::clamp(in.shadow, 0.f, 1.f);
        c.cshadow2[0] = in.light_dir[0];
        c.cshadow2[1] = in.light_dir[1];
        c.cshadow2[2] = in.light_dir[2];
        c.cshadow2[3] = std::max(in.sharp, 0.5f); // net562
        c.cvary[0] = std::clamp(in.vary, 0.f, 1.f); // net563
        // net569: средний ярус - выше кучевых (сложение по порядку: кучевые, средний, перистые)
        c.calto[0] = std::max(in.alto_km, std::max(in.bottom_km, 0.1f) + std::max(in.thick_km, 0.1f) + 0.2f);
        c.calto[1] = std::clamp(in.alto_thick_km, 0.1f, 2.f);
        c.calto[2] = std::clamp(in.alto, 0.f, 1.f);
        c.calto[3] = std::clamp(in.alto_type, 0.f, 1.f);
        c.calto2[0] = std::max(in.alto_density, 0.f);
        c.calto2[1] = std::max(in.alto_scale_km, 0.3f);
        c.calto2[2] = in.alto_offset_km[0];
        c.calto2[3] = in.alto_offset_km[1];
        c.ccirrus[0] = std::max(in.cirrus_km, std::max(in.bottom_km + in.thick_km, c.calto[0] + c.calto[1]) + 0.5f); // net565
        c.ccirrus[1] = std::clamp(in.cirrus, 0.f, 1.f);
        c.ccirrus[2] = in.cirrus_offset_km[0];
        c.ccirrus[3] = in.cirrus_offset_km[1];
        c.cflash[0] = in.flash_km[0]; // net575
        c.cflash[1] = in.flash_km[1];
        c.cflash[2] = in.flash_km[2];
        c.cflash[3] = std::max(in.flash, 0.f);
        c.cflash2[0] = 0.75f, c.cflash2[1] = 0.8f, c.cflash2[2] = 1.f; // бело-голубая
        c.cflash2[3] = std::max(in.flash_radius_km, 0.2f);
        c.cstorm[0] = std::clamp(in.storm, 0.f, 1.f); // net571
        c.cstorm[1] = std::max(std::max(in.storm_top_km - c.clayer[0], c.clayer[1]), 0.1f);
        c.cstorm[1] = c.clayer[1] + (c.cstorm[1] - c.clayer[1]) * c.cstorm[0];
        c.cstorm[2] = std::clamp(in.nimbo, 0.f, 1.f);
        c.cstorm[3] = std::clamp(in.rain_shafts, 0.f, 1.f);
        c.ccirrus3[0] = std::clamp(in.cirrus_veil, 0.f, 1.f); // net570
        c.ccirrus3[1] = std::clamp(in.cirrocumulus, 0.f, 1.f);
        c.ccirrus3[2] = std::max(in.halo, 0.f);
        c.ccirrus3[3] = (c.ccirrus[1] > 0.f || c.ccirrus3[0] > 0.f || c.ccirrus3[1] > 0.f) ? 1.f : 0.f;
        c.ccirrus2[0] = std::max(in.cirrus_depth, 0.f);
        c.ccirrus2[1] = std::max(in.cirrus_scale_km, 0.5f);
        {
            const float l = std::sqrt(in.cirrus_dir[0] * in.cirrus_dir[0] + in.cirrus_dir[1] * in.cirrus_dir[1]);
            c.ccirrus2[2] = l > 1e-4f ? in.cirrus_dir[0] / l : 1.f;
            c.ccirrus2[3] = l > 1e-4f ? in.cirrus_dir[1] / l : 0.f;
        }
        // net566: накопление - прошлый кадр подряд (иначе история устарела: пауза, выключение, смена размера)
        const bool resolve = in.temporal > 0.f && g_clouds.pso_rs && g_clouds.srb_rs && g_clouds.hist[0] &&
                             g_clouds.hist[1];
        if (!resolve || in.frame != g_clouds.last_frame + 1)
            g_clouds.hist_valid = false;
        std::memcpy(c.cprev, g_clouds.prev_view, sizeof(c.cprev));
        std::memcpy(c.cprevp, g_clouds.prev_proj, sizeof(c.cprevp));
        c.ctemp[0] = std::clamp(in.temporal, 0.f, 0.97f);
        c.ctemp[1] = g_clouds.hist_valid ? 1.f : 0.f;
        // net587: кеш неба - номер кадра кеша (штамп записи); сброс (старые штампы недействительны): перемотка времени
        // мира, включение, пропуск кадров (облака ушли)
        {
            const bool on = in.sky_cache > 0.f && resolve && g_clouds.pso_cc && g_clouds.srb_cc && g_clouds.cache &&
                            g_clouds.stamp;
            if (on)
            {
                g_clouds.cache_tick += 1.f;
                if (g_clouds.cache_tick > 8.0e6f)
                    g_clouds.cache_tick = 1.f, g_clouds.cache_epoch = 0.f;
                if (in.cache_reset || !g_clouds.cache_on || !g_clouds.hist_valid)
                    g_clouds.cache_epoch = g_clouds.cache_tick - 1.f;
            }
            g_clouds.cache_on = on;
            c.ccache[0] = on ? std::clamp(in.sky_cache, 0.f, 1.f) : 0.f;
            c.ccache[1] = 300.f; // срок доверия (кадров): облака плывут по ветру
            c.ccache[2] = g_clouds.cache_tick;
            c.ccache[3] = g_clouds.cache_epoch;
        }
        // net578: шахматка - порядок Байера 2x2 по кадрам: (0,0), (1,1), (1,0), (0,1)
        c.cshaft[0] = std::max(in.shafts, 0.f); // net581
        c.cshaft[1] = std::clamp(in.dark_floor, 0.f, 1.f); // mm15
        c.cshaft[2] = std::clamp(in.weather_tone, 0.f, 1.f);
        c.cshaft[3] = std::clamp(in.gain, 1.f, 32.f);
        static constexpr float kBayer[4] = {0.f, 3.f, 1.f, 2.f};
        c.cchk[0] = chk ? 1.f : 0.f;
        c.cchk[1] = kBayer[in.frame & 3u];
        c.cchk[2] = float(rw);
        c.cchk[3] = float(rh);
        // оси вида этого кадра - для следующего: строки mInvView (i, j, k), по 4 float
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 4; ++k)
                g_clouds.prev_view[r * 4 + k] = k < 3 ? in.inv_view[r * 4 + k] : 0.f;
        std::memcpy(g_clouds.prev_proj, in.proj, sizeof(g_clouds.prev_proj));
        g_clouds.last_frame = in.frame;
        std::memcpy(p, &c, sizeof(c));
        ctx->UnmapBuffer(g_clouds.cb, MAP_WRITE);
        if (use_async0)
        {
            // net1117: DGSky (g_sky.cb) записан на графике - на очереди compute свой экземпляр с теми же байтами; иначе GPU читает
            // чужую/пустую динамическую память (зависание D3D12 0x887A0006 в прогоне net1116)
            if (!g_sky.cb_a)
            {
                BufferDesc sd;
                sd.Name = "dg sky constants (compute queue)";
                sd.Size = sizeof(SkyConstants);
                sd.Usage = USAGE_DYNAMIC;
                sd.BindFlags = BIND_UNIFORM_BUFFER;
                sd.CPUAccessFlags = CPU_ACCESS_WRITE;
                dev->CreateBuffer(sd, nullptr, &g_sky.cb_a);
            }
            void* ps = nullptr;
            if (g_sky.cb_a)
                ac->MapBuffer(g_sky.cb_a, MAP_WRITE, MAP_FLAG_DISCARD, ps);
            if (ps)
            {
                std::memcpy(ps, g_sky.last, sizeof(SkyConstants));
                ac->UnmapBuffer(g_sky.cb_a, MAP_WRITE);
            }
            else
                use_async_fail = true;
            void* pa = nullptr;
            ac->MapBuffer(g_clouds.cb_a, MAP_WRITE, MAP_FLAG_DISCARD, pa);
            if (pa)
            {
                std::memcpy(pa, &c, sizeof(c));
                ac->UnmapBuffer(g_clouds.cb_a, MAP_WRITE);
            }
        }
    }
    // net1116: очередь compute видит всё, что график записал до этого места (таблицы атмосферы этого кадра, история прошлого)
    const bool use_async = use_async0 && !use_async_fail;
    IDeviceContext* const cc_ = use_async && async_gfx_to_compute() ? ac : ctx;
    const bool on_ac = cc_ == ac && ac;
    IBuffer* const cbx = on_ac ? g_clouds.cb_a.RawPtr() : g_clouds.cb.RawPtr();
    const auto cx = [&]() -> IDeviceContext* {
        if (!on_ac)
            ::xray::render::dg::state_foreign();
        return cc_;
    };
    cx()->SetPipelineState(g_clouds.pso);
    const auto set = [&](const char* n, IDeviceObject* o) {
        if (IShaderResourceVariable* v = g_clouds.srb->GetVariableByName(SHADER_TYPE_COMPUTE, n))
            v->Set(o);
    };
    set("DGSky", on_ac ? g_sky.cb_a.RawPtr() : g_sky.cb.RawPtr()); // net1117
    set("DGClouds", cbx);
    set("g_trans", g_sky.trans->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_view", g_sky.view->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_cshape", g_cnoise.shape->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_cdetail", g_cnoise.detail->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (g_sky.tone) // mm15: уровень погоды для облаков (cl_weather_level); таблицу этого кадра уже посчитал sky()
        set("g_tonelut", g_sky.tone->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    set("g_out", g_clouds.out->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
    cx()->CommitShaderResources(g_clouds.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    cc_->DispatchCompute(DispatchComputeAttribs{(rw + 7) / 8, (rh + 7) / 8, 1}); // net578: шахматка - четверть
    StateTransitionDesc tb{g_clouds.out.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
        STATE_TRANSITION_FLAG_UPDATE_STATE};
    if (!on_ac)
        cx()->TransitionResourceStates(1, &tb);
    // net566: накопление по кадрам: raw (out) + hist[прошлый] -> hist[этот]
    ITexture* result = g_clouds.out;
    if (in.temporal > 0.f && g_clouds.pso_rs && g_clouds.srb_rs && g_clouds.hist[0] && g_clouds.hist[1])
    {
        const Uint32 prev = g_clouds.cur, next = g_clouds.cur ^ 1u;
        cx()->SetPipelineState(g_clouds.pso_rs);
        const auto setr = [&](const char* n, IDeviceObject* o) {
            if (IShaderResourceVariable* v = g_clouds.srb_rs->GetVariableByName(SHADER_TYPE_COMPUTE, n))
                v->Set(o);
        };
        setr("DGClouds", cbx);
        setr("g_craw", g_clouds.out->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        setr("g_chist", g_clouds.hist[prev]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        setr("g_out", g_clouds.hist[next]->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
        // net587: кеш неба (без него - любая текстура: шейдер не читает при g_ccache.x = 0)
        ITexture* cache_in = g_clouds.cache ? g_clouds.cache.RawPtr() : g_clouds.hist[prev].RawPtr();
        ITexture* stamp_in = g_clouds.stamp ? g_clouds.stamp.RawPtr() : g_clouds.hist[prev].RawPtr();
        setr("g_ccache_tex", cache_in->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        setr("g_cstamp", stamp_in->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        cx()->CommitShaderResources(g_clouds.srb_rs, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        cc_->DispatchCompute(DispatchComputeAttribs{(in.width + 7) / 8, (in.height + 7) / 8, 1});
        StateTransitionDesc th{g_clouds.hist[next].RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
            STATE_TRANSITION_FLAG_UPDATE_STATE};
        if (!on_ac)
            cx()->TransitionResourceStates(1, &th);
        g_clouds.cur = next;
        g_clouds.hist_valid = true;
        result = g_clouds.hist[next];
        // net587: кеш неба - видимые направления берут накопленное этого кадра
        if (g_clouds.cache_on)
        {
            cx()->SetPipelineState(g_clouds.pso_cc);
            const auto setc = [&](const char* n, IDeviceObject* o) {
                if (IShaderResourceVariable* v = g_clouds.srb_cc->GetVariableByName(SHADER_TYPE_COMPUTE, n))
                    v->Set(o);
            };
            setc("DGClouds", cbx);
            setc("g_chist", g_clouds.hist[next]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
            setc("g_ccache_out", g_clouds.cache->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
            setc("g_cstamp_out", g_clouds.stamp->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
            cx()->CommitShaderResources(g_clouds.srb_cc, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            cc_->DispatchCompute(DispatchComputeAttribs{kSkyCache / 8, kSkyCache / 8, 1});
            StateTransitionDesc tc[2] = {
                {g_clouds.cache.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE},
                {g_clouds.stamp.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE}};
            if (!on_ac)
                cx()->TransitionResourceStates(2, tc);
        }
    }
    if (on_ac && async_compute_signal(&g_clouds.sig)) // net1116: сигнал сразу; ожидание графики - clouds_wait перед сборкой
        g_clouds.pending = true;
    // net558: тень облаков на земле
    g_clouds.shadow_ready = false;
    if (in.shadow > 0.f && g_clouds.pso_sh && g_clouds.srb_sh && g_clouds.shadow)
    {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_clouds.pso_sh);
        const auto set2 = [&](const char* n, IDeviceObject* o) {
            if (IShaderResourceVariable* v = g_clouds.srb_sh->GetVariableByName(SHADER_TYPE_COMPUTE, n))
                v->Set(o);
        };
        set2("DGSky", g_sky.cb);
        set2("DGClouds", g_clouds.cb);
        set2("g_trans", g_sky.trans->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set2("g_view", g_sky.view->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set2("g_cshape", g_cnoise.shape->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set2("g_cdetail", g_cnoise.detail->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set2("g_out", g_clouds.shadow->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_clouds.srb_sh, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{32, 32, 1});
        // net855: чтение шейдером и копия в readback (раз в 16 кадров) - одно составное состояние чтения, без пары
        // барьеров SRV -> COPY_SOURCE в одной пачке (слой D3D12, kind 1008)
        // net1145: на Vulkan составное состояние не переводится в слой изображения (барьер с newLayout UNDEFINED) - одно
        StateTransitionDesc ts{g_clouds.shadow.RawPtr(), RESOURCE_STATE_UNKNOWN,
            dev->GetDeviceInfo().IsVulkanDevice() ? RESOURCE_STATE_SHADER_RESOURCE :
                RESOURCE_STATE(RESOURCE_STATE_SHADER_RESOURCE | RESOURCE_STATE_COPY_SOURCE), STATE_TRANSITION_FLAG_UPDATE_STATE};
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &ts);
        g_clouds.shadow_ready = true;
        g_clouds.shadow_center[0] = in.shadow_center_km[0] * 1000.f; // net559
        g_clouds.shadow_center[1] = in.shadow_center_km[1] * 1000.f;
        g_clouds.shadow_size = std::max(in.shadow_size_km, 1.f) * 1000.f;
        cloud_shadow_readback(dev, ctx, in.frame); // net585: копия на ЦП - молнии ЗП только под облаками
    }
    // net560: куб окружения заново - атмосфера за облаками (поверх куба sky() этого кадра)
    if (in.env > 0.f && g_clouds.pso_env && g_clouds.srb_env && g_sky.env_ready && g_sky.env && g_sky.env_uav &&
        g_sky.env_e0 && g_sky.env_e1)
    {
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_clouds.pso_env);
        const auto set3 = [&](const char* n, IDeviceObject* o) {
            if (IShaderResourceVariable* v = g_clouds.srb_env->GetVariableByName(SHADER_TYPE_COMPUTE, n))
                v->Set(o);
        };
        set3("DGSky", g_sky.cb);
        set3("DGClouds", g_clouds.cb);
        set3("g_trans", g_sky.trans->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set3("g_view", g_sky.view->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set3("g_tonelut", g_sky.tone->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set3("g_cshape", g_cnoise.shape->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set3("g_cdetail", g_cnoise.detail->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set3("g_env0", g_sky.env_e0->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set3("g_env1", g_sky.env_e1->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set3("g_env_out", g_sky.env_uav);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_clouds.srb_env, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{4, 4, 6});
        StateTransitionDesc te{g_sky.env.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
            STATE_TRANSITION_FLAG_UPDATE_STATE};
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &te);
        (::xray::render::dg::state_foreign(), ctx)->GenerateMips(g_sky.env->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    }
    if (t0)
        frame_census::add_time("dg", "pass_clouds", frame_census::now_ns() - t0);
    g_clouds.ready = true;
    return exported(result);
}

// net557: звёзды - каталог shaders\dg\dg_stars.bin (tools/sky/make_stars.py: Hipparcos до 6,5^m, ~8,9 тыс.) в две
// неизменяемые текстуры для sky2.ps: звёзды RGBA32F 1024 x (2 x групп) - строка 2k: xyz экватора + величина, 2k+1:
// цвет; ячейки R32_UINT 24 x (6 x 24) - куб в экваториальных (грань по наибольшей оси), в ячейке - начало << 12 | число.
// Шейдер берёт ячейку пикселя и 8 соседних (той же грани) и рисует звёзды по их точным направлениям
namespace
{
constexpr unsigned kStarCells = 24;
constexpr unsigned kStarRow = 1024;
struct StarsState
{
    bool tried{}, ok{};
    RefCntAutoPtr<ITexture> stars, cells;
    unsigned count{};
    unsigned line_row{}, lines{}; // net557: линии созвездий - с какой строки текстуры звёзд, сколько отрезков
};
StarsState g_stars;

unsigned star_cell(float x, float y, float z)
{
    const float ax = std::fabs(x), ay = std::fabs(y), az = std::fabs(z);
    unsigned face;
    float u, v;
    if (ax >= ay && ax >= az)
        face = x > 0.f ? 0u : 1u, u = y / ax, v = z / ax;
    else if (ay >= az)
        face = y > 0.f ? 2u : 3u, u = x / ay, v = z / ay;
    else
        face = z > 0.f ? 4u : 5u, u = x / az, v = y / az;
    const auto c = [](float t) {
        const int i = int((t * 0.5f + 0.5f) * float(kStarCells));
        return unsigned(std::clamp(i, 0, int(kStarCells) - 1));
    };
    return (face * kStarCells + c(v)) * kStarCells + c(u);
}

bool stars_create(IRenderDevice* dev)
{
    IReader* r = FS.r_open("$game_shaders$", "dg\\dg_stars.bin");
    if (!r)
    {
        Msg("! dg: shaders\\dg\\dg_stars.bin not found - no stars");
        return false;
    }
    std::vector<float> src, segs;
    unsigned count = 0, nseg = 0;
    if (r->length() >= 16 && std::memcmp(r->pointer(), "XRSTARS1", 8) == 0)
    {
        std::memcpy(&count, static_cast<const char*>(r->pointer()) + 8, 4);
        std::memcpy(&nseg, static_cast<const char*>(r->pointer()) + 12, 4); // net557: линии созвездий
        if (r->length() >= 16 + size_t(count) * 32)
        {
            src.resize(size_t(count) * 8);
            std::memcpy(src.data(), static_cast<const char*>(r->pointer()) + 16, src.size() * 4);
        }
        if (nseg && r->length() >= 16 + size_t(count) * 32 + size_t(nseg) * 32)
        {
            segs.resize(size_t(nseg) * 8);
            std::memcpy(segs.data(), static_cast<const char*>(r->pointer()) + 16 + size_t(count) * 32, segs.size() * 4);
        }
        else
            nseg = 0;
    }
    FS.r_close(r);
    if (src.empty() || count == 0)
    {
        Msg("! dg: dg_stars.bin - bad header or size");
        return false;
    }
    // раскладка по ячейкам: подсчёт, начала, заполнение
    const unsigned ncell = 6 * kStarCells * kStarCells;
    std::vector<unsigned> cell_of(count), cnt(ncell, 0), start(ncell, 0), fill(ncell, 0);
    for (unsigned i = 0; i < count; ++i)
        ++cnt[cell_of[i] = star_cell(src[i * 8 + 0], src[i * 8 + 1], src[i * 8 + 2])];
    unsigned acc = 0, max_in_cell = 0;
    for (unsigned c = 0; c < ncell; ++c)
        start[c] = acc, acc += cnt[c], max_in_cell = std::max(max_in_cell, cnt[c]);
    const unsigned groups = (count + kStarRow - 1) / kStarRow;
    // net557: после звёзд - отрезки линий созвездий, по 2 текселя (a.xyz, b.xyz)
    const unsigned line_rows = (nseg * 2 + kStarRow - 1) / kStarRow;
    std::vector<float> tex(size_t(kStarRow) * (groups * 2 + line_rows) * 4, 0.f);
    for (unsigned s = 0; s < nseg * 2; ++s)
        std::memcpy(&tex[(size_t(groups * 2) * kStarRow + s) * 4], &segs[size_t(s) * 4], 16);
    g_stars.line_row = groups * 2;
    g_stars.lines = nseg;
    for (unsigned i = 0; i < count; ++i)
    {
        const unsigned c = cell_of[i];
        const unsigned j = start[c] + fill[c]++;
        float* a = &tex[((size_t(j / kStarRow) * 2 + 0) * kStarRow + j % kStarRow) * 4];
        float* b = &tex[((size_t(j / kStarRow) * 2 + 1) * kStarRow + j % kStarRow) * 4];
        std::memcpy(a, &src[i * 8], 16);     // xyz, величина
        std::memcpy(b, &src[i * 8 + 4], 12); // цвет
        b[3] = 1.f;
    }
    std::vector<Uint32> cells(ncell);
    for (unsigned c = 0; c < ncell; ++c)
        cells[c] = (start[c] << 12) | std::min(cnt[c], 4095u);
    TextureDesc td;
    td.Name = "dg stars";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = kStarRow;
    td.Height = groups * 2 + line_rows;
    td.Format = TEX_FORMAT_RGBA32_FLOAT;
    td.Usage = USAGE_IMMUTABLE;
    td.BindFlags = BIND_SHADER_RESOURCE;
    TextureSubResData sub{tex.data(), Uint64(kStarRow) * 16};
    TextureData data;
    data.pSubResources = &sub;
    data.NumSubresources = 1;
    dev->CreateTexture(td, &data, &g_stars.stars);
    TextureDesc cd;
    cd.Name = "dg star cells";
    cd.Type = RESOURCE_DIM_TEX_2D;
    cd.Width = kStarCells;
    cd.Height = 6 * kStarCells;
    cd.Format = TEX_FORMAT_R32_UINT;
    cd.Usage = USAGE_IMMUTABLE;
    cd.BindFlags = BIND_SHADER_RESOURCE;
    TextureSubResData csub{cells.data(), Uint64(kStarCells) * 4};
    TextureData cdata;
    cdata.pSubResources = &csub;
    cdata.NumSubresources = 1;
    dev->CreateTexture(cd, &cdata, &g_stars.cells);
    if (!g_stars.stars || !g_stars.cells)
        return false;
    g_stars.count = count;
    Msg("* dg: stars: %u (brightest %.2f, faintest %.2f mag), %u cells, max %u in a cell; constellation lines %u",
        count, src[3], src[(count - 1) * 8 + 3], ncell, max_in_cell, nseg);
    return true;
}
} // namespace

bool stars(ITexture*& stars_tex, ITexture*& cells_tex, unsigned* line_row, unsigned* lines)
{
    if (!g_stars.tried)
    {
        g_stars.tried = true;
        if (IRenderDevice* dev = diligent_device())
            g_stars.ok = stars_create(dev);
    }
    if (!g_stars.ok)
        return false;
    stars_tex = exported(g_stars.stars);
    cells_tex = exported(g_stars.cells);
    if (line_row)
        *line_row = g_stars.line_row;
    if (lines)
        *lines = g_stars.lines;
    return stars_tex && cells_tex;
}

// net559: карта тени облаков для тумана - вид, центр (мир xz, м) и размер (м) карты прошлого кадра
bool clouds_shadow_view(ITextureView*& view, float& cx, float& cz, float& size)
{
    if (!g_clouds.shadow_ready || !g_clouds.shadow)
        return false;
    view = g_clouds.shadow->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    cx = g_clouds.shadow_center[0];
    cz = g_clouds.shadow_center[1];
    size = g_clouds.shadow_size;
    return view != nullptr;
}

bool async_ready() { return async_context() != nullptr; } // net1116
void clouds_wait() // net1116
{
    if (!g_clouds.pending)
        return;
    g_clouds.pending = false;
    if (!async_gfx_wait(g_clouds.sig))
        Msg("! dg: clouds - graphics wait failed");
}
ITexture* clouds_shadow() { return g_clouds.shadow_ready ? exported(g_clouds.shadow) : nullptr; } // net558
ITexture* sky_env() { return g_sky.ok && g_sky.env_ready ? exported(g_sky.env) : nullptr; } // net546

// net503 (B5 G4.1, render_plan.md): трава на GPU - данные уровня и раскладка вычислительным шейдером.
// net508 (G4.2): та же раскладка с отсевом (край радиуса, прореживание, экранный размер, пирамида вида) пишет
// экземпляры в буфер по областям (вид x качание) + аргументы косвенных вызовов; рисует DetailManager (hw_Render)
namespace
{
constexpr char kGrassSource[] = R"(
cbuffer DGGrass
{
    int4   g_area;      // x, y - первый слот мира (x, z) квадрата; z - сторона квадрата в слотах; w - d_size
    int4   g_db;        // x, y - смещение базы (offs_x, offs_z); z, w - размер базы (sx, sz)
    float4 g_p;         // x - шаг сетки кустов (density), y - джиттер, z - множитель высоты, w - видов
    float4 g_cam;       // xyz - камера, w - край радиуса (м)
    float4 g_lod;       // x - начало прореживания (м, 0 - выкл), y - мин. доля, z - предел расширения, w - отсев ssa
    float4 g_mode;      // x - 0 сверка (без отсева), 1 - счёт по областям, 2 - запись; y - ssa качания; z - ёмкость;
                        // w - плоскостей пирамиды
    float4 g_planes[6]; // xyz - нормаль, w - d (снаружи, если dot + d > радиус)
    float4 g_edge;      // net511: x - 1 край радиуса дизерингом (0 - сжатие, как ЦП), y - начало края (доля радиуса);
                        // net512: z - радиус без отсечения пирамидой (тень травы), м
    float4 g_far;       // net909 (FP1): дальние кусты - x радиус (м, 0 - выкл), y кустов на слот у края радиуса травы,
                        // z множитель ширины, w множитель высоты
    float4 g_far2;      // net909: x - сторона квадрата дальних слотов, y, z - его первый слот мира (x, z)
};
StructuredBuffer<uint4>  g_slots;  // DetailSlot как есть (16 байт)
Texture2D<float>         g_height; // 4x4 текселя на слот, нет земли - < -9000
StructuredBuffer<int>    g_dither; // [col * 16 + row]
StructuredBuffer<float4> g_obj;    // x - min масштаб, y - max, z - без качания, w - радиус модели
StructuredBuffer<uint4>  g_draw;   // x - индексов модели, y - первый индекс, z - первая вершина (копия 0 в VB)
RWStructuredBuffer<uint> g_count;  // [область] (вид * 3 + качание, 192); 192 - всего, 193 - без земли, 194 - ячеек, 195 - записано
RWStructuredBuffer<uint> g_cursor; // [область] - запись
RWStructuredBuffer<uint> g_base;   // [область] - первый экземпляр
RWByteAddressBuffer      g_args;   // [область] x 5 uint - DrawIndexedInstancedIndirect
RWStructuredBuffer<float4> g_inst; // экземпляр - 4 строки: матрица 3x4 (с масштабом), цвет (солнце x3, полусфера)
RWStructuredBuffer<uint> g_slotlist; // net600: [0] - видимых слотов, [1 + i] - слот квадрата x | z << 16
RWByteAddressBuffer      g_slotargs; // net600: косвенный запуск по списку: 256, ceil(n / 256), 1
static const uint kSlotListCap = 262144u;
)" DG_WAVE_HLSL R"(

uint hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
float rnd(inout uint s) { s = hash(s); return float(s & 0xffffffu) / 16777216.0; }

// как Interpolate в DetailManager_Decompress.cpp
float interp(float4 b, uint x, uint y, uint size)
{
    float f = float(size);
    float fx = float(x) / f, ifx = 1.0 - fx;
    float fy = float(y) / f, ify = 1.0 - fy;
    float c01 = b.x * ifx + b.y * fx;
    float c23 = b.z * ifx + b.w * fx;
    float c02 = b.x * ify + b.z * fy;
    float c13 = b.y * ify + b.w * fy;
    return (ify * c01 + fy * c23 + ifx * c02 + fx * c13) * 0.5;
}

float4 pal(uint p) { return float4(p & 15u, (p >> 4) & 15u, (p >> 8) & 15u, (p >> 12) & 15u) * (255.0 / 15.0); }

// высота земли: билинейно по годным текселям (нет земли рядом - не в счёт); нет годных - -10000
float ground(float wx, float wz)
{
    float2 t = float2((wx * 0.5 + float(g_db.x)) * 4.0, (wz * 0.5 + float(g_db.y)) * 4.0) - 0.5;
    int2 i = int2(floor(t));
    float2 f = t - float2(i);
    int2 lim = int2(g_db.zw) * 4 - 1;
    float h = 0.0, w = 0.0;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        int2 o = int2(k & 1, k >> 1);
        float v = g_height.Load(int3(clamp(i + o, 0, lim), 0));
        float kw = (o.x ? f.x : 1.0 - f.x) * (o.y ? f.y : 1.0 - f.y);
        if (v > -9000.0 && kw > 0.0)
        {
            h += v * kw;
            w += kw;
        }
    }
    return w > 1e-4 ? h / w : -10000.0;
}

// куст ячейки id (x - ячейка слота, y, z - слот квадрата): false - нет; region - вид * 3 + качание
bool bush(uint3 id, bool cull, out uint region, out float4 r0, out float4 r1, out float4 r2, out float4 c0)
{
    region = 0;
    r0 = r1 = r2 = c0 = 0.0;
    const uint d = uint(g_area.w);
    const uint nl = d + 1; // не line - слово HLSL
    if (id.x >= nl * nl)
        return false;
    const int sxw = g_area.x + int(id.y);
    const int szw = g_area.y + int(id.z);
    const int dbx = sxw + g_db.x, dbz = szw + g_db.y;
    if (dbx < 0 || dbz < 0 || dbx >= g_db.z || dbz >= g_db.w)
        return false;
    const uint4 s = g_slots[uint(dbz) * uint(g_db.z) + uint(dbx)];
    // net597: отсев слота целиком - до палитры, дизеринга и высоты земли каждой ячейки. Было: каждая ячейка каждого слота
    // квадрата (радиус 300 м - ~90 тыс. слотов x ячейки, два прохода) делала всю работу и только потом отсекалась по
    // радиусу и пирамиде - grass_gen 8-9 мс GPU. Слот 2x2 м: ближняя точка дальше радиуса - нет; дальше радиуса тени
    // (g_edge.z) и шар слота (высота слота + куст до 3 м) вне пирамиды - нет. Консервативно: куст внутри шара слота
    if (cull)
    {
        const float yb = float(s.x & 4095u) * 0.2 - 200.0;
        const float yh = float((s.x >> 12) & 255u) * 0.1;
        const float2 c2 = float2(float(sxw) * 2.0 + 1.0, float(szw) * 2.0 + 1.0);
        const float2 dxz = max(abs(g_cam.xz - c2) - (1.0 + g_p.y), 0.0);
        const float near2 = dot(dxz, dxz);
        if (near2 > g_cam.w * g_cam.w)
            return false;
        if (near2 > g_edge.z * g_edge.z)
        {
            const float3 cen = float3(c2.x, yb + yh * 0.5 + 1.5, c2.y);
            const float rad = 1.4142136 * (1.0 + g_p.y) + yh * 0.5 + 3.0;
            [loop] for (uint p = 0; p < uint(g_mode.w); ++p)
                if (dot(g_planes[p].xyz, cen) + g_planes[p].w > rad)
                    return false;
        }
    }
    uint ids[4] = { (s.x >> 20) & 63u, (s.x >> 26) & 63u, s.y & 63u, (s.y >> 6) & 63u };
    uint pals[4] = { s.z & 0xffffu, s.z >> 16, s.w & 0xffffu, s.w >> 16 };
    const uint x = id.x % nl, z = id.x / nl;
    uint seed = hash(uint(sxw) * 73856093u ^ uint(szw) * 19349663u ^ id.x * 83492791u ^ 0x12071980u);
    const uint shx = uint(rnd(seed) * 16.0) & 15u;
    const uint shz = uint(rnd(seed) * 16.0) & 15u;
    const uint cx = min(x, d - 1), cz = min(z, d - 1);
    const int thr = g_dither[((x + shx) % 16u) * 16u + (z + shz) % 16u];
    uint sel[4];
    uint n = 0;
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        if (ids[k] == 63u)
            continue;
        int c = clamp(int(floor(interp(pal(pals[k]), cx, cz, d) + 0.5)), 0, 255);
        if (c > thr)
            sel[n++] = k;
    }
    if (n == 0)
        return false;
    if (!cull)
        dg_count(g_count, 194); // net869
    // net505: не k - уже счётчик цикла выше (fxc: redefinition)
    const uint ks = n == 1 ? sel[0] : sel[min(uint(rnd(seed) * float(n)), n - 1)];
    const uint obj = ids[ks];
    if (obj >= uint(g_p.w))
        return false;
    // положение: как cache_Decompress - узел сетки слота + джиттер
    const float rx = float(x) / float(d) * 2.0 + float(sxw) * 2.0 + (rnd(seed) * 2.0 - 1.0) * g_p.y;
    const float rz = float(z) / float(d) * 2.0 + float(szw) * 2.0 + (rnd(seed) * 2.0 - 1.0) * g_p.y;
    const float ybase = float(s.x & 4095u) * 0.2 - 200.0;
    const float y = ground(rx, rz);
    if (y < ybase)
    {
        if (!cull)
            dg_count(g_count, 193); // net869
        return false;
    }
    const float4 o = g_obj[obj];
    uint wave = 0;
    if (o.z < 0.5)
        wave = rnd(seed) < (1.0 / 3.0) ? 2u : 1u;
    const float scale = lerp(o.x, o.y, rnd(seed)) * g_p.z;
    const float yaw = rnd(seed) * 6.2831853;
    const float h_lod = rnd(seed);
    const float h_edge = rnd(seed); // net511
    const float3 P = float3(rx, y, rz);
    float s_h = scale, s_w = scale;
    if (cull)
    {
        // край радиуса: сжатие (1 - d²/R²), как UpdateVisibleM
        const float3 dv = P - g_cam.xyz;
        const float d2 = max(dot(dv, dv), 1e-4);
        const float fade2 = g_cam.w * g_cam.w;
        if (d2 > fade2)
            return false;
        if (g_edge.x > 0.5)
        {
            // net511: край радиуса - кусты уходят по одному (хэш), оставшиеся почти полного размера: нет «ковра»,
            // сжатого к краю; TAA и подкраска земли (G2) сглаживают
            const float t = saturate((sqrt(d2) / g_cam.w - g_edge.y) / max(1.0 - g_edge.y, 1e-3));
            if (h_edge < t)
                return false;
            s_h *= 1.0 - 0.3 * t;
        }
        else
        {
            const float alpha = d2 < 1.0 ? 0.0 : (d2 - 1.0) / max(fade2 - 1.0, 1e-3);
            s_h *= 1.0 - alpha;
        }
        // прореживание вдали (G1) по хэшу куста; доля не меньше ~1,5 куста вида на слот по палитре - мелкие пятна
        // (3-5 кустов) не пропадают целиком (как net506 на ЦП)
        float widen = 1.0;
        const float l0 = g_lod.x * g_lod.x;
        if (g_lod.x > 0.0 && d2 > l0)
        {
            const float est = dot(pal(pals[ks]), float4(1.0, 1.0, 1.0, 1.0)) / (4.0 * 255.0) * float(nl * nl) / float(n);
            float keep = max(l0 / d2, g_lod.y);
            keep = max(keep, min(1.5 / max(est, 1e-3), 1.0));
            if (h_lod >= keep)
                return false;
            s_h *= min((keep - h_lod) / (0.2 * keep), 1.0);
            widen = keep < 1.0 ? min(rsqrt(keep), g_lod.z) : 1.0;
        }
        s_w = s_h * widen;
        // экранный размер, как ssa травы на ЦП
        const float ssa = s_w * s_h * o.w * o.w / d2;
        if (ssa < g_lod.w)
            return false;
        if (ssa <= g_mode.y)
            wave = 0;
        // пирамида вида: шар куста (центр - середина высоты)
        const float rad = o.w * max(s_w, s_h);
        const float3 cen = P + float3(0.0, o.w * s_h * 0.5, 0.0);
        // net512: ближе g_edge.z (тень травы от солнца) - без пирамиды: кусты за спиной тоже отбрасывают тень в кадр
        if (d2 > g_edge.z * g_edge.z)
        {
            [loop] for (uint p = 0; p < uint(g_mode.w); ++p)
                if (dot(g_planes[p].xyz, cen) + g_planes[p].w > rad)
                    return false;
        }
    }
    region = obj * 3u + wave;
    const float cs = cos(yaw), sn = sin(yaw);
    // строки как SlotPart::r_packed: rotateY (i = (c, 0, -s), k = (s, 0, c)), x, z - шире на widen
    r0 = float4(cs * s_w, 0.0, sn * s_w, P.x);
    r1 = float4(0.0, s_h, 0.0, P.y);
    r2 = float4(-sn * s_w, 0.0, cs * s_w, P.z);
    const float sun = float((s.y >> 12) & 15u) / 15.0;
    const float hemi = float((s.y >> 16) & 15u) / 15.0;
    c0 = float4(sun, sun, sun, hemi);
    return true;
}

)" R"(
// net600: отсев слота (ближняя точка дальше радиуса; вне пирамиды дальше радиуса тени) - для списка видимых слотов
bool slot_visible(uint sx, uint sz)
{
    const int sxw = g_area.x + int(sx);
    const int szw = g_area.y + int(sz);
    const int dbx = sxw + g_db.x, dbz = szw + g_db.y;
    if (dbx < 0 || dbz < 0 || dbx >= g_db.z || dbz >= g_db.w)
        return false;
    const uint4 s = g_slots[uint(dbz) * uint(g_db.z) + uint(dbx)];
    if (((s.x >> 20) & 63u) == 63u && ((s.x >> 26) & 63u) == 63u && (s.y & 63u) == 63u && ((s.y >> 6) & 63u) == 63u)
        return false; // в слоте нет видов
    const float yb = float(s.x & 4095u) * 0.2 - 200.0;
    const float yh = float((s.x >> 12) & 255u) * 0.1;
    const float2 c2 = float2(float(sxw) * 2.0 + 1.0, float(szw) * 2.0 + 1.0);
    const float2 dxz = max(abs(g_cam.xz - c2) - (1.0 + g_p.y), 0.0);
    const float near2 = dot(dxz, dxz);
    if (near2 > g_cam.w * g_cam.w)
        return false;
    if (near2 > g_edge.z * g_edge.z)
    {
        const float3 cen = float3(c2.x, yb + yh * 0.5 + 1.5, c2.y);
        const float rad = 1.4142136 * (1.0 + g_p.y) + yh * 0.5 + 3.0;
        [loop] for (uint p = 0; p < uint(g_mode.w); ++p)
            if (dot(g_planes[p].xyz, cen) + g_planes[p].w > rad)
                return false;
    }
    return true;
}

void gen_cell(uint3 id)
{
    const uint mode = uint(g_mode.x + 0.5);
    uint region;
    float4 r0, r1, r2, c0;
    if (!bush(id, mode != 0u, region, r0, r1, r2, c0))
        return;
    if (mode <= 1u)
    {
        dg_add(g_count, region); // net869
        dg_count(g_count, 192);
        return;
    }
    const uint slot = dg_add(g_cursor, region); // net869
    if (slot >= g_args.Load(region * 20u + 4u))
        return;
    const uint b = (g_base[region] + slot) * 4u;
    g_inst[b + 0] = r0;
    g_inst[b + 1] = r1;
    g_inst[b + 2] = r2;
    g_inst[b + 3] = c0;
}

[numthreads(64, 1, 1)]
void cs_gen(uint3 id : SV_DispatchThreadID)
{
    gen_cell(id);
}

// net600: список видимых слотов - поток на слот квадрата
[numthreads(64, 1, 1)]
void cs_slots(uint3 id : SV_DispatchThreadID)
{
    const uint n = uint(g_area.z);
    if (id.x >= n * n)
        return;
    const uint sx = id.x % n, sz = id.x / n;
    if (!slot_visible(sx, sz))
        return;
    const uint i = dg_add(g_slotlist, 0); // net869
    if (i < kSlotListCap)
        g_slotlist[1u + i] = sx | (sz << 16);
}

[numthreads(1, 1, 1)]
void cs_slotargs(uint3 id : SV_DispatchThreadID)
{
    const uint n = min(g_slotlist[0], kSlotListCap);
    g_slotargs.Store3(0u, uint3(256u, (n + 255u) / 256u, 1u));
}

// net600: ячейки только видимых слотов - группа на слот, 64 потока идут по его ячейкам
[numthreads(64, 1, 1)]
void cs_gen_list(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID)
{
    const uint li = gid.y * 256u + gid.x;
    if (li >= min(g_slotlist[0], kSlotListCap))
        return;
    const uint packed = g_slotlist[1u + li];
    const uint sx = packed & 0xffffu, sz = packed >> 16;
    const uint nl = uint(g_area.w) + 1u;
    [loop] for (uint c = gt.x; c < nl * nl; c += 64u)
        gen_cell(uint3(c, sx, sz));
}

// net909 (FP1, far_plan.md): дальние кусты - за краем радиуса травы до g_far.x. Поток на слот 2x2 м квадрата вокруг
// камеры; кустов в слоте - g_far.y x плотность слота x (R / d)^2 (число кустов на пиксель экрана - постоянное), шире в
// g_far.z раз, без качания. Переход с ближней травой - та же полоса дизеринга края (ближние уходят с долей t, дальние
// приходят с t), у дальнего края - уход последних 15 %. Те же области и экземпляры, что у ближней травы: режим 1 -
// счёт, 2 - запись (тот же хэш - те же кусты)
[numthreads(64, 1, 1)]
void cs_far(uint3 id : SV_DispatchThreadID)
{
    const uint mode = uint(g_mode.x + 0.5);
    if (g_far.x <= 0.0 || mode == 0u)
        return;
    const uint n = uint(g_far2.x);
    if (id.x >= n * n)
        return;
    const int sxw = int(g_far2.y) + int(id.x % n);
    const int szw = int(g_far2.z) + int(id.x / n);
    const int dbx = sxw + g_db.x, dbz = szw + g_db.y;
    if (dbx < 0 || dbz < 0 || dbx >= g_db.z || dbz >= g_db.w)
        return;
    const float R = g_cam.w;
    const float r0 = g_edge.x > 0.5 ? R * g_edge.y : R;
    const float2 c2 = float2(float(sxw) * 2.0 + 1.0, float(szw) * 2.0 + 1.0);
    const float dc = length(g_cam.xz - c2);
    if (dc < r0 - 1.5 || dc > g_far.x + 1.5)
        return;
    const uint4 s = g_slots[uint(dbz) * uint(g_db.z) + uint(dbx)];
    uint ids[4] = { (s.x >> 20) & 63u, (s.x >> 26) & 63u, s.y & 63u, (s.y >> 6) & 63u };
    uint pals[4] = { s.z & 0xffffu, s.z >> 16, s.w & 0xffffu, s.w >> 16 };
    float dens[4];
    float tot = 0.0;
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        dens[k] = (ids[k] != 63u && ids[k] < uint(g_p.w)) ? dot(pal(pals[k]), float4(1.0, 1.0, 1.0, 1.0)) / (4.0 * 255.0) : 0.0;
        tot += dens[k];
    }
    if (tot <= 0.0)
        return;
    // слот вне пирамиды - нет (шар слота, как slot_visible)
    const float yb = float(s.x & 4095u) * 0.2 - 200.0;
    const float yh = float((s.x >> 12) & 255u) * 0.1;
    {
        const float3 cen = float3(c2.x, yb + yh * 0.5 + 1.5, c2.y);
        const float rad = 1.4142136 + yh * 0.5 + 3.0 * max(g_far.w, 1.0);
        [loop] for (uint p = 0; p < uint(g_mode.w); ++p)
            if (dot(g_planes[p].xyz, cen) + g_planes[p].w > rad)
                return;
    }
    uint seed = hash(uint(sxw) * 2654435761u ^ uint(szw) * 40503u ^ 0x5f3759dfu);
    const float want = g_far.y * saturate(tot) * (R * R) / max(dc * dc, 1.0);
    uint cnt = uint(want);
    if (rnd(seed) < frac(want))
        ++cnt;
    cnt = min(cnt, 8u);
    [loop] for (uint i = 0; i < cnt; ++i)
    {
        // вид - по плотностям слота
        float pick = rnd(seed) * tot;
        uint ks = 0;
        [unroll] for (uint k2 = 0; k2 < 3; ++k2)
            if (ks == k2 && pick >= dens[k2])
            {
                pick -= dens[k2];
                ks = k2 + 1;
            }
        const uint obj = ids[ks];
        const float rx = float(sxw) * 2.0 + rnd(seed) * 2.0;
        const float rz = float(szw) * 2.0 + rnd(seed) * 2.0;
        const float h_t = rnd(seed), h_f = rnd(seed), h_s = rnd(seed), yaw = rnd(seed) * 6.2831853;
        if (obj >= uint(g_p.w) || dens[ks] <= 0.0)
            continue;
        const float y = ground(rx, rz);
        if (y < yb)
            continue;
        const float3 P = float3(rx, y, rz);
        const float3 dv = P - g_cam.xyz;
        const float d = length(dv);
        // приход с полосой края ближней травы и уход у дальнего края
        const float t = g_edge.x > 0.5 ? saturate((d / R - g_edge.y) / max(1.0 - g_edge.y, 1e-3)) : (d > R ? 1.0 : 0.0);
        if (h_t >= t)
            continue;
        const float tf = saturate((g_far.x - d) / (0.15 * g_far.x));
        if (h_f >= tf)
            continue;
        const float4 o = g_obj[obj];
        const float scale = lerp(o.x, o.y, h_s) * g_p.z;
        const float s_w = scale * g_far.z, s_h = scale * g_far.w;
        const float ssa = s_w * s_h * o.w * o.w / max(d * d, 1e-4);
        if (ssa < g_lod.w)
            continue;
        const float rad = o.w * max(s_w, s_h);
        const float3 cen = P + float3(0.0, o.w * s_h * 0.5, 0.0);
        bool out_ = false;
        [loop] for (uint p = 0; p < uint(g_mode.w); ++p)
            if (dot(g_planes[p].xyz, cen) + g_planes[p].w > rad)
                out_ = true;
        if (out_)
            continue;
        const uint region = obj * 3u;
        if (mode == 1u)
        {
            dg_add(g_count, region);
            dg_add(g_count, 192u);
            continue;
        }
        const uint slot = dg_add(g_cursor, region);
        if (slot >= g_args.Load(region * 20u + 4u))
            continue;
        const float cs = cos(yaw), sn = sin(yaw);
        const uint b = (g_base[region] + slot) * 4u;
        g_inst[b + 0] = float4(cs * s_w, 0.0, sn * s_w, P.x);
        g_inst[b + 1] = float4(0.0, s_h, 0.0, P.y);
        g_inst[b + 2] = float4(-sn * s_w, 0.0, cs * s_w, P.z);
        const float sun = float((s.y >> 12) & 15u) / 15.0;
        const float hemi = float((s.y >> 16) & 15u) / 15.0;
        g_inst[b + 3] = float4(sun, sun, sun, hemi);
    }
}

// области -> первый экземпляр и аргументы вызова (ёмкость общая - по порядку областей)
[numthreads(1, 1, 1)]
void cs_offsets(uint3 id : SV_DispatchThreadID)
{
    const uint cap = uint(g_mode.z);
    const uint kinds = uint(g_p.w);
    uint total = 0;
    for (uint r = 0; r < 192u; ++r)
    {
        uint n = g_count[r];
        n = min(n, cap - total);
        const uint k = r / 3u;
        const uint4 dr = k < kinds ? g_draw[k] : uint4(0, 0, 0, 0);
        if (dr.x == 0u)
            n = 0;
        g_base[r] = total;
        g_cursor[r] = 0;
        g_args.Store(r * 20u + 0u, dr.x);
        g_args.Store(r * 20u + 4u, n);
        g_args.Store(r * 20u + 8u, dr.y);
        g_args.Store(r * 20u + 12u, dr.z);
        g_args.Store(r * 20u + 16u, 0u);
        total += n;
    }
    g_count[195] = total;
}
)";

struct GrassConstants
{
    int area[4];
    int db[4];
    float p[4];
    float cam[4];
    float lod[4];
    float mode[4];
    float planes[6][4];
    float edge[4]; // net511
    float far_[4]; // net909 (FP1): радиус, кустов на слот у края, ширина, высота
    float far2[4]; // net909: сторона квадрата, первый слот x, z
};

constexpr unsigned kGrassRegions = 192; // 64 вида x 3 (без качания, волна 1, волна 2)
constexpr unsigned kGrassCounters = 256;
constexpr unsigned kGrassCapacity = 512 * 1024; // экземпляров (по 64 байта - 32 МБ)
constexpr unsigned kGrassSlotListCap = 262144; // net600: видимых слотов (= kSlotListCap шейдера; радиус до ~500 м)

struct GrassState
{
    bool ok{};
    unsigned sx{}, sz{};
    int offs_x{}, offs_z{};
    unsigned objects{};
    RefCntAutoPtr<IShader> cs_gen;
    RefCntAutoPtr<IShader> cs_offsets;
    RefCntAutoPtr<IPipelineState> pso_gen;
    RefCntAutoPtr<IShaderResourceBinding> srb_gen;
    RefCntAutoPtr<IPipelineState> pso_offsets;
    RefCntAutoPtr<IShaderResourceBinding> srb_offsets;
    // net600: список видимых слотов и запуск ячеек по нему
    RefCntAutoPtr<IShader> cs_slots, cs_slotargs, cs_gen_list;
    RefCntAutoPtr<IPipelineState> pso_slots, pso_slotargs, pso_gen_list;
    RefCntAutoPtr<IShaderResourceBinding> srb_slots, srb_slotargs, srb_gen_list;
    // net909 (FP1): дальние кусты
    RefCntAutoPtr<IShader> cs_far;
    RefCntAutoPtr<IPipelineState> pso_far;
    RefCntAutoPtr<IShaderResourceBinding> srb_far;
    unsigned far_side{}; // сторона квадрата дальних слотов этого кадра (0 - выкл)
    RefCntAutoPtr<IBuffer> slotlist, slotargs;
    RefCntAutoPtr<IBuffer> cb;
    RefCntAutoPtr<IBuffer> slots;
    RefCntAutoPtr<IBuffer> dither;
    RefCntAutoPtr<IBuffer> obj;
    RefCntAutoPtr<IBuffer> draw;
    RefCntAutoPtr<IBuffer> count;
    RefCntAutoPtr<IBuffer> cursor;
    RefCntAutoPtr<IBuffer> base;
    RefCntAutoPtr<IBuffer> args;
    RefCntAutoPtr<IBuffer> inst;
    RefCntAutoPtr<IBuffer> staging;
    RefCntAutoPtr<ITexture> height;
    bool pending{}; // в staging - итог прошлой сверки
    GrassGpuFrame pending_frame{};
    int pending_cx{}, pending_cz{};
    bool drawn_ready{}; // экземпляры этого кадра записаны
};
GrassState g_grass;

bool grass_fill_constants(IDeviceContext* ctx, const GrassGpuFrame& in, float mode, int& d_size, int& line, int& cx,
    int& cz)
{
    GrassState& g = g_grass;
    const float density = std::clamp(in.density, 0.02f, 1.f);
    d_size = int(std::ceil(2.f / density));
    line = in.half_slots * 2 + 1;
    cx = int(std::floor(in.cam_x / 2.f));
    cz = int(std::floor(in.cam_z / 2.f));
    void* p = nullptr;
    ctx->MapBuffer(g.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
    if (!p)
        return false;
    GrassConstants c{};
    c.area[0] = cx - in.half_slots;
    c.area[1] = cz - in.half_slots;
    c.area[2] = line;
    c.area[3] = d_size;
    c.db[0] = g.offs_x;
    c.db[1] = g.offs_z;
    c.db[2] = int(g.sx);
    c.db[3] = int(g.sz);
    c.p[0] = density;
    c.p[1] = density / 1.7f;
    c.p[2] = in.height_scale;
    c.p[3] = float(g.objects);
    c.cam[0] = in.cam_x;
    c.cam[1] = in.cam_y;
    c.cam[2] = in.cam_z;
    c.cam[3] = in.fade;
    c.lod[0] = in.lod_dist;
    c.lod[1] = in.lod_min;
    c.lod[2] = in.lod_widen;
    c.lod[3] = in.ssa_discard;
    c.mode[0] = mode;
    c.mode[1] = in.ssa_cheap;
    c.mode[2] = float(kGrassCapacity);
    c.mode[3] = float(std::min(in.planes, 6u));
    std::memcpy(c.planes, in.plane, sizeof(c.planes));
    c.edge[0] = in.edge_dither ? 1.f : 0.f; // net511
    c.edge[1] = std::clamp(in.edge_start, 0.f, 0.95f);
    c.edge[2] = std::max(in.shadow_keep, 0.f); // net512
    // net909 (FP1): дальние кусты - квадрат слотов вокруг камеры радиусом far_radius (до 2 км)
    g.far_side = 0;
    if (in.far_radius > in.fade && in.far_count > 0.f)
    {
        const float fr = std::min(in.far_radius, 2000.f);
        const int half = int(std::ceil(fr / 2.f)) + 1;
        g.far_side = unsigned(half * 2 + 1);
        c.far_[0] = fr;
        c.far_[1] = in.far_count;
        c.far_[2] = std::max(in.far_width, 0.1f);
        c.far_[3] = std::max(in.far_height, 0.1f);
        c.far2[0] = float(g.far_side);
        c.far2[1] = float(cx - half);
        c.far2[2] = float(cz - half);
    }
    std::memcpy(p, &c, sizeof(c));
    ctx->UnmapBuffer(g.cb, MAP_WRITE);
    return true;
}
} // namespace

bool grass_gpu_init(const GrassGpuInit& in)
{
    grass_gpu_release();
    IRenderDevice* dev = diligent_device();
    if (!dev || !in.slots || !in.height || !in.dither || !in.sx || !in.sz || in.sx * 4 > 16384 || in.sz * 4 > 16384)
        return false;
    GrassState& g = g_grass;
    g.sx = in.sx;
    g.sz = in.sz;
    g.offs_x = in.offs_x;
    g.offs_z = in.offs_z;
    g.objects = std::min(in.objects, 64u);

    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = kGrassSource;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    const auto make = [&](const char* entry, RefCntAutoPtr<IShader>& out) {
        ci.Desc.Name = entry;
        ci.EntryPoint = entry;
        RefCntAutoPtr<IDataBlob> log;
        dg_create_shader(dev, ci, &out, &log);
        if (!out)
            Msg("! dg: shader 'grass %s' failed: %s", entry,
                log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return out != nullptr;
    };
    if (!make("cs_gen", g.cs_gen) || !make("cs_offsets", g.cs_offsets) || !make("cs_slots", g.cs_slots) ||
        !make("cs_slotargs", g.cs_slotargs) || !make("cs_gen_list", g.cs_gen_list) || !make("cs_far", g.cs_far))
        return false;
    const auto pso = [&](IShader* cs, const char* name, RefCntAutoPtr<IPipelineState>& out,
                         RefCntAutoPtr<IShaderResourceBinding>& srb) {
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = name;
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.pCS = cs;
        dev->CreateComputePipelineState(pci, &out);
        if (out)
            out->CreateShaderResourceBinding(&srb, true);
        return out && srb;
    };
    if (!pso(g.cs_gen, "dg grass gen", g.pso_gen, g.srb_gen) ||
        !pso(g.cs_offsets, "dg grass offsets", g.pso_offsets, g.srb_offsets) ||
        !pso(g.cs_slots, "dg grass slots", g.pso_slots, g.srb_slots) ||
        !pso(g.cs_slotargs, "dg grass slot args", g.pso_slotargs, g.srb_slotargs) ||
        !pso(g.cs_gen_list, "dg grass gen list", g.pso_gen_list, g.srb_gen_list) ||
        !pso(g.cs_far, "dg grass far", g.pso_far, g.srb_far)) // net909
        return false;

    BufferDesc bd;
    bd.Name = "dg grass constants";
    bd.Size = sizeof(GrassConstants);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g.cb);

    const auto immutable = [&](const char* name, const void* data, Uint32 stride, Uint32 count,
                               RefCntAutoPtr<IBuffer>& out) {
        BufferDesc b;
        b.Name = name;
        b.Size = Uint64(stride) * count;
        b.Usage = USAGE_IMMUTABLE;
        b.BindFlags = BIND_SHADER_RESOURCE;
        b.Mode = BUFFER_MODE_STRUCTURED;
        b.ElementByteStride = stride;
        BufferData bdata{data, b.Size};
        dev->CreateBuffer(b, &bdata, &out);
        return out != nullptr;
    };
    // net509: Diligent:: явно - в этой единице есть и глобальный BIND_FLAGS (неоднозначность у MSVC)
    const auto rw = [&](const char* name, Uint32 stride, Uint32 count, RefCntAutoPtr<IBuffer>& out,
                        Diligent::BIND_FLAGS extra = Diligent::BIND_NONE,
                        Diligent::BUFFER_MODE mode = Diligent::BUFFER_MODE_STRUCTURED) {
        BufferDesc b;
        b.Name = name;
        b.Size = Uint64(stride) * count;
        b.Usage = USAGE_DEFAULT;
        b.BindFlags = static_cast<Diligent::BIND_FLAGS>(Diligent::BIND_UNORDERED_ACCESS | extra);
        b.Mode = mode;
        b.ElementByteStride = stride;
        dev->CreateBuffer(b, nullptr, &out);
        return out != nullptr;
    };
    if (!immutable("dg grass slots", in.slots, 16, in.sx * in.sz, g.slots) ||
        !immutable("dg grass dither", in.dither, 4, 256, g.dither))
        return false;
    {
        float o[64 * 4] = {};
        Uint32 dr[64 * 4] = {};
        for (unsigned i = 0; i < g.objects; ++i)
        {
            o[i * 4 + 0] = in.min_scale ? in.min_scale[i] : 1.f;
            o[i * 4 + 1] = in.max_scale ? in.max_scale[i] : 1.f;
            o[i * 4 + 2] = in.no_wave && in.no_wave[i] ? 1.f : 0.f;
            o[i * 4 + 3] = in.radius ? in.radius[i] : 1.f;
            dr[i * 4 + 0] = in.index_count ? in.index_count[i] : 0;
            dr[i * 4 + 1] = in.first_index ? in.first_index[i] : 0;
            dr[i * 4 + 2] = in.first_vertex ? in.first_vertex[i] : 0;
        }
        if (!immutable("dg grass objects", o, 16, 64, g.obj) || !immutable("dg grass draw", dr, 16, 64, g.draw))
            return false;
    }
    if (!rw("dg grass count", 4, kGrassCounters, g.count) || !rw("dg grass cursor", 4, kGrassRegions, g.cursor) ||
        !rw("dg grass base", 4, kGrassRegions, g.base, Diligent::BIND_SHADER_RESOURCE) ||
        !rw("dg grass args", 4, kGrassRegions * 5, g.args, Diligent::BIND_INDIRECT_DRAW_ARGS,
            Diligent::BUFFER_MODE_RAW) ||
        !rw("dg grass instances", 16, kGrassCapacity * 4, g.inst, Diligent::BIND_SHADER_RESOURCE) ||
        !rw("dg grass slot list", 4, 1 + kGrassSlotListCap, g.slotlist) || // net600
        !rw("dg grass slot args", 4, 3, g.slotargs, Diligent::BIND_INDIRECT_DRAW_ARGS, Diligent::BUFFER_MODE_RAW))
    {
        Msg("! dg: grass gpu - buffers not created");
        return false;
    }
    {
        BufferDesc s;
        s.Name = "dg grass count readback";
        s.Size = kGrassCounters * 4;
        s.Usage = USAGE_STAGING;
        s.CPUAccessFlags = CPU_ACCESS_READ;
        dev->CreateBuffer(s, nullptr, &g.staging);
    }
    {
        TextureDesc td;
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = in.sx * 4;
        td.Height = in.sz * 4;
        td.MipLevels = 1;
        td.Format = TEX_FORMAT_R32_FLOAT;
        td.Usage = USAGE_IMMUTABLE;
        td.BindFlags = BIND_SHADER_RESOURCE;
        td.Name = "dg grass height";
        TextureSubResData sub{in.height, Uint64(td.Width) * 4};
        TextureData data;
        data.pSubResources = &sub;
        data.NumSubresources = 1;
        dev->CreateTexture(td, &data, &g.height);
    }
    if (!g.cb || !g.staging || !g.height)
        return false;
    const auto set = [](IShaderResourceBinding* srb, const char* name, IDeviceObject* v) {
        if (IShaderResourceVariable* var = srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            var->Set(v);
    };
    for (IShaderResourceBinding* srb : {g.srb_gen.RawPtr(), g.srb_offsets.RawPtr(), g.srb_slots.RawPtr(),
             g.srb_slotargs.RawPtr(), g.srb_gen_list.RawPtr(), g.srb_far.RawPtr()})
    {
        set(srb, "g_slotlist", g.slotlist->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS)); // net600
        set(srb, "g_slotargs", g.slotargs->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set(srb, "DGGrass", g.cb);
        set(srb, "g_slots", g.slots->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set(srb, "g_dither", g.dither->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set(srb, "g_obj", g.obj->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set(srb, "g_draw", g.draw->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set(srb, "g_height", g.height->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        set(srb, "g_count", g.count->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set(srb, "g_cursor", g.cursor->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set(srb, "g_base", g.base->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set(srb, "g_args", g.args->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set(srb, "g_inst", g.inst->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    }
    g.ok = true;
    Msg("* dg: grass gpu ready: %ux%u slots, height %ux%u, %u kinds, capacity %u", in.sx, in.sz, in.sx * 4, in.sz * 4,
        g.objects, kGrassCapacity);
    return true;
}

void grass_gpu_release()
{
    GrassState& g = g_grass;
    g_grass = GrassState{};
}

bool grass_gpu_count(const GrassGpuFrame& in)
{
    GrassState& g = g_grass;
    IDeviceContext* ctx = diligent_context();
    if (!g.ok || !ctx || !in.report)
        return false;
    // итог прошлой сверки (2 с назад - давно готов)
    if (g.pending)
    {
        void* p = nullptr;
        ctx->MapBuffer(g.staging, MAP_READ, MAP_FLAG_NONE, p);
        if (p)
        {
            const Uint32* c = static_cast<const Uint32*>(p);
            string512 kinds = "";
            for (unsigned o = 0; o < g.objects && o < 64; ++o)
            {
                const Uint32 n = c[o * 3] + c[o * 3 + 1] + c[o * 3 + 2];
                if (!n)
                    continue;
                string32 one;
                xr_sprintf(one, " %u:%u", o, n);
                if (xr_strlen(kinds) + xr_strlen(one) < sizeof(kinds) - 1)
                    xr_strcat(kinds, one);
            }
            DiagMsg("~ dg: grass gpu: %u bushes (cells with kind %u, no ground %u) in %dx%d slots at (%d,%d), density %.2f |%s",
                c[192], c[194], c[193], g.pending_frame.half_slots * 2 + 1, g.pending_frame.half_slots * 2 + 1,
                g.pending_cx, g.pending_cz, g.pending_frame.density, kinds);
            ctx->UnmapBuffer(g.staging, MAP_READ);
        }
        g.pending = false;
    }
    int d_size = 0, line = 0, cx = 0, cz = 0;
    if (!grass_fill_constants(ctx, in, 0.f, d_size, line, cx, cz))
        return false;
    {
        static const Uint32 zeros[kGrassCounters] = {};
        (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g.count, 0, sizeof(zeros), zeros, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g.pso_gen);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g.srb_gen, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    const Uint32 cells = Uint32((d_size + 1) * (d_size + 1));
    ctx->DispatchCompute(DispatchComputeAttribs{(cells + 63) / 64, Uint32(line), Uint32(line)});
    // net504: у этой версии Diligent CopyBuffer - аргументами, без CopyBufferAttribs
    (::xray::render::dg::state_foreign(), ctx)->CopyBuffer(g.count, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g.staging, 0, kGrassCounters * 4,
        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    invalidate_state(ctx);
    g.pending = true;
    g.pending_frame = in;
    g.pending_cx = cx;
    g.pending_cz = cz;
    // сверка затёрла счётчики - экземпляры этого кадра (если были) остаются, аргументы - тоже
    return true;
}

bool grass_gpu_generate(const GrassGpuFrame& in)
{
    GrassState& g = g_grass;
    IDeviceContext* ctx = diligent_context();
    g.drawn_ready = false;
    if (!g.ok || !ctx)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "grass_gen"); // net584
    int d_size = 0, line = 0, cx = 0, cz = 0;
    if (!grass_fill_constants(ctx, in, 1.f, d_size, line, cx, cz))
        return false;
    {
        static const Uint32 zeros[kGrassCounters] = {};
        (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g.count, 0, sizeof(zeros), zeros, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g.slotlist, 0, 4, zeros, RESOURCE_STATE_TRANSITION_MODE_TRANSITION); // net600
    }
    // net600: 0) список видимых слотов и косвенный запуск по нему. Было - сетка: все ячейки всех слотов квадрата (радиус
    // 300 м - ~90 тыс. слотов x 441 ячейка, дважды), отсев - в каждой ячейке (net597: 8-9 -> 5-7,6 мс)
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g.pso_slots);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g.srb_slots, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(Uint32(line * line) + 63) / 64, 1, 1});
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g.pso_slotargs);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g.srb_slotargs, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{1, 1, 1});
    DispatchComputeIndirectAttribs list;
    list.pAttribsBuffer = g.slotargs;
    list.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    // 1) счёт по областям
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g.pso_gen_list);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g.srb_gen_list, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchComputeIndirect(list);
    const auto far_pass = [&] { // net909 (FP1): дальние кусты - тем же режимом (счёт / запись)
        if (!g.far_side)
            return;
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g.pso_far);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g.srb_far, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        const Uint32 n = g.far_side * g.far_side;
        const Uint32 groups = (n + 63) / 64;
        ctx->DispatchCompute(DispatchComputeAttribs{groups, 1, 1}); // радиус до 2 км - до ~62,7 тыс. групп
    };
    far_pass();
    // 2) первые экземпляры областей и аргументы вызовов
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g.pso_offsets);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g.srb_offsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{1, 1, 1});
    // 3) запись (та же раскладка - те же кусты)
    if (!grass_fill_constants(ctx, in, 2.f, d_size, line, cx, cz))
        return false;
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g.pso_gen_list);
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g.srb_gen_list, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchComputeIndirect(list); // net600: тот же список (отсев от режима не зависит)
    far_pass(); // net909
    // движку (D3D11 напрямую): аргументы - для косвенного вызова, экземпляры и начала - чтение вершинным шейдером;
    // переход снимает UAV с вычислительной стадии
    StateTransitionDesc barriers[] = {
        {g.args.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g.inst.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g.base.RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE}};
    (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(3, barriers);
    invalidate_state(ctx);
    g.drawn_ready = true;
    if (t0)
        frame_census::add_time("dg", "grass_gen", frame_census::now_ns() - t0);
    return true;
}

bool grass_gpu_draw_info(GrassGpuDraw& out)
{
    GrassState& g = g_grass;
    out = {};
    if (!g.ok || !g.drawn_ready)
        return false;
    if (!g.args || !g.inst || !g.base)
        return false;
    out.args = g.args.RawPtr(); // net845: аргументы - сам IBuffer (rhi::Buffer)
    out.inst = g.inst->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE); // net847: сами виды Diligent
    out.base = g.base->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE);
    // net847: t8/t9 - виды Diligent прямо в таблицу привязок (bsrv), реестр родных объектов проходов не нужен
    return out.args && out.inst && out.base;
}

void passes_release()
{
    gi_shutdown(); // net1099
    lw_rt_release(); // mm19
#ifdef XR_RENDER_NG
    ng_cluster_release(); // net1376 (NG2b)
#endif
    g_gpu_helpers.clear(); // net855
    g_lum = LumState{};
    // net443: NGX - до сноса устройства (нужно родное устройство D3D11)
    if (diligent_device())
        ngx::shutdown(); // net868: NGX D3D11/D3D12 - своё устройство помнит сам
    g_taa = TaaState{}; // net437
    g_blit = BlitState{}; // net444
    g_frame_view = FrameViewState{}; // net1409
    g_gtao = GtaoState{}; // net448
    g_lin = LinDepthState{}; // net468
    g_ssr = SsrState{}; // net478
    g_fog = FogState{}; // net491
    g_fmove = FogMoveState{}; // net737
    g_fog_move_view = nullptr;
    g_sky = SkyState{}; // net537
    g_cnoise = CloudNoiseState{}; // net548
    g_clouds = CloudsState{}; // net549
    g_stars = StarsState{}; // net557
    grass_gpu_release(); // net503
    gd3_release(); // net891
    gd4_release(); // net896
    gd5_release(); // net899
    g_gpup = GpuPartState{}; // net721, net723
    // net855 (F.2 «ждём ноль»): состояния проходов, которые не сбрасывались - их PSO/SRB/текстуры доживали до
    // выхода из процесса и держали устройство Diligent
    g_hiz = HizState{};
    g_giv = GiViewState{}; // net1101
    g_gia = GiApplyState{}; // net1106
    g_gis = GiSpecState{}; // net1107
    g_ssgi = SsgiState{};
    g_probe = ProbeState{};
    g_rc = RCubeState{};
    g_ag = AlbGatherState{};
    g_motes = MotesState{};
    g_epi = EpiState{};
    g_csh_staging.Release();
    g_csh_pending = false;
    g_csh_valid = false;
}
// net891 (GD3 шаг 1, gpu_driven_plan.md): отбор статики на GPU. Экземпляр - видимый normal/progressive (сфера,
// корзины и материалы HQ/LQ, строки LOD); корзина - (bindless-проход, страница геометрии). Compute: пирамида
// видимости, HQ/LQ по расстоянию (как rimp_select_sh_static), уровень LOD (net901), запись аргументов
// DrawIndexedIndirect в область корзины и счётчик.
// net904 (GD3 Hi-Z в два прохода): проход 1 (до G-буфера) - ещё и отсев по пирамиде дальней z вида прошлого кадра
// (матрицы прошлого кадра); не прошедшие - в список кандидатов. После рисования G-буфера (rp_gbuffer) - пирамида
// дальней z этого кадра из буфера глубины, проход 2 проверяет кандидатов по ней (матрицы этого кадра), прошедшие -
// в область 1 аргументов и счётчиков, рисуются сразу. Пирамида остаётся прошлой для следующего кадра. Аргументы и
// счётчики - две области подряд (0 - проход 1, 1 - проход 2)
namespace
{
// net1095 (VG5, gpu_driven_plan.md): потоковая подгрузка страниц запечённой статики - положение кластеров в пулах (loc) и
// запросы GPU (req: биты групп, затем биты использованных страниц) с чтением обратно кольцом
constexpr unsigned kVgRing = 4;
constexpr unsigned kVgDelay = 3; // кадров между копией и чтением (как у сбора альбедо)
struct VgStreamState
{
    RefCntAutoPtr<IBuffer> loc, req, dummy_loc, dummy_req;
    RefCntAutoPtr<IBuffer> rb[kVgRing];
    unsigned clusters{}, groups{}, pages{}, group_words{}, page_words{};
    unsigned tag[kVgRing]{}, age[kVgRing]{};
    std::vector<Uint32> zeros, cpu;
    bool on{};
};
VgStreamState g_vgs;
// net1097: VG-код в шейдерах отбора - только когда страничный поток есть
std::string vg_defs()
{
    return g_vgs.on ? std::string("#define DG_VG 1\n") : std::string();
}
unsigned vg_group_words()
{
    return g_vgs.on ? g_vgs.group_words : 0u;
}
// привязки отбора GD3 / GD4: без потоковой статики (уровень без level.vg) - пустые буферы
void vg_bind(IShaderResourceBinding* srb)
{
    if (!g_vgs.dummy_loc || !g_vgs.dummy_req)
    {
        IRenderDevice* dev = diligent_device();
        if (!dev)
            return;
        static const Uint32 kZero[4]{};
        BufferDesc l;
        l.Name = "dg vg loc (none)";
        l.Size = 16;
        l.Usage = USAGE_IMMUTABLE;
        l.BindFlags = BIND_SHADER_RESOURCE;
        l.Mode = BUFFER_MODE_STRUCTURED;
        l.ElementByteStride = 16;
        BufferData ld{kZero, 16};
        dev->CreateBuffer(l, &ld, &g_vgs.dummy_loc);
        BufferDesc r;
        r.Name = "dg vg req (none)";
        r.Size = 16;
        r.Usage = USAGE_DEFAULT;
        r.BindFlags = BIND_UNORDERED_ACCESS;
        r.Mode = BUFFER_MODE_RAW;
        dev->CreateBuffer(r, nullptr, &g_vgs.dummy_req);
    }
    IBuffer* loc = g_vgs.on ? g_vgs.loc.RawPtr() : g_vgs.dummy_loc.RawPtr();
    IBuffer* req = g_vgs.on ? g_vgs.req.RawPtr() : g_vgs.dummy_req.RawPtr();
    if (!loc || !req)
        return;
    if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_vg_loc"))
        v->Set(loc->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_vg_req"))
        v->Set(req->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
}
// раз в кадр (проход отбора G-буфера): запросы прошлого кадра - в кольцо чтения, затем обнуление
void vg_frame_copy(IDeviceContext* ctx)
{
    if (!g_vgs.on)
        return;
    for (unsigned k = 0; k < kVgRing; ++k)
        if (g_vgs.tag[k])
            ++g_vgs.age[k];
    const Uint64 bytes = Uint64(g_vgs.group_words + g_vgs.page_words) * 4;
    for (unsigned k = 0; k < kVgRing; ++k)
        if (!g_vgs.tag[k] && g_vgs.rb[k])
        {
            ctx->CopyBuffer(g_vgs.req, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, g_vgs.rb[k], 0, bytes,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            g_vgs.tag[k] = 1;
            g_vgs.age[k] = 0;
            break;
        }
    ctx->UpdateBuffer(g_vgs.req, 0, bytes, g_vgs.zeros.data(), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
}
const char* const kGd3Source = R"(
cbuffer DGGd3
{
    float4 g_planes[6];
    float4 g_eye;   // xyz - камера, w - r_dtex_range
    float4 g_lod;   // x - GLOD start, y - GLOD end, z - отсев по пирамиде (1), w - уровней пирамиды
    uint4  g_n;     // x - экземпляров, y - корзин, z - слотов, w - область (0/1)
    float4 g_v0;    // вид (мир -> вид): x = dot(g_v0, (p, 1)) ...
    float4 g_v1;
    float4 g_v2;
    float4 g_p;     // проекция: _11, _22, _31, _32
    float4 g_hz;    // x, y - размер уровня 0 пирамиды; z - ближняя граница вида
    float4 g_lodpx; // net949: x - масштаб экрана (px на м на расстоянии 1), y - порог (px), 0 - выкл
    uint4  g_vgm;   // net1095 (VG5): x - слов запросов групп в g_vg_req (далее биты использованных страниц)
};
struct Gd3Inst
{
    float4 sphere;
    uint2  bucket;  // HQ, LQ (0xffffffff - нет)
    uint2  mat;
    uint   sw_base; // net901: строки LOD {индексов, первый индекс}
    uint   sw_count;
    int    basev;
    uint   pad;
};
StructuredBuffer<Gd3Inst> g_inst;
StructuredBuffer<uint4>   g_sw;     // net949: {индексов, первый, корзины окна HQ | LQ << 16, ошибка (float)}
StructuredBuffer<uint>    g_base;
StructuredBuffer<float4>  g_dag;    // net1087 (VG3): кластеры запечённой статики, по 3 float4
#ifdef DG_VG
StructuredBuffer<uint4>   g_vg_loc; // net1095 (VG5): положение кластера в пулах, флаги, группа детей
RWByteAddressBuffer       g_vg_req; // net1095: биты запросов групп, затем использованных страниц
#endif
RWByteAddressBuffer       g_args;
RWByteAddressBuffer       g_count;
RWByteAddressBuffer       g_cand;   // [0] - число, далее номера экземпляров
Texture2D<float> g_hz0;
Texture2D<float> g_hz1;
Texture2D<float> g_hz2;
Texture2D<float> g_hz3;
Texture2D<float> g_hz4;
Texture2D<float> g_hz5;
Texture2D<float> g_hz6;
Texture2D<float> g_hz7;
Texture2D<float> g_hz8;
Texture2D<float> g_hz9;
Texture2D<float> g_hz10;
Texture2D<float> g_hz11;
float hz_load(uint L, int2 q)
{
    switch (L)
    {
    case 0: return g_hz0.Load(int3(q, 0));
    case 1: return g_hz1.Load(int3(q, 0));
    case 2: return g_hz2.Load(int3(q, 0));
    case 3: return g_hz3.Load(int3(q, 0));
    case 4: return g_hz4.Load(int3(q, 0));
    case 5: return g_hz5.Load(int3(q, 0));
    case 6: return g_hz6.Load(int3(q, 0));
    case 7: return g_hz7.Load(int3(q, 0));
    case 8: return g_hz8.Load(int3(q, 0));
    case 9: return g_hz9.Load(int3(q, 0));
    case 10: return g_hz10.Load(int3(q, 0));
    default: return g_hz11.Load(int3(q, 0));
    }
}
// закрыт ли шар целиком: ближняя z шара дальше дальней z пирамиды в его прямоугольнике на экране
bool occluded(float4 s)
{
    const float4 p = float4(s.xyz, 1.0);
    const float3 c = float3(dot(g_v0, p), dot(g_v1, p), dot(g_v2, p));
    const float zn = c.z - s.w;
    if (zn <= g_hz.z)
        return false; // у камеры или позади - видим
    const float zf = c.z + s.w;
    const float x0 = (c.x - s.w) * g_p.x / ((c.x - s.w) < 0.0 ? zn : zf) + g_p.z;
    const float x1 = (c.x + s.w) * g_p.x / ((c.x + s.w) > 0.0 ? zn : zf) + g_p.z;
    const float y0 = (c.y - s.w) * g_p.y / ((c.y - s.w) < 0.0 ? zn : zf) + g_p.w;
    const float y1 = (c.y + s.w) * g_p.y / ((c.y + s.w) > 0.0 ? zn : zf) + g_p.w;
    const float u0 = x0 * 0.5 + 0.5, u1 = x1 * 0.5 + 0.5;
    const float v0 = 0.5 - y1 * 0.5, v1 = 0.5 - y0 * 0.5;
    if (u0 < 0.0 || v0 < 0.0 || u1 > 1.0 || v1 > 1.0)
        return false; // край экрана - за ним пирамида ничего не знает
    const float w = (u1 - u0) * g_hz.x, h = (v1 - v0) * g_hz.y;
    const float m = max(max(w, h), 1.0);
    const uint L = uint(ceil(log2(m)));
    if (L >= uint(g_lod.w))
        return false; // крупнее верхнего уровня - не проверяем
    // net943: тексель уровня L покрывает 2^L текселей уровня 0 (уровни - ceil(n/2)); прежнее uv * ceil(n/2^L) при
    // нечётной стороне (401 при DLSS 1424x802) сдвигало выборку на тексель - видимое бралось закрытым (мерцание)
    const int2 lim = int2(max((uint2(g_hz.xy) + (1u << L) - 1u) >> L, 1u)) - 1;
    const int2 a = min(int2(float2(u0, v0) * g_hz.xy) >> L, lim);
    const int2 b = min(int2(float2(u1, v1) * g_hz.xy) >> L, lim);
    const float zmax = max(max(hz_load(L, a), hz_load(L, int2(b.x, a.y))), max(hz_load(L, int2(a.x, b.y)), hz_load(L, b)));
    return zn > zmax * 1.001;
}
// net1087 (VG3) / net1095 (VG5) / net1097: DAG кластеров. Кластер рисуется, если его страница в памяти, ошибка родителя на
// экране больше порога, а сам он достаточен (ошибка не больше порога) либо не уточняется (страницы детей нет в памяти -
// тогда запрашивается группа детей). Страница нарисованного кластера отмечается использованной (вытеснение по
// давности). Всё - прямо в emit, без функций с out-параметром (с ними отбор GD3 вешал GPU, net1097)
void emit(uint idx, Gd3Inst I, uint region)
{
    uint4 vgl = uint4(0u, 0u, 0u, 0u);
#ifdef DG_VG
    if (I.pad != 0u)
    {
        const uint vdi = I.pad - 1u;
        vgl = g_vg_loc[vdi];
        if ((vgl.z & 1u) == 0u)
            return;
        const float4 va = g_dag[vdi * 3u];
        const float4 vb = g_dag[vdi * 3u + 1u];
        const float4 vc = g_dag[vdi * 3u + 2u];
        const float vd0 = max(length(va.xyz - g_eye.xyz) - va.w, 0.1);
        const float vd1 = max(length(vb.xyz - g_eye.xyz) - vc.x, 0.1);
        if (!(vc.y * g_lodpx.x > g_lodpx.z * vd1))
            return;
        const uint vpage = vgl.z >> 2u;
        const bool vfine = vb.w * g_lodpx.x <= g_lodpx.z * vd0;
        if (!vfine && (vgl.z & 2u) != 0u)
            return; // дети в памяти - рисуют они
        if (!vfine && vgl.w != 0xFFFFFFFFu)
        {
            const uint ga = (vgl.w >> 5u) * 4u;
            const uint gbit = 1u << (vgl.w & 31u);
            if ((g_vg_req.Load(ga) & gbit) == 0u)
            {
                uint gov;
                g_vg_req.InterlockedOr(ga, gbit, gov);
            }
        }
        const uint pa = (g_vgm.x + (vpage >> 5u)) * 4u;
        const uint pbit = 1u << (vpage & 31u);
        if ((g_vg_req.Load(pa) & pbit) == 0u)
        {
            uint pov;
            g_vg_req.InterlockedOr(pa, pbit, pov);
        }
    }
#endif
    const float3 dv = I.sphere.xyz - g_eye.xyz;
    const float dist2 = dot(dv, dv) + 1e-5;
    const uint q = (sqrt(dist2) - I.sphere.w) < g_eye.w ? 0u : 1u;
    uint b = I.bucket[q];
    if (b == 0xffffffffu || I.sw_count == 0u)
        return;
    uint lvl = 0u;
    if (I.sw_count > 1u)
    {
        if (asfloat(g_sw[I.sw_base].w) < 0.0) // net901: progressive - уровень как calcLOD + FProgressive::Render
        {
            const float lod = sqrt(saturate((I.sphere.w / dist2 - g_lod.y) / (g_lod.x - g_lod.y)));
            lvl = min(uint(floor((1.0 - lod) * float(I.sw_count - 1u) + 0.5)), I.sw_count - 1u);
        }
        else if (g_lodpx.y > 0.0) // net949 (FP5.2): LOD статики - грубейшее окно с ошибкой на экране меньше порога
        {
            const float dn = max(sqrt(dist2) - I.sphere.w, 0.1);
            for (uint l = I.sw_count - 1u; l > 0u; --l)
                if (asfloat(g_sw[I.sw_base + l].w) * g_lodpx.x < g_lodpx.y * dn)
                {
                    lvl = l;
                    break;
                }
        }
    }
    const uint4 sw = g_sw[I.sw_base + lvl];
    if (sw.x == 0u)
        return;
    if (sw.z != 0xffffffffu) // net949: окно LOD - своя геометрия (IB пула LOD), своя корзина
        b = q == 0u ? (sw.z & 0xffffu) : (sw.z >> 16);
    uint slot;
    g_count.InterlockedAdd((region * g_n.y + b) * 4u, 1u, slot);
    const uint o = (region * g_n.z + g_base[b] + slot) * 20u;
#ifdef DG_VG
    if (I.pad != 0u) // net1095: положение кластера в пулах страниц
        g_args.Store4(o, uint4(sw.x, 1u, vgl.x, vgl.y));
    else
#endif
        g_args.Store4(o, uint4(sw.x, 1u, sw.y, asuint(I.basev)));
    g_args.Store(o + 16u, I.mat[q]);
}
[numthreads(64, 1, 1)]
void cs_gd3_cull(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_n.x)
        return;
    const Gd3Inst I = g_inst[id.x];
    [unroll] for (uint k = 0; k < 6; ++k)
        if (dot(g_planes[k].xyz, I.sphere.xyz) + g_planes[k].w < -I.sphere.w)
            return;
    if (g_lod.z > 0.5 && occluded(I.sphere))
    {
        uint k;
        g_cand.InterlockedAdd(0, 1u, k);
        g_cand.Store(4u + k * 4u, id.x);
        return;
    }
    emit(id.x, I, 0u);
}
[numthreads(64, 1, 1)]
void cs_gd3_cull2(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_cand.Load(0))
        return;
    const uint idx = g_cand.Load(4u + id.x * 4u);
    const Gd3Inst I = g_inst[idx];
    if (occluded(I.sphere))
        return;
    emit(idx, I, 1u);
}
)";

// net904: пирамида дальней z вида для отсева - уровень 0 вдвое меньше кадра (max 2x2 линейной z из буфера глубины;
// небо и худ - 1e6: не загораживают), далее max 2x2 с нечётным краем
constexpr char kHzbSource[] = R"(
cbuffer DGHzb
{
    uint4  g_hz;   // xy - размер приёмника
    float4 g_pr;   // x - _33, y - _43 проекции
};
Texture2D<float>   g_hsrc;
RWTexture2D<float> g_hdst;
RWByteAddressBuffer g_probe; // net905: разбор
float lin_z(float d)
{
    if (d >= 0.99999 || d < 0.02)
        return 1e6;
    return g_pr.y / (d - g_pr.x);
}
[numthreads(8, 8, 1)]
void cs_hzb0(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= g_hz.xy))
        return;
    uint w, h;
    g_hsrc.GetDimensions(w, h);
    const int2 lim = int2(w, h) - 1;
    const int2 s = int2(id.xy) * 2;
    float z = max(max(lin_z(g_hsrc.Load(int3(min(s, lim), 0))), lin_z(g_hsrc.Load(int3(min(s + int2(1, 0), lim), 0)))),
                  max(lin_z(g_hsrc.Load(int3(min(s + int2(0, 1), lim), 0))), lin_z(g_hsrc.Load(int3(min(s + int2(1, 1), lim), 0)))));
    g_hdst[id.xy] = z;
}
[numthreads(8, 8, 1)]
void cs_hzb_down(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= g_hz.xy))
        return;
    uint w, h;
    g_hsrc.GetDimensions(w, h);
    const int2 lim = int2(w, h) - 1;
    const int2 s = int2(id.xy) * 2;
    float z = max(max(g_hsrc.Load(int3(min(s, lim), 0)), g_hsrc.Load(int3(min(s + int2(1, 0), lim), 0))),
                  max(g_hsrc.Load(int3(min(s + int2(0, 1), lim), 0)), g_hsrc.Load(int3(min(s + int2(1, 1), lim), 0))));
    if ((w & 1u) && id.x == g_hz.x - 1u)
        z = max(z, max(g_hsrc.Load(int3(min(s + int2(2, 0), lim), 0)), g_hsrc.Load(int3(min(s + int2(2, 1), lim), 0))));
    if ((h & 1u) && id.y == g_hz.y - 1u)
        z = max(z, max(g_hsrc.Load(int3(min(s + int2(0, 2), lim), 0)), g_hsrc.Load(int3(min(s + int2(1, 2), lim), 0))));
    if ((w & 1u) && (h & 1u) && id.x == g_hz.x - 1u && id.y == g_hz.y - 1u)
        z = max(z, g_hsrc.Load(int3(min(s + int2(2, 2), lim), 0)));
    g_hdst[id.xy] = z;
}
// net905: разбор - константы и глубина в центре и у края (g_hsrc - буфер глубины)
[numthreads(1, 1, 1)]
void cs_hzb_probe(uint3 id : SV_DispatchThreadID)
{
    uint w, h;
    g_hsrc.GetDimensions(w, h);
    const float dc = g_hsrc.Load(int3(w / 2, h / 2, 0));
    const float dt = g_hsrc.Load(int3(w / 2, h / 8, 0));
    const float db = g_hsrc.Load(int3(w / 2, h * 7 / 8, 0));
    g_probe.Store4(0, asuint(float4(g_hz.x, g_hz.y, g_pr.x, g_pr.y)));
    g_probe.Store4(16, asuint(float4(dc, lin_z(dc), dt, lin_z(dt))));
    g_probe.Store4(32, asuint(float4(db, lin_z(db), float(w), float(h))));
}
)";

constexpr Uint32 kHzbMax = 12;
struct Gd3State
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs, cs2;
    RefCntAutoPtr<IPipelineState> pso, pso2;
    RefCntAutoPtr<IShaderResourceBinding> srb, srb2;
    RefCntAutoPtr<IBuffer> cb, inst, sw, base, args, count, cand, dag; // net1087: dag
    unsigned n{}, buckets{}, draws{};
    std::vector<Uint32> zeros;
    // net904: пирамида дальней z
    bool hzb_tried{}, hzb_ok{};
    RefCntAutoPtr<IPipelineState> hzb0, hzb_down;
    RefCntAutoPtr<IShaderResourceBinding> hzb0_srb, hzb_down_srb;
    RefCntAutoPtr<IBuffer> hzb_cb;
    RefCntAutoPtr<ITexture> hzb[kHzbMax];
    RefCntAutoPtr<ITexture> dummy; // 1x1, пока пирамиды нет (привязка проходу 1 нужна всегда)
    // net905: SRB на уровень - изменяемые переменные одного SRB на D3D12 - одна таблица дескрипторов: перепривязка
    // между вызовами в кадре переписывала её для всех уже записанных вызовов (все уровни писали последний)
    RefCntAutoPtr<IShaderResourceBinding> lvl_srb[kHzbMax];
    ITextureView* lvl_depth{}; // вид глубины, с которым собраны SRB уровня 0
    Uint32 hzb_w{}, hzb_h{}, hzb_levels{};
    bool hzb_valid{}; // пирамида построена (прошлым кадром)
    ITexture* depth_tex{};
    RefCntAutoPtr<ITextureView> depth_srv;
};
Gd3State g_gd3;

bool gd3_make(IRenderDevice* dev, const char* src, const char* entry, RefCntAutoPtr<IShader>& cs,
    RefCntAutoPtr<IPipelineState>& pso, RefCntAutoPtr<IShaderResourceBinding>& srb)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = src;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.Name = entry;
    ci.EntryPoint = entry;
    RefCntAutoPtr<IDataBlob> log;
    dg_create_shader(dev, ci, &cs, &log);
    if (!cs)
    {
        Msg("! dg: shader '%s' failed: %s", entry,
            log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = entry;
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    pci.pCS = cs;
    dev->CreateComputePipelineState(pci, &pso);
    if (!pso)
        return false;
    pso->CreateShaderResourceBinding(&srb, true);
    return srb != nullptr;
}

bool gd3_create(IRenderDevice* dev)
{
    // net1097: код виртуальной геометрии (g_vg_*) - в шейдер только когда страничный поток есть (иначе он не нужен)
    const std::string gd3_src = vg_defs() + kGd3Source; // net1097
    if (!gd3_make(dev, gd3_src.c_str(), "cs_gd3_cull", g_gd3.cs, g_gd3.pso, g_gd3.srb) ||
        !gd3_make(dev, gd3_src.c_str(), "cs_gd3_cull2", g_gd3.cs2, g_gd3.pso2, g_gd3.srb2))
        return false;
    BufferDesc bd;
    bd.Name = "dg gd3 constants";
    bd.Size = 256; // net904: + вид, проекция, пирамида; net949: + g_lodpx; net1095: + g_vgm
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_gd3.cb);
    if (!g_gd3.cb)
        return false;
    {
        TextureDesc td;
        td.Name = "dg gd3 hzb dummy";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = td.Height = 1;
        td.MipLevels = 1;
        td.Format = TEX_FORMAT_R32_FLOAT;
        td.Usage = USAGE_IMMUTABLE;
        td.BindFlags = BIND_SHADER_RESOURCE;
        const float far_z = 1e6f;
        TextureSubResData sub{&far_z, 4};
        TextureData data{&sub, 1};
        dev->CreateTexture(td, &data, &g_gd3.dummy);
        if (!g_gd3.dummy)
            return false;
    }
    for (IShaderResourceBinding* srb : {g_gd3.srb.RawPtr(), g_gd3.srb2.RawPtr()})
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGGd3"))
            v->Set(g_gd3.cb);
    return true;
}

bool hzb_create(IRenderDevice* dev)
{
    RefCntAutoPtr<IShader> a, b;
    if (!gd3_make(dev, kHzbSource, "cs_hzb0", a, g_gd3.hzb0, g_gd3.hzb0_srb) ||
        !gd3_make(dev, kHzbSource, "cs_hzb_down", b, g_gd3.hzb_down, g_gd3.hzb_down_srb))
        return false;
    BufferDesc bd;
    bd.Name = "dg hzb constants";
    bd.Size = 32;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_gd3.hzb_cb);
    return g_gd3.hzb_cb != nullptr;
}

// уровни пирамиды - в SRB прохода отбора (недостающие - уровнем 0)
void gd3_bind_hzb(IShaderResourceBinding* srb)
{
    for (Uint32 i = 0; i < kHzbMax; ++i)
    {
        char name[16];
        std::snprintf(name, sizeof(name), "g_hz%u", i);
        ITexture* t = g_gd3.hzb_levels ? g_gd3.hzb[i < g_gd3.hzb_levels ? i : 0].RawPtr() : g_gd3.dummy.RawPtr();
        if (!t)
            continue;
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            v->Set(t->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    }
}

void gd3_constants(IDeviceContext* ctx, const Gd3Frame& f, bool hiz, Uint32 region)
{
    void* p = nullptr;
    ctx->MapBuffer(g_gd3.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
    if (!p)
        return;
    float c[64]{};
    std::memcpy(c, f.planes, sizeof(f.planes));
    c[60] = std::bit_cast<float>(vg_group_words()); // net1095: g_vgm.x
    c[56] = f.lod_scale; // net949
    c[57] = f.lod_px;
    c[58] = f.vg_px; // net1087 (VG3)
    c[24] = f.eye[0];
    c[25] = f.eye[1];
    c[26] = f.eye[2];
    c[27] = f.dtex_range;
    c[28] = f.glod_start; // net901
    c[29] = f.glod_end;
    c[30] = hiz ? 1.f : 0.f; // net904
    c[31] = float(g_gd3.hzb_levels);
    const Uint32 n[4] = {g_gd3.n, g_gd3.buckets, g_gd3.draws, region};
    std::memcpy(c + 32, n, sizeof(n));
    std::memcpy(c + 36, f.view, sizeof(f.view));
    std::memcpy(c + 48, f.proj, sizeof(f.proj));
    c[52] = float(g_gd3.hzb_w);
    c[53] = float(g_gd3.hzb_h);
    c[54] = f.znear;
    std::memcpy(p, c, sizeof(c));
    ctx->UnmapBuffer(g_gd3.cb, MAP_WRITE);
}
} // namespace

bool gd3_upload(const Gd3Instance* inst, unsigned n, const unsigned* sw, unsigned sw_rows, const unsigned* bucket_base,
    unsigned buckets, unsigned draws, const float* dag, unsigned dag_count)
{
    IRenderDevice* dev = diligent_device();
    if (!dev || api_d3d11() || !inst || !n || !sw || !sw_rows || !bucket_base || !buckets || !draws)
        return false;
    if (!g_gd3.tried)
    {
        g_gd3.tried = true;
        g_gd3.ok = gd3_create(dev);
        Msg("%s dg: pass gd3 cull %s", g_gd3.ok ? "*" : "!", g_gd3.ok ? "ready" : "failed");
    }
    if (!g_gd3.ok)
        return false;
    g_gd3.inst.Release();
    g_gd3.sw.Release();
    g_gd3.base.Release();
    g_gd3.args.Release();
    g_gd3.count.Release();
    g_gd3.cand.Release();
    g_gd3.dag.Release();
    g_gd3.n = 0;
    const auto structured = [dev](const char* name, const void* data, Uint64 size, Uint32 stride,
                                RefCntAutoPtr<IBuffer>& out) {
        BufferDesc d;
        d.Name = name;
        d.Size = size;
        d.Usage = USAGE_IMMUTABLE;
        d.BindFlags = BIND_SHADER_RESOURCE;
        d.Mode = BUFFER_MODE_STRUCTURED;
        d.ElementByteStride = stride;
        BufferData bdata{data, size};
        dev->CreateBuffer(d, &bdata, &out);
    };
    const auto raw = [dev](const char* name, Uint64 size, Diligent::BIND_FLAGS flags, RefCntAutoPtr<IBuffer>& out) {
        BufferDesc d;
        d.Name = name;
        d.Size = size;
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = flags;
        d.Mode = BUFFER_MODE_RAW;
        dev->CreateBuffer(d, nullptr, &out);
    };
    structured("dg gd3 instances", inst, Uint64(n) * sizeof(Gd3Instance), sizeof(Gd3Instance), g_gd3.inst);
    structured("dg gd3 lod table", sw, Uint64(sw_rows) * 16, 16, g_gd3.sw); // net949: строка - 4 u32
    structured("dg gd3 bucket base", bucket_base, Uint64(buckets) * 4, 4, g_gd3.base);
    {
        static const float kNoDag[12]{}; // net1087: без кластеров - один пустой (привязка нужна всегда)
        structured("dg gd3 vg dag", dag && dag_count ? dag : kNoDag, Uint64(dag && dag_count ? dag_count : 1u) * 48, 16, g_gd3.dag);
    }
    raw("dg gd3 args", Uint64(draws) * 2 * 20, BIND_UNORDERED_ACCESS | BIND_INDIRECT_DRAW_ARGS, g_gd3.args);
    raw("dg gd3 counts", Uint64(buckets) * 2 * 4, BIND_UNORDERED_ACCESS | BIND_INDIRECT_DRAW_ARGS, g_gd3.count);
    raw("dg gd3 candidates", Uint64(n + 1) * 4, BIND_UNORDERED_ACCESS, g_gd3.cand);
    if (!g_gd3.inst || !g_gd3.sw || !g_gd3.base || !g_gd3.dag || !g_gd3.args || !g_gd3.count || !g_gd3.cand)
    {
        Msg("! dg: gd3 buffers not created (%u instances, %u buckets, %u draws)", n, buckets, draws);
        return false;
    }
    g_gd3.n = n;
    g_gd3.buckets = buckets;
    g_gd3.draws = draws;
    g_gd3.zeros.assign(size_t(buckets) * 2 + 1, 0u);
    for (IShaderResourceBinding* srb : {g_gd3.srb.RawPtr(), g_gd3.srb2.RawPtr()})
    {
        const auto set = [srb](const char* name, IDeviceObject* o) {
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
                v->Set(o, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
        };
        set("g_inst", g_gd3.inst->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set("g_sw", g_gd3.sw->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set("g_base", g_gd3.base->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set("g_dag", g_gd3.dag->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        if (g_vgs.on)
            vg_bind(srb); // net1095
        set("g_args", g_gd3.args->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set("g_count", g_gd3.count->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set("g_cand", g_gd3.cand->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    }
    g_gd3.hzb_valid = false;
    Msg("* dg: gd3 - %u instances, %u LOD rows, %u buckets, %u draw slots", n, sw_rows, buckets, draws);
    return true;
}

bool gd3_hiz_ready() { return g_gd3.hzb_valid && g_gd3.hzb_levels > 0; }

bool gd3_cull(const Gd3Frame& f)
{
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !g_gd3.ok || !g_gd3.n)
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_gd3_cull");
    invalidate_state(ctx);
    const bool hiz = f.hiz && gd3_hiz_ready();
    gd3_constants(ctx, f, hiz, 0);
    // счётчики обеих областей и число кандидатов - в ноль
    ctx->UpdateBuffer(g_gd3.count, 0, Uint64(g_gd3.buckets) * 2 * 4, g_gd3.zeros.data(),
        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->UpdateBuffer(g_gd3.cand, 0, 4, g_gd3.zeros.data(), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    vg_frame_copy(ctx); // net1095
    gd3_bind_hzb(g_gd3.srb);
    ctx->SetPipelineState(g_gd3.pso);
    ctx->CommitShaderResources(g_gd3.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(g_gd3.n + 63) / 64, 1, 1});
    // аргументы и счётчики - сразу в состояние косвенного вызова (рисование коммитит без переходов)
    StateTransitionDesc tr[2] = {
        {g_gd3.args, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g_gd3.count, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE}};
    ctx->TransitionResourceStates(2, tr);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_gd3_cull", frame_census::now_ns() - t0);
    return true;
}

bool gd3_hiz_phase2(const Gd3Frame& f, Diligent::ITexture* depth_in, float proj33, float proj43)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    if (!dev || !ctx || !reg || !g_gd3.ok || !g_gd3.n || !depth_in)
        return false;
    if (!g_gd3.hzb_tried)
    {
        g_gd3.hzb_tried = true;
        g_gd3.hzb_ok = hzb_create(dev);
        Msg("%s dg: pass gd3 hi-z %s", g_gd3.hzb_ok ? "*" : "!", g_gd3.hzb_ok ? "ready" : "failed");
    }
    if (!g_gd3.hzb_ok)
        return false;
    ITexture* depth = reg->find(depth_in);
    if (!depth)
        return false;
    if (depth != g_gd3.depth_tex)
    {
        g_gd3.depth_srv.Release();
        g_gd3.depth_tex = depth;
        TextureViewDesc vd;
        vd.Name = "dg gd3 hzb depth";
        vd.ViewType = TEXTURE_VIEW_SHADER_RESOURCE;
        vd.TextureDim = RESOURCE_DIM_TEX_2D;
        vd.Format = TEX_FORMAT_R24_UNORM_X8_TYPELESS;
        vd.MostDetailedMip = 0;
        vd.NumMipLevels = 1;
        depth->CreateView(vd, &g_gd3.depth_srv);
    }
    if (!g_gd3.depth_srv)
        return false;
    const TextureDesc& dd = depth->GetDesc();
    const Uint32 w0 = std::max((dd.Width + 1) / 2, 1u), h0 = std::max((dd.Height + 1) / 2, 1u);
    if (!g_gd3.hzb[0] || g_gd3.hzb_w != w0 || g_gd3.hzb_h != h0)
    {
        for (auto& t : g_gd3.hzb)
            t.Release();
        Uint32 levels = 0, w = w0, h = h0;
        for (; levels < kHzbMax; ++levels)
        {
            TextureDesc td;
            td.Name = "dg gd3 hzb level";
            td.Type = RESOURCE_DIM_TEX_2D;
            td.Width = w;
            td.Height = h;
            td.MipLevels = 1;
            td.Format = TEX_FORMAT_R32_FLOAT;
            td.Usage = USAGE_DEFAULT;
            td.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
            dev->CreateTexture(td, nullptr, &g_gd3.hzb[levels]);
            if (!g_gd3.hzb[levels])
                return false;
            if (w == 1 && h == 1)
            {
                ++levels;
                break;
            }
            w = std::max((w + 1) / 2, 1u);
            h = std::max((h + 1) / 2, 1u);
        }
        g_gd3.hzb_w = w0, g_gd3.hzb_h = h0, g_gd3.hzb_levels = levels;
        g_gd3.hzb_valid = false;
        for (auto& b : g_gd3.lvl_srb)
            b.Release();
        Msg("* dg: gd3 hi-z %ux%u, %u levels", w0, h0, levels);
    }
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_gd3_hiz");
    invalidate_state(ctx);
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
    // пирамида дальней z этого кадра
    // SRB уровней - один раз на набор текстур (и вид глубины)
    if (!g_gd3.lvl_srb[0] || g_gd3.lvl_depth != g_gd3.depth_srv.RawPtr())
    {
        for (Uint32 i = 0; i < g_gd3.hzb_levels; ++i)
        {
            g_gd3.lvl_srb[i].Release();
            IPipelineState* pso = i == 0 ? g_gd3.hzb0.RawPtr() : g_gd3.hzb_down.RawPtr();
            pso->CreateShaderResourceBinding(&g_gd3.lvl_srb[i], true);
            IShaderResourceBinding* srb = g_gd3.lvl_srb[i];
            if (!srb)
                return false;
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGHzb"))
                v->Set(g_gd3.hzb_cb);
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_hsrc"))
                v->Set(i == 0 ? static_cast<IDeviceObject*>(g_gd3.depth_srv.RawPtr()) :
                                static_cast<IDeviceObject*>(g_gd3.hzb[i - 1]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE)));
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_hdst"))
                v->Set(g_gd3.hzb[i]->GetDefaultView(TEXTURE_VIEW_UNORDERED_ACCESS));
        }
        g_gd3.lvl_depth = g_gd3.depth_srv.RawPtr();
    }
    const auto run = [&](IPipelineState* pso, Uint32 lvl) {
        const TextureDesc& d = g_gd3.hzb[lvl]->GetDesc();
        void* p = nullptr;
        ctx->MapBuffer(g_gd3.hzb_cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        Uint32 c[8] = {d.Width, d.Height, lvl, 0, 0, 0, 0, 0};
        std::memcpy(c + 4, &proj33, 4);
        std::memcpy(c + 5, &proj43, 4);
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_gd3.hzb_cb, MAP_WRITE);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(pso);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gd3.lvl_srb[lvl], RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{(d.Width + 7) / 8, (d.Height + 7) / 8, 1});
        return true;
    };
    bool ok = run(g_gd3.hzb0, 0);
    for (Uint32 i = 1; ok && i < g_gd3.hzb_levels; ++i)
        ok = run(g_gd3.hzb_down, i);
    if (ok)
    {
        for (Uint32 i = 0; i < g_gd3.hzb_levels; ++i)
        {
            StateTransitionDesc b{g_gd3.hzb[i].RawPtr(), RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
                STATE_TRANSITION_FLAG_UPDATE_STATE};
            (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(1, &b);
        }
        // проход 2: кандидаты против пирамиды этого кадра
        gd3_constants(ctx, f, true, 1);
        gd3_bind_hzb(g_gd3.srb2);
        (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gd3.pso2);
        (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gd3.srb2, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->DispatchCompute(DispatchComputeAttribs{(g_gd3.n + 63) / 64, 1, 1});
        StateTransitionDesc tr[2] = {
            {g_gd3.args, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
            {g_gd3.count, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE}};
        (::xray::render::dg::state_foreign(), ctx)->TransitionResourceStates(2, tr);
        g_gd3.hzb_valid = true;
        static u32 s_dbg = 0;
        if (f.debug && (s_dbg++ % 60) == 0)
        {
            // net905: разбор Hi-Z - уровень пирамиды (~12x7), счётчики обеих областей и число кандидатов
            const Uint32 L = std::min<Uint32>(6, g_gd3.hzb_levels - 1);
            const TextureDesc& ld = g_gd3.hzb[L]->GetDesc();
            TextureDesc sd = ld;
            sd.Name = "dg gd3 hzb readback";
            sd.Usage = USAGE_STAGING;
            sd.BindFlags = BIND_NONE;
            sd.CPUAccessFlags = CPU_ACCESS_READ;
            RefCntAutoPtr<ITexture> st;
            dev->CreateTexture(sd, nullptr, &st);
            BufferDesc bd;
            bd.Name = "dg gd3 counts readback";
            bd.Size = Uint64(g_gd3.buckets) * 2 * 4 + 4;
            bd.Usage = USAGE_STAGING;
            bd.CPUAccessFlags = CPU_ACCESS_READ;
            RefCntAutoPtr<IBuffer> sb;
            dev->CreateBuffer(bd, nullptr, &sb);
            // зонд: константы прохода уровня 0 и глубина
            RefCntAutoPtr<IShader> pcs;
            RefCntAutoPtr<IPipelineState> ppso;
            RefCntAutoPtr<IShaderResourceBinding> psrb;
            RefCntAutoPtr<IBuffer> pbuf, pst;
            float probe[12]{};
            if (gd3_make(dev, kHzbSource, "cs_hzb_probe", pcs, ppso, psrb))
            {
                BufferDesc pd;
                pd.Name = "dg gd3 hzb probe";
                pd.Size = 48;
                pd.Usage = USAGE_DEFAULT;
                pd.BindFlags = BIND_UNORDERED_ACCESS;
                pd.Mode = BUFFER_MODE_RAW;
                dev->CreateBuffer(pd, nullptr, &pbuf);
                BufferDesc ps;
                ps.Name = "dg gd3 hzb probe readback";
                ps.Size = 48;
                ps.Usage = USAGE_STAGING;
                ps.CPUAccessFlags = CPU_ACCESS_READ;
                dev->CreateBuffer(ps, nullptr, &pst);
                if (pbuf && pst)
                {
                    void* p = nullptr;
                    ctx->MapBuffer(g_gd3.hzb_cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
                    if (p)
                    {
                        Uint32 c[8] = {g_gd3.hzb_w, g_gd3.hzb_h, 0, 0, 0, 0, 0, 0};
                        std::memcpy(c + 4, &proj33, 4);
                        std::memcpy(c + 5, &proj43, 4);
                        std::memcpy(p, c, sizeof(c));
                        ctx->UnmapBuffer(g_gd3.hzb_cb, MAP_WRITE);
                    }
                    if (IShaderResourceVariable* v = psrb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGHzb"))
                        v->Set(g_gd3.hzb_cb);
                    if (IShaderResourceVariable* v = psrb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_hsrc"))
                        v->Set(g_gd3.depth_srv);
                    if (IShaderResourceVariable* v = psrb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_probe"))
                        v->Set(pbuf->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
                    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(ppso);
                    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(psrb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    ctx->DispatchCompute(DispatchComputeAttribs{1, 1, 1});
                    ctx->CopyBuffer(pbuf, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, pst, 0, 48,
                        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                }
            }
            if (st && sb)
            {
                CopyTextureAttribs cp(g_gd3.hzb[L], RESOURCE_STATE_TRANSITION_MODE_TRANSITION, st,
                    RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                (::xray::render::dg::state_foreign(), ctx)->CopyTexture(cp);
                ctx->CopyBuffer(g_gd3.count, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, sb, 0,
                    Uint64(g_gd3.buckets) * 2 * 4, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                ctx->CopyBuffer(g_gd3.cand, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, sb,
                    Uint64(g_gd3.buckets) * 2 * 4, 4, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                ctx->WaitForIdle();
                if (pst)
                {
                    void* pp = nullptr;
                    ctx->MapBuffer(pst, MAP_READ, MAP_FLAG_NONE, pp);
                    if (pp)
                    {
                        std::memcpy(probe, pp, sizeof(probe));
                        ctx->UnmapBuffer(pst, MAP_READ);
                    }
                    Msg("~ gd3 hiz probe: cb hz %.0f x %.0f, pr %.6f %.6f | depth %.0fx%.0f: center d %.6f z %.2f, top d %.6f "
                        "z %.2f, bottom d %.6f z %.2f", probe[0], probe[1], probe[2], probe[3], probe[10], probe[11], probe[4],
                        probe[5], probe[6], probe[7], probe[8], probe[9]);
                }
                Uint32 r0 = 0, r1 = 0, cand = 0;
                void* bp = nullptr;
                ctx->MapBuffer(sb, MAP_READ, MAP_FLAG_NONE, bp);
                if (bp)
                {
                    const Uint32* u = static_cast<const Uint32*>(bp);
                    for (Uint32 b = 0; b < g_gd3.buckets; ++b)
                        r0 += u[b], r1 += u[g_gd3.buckets + b];
                    cand = u[g_gd3.buckets * 2];
                    ctx->UnmapBuffer(sb, MAP_READ);
                }
                Msg("~ gd3 hiz dbg: candidates %u, drawn pass1 %u, pass2 %u | proj33 %.6f proj43 %.6f znear %.3f | "
                    "view0 [%.3f %.3f %.3f %.2f] view2 [%.3f %.3f %.3f %.2f] | proj [%.3f %.3f %.4f %.4f] | level %u %ux%u",
                    cand, r0, r1, proj33, proj43, f.znear, f.view[0][0], f.view[0][1], f.view[0][2], f.view[0][3],
                    f.view[2][0], f.view[2][1], f.view[2][2], f.view[2][3], f.proj[0], f.proj[1], f.proj[2], f.proj[3], L,
                    ld.Width, ld.Height);
                MappedTextureSubresource m{};
                ctx->MapTextureSubresource(st, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, m);
                if (m.pData)
                {
                    for (Uint32 y = 0; y < ld.Height && y < 16; ++y)
                    {
                        string512 line{};
                        const float* row = reinterpret_cast<const float*>(static_cast<const char*>(m.pData) + y * m.Stride);
                        for (Uint32 x = 0; x < ld.Width && x < 24; ++x)
                        {
                            string16 one;
                            if (row[x] >= 1e5f)
                                xr_strcpy(one, "   S");
                            else
                                xr_sprintf(one, " %3.0f", row[x]);
                            xr_strcat(line, one);
                        }
                        Msg("~ gd3 hiz dbg row %2u:%s", y, line);
                    }
                    ctx->UnmapTextureSubresource(st, 0, 0);
                }
            }
        }
    }
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_gd3_hiz", frame_census::now_ns() - t0);
    return ok;
}

void gd3_invalidate_hiz() { g_gd3.hzb_valid = false; }

bool gd3_buffers(Diligent::IBuffer*& args, Diligent::IBuffer*& counts)
{
    args = g_gd3.ok && g_gd3.n ? g_gd3.args.RawPtr() : nullptr;
    counts = g_gd3.ok && g_gd3.n ? g_gd3.count.RawPtr() : nullptr;
    return args && counts;
}

void gd3_layout(unsigned& draws, unsigned& buckets)
{
    draws = g_gd3.draws;
    buckets = g_gd3.buckets;
}

void gd3_release()
{
    g_gd3 = Gd3State{};
    vg_stream_release(); // net1095
    g_vgs.dummy_loc.Release();
    g_vgs.dummy_req.Release();
}

// net1095 (VG5) ------------------------------------------------------------------------------------------------------
bool vg_stream_init(unsigned clusters, unsigned groups, unsigned pages, const unsigned* loc)
{
    vg_stream_release();
    IRenderDevice* dev = diligent_device();
    if (!dev || api_d3d11() || !clusters || !loc)
        return false;
    BufferDesc l;
    l.Name = "dg vg loc";
    l.Size = Uint64(clusters) * 16;
    l.Usage = USAGE_DEFAULT;
    l.BindFlags = BIND_SHADER_RESOURCE;
    l.Mode = BUFFER_MODE_STRUCTURED;
    l.ElementByteStride = 16;
    BufferData ld{loc, l.Size};
    dev->CreateBuffer(l, &ld, &g_vgs.loc);
    g_vgs.groups = groups;
    g_vgs.pages = pages;
    g_vgs.group_words = std::max((groups + 31) / 32, 1u);
    g_vgs.page_words = std::max((pages + 31) / 32, 1u);
    const Uint64 bytes = Uint64(g_vgs.group_words + g_vgs.page_words) * 4;
    BufferDesc r;
    r.Name = "dg vg req";
    r.Size = bytes;
    r.Usage = USAGE_DEFAULT;
    r.BindFlags = BIND_UNORDERED_ACCESS;
    r.Mode = BUFFER_MODE_RAW;
    dev->CreateBuffer(r, nullptr, &g_vgs.req);
    for (auto& rb : g_vgs.rb)
    {
        BufferDesc d;
        d.Name = "dg vg req readback";
        d.Size = bytes;
        d.Usage = USAGE_STAGING;
        d.CPUAccessFlags = CPU_ACCESS_READ;
        dev->CreateBuffer(d, nullptr, &rb);
        if (!rb)
        {
            vg_stream_release();
            return false;
        }
    }
    if (!g_vgs.loc || !g_vgs.req)
    {
        vg_stream_release();
        return false;
    }
    g_vgs.clusters = clusters;
    g_vgs.zeros.assign(g_vgs.group_words + g_vgs.page_words, 0u);
    g_vgs.cpu.assign(g_vgs.group_words + g_vgs.page_words, 0u);
    g_vgs.on = true;
    Msg("* dg: vg stream - %u clusters, %u groups, %u pages (request buffer %u B)", clusters, groups, pages, unsigned(bytes));
    return true;
}

void vg_stream_release()
{
    g_vgs.on = false;
    g_vgs.loc.Release();
    g_vgs.req.Release();
    for (auto& rb : g_vgs.rb)
        rb.Release();
    for (unsigned k = 0; k < kVgRing; ++k)
        g_vgs.tag[k] = g_vgs.age[k] = 0;
    g_vgs.clusters = g_vgs.groups = g_vgs.pages = g_vgs.group_words = g_vgs.page_words = 0;
}

bool vg_loc_update(unsigned first_cluster, unsigned count, const unsigned* loc4)
{
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !g_vgs.on || !count || first_cluster + count > g_vgs.clusters || !loc4)
        return false;
    (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(g_vgs.loc, Uint64(first_cluster) * 16, Uint64(count) * 16, loc4,
        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    return true;
}

bool vg_stream_poll(const unsigned*& words, unsigned& group_words, unsigned& page_words)
{
    words = nullptr;
    group_words = page_words = 0;
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !g_vgs.on)
        return false;
    int ready = -1;
    for (unsigned k = 0; k < kVgRing; ++k)
        if (g_vgs.tag[k] && g_vgs.age[k] >= kVgDelay && (ready < 0 || g_vgs.age[k] > g_vgs.age[ready]))
            ready = int(k);
    if (ready < 0)
        return false;
    void* p = nullptr;
    ctx->MapBuffer(g_vgs.rb[ready], MAP_READ, MAP_FLAG_NONE, p);
    g_vgs.tag[ready] = 0;
    if (!p)
        return false;
    std::memcpy(g_vgs.cpu.data(), p, g_vgs.cpu.size() * 4);
    ctx->UnmapBuffer(g_vgs.rb[ready], MAP_READ);
    words = g_vgs.cpu.data();
    group_words = g_vgs.group_words;
    page_words = g_vgs.page_words;
    return true;
}

bool vg_pool_update(Diligent::IBuffer* b, unsigned offset, unsigned size, const void* data)
{
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !b || !size || !data)
        return false;
    (::xray::render::dg::state_foreign(), ctx)->UpdateBuffer(b, offset, size, data, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    // net1096: пул - не поток слоя (тот возвращается в состояние чтения в submit_deferred): после записи сразу обратно в
    // чтение, иначе рисование в отложенных списках берёт буфер в COPY_DEST
    const Diligent::BIND_FLAGS f = b->GetDesc().BindFlags;
    const RESOURCE_STATE st = (f & BIND_INDEX_BUFFER) ? RESOURCE_STATE_INDEX_BUFFER : RESOURCE_STATE_VERTEX_BUFFER;
    StateTransitionDesc tr{b, RESOURCE_STATE_UNKNOWN, st, STATE_TRANSITION_FLAG_UPDATE_STATE};
    ctx->TransitionResourceStates(1, &tr);
    return true;
}

// net896 (GD4 шаг 1, gpu_driven_plan.md): тени солнца - отбор статики на GPU по каскадам. Экземпляр - видимый normal
// с непрозрачным элементом теней (без текстур); вариант геометрии 0 - быстрый путь (level.geomx) или полный, 1 - прокси
// level.b3 (каскады с r2_sun_proxy). Корзина - (проход теней, геометрия). На каскад - своя пирамида (до 8 плоскостей),
// отсев по SSA от камеры (как CalcSSA обхода, r2_sun_portals 0); аргументы и счётчики - область каскада
namespace
{
const char* const kGd4Source = R"(
cbuffer DGGd4
{
    float4 g_planes[32]; // 4 каскада x 8 плоскостей (внутрь)
    float4 g_cas[4];     // x - плоскостей, y - вариант геометрии, z - рисуется (1)
    float4 g_cam;        // xyz - камера, w - порог SSA (0 - без отсева)
    float4 g_lod;        // net901: x - GLOD start, y - GLOD end
    uint4  g_n;          // x - экземпляров, y - корзин, z - слотов на каскад, w - первая область (net908)
    float4 g_lodpx;      // net951: x - масштаб экрана, y - порог (px), 0 - выкл; net1088: z - порог ошибки кластера VG
    uint4  g_vgm;        // net1095 (VG5): x - слов запросов групп в g_vg_req (далее биты использованных страниц)
};
struct Gd4Row            // net951
{
    uint  count, first, bucket;
    int   basev;
    float err;
    uint3 pad;
};
struct Gd4Inst
{
    float4 sphere;
    uint2  bucket;   // вариант 0, 1 (0xffffffff - нет)
    uint2  sw_base;  // net901: строки LOD {индексов, первый индекс}
    uint2  sw_count;
    int2   basev;
    uint4  vg;       // net1088 (VG4): x - индекс кластера DAG + 1
};
StructuredBuffer<float4>  g_dag;     // net1088: как у GD3, по 3 float4 на кластер
#ifdef DG_VG
StructuredBuffer<uint4>   g_vg_loc;  // net1095 (VG5): как у GD3
RWByteAddressBuffer       g_vg_req;  // net1095: тени только отмечают страницы использованными (запросы - от G-буфера)
#endif
StructuredBuffer<Gd4Inst> g_inst;
StructuredBuffer<Gd4Row>  g_sw;
StructuredBuffer<uint>    g_base;
RWByteAddressBuffer       g_args;
RWByteAddressBuffer       g_count;
[numthreads(64, 1, 1)]
void cs_gd4_cull(uint3 id : SV_DispatchThreadID)
{
    const uint q = id.y;        // net908: вид в константах
    const uint c = g_n.w + q;   // область в аргументах и счётчиках
    if (id.x >= g_n.x || q >= 4u || g_cas[q].z < 0.5)
        return;
    const Gd4Inst I = g_inst[id.x];
    uint4 vgl = uint4(0u, 0u, 0u, 0u);
#ifdef DG_VG
    if (I.vg.x != 0u) // net1088 (VG4) / net1095 (VG5): кластер запечённой статики - то же правило, что в G-буфере
    {
        const uint di = I.vg.x - 1u;
        vgl = g_vg_loc[di];
        if ((vgl.z & 1u) == 0u)
            return;
        const float4 da = g_dag[di * 3u];
        const float4 db = g_dag[di * 3u + 1u];
        const float4 dc = g_dag[di * 3u + 2u];
        const float d0 = max(length(da.xyz - g_cam.xyz) - da.w, 0.1);
        const float d1 = max(length(db.xyz - g_cam.xyz) - dc.x, 0.1);
        if (!(dc.y * g_lodpx.x > g_lodpx.z * d1))
            return;
        if (!(db.w * g_lodpx.x <= g_lodpx.z * d0) && (vgl.z & 2u) != 0u)
            return;
    }
#endif
    const uint np = min(uint(g_cas[q].x), 8u);
    for (uint k = 0; k < np; ++k)
    {
        const float4 p = g_planes[q * 8u + k];
        if (dot(p.xyz, I.sphere.xyz) + p.w < -I.sphere.w)
            return;
    }
    const float3 d = I.sphere.xyz - g_cam.xyz;
    const float ssa = I.sphere.w / (dot(d, d) + 1e-5);
    if (I.vg.x == 0u && g_cam.w > 0.0 && ssa <= g_cam.w)
        return;
    const uint v = (g_cas[q].y > 0.5 && I.vg.x == 0u) ? 1u : 0u;
    uint b = I.bucket[v];
    if (b == 0xffffffffu || I.sw_count[v] == 0u)
        return;
    uint lvl = 0u;
    if (I.sw_count[v] > 1u)
    {
        if (g_sw[I.sw_base[v]].err < 0.0) // net901: progressive - уровень как calcLOD + FProgressive::Render
        {
            const float lod = sqrt(saturate((ssa - g_lod.y) / (g_lod.x - g_lod.y)));
            lvl = min(uint(floor((1.0 - lod) * float(I.sw_count[v] - 1u) + 0.5)), I.sw_count[v] - 1u);
        }
        else if (g_lodpx.y > 0.0) // net951 (FP5.3): LOD статики - грубейшее окно с ошибкой на экране камеры меньше порога
        {
            const float dn = max(sqrt(dot(d, d)) - I.sphere.w, 0.1);
            for (uint l = I.sw_count[v] - 1u; l > 0u; --l)
                if (g_sw[I.sw_base[v] + l].err * g_lodpx.x < g_lodpx.y * dn)
                {
                    lvl = l;
                    break;
                }
        }
    }
    const Gd4Row sw = g_sw[I.sw_base[v] + lvl];
    if (sw.count == 0u)
        return;
    if (sw.bucket != 0xffffffffu) // net951: окно LOD - своя геометрия (вершины level.geom + пул LOD)
        b = sw.bucket;
    uint slot;
    g_count.InterlockedAdd((c * g_n.y + b) * 4u, 1u, slot);
    const uint o = (c * g_n.z + g_base[b] + slot) * 20u;
#ifdef DG_VG
    if (I.vg.x != 0u)
    {
        const uint page = vgl.z >> 2u; // net1095: страница использована (вытеснение по давности)
        const uint a = (g_vgm.x + (page >> 5u)) * 4u;
        const uint bit = 1u << (page & 31u);
        if ((g_vg_req.Load(a) & bit) == 0u)
        {
            uint ov;
            g_vg_req.InterlockedOr(a, bit, ov);
        }
        g_args.Store4(o, uint4(sw.count, 1u, vgl.x, vgl.y));
    }
    else
#endif
        g_args.Store4(o, uint4(sw.count, 1u, sw.first, asuint(sw.basev)));
    g_args.Store(o + 16u, 0u);
}
)";

struct Gd4State
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs;
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IBuffer> cb, inst, sw, base, args, count, dag; // net1088: dag
    unsigned n{}, buckets{}, draws{};
    std::vector<Uint32> zeros;
};
Gd4State g_gd4;

bool gd4_create(IRenderDevice* dev)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    const std::string gd4_src = vg_defs() + kGd4Source; // net1097
    ci.Source = gd4_src.c_str();
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.Name = "cs_gd4_cull";
    ci.EntryPoint = "cs_gd4_cull";
    RefCntAutoPtr<IDataBlob> log;
    dg_create_shader(dev, ci, &g_gd4.cs, &log);
    if (!g_gd4.cs)
    {
        Msg("! dg: shader 'cs_gd4_cull' failed: %s",
            log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg gd4 sun cull";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    pci.pCS = g_gd4.cs;
    dev->CreateComputePipelineState(pci, &g_gd4.pso);
    if (!g_gd4.pso)
        return false;
    g_gd4.pso->CreateShaderResourceBinding(&g_gd4.srb, true);
    BufferDesc bd;
    bd.Name = "dg gd4 constants";
    bd.Size = sizeof(float) * 4 * (32 + 4 + 1 + 1 + 1 + 1 + 1); // net901: + g_lod; net951: + g_lodpx; net1095: + g_vgm
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_gd4.cb);
    if (!g_gd4.srb || !g_gd4.cb)
        return false;
    if (IShaderResourceVariable* v = g_gd4.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGGd4"))
        v->Set(g_gd4.cb);
    return true;
}
} // namespace

// net1101 (GI G2d/G3): отладочный вид SDF - полноэкранный проход, лучи по каскадам, результат смешением поверх кадра
bool gi_view(const GiViewInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    GiViewResources res;
    if (!dev || !ctx || !reg || !gi_view_resources(res))
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    if (!color || !position)
        return false;
    if (!gi_view_create(dev, color->GetDesc().Format))
        return false;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    GpuScope gpu_scope_(ctx, "pass_gi_view");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_giv.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        float c[4 * 11]{};
        const TextureDesc& pd = position->GetDesc();
        std::memcpy(c, in.proj, 16);
        c[4] = float(pd.Width);
        c[5] = float(pd.Height);
        c[6] = 1.f / float(pd.Width);
        c[7] = 1.f / float(pd.Height);
        std::memcpy(c + 8, in.right, 12);
        std::memcpy(c + 12, in.up, 12);
        std::memcpy(c + 16, in.fwd, 12);
        std::memcpy(c + 20, in.cam, 12);
        for (unsigned k = 0; k < 4; ++k)
        {
            const unsigned kk = std::min(k, res.cascades - 1);
            std::memcpy(c + 24 + k * 4, res.corner[kk], 12);
            c[24 + k * 4 + 3] = res.voxel[kk];
        }
        c[40] = float(res.cascades);
        c[41] = float(in.mode);
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_giv.cb, MAP_WRITE);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_giv.pso);
    const auto bind = [](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = g_giv.srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    };
    bind("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_atlas", res.atlas->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (res.radiance)
        bind("g_rad", res.radiance->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (res.albedo)
        bind("g_alb", res.albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    const char* maps[4] = {"g_map0", "g_map1", "g_map2", "g_map3"};
    for (unsigned k = 0; k < 4; ++k)
        bind(maps[k], res.map[std::min(k, res.cascades - 1)]->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_giv.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    invalidate_state(ctx);
    return true;
}

// net1106 (GI G5): прибавка диффузного света зондов к кадру
bool gi_apply(const GiApplyInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    GiProbeResources pr;
    if (!dev || !ctx || !reg || !gi_probe_resources(pr))
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* normal = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* albedo = in.albedo ? reg->find(in.albedo) : nullptr;
    if (!color || !position || !normal || !albedo || !gi_apply_create(dev, color->GetDesc().Format))
        return false;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    GpuScope gpu_scope_(ctx, "pass_gi_apply");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_gia.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        float c[4 * 5]{};
        const TextureDesc& pd = position->GetDesc();
        c[0] = float(pd.Width);
        c[1] = float(pd.Height);
        c[2] = 1.f / float(pd.Width);
        c[3] = 1.f / float(pd.Height);
        std::memcpy(c + 4, in.right, 12);
        std::memcpy(c + 8, in.up, 12);
        std::memcpy(c + 12, in.fwd, 12);
        c[16] = in.scale;
        c[17] = float(in.mode);
        c[18] = float(pr.w);
        c[19] = float(pr.h);
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_gia.cb, MAP_WRITE);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gia.pso);
    const auto bind = [](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = g_gia.srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    };
    bind("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_pe", pr.irradiance->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_pg", pr.geometry->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gia.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    invalidate_state(ctx);
    return true;
}

// net1107 (GI G6): отражения по SDF - луч от поверхности по зеркальному (GGX) направлению, в попадании излучение кэша
constexpr char kGiSpecHead[] = R"(
cbuffer DGGiSpec
{
    float4 g_corner[4];  // xyz - угол куба каскада, w - воксель
    float4 g_p;          // x - каскадов
    float4 g_screen;     // ширина, высота, 1/ширина, 1/высота
    float4 g_proj;       // _11, _22, _31, _32
    float4 g_right;
    float4 g_up;
    float4 g_fwd;
    float4 g_cam;
    float4 g_s;          // x - сила, y - шероховатость при блеске 0, z - при блеске 1, w - множитель блеска
    float4 g_t;          // x - металл, y - предел шероховатости, z - кадр, w - режим
};
Texture2D g_pos;
Texture2D g_nrm;
Texture2D g_alb;
struct VSOut
{
    float4 pos : SV_Position;
};
VSOut vs_main(uint id : SV_VertexID)
{
    float2 t = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
)";

constexpr char kGiSpecTail[] = R"(
float3 oct_decode(float2 e)
{
    float2 f = e * 2.0 - 1.0;
    float3 n = float3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.x += n.x >= 0.0 ? -t : t;
    n.y += n.y >= 0.0 ? -t : t;
    return normalize(n);
}
float4 ps_gi_spec(VSOut i) : SV_Target
{
    int2 p = int2(i.pos.xy);
    float z = g_pos.Load(int3(p, 0)).x;
    if (z < 0.3 || z > 150.0)
        return float4(0, 0, 0, 0);
    float4 alb = g_alb.Load(int3(p, 0));
    float rough = clamp(lerp(g_s.y, g_s.z, saturate(alb.w * g_s.w)), 0.04, 1.0);
    if (rough > g_t.y)
        return float4(0, 0, 0, 0);
    float4 nw = g_nrm.Load(int3(p, 0));
    float3 N = oct_decode(nw.xy);
    uint packed = uint(nw.w * 65535.0 + 0.5);
    float mtl = float((packed >> 8) & 31u) / 31.0 * 1.333333;
    float metal = saturate(1.0 - abs(mtl * 4.0 - 0.5 - 3.0)) * g_t.x;
    float2 nd = float2((float(p.x) + 0.5) * g_screen.z * 2.0 - 1.0, 1.0 - (float(p.y) + 0.5) * g_screen.w * 2.0);
    float3 P = float3((nd.x - g_proj.z) / g_proj.x, (nd.y - g_proj.w) / g_proj.y, 1.0) * z;
    float3 V = normalize(P);
    float3 R = reflect(V, N);
    if (rough > 0.08)
    {
        // выборка GGX вокруг нормали (своя на пиксель и кадр), TAA сводит кадры в размытое отражение
        float x1 = frac(52.9829189 * frac(dot(float2(p) + 3.1 + 7.13 * g_t.z, float2(0.06711056, 0.00583715))));
        float x2 = frac(52.9829189 * frac(dot(float2(p) + 11.7 + 3.71 * g_t.z, float2(0.00583715, 0.06711056)))) * 0.7;
        float al = rough * rough;
        float cos_t = sqrt((1.0 - x2) / (1.0 + (al * al - 1.0) * x2));
        float sin_t = sqrt(max(1.0 - cos_t * cos_t, 0.0));
        float phi = 6.2831853 * x1;
        float3 up = abs(N.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0);
        float3 T = normalize(cross(up, N));
        float3 B = cross(N, T);
        float3 H = normalize(T * (sin_t * cos(phi)) + B * (sin_t * sin(phi)) + N * cos_t);
        float3 Rg = reflect(V, H);
        if (dot(Rg, N) > 0.05)
            R = Rg;
    }
    float3 Nw = normalize(g_right.xyz * N.x + g_up.xyz * N.y + g_fwd.xyz * N.z);
    float3 Rw = normalize(g_right.xyz * R.x + g_up.xyz * R.y + g_fwd.xyz * R.z);
    float3 Pw = g_cam.xyz + g_right.xyz * P.x + g_up.xyz * P.y + g_fwd.xyz * P.z;
    float3 o = Pw + Nw * (g_corner[0].w * 1.1);
    float t = gi_cast(o, Rw, 80.0);
    if (t < 0.0)
        return float4(0, 0, 0, 0);
    float4 r = rad_at(o + Rw * t);
    if (r.a < 0.5)
        return float4(0, 0, 0, 0);
    float nv = saturate(dot(N, -V));
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), alb.rgb, metal);
    float3 F = F0 + (1.0 - F0) * pow(1.0 - nv, 5.0);
    float fade = 1.0 - smoothstep(0.5 * g_t.y, g_t.y, rough);
    float3 c = r.rgb * F * fade * g_s.x;
    return int(g_t.w) == 2 ? float4(c, 1.0) : float4(c, 0.0);
}
)";


bool gi_spec_create(IRenderDevice* dev, TEXTURE_FORMAT format)
{
    if (!g_gis.tried)
    {
        g_gis.tried = true;
        ShaderCreateInfo ci;
        ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        const std::string src = std::string(kGiSpecHead) + ::xray::render::dg::gi_sdf_hlsl() + kGiSpecTail;
        ci.Source = src.c_str();
        ci.Desc.UseCombinedTextureSamplers = true;
        const auto make = [&](SHADER_TYPE type, const char* entry, RefCntAutoPtr<IShader>& out) {
            ci.Desc.ShaderType = type;
            ci.Desc.Name = entry;
            ci.EntryPoint = entry;
            RefCntAutoPtr<IDataBlob> log;
            dg_create_shader(dev, ci, &out, &log);
            if (!out)
                Msg("! dg: shader '%s' failed: %s", entry, log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return out != nullptr;
        };
        BufferDesc bd;
        bd.Name = "dg gi spec constants";
        bd.Size = sizeof(float) * 4 * 13;
        bd.Usage = USAGE_DYNAMIC;
        bd.BindFlags = BIND_UNIFORM_BUFFER;
        bd.CPUAccessFlags = CPU_ACCESS_WRITE;
        dev->CreateBuffer(bd, nullptr, &g_gis.cb);
        g_gis.ok = g_gis.cb && make(SHADER_TYPE_VERTEX, "vs_main", g_gis.vs) && make(SHADER_TYPE_PIXEL, "ps_gi_spec", g_gis.ps);
        Msg("%s dg: pass gi spec %s", g_gis.ok ? "*" : "!", g_gis.ok ? "ready" : "failed");
    }
    if (!g_gis.ok)
        return false;
    if (g_gis.pso && g_gis.format == format)
        return true;
    g_gis.pso.Release();
    g_gis.srb.Release();
    GraphicsPipelineStateCreateInfo pci;
    pci.PSODesc.Name = "dg gi spec";
    pci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pci.GraphicsPipeline.NumRenderTargets = 1;
    pci.GraphicsPipeline.RTVFormats[0] = format;
    pci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    auto& bl = pci.GraphicsPipeline.BlendDesc.RenderTargets[0];
    bl.BlendEnable = True; // прибавка (a = 0) или замена (a = 1)
    bl.SrcBlend = BLEND_FACTOR_ONE;
    bl.DestBlend = BLEND_FACTOR_INV_SRC_ALPHA;
    bl.BlendOp = BLEND_OPERATION_ADD;
    bl.SrcBlendAlpha = BLEND_FACTOR_ZERO;
    bl.DestBlendAlpha = BLEND_FACTOR_ONE;
    bl.BlendOpAlpha = BLEND_OPERATION_ADD;
    pci.pVS = g_gis.vs;
    pci.pPS = g_gis.ps;
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
    dev->CreateGraphicsPipelineState(pci, &g_gis.pso);
    if (!g_gis.pso)
        return false;
    g_gis.pso->CreateShaderResourceBinding(&g_gis.srb, true);
    if (!g_gis.srb)
        return false;
    if (IShaderResourceVariable* v = g_gis.srb->GetVariableByName(SHADER_TYPE_PIXEL, "DGGiSpec"))
        v->Set(g_gis.cb);
    g_gis.format = format;
    return true;
}

bool gi_spec(const GiSpecInputs& in)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    TextureRegistry* reg = texture_registry();
    GiViewResources res;
    if (!dev || !ctx || !reg || !gi_view_resources(res) || !res.radiance)
        return false;
    ITexture* color = in.color ? reg->find(in.color) : nullptr;
    ITexture* position = in.position ? reg->find(in.position) : nullptr;
    ITexture* normal = in.normal ? reg->find(in.normal) : nullptr;
    ITexture* albedo = in.albedo ? reg->find(in.albedo) : nullptr;
    if (!color || !position || !normal || !albedo || !gi_spec_create(dev, color->GetDesc().Format))
        return false;
    ITextureView* rtv = color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
    if (!rtv)
        return false;
    GpuScope gpu_scope_(ctx, "pass_gi_spec");
    invalidate_state(ctx);
    const NativeRasterGuard raster(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_gis.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        float c[4 * 13]{};
        for (unsigned k = 0; k < 4; ++k)
        {
            const unsigned kk = std::min(k, res.cascades - 1);
            std::memcpy(c + k * 4, res.corner[kk], 12);
            c[k * 4 + 3] = res.voxel[kk];
        }
        c[16] = float(res.cascades);
        const TextureDesc& pd = position->GetDesc();
        c[20] = float(pd.Width);
        c[21] = float(pd.Height);
        c[22] = 1.f / float(pd.Width);
        c[23] = 1.f / float(pd.Height);
        std::memcpy(c + 24, in.proj, 16);
        std::memcpy(c + 28, in.right, 12);
        std::memcpy(c + 32, in.up, 12);
        std::memcpy(c + 36, in.fwd, 12);
        std::memcpy(c + 40, in.cam, 12);
        c[44] = in.strength;
        c[45] = in.rough0;
        c[46] = in.rough1;
        c[47] = in.gloss;
        c[48] = in.metal;
        c[49] = in.max_rough;
        c[50] = float(in.frame & 0xFFFF);
        c[51] = float(in.mode);
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_gis.cb, MAP_WRITE);
    }
    (::xray::render::dg::state_foreign(), ctx)->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetViewports(1, nullptr, 0, 0);
    (::xray::render::dg::state_foreign(), ctx)->SetPipelineState(g_gis.pso);
    const auto bind = [](const char* name, IDeviceObject* object) {
        if (IShaderResourceVariable* v = g_gis.srb->GetVariableByName(SHADER_TYPE_PIXEL, name))
            v->Set(object, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    };
    bind("g_pos", position->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_nrm", normal->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_alb", albedo->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_atlas", res.atlas->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    bind("g_rad", res.radiance->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    const char* maps[4] = {"g_map0", "g_map1", "g_map2", "g_map3"};
    for (unsigned k = 0; k < 4; ++k)
        bind(maps[k], res.map[std::min(k, res.cascades - 1)]->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    (::xray::render::dg::state_foreign(), ctx)->CommitShaderResources(g_gis.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs da;
    da.NumVertices = 3;
    ctx->Draw(da);
    invalidate_state(ctx);
    return true;
}

// net1105 (GI G4): освещение кэша излучения - текстуры движка в Diligent, остальное в dg_gi.cpp
bool gi_light(const GiLightInputs& in)
{
    TextureRegistry* reg = texture_registry();
    ITexture* position = reg && in.position ? reg->find(in.position) : nullptr;
    ITexture* albedo = reg && in.albedo ? reg->find(in.albedo) : nullptr;
    ITexture* normal = reg && in.normal ? reg->find(in.normal) : nullptr;
    if (!position || !albedo)
        return false;
    GiLightParams lp = in.params;
    lp.width = position->GetDesc().Width;
    lp.height = position->GetDesc().Height;
    GpuScope gpu_scope_(diligent_context(), "pass_gi_light");
    return gi_light_run(position, normal, albedo, lp);
}

// net1099 (GI G2): compute-шейдер из исходника тем же путём, что проходы DG (DXC при возможности, кэш байткода); для dg_gi.cpp
bool pass_create_cs(Diligent::IRenderDevice* dev, const char* name, const char* entry, const char* source, Diligent::IShader** out)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = source;
    ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.Name = name;
    ci.EntryPoint = entry;
    RefCntAutoPtr<IDataBlob> log;
    RefCntAutoPtr<IShader> cs;
    dg_create_shader(dev, ci, &cs, &log);
    if (!cs)
    {
        Msg("! dg: shader '%s' failed: %s", name, log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    *out = cs.Detach();
    return true;
}

// mm19 (LW12b): шейдер с лучами (RayQuery - модель 6.5) из исходника; для dg_library_rt.cpp
bool pass_create_ray_shader(Diligent::IRenderDevice* dev, unsigned stage, const char* name, const char* entry, const char* source, Diligent::IShader** out)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Source = source;
    ci.Desc.ShaderType = static_cast<SHADER_TYPE>(stage);
    ci.Desc.UseCombinedTextureSamplers = false;
    ci.Desc.Name = name;
    ci.EntryPoint = entry;
    ci.ShaderCompiler = SHADER_COMPILER_DXC;
    ci.HLSLVersion = {6, 5};
    RefCntAutoPtr<IDataBlob> log;
    RefCntAutoPtr<IShader> shader;
    dg_create_shader(dev, ci, &shader, &log);
    if (!shader)
    {
        Msg("! dg: ray shader '%s' failed: %s", name, log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
        return false;
    }
    *out = shader.Detach();
    return true;
}

bool pass_gbuffer2()
{
    return s_gbuffer2;
}

bool gd4_upload(const Gd4Instance* inst, unsigned n, const unsigned* sw, unsigned sw_rows, const unsigned* bucket_base,
    unsigned buckets, unsigned draws, const float* dag, unsigned dag_count)
{
    IRenderDevice* dev = diligent_device();
    if (!dev || api_d3d11() || !inst || !n || !sw || !sw_rows || !bucket_base || !buckets || !draws)
        return false;
    if (!g_gd4.tried)
    {
        g_gd4.tried = true;
        g_gd4.ok = gd4_create(dev);
        Msg("%s dg: pass gd4 sun cull %s", g_gd4.ok ? "*" : "!", g_gd4.ok ? "ready" : "failed");
    }
    if (!g_gd4.ok)
        return false;
    g_gd4.inst.Release();
    g_gd4.sw.Release();
    g_gd4.base.Release();
    g_gd4.args.Release();
    g_gd4.count.Release();
    g_gd4.dag.Release();
    g_gd4.n = 0;
    {
        static const float kNoDag[12]{}; // net1088 (VG4): без кластеров - один пустой (привязка нужна всегда)
        BufferDesc dd;
        dd.Name = "dg gd4 vg dag";
        dd.Size = Uint64(dag && dag_count ? dag_count : 1u) * 48;
        dd.Usage = USAGE_IMMUTABLE;
        dd.BindFlags = BIND_SHADER_RESOURCE;
        dd.Mode = BUFFER_MODE_STRUCTURED;
        dd.ElementByteStride = 16;
        BufferData ddata{dag && dag_count ? dag : kNoDag, dd.Size};
        dev->CreateBuffer(dd, &ddata, &g_gd4.dag);
    }
    BufferDesc d;
    d.Name = "dg gd4 instances";
    d.Size = Uint64(n) * sizeof(Gd4Instance);
    d.Usage = USAGE_IMMUTABLE;
    d.BindFlags = BIND_SHADER_RESOURCE;
    d.Mode = BUFFER_MODE_STRUCTURED;
    d.ElementByteStride = sizeof(Gd4Instance);
    BufferData data{inst, d.Size};
    dev->CreateBuffer(d, &data, &g_gd4.inst);
    {
        BufferDesc w; // net901: таблица LOD
        w.Name = "dg gd4 lod table";
        w.Size = Uint64(sw_rows) * 32; // net951: строка - 8 u32
        w.Usage = USAGE_IMMUTABLE;
        w.BindFlags = BIND_SHADER_RESOURCE;
        w.Mode = BUFFER_MODE_STRUCTURED;
        w.ElementByteStride = 32;
        BufferData wdata{sw, w.Size};
        dev->CreateBuffer(w, &wdata, &g_gd4.sw);
    }
    BufferDesc b;
    b.Name = "dg gd4 bucket base";
    b.Size = Uint64(buckets) * 4;
    b.Usage = USAGE_IMMUTABLE;
    b.BindFlags = BIND_SHADER_RESOURCE;
    b.Mode = BUFFER_MODE_STRUCTURED;
    b.ElementByteStride = 4;
    BufferData bdata{bucket_base, b.Size};
    dev->CreateBuffer(b, &bdata, &g_gd4.base);
    BufferDesc a;
    a.Name = "dg gd4 args";
    a.Size = Uint64(draws) * kGd4Regions * 20;
    a.Usage = USAGE_DEFAULT;
    a.BindFlags = BIND_UNORDERED_ACCESS | BIND_INDIRECT_DRAW_ARGS;
    a.Mode = BUFFER_MODE_RAW;
    dev->CreateBuffer(a, nullptr, &g_gd4.args);
    BufferDesc c;
    c.Name = "dg gd4 counts";
    c.Size = Uint64(buckets) * kGd4Regions * 4;
    c.Usage = USAGE_DEFAULT;
    c.BindFlags = BIND_UNORDERED_ACCESS | BIND_INDIRECT_DRAW_ARGS;
    c.Mode = BUFFER_MODE_RAW;
    dev->CreateBuffer(c, nullptr, &g_gd4.count);
    if (!g_gd4.inst || !g_gd4.sw || !g_gd4.base || !g_gd4.dag || !g_gd4.args || !g_gd4.count)
    {
        Msg("! dg: gd4 buffers not created (%u instances, %u buckets, %u draws)", n, buckets, draws);
        return false;
    }
    g_gd4.n = n;
    g_gd4.buckets = buckets;
    g_gd4.draws = draws;
    g_gd4.zeros.assign(size_t(buckets) * kGd4Regions, 0u);
    const auto set = [](const char* name, IDeviceObject* o) {
        if (IShaderResourceVariable* v = g_gd4.srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            v->Set(o, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    };
    set("g_inst", g_gd4.inst->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    set("g_dag", g_gd4.dag->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    if (g_vgs.on)
        vg_bind(g_gd4.srb); // net1095
    set("g_sw", g_gd4.sw->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    set("g_base", g_gd4.base->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
    set("g_args", g_gd4.args->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    set("g_count", g_gd4.count->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    Msg("* dg: gd4 - %u instances, %u buckets, %u draw slots per cascade", n, buckets, draws);
    return true;
}

bool gd4_cull(const Gd4Frame& f, unsigned first, unsigned count)
{
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !g_gd4.ok || !g_gd4.n || first >= kGd4Regions || !count)
        return false;
    count = std::min(std::min(count, kGd4Regions - first), kGd4Cascades);
    const bool light = first >= kGd4Light;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, light ? "pass_gd4_cull_light" : "pass_gd4_cull");
    invalidate_state(ctx);
    {
        void* p = nullptr;
        ctx->MapBuffer(g_gd4.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
        if (!p)
            return false;
        float c[4 * 41]{};
        c[160] = std::bit_cast<float>(vg_group_words()); // net1095: g_vgm.x
        c[156] = f.lod_scale; // net951
        c[157] = f.lod_px;
        c[158] = f.vg_px; // net1088 (VG4)
        std::memcpy(c, f.planes, sizeof(f.planes));
        for (unsigned k = 0; k < kGd4Cascades; ++k)
        {
            c[128 + k * 4 + 0] = float(f.plane_count[k]);
            c[128 + k * 4 + 1] = f.proxy[k] ? 1.f : 0.f;
            c[128 + k * 4 + 2] = f.active[k] ? 1.f : 0.f;
        }
        c[144] = f.cam[0];
        c[145] = f.cam[1];
        c[146] = f.cam[2];
        c[147] = f.ssa_discard;
        c[148] = f.glod_start; // net901
        c[149] = f.glod_end;
        const Uint32 n[4] = {g_gd4.n, g_gd4.buckets, g_gd4.draws, first};
        std::memcpy(c + 152, n, sizeof(n));
        std::memcpy(p, c, sizeof(c));
        ctx->UnmapBuffer(g_gd4.cb, MAP_WRITE);
    }
    ctx->UpdateBuffer(g_gd4.count, Uint64(first) * g_gd4.buckets * 4, Uint64(count) * g_gd4.buckets * 4,
        g_gd4.zeros.data(), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetPipelineState(g_gd4.pso);
    ctx->CommitShaderResources(g_gd4.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(g_gd4.n + 63) / 64, count, 1});
    StateTransitionDesc tr[2] = {
        {g_gd4.args, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g_gd4.count, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE}};
    ctx->TransitionResourceStates(2, tr);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", light ? "pass_gd4_cull_light" : "pass_gd4_cull", frame_census::now_ns() - t0);
    return true;
}

bool gd4_buffers(Diligent::IBuffer*& args, Diligent::IBuffer*& counts, unsigned& draws, unsigned& buckets)
{
    const bool ok = g_gd4.ok && g_gd4.n;
    args = ok ? g_gd4.args.RawPtr() : nullptr;
    counts = ok ? g_gd4.count.RawPtr() : nullptr;
    draws = g_gd4.draws;
    buckets = g_gd4.buckets;
    return ok;
}

void gd4_release()
{
    g_gd4 = Gd4State{};
}

// net899 (GD5 шаг 1, gpu_driven_plan.md): деревья - отбор на GPU. Вид 0 - G-буфер (пирамида камеры, HQ/LQ по
// r_dtex_range, отсев по SSA), виды 1..4 - каскады солнца (пирамида каскада, элемент теней). LOD progressive-дерева -
// как calcLOD + FTreeVisual_PM::draw_range: уровень = floor((1 - lod) * (n - 1) + 0.5), строка g_sw. Аргумент вызова:
// StartInstanceLocation = номер дерева (вершинный шейдер берёт g_tree[номер]). Области видов в аргументах и
// счётчиках идут подряд
namespace
{
const char* const kGd5Source = R"(
cbuffer DGGd5
{
    float4 g_planes[48]; // 6 видов x 8 плоскостей (внутрь); net908: вид 5 - тень источника
    float4 g_view[6];    // x - плоскостей, y - рисуется (1)
    float4 g_cam;        // xyz - камера, w - порог SSA вида 0
    float4 g_lod;        // x - GLOD start, y - GLOD end, z - dtex_range, w - порог SSA теней
    uint4  g_n;          // x - экземпляров, y - корзин, z - слотов на область, w - первый вид
    float4 g_v0;         // net906 (Hi-Z): вид (мир -> вид) строками
    float4 g_v1;
    float4 g_v2;
    float4 g_p;          // проекция: _11, _22, _31, _32
    float4 g_hz;         // x, y - размер уровня 0 пирамиды, z - ближняя граница, w - уровней
    float4 g_hiz;        // x - отсев вида 0 по пирамиде (1)
    float4 g_fp4;        // net942: x - порог SSA импостора (r_ssaLOD_A), y - вкл (1); net944: z - групп (область списка)
};
struct Gd5Inst
{
    float4 sphere;
    uint3  bucket;   // HQ, LQ, тень (0xffffffff - нет)
    uint   sw_base;
    uint   sw_count;
    int    basev;
    uint2  pad;      // net942: x - группа импостора + 1 (0 - нет)
};
struct Fp4Grp
{
    float4 sphere;
    float4 m0;       // w - порода
    float4 m1;       // w - lod_factor
    float4 m2;       // w - главный экземпляр
    float4 extra;
};
StructuredBuffer<Gd5Inst> g_inst;
StructuredBuffer<Fp4Grp>  g_grp;       // net942
RWStructuredBuffer<uint>  g_fp4_list;  // net942: группы импосторов этого кадра
RWByteAddressBuffer       g_fp4_args;  // net942: DrawIndexedIndirect (6, число, 0, 0, 0)
StructuredBuffer<uint2>   g_sw;    // число индексов, первый индекс
StructuredBuffer<uint>    g_base;
RWByteAddressBuffer       g_args;
RWByteAddressBuffer       g_count;
RWByteAddressBuffer       g_cand;  // net906: [0] - число, далее номера деревьев
Texture2D<float> g_hz0;
Texture2D<float> g_hz1;
Texture2D<float> g_hz2;
Texture2D<float> g_hz3;
Texture2D<float> g_hz4;
Texture2D<float> g_hz5;
Texture2D<float> g_hz6;
Texture2D<float> g_hz7;
Texture2D<float> g_hz8;
Texture2D<float> g_hz9;
Texture2D<float> g_hz10;
Texture2D<float> g_hz11;
float hz_load(uint L, int2 q)
{
    switch (L)
    {
    case 0: return g_hz0.Load(int3(q, 0));
    case 1: return g_hz1.Load(int3(q, 0));
    case 2: return g_hz2.Load(int3(q, 0));
    case 3: return g_hz3.Load(int3(q, 0));
    case 4: return g_hz4.Load(int3(q, 0));
    case 5: return g_hz5.Load(int3(q, 0));
    case 6: return g_hz6.Load(int3(q, 0));
    case 7: return g_hz7.Load(int3(q, 0));
    case 8: return g_hz8.Load(int3(q, 0));
    case 9: return g_hz9.Load(int3(q, 0));
    case 10: return g_hz10.Load(int3(q, 0));
    default: return g_hz11.Load(int3(q, 0));
    }
}
// как у GD3 (cs_gd3_cull): шар закрыт, если его ближняя z дальше дальней z пирамиды в его прямоугольнике
bool occluded(float4 s)
{
    const float4 p = float4(s.xyz, 1.0);
    const float3 c = float3(dot(g_v0, p), dot(g_v1, p), dot(g_v2, p));
    const float zn = c.z - s.w;
    if (zn <= g_hz.z)
        return false;
    const float zf = c.z + s.w;
    const float x0 = (c.x - s.w) * g_p.x / ((c.x - s.w) < 0.0 ? zn : zf) + g_p.z;
    const float x1 = (c.x + s.w) * g_p.x / ((c.x + s.w) > 0.0 ? zn : zf) + g_p.z;
    const float y0 = (c.y - s.w) * g_p.y / ((c.y - s.w) < 0.0 ? zn : zf) + g_p.w;
    const float y1 = (c.y + s.w) * g_p.y / ((c.y + s.w) > 0.0 ? zn : zf) + g_p.w;
    const float u0 = x0 * 0.5 + 0.5, u1 = x1 * 0.5 + 0.5;
    const float v0 = 0.5 - y1 * 0.5, v1 = 0.5 - y0 * 0.5;
    if (u0 < 0.0 || v0 < 0.0 || u1 > 1.0 || v1 > 1.0)
        return false;
    const float w = (u1 - u0) * g_hz.x, h = (v1 - v0) * g_hz.y;
    const uint L = uint(ceil(log2(max(max(w, h), 1.0))));
    if (L >= uint(g_hz.w))
        return false;
    // net943: тексель уровня L покрывает 2^L текселей уровня 0 (уровни - ceil(n/2)); прежнее uv * ceil(n/2^L) при
    // нечётной стороне (401 при DLSS 1424x802) сдвигало выборку на тексель - видимое бралось закрытым (мерцание)
    const int2 lim = int2(max((uint2(g_hz.xy) + (1u << L) - 1u) >> L, 1u)) - 1;
    const int2 a = min(int2(float2(u0, v0) * g_hz.xy) >> L, lim);
    const int2 b = min(int2(float2(u1, v1) * g_hz.xy) >> L, lim);
    const float zmax = max(max(hz_load(L, a), hz_load(L, int2(b.x, a.y))), max(hz_load(L, int2(a.x, b.y)), hz_load(L, b)));
    return zn > zmax * 1.001;
}
// область region; main - вид камеры (HQ/LQ), иначе тень
void emit(uint region, bool main, uint idx, Gd5Inst I, float dist2, float ssa)
{
    uint b;
    if (main)
        b = (sqrt(dist2) - I.sphere.w) < g_lod.z ? I.bucket.x : I.bucket.y;
    else
        b = I.bucket.z;
    if (b == 0xffffffffu || I.sw_count == 0u)
        return;
    const float lod = sqrt(saturate((ssa - g_lod.y) / (g_lod.x - g_lod.y)));
    uint lvl = 0u;
    if (I.sw_count > 1u)
        lvl = min(uint(floor((1.0 - lod) * float(I.sw_count - 1u) + 0.5)), I.sw_count - 1u);
    const uint2 sw = g_sw[I.sw_base + lvl];
    if (sw.x == 0u)
        return;
    uint slot;
    g_count.InterlockedAdd((region * g_n.y + b) * 4u, 1u, slot);
    const uint o = (region * g_n.z + g_base[b] + slot) * 20u;
    g_args.Store4(o, uint4(sw.x, 1u, sw.y, asuint(I.basev)));
    g_args.Store(o + 16u, idx);
}
[numthreads(64, 1, 1)]
void cs_gd5_cull(uint3 id : SV_DispatchThreadID)
{
    const uint v = g_n.w + id.y;
    if (id.x >= g_n.x || v >= 6u || g_view[v].y < 0.5)
        return;
    const Gd5Inst I = g_inst[id.x];
    const uint np = min(uint(g_view[v].x), 8u);
    // net942 (FP4.2): дальняя группа - импостор вместо сеток; net944 (FP4.3): и в каскадах солнца (виды 1..4)
    if (v <= 4u && g_fp4.y > 0.5 && I.pad.x != 0u)
    {
        const Fp4Grp G = g_grp[I.pad.x - 1u];
        const float3 dg = G.sphere.xyz - g_cam.xyz;
        const float gssa = G.sphere.w / (dot(dg, dg) + 1e-5) * G.m1.w;
        // net946: полоса перехода - импостор уже с порога x полоса (g_fp4.w) проявляется дизерингом поверх сетки,
        // сетка уходит на пороге - замена не видна
        if (gssa < g_fp4.x * g_fp4.w)
        {
            const float gdisc = v == 0u ? g_cam.w : g_lod.w;
            bool vis = asuint(G.m2.w) == id.x && !(gdisc > 0.0 && gssa < gdisc);
            for (uint q = 0; vis && q < np; ++q)
            {
                const float4 p = g_planes[v * 8u + q];
                if (dot(p.xyz, G.sphere.xyz) + p.w < -G.sphere.w)
                    vis = false;
            }
            if (vis)
            {
                uint k;
                g_fp4_args.InterlockedAdd(v * 20u + 4u, 1u, k);
                g_fp4_list[v * uint(g_fp4.z) + k] = I.pad.x - 1u;
            }
            if (gssa < g_fp4.x)
                return;
        }
    }
    for (uint k = 0; k < np; ++k)
    {
        const float4 p = g_planes[v * 8u + k];
        if (dot(p.xyz, I.sphere.xyz) + p.w < -I.sphere.w)
            return;
    }
    const float3 d = I.sphere.xyz - g_cam.xyz;
    const float dist2 = dot(d, d) + 1e-5;
    const float ssa = I.sphere.w / dist2;
    const float disc = v == 0u ? g_cam.w : g_lod.w;
    if (disc > 0.0 && ssa <= disc)
        return;
    if (v == 0u && g_hiz.x > 0.5 && occluded(I.sphere)) // net906: закрыто в прошлом кадре - кандидат прохода 2
    {
        uint k;
        g_cand.InterlockedAdd(0, 1u, k);
        g_cand.Store(4u + k * 4u, id.x);
        return;
    }
    emit(v, v == 0u, id.x, I, dist2, ssa);
}
// net906: проход 2 - кандидаты против пирамиды этого кадра, открывшиеся - область 6 (net908; была 5)
[numthreads(64, 1, 1)]
void cs_gd5_cull2(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_cand.Load(0))
        return;
    const uint idx = g_cand.Load(4u + id.x * 4u);
    const Gd5Inst I = g_inst[idx];
    if (occluded(I.sphere))
        return;
    const float3 d = I.sphere.xyz - g_cam.xyz;
    const float dist2 = dot(d, d) + 1e-5;
    emit(6u, true, idx, I, dist2, I.sphere.w / dist2);
}
)";

constexpr unsigned kGd5Regions = kGd5Views + 1; // net906: + область прохода 2 Hi-Z (kGd5HizRegion)
constexpr unsigned kFp4Regions = 5; // net944: импосторы - G-буфер и 4 каскада солнца
static_assert(kGd5Views == 6 && kGd5HizRegion == 6, "cs_gd5_cull/cs_gd5_cull2: число видов и область прохода 2");
struct Gd5State
{
    bool tried{}, ok{};
    RefCntAutoPtr<IShader> cs, cs2;
    RefCntAutoPtr<IPipelineState> pso, pso2;
    RefCntAutoPtr<IShaderResourceBinding> srb, srb2;
    RefCntAutoPtr<IBuffer> cb, inst, tree, sw, base, args, count, cand;
    RefCntAutoPtr<IBuffer> fp4_grp, fp4_list, fp4_args; // net942 (FP4.2)
    RefCntAutoPtr<ITexture> dummy;
    unsigned n{}, buckets{}, draws{};
    unsigned fp4_n{}; // групп импосторов (0 - заглушки)
    unsigned fp4_far{}; // net958: из них дальний лес (последние)
    std::vector<Uint32> zeros;
};
Gd5State g_gd5;

bool gd5_create(IRenderDevice* dev)
{
    if (!gd3_make(dev, kGd5Source, "cs_gd5_cull", g_gd5.cs, g_gd5.pso, g_gd5.srb) ||
        !gd3_make(dev, kGd5Source, "cs_gd5_cull2", g_gd5.cs2, g_gd5.pso2, g_gd5.srb2))
        return false;
    BufferDesc bd;
    bd.Name = "dg gd5 constants";
    bd.Size = sizeof(float) * 4 * 64; // net908: 48 плоскостей + 6 видов + 9; net942: + g_fp4
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    dev->CreateBuffer(bd, nullptr, &g_gd5.cb);
    if (!g_gd5.cb)
        return false;
    TextureDesc td;
    td.Name = "dg gd5 hzb dummy";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = td.Height = 1;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_R32_FLOAT;
    td.Usage = USAGE_IMMUTABLE;
    td.BindFlags = BIND_SHADER_RESOURCE;
    const float far_z = 1e6f;
    TextureSubResData sub{&far_z, 4};
    TextureData data{&sub, 1};
    dev->CreateTexture(td, &data, &g_gd5.dummy);
    if (!g_gd5.dummy)
        return false;
    for (IShaderResourceBinding* srb : {g_gd5.srb.RawPtr(), g_gd5.srb2.RawPtr()})
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "DGGd5"))
            v->Set(g_gd5.cb);
    return true;
}

// net906: уровни пирамиды GD3 (или заглушка) - в SRB отбора деревьев
void gd5_bind_hzb(IShaderResourceBinding* srb)
{
    for (Uint32 i = 0; i < kHzbMax; ++i)
    {
        char name[16];
        std::snprintf(name, sizeof(name), "g_hz%u", i);
        ITexture* t = g_gd3.hzb_levels ? g_gd3.hzb[i < g_gd3.hzb_levels ? i : 0].RawPtr() : g_gd5.dummy.RawPtr();
        if (!t)
            t = g_gd5.dummy.RawPtr();
        if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
            v->Set(t->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    }
}

bool gd5_constants(IDeviceContext* ctx, const Gd5Frame& f, unsigned first, bool hiz)
{
    void* p = nullptr;
    ctx->MapBuffer(g_gd5.cb, MAP_WRITE, MAP_FLAG_DISCARD, p);
    if (!p)
        return false;
    // net908: раскладка - плоскости 0..191, виды 192..215, камера 216, lod 220, n 224, вид 228..239, проекция 240,
    // hz 244, hiz 248
    float c[4 * 64]{};
    static_assert(sizeof(Gd5Frame::planes) == sizeof(float) * 192, "gd5: плоскости");
    std::memcpy(c, f.planes, sizeof(f.planes));
    for (unsigned k = 0; k < kGd5Views; ++k)
    {
        c[192 + k * 4 + 0] = float(f.plane_count[k]);
        c[192 + k * 4 + 1] = f.active[k] ? 1.f : 0.f;
    }
    c[216] = f.cam[0];
    c[217] = f.cam[1];
    c[218] = f.cam[2];
    c[219] = f.ssa_discard[0];
    c[220] = f.glod_start;
    c[221] = f.glod_end;
    c[222] = f.dtex_range;
    c[223] = f.ssa_discard[1];
    const Uint32 nn[4] = {g_gd5.n, g_gd5.buckets, g_gd5.draws, first};
    std::memcpy(c + 224, nn, sizeof(nn));
    std::memcpy(c + 228, f.view, sizeof(f.view));
    std::memcpy(c + 240, f.proj, sizeof(f.proj));
    c[244] = float(g_gd3.hzb_w);
    c[245] = float(g_gd3.hzb_h);
    c[246] = f.znear;
    c[247] = float(g_gd3.hzb_levels);
    c[248] = hiz ? 1.f : 0.f;
    c[252] = f.fp4_ssa; // net942
    c[253] = first < kFp4Regions && f.fp4 && g_gd5.fp4_n ? 1.f : 0.f; // net944: G-буфер и каскады
    c[254] = float(g_gd5.fp4_n);
    c[255] = f.fp4_band > 1.f ? f.fp4_band : 1.f; // net946
    std::memcpy(p, c, sizeof(c));
    ctx->UnmapBuffer(g_gd5.cb, MAP_WRITE);
    return true;
}
} // namespace

bool gd5_upload(const Gd5Instance* inst, const float* tree, unsigned n, const unsigned* sw, unsigned sw_count,
    const unsigned* bucket_base, unsigned buckets, unsigned draws)
{
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx || api_d3d11() || !inst || !tree || !n || !sw || !sw_count || !bucket_base || !buckets || !draws)
        return false;
    if (!g_gd5.tried)
    {
        g_gd5.tried = true;
        g_gd5.ok = gd5_create(dev);
        Msg("%s dg: pass gd5 trees cull %s", g_gd5.ok ? "*" : "!", g_gd5.ok ? "ready" : "failed");
    }
    if (!g_gd5.ok)
        return false;
    g_gd5.inst.Release();
    g_gd5.tree.Release();
    g_gd5.sw.Release();
    g_gd5.base.Release();
    g_gd5.args.Release();
    g_gd5.count.Release();
    g_gd5.cand.Release();
    g_gd5.n = 0;
    const auto structured = [dev](const char* name, const void* data, Uint64 size, Uint32 stride,
                                RefCntAutoPtr<IBuffer>& out) {
        BufferDesc d;
        d.Name = name;
        d.Size = size;
        d.Usage = USAGE_IMMUTABLE;
        d.BindFlags = BIND_SHADER_RESOURCE;
        d.Mode = BUFFER_MODE_STRUCTURED;
        d.ElementByteStride = stride;
        BufferData bdata{data, size};
        dev->CreateBuffer(d, &bdata, &out);
    };
    const auto raw = [dev](const char* name, Uint64 size, Diligent::BIND_FLAGS flags, RefCntAutoPtr<IBuffer>& out) {
        BufferDesc d;
        d.Name = name;
        d.Size = size;
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = flags;
        d.Mode = BUFFER_MODE_RAW;
        dev->CreateBuffer(d, nullptr, &out);
    };
    structured("dg gd5 instances", inst, Uint64(n) * sizeof(Gd5Instance), sizeof(Gd5Instance), g_gd5.inst);
    structured("dg gd5 trees", tree, Uint64(n) * 24 * sizeof(float), 24 * sizeof(float), g_gd5.tree);
    structured("dg gd5 lod table", sw, Uint64(sw_count) * 8, 8, g_gd5.sw);
    structured("dg gd5 bucket base", bucket_base, Uint64(buckets) * 4, 4, g_gd5.base);
    raw("dg gd5 args", Uint64(draws) * kGd5Regions * 20, BIND_UNORDERED_ACCESS | BIND_INDIRECT_DRAW_ARGS, g_gd5.args);
    raw("dg gd5 counts", Uint64(buckets) * kGd5Regions * 4, BIND_UNORDERED_ACCESS | BIND_INDIRECT_DRAW_ARGS, g_gd5.count);
    raw("dg gd5 candidates", Uint64(n + 1) * 4, BIND_UNORDERED_ACCESS, g_gd5.cand);
    if (!g_gd5.inst || !g_gd5.tree || !g_gd5.sw || !g_gd5.base || !g_gd5.args || !g_gd5.count || !g_gd5.cand)
    {
        Msg("! dg: gd5 buffers not created (%u trees, %u buckets, %u draws)", n, buckets, draws);
        return false;
    }
    // таблица деревьев - в общую сигнатуру; её SRB коммитится без переходов - сразу в чтение шейдером
    state_foreign();
    StateTransitionDesc tr{g_gd5.tree, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
        STATE_TRANSITION_FLAG_UPDATE_STATE};
    ctx->TransitionResourceStates(1, &tr);
    if (!bindless_set_trees(g_gd5.tree->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE)))
    {
        Msg("! dg: gd5 - g_tree not set (no bindless signature)");
        return false;
    }
    g_gd5.n = n;
    g_gd5.buckets = buckets;
    g_gd5.draws = draws;
    g_gd5.zeros.assign(size_t(buckets) * kGd5Regions + 1, 0u);
    for (IShaderResourceBinding* srb : {g_gd5.srb.RawPtr(), g_gd5.srb2.RawPtr()})
    {
        const auto set = [srb](const char* name, IDeviceObject* o) {
            if (IShaderResourceVariable* v = srb->GetVariableByName(SHADER_TYPE_COMPUTE, name))
                v->Set(o, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
        };
        set("g_inst", g_gd5.inst->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set("g_sw", g_gd5.sw->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set("g_base", g_gd5.base->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
        set("g_args", g_gd5.args->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set("g_count", g_gd5.count->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
        set("g_cand", g_gd5.cand->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS));
    }
    if (!fp4_upload(nullptr, 0)) // net942: заглушки импосторов (переменные SRB должны быть заданы)
        return false;
    Msg("* dg: gd5 - %u trees, %u LOD rows, %u buckets, %u draw slots per view", n, sw_count, buckets, draws);
    return true;
}

// net942 (FP4.2): таблица групп импосторов, список и аргументы вызова; n = 0 - по одному элементу (заглушки)
bool fp4_upload(const Fp4Group* groups, unsigned n, unsigned far_first, unsigned far_n)
{
    if (!groups || far_first + far_n > n)
        far_first = far_n = 0;
    IRenderDevice* dev = diligent_device();
    if (!dev || !g_gd5.ok)
        return false;
    g_gd5.fp4_grp.Release();
    g_gd5.fp4_list.Release();
    g_gd5.fp4_args.Release();
    g_gd5.fp4_n = 0;
    const Fp4Group zero{};
    const unsigned cnt = groups && n ? n : 1u;
    {
        BufferDesc d;
        d.Name = "dg fp4 groups";
        d.Size = Uint64(cnt) * sizeof(Fp4Group);
        d.Usage = USAGE_IMMUTABLE;
        d.BindFlags = BIND_SHADER_RESOURCE;
        d.Mode = BUFFER_MODE_STRUCTURED;
        d.ElementByteStride = sizeof(Fp4Group);
        BufferData bdata{groups && n ? (const void*)groups : (const void*)&zero, d.Size};
        dev->CreateBuffer(d, &bdata, &g_gd5.fp4_grp);
    }
    {
        BufferDesc d;
        d.Name = "dg fp4 list";
        d.Size = Uint64(cnt) * 4 * (kFp4Regions + 1); // net944: область на вид (G-буфер, 4 каскада); net958: + дальний лес
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS;
        d.Mode = BUFFER_MODE_STRUCTURED;
        d.ElementByteStride = 4;
        std::vector<Uint32> init(size_t(cnt) * (kFp4Regions + 1), 0u);
        for (unsigned k = 0; k < far_n; ++k)
            init[size_t(cnt) * kFp4Regions + k] = far_first + k;
        BufferData bdata{init.data(), d.Size};
        dev->CreateBuffer(d, &bdata, &g_gd5.fp4_list);
    }
    {
        BufferDesc d;
        d.Name = "dg fp4 args";
        d.Size = 128;
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = BIND_UNORDERED_ACCESS | BIND_INDIRECT_DRAW_ARGS;
        d.Mode = BUFFER_MODE_RAW;
        Uint32 init[32] = {};
        for (unsigned r = 0; r <= kFp4Regions; ++r)
            init[r * 5] = 6;
        init[kFp4Regions * 5 + 1] = far_n; // net958: дальний лес - число постоянное
        BufferData bdata{init, sizeof(init)};
        dev->CreateBuffer(d, &bdata, &g_gd5.fp4_args);
    }
    if (!g_gd5.fp4_grp || !g_gd5.fp4_list || !g_gd5.fp4_args)
    {
        Msg("! dg: fp4 buffers not created (%u groups)", n);
        return false;
    }
    if (IDeviceContext* ctx = diligent_context()) // таблица групп - и вершинному шейдеру импостора (t9)
    {
        state_foreign();
        StateTransitionDesc tr{g_gd5.fp4_grp, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
            STATE_TRANSITION_FLAG_UPDATE_STATE};
        ctx->TransitionResourceStates(1, &tr);
    }
    if (IShaderResourceVariable* v = g_gd5.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_grp"))
        v->Set(g_gd5.fp4_grp->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    if (IShaderResourceVariable* v = g_gd5.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_fp4_list"))
        v->Set(g_gd5.fp4_list->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    if (IShaderResourceVariable* v = g_gd5.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_fp4_args"))
        v->Set(g_gd5.fp4_args->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    g_gd5.fp4_n = groups ? n : 0;
    g_gd5.fp4_far = g_gd5.fp4_n ? far_n : 0; // net958
    if (g_gd5.fp4_n)
        Msg("* dg: fp4 - %u impostor groups", n);
    return true;
}

bool fp4_draw_info(Diligent::IBuffer*& args, Diligent::IBufferView*& list, Diligent::IBufferView*& groups,
    unsigned& per_region, unsigned* far_n)
{
    per_region = g_gd5.fp4_n;
    if (far_n)
        *far_n = g_gd5.fp4_far;
    const bool ok = g_gd5.ok && g_gd5.n && g_gd5.fp4_n && g_gd5.fp4_args;
    args = ok ? g_gd5.fp4_args.RawPtr() : nullptr;
    list = ok ? g_gd5.fp4_list->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE) : nullptr;
    groups = ok ? g_gd5.fp4_grp->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE) : nullptr;
    return ok;
}

bool gd5_cull(const Gd5Frame& f, unsigned first, unsigned count)
{
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !g_gd5.ok || !g_gd5.n || first >= kGd5Views || !count)
        return false;
    count = std::min(count, kGd5Views - first);
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    const char* scope = first == 0 ? "pass_gd5_cull" : (first >= kGd5Light ? "pass_gd5_cull_light" : "pass_gd5_cull_sun");
    GpuScope gpu_scope_(ctx, scope);
    invalidate_state(ctx);
    const bool hiz = first == 0 && f.hiz && gd3_hiz_ready();
    if (!gd5_constants(ctx, f, first, hiz))
        return false;
    ctx->UpdateBuffer(g_gd5.count, Uint64(first) * g_gd5.buckets * 4, Uint64(count) * g_gd5.buckets * 4,
        g_gd5.zeros.data(), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (first == 0) // net906: область прохода 2 и число кандидатов
    {
        ctx->UpdateBuffer(g_gd5.count, Uint64(kGd5HizRegion) * g_gd5.buckets * 4, Uint64(g_gd5.buckets) * 4,
            g_gd5.zeros.data(), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        ctx->UpdateBuffer(g_gd5.cand, 0, 4, g_gd5.zeros.data(), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    const bool fp4_regions = g_gd5.fp4_args && g_gd5.fp4_list && first < kFp4Regions; // net944: и каскады
    if (fp4_regions) // net942: число импосторов областей этого отбора - 0
    {
        const unsigned r1 = std::min(first + count, kFp4Regions);
        Uint32 init[32] = {};
        for (unsigned r = first; r < r1; ++r)
            init[(r - first) * 5] = 6;
        ctx->UpdateBuffer(g_gd5.fp4_args, Uint64(first) * 20, Uint64(r1 - first) * 20, init,
            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
    gd5_bind_hzb(g_gd5.srb);
    ctx->SetPipelineState(g_gd5.pso);
    ctx->CommitShaderResources(g_gd5.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(g_gd5.n + 63) / 64, count, 1});
    StateTransitionDesc tr[4] = {
        {g_gd5.args, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g_gd5.count, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g_gd5.fp4_args, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g_gd5.fp4_list, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE, STATE_TRANSITION_FLAG_UPDATE_STATE}};
    ctx->TransitionResourceStates(fp4_regions ? 4 : 2, tr); // net942
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", scope, frame_census::now_ns() - t0);
    return true;
}

bool gd5_hiz_phase2(const Gd5Frame& f)
{
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !g_gd5.ok || !g_gd5.n || !gd3_hiz_ready())
        return false;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    GpuScope gpu_scope_(ctx, "pass_gd5_hiz");
    invalidate_state(ctx);
    if (!gd5_constants(ctx, f, 0, true))
        return false;
    gd5_bind_hzb(g_gd5.srb2);
    ctx->SetPipelineState(g_gd5.pso2);
    ctx->CommitShaderResources(g_gd5.srb2, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{(g_gd5.n + 63) / 64, 1, 1});
    StateTransitionDesc tr[2] = {
        {g_gd5.args, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE},
        {g_gd5.count, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_INDIRECT_ARGUMENT, STATE_TRANSITION_FLAG_UPDATE_STATE}};
    ctx->TransitionResourceStates(2, tr);
    invalidate_state(ctx);
    if (t0)
        frame_census::add_time("dg", "pass_gd5_hiz", frame_census::now_ns() - t0);
    return true;
}

bool gd5_buffers(Diligent::IBuffer*& args, Diligent::IBuffer*& counts, unsigned& draws, unsigned& buckets)
{
    const bool ok = g_gd5.ok && g_gd5.n;
    args = ok ? g_gd5.args.RawPtr() : nullptr;
    counts = ok ? g_gd5.count.RawPtr() : nullptr;
    draws = g_gd5.draws;
    buckets = g_gd5.buckets;
    return ok;
}

void gd5_release()
{
    g_gd5 = Gd5State{};
}


} // namespace xray::render::dg
