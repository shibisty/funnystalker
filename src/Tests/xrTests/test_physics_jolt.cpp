// net242 (P2.1, doc/physics_plan.md §7): мир Jolt за интерфейсом ph::IWorld - то, на чём
// будут стоять статика уровня (P2.2) и тела предметов (P2.3). Проверяется поведение,
// которое игра ждёт от физики: покой без дрожи и сон, устойчивая стопка, луч с
// материалом, колбэк контакта (отклонить, поменять трение), детерминизм шага и
// соглашения осей и поворотов X-Ray. Шаг - 1/60 с, как будет у физики сервера.
#include "tests.h"

#include "Core/xrCore/cdb/xrCDB.h" // CDB::TRI
#include "Engine/Physics/xrPhysics/jolt/JoltWorld.h"
#include "Engine/Physics/xrPhysics/jolt/LevelStatic.h"   // net243
#include "Engine/Physics/xrPhysics/jolt/SourceMove.h"    // net248
#include "Engine/Physics/xrPhysics/jolt/VehicleTuning.h" // net301

#include <algorithm> // net404
#include <atomic>    // net402
#include <chrono>
#include <cmath>
#include <condition_variable> // net402
#include <cstdio>             // net404
#include <cstdlib>
#include <deque> // net402
#include <fstream>
#include <mutex> // net402
#include <random>
#include <set> // net402
#include <string>
#include <thread> // net402
#include <vector>

using namespace ph;

namespace
{
constexpr float dt = 1.f / 60.f;

void run(IWorld& world, float seconds)
{
    const int steps = int(std::lround(seconds / dt));
    for (int i = 0; i < steps; ++i)
        world.step(dt);
}

// Земля: плита 100x1x100, верх - y = 0
BodyId add_ground(IWorld& world, u16 material = 1)
{
    BodyDesc d;
    d.shape = ShapeType::box;
    d.half_extents = { 50.f, 0.5f, 50.f };
    d.position = { 0.f, -0.5f, 0.f };
    d.mass = 0.f;
    d.material = material;
    return world.create_body(d);
}

BodyId add_box(IWorld& world, const Fvector& pos, float half = 0.25f, float mass = 10.f)
{
    BodyDesc d;
    d.shape = ShapeType::box;
    d.half_extents = { half, half, half };
    d.position = pos;
    d.mass = mass;
    return world.create_body(d);
}

Fvector position(const IWorld& world, BodyId id)
{
    Fvector p;
    world.get_position(id, p);
    return p;
}

Fquaternion axis_angle(Fvector axis, float angle)
{
    Fquaternion q;
    q.rotation(axis, angle);
    return q;
}
} // namespace

TEST_CASE("physics: box comes to rest without jitter and sleeps")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    const BodyId box = add_box(*world, { 0.f, 2.f, 0.f });
    REQUIRE(box.valid());

    run(*world, 3.f);
    // последняя секунда: тело не шевелится (дрожь ODE на стопках - то, от чего уходим)
    Fvector min_p = position(*world, box), max_p = min_p;
    for (int i = 0; i < 60; ++i)
    {
        world->step(dt);
        const Fvector p = position(*world, box);
        min_p.min(p);
        max_p.max(p);
    }
    CHECK(position(*world, box).y == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(max_p.x - min_p.x < 0.001f);
    CHECK(max_p.y - min_p.y < 0.001f);
    CHECK(max_p.z - min_p.z < 0.001f);
    CHECK_FALSE(world->is_active(box)); // уснул
    CHECK(world->stats().active_bodies == 0);

    // толчок будит
    world->add_impulse(box, { 0.f, 30.f, 0.f });
    CHECK(world->is_active(box));
    world->step(dt);
    CHECK(position(*world, box).y > 0.26f);
}

TEST_CASE("physics: stack of 5 boxes stands 10 s")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    std::vector<BodyId> stack;
    for (int i = 0; i < 5; ++i)
        stack.push_back(add_box(*world, { 0.f, 0.25f + i * 0.51f, 0.f }));

    run(*world, 10.f);
    for (int i = 0; i < 5; ++i)
    {
        const Fvector p = position(*world, stack[i]);
        CAPTURE(i);
        CHECK(p.y == doctest::Approx(0.25f + i * 0.5f).epsilon(0.02));
        CHECK(std::abs(p.x) < 0.02f);
        CHECK(std::abs(p.z) < 0.02f);
    }
    CHECK(world->stats().active_bodies == 0);
}

TEST_CASE("physics: ray hit and miss")
{
    auto world = create_jolt_world({});
    const BodyId ground = add_ground(*world, 42);
    world->step(dt); // Jolt строит дерево широкой фазы на шаге

    RayHit hit;
    REQUIRE(world->ray({ 1.f, 10.f, 2.f }, { 0.f, -1.f, 0.f }, 100.f, hit));
    CHECK(hit.body == ground);
    CHECK(hit.distance == doctest::Approx(10.f).epsilon(0.001));
    CHECK(hit.point.x == doctest::Approx(1.f));
    CHECK(hit.point.y == doctest::Approx(0.f).epsilon(0.001));
    CHECK(hit.point.z == doctest::Approx(2.f));
    CHECK(hit.normal.y == doctest::Approx(1.f).epsilon(0.001));
    CHECK(hit.material == 42);

    CHECK_FALSE(world->ray({ 0.f, 10.f, 0.f }, { 0.f, 1.f, 0.f }, 100.f, hit));   // вверх - пусто
    CHECK_FALSE(world->ray({ 0.f, 10.f, 0.f }, { 0.f, -1.f, 0.f }, 5.f, hit));    // не дотянулся
    CHECK_FALSE(world->ray({ 80.f, 10.f, 0.f }, { 0.f, -1.f, 0.f }, 100.f, hit)); // мимо плиты
}

TEST_CASE("physics: contact hook rejects contact - body falls through")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    const BodyId ghost = add_box(*world, { 0.f, 1.f, 0.f });
    const BodyId solid = add_box(*world, { 2.f, 1.f, 0.f });

    struct Ctx
    {
        BodyId ghost;
        u32 calls{};
    } ctx{ ghost };

    world->set_contact_hook(
        [](ContactEvent& e, void* user)
        {
            auto& c = *static_cast<Ctx*>(user);
            ++c.calls;
            if (e.body1 == c.ghost || e.body2 == c.ghost)
                e.accept = false;
        },
        &ctx);

    run(*world, 2.f);
    CHECK(ctx.calls > 0);
    CHECK(position(*world, ghost).y < -5.f);                                  // провалился сквозь землю
    CHECK(position(*world, solid).y == doctest::Approx(0.25f).epsilon(0.02)); // стоит
}

TEST_CASE("physics: friction on 30 degree slope - stick, and slide when hook zeroes it")
{
    const float angle = deg2rad(30.f);
    const Fquaternion tilt = axis_angle(Fvector{ 0.f, 0.f, 1.f }, angle);
    // нормаль склона: (0,1,0), повёрнутая на 30° вокруг Z
    const Fvector normal{ -std::sin(angle), std::cos(angle), 0.f };

    const auto slide_distance = [&](bool zero_friction)
    {
        auto world = create_jolt_world({});
        BodyDesc slope;
        slope.half_extents = { 20.f, 0.5f, 5.f };
        slope.rotation = tilt;
        slope.mass = 0.f;
        slope.friction = 1.f;
        world->create_body(slope);

        BodyDesc box;
        box.half_extents = { 0.25f, 0.25f, 0.25f };
        box.rotation = tilt;
        box.position = Fvector().mul(normal, 0.5f + 0.25f + 0.005f);
        box.mass = 10.f;
        box.friction = 1.f; // смешанное трение пары sqrt(1*1) = 1 > tg 30° = 0.577
        const BodyId id = world->create_body(box);

        if (zero_friction)
            world->set_contact_hook(
                [](ContactEvent& e, void*)
                {
                    e.friction = 0.f;
                },
                nullptr);

        const Fvector start = position(*world, id);
        run(*world, 2.f);
        return position(*world, id).distance_to(start);
    };

    CHECK(slide_distance(false) < 0.05f); // стоит
    // без трения: a = g sin 30° = 4.9 м/с², за 2 с ~9.8 м
    CHECK(slide_distance(true) > 5.f);
}

TEST_CASE("physics: step is deterministic")
{
    const auto simulate = [](std::vector<u64>& hashes)
    {
        auto world = create_jolt_world({});
        add_ground(*world);
        for (int i = 0; i < 5; ++i)
            add_box(*world, { 0.f, 0.25f + i * 0.51f, 0.f });
        for (int i = 0; i < 20; ++i)
        {
            BodyDesc d;
            d.shape = i % 2 ? ShapeType::sphere : ShapeType::capsule;
            d.radius = 0.2f;
            d.half_height = 0.3f;
            d.position = { float(i % 5) - 2.f, 3.f + i * 0.5f, float(i / 5) - 2.f };
            d.rotation = axis_angle(Fvector{ 1.f, 0.f, 0.f }, 0.3f * i);
            d.mass = 1.f + i;
            d.restitution = 0.3f;
            const BodyId id = world->create_body(d);
            world->add_impulse(id, { float(i) - 10.f, 0.f, 5.f - float(i) });
        }
        for (int i = 0; i < 1000; ++i)
        {
            world->step(dt);
            if (i % 100 == 99)
                hashes.push_back(world->state_hash());
        }
    };

    std::vector<u64> a, b;
    simulate(a);
    simulate(b);
    REQUIRE(a.size() == 10);
    CHECK(a == b);
    CHECK(a[0] != a[9]); // хэш зависит от состояния
}

