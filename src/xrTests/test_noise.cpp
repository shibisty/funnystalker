// net547 (doc/dg_plan.md 3.13): процедурный шум (xrCore/Math/Noise.hpp) - RT1: хэш (эталон), детерминизм, зёрна,
// диапазоны, непрерывность, тайлинг, целочисленный путь; RT2: HLSL-двойник (res/gamedata/shaders/dg/dg_noise.h)
// на WARP против ЦП. Без WARP или без файла шейдера сверка с GPU пропускается с сообщением.
#include "tests.h"

#include "xrCore/Math/Noise.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace xr::noise;

namespace
{
std::vector<v3> sample_points(int n)
{
    std::vector<v3> pts;
    pts.reserve(n);
    for (int i = 0; i < n; ++i)
    {
        const float a = float(i);
        pts.push_back({a * 0.37f - 11.3f, std::sin(a * 0.11f) * 7.7f, a * -0.213f + 3.1f});
    }
    return pts;
}
} // namespace

TEST_CASE("noise: pcg4d matches the reference values (net547)")
{
    // эталон - pcg4d (Jarzynski, Olano 2020), посчитан отдельно; меняется - меняются все миры и облака
    const u4 a = pcg4d({0, 0, 0, 0});
    CHECK(a.x == 0x0F02F829u);
    CHECK(a.y == 0x2D568769u);
    CHECK(a.z == 0x32B0C43Bu);
    CHECK(a.w == 0xD32548EAu);
    const u4 b = pcg4d({1, 2, 3, 4});
    CHECK(b.x == 0x3622CD16u);
    CHECK(b.w == 0x02B94C2Fu);
    CHECK(fnv1a("clouds") == 0x33BC1F77u);
    static_assert(hash(1, 2, 3, 4) == 0x3622CD16u, "pcg4d constexpr");
}

TEST_CASE("noise: seeds - same seed same result, purposes and parents differ (net547)")
{
    const u32 world = 12345u;
    const u32 level = seed_mix(world, 7u);
    CHECK(seed_str(level, "clouds") == seed_str(level, "clouds"));
    CHECK(seed_str(level, "clouds") != seed_str(level, "rust"));
    CHECK(seed_str(level, "clouds") != seed_str(seed_mix(world, 8u), "clouds"));
    const v3 p{1.3f, -2.7f, 5.1f};
    CHECK(perlin3(p, 1u) == perlin3(p, 1u));
    CHECK(perlin3(p, 1u) != perlin3(p, 2u));
}

TEST_CASE("noise: ranges and mean (net547)")
{
    double sum = 0.0;
    float pmin = 1e9f, pmax = -1e9f, vmin = 1e9f, vmax = -1e9f, wmin = 1e9f, wmax = -1e9f;
    const auto pts = sample_points(20000);
    for (const v3& p : pts)
    {
        const float n = perlin3(p, 3u);
        const float v = value3(p, 3u);
        const float w = worley3(p, 3u);
        sum += n;
        pmin = std::min(pmin, n), pmax = std::max(pmax, n);
        vmin = std::min(vmin, v), vmax = std::max(vmax, v);
        wmin = std::min(wmin, w), wmax = std::max(wmax, w);
    }
    INFO("perlin [" << pmin << ", " << pmax << "], value [" << vmin << ", " << vmax << "], worley [" << wmin << ", "
                    << wmax << "]");
    CHECK(pmin >= -1.1f);
    CHECK(pmax <= 1.1f);
    CHECK(pmax - pmin > 0.8f); // не вырожден
    CHECK(vmin >= -1.f);
    CHECK(vmax <= 1.f);
    CHECK(wmin >= 0.f);
    CHECK(wmax <= 1.f);
    CHECK(std::fabs(sum / double(pts.size())) < 0.05);
    for (const v3& p : sample_points(500))
    {
        const float f = fbm3(p, 5, 9u);
        const float r = ridged3(p, 5, 9u);
        CHECK(f >= -1.1f);
        CHECK(f <= 1.1f);
        CHECK(r >= 0.f);
        CHECK(r <= 1.f);
    }
}

TEST_CASE("noise: continuous - small step, small change (net547)")
{
    for (const v3& p : sample_points(2000))
    {
        const v3 q{p.x + 1e-3f, p.y + 1e-3f, p.z - 1e-3f};
        CHECK(std::fabs(perlin3(p, 5u) - perlin3(q, 5u)) < 0.02f);
        CHECK(std::fabs(value3(p, 5u) - value3(q, 5u)) < 0.02f);
        CHECK(std::fabs(worley3(p, 5u) - worley3(q, 5u)) < 0.02f);
    }
}

