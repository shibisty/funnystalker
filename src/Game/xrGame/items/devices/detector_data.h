#pragma once
// net1284 (G4.14): данные детектора артефактов - вне класса (как у оружия): своя копия или данные компонента `detector`
namespace gameplay
{
struct detector_data
{
    float af_radius{30.f}; // af_radius: радиус обнаружения
    float af_vis_radius{2.f}; // af_vis_radius: радиус показа артефакта
    float decay_rate{}; // decay_rate: износ за обновление
};
} // namespace gameplay
