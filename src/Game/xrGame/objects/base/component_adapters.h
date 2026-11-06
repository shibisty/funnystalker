#pragma once
// net1230 (G2.7): компоненты-фасады item (CInventoryItem) и hud_item (CHudItem) - см. component_adapters.cpp
#include "component.h"
#include "item_data.h" // net1233

class CInventoryItem;
class CHudItem;

namespace gameplay
{
class item_component final : public IComponent
{
public:
    explicit item_component(CInventoryItem& item) : m_item(item) {}
    pcstr name() const override { return "item"; }
    CInventoryItem& item() const { return m_item; }
    // net1232/1233 (G2.10–11): данные предмета (износ, вес, цена) - в компоненте; CInventoryItem читает их через указатель
    gameplay::item_data& data() { return m_data; }
    float weight() const { return m_data.weight; }
    u32 cost() const { return m_data.cost; }
    float condition() const { return m_data.condition; }
    void set_condition(float value) { m_data.condition = value < 0.f ? 0.f : (value > 1.f ? 1.f : value); }
    u16 base_slot() const;
    void get_fields(xr_vector<component_field>& out) const override; // net1231
    bool set_field(pcstr field, pcstr value) override; // net1232/1233: condition, weight, cost

private:
    CInventoryItem& m_item;
    gameplay::item_data m_data; // net1233
};

class hud_item_component final : public IComponent
{
public:
    explicit hud_item_component(CHudItem& hud) : m_hud(hud) {}
    pcstr name() const override { return "hud_item"; }
    CHudItem& hud() const { return m_hud; }
    u32 state() const;
    u32 animation_slot() const;
    void get_fields(xr_vector<component_field>& out) const override; // net1231

private:
    CHudItem& m_hud;
};
} // namespace gameplay
