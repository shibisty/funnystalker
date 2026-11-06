// net378 (B3.1, doc/assets_plan.md): конвейер ресурсов - прокси статики (utils/xrAssets).
// Синтетика - всегда; уровень игры - если задан XR_TEST_GAMEDATA (распакованная gamedata ЗП,
// как у test_null_models): levels/zaton.
#include "tests.h"

#include "Tools/xrAssets/ImageOut.h" // net387
#include "Tools/xrAssets/LevelB3.h"
#include "Tools/xrAssets/LevelMaterials.h"    // net386
#include "Tools/xrAssets/MaterialOverrides.h" // net387
#include "Tools/xrAssets/MeshesB3.h"          // net392
#include "Tools/xrAssets/ShadowMask.h"        // net390
#include "Tools/xrAssets/TexturesB3.h"        // net385

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

namespace xa = xray::assets;

namespace
{
// --- запись байтов уровня (как у xrLC), чтобы проверить чтение без данных игры
struct Bytes
{
    std::vector<xa::u8> b;

    template <typename T>
    void put(const T& v)
    {
        const auto* p = reinterpret_cast<const xa::u8*>(&v);
        b.insert(b.end(), p, p + sizeof(T));
    }

    void put_str(const char* s)
    {
        b.insert(b.end(), s, s + std::strlen(s) + 1);
    }

    void chunk(xa::u32 id, const Bytes& body)
    {
        put(id);
        put(xa::u32(body.b.size()));
        b.insert(b.end(), body.b.begin(), body.b.end());
    }

    xa::Span span() const
    {
        return { b.data(), b.size() };
    }
};

struct Vertex
{
    float p[3];
    float uv[2];
};

// Сетка n x n на плоскости XZ, высота - h(x, z); каждый второй столбец - шов UV: вершины справа
// от шва продублированы (та же позиция, другой UV), как в сетках уровня.
struct Grid
{
    std::vector<Vertex> vertices;
    std::vector<xa::u16> indices;
};

template <typename H>
Grid make_grid(int n, float size, H h)
{
    Grid g;
    std::vector<int> id((n + 1) * (n + 1) * 2, -1);
    const auto vertex = [&](int x, int z, int side)
    {
        int& slot = id[(z * (n + 1) + x) * 2 + side];
        if (slot < 0)
        {
            const float fx = size * x / n, fz = size * z / n;
            slot = int(g.vertices.size());
            g.vertices.push_back({
                { fx, h(fx, fz), fz },
                { float(side), 0.f }
            });
        }
        return xa::u16(slot);
    };
    for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x)
        {
            const int side = x % 2; // шов по чётным столбцам
            const xa::u16 a = vertex(x, z, side), b = vertex(x + 1, z, side), c = vertex(x, z + 1, side), d = vertex(x + 1, z + 1, side);
            g.indices.insert(g.indices.end(), { a, c, b, b, c, d });
        }
    return g;
}

Bytes geom_file(const Grid& g)
{
    Bytes vb, ib, file;
    vb.put(xa::u32(1));
    // D3DVERTEXELEMENT9: позиция FLOAT3, UV FLOAT2 (usage TEXCOORD = 5), конец
    const xa::u8 decl[3][8] = {
        {    0, 0,  0, 0,  2, 0, 0, 0 },
        {    0, 0, 12, 0,  1, 0, 5, 0 },
        { 0xFF, 0,  0, 0, 17, 0, 0, 0 }
    };
    for (const auto& e : decl)
        vb.b.insert(vb.b.end(), e, e + 8);
    vb.put(xa::u32(g.vertices.size()));
    for (const Vertex& v : g.vertices)
        vb.put(v);
    ib.put(xa::u32(1));
    ib.put(xa::u32(g.indices.size()));
    for (xa::u16 i : g.indices)
        ib.put(i);
    file.chunk(9, vb);
    file.chunk(10, ib);
    return file;
}

// Уровень: видимый 0 - normal на всю сетку, видимый 1 - иерархия (корень сектора).
Bytes level_file(const Grid& g)
{
    Bytes shaders, visuals, v0, v1, sectors, s0, file;
    shaders.put(xa::u32(2));
    shaders.put_str("");
    shaders.put_str("default/grnd\\grnd_test");
    {
        Bytes h, gc;
        h.put(xa::u8(4));
        h.put(xa::u8(xa::VT_NORMAL));
        h.put(xa::u16(1));
        for (int i = 0; i < 10; ++i)
            h.put(0.f);
        gc.put(xa::u32(0)), gc.put(xa::u32(0)), gc.put(xa::u32(g.vertices.size()));
        gc.put(xa::u32(0)), gc.put(xa::u32(0)), gc.put(xa::u32(g.indices.size()));
        v0.chunk(1, h);
        v0.chunk(21, gc);
    }
    {
        Bytes h, ch;
        h.put(xa::u8(4));
        h.put(xa::u8(xa::VT_HIERARCHY));
        h.put(xa::u16(0));
        for (int i = 0; i < 10; ++i)
            h.put(0.f);
        ch.put(xa::u32(1));
        ch.put(xa::u32(0));
        v1.chunk(1, h);
        v1.chunk(10, ch);
    }
    visuals.chunk(0, v0);
    visuals.chunk(1, v1);
    Bytes root;
    root.put(xa::u32(1));
    s0.chunk(2, root);
    sectors.chunk(0, s0);
    file.chunk(2, shaders);
    file.chunk(3, visuals);
    file.chunk(8, sectors);
    return file;
}

float point_triangle(const float p[3], const float a[3], const float b[3], const float c[3])
{
    // расстояние точки до треугольника (Эриксон, «Real-Time Collision Detection», 5.1.5)
    const auto sub = [](const float* x, const float* y, float* r)
    {
        r[0] = x[0] - y[0], r[1] = x[1] - y[1], r[2] = x[2] - y[2];
    };
    const auto dot = [](const float* x, const float* y)
    {
        return x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
    };
    float ab[3], ac[3], ap[3], bp[3], cp[3], q[3];
    sub(b, a, ab), sub(c, a, ac), sub(p, a, ap);
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    const auto at = [&](const float* base, float u, const float* e1, float v, const float* e2)
    {
        for (int i = 0; i < 3; ++i)
            q[i] = base[i] + u * e1[i] + v * e2[i];
        float d[3];
        sub(p, q, d);
        return std::sqrt(dot(d, d));
    };
    if (d1 <= 0 && d2 <= 0)
        return at(a, 0, ab, 0, ac);
    sub(p, b, bp);
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3)
        return at(a, 1, ab, 0, ac);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0)
        return at(a, d1 / (d1 - d3), ab, 0, ac);
    sub(p, c, cp);
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6)
        return at(a, 0, ab, 1, ac);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0)
        return at(a, 0, ab, d2 / (d2 - d6), ac);
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
    {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return at(a, 1 - w, ab, w, ac);
    }
    const float denom = 1.f / (va + vb + vc);
    return at(a, vb * denom, ab, vc * denom, ac);
}

struct Built
{
    Bytes level, geom;
    xa::Level lv{};
    xa::Geometry g{};
};

void parse(Built& b)
{
    std::string error;
    REQUIRE(xa::parse_level(b.level.span(), b.lv, error));
    REQUIRE(xa::parse_geometry(b.geom.span(), b.g, error));
}
} // namespace

TEST_CASE("assets: flat grid with UV seams collapses to two triangles (net378)")
{
    const Grid grid = make_grid(16, 4.f,
        [](float, float)
        {
            return 0.f;
        });
    Built b{ level_file(grid), geom_file(grid) };
    parse(b);
    REQUIRE(b.lv.visuals.size() == 2);
    CHECK(b.lv.shaders[1] == "default/grnd\\grnd_test");
    REQUIRE(b.lv.sector_roots.size() == 1);
    CHECK(b.lv.sector_roots[0] == 1);
    CHECK(b.g.vb[0].stride == 20);

    xa::ProxyResult r;
    REQUIRE(xa::build_proxy(b.g.vb[0], b.g.ib[0], b.lv.visuals[0].geom, {}, r));
    CHECK(r.indices.size() == 6); // плоскость - два треугольника, несмотря на швы UV
    CHECK(r.error <= 1e-3f);      // оценка квадрик meshoptimizer - доли миллиметра, не ноль
}

