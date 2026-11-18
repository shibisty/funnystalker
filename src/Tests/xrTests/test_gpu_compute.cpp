// net1369 (doc/libs_plan.md 3b, C2): GPU-путь xrCompute (GpuCompute, Diligent на WARP) против ЦП-эталона (CpuCompute).
// Ядро - шум (Noise.hpp / dg_noise.h): float-часть с допуском, целочисленный хэш - бит в бит. Только Windows; без WARP или
// без dg_noise.h случаи пропускаются с сообщением (как test_noise). Без устройства GpuCompute недоступен - откат на ЦП.
#include "tests.h"

#if defined(_WIN32)

#    include <d3d11.h>

// VERIFY есть и у xrCore, и у Diligent: ниже xrCore-версия не нужна
#    undef VERIFY
#    include "DeviceContextD3D11.h"
#    include "EngineFactoryD3D11.h"
#    include "RefCntAutoPtr.hpp"

#    include "Core/xrCore/Math/Noise.hpp"
#    include "Engine/xrCompute/Compute.hpp"
#    include "Engine/xrCompute/gpu/GpuCompute.hpp"

#    include <algorithm>
#    include <cmath>
#    include <cstdint>
#    include <cstring>
#    include <fstream>
#    include <sstream>
#    include <string>
#    include <vector>

using namespace Diligent;
using namespace xr::compute;

namespace
{
struct GpuWarp
{
    ID3D11Device* device{};
    ID3D11DeviceContext* context{};

    GpuWarp()
    {
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0 };
        D3D_FEATURE_LEVEL got{};
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 1, D3D11_SDK_VERSION, &device, &got, &context)))
            device = nullptr, context = nullptr;
    }

    ~GpuWarp()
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

struct GpuAttached
{
    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;

    explicit GpuAttached(const GpuWarp& w)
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

std::string read_noise_hlsl()
{
    std::string here = __FILE__;
    const std::size_t slash = here.find_last_of("/\\");
    here = slash == std::string::npos ? std::string() : here.substr(0, slash + 1);
    const char* rel = "res/gamedata/shaders/dg/dg_noise.h";
    for (const std::string& path : { here + "../../" + rel, std::string(rel), std::string("../") + rel, std::string("../../") + rel })
    {
        std::ifstream f(path, std::ios::binary);
        if (f)
        {
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str();
        }
    }
    return {};
}

// Одно ядро - две реализации (ЦП: ниже, GPU: HLSL). Вход: xyz - точка, w - режим (биты uint); выход: 4 числа.
const char* const kNoiseBody = R"(
StructuredBuffer<float4> g_in : register(t0);
RWStructuredBuffer<float4> g_out : register(u0);
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const float3 p = g_in[id.x].xyz;
    const uint m = asuint(g_in[id.x].w);
    float4 r;
    if (m == 0u)
        r = float4(xn_value3(p, 7u, 0), xn_perlin3(p, 7u, 0), xn_worley3(p, 7u, 0), xn_fbm3(p, 4, 7u, 0, 1u, 0.5));
    else
        r = float4(xn_perlin3(p, 3u, int3(4, 8, 4)), xn_ridged3(p, 3, 3u, int3(4, 8, 4), 0.5),
            xn_fbm3(p, 3, 3u, int3(4, 8, 4), 2u, 0.5), float(xn_hash(asuint(int(p.x * 10.0)), 2u, 3u, 4u) >> 8));
    g_out[id.x] = r;
}
)";

std::vector<float> make_input(std::size_t n)
{
    std::vector<float> in(n * 4);
    for (std::size_t i = 0; i < n; ++i)
    {
        in[i * 4 + 0] = xr::noise::unit(xr::noise::hash(std::uint32_t(i), 1u)) * 16.f - 8.f;
        in[i * 4 + 1] = xr::noise::unit(xr::noise::hash(std::uint32_t(i), 2u)) * 16.f - 8.f;
        in[i * 4 + 2] = xr::noise::unit(xr::noise::hash(std::uint32_t(i), 3u)) * 16.f - 8.f;
        const std::uint32_t mode = std::uint32_t(i & 1);
        std::memcpy(&in[i * 4 + 3], &mode, 4);
    }
    return in;
}