TEST_CASE("physics: static mesh keeps per-triangle material and X-Ray winding")
{
    auto world = create_jolt_world({});
    // Пол из двух квадратов: x < 0 - материал 7, x > 0 - материал 9. Порядок вершин -
    // как у CDB: нормаль Fvector::mknormal(v0, v1, v2) смотрит вверх.
    const Fvector verts[] = {
        { -10.f, 0.f, -10.f },
        { -10.f, 0.f,  10.f },
        {   0.f, 0.f,  10.f },
        {   0.f, 0.f, -10.f },
        {  10.f, 0.f,  10.f },
        {  10.f, 0.f, -10.f }
    };
    const u32 indices[] = { 0, 1, 2, 0, 2, 3, 3, 2, 4, 3, 4, 5 };
    const u16 materials[] = { 7, 7, 9, 9 };
    for (u32 t = 0; t < 4; ++t)
    {
        Fvector n;
        n.mknormal(verts[indices[t * 3]], verts[indices[t * 3 + 1]], verts[indices[t * 3 + 2]]);
        REQUIRE(n.y == doctest::Approx(1.f)); // сама проверка данных теста
    }
    const BodyId mesh = world->add_static_mesh(verts, 6, indices, materials, 4);
    REQUIRE(mesh.valid());

    const BodyId left = add_box(*world, { -5.f, 1.f, 0.f });
    const BodyId right = add_box(*world, { 5.f, 1.f, 0.f });

    struct Ctx
    {
        BodyId left, right;
        u16 left_mtl{}, right_mtl{};
    } ctx{ left, right };

    world->set_contact_hook(
        [](ContactEvent& e, void* user)
        {
            auto& c = *static_cast<Ctx*>(user);
            const auto other = [&](BodyId b)
            {
                return e.body1 == b ? e.material2 : e.material1;
            };
            if (e.body1 == c.left || e.body2 == c.left)
                c.left_mtl = other(c.left);
            if (e.body1 == c.right || e.body2 == c.right)
                c.right_mtl = other(c.right);
        },
        &ctx);
    run(*world, 2.f);
    CHECK(position(*world, left).y == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(position(*world, right).y == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(ctx.left_mtl == 7);
    CHECK(ctx.right_mtl == 9);

    RayHit hit;
    REQUIRE(world->ray({ -5.f, 5.f, 5.f }, { 0.f, -1.f, 0.f }, 10.f, hit));
    CHECK(hit.body == mesh);
    CHECK(hit.material == 7);
    CHECK(hit.normal.y == doctest::Approx(1.f).epsilon(0.001)); // та же сторона, что у mknormal
    REQUIRE(world->ray({ 5.f, 5.f, 5.f }, { 0.f, -1.f, 0.f }, 10.f, hit));
    CHECK(hit.material == 9);
}

TEST_CASE("physics: rotation convention matches X-Ray Fmatrix")
{
    // Длинная балка вдоль локальной X, повёрнутая как объект с матрицей m. Где конец
    // балки после поворота в Jolt - туда же m переводит ось X (v * M у X-Ray).
    Fmatrix m;
    m.setXYZ(0.4f, 1.1f, -0.3f);
    Fvector end; // точка на оси балки
    m.transform_dir(end, Fvector{ 2.5f, 0.f, 0.f });
    Fmatrix inv;
    inv.transpose(m);
    Fvector wrong; // туда ушла бы ось при обратном повороте
    inv.transform_dir(wrong, Fvector{ 2.5f, 0.f, 0.f });

    const auto beam_at = [&](const Fquaternion& q, const Fvector& point)
    {
        auto world = create_jolt_world({});
        BodyDesc beam;
        beam.half_extents = { 3.f, 0.1f, 0.1f };
        beam.rotation = q;
        beam.mass = 0.f;
        world->create_body(beam);
        world->step(dt);
        // луч сквозь точку сбоку - по нормали к обеим возможным осям балки
        Fvector dir;
        dir.crossproduct(end, wrong).normalize();
        RayHit hit;
        return world->ray(Fvector().mad(point, dir, -5.f), dir, 10.f, hit);
    };

    SUBCASE("Fquaternion::set(XFORM) is the conjugate of the physics rotation")
    {
        Fquaternion q;
        q.set(m);
        CHECK_FALSE(beam_at(q, end));
        CHECK(beam_at(q, wrong));
    }
    SUBCASE("rotation_from_xform gives the object's orientation")
    {
        const Fquaternion q = rotation_from_xform(m);
        CHECK(beam_at(q, end));
        CHECK_FALSE(beam_at(q, wrong));
    }
    SUBCASE("xform_from_rotation restores the matrix, get_rotation keeps it")
    {
        auto world = create_jolt_world({});
        BodyDesc box;
        box.rotation = rotation_from_xform(m);
        box.position = { 1.f, 2.f, 3.f };
        box.mass = 0.f;
        const BodyId id = world->create_body(box);
        Fquaternion back;
        world->get_rotation(id, back);
        const Fmatrix restored = xform_from_rotation(back, position(*world, id));
        CHECK(restored.i.similar(m.i, 0.0001f));
        CHECK(restored.j.similar(m.j, 0.0001f));
        CHECK(restored.k.similar(m.k, 0.0001f));
        CHECK(restored.c.similar(Fvector{ 1.f, 2.f, 3.f }, 0.0001f));
    }
}

TEST_CASE("physics: static mesh collides one-sided, rays see both sides")
{
    // Замер net242: столкновения тел с сеткой - только с лицевой стороны (лицевая - та,
    // куда смотрит mknormal(v0, v1, v2)), тело сквозь изнанку проваливается. Луч видит
    // обе стороны, нормаль попадания - лицевая, а не к лучу. Для P2.2: порядок вершин
    // треугольников CDB должен давать нормаль наружу, иначе - переставить при сборке.
    const Fvector verts[] = {
        { -10.f, 0.f, -10.f },
        { -10.f, 0.f,  10.f },
        {  10.f, 0.f,  10.f },
        {  10.f, 0.f, -10.f }
    };
    const u32 face_up[] = { 0, 1, 2, 0, 2, 3 };
    const u32 face_down[] = { 0, 2, 1, 0, 3, 2 };

    const auto drop = [&](const u32* indices, float& rest_y, float& normal_from_below)
    {
        auto world = create_jolt_world({});
        world->add_static_mesh(verts, 4, indices, nullptr, 2);
        const BodyId box = add_box(*world, { 0.f, 1.f, 0.f });
        run(*world, 2.f);
        rest_y = position(*world, box).y;
        RayHit hit;
        REQUIRE(world->ray({ 3.f, -5.f, 3.f }, { 0.f, 1.f, 0.f }, 10.f, hit)); // снизу
        normal_from_below = hit.normal.y;
    };

    float y, n;
    drop(face_up, y, n);
    CHECK(y == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(n == doctest::Approx(1.f).epsilon(0.001));
    drop(face_down, y, n);
    CHECK(y < -5.f);
    CHECK(n == doctest::Approx(-1.f).epsilon(0.001));
}

// --- net243 (P2.2): статика уровня из CDB и её кэш ---

namespace
{
CDB::TRI make_tri(u32 a, u32 b, u32 c, u16 material)
{
    CDB::TRI t{};
    t.verts[0] = a;
    t.verts[1] = b;
    t.verts[2] = c;
    t.material = material;
    return t;
}

float ms_since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
} // namespace

// net314: решётка - одна плоскость лицом вниз (у ODE двусторонняя). Ящик на неё сверху: в сетке
// есть обратная копия - стоит на решётке, а не на полу под ней; пол лицом вверх - без копии
TEST_CASE("physics: level static - a grating facing down holds a box from above")
{
    const Fvector verts[] = {
        { -10.f, 0.f, -10.f },
        { -10.f, 0.f,  10.f },
        {  10.f, 0.f,  10.f },
        {  10.f, 0.f, -10.f },
        {  -2.f, 1.f,  -2.f },
        {   2.f, 1.f,  -2.f },
        {   2.f, 1.f,   2.f },
        {  -2.f, 1.f,   2.f }
    };
    // пол: лицом вверх (как add_quads); решётка: обратный обход - лицом вниз
    const CDB::TRI tris[] = { make_tri(0, 1, 2, 1), make_tri(0, 2, 3, 1), make_tri(4, 5, 6, 2), make_tri(4, 6, 7, 2) };
    for (u32 t = 0; t < 4; ++t)
    {
        Fvector n;
        n.mknormal(verts[tris[t].verts[0]], verts[tris[t].verts[1]], verts[tris[t].verts[2]]);
        REQUIRE(n.y == doctest::Approx(t < 2 ? 1.f : -1.f)); // сама проверка данных теста
        CHECK(level_static_two_sided(verts, tris[t]) == (t >= 2));
    }
    auto world = create_jolt_world({});
    REQUIRE(add_level_static_mesh(*world, verts, 8, tris, 4).valid());
    const BodyId box = add_box(*world, { 0.f, 2.f, 0.f });
    for (int i = 0; i < 200; ++i)
        world->step(dt);
    CHECK(position(*world, box).y == doctest::Approx(1.25f).epsilon(0.02));
    MESSAGE("box on a grating facing down: y " << position(*world, box).y);
}

TEST_CASE("physics: level static cache round trip")
{
    // Пол из двух квадратов (материалы 7 и 9) - как CDB уровня: TRI с материалом
    const Fvector verts[] = {
        { -10.f, 0.f, -10.f },
        { -10.f, 0.f,  10.f },
        {   0.f, 0.f,  10.f },
        {   0.f, 0.f, -10.f },
        {  10.f, 0.f,  10.f },
        {  10.f, 0.f, -10.f }
    };
    const CDB::TRI tris[] = { make_tri(0, 1, 2, 7), make_tri(0, 2, 3, 7), make_tri(3, 2, 4, 9), make_tri(3, 4, 5, 9) };
    const LevelStaticKey key = level_static_key(verts, 6, tris, 4);

    auto built = create_jolt_world({});
    const BodyId body = add_level_static_mesh(*built, verts, 6, tris, 4);
    REQUIRE(body.valid());
    std::vector<u8> file;
    REQUIRE(pack_level_static(*built, body, key, file));

    auto loaded = create_jolt_world({});
    const BodyId restored = unpack_level_static(*loaded, file.data(), file.size(), key);
    REQUIRE(restored.valid());
    CHECK(loaded->shape_bytes(restored) == built->shape_bytes(body));
    built->step(dt);
    loaded->step(dt);

    for (const float x : { -7.f, -2.f, 3.f, 8.f })
    {
        for (const float z : { -6.f, 1.f, 5.f })
        {
            RayHit a, b;
            REQUIRE(built->ray({ x, 5.f, z }, { 0.f, -1.f, 0.f }, 10.f, a));
            REQUIRE(loaded->ray({ x, 5.f, z }, { 0.f, -1.f, 0.f }, 10.f, b));
            CAPTURE(x);
            CAPTURE(z);
            CHECK(b.material == a.material);
            CHECK(b.triangle == a.triangle);
            CHECK(b.distance == doctest::Approx(a.distance));
            CHECK(a.material == (x < 0.f ? 7 : 9));
            CHECK(u16(tris[a.triangle].material) == a.material); // номер TRI CDB дошёл до луча
        }
    }

    // тело на загруженной статике: касание приносит номер треугольника
    struct Ctx
    {
        u32 triangle{ u32(-1) };
    } ctx;

    loaded->set_contact_hook(
        [](ContactEvent& e, void* user)
        {
            auto& c = *static_cast<Ctx*>(user);
            c.triangle = e.triangle1 != u32(-1) ? e.triangle1 : e.triangle2;
        },
        &ctx);
    const BodyId box = add_box(*loaded, { 5.f, 1.f, -5.f });
    run(*loaded, 1.f);
    CHECK(position(*loaded, box).y == doctest::Approx(0.25f).epsilon(0.02));
    CHECK((ctx.triangle == 2 || ctx.triangle == 3));

    SUBCASE("cache of another model is rejected")
    {
        LevelStaticKey other = key;
        other.model_crc ^= 1;
        CHECK_FALSE(unpack_level_static(*loaded, file.data(), file.size(), other).valid());
    }
    SUBCASE("damaged cache is rejected")
    {
        std::vector<u8> broken = file;
        broken[broken.size() / 2] ^= 0x5a;
        CHECK_FALSE(unpack_level_static(*loaded, broken.data(), broken.size(), key).valid());
        broken.resize(file.size() - 1);
        CHECK_FALSE(unpack_level_static(*loaded, broken.data(), broken.size(), key).valid());
    }
}

TEST_CASE("physics: level static from game level.cform")
{
    // Данные игры: XR_TEST_GAMEDATA (как у тестов скелета), уровень - XR_TEST_LEVEL
    // (по умолчанию zaton). Материалы здесь - ID из файла, в игре - индексы GMLib после
    // загрузки; для формы Jolt это одно и то же число на треугольник.
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    std::string root = env ? env : "";
    if (root.size() >= 2 && root.front() == '"' && root.back() == '"')
        root = root.substr(1, root.size() - 2);
    if (root.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA not set - skipped");
        return;
    }
    if (root.back() != '\\' && root.back() != '/')
        root += '/';
    const char* level_env = std::getenv("XR_TEST_LEVEL");
    const std::string level = level_env && level_env[0] ? level_env : "zaton";
    std::ifstream in(root + "levels/" + level + "/level.cform", std::ios::binary);
    if (!in)
    {
        MESSAGE("no levels/" << level << "/level.cform - skipped");
        return;
    }

    struct
    {
        u32 version, vert_count, tri_count;
        float box[6];
    } h;

    in.read(reinterpret_cast<char*>(&h), sizeof(h));
    REQUIRE(h.version == 4);
    std::vector<Fvector> verts(h.vert_count);
    std::vector<CDB::TRI> tris(h.tri_count);
    in.read(reinterpret_cast<char*>(verts.data()), verts.size() * sizeof(Fvector));
    in.read(reinterpret_cast<char*>(tris.data()), tris.size() * sizeof(CDB::TRI));
    REQUIRE(in);

    auto t0 = std::chrono::steady_clock::now();
    const LevelStaticKey key = level_static_key(verts.data(), h.vert_count, tris.data(), h.tri_count);
    const float key_ms = ms_since(t0);
    auto world = create_jolt_world({});
    t0 = std::chrono::steady_clock::now();
    const BodyId body = add_level_static_mesh(*world, verts.data(), h.vert_count, tris.data(), h.tri_count);
    const float build_ms = ms_since(t0);
    REQUIRE(body.valid());
    std::vector<u8> file;
    t0 = std::chrono::steady_clock::now();
    REQUIRE(pack_level_static(*world, body, key, file));
    const float pack_ms = ms_since(t0);
    auto cached = create_jolt_world({});
    t0 = std::chrono::steady_clock::now();
    const BodyId restored = unpack_level_static(*cached, file.data(), file.size(), key);
    const float unpack_ms = ms_since(t0);
    REQUIRE(restored.valid());
    MESSAGE(level << ": " << h.tri_count << " tris, crc " << key_ms << " ms, build " << build_ms << " ms, pack " << pack_ms << " ms, cache "
                  << file.size() / 1024 << " KB, load " << unpack_ms << " ms, shape " << world->shape_bytes(body) / 1024 << " KB");
    world->step(dt);
    cached->step(dt);

    // Лучи сверху вниз: попадание - лицевой стороной (порядок вершин CDB - лицом наружу),
    // кэш отвечает так же, как свежая сборка; номер TRI и материал - из того же CDB.
    std::mt19937 rng(243);
    std::uniform_real_distribution<float> X(h.box[0], h.box[3]), Z(h.box[2], h.box[5]);
    const float top = h.box[4] + 10.f, range = h.box[4] - h.box[1] + 20.f;
    u32 hits = 0, face_up = 0, same = 0;
    std::vector<Fvector> drops; // ящики - после лучей, чтобы лучи в них не попадали
    for (int i = 0; i < 20000; ++i)
    {
        const Fvector from{ X(rng), top, Z(rng) };
        RayHit a, b;
        const bool hit_a = world->ray(from, { 0.f, -1.f, 0.f }, range, a);
        const bool hit_b = cached->ray(from, { 0.f, -1.f, 0.f }, range, b);
        if (hit_a != hit_b)
            continue;
        if (!hit_a)
        {
            ++same;
            continue;
        }
        ++hits;
        face_up += a.normal.y > 0.f;
        same += a.triangle == b.triangle && a.distance == b.distance;
        CHECK(a.triangle < h.tri_count);
        CHECK(a.material == u16(tris[a.triangle].material));
        if (i % 20 == 0 && a.normal.y > 0.7f && drops.size() < 1000)
            drops.push_back(a.point);
    }
    CHECK(same == 20000); // кэш - та же форма
    // Изнанкой вверх (замер net243, Затон, ~1.1%) - только кусты (bush, bush_sux), сетка
    // рабица и fake: тонкие плоскости, у которых лица с обеих сторон
    CHECK(face_up >= hits * 98 / 100);

    std::vector<BodyId> boxes;
    for (const Fvector& p : drops)
    {
        BodyDesc d;
        d.half_extents = { 0.2f, 0.2f, 0.2f };
        d.position = { p.x, p.y + 0.5f, p.z };
        d.mass = 5.f;
        boxes.push_back(cached->create_body(d));
    }

    // Ящики, брошенные на пол: сквозь статику никто не проваливается
    t0 = std::chrono::steady_clock::now();
    run(*cached, 3.f);
    const float fall_ms = ms_since(t0);
    u32 through = 0;
    for (const BodyId id : boxes)
    {
        const Fvector p = position(*cached, id);
        RayHit below;
        if (p.y < h.box[1] - 1.f || !cached->ray(p, { 0.f, -1.f, 0.f }, 1000.f, below))
            ++through;
    }
    MESSAGE("rays hit " << hits << ", face up " << face_up << "; " << boxes.size() << " boxes fell 3 s in " << fall_ms << " ms, through the level " << through);
    CHECK(through == 0);
}

// --- net244 (P2.3): кинематические тела - персонажи ODE в мире Jolt ---

TEST_CASE("physics: kinematic capsule pushes bodies and ignores gravity")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    const BodyId box = add_box(*world, { 1.f, 0.25f, 0.f });

    BodyDesc d;
    d.shape = ShapeType::capsule;
    d.radius = 0.3f;
    d.half_height = 0.6f;
    d.position = { -2.f, 1.f, 0.f };
    d.kinematic = true;
    d.mass = 80.f;
    const BodyId proxy = world->create_body(d);
    REQUIRE(proxy.valid());

    // стоит на месте без move_kinematic - гравитация его не тянет
    run(*world, 1.f);
    CHECK(position(*world, proxy).y == doctest::Approx(1.f));

    // идёт вперёд 2 м/с 2 с - сквозь место ящика; ящик уезжает, капсула - нет
    Fvector p = position(*world, proxy);
    for (int i = 0; i < 120; ++i)
    {
        p.x += 2.f * dt;
        world->move_kinematic(proxy, p, Fquaternion{ 0.f, 0.f, 0.f, 1.f }, dt);
        world->step(dt);
    }
    CHECK(position(*world, proxy).x == doctest::Approx(p.x).epsilon(0.001));
    CHECK(position(*world, proxy).y == doctest::Approx(1.f).epsilon(0.001));
    CHECK(position(*world, box).x > p.x); // вытолкнут вперёд
    CHECK(position(*world, box).y > 0.f); // на земле, не провалился

    // телепорт
    world->set_transform(proxy, { 10.f, 1.f, 10.f }, Fquaternion{ 0.f, 0.f, 0.f, 1.f });
    CHECK(position(*world, proxy).x == doctest::Approx(10.f));
}

// --- net245 (P2.3b): твёрдое тело из форм - предмет X-Ray ---

namespace
{
RigidDesc make_item(const Fvector& pos)
{
    // «гантель»: коробка-рукоять и два цилиндра по краям, как у предмета из нескольких костей
    RigidDesc d;
    SubShape handle;
    handle.shape = ShapeType::box;
    handle.half_extents = { 0.3f, 0.03f, 0.03f };
    d.shapes.push_back(handle);
    for (const float x : { -0.3f, 0.3f })
    {
        SubShape end;
        end.shape = ShapeType::cylinder;
        end.radius = 0.08f;
        end.half_height = 0.05f;
        end.position = { x, 0.f, 0.f };
        end.rotation = axis_angle(Fvector{ 0.f, 0.f, 1.f }, PI_DIV_2); // ось цилиндра - вдоль X
        d.shapes.push_back(end);
    }
    d.position = pos;
    d.mass = 4.f;
    return d;
}
} // namespace

TEST_CASE("physics: rigid item from shapes falls, rests and keeps its center of mass")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    RigidDesc d = make_item({ 0.f, 1.f, 0.f });
    d.has_center_of_mass = true;
    d.center_of_mass = { 0.2f, 0.f, 0.f }; // тяжёлый конец справа
    const BodyId item = world->create_rigid(d);
    REQUIRE(item.valid());
    CHECK(world->mass(item) == doctest::Approx(4.f).epsilon(0.001));

    Fvector com;
    world->get_center_of_mass(item, com);
    CHECK(com.x == doctest::Approx(0.2f).epsilon(0.001));
    CHECK(com.y == doctest::Approx(1.f).epsilon(0.001));

    run(*world, 4.f);
    const Fvector p = position(*world, item);
    CHECK(p.y == doctest::Approx(0.08f).epsilon(0.1)); // лежит на цилиндрах (радиус 8 см)
    CHECK_FALSE(world->is_active(item));

    Fvector lo, hi;
    world->get_bounds(item, lo, hi);
    CHECK(hi.x - lo.x == doctest::Approx(0.76f).epsilon(0.05));
}

TEST_CASE("physics: rigid item flags - ignore static, no collision, fixed")
{
    auto world = create_jolt_world({});
    add_ground(*world);

    RigidDesc d = make_item({ 0.f, 1.f, 0.f });
    d.collision = CollisionFlags::ignore_static;
    const BodyId ghost = world->create_rigid(d);
    const BodyId solid = world->create_rigid(make_item({ 2.f, 1.f, 0.f }));
    const BodyId fixed = world->create_rigid(make_item({ 4.f, 1.f, 0.f }));
    world->set_fixed(fixed, true);
    run(*world, 2.f);
    CHECK(position(*world, ghost).y < -5.f); // сквозь землю
    CHECK(position(*world, solid).y > 0.f);
    CHECK(position(*world, fixed).y == doctest::Approx(1.f)); // висит

    world->set_fixed(fixed, false); // отпустили - падает
    run(*world, 2.f);
    CHECK(position(*world, fixed).y < 0.5f);

    world->set_collision(solid, CollisionFlags::no_collision); // DisableCollision
    world->activate(solid);
    run(*world, 2.f);
    CHECK(position(*world, solid).y < -5.f);
}

TEST_CASE("physics: rigid item - impulse at point spins it, limits hold, box wakes sleepers")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    RigidDesc d = make_item({ 0.f, 0.2f, 0.f });
    d.max_angular_velocity = 9.8175f; // w_limit X-Ray
    const BodyId item = world->create_rigid(d);
    run(*world, 3.f);
    REQUIRE_FALSE(world->is_active(item));

    world->activate_in_box({ -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f });
    CHECK(world->is_active(item));

    world->add_impulse_at(item, { 0.f, 0.f, 20.f }, Fvector{ 0.3f, 0.2f, 0.f }); // по краю
    world->step(dt);
    Fvector w;
    world->get_angular_velocity(item, w);
    CHECK(w.magnitude() > 1.f);
    CHECK(w.magnitude() <= 9.8175f + 0.01f);
}

// --- net248 (P4.1): актёр на CharacterVirtual с правилами движения Source ---

namespace
{
constexpr float ph_dt = 0.01f; // шаг физики игры (fixed_step)

// Персонаж и правила движения, как их гоняет CPHActorCharacter
struct Walker
{
    std::unique_ptr<ICharacter> cv;
    MoveState st;
    MoveParams params;
    MoveInput in;
    CharacterResult r;
    MoveOutcome out;
    u32 stepups{}, snaps{};
    // net273: рост как у персонажа ODE (character_top_cut/slope_cut) - как у актёра в игре
    bool ode_shape{ false };
    float radius0{ 0.35f }, half0{ 0.55f }, half_now{ 0.55f };
    CharacterHeight height;

    Walker(IWorld& world, const Fvector& feet)
    {
        CharacterDesc d;
        d.radius = 0.35f;
        d.half_height = 0.55f;
        d.position = feet;
        cv = world.create_character(d);
        params.gravity = 19.62f;
        // первый шаг - узнать землю
        CharacterMove m;
        m.dt = ph_dt;
        cv->update(m, r);
        st.on_ground = r.ground == GroundState::on_ground;
        st.ground_normal = r.ground_normal;
    }

    void step()
    {
        if (ode_shape)
        {
            const float hh = std::max(half0 - 0.5f * height.cut(st, r, radius0), 0.01f);
            if (std::abs(hh - half_now) > 0.005f && cv->set_capsule(radius0, hh, false))
                half_now = hh;
        }
        const Fvector move = move_begin(st, in, params, ph_dt, out);
        CharacterMove m;
        m.dt = ph_dt;
        m.velocity = move;
        m.step_up = params.step_up;
        m.stick_down = st.on_ground ? params.stick_down : 0.f;
        cv->update(m, r);
        move_end(st, r, params, out);
        stepups += r.stepped > 0.02f;
        snaps += r.stepped < -0.02f;
    }