TEST_CASE("assets: bumpy grid - proxy within error, subset of source vertices, border lock (net378)")
{
    const Grid grid = make_grid(24, 6.f,
        [](float x, float z)
        {
            return 0.2f * std::sin(x * 1.3f) * std::cos(z * 0.9f);
        });
    Built b{ level_file(grid), geom_file(grid) };
    parse(b);
    const xa::GeomWindow& w = b.lv.visuals[0].geom;

    for (const bool lock : { false, true })
    {
        CAPTURE(lock);
        xa::ProxyOptions options;
        options.error = 0.05f;
        options.lock_border = lock;
        xa::ProxyResult r;
        REQUIRE(xa::build_proxy(b.g.vb[0], b.g.ib[0], w, options, r));
        REQUIRE(r.indices.size() % 3 == 0);
        CHECK(r.indices.size() < grid.indices.size() / 2);
        CHECK(r.error <= options.error + 1e-4f);

        // только вершины исходника
        std::vector<bool> used(grid.vertices.size());
        for (xa::u16 i : grid.indices)
            used[i] = true;
        for (xa::u16 i : r.indices)
            CHECK(used[i]);

        // каждая вершина исходника - не дальше ошибки (с запасом на оценку meshoptimizer) от прокси
        float worst = 0.f;
        for (const Vertex& v : grid.vertices)
        {
            float best = 1e9f;
            for (size_t t = 0; t < r.indices.size(); t += 3)
                best = std::min(best, point_triangle(v.p, grid.vertices[r.indices[t]].p, grid.vertices[r.indices[t + 1]].p, grid.vertices[r.indices[t + 2]].p));
            worst = std::max(worst, best);
        }
        CHECK(worst <= options.error * 1.5f);

        // край заперт - все вершины края (по позиции) остаются в прокси
        if (lock)
        {
            std::vector<bool> in_proxy(grid.vertices.size());
            for (xa::u16 i : r.indices)
                in_proxy[i] = true;
            const auto on_edge = [](const Vertex& v)
            {
                return v.p[0] <= 0.f || v.p[0] >= 6.f - 1e-4f || v.p[2] <= 0.f || v.p[2] >= 6.f - 1e-4f;
            };
            for (size_t i = 0; i < grid.vertices.size(); ++i)
            {
                if (!on_edge(grid.vertices[i]))
                    continue;
                bool kept = in_proxy[i];
                for (size_t j = 0; j < grid.vertices.size() && !kept; ++j) // или её двойник по шву
                    kept = in_proxy[j] && std::memcmp(grid.vertices[j].p, grid.vertices[i].p, 12) == 0;
                CHECK(kept);
            }
        }
    }
}

TEST_CASE("assets: level.b3 build, write, read, verify; same file for any thread count (net378)")
{
    const Grid grid = make_grid(20, 5.f,
        [](float x, float z)
        {
            return 0.3f * std::sin(x) * std::sin(z);
        });
    Built b{ level_file(grid), geom_file(grid) };
    parse(b);

    xa::BuildOptions options;
    options.threads = 1;
    xa::BuildStats st;
    const xa::LevelB3 one = xa::build_level_b3(b.lv, b.g, nullptr, b.level.b.size(), b.geom.b.size(), 0, options, st);
    CHECK(st.visuals == 2);
    CHECK(st.proxied == 1); // иерархия - без прокси
    CHECK(st.failed == 0);
    CHECK(st.proxy_tris < st.tris);
    REQUIRE(one.visuals.size() == 1);
    CHECK(one.visuals[0].visual == 0);
    CHECK(one.visuals[0].source == xa::B3_SOURCE_GEOM);
    CHECK(one.header.size_geom == b.geom.b.size());

    options.threads = 4;
    const xa::LevelB3 four = xa::build_level_b3(b.lv, b.g, nullptr, b.level.b.size(), b.geom.b.size(), 0, options, st);
    const std::vector<xa::u8> bytes = xa::write_level_b3(one);
    CHECK(bytes == xa::write_level_b3(four));

    xa::LevelB3 back;
    std::string error;
    REQUIRE(xa::read_level_b3({ bytes.data(), bytes.size() }, back, error));
    CHECK(back.indices == one.indices);
    CHECK(std::memcmp(&back.visuals[0], &one.visuals[0], sizeof(xa::B3ProxyVisual)) == 0);
    CHECK(xa::verify_level_b3(back, b.lv, b.g, nullptr).empty());

    // обрезанный файл и чужая версия - отказ, а не мусор
    CHECK_FALSE(xa::read_level_b3({ bytes.data(), bytes.size() - 7 }, back, error));
    std::vector<xa::u8> other = bytes;
    other[8] = 99; // B3Header::version (после заголовка чанка)
    CHECK_FALSE(xa::read_level_b3({ other.data(), other.size() }, back, error));

    // уровень поменялся (правка в игре) - запись не сходится
    Bytes changed = b.geom;
    changed.b[changed.b.size() - 2] ^= 1; // последний индекс
    Built c{ b.level, changed };
    parse(c);
    CHECK_FALSE(xa::verify_level_b3(one, c.lv, c.g, nullptr).empty());
}

namespace
{
// net392: XR_TEST_GAMEDATA без кавычек и пробелов по краям (в cmd «set X="C:\..."» оставляет кавычки в значении).
std::filesystem::path test_gamedata()
{
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    std::string s = env ? env : "";
    while (!s.empty() && (s.back() == ' ' || s.back() == '"'))
        s.pop_back();
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '"'))
        ++a;
    return s.substr(a);
}
} // namespace

TEST_CASE("assets: Zaton statics - proxies of the real level (net378)")
{
    const std::filesystem::path gamedata = test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::filesystem::path dir = gamedata / "levels" / "zaton";
    const auto read = [](const std::filesystem::path& p, std::vector<xa::u8>& out)
    {
        std::ifstream f(p, std::ios::binary | std::ios::ate);
        if (!f)
            return false;
        out.resize(size_t(f.tellg()));
        f.seekg(0);
        return bool(f.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size())));
    };
    std::vector<xa::u8> level, geom, geomx;
    if (!read(dir / "level", level) || !read(dir / "level.geom", geom) || !read(dir / "level.geomx", geomx))
    {
        MESSAGE("no level, level.geom, level.geomx in " << dir.string() << " (XR_TEST_GAMEDATA) - skipped");
        return;
    }
    std::string error;
    xa::Level lv;
    xa::Geometry g, gx;
    REQUIRE(xa::parse_level({ level.data(), level.size() }, lv, error));
    REQUIRE(xa::parse_geometry({ geom.data(), geom.size() }, g, error));
    REQUIRE(xa::parse_geometry({ geomx.data(), geomx.size() }, gx, error));
    CHECK(lv.visuals.size() == 20340);
    CHECK(lv.sector_roots.size() == 118);

    xa::BuildStats st;
    const xa::LevelB3 b3 = xa::build_level_b3(lv, g, &gx, level.size(), geom.size(), geomx.size(), {}, st);
    MESSAGE("zaton: " << st.proxied << " visuals, " << st.tris << " -> " << st.proxy_tris << " tris, " << st.seconds << " s");
    CHECK(st.failed == 0);
    CHECK(st.proxied == 7188); // normal + progressive
    const double ratio = double(st.proxy_tris) / double(st.tris);
    CHECK(ratio > 0.40); // замер B3.0: 45 % при 5 см
    CHECK(ratio < 0.50);
    CHECK(st.max_error <= 0.05f + 1e-4f);
    CHECK(xa::verify_level_b3(b3, lv, g, &gx).empty());
}

// ---------------------------------------------------------------------------------------------
// net385 (B3.4.1): текстуры - DDS, .thm, textures.b3.
namespace
{
// DDS: заголовок D3D9 (без DX10). fourcc != 0 - сжатый, иначе A8R8G8B8.
Bytes make_dds(xa::u32 w, xa::u32 h, xa::u32 mips, xa::u32 fourcc, const std::vector<xa::u8>& data)
{
    Bytes d;
    d.put(xa::u32(0x20534444)); // "DDS "
    d.put(xa::u32(124));
    d.put(xa::u32(0x1 | 0x2 | 0x4 | 0x1000 | 0x20000)); // CAPS HEIGHT WIDTH PIXELFORMAT MIPMAPCOUNT
    d.put(h);
    d.put(w);
    d.put(xa::u32(0));
    d.put(xa::u32(0));
    d.put(mips);
    for (int i = 0; i < 11; ++i)
        d.put(xa::u32(0));
    d.put(xa::u32(32)); // DDS_PIXELFORMAT
    if (fourcc)
    {
        d.put(xa::u32(0x4));
        d.put(fourcc);
        for (int i = 0; i < 5; ++i)
            d.put(xa::u32(0));
    }
    else
    {
        d.put(xa::u32(0x41)); // RGB | ALPHAPIXELS
        d.put(xa::u32(0));
        d.put(xa::u32(32));
        d.put(xa::u32(0x00ff0000));
        d.put(xa::u32(0x0000ff00));
        d.put(xa::u32(0x000000ff));
        d.put(xa::u32(0xff000000u));
    }
    d.put(xa::u32(0x1000)); // caps
    for (int i = 0; i < 4; ++i)
        d.put(xa::u32(0));
    d.b.insert(d.b.end(), data.begin(), data.end());
    return d;
}

// A8R8G8B8 w*h (один мип): тексель - в памяти B, G, R, A.
std::vector<xa::u8> bgra(xa::u32 w, xa::u32 h, const std::function<void(xa::u32 x, xa::u32 y, xa::u8* p)>& f)
{
    std::vector<xa::u8> v(size_t(w) * h * 4);
    for (xa::u32 y = 0; y < h; ++y)
        for (xa::u32 x = 0; x < w; ++x)
            f(x, y, &v[(size_t(y) * w + x) * 4]);
    return v;
}

Bytes make_thm(bool has_alpha, xa::u32 material, float weight, const char* bump)
{
    Bytes params;
    params.put(xa::u32(0));                           // fmt
    params.put(xa::u32(has_alpha ? (1u << 25) : 0u)); // flags
    for (int i = 0; i < 6; ++i)
        params.put(xa::u32(0));
    Bytes mat;
    mat.put(material);
    mat.put(weight);
    Bytes thm;
    thm.chunk(0x0812, params);
    thm.chunk(0x0816, mat);
    if (bump)
    {
        Bytes bb;
        bb.put(0.05f);
        bb.put(xa::u32(1));
        bb.put_str(bump);
        thm.chunk(0x0817, bb);
    }
    return thm;
}
} // namespace

