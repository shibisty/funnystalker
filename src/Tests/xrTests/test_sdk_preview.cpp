// net1403: xrPreview (просмотр моделей SDK) - разбор .ogf/.omf, скелет, поза, скиннинг, C-граница.
//
// Модели собираются здесь же по байтам и пишутся во временный каталог: тест не зависит от ресурсов игры
// и от xrCore (как и сама библиотека), поэтому подключает doctest напрямую, а не tests.h.
// Раскладки чанков - по ogf.cpp; ожидаемые числа посчитаны руками и в комментариях у проверок.
#include "doctest/doctest.h"

#include "Apps/xrPreview/ogf.h"
#include "Apps/xrPreview/xrPreview.h"
#include "Apps/xrPreview/xrp_reader.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;

struct blob
{
    std::vector<uint8_t> d;

    template <typename T>
    blob& put(T v)
    {
        const size_t at = d.size();
        d.resize(at + sizeof(T));
        std::memcpy(d.data() + at, &v, sizeof(T));
        return *this;
    }

    blob& f3(float x, float y, float z)
    {
        return put(x).put(y).put(z);
    }

    blob& str(const std::string& s)
    {
        d.insert(d.end(), s.begin(), s.end());
        d.push_back(0);
        return *this;
    }

    blob& zeros(size_t n)
    {
        d.insert(d.end(), n, uint8_t(0));
        return *this;
    }

    blob& raw(const blob& b)
    {
        d.insert(d.end(), b.d.begin(), b.d.end());
        return *this;
    }

    blob& chunk(uint32_t id, const blob& body)
    {
        put(id).put(uint32_t(body.d.size()));
        return raw(body);
    }
};

// --- части файла ------------------------------------------------------------

blob header(uint8_t version = 4, uint8_t type = xrp::MT_SKELETON_RIGID)
{
    blob b;
    b.put(version).put(type).put(uint16_t(0));
    b.f3(-1.f, -2.f, -3.f).f3(4.f, 5.f, 6.f); // габарит
    b.f3(0.f, 0.f, 0.f).put(1.f);             // сфера
    return b;
}

struct bone_spec
{
    std::string name, parent;
    float tx = 0.f, ty = 0.f, tz = 0.f;
};

blob bone_names(const std::vector<bone_spec>& bones)
{
    blob b;
    b.put(uint32_t(bones.size()));
    for (const auto& s : bones)
        b.str(s.name).str(s.parent).zeros(60);
    return b;
}

blob ik_data(const std::vector<bone_spec>& bones)
{
    blob b;
    for (const auto& s : bones)
    {
        b.put(uint32_t(1)).str("default_object").zeros(112).zeros(72).zeros(4);
        b.f3(0.f, 0.f, 0.f).f3(s.tx, s.ty, s.tz); // поворот привязки, перенос
        b.zeros(4).zeros(12);
    }
    return b;
}

constexpr uint32_t FVF = 0x12071980;

// Вершина по таблице раскладок из ogf.cpp. bones/weights - как в файле: для 2 связей один вес (второй кости),
// для 3 - два, для 4 - три.
blob vertex(int links, float px, float py, float pz, float nx, float ny, float nz, float u, float v, const std::vector<uint16_t>& bones = { 0 },
    const std::vector<float>& weights = {})
{
    static const int strides[5] = { 0, 60, 64, 70, 76 };
    blob b;
    b.zeros(size_t(strides[links]));
    auto at = [&b](size_t offset, const void* src, size_t n)
    {
        std::memcpy(b.d.data() + offset, src, n);
    };
    const float p[3] = { px, py, pz }, n[3] = { nx, ny, nz }, uv[2] = { u, v };
    if (links == 1)
    {
        const uint32_t bone = bones[0];
        at(0, p, 12), at(12, n, 12), at(48, uv, 8), at(56, &bone, 4);
    }
    else
    {
        const size_t ids = size_t(links) * 2;
        at(0, bones.data(), ids);
        at(ids, p, 12), at(ids + 12, n, 12);
        const size_t w_at = links == 2 ? 52 : (links == 3 ? 54 : 56);
        at(w_at, weights.data(), weights.size() * 4);
        at(w_at + weights.size() * 4, uv, 8);
    }
    return b;
}

blob part(const std::string& texture, uint32_t vertex_type, const std::vector<blob>& verts, const std::vector<uint16_t>& indices)
{
    blob tex;
    tex.str(texture).str("models\\model");
    blob v;
    v.put(vertex_type).put(uint32_t(verts.size()));
    for (const auto& one : verts)
        v.raw(one);
    blob i;
    i.put(uint32_t(indices.size()));
    for (uint16_t x : indices)
        i.put(x);
    blob b;
    b.chunk(xrp::OGF_TEXTURE, tex).chunk(xrp::OGF_VERTICES, v).chunk(xrp::OGF_INDICES, i);
    return b;
}

blob children(const std::vector<blob>& parts)
{
    blob b;
    for (size_t i = 0; i < parts.size(); ++i)
        b.chunk(uint32_t(i), parts[i]);
    return b;
}

// Дорожка кости в анимации. rot: 4 int16 на ключ (один ключ - поворот постоянный, флаг flRKeyAbsent).
// t16/t8: 3 числа на ключ (пусто - переноса по ключам нет, только init).
struct track_spec
{
    std::vector<int16_t> rot{ 0, 0, 0, 32767 };
    std::vector<int16_t> t16;
    std::vector<int8_t> t8;
    float size[3] = { 0.f, 0.f, 0.f };
    float init[3] = { 0.f, 0.f, 0.f };
};

struct motion_spec
{
    std::string name;
    uint32_t flags = 0;
    uint32_t frames = 1;
    std::vector<track_spec> tracks; // в порядке костей раздела
};

blob sm_params(const std::vector<std::string>& bones, const std::vector<motion_spec>& motions, uint32_t first_index = 0)
{
    blob b;
    b.put(uint16_t(4)).put(uint16_t(1)).str("body").put(uint16_t(bones.size()));
    for (size_t i = 0; i < bones.size(); ++i)
        b.str(bones[i]).put(uint32_t(first_index + i));
    b.put(uint16_t(motions.size()));
    for (size_t i = 0; i < motions.size(); ++i)
    {
        b.str(motions[i].name).put(motions[i].flags).put(uint16_t(0)).put(uint16_t(i)).zeros(16);
        b.put(uint32_t(0)); // меток нет
    }
    return b;
}