// ЦП-эталон того же ядра
RangeFn noise_cpu(const std::vector<float>& in, std::vector<float>& out)
{
    return [&in, &out](std::size_t b, std::size_t e)
    {
        using namespace xr::noise;
        const i3 per{ 4, 8, 4 };
        for (std::size_t i = b; i < e; ++i)
        {
            const v3 p{ in[i * 4 + 0], in[i * 4 + 1], in[i * 4 + 2] };
            float* r = &out[i * 4];
            if ((i & 1) == 0)
            {
                r[0] = value3(p, 7u);
                r[1] = perlin3(p, 7u);
                r[2] = worley3(p, 7u);
                r[3] = fbm3(p, 4, 7u);
            }
            else
            {
                r[0] = perlin3(p, 3u, per);
                r[1] = ridged3(p, 3, 3u, per);
                r[2] = fbm3(p, 3, 3u, per, kind::worley);
                r[3] = float(hash(std::uint32_t(std::int32_t(p.x * 10.f)), 2u, 3u, 4u) >> 8);
            }
        }
    };
}

void compare(std::size_t n, const std::vector<float>& cpu, const std::vector<float>& gpu)
{
    float worst = 0.f;
    int hash_mismatch = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        for (int c = 0; c < ((i & 1) ? 3 : 4); ++c)
            worst = std::max(worst, std::fabs(cpu[i * 4 + c] - gpu[i * 4 + c]));
        if (i & 1)
            hash_mismatch += cpu[i * 4 + 3] != gpu[i * 4 + 3];
    }
    INFO("worst CPU/GPU difference " << worst);
    CHECK(worst < 2e-4f);
    CHECK(hash_mismatch == 0); // целочисленный хэш - бит в бит
}
} // namespace

TEST_CASE("xrCompute GPU: шум на WARP = ЦП-эталон (net1369)")
{
    const std::string lib = read_noise_hlsl();
    if (lib.empty())
    {
        MESSAGE("dg_noise.h not found - GPU check skipped");
        return;
    }
    GpuWarp w;
    if (!w)
    {
        MESSAGE("no WARP D3D11 device - skipped");
        return;
    }
    GpuAttached a(w);
    REQUIRE(bool(a));
    GpuCompute gpu(a.device, a.context);
    REQUIRE(gpu.available());

    GpuKernelSource kernel;
    kernel.name = "xrCompute noise";
    kernel.hlsl = lib + kNoiseBody;
    // 512 - кратно group; 100 - проверка дополнения до группы (хвост не должен портить результат)
    for (std::size_t n : { std::size_t(512), std::size_t(100) })
    {
        const std::vector<float> in = make_input(n);
        std::vector<float> cpu(n * 4, 0.f), out(n * 4, 0.f);
        CpuCompute cpu_path(4);
        REQUIRE(cpu_path.run(n, 0, noise_cpu(in, cpu)));
        const bool ok = gpu.run(kernel, in.data(), 16, n, out.data(), 16);
        INFO(gpu.last_error());
        REQUIRE(ok);
        compare(n, cpu, out);
    }
}

TEST_CASE("xrCompute GPU: без устройства путь недоступен - откат на ЦП (net1369)")
{
    GpuCompute none(nullptr, nullptr);
    CHECK_FALSE(none.available());
    float in[4]{}, out[4]{};
    GpuKernelSource kernel;
    kernel.name = "none";
    CHECK_FALSE(none.run(kernel, in, 16, 1, out, 16));
    CHECK(none.last_error() == "no device");
    // реестр: ядра «gpu» нет - выбор падает на ЦП
    KernelRegistry r;
    r.add("noise", Backend::Cpu, [](std::size_t, std::size_t) {});
    Backend chosen = Backend::Gpu;
    CHECK(r.pick("noise", { Backend::Gpu }, &chosen) != nullptr);
    CHECK(chosen == Backend::Cpu);
}

#endif // _WIN32
