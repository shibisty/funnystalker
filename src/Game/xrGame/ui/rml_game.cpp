// net969 (U4): данные игры для нового интерфейса - см. rml_game.h
#include "pch_script.h" // net983: скрипты (pda.*) - этот файл с pch_script, как другие окна со скриптами

#include "rml_game.h"

#include "actor/Actor.h"
#include "actor/ActorCondition.h"
#include "ai/ai_space.h"
#include "inventory/Inventory.h"
#include "inventory/eatable_item.h"
#include "inventory/inventory_item.h"
#include "items/weapons/WeaponAmmo.h"
#include "items/weapons/Weapon.h" // net976
#include "level/Level.h"
#include "Game/xrGame/entities/inventory_space.h"
#include "Core/xrCore/Text/StringConversion.hpp"
#include "Engine/UI/xrUI/html/html_ui.h" // net990: был xrUI/xrUI.h
#include "ui/UIMessageBoxEx.h" // net973
#include "ui/MainMenu.h" // net975: HUD
#include "ui/game/UIGameCustom.h"
#include "actor/actor_defs.h"
#include "items/outfit/CustomOutfit.h"
#include "items/outfit/ActorHelmet.h" // net979
#include "items/artefacts/Artefact.h"
#include "gameplay/news/game_news.h"
#include "Engine/UI/xrUI/XML/UITextureMaster.h"
#include "Engine/xrEngine/CustomHUD.h"
#include "Engine/xrEngine/StringTable/StringTable.h"
#include <deque>
#include "gameplay/tasks/GameTask.h" // net977: ПДА
#include "alife/alife_registry_wrappers.h"
#include "gameplay/tasks/GameTaskManager.h"
#include "ui/UIPdaWnd.h"
#include "ui/UIRankingWnd.h" // net991: достижения
#include "ui/UIAchievements.h"
#include "ui/UITalkDialogWnd.h" // net978
#include "ui/UIActorMenu.h" // net980
#include "ui/UIDragDropListEx.h"
#include "ui/UICellItem.h"
#include "objects/InventoryBox.h"
#include "Engine/xrEngine/script/script_space.hpp" // net983: скрипты pda.* - в кадре игры
#include "Engine/xrEngine/script/script_engine.hpp"
#include "ui/UIInventoryUpgradeWnd.h" // net982
#include "gameplay/map/map_manager.h" // net984: карта ПДА
#include "utils/date_time.h" // net988: сон
#include "gameplay/map/map_location.h"
#include "ui/UIInvUpgrade.h"
#include "inventory/upgrades/inventory_upgrade.h"
#include "inventory/upgrades/inventory_upgrade_base.h"
#include "alife/saved_game_wrapper.h" // net981
#include "Engine/xrEngine/XR_IOConsole.h"
#include <ctime>
#include "ui/UIInventoryUtilities.h"
#include "Game/xrGame/entities/character_info.h"
#include "gameplay/relations/character_community.h"
#include "Engine/UI/xrUI/MessageBox/UIMessageBox.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <locale>
#include <string>

namespace rml_game
{
namespace
{
constexpr float ICON_CELL = 50.f; // ui_icon_equipment: клетка сетки - 50 пикселей (INV_GRID_WIDTH)

// net979: строка - корректный UTF-8 с не-ASCII (в cp1251 кириллица почти никогда не складывается в такие цепочки)
bool is_utf8(const char* s)
{
    bool wide = false;
    for (auto p = reinterpret_cast<const unsigned char*>(s); p && *p;)
    {
        if (*p < 0x80)
        {
            ++p;
            continue;
        }
        int n = (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0 || (*p == 0xC0 || *p == 0xC1))
            return false;
        for (int i = 1; i <= n; ++i)
            if ((p[i] & 0xC0) != 0x80)
                return false;
        p += n + 1;
        wide = true;
    }
    return wide;
}

// ------------------------------------------------------------------ JSON
class Json
{
    std::string m_s;
    bool m_first = true;