    float hspeed() const
    {
        return _sqrt(st.velocity.x * st.velocity.x + st.velocity.z * st.velocity.z);
    }

    Fvector pos() const
    {
        return cv->position();
    }
};

// Статическая сетка из четырёхугольников (по 4 вершины, против часовой сверху - лицом вверх)
BodyId add_quads(IWorld& world, const std::vector<Fvector>& quads, u16 material = 1)
{
    std::vector<u32> idx;
    std::vector<u16> mtl;
    for (u32 q = 0; q + 3 < quads.size(); q += 4)
    {
        // X-Ray: лицо - куда смотрит mknormal(v0, v1, v2)
        idx.insert(idx.end(), { q, q + 1, q + 2, q, q + 2, q + 3 });
        mtl.insert(mtl.end(), { material, material });
    }
    return world.add_static_mesh(quads.data(), u32(quads.size()), idx.data(), mtl.data(), u32(mtl.size()));
}

// Бордюр: коробка высотой h от x0 до x1 по всей ширине
BodyId add_curb(IWorld& world, float x0, float x1, float h)
{
    BodyDesc d;
    d.shape = ShapeType::box;
    d.half_extents = { (x1 - x0) * 0.5f, h * 0.5f, 20.f };
    d.position = { (x0 + x1) * 0.5f, h * 0.5f, 0.f };
    d.mass = 0.f;
    return world.create_body(d);
}
} // namespace

TEST_CASE("character: runs on flat ground at wish speed and stops by friction")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    world->step(ph_dt);
    Walker w(*world, { 0.f, 0.f, 0.f });
    REQUIRE(w.st.on_ground);
    w.in.wish_dir = { 1.f, 0.f, 0.f };
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 200; ++i)
        w.step();
    CHECK(w.st.on_ground);
    CHECK(w.hspeed() == doctest::Approx(3.8f).epsilon(0.01));
    CHECK(w.pos().y == doctest::Approx(0.f).epsilon(0.01));
    w.in.wish_speed = 0.f;
    w.in.wish_dir = {};
    int stop = 0;
    while (w.hspeed() > 0.f && stop < 200)
    {
        w.step();
        ++stop;
    }
    MESSAGE("run 3.8 m/s stops in " << stop * ph_dt << " s");
    CHECK(stop * ph_dt < 0.6f);
}

TEST_CASE("character: runs over curbs 0.15..0.4 m without losing speed")
{
    for (const float h : { 0.15f, 0.3f, 0.4f })
    {
        auto world = create_jolt_world({});
        add_ground(*world);
        add_curb(*world, 3.f, 40.f, h);
        world->step(ph_dt);
        Walker w(*world, { 0.f, 0.f, 0.f });
        w.in.wish_dir = { 1.f, 0.f, 0.f };
        w.in.wish_speed = 3.8f;
        for (int i = 0; i < 60; ++i) // разгон
            w.step();
        float min_speed = 100.f, min_progress = 100.f;
        for (int i = 0; i < 100; ++i)
        {
            const float x0 = w.pos().x;
            w.step();
            min_speed = std::min(min_speed, w.hspeed());
            min_progress = std::min(min_progress, (w.pos().x - x0) / ph_dt);
        }
        MESSAGE("curb " << h << " m: stepups " << w.stepups << ", min speed " << min_speed << ", min progress " << min_progress << " m/s, y " << w.pos().y);
        CHECK(w.pos().y == doctest::Approx(h).epsilon(0.02));
        CHECK(w.stepups >= 1);
        CHECK(min_speed > 3.8f * 0.95f);
        CHECK(w.st.on_ground);
    }
}

TEST_CASE("character: runs down and up a 30 degree ramp on the ground, speed kept")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    // плато 2 м высотой, спуск 30° вдоль +x, внизу - земля
    const float h = 2.f, run = h / std::tan(deg2rad(30.f));
    add_quads(*world,
        {
            { -10.f,   h, -5.f },
            { -10.f,   h,  5.f },
            {   0.f,   h,  5.f },
            {   0.f,   h, -5.f },
            {   0.f,   h, -5.f },
            {   0.f,   h,  5.f },
            {   run, 0.f,  5.f },
            {   run, 0.f, -5.f }
    });
    world->step(ph_dt);
    Walker w(*world, { -5.f, h, 0.f });
    REQUIRE(w.st.on_ground);
    w.in.wish_dir = { 1.f, 0.f, 0.f };
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 100; ++i)
        w.step();
    u32 air = 0, steps = 0;
    float min_speed = 100.f;
    while (w.pos().x < run + 1.f && steps < 500)
    {
        w.step();
        ++steps;
        air += !w.st.on_ground;
        min_speed = std::min(min_speed, w.hspeed());
    }
    MESSAGE("down 30 deg: " << steps << " steps, in air " << air << ", min speed " << min_speed);
    CHECK(air == 0);
    CHECK(min_speed > 3.8f * 0.95f);
    // обратно вверх
    w.in.wish_dir = { -1.f, 0.f, 0.f };
    for (int i = 0; i < 100; ++i)
        w.step();
    air = 0;
    steps = 0;
    min_speed = 100.f;
    while (w.pos().x > 0.f && steps < 500)
    {
        w.step();
        ++steps;
        air += !w.st.on_ground;
        min_speed = std::min(min_speed, w.hspeed());
    }
    MESSAGE("up 30 deg: " << steps << " steps, in air " << air << ", min speed " << min_speed);
    CHECK(air == 0);
    CHECK(min_speed > 3.8f * 0.95f);
}

TEST_CASE("character: bunny hop keeps speed, strafing in the air gains it")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    world->step(ph_dt);
    Walker w(*world, { 0.f, 0.f, 0.f });
    w.in.wish_dir = { 1.f, 0.f, 0.f };
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 100; ++i)
        w.step();
    const float start = w.hspeed();
    // прыжок прямо, клавиша держится: прыгает в шаг приземления
    w.in.jump = true;
    int jumps = 0;
    float min_speed = 100.f;
    for (int i = 0; i < 400; ++i)
    {
        w.step();
        jumps += w.out.jumped;
        min_speed = std::min(min_speed, w.hspeed());
    }
    MESSAGE("straight hops: " << jumps << ", start " << start << ", min " << min_speed << ", end " << w.hspeed());
    CHECK(jumps >= 5);
    CHECK(min_speed > start * 0.99f);

    // стрейф: в воздухе желаемое - под 90° к скорости (поворот мышью со стрейфом)
    float gained = w.hspeed();
    for (int i = 0; i < 400; ++i)
    {
        if (!w.st.on_ground)
        {
            Fvector v{ w.st.velocity.x, 0.f, w.st.velocity.z };
            v.normalize_safe();
            w.in.wish_dir.set(-v.z, 0.f, v.x); // вбок
        }
        w.step();
    }
    MESSAGE("strafe hops: speed " << gained << " -> " << w.hspeed());
    CHECK(w.hspeed() > gained * 1.3f);
}

TEST_CASE("character: slides along a wall, falls off a ledge and lands with impact")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    // стена под 45° к движению
    BodyDesc wall;
    wall.shape = ShapeType::box;
    wall.half_extents = { 0.2f, 2.f, 10.f };
    wall.position = { 5.f, 2.f, 0.f };
    wall.rotation = axis_angle({ 0.f, 1.f, 0.f }, deg2rad(45.f));
    wall.mass = 0.f;
    world->create_body(wall);
    // уступ 3 м
    BodyDesc ledge;
    ledge.shape = ShapeType::box;
    ledge.half_extents = { 5.f, 1.5f, 5.f };
    ledge.position = { -20.f, 1.5f, 0.f };
    ledge.mass = 0.f;
    world->create_body(ledge);
    world->step(ph_dt);

    Walker w(*world, { 0.f, 0.f, 0.f });
    w.in.wish_dir = { 1.f, 0.f, 0.f };
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 300; ++i)
        w.step();
    // упёрся в стену под 45°: вдоль неё - cos 45° от скорости (как в CS)
    MESSAGE("along 45 deg wall: " << w.hspeed());
    CHECK(w.hspeed() > 3.8f * 0.6f);
    CHECK(w.hspeed() < 3.8f * 0.8f);

    Walker f(*world, { -20.f, 3.f, 0.f });
    REQUIRE(f.st.on_ground);
    f.in.wish_dir = { 1.f, 0.f, 0.f };
    f.in.wish_speed = 3.8f;
    float impact = 0.f, air_time = 0.f;
    for (int i = 0; i < 300; ++i)
    {
        f.step();
        air_time += f.st.on_ground ? 0.f : ph_dt;
        if (f.out.landed)
            impact = f.out.impact;
    }
    const float expect = _sqrt(2.f * 19.62f * 3.f);
    MESSAGE("ledge 3 m: air " << air_time << " s, impact " << impact << " (free fall " << expect << ")");
    CHECK(impact == doctest::Approx(expect).epsilon(0.1));
    CHECK(f.pos().y == doctest::Approx(0.f).epsilon(0.02));
}

TEST_CASE("character: filter lets it through passable, capsule resizes")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    BodyDesc bush;
    bush.shape = ShapeType::box;
    bush.half_extents = { 0.5f, 1.f, 5.f };
    bush.position = { 3.f, 1.f, 0.f };
    bush.mass = 0.f;
    bush.material = 7; // «куст»
    world->create_body(bush);
    world->step(ph_dt);
    Walker w(*world, { 0.f, 0.f, 0.f });
    w.cv->set_filter(
        [](CharacterContactInfo& c, void*)
        {
            return c.material != 7;
        },
        nullptr);
    w.in.wish_dir = { 1.f, 0.f, 0.f };
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 300; ++i)
        w.step();
    CHECK(w.pos().x > 6.f);
    CHECK(w.cv->set_capsule(0.35f, 0.2f, false));  // присел
    CHECK(w.cv->set_capsule(0.35f, 0.55f, false)); // встал - места хватает
}

TEST_CASE("character: walks level.cform - stumbles, flights off edges, step-ups")
{
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    std::string root = env ? env : "";
    if (root.size() >= 2 && root.front() == '"' && root.back() == '"')
        root = root.substr(1, root.size() - 2);
    if (root.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA not set - skipped");
        return;
    }
    if (root.back() != '\\' && root.back() != '/')
        root += '/';
    const char* level_env = std::getenv("XR_TEST_LEVEL");
    const std::string level = level_env && level_env[0] ? level_env : "zaton";
    std::ifstream in(root + "levels/" + level + "/level.cform", std::ios::binary);
    if (!in)
    {
        MESSAGE("no levels/" << level << "/level.cform - skipped");
        return;
    }

    struct
    {
        u32 version, vert_count, tri_count;
        float box[6];
    } h;

    in.read(reinterpret_cast<char*>(&h), sizeof(h));
    REQUIRE(h.version == 4);
    std::vector<Fvector> verts(h.vert_count);
    std::vector<CDB::TRI> tris(h.tri_count);
    in.read(reinterpret_cast<char*>(verts.data()), verts.size() * sizeof(Fvector));
    in.read(reinterpret_cast<char*>(tris.data()), tris.size() * sizeof(CDB::TRI));
    REQUIRE(in);
    auto world = create_jolt_world({});
    REQUIRE(add_level_static_mesh(*world, verts.data(), h.vert_count, tris.data(), h.tri_count).valid());
    world->step(ph_dt);

    std::mt19937 rng(248);
    std::uniform_real_distribution<float> X(h.box[0], h.box[3]), Z(h.box[2], h.box[5]), A(0.f, 6.2831853f);
    const float top = h.box[4] + 10.f, range = h.box[4] - h.box[1] + 20.f;
    u32 walks = 0, steps = 0, ground_steps = 0, stumbles = 0, stepups = 0, snaps = 0, flights = 0, lost = 0;
    u32 hop_walks = 0, hops = 0;
    float hop_keep = 0.f, flight_time = 0.f, max_flight = 0.f;
    double update_ns = 0.0;
    u64 max_ns = 0;
    for (int n = 0; n < 400 && walks < 150; ++n)
    {
        const Fvector from{ X(rng), top, Z(rng) };
        RayHit hit;
        if (!world->ray(from, { 0.f, -1.f, 0.f }, range, hit) || hit.normal.y < 0.85f)
            continue;
        Walker w(*world, hit.point);
        if (!w.st.on_ground)
            continue;
        ++walks;
        const float a = A(rng);
        w.in.wish_dir.set(std::cos(a), 0.f, std::sin(a));
        w.in.wish_speed = 3.8f;
        const bool bhop = walks % 3 == 0;
        hop_walks += bhop;
        float air = 0.f, speed_at_jump = 0.f;
        bool jumped_air = false;
        for (int i = 0; i < 600; ++i)
        {
            w.in.jump = bhop && i > 60;
            const Fvector p0 = w.pos();
            const bool ground0 = w.st.on_ground;
            const float speed0 = w.hspeed();
            const auto t0 = std::chrono::steady_clock::now();
            w.step();
            const u64 ns = u64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
            update_ns += double(ns);
            max_ns = std::max(max_ns, ns);
            ++steps;
            if (!_valid(w.pos()) || w.pos().y < h.box[1] - 5.f)
            {
                ++lost;
                break;
            }
            if (w.out.jumped)
            {
                jumped_air = true;
                speed_at_jump = speed0;
            }
            if (w.st.on_ground)
            {
                ++ground_steps;
                if (air > 0.f && !jumped_air)
                {
                    ++flights; // слетел с края без прыжка
                    flight_time += air;
                    max_flight = std::max(max_flight, air);
                }
                if (w.out.landed && jumped_air && bhop && speed_at_jump > 3.f)
                {
                    ++hops;
                    hop_keep += w.hspeed() / speed_at_jump;
                }
                air = 0.f;
                jumped_air = false;
            }
            else
                air += ph_dt;
            // запинка: на земле до и после, стен не было, а прошёл заметно меньше желаемого
            if (ground0 && w.st.on_ground && !w.out.jumped && i > 60)
            {
                bool wall = false;
                for (u32 k = 0; k < w.r.hit_count; ++k)
                    wall |= w.r.hits[k].normal.y < w.params.max_slope_cos;
                Fvector d;
                d.sub(w.pos(), p0);
                const float progress = _sqrt(d.x * d.x + d.z * d.z) / ph_dt;
                if (!wall && speed0 > 3.f && progress < 0.7f * speed0)
                    ++stumbles;
            }
        }
        stepups += w.stepups;
        snaps += w.snaps;
    }
    MESSAGE(level << ": " << walks << " walks (" << hop_walks << " hopping), " << steps << " steps, on ground " << (steps ? 100.f * ground_steps / steps : 0.f)
                  << "%, stumbles " << stumbles << ", step-ups " << stepups << ", snaps down " << snaps << ", flights off edges " << flights << " (mean "
                  << (flights ? flight_time / flights : 0.f) << " s, max " << max_flight << " s), hops " << hops << " keep " << (hops ? hop_keep / hops : 0.f)
                  << ", update " << update_ns / std::max(steps, 1u) / 1000.0 << " us (max " << max_ns / 1000.0 << " us), lost " << lost);
    CHECK(walks > 50);
    // ушли за край карты (ходьба по прямой 23 м от случайной точки) - единицы
    CHECK(lost * 20 <= walks);
    CHECK(stumbles * 1000 <= steps);
}

// --- net263 (P3.1, doc/physics_plan.md §2.10): суставы оболочек ---
namespace
{
// Конечность 0.1 x 0.4 x 0.1, 3 кг, подвешена за верхний конец в начале координат
BodyId add_limb(IWorld& world, u32 group = 0, const Fvector& top = { 0.f, 0.f, 0.f })
{
    RigidDesc d;
    SubShape s;
    s.shape = ShapeType::box;
    s.half_extents.set(0.05f, 0.2f, 0.05f);
    d.shapes.push_back(s);
    d.position.set(top.x, top.y - 0.2f, top.z);
    d.mass = 3.f;
    d.linear_damping = 0.f;
    d.angular_damping = 0.f;
    d.max_angular_velocity = 100.f;
    d.group = group;
    return world.create_rigid(d);
}

// Постоянный момент с демпфированием, пока конечность не упрётся (2 с)
void push(IWorld& world, BodyId body, const Fvector& torque, float seconds = 2.f)
{
    const int steps = int(std::lround(seconds / dt));
    for (int i = 0; i < steps; ++i)
    {
        Fvector w;
        world.get_angular_velocity(body, w);
        Fvector t;
        t.set(torque).mad(w, -0.6f);
        world.add_torque(body, t);
        world.step(dt);
    }
}

constexpr float deg = 3.14159265f / 180.f;
} // namespace