TEST_CASE("assets: BC1/BC3 blocks, mip chain and pick (net385)")
{
    // BC1 8x8, 4 мипа: 4 блока красного (c0 = 0xF800, индексы 0), дальше - по блоку.
    std::vector<xa::u8> data;
    const auto red_block = [&]
    {
        const xa::u8 blk[8] = { 0x00, 0xF8, 0x1F, 0x00, 0, 0, 0, 0 };
        data.insert(data.end(), blk, blk + 8);
    };
    for (int i = 0; i < 4 + 1 + 1 + 1; ++i)
        red_block();
    const Bytes dds = make_dds(8, 8, 4, 0x31545844 /* DXT1 */, data);
    xa::DdsInfo info;
    std::string error;
    REQUIRE(xa::parse_dds(dds.span(), info, error));
    CHECK(info.format == xa::B3TF_BC1);
    CHECK(info.mips == 4);
    CHECK(xa::dds_pick_mip(info, 4) == 1);
    CHECK(xa::dds_pick_mip(info, 64) == 0);
    xa::DdsMip mip;
    REQUIRE(xa::dds_mip(dds.span(), info, 1, mip));
    CHECK(mip.width == 4);
    CHECK(mip.bytes.data == dds.b.data() + 128 + 32);
    std::vector<xa::u8> rgba;
    REQUIRE(xa::decode_mip(info, mip, rgba, error));
    CHECK(rgba[0] == 255);
    CHECK(rgba[1] == 0);
    CHECK(rgba[2] == 0);
    CHECK(rgba[3] == 255);

    // Цепочка не помещается в файл - ошибка, а не чтение за границей.
    const Bytes cut = make_dds(8, 8, 4, 0x31545844, std::vector<xa::u8>(data.begin(), data.end() - 8));
    CHECK_FALSE(xa::parse_dds(cut.span(), info, error));

    // BC3: альфа-блок 0/255 с индексами 0 и 1 через тексель, цвет - красный.
    std::vector<xa::u8> bc3(16);
    bc3[0] = 255, bc3[1] = 0; // a0 = 255, a1 = 0, индексы: 0 1 0 1 ... (3 бита)
    xa::u64 bits = 0;
    for (int i = 0; i < 16; ++i)
        bits |= xa::u64(i & 1) << (3 * i);
    for (int k = 0; k < 6; ++k)
        bc3[2 + k] = xa::u8(bits >> (8 * k));
    bc3[8] = 0x00, bc3[9] = 0xF8, bc3[10] = 0x1F, bc3[11] = 0x00;
    const Bytes dds3 = make_dds(4, 4, 1, 0x35545844 /* DXT5 */, bc3);
    REQUIRE(xa::parse_dds(dds3.span(), info, error));
    REQUIRE(xa::dds_mip(dds3.span(), info, 0, mip));
    REQUIRE(xa::decode_mip(info, mip, rgba, error));
    CHECK(rgba[3] == 255);
    CHECK(rgba[7] == 0);
}

TEST_CASE("assets: texture record - albedo over opaque texels, opacity, gloss from bump (net385)")
{
    // 4x4: левая половина - красная непрозрачная, правая - синяя прозрачная.
    const Bytes dds = make_dds(4, 4, 1, 0,
        bgra(4, 4,
            [](xa::u32 x, xa::u32, xa::u8* p)
            {
                p[0] = x < 2 ? 0 : 255, p[1] = 0, p[2] = x < 2 ? 255 : 0, p[3] = x < 2 ? 255 : 0;
            }));
    const Bytes bump = make_dds(4, 4, 1, 0,
        bgra(4, 4,
            [](xa::u32, xa::u32, xa::u8* p)
            {
                p[0] = 0, p[1] = 0, p[2] = 128, p[3] = 255; // R = 128 -> gloss (128/255)^2
            }));
    std::string error;
    xa::B3Texture t;

    const Bytes thm_alpha = make_thm(true, 0, 0.f, "test\\a_bump");
    REQUIRE(xa::compute_texture("test\\a", dds.span(), thm_alpha.span(), bump.span(), false, 64, t, error));
    CHECK(t.albedo[0] == doctest::Approx(1.f));
    CHECK(t.albedo[2] == doctest::Approx(0.f));
    CHECK(t.opacity == doctest::Approx(0.5f));
    CHECK(t.alpha == doctest::Approx(0.5f));
    CHECK((t.flags & xa::B3T_THM_ALPHA) != 0);
    CHECK((t.flags & xa::B3T_BUMP) != 0);
    const float g = (128.f / 255.f) * (128.f / 255.f);
    CHECK(t.gloss == doctest::Approx(g).epsilon(1e-4));
    CHECK(t.roughness == doctest::Approx(xa::roughness_from_gloss(g)));

    // Без альфы в .thm: альфа не учитывается - среднее по всем, непрозрачность 1.
    const Bytes thm_plain = make_thm(false, 2, 1.f, nullptr);
    REQUIRE(xa::compute_texture("mtl\\b", dds.span(), thm_plain.span(), {}, false, 64, t, error));
    CHECK(t.albedo[0] == doctest::Approx(0.5f));
    CHECK(t.albedo[2] == doctest::Approx(0.5f));
    CHECK(t.opacity == doctest::Approx(1.f));
    CHECK((t.flags & xa::B3T_METAL_CANDIDATE) != 0);
    CHECK(t.gloss == doctest::Approx(2.f / 255.f));
    CHECK(t.lighting == 2);

    // bump указан, файла нет - флаг, глянец по умолчанию.
    REQUIRE(xa::compute_texture("test\\a", dds.span(), thm_alpha.span(), {}, true, 64, t, error));
    CHECK((t.flags & xa::B3T_BUMP_MISSING) != 0);
}

TEST_CASE("assets: textures.b3 build, write, read, find; bump maps are not records (net385)")
{
    std::map<std::string, Bytes> files;
    const auto solid = [](xa::u8 r, xa::u8 g, xa::u8 b)
    {
        return make_dds(4, 4, 1, 0,
            bgra(4, 4,
                [=](xa::u32, xa::u32, xa::u8* p)
                {
                    p[0] = b, p[1] = g, p[2] = r, p[3] = 255;
                }));
    };
    files["wall\\w1.dds"] = solid(200, 100, 50);
    files["wall\\w1.thm"] = make_thm(false, 0, 0.f, "wall\\w1_bump");
    files["wall\\w1_bump.dds"] = solid(100, 128, 128);
    files["wall\\w1_bump#.dds"] = solid(0, 0, 0);
    files["mtl\\m1.dds"] = solid(90, 90, 90);
    files["a\\no_thm.dds"] = solid(10, 20, 30);
    files["sky\\odd_named_bump_map.dds"] = solid(1, 2, 3); // bump по .thm другой текстуры
    files["sky\\s1.dds"] = solid(5, 5, 5);
    files["sky\\s1.thm"] = make_thm(false, 0, 0.f, "sky\\odd_named_bump_map");

    std::vector<std::string> names;
    for (const auto& [path, bytes] : files)
        if (path.size() > 4 && path.compare(path.size() - 4, 4, ".dds") == 0)
            names.push_back(xa::normalize_texture_name(path));
    const xa::ReadFile read = [&](const std::string& rel, std::vector<xa::u8>& out)
    {
        const auto it = files.find(rel);
        if (it == files.end())
            return false;
        out = it->second.b;
        return true;
    };
    xa::TexturesOptions options;
    xa::TexturesStats st1, st4;
    options.threads = 1;
    const xa::TexturesB3 b1 = xa::build_textures_b3(names, read, options, st1);
    options.threads = 4;
    const xa::TexturesB3 b4 = xa::build_textures_b3(names, read, options, st4);
    CHECK(st1.records == 4); // w1, m1, no_thm, s1
    CHECK(st1.skipped_bump == 3);
    CHECK(st1.failed == 0);
    const std::vector<xa::u8> bytes1 = xa::write_textures_b3(b1), bytes4 = xa::write_textures_b3(b4);
    CHECK(bytes1 == bytes4);

    xa::TexturesB3 back;
    std::string error;
    REQUIRE(xa::read_textures_b3({ bytes1.data(), bytes1.size() }, back, error));
    const xa::B3Texture* w1 = xa::find_texture(back, "wall\\w1");
    REQUIRE(w1);
    CHECK((w1->flags & xa::B3T_BUMP) != 0);
    CHECK(w1->albedo[0] == doctest::Approx(xa::srgb_to_linear(200)));
    CHECK(xa::find_texture(back, "wall\\w1_bump") == nullptr);
    CHECK(xa::find_texture(back, "sky\\odd_named_bump_map") == nullptr);
    const xa::B3Texture* m1 = xa::find_texture(back, "mtl\\m1");
    REQUIRE(m1);
    CHECK((m1->flags & (xa::B3T_METAL_CANDIDATE | xa::B3T_NO_THM)) == (xa::B3T_METAL_CANDIDATE | xa::B3T_NO_THM));

    // Порча: записи не по порядку - ошибка чтения.
    std::vector<xa::u8> bad = bytes1;
    xa::TexturesB3 swapped = back;
    std::swap(swapped.records[0], swapped.records[1]);
    bad = xa::write_textures_b3(swapped);
    CHECK_FALSE(xa::read_textures_b3({ bad.data(), bad.size() }, back, error));
}