blob motion_body(const motion_spec& m)
{
    blob b;
    b.str(m.name).put(m.frames);
    for (const auto& t : m.tracks)
    {
        const bool rot_absent = t.rot.size() == 4; // один ключ на всю анимацию
        const bool t_keys = !t.t16.empty() || !t.t8.empty();
        uint8_t flags = 0;
        if (t_keys)
            flags |= xrp::flTKeyPresent;
        if (rot_absent)
            flags |= xrp::flRKeyAbsent;
        if (!t.t16.empty())
            flags |= xrp::flTKey16IsBit;
        b.put(flags);
        if (!rot_absent)
            b.put(uint32_t(0)); // crc
        for (int16_t k : t.rot)
            b.put(k);
        if (t_keys)
        {
            b.put(uint32_t(0)); // crc
            for (int16_t k : t.t16)
                b.put(k);
            for (int8_t k : t.t8)
                b.put(k);
            b.f3(t.size[0], t.size[1], t.size[2]);
        }
        b.f3(t.init[0], t.init[1], t.init[2]);
    }
    return b;
}

blob motions_chunk(const std::vector<motion_spec>& motions)
{
    blob count;
    count.put(uint32_t(motions.size()));
    blob b;
    b.chunk(0, count);
    for (size_t i = 0; i < motions.size(); ++i)
        b.chunk(uint32_t(i + 1), motion_body(motions[i]));
    return b;
}

// --- файлы ------------------------------------------------------------------

fs::path temp_root()
{
    static const fs::path root = []
    {
        fs::path p = fs::temp_directory_path() / ("xrp_tests_" + std::to_string(std::rand()) + "_" + std::to_string(uintptr_t(&p) & 0xffff));
        fs::remove_all(p);
        fs::create_directories(p);
        return p;
    }();
    return root;
}

// Каждому файлу своё имя: библиотека держит общий кеш прочитанных файлов по пути.
std::string write_file(const blob& b, const std::string& relative = "")
{
    static int counter = 0;
    const fs::path path = temp_root() / (relative.empty() ? "m" + std::to_string(++counter) + ".ogf" : relative);
    fs::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.d.data()), std::streamsize(b.d.size()));
    f.close();
    return path.string();
}

const std::vector<bone_spec> two_bones = {
    { "Root", "" },
    { "Spine", "ROOT", 0.f, 1.f, 0.f }
};

// Простая модель: два треугольника на кости spine, одна связь.
blob simple_model(const std::vector<bone_spec>& bones = two_bones)
{
    const std::vector<blob> verts = {
        vertex(1, 0.f, 1.5f, 0.f, 0.f, 0.f, 1.f, 0.25f, 0.75f, { 1 }),
        vertex(1, 1.f, 1.5f, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f, { 1 }),
        vertex(1, 0.f, 2.5f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, { 1 }),
        vertex(1, 1.f, 2.5f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, { 1 }),
    };
    blob b;
    b.chunk(xrp::OGF_HEADER, header());
    b.chunk(xrp::OGF_S_BONE_NAMES, bone_names(bones));
    b.chunk(xrp::OGF_S_IKDATA, ik_data(bones));
    b.chunk(xrp::OGF_CHILDREN, children({ part("act\\act_stalker", 1 * FVF, verts, { 0, 1, 2, 2, 1, 3 }) }));
    return b;
}

bool load(xrp::model& m, const blob& b, std::string* error = nullptr)
{
    std::string e;
    const bool ok = m.load(write_file(b), "", e);
    if (error)
        *error = e;
    return ok;
}

struct geometry
{
    std::vector<float> p, n, uv;
    std::vector<uint16_t> idx;
};

geometry fetch_geometry(xrp_model id, int mesh = 0)
{
    geometry g;
    const int vc = xrp_vertex_count(id, mesh), ic = xrp_index_count(id, mesh);
    g.p.resize(size_t(vc) * 3), g.n.resize(size_t(vc) * 3), g.uv.resize(size_t(vc) * 2), g.idx.resize(size_t(ic));
    REQUIRE(xrp_mesh_geometry(id, mesh, g.p.data(), g.n.data(), g.uv.data(), g.idx.data()) == 1);
    return g;
}

doctest::Approx approx(float v)
{
    return doctest::Approx(v).epsilon(0.001).scale(1.0);
}
} // namespace

// --- чтение чанков ----------------------------------------------------------

TEST_CASE("sdk preview: reader - chunks are found, a compressed or lying chunk is refused (net1403)")
{
    blob body;
    body.put(uint32_t(7));
    blob file;
    file.chunk(5, body).chunk(9 | xrp::COMPRESS_MARK, body).chunk(11, body);

    xrp::reader r(file.d.data(), file.d.size()), out;
    REQUIRE(r.find_chunk(11, out));
    CHECK(out.r_u32() == 7);
    CHECK_FALSE(r.find_chunk(9, out)); // сжатый не разжимаем
    CHECK_FALSE(r.find_chunk(12, out));
    CHECK(r.has_chunk(5));

    std::vector<std::pair<uint32_t, xrp::reader>> all;
    r.enumerate(all);
    REQUIRE(all.size() == 2); // сжатый пропущен
    CHECK(all[0].first == 5);
    CHECK(all[1].first == 11);

    // Заголовок обещает больше, чем есть в файле: дальше не идём, за границу не читаем.
    blob lying;
    lying.put(uint32_t(5)).put(uint32_t(1000)).put(uint32_t(1));
    xrp::reader bad(lying.d.data(), lying.d.size());
    CHECK_FALSE(bad.find_chunk(5, out));
}

TEST_CASE("sdk preview: reader - reading past the end gives zeros and a flag, not a crash (net1403)")
{
    const uint8_t bytes[3] = { 1, 2, 3 };
    xrp::reader r(bytes, sizeof(bytes));
    CHECK(r.r_u16() == 0x0201);
    CHECK(r.ok());
    CHECK(r.r_u32() == 0);
    CHECK_FALSE(r.ok());
    CHECK(r.eof());

    xrp::reader unterminated(bytes, sizeof(bytes));
    CHECK(unterminated.r_stringZ().size() == 3);
    CHECK_FALSE(unterminated.ok());

    xrp::reader skip(bytes, sizeof(bytes));
    skip.advance(4);
    CHECK_FALSE(skip.ok());
    CHECK(skip.left() == 0);
}

// --- математика -------------------------------------------------------------

