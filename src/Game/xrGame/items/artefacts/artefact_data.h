#pragma once
// net1274 (G4.11): данные артефакта и костюма - вне класса (как gameplay::fire_data у оружия): своя копия у объекта
// без компонентов, после add_own_components - данные компонента (`artefact`/`outfit`), секция и блюпринт пишут туда
namespace gameplay
{
// скорости восстановления (в секунду): общие для артефакта и костюма
struct restore_data
{
    float health{};
    float radiation{};
    float satiety{};
    float power{};
    float bleeding{};
};

struct artefact_data
{
    restore_data restore;
    float additional_weight{}; // additional_inventory_weight
};
} // namespace gameplay