// Знаки - как у ODE (замер 27.09): угол сустава - поворот родителя относительно ребёнка,
// поэтому момент ребёнку по +оси упирает его в НИЖНИЙ предел, по -оси - в верхний.
TEST_CASE("joint: full (jtJoint) - each axis stops at its limit, ODE sign convention")
{
    // ось 0 = X (у родителя), ось 2 = Y (у ребёнка), ось 1 = Y x X = -Z
    const Fvector axes_world[3] = {
        { 1.f, 0.f,  0.f },
        { 0.f, 0.f, -1.f },
        { 0.f, 1.f,  0.f }
    };
    for (int axis = 0; axis < 3; ++axis)
        for (int sign = -1; sign <= 1; sign += 2)
        {
            WorldDesc wd;
            wd.gravity.set(0.f, 0.f, 0.f);
            auto world = create_jolt_world(wd);
            const BodyId limb = add_limb(*world);
            JointDesc jd;
            jd.body2 = limb;
            jd.type = JointType::full;
            jd.axis0.set(1.f, 0.f, 0.f);
            jd.axis2.set(0.f, 1.f, 0.f);
            for (int i = 0; i < 3; ++i)
            {
                jd.limits[i].limited = true;
                jd.limits[i].lo = i == axis ? -0.2f : 0.f;
                jd.limits[i].hi = i == axis ? 0.8f : 0.f;
            }
            const JointId joint = world->create_joint(jd);
            REQUIRE(joint.valid());
            push(*world, limb, Fvector().mul(axes_world[axis], 5.f * float(sign)));
            Fvector a;
            world->joint_angles(joint, a);
            const float angles[3] = { a.x, a.y, a.z };
            const float expected = sign > 0 ? -0.2f : 0.8f;
            INFO("axis " << axis << " sign " << sign << " angles " << a.x << " " << a.y << " " << a.z);
            CHECK(std::abs(angles[axis] - expected) < 1.f * deg);
            for (int i = 0; i < 3; ++i)
                if (i != axis)
                    CHECK(std::abs(angles[i]) < 1.f * deg);
        }
}

// Три свободные оси, сильные моменты в случайных направлениях: углы (в смысле ODE)
// остаются в пределах. SixDOF Jolt (закрутка + качание) здесь выходил до 40° - поэтому
// свой сустав Euler (замер против ODE 27.09: 400 случаев, до 3.7°).
TEST_CASE("joint: full - three free axes stay within limits under random torques")
{
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> u(0.f, 1.f);
    const Fvector basis[3] = {
        { 1.f, 0.f, 0.f },
        { 0.f, 1.f, 0.f },
        { 0.f, 0.f, 1.f }
    };
    const int perms[3][2] = {
        { 2, 1 },
        { 2, 0 },
        { 0, 1 }
    }; // оси 0 и 2 - как BuildGenericJoint
    float worst = 0.f;
    for (int k = 0; k < 60; ++k)
    {
        WorldDesc wd;
        wd.gravity.set(0.f, 0.f, 0.f);
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::full;
        jd.axis0 = basis[perms[k % 3][0]];
        jd.axis2 = basis[perms[k % 3][1]];
        for (int i = 0; i < 3; ++i)
        {
            const float range = 0.2f + u(rng) * 1.2f, mid = (u(rng) - 0.5f) * range;
            jd.limits[i].limited = true;
            jd.limits[i].lo = std::min(0.f, mid - range / 2);
            jd.limits[i].hi = std::max(0.f, mid + range / 2);
        }
        const float th = u(rng) * 6.283f, ph = std::acos(2.f * u(rng) - 1.f);
        const Fvector dir{ std::sin(ph) * std::cos(th), std::cos(ph), std::sin(ph) * std::sin(th) };
        const JointId joint = world->create_joint(jd);
        push(*world, limb, Fvector().mul(dir, k % 2 ? 15.f : 3.f));
        Fvector a;
        world->joint_angles(joint, a);
        const float angles[3] = { a.x, a.y, a.z };
        for (int i = 0; i < 3; ++i)
        {
            const float hi = i == 1 ? std::min(jd.limits[i].hi, 1.35f) : jd.limits[i].hi;
            const float lo = i == 1 ? std::max(jd.limits[i].lo, -1.35f) : jd.limits[i].lo;
            worst = std::max(worst, std::max(lo - angles[i], angles[i] - hi));
        }
    }
    MESSAGE("worst limit excess " << worst / deg << " deg");
    CHECK(worst < 4.f * deg);
}

TEST_CASE("joint: hinge and slider limits, ODE sign convention")
{
    WorldDesc wd;
    wd.gravity.set(0.f, 0.f, 0.f);
    {
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::hinge;
        jd.axis0.set(1.f, 0.f, 0.f);
        jd.limits[0] = { true, -0.3f, 0.6f };
        const JointId joint = world->create_joint(jd);
        push(*world, limb, Fvector{ -4.f, 0.f, 0.f });
        Fvector a;
        world->joint_angles(joint, a);
        CHECK(std::abs(a.x - 0.6f) < 1.f * deg);
        push(*world, limb, Fvector{ 0.f, 4.f, 4.f }); // поперёк оси - не поворачивает
        world->joint_angles(joint, a);
        CHECK(std::abs(a.x - 0.6f) < 2.f * deg);
    }
    {
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::slider;
        jd.anchor.set(0.f, -0.2f, 0.f);
        jd.axis0.set(0.f, 1.f, 0.f);
        jd.limits[0] = { true, -0.1f, 0.25f }; // сдвиг (ODE: родитель относительно ребёнка)
        jd.limits[1] = { true, 0.f, 0.f };     // поворот вокруг оси заперт
        const JointId joint = world->create_joint(jd);
        for (int i = 0; i < 120; ++i) // тянем ребёнка вниз: -Y
        {
            world->add_force(limb, Fvector{ 0.f, -60.f, 0.f });
            world->step(dt);
        }
        Fvector a;
        world->joint_angles(joint, a);
        CHECK(std::abs(a.x - 0.25f) < 0.01f); // ребёнок ушёл на -0.25 - в смысле ODE +0.25
        CHECK(position(*world, limb).y == doctest::Approx(-0.45f).epsilon(0.02));
    }
}

TEST_CASE("joint: bodies of one group do not collide, of different groups do")
{
    for (u32 other_group : { 1u, 2u })
    {
        auto world = create_jolt_world({});
        add_ground(*world);
        RigidDesc d;
        SubShape s;
        s.shape = ShapeType::box;
        s.half_extents.set(0.2f, 0.2f, 0.2f);
        d.shapes.push_back(s);
        d.mass = 5.f;
        d.group = 1;
        d.position.set(0.f, 0.2f, 0.f);
        const BodyId a = world->create_rigid(d);
        d.group = other_group;
        d.position.set(0.1f, 0.25f, 0.f); // глубоко в первом
        const BodyId b = world->create_rigid(d);
        run(*world, 1.f);
        const float dx = std::abs(position(*world, b).x - position(*world, a).x);
        if (other_group == 1)
            CHECK(dx < 0.15f); // своя группа - проходят друг сквозь друга
        else
            CHECK(dx > 0.35f); // чужая - растолкались
    }
}

// Цепочка из 6 звеньев на суставах full падает на землю: ложится, не дрожит, засыпает
TEST_CASE("joint: chain of 6 limbs on full joints falls, comes to rest and sleeps")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    std::vector<BodyId> limbs;
    std::vector<JointId> joints;
    Fvector top{ 0.f, 3.f, 0.f };
    for (int i = 0; i < 6; ++i)
    {
        const BodyId limb = add_limb(*world, 7, top);
        if (!limbs.empty())
        {
            JointDesc jd;
            jd.body1 = limbs.back();
            jd.body2 = limb;
            jd.type = JointType::full;
            jd.anchor = top;
            jd.axis0.set(0.f, 0.f, 1.f);
            jd.axis2.set(0.f, 1.f, 0.f);
            jd.limits[0] = { true, -0.7f, 0.7f };
            jd.limits[1] = { true, -0.5f, 0.5f };
            jd.limits[2] = { true, -0.3f, 0.3f };
            jd.friction = 0.5f;
            joints.push_back(world->create_joint(jd));
        }
        limbs.push_back(limb);
        top.y -= 0.4f;
    }
    world->add_impulse(limbs.front(), Fvector{ 3.f, 0.f, 1.f });
    run(*world, 6.f);
    int awake = 0;
    float speed = 0.f;
    for (BodyId limb : limbs)
    {
        awake += world->is_active(limb) ? 1 : 0;
        Fvector v;
        world->get_linear_velocity(limb, v);
        speed = std::max(speed, v.magnitude());
        CHECK(position(*world, limb).y > 0.f); // не провалилось сквозь землю
    }
    for (JointId j : joints)
    {
        Fvector a;
        world->joint_angles(j, a);
        CHECK(std::abs(a.x) < 0.7f + 3.f * deg);
        CHECK(std::abs(a.y) < 0.5f + 3.f * deg);
        CHECK(std::abs(a.z) < 0.3f + 3.f * deg);
    }
    MESSAGE("awake " << awake << ", max speed " << speed);
    CHECK(speed < 0.05f);
    CHECK(awake == 0);
}

// net266: сопротивление воздуха каждый шаг (как CJoltElement::BeforeStep) не мешает сну;
// через add_force (EActivation::Activate) таймер сна сбрасывался и тело не засыпало никогда
TEST_CASE("sleep: per-step drag keeps sleep, add_force does not")
{
    for (bool quiet : { true, false })
    {
        auto world = create_jolt_world({});
        add_ground(*world);
        const BodyId box = add_box(*world, Fvector{ 0.f, 1.f, 0.f });
        for (int i = 0; i < int(4.f / dt); ++i)
        {
            Fvector v, w;
            world->get_linear_velocity(box, v);
            world->get_angular_velocity(box, w);
            const Fvector f = Fvector().mul(v, -0.5f), t = Fvector().mul(w, -0.5f);
            if (quiet)
                world->add_drag(box, f, t);
            else if (world->is_active(box))
            {
                world->add_force(box, f);
                world->add_torque(box, t);
            }
            world->step(dt);
        }
        MESSAGE(std::string(quiet ? "add_drag" : "add_force") << ": awake " << world->is_active(box));
        CHECK(world->is_active(box) == !quiet);
    }
}

// net267: мотор сустава, как ODE (замер probe 27.09: hinge по +Y, пределы [-0.2, 1.2], мотор
// FMax 100: скорость +1 ведёт угол ODE к 1.2, -1 - к -0.2; скорость угла - заданная). Так
// двери ph_door закрываются и открываются set_max_force_and_velocity
TEST_CASE("joint: motors drive the ODE angle (hinge, full, wheel, slider)")
{
    WorldDesc wd;
    wd.gravity.set(0.f, 0.f, 0.f);
    const auto angle = [](IWorld& w, JointId j, int i)
    {
        Fvector a;
        w.joint_angles(j, a);
        return i == 0 ? a.x : (i == 1 ? a.y : a.z);
    };
    const auto run_s = [](IWorld& w, float s)
    {
        for (int i = 0; i < int(std::lround(s / dt)); ++i)
            w.step(dt);
    };
    SUBCASE("hinge")
    {
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::hinge;
        jd.axis0.set(1.f, 0.f, 0.f); // поперёк конечности: вокруг своей оси она "не движется" и засыпает
        jd.limits[0] = { true, -0.2f, 1.2f };
        const JointId j = world->create_joint(jd);
        world->joint_motor(j, 0, 100.f, 1.f);
        run_s(*world, 0.5f);
        MESSAGE("hinge: 0.5 s at +1 -> " << angle(*world, j, 0));
        CHECK(angle(*world, j, 0) == doctest::Approx(0.5f).epsilon(0.1));
        run_s(*world, 1.5f);
        CHECK(angle(*world, j, 0) == doctest::Approx(1.2f).epsilon(0.03));
        world->joint_motor(j, 0, 100.f, -1.f);
        run_s(*world, 3.f);
        CHECK(angle(*world, j, 0) == doctest::Approx(-0.2f).epsilon(0.1));
        world->joint_motor(j, 0, 0.f, 0.f);                           // свободна: толчок проворачивает
        world->set_angular_velocity(limb, Fvector{ -3.f, 0.f, 0.f }); // шарнир оставит ~1/4 (момент инерции у оси)
        run_s(*world, 0.5f);
        CHECK(angle(*world, j, 0) > 0.f);
    }
    SUBCASE("full (door, EulerJoint)")
    {
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::full;
        jd.axis0.set(1.f, 0.f, 0.f);
        jd.axis2.set(0.f, 1.f, 0.f);
        jd.limits[0] = { true, -0.2f, 1.2f };
        jd.limits[1] = { true, 0.f, 0.f };
        jd.limits[2] = { true, 0.f, 0.f };
        const JointId j = world->create_joint(jd);
        world->joint_motor(j, 0, 100.f, 1.f);
        run_s(*world, 0.5f);
        MESSAGE("full: 0.5 s at +1 -> " << angle(*world, j, 0));
        CHECK(angle(*world, j, 0) == doctest::Approx(0.5f).epsilon(0.1));
        run_s(*world, 1.5f);
        CHECK(angle(*world, j, 0) == doctest::Approx(1.2f).epsilon(0.05));
        world->joint_motor(j, 0, 100.f, -1.f);
        run_s(*world, 3.f);
        CHECK(angle(*world, j, 0) == doctest::Approx(-0.2f).epsilon(0.1));
    }
    SUBCASE("wheel: steering locked, spin by motor")
    {
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::wheel;
        jd.axis0.set(0.f, 0.f, 1.f); // руль
        jd.axis2.set(1.f, 0.f, 0.f); // вращение
        jd.limits[0] = { true, 0.f, 0.f };
        const JointId j = world->create_joint(jd);
        world->joint_motor(j, 1, 100.f, 2.f);
        run_s(*world, 0.5f);
        MESSAGE("wheel: spin " << angle(*world, j, 1) << ", steer " << angle(*world, j, 0));
        CHECK(angle(*world, j, 1) == doctest::Approx(1.f).epsilon(0.1));
        CHECK(std::abs(angle(*world, j, 0)) < 0.01f);
        world->set_angular_velocity(limb, Fvector{ 0.f, 0.f, 3.f }); // руль заперт
        run_s(*world, 0.2f);
        CHECK(std::abs(angle(*world, j, 0)) < 0.02f);
    }
    SUBCASE("slider")
    {
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::slider;
        jd.axis0.set(1.f, 0.f, 0.f);
        jd.limits[0] = { true, -0.1f, 0.3f };
        jd.limits[1] = { true, 0.f, 0.f };
        const JointId j = world->create_joint(jd);
        world->joint_motor(j, 0, 500.f, 0.2f);
        run_s(*world, 0.5f);
        MESSAGE("slider: 0.5 s at +0.2 -> " << angle(*world, j, 0));
        CHECK(angle(*world, j, 0) == doctest::Approx(0.1f).epsilon(0.15));
        run_s(*world, 2.f);
        CHECK(angle(*world, j, 0) == doctest::Approx(0.3f).epsilon(0.05));
    }
}

// net273: лестница-пандус под низким перекрытием - как в Скадовске (Затон, замер cform 27.09):
// пандус 38° (n = -0.62, 0.79), над его началом перекрытие нижнего этажа в 2.44 м от пола.
// Цилиндр в 1.85 м (рост ODE по коробке) стоит на склоне кромкой дна - поднят на r*tg - и
// упирается головой; рост как у персонажа ODE (шапка-сфера, колесо внизу) проходит
TEST_CASE("character: ramp stair under a low ceiling (Skadovsk) - ODE-like height passes")
{
    const auto build = [](IWorld& world)
    {
        const float top = 2.435f, x1 = 3.1f;
        add_quads(world,
            {
                { -4.f, 0.f, -2.f },
                { -4.f, 0.f,  2.f },
                {  0.f, 0.f,  2.f },
                {  0.f, 0.f, -2.f }, // пол
                {  0.f, 0.f, -2.f },
                {  0.f, 0.f,  2.f },
                {   x1, top,  2.f },
                {   x1, top, -2.f }, // пандус
                {   x1, top, -2.f },
                {   x1, top,  2.f },
                {  8.f, top,  2.f },
                {  8.f, top, -2.f }
        });  // верхний этаж
        BodyDesc d; // перекрытие над началом пандуса: низ 2.436, край - в 0.36 м за началом
        d.shape = ShapeType::box;
        d.half_extents = { 2.18f, 0.045f, 2.f };
        d.position = { -1.82f, 2.481f, 0.f };
        d.mass = 0.f;
        world.create_body(d);
    };
    for (bool ode : { false, true })
    {
        auto world = create_jolt_world({});
        build(*world);
        world->step(ph_dt);
        Walker w(*world, { -1.5f, 0.f, 0.f });
        w.cv->set_capsule(0.35f, 0.575f, true); // 1.85 м, как у актёра
        w.half0 = w.half_now = 0.575f;
        w.ode_shape = ode;
        w.in.wish_dir.set(1.f, 0.f, 0.f);
        w.in.wish_speed = 3.8f;
        int reached = -1;
        for (int i = 0; i < 400 && reached < 0; ++i)
        {
            w.step();
            if (w.pos().y > 2.3f)
                reached = i;
        }
        MESSAGE(std::string(ode ? "ODE-like height" : "cylinder 1.85") << ": " << std::string(reached < 0 ? "stuck" : "reached upper floor") << " at x "
                                                                       << w.pos().x << ", y " << w.pos().y << ", t " << (reached < 0 ? 0.f : reached * ph_dt));
        if (ode)
            CHECK(reached >= 0);
    }
}

