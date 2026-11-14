#include "StdAfx.h"
// net1269 (G4.4): компонент `outfit` - см. outfit_component.h
#include "outfit_component.h"
#include "CustomOutfit.h"

namespace gameplay
{
namespace
{
void field(xr_vector<component_field>& out, pcstr name, bool writable, pcstr fmt, ...)
{
    string128 v;
    va_list args;
    va_start(args, fmt);
    vsnprintf(v, sizeof(v), fmt, args);
    va_end(args);
    out.push_back({shared_str(name), shared_str(v), writable});
}

constexpr std::pair<ALife::EHitType, pcstr> protections[] = {{ALife::eHitTypeBurn, "burn_protection"},
    {ALife::eHitTypeStrike, "strike_protection"}, {ALife::eHitTypeShock, "shock_protection"},
    {ALife::eHitTypeWound, "wound_protection"}, {ALife::eHitTypeRadiation, "radiation_protection"},
    {ALife::eHitTypeTelepatic, "telepatic_protection"}, {ALife::eHitTypeChemicalBurn, "chemical_burn_protection"},
    {ALife::eHitTypeExplosion, "explosion_protection"}, {ALife::eHitTypeFireWound, "fire_wound_protection"}};
} // namespace

float* outfit_float(CCustomOutfit& o, pcstr name)
{
    for (const auto& [type, key] : protections)
        if (!xr_strcmp(name, key))
            return &o.m_HitTypeProtection[type];
    if (!xr_strcmp(name, "power_loss"))
        return &o.m_out->power_loss;
    if (!xr_strcmp(name, "additional_weight"))
        return &o.m_out->additional_weight;
    if (!xr_strcmp(name, "health_restore_speed"))
        return &o.m_out->restore.health;
    if (!xr_strcmp(name, "radiation_restore_speed"))
        return &o.m_out->restore.radiation;
    if (!xr_strcmp(name, "satiety_restore_speed"))
        return &o.m_out->restore.satiety;
    if (!xr_strcmp(name, "power_restore_speed"))
        return &o.m_out->restore.power;
    if (!xr_strcmp(name, "bleeding_restore_speed"))
        return &o.m_out->restore.bleeding;
    return nullptr;
}

void outfit_component::get_fields(xr_vector<component_field>& out) const
{
    CCustomOutfit& o = m_outfit;
    for (const auto& [type, key] : protections)
        field(out, key, true, "%.3f", o.m_HitTypeProtection[type]);
    field(out, "power_loss", true, "%.3f", o.m_out->power_loss);
    field(out, "additional_weight", true, "%.2f", o.m_out->additional_weight);
    field(out, "health_restore_speed", true, "%.5f", o.m_out->restore.health);
    field(out, "radiation_restore_speed", true, "%.5f", o.m_out->restore.radiation);
    field(out, "satiety_restore_speed", true, "%.5f", o.m_out->restore.satiety);
    field(out, "power_restore_speed", true, "%.5f", o.m_out->restore.power);
    field(out, "bleeding_restore_speed", true, "%.5f", o.m_out->restore.bleeding);
    field(out, "artefact_count", false, "%u", o.m_artefact_count);
    field(out, "hearing_protection", false, "%.3f", o.m_out->hearing_protection);
}

bool outfit_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value)
        return false;
    float* f = outfit_float(m_outfit, name);
    if (!f)
        return false;
    *f = float(atof(value));
    if (!xr_strcmp(name, "burn_protection"))
        m_outfit.m_HitTypeProtection[ALife::eHitTypeLightBurn] = *f; // как в Load: свет = огонь
    return true;
}
} // namespace gameplay
