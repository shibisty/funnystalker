// net1231 (G2.8): компонент `storage` - строки ключ → значение у объекта, в сейве (блок компонентов G2.3).
// Lua: obj:component_set("storage", key, value), obj:component_get("storage", key); пустое значение - удалить.
//   [bp_x]
//   components = storage
//   storage.init = key1:value1, key2:value2     ; необязательно - начальные значения (если в сейве нет)
#include "pch_script.h"
#include "component.h"
#include "GameObject.h"
#include "Core/xrCore/net_utils.h"

namespace gameplay
{
void register_storage_component();

namespace
{
class storage final : public IComponent
{
public:
    explicit storage(const shared_str& section)
    {
        if (!pSettings->line_exist(section, "storage.init"))
            return;
        pcstr init = pSettings->r_string(section, "storage.init");
        string256 item;
        for (int i = 0, n = _GetItemCount(init); i < n; ++i)
        {
            _GetItem(init, i, item);
            _Trim(item);
            if (pstr colon = strchr(item, ':'))
            {
                *colon = 0;
                m_values[shared_str(item)] = shared_str(colon + 1);
            }
        }
    }
    pcstr name() const override { return "storage"; }

    bool save_relevant() const override { return !m_values.empty(); }
    void save(NET_Packet& packet) override
    {
        packet.w_u16(u16(m_values.size()));
        for (const auto& [k, v] : m_values)
        {
            packet.w_stringZ(k);
            packet.w_stringZ(v);
        }
    }
    void load(IReader& reader, u16 saved_version) override
    {
        m_values.clear();
        const u16 n = reader.r_u16();
        for (u16 i = 0; i < n; ++i)
        {
            shared_str k, v;
            reader.r_stringZ(k);
            reader.r_stringZ(v);
            m_values[k] = v;
        }
    }

    void get_fields(xr_vector<component_field>& out) const override
    {
        for (const auto& [k, v] : m_values)
            out.push_back({k, v, true});
    }
    bool set_field(pcstr field, pcstr value) override
    {
        if (!field || !*field)
            return false;
        if (!value || !*value)
            m_values.erase(shared_str(field));
        else
            m_values[shared_str(field)] = shared_str(value);
        return true;
    }

private:
    xr_map<shared_str, shared_str> m_values;
};

IComponent* make_storage(CGameObject& owner, const shared_str& section) { return xr_new<storage>(section); }
} // namespace

void register_storage_component() { register_component("storage", &make_storage); }
} // namespace gameplay