// net273: та же лестница в самом Скадовске (level.cform Затона, XR_TEST_GAMEDATA): снизу, из
// [0.6, -3.0, 29.55] по +X - на верхнюю палубу (-0.58) рост как у актёра, 1.85 м
TEST_CASE("character: Skadovsk stair on zaton level.cform")
{
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    std::string root = env ? env : "";
    if (root.size() >= 2 && root.front() == '"' && root.back() == '"')
        root = root.substr(1, root.size() - 2);
    if (root.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA not set - skipped");
        return;
    }
    if (root.back() != '\\' && root.back() != '/')
        root += '/';
    std::ifstream in(root + "levels/zaton/level.cform", std::ios::binary);
    if (!in)
    {
        MESSAGE("no levels/zaton/level.cform - skipped");
        return;
    }

    struct
    {
        u32 version, vert_count, tri_count;
        float box[6];
    } h;

    in.read(reinterpret_cast<char*>(&h), sizeof(h));
    REQUIRE(h.version == 4);
    std::vector<Fvector> verts(h.vert_count);
    std::vector<CDB::TRI> tris(h.tri_count);
    in.read(reinterpret_cast<char*>(verts.data()), verts.size() * sizeof(Fvector));
    in.read(reinterpret_cast<char*>(tris.data()), tris.size() * sizeof(CDB::TRI));
    REQUIRE(in);
    auto world = create_jolt_world({});
    REQUIRE(add_level_static_mesh(*world, verts.data(), h.vert_count, tris.data(), h.tri_count).valid());
    world->step(ph_dt);
    RayHit hit;
    REQUIRE(world->ray({ 0.6f, -2.f, 29.55f }, { 0.f, -1.f, 0.f }, 3.f, hit));
    Walker w(*world, hit.point);
    w.cv->set_capsule(0.35f, 0.575f, true);
    w.half0 = w.half_now = 0.575f;
    w.ode_shape = true;
    w.in.wish_dir.set(1.f, 0.f, 0.f);
    w.in.wish_speed = 3.8f;
    int reached = -1;
    for (int i = 0; i < 400 && reached < 0; ++i)
    {
        w.step();
        if (w.pos().y > -0.7f)
            reached = i;
    }
    MESSAGE("Skadovsk stair: " << (reached < 0 ? std::string("stuck") : std::string("upper deck")) << " at x " << w.pos().x << ", y " << w.pos().y << ", t "
                               << (reached < 0 ? 0.f : reached * ph_dt) << " s");
    CHECK(reached >= 0);
}

// net274: крутая лестница с невидимым пандусом актёра (кран Затона: материал «fake», 57°) -
// по пандусу актёр идёт (set_ramp_filter: земля до 70°), по такому же склону без пандуса - нет
TEST_CASE("character: actor ramp material walkable up to 70 deg, same slope otherwise not")
{
    const float ang = 57.f * 3.14159265f / 180.f, run = 2.f, rise = run * std::tan(ang);
    for (u16 mtl : { u16(80), u16(7) })
    {
        auto world = create_jolt_world({});
        add_quads(*world,
            {
                {      -4.f,  0.f, -2.f },
                {      -4.f,  0.f,  2.f },
                {       0.f,  0.f,  2.f },
                {       0.f,  0.f, -2.f },
                {       run, rise, -2.f },
                {       run, rise,  2.f },
                { run + 4.f, rise,  2.f },
                { run + 4.f, rise, -2.f }
        });
        add_quads(*world,
            {
                { 0.f,  0.f, -2.f },
                { 0.f,  0.f,  2.f },
                { run, rise,  2.f },
                { run, rise, -2.f }
        },
            mtl);
        world->step(ph_dt);
        Walker w(*world, { -1.5f, 0.f, 0.f });
        w.cv->set_ramp_filter(
            [](u16 m, void*)
            {
                return m == 80;
            },
            nullptr, w.params.ramp_slope_cos);
        w.cv->set_capsule(0.35f, 0.575f, true);
        w.half0 = w.half_now = 0.575f;
        w.ode_shape = true;
        w.in.wish_dir.set(1.f, 0.f, 0.f);
        w.in.wish_speed = 3.8f;
        int reached = -1;
        for (int i = 0; i < 400 && reached < 0; ++i)
        {
            w.step();
            if (w.pos().y > rise - 0.1f)
                reached = i;
        }
        MESSAGE("57 deg, material " << mtl << ": " << std::string(reached < 0 ? "stays" : "climbs") << ", y " << w.pos().y << " of " << rise << ", t "
                                    << (reached < 0 ? 0.f : reached * ph_dt));
        if (mtl == 80)
            CHECK(reached >= 0);
        else
            CHECK(reached < 0);
    }
}

// net274: порог 7 см шириной 10 см в дверном проёме (Затон, [121.9, -7.3, 183]): подъём на полную
// ступеньку (0.45 м) упирается головой в перемычку 2.0 м - шаг ниже, на высоту упора
TEST_CASE("character: doorway threshold under a lintel is stepped over")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    const auto box = [&](float x0, float x1, float y0, float y1, float z0, float z1)
    {
        BodyDesc d;
        d.shape = ShapeType::box;
        d.half_extents = { (x1 - x0) * 0.5f, (y1 - y0) * 0.5f, (z1 - z0) * 0.5f };
        d.position = { (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f };
        d.mass = 0.f;
        world->create_body(d);
    };
    box(0.f, 0.1f, 0.f, 0.07f, -0.6f, 0.6f);     // порог
    box(-0.15f, 0.25f, 2.0f, 2.6f, -0.6f, 0.6f); // перемычка
    box(-0.15f, 0.25f, 0.f, 2.6f, 0.6f, 1.2f);   // косяки
    box(-0.15f, 0.25f, 0.f, 2.6f, -1.2f, -0.6f);
    world->step(ph_dt);
    Walker w(*world, { -1.f, 0.f, 0.f });
    w.cv->set_capsule(0.35f, 0.575f, true);
    w.half0 = w.half_now = 0.575f;
    w.ode_shape = true;
    w.in.wish_dir.set(1.f, 0.f, 0.f);
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 150; ++i)
        w.step();
    MESSAGE("threshold: x " << w.pos().x << ", step-ups " << w.stepups);
    CHECK(w.pos().x > 1.f);
}

// net276 (P3.4): нагрузка сустава - основа разлома (ODE: dJointFeedback)
TEST_CASE("joint: load of a fixed joint - weight of a hanging part and a hit impulse")
{
    {
        // часть 3 кг висит на суставе fixed у мира: сила - вес, момент - вес на плече 0.2 м
        WorldDesc wd;
        auto world = create_jolt_world(wd);
        const BodyId limb = add_limb(*world);
        JointDesc jd;
        jd.body2 = limb;
        jd.type = JointType::fixed;
        jd.anchor.set(0.f, 0.f, 0.f);
        const JointId joint = world->create_joint(jd);
        for (int i = 0; i < 30; ++i)
            world->step(dt);
        world->activate(limb);
        world->step(dt);
        Fvector f, t;
        REQUIRE(world->joint_load(joint, f, t));
        CHECK(f.magnitude() == doctest::Approx(3.f * 9.81f).epsilon(0.05));
        CHECK(t.magnitude() < 1.f); // центр масс под якорем - момента нет
    }
    {
        // невесомость, две части 3 кг на fixed; удар 6 Н·с по одной вдоль линии центров: сустав
        // передаёт половину за шаг - сила 3 / dt (ODE: F2·m1/(m1+m2), импульс удара / шаг)
        WorldDesc wd;
        wd.gravity.set(0.f, 0.f, 0.f);
        auto world = create_jolt_world(wd);
        const BodyId a = add_limb(*world, 1);
        const BodyId b = add_limb(*world, 1, Fvector{ 0.f, -0.4f, 0.f });
        JointDesc jd;
        jd.body1 = a;
        jd.body2 = b;
        jd.type = JointType::fixed;
        jd.anchor.set(0.f, -0.4f, 0.f);
        const JointId joint = world->create_joint(jd);
        world->step(dt);
        world->add_impulse(b, Fvector{ 0.f, 6.f, 0.f });
        world->step(dt);
        Fvector f, t;
        REQUIRE(world->joint_load(joint, f, t));
        CHECK(f.magnitude() * dt == doctest::Approx(3.f).epsilon(0.1));
        Fvector va, vb;
        world->get_linear_velocity(a, va);
        world->get_linear_velocity(b, vb);
        CHECK(va.y == doctest::Approx(1.f).epsilon(0.05));
        CHECK(vb.y == doctest::Approx(1.f).epsilon(0.05));
    }
}

TEST_CASE("joint: set_group - parts of one group start to collide after a split")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    RigidDesc d;
    SubShape s;
    s.shape = ShapeType::box;
    s.half_extents.set(0.2f, 0.2f, 0.2f);
    d.shapes.push_back(s);
    d.mass = 5.f;
    d.group = 7;
    d.position.set(0.f, 0.2f, 0.f);
    const BodyId a = world->create_rigid(d);
    d.position.set(0.1f, 0.25f, 0.f);
    const BodyId b = world->create_rigid(d);
    run(*world, 0.2f);
    CHECK(std::abs(position(*world, b).x - position(*world, a).x) < 0.15f);
    world->set_group(b, 0);
    world->activate(a);
    world->activate(b);
    run(*world, 1.f);
    CHECK(std::abs(position(*world, b).x - position(*world, a).x) > 0.35f);
}

// net276 (P3.4): скелет skelet_crash - 15 частей по 10 кг на ломких суставах fixed (порог ODE:
// |сила| * 0.01 > 100). Лежит, падает с 0.3 м: нагрузка при ударе о землю ниже порога (сам не
// рассыпается). Удар по кисти 120 Н·с: у ODE сила разлома 120 / шаг * 140 / 150 = 112 % порога;
// решатель Jolt итерационный и размазывает его по шагам (пик ~60 %) - поэтому удары оболочка
// считает формулой ODE (CJoltShell::CheckImpacts), а сустав - только для падений и столкновений
TEST_CASE("joint: breakable skeleton on fixed joints - landing stays below the limit, a hit is smeared")
{
    constexpr float factor = 0.01f, break_force = 100.f;
    auto world = create_jolt_world({});
    add_ground(*world);

    struct Part
    {
        Fvector pos, half;
        int parent;
    };

    // лежит на спине вдоль X, высота 0.3 м над землёй
    const float y = 0.4f;
    const std::vector<Part> parts = {
        {      { 0.f, y, 0.f }, { 0.12f, 0.08f, 0.15f }, -1 }, // root (таз)
        {   { -0.3f, y, 0.1f }, { 0.18f, 0.06f, 0.06f },  0 }, // нога л.
        {   { -0.7f, y, 0.1f }, { 0.18f, 0.05f, 0.05f },  1 },
        {  { -0.95f, y, 0.1f }, { 0.06f, 0.04f, 0.08f },  2 },
        {  { -0.3f, y, -0.1f }, { 0.18f, 0.06f, 0.06f },  0 }, // нога п.
        {  { -0.7f, y, -0.1f }, { 0.18f, 0.05f, 0.05f },  4 },
        { { -0.95f, y, -0.1f }, { 0.06f, 0.04f, 0.08f },  5 },
        {     { 0.3f, y, 0.f }, { 0.18f, 0.08f, 0.15f },  0 }, // торс
        {     { 0.6f, y, 0.f },    { 0.1f, 0.1f, 0.1f },  7 }, // голова
        {    { 0.4f, y, 0.3f }, { 0.05f, 0.05f, 0.14f },  7 }, // рука л.
        {   { 0.4f, y, 0.58f }, { 0.05f, 0.04f, 0.14f },  9 },
        {    { 0.4f, y, 0.8f }, { 0.06f, 0.03f, 0.08f }, 10 },
        {   { 0.4f, y, -0.3f }, { 0.05f, 0.05f, 0.14f },  7 }, // рука п.
        {  { 0.4f, y, -0.58f }, { 0.05f, 0.04f, 0.14f }, 12 },
        {   { 0.4f, y, -0.8f }, { 0.06f, 0.03f, 0.08f }, 13 },
    };
    std::vector<BodyId> bodies;
    std::vector<JointId> joints;
    for (const Part& p : parts)
    {
        RigidDesc d;
        SubShape s;
        s.shape = ShapeType::box;
        s.half_extents = p.half;
        d.shapes.push_back(s);
        d.position = p.pos;
        d.mass = 10.f;
        d.group = 5;
        bodies.push_back(world->create_rigid(d));
        if (p.parent >= 0)
        {
            JointDesc jd;
            jd.body1 = bodies[p.parent];
            jd.body2 = bodies.back();
            jd.type = JointType::fixed;
            jd.anchor = Fvector().add(p.pos, parts[p.parent].pos).mul(0.5f);
            joints.push_back(world->create_joint(jd));
        }
    }
    const auto peak = [&]
    {
        float r = 0.f;
        for (const JointId j : joints)
        {
            Fvector f, t;
            if (world->joint_load(j, f, t))
                r = std::max(r, f.magnitude() * factor / break_force);
        }
        return r;
    };
    float landing = 0.f;
    for (int i = 0; i < 300; ++i)
    {
        world->step(ph_dt);
        landing = std::max(landing, peak());
    }
    MESSAGE("landing peak " << landing * 100.f << "% of limit, rest y " << position(*world, bodies[0]).y);
    CHECK(landing < 0.5f);
    CHECK(position(*world, bodies[0]).y < 0.2f); // лёг
    // удар по кисти 120 Н·с (пуля ODE: импульс / шаг в силу удара)
    world->activate(bodies[11]);
    world->add_impulse(bodies[11], Fvector{ 0.f, 20.f, 120.f });
    float hit = 0.f;
    for (int i = 0; i < 5; ++i)
    {
        world->step(ph_dt);
        hit = std::max(hit, peak());
    }
    MESSAGE("hit peak " << hit * 100.f << "% of limit");
    CHECK(hit > 0.3f); // сустав удар несёт,
    CHECK(hit < 1.f);  // но за шаг - не весь
}

// net277: луч по статике видит обе стороны треугольника и не видит подвижные тела
TEST_CASE("ray_static: both sides of level triangles, no dynamic bodies")
{
    auto world = create_jolt_world({});
    add_quads(*world,
        {
            { -5.f, 0.f, -5.f },
            { -5.f, 0.f,  5.f },
            {  5.f, 0.f,  5.f },
            {  5.f, 0.f, -5.f }
    });
    add_box(*world, Fvector{ 0.f, 1.f, 0.f });
    RayHit hit;
    // сверху: ящик пропущен, земля лицом к лучу
    REQUIRE(world->ray_static(Fvector{ 0.f, 3.f, 0.f }, Fvector{ 0.f, -1.f, 0.f }, 5.f, hit));
    CHECK(hit.point.y == doctest::Approx(0.f).epsilon(0.01));
    CHECK(hit.normal.y > 0.9f);
    // снизу: обратная сторона, нормаль та же (лицевая) - dir·normal > 0
    REQUIRE(world->ray_static(Fvector{ 0.f, -1.f, 0.f }, Fvector{ 0.f, 1.f, 0.f }, 5.f, hit));
    CHECK(hit.point.y == doctest::Approx(0.f).epsilon(0.01));
    CHECK(hit.normal.y > 0.9f);
}

// net278: капсула видит подвижные тела (и кинематические), но не капсулы персонажей
TEST_CASE("overlap_capsule: dynamic and kinematic bodies, not character capsules")
{
    WorldDesc wd;
    wd.gravity.set(0.f, 0.f, 0.f);
    auto world = create_jolt_world(wd);
    const BodyId box = add_box(*world, Fvector{ 0.f, 1.f, 0.f });
    BodyDesc cd;
    cd.shape = ShapeType::capsule;
    cd.radius = 0.3f;
    cd.half_height = 0.5f;
    cd.position.set(0.3f, 1.f, 0.f);
    cd.kinematic = true;
    cd.mass = 80.f;
    world->create_body(cd); // капсула персонажа
    IWorld::Overlap hits[4];
    u32 n = world->overlap_capsule(Fvector{ 0.2f, 1.f, 0.f }, 0.3f, 0.5f, {}, hits, 4);
    REQUIRE(n == 1);
    CHECK(hits[0].body.value == box.value);
    CHECK(!hits[0].kinematic);
    world->set_fixed(box, true);
    n = world->overlap_capsule(Fvector{ 0.2f, 1.f, 0.f }, 0.3f, 0.5f, {}, hits, 4);
    REQUIRE(n == 1);
    CHECK(hits[0].kinematic);
    CHECK(world->overlap_capsule(Fvector{ 3.f, 1.f, 0.f }, 0.3f, 0.5f, {}, hits, 4) == 0);
}

// net280: TryPosition НПС - проход капсулы видит тела и капсулы персонажей, статику - нет
TEST_CASE("cast_capsule_dynamic: bodies and characters block, static does not")
{
    WorldDesc wd;
    wd.gravity.set(0.f, 0.f, 0.f);
    auto world = create_jolt_world(wd);
    // стена статики поперёк пути
    add_quads(*world,
        {
            { 2.f, 0.f, -5.f },
            { 2.f, 3.f, -5.f },
            { 2.f, 3.f,  5.f },
            { 2.f, 0.f,  5.f }
    });
    IWorld::CastHit hit;
    CHECK(!world->cast_capsule_dynamic(Fvector{ 0.f, 1.f, 0.f }, Fvector{ 4.f, 0.f, 0.f }, 0.3f, 0.5f, {}, hit));
    const BodyId box = add_box(*world, Fvector{ 3.f, 1.f, 0.f });
    REQUIRE(world->cast_capsule_dynamic(Fvector{ 0.f, 1.f, 0.f }, Fvector{ 4.f, 0.f, 0.f }, 0.3f, 0.5f, {}, hit));
    CHECK(hit.body.value == box.value);
    CHECK(!hit.character);
    CHECK(hit.fraction == doctest::Approx((3.f - 0.25f - 0.3f) / 4.f).epsilon(0.05));
    BodyDesc cd;
    cd.shape = ShapeType::capsule;
    cd.radius = 0.3f;
    cd.half_height = 0.5f;
    cd.position.set(1.f, 1.f, 0.f);
    cd.kinematic = true;
    cd.mass = 80.f;
    const BodyId npc = world->create_body(cd);
    REQUIRE(world->cast_capsule_dynamic(Fvector{ 0.f, 1.f, 0.f }, Fvector{ 4.f, 0.f, 0.f }, 0.3f, 0.5f, {}, hit));
    CHECK(hit.character);
    // своя капсула - не видна
    REQUIRE(world->cast_capsule_dynamic(Fvector{ 1.f, 1.f, 0.f }, Fvector{ 3.f, 0.f, 0.f }, 0.3f, 0.5f, npc, hit));
    CHECK(hit.body.value == box.value);
}

