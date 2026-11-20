// net1435 (пакет 17): xrRenderNG - сетка кластеров света.
//
// NG раскладывает лампы кадра по кластерам пирамиды обзора (16 x 9 x 24, срезы по глубине логарифмические) и
// освещает пиксель только лампами своего кластера. Раскладка должна быть «с запасом»: лишний кластер у лампы -
// потерянное время, пропущенный - дыра в свете. Геометрия сетки вынесена в ng_cluster_math.h (её зовёт
// ng_lights.cpp - эталон на ЦП, с которым сверяется проход на GPU); тест проверяет её без рендера.
#include "tests.h"

// clang-format off
#include "Core/xrCore/vector.h"
#include "Engine/Render/xrRenderNG/ng_cluster_math.h"
#include "Engine/Render/xrRenderNG/ng_shadow_cache_math.h"
// clang-format on

#include <cmath>
#include <map>
#include <vector>

namespace render_ng_test
{
using namespace xray::render::ng_cluster;

constexpr u32 count_x = 16, count_y = 9, count_z = 24; // как CLUSTER_X/Y/Z в ng_lights.h
constexpr float z_near = 0.2f, z_far = 300.f;

Grid test_grid()
{
    return make_grid(z_near, z_far, 67.5f, 9.f / 16.f, count_z); // экран 16:9
}

Fvector vec(float x, float y, float z)
{
    Fvector v;
    v.set(x, y, z);
    return v;
}

struct sequence
{
    u32 state = 2024;