TEST_CASE("assets: textures of the game - known averages (net385)")
{
    const std::filesystem::path gamedata = test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::filesystem::path root = gamedata / "textures";
    const xa::ReadFile read = [&](const std::string& rel, std::vector<xa::u8>& out)
    {
        std::string generic = rel;
        std::replace(generic.begin(), generic.end(), '\\', '/');
        std::ifstream f(root / generic, std::ios::binary | std::ios::ate);
        if (!f)
            return false;
        out.resize(size_t(f.tellg()));
        f.seekg(0);
        return bool(f.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size())));
    };
    std::vector<xa::u8> probe;
    if (!read("grnd\\grnd_concrete_01.dds", probe))
    {
        MESSAGE("no grnd/grnd_concrete_01.dds in " << root.string() << " (XR_TEST_GAMEDATA) - skipped");
        return;
    }
    xa::TexturesStats st;
    const xa::TexturesB3 b3 = xa::build_textures_b3({ "grnd\\grnd_concrete_01" }, read, {}, st);
    const xa::B3Texture* t = xa::find_texture(b3, "grnd\\grnd_concrete_01");
    REQUIRE(t);
    // Разведка B3.0 (среднее по sRGB) - (0.45, 0.42, 0.35); среднее по линейному чуть выше.
    const auto srgb = [](float c)
    {
        return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
    };
    CHECK(srgb(t->albedo[0]) == doctest::Approx(0.46).epsilon(0.05));
    CHECK(srgb(t->albedo[1]) == doctest::Approx(0.43).epsilon(0.05));
    CHECK(srgb(t->albedo[2]) == doctest::Approx(0.36).epsilon(0.05));
}

// ---------------------------------------------------------------------------------------------
// net386 (B3.4.2): материалы шейдеров уровня.
TEST_CASE("assets: shader string split and class (net386)")
{
    const xa::ShaderString a = xa::split_shader_string("default/Prop\\Prop_Box,lmap#1_1,lmap#1_2");
    CHECK(a.engine == "default");
    CHECK(a.texture == "prop\\prop_box");
    CHECK(a.lightmap);
    const xa::ShaderString t = xa::split_shader_string("levels\\zaton_asfalt/terrain\\terrain_zaton,terrain\\terrain_zaton_lm");
    CHECK(t.texture == "terrain\\terrain_zaton");
    CHECK_FALSE(t.lightmap);
    CHECK(xa::split_shader_string("effects\\glow").texture.empty());

    CHECK(xa::classify_shader("default") == xa::B3M_OPAQUE);
    CHECK(xa::classify_shader("def_shaders\\def_vertex") == xa::B3M_OPAQUE);
    CHECK(xa::classify_shader("flora\\trunk_wave") == xa::B3M_OPAQUE);
    CHECK(xa::classify_shader("def_shaders\\def_aref_v") == xa::B3M_ALPHA_TEST);
    CHECK(xa::classify_shader("flora\\leaf_wave") == xa::B3M_FOLIAGE);
    CHECK(xa::classify_shader("def_shaders\\def_trans") == xa::B3M_BLEND);
    CHECK(xa::classify_shader("def_shaders\\def_objects_lod_trans") == xa::B3M_BLEND);
    CHECK(xa::classify_shader("def_shaders\\def_objects_lod") == xa::B3M_OPAQUE);
    CHECK(xa::classify_shader("selflight") == xa::B3M_EMISSIVE);
    CHECK(xa::classify_shader("levels\\zaton_earth_2") == xa::B3M_TERRAIN);
    CHECK(xa::classify_shader("effects\\waterstuden") == xa::B3M_WATER);
    CHECK(xa::classify_shader("effects\\wallmarkmult") == xa::B3M_DECAL);
    CHECK(xa::classify_shader("effects\\glow") == xa::B3M_GLOW);
    CHECK(xa::classify_shader("effects\\lightplanes") == xa::B3M_LIGHT_PLANE);
    CHECK(xa::classify_shader("details\\lod") == xa::B3M_LOD);
    CHECK(xa::classify_shader("something\\new") == xa::B3M_OTHER);
}

TEST_CASE("assets: level materials - textures.b3, source, level folder, missing; chunk round trip (net386)")
{
    const auto solid = [](xa::u8 r, xa::u8 g, xa::u8 bl)
    {
        return make_dds(4, 4, 1, 0,
            bgra(4, 4,
                [=](xa::u32, xa::u32, xa::u8* p)
                {
                    p[0] = bl, p[1] = g, p[2] = r, p[3] = 255;
                }));
    };
    std::map<std::string, Bytes> textures, level_dir;
    textures["wall\\w1.dds"] = solid(200, 100, 50);
    textures["wall\\w2.dds"] = solid(10, 20, 30); // нет в textures.b3 - по исходнику
    textures["terrain\\terrain_x.thm"] = make_thm(false, 0, 0.f, nullptr);
    level_dir["terrain\\terrain_x.dds"] = solid(90, 80, 70);
    const auto reader = [](const std::map<std::string, Bytes>& m)
    {
        return xa::ReadFile(
            [&m](const std::string& rel, std::vector<xa::u8>& out)
            {
                const auto it = m.find(rel);
                if (it == m.end())
                    return false;
                out = it->second.b;
                return true;
            });
    };
    xa::TexturesStats ts;
    xa::TexturesB3 tb3 = xa::build_textures_b3({ "wall\\w1" }, reader(textures), {}, ts);
    REQUIRE(tb3.records.size() == 1);
    tb3.records[0].metalness = 1.f; // как будто из b3_materials.ltx - должно дойти до уровня

    xa::Level level;
    level.shaders = { "", "default/wall\\w1,lmap#1_1,lmap#1_2", "def_shaders\\def_vertex/wall\\w2", "levels\\x_asfalt/terrain\\terrain_x,terrain\\terrain_x_lm",
        "levels\\x_grass/terrain\\terrain_x,terrain\\terrain_x_lm", "def_shaders\\def_aref/prop\\nothing", "effects\\glow" };
    xa::LevelB3 b3;
    xa::MaterialStats ms;
    xa::build_level_materials(level, &tb3, reader(textures), reader(level_dir), 64, b3, ms);
    REQUIRE(b3.materials.size() == 6);
    CHECK(ms.from_b3 == 1);
    CHECK(ms.from_source == 1);
    CHECK(ms.level_local == 2);
    CHECK(ms.missing == 2); // prop\nothing и glow без текстуры
    const xa::B3ShaderMaterial& w1 = b3.materials[0];
    CHECK(w1.shader == 1);
    CHECK(w1.cls == xa::B3M_OPAQUE);
    CHECK((w1.flags & xa::B3M_LIGHTMAP) != 0);
    CHECK(w1.metalness == doctest::Approx(1.f));
    CHECK(w1.texture_hash == tb3.records[0].hash);
    CHECK(std::string(xa::material_texture(b3, w1)) == "wall\\w1");
    CHECK((b3.materials[1].flags & (xa::B3M_VERTEX_LIT | xa::B3M_FROM_SOURCE)) == (xa::B3M_VERTEX_LIT | xa::B3M_FROM_SOURCE));
    CHECK(b3.materials[1].albedo[0] == doctest::Approx(xa::srgb_to_linear(10)));
    CHECK(b3.materials[2].cls == xa::B3M_TERRAIN);
    CHECK((b3.materials[2].flags & xa::B3M_LEVEL_TEXTURE) != 0);
    CHECK(b3.materials[2].texture == b3.materials[3].texture); // имя в пуле один раз
    CHECK((b3.materials[4].flags & xa::B3M_TEXTURE_MISSING) != 0);
    CHECK(b3.materials[5].cls == xa::B3M_GLOW);

    // Запись и чтение: чанк 5 цел; без материалов - чанка нет.
    b3.header.version = xa::b3_version; // уровень без прокси - только материалы
    const std::vector<xa::u8> bytes = xa::write_level_b3(b3);
    xa::LevelB3 back;
    std::string error;
    REQUIRE(xa::read_level_b3({ bytes.data(), bytes.size() }, back, error));
    REQUIRE(back.materials.size() == b3.materials.size());
    CHECK(std::memcmp(back.materials.data(), b3.materials.data(), b3.materials.size() * sizeof(xa::B3ShaderMaterial)) == 0);
    CHECK(back.material_names == b3.material_names);
    xa::Geometry empty;
    CHECK(xa::verify_level_b3(back, level, empty, nullptr).empty());
    level.shaders.push_back("default/wall\\w1"); // уровень пересобран - строк больше
    CHECK_FALSE(xa::verify_level_b3(back, level, empty, nullptr).empty());

    xa::LevelB3 no_materials = b3;
    no_materials.materials.clear();
    const std::vector<xa::u8> plain = xa::write_level_b3(no_materials);
    REQUIRE(xa::read_level_b3({ plain.data(), plain.size() }, back, error));
    CHECK(back.materials.empty());
}