// net283: подъём в катакомбах Затона - бугристый пол 42-55°. При пределе наклона 45° (как в
// Source) капсула соскальзывает и стоит (прогон 27.09: «сложности с такими поверхностями»); у
// ODE актёр его брал. С ph_mv_slope 55 - наверху за ~1.5 с
TEST_CASE("character: Zaton catacombs climb (bumpy 42-55 deg floor)")
{
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    std::string root = env ? env : "";
    if (root.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA not set - skipped");
        return;
    }
    if (root.back() != '\\' && root.back() != '/')
        root += '/';
    std::ifstream in(root + "levels/zaton/level.cform", std::ios::binary);
    if (!in)
    {
        MESSAGE("no levels/zaton/level.cform - skipped");
        return;
    }

    struct
    {
        u32 version, vert_count, tri_count;
        float box[6];
    } h;

    in.read(reinterpret_cast<char*>(&h), sizeof(h));
    REQUIRE(h.version == 4);
    std::vector<Fvector> verts(h.vert_count);
    std::vector<CDB::TRI> tris(h.tri_count);
    in.read(reinterpret_cast<char*>(verts.data()), verts.size() * sizeof(Fvector));
    in.read(reinterpret_cast<char*>(tris.data()), tris.size() * sizeof(CDB::TRI));
    REQUIRE(in);
    auto world = create_jolt_world({});
    REQUIRE(add_level_static_mesh(*world, verts.data(), h.vert_count, tris.data(), h.tri_count).valid());
    world->step(ph_dt);
    const Fvector a{ -130.8f, 0.f, -218.3f }, b{ -122.9f, 0.f, -223.6f }; // путь актёра из лога прогона
    Fvector start;
    start.lerp(a, b, 0.3f);
    RayHit hit;
    REQUIRE(world->ray({ start.x, -10.3f, start.z }, { 0.f, -1.f, 0.f }, 3.f, hit));
    for (float slope : { 45.f, 55.f })
    {
        Walker w(*world, hit.point);
        w.params.max_slope_cos = std::cos(slope * 3.14159265f / 180.f);
        w.cv->set_max_slope(w.params.max_slope_cos);
        w.in.wish_dir.sub(b, a);
        w.in.wish_dir.y = 0.f;
        w.in.wish_dir.normalize();
        w.in.wish_speed = 3.8f;
        int reached = -1;
        for (int i = 0; i < 600 && reached < 0; ++i)
        {
            w.step();
            if (w.pos().y > -8.2f)
                reached = i;
        }
        MESSAGE("catacombs, slope " << slope << ": " << (reached < 0 ? std::string("stuck") : std::string("up")) << " at y " << w.pos().y << ", t "
                                    << (reached < 0 ? 0.f : reached * ph_dt) << " s");
        if (slope < 50.f)
            CHECK(reached < 0); // замер: так было в игре
        else
            CHECK(reached >= 0);
    }
}

// net285 (P3.6): CollideAll оболочки Jolt - глубина кости в земле (анимация смерти у ODE по ней
// останавливается и переходит в рэгдолл); тела своей группы не в счёт
TEST_CASE("collide_capsule_static: capsule in a pillar (back faces too), bodies ignored")
{
    WorldDesc wd;
    wd.gravity.set(0.f, 0.f, 0.f);
    auto world = create_jolt_world(wd);
    add_quads(*world,
        {
            { -5.f, 0.f, -5.f },
            { -5.f, 0.f,  5.f },
            {  5.f, 0.f,  5.f },
            {  5.f, 0.f, -5.f }
    });
    // стена опоры: плоскость x = 1 лицом к -x (сквозь неё с обратной стороны)
    add_quads(*world,
        {
            { 1.f, 0.f, -5.f },
            { 1.f, 5.f, -5.f },
            { 1.f, 5.f,  5.f },
            { 1.f, 0.f,  5.f }
    });
    IWorld::BodyContact c;
    // над землёй, далеко от стены - нет
    CHECK_FALSE(world->collide_capsule_static(Fvector{ 0.f, 1.2f, 0.f }, 0.3f, 0.6f, c));
    // перед стеной на 20 см в неё
    REQUIRE(world->collide_capsule_static(Fvector{ 0.9f, 1.2f, 0.f }, 0.3f, 0.6f, c));
    CHECK(c.is_static);
    CHECK(c.depth == doctest::Approx(0.2f).epsilon(0.1));
    // за стеной (с обратной стороны), тоже на 20 см - видно
    REQUIRE(world->collide_capsule_static(Fvector{ 1.1f, 1.2f, 0.f }, 0.3f, 0.6f, c));
    CHECK(c.depth > 0.15f);
    // подвижное тело не в счёт
    RigidDesc d;
    SubShape s;
    s.shape = ShapeType::box;
    s.half_extents.set(0.5f, 0.5f, 0.5f);
    d.shapes.push_back(s);
    d.mass = 3.f;
    d.position.set(-2.f, 1.2f, 0.f);
    world->create_rigid(d);
    CHECK_FALSE(world->collide_capsule_static(Fvector{ -2.f, 1.2f, 0.f }, 0.3f, 0.6f, c));
}

TEST_CASE("collide_body: penetration into level and other bodies, own group ignored")
{
    WorldDesc wd;
    wd.gravity.set(0.f, 0.f, 0.f);
    auto world = create_jolt_world(wd);
    add_quads(*world,
        {
            { -5.f, 0.f, -5.f },
            { -5.f, 0.f,  5.f },
            {  5.f, 0.f,  5.f },
            {  5.f, 0.f, -5.f }
    });
    RigidDesc d;
    SubShape s;
    s.shape = ShapeType::box;
    s.half_extents.set(0.1f, 0.2f, 0.1f);
    d.shapes.push_back(s);
    d.mass = 3.f;
    d.group = 4;
    d.position.set(0.f, 0.15f, 0.f); // на 5 см в земле
    const BodyId limb = world->create_rigid(d);
    d.position.set(0.15f, 0.5f, 0.f); // своя группа, пересекается
    world->create_rigid(d);
    IWorld::BodyContact c[8];
    u32 n = world->collide_body(limb, c, 8);
    REQUIRE(n == 1);
    CHECK(c[0].is_static);
    CHECK(c[0].depth == doctest::Approx(0.05f).epsilon(0.1));
    CHECK(c[0].normal.y > 0.9f);
    d.group = 5; // чужая
    d.position.set(-0.15f, 0.5f, 0.f);
    world->create_rigid(d);
    n = world->collide_body(limb, c, 8);
    CHECK(n == 2);
}

// net299 (P5): коллизия камеры актёра с предметами Jolt - бокс против мира: статика и тела по
// отдельности, капсулы персонажей не в счёт, нормаль - от тела к боксу, поворот бокса - осями Fmatrix
TEST_CASE("physics: collide_box - statics and bodies apart, characters skipped, rotated box")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    BodyDesc crate;
    crate.shape = ShapeType::box;
    crate.half_extents = { 0.5f, 0.5f, 0.5f };
    crate.position = { 3.f, 0.5f, 0.f };
    crate.mass = 10.f;
    crate.user = 77;
    const BodyId crate_id = world->create_body(crate);
    BodyDesc npc;
    npc.shape = ShapeType::capsule;
    npc.radius = 0.4f;
    npc.half_height = 0.5f;
    npc.position = { -3.f, 1.f, 0.f };
    npc.kinematic = true; // create_body: кинематическое - капсула персонажа
    world->create_body(npc);

    Fmatrix xf;
    xf.identity();
    Fvector half{ 0.2f, 0.2f, 0.2f };
    IWorld::BodyContact out[8];

    // бокс в полу: статика - да, тела - нет
    xf.c.set(0.f, 0.1f, 0.f);
    CHECK(world->collide_box(xf, half, true, false, out, 8) == 1);
    CHECK(out[0].is_static);
    CHECK(out[0].normal.y > 0.9f);
    CHECK(out[0].depth == doctest::Approx(0.1f).epsilon(0.05));
    CHECK(world->collide_box(xf, half, false, true, out, 8) == 0);

    // бокс вошёл в ящик сбоку на 0.1: тело, нормаль от ящика к боксу (-x)
    xf.c.set(3.f - 0.5f - 0.2f + 0.1f, 0.5f, 0.f);
    const u32 n = world->collide_box(xf, half, false, true, out, 8);
    REQUIRE(n == 1);
    CHECK(out[0].body == crate_id);
    CHECK(out[0].user == 77);
    CHECK_FALSE(out[0].is_static);
    CHECK(out[0].normal.x < -0.9f);
    CHECK(out[0].depth == doctest::Approx(0.1f).epsilon(0.05));

    // капсула персонажа не в счёт
    xf.c.set(-3.f, 1.f, 0.f);
    CHECK(world->collide_box(xf, half, false, true, out, 8) == 0);

    // длинный тонкий бокс (полуразмер 1 по оси k), повёрнутый так, что k смотрит вдоль x: достаёт до
    // ящика; без поворота - нет
    xf.identity();
    xf.c.set(1.8f, 0.5f, 0.f);
    const Fvector thin{ 0.05f, 0.05f, 1.f };
    CHECK(world->collide_box(xf, thin, false, true, out, 8) == 0);
    xf.i.set(0.f, 0.f, -1.f);
    xf.j.set(0.f, 1.f, 0.f);
    xf.k.set(1.f, 0.f, 0.f);
    CHECK(world->collide_box(xf, thin, false, true, out, 8) == 1);
}

// net305: бокс активации на Jolt - resolve_box. Пол и стена - одна сетка (касания по треугольникам:
// угол за одну-две итерации), ящик - тело (сам не сдвигается), фильтр - касание не в счёт, зажатый
// между стенами - не разрешён, остаётся на лучшем месте
TEST_CASE("physics: resolve_box - corner of one mesh, body, filter, squeezed")
{
    auto world = create_jolt_world({});
    add_quads(*world,
        {
            { -10.f, 0.f, -10.f },
            { -10.f, 0.f,  10.f },
            {  10.f, 0.f,  10.f },
            {  10.f, 0.f, -10.f }, // пол
            {   1.f, 0.f, -10.f },
            {   1.f, 0.f,  10.f },
            {   1.f, 5.f,  10.f },
            {   1.f, 5.f, -10.f }
    });    // стена -x
    const Fvector half{ 0.3f, 0.3f, 0.3f };
    Fmatrix xf;
    xf.identity();

    // в полу и в стене на 0.1
    xf.c.set(0.8f, 0.2f, 0.f);
    ResolveBoxResult r = resolve_box(*world, xf, half, 2.f, nullptr, nullptr);
    CHECK(r.resolved);
    CHECK(r.iterations <= 3);
    CHECK(xf.c.x == doctest::Approx(0.7f).epsilon(0.02));
    CHECK(xf.c.y == doctest::Approx(0.3f).epsilon(0.02));
    CHECK(std::abs(xf.c.z) < 0.01f);
    MESSAGE("resolve_box corner: it " << r.iterations << ", shift " << r.shift.x << " " << r.shift.y);

    // ящик - тело: бокс выходит из него, ящик на месте
    BodyDesc crate;
    crate.shape = ShapeType::box;
    crate.half_extents = { 0.5f, 0.5f, 0.5f };
    crate.position = { -3.f, 0.5f, 0.f };
    crate.mass = 10.f;
    crate.user = 77;
    const BodyId crate_id = world->create_body(crate);
    xf.c.set(-3.f + 0.5f + 0.3f - 0.1f, 0.5f, 0.f);
    r = resolve_box(*world, xf, half, 2.f, nullptr, nullptr);
    CHECK(r.resolved);
    CHECK(xf.c.x == doctest::Approx(-2.2f).epsilon(0.02));
    Fvector crate_pos;
    world->get_position(crate_id, crate_pos);
    CHECK(crate_pos.x == doctest::Approx(-3.f));

    // фильтр: ящик не в счёт - сдвига нет
    xf.c.set(-3.f + 0.5f + 0.3f - 0.1f, 0.5f, 0.f);
    r = resolve_box(
        *world, xf, half, 2.f,
        [](const IWorld::BodyContact& c, void*)
        {
            return c.user == 77;
        },
        nullptr);
    CHECK(r.resolved);
    CHECK(r.iterations == 1);
    CHECK(r.shift.magnitude() < 0.001f);

    // зажат между стенами (просвет 0.4, бокс 0.6): не разрешён, место конечное и рядом
    BodyDesc wall;
    wall.shape = ShapeType::box;
    wall.half_extents = { 0.25f, 3.f, 1.f };
    wall.mass = 0.f;
    wall.position = { 5.f - 0.45f, 3.f, 0.f };
    world->create_body(wall);
    wall.position = { 5.f + 0.45f, 3.f, 0.f };
    world->create_body(wall);
    xf.c.set(5.f, 2.f, 0.f);
    r = resolve_box(*world, xf, half, 2.f, nullptr, nullptr);
    CHECK_FALSE(r.resolved);
    CHECK(r.depth > 0.01f);
    CHECK(_valid(xf.c));
    CHECK(xf.c.distance_to(Fvector{ 5.f, 2.f, 0.f }) <= 2.f + 0.3f);
    MESSAGE("resolve_box squeezed: it " << r.iterations << ", depth " << r.depth << ", shift " << r.shift.magnitude());
}

// net306: чувства персонажа - все касания капсулы со статикой, обе стороны: пол и вода (своя сетка,
// свой материал) - оба, у воды - её треугольник, материал и высота касания
TEST_CASE("physics: collide_capsule_static_hits - floor and water, both sides")
{
    auto world = create_jolt_world({});
    add_quads(*world,
        {
            { -10.f, 0.f, -10.f },
            { -10.f, 0.f,  10.f },
            {  10.f, 0.f,  10.f },
            {  10.f, 0.f, -10.f }
    },
        1);
    add_quads(*world,
        {
            { -10.f, 0.3f, -10.f },
            { -10.f, 0.3f,  10.f },
            {  10.f, 0.3f,  10.f },
            {  10.f, 0.3f, -10.f }
    },
        5);
    IWorld::BodyContact c[16];
    // капсула r 0.3, половина 0.5: низ на -0.05 (в полу), вода на 0.3 - посередине нижнего шара
    const u32 n = world->collide_capsule_static_hits({ 0.f, 0.75f, 0.f }, 0.3f, 0.5f, c, 16);
    bool floor = false, water = false;
    for (u32 i = 0; i < n; ++i)
    {
        if (c[i].material == 1)
            floor = true;
        if (c[i].material == 5)
        {
            water = true;
            CHECK(c[i].triangle != u32(-1));
            CHECK(c[i].position.y == doctest::Approx(0.3f).epsilon(0.02));
        }
    }
    CHECK(floor);
    CHECK(water);
    // над водой - ничего
    CHECK(world->collide_capsule_static_hits({ 0.f, 2.f, 0.f }, 0.3f, 0.5f, c, 16) == 0);
}