TEST_CASE("sdk preview: math - 4x3 inverse, quaternion matrix and slerp (net1403)")
{
    xrp::mat a, inv, product;
    a.setHPB(0.7f, -0.3f, 1.1f);
    a.translate_over({ 3.f, -4.f, 5.f });
    REQUIRE(inv.invert(a));
    product.mul_43(a, inv);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            CHECK(product.m[i][j] == approx(i == j ? 1.f : 0.f));

    xrp::mat zero{}, fallback;
    CHECK_FALSE(fallback.invert(zero)); // вырожденная - единичная вместо падения
    CHECK(fallback._11 == 1.f);
    CHECK(fallback._44 == 1.f);

    // Четверть оборота вокруг Y: ось X уходит в +Z (так считает Fmatrix::mk_xform движка).
    const float s = std::sqrt(0.5f);
    xrp::mat rot;
    rot.mk_xform({ 0.f, s, 0.f, s }, { 10.f, 0.f, 0.f });
    xrp::vec3 out;
    rot.transform_tiny(out, { 1.f, 0.f, 0.f });
    CHECK(out.x == approx(10.f));
    CHECK(out.y == approx(0.f));
    CHECK(out.z == approx(1.f));
    rot.transform_dir(out, { 1.f, 0.f, 0.f });
    CHECK(out.x == approx(0.f));

    const xrp::quat q0{ 0.f, 0.f, 0.f, 1.f }, q1{ 0.f, s, 0.f, s };
    xrp::quat q;
    q.slerp(q0, q1, 0.f);
    CHECK(q.w == approx(1.f));
    q.slerp(q0, q1, 1.f);
    CHECK(q.y == approx(s));
    q.slerp(q0, q1, 0.5f); // 45 градусов: sin и cos от 22.5
    CHECK(q.y == approx(0.382683f));
    CHECK(q.w == approx(0.923880f));
    // Противоположный по знаку кватернион - тот же поворот: идём короткой дугой, а не через пол-оборота.
    q.slerp(q0, { 0.f, -s, 0.f, -s }, 0.5f);
    CHECK(std::fabs(q.y) == approx(0.382683f));
    CHECK(q.w == approx(0.923880f));
}

// --- разбор модели ----------------------------------------------------------

TEST_CASE("sdk preview: rigid model - header, bones, texture, vertices and indices (net1403)")
{
    xrp::model m;
    std::string error;
    REQUIRE_MESSAGE(load(m, simple_model(), &error), error);

    CHECK(m.bb_min().x == -1.f);
    CHECK(m.bb_max().z == 6.f);

    REQUIRE(m.bones().size() == 2);
    CHECK(m.bones()[0].name == "root"); // имена приводятся к нижнему регистру
    CHECK(m.bones()[0].parent == 0xffff);
    CHECK(m.bones()[1].name == "spine");
    CHECK(m.bones()[1].parent == 0); // родитель "ROOT" найден без учёта регистра
    CHECK(m.bones()[1].bind._42 == 1.f);
    CHECK(m.bones()[1].m2b._42 == approx(-1.f)); // модель -> кость: обратный перенос

    REQUIRE(m.meshes().size() == 1);
    const xrp::mesh& part0 = m.meshes()[0];
    CHECK(part0.texture == "act\\act_stalker");
    CHECK(part0.shader == "models\\model");
    REQUIRE(part0.verts.size() == 4);
    CHECK(part0.verts[0].p.y == 1.5f);
    CHECK(part0.verts[0].n.z == 1.f);
    CHECK(part0.verts[0].uv.x == 0.25f);
    CHECK(part0.verts[0].uv.y == 0.75f);
    CHECK(part0.verts[0].bone[0] == 1);
    CHECK(part0.verts[0].weight[0] == 1.f);
    CHECK(part0.indices == std::vector<uint16_t>{ 0, 1, 2, 2, 1, 3 });
    CHECK(m.motions().empty());
}

TEST_CASE("sdk preview: vertex layouts for 1-4 links, both spellings of the vertex type (net1403)")
{
    // {множитель от 0x12071980, просто число связей} - движок принимает оба.
    const uint32_t types[4][2] = {
        { 1 * FVF, 1 },
        { 2 * FVF, 2 },
        { 4 * FVF, 3 },
        { 5 * FVF, 4 }
    };
    const std::vector<bone_spec> bones = {
        { "b0",   "" },
        { "b1", "b0" },
        { "b2", "b1" },
        { "b3", "b2" }
    };

    for (int links = 1; links <= 4; ++links)
        for (int spelling = 0; spelling < 2; ++spelling)
        {
            CAPTURE(links);
            CAPTURE(spelling);
            std::vector<uint16_t> ids = { 3, 2, 1, 0 };
            ids.resize(size_t(links));
            std::vector<float> weights = { 0.5f, 0.25f, 0.125f };
            weights.resize(size_t(links - 1));
            const blob v = vertex(links, 1.f, 2.f, 3.f, 0.f, 1.f, 0.f, 0.5f, 0.125f, ids, weights);

            blob b;
            b.chunk(xrp::OGF_HEADER, header(4, xrp::MT_SKELETON_ANIM));
            b.chunk(xrp::OGF_S_BONE_NAMES, bone_names(bones));
            b.chunk(xrp::OGF_CHILDREN, children({ part("t", types[links - 1][spelling], { v, v, v }, { 0, 1, 2 }) }));

            xrp::model m;
            std::string error;
            REQUIRE_MESSAGE(load(m, b, &error), error);
            const xrp::vertex& out = m.meshes()[0].verts[2];
            CHECK(out.p.x == 1.f);
            CHECK(out.p.z == 3.f);
            CHECK(out.n.y == 1.f);
            CHECK(out.uv.x == 0.5f);
            CHECK(out.uv.y == 0.125f);
            for (int i = 0; i < links; ++i)
                CHECK(out.bone[i] == 3 - i);

            float sum = 0.f;
            for (float w : out.weight)
                sum += w;
            CHECK(sum == approx(1.f)); // последний вес - остаток до единицы
            if (links == 2)
            {
                CHECK(out.weight[0] == 0.5f); // в файле записан вес ВТОРОЙ кости
                CHECK(out.weight[1] == 0.5f);
            }
            if (links == 4)
            {
                CHECK(out.weight[2] == 0.125f);
                CHECK(out.weight[3] == 0.125f);
            }
        }
}

TEST_CASE("sdk preview: broken references are neutralised - bone and triangle out of range (net1403)")
{
    const std::vector<blob> verts = {
        vertex(2, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, { 0, 99 }, { 0.25f }), // второй кости нет
        vertex(1, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, { 0 }),
    };
    // Вершины разного шага в одной части не живут; собираем две части.
    blob b;
    b.chunk(xrp::OGF_HEADER, header());
    b.chunk(xrp::OGF_S_BONE_NAMES, bone_names(two_bones));
    b.chunk(xrp::OGF_CHILDREN,
        children({
            part("a", 2, { verts[0], verts[0], verts[0] }, { 0, 1, 2, 0, 1, 7 }), // второй треугольник смотрит мимо вершин
            part("b", 1, { verts[1], verts[1], verts[1] }, { 0, 1, 2 }),
        }));

    xrp::model m;
    REQUIRE(load(m, b));
    REQUIRE(m.meshes().size() == 2);
    const xrp::vertex& v = m.meshes()[0].verts[0];
    CHECK(v.bone[1] == 0);
    CHECK(v.weight[1] == 0.f);
    CHECK(v.weight[0] == 0.75f);
    CHECK(m.meshes()[0].indices == std::vector<uint16_t>{ 0, 1, 2, 0, 0, 0 }); // вырожденный вместо чужой памяти
}

