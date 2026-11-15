#include "StdAfx.h"
// net1270 (G4.5): компонент `helmet` - см. helmet_component.h
#include "helmet_component.h"
#include "ActorHelmet.h"

namespace gameplay
{
namespace
{
constexpr std::pair<ALife::EHitType, pcstr> helmet_protections[] = {{ALife::eHitTypeBurn, "burn_protection"},
    {ALife::eHitTypeStrike, "strike_protection"}, {ALife::eHitTypeShock, "shock_protection"},
    {ALife::eHitTypeWound, "wound_protection"}, {ALife::eHitTypeRadiation, "radiation_protection"},
    {ALife::eHitTypeTelepatic, "telepatic_protection"}, {ALife::eHitTypeChemicalBurn, "chemical_burn_protection"},
    {ALife::eHitTypeExplosion, "explosion_protection"}, {ALife::eHitTypeFireWound, "fire_wound_protection"}};
} // namespace

float* helmet_float(CHelmet& o, pcstr name)
{
    for (const auto& [type, key] : helmet_protections)
        if (!xr_strcmp(name, key))
            return &o.m_HitTypeProtection[type];
    if (!xr_strcmp(name, "power_loss"))
        return &o.m_hlm->power_loss;
    if (!xr_strcmp(name, "health_restore_speed"))
        return &o.m_hlm->restore.health;
    if (!xr_strcmp(name, "radiation_restore_speed"))
        return &o.m_hlm->restore.radiation;
    if (!xr_strcmp(name, "satiety_restore_speed"))
        return &o.m_hlm->restore.satiety;
    if (!xr_strcmp(name, "power_restore_speed"))
        return &o.m_hlm->restore.power;
    if (!xr_strcmp(name, "bleeding_restore_speed"))
        return &o.m_hlm->restore.bleeding;
    return nullptr;
}

void helmet_component::get_fields(xr_vector<component_field>& out) const
{
    CHelmet& o = m_helmet;
    for (const auto& [type, key] : helmet_protections)
        add_field(out, key, true, "%.3f", o.m_HitTypeProtection[type]);
    add_field(out, "power_loss", true, "%.3f", o.m_hlm->power_loss);
    add_field(out, "health_restore_speed", true, "%.5f", o.m_hlm->restore.health);
    add_field(out, "radiation_restore_speed", true, "%.5f", o.m_hlm->restore.radiation);
    add_field(out, "satiety_restore_speed", true, "%.5f", o.m_hlm->restore.satiety);
    add_field(out, "power_restore_speed", true, "%.5f", o.m_hlm->restore.power);
    add_field(out, "bleeding_restore_speed", true, "%.5f", o.m_hlm->restore.bleeding);
    add_field(out, "hearing_protection", false, "%.3f", o.m_hlm->hearing_protection);
}

bool helmet_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value)
        return false;
    float* f = helmet_float(m_helmet, name);
    if (!f)
        return false;
    *f = float(atof(value));
    if (!xr_strcmp(name, "burn_protection"))
        m_helmet.m_HitTypeProtection[ALife::eHitTypeLightBurn] = *f; // как в Load: свет = огонь
    return true;
}
} // namespace gameplay
