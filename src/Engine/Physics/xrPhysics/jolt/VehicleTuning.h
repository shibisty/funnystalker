#pragma once
// net301 (§2.9, doc/physics_plan.md): параметры машины Jolt из ltx X-Ray - «по мощности».
//
// Замер net256 (ODE): Нива упирается в 5 м/с (18 км/ч) на 4-й передаче - ровно то, что дают ltx
// мода TMCoP: main_gear_ratio 20.3 x передача 1.96, отсечка 5000 об/мин, колесо 0.38 м. Главные
// пары в ltx (4.6-30) несопоставимы между машинами, поэтому для Jolt берётся из ltx то, что
// физически осмысленно, а главная пара выводится:
//   * момент - из мощности (engine_power, л. с.) и оборотов max_power_rpm; пик момента на
//     max_torque_rpm - на 15 % выше момента при максимальной мощности;
//   * передачи - лестница N1..Nk и R из ltx (отношения между передачами), без main_gear_ratio;
//   * максимальная скорость - там, где мощность на колёсах (КПД 0.85) равна сопротивлению
//     воздуха (Cd·A) и качения (0.015·m·g); или ключ max_speed (км/ч) в ltx;
//   * главная пара - на высшей передаче при max_power_rpm колесо даёт максимальную скорость;
//   * первая передача - такая, чтобы пиком момента заехать на склон climb_deg (25°): лестница ltx
//     узкая (у Нивы 4.73..1.96 - в 2.4 раза, у настоящей 3.67..0.82 - в 4.5), и с главной парой по
//     максимальной скорости первая не тянула на 25° (замер xrTests: 1.75 м за 12 с). Если первая ltx
//     слабее нужной, передачи раскладываются геометрически от нужной первой до высшей ltx, задняя -
//     в том же отношении к первой, что в ltx.
// Без типов Jolt и движка - считается и проверяется в xrTests.
#include <algorithm>
#include <cmath>
#include <vector>

