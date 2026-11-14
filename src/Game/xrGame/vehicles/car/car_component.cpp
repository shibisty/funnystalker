#include "StdAfx.h"
// net1272 (G4.10): компонент `car` - см. car_component.h
#include "car_component.h"
#include "Car.h"

namespace gameplay
{
namespace
{
constexpr float rpm_k = 1.f / 60.f * 2.f * PI; // об/мин -> рад/с, как в CCar::ParseDefinitions

void field(xr_vector<component_field>& out, pcstr name, bool writable, pcstr fmt, ...)
{
    string128 v;
    va_list args;
    va_start(args, fmt);
    vsnprintf(v, sizeof(v), fmt, args);
    va_end(args);
    out.push_back({shared_str(name), shared_str(v), writable});
}
} // namespace

void car_component::get_fields(xr_vector<component_field>& out) const
{
    const CCar& c = m_car;
    field(out, "engine_power", false, "%.1f", c.m_cdata->max_power / (0.8f * 1000.f));
    field(out, "max_engine_rpm", false, "%.0f", c.m_cdata->max_rpm / rpm_k);
    field(out, "fuel", true, "%.2f", c.m_fuel);
    field(out, "fuel_tank", true, "%.2f", c.m_cdata->fuel_tank);
    field(out, "fuel_consumption", false, "%.3f", c.m_cdata->fuel_consumption * 100000.f);
    field(out, "steering_speed", false, "%.3f", c.m_cdata->steering_speed);
    field(out, "engine_on", false, "%s", c.b_engine_on ? "true" : "false");
}

bool car_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value)
        return false;
    const float f = float(atof(value));
    if (!xr_strcmp(name, "fuel_tank"))
        return f > 0.f && (m_car.m_cdata->fuel_tank = f, m_car.m_fuel = std::min(m_car.m_fuel, f), true);
    if (!xr_strcmp(name, "fuel"))
        return (m_car.m_fuel = std::clamp(f, 0.f, m_car.m_cdata->fuel_tank), true);
    return false;
}
} // namespace gameplay
