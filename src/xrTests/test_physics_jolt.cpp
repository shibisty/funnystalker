// net242 (P2.1, doc/physics_plan.md §7): мир Jolt за интерфейсом ph::IWorld - то, на чём
// будут стоять статика уровня (P2.2) и тела предметов (P2.3). Проверяется поведение,
// которое игра ждёт от физики: покой без дрожи и сон, устойчивая стопка, луч с
// материалом, колбэк контакта (отклонить, поменять трение), детерминизм шага и
// соглашения осей и поворотов X-Ray. Шаг - 1/60 с, как будет у физики сервера.
#include "tests.h"

#include "xrPhysics/jolt/JoltWorld.h"
#include "xrPhysics/jolt/LevelStatic.h" // net243
#include "xrPhysics/jolt/SourceMove.h" // net248
#include "xrCDB/xrCDB.h" // CDB::TRI

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <random>
#include <string>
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
    d.half_extents = {50.f, 0.5f, 50.f};
    d.position = {0.f, -0.5f, 0.f};
    d.mass = 0.f;
    d.material = material;
    return world.create_body(d);
}

BodyId add_box(IWorld& world, const Fvector& pos, float half = 0.25f, float mass = 10.f)
{
    BodyDesc d;
    d.shape = ShapeType::box;
    d.half_extents = {half, half, half};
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
    const BodyId box = add_box(*world, {0.f, 2.f, 0.f});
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
    world->add_impulse(box, {0.f, 30.f, 0.f});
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
        stack.push_back(add_box(*world, {0.f, 0.25f + i * 0.51f, 0.f}));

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
    REQUIRE(world->ray({1.f, 10.f, 2.f}, {0.f, -1.f, 0.f}, 100.f, hit));
    CHECK(hit.body == ground);
    CHECK(hit.distance == doctest::Approx(10.f).epsilon(0.001));
    CHECK(hit.point.x == doctest::Approx(1.f));
    CHECK(hit.point.y == doctest::Approx(0.f).epsilon(0.001));
    CHECK(hit.point.z == doctest::Approx(2.f));
    CHECK(hit.normal.y == doctest::Approx(1.f).epsilon(0.001));
    CHECK(hit.material == 42);

    CHECK_FALSE(world->ray({0.f, 10.f, 0.f}, {0.f, 1.f, 0.f}, 100.f, hit)); // вверх - пусто
    CHECK_FALSE(world->ray({0.f, 10.f, 0.f}, {0.f, -1.f, 0.f}, 5.f, hit)); // не дотянулся
    CHECK_FALSE(world->ray({80.f, 10.f, 0.f}, {0.f, -1.f, 0.f}, 100.f, hit)); // мимо плиты
}

TEST_CASE("physics: contact hook rejects contact - body falls through")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    const BodyId ghost = add_box(*world, {0.f, 1.f, 0.f});
    const BodyId solid = add_box(*world, {2.f, 1.f, 0.f});

    struct Ctx
    {
        BodyId ghost;
        u32 calls{};
    } ctx{ghost};
    world->set_contact_hook(
        [](ContactEvent& e, void* user) {
            auto& c = *static_cast<Ctx*>(user);
            ++c.calls;
            if (e.body1 == c.ghost || e.body2 == c.ghost)
                e.accept = false;
        },
        &ctx);

    run(*world, 2.f);
    CHECK(ctx.calls > 0);
    CHECK(position(*world, ghost).y < -5.f); // провалился сквозь землю
    CHECK(position(*world, solid).y == doctest::Approx(0.25f).epsilon(0.02)); // стоит
}

