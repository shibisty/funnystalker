// net1226 (G2.1): реестр компонентов и список компонентов объекта.
#include "StdAfx.h"
#include "component.h"
#include "bp_check.h" // net1301
#include "GameObject.h"
#include "Core/xrCore/net_utils.h"
#include "Core/xrCore/frame_census.h" // net1240 (G2.19): цена компонентов в кадре

namespace gameplay
{
void register_builtin_components(); // component_lua_hooks.cpp и далее - встроенные компоненты

namespace
{
xr_map<shared_str, component_factory>& registry()
{
    static xr_map<shared_str, component_factory> r;
    static bool builtin = false;
    if (!builtin)
    {
        builtin = true; // до регистрации - рекурсия register_component → registry()
        register_builtin_components();
    }
    return r;
}
} // namespace

void register_component(pcstr name, component_factory factory) { registry()[shared_str(name)] = factory; }

component_list::~component_list() { delete_data(m_items); }

bool component_list::build(CGameObject& owner, const shared_str& object_section)
{
    // net1228 (G2.6): блюпринт - отдельная секция с компонентами и их полями
    shared_str section = object_section;
    if (pSettings->line_exist(object_section, "blueprint"))
    {
        m_blueprint = pSettings->r_string(object_section, "blueprint");
        if (!pSettings->section_exist(m_blueprint))
        {
            Msg("! net1228 components: [%s] - blueprint [%s] not found", object_section.c_str(), m_blueprint.c_str());
            m_blueprint = nullptr;
            return false;
        }
        section = m_blueprint;
    }
    if (!pSettings->line_exist(section, "components"))
        return false;
    pcstr list = pSettings->r_string(section, "components");
    const int n = _GetItemCount(list);
    string256 item;
    for (int i = 0; i < n; ++i)
    {
        _GetItem(list, i, item);
        _Trim(item);
        if (!item[0])
            continue;
        const auto it = registry().find(shared_str(item));
        if (it == registry().end())
        {
            Msg("! net1226 components: [%s] - unknown component '%s'", section.c_str(), item);
            continue;
        }
        if (IComponent* c = it->second(owner, section))
        {
            m_items.push_back(c);
            if (c->wants_update())
                m_update.push_back(c);
        }
    }
    return true;
}

void component_list::add(IComponent* c)
{
    if (!c)
        return;
    m_items.push_back(c);
    if (c->wants_update())
        m_update.push_back(c);
}

void component_list::spawn(CGameObject& owner)
{
    for (IComponent* c : m_items)
        c->on_spawn(owner);
    bp_check::schedule(owner); // net1301: сверка блюпринта с полями - через несколько кадров
}

void component_list::update(CGameObject& owner)
{
    if (m_update.empty())
        return;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0; // net1240
    for (IComponent* c : m_update)
        c->on_update(owner);
    if (frame_census::enabled())
        frame_census::add_time("components", "update", frame_census::now_ns() - t0);
}

void component_list::destroy(CGameObject& owner)
{
    for (auto it = m_items.rbegin(); it != m_items.rend(); ++it)
        (*it)->on_destroy(owner);
}

IComponent* component_list::find(pcstr name) const
{
    for (IComponent* c : m_items)
        if (!xr_strcmp(c->name(), name))
            return c;
    return nullptr;
}
// net1227 (G2.3/G2.4) ---------------------------------------------------------------------------------------------
void component_list::dispatch(CGameObject& owner, const component_event& e)
{
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0; // net1240: события (Lua-хуки - основная цена)
    for (IComponent* c : m_items)
        c->on_event(owner, e);
    if (frame_census::enabled())
        frame_census::add_time("components", "event", frame_census::now_ns() - t0);
}

bool component_list::save_relevant() const
{
    for (const IComponent* c : m_items)
        if (c->save_relevant())
            return true;
    return false;
}

namespace
{
constexpr u32 save_mark = 0x31504d43; // 'CMP1' - блок компонентов
}

// [mark u32][count u16] { [name stringZ][version u16][chunk16: данные компонента] } - только save_relevant компоненты
void component_list::save(NET_Packet& packet)
{
    u16 count = 0;
    for (const IComponent* c : m_items)
        count += c->save_relevant() ? 1 : 0;
    if (!count)
        return;
    packet.w_u32(save_mark);
    packet.w_u16(count);
    for (IComponent* c : m_items)
    {
        if (!c->save_relevant())
            continue;
        packet.w_stringZ(c->name());
        packet.w_u16(c->version());
        u32 position;
        packet.w_chunk_open16(position);
        c->save(packet);
        packet.w_chunk_close16(position);
    }
}

void component_list::load(IReader& reader)
{
    if (reader.elapsed() < intptr_t(sizeof(u32) + sizeof(u16)))
        return;
    const size_t start = reader.tell();
    if (reader.r_u32() != save_mark)
    {
        reader.seek(start); // сейв без блока (компоненты появились у секции после сохранения)
        return;
    }
    const u16 count = reader.r_u16();
    for (u16 i = 0; i < count; ++i)
    {
        shared_str name;
        reader.r_stringZ(name);
        const u16 version = reader.r_u16();
        const u16 size = reader.r_u16();
        const size_t data = reader.tell();
        if (IComponent* c = find(name.c_str()))
            c->load(reader, version);
        else
            Msg("! net1227 components: saved component '%s' is not in the object - skipped", name.c_str());
        reader.seek(data + size); // ровно до конца блока - компонент мог прочесть меньше
    }
}
} // namespace gameplay
