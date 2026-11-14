#pragma once
// net1275 (G4.12): данные костюма - вне класса (см. artefact_data.h)
#include "Game/xrGame/items/artefacts/artefact_data.h"

namespace gameplay
{
struct outfit_data
{
    restore_data restore;
    float power_loss{1.f}; // множитель потери выносливости, 0..1
    float hearing_protection{}; // net221: 0..1
    float additional_weight{}; // additional_inventory_weight (переносимый без перегруза)
    float additional_weight2{}; // additional_inventory_weight2 (предельный)
};

// net1283 (G4.13): данные шлема (CHelmet::m_hlm)
struct helmet_data
{
    restore_data restore;
    float power_loss{1.f};
    float hearing_protection{}; // net221
    float nearest_enemies_dist{}; // nearest_enemies_show_dist
};
} // namespace gameplay