TEST_CASE("physics: friction on 30 degree slope - stick, and slide when hook zeroes it")
{
    const float angle = deg2rad(30.f);
    const Fquaternion tilt = axis_angle(Fvector{0.f, 0.f, 1.f}, angle);
    // нормаль склона: (0,1,0), повёрнутая на 30° вокруг Z
    const Fvector normal{-std::sin(angle), std::cos(angle), 0.f};

    const auto slide_distance = [&](bool zero_friction) {
        auto world = create_jolt_world({});
        BodyDesc slope;
        slope.half_extents = {20.f, 0.5f, 5.f};
        slope.rotation = tilt;
        slope.mass = 0.f;
        slope.friction = 1.f;
        world->create_body(slope);

        BodyDesc box;
        box.half_extents = {0.25f, 0.25f, 0.25f};
        box.rotation = tilt;
        box.position = Fvector().mul(normal, 0.5f + 0.25f + 0.005f);
        box.mass = 10.f;
        box.friction = 1.f; // смешанное трение пары sqrt(1*1) = 1 > tg 30° = 0.577
        const BodyId id = world->create_body(box);

        if (zero_friction)
            world->set_contact_hook([](ContactEvent& e, void*) { e.friction = 0.f; }, nullptr);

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
    const auto simulate = [](std::vector<u64>& hashes) {
        auto world = create_jolt_world({});
        add_ground(*world);
        for (int i = 0; i < 5; ++i)
            add_box(*world, {0.f, 0.25f + i * 0.51f, 0.f});
        for (int i = 0; i < 20; ++i)
        {
            BodyDesc d;
            d.shape = i % 2 ? ShapeType::sphere : ShapeType::capsule;
            d.radius = 0.2f;
            d.half_height = 0.3f;
            d.position = {float(i % 5) - 2.f, 3.f + i * 0.5f, float(i / 5) - 2.f};
            d.rotation = axis_angle(Fvector{1.f, 0.f, 0.f}, 0.3f * i);
            d.mass = 1.f + i;
            d.restitution = 0.3f;
            const BodyId id = world->create_body(d);
            world->add_impulse(id, {float(i) - 10.f, 0.f, 5.f - float(i)});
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
        {-10.f, 0.f, -10.f}, {-10.f, 0.f, 10.f}, {0.f, 0.f, 10.f}, {0.f, 0.f, -10.f},
        {10.f, 0.f, 10.f}, {10.f, 0.f, -10.f}};
    const u32 indices[] = {0, 1, 2, 0, 2, 3, 3, 2, 4, 3, 4, 5};
    const u16 materials[] = {7, 7, 9, 9};
    for (u32 t = 0; t < 4; ++t)
    {
        Fvector n;
        n.mknormal(verts[indices[t * 3]], verts[indices[t * 3 + 1]], verts[indices[t * 3 + 2]]);
        REQUIRE(n.y == doctest::Approx(1.f)); // сама проверка данных теста
    }
    const BodyId mesh = world->add_static_mesh(verts, 6, indices, materials, 4);
    REQUIRE(mesh.valid());

    const BodyId left = add_box(*world, {-5.f, 1.f, 0.f});
    const BodyId right = add_box(*world, {5.f, 1.f, 0.f});
    struct Ctx
    {
        BodyId left, right;
        u16 left_mtl{}, right_mtl{};
    } ctx{left, right};
    world->set_contact_hook(
        [](ContactEvent& e, void* user) {
            auto& c = *static_cast<Ctx*>(user);
            const auto other = [&](BodyId b) { return e.body1 == b ? e.material2 : e.material1; };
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
    REQUIRE(world->ray({-5.f, 5.f, 5.f}, {0.f, -1.f, 0.f}, 10.f, hit));
    CHECK(hit.body == mesh);
    CHECK(hit.material == 7);
    CHECK(hit.normal.y == doctest::Approx(1.f).epsilon(0.001)); // та же сторона, что у mknormal
    REQUIRE(world->ray({5.f, 5.f, 5.f}, {0.f, -1.f, 0.f}, 10.f, hit));
    CHECK(hit.material == 9);
}

TEST_CASE("physics: rotation convention matches X-Ray Fmatrix")
{
    // Длинная балка вдоль локальной X, повёрнутая как объект с матрицей m. Где конец
    // балки после поворота в Jolt - туда же m переводит ось X (v * M у X-Ray).
    Fmatrix m;
    m.setXYZ(0.4f, 1.1f, -0.3f);
    Fvector end; // точка на оси балки
    m.transform_dir(end, Fvector{2.5f, 0.f, 0.f});
    Fmatrix inv;
    inv.transpose(m);
    Fvector wrong; // туда ушла бы ось при обратном повороте
    inv.transform_dir(wrong, Fvector{2.5f, 0.f, 0.f});

    const auto beam_at = [&](const Fquaternion& q, const Fvector& point) {
        auto world = create_jolt_world({});
        BodyDesc beam;
        beam.half_extents = {3.f, 0.1f, 0.1f};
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
        box.position = {1.f, 2.f, 3.f};
        box.mass = 0.f;
        const BodyId id = world->create_body(box);
        Fquaternion back;
        world->get_rotation(id, back);
        const Fmatrix restored = xform_from_rotation(back, position(*world, id));
        CHECK(restored.i.similar(m.i, 0.0001f));
        CHECK(restored.j.similar(m.j, 0.0001f));
        CHECK(restored.k.similar(m.k, 0.0001f));
        CHECK(restored.c.similar(Fvector{1.f, 2.f, 3.f}, 0.0001f));
    }
}

TEST_CASE("physics: static mesh collides one-sided, rays see both sides")
{
    // Замер net242: столкновения тел с сеткой - только с лицевой стороны (лицевая - та,
    // куда смотрит mknormal(v0, v1, v2)), тело сквозь изнанку проваливается. Луч видит
    // обе стороны, нормаль попадания - лицевая, а не к лучу. Для P2.2: порядок вершин
    // треугольников CDB должен давать нормаль наружу, иначе - переставить при сборке.
    const Fvector verts[] = {{-10.f, 0.f, -10.f}, {-10.f, 0.f, 10.f}, {10.f, 0.f, 10.f}, {10.f, 0.f, -10.f}};
    const u32 face_up[] = {0, 1, 2, 0, 2, 3};
    const u32 face_down[] = {0, 2, 1, 0, 3, 2};

    const auto drop = [&](const u32* indices, float& rest_y, float& normal_from_below) {
        auto world = create_jolt_world({});
        world->add_static_mesh(verts, 4, indices, nullptr, 2);
        const BodyId box = add_box(*world, {0.f, 1.f, 0.f});
        run(*world, 2.f);
        rest_y = position(*world, box).y;
        RayHit hit;
        REQUIRE(world->ray({3.f, -5.f, 3.f}, {0.f, 1.f, 0.f}, 10.f, hit)); // снизу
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

TEST_CASE("physics: level static cache round trip")
{
    // Пол из двух квадратов (материалы 7 и 9) - как CDB уровня: TRI с материалом
    const Fvector verts[] = {
        {-10.f, 0.f, -10.f}, {-10.f, 0.f, 10.f}, {0.f, 0.f, 10.f}, {0.f, 0.f, -10.f},
        {10.f, 0.f, 10.f}, {10.f, 0.f, -10.f}};
    const CDB::TRI tris[] = {make_tri(0, 1, 2, 7), make_tri(0, 2, 3, 7), make_tri(3, 2, 4, 9), make_tri(3, 4, 5, 9)};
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

    for (const float x : {-7.f, -2.f, 3.f, 8.f})
    {
        for (const float z : {-6.f, 1.f, 5.f})
        {
            RayHit a, b;
            REQUIRE(built->ray({x, 5.f, z}, {0.f, -1.f, 0.f}, 10.f, a));
            REQUIRE(loaded->ray({x, 5.f, z}, {0.f, -1.f, 0.f}, 10.f, b));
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
        u32 triangle{u32(-1)};
    } ctx;
    loaded->set_contact_hook(
        [](ContactEvent& e, void* user) {
            auto& c = *static_cast<Ctx*>(user);
            c.triangle = e.triangle1 != u32(-1) ? e.triangle1 : e.triangle2;
        },
        &ctx);
    const BodyId box = add_box(*loaded, {5.f, 1.f, -5.f});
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
    MESSAGE(level << ": " << h.tri_count << " tris, crc " << key_ms << " ms, build " << build_ms << " ms, pack "
                  << pack_ms << " ms, cache " << file.size() / 1024 << " KB, load " << unpack_ms << " ms, shape "
                  << world->shape_bytes(body) / 1024 << " KB");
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
        const Fvector from{X(rng), top, Z(rng)};
        RayHit a, b;
        const bool hit_a = world->ray(from, {0.f, -1.f, 0.f}, range, a);
        const bool hit_b = cached->ray(from, {0.f, -1.f, 0.f}, range, b);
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
        d.half_extents = {0.2f, 0.2f, 0.2f};
        d.position = {p.x, p.y + 0.5f, p.z};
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
        if (p.y < h.box[1] - 1.f || !cached->ray(p, {0.f, -1.f, 0.f}, 1000.f, below))
            ++through;
    }
    MESSAGE("rays hit " << hits << ", face up " << face_up << "; " << boxes.size() << " boxes fell 3 s in "
                        << fall_ms << " ms, through the level " << through);
    CHECK(through == 0);
}

// --- net244 (P2.3): кинематические тела - персонажи ODE в мире Jolt ---

TEST_CASE("physics: kinematic capsule pushes bodies and ignores gravity")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    const BodyId box = add_box(*world, {1.f, 0.25f, 0.f});

    BodyDesc d;
    d.shape = ShapeType::capsule;
    d.radius = 0.3f;
    d.half_height = 0.6f;
    d.position = {-2.f, 1.f, 0.f};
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
        world->move_kinematic(proxy, p, Fquaternion{0.f, 0.f, 0.f, 1.f}, dt);
        world->step(dt);
    }
    CHECK(position(*world, proxy).x == doctest::Approx(p.x).epsilon(0.001));
    CHECK(position(*world, proxy).y == doctest::Approx(1.f).epsilon(0.001));
    CHECK(position(*world, box).x > p.x); // вытолкнут вперёд
    CHECK(position(*world, box).y > 0.f); // на земле, не провалился

    // телепорт
    world->set_transform(proxy, {10.f, 1.f, 10.f}, Fquaternion{0.f, 0.f, 0.f, 1.f});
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
    handle.half_extents = {0.3f, 0.03f, 0.03f};
    d.shapes.push_back(handle);
    for (const float x : {-0.3f, 0.3f})
    {
        SubShape end;
        end.shape = ShapeType::cylinder;
        end.radius = 0.08f;
        end.half_height = 0.05f;
        end.position = {x, 0.f, 0.f};
        end.rotation = axis_angle(Fvector{0.f, 0.f, 1.f}, PI_DIV_2); // ось цилиндра - вдоль X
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
    RigidDesc d = make_item({0.f, 1.f, 0.f});
    d.has_center_of_mass = true;
    d.center_of_mass = {0.2f, 0.f, 0.f}; // тяжёлый конец справа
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

    RigidDesc d = make_item({0.f, 1.f, 0.f});
    d.collision = CollisionFlags::ignore_static;
    const BodyId ghost = world->create_rigid(d);
    const BodyId solid = world->create_rigid(make_item({2.f, 1.f, 0.f}));
    const BodyId fixed = world->create_rigid(make_item({4.f, 1.f, 0.f}));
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
    RigidDesc d = make_item({0.f, 0.2f, 0.f});
    d.max_angular_velocity = 9.8175f; // w_limit X-Ray
    const BodyId item = world->create_rigid(d);
    run(*world, 3.f);
    REQUIRE_FALSE(world->is_active(item));

    world->activate_in_box({-1.f, -1.f, -1.f}, {1.f, 1.f, 1.f});
    CHECK(world->is_active(item));

    world->add_impulse_at(item, {0.f, 0.f, 20.f}, Fvector{0.3f, 0.2f, 0.f}); // по краю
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

    float hspeed() const { return _sqrt(st.velocity.x * st.velocity.x + st.velocity.z * st.velocity.z); }
    Fvector pos() const { return cv->position(); }
};

// Статическая сетка из четырёхугольников (по 4 вершины, против часовой сверху - лицом вверх)
BodyId add_quads(IWorld& world, const std::vector<Fvector>& quads, u16 material = 1)
{
    std::vector<u32> idx;
    std::vector<u16> mtl;
    for (u32 q = 0; q + 3 < quads.size(); q += 4)
    {
        // X-Ray: лицо - куда смотрит mknormal(v0, v1, v2)
        idx.insert(idx.end(), {q, q + 1, q + 2, q, q + 2, q + 3});
        mtl.insert(mtl.end(), {material, material});
    }
    return world.add_static_mesh(quads.data(), u32(quads.size()), idx.data(), mtl.data(), u32(mtl.size()));
}

// Бордюр: коробка высотой h от x0 до x1 по всей ширине
BodyId add_curb(IWorld& world, float x0, float x1, float h)
{
    BodyDesc d;
    d.shape = ShapeType::box;
    d.half_extents = {(x1 - x0) * 0.5f, h * 0.5f, 20.f};
    d.position = {(x0 + x1) * 0.5f, h * 0.5f, 0.f};
    d.mass = 0.f;
    return world.create_body(d);
}
} // namespace

TEST_CASE("character: runs on flat ground at wish speed and stops by friction")
{
    auto world = create_jolt_world({});
    add_ground(*world);
    world->step(ph_dt);
    Walker w(*world, {0.f, 0.f, 0.f});
    REQUIRE(w.st.on_ground);
    w.in.wish_dir = {1.f, 0.f, 0.f};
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
    for (const float h : {0.15f, 0.3f, 0.4f})
    {
        auto world = create_jolt_world({});
        add_ground(*world);
        add_curb(*world, 3.f, 40.f, h);
        world->step(ph_dt);
        Walker w(*world, {0.f, 0.f, 0.f});
        w.in.wish_dir = {1.f, 0.f, 0.f};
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
        MESSAGE("curb " << h << " m: stepups " << w.stepups << ", min speed " << min_speed << ", min progress "
                        << min_progress << " m/s, y " << w.pos().y);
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
    add_quads(*world, {{-10.f, h, -5.f}, {-10.f, h, 5.f}, {0.f, h, 5.f}, {0.f, h, -5.f},
                          {0.f, h, -5.f}, {0.f, h, 5.f}, {run, 0.f, 5.f}, {run, 0.f, -5.f}});
    world->step(ph_dt);
    Walker w(*world, {-5.f, h, 0.f});
    REQUIRE(w.st.on_ground);
    w.in.wish_dir = {1.f, 0.f, 0.f};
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
    w.in.wish_dir = {-1.f, 0.f, 0.f};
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
    Walker w(*world, {0.f, 0.f, 0.f});
    w.in.wish_dir = {1.f, 0.f, 0.f};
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
            Fvector v{w.st.velocity.x, 0.f, w.st.velocity.z};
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
    wall.half_extents = {0.2f, 2.f, 10.f};
    wall.position = {5.f, 2.f, 0.f};
    wall.rotation = axis_angle({0.f, 1.f, 0.f}, deg2rad(45.f));
    wall.mass = 0.f;
    world->create_body(wall);
    // уступ 3 м
    BodyDesc ledge;
    ledge.shape = ShapeType::box;
    ledge.half_extents = {5.f, 1.5f, 5.f};
    ledge.position = {-20.f, 1.5f, 0.f};
    ledge.mass = 0.f;
    world->create_body(ledge);
    world->step(ph_dt);

    Walker w(*world, {0.f, 0.f, 0.f});
    w.in.wish_dir = {1.f, 0.f, 0.f};
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 300; ++i)
        w.step();
    // упёрся в стену под 45°: вдоль неё - cos 45° от скорости (как в CS)
    MESSAGE("along 45 deg wall: " << w.hspeed());
    CHECK(w.hspeed() > 3.8f * 0.6f);
    CHECK(w.hspeed() < 3.8f * 0.8f);

    Walker f(*world, {-20.f, 3.f, 0.f});
    REQUIRE(f.st.on_ground);
    f.in.wish_dir = {1.f, 0.f, 0.f};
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
    bush.half_extents = {0.5f, 1.f, 5.f};
    bush.position = {3.f, 1.f, 0.f};
    bush.mass = 0.f;
    bush.material = 7; // «куст»
    world->create_body(bush);
    world->step(ph_dt);
    Walker w(*world, {0.f, 0.f, 0.f});
    w.cv->set_filter([](u16 material, u64, void*) { return material != 7; }, nullptr);
    w.in.wish_dir = {1.f, 0.f, 0.f};
    w.in.wish_speed = 3.8f;
    for (int i = 0; i < 300; ++i)
        w.step();
    CHECK(w.pos().x > 6.f);
    CHECK(w.cv->set_capsule(0.35f, 0.2f, false)); // присел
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
        const Fvector from{X(rng), top, Z(rng)};
        RayHit hit;
        if (!world->ray(from, {0.f, -1.f, 0.f}, range, hit) || hit.normal.y < 0.85f)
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
    MESSAGE(level << ": " << walks << " walks (" << hop_walks << " hopping), " << steps << " steps, on ground "
                  << (steps ? 100.f * ground_steps / steps : 0.f) << "%, stumbles " << stumbles << ", step-ups "
                  << stepups << ", snaps down " << snaps << ", flights off edges " << flights << " (mean "
                  << (flights ? flight_time / flights : 0.f) << " s, max " << max_flight << " s), hops " << hops
                  << " keep " << (hops ? hop_keep / hops : 0.f) << ", update " << update_ns / std::max(steps, 1u) / 1000.0
                  << " us (max " << max_ns / 1000.0 << " us), lost " << lost);
    CHECK(walks > 50);
    // ушли за край карты (ходьба по прямой 23 м от случайной точки) - единицы
    CHECK(lost * 20 <= walks);
    CHECK(stumbles * 1000 <= steps);
}