    float next(float from, float to)
    {
        state = state * 1664525u + 1013904223u;
        return from + (to - from) * float(state >> 8) / float(1u << 24);
    }
};

// Кластер точки view-пространства - тот же счёт, что делает шейдер освещения для пикселя.
struct cell
{
    u32 x, y, z;
};

cell cluster_of(const Grid& g, const Fvector& p)
{
    const float u = 0.5f + 0.5f * p.x / (p.z * g.tan_x);
    const float v = 0.5f - 0.5f * p.y / (p.z * g.tan_y);
    const float slice = logf(p.z) * g.zscale + g.zbias;
    const auto index = [](float value, u32 count)
    {
        const int i = int(floorf(value));
        return u32(i < 0 ? 0 : (i >= int(count) ? int(count) - 1 : i));
    };
    return { index(u * count_x, count_x), index(v * count_y, count_y), index(slice, count_z) };
}

bool inside(const Fvector& p, const Fvector& mn, const Fvector& mx, float slack)
{
    return p.x >= mn.x - slack && p.x <= mx.x + slack && p.y >= mn.y - slack && p.y <= mx.y + slack && p.z >= mn.z - slack && p.z <= mx.z + slack;
}

// Случайная точка внутри пирамиды обзора.
Fvector frustum_point(const Grid& g, sequence& random)
{
    const float z = expf(random.next(logf(z_near * 1.01f), logf(z_far * 0.99f)));
    return vec(random.next(-0.99f, 0.99f) * z * g.tan_x, random.next(-0.99f, 0.99f) * z * g.tan_y, z);
}

TEST_SUITE("render_ng_cluster")
{
    TEST_CASE("depth slices are logarithmic and cover the range from the near plane to the far one without gaps")
    {
        const Grid g = test_grid();
        CHECK(g.tan_y == doctest::Approx(tanf(67.5f * 0.5f * 3.14159265f / 180.f)).epsilon(0.0001));
        CHECK(g.tan_x == doctest::Approx(g.tan_y * 16.f / 9.f).epsilon(0.0001)); // по ширине угол больше

        Fvector mn, mx, next_mn, next_mx;
        cluster_aabb(g, count_x, count_y, 0, 0, 0, mn, mx);
        CHECK(mn.z == doctest::Approx(z_near).epsilon(0.001));
        cluster_aabb(g, count_x, count_y, 0, 0, count_z - 1, mn, mx);
        CHECK(mx.z == doctest::Approx(z_far).epsilon(0.001));

        float previous_ratio = 0.f;
        for (u32 z = 0; z + 1 < count_z; ++z)
        {
            CAPTURE(z);
            cluster_aabb(g, count_x, count_y, 3, 4, z, mn, mx);
            cluster_aabb(g, count_x, count_y, 3, 4, z + 1, next_mn, next_mx);
            CHECK(mx.z > mn.z);
            CHECK(next_mn.z == doctest::Approx(mx.z).epsilon(0.0005)); // следующий срез начинается там, где кончился этот
            const float ratio = mx.z / mn.z;                           // у логарифмических срезов отношение границ одно и то же
            if (z > 0)
                CHECK(ratio == doctest::Approx(previous_ratio).epsilon(0.001));
            previous_ratio = ratio;
        }

        // дальняя плоскость ближе двух ближних - сетка не вырождается
        const Grid tiny = make_grid(0.2f, 0.1f, 67.5f, 9.f / 16.f, count_z);
        cluster_aabb(tiny, count_x, count_y, 0, 0, count_z - 1, mn, mx);
        CHECK(mx.z == doctest::Approx(0.4f).epsilon(0.001));
    }

    TEST_CASE("clusters of one slice tile the view: neighbours share an edge, the outer ones reach the frustum sides")
    {
        const Grid g = test_grid();
        Fvector mn, mx, other_mn, other_mx;
        const u32 slice = 10;
        cluster_aabb(g, count_x, count_y, 0, 0, slice, mn, mx);
        const float zn = mn.z, zf = mx.z;

        // левый верхний кластер: x от левой грани пирамиды, y до верхней (на дальней границе среза)
        CHECK(mn.x == doctest::Approx(-g.tan_x * zf).epsilon(0.001));
        CHECK(mx.y == doctest::Approx(g.tan_y * zf).epsilon(0.001));
        cluster_aabb(g, count_x, count_y, count_x - 1, count_y - 1, slice, mn, mx);
        CHECK(mx.x == doctest::Approx(g.tan_x * zf).epsilon(0.001));
        CHECK(mn.y == doctest::Approx(-g.tan_y * zf).epsilon(0.001));

        // соседи по x перекрываются (AABB вокруг расходящейся ячейки), но не расходятся
        for (u32 x = 0; x + 1 < count_x; ++x)
        {
            CAPTURE(x);
            cluster_aabb(g, count_x, count_y, x, 4, slice, mn, mx);
            cluster_aabb(g, count_x, count_y, x + 1, 4, slice, other_mn, other_mx);
            CHECK(other_mn.x <= mx.x + 0.0001f);
            CHECK(other_mx.x > mx.x);
            CHECK(mn.z == doctest::Approx(zn));
        }
        // номер по y растёт сверху вниз (как строки экрана)
        cluster_aabb(g, count_x, count_y, 8, 0, slice, mn, mx);
        cluster_aabb(g, count_x, count_y, 8, count_y - 1, slice, other_mn, other_mx);
        CHECK(mn.y > other_mn.y);

        // ось обзора проходит через средние кластеры
        cluster_aabb(g, count_x, count_y, count_x / 2, count_y / 2, slice, mn, mx);
        CHECK(inside(vec(0.f, 0.f, (zn + zf) * 0.5f), mn, mx, 0.0001f));
    }

    TEST_CASE("every point of the frustum lies inside the box of its own cluster")
    {
        const Grid g = test_grid();
        sequence random;
        u32 outside = 0;
        for (int i = 0; i < 20000; ++i)
        {
            const Fvector p = frustum_point(g, random);
            const cell c = cluster_of(g, p);
            Fvector mn, mx;
            cluster_aabb(g, count_x, count_y, c.x, c.y, c.z, mn, mx);
            if (!inside(p, mn, mx, 0.001f * p.z))
                ++outside;
        }
        CHECK(outside == 0);
    }

    TEST_CASE("sphere against a box")
    {
        const Fvector mn = vec(-1.f, -1.f, 2.f), mx = vec(1.f, 1.f, 4.f);
        CHECK(sphere_aabb(vec(0.f, 0.f, 3.f), 0.1f, mn, mx));  // центр внутри
        CHECK(sphere_aabb(vec(0.f, 0.f, 3.f), 100.f, mn, mx)); // ящик целиком внутри сферы
        CHECK(sphere_aabb(vec(3.f, 0.f, 3.f), 2.5f, mn, mx));  // задевает грань
        CHECK(sphere_aabb(vec(3.f, 0.f, 3.f), 2.f, mn, mx));   // касание - считается попаданием
        CHECK_FALSE(sphere_aabb(vec(3.f, 0.f, 3.f), 1.9f, mn, mx));
        // у угла решает расстояние до угла, а не до граней: до угла (1,1,4) от (2,2,5) - корень из трёх
        CHECK_FALSE(sphere_aabb(vec(2.f, 2.f, 5.f), 1.7f, mn, mx));
        CHECK(sphere_aabb(vec(2.f, 2.f, 5.f), 1.74f, mn, mx));
        CHECK(sphere_aabb(vec(0.f, 0.f, 0.f), 2.f, mn, mx)); // перед ящиком по z
        CHECK_FALSE(sphere_aabb(vec(0.f, 0.f, 0.f), 1.9f, mn, mx));
    }

    TEST_CASE("cone against a sphere")
    {
        const Fvector apex = vec(0.f, 0.f, 0.f), forward = vec(0.f, 0.f, 1.f);
        const float half = 0.5f, range = 10.f; // конус с половиной угла 0.5 рад, длиной 10
        const float cos_h = cosf(half), sin_h = sinf(half);

        CHECK(cone_sphere(apex, forward, range, cos_h, sin_h, vec(0.f, 0.f, 5.f), 0.1f));       // на оси
        CHECK_FALSE(cone_sphere(apex, forward, range, cos_h, sin_h, vec(0.f, 0.f, -2.f), 1.f)); // за спиной
        CHECK(cone_sphere(apex, forward, range, cos_h, sin_h, vec(0.f, 0.f, -0.5f), 1.f));      // за спиной, но накрывает вершину
        CHECK_FALSE(cone_sphere(apex, forward, range, cos_h, sin_h, vec(0.f, 0.f, 12.f), 1.f)); // дальше длины
        CHECK(cone_sphere(apex, forward, range, cos_h, sin_h, vec(0.f, 0.f, 10.5f), 1.f));      // задевает дальний край

        // сбоку: на глубине 5 радиус конуса 5 * tan(0.5) = 2.73
        CHECK(cone_sphere(apex, forward, range, cos_h, sin_h, vec(2.5f, 0.f, 5.f), 0.01f));
        CHECK_FALSE(cone_sphere(apex, forward, range, cos_h, sin_h, vec(4.f, 0.f, 5.f), 0.5f));
        CHECK(cone_sphere(apex, forward, range, cos_h, sin_h, vec(4.f, 0.f, 5.f), 1.5f));
        CHECK(cone_sphere(apex, forward, range, cos_h, sin_h, vec(0.f, -2.5f, 5.f), 0.01f)); // конус круглый

        // ось не вдоль z
        const Fvector side = vec(1.f, 0.f, 0.f);
        CHECK(cone_sphere(vec(1.f, 1.f, 1.f), side, range, cos_h, sin_h, vec(6.f, 1.f, 1.f), 0.1f));
        CHECK_FALSE(cone_sphere(vec(1.f, 1.f, 1.f), side, range, cos_h, sin_h, vec(1.f, 1.f, 6.f), 0.1f));
    }

    TEST_CASE("a lamp and a cluster: a spot light takes fewer clusters than a point light of the same range")
    {
        const Grid g = test_grid();
        const Fvector position = vec(0.f, 0.f, 20.f), forward = vec(0.f, 0.f, 1.f);
        const float range = 15.f;

        u32 point_clusters = 0, spot_clusters = 0, spot_only = 0;
        for (u32 z = 0; z < count_z; ++z)
            for (u32 y = 0; y < count_y; ++y)
                for (u32 x = 0; x < count_x; ++x)
                {
                    Fvector mn, mx;
                    cluster_aabb(g, count_x, count_y, x, y, z, mn, mx);
                    const bool point = light_hits(position, forward, range, false, 0.f, mn, mx);
                    const bool spot = light_hits(position, forward, range, true, 0.3f, mn, mx);
                    point_clusters += point ? 1 : 0;
                    spot_clusters += spot ? 1 : 0;
                    spot_only += (spot && !point) ? 1 : 0;
                }
        CHECK(point_clusters > 0);
        CHECK(spot_clusters > 0);
        CHECK(spot_clusters < point_clusters);
        CHECK(spot_only == 0);                                   // прожектор не выходит за свою сферу
        CHECK(point_clusters < count_x * count_y * count_z / 2); // лампа не накрывает всю сетку

        // лампа далеко за дальней плоскостью не задевает ничего
        u32 far_clusters = 0;
        for (u32 z = 0; z < count_z; ++z)
        {
            Fvector mn, mx;
            cluster_aabb(g, count_x, count_y, 8, 4, z, mn, mx);
            far_clusters += light_hits(vec(0.f, 0.f, 1000.f), forward, range, false, 0.f, mn, mx) ? 1 : 0;
        }
        CHECK(far_clusters == 0);

        // вырожденный конус (угол 0) считается узким лучом, а не «ничем»
        Fvector mn, mx;
        const cell ahead = cluster_of(g, vec(0.01f, 0.01f, 25.f));
        cluster_aabb(g, count_x, count_y, ahead.x, ahead.y, ahead.z, mn, mx);
        CHECK(light_hits(position, forward, range, true, 0.f, mn, mx));
    }

    TEST_CASE("no holes: a lit point always belongs to a cluster the lamp was assigned to")
    {
        const Grid g = test_grid();
        sequence random;
        u32 point_holes = 0, spot_holes = 0, lit_by_spot = 0;
        for (int lamp = 0; lamp < 300; ++lamp)
        {
            const Fvector position = frustum_point(g, random);
            const float range = random.next(0.5f, 25.f);
            Fvector direction = vec(random.next(-1.f, 1.f), random.next(-1.f, 1.f), random.next(-1.f, 1.f));
            if (direction.magnitude() < 0.1f)
                direction.set(0.f, 0.f, 1.f);
            direction.normalize();
            const float half = random.next(0.05f, 1.2f);

            for (int sample = 0; sample < 60; ++sample)
            {
                // точка в шаре лампы; если она ещё и в пирамиде обзора - её кластер обязан знать лампу
                Fvector offset = vec(random.next(-1.f, 1.f), random.next(-1.f, 1.f), random.next(-1.f, 1.f));
                if (offset.magnitude() > 1.f)
                    continue;
                offset.mul(range * 0.999f);
                const Fvector p = vec(position.x + offset.x, position.y + offset.y, position.z + offset.z);
                if (p.z <= z_near * 1.01f || p.z >= z_far * 0.99f || _abs(p.x) >= 0.99f * p.z * g.tan_x || _abs(p.y) >= 0.99f * p.z * g.tan_y)
                    continue;

                const cell c = cluster_of(g, p);
                Fvector mn, mx;
                cluster_aabb(g, count_x, count_y, c.x, c.y, c.z, mn, mx);
                if (!light_hits(position, direction, range, false, 0.f, mn, mx))
                    ++point_holes;

                // точка внутри конуса прожектора
                const float along = offset.dotproduct(direction);
                const float distance = offset.magnitude();
                if (distance > 0.001f && along / distance >= cosf(half))
                {
                    ++lit_by_spot;
                    if (!light_hits(position, direction, range, true, half, mn, mx))
                        ++spot_holes;
                }
            }
        }
        CHECK(point_holes == 0);
        CHECK(spot_holes == 0);
        CHECK(lit_by_spot > 100); // проверка прожекторов не пустая
    }
}

// net1435 (пакет 18): кэш статического слоя карт теней - ключ группы ламп, слоты, правило захвата.
namespace shadow = xray::render::ng_shadow_cache;

shadow::LampKey lamp_key(float x, float y, float z)
{
    shadow::LampKey key{};
    key.position = vec(x, y, z);
    key.direction = vec(0.f, -1.f, 0.f);
    key.cone = 1.2f;
    key.range = 15.f;
    key.size = 512;
    key.atlas_x = 0;
    key.atlas_y = 0;
    key.type = 2;
    return key;
}

u64 group_hash(const std::vector<std::pair<const void*, shadow::LampKey>>& lamps)
{
    u64 hash = shadow::fnv_seed;
    for (const auto& [identity, key] : lamps)
        hash = shadow::hash_lamp(hash, identity, key);
    return hash;
}

TEST_SUITE("render_ng_shadow_cache")
{
    TEST_CASE("values are rounded to the nearest step, away from zero at the half")
    {
        CHECK(shadow::quantize(1.f, 1000.f) == 1000);
        CHECK(shadow::quantize(1.0004f, 1000.f) == 1000);
        CHECK(shadow::quantize(1.0006f, 1000.f) == 1001);
        CHECK(shadow::quantize(-1.0004f, 1000.f) == -1000);
        CHECK(shadow::quantize(-1.0006f, 1000.f) == -1001);
        CHECK(shadow::quantize(0.f, 1000.f) == 0);
        CHECK(shadow::quantize(0.0004f, 1000.f) == 0);
        CHECK(shadow::quantize(-0.0004f, 1000.f) == 0); // у нуля нет скачка между -0 и +0
    }

    TEST_CASE("the key of a lamp group: what moves the shadow changes the key, jitter does not")
    {
        const int first_lamp = 0, second_lamp = 0; // адреса двух «ламп»
        const shadow::LampKey base = lamp_key(10.f, 5.f, -3.f);
        const u64 hash = group_hash({
            { &first_lamp, base }
        });

        CHECK(hash ==
            group_hash({
                { &first_lamp, base }
        })); // один и тот же вход - один и тот же ключ
        CHECK(hash != shadow::fnv_seed);

        // дрожание меньше шага (1 мм по положению) ключ не меняет
        shadow::LampKey jitter = base;
        jitter.position.x += 0.0002f;
        jitter.range += 0.0002f;
        CHECK(group_hash({
                  { &first_lamp, jitter }
        }) == hash);

        // всё, от чего зависит карта, ключ меняет
        const auto changed = [&](void (*edit)(shadow::LampKey&))
        {
            shadow::LampKey key = base;
            edit(key);
            return group_hash({
                       { &first_lamp, key }
            }) != hash;
        };
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.position.x += 0.01f;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.position.y -= 0.01f;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.position.z += 0.01f;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.direction.set(0.01f, -1.f, 0.f);
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.cone += 0.001f;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.range += 0.01f;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.size = 1024;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.atlas_x = 512;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.atlas_y = 512;
            }));
        CHECK(changed(
            [](shadow::LampKey& key)
            {
                key.type = 1;
            }));

        // другая лампа с теми же числами - другой ключ
        CHECK(group_hash({
                  { &second_lamp, base }
        }) != hash);

        // состав и порядок группы входят в ключ
        const shadow::LampKey other = lamp_key(20.f, 5.f, -3.f);
        const u64 pair = group_hash({
            {  &first_lamp,  base },
            { &second_lamp, other }
        });
        CHECK(pair != hash);
        CHECK(pair !=
            group_hash({
                { &second_lamp, other },
                {  &first_lamp,  base }
        }));
        CHECK(pair ==
            group_hash({
                {  &first_lamp,  base },
                { &second_lamp, other }
        }));
    }

    TEST_CASE("slots: a free one first, then the one unused for the longest time")
    {
        shadow::SlotCache<4> cache;
        CHECK(cache.find(111) == -1);
        CHECK(cache.find(0) == -1); // пустой слот с нулевым хешем - не находка

        // заполнение идёт по порядку слотов
        for (u32 i = 0; i < 4; ++i)
        {
            const u32 slot = cache.victim();
            CHECK(slot == i);
            cache.put(slot, 100 + i, 10 + i); // кадры 10..13
        }
        for (u32 i = 0; i < 4; ++i)
            CHECK(cache.find(100 + i) == int(i));

        // все заняты: уходит самый давний (слот 0, кадр 10)
        CHECK(cache.victim() == 0);

        // обращение освежает слот - теперь самый давний слот 1
        cache.touch(0, 20);
        CHECK(cache.victim() == 1);
        cache.put(cache.victim(), 200, 21);
        CHECK(cache.find(101) == -1); // вытеснен
        CHECK(cache.find(200) == 1);
        CHECK(cache.find(100) == 0);
        CHECK(cache.victim() == 2); // кадр 12

        // сброс (смена уровня): ничего не находится, заполнение снова с первого слота
        cache.clear();
        CHECK(cache.find(100) == -1);
        CHECK(cache.find(200) == -1);
        CHECK(cache.victim() == 0);
    }

    TEST_CASE("a group is captured only when it has stood still since the last time")
    {
        std::map<u32, u64> previous;
        CHECK_FALSE(shadow::still_since_last(previous, 7, 1000)); // первый раз видим группу
        CHECK(shadow::still_since_last(previous, 7, 1000));       // не менялась - стоит захватить
        CHECK(shadow::still_since_last(previous, 7, 1000));
        CHECK_FALSE(shadow::still_since_last(previous, 7, 1001)); // лампа сдвинулась
        CHECK(shadow::still_since_last(previous, 7, 1001));

        // группы разных карт не мешают друг другу
        CHECK_FALSE(shadow::still_since_last(previous, 8, 1001));
        CHECK(shadow::still_since_last(previous, 7, 1001));
        CHECK(shadow::still_since_last(previous, 8, 1001));
    }

    TEST_CASE("a frame after frame: a still group is drawn twice, then served from the cache")
    {
        // Порядок вызовов рендера на группу: поиск в кэше; нет - «стоит ли захватить»; да - рисуем слой и кладём.
        shadow::SlotCache<2> cache;
        std::map<u32, u64> previous;
        u32 drawn = 0, served = 0, captured = 0;
        const auto frame_for = [&](u32 map_id, u64 hash, u32 frame)
        {
            const int slot = cache.find(hash);
            if (slot >= 0)
            {
                cache.touch(slot, frame);
                ++served;
                return;
            }
            ++drawn;
            if (shadow::still_since_last(previous, map_id, hash))
            {
                cache.put(cache.victim(), hash, frame);
                ++captured;
            }
        };

        for (u32 frame = 1; frame <= 10; ++frame)
            frame_for(0, 500, frame);
        CHECK(drawn == 2); // кадр 1 - знакомство, кадр 2 - захват
        CHECK(captured == 1);
        CHECK(served == 8);

        // лампа движется каждый кадр: в кэш не попадает ни разу
        drawn = served = captured = 0;
        for (u32 frame = 11; frame <= 20; ++frame)
            frame_for(1, 9000 + frame, frame);
        CHECK(drawn == 10);
        CHECK(captured == 0);
        CHECK(cache.find(500) == 0); // стоячая группа из кэша не вытеснена

        // три стоячие группы на два слота: кэш не ломается, но одна из групп каждый раз рисуется заново
        drawn = served = captured = 0;
        for (u32 frame = 21; frame <= 40; ++frame)
            for (u32 group = 0; group < 3; ++group)
                frame_for(10 + group, 700 + group, frame);
        CHECK(served > 0);
        CHECK(drawn + served == 60);
        CHECK(captured <= drawn);
    }
}
} // namespace render_ng_test
