#pragma once
// net1230 (G2.7): компоненты-фасады item (CInventoryItem) и hud_item (CHudItem) - см. component_adapters.cpp
#include "component.h"
#include "item_data.h" // net1233
#include "Game/xrGame/inventory/eatable_data.h" // net1286

class CInventoryItem;
class CHudItem;
class CPhysicsShellHolder;
class CEntity;
class CEatableItem; // net1270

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
    // net1235 (G2.12): данные HUD (секция модели, слот анимаций) - в компоненте
    gameplay::hud_item_data& data() { return m_data; }
    const shared_str& hud_section() const { return m_data.hud_sect; }
    u32 animation_slot() const { return m_data.animation_slot; }
    void get_fields(xr_vector<component_field>& out) const override; // net1231

private:
    CHudItem& m_hud;
    gameplay::hud_item_data m_data; // net1235
};
// net1236 (G2.13): фасад физической оболочки - у всех CPhysicsShellHolder; оболочка и код пока в классе
// (xrPhysics), компонент даёт состояние (bp_info, Lua) и события shell_on/shell_off
class physics_shell_component final : public IComponent
{
public:
    explicit physics_shell_component(CPhysicsShellHolder& holder) : m_holder(holder) {}
    pcstr name() const override { return "physics_shell"; }
    CPhysicsShellHolder& holder() const { return m_holder; }
    pcstr shell_state() const; // none / off / sleep / active
    float mass() const;
    void get_fields(xr_vector<component_field>& out) const override;

private:
    CPhysicsShellHolder& m_holder;
};
// net1237 (G2.15): фасад здоровья - у всех CEntity (актёр, НПС, монстры); данные пока в CEntityCondition.
// Поля: health (запись - только живому, 0..max_health; смерть - по-прежнему через хит/Die), max_health, alive
class health_component final : public IComponent
{
public:
    explicit health_component(CEntity& entity) : m_entity(entity) {}
    pcstr name() const override { return "health"; }
    CEntity& entity() const { return m_entity; }
    void get_fields(xr_vector<component_field>& out) const override;
    bool set_field(pcstr field, pcstr value) override;

private:
    CEntity& m_entity;
};
// net1270 (G4.6): фасад съедобного предмета (еда, аптечки, антирад) - у всех CEatableItem. Поля: влияния при
// употреблении (eat_health, eat_power, eat_satiety, eat_radiation, wounds_heal_perc, eat_max_power, eat_alcohol,
// apply_time_sec - секция и блюпринт `eatable.*`), max_uses, remaining_uses (запись), remove_after_use
class eatable_component final : public IComponent
{
public:
    explicit eatable_component(CEatableItem& item) : m_item(item) {}
    eatable_data& data() { return m_data; } // net1286
    pcstr name() const override { return "eatable"; }
    CEatableItem& item() const { return m_item; }
    void get_fields(xr_vector<component_field>& out) const override;
    bool set_field(pcstr field, pcstr value) override;

private:
    CEatableItem& m_item;
    eatable_data m_data; // net1286
};
} // namespace gameplay