namespace ph
{
struct XrCarSpec
{
    float power_hp{75.f}; // engine_power
    float max_power_rpm{4000.f};
    float max_torque_rpm{3000.f};
    float max_rpm{5000.f}; // max_engine_rpm
    float idle_rpm{850.f}; // idling_engine_rpm
    std::vector<float> gears; // N1..Nk (без главной пары)
    float reverse{3.f}; // R (без главной пары, положительное)
    float mass{1500.f}; // кг
    float wheel_radius{0.35f}; // м
    float drag_area{1.f}; // Cd·A, м²
    float max_speed_kmh{0.f}; // ключ max_speed в ltx; 0 - по мощности
    float climb_deg{25.f}; // склон, на который первая передача тянет пиком момента
    unsigned wheels{4};
};

struct CarTuning
{
    float max_torque{}; // Н·м, пик
    float min_rpm{}, max_rpm{};
    float curve[5][2]{}; // (доля max_rpm, доля пика момента) - по возрастанию доли
    std::vector<float> gears;
    float reverse{};
    float differential_ratio{}; // главная пара
    float top_speed{}; // м/с
    float shift_up_rpm{}, shift_down_rpm{};
    float brake_torque{}; // Н·м на колесо
    float engine_inertia{0.15f}; // кг·м² (двигатель и маховик): 0.5 по умолчанию у Jolt на первой
                                 // передаче удваивал приведённую массу машины - разгон 2 м/с²
    float hand_brake_torque{}; // Н·м на колесо (задние)
};

// Скорость, при которой мощность на колёсах равна сопротивлению: eta·P = 0.5·rho·CdA·v³ + Crr·m·g·v
inline float car_power_limited_speed(float power_w, float mass, float drag_area)
{
    constexpr float eta = 0.85f, rho = 1.2f, crr = 0.015f, g = 9.81f;
    const float target = eta * power_w;
    float lo = 0.5f, hi = 120.f;
    for (int i = 0; i < 60; ++i)
    {
        const float v = 0.5f * (lo + hi);
        const float need = 0.5f * rho * drag_area * v * v * v + crr * mass * g * v;
        (need > target ? hi : lo) = v;
    }
    return 0.5f * (lo + hi);
}

inline CarTuning car_tuning(const XrCarSpec& s)
{
    constexpr float rpm_to_rad = 2.f * 3.14159265f / 60.f;
    CarTuning t;
    t.max_rpm = std::max(s.max_rpm, 1000.f);
    t.min_rpm = std::clamp(s.idle_rpm, 300.f, 0.5f * t.max_rpm);
    const float power_rpm = std::clamp(s.max_power_rpm, t.min_rpm * 1.5f, t.max_rpm);
    float torque_rpm = s.max_torque_rpm;
    if (!(torque_rpm > t.min_rpm && torque_rpm < power_rpm))
        torque_rpm = 0.75f * power_rpm;
    const float power_w = std::max(s.power_hp, 1.f) * 735.5f;
    const float torque_at_power = power_w / (power_rpm * rpm_to_rad);
    t.max_torque = torque_at_power * 1.15f;
    const float at_power = torque_at_power / t.max_torque; // 0.87
    const float x_idle = t.min_rpm / t.max_rpm, x_torque = torque_rpm / t.max_rpm, x_power = power_rpm / t.max_rpm;
    // на холостых - 85 % пика: с места муфта сцеплена сразу, и двигатель тянет с оборотов колёс
    const float pts[5][2] = {{0.f, 0.7f}, {x_idle, 0.85f}, {x_torque, 1.f}, {x_power, at_power}, {1.f, at_power * 0.85f}};
    for (int i = 0; i < 5; ++i)
    {
        t.curve[i][0] = pts[i][0];
        t.curve[i][1] = pts[i][1];
    }
    // доли по возрастанию (кривая Jolt - кусочно-линейная по x)
    for (int i = 1; i < 5; ++i)
        t.curve[i][0] = std::max(t.curve[i][0], t.curve[i - 1][0] + 0.01f);

    t.gears = s.gears.empty() ? std::vector<float>{3.5f, 2.f, 1.3f, 1.f} : s.gears;
    t.reverse = s.reverse > 0.f ? s.reverse : t.gears.front();
    t.top_speed = s.max_speed_kmh > 0.f ? s.max_speed_kmh / 3.6f :
                                          car_power_limited_speed(power_w, s.mass, std::max(s.drag_area, 0.1f));
    const float top_gear = std::max(*std::min_element(t.gears.begin(), t.gears.end()), 0.1f);
    t.differential_ratio = power_rpm * rpm_to_rad * s.wheel_radius / (t.top_speed * top_gear);
    // первая передача: сила на колёсах (КПД 0.85) - склон climb_deg и качение с запасом 10 %
    {
        constexpr float eta = 0.85f, crr = 0.015f;
        const float slope = std::clamp(s.climb_deg, 0.f, 60.f) * 3.14159265f / 180.f;
        const float force = s.mass * 9.81f * (std::sin(slope) + crr) * 1.1f / eta;
        // с места обороты низкие - момент по кривой на холостых (85 % пика)
        const float need_first = force * s.wheel_radius / (0.85f * t.max_torque * t.differential_ratio);
        const size_t k = t.gears.size();
        if (k >= 2 && t.gears.front() < need_first)
        {
            const float r_rel = t.reverse / t.gears.front();
            for (size_t i = 0; i < k; ++i)
                t.gears[i] = top_gear * std::pow(need_first / top_gear, float(k - 1 - i) / float(k - 1));
            t.reverse = need_first * r_rel;
        }
    }
    // переключение: вверх - на оборотах максимальной мощности, вниз - туда, куда падают обороты
    // после переключения вверх, с запасом
    t.shift_up_rpm = power_rpm;
    float step = 1.f;
    for (size_t i = 1; i < t.gears.size(); ++i)
        step = std::max(step, t.gears[i - 1] / std::max(t.gears[i], 0.01f));
    t.shift_down_rpm = std::max(0.85f * power_rpm / step, 1.3f * t.min_rpm);
    // тормоз: колёса блокируются при сцеплении около 1.3 g
    const float n = float(std::max(s.wheels, 1u));
    t.brake_torque = 1.3f * s.mass * 9.81f * s.wheel_radius / n;
    t.hand_brake_torque = 2.f * t.brake_torque;
    return t;
}
} // namespace ph