// net387 (B3.4.3): правки материалов человеком - b3_materials.ltx, миниатюры PNG для отчёта.
namespace
{
xa::Span text_span(const std::string& s)
{
    return { reinterpret_cast<const xa::u8*>(s.data()), s.size() };
}
} // namespace

TEST_CASE("assets: b3_materials.ltx - masks, sections, errors (net387)")
{
    CHECK(xa::mask_match("mtl\\mtl_barrel_*", "mtl\\mtl_barrel_01"));
    CHECK(xa::mask_match("mtl\\*", "mtl\\"));
    CHECK(xa::mask_match("*_bolt?", "wpn\\wpn_ak_bolt1"));
    CHECK_FALSE(xa::mask_match("*_bolt?", "wpn\\wpn_ak_bolt12"));
    CHECK(xa::mask_match("a*b*c", "axxbyyc"));
    CHECK_FALSE(xa::mask_match("a*b*c", "axxbyy"));
    CHECK(xa::mask_match("veh\\veh_niva", "veh\\veh_niva"));
    CHECK_FALSE(xa::mask_match("veh\\veh_niva", "veh\\veh_niva_glass"));

    const std::string ltx = "\xEF\xBB\xBF; правки\r\n[metal]\r\nMTL/Mtl_Barrel_* ; маска\r\n\r\n[dielectric]\r\nmtl\\mtl_barrel_rust\r\n"
                            "[material]\r\nveh\\veh_niva_glass = roughness 0.1, albedo 0.5 0.5 0.5, opacity 0.2\r\n";
    xa::MaterialOverrides o;
    std::string error;
    REQUIRE(xa::parse_material_overrides(text_span(ltx), o, error));
    REQUIRE(o.metal.size() == 1);
    CHECK(o.metal[0].mask == "mtl\\mtl_barrel_*"); // регистр и '/' нормализованы
    CHECK(o.metal[0].line == 3);
    REQUIRE(o.dielectric.size() == 1);
    REQUIRE(o.material.size() == 1);
    const xa::MaterialRule& m = o.material[0];
    CHECK((m.has_roughness && m.has_albedo && m.has_opacity && !m.has_metalness));
    CHECK(m.roughness == doctest::Approx(0.1f));
    CHECK(m.albedo[0] == doctest::Approx(0.214f).epsilon(0.01)); // sRGB 0.5 -> линейное
    CHECK(m.opacity == doctest::Approx(0.2f));
    CHECK(o.hash != 0);

    const auto fails = [](const std::string& text, const char* expected)
    {
        xa::MaterialOverrides bad;
        std::string e;
        const bool ok = xa::parse_material_overrides(text_span(text), bad, e);
        CHECK_FALSE(ok);
        CHECK_MESSAGE(e.find(expected) != std::string::npos, e);
    };
    fails("mtl\\x\n", "outside a section");
    fails("[metals]\nmtl\\x\n", "unknown section");
    fails("[metal]\nmtl\\x = roughness 0.5\n", "only in [material]");
    fails("[material]\nmtl\\x\n", "needs");
    fails("[material]\nmtl\\x = shininess 1\n", "unknown field");
    fails("[material]\nmtl\\x = roughness 2\n", "roughness");
    fails("[material]\nmtl\\x = albedo 0.5 0.5\n", "albedo");
    fails("[material]\nmtl\\x = metalness 1 1\n", "extra");
    fails("[metal]\n\n\n = \n", "b3_materials.ltx(4)");

    // net388: заготовка, которую пишет xrAssetsBuild, - разбирается, правил нет
    xa::MaterialOverrides empty;
    REQUIRE(xa::parse_material_overrides(text_span(xa::material_overrides_template()), empty, error));
    CHECK((empty.metal.empty() && empty.dielectric.empty() && empty.material.empty()));
}

TEST_CASE("assets: b3_materials.ltx applied to textures.b3 - order, flag, unused, hash round trip (net387)")
{
    const auto solid = [](xa::u8 v)
    {
        return make_dds(4, 4, 1, 0,
            bgra(4, 4,
                [=](xa::u32, xa::u32, xa::u8* p)
                {
                    p[0] = p[1] = p[2] = v, p[3] = 255;
                }));
    };
    std::map<std::string, Bytes> files;
    for (const char* n : { "mtl\\mtl_barrel_01", "mtl\\mtl_barrel_rust", "mtl\\mtl_pipe", "wall\\w1", "veh\\veh_niva_glass" })
        files[std::string(n) + ".dds"] = solid(128);
    const xa::ReadFile read = [&](const std::string& rel, std::vector<xa::u8>& out)
    {
        const auto it = files.find(rel);
        if (it == files.end())
            return false;
        out = it->second.b;
        return true;
    };
    xa::TexturesStats ts;
    xa::TexturesB3 b3 = xa::build_textures_b3({ "mtl\\mtl_barrel_01", "mtl\\mtl_barrel_rust", "mtl\\mtl_pipe", "wall\\w1", "veh\\veh_niva_glass" }, read, {}, ts);
    REQUIRE(b3.records.size() == 5);
    CHECK(b3.header.overrides_hash == 0);

    const std::string ltx = "[material]\nveh\\veh_niva_glass = metalness 0.5, roughness 0.1\n"
                            "[dielectric]\nmtl\\mtl_barrel_rust\n"
                            "[metal]\nmtl\\mtl_barrel_*\nveh\\veh_niva_*\nmtl\\no_such_*\n";
    xa::MaterialOverrides o;
    std::string error;
    REQUIRE(xa::parse_material_overrides(text_span(ltx), o, error));
    xa::OverrideStats st;
    xa::apply_material_overrides(b3, o, st);
    CHECK(st.metal == 3);
    CHECK(st.dielectric == 1);
    CHECK(st.material == 1);
    REQUIRE(st.unused.size() == 1);
    CHECK(st.unused[0] == "8): mtl\\no_such_*");
    const auto rec = [&](const char* n)
    {
        return *xa::find_texture(b3, n);
    };
    CHECK(rec("mtl\\mtl_barrel_01").metalness == 1.f);
    CHECK(rec("mtl\\mtl_barrel_rust").metalness == 0.f);                  // [dielectric] после [metal], порядок в файле не важен
    CHECK(rec("veh\\veh_niva_glass").metalness == doctest::Approx(0.5f)); // [material] последним
    CHECK(rec("veh\\veh_niva_glass").roughness == doctest::Approx(0.1f));
    CHECK((rec("mtl\\mtl_barrel_rust").flags & xa::B3T_OVERRIDE) != 0);
    CHECK((rec("mtl\\mtl_pipe").flags & xa::B3T_OVERRIDE) == 0);
    CHECK(rec("mtl\\mtl_pipe").metalness == 0.f); // кандидат, но без правки - не металл
    CHECK((rec("wall\\w1").flags & xa::B3T_OVERRIDE) == 0);
    CHECK(b3.header.overrides_hash == o.hash);

    const std::vector<xa::u8> bytes = xa::write_textures_b3(b3);
    xa::TexturesB3 back;
    REQUIRE(xa::read_textures_b3({ bytes.data(), bytes.size() }, back, error));
    CHECK(back.header.overrides_hash == o.hash);
    CHECK(xa::find_texture(back, "mtl\\mtl_barrel_01")->metalness == 1.f);
}

