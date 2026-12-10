// net1435 (пакет 5): модель столкновений xrCore (CDB) напрямую - сборка, луч, ящик, сборщик граней.
//
// На CDB стоят все запросы к статике уровня: пули, шаги, камера, звук, ИИ. До сих пор он проверялся только
// косвенно, через физику. Сцена теста: два горизонтальных квадрата 10х10 друг над другом - пол (y = 0, материал 1,
// сектор 3, треугольники 0 и 1) и полка (y = 5, материал 2, сектор 4, треугольники 2 и 3), лицом вверх.
#include "tests.h"

#include "Core/xrCore/_fbox.h"
#include "Core/xrCore/cdb/xrCDB.h"

#include <algorithm>
#include <memory>
#include <vector>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#    include <xmmintrin.h>
#    define XRTESTS_HAS_MXCSR 1
#endif

namespace
{
Fvector vec(float x, float y, float z)
{
    Fvector v;
    v.set(x, y, z);
    return v;
}

CDB::TRI tri(u32 a, u32 b, u32 c, u32 material, u32 sector)
{
    CDB::TRI t{};
    t.verts[0] = a;
    t.verts[1] = b;
    t.verts[2] = c;
    t.material = material;
    t.sector = sector;
    return t;
}

struct cdb_scene
{
    CDB::MODEL model;
    std::vector<Fvector> verts;
    std::vector<CDB::TRI> tris;

    cdb_scene()
    {
        for (float y : { 0.f, 5.f })
        {
            verts.push_back(vec(0, y, 0));
            verts.push_back(vec(0, y, 10));
            verts.push_back(vec(10, y, 10));
            verts.push_back(vec(10, y, 0));
        }
        // в каждом квадрате первый треугольник занимает половину z > x, второй - половину z < x
        tris = { tri(0, 1, 2, 1, 3), tri(0, 2, 3, 1, 3), tri(4, 5, 6, 2, 4), tri(4, 6, 7, 2, 4) };

        // Core в тестах не инициализирован, а build() читает строку параметров. Кроме того, build() включает для
        // потока режим «денормализованные числа - ноль»; возвращаем как было, чтобы не менять арифметику остальным
        // тестам.
        char empty_params[1] = { 0 };
        char* saved_params = Core.Params;
        if (!Core.Params)
            Core.Params = empty_params;
#ifdef XRTESTS_HAS_MXCSR
        const unsigned saved_csr = _mm_getcsr();
#endif
        model.build(verts.data(), static_cast<u32>(verts.size()), tris.data(), static_cast<u32>(tris.size()));
#ifdef XRTESTS_HAS_MXCSR
        _mm_setcsr(saved_csr);
#endif
        Core.Params = saved_params;
    }
};

std::vector<int> ids(CDB::COLLIDER& collider)
{
    std::vector<int> result;
    for (size_t i = 0; i < collider.r_count(); ++i)
        result.push_back(collider.r_begin()[i].id);
    std::sort(result.begin(), result.end());
    return result;
}

const Fvector down = vec(0, -1, 0);
const Fvector up = vec(0, 1, 0);
} // namespace

