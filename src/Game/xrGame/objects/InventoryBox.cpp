#include "pch_script.h"
#include "InventoryBox.h"
#include "level/Level.h"
#include "actor/Actor.h"
#include "objects/base/game_object_space.h"

#include "Engine/xrEngine/script/script_callback_ex.h"
#include "script/game_object/script_game_object.h"
#include "ui/UIActorMenu.h"
#include "ui/game/UIGameCustom.h"
#include "inventory/inventory_item.h"

// net173: предмет -> (ящик, время), вынутые на сервере не через окно хоста.
static xr_map<u16, std::pair<u16, u32>> s_released;

void CInventoryBox::on_actor_took(CActor& actor, CGameObject& item)
{
    if (s_released.empty())
        return;
    const u32 now = Device.dwTimeGlobal;
    const auto it = s_released.find(item.ID());
    u16 box_id = u16(-1);
    if (it != s_released.end())
    {
        if (now - it->second.second < 5000)
            box_id = it->second.first;
        s_released.erase(it);
    }
    if (s_released.size() > 256) // вынутые, но не взятые актёром (скрипт, НПС)
    {
        for (auto i = s_released.begin(); i != s_released.end();)
            i = now - i->second.second > 5000 ? s_released.erase(i) : std::next(i);
    }
    CInventoryBox* box = smart_cast<CInventoryBox*>(Level().Objects.net_Find(box_id));
    if (!box)
        return;
    DiagMsg("~ net173 box take: actor #%u took [%s] from box #%u", u32(actor.ID()), item.cName().c_str(), u32(box_id));
    actor.callback(GameObject::eInvBoxItemTake)(box->lua_game_object(), item.lua_game_object());
}

CInventoryBox::CInventoryBox()
{
    m_in_use = false;
    m_can_take = true;
    m_closed = false;
}

CInventoryBox::~CInventoryBox() {}
void CInventoryBox::OnEvent(NET_Packet& P, u16 type)
{
    inherited::OnEvent(P, type);

    switch (type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        u16 id;
        P.r_u16(id);
        IGameObject* itm = Level().Objects.net_Find(id);
        VERIFY(itm);
        m_items.push_back(id);
        itm->H_SetParent(this);
        itm->setVisible(FALSE);
        itm->setEnabled(FALSE);

        CInventoryItem* pIItem = smart_cast<CInventoryItem*>(itm);
        VERIFY(pIItem);
        if (CurrentGameUI())
        {
            if (CurrentGameUI()->GetActorMenu().GetMenuMode() == mmDeadBodySearch)
            {
                if (this == CurrentGameUI()->GetActorMenu().GetInvBox())
                    CurrentGameUI()->OnInventoryAction(pIItem, GE_OWNERSHIP_TAKE);
            }
        };
    }
    break;

    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        u16 id;
        P.r_u16(id);
        IGameObject* itm = Level().Objects.net_Find(id);
        VERIFY(itm);
        xr_vector<u16>::iterator it;
        it = std::find(m_items.begin(), m_items.end(), id);
        VERIFY(it != m_items.end());
        m_items.erase(it);

        bool just_before_destroy = !P.r_eof() && P.r_u8();
        bool dont_create_shell = (type == GE_TRADE_SELL) || just_before_destroy;

        itm->H_SetParent(NULL, dont_create_shell);

        if (m_in_use)
        {
            CGameObject* GO = smart_cast<CGameObject*>(itm);
            Actor()->callback(GameObject::eInvBoxItemTake)(this->lua_game_object(), GO->lua_game_object());
        }
        else if (OnServer())
        {
            // net173: m_in_use ставит окно обыска - у игрока на клиенте, где
            // скриптов нет; на сервере колбэк не звался никогда. Запомнить,
            // из какого ящика вынут предмет: следом придёт его взятие актёром
            // (move_item_from_to шлёт SELL ящику, затем BUY актёру), и колбэк
            // получит тот, кто взял, а не Actor() сервера.
            s_released[id] = {ID(), Device.dwTimeGlobal};
        }
    }
    break;
    };
}

void CInventoryBox::UpdateCL() { inherited::UpdateCL(); }
void CInventoryBox::net_Destroy() { inherited::net_Destroy(); }
#include "Game/xrGame/entities/xrServer_Objects_ALife.h"
bool CInventoryBox::net_Spawn(CSE_Abstract* DC)
{
    inherited::net_Spawn(DC);
    setVisible(TRUE);
    setEnabled(TRUE);
    set_tip_text("inventory_box_use");

    CSE_ALifeInventoryBox* pSE_box = smart_cast<CSE_ALifeInventoryBox*>(DC);
    if (/*IsGameTypeSingle() &&*/ pSE_box)
    {
        m_can_take = pSE_box->m_can_take;
        m_closed = pSE_box->m_closed;
        set_tip_text(pSE_box->m_tip_text.c_str());
    }

    return TRUE;
}

void CInventoryBox::net_Relcase(IGameObject* O) { inherited::net_Relcase(O); }
#include "inventory/inventory_item.h"
void CInventoryBox::AddAvailableItems(TIItemContainer& items_container) const
{
    xr_vector<u16>::const_iterator it = m_items.begin();
    xr_vector<u16>::const_iterator it_e = m_items.end();

    for (; it != it_e; ++it)
    {
        PIItem itm = smart_cast<PIItem>(Level().Objects.net_Find(*it));
        VERIFY(itm);
        items_container.push_back(itm);
    }
}

void CInventoryBox::set_can_take(bool status)
{
    m_can_take = status;
    SE_update_status();
}

void CInventoryBox::set_closed(bool status, LPCSTR reason)
{
    m_closed = status;

    if (reason && xr_strlen(reason))
    {
        set_tip_text(reason);
    }
    else
    {
        set_tip_text("inventory_box_use");
    }
    SE_update_status();
}

void CInventoryBox::SE_update_status()
{
    NET_Packet P;
    CGameObject::u_EventGen(P, GE_INV_BOX_STATUS, ID());
    P.w_u8((m_can_take) ? 1 : 0);
    P.w_u8((m_closed) ? 1 : 0);
    P.w_stringZ(tip_text());
    CGameObject::u_EventSend(P);
}
