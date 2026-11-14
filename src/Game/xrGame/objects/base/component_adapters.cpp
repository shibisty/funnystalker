// net1230 (G2.7): компоненты-фасады от класса объекта. Предмет инвентаря получает `item`, предмет с худом -
// `hud_item`: доступ через компоненты (find, Lua has_component, bp_info) уже сейчас, данные и код - пока в
// CInventoryItem/CHudItem. Дальше поля и логика переезжают в компонент по одному, класс становится тонким.
#include "StdAfx.h"
#include "component.h"
#include "component_adapters.h"
#include "GameObject.h"
#include "inventory/inventory_item.h"
#include "items/hud/HudItem.h"
#include "objects/physics/PhysicsShellHolder.h" // net1236
#include "objects/base/Entity.h" // net1237
#include "inventory/eatable_item.h" // net1270
#include "objects/base/EntityCondition.h" // net1270: SMedicineInfluenceValues
#include "Engine/Physics/xrPhysics/PhysicsShell.h"

namespace gameplay
{
u16 item_component::base_slot() const { return m_item.BaseSlot(); }

u32 hud_item_component::state() const { return m_hud.GetState(); }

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
    field(out, "hud", "%s", m_data.hud_sect.size() ? m_data.hud_sect.c_str() : "-"); // net1235
    field(out, "animation_slot", "%u", animation_slot());
}

// net1236 (G2.13): physics_shell
pcstr physics_shell_component::shell_state() const
{
    CPhysicsShell* s = m_holder.PPhysicsShell();
    if (!s)
        return "none";
    if (!s->isActive())
        return "off";
    return s->isEnabled() ? "active" : "sleep";
}
float physics_shell_component::mass() const { return m_holder.GetMass(); }
void physics_shell_component::get_fields(xr_vector<component_field>& out) const
{
    field(out, "shell", "%s", shell_state());
    field(out, "mass", "%.3f", mass());
}

// net1237 (G2.15): health
void health_component::get_fields(xr_vector<component_field>& out) const
{
    field(out, "health", "%.3f", m_entity.GetfHealth());
    out.back().writable = true;
    field(out, "max_health", "%.3f", m_entity.GetMaxHealth());
    field(out, "alive", "%s", m_entity.g_Alive() ? "true" : "false");
}
bool health_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value || xr_strcmp(name, "health") || !m_entity.g_Alive())
        return false;
    const float v = std::clamp(float(atof(value)), 0.f, m_entity.GetMaxHealth());
    m_entity.SetfHealth(v);
    return true;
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
    {
        auto* c = xr_new<hud_item_component>(*hud);
        hud->bind_hud_component(c); // net1235: данные HUD переносятся в компонент
        list.add(c);
    }
    if (CPhysicsShellHolder* ph = smart_cast<CPhysicsShellHolder*>(&owner)) // net1236
        list.add(xr_new<physics_shell_component>(*ph));
    if (CEntity* ent = smart_cast<CEntity*>(&owner)) // net1237
        list.add(xr_new<health_component>(*ent));
    if (CEatableItem* eat = smart_cast<CEatableItem*>(&owner)) // net1270
    {
        auto* c = xr_new<eatable_component>(*eat);
        eat->bind_eatable_data(c->data()); // net1286 (G4.15): данные - в компоненте
        list.add(c);
    }
}

// net1270 (G4.6): eatable - влияния читаются как при употреблении (секция + блюпринт)
void eatable_component::get_fields(xr_vector<component_field>& out) const
{
    SMedicineInfluenceValues V;
    CEatableItem::LoadInfluence(V, m_item.object().cNameSect());
    field(out, "eat_health", "%.3f", V.fHealth);
    field(out, "eat_power", "%.3f", V.fPower);
    field(out, "eat_satiety", "%.3f", V.fSatiety);
    field(out, "eat_radiation", "%.3f", V.fRadiation);
    field(out, "wounds_heal_perc", "%.3f", V.fWoundsHeal);
    field(out, "eat_max_power", "%.3f", V.fMaxPowerUp);
    field(out, "eat_alcohol", "%.3f", V.fAlcohol);
    field(out, "apply_time_sec", "%.1f", V.fTimeTotal);
    field(out, "max_uses", "%u", u32(m_item.GetMaxUses()));
    out.push_back({shared_str("remaining_uses"), shared_str(make_string("%u", u32(m_item.GetRemainingUses())).c_str()), true});
    field(out, "remove_after_use", "%s", m_item.RemoveAfterUse() ? "true" : "false");
    // net1314: бустеры (секция + блюпринт `eatable.boost_*`) - полями, чтобы bp_check их проверял
    float boost_time = -1.f;
    for (int i = 0; i < int(eBoostMaxCount); ++i)
    {
        SBooster B;
        if (!CEatableItem::LoadBooster(B, m_item.object().cNameSect(), i))
            continue;
        field(out, ef_boosters_section_names[i], "%.3f", B.fBoostValue);
        boost_time = B.fBoostTime;
    }
    if (boost_time >= 0.f)
        field(out, "boost_time", "%.1f", boost_time);
}

bool eatable_component::set_field(pcstr name, pcstr value)
{
    if (!name || !value || xr_strcmp(name, "remaining_uses"))
        return false;
    m_item.SetRemainingUses(u8(std::clamp(atoi(value), 0, int(m_item.GetMaxUses()))));
    return true;
}
} // namespace gameplay