TEST_CASE("sdk preview: a bad file is an error message, not a crash (net1403)")
{
    xrp::model m;
    std::string error;

    CHECK_FALSE(m.load((temp_root() / "no_such_file.ogf").string(), "", error));
    CHECK_FALSE(error.empty());

    SUBCASE("not an ogf")
    {
        blob b;
        b.str("just some text, definitely not a model");
        CHECK_FALSE(load(m, b, &error));
        CHECK_FALSE(error.empty());
    }
    SUBCASE("format version 3")
    {
        blob b;
        b.chunk(xrp::OGF_HEADER, header(3));
        CHECK_FALSE(load(m, b, &error));
        CHECK(error.find('3') != std::string::npos);
    }
    SUBCASE("not a skeletal model")
    {
        blob b;
        b.chunk(xrp::OGF_HEADER, header(4, 0));
        CHECK_FALSE(load(m, b, &error));
    }
    SUBCASE("no bones / absurd bone count / truncated bone list")
    {
        blob none;
        none.chunk(xrp::OGF_HEADER, header());
        CHECK_FALSE(load(m, none, &error));

        blob count;
        count.put(uint32_t(100000));
        blob absurd;
        absurd.chunk(xrp::OGF_HEADER, header()).chunk(xrp::OGF_S_BONE_NAMES, count);
        xrp::model m2;
        CHECK_FALSE(load(m2, absurd, &error));

        blob cut;
        cut.put(uint32_t(3)).str("a").str("");
        blob truncated;
        truncated.chunk(xrp::OGF_HEADER, header()).chunk(xrp::OGF_S_BONE_NAMES, cut);
        xrp::model m3;
        CHECK_FALSE(load(m3, truncated, &error));
    }
    SUBCASE("no parts")
    {
        blob b;
        b.chunk(xrp::OGF_HEADER, header()).chunk(xrp::OGF_S_BONE_NAMES, bone_names(two_bones));
        CHECK_FALSE(load(m, b, &error));
    }
    SUBCASE("every part is broken")
    {
        const blob v = vertex(1, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f);
        blob lying_vertices; // обещано 1000 вершин, лежит одна
        lying_vertices.put(uint32_t(1)).put(uint32_t(1000)).raw(v);
        blob broken;
        broken.chunk(xrp::OGF_VERTICES, lying_vertices);

        blob b;
        b.chunk(xrp::OGF_HEADER, header()).chunk(xrp::OGF_S_BONE_NAMES, bone_names(two_bones));
        b.chunk(xrp::OGF_CHILDREN,
            children({
                broken,
                part("unknown vertex type", 77, { v, v, v }, { 0, 1, 2 }),
                part("indices not a multiple of 3", 1, { v, v, v }, { 0, 1 }),
            }));
        CHECK_FALSE(load(m, b, &error));
        CHECK_FALSE(error.empty());
    }
    SUBCASE("index count that overflows 32 bits when doubled")
    {
        // 0x80000001 делится на 3, а умноженное на 2 в u32 даёт 2: проверка длины должна это пережить.
        const blob v = vertex(1, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f);
        blob vb;
        vb.put(uint32_t(1)).put(uint32_t(3)).raw(v).raw(v).raw(v);
        blob ib;
        ib.put(uint32_t(0x80000001u)).put(uint16_t(0)).put(uint16_t(1)).put(uint16_t(2));
        blob huge;
        huge.chunk(xrp::OGF_VERTICES, vb).chunk(xrp::OGF_INDICES, ib);

        blob b;
        b.chunk(xrp::OGF_HEADER, header()).chunk(xrp::OGF_S_BONE_NAMES, bone_names(two_bones));
        b.chunk(xrp::OGF_CHILDREN, children({ huge }));
        CHECK_FALSE(load(m, b, &error));
    }
}

TEST_CASE("sdk preview: one broken part does not cancel the model (net1403)")
{
    const blob v = vertex(1, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f);
    blob b;
    b.chunk(xrp::OGF_HEADER, header()).chunk(xrp::OGF_S_BONE_NAMES, bone_names(two_bones));
    b.chunk(xrp::OGF_CHILDREN,
        children({
            part("broken", 77, { v, v, v }, { 0, 1, 2 }),
            part("good", 1, { v, v, v }, { 0, 1, 2 }),
        }));
    xrp::model m;
    REQUIRE(load(m, b));
    REQUIRE(m.meshes().size() == 1);
    CHECK(m.meshes()[0].texture == "good");
}

// --- анимации и поза --------------------------------------------------------

namespace
{
blob animated_model(const std::vector<motion_spec>& motions, const std::vector<bone_spec>& bones = two_bones, uint32_t first_index = 0)
{
    std::vector<std::string> names;
    for (const auto& s : bones)
        names.push_back(s.name);
    blob b = simple_model(bones);
    b.chunk(xrp::OGF_S_SMPARAMS, sm_params(names, motions, first_index));
    b.chunk(xrp::OGF_S_MOTIONS, motions_chunk(motions));
    return b;
}

// Корень сдвинут на (2,0,0), spine стоит в своей привязке (0,1,0): вся модель уезжает на 2 по X.
motion_spec shift_motion(const std::string& name = "Shift", uint32_t flags = 0)
{
    motion_spec m;
    m.name = name;
    m.flags = flags;
    m.frames = 1;
    m.tracks.resize(2);
    m.tracks[0].init[0] = 2.f;
    m.tracks[1].init[1] = 1.f;
    return m;
}
} // namespace

TEST_CASE("sdk preview: rest pose leaves vertices where the file put them (net1403)")
{
    const xrp_model id = xrp_load(write_file(simple_model()).c_str(), nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());

    geometry g = fetch_geometry(id);
    CHECK(g.p[0] == approx(0.f));
    CHECK(g.p[1] == approx(1.5f));
    CHECK(g.p[10] == approx(2.5f));
    CHECK(g.n[2] == approx(1.f));
    CHECK(g.uv[0] == 0.25f);
    CHECK(g.idx == std::vector<uint16_t>{ 0, 1, 2, 2, 1, 3 });

    CHECK(xrp_pose(id, 5, 1.f) == 1); // анимаций нет - поза покоя
    g = fetch_geometry(id);
    CHECK(g.p[1] == approx(1.5f));
    xrp_free(id);
}

TEST_CASE("sdk preview: motion moves the whole hierarchy, names are lower case, loop flag (net1403)")
{
    const blob b = animated_model({ shift_motion("Shift"), shift_motion("Once", 1u << 1) });
    const xrp_model id = xrp_load(write_file(b).c_str(), nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());

    REQUIRE(xrp_motion_count(id) == 2);
    char name[32];
    CHECK(xrp_motion_name(id, 0, name, sizeof(name)) == 6);
    CHECK(std::string(name) == "shift");
    CHECK(xrp_motion_frames(id, 0) == 1);
    CHECK(xrp_motion_length(id, 0) == approx(1.f / 30.f));
    CHECK(xrp_motion_loops(id, 0) == 1);
    CHECK(xrp_motion_loops(id, 1) == 0); // esmStopAtEnd

    REQUIRE(xrp_pose(id, 0, 0.f) == 1);
    geometry g = fetch_geometry(id);
    CHECK(g.p[0] == approx(2.f));  // было 0, корень уехал на 2
    CHECK(g.p[1] == approx(1.5f)); // по высоте не изменилось: spine в своей привязке
    CHECK(g.p[3] == approx(3.f));
    CHECK(g.n[2] == approx(1.f));

    REQUIRE(xrp_pose(id, -1, 0.f) == 1); // обратно в покой
    g = fetch_geometry(id);
    CHECK(g.p[0] == approx(0.f));
    xrp_free(id);
}

