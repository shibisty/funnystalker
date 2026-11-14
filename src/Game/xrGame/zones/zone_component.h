#pragma once
// net1239 (G2.17): компонент `zone` - данные аномалии (сила, затухание, радиус действия, тип хита) у CCustomZone.
// Зона читает/пишет их через указатель (до привязки - своя копия), как item (net1233) и hud_item (net1235).
// Компонент - домен (zones/), к объекту его добавляет сама зона: CGameObject::add_own_components.
#include "objects/base/component.h"
#include "Engine/xrEngine/api/engine/alife_space.h"

class CCustomZone;

namespace gameplay
{
struct zone_data
{
    float max_power{100.f}; // максимальная сила удара (max_start_power / спавн)
    float attenuation{1.f}; // затухание от центра
    float effective_radius{1.f}; // доля радиуса фигуры, где зона бьёт
    ALife::EHitType hit_type{ALife::eHitTypeWound};
};

class zone_component final : public IComponent
{
public:
    explicit zone_component(CCustomZone& zone) : m_zone(zone) {}
    pcstr name() const override { return "zone"; }
    CCustomZone& zone() const { return m_zone; }
    zone_data& data() { return m_data; }
    void get_fields(xr_vector<component_field>& out) const override;
    bool set_field(pcstr field, pcstr value) override; // max_power; net1272: времена состояний, disable_time, импульс

private:
    CCustomZone& m_zone;
    zone_data m_data;
};
} // namespace gameplay
