#pragma once
// net1270 (G4.5): компонент `helmet` - фасад шлема (CHelmet): защиты по типам хита, потеря выносливости, восстановления,
// защита слуха. net1283: данные - helmet_data (data()), у класса - m_hlm; поля `helmet.*` блюпринта переопределяют секцию (CHelmet::apply_helmet_blueprint).
// Домен (items/outfit/), добавляет сам шлем (add_own_components); устроен как `outfit` (net1269).
#include "Game/xrGame/objects/base/component.h"
#include "Game/xrGame/items/outfit/outfit_data.h" // net1283

class CHelmet;

namespace gameplay
{
class helmet_component final : public IComponent
{
public:
    explicit helmet_component(CHelmet& outfit) : m_helmet(outfit) {}
    pcstr name() const override { return "helmet"; }
    CHelmet& helmet() const { return m_helmet; }
    helmet_data& data() { return m_data; } // net1283
    // чтение и запись: <хит>_protection, power_loss, *_restore_speed; чтение: hearing_protection
    void get_fields(xr_vector<component_field>& out) const override;
    bool set_field(pcstr field, pcstr value) override;

private:
    CHelmet& m_helmet;
    helmet_data m_data; // net1283
};
} // namespace gameplay
