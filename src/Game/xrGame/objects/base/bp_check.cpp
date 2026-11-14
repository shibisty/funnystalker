#include "StdAfx.h"
// net1301 (bp_check): см. bp_check.h
#include "bp_check.h"
#include "component.h"
#include "GameObject.h"
#include "level/Level.h"
#include "inventory/inventory_item.h" // net1303: апгрейды

namespace gameplay::bp_check
{
XRGAMEPLAY_DATA int g_mode = 1;

namespace
{
constexpr u32 delay_frames = 30; // классы применяют блюпринт и после спавна (машина - в ParseDefinitions)

struct stats_t
{
    u32 objects{}, checked{}, mismatch{}, missing{}, unchecked{}, expect{}, upgraded{};
} s_stats;

xr_set<shared_str> s_reported; // секция|ключ - одна запись на пару

bool parse_number(pcstr s, double& out)
{
    if (!s)
        return false;
    while (*s == ' ' || *s == '\t')
        ++s;
    if (!xr_stricmp(s, "true") || !xr_stricmp(s, "on") || !xr_stricmp(s, "yes"))
        return out = 1.0, true;
    if (!xr_stricmp(s, "false") || !xr_stricmp(s, "off") || !xr_stricmp(s, "no"))
        return out = 0.0, true;
    char* end = nullptr;
    out = strtod(s, &end);
    if (end == s)
        return false;
    while (*end == ' ' || *end == '\t')
        ++end;
    return *end == 0;
}

xr_string normalized(pcstr s)
{
    xr_string r;
    for (; s && *s; ++s)
        if (*s != ' ' && *s != '\t' && *s != '"')
            r += *s;
    return r;
}

// net1314: равные по смыслу записи - статус навесного числом (0/1/2) и словом, логическое 0/1/on/off и true/false
bool same_alias(pcstr field, pcstr want, pcstr got)
{
    const xr_string w = normalized(want), g = normalized(got);
    const size_t n = xr_strlen(field);
    if (n > 7 && !xr_strcmp(field + n - 7, "_status"))
    {
        static constexpr pcstr names[] = {"none", "permanent", "attachable"};
        const int i = atoi(w.c_str());
        return w.size() == 1 && i >= 0 && i <= 2 && g == names[i];
    }
    const auto as_bool = [](const xr_string& s) {
        return s == "true" || s == "1" || s == "on" || s == "yes" ? 1 : s == "false" || s == "0" || s == "off" || s == "no" ? 0 : -1;
    };
    return as_bool(w) >= 0 && as_bool(w) == as_bool(g);
}

bool once(const shared_str& section, pcstr key)
{
    string512 k;
    xr_sprintf(k, "%s|%s", section.c_str(), key);
    return s_reported.insert(shared_str(k)).second;
}

void check(CGameObject& obj)
{
    const component_list* list = obj.components();
    if (!list || !list->blueprint().size())
        return;
    const shared_str& bp = list->blueprint();
    if (!pSettings->section_exist(bp))
        return;
    ++s_stats.objects;
    const CInifile::Sect& S = pSettings->r_section(bp);
    xr_vector<component_field> fields;
    for (const auto& line : S.Data)
    {
        pcstr key = line.first.c_str();
        pcstr dot = key ? strchr(key, '.') : nullptr;
        if (!dot)
            continue;
        string128 comp;
        xr_strcpy(comp, key);
        comp[dot - key] = 0;
        pcstr field = dot + 1;
        IComponent* c = list->find(comp);
        if (!c)
        {
            ++s_stats.missing;
            if (once(obj.cNameSect(), key))
                Msg("! bp_check [%s] bp [%s] %s: no component '%s' on the object", obj.cNameSect().c_str(), bp.c_str(),
                    key, comp);
            continue;
        }
        fields.clear();
        c->get_fields(fields);
        const component_field* f = nullptr;
        for (const component_field& x : fields)
            if (!xr_strcmp(x.name, field))
            {
                f = &x;
                break;
            }
        if (!f)
        {
            ++s_stats.unchecked; // ключ блюпринта, которого компонент не показывает полем (списки, бустеры …)
            if (g_mode >= 2 && once(obj.cNameSect(), key))
                Msg("~ bp_check [%s] bp [%s] %s: not a field of '%s' - unchecked", obj.cNameSect().c_str(), bp.c_str(),
                    key, comp);
            continue;
        }
        ++s_stats.checked;
        pcstr want = line.second.c_str();
        pcstr got = f->value.c_str();
        double a, b;
        bool same;
        if (parse_number(want, a) && parse_number(got, b))
            same = _abs(a - b) <= std::max(1e-3, 1e-3 * _abs(a));
        else
            same = normalized(want) == normalized(got) || same_alias(field, want, got); // net1314
        if (!same)
        {
            // net1303: у предмета стоят апгрейды - они законно меняют поля поверх блюпринта (состояние, не ошибка)
            CInventoryItem* item = smart_cast<CInventoryItem*>(&obj);
            if (item && item->has_any_upgrades())
            {
                ++s_stats.upgraded;
                if (g_mode >= 2 && once(obj.cNameSect(), key))
                    Msg("~ bp_check [%s] bp [%s] %s: [%s] -> [%s] by upgrades", obj.cNameSect().c_str(), bp.c_str(),
                        key, want ? want : "", got ? got : "");
                continue;
            }
            ++s_stats.mismatch;
            if (once(obj.cNameSect(), key))
                Msg("! bp_check [%s] bp [%s] %s: expected [%s], object has [%s]", obj.cNameSect().c_str(), bp.c_str(),
                    key, want ? want : "", got ? got : "");
        }
    }
}

class checker final : public pureFrame
{
public:
    void OnFrame() override
    {
        if (!g_pGameLevel)
        {
            m_queue.clear();
            stop();
            return;
        }
        for (auto it = m_queue.begin(); it != m_queue.end();)
        {
            if (Device.dwFrame < it->second)
            {
                ++it;
                continue;
            }
            if (CGameObject* obj = smart_cast<CGameObject*>(Level().Objects.net_Find(it->first)))
                if (!obj->getDestroy())
                    check(*obj);
            it = m_queue.erase(it);
        }
        if (m_queue.empty())
            stop();
    }
    void add(u16 id)
    {
        m_queue[id] = Device.dwFrame + delay_frames;
        if (!m_registered)
        {
            Device.seqFrame.Add(this);
            m_registered = true;
        }
    }

private:
    void stop()
    {
        if (m_registered)
        {
            Device.seqFrame.Remove(this);
            m_registered = false;
        }
    }
    xr_map<u16, u32> m_queue; // id -> кадр проверки
    bool m_registered{};
} s_checker;
} // namespace

XRGAMEPLAY_API void schedule(CGameObject& owner)
{
    if (g_mode <= 0 || !owner.components() || !owner.components()->blueprint().size())
        return;
    s_checker.add(owner.ID());
}

XRGAMEPLAY_API void expect_failed(const CGameObject& owner, pcstr what)
{
    if (g_mode <= 0)
        return;
    ++s_stats.expect;
    Msg("! bp_expect [%s] '%s'%s%s: %s", owner.cNameSect().c_str(), owner.cName().c_str(),
        owner.components() && owner.components()->blueprint().size() ? " bp " : "",
        owner.components() && owner.components()->blueprint().size() ? owner.components()->blueprint().c_str() : "",
        what);
}

XRGAMEPLAY_API void report()
{
    Msg("* bp_check: objects %u, fields checked %u, mismatches %u (+%u by upgrades), missing components %u, unchecked "
        "keys %u, expectations failed %u",
        s_stats.objects, s_stats.checked, s_stats.mismatch, s_stats.upgraded, s_stats.missing, s_stats.unchecked,
        s_stats.expect);
}
} // namespace gameplay::bp_check
