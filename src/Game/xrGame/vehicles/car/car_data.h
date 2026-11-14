#pragma once
// net1287 (G4.16): данные машины - вне класса: своя копия или данные компонента `car`. Единицы - как в CCar
// (мощность ×800, обороты в рад/с, расход /100000). Топливо в баке (m_fuel) - состояние, остаётся в CCar
namespace gameplay
{
struct car_data
{
    float max_power{}; // engine_power
    float max_rpm{}; // max_engine_rpm
    float fuel_tank{}; // fuel_tank
    float fuel_consumption{}; // fuel_consumption
    float steering_speed{}; // steering_speed
};
} // namespace gameplay