TEST_CASE("noise: tiling - period repeats, edges match (net547)")
{
    const i3 per{4, 8, 4};
    for (const v3& p : sample_points(1000))
    {
        const v3 q{p.x + 4.f, p.y - 8.f, p.z + 8.f};
        CHECK(std::fabs(perlin3(p, 2u, per) - perlin3(q, 2u, per)) < 1e-4f);
        CHECK(std::fabs(value3(p, 2u, per) - value3(q, 2u, per)) < 1e-4f);
        CHECK(std::fabs(worley3(p, 2u, per) - worley3(q, 2u, per)) < 1e-4f);
        CHECK(std::fabs(fbm3(p, 4, 2u, per) - fbm3(q, 4, 2u, per)) < 1e-4f);
    }
    // без тайлинга - не повторяется
    int same = 0;
    for (const v3& p : sample_points(200))
        same += std::fabs(perlin3(p, 2u) - perlin3({p.x + 4.f, p.y, p.z}, 2u)) < 1e-4f;
    CHECK(same < 20);
}

TEST_CASE("noise: curl field has no divergence (net547)")
{
    const float e = 0.01f;
    double div_sum = 0.0, mag_sum = 0.0;
    for (const v3& p : sample_points(300))
    {
        const v3 cx0 = curl3({p.x - e, p.y, p.z}, 4u), cx1 = curl3({p.x + e, p.y, p.z}, 4u);
        const v3 cy0 = curl3({p.x, p.y - e, p.z}, 4u), cy1 = curl3({p.x, p.y + e, p.z}, 4u);
        const v3 cz0 = curl3({p.x, p.y, p.z - e}, 4u), cz1 = curl3({p.x, p.y, p.z + e}, 4u);
        const float div = (cx1.x - cx0.x + cy1.y - cy0.y + cz1.z - cz0.z) / (2.f * e);
        const v3 c = curl3(p, 4u);
        div_sum += std::fabs(div);
        mag_sum += std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
    }
    INFO("mean |div| " << div_sum / 300.0 << ", mean |curl| " << mag_sum / 300.0);
    CHECK(mag_sum / 300.0 > 0.3);
    CHECK(div_sum / 300.0 < 0.1 * mag_sum / 300.0);
}

TEST_CASE("noise: integer path - exact, bounded, smooth, negative coordinates (net547)")
{
    // значение в узле ячейки - старшие 16 бит хэша, точно
    CHECK(value2_fixed(0, 0, 77u, 8) == (pcg4d({0u, 0u, 0u, 77u}).x >> 16));
    CHECK(value2_fixed(-256, 512, 77u, 8) == (pcg4d({u32(-1), 2u, 0u, 77u}).x >> 16));
    u32 prev = value2_fixed(-5000, 300, 9u, 10);
    u32 max_step = 0;
    for (s32 x = -4999; x < 5000; ++x)
    {
        const u32 v = value2_fixed(x, 300, 9u, 10);
        CHECK(v <= 65535u);
        const u32 step = v > prev ? v - prev : prev - v;
        max_step = std::max(max_step, step);
        prev = v;
    }
    INFO("max step " << max_step);
    CHECK(max_step < 200u); // ячейка 1024 - шаг на единицу мал (нет скачков на границах)
    CHECK(value2_fixed(123456, -654321, 5u, 6) == value2_fixed(123456, -654321, 5u, 6));
}

// ---- RT2: HLSL-двойник на WARP ----
#if defined(_WIN32)
#include <d3d11.h>
#include <d3dcompiler.h>