// net301 (§2.9): машины на Jolt, шаг 1 - прототип. Параметры - «по мощности» из ltx (VehicleTuning.h),
// кузов и колёса - как у Нивы мода TMCoP (veh_niva_u_01: кузов 1500 кг + кости, колёса ±0.75 м, оси
// +1.43 / -0.93 м, радиус 0.34-0.38). Замеры (MESSAGE): разгон 0-60, максимальная скорость, тормоз,
// радиус разворота, опрокидывание боковым толчком, подъём на склон. На ODE (net256) та же Нива упиралась
// в 18 км/ч.
namespace
{
XrCarSpec niva_spec()
{
    XrCarSpec s;
    s.power_hp = 75.f;
    s.max_power_rpm = 4000.f;
    s.max_torque_rpm = 3000.f;
    s.max_rpm = 5000.f;
    s.idle_rpm = 850.f;
    s.gears = { 4.73f, 3.29f, 2.39f, 1.96f };
    s.reverse = 2.73f;
    s.mass = 1600.f;
    s.wheel_radius = 0.36f;
    s.drag_area = 0.45f * 1.68f * 1.4f; // Cd x ширина x высота кузова
    return s;
}

struct TestCar
{
    BodyId body;
    std::unique_ptr<IVehicle> vehicle;
    CarTuning tuning;
};

TestCar make_niva(IWorld& world, const Fvector& at, const Fquaternion& rot = { 0.f, 0.f, 0.f, 1.f }, bool anti_roll = true, bool four_wd = true)
{
    TestCar car;
    const XrCarSpec spec = niva_spec();
    car.tuning = car_tuning(spec);
    RigidDesc d;
    SubShape box;
    box.shape = ShapeType::box;
    box.half_extents = { 0.84f, 0.45f, 1.9f };
    box.position = { 0.f, 1.0f, 0.25f };
    d.shapes.push_back(box);
    d.position = at;
    d.rotation = rot;
    d.mass = spec.mass;
    d.has_center_of_mass = true;
    d.center_of_mass = { 0.f, 0.7f, 0.25f };
    d.linear_damping = 0.f;
    d.angular_damping = 0.05f;
    car.body = world.create_rigid(d);

    VehicleDesc v;
    const float wheel_y = 0.343f, radius = spec.wheel_radius;
    const float frequency = 1.5f, max_len = 0.3f;
    const float rest = max_len - 9.81f / ((2.f * 3.14159265f * frequency) * (2.f * 3.14159265f * frequency));
    const Fvector centers[4] = {
        { -0.75f, wheel_y,  1.43f },
        {  0.75f, wheel_y,  1.43f },
        { -0.75f, wheel_y, -0.93f },
        {  0.75f, wheel_y, -0.93f }
    };
    for (int i = 0; i < 4; ++i)
    {
        VehicleWheelDesc w;
        w.position = Fvector().add(centers[i], Fvector{ 0.f, rest, 0.f });
        w.radius = radius;
        w.width = 0.2f;
        w.suspension_min = 0.05f;
        w.suspension_max = max_len;
        w.frequency = frequency;
        w.damping = 0.5f;
        w.max_steer = i < 2 ? 0.6f : 0.f; // ~35°
        w.max_brake = car.tuning.brake_torque;
        w.max_hand_brake = i < 2 ? 0.f : car.tuning.hand_brake_torque;
        v.wheels.push_back(w);
    }
    VehicleDifferentialDesc front{ 0, 1, car.tuning.differential_ratio, four_wd ? 0.5f : 0.f, 1.4f };
    VehicleDifferentialDesc rear{ 2, 3, car.tuning.differential_ratio, four_wd ? 0.5f : 1.f, 1.4f };
    if (four_wd)
        v.differentials = { front, rear };
    else
        v.differentials = { rear };
    if (anti_roll)
        v.anti_roll = {
            { 0, 1 },
            { 2, 3 }
        };
    v.anti_roll_stiffness = 4000.f;
    v.max_torque = car.tuning.max_torque;
    v.min_rpm = car.tuning.min_rpm;
    v.max_rpm = car.tuning.max_rpm;
    for (const auto& pt : car.tuning.curve)
        v.torque_curve.emplace_back(pt[0], pt[1]);
    v.gears = car.tuning.gears;
    v.reverse = { car.tuning.reverse };
    v.shift_up_rpm = car.tuning.shift_up_rpm;
    v.shift_down_rpm = car.tuning.shift_down_rpm;
    v.drag_area = spec.drag_area;
    v.engine_inertia = car.tuning.engine_inertia;
    v.ground_friction = [](u16, void*)
    {
        return 1.f;
    }; // земля и асфальт игры: fPHFriction ~1
    car.vehicle = world.create_vehicle(car.body, v);
    return car;
}

Fvector body_up(IWorld& world, BodyId id)
{
    Fquaternion q;
    Fvector p;
    world.get_rotation(id, q);
    world.get_position(id, p);
    return xform_from_rotation(q, p).j;
}

BodyId add_plain(IWorld& world)
{
    BodyDesc g;
    g.shape = ShapeType::box;
    g.half_extents = { 3000.f, 0.5f, 3000.f };
    g.position = { 0.f, -0.5f, 0.f };
    g.mass = 0.f;
    g.material = 1;
    return world.create_body(g);
}
} // namespace

TEST_CASE("vehicle: tuning by power - Niva of TMCoP")
{
    const CarTuning t = car_tuning(niva_spec());
    MESSAGE("Niva: torque " << t.max_torque << " N*m, top " << t.top_speed * 3.6f << " km/h, final drive " << t.differential_ratio << ", shift "
                            << t.shift_down_rpm << "-" << t.shift_up_rpm << ", brake " << t.brake_torque << " N*m, gears " << t.gears[0] << "/" << t.gears[1]
                            << "/" << t.gears[2] << "/" << t.gears[3] << " R " << t.reverse);
    CHECK(t.max_torque > 130.f);
    CHECK(t.max_torque < 170.f);
    CHECK(t.top_speed * 3.6f > 110.f);
    CHECK(t.top_speed * 3.6f < 160.f);
    CHECK(t.differential_ratio > 1.f);
    CHECK(t.differential_ratio < 5.f);
    for (int i = 1; i < 5; ++i)
        CHECK(t.curve[i][0] > t.curve[i - 1][0]);
    // ключ max_speed перекрывает расчёт
    XrCarSpec s = niva_spec();
    s.max_speed_kmh = 90.f;
    CHECK(car_tuning(s).top_speed == doctest::Approx(25.f));
}

TEST_CASE("vehicle: Niva on Jolt - rest, 0-60, top speed, brake, turn")
{
    auto world = create_jolt_world({});
    add_plain(*world);
    const float step = 1.f / 60.f;
    TestCar car = make_niva(*world, { 0.f, 0.05f, 0.f });
    REQUIRE(car.vehicle);
    REQUIRE(car.vehicle->wheel_count() == 4);

    // стоит на всех колёсах, без дрожи
    run(*world, 2.f);
    for (u32 i = 0; i < 4; ++i)
        CHECK(car.vehicle->wheel_contact(i));
    Fvector v;
    world->get_linear_velocity(car.body, v);
    CHECK(v.magnitude() < 0.05f);
    Fvector p0;
    world->get_position(car.body, p0);
    MESSAGE("rest: body y " << p0.y << ", suspension " << car.vehicle->wheel_suspension(0) << " / " << car.vehicle->wheel_suspension(2));

    // разгон в пол по прямой
    float t = 0.f, t60 = -1.f, t100 = -1.f;
    int max_gear = 0;
    while (t < 60.f)
    {
        car.vehicle->set_input(1.f, 0.f, 0.f, 0.f);
        world->step(step);
        t += step;
        const float kmh = car.vehicle->forward_speed() * 3.6f;
        if (t60 < 0.f && kmh >= 60.f)
            t60 = t;
        if (t100 < 0.f && kmh >= 100.f)
            t100 = t;
        max_gear = std::max(max_gear, car.vehicle->gear());
    }
    const float top = car.vehicle->forward_speed() * 3.6f;
    MESSAGE("0-60 " << t60 << " s, 0-100 " << t100 << " s, speed at 60 s " << top << " km/h (by power " << car.tuning.top_speed * 3.6f << "), gear "
                    << car.vehicle->gear() << ", rpm " << car.vehicle->engine_rpm());
    CHECK(t60 > 0.f);
    CHECK(t60 < 20.f);
    CHECK(max_gear >= int(car.tuning.gears.size()) - 1);
    CHECK(top > 0.75f * car.tuning.top_speed * 3.6f);
    CHECK(top < 1.15f * car.tuning.top_speed * 3.6f);

    // торможение в пол
    Fvector from;
    world->get_position(car.body, from);
    const float v0 = car.vehicle->forward_speed();
    float tb = 0.f;
    while (car.vehicle->forward_speed() > 0.2f && tb < 30.f)
    {
        car.vehicle->set_input(0.f, 0.f, 1.f, 0.f);
        world->step(step);
        tb += step;
    }
    Fvector to;
    world->get_position(car.body, to);
    const float dist = to.distance_to(from);
    MESSAGE("brake from " << v0 * 3.6f << " km/h: " << dist << " m, " << tb << " s (" << v0 / tb / 9.81f << " g)");
    CHECK(tb < 15.f);
    CHECK(v0 / tb > 0.6f * 9.81f); // в среднем больше 0.6 g

    // разворот: 20 км/ч, руль до упора вправо
    t = 0.f;
    while (car.vehicle->forward_speed() * 3.6f < 20.f && t < 20.f)
    {
        car.vehicle->set_input(0.5f, 0.f, 0.f, 0.f);
        world->step(step);
        t += step;
    }
    float radius_sum = 0.f;
    int radius_n = 0;
    for (t = 0.f; t < 6.f; t += step)
    {
        const float kmh = car.vehicle->forward_speed() * 3.6f;
        car.vehicle->set_input(kmh < 20.f ? 0.3f : 0.f, 1.f, 0.f, 0.f);
        world->step(step);
        Fvector w;
        world->get_angular_velocity(car.body, w);
        if (t > 3.f && std::abs(w.y) > 0.05f)
        {
            radius_sum += car.vehicle->forward_speed() / std::abs(w.y);
            ++radius_n;
        }
    }
    const float radius = radius_n ? radius_sum / radius_n : 0.f;
    Fvector wy;
    world->get_angular_velocity(car.body, wy);
    MESSAGE("turn at 20 km/h, full lock: radius " << radius << " m, yaw " << wy.y << " rad/s (right: positive)");
    CHECK(radius > 3.5f);
    CHECK(radius < 12.f);
    // руль +1 - вправо в осях X-Ray (левые: x вправо, y вверх, z вперёд): курс поворачивает от +Z к +X,
    // вокруг Y - положительно (net302; в net301 знак был Jolt - уводило влево)
    CHECK(wy.y > 0.f);
    float steer = 0.f, angle = 0.f, spin = 0.f;
    car.vehicle->wheel_state(0, steer, angle, spin);
    CHECK(steer > 0.f); // + к +X
    CHECK(spin > 0.f);  // едет вперёд
    CHECK(body_up(*world, car.body).y > 0.9f);
}

TEST_CASE("vehicle: Niva - side push (roll-over) and a slope")
{
    // боковой толчок стоящей машине: 2, 4, 6 м/с в центр масс и в крышу
    for (const float dv : { 2.f, 4.f, 6.f })
    {
        auto world = create_jolt_world({});
        add_plain(*world);
        TestCar car = make_niva(*world, { 0.f, 0.05f, 0.f });
        run(*world, 1.f);
        Fvector roof;
        world->get_position(car.body, roof);
        roof.y += 1.4f;
        world->add_impulse_at(car.body, Fvector{ dv * 1600.f, 0.f, 0.f }, roof);
        run(*world, 4.f);
        const float up = body_up(*world, car.body).y;
        MESSAGE("side push " << dv << " m/s at the roof: up.y " << up << std::string(up < 0.5f ? " - rolled over" : ""));
        if (dv <= 2.f)
            CHECK(up > 0.9f);
    }

    // склоны 15°, 25°, 35°: с места в пол, 12 с - заехал ли на 10 м вверх по склону
    for (const float deg : { 15.f, 25.f, 35.f })
    {
        auto world = create_jolt_world({});
        add_plain(*world);
        const float a = deg * 3.14159265f / 180.f;
        BodyDesc ramp;
        ramp.shape = ShapeType::box;
        ramp.half_extents = { 5.f, 0.5f, 30.f };
        // наклон вверх по +Z: поворот вокруг X на -a
        ramp.rotation = Fquaternion{ -std::sin(a / 2.f), 0.f, 0.f, std::cos(a / 2.f) };
        ramp.position = { 0.f, 30.f * std::sin(a) - 0.5f * std::cos(a), 30.f * std::cos(a) };
        ramp.mass = 0.f;
        ramp.material = 1;
        world->create_body(ramp);
        TestCar car = make_niva(*world, { 0.f, 0.05f, -6.f });
        run(*world, 1.f);
        float t = 0.f, top_y = 0.f;
        while (t < 12.f)
        {
            car.vehicle->set_input(1.f, 0.f, 0.f, 0.f);
            world->step(1.f / 60.f);
            t += 1.f / 60.f;
            Fvector p;
            world->get_position(car.body, p);
            top_y = std::max(top_y, p.y);
        }
        MESSAGE("slope " << deg << " deg: climbed " << top_y << " m up, speed " << car.vehicle->forward_speed() * 3.6f << " km/h, gear " << car.vehicle->gear());
        if (deg <= 25.f) // на 25° - до верха склона (12.7 м)
            CHECK(top_y > 12.f);
    }
}

// net395: медленный шаг (назад в прицеле и в приседе - 0.95 м/с) набирает свою скорость: пол трения
// stop_speed - только при остановке (без клавиш); остановка с бега - как была.
TEST_CASE("move: slow walk reaches its speed, stop without keys is quick (net395)")
{
    ph::MoveParams p;
    ph::MoveOutcome out;
    const auto speed = [](const ph::MoveState& s)
    {
        return std::sqrt(s.velocity.x * s.velocity.x + s.velocity.z * s.velocity.z);
    };
    for (const float wish : { 0.5f, 0.95f, 1.2f, 1.9f, 3.8f })
    {
        ph::MoveState st;
        st.on_ground = true;
        ph::MoveInput in;
        in.wish_dir.set(0.f, 0.f, -1.f);
        in.wish_speed = wish;
        for (int i = 0; i < 50; ++i) // 0.5 с
            ph::move_begin(st, in, p, 0.01f, out);
        CHECK_MESSAGE(speed(st) >= 0.9f * wish, "wish " << wish << " m/s, got " << speed(st));
        CHECK(speed(st) <= wish + 1e-3f);
    }
    // бег 3.8 м/с, клавиши отпущены - за 0.4 с почти стоит (пол трения stop_speed на месте)
    ph::MoveState st;
    st.on_ground = true;
    st.velocity.set(3.8f, 0.f, 0.f);
    ph::MoveInput none;
    for (int i = 0; i < 40; ++i)
        ph::move_begin(st, none, p, 0.01f, out);
    CHECK(speed(st) < 0.5f);
}

// net397: труп (рэгдолл ~80 кг, user - метка «рэгдолл») поперёк дороги. Персонаж проходит
// насквозь и пинает руки-ноги (было: упирался и стоял, замер 01.10 - 1.8-2.4 с из 3 у трупа);
// высокое тело-рэгдолл (выше walk_through_height) - упор.
namespace
{
constexpr u64 ragdoll_user = 42;

std::vector<BodyId> add_corpse(IWorld& world, float x0)
{
    std::vector<BodyId> parts;
    const float h = 0.70710678f;
    Fquaternion along_x, along_z, none;
    along_x.x = 0.f, along_x.y = 0.f, along_x.z = h, along_x.w = h; // 90° вокруг Z: ось Y капсулы - по X
    along_z.x = h, along_z.y = 0.f, along_z.z = 0.f, along_z.w = h; // 90° вокруг X: ось Y - по Z
    none.x = none.y = none.z = 0.f, none.w = 1.f;
    const auto part = [&](ShapeType t, float r, float hh, const Fvector& p, const Fquaternion& q, float mass)
    {
        RigidDesc d;
        SubShape s;
        s.shape = t;
        s.radius = r;
        s.half_height = hh;
        s.rotation = q;
        d.shapes.push_back(s);
        d.position = p;
        d.mass = mass;
        d.friction = 1.f;
        d.group = 9;
        d.user = ragdoll_user;
        parts.push_back(world.create_rigid(d));
        return parts.back();
    };
    // на спине вдоль X, голова к персонажу, руки в стороны
    const BodyId head = part(ShapeType::sphere, 0.12f, 0.f, { x0 + 0.12f, 0.12f, 0.f }, none, 6.f);
    const BodyId torso = part(ShapeType::capsule, 0.16f, 0.22f, { x0 + 0.62f, 0.16f, 0.f }, along_x, 40.f);
    const BodyId arm_l = part(ShapeType::capsule, 0.06f, 0.28f, { x0 + 0.42f, 0.06f, 0.5f }, along_z, 5.f);
    const BodyId arm_r = part(ShapeType::capsule, 0.06f, 0.28f, { x0 + 0.42f, 0.06f, -0.5f }, along_z, 5.f);
    const BodyId leg_l = part(ShapeType::capsule, 0.08f, 0.38f, { x0 + 1.5f, 0.08f, 0.13f }, along_x, 12.f);
    const BodyId leg_r = part(ShapeType::capsule, 0.08f, 0.38f, { x0 + 1.5f, 0.08f, -0.13f }, along_x, 12.f);
    const auto joint = [&](BodyId child, const Fvector& at)
    {
        JointDesc jd;
        jd.body1 = torso;
        jd.body2 = child;
        jd.type = JointType::full;
        jd.anchor = at;
        jd.axis0.set(0.f, 0.f, 1.f);
        jd.axis2.set(1.f, 0.f, 0.f);
        jd.limits[0] = { true, -0.8f, 0.8f };
        jd.limits[1] = { true, -0.5f, 0.5f };
        jd.limits[2] = { true, -0.5f, 0.5f };
        jd.friction = 2.f;
        world.create_joint(jd);
    };
    joint(head, { x0 + 0.24f, 0.14f, 0.f });
    joint(arm_l, { x0 + 0.42f, 0.12f, 0.2f });
    joint(arm_r, { x0 + 0.42f, 0.12f, -0.2f });
    joint(leg_l, { x0 + 1.0f, 0.12f, 0.13f });
    joint(leg_r, { x0 + 1.0f, 0.12f, -0.13f });
    return parts;
}

// фильтр как у актёра и НПС: рэгдолл ниже walk_through_height - насквозь с пинком
bool ragdoll_walk_through(CharacterContactInfo& c, void*)
{
    if (c.user == ragdoll_user && c.height < walk_through_height)
    {
        c.walk_through = true;
        return false;
    }
    return true;
}
} // namespace