    void sep()
    {
        if (!m_first)
            m_s += ',';
        m_first = false;
    }

public:
    void clear()
    {
        m_s.clear();
        m_first = true;
    }
    void open(char c)
    {
        m_s += c;
        m_first = true;
    }
    void close(char c)
    {
        m_s += c;
        m_first = false;
    }
    void key(const char* k)
    {
        sep();
        m_s += '"';
        m_s += k;
        m_s += "\":";
        m_first = true;
    }
    void item() { sep(); m_first = true; } // элемент массива (объект)
    void num(const char* k, double v)
    {
        key(k);
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.6g", std::isfinite(v) ? v : 0.0);
        m_s += buf;
        m_first = false;
    }
    void boolean(const char* k, bool v)
    {
        key(k);
        m_s += v ? "true" : "false";
        m_first = false;
    }
    // текст игры (cp1251 и т. п.) -> UTF-8. net979: уже UTF-8 (имена устройств, тексты модов) - как есть
    void str(const char* k, const char* v, bool to_utf8 = true)
    {
        key(k);
        static const std::locale locale("");
        const xr_string u = to_utf8 && v && !is_utf8(v) ? StringToUTF8(v, locale) : xr_string(v ? v : "");
        m_s += '"';
        for (const char c : u)
        {
            switch (c)
            {
            case '"': m_s += "\\\""; break;
            case '\\': m_s += "\\\\"; break;
            case '\n': m_s += "\\n"; break;
            case '\r': m_s += "\\r"; break;
            case '\t': m_s += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20)
                {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", unsigned(static_cast<unsigned char>(c)));
                    m_s += buf;
                }
                else
                    m_s += c;
            }
        }
        m_s += '"';
        m_first = false;
    }
    const char* c_str() const { return m_s.c_str(); }
};

// ключ: число из плоского объекта JSON ({"id": 123, "slot": 2})
bool json_int(const char* json, const char* key, int& out)
{
    char pat[64];
    std::snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = json ? std::strstr(json, pat) : nullptr;
    if (!p)
        return false;
    p = std::strchr(p + std::strlen(pat), ':');
    if (!p)
        return false;
    char* end = nullptr;
    const long v = std::strtol(p + 1, &end, 10);
    if (end == p + 1)
        return false;
    out = int(v);
    return true;
}

// текст старого окна: без цветовых вставок %c[...]
xr_string plain_text(pcstr s)
{
    xr_string out;
    for (; s && *s; ++s)
    {
        if (s[0] == '%' && s[1] == 'c' && s[2] == '[')
        {
            pcstr e = strchr(s, ']');
            if (e)
            {
                s = e;
                continue;
            }
        }
        out += *s;
    }
    return out;
}

// действия из JS приходят в кадре интерфейса (поток рендера) - окна и задания трогаем в кадре игры (game_frame)
xr_vector<std::pair<xr_string, xr_string>> g_deferred;

// net983: то, что читается в потоке игры (контейнеры, которые игра меняет; скрипты Lua), - снимками в game_frame
struct BoostSnap
{
    int type;
    float time;
};
xr_vector<BoostSnap> g_boosts;            // HUD: действующие бустеры
xr_vector<xr_string> g_pda_stats;         // ПДА: статистика (pda.get_stat 1..6)
xr_string g_pda_monster, g_pda_weapon;    // ПДА: лучший трофей, любимое оружие
// net991: достижения (achievements.ltx) - логика у старого окна рейтинга (CUIRankingWnd: функторы Lua, «получено»,
// повторяемые; обновляет его HUD - CUIMainIngameWnd), здесь - снимок для ПДА
struct AchievementSnap
{
    xr_string name, desc, hint, icon;
    bool done;
};
xr_vector<AchievementSnap> g_pda_achievements;
u32 g_pda_stats_next = 0;
// net984: карта уровня (снимок). net985: начальный снимок - со всеми полями: модель JS берёт набор полей по первому
// снимку, а поля, пришедшие позже, RmlUi не знает («DirtyVariable: variable name not found», «{{level_name}}» в окне)
std::string g_map_cache = "{\"present\":false,\"level\":\"\",\"level_name\":\"\",\"texture\":\"\",\"bx1\":-1,\"by1\":-1,"
                          "\"bx2\":1,\"by2\":1,\"actor_x\":0,\"actor_z\":0,\"actor_heading\":0,\"spots\":[]}";
u32 g_map_next = 0;

// net988: прицел и подпись цели (пишет CHUDTarget::Render в кадре HUD, читает модель hud)
struct TargetLine
{
    xr_string text;
    u32 color;
};
struct TargetState
{
    bool weapon_cross{};
    float gap{}, length{}, range{};
    u32 color{0x80ffffff};
    bool show_dist{};
    xr_vector<TargetLine> lines;
};
TargetState g_target, g_target_next;
Lock g_target_lock;

xr_string css_color(u32 c) // ARGB движка -> rgba() RmlUi
{
    char buf[48];
    std::snprintf(buf, sizeof(buf), "rgba(%u,%u,%u,%u)", (c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff, (c >> 24) & 0xff);
    return buf;
}

CActor* actor()
{
    // net974: не Actor() - тот проверяет g_actor (VERIFY), а при загрузке сохранения уровень уже есть, актёра ещё нет
    return g_pGameLevel ? g_actor : nullptr;
}

void actor_numbers(Json& j, CActor* a)
{
    j.num("money", a ? a->get_money() : 0);
    j.num("weight", a ? a->inventory().TotalWeight() : 0.f);
    j.num("max_weight", a ? a->MaxCarryWeight() : 0.f);
}

// ------------------------------------------------------------------ actor
Json g_actor_json; // net975: не g_actor - так зовут глобальный указатель на актёра
pcstr build_actor()
{
    CActor* a = actor();
    Json& j = g_actor_json;
    j.clear();
    j.open('{');
    j.boolean("present", a != nullptr);
    j.str("name", a ? a->Name() : "");
    const CActorCondition* c = a ? &a->conditions() : nullptr;
    j.num("health", c ? c->GetHealth() : 0.f);
    j.num("power", c ? c->GetPower() : 0.f);
    j.num("radiation", c ? c->GetRadiation() : 0.f);
    j.num("bleeding", c ? c->BleedingSpeed() : 0.f);
    j.num("satiety", c ? const_cast<CActorCondition*>(c)->GetSatiety() : 0.f);
    j.num("psy", c ? c->GetPsyHealth() : 0.f);
    actor_numbers(j, a);
    j.num("active_slot", a ? a->inventory().GetActiveSlot() : 0);
    j.close('}');
    return j.c_str();
}

// ------------------------------------------------------------------ inventory
pcstr place_name(u16 place)
{
    switch (place)
    {
    case eItemPlaceSlot: return "slot";
    case eItemPlaceBelt: return "belt";
    case eItemPlaceRuck: return "ruck";
    default: return "other";
    }
}

Json g_inventory;
pcstr build_inventory()
{
    CActor* a = actor();
    Json& j = g_inventory;
    j.clear();
    j.open('{');
    j.boolean("present", a != nullptr);
    actor_numbers(j, a);
    j.num("belt_size", a ? a->inventory().BeltWidth() : 0); // net979
    j.key("items");
    j.open('[');
    if (a)
    {
        xr_vector<PIItem> items(a->inventory().m_all.begin(), a->inventory().m_all.end());
        // порядок - устойчивый: место, слот, имя секции, id
        std::sort(items.begin(), items.end(), [](PIItem l, PIItem r) {
            if (l->CurrPlace() != r->CurrPlace())
                return l->CurrPlace() < r->CurrPlace();
            if (l->CurrSlot() != r->CurrSlot())
                return l->CurrSlot() < r->CurrSlot();
            const int c = xr_strcmp(l->object().cNameSect().c_str(), r->object().cNameSect().c_str());
            return c != 0 ? c < 0 : l->object_id() < r->object_id();
        });
        for (PIItem it : items)
        {
            if (!it || it->object().getDestroy())
                continue;
            j.item();
            j.open('{');
            j.num("id", it->object_id());
            j.str("section", it->object().cNameSect().c_str(), false);
            j.str("name", it->NameShort());
            const Irect g = it->GetInvGridRect();
            char rect[64];
            std::snprintf(rect, sizeof(rect), "%d %d %d %d", int(g.x1 * ICON_CELL), int(g.y1 * ICON_CELL), int(g.x2 * ICON_CELL), int(g.y2 * ICON_CELL));
            j.str("icon", rect, false);
            j.num("icon_w", g.x2);
            j.num("icon_h", g.y2);
            j.num("weight", it->Weight());
            j.num("cost", it->Cost());
            j.num("condition", it->GetConditionToShow());
            j.str("place", place_name(it->CurrPlace()), false);
            j.num("slot", it->CurrSlot());
            j.num("base_slot", it->BaseSlot());
            CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(it);
            j.num("count", ammo ? ammo->m_boxCurr : 1);
            j.boolean("usable", smart_cast<CEatableItem*>(it) != nullptr && it->Useful());
            // net979 (U5.6): окно инвентаря - описание, вид, куда можно положить
            j.str("desc", plain_text(StringTable().translate(it->ItemDescription()).c_str()).c_str());
            pcstr kind = it->cast_weapon() ? "weapon"
                : smart_cast<CCustomOutfit*>(it) ? "outfit"
                : smart_cast<CHelmet*>(it) ? "helmet"
                : smart_cast<CArtefact*>(it) ? "artefact"
                : ammo ? "ammo"
                : smart_cast<CEatableItem*>(it) ? "eatable"
                : "misc";
            j.str("kind", kind, false);
            j.boolean("can_slot", it->BaseSlot() != NO_ACTIVE_SLOT && a->inventory().CanPutInSlot(it, it->BaseSlot()));
            j.boolean("can_belt", it->CurrPlace() != eItemPlaceBelt && a->inventory().CanPutInBelt(it));
            // net1262: навесное (как CUIActorMenu): attach_to - оружие в слоте, на которое ставится; у оружия - что снять
            int attach_to = -1;
            for (const u16 s : {INV_SLOT_3, INV_SLOT_2})
            {
                PIItem w = a->inventory().ItemFromSlot(s);
                if (w && w != it && w->CanAttach(it))
                {
                    attach_to = w->object_id();
                    break;
                }
            }
            j.num("attach_to", attach_to);
            CWeapon* wpn = smart_cast<CWeapon*>(it);
            j.boolean("det_scope", wpn && wpn->ScopeAttachable() && wpn->IsScopeAttached());
            j.boolean("det_silencer", wpn && wpn->SilencerAttachable() && wpn->IsSilencerAttached());
            j.boolean("det_gl", wpn && wpn->GrenadeLauncherAttachable() && wpn->IsGrenadeLauncherAttached());
            j.close('}');
        }
    }
    j.close(']');
    j.close('}');
    return j.c_str();
}

// ------------------------------------------------------------------ inventory.*: события сервера, как CUIActorMenu
PIItem held_item(CActor* a, int id)
{
    if (!a || id < 0)
        return nullptr;
    PIItem it = smart_cast<CInventoryItem*>(Level().Objects.net_Find(u16(id)));
    if (!it || it->parent_id() != a->ID())
        return nullptr;
    return it;
}

void send_item_event(u16 type, u16 dest, u16 item, int extra = -1)
{
    NET_Packet P;
    CGameObject::u_EventGen(P, type, dest);
    P.w_u16(item);
    if (extra >= 0)
        P.w_u16(u16(extra));
    CGameObject::u_EventSend(P);
}

bool inventory_action(pcstr action, pcstr args)
{
    if (!xr_strcmp(action, "close")) // net979: окно - в кадре игры
    {
        g_deferred.emplace_back("inventory.close", "");
        return true;
    }
    CActor* a = actor();
    if (!a)
        return false;
    int id = -1, slot = -1;
    json_int(args, "id", id);
    json_int(args, "slot", slot);
    if (!xr_strcmp(action, "activate"))
    {
        if (slot < 0)
            return false;
        NET_Packet P;
        CGameObject::u_EventGen(P, GEG_PLAYER_ACTIVATE_SLOT, a->ID());
        P.w_u16(u16(slot));
        CGameObject::u_EventSend(P);
        return true;
    }
    PIItem it = held_item(a, id);
    if (!it)
    {
        Msg("~ [ui] inventory.%s: item #%d is not in the actor's inventory", action, id);
        return false;
    }
    if (!xr_strcmp(action, "use"))
    {
        if (!smart_cast<CEatableItem*>(it) || !it->Useful())
            return false;
        send_item_event(GEG_PLAYER_ITEM_EAT, a->ID(), it->object_id());
        return true;
    }
    if (!xr_strcmp(action, "drop"))
    {
        if (!IsGameTypeSingle())
            it->DenyTrade();
        NET_Packet P;
        it->object().u_EventGen(P, GE_OWNERSHIP_REJECT, it->parent_id());
        P.w_u16(it->object_id());
        it->object().u_EventSend(P);
        return true;
    }
    if (!xr_strcmp(action, "slot"))
    {
        const u16 s = slot >= 0 ? u16(slot) : it->BaseSlot();
        if (s == NO_ACTIVE_SLOT || !a->inventory().CanPutInSlot(it, s))
            return false;
        send_item_event(GEG_PLAYER_ITEM2SLOT, a->ID(), it->object_id(), s);
        return true;
    }
    if (!xr_strcmp(action, "belt"))
    {
        if (!a->inventory().CanPutInBelt(it))
            return false;
        send_item_event(GEG_PLAYER_ITEM2BELT, a->ID(), it->object_id());
        return true;
    }
    if (!xr_strcmp(action, "ruck"))
    {
        if (!a->inventory().CanPutInRuck(it))
            return false;
        send_item_event(GEG_PLAYER_ITEM2RUCK, a->ID(), it->object_id());
        return true;
    }
    if (!xr_strcmp(action, "attach")) // net1262: навесное на оружие (как CUIActorMenu::AttachAddon)
    {
        int target = -1;
        json_int(args, "target", target);
        PIItem w = held_item(a, target);
        if (!w || !w->CanAttach(it))
            return false;
        if (OnClient())
        {
            NET_Packet P;
            CGameObject::u_EventGen(P, GE_ADDON_ATTACH, w->object().ID());
            P.w_u16(it->object().ID());
            CGameObject::u_EventSend(P);
        }
        w->Attach(it, true);
        return true;
    }
    if (!xr_strcmp(action, "detach")) // net1262: снять навесное (как CUIActorMenu::DetachAddon); addon: scope/silencer/gl
    {
        CWeapon* wpn = smart_cast<CWeapon*>(it);
        if (!wpn)
            return false;
        int kind = -1; // 0 - прицел, 1 - глушитель, 2 - подствольник
        json_int(args, "addon", kind);
        shared_str name = kind == 0 && wpn->IsScopeAttached() ? wpn->GetScopeName()
            : kind == 1 && wpn->IsSilencerAttached() ? wpn->GetSilencerName()
            : kind == 2 && wpn->IsGrenadeLauncherAttached() ? wpn->GetGrenadeLauncherName() : shared_str();
        if (!name.size() || !it->CanDetach(name.c_str()))
            return false;
        if (OnClient())
        {
            NET_Packet P;
            CGameObject::u_EventGen(P, GE_ADDON_DETACH, it->object().ID());
            P.w_stringZ(name.c_str());
            CGameObject::u_EventSend(P);
            return true;
        }
        it->Detach(name.c_str(), true);
        return true;
    }
    Msg("~ [ui] inventory: unknown action '%s'", action);
    return false;
}

// ------------------------------------------------------------------ menu (net971)
Json g_menu;
pcstr build_menu()
{
    Json& j = g_menu;
    j.clear();
    j.open('{');
    const bool level = g_pGameLevel != nullptr;
    const bool alife = level && ai().get_alife() != nullptr;
    CActor* a = actor();
    j.boolean("level", level);
    j.boolean("alife", alife);
    j.boolean("single", IsGameTypeSingle());
    j.boolean("can_save", alife && a && a->g_Alive());
    j.close('}');
    return j.c_str();
}

// ------------------------------------------------------------------ msgbox (net973, U5.1)
// Показанные окна сообщений (CUIMessageBoxEx), верхнее - последнее. Новый интерфейс рисует верхнее, нажатие кнопки
// уходит в старое окно (CUIMessageBox::PressButton) - те же сообщения и обратные вызовы, что от мыши.
struct ShownBox
{
    u32 id;
    const void* owner;   // окно-владелец (CUIMessageBoxEx, CChangeLevelWnd - net989)
    CUIMessageBox* mb;   // его окно сообщения: текст, кнопки, поля
};
xr_vector<ShownBox> g_boxes;
u32 g_box_seq = 0;
constexpr pcstr MSGBOX_DOC = "dialogs/message_box.rml";

pcstr style_name(CUIMessageBox::E_MESSAGEBOX_STYLE s)
{
    switch (s)
    {
    case CUIMessageBox::MESSAGEBOX_OK: return "ok";
    case CUIMessageBox::MESSAGEBOX_INFO: return "info";
    case CUIMessageBox::MESSAGEBOX_YES_NO: return "yes_no";
    case CUIMessageBox::MESSAGEBOX_YES_NO_CANCEL: return "yes_no_cancel";
    case CUIMessageBox::MESSAGEBOX_DIRECT_IP: return "direct_ip";
    case CUIMessageBox::MESSAGEBOX_PASSWORD: return "password";
    case CUIMessageBox::MESSAGEBOX_RA_LOGIN: return "ra_login";
    case CUIMessageBox::MESSAGEBOX_QUIT_WINDOWS: return "quit_windows";
    case CUIMessageBox::MESSAGEBOX_QUIT_GAME: return "quit_game";
    case CUIMessageBox::MESSAGEBOX_YES_NO_COPY: return "yes_no_copy";
    }
    return "ok";
}

Json g_msgbox;
pcstr build_msgbox()
{
    Json& j = g_msgbox;
    j.clear();
    j.open('{');
    CUIMessageBox* b = g_boxes.empty() ? nullptr : g_boxes.back().mb;
    j.boolean("present", b != nullptr);
    j.num("id", b ? g_boxes.back().id : 0);
    j.num("count", double(g_boxes.size()));
    j.str("style", b ? style_name(b->GetBoxStyle()) : "", false);
    j.str("text", b ? plain_text(b->GetText()).c_str() : "");
    j.key("buttons");
    j.open('[');
    for (int i = 0; b && i < CUIMessageBox::BUTTON_COUNT; ++i)
    {
        pcstr t = b->ButtonText(i);
        if (!t)
            continue;
        j.item();
        j.open('{');
        j.num("id", i);
        j.str("label", plain_text(t).c_str());
        j.close('}');
    }
    j.close(']');
    j.key("fields");
    j.open('[');
    for (int i = 0; b && i < CUIMessageBox::FIELD_COUNT; ++i)
    {
        pcstr v = b->FieldText(i);
        if (!v)
            continue;
        j.item();
        j.open('{');
        j.num("id", i);
        j.str("caption", plain_text(b->FieldCaption(i)).c_str());
        j.str("value", v);
        j.boolean("password", i == CUIMessageBox::FIELD_PASSWORD || i == CUIMessageBox::FIELD_USER_PASSWORD);
        j.close('}');
    }
    j.close(']');
    j.close('}');
    return j.c_str();
}

// строка "ключ" из плоского JSON (с разбором \" и \\), UTF-8 -> текст игры
bool json_text(pcstr json, pcstr key, xr_string& out)
{
    char pat[64];
    std::snprintf(pat, sizeof(pat), "\"%s\"", key);
    pcstr p = json ? std::strstr(json, pat) : nullptr;
    if (!p || !(p = std::strchr(p + std::strlen(pat), ':')) || !(p = std::strchr(p, '"')))
        return false;
    std::string u;
    for (++p; *p && *p != '"'; ++p)
    {
        if (*p == '\\' && p[1])
        {
            ++p;
            u += *p == 'n' ? '\n' : *p == 't' ? '\t' : *p;
        }
        else
            u += *p;
    }
    static const std::locale locale("");
    out = StringFromUTF8(u.c_str(), locale);
    return true;
}

bool msgbox_action(pcstr action, pcstr args)
{
    int id = -1, button = -1;
    json_int(args, "id", id);
    json_int(args, "button", button);
    if (xr_strcmp(action, "press") || g_boxes.empty() || u32(id) != g_boxes.back().id)
        return false; // окно уже закрыто или сменилось - старый клик не применяем
    CUIMessageBox* b = g_boxes.back().mb;
    if (!b->ButtonText(button))
        return false;
    for (int i = 0; i < CUIMessageBox::FIELD_COUNT; ++i)
    {
        char key[8];
        std::snprintf(key, sizeof(key), "f%d", i);
        xr_string v;
        if (b->FieldText(i) && json_text(args, key, v))
            b->SetFieldText(i, v.c_str());
    }
    b->PressButton(button); // окно может закрыться и удалиться здесь же - после вызова его не трогаем
    xray::ui::TouchGameModel("msgbox");
    return true;
}

// ------------------------------------------------------------------ hud (net975, U5.3)
constexpr pcstr HUD_DOC = "hud/hud.rml";

// значок по имени текстуры интерфейса (описания ui\textures_descr): файл и прямоугольник для <img src rect>
void ui_texture(Json& j, pcstr key_src, pcstr key_rect, pcstr name)
{
    xr_string src;
    char rect[64] = "";
    if (name && *name)
    {
        TEX_INFO info;
        if (CUITextureMaster::FindItem(name, info))
        {
            src = info.get_file_name();
            const Frect& r = info.get_rect();
            std::snprintf(rect, sizeof(rect), "%d %d %d %d", iFloor(r.x1), iFloor(r.y1), iFloor(r.width()), iFloor(r.height()));
        }
        else
            src = name;
        for (char& c : src)
            if (c == '\\')
                c = '/';
        src = "/textures/" + src + ".dds";
    }
    j.str(key_src, src.c_str(), false);
    j.str(key_rect, rect, false);
}

// ------------------------------------------------------------------ statics (net989, U7.1)
// Зеркало старых окон HUD: надписи и картинки (custom statics из ui_custom_msgs.xml и скриптов - «Игра сохранена»,
// «Оружие заклинило», задания, субтитры, таймеры, затемнение, эффекты контролёра), сетка прицела и рамки целей бинокля.
// Окна остаются как есть (скрипты меняют текст, цвет, анимацию - CUIStatic::Update), новый HUD рисует их снимок:
// прямоугольник в координатах старого интерфейса (1024x768), текстура (файл + прямоугольник) с цветом, текст с цветом,
// высотой шрифта и выравниванием. Снимок - в кадре игры (окна меняют скрипты), каждый кадр.
Lock g_statics_lock;
std::string g_statics_json = "{\"items\":[]}";
Json g_statics_build;
std::string g_statics_ui; // копия для кадра интерфейса

void mirror_window(Json& j, CUIWindow* w, int depth)
{
    if (!w || !w->IsShown() || depth > 8)
        return;
    if (CUIStatic* st = dynamic_cast<CUIStatic*>(w))
    {
        Frect r;
        st->GetAbsoluteRect(r);
        const bool tex = st->TextureEnabled() && st->m_texture_name.size();
        pcstr text = st->GetText();
        const bool has_text = text && *text;
        if (tex || has_text)
        {
            j.item();
            j.open('{');
            Frect tr = st->GetTextureRect();
            if (tex && !st->GetStretchTexture() && tr.width() > 0 && tr.height() > 0)
            {
                r.x2 = r.x1 + tr.width(); // без растяжения текстура - своего размера (как CUIStatic::DrawTexture)
                r.y2 = r.y1 + tr.height();
            }
            j.num("x", r.x1);
            j.num("y", r.y1);
            j.num("w", r.width());
            j.num("h", r.height());
            ui_texture(j, "src", "rect", tex ? st->m_texture_name.c_str() : nullptr);
            if (tex && tr.width() > 0 && tr.height() > 0)
            {
                char rect[64];
                std::snprintf(rect, sizeof(rect), "%d %d %d %d", iFloor(tr.x1), iFloor(tr.y1), iFloor(tr.width()), iFloor(tr.height()));
                j.str("trect", rect, false);
            }
            else
                j.str("trect", "", false);
            j.str("tcolor", css_color(st->GetTextureColor()).c_str(), false);
            j.num("rot", st->Heading() ? st->GetHeading() : 0.f);
            j.str("text", has_text ? plain_text(text).c_str() : "");
            CUILines* l = st->TextItemControl();
            j.str("color", css_color(l->GetTextColor()).c_str(), false);
            CGameFont* font = l->GetFont();
            j.num("fs", font ? font->GetHeight() : 16.f);
            const ETextAlignment al = l->GetTextAlignment();
            j.str("align", al == CGameFont::alCenter ? "c" : al == CGameFont::alRight ? "r" : "l", false);
            const EVTextAlignment va = l->GetVTextAlignment();
            j.str("valign", va == valCenter ? "c" : va == valBottom ? "b" : "t", false);
            j.num("tx", l->m_TextOffset.x);
            j.num("ty", l->m_TextOffset.y);
            j.close('}');
        }
    }
    for (CUIWindow* c : w->GetChildWndList())
        mirror_window(j, c, depth + 1);
}

void statics_snapshot()
{
    Json& j = g_statics_build;
    j.clear();
    j.open('{');
    j.key("items");
    j.open('[');
    CUIGameCustom* ui = CurrentGameUI();
    if (ui && hud_enabled())
    {
        for (StaticDrawableWrapper* sw : ui->GetCustomStatics())
            if (sw && sw->IsActual())
                mirror_window(j, sw->wnd(), 0);
        // предмет в руках: то же условие, что у старого CUIGameCustom::Render
        CActor* a = actor();
        if (a && a->HUDview() && a->g_Alive() && psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        {
            xr_vector<CUIWindow*> wins;
            CInventory& inv = a->inventory();
            for (u16 slot = inv.FirstSlot(); slot <= inv.LastSlot(); slot++)
                if (CInventoryItem* item = inv.ItemFromSlot(slot); item && item->render_item_ui_query())
                    item->rml_item_ui(wins);
            for (CUIWindow* w : wins)
                mirror_window(j, w, 0);
        }
    }
    j.close(']');
    j.close('}');
    ScopeLock lock(&g_statics_lock);
    if (g_statics_json != j.c_str())
    {
        g_statics_json = j.c_str();
        xray::ui::TouchGameModel("statics");
    }
}

pcstr build_statics()
{
    ScopeLock lock(&g_statics_lock);
    g_statics_ui = g_statics_json;
    return g_statics_ui.c_str();
}

// значок предмета: прямоугольник в ui_icon_equipment по секции
void item_icon(Json& j, pcstr key, pcstr section)
{
    char rect[64] = "";
    if (section && *section && pSettings->section_exist(section) && pSettings->line_exist(section, "inv_grid_x"))
        std::snprintf(rect, sizeof(rect), "%d %d %d %d",
            int(pSettings->r_float(section, "inv_grid_x") * ICON_CELL), int(pSettings->r_float(section, "inv_grid_y") * ICON_CELL),
            int(pSettings->r_float(section, "inv_grid_width") * ICON_CELL), int(pSettings->r_float(section, "inv_grid_height") * ICON_CELL));
    j.str(key, rect, false);
}

struct HudNews
{
    u32 id;
    u32 until; // Device.dwTimeGlobal
    u32 show_ms;
    shared_str caption, text, texture;
};
std::deque<HudNews> g_news;
u32 g_news_seq = 0;
constexpr size_t HUD_NEWS_MAX = 5;

bool hud_visible(CActor* a)
{
    if (!a || !a->g_Alive() || !g_pGameLevel)
        return false;
    if (MainMenu() && MainMenu()->IsActive())
        return false;
    CUIGameCustom* ui = CurrentGameUI();
    if (!ui || !ui->GameIndicatorsShown() || !psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
        return false;
    return Level().CurrentEntity() == a;
}

Json g_hud;
// набор полей - всегда полный (без актёра, без оружия - пустые значения): модель JS берёт поля по первому снимку
pcstr build_hud()
{
    CActor* a = actor();
    Json& j = g_hud;
    j.clear();
    j.open('{');
    j.boolean("present", a != nullptr);
    j.boolean("visible", hud_visible(a));
    CActorCondition* c = a ? &a->conditions() : nullptr;
    j.num("health", c ? c->GetHealth() : 0.f);
    j.num("power", c ? c->GetPower() : 0.f);
    j.num("radiation", c ? c->GetRadiation() : 0.f);
    j.num("bleeding", c ? c->BleedingSpeed() : 0.f);
    j.num("satiety", c ? c->GetSatiety() : 1.f);
    j.num("psy", c ? c->GetPsyHealth() : 1.f);
    j.boolean("cant_sprint", c && c->IsCantSprint());
    CCustomOutfit* outfit = a ? a->GetOutfit() : nullptr;
    j.num("armor", outfit ? outfit->GetCondition() : -1.f);
    PIItem helmet = a ? a->inventory().ItemFromSlot(HELMET_SLOT) : nullptr;
    j.num("helmet", helmet ? helmet->GetCondition() : -1.f);
    j.num("weight", a ? a->inventory().TotalWeight() : 0.f);
    j.num("max_weight", a ? a->MaxCarryWeight() : 0.f);

    // оружие в руках. net976: не через GetBriefInfo - тот отдаёт данные раз на изменение инвентаря (кэш
    // m_BriefInfo_CalcFrame), а зовёт его и старая панель: кто первый, тот и получил - у нас пусто. Патроны
    // считаем сами (без кэша), режим огня GetBriefInfo пишет до проверки кэша.
    j.key("weapon");
    j.open('{');
    PIItem active = a ? a->inventory().ActiveItem() : nullptr;
    CWeapon* weapon = active ? active->cast_weapon() : nullptr;
    II_BriefInfo info;
    const bool brief = active && active->GetBriefInfo(info);
    const bool has = weapon || brief || (active && info.cur_ammo.size());
    j.boolean("present", has);
    j.str("name", has ? active->NameShort() : "");
    xr_string cur, total, ammo_name, ammo_sect;
    if (weapon)
    {
        cur = std::to_string(weapon->GetAmmoElapsed()).c_str();
        if (weapon->unlimited_ammo() || weapon->m_mag->ammo_types.empty())
            total = "--";
        else
        {
            int n = 0;
            for (const shared_str& t : weapon->m_mag->ammo_types)
                n += weapon->GetAmmoCount_forType(t);
            total = std::to_string(n).c_str();
        }
        if (weapon->m_ammoType < weapon->m_mag->ammo_types.size())
        {
            ammo_sect = weapon->m_mag->ammo_types[weapon->m_ammoType].c_str();
            if (pSettings->line_exist(ammo_sect.c_str(), "inv_name_short"))
                ammo_name = StringTable().translate(pSettings->r_string(ammo_sect.c_str(), "inv_name_short")).c_str();
        }
    }
    else if (has)
    {
        cur = info.cur_ammo.c_str() ? info.cur_ammo.c_str() : "";
        total = info.total_ammo.c_str() ? info.total_ammo.c_str() : "";
        ammo_sect = info.icon.c_str() ? info.icon.c_str() : "";
    }
    j.str("cur", cur.c_str(), false);
    j.str("total", total.c_str(), false);
    j.str("ammo_name", ammo_name.c_str());
    j.str("fire_mode", has && info.fire_mode.size() ? info.fire_mode.c_str() : "", false);
    j.str("grenade", has && info.grenade.size() ? info.grenade.c_str() : "", false);
    item_icon(j, "ammo_icon", ammo_sect.c_str());
    j.num("condition", has ? active->GetConditionToShow() : 1.f);
    j.close('}');

    // быстрые слоты: клавиша, секция, сколько есть, значок
    j.key("quick");
    j.open('[');
    for (int i = 0; i < 4; ++i)
    {
        j.item();
        j.open('{');
        string32 id;
        xr_sprintf(id, "quick_use_str_%d", i + 1);
        string16 key;
        xr_strcpy(key, StringTable().translate(id).c_str());
        key[3] = 0;
        if (key[2] == ',')
            key[2] = 0;
        j.str("key", key);
        pcstr sect = g_quick_use_slots[i];
        const bool set = a && sect && *sect;
        j.str("section", set ? sect : "", false);
        j.num("count", set ? a->inventory().dwfGetSameItemCount(sect, true) : 0);
        item_icon(j, "icon", set ? sect : nullptr);
        j.close('}');
    }
    j.close(']');

    // net988: шум (как у старого значка движения), артефакты на поясе
    j.num("noise", a ? std::min(1.f, std::max(0.f, a->m_snd_noise)) : 0.f);
    j.key("belt");
    j.open('[');
    if (a)
        for (PIItem it : a->inventory().m_belt)
        {
            if (!it)
                continue;
            j.item();
            j.open('{');
            const Irect g = it->GetInvGridRect();
            char rect[64];
            std::snprintf(rect, sizeof(rect), "%d %d %d %d", int(g.x1 * ICON_CELL), int(g.y1 * ICON_CELL), int(g.x2 * ICON_CELL), int(g.y2 * ICON_CELL));
            j.str("icon", rect, false);
            j.close('}');
        }
    j.close(']');
    // net988: прицел и подпись цели (снимок прошлого кадра HUD)
    {
        ScopeLock lock(&g_target_lock);
        j.key("target");
        j.open('{');
        j.boolean("cross", g_target.weapon_cross);
        j.num("gap", g_target.gap);
        j.num("len", g_target.length);
        j.str("color", css_color(g_target.color).c_str(), false);
        j.num("dist", g_target.range);
        j.boolean("show_dist", g_target.show_dist);
        j.key("lines");
        j.open('[');
        for (const TargetLine& l : g_target.lines)
        {
            j.item();
            j.open('{');
            j.str("text", l.text.c_str());
            j.str("color", css_color(l.color).c_str(), false);
            j.close('}');
        }
        j.close(']');
        j.close('}');
    }

    // net983: бустеры (снимок кадра игры)
    j.key("boosters");
    j.open('[');
    for (const BoostSnap& b : g_boosts)
    {
        j.item();
        j.open('{');
        j.num("type", b.type);
        j.num("time", b.time);
        j.close('}');
    }
    j.close(']');

    // подсказка действия («Взять», «Говорить»...)
    pcstr hint = a ? a->GetDefaultActionForObject() : nullptr;
    j.str("hint", hint && *hint ? StringTable().translate(hint).c_str() : "");

    // сообщения ПДА (новости): последние, пока не истекло время показа
    const u32 now = Device.dwTimeGlobal;
    while (!g_news.empty() && g_news.front().until <= now)
        g_news.pop_front();
    j.key("news");
    j.open('[');
    for (const HudNews& n : g_news)
    {
        j.item();
        j.open('{');
        j.num("id", n.id);
        j.str("caption", n.caption.c_str());
        j.str("text", n.text.c_str());
        ui_texture(j, "icon", "icon_rect", n.texture.c_str());
        j.num("show_ms", n.show_ms);
        j.close('}');
    }
    j.close(']');
    j.close('}');
    return j.c_str();
}

// ------------------------------------------------------------------ pda (net977, U5.4)
constexpr pcstr PDA_DOC = "pda/pda.rml";
bool g_pda_shown = false;     // новый ПДА открыт (модель собирается только тогда)

xr_string game_time_text(ALife::_TIME_ID t)
{
    xr_string s = InventoryUtilities::GetDateAsString(t, InventoryUtilities::edpDateToDay).c_str();
    s += " ";
    s += InventoryUtilities::GetTimeAsString(t, InventoryUtilities::etpTimeToMinutes).c_str();
    return s;
}

pcstr state_name(ETaskState s)
{
    return s == eTaskStateCompleted ? "done" : s == eTaskStateFail ? "fail" : "progress";
}

xr_string tr(const shared_str& id) { return id.size() ? plain_text(StringTable().translate(id).c_str()) : xr_string(); }

Json g_pda;
pcstr build_pda()
{
    CActor* a = actor();
    Json& j = g_pda;
    j.clear();
    j.open('{');
    const bool on = g_pda_shown && a && g_pGameLevel;
    j.boolean("present", on);
    j.str("time", on ? game_time_text(Level().GetGameTime()).c_str() : "");

    // задания: идут первыми выполняемые, активное - первым, дальше новее
    j.key("tasks");
    j.open('[');
    if (on)
    {
        CGameTaskManager& tm = Level().GameTaskManager();
        const CGameTask* active = tm.ActiveTask();
        xr_vector<CGameTask*> list;
        for (SGameTaskKey& k : tm.GetGameTasks())
            if (k.game_task)
                list.push_back(k.game_task);
        std::sort(list.begin(), list.end(), [active](const CGameTask* l, const CGameTask* r) {
            const bool lp = l->GetTaskState() == eTaskStateInProgress, rp = r->GetTaskState() == eTaskStateInProgress;
            if (lp != rp)
                return lp;
            if ((l == active) != (r == active))
                return l == active;
            return l->m_ReceiveTime > r->m_ReceiveTime;
        });
        for (CGameTask* t : list)
        {
            j.item();
            j.open('{');
            j.str("id", t->m_ID.c_str(), false);
            j.str("title", tr(t->m_Title).c_str());
            j.str("text", tr(t->m_Description).c_str());
            j.str("state", state_name(t->GetTaskState()), false);
            j.num("type", t->GetTaskType());
            j.boolean("active", t == active);
            j.str("received", game_time_text(t->m_ReceiveTime).c_str());
            j.str("finished", t->m_FinishTime ? game_time_text(t->m_FinishTime).c_str() : "");
            j.str("hint", tr(t->m_map_hint).c_str());
            ui_texture(j, "icon", "icon_rect", t->m_icon_texture_name.c_str());
            j.key("steps");
            j.open('[');
            const TASK_OBJECTIVE_ID n = t->GetObjectivesCount();
            for (TASK_OBJECTIVE_ID i = 1; i < n; ++i) // 0 - само задание
            {
                const SGameTaskObjective& o = static_cast<const CGameTask*>(t)->Objective(i);
                j.item();
                j.open('{');
                j.str("title", tr(o.m_Title).c_str());
                j.str("state", state_name(o.GetTaskState()), false);
                j.close('}');
            }
            j.close(']');
            j.close('}');
        }
    }
    j.close(']');

    // журнал: сообщения ПДА, новые первыми (последние 150)
    j.key("news");
    j.open('[');
    if (on && a->game_news_registry)
    {
        const GAME_NEWS_VECTOR& v = a->game_news_registry->registry().objects();
        int shown = 0;
        for (auto it = v.rbegin(); it != v.rend() && shown < 150; ++it, ++shown)
        {
            j.item();
            j.open('{');
            j.num("n", double(v.size() - 1 - shown));
            j.str("caption", tr(it->news_caption).c_str());
            j.str("text", tr(it->news_text).c_str());
            j.str("time", game_time_text(it->receive_time).c_str());
            ui_texture(j, "icon", "icon_rect", it->texture_name.c_str());
            j.close('}');
        }
    }
    j.close(']');

    // персонаж
    j.key("actor");
    j.open('{');
    j.str("name", on ? a->Name() : "");
    if (on)
    {
        const CCharacterInfo& ci = a->CharacterInfo();
        j.str("community", tr(ci.Community().id()).c_str());
        j.str("rank", tr(InventoryUtilities::GetRankAsText(a->Rank())).c_str());
        j.str("reputation", tr(InventoryUtilities::GetReputationAsText(a->Reputation())).c_str());
        ui_texture(j, "icon", "icon_rect", ci.IconName().c_str());
        string128 buf;
        InventoryUtilities::GetTimePeriodAsString(buf, sizeof(buf), Level().GetStartGameTime(), Level().GetGameTime());
        j.str("in_zone", buf);
    }
    else
    {
        for (pcstr k : {"community", "rank", "reputation", "icon", "icon_rect", "in_zone"})
            j.str(k, "", false);
    }
    j.num("money", on ? a->get_money() : 0);
    // net983: статистика и трофеи (pda.script, снимок кадра игры)
    j.key("stats");
    j.open('[');
    for (const xr_string& s : g_pda_stats)
    {
        j.item();
        j.open('{');
        j.str("value", s.c_str());
        j.close('}');
    }
    j.close(']');
    ui_texture(j, "monster", "monster_rect", g_pda_monster.c_str());
    j.str("weapon", g_pda_weapon.c_str());
    j.close('}');
    // net991: достижения (полный набор полей - и до первого снимка: пустой массив)
    j.key("achievements");
    j.open('[');
    for (const AchievementSnap& a : g_pda_achievements)
    {
        j.item();
        j.open('{');
        j.str("name", a.name.c_str());
        j.str("desc", a.desc.c_str());
        j.str("hint", a.hint.c_str());
        ui_texture(j, "icon", "icon_rect", a.icon.c_str());
        j.boolean("done", a.done);
        j.close('}');
    }
    j.close(']');

    j.close('}');
    return j.c_str();
}

// ------------------------------------------------------------------ talk (net978, U5.5)
constexpr pcstr TALK_DOC = "talk/talk.rml";
CUITalkDialogWnd* g_talk = nullptr;

Json g_talk_json;
pcstr build_talk()
{
    Json& j = g_talk_json;
    j.clear();
    j.open('{');
    CUITalkDialogWnd* t = g_talk;
    j.boolean("present", t != nullptr);
    j.str("our_name", t ? t->m_rml_our_name.c_str() : "");
    j.str("others_name", t ? t->m_rml_others_name.c_str() : "");
    ui_texture(j, "our_icon", "our_icon_rect", t ? t->UICharacterInfoLeft.IconName().c_str() : nullptr);
    ui_texture(j, "others_icon", "others_icon_rect", t ? t->UICharacterInfoRight.IconName().c_str() : nullptr);
    j.boolean("osoznanie", t && t->m_rml_osoznanie);
    j.boolean("trade", t && t->m_rml_trade && !t->m_rml_osoznanie);
    j.boolean("mechanic", t && t->mechanic_mode);
    j.boolean("can_exit", !t || t->m_rml_exit);
    j.key("questions");
    j.open('[');
    if (t)
    {
        int n = 0;
        for (const auto& q : t->m_rml_questions)
        {
            j.item();
            j.open('{');
            j.str("value", q.value.c_str(), false);
            j.str("text", plain_text(q.text.c_str()).c_str());
            j.boolean("finalizer", q.finalizer);
            j.num("num", ++n <= 10 ? n % 10 : -1); // клавиша 1..9, 0
            j.close('}');
        }
    }
    j.close(']');
    j.key("answers");
    j.open('[');
    if (t)
    {
        const size_t size = t->m_rml_answers.size(), from = size > 100 ? size - 100 : 0;
        for (size_t i = from; i < size; ++i)
        {
            const auto& l = t->m_rml_answers[i];
            j.item();
            j.open('{');
            j.num("n", double(i));
            j.str("name", l.name.c_str());
            j.str("text", plain_text(l.text.c_str()).c_str());
            j.boolean("actor", l.actor);
            j.boolean("iconed", l.iconed);
            if (l.has_rect)
            {
                xr_string src = l.icon.c_str() ? l.icon.c_str() : "";
                TEX_INFO info;
                if (CUITextureMaster::FindItem(l.icon, info))
                    src = info.get_file_name();
                for (char& c : src)
                    if (c == '\\')
                        c = '/';
                char rect[64];
                std::snprintf(rect, sizeof(rect), "%d %d %d %d", iFloor(l.rect.x1), iFloor(l.rect.y1), iFloor(l.rect.width()), iFloor(l.rect.height()));
                j.str("icon", src.empty() ? "" : ("/textures/" + src + ".dds").c_str(), false);
                j.str("icon_rect", rect, false);
            }
            else
                ui_texture(j, "icon", "icon_rect", l.icon.c_str());
            j.close('}');
        }
    }
    j.close(']');
    j.close('}');
    return j.c_str();
}

bool talk_action(pcstr action, pcstr args)
{
    if (xr_strcmp(action, "say") && xr_strcmp(action, "trade") && xr_strcmp(action, "close"))
        return false;
    xr_string value;
    json_text(args, "value", value);
    g_deferred.emplace_back(xr_string("talk.") + action, value);
    return true;
}

// ------------------------------------------------------------------ trade (net980, U5.6 ч. 2)
// Торговля и обыск. Снимок списков собирается в кадре игры (game_frame) - списки старого окна меняет только поток
// игры; модель отдаёт готовую строку.
constexpr pcstr TRADE_DOC = "trade/trade.rml";
CUIActorMenu* g_trade = nullptr;
std::string g_trade_cache = "{\"present\":false}";
bool g_trade_first = true;

void trade_list(Json& j, pcstr key, CUIActorMenu* m, int list, bool actor_side)
{
    j.key(key);
    j.open('[');
    CUIDragDropListEx* l = m ? m->RmlList(list) : nullptr;
    const bool trade = m && m->GetMenuMode() == mmTrade;
    for (u32 i = 0; l && i < l->ItemsCount(); ++i)
    {
        CUICellItem* ci = l->GetItemIdx(i);
        PIItem it = ci ? static_cast<PIItem>(ci->m_pData) : nullptr;
        if (!it)
            continue;
        j.item();
        j.open('{');
        j.num("id", it->object_id());
        j.str("name", it->NameShort());
        const Irect g = it->GetInvGridRect();
        char rect[64];
        std::snprintf(rect, sizeof(rect), "%d %d %d %d", int(g.x1 * ICON_CELL), int(g.y1 * ICON_CELL), int(g.x2 * ICON_CELL), int(g.y2 * ICON_CELL));
        j.str("icon", rect, false);
        j.num("icon_w", g.x2);
        j.num("icon_h", g.y2);
        j.num("count", 1 + ci->ChildsCount());
        j.num("price", trade ? m->RmlPrice(it, actor_side) : it->Cost());
        j.num("weight", it->Weight());
        j.num("condition", it->GetConditionToShow());
        j.str("desc", plain_text(StringTable().translate(it->ItemDescription()).c_str()).c_str());
        // своё, что торговец не возьмёт (красным в старом окне)
        j.boolean("blocked", trade && actor_side && list == CUIActorMenu::rmlActorBag && !m->RmlCanSell(it));
        j.close('}');
    }
    j.close(']');
}

u32 list_price(CUIActorMenu* m, int list, bool partner_buying)
{
    u32 sum = 0;
    CUIDragDropListEx* l = m->RmlList(list);
    for (u32 i = 0; l && i < l->ItemsCount(); ++i)
    {
        CUICellItem* ci = l->GetItemIdx(i);
        sum += m->RmlPrice(static_cast<PIItem>(ci->m_pData), partner_buying);
        for (u32 k = 0; k < ci->ChildsCount(); ++k)
            sum += m->RmlPrice(static_cast<PIItem>(ci->Child(k)->m_pData), partner_buying);
    }
    return sum;
}

void trade_snapshot()
{
    CUIActorMenu* m = g_trade;
    Json j;
    j.open('{');
    j.boolean("present", m != nullptr);
    const bool trade = m && m->GetMenuMode() == mmTrade;
    j.str("mode", !m ? "" : trade ? "trade" : "search", false);
    CInventoryOwner* actor_owner = m ? m->RmlActorOwner() : nullptr;
    CInventoryOwner* partner = m ? m->GetPartner() : nullptr;
    j.str("actor_name", actor_owner ? actor_owner->Name() : "");
    j.str("partner_name", partner ? partner->Name() : m && m->GetInvBox() ? "Тайник" : "", partner != nullptr);
    j.num("actor_money", actor_owner ? actor_owner->get_money() : 0);
    j.num("partner_money", partner && trade ? partner->get_money() : 0);
    j.num("offer_price", trade ? list_price(m, CUIActorMenu::rmlActorOffer, true) : 0);
    j.num("want_price", trade ? list_price(m, CUIActorMenu::rmlPartnerOffer, false) : 0);
    j.num("actor_weight", actor_owner ? actor_owner->inventory().TotalWeight() : 0.f);
    j.num("actor_max_weight", actor_owner ? actor_owner->MaxCarryWeight() : 0.f);
    const bool fresh = m && m->m_rml_message.size() && Device.dwTimeGlobal - m->m_rml_message_time < 4000;
    j.str("message", fresh ? StringTable().translate(m->m_rml_message).c_str() : "");
    trade_list(j, "actor_bag", m, trade ? CUIActorMenu::rmlActorBag : CUIActorMenu::rmlActorLoot, true);
    trade_list(j, "actor_offer", m, trade ? CUIActorMenu::rmlActorOffer : -1, true);
    trade_list(j, "partner_offer", m, trade ? CUIActorMenu::rmlPartnerOffer : -1, false);
    trade_list(j, "partner_bag", m, trade ? CUIActorMenu::rmlPartnerBag : CUIActorMenu::rmlLoot, false);
    j.close('}');
    if (g_trade_first || g_trade_cache != j.c_str())
    {
        g_trade_cache = j.c_str();
        g_trade_first = false;
        xray::ui::TouchGameModel("trade");
    }
}

pcstr build_trade() { return g_trade_cache.c_str(); }

// ------------------------------------------------------------------ upgrade (net982, U5.7)
// Апгрейд у механика: снимок в кадре игры не чаще 2 раз в секунду (проверки ячеек - скрипты Lua) и сразу после действия.
constexpr pcstr UPGRADE_DOC = "upgrade/upgrade.rml";
std::string g_upgrade_cache = "{\"present\":false}";
u32 g_upgrade_next = 0;

pcstr upgrade_state_name(int r)
{
    using namespace inventory::upgrade;
    switch (r)
    {
    case result_ok: return "ok";
    case result_e_installed: return "installed";
    case result_e_parents: return "parents";
    case result_e_group: return "group";
    case result_e_precondition_money: return "money";
    case result_e_precondition_quest: return "quest";
    case result_e_cant_do: return "cant";
    default: return "unknown";
    }
}

void upgrade_snapshot(bool force)
{
    CUIActorMenu* m = g_trade;
    if (!m || m->GetMenuMode() != mmUpgrade)
        return;
    if (!force && Device.dwTimeGlobal < g_upgrade_next)
        return;
    g_upgrade_next = Device.dwTimeGlobal + 500;
    CUIInventoryUpgradeWnd* w = m->RmlUpgradeWnd();
    if (w)
        w->UpdateAllUpgrades(); // проверки ячеек (Lua) - здесь, в потоке игры
    PIItem sel = m->RmlUpgradeItem();
    CInventoryOwner* actor_owner = m->RmlActorOwner();
    CInventoryOwner* partner = m->GetPartner();
    Json j;
    j.open('{');
    j.boolean("present", true);
    j.str("actor_name", actor_owner ? actor_owner->Name() : "");
    j.str("partner_name", partner ? partner->Name() : "");
    j.num("actor_money", actor_owner ? actor_owner->get_money() : 0);
    const bool fresh = m->m_rml_message.size() && Device.dwTimeGlobal - m->m_rml_message_time < 4000;
    j.str("message", fresh ? StringTable().translate(m->m_rml_message).c_str() : "");
    // предметы: всё, что у актёра (рюкзак, слоты) - можно ли улучшать, решает механик (скрипт)
    j.key("items");
    j.open('[');
    if (actor_owner)
    {
        TIItemContainer all;
        actor_owner->inventory().AddAvailableItems(all, false);
        for (PIItem it : all)
        {
            if (!it || it->object().getDestroy())
                continue;
            const bool can = m->RmlCanUpgrade(it);
            const bool worn = it->GetCondition() < 0.99f;
            if (!can && !worn)
                continue;
            j.item();
            j.open('{');
            j.num("id", it->object_id());
            j.str("name", it->NameShort());
            const Irect g = it->GetInvGridRect();
            char rect[64];
            std::snprintf(rect, sizeof(rect), "%d %d %d %d", int(g.x1 * ICON_CELL), int(g.y1 * ICON_CELL), int(g.x2 * ICON_CELL), int(g.y2 * ICON_CELL));
            j.str("icon", rect, false);
            j.num("icon_w", g.x2);
            j.num("icon_h", g.y2);
            j.num("condition", it->GetConditionToShow());
            j.boolean("can_upgrade", can);
            j.close('}');
        }
    }
    j.close(']');
    // выбранный предмет и его схема
    j.key("cur");
    j.open('{');
    j.num("id", sel ? sel->object_id() : -1);
    j.str("name", sel ? sel->NameShort() : "");
    j.num("condition", sel ? sel->GetConditionToShow() : 1.f);
    j.boolean("can_repair", sel && sel->GetCondition() < 0.99f);
    j.str("desc", sel ? plain_text(StringTable().translate(sel->ItemDescription()).c_str()).c_str() : "");
    j.key("upgrades");
    j.open('[');
    const xr_vector<UIUpgrade*>* cells = w && sel ? w->RmlCells() : nullptr;
    for (size_t i = 0; cells && i < cells->size(); ++i)
    {
        UIUpgrade* c = (*cells)[i];
        inventory::upgrade::Upgrade* u = c ? c->get_upgrade() : nullptr;
        if (!u)
            continue;
        j.item();
        j.open('{');
        j.str("id", u->id_str(), false);
        j.str("name", plain_text(StringTable().translate(u->name()).c_str()).c_str());
        j.str("text", plain_text(StringTable().translate(u->description_text()).c_str()).c_str());
        ui_texture(j, "icon", "icon_rect", u->icon_name());
        const Ivector2& idx = c->get_scheme_index();
        j.num("col", idx.x);
        j.num("row", idx.y);
        j.str("state", upgrade_state_name(c->m_rml_result), false);
        j.str("prereq", plain_text(u->get_prerequisites()).c_str()); // цена и условия (скрипт)
        j.close('}');
    }
    j.close(']');
    j.close('}');
    j.close('}');
    if (g_upgrade_cache != j.c_str())
    {
        g_upgrade_cache = j.c_str();
        xray::ui::TouchGameModel("upgrade");
    }
}

pcstr build_upgrade() { return g_upgrade_cache.c_str(); }

bool upgrade_action(pcstr action, pcstr args)
{
    if (xr_strcmp(action, "select") && xr_strcmp(action, "install") && xr_strcmp(action, "repair") && xr_strcmp(action, "close"))
        return false;
    int id = -1;
    json_int(args, "id", id);
    xr_string up;
    json_text(args, "upgrade", up);
    g_deferred.emplace_back(xr_string("upgrade.") + action, std::to_string(id).c_str() + xr_string(" ") + up);
    return true;
}

bool trade_action(pcstr action, pcstr args)
{
    if (xr_strcmp(action, "move") && xr_strcmp(action, "perform") && xr_strcmp(action, "take_all") &&
        xr_strcmp(action, "store_all") && xr_strcmp(action, "close"))
        return false;
    int id = -1, to = -1;
    json_int(args, "id", id);
    json_int(args, "to", to);
    char arg[32];
    std::snprintf(arg, sizeof(arg), "%d %d", id, to);
    g_deferred.emplace_back(xr_string("trade.") + action, arg);
    return true;
}

// ------------------------------------------------------------------ saves (net981, U5.7)
// Список сохранений: строится по действию (saves.refresh), а не опросом 10 Гц; подробности (уровень, время игры,
// здоровье) - только выбранного (чтение и распаковка сохранения - не на каждый файл).
std::string g_saves_cache = "{\"list\":[],\"info\":{\"name\":\"\",\"level\":\"\",\"game_time\":\"\",\"health\":0,\"valid\":false}}";
xr_string g_saves_selected;

xr_string file_time_text(time_t t)
{
    char buf[64] = "";
    if (const std::tm* tm = std::localtime(&t))
        std::strftime(buf, sizeof(buf), "%d.%m.%Y %H:%M", tm);
    return buf;
}

void saves_rebuild()
{
    FS_FileSet files;
    FS.file_list(files, "$game_saves$", FS_ListFiles | FS_RootOnly, "*" SAVE_EXTENSION);
    xr_vector<const FS_File*> list;
    for (const FS_File& f : files)
        list.push_back(&f);
    std::sort(list.begin(), list.end(), [](const FS_File* l, const FS_File* r) { return l->time_write > r->time_write; });
    Json j;
    j.open('{');
    j.key("list");
    j.open('[');
    for (const FS_File* f : list)
    {
        xr_string name = f->name;
        if (name.size() > xr_strlen(SAVE_EXTENSION))
            name.erase(name.size() - xr_strlen(SAVE_EXTENSION));
        string_path shot;
        const bool has_shot = !!FS.exist(shot, "$game_saves$", name.c_str(), ".dds");
        j.item();
        j.open('{');
        j.str("name", name.c_str());
        j.str("time", file_time_text(f->time_write).c_str(), false);
        j.str("shot", has_shot ? ("/textures/" + name + ".dds").c_str() : "");
        j.close('}');
    }
    j.close(']');
    j.key("info");
    j.open('{');
    j.str("name", g_saves_selected.c_str());
    bool valid = false;
    xr_string level, game_time;
    float health = 0.f;
    if (!g_saves_selected.empty() && CSavedGameWrapper::saved_game_exist(g_saves_selected.c_str()))
    {
        valid = CSavedGameWrapper::valid_saved_game(g_saves_selected.c_str());
        if (valid)
        {
            CSavedGameWrapper sg(g_saves_selected.c_str());
            level = StringTable().translate(sg.level_name()).c_str();
            game_time = game_time_text(sg.game_time());
            health = sg.actor_health();
        }
    }
    j.str("level", level.c_str());
    j.str("game_time", game_time.c_str());
    j.num("health", health);
    j.boolean("valid", valid);
    j.close('}');
    j.close('}');
    g_saves_cache = j.c_str();
    xray::ui::TouchGameModel("saves");
}

pcstr build_saves() { return g_saves_cache.c_str(); }

void console_exec(pcstr cmd)
{
    if (Console && cmd)
        Console->Execute(cmd);
}

bool saves_action(pcstr action, pcstr args)
{
    xr_string name;
    json_text(args, "name", name);
    // имя файла - без путей и запрещённых знаков
    for (char& c : name)
        if (strchr("\\/:*?\"<>|", c))
            c = '_';
    if (!xr_strcmp(action, "refresh"))
        saves_rebuild();
    else if (!xr_strcmp(action, "select"))
    {
        g_saves_selected = name;
        saves_rebuild();
    }
    else if (!xr_strcmp(action, "load"))
    {
        if (name.empty() || !CSavedGameWrapper::valid_saved_game(name.c_str()))
            return false;
        string_path cmd;
        if (!ai().get_alife())
        {
            console_exec("disconnect");
            xr_sprintf(cmd, "start server(%s/single/alife/load) client(localhost)", name.c_str());
        }
        else
            xr_sprintf(cmd, "load %s", name.c_str());
        console_exec(cmd);
        console_exec("main_menu off");
    }
    else if (!xr_strcmp(action, "save"))
    {
        if (name.empty() || !ai().get_alife())
            return false;
        string_path cmd;
        xr_sprintf(cmd, "save %s", name.c_str());
        console_exec(cmd);
    }
    else if (!xr_strcmp(action, "delete"))
    {
        if (name.empty())
            return false;
        string_path file;
        if (FS.exist(file, "$game_saves$", name.c_str(), SAVE_EXTENSION))
            FS.file_delete(file);
        if (FS.exist(file, "$game_saves$", name.c_str(), ".dds"))
            FS.file_delete(file);
        if (g_saves_selected == name)
            g_saves_selected.clear();
        saves_rebuild();
    }
    else
        return false;
    return true;
}

// ------------------------------------------------------------------ lua (net988, U6.3)
// Мост окон Lua: документ зовёт функцию модуля rml_* (rml_bridge.script и такие же у модов) - в кадре игры.
bool lua_action(pcstr action, pcstr args)
{
    if (xr_strcmp(action, "call"))
        return false;
    xr_string fn, arg;
    json_text(args, "fn", fn);
    json_text(args, "arg", arg);
    // только функции модулей rml_*: документ не должен звать что угодно из скриптов игры
    if (fn.rfind("rml_", 0) != 0 || fn.find('.') == xr_string::npos)
    {
        Msg("! [ui] lua.call: '%s' - only rml_* script modules are callable from documents", fn.c_str());
        return false;
    }
    g_deferred.emplace_back("lua.call", fn + "\n" + arg);
    return true;
}

// Сон: часы игры и то, что не даёт уснуть (как sleep_dialog:TestAndShow)
Json g_sleep_json;
pcstr build_sleep()
{
    CActor* a = actor();
    Json& j = g_sleep_json;
    j.clear();
    j.open('{');
    u32 y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, ms = 0;
    if (g_pGameLevel)
        split_time(Level().GetGameTime(), y, mo, d, h, mi, s, ms);
    j.num("hour", h);
    j.num("minute", mi);
    j.boolean("bleeding", a && a->conditions().BleedingSpeed() > 0.f);
    j.boolean("radiation", a && a->conditions().GetRadiation() > 0.f);
    j.close('}');
    return j.c_str();
}

bool pda_action(pcstr action, pcstr args)
{
    if (xr_strcmp(action, "close") && xr_strcmp(action, "set_active")) // net991: "map" (старый ПДА) снят
        return false;
    xr_string id;
    json_text(args, "id", id);
    g_deferred.emplace_back(xr_string("pda.") + action, id);
    return true;
}

void msgbox_sync_document()
{
    const bool open = xray::ui::IsDocumentOpen(MSGBOX_DOC);
    if (!g_boxes.empty() != open)
        xray::ui::ToggleDocument(MSGBOX_DOC);
    xray::ui::TouchGameModel("msgbox");
}
} // namespace

int g_ui_rml_menu = 1;

bool menu_enabled() { return g_ui_rml_menu != 0 && xray::ui::CanRender(); }

void menu_open()
{
    if (!xray::ui::IsDocumentOpen("menu/main.rml"))
        xray::ui::ToggleDocument("menu/main.rml");
    xray::ui::TouchGameModel("menu");
}

void menu_close()
{
    // net973: только документы меню - окно сообщения (если показано) остаётся
    for (pcstr doc : {"menu/options.rml", "menu/saves.rml", "menu/main.rml"}) // net1001: и сохранения
        if (xray::ui::IsDocumentOpen(doc))
            xray::ui::ToggleDocument(doc);
}

// ------------------------------------------------------------------ target (net988)
void target_begin() { g_target_next.lines.clear(); }

void target_line(pcstr text, u32 color)
{
    if (g_target_next.lines.size() < 8)
        g_target_next.lines.push_back({text ? text : "", color});
}

void target_end(bool weapon_cross, float gap, float length, u32 color, float range, bool show_dist)
{
    g_target_next.weapon_cross = weapon_cross;
    g_target_next.gap = gap;
    g_target_next.length = length;
    g_target_next.color = color;
    g_target_next.range = range;
    g_target_next.show_dist = show_dist;
    ScopeLock lock(&g_target_lock);
    g_target = g_target_next;
}

// ------------------------------------------------------------------ hud (net975)
int g_ui_rml_hud = 1;

bool hud_enabled() { return g_ui_rml_hud != 0 && xray::ui::CanRender(); }

void hud_frame()
{
    const bool want = hud_enabled() && g_pGameLevel && actor();
    if (want != xray::ui::IsDocumentOpen(HUD_DOC))
        xray::ui::ToggleDocument(HUD_DOC);
    if (want)
        xray::ui::TouchGameModel("hud"); // каждый кадр: патроны, здоровье - без задержки опроса 10 Гц
}

void hud_close()
{
    if (xray::ui::IsDocumentOpen(HUD_DOC))
        xray::ui::ToggleDocument(HUD_DOC);
    g_news.clear();
}

bool hud_news(const GAME_NEWS_DATA* news)
{
    if (!news || !hud_enabled())
        return false;
    const u32 show = u32(std::max(news->show_time, 1000));
    g_news.push_back({++g_news_seq, Device.dwTimeGlobal + show, show, news->news_caption, news->news_text, news->texture_name});
    while (g_news.size() > HUD_NEWS_MAX)
        g_news.pop_front();
    xray::ui::TouchGameModel("hud");
    return true;
}

// ------------------------------------------------------------------ pda (net977)
int g_ui_rml_pda = 1;

bool pda_enabled() { return g_ui_rml_pda != 0 && xray::ui::CanRender(); } // net991: перехода в старый ПДА нет

void map_snapshot(); // net985: ниже

void pda_show()
{
    g_pda_shown = true;
    map_snapshot(); // net985: карта - до открытия документа (поток игры: CUIPdaWnd::Show)
    g_map_next = Device.dwTimeGlobal + 200;
    if (!xray::ui::IsDocumentOpen(PDA_DOC))
        xray::ui::ToggleDocument(PDA_DOC);
    xray::ui::TouchGameModel("pda");
}

void pda_hide()
{
    g_pda_shown = false;
    if (xray::ui::IsDocumentOpen(PDA_DOC))
        xray::ui::ToggleDocument(PDA_DOC);
    xray::ui::TouchGameModel("pda");
}

// net984 (U6.1): карта уровня для ПДА. Текстура и границы уровня - game_maps (pGameIni, секция уровня), метки -
// CMapManager (только текущего уровня, с включённой меткой), значок метки - map_spots.xml (как у CMapSpot).
struct SpotLook
{
    xr_string texture;
    float w{}, h{};
};
xr_map<shared_str, SpotLook> g_spot_looks, g_spot_looks_mini;

const SpotLook& spot_look(const shared_str& type, bool mini = false)
{
    auto& cache = mini ? g_spot_looks_mini : g_spot_looks; // net988: мини-карта - узел <тип>:mini_map
    auto it = cache.find(type);
    if (it != cache.end())
        return it->second;
    SpotLook look;
    CUIXml& xml = CMapManager::m_uiSpotXml;
    // net986: значок уровня - у узла <тип>:level_map (атрибут spot), как в CMapLocation::LoadSpot
    string256 base;
    xr_sprintf(base, "%s:%s", type.c_str(), mini ? "mini_map" : "level_map");
    if (type.size() && xml.NavigateToNode(base, 0))
    {
        pcstr spot = xml.ReadAttrib(base, 0, "spot", "");
        if (spot && *spot && xml.NavigateToNode(spot, 0))
        {
            string256 path;
            xr_sprintf(path, "%s:texture", spot);
            pcstr tex = xml.Read(path, 0, "");
            look.texture = tex ? tex : "";
            look.w = xml.ReadAttribFlt(spot, 0, "width", 0.f);
            look.h = xml.ReadAttribFlt(spot, 0, "height", 0.f);
        }
    }
    return cache[type] = look;
}

void map_snapshot()
{
    CActor* a = actor();
    if (!a || !g_pGameLevel)
        return;
    const shared_str level = Level().name();
    Json j;
    j.open('{');
    j.boolean("present", true);
    j.str("level", level.c_str(), false);
    j.str("level_name", StringTable().translate(level).c_str());
    // net986: текстура и границы - в level.ltx уровня, секция [level_map] (как CUICustomMap::Initialize); нет её -
    // [def_map] из game_maps; секция уровня в game_maps может переопределить
    xr_string tex;
    Fvector4 b{-10000.f, -10000.f, 10000.f, 10000.f};
    const CInifile* li = g_pGameLevel->pLevel;
    const bool own = li && li->section_exist("level_map");
    const CInifile& src = own ? *li : *pGameIni;
    const pcstr sect = own ? "level_map" : "def_map";
    if (src.section_exist(sect))
    {
        tex = src.read_if_exists<pcstr>(sect, "texture", "");
        src.read_if_exists(b, sect, "bound_rect");
    }
    if (own && li->section_exist(level))
    {
        if (li->line_exist(level, "texture"))
            tex = li->r_string(level, "texture");
        li->read_if_exists(b, level, "bound_rect");
    }
    for (char& c : tex)
        if (c == '\\')
            c = '/';
    j.str("texture", tex.empty() ? "" : ("/textures/" + tex + ".dds").c_str(), false);
    j.num("bx1", b.x);
    j.num("by1", b.y);
    j.num("bx2", b.z);
    j.num("by2", b.w);
    const Fvector& p = a->Position();
    j.num("actor_x", p.x);
    j.num("actor_z", p.z);
    const Fvector& d = Device.vCameraDirection;
    j.num("actor_heading", std::atan2(d.x, d.z)); // 0 - на север (+z), по часовой
    j.key("spots");
    j.open('[');
    for (SLocationKey& k : Level().MapManager().Locations())
    {
        CMapLocation* l = k.location;
        if (!l || !k.actual || !l->SpotEnabled() || l->GetLevelName() != level)
            continue;
        const Fvector2& pos = l->GetPosition();
        if (pos.x > 9999.f) // ещё не посчитана
            continue;
        const SpotLook& look = spot_look(k.spot_type);
        const SpotLook& mini = spot_look(k.spot_type, true);
        if (look.texture.empty() && mini.texture.empty())
            continue;
        j.item();
        j.open('{');
        j.str("type", k.spot_type.c_str(), false);
        j.num("x", pos.x);
        j.num("z", pos.y);
        ui_texture(j, "icon", "icon_rect", look.texture.c_str());
        j.num("w", look.w);
        j.num("h", look.h);
        ui_texture(j, "mini", "mini_rect", mini.texture.c_str()); // net988: значок мини-карты
        j.num("mw", mini.w);
        j.num("mh", mini.h);
        pcstr hint = l->GetHint();
        j.str("hint", hint ? plain_text(hint).c_str() : "");
        j.boolean("user", l->IsUserDefined());
        j.close('}');
    }
    j.close(']');
    j.close('}');
    if (g_map_cache != j.c_str())
    {
        g_map_cache = j.c_str();
        xray::ui::TouchGameModel("map");
        xray::ui::TouchGameModel("minimap"); // net988: та же карта - мини-карте HUD (своя модель: ПДА и HUD открыты вместе)
    }
}

pcstr build_map() { return g_map_cache.c_str(); }

void game_snapshots()
{
    if ((g_pda_shown || hud_enabled()) && Device.dwTimeGlobal >= g_map_next) // net984/988: карта ПДА и мини-карта - 5 раз в секунду
    {
        g_map_next = Device.dwTimeGlobal + 200;
        map_snapshot();
    }
    // бустеры актёра
    g_boosts.clear();
    if (CActor* a = actor())
        for (const auto& [type, b] : a->conditions().GetCurBoosterInfluences())
            g_boosts.push_back({int(type), b.fBoostTime});
    // статистика ПДА - раз в секунду, пока ПДА открыт (скрипты); у клиента сети - нет (данные у сервера)
    if (g_pda_shown && g_pGameLevel && !Level().IsPuppetClient() && Device.dwTimeGlobal >= g_pda_stats_next)
    {
        g_pda_stats_next = Device.dwTimeGlobal + 1000;
        g_pda_stats.clear();
        luabind::functor<pcstr> stat;
        if (GEnv.ScriptEngine->functor("pda.get_stat", stat))
            for (int i = 1; i <= 6; ++i)
            {
                pcstr v = stat(i);
                g_pda_stats.push_back(v ? v : "");
            }
        luabind::functor<pcstr> monster, weapon;
        g_pda_monster = GEnv.ScriptEngine->functor("pda.get_monster_back", monster) ? xr_string(monster() ? monster() : "") : xr_string();
        xr_string w = GEnv.ScriptEngine->functor("pda.get_favorite_weapon", weapon) ? xr_string(weapon() ? weapon() : "") : xr_string();
        g_pda_weapon = w.size() && pSettings->section_exist(w.c_str()) && pSettings->line_exist(w.c_str(), "inv_name") ?
            xr_string(StringTable().translate(pSettings->r_string(w.c_str(), "inv_name")).c_str()) : xr_string();
        // net991: достижения - из окна рейтинга старого ПДА (его логика; у клиента сети значения - с сервера)
        g_pda_achievements.clear();
        if (CUIGameCustom* gui = CurrentGameUI())
            if (CUIRankingWnd* rw = gui->GetPdaMenu().pUIRankingWnd)
                for (CUIAchievements* ach : rw->RmlAchievements())
                    if (ach)
                        g_pda_achievements.push_back({plain_text(ach->RmlName()), plain_text(ach->RmlDescription()),
                            plain_text(ach->RmlHint()), ach->RmlIcon(), ach->RmlDone()});
        xray::ui::TouchGameModel("pda");
    }
}

int g_ui_rml_lua = 1;
const void* g_lua_bridge_level = nullptr;

void game_frame()
{
    game_snapshots(); // net983
    statics_snapshot(); // net989
    // net988: мост окон Lua - один раз на уровень (скрипт rml_bridge, если есть и ui_rml_lua 1)
    if (g_pGameLevel && g_lua_bridge_level != g_pGameLevel && g_ui_rml_lua && xray::ui::CanRender())
    {
        g_lua_bridge_level = g_pGameLevel;
        luabind::functor<void> init;
        if (GEnv.ScriptEngine->functor("rml_bridge.init", init))
            init();
    }
    if (g_trade && g_trade->GetMenuMode() == mmUpgrade)
        upgrade_snapshot(false); // net982
    else if (g_trade)
        trade_snapshot(); // net980: снимок торговли/обыска - здесь, в потоке игры
    if (g_deferred.empty())
        return;
    const auto list = std::move(g_deferred);
    g_deferred.clear();
    CUIGameCustom* ui = CurrentGameUI();
    for (const auto& [what, arg] : list)
    {
        if (what == "inventory.close")
        {
            if (ui)
                ui->HideActorMenu();
        }
        else if (what == "pda.close")
        {
            if (ui)
                ui->HidePdaMenu();
        }
        else if (what.rfind("trade.", 0) == 0 && g_trade)
        {
            int id = -1, to = -1;
            std::sscanf(arg.c_str(), "%d %d", &id, &to);
            if (what == "trade.move" && id >= 0)
            {
                // в сторону: actor_bag 0, actor_offer 1, partner_offer 2, partner_bag 3 (торговля); при обыске 3 - тайник,
                // 0 - рюкзак
                const bool trade = g_trade->GetMenuMode() == mmTrade;
                const int map_trade[] = {CUIActorMenu::rmlActorBag, CUIActorMenu::rmlActorOffer, CUIActorMenu::rmlPartnerOffer, CUIActorMenu::rmlPartnerBag};
                const int map_search[] = {CUIActorMenu::rmlActorLoot, -1, -1, CUIActorMenu::rmlLoot};
                if (to >= 0 && to < 4)
                {
                    const int t = trade ? map_trade[to] : map_search[to];
                    if (t >= 0)
                        g_trade->RmlMove(u16(id), t);
                }
            }
            else if (what == "trade.perform")
                g_trade->RmlPerformTrade();
            else if (what == "trade.take_all")
                g_trade->RmlTakeAll();
            else if (what == "trade.store_all")
                g_trade->RmlStoreAll();
            else if (what == "trade.close" && ui)
                ui->HideActorMenu();
        }
        else if (what == "lua.call")
        {
            const size_t nl = arg.find('\n');
            const xr_string fn = arg.substr(0, nl), a = nl == xr_string::npos ? xr_string() : arg.substr(nl + 1);
            luabind::functor<void> f;
            if (GEnv.ScriptEngine->functor(fn.c_str(), f))
                f(a.c_str());
            else
                Msg("! [ui] lua.call: no script function '%s'", fn.c_str());
        }
        else if (what.rfind("upgrade.", 0) == 0 && g_trade)
        {
            const size_t sp = arg.find(' ');
            const int id = atoi(arg.c_str());
            const xr_string up = sp == xr_string::npos ? xr_string() : arg.substr(sp + 1);
            if (what == "upgrade.select" && id >= 0)
                g_trade->RmlUpgradeSelect(u16(id));
            else if (what == "upgrade.install" && g_trade->RmlUpgradeWnd())
                g_trade->RmlUpgradeWnd()->RmlClick(up.c_str()); // вопрос «установить?» - окно сообщения
            else if (what == "upgrade.repair")
                g_trade->RmlRepair(); // вопрос и цена - окно сообщения
            else if (what == "upgrade.close" && ui)
                ui->HideActorMenu();
            upgrade_snapshot(true);
        }
        else if (what == "talk.say" && g_talk)
            g_talk->RmlSay(arg.c_str()); // окно может закрыться здесь же (финальная фраза)
        else if (what == "talk.trade" && g_talk)
            g_talk->RmlTrade();
        else if (what == "talk.close" && g_talk)
            g_talk->RmlExit();
        else if (what == "pda.set_active" && g_pGameLevel)
        {
            CGameTaskManager& tm = Level().GameTaskManager();
            for (SGameTaskKey& k : tm.GetGameTasks())
                if (k.game_task && !xr_strcmp(k.game_task->m_ID.c_str(), arg.c_str()) && k.game_task->GetTaskState() == eTaskStateInProgress)
                    tm.SetActiveTask(k.game_task);
            xray::ui::TouchGameModel("pda");
        }
    }
}

// ------------------------------------------------------------------ talk (net978)
int g_ui_rml_talk = 1;

bool talk_enabled() { return g_ui_rml_talk != 0 && xray::ui::CanRender(); }

void talk_show(CUITalkDialogWnd* wnd)
{
    g_talk = wnd;
    if (!xray::ui::IsDocumentOpen(TALK_DOC))
        xray::ui::ToggleDocument(TALK_DOC);
    xray::ui::TouchGameModel("talk");
}

void talk_hide(CUITalkDialogWnd* wnd)
{
    if (g_talk != wnd)
        return;
    g_talk = nullptr;
    if (xray::ui::IsDocumentOpen(TALK_DOC))
        xray::ui::ToggleDocument(TALK_DOC);
    xray::ui::TouchGameModel("talk");
}

// ------------------------------------------------------------------ trade (net980)
int g_ui_rml_trade = 1;

bool trade_enabled() { return g_ui_rml_trade != 0 && xray::ui::CanRender(); }

void trade_show(CUIActorMenu* menu)
{
    g_trade = menu;
    g_trade_first = true;
    const bool upgrade = menu->GetMenuMode() == mmUpgrade; // net982: апгрейд - своё окно
    if (upgrade)
        upgrade_snapshot(true);
    else
        trade_snapshot();
    const pcstr doc = upgrade ? UPGRADE_DOC : TRADE_DOC;
    if (!xray::ui::IsDocumentOpen(doc))
        xray::ui::ToggleDocument(doc);
}

void trade_hide(CUIActorMenu* menu)
{
    if (g_trade != menu)
        return;
    g_trade = nullptr;
    g_trade_cache = "{\"present\":false}";
    g_upgrade_cache = "{\"present\":false}";
    for (pcstr doc : {TRADE_DOC, UPGRADE_DOC})
        if (xray::ui::IsDocumentOpen(doc))
            xray::ui::ToggleDocument(doc);
}

// ------------------------------------------------------------------ loading (net983)
int g_ui_rml_loading = 1;
namespace
{
constexpr pcstr LOADING_DOC = "loading/loading.rml";
struct LoadingState
{
    float progress{};
    xr_string stage, header, number, tip, logo;
} g_loading;
std::string g_loading_json = "{}";
Lock g_loading_lock;

void loading_rebuild()
{
    Json j;
    j.open('{');
    j.num("progress", g_loading.progress);
    j.str("stage", g_loading.stage.c_str());
    j.str("header", g_loading.header.c_str());
    j.str("number", g_loading.number.c_str());
    j.str("tip", plain_text(g_loading.tip.c_str()).c_str());
    xr_string src;
    if (!g_loading.logo.empty())
    {
        src = g_loading.logo;
        for (char& c : src)
            if (c == '\\')
                c = '/';
        src = "/textures/" + src + ".dds";
    }
    j.str("logo", src.c_str());
    j.close('}');
    ScopeLock lock(&g_loading_lock);
    g_loading_json = j.c_str();
}

pcstr build_loading()
{
    static std::string copy;
    ScopeLock lock(&g_loading_lock);
    copy = g_loading_json;
    return copy.c_str();
}
} // namespace

void loading_progress(int done, int total)
{
    g_loading.progress = total > 0 ? float(done) / float(total) : 0.f;
    loading_rebuild();
}
void loading_stage(pcstr title)
{
    g_loading.stage = title ? title : "";
    loading_rebuild();
}
void loading_tip(pcstr header, pcstr number, pcstr tip)
{
    g_loading.header = header ? header : "";
    g_loading.number = number ? number : "";
    g_loading.tip = tip ? tip : "";
    loading_rebuild();
}
void loading_logo(pcstr texture)
{
    g_loading.logo = texture ? texture : "";
    loading_rebuild();
}

bool loading_draw()
{
    if (!g_ui_rml_loading || !xray::ui::CanRender())
        return false;
    if (!xray::ui::IsDocumentOpen(LOADING_DOC) && !xray::ui::ToggleDocument(LOADING_DOC))
        return false;
    xray::ui::TouchGameModel("loading");
    xray::ui::Frame(int(Device.dwWidth), int(Device.dwHeight));
    return true;
}

void loading_hide()
{
    if (xray::ui::IsDocumentOpen(LOADING_DOC))
        xray::ui::ToggleDocument(LOADING_DOC);
    g_loading = LoadingState{};
    loading_rebuild();
}

// ------------------------------------------------------------------ inventory (net979)
int g_ui_rml_inventory = 1;
constexpr pcstr INVENTORY_DOC = "inventory/inventory.rml";

bool inventory_enabled() { return g_ui_rml_inventory != 0 && xray::ui::CanRender(); }

void inventory_show()
{
    if (!xray::ui::IsDocumentOpen(INVENTORY_DOC))
        xray::ui::ToggleDocument(INVENTORY_DOC);
    xray::ui::TouchGameModel("inventory");
    xray::ui::TouchGameModel("actor");
}

void inventory_hide()
{
    if (xray::ui::IsDocumentOpen(INVENTORY_DOC))
        xray::ui::ToggleDocument(INVENTORY_DOC);
}

// ------------------------------------------------------------------ msgbox (net973)
int g_ui_rml_msgbox = 1;

bool msgbox_enabled() { return g_ui_rml_msgbox != 0 && xray::ui::CanRender(); }

void msgbox_show(CUIMessageBoxEx* box)
{
    if (box)
        msgbox_show_box(box->m_pMessageBox, box);
}

void msgbox_hide(CUIMessageBoxEx* box) { msgbox_hide_owner(box); }

// net989 (U7.1): любое окно с CUIMessageBox внутри (окно перехода на уровень) - тем же документом
void msgbox_show_box(CUIMessageBox* mb, const void* owner)
{
    if (!mb || !owner)
        return;
    for (const ShownBox& s : g_boxes)
        if (s.owner == owner)
            return;
    g_boxes.push_back({++g_box_seq, owner, mb});
    msgbox_sync_document();
}

void msgbox_hide_owner(const void* owner)
{
    const auto it = std::find_if(g_boxes.begin(), g_boxes.end(), [owner](const ShownBox& s) { return s.owner == owner; });
    if (it == g_boxes.end())
        return;
    g_boxes.erase(it);
    msgbox_sync_document();
}

void register_all()
{
    xray::ui::RegisterGameModel("menu", build_menu); // net971
    xray::ui::RegisterGameModel("msgbox", build_msgbox); // net973
    xray::ui::RegisterGameModel("hud", build_hud); // net975
    xray::ui::RegisterGameModel("statics", build_statics); // net989
    xray::ui::RegisterGameModel("pda", build_pda); // net977
    xray::ui::RegisterGameModel("talk", build_talk); // net978
    xray::ui::RegisterGameModel("trade", build_trade); // net980
    xray::ui::RegisterGameModel("loading", build_loading); // net983
    xray::ui::RegisterGameModel("map", build_map); // net984
    xray::ui::RegisterGameModel("minimap", build_map); // net988
    xray::ui::RegisterGameActions("lua", lua_action); // net988 (U6.3): мост окон Lua
    xray::ui::RegisterGameModel("sleep", build_sleep);
    xray::ui::RegisterGameModel("upgrade", build_upgrade); // net982
    xray::ui::RegisterGameActions("upgrade", upgrade_action);
    xray::ui::RegisterGameModel("saves", build_saves); // net981
    xray::ui::RegisterGameActions("saves", saves_action);
    xray::ui::RegisterGameActions("trade", trade_action);
    xray::ui::RegisterGameActions("talk", talk_action);
    xray::ui::RegisterGameActions("pda", pda_action);
    xray::ui::RegisterGameActions("msgbox", msgbox_action);
    xray::ui::RegisterGameModel("actor", build_actor);
    xray::ui::RegisterGameModel("inventory", build_inventory);
    xray::ui::RegisterGameActions("inventory", inventory_action);
}

void unregister_all()
{
    xray::ui::UnregisterGame("actor");
    xray::ui::UnregisterGame("inventory");
    xray::ui::UnregisterGame("menu");
    xray::ui::UnregisterGame("msgbox");
    xray::ui::UnregisterGame("hud");
    xray::ui::UnregisterGame("statics");
    xray::ui::UnregisterGame("pda");
    xray::ui::UnregisterGame("talk");
    xray::ui::UnregisterGame("trade");
    xray::ui::UnregisterGame("saves");
    xray::ui::UnregisterGame("upgrade");
    xray::ui::UnregisterGame("loading");
    xray::ui::UnregisterGame("map");
    xray::ui::UnregisterGame("minimap");
    xray::ui::UnregisterGame("lua");
    xray::ui::UnregisterGame("sleep");
}
} // namespace rml_game
