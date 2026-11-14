#pragma once
// net1258 (G3.2): компонент `weapon` - огнестрел (CWeapon и наследники): магазин, темп, сила, баллистика,
// навесное. Параметры выстрела (fire_data) - в компоненте с net1259 (G3.4), остальное пока в классе (как health_component, net1237) - компонент даёт их bp_info / Lua / SDK (G7),
// поля `weapon.*` блюпринта переопределяют секцию (CWeapon::apply_weapon_blueprint), события weapon_shot / weapon_reload.
// Домен (items/weapons/), к объекту его добавляет само оружие: CGameObject::add_own_components (как zone, net1239).
#include "Game/xrGame/objects/base/component.h"
#include "weapon_data.h" // net1259

class CWeapon;

namespace gameplay
{
class weapon_component final : public IComponent
{
public:
    explicit weapon_component(CWeapon& weapon) : m_weapon(weapon) {}
    pcstr name() const override { return "weapon"; }
    CWeapon& weapon() const { return m_weapon; }
    // net1259 (G3.4): параметры выстрела - в компоненте; CShootingObject::m_fire указывает сюда
    gameplay::fire_data& fire() { return m_fire; }
    gameplay::magazine_data& magazine() { return m_magazine; } // net1259 (G3.5)
    gameplay::addons_data& addons() { return m_addons; } // net1260 (G3.6)
    // чтение: state, ammo_elapsed, magazine_size, ammo_type, ammo_types, rpm, hit_power, hit_impulse, bullet_speed,
    // fire_distance, fire_dispersion_base (градусы), misfire, scope, silencer, grenade_launcher
    void get_fields(xr_vector<component_field>& out) const override;
    // запись: ammo_elapsed (0..magazine_size, патроны текущего типа), rpm, hit_power, hit_impulse, bullet_speed,
    // fire_distance, fire_dispersion_base
    bool set_field(pcstr field, pcstr value) override;

private:
    CWeapon& m_weapon;
    gameplay::fire_data m_fire; // net1259
    gameplay::magazine_data m_magazine;
    gameplay::addons_data m_addons;
};
} // namespace gameplay
