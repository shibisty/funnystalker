#pragma once
// net1259 (G3.4): данные оружия в компоненте `weapon` (items/weapons/weapon_component.h).
// fire_data - параметры выстрела (баллистика) стреляющего объекта - были полями CShootingObject (fOneShotTime,
// fvHitPower, fHitImpulse, m_fStartBulletSpeed, fireDistance, fireDispersionBase, ...). Объект читает/пишет их через
// указатель CShootingObject::m_fire: до привязки - своя копия, у оружия (CWeapon) - данные компонента `weapon`
// (как zone_data, net1239). Стационарный пулемёт (CWeaponStatMgun) компонента не имеет - работает со своей копией.

#include "Engine/xrEngine/api/engine/alife_space.h" // net1260: EWeaponAddonStatus

namespace gameplay
{
struct fire_data
{
    float one_shot_time{}; // 60 / rpm
    float mode_shot_time{}; // 60 / rpm_mode_2 (двойной выстрел АН-94/Абакан)
    Fvector4 hit_power{}; // сила хита по сложностям (egdNovice..egdMaster)
    Fvector4 hit_power_critical{};
    float hit_impulse{};
    float bullet_speed{1000.f}; // скорость вылета пули
    float fire_distance{}; // максимальная дальность
    float dispersion_base{}; // рассеивание при стрельбе, радианы
    float air_resistance_factor{1.f};
    // net1263 (G3.8): режимы огня (fire_modes: 1 - одиночный, N - очередь N, -1 - автомат) - у CWeaponMagazined
    xr_vector<s8> fire_modes;
    bool has_fire_modes{};
};

// net1259 (G3.5): магазин - вместимость и секции патронов (были CWeapon::iMagazineSize, m_ammoTypes); CWeapon::m_mag -
// указатель: до привязки своя копия, затем данные компонента `weapon`. Патроны в магазине (iAmmoElapsed, m_magazine) и
// текущий тип (m_ammoType) - состояние экземпляра (сейв через CSE), остаются в классе. Подствольник
// (CWeaponMagazinedWGrenade) по-прежнему меняет местами size/ammo_types с iMagazineSize2/m_ammoTypes2 при переключении
struct magazine_data
{
    int size{-1}; // вместимость (ammo_mag_size)
    xr_vector<shared_str> ammo_types; // секции патронов (ammo_class), [0] - по умолчанию
    // net1263 (G3.9): гранаты подствольника (grenade_class) - у CWeaponMagazinedWGrenade; в режиме подствольника
    // меняются местами с ammo_types (как раньше m_ammoTypes2)
    xr_vector<shared_str> ammo_types2;
};

// net1260 (G3.6): навесное - что можно поставить и куда (были CWeapon::m_eScopeStatus.., m_sSilencerName.., m_iScopeX..,
// m_scopes); CWeapon::m_addons - указатель, как m_fire/m_mag. Что стоит сейчас (m_flagsAddOnState, m_cur_scope) - состояние
// экземпляра (сейв через CSE), в классе. Статус: ALife::EWeaponAddonStatus (0 - нет, 1 - встроен, 2 - съёмный)
struct addons_data
{
    ALife::EWeaponAddonStatus scope_status{ALife::eAddonDisabled};
    ALife::EWeaponAddonStatus silencer_status{ALife::eAddonDisabled};
    ALife::EWeaponAddonStatus grenade_launcher_status{ALife::eAddonDisabled};
    shared_str scope_name;
    shared_str silencer_name;
    shared_str grenade_launcher_name;
    int scope_x{}, scope_y{}; // смещение значков навесного на иконке оружия
    int silencer_x{}, silencer_y{};
    int grenade_launcher_x{}, grenade_launcher_y{};
    xr_vector<shared_str> scopes; // секции съёмных прицелов (scopes_sect)
};
} // namespace gameplay
