// mm15 (doc/library_plan.md): свет дня под облачностью.
//
// Яркость физического неба движка шла от солнца ключа погоды (dg_sky_scale x max(яркость sun_color, 0,05)). Ключи
// пасмурной погоды гасят солнце сами - под нарисованные облака кубов: у default_rain днём sun_color = 0. Облака DG
// гасят солнце второй раз, уже своей толщей: в дождь небо и куб окружения (окружающий свет сцены) выходили в 17 раз
// темнее ясных - днём как ночью. Солнце над облаками от погоды под ними не зависит - оно идёт от времени суток.
//
// Здесь - что из этого следует для кадра (только std; считает r4_rendertarget_phase_combine.cpp перед таблицами неба):
//   облака освещены солнцем ясного дня этой высоты солнца (sun_cloud), а не солнцем ключа;
//   воздух под сплошным слоем (небо в разрывах и у горизонта, туман сборки) - его долей (dg_clouds_under);
//   всё - по мере облачности (ясная погода не меняется) и только вверх от солнца ключа.
// Солнце сцены (прямой свет, тени) остаётся солнцем ключа погоды.
#pragma once

#include <algorithm>
#include <cmath>

namespace xray::render::daylight
{
struct Light
{
    float over{};      // облачность сплошная: 0 - нет ... 1 - да (та же мера, что в шейдере облаков)
    float sun_clear{}; // яркость солнца ясного дня при этой высоте (единицы sun_color ключей погоды)
    float sun_air{};   // яркость солнца для воздуха под облаками (не ниже 0,05 - предела атмосферы движка)
    float sun_cloud{}; // яркость солнца, которым освещены облака
    float air{ 1.f };  // множитель к яркости атмосферы от солнца ключа
    float gain{ 1.f }; // во сколько раз свет облаков ярче воздуха под ними (>= 1)
    bool reset{};      // кеш неба облаков сбросить: настройки сменились или свет облаков прыгнул
};

// Яркость солнца ясного дня по синусу высоты солнца, в единицах sun_color ключей: воздушная масса гасит её к
// горизонту. Подобрано по ясному ключу игры (0,84 при 32 градусах); ниже горизонта - почти 0
inline float sun_clear(float sin_height)
{
    return 1.05f * std::exp(-0.12f / std::max(sin_height, 0.02f));
}

// Сплошная ли облачность: по покрытию кучевых и слоисто-дождевых; та же кривая в шейдере (cl_weather_level)
inline float overcast(float cover, float nimbo)
{
    const float t = std::clamp((std::max(cover, nimbo) - 0.35f) / 0.4f, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// day - доля света дня (dg_clouds_day; 0 - как было: всё от солнца ключа), under - доля света дня под сплошным слоем
// (dg_clouds_under), sun_key - яркость sun_color ключа, sin_height - синус высоты солнца, cover и nimbo - облачность.
// Оба множителя - степень от меры облачности (при сплошной - полные, при ясной - 1): пока погода сходится, они
// меняются плавно на всём её ходе. Свет облаков запекается в кеш неба облаков на сотни кадров - множитель, который
// вырос бы втрое за несколько секунд у порога, лёг бы в кеш пятнами
inline Light solve(float day, float under, float sun_key, float sin_height, float cover, float nimbo)
{
    Light l;
    l.over = overcast(cover, nimbo);
    l.sun_clear = sun_clear(sin_height);
    const float k = l.over * std::clamp(day, 0.f, 1.f);
    // 0,05 - нижний предел яркости солнца у атмосферы движка (тот же, что в расчёте её яркости)
    const float base = std::max(sun_key, 0.05f);
    const float air_full = std::max(base, l.sun_clear * std::clamp(under, 0.f, 1.f));
    const float cloud_full = std::max(base, l.sun_clear);
    l.air = std::pow(air_full / base, k);
    l.gain = std::clamp(std::pow(cloud_full / air_full, k), 1.f, 32.f);
    l.sun_air = base * l.air;
    l.sun_cloud = l.sun_air * l.gain;
    return l;
}

namespace detail
{
struct State
{
    Light light;
    float tuned[4]{ -1.f, -1.f, -1.f, -1.f };
    float gain{ 1.f };
};

inline State g_state;
} // namespace detail

// Кадр: посчитать и запомнить (один раз за кадр, до таблиц неба). floor и tone - настройки света облаков
// (dg_clouds_floor, dg_clouds_tone): их смена, как и смена day и under, и прыжок света облаков больше чем на десятую
// (погоду сменили разом) сбрасывают кеш неба облаков - иначе старый свет держится в нём до 300 кадров
inline const Light& frame(float day, float under, float sun_key, float sin_height, float cover, float nimbo, float floor, float tone)
{
    detail::State& s = detail::g_state;
    s.light = solve(day, under, sun_key, sin_height, cover, nimbo);
    const float now[4] = { day, under, floor, tone };
    bool changed = false;
    for (int k = 0; k < 4; ++k)
    {
        changed = changed || now[k] != s.tuned[k];
        s.tuned[k] = now[k];
    }
    s.light.reset = changed || std::abs(s.light.gain - s.gain) > 0.1f * s.gain;
    s.gain = s.light.gain;
    return s.light;
}

// То, что посчитал frame() этого кадра
inline const Light& last()
{
    return detail::g_state.light;
}
} // namespace xray::render::daylight
