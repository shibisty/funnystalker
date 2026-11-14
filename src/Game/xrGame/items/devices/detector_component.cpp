#include "StdAfx.h"
// net1271 (G4.8): компонент `detector` - см. detector_component.h
#include "detector_component.h"
#include "CustomDetector.h"

namespace gameplay
{
void detector_component::get_fields(xr_vector<component_field>& out) const
{
    const CCustomDetector& d = m_detector;
    out.push_back({shared_str("af_radius"), shared_str(make_string("%.2f", d.m_det->af_radius).c_str()), true});
    out.push_back({shared_str("af_vis_radius"), shared_str(make_string("%.2f", d.m_det->af_vis_radius).c_str()), true});
    out.push_back({shared_str("decay_rate"), shared_str(make_string("%.4f", d.m_det->decay_rate).c_str()), true});
    out.push_back({shared_str("working"), shared_str(d.m_bWorking ? "true" : "false"), false});
    // net1340 (G4.42): вид детектора и старший ранг видимых артефактов - данные
    static constexpr pcstr kinds[] = {"simple", "advanced", "elite", "scientific"};
    out.push_back({shared_str("ui"), shared_str(kinds[int(d.m_det_kind)]), false});
    out.push_back({shared_str("af_rank_max"), shared_str(make_string("%d", d.m_artefacts.m_af_rank).c_str()), false});
}

bool detector_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value)
        return false;
    const float f = float(atof(value));
    if (!xr_strcmp(name, "af_radius"))
        return f >= 0.f && (m_detector.m_det->af_radius = f, true);
    if (!xr_strcmp(name, "af_vis_radius"))
        return f >= 0.f && (m_detector.m_det->af_vis_radius = f, true);
    if (!xr_strcmp(name, "decay_rate"))
        return (m_detector.m_det->decay_rate = f, true);
    return false;
}
} // namespace gameplay
