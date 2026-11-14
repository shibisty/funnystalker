#include "pch_script.h"
// net1276 (GS1): профиль игрока - см. player_profile.h
#include "player_profile.h"
#include "alife/player_profile_hooks.h"
#include "Actor.h"
#include "ActorCondition.h"
#include "actor_defs.h"
#include "inventory/Inventory.h"
#include "inventory/inventory_item.h"
#include "inventory/eatable_item.h"
#include "items/weapons/Weapon.h"
#include "items/weapons/WeaponMagazinedWGrenade.h"
#include "items/weapons/WeaponAmmo.h"
#include "alife/alife_simulator.h"
#include "alife/alife_registry_container.h"
#include "alife/alife_registry_wrappers.h"
#include "entities/character_info.h"
#include "entities/xrServer_Objects_ALife_Items.h" // net1277
#include "server/xrServer.h"
#include "xrMessages.h"
#include "level/Level.h"
#include "alife/alife_object_registry.h" // net1285
#include "alife/alife_graph_registry.h"
#include "entities/xrServer_Objects_ALife_Monsters.h"

namespace player_profile
{
namespace
{
string_path s_pending{}; // после загрузки: путь профиля
u32 s_pending_frames = 0;

// net1277 (GS2): инвентарь из профиля. Кадр 100 - сверка и снятие предметов сейва мира, кадр 110 - создание предметов по
// описаниям (состояние - в пакете спавна), дальше - место (слот/пояс/рюкзак), дозы, активный слот на клиенте
struct placement
{
    u16 place{};
    u16 slot{};
    int uses{-1};
};
CInifile* s_profile = nullptr;
xr_map<u16, placement> s_placing; // id нового предмета -> куда положить
u32 s_place_frames = 0;
u16 s_active_slot = NO_ACTIVE_SLOT;

int read_int(const CInifile& ini, pcstr S, pcstr key, int def)
{
    return ini.line_exist(S, key) ? atoi(ini.r_string(S, key)) : def;
}

// net1285: предмет по описанию создаётся на сервере при загрузке сейва - до того, как уровень и скрипты его увидят
// (net1282 убрал предметы из сейва мира, и сцены на первых кадрах не находили фонарь актёра). Состояние - в объекте до
// регистрации (износ, апгрейды, патроны, навесное, сюжетный id), свойства предмет берёт сам из блюпринта и секции
u16 spawn_described(CALifeSimulator& alife, const CSE_ALifeDynamicObject& actor, const CInifile& ini, pcstr S)
{
    const shared_str section = ini.r_string_wb(S, "section");
    if (!pSettings->section_exist(section))
    {
        Msg("! net1285 player_profile: [%s] section '%s' not found - skipped", S, section.c_str());
        return u16(-1);
    }
    CSE_Abstract* e = alife.spawn_item(section.c_str(), actor.o_Position, actor.m_tNodeID, actor.m_tGraphID, actor.ID, false);
    auto* dyn = smart_cast<CSE_ALifeDynamicObject*>(e);
    if (!dyn)
        return u16(-1);
    if (auto* inv = smart_cast<CSE_ALifeInventoryItem*>(e))
    {
        inv->m_fCondition = ini.read_if_exists<float>(S, "condition", inv->m_fCondition);
        inv->m_upgrades.clear();
        if (ini.line_exist(S, "upgrades"))
        {
            const pcstr list = ini.r_string(S, "upgrades");
            const int count = _GetItemCount(list);
            for (int i = 0; i < count; ++i)
            {
                string128 u;
                inv->m_upgrades.push_back(_GetItem(list, i, u));
            }
        }
    }
    if (auto* w = smart_cast<CSE_ALifeItemWeapon*>(e))
    {
        w->a_elapsed = u16(read_int(ini, S, "ammo_elapsed", w->a_elapsed));
        w->ammo_type = u8(read_int(ini, S, "ammo_type", w->ammo_type));
        w->m_addon_flags.assign(u8(read_int(ini, S, "addons", w->m_addon_flags.get())));
        w->a_elapsed_grenades.grenades_count = u8(read_int(ini, S, "ammo2_elapsed", w->a_elapsed_grenades.grenades_count));
        w->a_elapsed_grenades.grenades_type = u8(read_int(ini, S, "ammo2_type", w->a_elapsed_grenades.grenades_type));
    }
    if (auto* a = smart_cast<CSE_ALifeItemAmmo*>(e))
        a->a_elapsed = u16(read_int(ini, S, "box_curr", a->a_elapsed));
    if (ini.line_exist(S, "story_id"))
        dyn->m_story_id = ALife::_STORY_ID(read_int(ini, S, "story_id", int(INVALID_STORY_ID)));
    alife.register_object(dyn, true);
    return dyn->ID;
}

// net1278 (GS3): эффекты из профиля - значения из секции/блюпринта предмета, время - из профиля
void restore_effects(CActor& actor, const CInifile& ini)
{
    constexpr pcstr E = "effects";
    SMedicineInfluenceValues med;
    bool has_med = false;
    if (ini.line_exist(E, "medicine"))
    {
        const shared_str src = ini.r_string_wb(E, "medicine");
        if (pSettings->section_exist(src))
        {
            CEatableItem::LoadInfluence(med, src);
            med.fTimeCurrent = std::min(ini.read_if_exists<float>(E, "medicine_time", 0.f), med.fTimeTotal);
            med.source = src;
            has_med = med.fTimeCurrent > 0.f;
        }
    }
    xr_vector<SBooster> boosters;
    const u32 n = ini.read_if_exists<u32>(E, "boost_count", 0);
    for (u32 i = 0; i < n; ++i)
    {
        string32 key;
        xr_sprintf(key, "boost_%u", i);
        if (!ini.line_exist(E, key))
            continue;
        const pcstr v = ini.r_string(E, key);
        string128 src, type, time;
        _GetItem(v, 0, src);
        _GetItem(v, 1, type);
        _GetItem(v, 2, time);
        if (!pSettings->section_exist(src))
            continue;
        SBooster B;
        if (!CEatableItem::LoadBooster(B, src, atoi(type)))
            continue;
        B.fBoostTime = std::min(float(atof(time)), B.fBoostTime > 0.f ? B.fBoostTime : float(atof(time)));
        boosters.push_back(B);
    }
    if (!ini.section_exist(E))
        return; // профиль без эффектов (net1276-1277) - эффекты из сейва мира
    actor.conditions().RestoreEffects(has_med ? &med : nullptr, boosters);
    Msg("* net1278 player_profile: effects - medicine %s, %u boosters", has_med ? med.source.c_str() : "-",
        u32(boosters.size()));
}

// net1285: инвентарь игрока из профиля - на сервере при загрузке: предметы актёра из сейва мира (старые сейвы)
// снимаются, по описаниям создаются новые; место, дозы, активный слот и эффекты - на клиенте (tick)
void inventory_from_profile(const CInifile& ini)
{
    CALifeSimulator* alife = const_cast<CALifeSimulator*>(ai().get_alife());
    CSE_ALifeDynamicObject* actor = alife ? ai().alife().graph().actor() : nullptr; // net1285: const-доступ (graph/objects у базы protected)
    if (!actor)
        return;
    const xr_vector<u16> children = actor->children; // копия: release меняет список
    u32 removed = 0;
    for (const u16 id : children)
        if (CSE_ALifeDynamicObject* child = ai().alife().objects().object(id, true))
        {
            alife->release(child, true);
            ++removed;
        }
    s_placing.clear();
    const u32 n = ini.read_if_exists<u32>("player", "item_count", 0);
    u32 made = 0;
    for (u32 i = 0; i < n; ++i)
    {
        string32 S;
        xr_sprintf(S, "item_%03u", i);
        if (!ini.section_exist(S))
            continue;
        const u16 id = spawn_described(*alife, *actor, ini, S);
        if (id == u16(-1))
            continue;
        ++made;
        placement& p = s_placing[id];
        p.place = u16(read_int(ini, S, "place", eItemPlaceRuck));
        p.slot = u16(read_int(ini, S, "slot", NO_ACTIVE_SLOT));
        p.uses = read_int(ini, S, "uses", -1);
    }
    s_active_slot = u16(read_int(ini, "player", "active_slot", NO_ACTIVE_SLOT));
    s_place_frames = 0;
    Msg("* net1285 player_profile: %u world-save items removed, %u of %u created from the profile (server, on load)",
        removed, made, n);
}

// место и дозы - когда предмет пришёл на клиент и лёг в инвентарь
void place_items(CActor& actor)
{
    for (auto it = s_placing.begin(); it != s_placing.end();)
    {
        auto* obj = smart_cast<CGameObject*>(Level().Objects.net_Find(it->first));
        auto* item = obj ? smart_cast<CInventoryItem*>(obj) : nullptr;
        if (!item || obj->H_Parent() != &actor)
        {
            ++it;
            continue;
        }
        const placement& p = it->second;
        if (p.uses >= 0)
            if (auto* e = smart_cast<CEatableItem*>(obj))
                e->SetRemainingUses(u8(std::min(p.uses, int(e->GetMaxUses())))); // net1278: не больше максимума блюпринта
        if (p.place == eItemPlaceSlot && p.slot != NO_ACTIVE_SLOT)
        {
            // net1289: слот мог занять предмет, пришедший раньше (выдал скрипт, подобрал) - сначала он в рюкзак, иначе
            // Slot со strict оставлял у него место «слот», а в слоте - другой: CInventory::InSlot при выбросе/выходе
            CInventory& inv = actor.inventory();
            if (PIItem other = inv.ItemFromSlot(p.slot); other && other != item)
                inv.Ruck(other, true);
            inv.Slot(p.slot, item, true, true);
        }
        else if (p.place == eItemPlaceBelt)
            actor.inventory().Belt(item, true);
        it = s_placing.erase(it);
    }
    if (s_placing.empty() || ++s_place_frames > 600)
    {
        if (!s_placing.empty())
            Msg("! net1277 player_profile: %u items did not arrive", u32(s_placing.size()));
        s_placing.clear();
        if (s_active_slot != NO_ACTIVE_SLOT)
            actor.inventory().Activate(s_active_slot);
        s_active_slot = NO_ACTIVE_SLOT;
        Msg("* net1277 player_profile: inventory restored from the profile");
    }
}

void put(CInifile& ini, pcstr sect, pcstr key, pcstr fmt, ...)
{
    string512 v;
    va_list args;
    va_start(args, fmt);
    vsnprintf(v, sizeof(v), fmt, args);
    va_end(args);
    ini.w_string(sect, key, v);
}

pcstr blueprint_of(const shared_str& section)
{
    return pSettings->line_exist(section, "blueprint") ? pSettings->r_string(section, "blueprint") : "";
}

// путь профиля по имени файла сейва мира (с расширением)
void profile_path(string_path& out, pcstr save_file)
{
    string_path base;
    xr_strcpy(base, save_file);
    if (char* dot = strrchr(base, '.'))
        *dot = 0;
    xr_strcat(base, ".player.ltx");
    FS.update_path(out, "$game_saves$", base);
}

void on_saved(pcstr save_file)
{
    // net1298/1299: новая игра сохраняется до создания режима игры - Actor() (GameID) нельзя; актёра ещё нет - профиль
    // запишет первый сейв на уровне
    CActor* actor = g_actor;
    if (!actor || !save_file || !save_file[0])
        return;
    string_path path;
    profile_path(path, save_file);
    write(*actor, path);
}

void on_loaded(pcstr save_file)
{
    s_pending[0] = 0;
    xr_delete(s_profile);
    if (!save_file || !save_file[0])
        return;
    profile_path(s_pending, save_file);
    IReader* file = FS.r_open(s_pending);
    if (!file) // сейв без профиля (до GS1) - инвентарь из сейва мира
    {
        Msg("~ net1285 player_profile: no '%s' - inventory from the world save", s_pending);
        s_pending[0] = 0;
        return;
    }
    s_profile = xr_new<CInifile>(file, s_pending);
    FS.r_close(file);
    inventory_from_profile(*s_profile); // net1285: сразу, до спавна уровня
    s_pending_frames = 0;
}

struct registrar
{
    registrar()
    {
        player_profile_hooks::hooks.saved = &on_saved;
        player_profile_hooks::hooks.loaded = &on_loaded;
        player_profile_hooks::hooks.writes_profile_of = [](u16 id) { return g_actor && g_actor->ID() == id; }; // net1299: g_actor, не Actor() - у новой игры сейв до режима игры (GameID без Game())
    }
} s_registrar;
} // namespace

void write(CActor& actor, pcstr path)
{
    CInifile ini(path, false, false, false);
    constexpr pcstr P = "player";
    put(ini, P, "version", "%u", version);
    put(ini, P, "name", "%s", actor.cName().c_str());
    put(ini, P, "profile", "%s", actor.CharacterInfo().Profile().c_str());
    put(ini, P, "community", "%d", int(actor.Community()));
    put(ini, P, "rank", "%d", int(actor.Rank()));
    put(ini, P, "reputation", "%d", int(actor.Reputation()));
    put(ini, P, "money", "%u", actor.get_money());
    CActorCondition& c = actor.conditions();
    put(ini, P, "health", "%.4f", c.GetHealth());
    put(ini, P, "power", "%.4f", c.GetPower());
    put(ini, P, "radiation", "%.4f", c.GetRadiation());
    put(ini, P, "psy_health", "%.4f", c.GetPsyHealth());
    put(ini, P, "satiety", "%.4f", c.GetSatiety());
    put(ini, P, "alcohol", "%.4f", c.GetAlcohol());
    put(ini, P, "active_slot", "%u", u32(actor.inventory().GetActiveSlot()));
    for (int i = 0; i < 4; ++i)
    {
        string32 key;
        xr_sprintf(key, "quick_slot_%d", i);
        put(ini, P, key, "%s", g_quick_use_slots[i]);
    }

    // net1278 (GS3): действующие эффекты - секция предмета и остаток времени; значения при загрузке - из секции и блюпринта
    const SMedicineInfluenceValues& med = c.CurMedicineInfluence();
    if (med.fTimeCurrent > 0.f && med.source.size())
    {
        put(ini, "effects", "medicine", "%s", med.source.c_str());
        put(ini, "effects", "medicine_time", "%.3f", med.fTimeCurrent);
    }
    u32 boost_count = 0;
    for (const auto& [type, b] : c.GetCurBoosterInfluences())
        if (b.source.size() && b.fBoostTime > 0.f)
        {
            string32 key;
            xr_sprintf(key, "boost_%u", boost_count++);
            put(ini, "effects", key, "%s,%d,%.3f", b.source.c_str(), int(b.m_type), b.fBoostTime);
        }
    put(ini, "effects", "boost_count", "%u", boost_count);

    // личный прогресс: инфопорции (задания, отношения, метки - GS2+)
    u32 info_count = 0;
    if (actor.m_known_info_registry && actor.m_known_info_registry->registry().objects_ptr())
        for (const INFO_DATA& info : *actor.m_known_info_registry->registry().objects_ptr())
        {
            string16 key;
            xr_sprintf(key, "%u", info_count++);
            ini.w_string("info", key, info.info_id.c_str());
        }
    put(ini, P, "info_count", "%u", info_count);

    // предметы - описаниями: что (секция, блюпринт), где, в каком состоянии; свойств нет
    u32 n = 0;
    for (PIItem item : actor.inventory().m_all)
    {
        if (!item)
            continue;
        string32 S;
        xr_sprintf(S, "item_%03u", n++);
        CGameObject& obj = item->object();
        put(ini, S, "section", "%s", obj.cNameSect().c_str());
        put(ini, S, "blueprint", "%s", blueprint_of(obj.cNameSect()));
        put(ini, S, "place", "%u", u32(item->CurrPlace()));
        put(ini, S, "slot", "%u", u32(item->CurrSlot()));
        put(ini, S, "condition", "%.4f", item->GetCondition());
        if (obj.story_id() != INVALID_STORY_ID) // net1277: сюжетный предмет - опознание
            put(ini, S, "story_id", "%u", u32(obj.story_id()));
        xr_string ups;
        for (const shared_str& u : item->get_upgrades())
        {
            if (!ups.empty())
                ups += ",";
            ups += u.c_str();
        }
        if (!ups.empty())
            put(ini, S, "upgrades", "%s", ups.c_str());
        if (auto* e = smart_cast<CEatableItem*>(&obj))
            put(ini, S, "uses", "%u", u32(e->GetRemainingUses()));
        if (auto* w = smart_cast<CWeapon*>(&obj))
        {
            put(ini, S, "ammo_elapsed", "%d", w->GetAmmoElapsed());
            put(ini, S, "ammo_type", "%u", u32(w->GetAmmoType()));
            put(ini, S, "addons", "%u", u32(w->GetAddonsState()));
        }
        if (auto* g = smart_cast<CWeaponMagazinedWGrenade*>(&obj))
        {
            put(ini, S, "ammo2_elapsed", "%u", u32(g->iAmmoElapsed2));
            put(ini, S, "ammo2_type", "%u", u32(g->m_ammoType2));
        }
        if (auto* a = smart_cast<CWeaponAmmo*>(&obj))
            put(ini, S, "box_curr", "%u", u32(a->box_curr()));
    }
    put(ini, P, "item_count", "%u", n);

    if (ini.save_as(path))
        Msg("* net1276 player_profile: '%s' - %u items, %u info, money %u", path, n, info_count, actor.get_money());
    else
        Msg("! net1276 player_profile: cannot write '%s'", path);
}

bool check(CActor& actor, pcstr path)
{
    IReader* file = FS.r_open(path);
    if (!file)
    {
        Msg("~ net1276 player_profile check: no '%s' (saved before GS1)", path);
        return false;
    }
    CInifile ini(file, path);
    FS.r_close(file);
    constexpr pcstr P = "player";
    bool ok = true;
    const auto diff = [&](pcstr what, pcstr file, pcstr live) {
        ok = false;
        Msg("! net1276 player_profile check: %s - profile [%s], world [%s]", what, file, live);
    };
    const u32 money = ini.read_if_exists<u32>(P, "money", 0);
    if (money != actor.get_money())
    {
        string32 a, b;
        xr_sprintf(a, "%u", money);
        xr_sprintf(b, "%u", actor.get_money());
        diff("money", a, b);
    }
    const float health = ini.read_if_exists<float>(P, "health", 0.f);
    if (_abs(health - actor.conditions().GetHealth()) > 0.01f)
    {
        string32 a, b;
        xr_sprintf(a, "%.3f", health);
        xr_sprintf(b, "%.3f", actor.conditions().GetHealth());
        diff("health", a, b);
    }

    // предметы: сколько каждой секции. net1282 (GS6): в новом сейве мира предметов игрока нет - сравнивать не с чем
    if (actor.inventory().m_all.empty())
    {
        Msg("* net1282 player_profile check: world save has no player items - inventory comes from the profile");
        return ok;
    }
    xr_map<shared_str, int> count;
    const u32 n = ini.read_if_exists<u32>(P, "item_count", 0);
    for (u32 i = 0; i < n; ++i)
    {
        string32 S;
        xr_sprintf(S, "item_%03u", i);
        if (ini.section_exist(S) && ini.line_exist(S, "section"))
            ++count[ini.r_string(S, "section")];
    }
    for (PIItem item : actor.inventory().m_all)
        if (item)
            --count[item->object().cNameSect()];
    for (const auto& [sect, d] : count)
        if (d)
        {
            string32 a;
            xr_sprintf(a, "%+d", d);
            diff(sect.c_str(), a, "count differs");
        }

    u32 info_live = 0;
    if (actor.m_known_info_registry && actor.m_known_info_registry->registry().objects_ptr())
        info_live = u32(actor.m_known_info_registry->registry().objects_ptr()->size());
    const u32 info = ini.read_if_exists<u32>(P, "info_count", 0);
    if (info != info_live)
    {
        string32 a, b;
        xr_sprintf(a, "%u", info);
        xr_sprintf(b, "%u", info_live);
        diff("info_count", a, b);
    }
    Msg("%s net1276 player_profile check: '%s' - %s (%u items)", ok ? "*" : "!", path, ok ? "matches world" : "differs",
        n);
    return ok;
}

void tick(CActor& actor)
{
    if (&actor != Actor())
        return;
    if (s_profile && actor.g_Alive()) // эффекты - после загрузки состояния актёра (net_Spawn)
    {
        restore_effects(actor, *s_profile);
        xr_delete(s_profile);
        s_pending[0] = 0;
    }
    if (!s_placing.empty() || s_active_slot != NO_ACTIVE_SLOT)
        place_items(actor);
}
} // namespace player_profile