TEST_CASE("sdk preview: rotation keys are interpolated and time wraps around (net1403)")
{
    // Одна кость, два кадра: без поворота и четверть оборота вокруг Y. Вершина (1,0,0) идёт к (0,0,1).
    const std::vector<bone_spec> one = {
        { "root", "" }
    };
    const int16_t s = int16_t(std::lround(std::sqrt(0.5) * 32767.0));
    motion_spec turn;
    turn.name = "turn";
    turn.frames = 2;
    turn.tracks.resize(1);
    turn.tracks[0].rot = { 0, 0, 0, 32767, 0, s, 0, s };

    const blob v = vertex(1, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, { 0 });
    blob b;
    b.chunk(xrp::OGF_HEADER, header(4, xrp::MT_SKELETON_ANIM));
    b.chunk(xrp::OGF_S_BONE_NAMES, bone_names(one));
    b.chunk(xrp::OGF_CHILDREN, children({ part("t", 1, { v, v, v }, { 0, 1, 2 }) }));
    b.chunk(xrp::OGF_S_SMPARAMS, sm_params({ "root" }, { turn }));
    b.chunk(xrp::OGF_S_MOTIONS, motions_chunk({ turn }));

    const xrp_model id = xrp_load(write_file(b).c_str(), nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());
    REQUIRE(xrp_motion_count(id) == 1);
    const float frame = 1.f / 30.f;
    CHECK(xrp_motion_length(id, 0) == approx(2.f * frame));

    xrp_pose(id, 0, 0.f);
    geometry g = fetch_geometry(id);
    CHECK(g.p[0] == approx(1.f));
    CHECK(g.p[2] == approx(0.f));

    xrp_pose(id, 0, 0.5f * frame); // половина кадра - 45 градусов
    g = fetch_geometry(id);
    CHECK(g.p[0] == approx(0.707107f));
    CHECK(g.p[2] == approx(0.707107f));
    CHECK(g.n[0] == approx(0.707107f)); // нормаль поворачивается вместе с вершиной

    xrp_pose(id, 0, 1.25f * frame); // второй ключ и четверть пути обратно к первому (зацикливание)
    g = fetch_geometry(id);
    CHECK(g.p[0] == approx(std::sin(0.25f * 1.5707963f)));
    CHECK(g.p[2] == approx(std::cos(0.25f * 1.5707963f)));

    // Время за длиной и отрицательное заворачиваются: +2 длины и -2 длины дают ту же позу.
    xrp_pose(id, 0, 0.5f * frame + 4.f * frame);
    g = fetch_geometry(id);
    CHECK(g.p[0] == approx(0.707107f));
    xrp_pose(id, 0, 0.5f * frame - 4.f * frame);
    g = fetch_geometry(id);
    CHECK(g.p[0] == approx(0.707107f));
    xrp_free(id);
}

TEST_CASE("sdk preview: translation keys, 16 and 8 bit (net1403)")
{
    for (int bits : { 16, 8 })
    {
        CAPTURE(bits);
        motion_spec slide;
        slide.name = "slide";
        slide.frames = 2;
        slide.tracks.resize(2);
        // t = ключ * size + init: кадр 0 - (1,0,0), кадр 1 - (2,0,0)
        if (bits == 16)
            slide.tracks[0].t16 = { 0, 0, 0, 100, 0, 0 };
        else
            slide.tracks[0].t8 = { 0, 0, 0, 100, 0, 0 };
        slide.tracks[0].size[0] = 0.01f;
        slide.tracks[0].init[0] = 1.f;
        slide.tracks[1].init[1] = 1.f;

        const xrp_model id = xrp_load(write_file(animated_model({ slide })).c_str(), nullptr);
        REQUIRE_MESSAGE(id != 0, xrp_last_error());
        REQUIRE(xrp_motion_count(id) == 1);

        xrp_pose(id, 0, 0.f);
        CHECK(fetch_geometry(id).p[0] == approx(1.f));
        xrp_pose(id, 0, 0.5f / 30.f);
        CHECK(fetch_geometry(id).p[0] == approx(1.5f));
        xrp_free(id);
    }
}

TEST_CASE("sdk preview: motions of a foreign skeleton or damaged motions are dropped, the model stays (net1403)")
{
    SUBCASE("bone list of another skeleton")
    {
        blob b = simple_model();
        b.chunk(xrp::OGF_S_SMPARAMS, sm_params({ "root", "spine", "extra" }, { shift_motion() }));
        b.chunk(xrp::OGF_S_MOTIONS, motions_chunk({ shift_motion() }));
        xrp::model m;
        REQUIRE(load(m, b));
        CHECK(m.motions().empty());
    }
    SUBCASE("bone index far outside the skeleton")
    {
        // Индекс кости из файла - размер таблицы: 0xFFFFFFFF раньше писал мимо памяти.
        xrp::model m;
        REQUIRE(load(m, animated_model({ shift_motion() }, two_bones, 0xFFFFFFFFu)));
        CHECK(m.motions().empty());
        xrp::model m2;
        REQUIRE(load(m2, animated_model({ shift_motion() }, two_bones, 0x7FFFFFF0u)));
        CHECK(m2.motions().empty());
    }
    SUBCASE("keys cut short")
    {
        motion_spec lying = shift_motion("lying");
        lying.frames = 100000; // ключей в файле на один кадр
        lying.tracks[0].rot = { 0, 0, 0, 32767, 0, 0, 0, 32767 };
        xrp::model m;
        REQUIRE(load(m, animated_model({ lying, shift_motion("good") })));
        REQUIRE(m.motions().size() == 1);
        CHECK(m.motions()[0].name == "good");
    }
    SUBCASE("unknown version of motion parameters")
    {
        blob params;
        params.put(uint16_t(9));
        blob b = simple_model();
        b.chunk(xrp::OGF_S_SMPARAMS, params);
        xrp::model m;
        REQUIRE(load(m, b));
        CHECK(m.motions().empty());
    }
}

