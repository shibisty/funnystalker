// net203 (S5): probe среды на синтетической геометрии - комната, зал,
// коридор, двор, поле (xrSound/SoundRender_Probe.h).
#include "tests.h"

#include "Engine/xrEngine/api/sound/SoundProbe.h"

#include <cmath>
#include <vector>

using namespace sound_probe;

namespace
{
// Ось-выровненный ящик изнутри: расстояние до стенки по лучу. Стенки,
// которых нет (open - без крыши, бесконечные стороны), пропускаются.
struct Box
{
    float min[3], max[3];
    bool roof = true;
};

float cast_inside(const Box& b, const float o[3], const Direction& d)
{
    const float dir[3] = { d.x, d.y, d.z };
    float best = 1e9f;
    for (int a = 0; a < 3; ++a)
    {
        if (std::fabs(dir[a]) < 1e-6f)
            continue;
        const float plane = dir[a] > 0 ? b.max[a] : b.min[a];
        if (a == 1 && dir[a] > 0 && !b.roof)
            continue;
        const float t = (plane - o[a]) / dir[a];
        if (t <= 0)
            continue;
        // точка попадания должна лежать на грани (для «двора» стены конечной высоты)
        bool on = true;
        for (int k = 0; k < 3; ++k)
        {
            if (k == a)
                continue;
            const float p = o[k] + dir[k] * t;
            if (p < b.min[k] - 1e-4f || p > b.max[k] + 1e-4f)
                on = false;
        }
        if (on && t < best)
            best = t;
    }
    return best;
}

Estimate probe_box(const Box& b, const float o[3])
{
    const auto dirs = directions();
    float dist[ray_count];
    for (unsigned i = 0; i < ray_count; ++i)
        dist[i] = std::fmin(cast_inside(b, o, dirs[i]), max_range);
    return estimate(dist);
}

float sum(const Weights& w)
{
    float s = 0;
    for (float v : w)
        s += v;
    return s;
}
} // namespace

TEST_CASE("sound probe: ray set")
{
    const auto d = directions();
    for (const auto& r : d)
        CHECK(std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z) == doctest::Approx(1.f));
    CHECK(d[ray_count - 1].y == 1.f);
    for (unsigned a = 0; a < azimuths / 2; ++a) // противоположные азимуты
    {
        CHECK(d[a].x == doctest::Approx(-d[a + azimuths / 2].x).scale(1.f));
        CHECK(d[a].z == doctest::Approx(-d[a + azimuths / 2].z).scale(1.f));
    }
}

TEST_CASE("sound probe: room 5x5x3 is inside and small")
{
    const Box room{
        { -2.5f, 0.f, -2.5f },
        {  2.5f, 3.f,  2.5f }
    };
    const float at[3] = { 0.f, 1.7f, 0.f };
    const Estimate e = probe_box(room, at);
    CHECK(e.roof == 1.f);
    CHECK(e.walls == 1.f);
    CHECK(e.size == doctest::Approx(2.5f * (1.f + std::sqrt(2.f)) / 2.f).epsilon(0.01)); // 2.5 и 3.54 через раз
    CHECK(e.elongation == doctest::Approx(std::sqrt(2.f)).epsilon(0.01));
    CHECK(e.ceiling == doctest::Approx(1.3f));
    const Weights w = classify(e);
    CHECK(sum(w) == doctest::Approx(1.f));
    CHECK(w[open_space] + w[yard] == doctest::Approx(0.f).scale(1.f));
    CHECK(dominant(w) == house);
}

TEST_CASE("sound probe: hall 40x40x12 is a plant")
{
    const Box hall{
        { -20.f,  0.f, -20.f },
        {  20.f, 12.f,  20.f }
    };
    const float at[3] = { 0.f, 1.7f, 0.f };
    const Estimate e = probe_box(hall, at);
    CHECK(e.roof == 1.f);
    CHECK(e.size > 20.f);
    const Weights w = classify(e);
    CHECK(dominant(w) == plant);
    CHECK(w[plant] > 0.9f);
}

