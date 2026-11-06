#include "StdAfx.h"
#include "xrServer.h"
#include "alife/alife_simulator.h"
#include "xrServer_Objects.h"
#include "ai/ai_space.h"
#include "alife/alife_object_registry.h"
#include "Core/xrCore/net/NET_Messages.h"
#include "Game/xrGame/entities/xrMessages.h"

xr_string xrServer::ent_name_safe(u16 eid)
{
    string1024 buff;
    CSE_Abstract* e_dest = game->get_entity_from_eid(eid);
    if (e_dest)
        xr_sprintf(buff, "[%d][%s:%s]", eid, e_dest->name(), e_dest->name_replace());
    else
        xr_sprintf(buff, "[%d][%s]", eid, "NOTFOUND");

    return buff;
}

void xrServer::Process_event_destroy(NET_Packet& P, ClientID sender, u32 time, u16 ID, NET_Packet* pEPack)
{
    u32 MODE = net_flags(TRUE, TRUE);
    // Parse message
    u16 id_dest = ID;
#ifdef DEBUG
    if (dbg_net_Draw_Flags.test(dbg_destroy))
        Msg("sv destroy object %s [%d]", ent_name_safe(id_dest).c_str(), Device.dwFrame);
#endif

    CSE_Abstract* e_dest = game->get_entity_from_eid(id_dest); // кто должен быть уничтожен
    if (!e_dest)
    {
#ifndef MASTER_GOLD
        Msg("! SV:ge_destroy: [%d] not found on server", id_dest);
#endif // #ifndef MASTER_GOLD
        return;
    };

    R_ASSERT(e_dest);
    xrClientData* c_dest = e_dest->owner; // клиент, чей юнит
    R_ASSERT(c_dest);
    xrClientData* c_from = ID_to_client(sender); // клиент, кто прислал
    // Чужое GE_DESTROY (клиент прислал уничтожение сущности, которой не
    // владеет) в мультиплеере считалось невозможным - здесь, со вторым
    // игроком в одиночной игре, оно приходит при первой же атаке клиента
    // (10 сентября). Не роняем сервер: пишем, кто и что, и не уничтожаем -
    // владелец пришлёт своё, если сущность действительно должна уйти.
    // net160: сервер (его собственный уровень, SV_Client) уничтожать может
    // всё - он и есть власть; так же уже устроено владение
    // (Process_event_ownership доверяет GetServerClient()). Без этого после
    // передачи A-Life-актёра клиенту (net156: owner вещей = клиент) серверная
    // копия брошенной гранаты не могла её удалить - «! SV:ge_destroy:
    // [1003][grenade_rgd5] from client 0x00000001, owner … - ignored», -
    // граната оставалась в инвентаре и бросалась снова: две гранаты, шесть
    // взрывов (прогон 23.09, 14:28).
    if (c_dest != c_from && c_from != GetServerClient())
    {
        Msg("! SV:ge_destroy: [%d][%s:%s] from client 0x%08x, owner 0x%08x - ignored", id_dest, e_dest->name(),
            e_dest->name_replace(), sender.value(), c_dest->ID.value());
        return;
    }
    u16 parent_id = e_dest->ID_Parent;

#ifdef MP_LOGGING
    Msg("--- SV: Process destroy: parent [%d] item [%d][%s]", parent_id, id_dest, e_dest->name());
#endif //#ifdef MP_LOGGING

    //---------------------------------------------
    NET_Packet P2, *pEventPack = pEPack;
    P2.w_begin(M_EVENT_PACK);
    //---------------------------------------------
    // check if we have children
    if (!e_dest->children.empty())
    {
        if (!pEventPack)
            pEventPack = &P2;

        while (!e_dest->children.empty())
            Process_event_destroy(P, sender, time, *e_dest->children.begin(), pEventPack);
    };

    if (ALife::INVALID_OBJECT_ID == parent_id && NULL == pEventPack)
    {
        SendBroadcast(BroadcastCID, P, MODE);
    }
    else
    {
        NET_Packet tmpP;
        if (ALife::INVALID_OBJECT_ID != parent_id && Process_event_reject(P, sender, time, parent_id, ID, false))
        {
            game->u_EventGen(tmpP, GE_OWNERSHIP_REJECT, parent_id);
            tmpP.w_u16(id_dest);
            tmpP.w_u8(1);

            if (!pEventPack)
                pEventPack = &P2;

            pEventPack->w_u8(u8(tmpP.B.count));
            pEventPack->w(&tmpP.B.data, tmpP.B.count);
        };

        game->u_EventGen(tmpP, GE_DESTROY, id_dest);

        pEventPack->w_u8(u8(tmpP.B.count));
        pEventPack->w(&tmpP.B.data, tmpP.B.count);
    };

    if (NULL == pEPack && NULL != pEventPack)
    {
        SendBroadcast(BroadcastCID, *pEventPack, MODE);
    }

    // Everything OK, so perform entity-destroy
    if (e_dest->m_bALifeControl && ai().get_alife())
    {
        // net1184: симулятор один - ai().alife() (game_sv_Single::alife() возвращал его же); у ai_space он const -
        // release() меняет реестры, снимаем const здесь, не трогая ai_space
        if (ai().alife().objects().object(id_dest, true))
            const_cast<CALifeSimulator&>(ai().alife()).release(e_dest, false);
    }

    if (game)
        game->OnDestroyObject(e_dest->ID);

    entity_Destroy(e_dest);
}
