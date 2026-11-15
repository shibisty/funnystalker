#include "StdAfx.h"
// net1269 (G4.3): компонент `artefact` - см. artefact_component.h
#include "artefact_component.h"
#include "Artefact.h"

namespace gameplay
{
namespace
{
} // namespace

float* artefact_component::restore_field(CArtefact& af, pcstr name)
{
    if (!xr_strcmp(name, "health_restore_speed"))
        return &af.m_art->restore.health;
    if (!xr_strcmp(name, "radiation_restore_speed"))
        return &af.m_art->restore.radiation;
    if (!xr_strcmp(name, "satiety_restore_speed"))
        return &af.m_art->restore.satiety;
    if (!xr_strcmp(name, "power_restore_speed"))
        return &af.m_art->restore.power;
    if (!xr_strcmp(name, "bleeding_restore_speed"))
        return &af.m_art->restore.bleeding;
    if (!xr_strcmp(name, "additional_weight"))
        return &af.m_art->additional_weight;
    return nullptr;
}

void artefact_component::get_fields(xr_vector<component_field>& out) const
{
    const CArtefact& a = m_af;
    add_field(out, "health_restore_speed", true, "%.5f", a.m_art->restore.health);
    add_field(out, "radiation_restore_speed", true, "%.5f", a.m_art->restore.radiation);
    add_field(out, "satiety_restore_speed", true, "%.5f", a.m_art->restore.satiety);
    add_field(out, "power_restore_speed", true, "%.5f", a.m_art->restore.power);
    add_field(out, "bleeding_restore_speed", true, "%.5f", a.m_art->restore.bleeding);
    add_field(out, "additional_weight", true, "%.2f", a.m_art->additional_weight);
    add_field(out, "rank", false, "%u", u32(a.m_af_rank));
    const std::pair<ALife::EHitType, pcstr> hits[] = {{ALife::eHitTypeBurn, "burn_immunity"},
        {ALife::eHitTypeStrike, "strike_immunity"}, {ALife::eHitTypeShock, "shock_immunity"},
        {ALife::eHitTypeWound, "wound_immunity"}, {ALife::eHitTypeRadiation, "radiation_immunity"},
        {ALife::eHitTypeTelepatic, "telepatic_immunity"}, {ALife::eHitTypeChemicalBurn, "chemical_burn_immunity"},
        {ALife::eHitTypeExplosion, "explosion_immunity"}, {ALife::eHitTypeFireWound, "fire_wound_immunity"}};
    for (const auto& [type, key] : hits)
        add_field(out, key, false, "%.3f", a.m_ArtefactHitImmunities.GetHitImmunity(type));
}

bool artefact_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value)
        return false;
    float* f = restore_field(m_af, name);
    if (!f)
        return false;
    *f = float(atof(value));
    return true;
}
} // namespace gameplay