TEST_CASE("assets: PNG thumbnail - signature, IHDR, chunk CRC, stored deflate; base64 (net387)")
{
    std::vector<xa::u8> rgba(3 * 2 * 4);
    for (size_t i = 0; i < rgba.size(); ++i)
        rgba[i] = xa::u8(i * 10);
    const std::vector<xa::u8> png = xa::encode_png_rgba(3, 2, rgba.data());
    const xa::u8 signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    REQUIRE(png.size() > 8 + 25 + 12);
    CHECK(std::memcmp(png.data(), signature, 8) == 0);
    const auto be = [&](size_t at)
    {
        return xa::u32(png[at]) << 24 | xa::u32(png[at + 1]) << 16 | xa::u32(png[at + 2]) << 8 | png[at + 3];
    };
    CHECK(be(8) == 13);
    CHECK(std::memcmp(&png[12], "IHDR", 4) == 0);
    CHECK(be(16) == 3);
    CHECK(be(20) == 2);
    CHECK(png[24] == 8);
    CHECK(png[25] == 6);
    // IDAT: zlib 78 01, один stored-блок: строки 2 * (1 + 12) = 26 байт, байт фильтра 0, данные как есть.
    const size_t idat = 33;
    CHECK(std::memcmp(&png[idat + 4], "IDAT", 4) == 0);
    const size_t d = idat + 8;
    CHECK(png[d] == 0x78);
    CHECK(png[d + 1] == 0x01);
    CHECK(png[d + 2] == 1); // последний блок, без сжатия
    CHECK((png[d + 3] | png[d + 4] << 8) == 26);
    CHECK((png[d + 5] | png[d + 6] << 8) == (~26 & 0xFFFF));
    CHECK(png[d + 7] == 0);
    CHECK(std::memcmp(&png[d + 8], rgba.data(), 12) == 0);
    CHECK(png[d + 20] == 0);
    // IEND: длина 0, CRC32("IEND") = AE426082
    const size_t end = png.size() - 12;
    CHECK(be(end) == 0);
    CHECK(std::memcmp(&png[end + 4], "IEND", 4) == 0);
    CHECK(be(end + 8) == 0xAE426082u);

    // Уменьшение: 5x3 -> 2x1 -> 1x1 (нечётный край - повтор последнего пикселя)
    xa::u32 w = 5, h = 3;
    std::vector<xa::u8> img(w * h * 4, 100);
    img[0] = 200;
    xa::shrink_rgba(w, h, img, 4);
    CHECK((w == 2 && h == 1));
    CHECK(img[0] == 125); // (200 + 100 * 3) / 4
    CHECK(img.size() == 2 * 4);
    xa::shrink_rgba(w, h, img, 1);
    CHECK((w == 1 && h == 1));
    xa::u32 w2 = 8, h2 = 8;
    std::vector<xa::u8> same(8 * 8 * 4, 7);
    xa::shrink_rgba(w2, h2, same, 64);
    CHECK((w2 == 8 && same.size() == 256)); // уже мало - без изменений

    CHECK(xa::base64({}).empty());
    CHECK(xa::base64({ 'M' }) == "TQ==");
    CHECK(xa::base64({ 'M', 'a' }) == "TWE=");
    CHECK(xa::base64({ 'M', 'a', 'n' }) == "TWFu");
}

// net389 (B3.3.1): деревья - прокси на уникальную сетку (окно + шейдер), стволы - упрощение с учётом масштаба.
namespace
{
Bytes tree_level_file(const Grid& g)
{
    Bytes shaders, visuals, sectors, s0, file;
    shaders.put(xa::u32(3));
    shaders.put_str("");
    shaders.put_str("flora\\trunk_wave/trees\\trees_bark_a_01");
    shaders.put_str("flora\\leaf_wave/trees\\trees_vetkagreen1");
    // экземпляр: тип, шейдер, масштаб матрицы (OGF_TREEDEF2: Fmatrix + 2 x 5 float)
    const auto tree = [&](xa::u32 id, xa::u16 shader, float scale)
    {
        Bytes v, h, gc, td;
        h.put(xa::u8(4));
        h.put(xa::u8(xa::VT_TREE_ST));
        h.put(shader);
        for (int i = 0; i < 10; ++i)
            h.put(0.f);
        gc.put(xa::u32(0)), gc.put(xa::u32(0)), gc.put(xa::u32(g.vertices.size()));
        gc.put(xa::u32(0)), gc.put(xa::u32(0)), gc.put(xa::u32(g.indices.size()));
        const float m[16] = { scale, 0, 0, 0, 0, scale, 0, 0, 0, 0, scale, 0, 10.f * id, 0, 0, 1 };
        for (float f : m)
            td.put(f);
        for (int i = 0; i < 10; ++i)
            td.put(0.5f);
        v.chunk(1, h);
        v.chunk(21, gc);
        v.chunk(12, td);
        visuals.chunk(id, v);
    };
    tree(0, 1, 1.f);
    tree(1, 1, 2.f); // та же сетка ствола, в 2 раза больше
    tree(2, 2, 1.f); // листва - та же сетка, другой шейдер: своя запись
    {
        Bytes v, h, ch;
        h.put(xa::u8(4));
        h.put(xa::u8(xa::VT_HIERARCHY));
        h.put(xa::u16(0));
        for (int i = 0; i < 10; ++i)
            h.put(0.f);
        ch.put(xa::u32(3));
        ch.put(xa::u32(0)), ch.put(xa::u32(1)), ch.put(xa::u32(2));
        v.chunk(1, h);
        v.chunk(10, ch);
        visuals.chunk(3, v);
    }
    Bytes root;
    root.put(xa::u32(3));
    s0.chunk(2, root);
    sectors.chunk(0, s0);
    file.chunk(2, shaders);
    file.chunk(3, visuals);
    file.chunk(8, sectors);
    return file;
}
} // namespace

TEST_CASE("assets: tree proxies - unique meshes, instance scale, leaf without proxy, chunks round trip (net389)")
{
    CHECK(xa::tree_kind("flora\\leaf_wave/trees\\x") == xa::B3TK_LEAF);
    CHECK(xa::tree_kind("flora\\trunk_wave/trees\\x") == xa::B3TK_TRUNK);
    CHECK(xa::tree_kind("def_shaders\\def_objects_lod/trees\\x") == xa::B3TK_OPAQUE);

    Built b;
    const Grid grid = make_grid(32, 8.f,
        [](float x, float z)
        {
            return 0.3f * std::sin(x * 1.3f) * std::cos(z * 0.9f);
        });
    b.level = tree_level_file(grid);
    b.geom = geom_file(grid);
    parse(b);
    REQUIRE(b.lv.visuals.size() == 4);
    CHECK(b.lv.visuals[1].has_tree_xform);
    CHECK(xa::tree_scale(b.lv.visuals[1]) == doctest::Approx(2.f));
    CHECK(xa::tree_scale(b.lv.visuals[3]) == 1.f); // не дерево

    xa::BuildOptions options;
    xa::BuildStats st;
    xa::LevelB3 b3 = xa::build_level_b3(b.lv, b.g, nullptr, 0, 0, 0, options, st);
    CHECK(b3.visuals.empty()); // статики нет
    CHECK(st.failed == 0);
    REQUIRE(b3.trees.size() == 2);
    const xa::B3TreeProxy& trunk = b3.trees[0];
    const xa::B3TreeProxy& leaf = b3.trees[1];
    CHECK(trunk.kind == xa::B3TK_TRUNK);
    CHECK(trunk.shader == 1);
    CHECK(trunk.instances == 2);
    CHECK(trunk.max_scale == doctest::Approx(2.f));
    CHECK(trunk.index_count > 0);
    CHECK(trunk.index_count < trunk.icount);
    CHECK(trunk.error <= options.proxy.error * 1.001f); // в мире, с масштабом 2
    CHECK(leaf.kind == xa::B3TK_LEAF);
    CHECK(leaf.index_count == 0); // крона - как есть (net391)
    CHECK(leaf.instances == 1);
    CHECK(st.trees[xa::B3TK_TRUNK].tris == 2u * (grid.indices.size() / 3));
    CHECK(st.trees[xa::B3TK_TRUNK].proxy_tris == 2u * (trunk.index_count / 3));
    CHECK(st.trees[xa::B3TK_LEAF].proxy_tris == st.trees[xa::B3TK_LEAF].tris);

    // Ошибка в координатах модели меньше, чем у сетки без масштаба: прокси при масштабе 1 - грубее.
    xa::LevelB3 one = xa::build_level_b3(b.lv, b.g, nullptr, 0, 0, 0, options, st);
    CHECK(one.trees[0].index_count == trunk.index_count); // сборка повторяется
    {
        xa::ProxyOptions po;
        xa::ProxyResult coarse;
        REQUIRE(xa::build_proxy(b.g.vb[0], b.g.ib[0], { 0, 0, xa::u32(grid.vertices.size()), 0, 0, xa::u32(grid.indices.size()), true }, po, coarse));
        CHECK(coarse.indices.size() <= trunk.index_count);
    }

    // Запись и чтение; проверка против уровня.
    b3.header.version = xa::b3_version;
    const std::vector<xa::u8> bytes = xa::write_level_b3(b3);
    xa::LevelB3 back;
    std::string error;
    REQUIRE(xa::read_level_b3({ bytes.data(), bytes.size() }, back, error));
    REQUIRE(back.trees.size() == 2);
    CHECK(std::memcmp(back.trees.data(), b3.trees.data(), 2 * sizeof(xa::B3TreeProxy)) == 0);
    CHECK(back.tree_indices == b3.tree_indices);
    CHECK(back.tree_vertices.empty());
    CHECK(xa::verify_level_b3(back, b.lv, b.g, nullptr).empty());

    // Уровень изменился: экземпляр ствола стал листвой - сеток столько же, экземпляров у ствола меньше.
    Built changed = b;
    changed.lv.visuals[1].shader = 2;
    CHECK_FALSE(xa::verify_level_b3(back, changed.lv, changed.g, nullptr).empty());
    // Индекс прокси вне вершин окна - ошибка проверки.
    back.tree_indices[trunk.index_offset] = xa::u16(grid.vertices.size());
    CHECK_FALSE(xa::verify_level_b3(back, b.lv, b.g, nullptr).empty());
    // Пул испорчен - чтение не проходит.
    std::vector<xa::u8> cut = bytes;
    cut.resize(cut.size() - 2);
    CHECK_FALSE(xa::read_level_b3({ cut.data(), cut.size() }, back, error));
}