TEST_CASE("sdk preview: external .omf by reference, meshes root given or found from the path (net1403)")
{
    blob omf;
    omf.chunk(xrp::OGF_S_SMPARAMS, sm_params({ "root", "spine" }, { shift_motion("walk") }));
    omf.chunk(xrp::OGF_S_MOTIONS, motions_chunk({ shift_motion("walk") }));

    SUBCASE("comma separated list, root found as the 'meshes' folder above the model")
    {
        write_file(omf, "game1/Meshes/anims/walk.omf");
        blob refs;
        refs.str("anims\\missing, anims\\walk ,anims\\*.omf");
        blob b = simple_model();
        b.chunk(xrp::OGF_S_MOTION_REFS, refs);
        const std::string path = write_file(b, "game1/Meshes/actors/hero/hero.ogf");

        xrp::model m;
        std::string error;
        REQUIRE_MESSAGE(m.load(path, "", error), error);
        REQUIRE(m.motions().size() == 1);
        CHECK(m.motions()[0].name == "walk");
    }
    SUBCASE("counted list, explicit root")
    {
        write_file(omf, "game2/somewhere/anims/walk.omf");
        blob refs;
        refs.put(uint32_t(2)).str("anims\\walk").str("anims\\nothing");
        blob b = simple_model();
        b.chunk(xrp::OGF_S_MOTION_REFS2, refs);
        const std::string path = write_file(b, "game2/models/hero.ogf");

        xrp::model without_root;
        std::string error;
        REQUIRE(without_root.load(path, "", error));
        CHECK(without_root.motions().empty()); // каталога meshes над моделью нет

        const xrp_model id = xrp_load(path.c_str(), (temp_root() / "game2" / "somewhere").string().c_str());
        REQUIRE_MESSAGE(id != 0, xrp_last_error());
        CHECK(xrp_motion_count(id) == 1);
        xrp_free(id);
    }
}

// --- C-граница --------------------------------------------------------------

TEST_CASE("sdk preview: C API - failed load gives 0 and a reason, success clears the reason (net1403)")
{
    CHECK(xrp_load(nullptr, nullptr) == 0);
    CHECK(std::strlen(xrp_last_error()) > 0);
    CHECK(xrp_load("", nullptr) == 0);
    CHECK(xrp_load((temp_root() / "absent.ogf").string().c_str(), nullptr) == 0);
    CHECK(std::strlen(xrp_last_error()) > 0);

    const xrp_model id = xrp_load(write_file(simple_model()).c_str(), nullptr);
    REQUIRE(id != 0);
    CHECK(std::strlen(xrp_last_error()) == 0);
    xrp_free(id);
}

TEST_CASE("sdk preview: C API - unknown handle and index answer 0 everywhere (net1403)")
{
    const xrp_model id = xrp_load(write_file(animated_model({ shift_motion() })).c_str(), nullptr);
    REQUIRE(id != 0);

    float six[6] = { 9.f, 9.f, 9.f, 9.f, 9.f, 9.f };
    REQUIRE(xrp_bbox(id, six) == 1);
    CHECK(six[0] == -1.f);
    CHECK(six[5] == 6.f);
    CHECK(xrp_bbox(id, nullptr) == 0);
    CHECK(xrp_mesh_count(id) == 1);
    CHECK(xrp_bone_count(id) == 2);
    CHECK(xrp_vertex_count(id, 0) == 4);
    CHECK(xrp_index_count(id, 0) == 6);

    for (int mesh : { -1, 1, 1000 })
    {
        CHECK(xrp_vertex_count(id, mesh) == 0);
        CHECK(xrp_index_count(id, mesh) == 0);
        CHECK(xrp_mesh_texture(id, mesh, nullptr, 0) == 0);
        CHECK(xrp_mesh_geometry(id, mesh, nullptr, nullptr, nullptr, nullptr) == 0);
    }
    for (int motion : { -1, 1, 1000 })
    {
        CHECK(xrp_motion_name(id, motion, nullptr, 0) == 0);
        CHECK(xrp_motion_frames(id, motion) == 0);
        CHECK(xrp_motion_length(id, motion) == 0.f);
        CHECK(xrp_motion_loops(id, motion) == 0);
    }
    CHECK(xrp_mesh_geometry(id, 0, nullptr, nullptr, nullptr, nullptr) == 1); // ничего не просили - не падает

    xrp_free(id);
    xrp_free(id); // повторное освобождение безопасно
    for (xrp_model dead : { id, xrp_model(0), xrp_model(0xfffffff0u) })
    {
        CHECK(xrp_bbox(dead, six) == 0);
        CHECK(xrp_mesh_count(dead) == 0);
        CHECK(xrp_bone_count(dead) == 0);
        CHECK(xrp_motion_count(dead) == 0);
        CHECK(xrp_vertex_count(dead, 0) == 0);
        CHECK(xrp_pose(dead, 0, 0.f) == 0);
        CHECK(xrp_mesh_geometry(dead, 0, six, nullptr, nullptr, nullptr) == 0);
    }
}

TEST_CASE("sdk preview: C API - string buffer contract (net1403)")
{
    const xrp_model id = xrp_load(write_file(simple_model()).c_str(), nullptr);
    REQUIRE(id != 0);
    const std::string expected = "act\\act_stalker";
    const int need = int(expected.size()) + 1;

    CHECK(xrp_mesh_texture(id, 0, nullptr, 0) == need); // замер
    char exact[64];
    std::memset(exact, 'x', sizeof(exact));
    CHECK(xrp_mesh_texture(id, 0, exact, sizeof(exact)) == need);
    CHECK(expected == exact);

    char tiny[5];
    std::memset(tiny, 'x', sizeof(tiny));
    CHECK(xrp_mesh_texture(id, 0, tiny, 4) == need); // не влезло: обрезано, с нулём, вернулась нужная длина
    CHECK(std::string(tiny) == "act");
    CHECK(tiny[4] == 'x'); // за размер буфера не пишем

    char one[1] = { 'x' };
    CHECK(xrp_mesh_texture(id, 0, one, 1) == need);
    CHECK(one[0] == 0);
    xrp_free(id);
}

TEST_CASE("sdk preview: C API - two models are independent, the same file can be loaded twice (net1403)")
{
    const std::string path = write_file(animated_model({ shift_motion() }));
    const xrp_model a = xrp_load(path.c_str(), nullptr);
    const xrp_model b = xrp_load(path.c_str(), nullptr);
    REQUIRE(a != 0);
    REQUIRE(b != 0);
    CHECK(a != b);

    xrp_pose(a, 0, 0.f);
    CHECK(fetch_geometry(a).p[0] == approx(2.f));
    CHECK(fetch_geometry(b).p[0] == approx(0.f)); // поза своя у каждой

    xrp_free(a); // общий буфер файла жив, пока жива вторая модель
    xrp_pose(b, 0, 0.f);
    CHECK(fetch_geometry(b).p[0] == approx(2.f));
    xrp_free(b);

    const xrp_model c = xrp_load(path.c_str(), nullptr);
    REQUIRE(c != 0);
    CHECK(c != a);
    CHECK(c != b); // номера не переиспользуются: старый дескриптор не попадёт в чужую модель
    xrp_free(c);
}

