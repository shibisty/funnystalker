#pragma once
// net1272 (G4.10): компонент `car` - фасад машины (CCar): мощность двигателя, обороты, топливо, расход, руление.
// Параметры машины лежат в UserData модели (`car_definition`), а не в секции; поля `car.*` блюпринта переопределяют их
// в тех же единицах, что UserData (CCar::apply_car_blueprint - в конце ParseDefinitions). Данные пока в классе.
#include "Game/xrGame/objects/base/component.h"
#include "Game/xrGame/vehicles/car/car_data.h" // net1287

class CCar;

namespace gameplay
{
class car_component final : public IComponent
{
public:
    explicit car_component(CCar& car) : m_car(car) {}
    pcstr name() const override { return "car"; }
    CCar& car() const { return m_car; }
    car_data& data() { return m_data; } // net1287
    // запись: fuel (литры), fuel_tank; чтение: engine_power (как в car_definition), max_engine_rpm, fuel_consumption
    // (на 100 км), steering_speed, engine_on
    void get_fields(xr_vector<component_field>& out) const override;
    bool set_field(pcstr field, pcstr value) override;

private:
    CCar& m_car;
    car_data m_data; // net1287
};
} // namespace gameplay
