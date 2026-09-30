// net378 (B3.1, doc/assets_plan.md): конвейер ресурсов - прокси статики (utils/xrAssets).
// Синтетика - всегда; уровень игры - если задан XR_TEST_GAMEDATA (распакованная gamedata ЗП,
// как у test_null_models): levels/zaton.
#include "tests.h"

#include "utils/xrAssets/LevelB3.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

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
    void put_str(const char* s) { b.insert(b.end(), s, s + std::strlen(s) + 1); }
    void chunk(xa::u32 id, const Bytes& body)
    {
        put(id);
        put(xa::u32(body.b.size()));
        b.insert(b.end(), body.b.begin(), body.b.end());
    }
    xa::Span span() const { return { b.data(), b.size() }; }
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
    const auto vertex = [&](int x, int z, int side) {
        int& slot = id[(z * (n + 1) + x) * 2 + side];
        if (slot < 0)
        {
            const float fx = size * x / n, fz = size * z / n;
            slot = int(g.vertices.size());
            g.vertices.push_back({ { fx, h(fx, fz), fz }, { float(side), 0.f } });
        }
        return xa::u16(slot);
    };
    for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x)
        {
            const int side = x % 2; // шов по чётным столбцам
            const xa::u16 a = vertex(x, z, side), b = vertex(x + 1, z, side), c = vertex(x, z + 1, side),
                          d = vertex(x + 1, z + 1, side);
            g.indices.insert(g.indices.end(), { a, c, b, b, c, d });
        }
    return g;
}

Bytes geom_file(const Grid& g)
{
    Bytes vb, ib, file;
    vb.put(xa::u32(1));
    // D3DVERTEXELEMENT9: позиция FLOAT3, UV FLOAT2 (usage TEXCOORD = 5), конец
    const xa::u8 decl[3][8] = { { 0, 0, 0, 0, 2, 0, 0, 0 }, { 0, 0, 12, 0, 1, 0, 5, 0 }, { 0xFF, 0, 0, 0, 17, 0, 0, 0 } };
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
    const auto sub = [](const float* x, const float* y, float* r) { r[0] = x[0] - y[0], r[1] = x[1] - y[1], r[2] = x[2] - y[2]; };
    const auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    float ab[3], ac[3], ap[3], bp[3], cp[3], q[3];
    sub(b, a, ab), sub(c, a, ac), sub(p, a, ap);
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    const auto at = [&](const float* base, float u, const float* e1, float v, const float* e2) {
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
    const Grid grid = make_grid(16, 4.f, [](float, float) { return 0.f; });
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
    const Grid grid = make_grid(24, 6.f, [](float x, float z) { return 0.2f * std::sin(x * 1.3f) * std::cos(z * 0.9f); });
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
                best = std::min(best, point_triangle(v.p, grid.vertices[r.indices[t]].p,
                                          grid.vertices[r.indices[t + 1]].p, grid.vertices[r.indices[t + 2]].p));
            worst = std::max(worst, best);
        }
        CHECK(worst <= options.error * 1.5f);

        // край заперт - все вершины края (по позиции) остаются в прокси
        if (lock)
        {
            std::vector<bool> in_proxy(grid.vertices.size());
            for (xa::u16 i : r.indices)
                in_proxy[i] = true;
            const auto on_edge = [](const Vertex& v) {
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
    const Grid grid = make_grid(20, 5.f, [](float x, float z) { return 0.3f * std::sin(x) * std::sin(z); });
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

TEST_CASE("assets: Zaton statics - proxies of the real level (net378)")
{
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    if (!env || !*env)
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::filesystem::path dir = std::filesystem::path(env) / "levels" / "zaton";
    const auto read = [](const std::filesystem::path& p, std::vector<xa::u8>& out) {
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
        MESSAGE("no levels/zaton in XR_TEST_GAMEDATA - skipped");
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