TEST_CASE("sound probe: corridor 40x3x3 is a long corridor")
{
    const Box corridor{
        { -1.5f, 0.f, -20.f },
        {  1.5f, 3.f,  20.f }
    };
    const float at[3] = { 0.f, 1.7f, 0.f };
    const Estimate e = probe_box(corridor, at);
    CHECK(e.roof == 1.f);
    CHECK(e.width == doctest::Approx(3.f).epsilon(0.01));
    CHECK(e.elongation > 10.f);
    CHECK(dominant(classify(e)) == long_corridor);
}

TEST_CASE("sound probe: open field and a yard are outside")
{
    // Поле: только земля (лучи вниз не пускаем) - всё мимо.
    float miss[ray_count];
    for (float& d : miss)
        d = max_range;
    const Estimate field = estimate(miss);
    CHECK(field.roof == 0.f);
    CHECK(field.walls == 0.f);
    CHECK(field.size == doctest::Approx(max_range));
    CHECK(dominant(classify(field)) == open_space);

    // Двор 30x30 без крыши, стены 10 м.
    const Box yard_box{
        { -15.f,  0.f, -15.f },
        {  15.f, 10.f,  15.f },
        false
    };
    const float at[3] = { 0.f, 1.7f, 0.f };
    const Estimate y = probe_box(yard_box, at);
    CHECK(y.roof == 0.f);
    CHECK(y.walls >= 0.5f); // лучи 0° - в стены, 30° - частью поверх стен
    const Weights w = classify(y);
    CHECK(dominant(w) == yard);
    CHECK(w[house] + w[room] + w[plant] + w[long_corridor] == doctest::Approx(0.f).scale(1.f));
}

TEST_CASE("sound probe: weights move smoothly with the roof")
{
    // Навес: часть верхних лучей упирается - смесь, а не скачок.
    float d[ray_count];
    for (float& v : d)
        v = 5.f;
    d[2 * azimuths + 0] = max_range; // два луча 60° - мимо
    d[2 * azimuths + 4] = max_range;
    d[ray_count - 1] = max_range; // и вверх - мимо
    const Weights w = classify(estimate(d));
    const float inside = w[house] + w[room] + w[plant] + w[long_corridor];
    CHECK(inside > 0.f);
    CHECK(inside < 1.f);
    CHECK(sum(w) == doctest::Approx(1.f));
}

TEST_CASE("sound probe: room acoustics from the box (net206)")
{
    const float at[3] = { 0.f, 1.7f, 0.f };
    const Acoustics room = acoustics(probe_box(
        Box{
            { -2.5f, 0.f, -2.5f },
            {  2.5f, 3.f,  2.5f }
    },
        at));
    const Acoustics corridor = acoustics(probe_box(
        Box{
            { -1.5f, 0.f, -20.f },
            {  1.5f, 3.f,  20.f }
    },
        at));
    const Acoustics hall = acoustics(probe_box(
        Box{
            { -20.f,  0.f, -20.f },
            {  20.f, 12.f,  20.f }
    },
        at));

    // Размеры ящика - по лучам.
    CHECK(corridor.width == doctest::Approx(3.f).epsilon(0.02));
    CHECK(corridor.height == doctest::Approx(3.f).epsilon(0.02));
    CHECK(corridor.length > 30.f);

    // Затухание: комната и коридор - меньше секунды, зал - секунды.
    CHECK(room.decay > 0.3f);
    CHECK(room.decay < 1.2f);
    CHECK(corridor.decay < 1.5f);
    CHECK(hall.decay > 2.5f);

    // Первое отражение - от ближней поверхности: в коридоре потолок 1.3 м
    // над камерой -> 2 * 1.3 / 343 = 7.6 мс; в зале - раньше 0.08 с.
    CHECK(corridor.reflections_delay == doctest::Approx(2.f * 1.3f / speed_of_sound).epsilon(0.02));
    CHECK(hall.reflections_delay > corridor.reflections_delay);

    // net394: в тесноте отражения на уровне хвоста (было +3 дБ), в зале - тише; комната «мокрее» зала.
    CHECK(corridor.early_db <= corridor.wet_db);
    CHECK(corridor.early_db > corridor.wet_db - 1.f);
    CHECK(hall.early_db < hall.wet_db - 5.f);
    CHECK(room.wet_db > hall.wet_db);
    CHECK(hall.wet_db >= -25.f);
}

