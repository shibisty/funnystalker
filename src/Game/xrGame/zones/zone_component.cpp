#include "StdAfx.h"
// net1239 (G2.17): компонент `zone` - см. zone_component.h
#include "zone_component.h"
#include "CustomZone.h"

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

// net1338: вид зоны - как пишется в секции (`zone_kind`) и блюпринте (`zone.kind`)
pcstr kind_name(CCustomZone::zone_kind k)
{
    switch (k)
    {
    case CCustomZone::zone_kind::mosquito: return "mosquito";
    case CCustomZone::zone_kind::radioactive: return "radioactive";
    case CCustomZone::zone_kind::hairs: return "hairs";
    case CCustomZone::zone_kind::ameba: return "ameba";
    case CCustomZone::zone_kind::gravi: return "gravi";
    default: return "plain";
    }
}

pcstr state_name(u32 s)
{
    switch (s)
    {
    case CCustomZone::eZoneStateIdle: return "idle";
    case CCustomZone::eZoneStateAwaking: return "awaking";
    case CCustomZone::eZoneStateBlowout: return "blowout";
    case CCustomZone::eZoneStateAccumulate: return "accumulate";
    case CCustomZone::eZoneStateDisabled: return "disabled";
    default: return "?";
    }
}
} // namespace

void zone_component::get_fields(xr_vector<component_field>& out) const
{
    field(out, "state", false, "%s", state_name(m_zone.zone_state_id()));
    field(out, "max_power", true, "%.3f", m_data.max_power);
    field(out, "attenuation", false, "%.3f", m_data.attenuation);
    field(out, "effective_radius", false, "%.3f", m_data.effective_radius);
    field(out, "hit_type", false, "%s", ALife::g_cafHitType2String(m_data.hit_type));
    // net1272 (G4.9): ритм и отдача (данные в классе)
    field(out, "awaking_time", true, "%d", m_zone.m_StateTime[CCustomZone::eZoneStateAwaking]);
    field(out, "blowout_time", true, "%d", m_zone.m_StateTime[CCustomZone::eZoneStateBlowout]);
    field(out, "accumulate_time", true, "%d", m_zone.m_StateTime[CCustomZone::eZoneStateAccumulate]);
    field(out, "disable_time", true, "%d", m_zone.m_iDisableHitTime);
    field(out, "hit_impulse_scale", true, "%.3f", m_zone.m_fHitImpulseScale);
    field(out, "ignore_nonalive", false, "%s", m_zone.m_zone_flags.test(CCustomZone::eIgnoreNonAlive) ? "true" : "false");
    field(out, "ignore_artefacts", false, "%s", m_zone.m_zone_flags.test(CCustomZone::eIgnoreArtefact) ? "true" : "false");
    // net1338 (G4.41): поведение - данные (бывшие классы аномалий): вид, невесомость, костёр, движение по пути, модель
    field(out, "kind", false, "%s", kind_name(m_zone.m_kind));
    field(out, "no_gravity", false, "%s", m_zone.m_no_gravity ? "true" : "false");
    field(out, "campfire", false, "%s", m_zone.m_campfire ? "true" : "false");
    field(out, "moving", false, "%s", m_zone.m_motion ? "true" : "false");
    field(out, "model", false, "%s", m_zone.m_visual_anims ? "true" : "false");
    m_zone.gravi_fields(out);
}

bool zone_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value)
        return false;
    if (!xr_strcmp(name, "max_power"))
        return (m_data.max_power = std::max(0.f, float(atof(value))), true);
    // net1272 (G4.9)
    if (!xr_strcmp(name, "awaking_time"))
        return (m_zone.m_StateTime[CCustomZone::eZoneStateAwaking] = atoi(value), true);
    if (!xr_strcmp(name, "blowout_time"))
        return (m_zone.m_StateTime[CCustomZone::eZoneStateBlowout] = atoi(value), true);
    if (!xr_strcmp(name, "accumulate_time"))
        return (m_zone.m_StateTime[CCustomZone::eZoneStateAccumulate] = atoi(value), true);
    if (!xr_strcmp(name, "disable_time"))
        return (m_zone.m_iDisableHitTime = atoi(value), true);
    if (!xr_strcmp(name, "hit_impulse_scale"))
        return (m_zone.m_fHitImpulseScale = float(atof(value)), true);
    return false;
}
} // namespace gameplay
