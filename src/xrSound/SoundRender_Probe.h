#pragma once
// net203 (S5): «внутри или снаружи» по геометрии уровня - probe среды.
// Чистый заголовок: лучи и разбор их длин; сами лучи пускает сцена по CFORM
// (CSoundRender_Scene::probe). Проверяется в xrTests (test_sound_probe.cpp)
// на синтетической геометрии: комната, зал, коридор, двор, поле.
//
// Лучи от слушателя: 8 направлений по кругу на трёх высотах (0°, 30°, 60°)
// и один вверх - пол не нужен, он есть везде. Из длин попаданий:
//   roof     - доля верхних лучей (60° и вверх, вверх - с весом 2), упёршихся
//              в пределах 25 м: есть ли крыша;
//   walls    - доля лучей 0° и 30°, упёршихся в пределах 30 м: есть ли стены;
//   size     - средняя длина горизонтальных лучей (промах - дальность);
//   elongation - самая длинная ось (пара противоположных лучей) к самой
//              короткой, width - самая короткая: коридор - длинный и узкий.
// По ним - веса пресетов библиотеки сред (senvironment.xr, одна на три
// игры): снаружи open_space / yard, внутри house / room / plant /
// long_corridor. Среда - взвешенная смесь пресетов.
#include <array>
#include <cmath>