TEST_SUITE("core_cdb")
{
    TEST_CASE("the model keeps its own copy of the geometry")
    {
        cdb_scene scene;
        REQUIRE(scene.model.get_verts_count() == 8);
        REQUIRE(scene.model.get_tris_count() == 4);
        CHECK(scene.model.get_verts() != scene.verts.data()); // копия, а не указатель на данные вызывающего
        CHECK(scene.model.get_verts()[6].similar(vec(10, 5, 10)));
        CHECK(scene.model.get_tris()[2].material == 2);
        CHECK(scene.model.get_tris()[2].sector == 4);
        CHECK(scene.model.get_tris()[1].verts[2] == 3);
        CHECK(scene.model.memory() > 8 * sizeof(Fvector) + 4 * sizeof(CDB::TRI));
    }

    TEST_CASE("ray: all hits, the nearest hit, the first hit")
    {
        cdb_scene scene;
        CDB::COLLIDER collider;
        const Fvector start = vec(2, 10, 5); // над половиной z > x: под лучом треугольники 2 (полка) и 0 (пол)

        collider.ray_query(0, &scene.model, start, down, 100.f);
        REQUIRE(collider.r_count() == 2);
        CHECK(ids(collider) == std::vector<int>{ 0, 2 });

        collider.ray_query(CDB::OPT_ONLYNEAREST, &scene.model, start, down, 100.f);
        REQUIRE(collider.r_count() == 1);
        const CDB::RESULT& hit = *collider.r_begin();
        CHECK(hit.id == 2);
        CHECK(hit.range == doctest::Approx(5.f));
        CHECK(hit.material == 2);
        CHECK(hit.sector == 4);
        // вершины треугольника - в ответе, не по номерам
        CHECK(hit.verts[0].similar(vec(0, 5, 0)));
        CHECK(hit.verts[1].similar(vec(0, 5, 10)));
        CHECK(hit.verts[2].similar(vec(10, 5, 10)));
        // точка попадания = v0 + u * (v1 - v0) + v * (v2 - v0)
        CHECK(hit.u == doctest::Approx(0.3f));
        CHECK(hit.v == doctest::Approx(0.2f));

        collider.ray_query(CDB::OPT_ONLYFIRST, &scene.model, start, down, 100.f);
        CHECK(collider.r_count() == 1); // любое из двух попаданий
        collider.ray_query(CDB::OPT_ONLYFIRST | CDB::OPT_ONLYNEAREST, &scene.model, start, down, 100.f);
        CHECK(collider.r_count() == 1);

        // второй треугольник квадрата - с другой стороны диагонали
        collider.ray_query(CDB::OPT_ONLYNEAREST, &scene.model, vec(5, 10, 2), down, 100.f);
        REQUIRE(collider.r_count() == 1);
        CHECK(collider.r_begin()->id == 3);
    }

    TEST_CASE("ray: range limit, start between the surfaces, misses")
    {
        cdb_scene scene;
        CDB::COLLIDER collider;
        const Fvector start = vec(2, 10, 5);

        collider.ray_query(0, &scene.model, start, down, 4.f); // до полки 5
        CHECK(collider.r_count() == 0);
        collider.ray_query(0, &scene.model, start, down, 7.f); // полка есть, до пола 10
        REQUIRE(collider.r_count() == 1);
        CHECK(collider.r_begin()->id == 2);

        collider.ray_query(0, &scene.model, vec(2, 3, 5), down, 100.f); // между полкой и полом
        REQUIRE(collider.r_count() == 1);
        CHECK(collider.r_begin()->id == 0);
        CHECK(collider.r_begin()->range == doctest::Approx(3.f));

        collider.ray_query(0, &scene.model, vec(20, 10, 20), down, 100.f); // мимо сцены
        CHECK(collider.r_count() == 0);
        collider.ray_query(0, &scene.model, start, up, 100.f); // от сцены
        CHECK(collider.r_count() == 0);

        // новый запрос стирает ответ прежнего
        collider.ray_query(0, &scene.model, start, down, 100.f);
        CHECK(collider.r_count() == 2);
        collider.ray_query(0, &scene.model, vec(20, 10, 20), down, 100.f);
        CHECK(collider.r_count() == 0);
    }

    TEST_CASE("ray: back faces are hit unless culling is asked for")
    {
        cdb_scene scene;
        CDB::COLLIDER collider;
        const Fvector below = vec(2, -10, 5);

        collider.ray_query(0, &scene.model, below, up, 100.f); // снизу, в изнанку
        REQUIRE(collider.r_count() == 2);
        collider.ray_query(CDB::OPT_ONLYNEAREST, &scene.model, below, up, 100.f);
        REQUIRE(collider.r_count() == 1);
        CHECK(collider.r_begin()->id == 0);
        CHECK(collider.r_begin()->range == doctest::Approx(10.f));

        collider.ray_query(CDB::OPT_CULL, &scene.model, below, up, 100.f);
        CHECK(collider.r_count() == 0); // с отсечением изнанка не считается

        collider.ray_query(CDB::OPT_CULL, &scene.model, vec(2, 10, 5), down, 100.f);
        CHECK(collider.r_count() == 2); // лицевая сторона - как без отсечения
        collider.ray_query(CDB::OPT_CULL | CDB::OPT_ONLYNEAREST, &scene.model, vec(2, 10, 5), down, 100.f);
        REQUIRE(collider.r_count() == 1);
        CHECK(collider.r_begin()->id == 2);
    }

    TEST_CASE("box: triangles touched by a box given by centre and half-size")
    {
        cdb_scene scene;
        CDB::COLLIDER collider;

        collider.box_query(CDB::OPT_FULL_TEST, &scene.model, vec(2, 0, 5), vec(0.5f, 0.5f, 0.5f));
        REQUIRE(collider.r_count() == 1); // на полу, целиком в половине z > x
        CHECK(collider.r_begin()->id == 0);
        CHECK(collider.r_begin()->material == 1);
        CHECK(collider.r_begin()->verts[2].similar(vec(10, 0, 10)));

        collider.box_query(CDB::OPT_FULL_TEST, &scene.model, vec(5, 0, 5), vec(1, 1, 1));
        CHECK(ids(collider) == std::vector<int>{ 0, 1 }); // на диагонали пола: оба его треугольника

        collider.box_query(CDB::OPT_FULL_TEST, &scene.model, vec(5, 2.5f, 5), vec(1, 1, 1));
        CHECK(collider.r_count() == 0); // между полом и полкой

        collider.box_query(CDB::OPT_FULL_TEST, &scene.model, vec(5, 2.5f, 5), vec(1, 3, 1));
        CHECK(ids(collider) == std::vector<int>{ 0, 1, 2, 3 }); // высокий ящик достаёт до обоих

        collider.box_query(CDB::OPT_FULL_TEST, &scene.model, vec(20, 0, 20), vec(1, 1, 1));
        CHECK(collider.r_count() == 0); // в стороне

        collider.box_query(CDB::OPT_FULL_TEST | CDB::OPT_ONLYFIRST, &scene.model, vec(5, 2.5f, 5), vec(1, 3, 1));
        CHECK(collider.r_count() == 1);

        // Без OPT_FULL_TEST проверка грубая: сравниваются ящик запроса и ящик треугольника, плюс его плоскость.
        // Второй треугольник пола ящик не задевает, но его собственный ящик - весь квадрат, поэтому он тоже в ответе.
        collider.box_query(0, &scene.model, vec(2, 0, 5), vec(0.5f, 0.5f, 0.5f));
        CHECK(ids(collider) == std::vector<int>{ 0, 1 });
    }

    TEST_CASE("collector: faces as given, packed vertices, adjacency, duplicates")
    {
        const Fvector v0 = vec(0, 0, 0), v1 = vec(0, 0, 10), v2 = vec(10, 0, 10), v3 = vec(10, 0, 0);

        CDB::Collector plain;
        plain.add_face(v0, v1, v2, 5, 9);
        plain.add_face(v0, v2, v3, 5, 9);
        CHECK(plain.getVS() == 6); // без упаковки у каждой грани свои три вершины
        CHECK(plain.getTS() == 2);
        CHECK(plain.getT()[0].material == 5);
        CHECK(plain.getT()[0].sector == 9);
        // net1435: было - add_face не обнулял остальные биты слова (признаки «без тени» и «без следов»), в них
        // оставался мусор со стека
        CHECK(plain.getT()[0].dummy == (5u | (9u << 16)));
        CHECK(plain.getT()[1].dummy == (5u | (9u << 16)));
        plain.clear();
        CHECK(plain.getVS() == 0);
        CHECK(plain.getTS() == 0);

        CDB::Collector packed;
        packed.add_face_packed(v0, v1, v2, 1, 3);
        packed.add_face_packed(v0, v2, v3, 1, 3);
        REQUIRE(packed.getVS() == 4); // общие вершины слиты
        REQUIRE(packed.getTS() == 2);
        CHECK(packed.getT()[0].dummy == (1u | (3u << 16)));
        CHECK(packed.getT()[1].verts[0] == 0);
        CHECK(packed.getT()[1].verts[1] == 2);
        CHECK(packed.getT()[1].verts[2] == 3);

        // соседи по рёбрам: ребро k грани f - вершины k и k+1; запись [f * 3 + k] - номер соседней грани
        xr_vector<u32> adjacency;
        packed.calc_adjacency(adjacency);
        REQUIRE(adjacency.size() == 6);
        CHECK(adjacency[0 * 3 + 2] == 1); // ребро v2-v0 грани 0 общее с гранью 1
        CHECK(adjacency[1 * 3 + 0] == 0);
        CHECK(adjacency[0 * 3 + 0] == u32(-1));
        CHECK(adjacency[0 * 3 + 1] == u32(-1));
        CHECK(adjacency[1 * 3 + 1] == u32(-1));
        CHECK(adjacency[1 * 3 + 2] == u32(-1));

        // повтор грани с теми же вершинами в другом порядке и тем же материалом убирается, с другим - остаётся
        packed.add_face_packed(v2, v0, v1, 1, 3);
        packed.add_face_packed(v2, v0, v1, 2, 3);
        CHECK(packed.getTS() == 4);
        packed.remove_duplicate_T();
        CHECK(packed.getTS() == 3);
        CHECK(packed.getVS() == 4);
    }

    TEST_CASE("packed collector merges vertices through a grid and keeps per-face flags")
    {
        Fbox bounds;
        bounds.vMin.set(0, 0, 0);
        bounds.vMax.set(10, 10, 10);
        // объект большой (сетка 25 х 17 х 25 списков) - только в куче
        auto collector = std::make_unique<CDB::CollectorPacked>(bounds, 16, 16);

        const Fvector v0 = vec(0, 0, 0), v1 = vec(0, 0, 10), v2 = vec(10, 0, 10), v3 = vec(10, 0, 0);
        collector->add_face(v0, v1, v2, 1, 3, 0x10);
        collector->add_face(v0, v2, v3, 1, 3, 0x20);
        CHECK(collector->getVS() == 4);
        CHECK(collector->getTS() == 2);
        CHECK(collector->getfFlags(0) == 0x10);
        CHECK(collector->getfFlags(1) == 0x20);
        CHECK(collector->getT(1).verts[1] == 2);
        CHECK(collector->getT(0).dummy == (1u | (3u << 16)));

        collector->add_face_D(v0, v1, v2, 0xABCD0007u, 0x30);
        CHECK(collector->getVS() == 4);
        CHECK(collector->getT(2).dummy == 0xABCD0007u);

        collector->clear();
        CHECK(collector->getVS() == 0);
        CHECK(collector->getTS() == 0);
    }
}