// net390 (B3.3.2): маска тени на ЦП, подбор ошибки стволов по маске, сжатый PNG с палитрой.
TEST_CASE("assets: shadow mask - quad from above, alpha test, compare; UV of tree vertices (net390)")
{
    xa::MaskMesh quad;
    quad.positions = { 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 1 };
    quad.uvs = { 0, 0, 1, 0, 0, 1, 1, 1 };
    quad.indices = { 0, 2, 1, 1, 2, 3 };
    const float down[3] = { 0.f, -1.f, 0.f };
    const xa::MaskFrame f = xa::mask_frame(quad, down, 64);
    CHECK(f.width == 64);
    CHECK(f.height == 64);
    std::vector<xa::u8> full, half, empty;
    xa::rasterize_mask(f, quad, full);
    const size_t covered = size_t(std::count(full.begin(), full.end(), 1));
    CHECK(covered >= 61u * 61u); // поле в пиксель по краям
    CHECK(covered <= 63u * 63u);
    // Альфа 2x1: левая половина непрозрачна, правая - прозрачна (ниже порога 200).
    xa::AlphaMap alpha = xa::alpha_from_rgba(2, 1, { 0, 0, 0, 255, 0, 0, 0, 199 });
    xa::MaskMesh leaf = quad;
    leaf.alpha = &alpha;
    xa::rasterize_mask(f, leaf, half);
    const double leaf_covered = double(std::count(half.begin(), half.end(), 1)); // net390: Approx - double (C4244)
    CHECK(leaf_covered == doctest::Approx(double(covered) / 2.0).epsilon(0.05));
    // Сравнение: то же - 0; пусто - всё пропало; половина - мягко и жёстко около 50 %.
    const xa::MaskDiff same = xa::compare_masks(f, full, full, 4);
    CHECK(same.hard == 0.f);
    CHECK(same.soft == 0.f);
    CHECK(same.coverage == 1.f);
    empty.assign(full.size(), 0);
    const xa::MaskDiff gone = xa::compare_masks(f, full, empty, 4);
    CHECK(gone.hard == 1.f);
    CHECK(gone.soft == doctest::Approx(1.f));
    CHECK(gone.coverage == 0.f);
    const xa::MaskDiff part = xa::compare_masks(f, full, half, 4);
    CHECK(part.hard == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(part.coverage == doctest::Approx(0.5f).epsilon(0.05));
    // Треугольник в плоскости YZ: свет вдоль X - тень целиком, свет в его плоскости (ребром) - тени нет.
    xa::MaskMesh edge;
    edge.positions = { 0, 0, 0, 0, 1, 0, 0, 0, 1 };
    edge.indices = { 0, 1, 2 };
    const float along_x[3] = { 1.f, 0.f, 0.f };
    const float in_plane[3] = { 0.f, -0.7071f, 0.7071f };
    std::vector<xa::u8> m;
    xa::rasterize_mask(xa::mask_frame(edge, along_x, 32), edge, m);
    CHECK(std::count(m.begin(), m.end(), 1) > 32 * 32 / 4);
    xa::rasterize_mask(xa::mask_frame(edge, in_plane, 32), edge, m);
    CHECK(std::count(m.begin(), m.end(), 1) == 0);
    CHECK(xa::sun_directions().size() == 3);
    for (const auto& d : xa::sun_directions())
        CHECK(d[1] < -0.5f); // светит вниз

    // UV вершины дерева: short4, 1/2048 (consts tree-шейдеров).
    std::vector<xa::u8> bytes(32);
    const std::int16_t s[4] = { 2048, -1024, 7, 0 };
    std::memcpy(bytes.data() + 24, s, 8);
    xa::VertexBuffer vb;
    vb.count = 1, vb.stride = 32, vb.uv_offset = 24, vb.uv_type = 7, vb.data = bytes.data();
    float uv[2];
    REQUIRE(xa::vertex_uv(vb, 0, 1.f / 2048.f, uv));
    CHECK(uv[0] == 1.f);
    CHECK(uv[1] == -0.5f);
    vb.uv_type = 0xFF;
    CHECK_FALSE(xa::vertex_uv(vb, 0, 1.f, uv));
}

TEST_CASE("assets: tree trunk proxy - thin branch keeps its shadow (error refined by mask) (net390)")
{
    // Ветка: труба радиусом 3 см, длиной 1 м (24 стороны x 40 колец) - при 5 см схлопывается в линию.
    Grid tube;
    const int sides = 24, rings = 40;
    for (int r = 0; r <= rings; ++r)
        for (int k = 0; k <= sides; ++k)
        {
            const float a = 6.2831853f * float(k % sides) / float(sides);
            tube.vertices.push_back({
                { 0.03f * std::cos(a), 1.f * float(r) / float(rings), 0.03f * std::sin(a) },
                { float(k) / float(sides), float(r) / float(rings) }
            });
        }
    for (int r = 0; r < rings; ++r)
        for (int k = 0; k < sides; ++k)
        {
            const xa::u16 a = xa::u16(r * (sides + 1) + k), b2 = xa::u16(a + 1), c = xa::u16(a + sides + 1), d = xa::u16(c + 1);
            tube.indices.insert(tube.indices.end(), { a, c, b2, b2, c, d });
        }
    Built b;
    b.level = tree_level_file(tube);
    b.geom = geom_file(tube);
    parse(b);
    xa::BuildOptions options;
    xa::BuildStats st;
    const xa::LevelB3 b3 = xa::build_level_b3(b.lv, b.g, nullptr, 0, 0, 0, options, st);
    REQUIRE(b3.trees.size() == 2);
    const xa::B3TreeProxy& trunk = b3.trees[0];
    const xa::BuildStats::Tree& t = st.trees[xa::B3TK_TRUNK];
    CHECK(t.refined + t.rejected == 1); // 5 см не прошли по маске
    if (trunk.index_count)
    {
        CHECK(trunk.shadow_diff <= xa::u16(options.tree_shadow_tolerance * 10000.f));
        CHECK(trunk.error < options.proxy.error);
    }
    // Без подбора (допуск 100 %) - 5 см, и маска ветки почти пропадает.
    xa::BuildOptions loose = options;
    loose.tree_shadow_tolerance = 1.f;
    xa::BuildStats st2;
    const xa::LevelB3 coarse = xa::build_level_b3(b.lv, b.g, nullptr, 0, 0, 0, loose, st2);
    CHECK(st2.trees[xa::B3TK_TRUNK].refined == 0);
    CHECK(coarse.trees[0].shadow_diff > xa::u16(options.tree_shadow_tolerance * 10000.f));
    CHECK(coarse.trees[0].index_count > 0);
}

TEST_CASE("assets: zlib fixed Huffman and indexed PNG - header, Adler-32, size (net390)")
{
    std::vector<xa::u8> zeros(65536, 0);
    const std::vector<xa::u8> z = xa::zlib_compress(zeros);
    REQUIRE(z.size() > 6);
    CHECK(z[0] == 0x78);
    CHECK(z[1] == 0x01);
    CHECK(z.size() < 1000); // повторы - ссылками LZ77
    const xa::u32 adler = xa::u32(z[z.size() - 4]) << 24 | xa::u32(z[z.size() - 3]) << 16 | xa::u32(z[z.size() - 2]) << 8 | z[z.size() - 1];
    CHECK(adler == ((65536u % 65521u) << 16 | 1u));   // a = 1, b = 65536 * 1 mod 65521
    CHECK(xa::zlib_compress({}).size() == 2 + 2 + 4); // заголовок, пустой блок (10 бит), Adler-32

    std::vector<xa::u8> px(40 * 30, 1);
    const std::vector<xa::u8> png = xa::encode_png_indexed(40, 30, px.data(), { 0xFFFFFF, 0x202020 });
    REQUIRE(png.size() > 8 + 25 + 18);
    CHECK(std::memcmp(&png[12], "IHDR", 4) == 0);
    CHECK(png[24] == 8);
    CHECK(png[25] == 3); // палитра
    CHECK(std::memcmp(&png[37], "PLTE", 4) == 0);
    CHECK(png[36] == 6); // 2 цвета x 3 байта
    CHECK(png[41] == 0xFF);
    CHECK(png[44] == 0x20);
}

// net392 (B3.5.1): части OGF и meshes.b3.
namespace
{
// Часть скелетной модели: вершины vertBoned1W (CS-номер 1) или 2W, индексы сетки, SWI (полное окно + грубое).
Bytes ogf_part(xa::u8 type, const Grid& g, xa::u32 vertex_format, bool swi, const char* texture, const char* shader)
{
    Bytes part, h, t, v, i, s;
    h.put(xa::u8(4));
    h.put(type);
    h.put(xa::u16(0));
    for (int k = 0; k < 10; ++k)
        h.put(0.f);
    t.put_str(texture);
    t.put_str(shader);
    v.put(vertex_format);
    v.put(xa::u32(g.vertices.size()));
    for (const Vertex& x : g.vertices)
    {
        const float zero3[3] = { 0, 0, 0 };
        if (vertex_format == 2) // vertBoned2W: m0 m1 P N T B w u v
        {
            v.put(xa::u16(0)), v.put(xa::u16(1));
            v.put(x.p), v.put(zero3), v.put(zero3), v.put(zero3);
            v.put(0.5f), v.put(x.uv);
        }
        else // vertBoned1W: P N T B u v matrix
        {
            v.put(x.p), v.put(zero3), v.put(zero3), v.put(zero3);
            v.put(x.uv), v.put(xa::u32(0));
        }
    }
    // индексы: в начале - 3 «чужих» треугольника (окно SWI начинается дальше), затем сетка
    i.put(xa::u32(9 + g.indices.size()));
    for (int k = 0; k < 9; ++k)
        i.put(xa::u16(k % 3));
    for (xa::u16 x : g.indices)
        i.put(x);
    part.chunk(1, h);
    part.chunk(2, t);
    part.chunk(3, v);
    part.chunk(4, i);
    if (swi)
    {
        for (int k = 0; k < 4; ++k)
            s.put(xa::u32(0));
        s.put(xa::u32(2));
        s.put(xa::u32(9)), s.put(xa::u16(g.indices.size() / 3)), s.put(xa::u16(g.vertices.size()));
        s.put(xa::u32(9)), s.put(xa::u16(g.indices.size() / 6)), s.put(xa::u16(g.vertices.size()));
        part.chunk(6, s);
    }
    return part;
}

Bytes ogf_model(const std::vector<Bytes>& parts)
{
    Bytes model, h, kids;
    h.put(xa::u8(4));
    h.put(xa::u8(10)); // MT_SKELETON_RIGID, своей геометрии нет
    h.put(xa::u16(0));
    for (int k = 0; k < 10; ++k)
        h.put(0.f);
    for (size_t k = 0; k < parts.size(); ++k)
        kids.chunk(xa::u32(k), parts[k]);
    model.chunk(1, h);
    model.chunk(9, kids);
    return model;
}
} // namespace

TEST_CASE("assets: OGF parts - vertex formats, SWI window, children order, unknown format skipped (net392)")
{
    const Grid grid = make_grid(16, 2.f,
        [](float x, float z)
        {
            return 0.2f * std::sin(x * 3.f) * std::cos(z * 2.f);
        });
    const Bytes model = ogf_model({ ogf_part(4, grid, 1, true, "act\\act_test", "models\\model"),
        ogf_part(5, grid, 2, false, "wpn\\wpn_test", "models\\model_aref"), ogf_part(5, grid, 3 * 0x12071980u, false, "x", "y") }); // NL - не читается
    std::vector<xa::OgfPart> parts;
    xa::u32 skipped = 0;
    std::string error;
    REQUIRE(xa::parse_ogf(model.span(), parts, skipped, error));
    REQUIRE(parts.size() == 2);
    CHECK(skipped == 1);
    const xa::OgfPart& a = parts[0];
    CHECK(a.type == 4);
    CHECK(a.texture == "act\\act_test");
    CHECK(a.shader == "models\\model");
    CHECK(a.vb.stride == 60);
    CHECK(a.window.ibase == 9);
    CHECK(a.window.icount == grid.indices.size());
    CHECK(a.swi_count == 2);
    CHECK(a.lowest_tris == grid.indices.size() / 6);
    float p[3], uv[2];
    xa::vertex_position(a.vb, 5, p);
    CHECK(p[0] == grid.vertices[5].p[0]);
    CHECK(p[1] == grid.vertices[5].p[1]);
    REQUIRE(xa::vertex_uv(a.vb, 5, 1.f, uv));
    CHECK(uv[0] == grid.vertices[5].uv[0]);
    const xa::OgfPart& b2 = parts[1];
    CHECK(b2.vb.stride == 64);
    CHECK(b2.window.ibase == 0); // без SWI - все индексы
    CHECK(b2.window.icount == grid.indices.size() + 9);
    xa::vertex_position(b2.vb, 7, p);
    CHECK(p[2] == grid.vertices[7].p[2]);
    CHECK(xa::normalize_model_name("Actors/Stalker_Hero/STALKER_hero_1.OGF") == "actors\\stalker_hero\\stalker_hero_1");

    // Испорченный: индекс за вершинами, обрезанные вершины.
    Grid broken = grid;
    broken.indices[0] = xa::u16(grid.vertices.size() + 3);
    CHECK_FALSE(xa::parse_ogf(ogf_model({ ogf_part(5, broken, 1, false, "t", "s") }).span(), parts, skipped, error));
    Bytes cut = ogf_part(5, grid, 1, false, "t", "s");
    cut.b.resize(cut.b.size() / 2);
    CHECK_FALSE(xa::parse_ogf(cut.span(), parts, skipped, error));
}

TEST_CASE("assets: meshes.b3 - build, find, write, read, verify; same file for any thread count (net392)")
{
    const Grid grid = make_grid(16, 2.f,
        [](float x, float z)
        {
            return 0.2f * std::sin(x * 3.f) * std::cos(z * 2.f);
        });
    std::map<std::string, Bytes> files;
    files["dynamics\\test\\m1.ogf"] =
        ogf_model({ ogf_part(4, grid, 1, true, "act\\act_test", "models\\model"), ogf_part(5, grid, 2, false, "wpn\\wpn_test", "models\\model") });
    files["actors\\a.ogf"] = ogf_model({ ogf_part(5, grid, 1, false, "act\\act_a", "models\\model") });
    files["bad.ogf"].b = { 1, 2, 3 };
    const xa::ReadFile read = [&](const std::string& rel, std::vector<xa::u8>& out)
    {
        const auto it = files.find(rel);
        if (it == files.end())
            return false;
        out = it->second.b;
        return true;
    };
    const xa::ReadFile no_textures = [](const std::string&, std::vector<xa::u8>&)
    {
        return false;
    };
    xa::MeshesOptions options;
    options.threads = 1;
    xa::MeshesStats st;
    const xa::MeshesB3 b3 = xa::build_meshes_b3({ "dynamics\\test\\m1", "actors\\a", "bad", "missing" }, read, no_textures, options, st);
    CHECK(st.models == 2);
    CHECK(st.failed == 2);
    CHECK(st.errors.size() == 2);
    REQUIRE(b3.parts.size() == 3);
    CHECK(st.parts == 3);
    CHECK(std::string(xa::mesh_name(b3, b3.parts[0].model)) == "actors\\a"); // по возрастанию пути
    const xa::B3MeshPart* swi = xa::find_mesh_part(b3, "dynamics\\test\\m1", 0);
    REQUIRE(swi);
    CHECK((swi->flags & xa::B3MP_SWI) != 0);
    CHECK(swi->ibase == 9);
    CHECK(swi->index_count > 0);
    CHECK(swi->index_count < swi->icount);
    CHECK(swi->shadow_diff <= xa::u16(options.shadow_tolerance * 10000.f));
    CHECK(std::string(xa::mesh_name(b3, swi->texture)) == "act\\act_test");
    REQUIRE(xa::find_mesh_part(b3, "dynamics\\test\\m1", 1));
    CHECK(xa::find_mesh_part(b3, "dynamics\\test\\m1", 2) == nullptr);
    CHECK(xa::find_mesh_part(b3, "nothing", 0) == nullptr);
    CHECK(st.proxy_tris < st.tris);

    const std::vector<xa::u8> bytes = xa::write_meshes_b3(b3);
    xa::MeshesB3 back;
    std::string error;
    REQUIRE(xa::read_meshes_b3({ bytes.data(), bytes.size() }, back, error));
    CHECK(back.parts.size() == 3);
    CHECK(std::memcmp(back.parts.data(), b3.parts.data(), 3 * sizeof(xa::B3MeshPart)) == 0);
    CHECK(back.indices == b3.indices);
    CHECK(xa::verify_meshes_b3(back, read).empty());

    options.threads = 4;
    xa::MeshesStats st4;
    CHECK(xa::write_meshes_b3(xa::build_meshes_b3({ "bad", "actors\\a", "dynamics\\test\\m1" }, read, no_textures, options, st4)) == bytes);

    // Модель поменялась - проверка ловит; испорченный пул - не читается.
    Grid moved = grid;
    moved.vertices[3].p[1] += 0.5f;
    files["actors\\a.ogf"] = ogf_model({ ogf_part(5, moved, 1, false, "act\\act_a", "models\\model") });
    CHECK_FALSE(xa::verify_meshes_b3(back, read).empty());
    std::vector<xa::u8> cut = bytes;
    cut.resize(cut.size() - 3);
    CHECK_FALSE(xa::read_meshes_b3({ cut.data(), cut.size() }, back, error));
}