TEST_CASE("character: walks through a corpse, kicks its limbs; a tall ragdoll body blocks (net397)")
{
    for (const float speed : { 1.9f, 3.8f })
        for (const float side : { 0.f, 0.45f }) // вдоль тела и по руке
        {
            WorldDesc wd;
            wd.gravity.set(0.f, -19.62f, 0.f);
            auto world = create_jolt_world(wd);
            add_ground(*world);
            const std::vector<BodyId> corpse = add_corpse(*world, 2.f);
            for (int i = 0; i < 60; ++i) // улечься
                world->step(ph_dt);
            std::vector<Fvector> rest;
            for (BodyId b : corpse)
                rest.push_back(position(*world, b));
            Walker w(*world, { 0.f, 0.f, side });
            w.cv->set_filter(&ragdoll_walk_through, nullptr);
            w.in.wish_dir = { 1.f, 0.f, 0.f };
            w.in.wish_speed = speed;
            float stuck = 0.f, top = 0.f;
            for (int i = 0; i < 300; ++i) // 3 с
            {
                const float x0 = w.pos().x;
                w.step();
                world->step(ph_dt);
                top = std::max(top, w.pos().y);
                if (x0 > 1.f && x0 < 4.f && w.pos().x - x0 < 0.5f * speed * ph_dt) // у трупа (разгон - до 1 м)
                    stuck += ph_dt;
            }
            run(*world, 2.f); // труп успокаивается
            float moved_max = 0.f, torso_moved = 0.f, v_max = 0.f;
            for (size_t i = 0; i < corpse.size(); ++i)
            {
                const float m = Fvector().sub(position(*world, corpse[i]), rest[i]).magnitude();
                moved_max = std::max(moved_max, m);
                if (i == 1)
                    torso_moved = m;
                Fvector v;
                world->get_linear_velocity(corpse[i], v);
                v_max = std::max(v_max, v.magnitude());
                CHECK(position(*world, corpse[i]).y > 0.f); // не провалилось
            }
            MESSAGE("speed " << speed << " side " << side << ": x " << w.pos().x << ", stuck " << stuck << " s, top " << top << "; corpse: limb moved "
                             << moved_max << " m, torso " << torso_moved << " m, v after 2 s " << v_max);
            CHECK(w.pos().x > 3.f * speed * 0.9f - 0.5f); // шёл почти без задержки
            CHECK(stuck < 0.1f);
            CHECK(top < 0.02f);        // по земле, не по телу
            CHECK(torso_moved < 0.5f); // торс не тащит за собой
            CHECK(v_max < 0.1f);       // успокоился, не дрожит
        }

    // высокое тело-рэгдолл (туша, груда) - упор
    {
        WorldDesc wd;
        wd.gravity.set(0.f, -19.62f, 0.f);
        auto world = create_jolt_world(wd);
        add_ground(*world);
        RigidDesc d;
        SubShape s;
        s.shape = ShapeType::box;
        s.half_extents.set(0.5f, 0.6f, 2.f);
        d.shapes.push_back(s);
        d.position.set(2.5f, 0.6f, 0.f);
        d.mass = 600.f;
        d.friction = 1.f;
        d.user = ragdoll_user;
        world->create_rigid(d);
        world->step(ph_dt);
        Walker w(*world, { 0.f, 0.f, 0.f });
        w.cv->set_filter(&ragdoll_walk_through, nullptr);
        w.in.wish_dir = { 1.f, 0.f, 0.f };
        w.in.wish_speed = 3.8f;
        for (int i = 0; i < 200; ++i)
        {
            w.step();
            world->step(ph_dt);
        }
        MESSAGE("tall ragdoll body 1.2 m: x " << w.pos().x);
        CHECK(w.pos().x < 2.f);
    }
}

// net402 (T2, doc/threads_plan.md): задачи шага Jolt на чужом пуле (в игре - xrJobs). Пул теста - очередь
// с потоками; help - выполнить одну задачу (ждущий мир при разрушении и при нехватке задач)
namespace
{
class TestPool
{
public:
    explicit TestPool(int threads)
    {
        for (int i = 0; i < threads; ++i)
            m_threads.emplace_back(
                [this]
                {
                    loop();
                });
    }

    ~TestPool()
    {
        {
            std::lock_guard lock(m_lock);
            m_quit = true;
        }
        m_cv.notify_all();
        for (std::thread& t : m_threads)
            t.join();
        while (run_one())
        {}
    }

    JobRunner runner()
    {
        JobRunner r;
        r.ctx = this;
        r.dispatch = [](void (*fn)(void*), void* arg, void* ctx)
        {
            static_cast<TestPool*>(ctx)->push(fn, arg);
        };
        r.help = [](void* ctx)
        {
            if (!static_cast<TestPool*>(ctx)->run_one())
                std::this_thread::yield();
        };
        return r;
    }

    std::atomic<u64> executed{ 0 };

private:
    struct Item
    {
        void (*fn)(void*);
        void* arg;
    };

    void push(void (*fn)(void*), void* arg)
    {
        {
            std::lock_guard lock(m_lock);
            m_queue.push_back({ fn, arg });
        }
        m_cv.notify_one();
    }

    bool run_one()
    {
        Item it;
        {
            std::lock_guard lock(m_lock);
            if (m_queue.empty())
                return false;
            it = m_queue.front();
            m_queue.pop_front();
        }
        it.fn(it.arg);
        ++executed;
        return true;
    }

    void loop()
    {
        for (;;)
        {
            Item it;
            {
                std::unique_lock lock(m_lock);
                m_cv.wait(lock,
                    [this]
                    {
                        return m_quit || !m_queue.empty();
                    });
                if (m_queue.empty())
                    return;
                it = m_queue.front();
                m_queue.pop_front();
            }
            it.fn(it.arg);
            ++executed;
        }
    }

    std::vector<std::thread> m_threads;
    std::mutex m_lock;
    std::condition_variable m_cv;
    std::deque<Item> m_queue;
    bool m_quit{};
};

// Хук как Decide игры: трение и отскок по материалам пары, «проходимое» - насквозь; потоки,
// с которых его звали
struct HookLog
{
    std::atomic<u32> calls{ 0 };
    std::mutex lock;
    std::set<std::thread::id> threads;
};

void pool_hook(ContactEvent& e, void* user)
{
    auto& log = *static_cast<HookLog*>(user);
    ++log.calls;
    {
        std::lock_guard l(log.lock);
        log.threads.insert(std::this_thread::get_id());
    }
    if (e.material1 == 9 || e.material2 == 9)
    {
        e.accept = false;
        return;
    }
    e.friction = 0.4f + 0.1f * float((e.material1 + e.material2) % 5);
    e.restitution = (e.material1 == 3 && e.material2 == 3) ? 0.3f : 0.f;
}

struct PoolRun
{
    std::vector<u64> hashes;
    double step_ms{};
    u32 threads{};
    u32 hook_threads{};
    u32 calls{};
};

// Тяжёлая сцена: куча ящиков (много островов и касаний), 4 цепочки «рэгдолла» на суставах,
// шары с толчками, проходимые ящики (хук отклоняет касание)
PoolRun simulate_on(int pool_threads, int steps)
{
    PoolRun r;
    HookLog log;
    TestPool pool(pool_threads > 1 ? pool_threads - 1 : 0); // ждущий поток - тоже работник
    {
        auto world = create_jolt_world({});
        world->set_contact_hook(&pool_hook, &log);
        if (pool_threads > 1)
        {
            const JobRunner runner = pool.runner();
            world->set_jobs(&runner, u32(pool_threads));
        }
        add_ground(*world);
        for (int x = 0; x < 8; ++x)
            for (int z = 0; z < 8; ++z)
                for (int y = 0; y < 5; ++y)
                {
                    BodyDesc d;
                    d.shape = ShapeType::box;
                    d.half_extents = { 0.2f, 0.2f, 0.2f };
                    d.position = { float(x) * 1.5f - 6.f, 0.2f + y * 0.41f, float(z) * 1.5f - 6.f };
                    d.mass = 5.f + float((x + y + z) % 4);
                    d.material = u16((x * 7 + y * 3 + z) % 11); // 9 - проходимый
                    world->create_body(d);
                }
        for (int c = 0; c < 4; ++c)
        {
            std::vector<BodyId> limbs;
            Fvector top{ float(c) * 2.f - 3.f, 4.f, 9.f };
            for (int i = 0; i < 6; ++i)
            {
                const BodyId limb = add_limb(*world, 20 + c, top);
                if (!limbs.empty())
                {
                    JointDesc jd;
                    jd.body1 = limbs.back();
                    jd.body2 = limb;
                    jd.type = JointType::full;
                    jd.anchor = top;
                    jd.axis0.set(0.f, 0.f, 1.f);
                    jd.axis2.set(0.f, 1.f, 0.f);
                    jd.limits[0] = { true, -0.7f, 0.7f };
                    jd.limits[1] = { true, -0.5f, 0.5f };
                    jd.limits[2] = { true, -0.3f, 0.3f };
                    jd.friction = 0.5f;
                    world->create_joint(jd);
                }
                limbs.push_back(limb);
                top.y -= 0.4f;
            }
            world->add_impulse(limbs.front(), Fvector{ 3.f - c, 0.f, 1.f + c });
        }
        for (int i = 0; i < 40; ++i)
        {
            BodyDesc d;
            d.shape = ShapeType::sphere;
            d.radius = 0.15f;
            d.position = { float(i % 8) * 1.5f - 6.f, 5.f + float(i / 8) * 0.5f, float(i % 5) * 1.5f - 6.f };
            d.mass = 3.f;
            d.material = 3;
            const BodyId id = world->create_body(d);
            world->add_impulse(id, { float(i % 7) - 3.f, -5.f, float(i % 3) - 1.f });
        }
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < steps; ++i)
        {
            world->step(dt);
            r.threads = world->stats().threads;
            if (i % 100 == 99)
                r.hashes.push_back(world->state_hash());
        }
        r.step_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / steps;
    } // мир - до пула: ждёт свои задачи в очереди пула
    r.hook_threads = u32(log.threads.size());
    r.calls = log.calls.load();
    return r;
}
} // namespace

TEST_CASE("physics: step on a job pool - same state as one thread, contact hook from several threads (net402)")
{
    constexpr int steps = 600;
    const PoolRun one = simulate_on(1, steps);
    const PoolRun four = simulate_on(4, steps);
    const PoolRun four_again = simulate_on(4, steps);
    const PoolRun two = simulate_on(2, steps);
    MESSAGE("1 thread " << one.step_ms << " ms/step, 4 threads " << four.step_ms << " ms/step; hook calls " << one.calls << " / " << four.calls
                        << ", hook threads " << one.hook_threads << " / " << four.hook_threads);
    REQUIRE(one.hashes.size() == size_t(steps / 100));
    CHECK(one.threads == 1);
    CHECK(four.threads == 4);
    CHECK(two.threads == 2);
    CHECK(one.hook_threads == 1);
    CHECK(four.hook_threads > 1); // колбэк в самом деле зовут несколько потоков
    CHECK(one.calls == four.calls);
    // детерминизм Jolt: число потоков не меняет результат
    CHECK(four.hashes == one.hashes);
    CHECK(four_again.hashes == one.hashes);
    CHECK(two.hashes == one.hashes);
}

TEST_CASE("physics: set_jobs - switch pool and back to one thread between steps (net402)")
{
    TestPool pool(3);
    auto world = create_jolt_world({});
    add_ground(*world);
    std::vector<BodyId> boxes;
    for (int i = 0; i < 30; ++i)
        boxes.push_back(add_box(*world, { float(i % 6) - 3.f, 0.25f + float(i / 6) * 0.51f, 0.f }));
    const JobRunner runner = pool.runner();
    world->set_jobs(&runner, 4);
    run(*world, 1.f);
    CHECK(world->stats().threads == 4);
    world->set_jobs(nullptr, 0); // ждёт задачи в пуле
    run(*world, 1.f);
    CHECK(world->stats().threads == 1);
    world->set_jobs(&runner, 3);
    run(*world, 2.f);
    CHECK(world->stats().threads == 3);
    world->set_jobs(&runner, 8, 10); // net405: 30 тел - от 10 до 40, средняя ступень
    world->activate_in_box({ -10.f, -1.f, -10.f }, { 10.f, 10.f, 10.f });
    world->step(dt);
    CHECK(world->stats().threads == 4);
    world->set_jobs(&runner, 8, 5); // 30 тел - больше 4 x 5, полный пул
    world->activate_in_box({ -10.f, -1.f, -10.f }, { 10.f, 10.f, 10.f });
    world->step(dt);
    CHECK(world->stats().threads == 8);
    world->set_jobs(&runner, 4, 1000); // бодрствующих меньше 1000 - один поток
    world->activate_in_box({ -10.f, -1.f, -10.f }, { 10.f, 10.f, 10.f });
    run(*world, 0.5f);
    CHECK(world->stats().threads == 1);
    for (BodyId b : boxes)
        CHECK(position(*world, b).y > 0.f);
    CHECK(pool.executed.load() > 0);
    world.reset(); // до пула
}

// net404: стенд пула решателя - время шага по числу потоков и бодрствующих тел. Порог ph_jolt_mt_bodies берётся
// отсюда: с какого числа тел пул быстрее одного потока на этой машине. Пропущен по умолчанию (долго), запуск:
//   xrTests --no-skip -tc="bench: jolt*" -s
TEST_CASE("bench: jolt step on a job pool by threads and active bodies (net404)" * doctest::skip())
{
    const unsigned hw = std::max(2u, std::thread::hardware_concurrency());
    std::vector<int> thread_counts{ 1, 2, 4, 8 };
    if (hw > 8)
        thread_counts.push_back(int(hw));
    for (int bodies : { 16, 32, 64, 128, 256, 512, 1024 })
    {
        std::string row = "bodies " + std::to_string(bodies) + ":";
        double one_ms = 0.;
        for (int threads : thread_counts)
        {
            if (unsigned(threads) > hw)
                continue;
            TestPool pool(threads - 1);
            auto world = create_jolt_world({});
            if (threads > 1)
            {
                const JobRunner runner = pool.runner();
                world->set_jobs(&runner, u32(threads));
            }
            add_ground(*world);
            // кучи ящиков по 8 в высоту, падают с 1 м - все бодрствуют и толкаются весь замер
            const int side = std::max(1, int(std::ceil(std::sqrt(bodies / 8.0))));
            for (int i = 0; i < bodies; ++i)
            {
                const int pile = i / 8, level = i % 8;
                BodyDesc d;
                d.shape = i % 3 ? ShapeType::box : ShapeType::sphere;
                d.half_extents = { 0.2f, 0.2f, 0.2f };
                d.radius = 0.2f;
                d.position = { float(pile % side) * 1.2f + 0.05f * float(level % 3), 1.2f + level * 0.45f, float(pile / side) * 1.2f - 0.05f * float(level % 2) };
                d.mass = 5.f;
                world->create_body(d);
            }
            run(*world, 0.2f); // прогрев
            constexpr int steps = 120;
            u64 active = 0;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < steps; ++i)
            {
                world->step(dt);
                active += world->stats().active_bodies;
            }
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / steps;
            if (threads == 1)
                one_ms = ms;
            char cell[96];
            std::snprintf(cell, sizeof(cell), "  %dt %.3f ms (x%.2f, active %llu)", threads, ms, one_ms > 0. ? one_ms / ms : 1.,
                (unsigned long long)(active / steps));
            row += cell;
            world.reset();
        }
        MESSAGE(row);
    }
}

// net409 (F3, doc/fx_plan.md): луч частицы - статика и подвижные тела, сквозь капсулы персонажей, с данными тела
TEST_CASE("physics: ray_particle - static and bodies, through character capsules, with body user data (net409)")
{
    auto world = create_jolt_world({});
    add_ground(*world, 5);
    BodyDesc capsule;
    capsule.shape = ShapeType::capsule;
    capsule.radius = 0.3f;
    capsule.half_height = 0.6f;
    capsule.position = { 0.f, 1.f, 0.f };
    capsule.kinematic = true;
    capsule.user = 7;
    world->create_body(capsule);
    BodyDesc box;
    box.shape = ShapeType::box;
    box.half_extents = { 0.25f, 0.25f, 0.25f };
    box.position = { 3.f, 0.25f, 0.f };
    box.mass = 10.f;
    box.user = 42;
    world->create_body(box);
    world->step(dt);

    RayHit hit;
    // сверху сквозь капсулу персонажа - в землю
    REQUIRE(world->ray_particle({ 0.f, 3.f, 0.f }, { 0.f, -1.f, 0.f }, 10.f, hit));
    CHECK(hit.point.y == doctest::Approx(0.f).epsilon(0.01));
    CHECK(hit.material == 5);
    CHECK(hit.user == 0);
    CHECK(hit.normal.y > 0.99f);
    // обычный луч капсулу видит
    REQUIRE(world->ray({ 0.f, 3.f, 0.f }, { 0.f, -1.f, 0.f }, 10.f, hit));
    CHECK(hit.point.y > 1.f);
    // ящик - тело с данными
    REQUIRE(world->ray_particle({ 3.f, 3.f, 0.f }, { 0.f, -1.f, 0.f }, 10.f, hit));
    CHECK(hit.point.y == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(hit.user == 42);
    // мимо
    CHECK_FALSE(world->ray_particle({ 0.f, 3.f, 0.f }, { 0.f, 1.f, 0.f }, 10.f, hit));
}
