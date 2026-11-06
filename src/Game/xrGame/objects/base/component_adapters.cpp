// net1230 (G2.7): компоненты-фасады от класса объекта. Предмет инвентаря получает `item`, предмет с худом -
// `hud_item`: доступ через компоненты (find, Lua has_component, bp_info) уже сейчас, данные и код - пока в
// CInventoryItem/CHudItem. Дальше поля и логика переезжают в компонент по одному, класс становится тонким.
#include "StdAfx.h"
#include "component.h"
#include "component_adapters.h"
#include "GameObject.h"
#include "inventory/inventory_item.h"
#include "items/hud/HudItem.h"

namespace gameplay
{
u16 item_component::base_slot() const { return m_item.BaseSlot(); }

u32 hud_item_component::state() const { return m_hud.GetState(); }
u32 hud_item_component::animation_slot() const { return m_hud.animation_slot(); }

namespace
{
void field(xr_vector<component_field>& out, pcstr name, pcstr fmt, ...)
{
    string128 v;
    va_list args;
    va_start(args, fmt);
    vsnprintf(v, sizeof(v), fmt, args);
    va_end(args);
    out.push_back({shared_str(name), shared_str(v), false});
}
} // namespace

// net1231: поля фасадов - только чтение (данные пока в классах)
void item_component::get_fields(xr_vector<component_field>& out) const
{
    out.push_back({shared_str("weight"), shared_str(make_string("%.3f", weight()).c_str()), true}); // net1233
    out.push_back({shared_str("cost"), shared_str(make_string("%u", cost()).c_str()), true});
    out.push_back({shared_str("condition"), shared_str(make_string("%.3f", condition()).c_str()), true}); // net1232
    field(out, "base_slot", "%u", u32(base_slot()));
}
bool item_component::set_field(pcstr field, pcstr value) // net1232
{
    if (!field || !value)
        return false;
    if (!xr_strcmp(field, "condition"))
        set_condition(float(atof(value)));
    else if (!xr_strcmp(field, "weight")) // net1233
        m_data.weight = std::max(0.f, float(atof(value)));
    else if (!xr_strcmp(field, "cost"))
        m_data.cost = u32(std::max(0, atoi(value)));
    else
        return false;
    return true;
}
void hud_item_component::get_fields(xr_vector<component_field>& out) const
{
    field(out, "state", "%u", state());
    field(out, "animation_slot", "%u", animation_slot());
}

void add_class_components(CGameObject& owner, component_list& list)
{
    if (CInventoryItem* item = smart_cast<CInventoryItem*>(&owner))
    {
        auto* c = xr_new<item_component>(*item);
        item->bind_item_component(c); // net1233: данные предмета переносятся в компонент
        list.add(c);
    }
    if (CHudItem* hud = smart_cast<CHudItem*>(&owner))
        list.add(xr_new<hud_item_component>(*hud));
}
} // namespace gameplay
