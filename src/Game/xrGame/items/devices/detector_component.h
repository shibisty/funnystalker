#pragma once
// net1271 (G4.8): компонент `detector` - фасад детектора артефактов (CCustomDetector и наследники): радиус обнаружения,
// радиус показа, износ (decay_rate). net1284: данные - detector_data (data()), у класса - m_det; поля `detector.*` блюпринта
// переопределяют секцию (CCustomDetector::apply_detector_blueprint). Домен (items/devices/), добавляет сам детектор.
#include "Game/xrGame/objects/base/component.h"
#include "Game/xrGame/items/devices/detector_data.h" // net1284

class CCustomDetector;

namespace gameplay
{
class detector_component final : public IComponent
{
public:
    explicit detector_component(CCustomDetector& d) : m_detector(d) {}
    pcstr name() const override { return "detector"; }
    CCustomDetector& detector() const { return m_detector; }
    detector_data& data() { return m_data; } // net1284
    // запись: af_radius, af_vis_radius, decay_rate; чтение: working
    void get_fields(xr_vector<component_field>& out) const override;
    bool set_field(pcstr field, pcstr value) override;

private:
    CCustomDetector& m_detector;
    detector_data m_data; // net1284
};
} // namespace gameplay
