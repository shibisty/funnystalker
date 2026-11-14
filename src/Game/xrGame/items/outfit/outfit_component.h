#pragma once
// net1269 (G4.4): компонент `outfit` - фасад костюма (CCustomOutfit): защиты по типам хита, потеря выносливости, добавка
// к весу, восстановления, слоты артефактов. net1275: данные - outfit_data (data()), у класса - m_out; поля `outfit.*` блюпринта переопределяют секцию
// (CCustomOutfit::apply_outfit_blueprint). Домен (items/outfit/), добавляет сам костюм (add_own_components).
#include "Game/xrGame/objects/base/component.h"
#include "Game/xrGame/items/outfit/outfit_data.h" // net1275

class CCustomOutfit;

namespace gameplay
{
class outfit_component final : public IComponent
{
public:
    explicit outfit_component(CCustomOutfit& outfit) : m_outfit(outfit) {}
    pcstr name() const override { return "outfit"; }
    CCustomOutfit& outfit() const { return m_outfit; }
    outfit_data& data() { return m_data; } // net1275
    // чтение и запись: <хит>_protection, power_loss, additional_weight, *_restore_speed; чтение: artefact_count,
    // hearing_protection
    void get_fields(xr_vector<component_field>& out) const override;
    bool set_field(pcstr field, pcstr value) override;

private:
    CCustomOutfit& m_outfit;
    outfit_data m_data; // net1275
};
} // namespace gameplay
