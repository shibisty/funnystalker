#pragma once
// net1233 (G2.11): данные предмета инвентаря - владеет компонент `item` (objects/base/component_adapters.h).
// CInventoryItem читает/пишет их через указатель: до привязки компонента - своя запасная копия, при привязке копия
// переносится в компонент.
namespace gameplay
{
struct item_data
{
    float condition{1.f}; // износ 0..1 (net1232)
    float weight{0.f}; // inv_weight
    u32 cost{0}; // cost
};
} // namespace gameplay