TEST_CASE("sdk preview: skinning - weights that do not add up to one are normalised (net1403)")
{
    // Две связи, второй кости в скелете нет: остаётся вес 0.75 на корне. Без нормализации модель «сжалась» бы.
    const blob v = vertex(2, 4.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, { 0, 99 }, { 0.25f });
    blob b;
    b.chunk(xrp::OGF_HEADER, header(4, xrp::MT_SKELETON_ANIM));
    b.chunk(xrp::OGF_S_BONE_NAMES, bone_names(two_bones));
    b.chunk(xrp::OGF_S_IKDATA, ik_data(two_bones));
    b.chunk(xrp::OGF_CHILDREN, children({ part("t", 2, { v, v, v }, { 0, 1, 2 }) }));
    b.chunk(xrp::OGF_S_SMPARAMS, sm_params({ "root", "spine" }, { shift_motion() }));
    b.chunk(xrp::OGF_S_MOTIONS, motions_chunk({ shift_motion() }));

    const xrp_model id = xrp_load(write_file(b).c_str(), nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());
    CHECK(fetch_geometry(id).p[0] == approx(4.f));
    xrp_pose(id, 0, 0.f);
    CHECK(fetch_geometry(id).p[0] == approx(6.f)); // 4 + сдвиг 2, а не (4 + 2) * 0.75
    xrp_free(id);
}

// --- данные для рисования на GPU (net1404) -----------------------------------

namespace
{
// Часть с окнами детализации (OGF_SWIDATA): {смещение в индексах, число треугольников, число вершин}.
struct window_spec
{
    uint32_t offset;
    uint16_t triangles, vertices;
};

blob progressive_part(const std::vector<blob>& verts, const std::vector<uint16_t>& indices, const std::vector<window_spec>& windows)
{
    blob b = part("pm", 1, verts, indices);
    blob swi;
    swi.zeros(16).put(uint32_t(windows.size()));
    for (const auto& w : windows)
        swi.put(w.offset).put(w.triangles).put(w.vertices);
    return b.chunk(xrp::OGF_SWIDATA, swi);
}

blob model_with(const std::vector<blob>& parts, const std::vector<bone_spec>& bones = two_bones)
{
    blob b;
    b.chunk(xrp::OGF_HEADER, header(4, xrp::MT_SKELETON_ANIM));
    b.chunk(xrp::OGF_S_BONE_NAMES, bone_names(bones));
    b.chunk(xrp::OGF_S_IKDATA, ik_data(bones));
    b.chunk(xrp::OGF_CHILDREN, children(parts));
    return b;
}
} // namespace

TEST_CASE("sdk preview: progressive part draws only its most detailed window (net1404)")
{
    const blob v = vertex(1, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f);
    const std::vector<blob> verts = { v, v, v, v };
    // В списке два уровня: грубый (один треугольник, с начала) и подробный (два, со смещения 3).
    const std::vector<uint16_t> indices = { 0, 1, 2, 0, 1, 3, 1, 2, 3 };

    SUBCASE("first window is taken")
    {
        xrp::model m;
        REQUIRE(load(m,
            model_with({
                progressive_part(verts, indices, { { 3, 2, 4 }, { 0, 1, 3 } }
                  )
        })));
        CHECK(m.meshes()[0].indices == std::vector<uint16_t>{ 0, 1, 3, 1, 2, 3 });
        CHECK(m.meshes()[0].verts.size() == 4);
    }
    SUBCASE("a window outside the list leaves the list as it is")
    {
        xrp::model m;
        REQUIRE(load(m,
            model_with({
                progressive_part(verts, indices, { { 6, 5, 4 } }
                  )
        })));
        CHECK(m.meshes()[0].indices.size() == 9);
        xrp::model empty;
        REQUIRE(load(empty, model_with({ progressive_part(verts, indices, {}) })));
        CHECK(empty.meshes()[0].indices.size() == 9);
    }
}

TEST_CASE("sdk preview: GPU data - rest vertices, bones and weights that add up to one (net1404)")
{
    const std::vector<blob> verts = {
        vertex(2, 4.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, { 0, 1 }, { 0.25f }),
        vertex(2, 5.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, { 0, 99 }, { 0.25f }), // второй кости нет
        vertex(2, 4.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, { 1, 0 }, { 1.f }),
    };
    const xrp_model id = xrp_load(write_file(model_with({ part("t", 2, verts, { 0, 1, 2 }) })).c_str(), nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());

    float p[9], n[9], w[12];
    uint16_t bones[12];
    REQUIRE(xrp_mesh_skin(id, 0, p, n, nullptr, bones, w) == 1);
    CHECK(p[0] == 4.f);
    CHECK(p[3] == 5.f);
    CHECK(p[7] == 1.f);
    CHECK(n[1] == 1.f);
    CHECK(bones[0] == 0);
    CHECK(bones[1] == 1);
    CHECK(w[0] == approx(0.75f));
    CHECK(w[1] == approx(0.25f));
    // Связь с несуществующей костью обнулена при загрузке; остаток сведён к единице, как при скиннинге на ЦП.
    CHECK(w[4] == approx(1.f));
    CHECK(w[5] == 0.f);
    CHECK(w[8] == 0.f);
    CHECK(w[9] == approx(1.f));
    for (int v = 0; v < 3; ++v)
        CHECK(w[v * 4] + w[v * 4 + 1] + w[v * 4 + 2] + w[v * 4 + 3] == approx(1.f));

    CHECK(xrp_mesh_skin(id, 0, nullptr, nullptr, nullptr, nullptr, nullptr) == 1); // ничего не просили
    CHECK(xrp_mesh_skin(id, 1, p, n, nullptr, bones, w) == 0);
    CHECK(xrp_mesh_skin(id, -1, p, n, nullptr, bones, w) == 0);

    char name[32];
    CHECK(xrp_mesh_shader(id, 0, name, sizeof(name)) == 13);
    CHECK(std::string(name) == "models\\model");
    CHECK(xrp_mesh_shader(id, 5, name, sizeof(name)) == 0);
    xrp_free(id);
    CHECK(xrp_mesh_skin(id, 0, p, n, nullptr, bones, w) == 0);
}