namespace
{
std::string read_noise_hlsl()
{
    std::string here = __FILE__;
    const std::size_t slash = here.find_last_of("/\\");
    here = slash == std::string::npos ? std::string() : here.substr(0, slash + 1);
    const char* rel = "res/gamedata/shaders/dg/dg_noise.h";
    for (const std::string& path : {here + "../../" + rel, std::string(rel), std::string("../") + rel,
             std::string("../../") + rel})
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

template <class T>
void release(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}
} // namespace

TEST_CASE("noise: GPU matches CPU (HLSL dg_noise.h on WARP, net547)")
{
    const std::string lib = read_noise_hlsl();
    if (lib.empty())
    {
        MESSAGE("dg_noise.h not found - GPU check skipped");
        return;
    }
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 1, D3D11_SDK_VERSION, &dev,
            nullptr, &ctx)))
    {
        MESSAGE("no WARP - GPU check skipped");
        return;
    }
    const std::string src = lib + R"(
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
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    const HRESULT hr = D3DCompile(src.data(), src.size(), "dg_noise_test", nullptr, nullptr, "main", "cs_5_0",
        D3DCOMPILE_IEEE_STRICTNESS, 0, &blob, &err);
    if (FAILED(hr))
    {
        const std::string e = err ? std::string(static_cast<const char*>(err->GetBufferPointer()), err->GetBufferSize()) : "";
        release(err);
        release(ctx);
        release(dev);
        FAIL("dg_noise.h does not compile: " << e);
        return;
    }
    release(err);
    ID3D11ComputeShader* cs = nullptr;
    REQUIRE(SUCCEEDED(dev->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &cs)));

    const int n = 512;
    const auto pts = sample_points(n);
    std::vector<float> in(n * 4);
    for (int i = 0; i < n; ++i)
    {
        in[i * 4 + 0] = pts[i].x;
        in[i * 4 + 1] = pts[i].y;
        in[i * 4 + 2] = pts[i].z;
        const u32 mode = u32(i & 1);
        std::memcpy(&in[i * 4 + 3], &mode, 4);
    }
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = UINT(in.size() * 4);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = 16;
    D3D11_SUBRESOURCE_DATA init{in.data(), 0, 0};
    ID3D11Buffer* bin = nullptr;
    ID3D11Buffer* bout = nullptr;
    ID3D11Buffer* rb = nullptr;
    REQUIRE(SUCCEEDED(dev->CreateBuffer(&bd, &init, &bin)));
    bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    REQUIRE(SUCCEEDED(dev->CreateBuffer(&bd, nullptr, &bout)));
    D3D11_BUFFER_DESC rd = bd;
    rd.Usage = D3D11_USAGE_STAGING;
    rd.BindFlags = 0;
    rd.MiscFlags = 0;
    rd.StructureByteStride = 0;
    rd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    REQUIRE(SUCCEEDED(dev->CreateBuffer(&rd, nullptr, &rb)));
    ID3D11ShaderResourceView* srv = nullptr;
    ID3D11UnorderedAccessView* uav = nullptr;
    REQUIRE(SUCCEEDED(dev->CreateShaderResourceView(bin, nullptr, &srv)));
    REQUIRE(SUCCEEDED(dev->CreateUnorderedAccessView(bout, nullptr, &uav)));
    ctx->CSSetShader(cs, nullptr, 0);
    ctx->CSSetShaderResources(0, 1, &srv);
    ctx->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
    ctx->Dispatch(n / 64, 1, 1);
    ctx->CopyResource(rb, bout);
    D3D11_MAPPED_SUBRESOURCE m{};
    REQUIRE(SUCCEEDED(ctx->Map(rb, 0, D3D11_MAP_READ, 0, &m)));
    std::vector<float> out(n * 4);
    std::memcpy(out.data(), m.pData, out.size() * 4);
    ctx->Unmap(rb, 0);

    const i3 per{4, 8, 4};
    float worst = 0.f;
    int hash_mismatch = 0;
    for (int i = 0; i < n; ++i)
    {
        const v3 p = pts[i];
        float cpu[4];
        if ((i & 1) == 0)
        {
            cpu[0] = value3(p, 7u);
            cpu[1] = perlin3(p, 7u);
            cpu[2] = worley3(p, 7u);
            cpu[3] = fbm3(p, 4, 7u);
        }
        else
        {
            cpu[0] = perlin3(p, 3u, per);
            cpu[1] = ridged3(p, 3, 3u, per);
            cpu[2] = fbm3(p, 3, 3u, per, kind::worley);
            cpu[3] = float(hash(u32(s32(p.x * 10.f)), 2u, 3u, 4u) >> 8);
            hash_mismatch += cpu[3] != out[i * 4 + 3];
        }
        for (int c = 0; c < ((i & 1) ? 3 : 4); ++c)
            worst = std::max(worst, std::fabs(cpu[c] - out[i * 4 + c]));
    }
    INFO("worst CPU/GPU difference " << worst);
    CHECK(worst < 2e-4f);
    CHECK(hash_mismatch == 0); // целочисленный хэш - бит в бит

    release(uav);
    release(srv);
    release(rb);
    release(bout);
    release(bin);
    release(cs);
    release(blob);
    release(ctx);
    release(dev);
}
#endif // _WIN32