TEST_CASE("sound probe: a bush or a doorway is not a loud tiny room (net394)")
{
    // Слушатель в «ящике» 1 x 1 x 2 м (куст, проём двери, щель у забора): раньше ящик 1.5 x 1.5 x 2.2 м,
    // мокрый сигнал 0 дБ к импульсу и отражения +3 дБ через 3 мс - звук резко громче.
    const float at[3] = { 0.f, 1.7f, 0.f };
    const Acoustics tight = acoustics(probe_box(
        Box{
            { -0.5f, 0.f, -0.5f },
            {  0.5f, 2.f,  0.5f }
    },
        at));
    const Acoustics room = acoustics(probe_box(
        Box{
            { -2.5f, 0.f, -2.5f },
            {  2.5f, 3.f,  2.5f }
    },
        at));
    CHECK(tight.width >= min_box_side);
    CHECK(tight.height >= min_box_side);
    CHECK(tight.wet_db <= max_wet_db);
    CHECK(tight.early_db <= tight.wet_db);
    CHECK(tight.wet_db <= room.wet_db + 0.5f); // не громче комнаты 5 x 5 м
    CHECK(tight.reflections_delay >= 0.002f);
}

TEST_CASE("sound probe: canopy and broken windows are not a closed room (net222)")
{
    // Навес: крыша в 2.3 м над головой до 8 м в стороны, по бокам открыто.
    // Лучи 0° - наружу, 30° и выше - в крышу.
    float d[ray_count];
    bool out[ray_count]{};
    for (unsigned a = 0; a < azimuths; ++a)
    {
        d[a] = max_range;
        out[a] = true;
        d[azimuths + a] = 2.3f / 0.5f;
        d[2 * azimuths + a] = 2.3f / 0.866f;
    }
    d[ray_count - 1] = 2.3f;
    Estimate e = estimate(d, out);
    CHECK(e.roof == 1.f);
    CHECK(e.open_sides == doctest::Approx(0.5f));
    Weights w = classify(e);
    CHECK(outside(w) > 0.5f); // скорее улица, но с крышей
    CHECK(outside(w) < 0.9f);

    // Комната 10x10x3 целая и та же с выбитыми окнами на половину сторон.
    const auto room = [&](bool broken)
    {
        for (unsigned a = 0; a < azimuths; ++a)
        {
            d[a] = 5.f;
            out[a] = broken && (a % 2 == 0);
            if (out[a])
                d[a] = 25.f; // сквозь окно - в дом напротив, над ним небо
            d[azimuths + a] = 1.3f / 0.5f;
            out[azimuths + a] = false;
            d[2 * azimuths + a] = 1.3f / 0.866f;
            out[2 * azimuths + a] = false;
        }
        d[ray_count - 1] = 1.3f;
        out[ray_count - 1] = false;
        return estimate(d, out);
    };
    const Estimate whole = room(false), broken = room(true);
    CHECK(broken.open_sides == doctest::Approx(0.25f));
    const Acoustics a_whole = acoustics(whole), a_broken = acoustics(broken);
    CHECK(a_broken.absorption > a_whole.absorption);
    CHECK(a_broken.decay < a_whole.decay * 0.8f);
    CHECK(a_broken.wet_db < a_whole.wet_db);
    // Ось через окна не растягивает комнату (было бы 30 м).
    CHECK(broken.width == doctest::Approx(10.f).epsilon(0.01));
    CHECK(outside(classify(broken)) > outside(classify(whole)));
    CHECK(outside(classify(broken)) < 0.5f); // всё ещё помещение
}
