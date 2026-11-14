#include "StdAfx.h"
// net1258 (G3.2): компонент `weapon` - см. weapon_component.h
#include "weapon_component.h"
#include "Weapon.h"

namespace gameplay
{
namespace
{
void field(xr_vector<component_field>& out, pcstr name, bool writable, pcstr fmt, ...)
{
    string256 v;
    va_list args;
    va_start(args, fmt);
    vsnprintf(v, sizeof(v), fmt, args);
    va_end(args);
    out.push_back({shared_str(name), shared_str(v), writable});
}

pcstr state_name(u32 s)
{
    switch (s)
    {
    case CHUDState::eHidden: return "hidden";
    case CHUDState::eIdle: return "idle";
    case CHUDState::eShowing: return "showing";
    case CHUDState::eHiding: return "hiding";
    case IWeapon::eFire: return "fire";
    case IWeapon::eFire2: return "fire2";
    case IWeapon::eReload: return "reload";
    case IWeapon::eMisfire: return "misfire";
    case IWeapon::eMagEmpty: return "mag_empty";
    case IWeapon::eSwitch: return "switch";
    default: return "?";
    }
}

pcstr addon_name(int status, bool attached)
{
    if (status == ALife::eAddonDisabled)
        return "none";
    if (status == ALife::eAddonPermanent)
        return "permanent";
    return attached ? "attached" : "detached";
}
} // namespace

void weapon_component::get_fields(xr_vector<component_field>& out) const
{
    const CWeapon& w = m_weapon;
    field(out, "state", false, "%s", state_name(w.GetState()));
    field(out, "ammo_elapsed", true, "%d", w.GetAmmoElapsed());
    field(out, "magazine_size", false, "%d", w.GetAmmoMagSize());
    field(out, "ammo_type", false, "%s",
        w.m_ammoType < w.m_mag->ammo_types.size() ? w.m_mag->ammo_types[w.m_ammoType].c_str() : "");
    string256 types{};
    for (const shared_str& t : w.m_mag->ammo_types)
    {
        if (types[0])
            xr_strcat(types, ",");
        xr_strcat(types, t.c_str());
    }
    field(out, "ammo_types", false, "%s", types);
    // net1263: режимы огня (1, 3, -1 - автомат) и гранаты подствольника (в режиме подствольника - патроны автомата)
    string64 modes{};
    for (const s8 m : w.m_fire->fire_modes)
    {
        string16 v;
        xr_sprintf(v, "%s%d", modes[0] ? "," : "", int(m));
        xr_strcat(modes, v);
    }
    field(out, "fire_modes", false, "%s", modes);
    string256 grenades{};
    for (const shared_str& g : w.m_mag->ammo_types2)
    {
        if (grenades[0])
            xr_strcat(grenades, ",");
        xr_strcat(grenades, g.c_str());
    }
    field(out, "grenade_types", false, "%s", grenades);
    field(out, "rpm", true, "%.1f", w.m_fire->one_shot_time > 0.f ? 60.f / w.m_fire->one_shot_time : 0.f);
    field(out, "hit_power", true, "%.3f", w.m_fire->hit_power[egdMaster]);
    field(out, "hit_impulse", true, "%.3f", w.m_fire->hit_impulse);
    field(out, "bullet_speed", true, "%.1f", w.m_fire->bullet_speed);
    field(out, "fire_distance", true, "%.1f", w.m_fire->fire_distance);
    field(out, "fire_dispersion_base", true, "%.3f", rad2deg(w.m_fire->dispersion_base));
    field(out, "misfire", false, "%s", w.IsMisfire() ? "true" : "false");
    field(out, "scope", false, "%s", addon_name(w.get_ScopeStatus(), w.IsScopeAttached()));
    field(out, "silencer", false, "%s", addon_name(w.get_SilencerStatus(), w.IsSilencerAttached()));
    field(out, "grenade_launcher", false, "%s", addon_name(w.get_GrenadeLauncherStatus(), w.IsGrenadeLauncherAttached()));
    // net1314: ключи блюпринта как есть - статусы навесного и гранаты подствольника (список grenade_class)
    const auto status_name = [](int s) { return s == ALife::eAddonDisabled ? "none" : s == ALife::eAddonPermanent ? "permanent" : "attachable"; };
    field(out, "scope_status", false, "%s", status_name(w.get_ScopeStatus()));
    field(out, "silencer_status", false, "%s", status_name(w.get_SilencerStatus()));
    field(out, "grenade_launcher_status", false, "%s", status_name(w.get_GrenadeLauncherStatus()));
    field(out, "grenade_class", false, "%s", grenades);
}

bool weapon_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value)
        return false;
    CWeapon& w = m_weapon;
    const float f = float(atof(value));
    if (!xr_strcmp(name, "ammo_elapsed"))
    {
        w.SetAmmoElapsed(std::clamp(atoi(value), 0, w.GetAmmoMagSize()));
        return true;
    }
    if (!xr_strcmp(name, "rpm"))
        return f > 0.f && (w.m_fire->one_shot_time = 60.f / f, true);
    if (!xr_strcmp(name, "hit_power"))
        return f >= 0.f && (w.set_hit_power_master(f), true);
    if (!xr_strcmp(name, "hit_impulse"))
        return f >= 0.f && (w.m_fire->hit_impulse = f, true);
    if (!xr_strcmp(name, "bullet_speed"))
        return f > 0.f && (w.m_fire->bullet_speed = f, true);
    if (!xr_strcmp(name, "fire_distance"))
        return f > 0.f && (w.m_fire->fire_distance = f, true);
    if (!xr_strcmp(name, "fire_dispersion_base"))
        return f >= 0.f && (w.m_fire->dispersion_base = deg2rad(f), true);
    return false;
}
} // namespace gameplay