TEST_CASE("sdk preview: GPU data - tangents follow the texture mapping (net1404)")
{
    // Треугольник в плоскости XY, нормаль +Z. U растёт вдоль X, V - вдоль Y.
    auto triangle = [](bool mirrored, bool no_uv)
    {
        const float u0 = mirrored ? 1.f : 0.f, u1 = mirrored ? 0.f : 1.f;
        return std::vector<blob>{
            vertex(1, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, no_uv ? 0.f : u0, 0.f),
            vertex(1, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, no_uv ? 0.f : u1, 0.f),
            vertex(1, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, no_uv ? 0.f : u0, no_uv ? 0.f : 1.f),
        };
    };
    const xrp_model id = xrp_load(write_file(model_with({
                                                 part("plain", 1, triangle(false, false), { 0, 1, 2 }),
                                                 part("mirrored", 1, triangle(true, false), { 0, 1, 2 }),
                                                 part("no uv", 1, triangle(false, true), { 0, 1, 2 }),
                                             }))
                                      .c_str(),
        nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());
    REQUIRE(xrp_mesh_count(id) == 3);

    float t[12];
    REQUIRE(xrp_mesh_skin(id, 0, nullptr, nullptr, t, nullptr, nullptr) == 1);
    for (int v = 0; v < 3; ++v)
    {
        CHECK(t[v * 4 + 0] == approx(1.f)); // касательная - куда растёт U
        CHECK(t[v * 4 + 1] == approx(0.f));
        CHECK(t[v * 4 + 2] == approx(0.f));
        CHECK(t[v * 4 + 3] == 1.f); // cross(N, T) = +Y = куда растёт V
    }

    REQUIRE(xrp_mesh_skin(id, 1, nullptr, nullptr, t, nullptr, nullptr) == 1);
    CHECK(t[0] == approx(-1.f)); // развёртка отражена: U растёт против X
    CHECK(t[3] == -1.f);         // и бинормаль меняет знак

    // Развёртки нет: касательная всё равно единичная и перпендикулярна нормали (картинка без NaN).
    REQUIRE(xrp_mesh_skin(id, 2, nullptr, nullptr, t, nullptr, nullptr) == 1);
    CHECK(t[0] * t[0] + t[1] * t[1] + t[2] * t[2] == approx(1.f));
    CHECK(t[2] == approx(0.f));
    CHECK(std::fabs(t[3]) == 1.f);
    xrp_free(id);
}

TEST_CASE("sdk preview: GPU data - skeleton names, parents and joint positions (net1404)")
{
    const xrp_model id = xrp_load(write_file(animated_model({ shift_motion() })).c_str(), nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());

    char name[16];
    CHECK(xrp_bone_name(id, 1, name, sizeof(name)) == 6);
    CHECK(std::string(name) == "spine");
    CHECK(xrp_bone_name(id, 2, name, sizeof(name)) == 0);
    CHECK(xrp_bone_parent(id, 0) == -1);
    CHECK(xrp_bone_parent(id, 1) == 0);
    CHECK(xrp_bone_parent(id, 2) == -1);
    CHECK(xrp_bone_parent(id, -1) == -1);

    float joints[6];
    CHECK(xrp_bone_positions(id, nullptr) == 2);
    REQUIRE(xrp_bone_positions(id, joints) == 2);
    CHECK(joints[0] == approx(0.f));
    CHECK(joints[4] == approx(1.f)); // spine привязана на метр выше корня

    REQUIRE(xrp_pose_bones(id, 0, 0.f) == 1);
    REQUIRE(xrp_bone_positions(id, joints) == 2);
    CHECK(joints[0] == approx(2.f)); // корень уехал на 2 по X и увёл за собой spine
    CHECK(joints[3] == approx(2.f));
    CHECK(joints[4] == approx(1.f));

    xrp_free(id);
    CHECK(xrp_bone_positions(id, joints) == 0);
    CHECK(xrp_bone_matrices(id, nullptr) == 0);
    CHECK(xrp_pose_bones(id, 0, 0.f) == 0);
    CHECK(xrp_bone_parent(id, 0) == -1);
}

TEST_CASE("sdk preview: GPU data - bone matrices skin vertices exactly like the CPU path (net1404)")
{
    // Одна кость, два кадра: без поворота и четверть оборота вокруг Y, плюс перенос по ключам.
    const std::vector<bone_spec> one = {
        { "root", "" }
    };
    const int16_t s = int16_t(std::lround(std::sqrt(0.5) * 32767.0));
    motion_spec turn;
    turn.name = "turn";
    turn.frames = 2;
    turn.tracks.resize(1);
    turn.tracks[0].rot = { 0, 0, 0, 32767, 0, s, 0, s };
    turn.tracks[0].t16 = { 0, 0, 0, 100, 200, 300 };
    turn.tracks[0].size[0] = turn.tracks[0].size[1] = turn.tracks[0].size[2] = 0.01f;

    const std::vector<blob> verts = {
        vertex(1, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, { 0 }),
        vertex(1, 0.f, 2.f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, { 0 }),
        vertex(1, 0.5f, 0.f, 3.f, 0.f, 0.f, 1.f, 0.f, 1.f, { 0 }),
    };
    blob b = model_with({ part("t", 1, verts, { 0, 1, 2 }) }, one);
    b.chunk(xrp::OGF_S_SMPARAMS, sm_params({ "root" }, { turn }));
    b.chunk(xrp::OGF_S_MOTIONS, motions_chunk({ turn }));
    const xrp_model id = xrp_load(write_file(b).c_str(), nullptr);
    REQUIRE_MESSAGE(id != 0, xrp_last_error());

    float matrix[16], rest[9];
    REQUIRE(xrp_bone_matrices(id, matrix) == 1);
    for (int i = 0; i < 16; ++i)
        CHECK(matrix[i] == approx(i % 5 == 0 ? 1.f : 0.f)); // поза привязки - единичная
    REQUIRE(xrp_mesh_skin(id, 0, rest, nullptr, nullptr, nullptr, nullptr) == 1);

    for (float time : { 0.f, 0.3f / 30.f, 1.f / 30.f, 1.6f / 30.f, 7.25f / 30.f, -0.4f / 30.f })
    {
        CAPTURE(time);
        REQUIRE(xrp_pose(id, 0, time) == 1); // путь ЦП: вершины в позе
        const geometry cpu = fetch_geometry(id);
        REQUIRE(xrp_pose_bones(id, 0, time) == 1); // путь GPU: только матрицы
        REQUIRE(xrp_bone_matrices(id, matrix) == 1);
        for (int v = 0; v < 3; ++v)
            for (int axis = 0; axis < 3; ++axis)
            {
                // точка умножается слева: p' = p * M, перенос в четвёртой строке
                const float gpu =
                    rest[v * 3 + 0] * matrix[0 + axis] + rest[v * 3 + 1] * matrix[4 + axis] + rest[v * 3 + 2] * matrix[8 + axis] + matrix[12 + axis];
                CHECK(gpu == approx(cpu.p[size_t(v * 3 + axis)]));
            }
    }

    // xrp_pose_bones не трогает вершины, посчитанные последним xrp_pose.
    REQUIRE(xrp_pose(id, -1, 0.f) == 1);
    REQUIRE(xrp_pose_bones(id, 0, 1.f / 30.f) == 1);
    CHECK(fetch_geometry(id).p[0] == approx(1.f));
    xrp_free(id);
}

TEST_CASE("sdk preview: temporary files are removed (net1403)")
{
    std::error_code ec;
    fs::remove_all(temp_root(), ec);
    CHECK_FALSE(fs::exists(temp_root()));
}
