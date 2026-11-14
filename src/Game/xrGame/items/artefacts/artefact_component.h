#pragma once
// net1269 (G4.3): компонент `artefact` - фасад артефакта (CArtefact): восстановления (здоровье, радиация, сытость, сила,
// кровотечение), добавка к переносимому весу, ранг, защита от хитов (hit_absorbation_sect). net1274: данные - artefact_data (data()), у
// класса - указатель m_art; поля `artefact.*` блюпринта переопределяют секцию (CArtefact::apply_artefact_blueprint).
// Домен (items/artefacts/), к объекту его добавляет сам артефакт: CGameObject::add_own_components.
#include "Game/xrGame/objects/base/component.h"
#include "Game/xrGame/items/artefacts/artefact_data.h" // net1274

class CArtefact;

namespace gameplay
{
class artefact_component final : public IComponent
{
public:
    explicit artefact_component(CArtefact& af) : m_af(af) {}
    pcstr name() const override { return "artefact"; }
    CArtefact& artefact() const { return m_af; }
    artefact_data& data() { return m_data; } // net1274
    // чтение: *_restore_speed, additional_weight, rank, <хит>_immunity (burn, strike, shock, wound, radiation, telepatic,
    // chemical_burn, explosion, fire_wound)
    void get_fields(xr_vector<component_field>& out) const override;
    // запись: health/radiation/satiety/power/bleeding_restore_speed, additional_weight
    bool set_field(pcstr field, pcstr value) override;

private:
    static float* restore_field(CArtefact& af, pcstr name); // net1269: поле записи по имени (доступ - friend CArtefact)
    CArtefact& m_af;
    artefact_data m_data; // net1274
};
} // namespace gameplay
