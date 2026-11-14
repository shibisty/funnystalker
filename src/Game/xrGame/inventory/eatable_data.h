#pragma once
// net1286 (G4.15): данные еды/аптечек - вне класса (как у оружия): своя копия или данные компонента `eatable`.
// Остаток доз - состояние, остаётся в CEatableItem (m_iRemainingUses)
namespace gameplay
{
struct eatable_data
{
    u8 max_uses{1}; // max_uses (eat_portions_num), 255 - бесконечный
    bool remove_after_use{true}; // remove_after_use
    float weight_full{}; // вес полного (из item_data)
    float weight_empty{}; // empty_weight
};
} // namespace gameplay
