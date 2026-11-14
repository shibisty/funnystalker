// net1226 (G2.2): первый компонент - Lua-хуки объекта (зачаток G6).
//
//   [my_object]:base
//   components         = lua_hooks
//   lua_hooks.module   = bp_test          ; gamedata/scripts/bp_test.script
//   lua_hooks.update   = false            ; true - звать <module>.on_update(obj, dt) каждый кадр
//
// <module>.on_spawn(obj) - в первом UpdateCL после спавна (объект и его наследники уже готовы, в отличие от
// net_Spawn базы); <module>.on_destroy(obj) - при уходе из онлайна. Функции необязательны.
#include "pch_script.h"
#include "component.h"
#include "GameObject.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "script/game_object/script_game_object.h"
#include "physics/Hit.h" // net1227: SHit::damage

namespace gameplay
{
namespace
{
class lua_hooks final : public IComponent
{
public:
    lua_hooks(const shared_str& section)
    {
        m_module = pSettings->r_string(section, "lua_hooks.module");
        m_update = pSettings->read_if_exists<bool>(section, "lua_hooks.update", false);
    }
    pcstr name() const override { return "lua_hooks"; }
    void get_fields(xr_vector<component_field>& out) const override // net1314: для bp_check
    {
        out.push_back({shared_str("module"), m_module, false});
        out.push_back({shared_str("update"), shared_str(m_update ? "true" : "false"), false});
    }
    bool wants_update() const override { return true; } // on_spawn - в первом кадре

    void on_update(CGameObject& owner) override
    {
        if (!m_started)
        {
            m_started = true;
            call(owner, "on_spawn", false);
        }
        if (m_update)
            call(owner, "on_update", true);
    }
    void on_destroy(CGameObject& owner) override
    {
        if (m_started)
            call(owner, "on_destroy", false);
        m_started = false; // net1232: список живёт до деструктора - при новом спавне снова on_spawn
    }

    // net1227 (G2.4): события - <module>.on_hit(obj, power, who), on_use(obj, who), on_attach(obj, parent),
    // on_detach(obj, parent), on_hud_state(obj, state, old_state); net1236: on_shell_on(obj), on_shell_off(obj)
    void on_event(CGameObject& owner, const component_event& e) override
    {
        // net1236: оболочка снимается и после destroy (CPhysicsShellHolder::net_Destroy), создаётся до первого кадра -
        // до on_spawn / после on_destroy события оболочки скрипту не нужны
        if (!m_started && (e.type == component_event::shell_on || e.type == component_event::shell_off ||
                              e.type == component_event::zone_exit)) // net1239: зона чистит касания и после destroy
            return;
        if (!m_started) // net1230: событие раньше первого кадра (предмет в инвентаре при загрузке) - сначала on_spawn
        {
            m_started = true;
            call(owner, "on_spawn", false);
        }
        switch (e.type)
        {
        case component_event::hit: call_obj(owner, "on_hit", e.other, e.hit_data ? e.hit_data->damage() : 0.f); break;
        case component_event::use: call_obj(owner, "on_use", e.other); break;
        case component_event::attach: call_obj(owner, "on_attach", e.other); break;
        case component_event::detach: call_obj(owner, "on_detach", e.other); break;
        case component_event::shell_on: call(owner, "on_shell_on", false); break; // net1236
        case component_event::shell_off: call(owner, "on_shell_off", false); break;
        case component_event::death: call_obj(owner, "on_death", e.other); break; // net1237: on_death(obj, killer)
        case component_event::zone_enter: call_obj(owner, "on_zone_enter", e.other); break; // net1239
        case component_event::zone_exit: call_obj(owner, "on_zone_exit", e.other); break;
        case component_event::zone_blowout: call(owner, "on_zone_blowout", false); break;
        case component_event::weapon_shot: call(owner, "on_weapon_shot", false); break; // net1258
        case component_event::weapon_reload: call(owner, "on_weapon_reload", false); break;
        case component_event::hud_state:
        {
            string256 fn;
            xr_sprintf(fn, "%s.on_hud_state", m_module.c_str());
            luabind::functor<void> f;
            if (GEnv.ScriptEngine && GEnv.ScriptEngine->functor(fn, f))
                try { f(owner.lua_game_object(), e.state, e.old_state); }
                catch (...) { Msg("! net1226 lua_hooks: %s threw", fn); }
            break;
        }
        }
    }

private:
    void call(CGameObject& owner, pcstr event, bool with_dt)
    {
        string256 fn;
        xr_sprintf(fn, "%s.%s", m_module.c_str(), event);
        luabind::functor<void> f;
        if (!GEnv.ScriptEngine || !GEnv.ScriptEngine->functor(fn, f))
            return;
        try
        {
            if (with_dt)
                f(owner.lua_game_object(), Device.fTimeDelta);
            else
                f(owner.lua_game_object());
        }
        catch (...)
        {
            Msg("! net1226 lua_hooks: %s threw for [%s] #%u", fn, owner.cName().c_str(), u32(owner.ID()));
        }
    }

    void call_obj(CGameObject& owner, pcstr event, IGameObject* other, float power = -1.f)
    {
        string256 fn;
        xr_sprintf(fn, "%s.%s", m_module.c_str(), event);
        luabind::functor<void> f;
        if (!GEnv.ScriptEngine || !GEnv.ScriptEngine->functor(fn, f))
            return;
        CGameObject* go = smart_cast<CGameObject*>(other);
        CScriptGameObject* lo = go ? go->lua_game_object() : nullptr;
        try
        {
            if (power >= 0.f)
                f(owner.lua_game_object(), power, lo);
            else
                f(owner.lua_game_object(), lo);
        }
        catch (...)
        {
            Msg("! net1226 lua_hooks: %s threw for [%s] #%u", fn, owner.cName().c_str(), u32(owner.ID()));
        }
    }

    shared_str m_module;
    bool m_update{};
    bool m_started{};
};

IComponent* make_lua_hooks(CGameObject& owner, const shared_str& section)
{
    if (!pSettings->line_exist(section, "lua_hooks.module"))
    {
        Msg("! net1226 lua_hooks: [%s] has no lua_hooks.module", section.c_str());
        return nullptr;
    }
    return xr_new<lua_hooks>(section);
}
} // namespace

void register_storage_component(); // component_storage.cpp (net1231)
void register_builtin_components()
{
    register_component("lua_hooks", &make_lua_hooks);
    register_storage_component();
}
} // namespace gameplay