namespace sound_probe
{
inline constexpr unsigned azimuths = 8;
inline constexpr unsigned ray_count = azimuths * 3 + 1;
inline constexpr float max_range = 60.f; // дальше - промах

struct Direction
{
    float x, y, z; // y - вверх; x, z - горизонталь (оси движка)
};

// Лучи: [0..7] - 0°, [8..15] - 30°, [16..23] - 60°, [24] - вверх.
// Азимут i и i + 4 - противоположные.
[[nodiscard]] inline std::array<Direction, ray_count> directions() noexcept
{
    std::array<Direction, ray_count> d{};
    constexpr float elevation[3] = { 0.f, 0.5235988f, 1.0471976f };
    for (unsigned e = 0; e < 3; ++e)
    {
        const float ce = std::cos(elevation[e]), se = std::sin(elevation[e]);
        for (unsigned a = 0; a < azimuths; ++a)
        {
            const float az = float(a) * (6.2831853f / float(azimuths));
            d[e * azimuths + a] = { std::sin(az) * ce, se, std::cos(az) * ce };
        }
    }
    d[ray_count - 1] = { 0.f, 1.f, 0.f };
    return d;
}

struct Estimate
{
    float roof{};       // 0..1
    float walls{};      // 0..1
    float size{};       // м
    float elongation{}; // >= 1
    float width{};      // м, самая короткая ось (пара противоположных лучей)
    float ceiling{};    // м, max_range - нет
    // net222: проёмы. Луч «наружу» - ушёл за max_range или упёрся во что-то,
    // над чем небо (Scene::probe проверяет лучом вверх из точки попадания):
    // навес, мост, выбитые окна и стены.
    float open_sides{}; // 0..1: доля лучей 0° и 30°, ушедших наружу
    float open_all{};   // 0..1: доля всех 25 лучей, ушедших наружу
};

// distance[i] - длина до попадания по лучу i, промах - max_range (или больше).
// outward[i] (может не быть) - луч ушёл наружу (net222); без него - только
// промахи.
[[nodiscard]] inline Estimate estimate(const float* distance, const bool* outward = nullptr) noexcept
{
    Estimate e;
    const auto hit = [&](unsigned i, float within) { return distance[i] < within ? 1.f : 0.f; };
    const auto out = [&](unsigned i) { return distance[i] >= max_range || (outward && outward[i]); };

    float roof = 2.f * hit(ray_count - 1, 25.f);
    for (unsigned a = 0; a < azimuths; ++a)
        roof += hit(2 * azimuths + a, 25.f);
    e.roof = roof / float(azimuths + 2);

    float walls = 0.f;
    for (unsigned i = 0; i < 2 * azimuths; ++i)
        walls += hit(i, 30.f);
    e.walls = walls / float(2 * azimuths);

    unsigned open_sides = 0, open_all = 0;
    for (unsigned i = 0; i < ray_count; ++i)
    {
        const bool o = out(i);
        open_all += o ? 1u : 0u;
        open_sides += o && i < 2 * azimuths ? 1u : 0u;
    }
    e.open_sides = float(open_sides) / float(2 * azimuths);
    e.open_all = float(open_all) / float(ray_count);

    // Оси помещения - по лучам в стены; луч в проём - не стена (net222):
    // одна сторона в проёме - ось вдвое от другой, обе - от средней
    // дистанции до стен (нет стен - как промах).
    float closed_sum = 0.f;
    unsigned closed = 0;
    for (unsigned a = 0; a < azimuths; ++a)
        if (!out(a))
        {
            closed_sum += distance[a];
            ++closed;
        }
    const float closed_mean = closed ? closed_sum / float(closed) : max_range;
    float sum = 0.f, longest = 0.f, shortest = 1e9f;
    for (unsigned a = 0; a < azimuths; ++a)
    {
        const float d = distance[a] < max_range ? distance[a] : max_range;
        sum += d;
        if (a < azimuths / 2)
        {
            const unsigned b = a + azimuths / 2;
            const float o = distance[b] < max_range ? distance[b] : max_range;
            float axis = d + o;
            if (outward)
            {
                const bool oa = out(a), ob = out(b);
                if (oa && ob)
                    axis = 2.f * closed_mean;
                else if (oa)
                    axis = 2.f * o;
                else if (ob)
                    axis = 2.f * d;
                axis = axis < 2.f * max_range ? axis : 2.f * max_range;
            }
            longest = axis > longest ? axis : longest;
            shortest = axis < shortest ? axis : shortest;
        }
    }
    e.size = sum / float(azimuths);
    e.elongation = shortest > 0.01f ? longest / shortest : 1.f;
    e.width = shortest;
    e.ceiling = distance[ray_count - 1] < max_range ? distance[ray_count - 1] : max_range;
    return e;
}

enum Preset : unsigned
{
    open_space,
    yard,
    house,
    room,
    plant,
    long_corridor,
    preset_count,
};

// Имена - как в senvironment.xr.
inline constexpr const char* preset_names[preset_count] = { "open_space", "yard", "house", "room", "plant",
    "long_corridor" };

using Weights = std::array<float, preset_count>;

// net205: доля «снаружи» в смеси - там посыл в реверб затухает с
// расстоянием как прямой звук (room rolloff = rolloff): у голоса вдали эхо
// не громче самого голоса. В помещении room rolloff 0 - хвост одинаков по
// всей комнате, как у OpenAL Soft.
[[nodiscard]] inline float outside(const Weights& w) noexcept { return w[open_space] + w[yard]; }

// net204: поправка громкости реверба пресета при выборе по probe, дБ.
// Пресеты ТЧ на EAX OpenAL Soft тихие (мокрый сигнал к импульсу, замер):
// open_space -32, yard -35, house -17, room -14, plant -23, long_corridor
// -27 дБ. Снаружи +10 дБ - по прогону 25.09 на слух («10 правдоподобнее»).
// net205: в помещении реверб должен быть заметнее, чем снаружи (прогон:
// «в помещениях разницы не заметил») - внутри поправки до -10...-15 дБ:
// house -12, room -10, plant -14, long_corridor -15.
inline constexpr float preset_gain_db[preset_count] = { 10.f, 10.f, 5.f, 4.f, 9.f, 12.f };

[[nodiscard]] inline float smoothstep(float a, float b, float x) noexcept
{
    float t = (x - a) / (b - a);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// Веса пресетов, сумма - 1.
[[nodiscard]] inline Weights classify(const Estimate& e) noexcept
{
    Weights w{};
    // net222: крыша есть, а по сторонам проёмы (навес, мост, выбитые окна) -
    // не помещение целиком: доля «внутри» падает до 0.3 при открытых боках.
    const float inside = smoothstep(0.45f, 0.85f, e.roof) * (1.f - 0.7f * smoothstep(0.1f, 0.6f, e.open_sides));
    const float outside = 1.f - inside;

    // Снаружи: стены вокруг (дома, ангары) - двор, иначе - поле.
    const float yard_w = smoothstep(0.2f, 0.7f, e.walls);
    w[yard] = outside * yard_w;
    w[open_space] = outside * (1.f - yard_w);

    // Внутри: вытянутое и узкое - коридор; иначе по размеру
    // house (до 3 м) -> room (6 м) -> plant (20 м и больше).
    const float corridor = smoothstep(3.f, 5.f, e.elongation) * (1.f - smoothstep(6.f, 10.f, e.width));
    const float rest = inside * (1.f - corridor);
    w[long_corridor] = inside * corridor;
    const float s = e.size;
    if (s <= 3.f)
        w[house] = rest;
    else if (s <= 6.f)
    {
        const float t = (s - 3.f) / 3.f;
        w[house] = rest * (1.f - t);
        w[room] = rest * t;
    }
    else if (s <= 20.f)
    {
        const float t = (s - 6.f) / 14.f;
        w[room] = rest * (1.f - t);
        w[plant] = rest * t;
    }
    else
        w[plant] = rest;
    return w;
}

// net206: акустика помещения по его размерам - вместо пресетов house / room /
// plant / long_corridor. Пресеты ТЧ писались под длинные туннели и цеха:
// long_corridor - хвост 5.25 с и тихие отражения, в узком проходе это
// звучит «помутнением», а не выстрелом в тесноте (прогон 25.09).
// Помещение - ящик W x L x H по лучам probe: W - самая короткая ось, L - W x
// вытянутость, H - потолок над камерой + 1.7 м. Дальше - акустика ящика:
//   время затухания - Эйринг, T = 0.161 V / (-S ln(1 - a)), a - среднее
//                     поглощение (голый бетон ~0.05, обжитое ~0.3);
//   первое отражение - от ближней стены или потолка: 2 d / 343;
//   хвост после отражений - средний свободный пробег 4V/S за 343 м/с;
//   уровень хвоста - диффузное поле: к прямому звуку на 1 м 16 pi / R,
//                     R = S a / (1 - a), минус запас (в игре это громко);
//   отражения - в тесноте громче хвоста (+3 дБ при пробеге до 2 м), в
//               большом зале тише (-6 дБ при 12 м и больше).
// net394: теснота - не замкнутый ящик. Проём двери (косяки в 0.5 м, притолока
// над головой), куст, проход у забора давали ящик 1.5 x 1.5 x 2.2 м: мокрый
// сигнал 0 дБ к импульсу и отражения +3 дБ через 2-3 мс - звук резко громче
// (прогон 01.10). Теперь ящик не меньше 2.5 x 2.5 x 2.5 м, мокрый сигнал не
// громче -5 дБ (как комната 5 x 5 м), отражения не громче хвоста (0 дБ в
// тесноте, -6 дБ в зале).
struct Acoustics
{
    float width{}, length{}, height{}; // м
    float mean_free_path{};           // м
    float decay{};                     // с
    float hf_ratio{};
    float reflections_delay{};         // с
    float late_delay{};                // с (после отражений)
    float wet_db{};                    // энергия мокрого сигнала к импульсу, дБ
    float early_db{};                  // из них - отражения, дБ
    float absorption{};                // net222: среднее поглощение с проёмами
};

inline constexpr float wall_absorption = 0.15f;
inline constexpr float wet_margin_db = -8.f;
inline constexpr float min_box_side = 2.5f; // net394, м
inline constexpr float max_wet_db = -5.f;   // net394
inline constexpr float speed_of_sound = 343.3f;

[[nodiscard]] inline float clampf(float v, float lo, float hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }

[[nodiscard]] inline Acoustics acoustics(const Estimate& e) noexcept
{
    Acoustics a;
    a.width = clampf(e.width, min_box_side, 2.f * max_range);
    a.length = clampf(e.width * e.elongation, a.width, 2.f * max_range);
    a.height = clampf(e.ceiling + 1.7f, min_box_side, 30.f);
    const float V = a.width * a.length * a.height;
    const float S = 2.f * (a.width * a.length + a.width * a.height + a.length * a.height);
    a.mean_free_path = 4.f * V / S;
    // net222: проём поглощает всё (звук уходит): поглощение стен дополняется
    // долей лучей наружу (пол - всегда отражает: половина сферы).
    const float alpha = clampf(wall_absorption + (1.f - wall_absorption) * 0.5f * e.open_all, wall_absorption, 0.9f);
    a.absorption = alpha;
    a.decay = clampf(0.161f * V / (-S * std::log(1.f - alpha)), 0.25f, 4.f);
    a.hf_ratio = 0.75f;
    const float nearest = std::fmin(0.5f * a.width, a.height - 1.7f > 0.3f ? a.height - 1.7f : 0.3f);
    a.reflections_delay = clampf(2.f * nearest / speed_of_sound, 0.002f, 0.08f);
    a.late_delay = clampf(a.mean_free_path / speed_of_sound, 0.005f, 0.1f);
    const float R = S * alpha / (1.f - alpha);
    a.wet_db = clampf(10.f * std::log10(16.f * 3.14159265f / R) + wet_margin_db, -25.f, max_wet_db);
    const float t = clampf((a.mean_free_path - 2.f) / 10.f, 0.f, 1.f);
    a.early_db = a.wet_db - 6.f * t; // net394: было +3 ... -6
    return a;
}

// Самый весомый пресет (для лога).
[[nodiscard]] inline Preset dominant(const Weights& w) noexcept
{
    unsigned best = 0;
    for (unsigned i = 1; i < preset_count; ++i)
        if (w[i] > w[best])
            best = i;
    return Preset(best);
}
} // namespace sound_probe
