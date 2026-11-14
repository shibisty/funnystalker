//////////////////////////////////////////////////////////////////////
// inventory_owner_info.h:	для работы с сюжетной информацией
//
//////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "InventoryOwner.h"
#include "objects/base/GameObject.h"
#include "xrMessages.h"
#include "ai/ai_space.h"
#include "debug/ai/ai_debug.h"
#include "alife/alife_simulator.h"
#include "alife/alife_registry_container.h"
#include "script/game_object/script_game_object.h"
#include "level/Level.h"
#include "gameplay/InfoPortion.h"
#include "alife/alife_registry_wrappers.h"
#include "Engine/xrEngine/script/script_callback_ex.h"
#include "objects/base/game_object_space.h"

void CInventoryOwner::OnEvent_domain(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_INFO_TRANSFER:
    {
        u16 id;
        shared_str info_id;
        u8 add_info;

        P.r_u16(id); //отправитель
        P.r_stringZ(info_id); //номер полученной информации
        P.r_u8(add_info); //добавление или убирание информации

        if (add_info)
            OnReceiveInfo(info_id);
        else
            OnDisableInfo(info_id);
    }
    break;
    }
}

bool CInventoryOwner::OnReceiveInfo_domain(shared_str info_id) const
{
    VERIFY(info_id.size());
    //добавить запись в реестр
    KNOWN_INFO_VECTOR& known_info = m_known_info_registry->registry().objects();
    auto it = std::find_if(known_info.begin(), known_info.end(), CFindByIDPred(info_id));
    if (known_info.end() == it)
        known_info.emplace_back(info_id, Level().GetGameTime());
    else
        return false;

#ifdef DEBUG
    if (psAI_Flags.test(aiInfoPortion))
        Msg("[%s] Received Info [%s]", Name(), info_id.c_str());
#endif

    //Запустить скриптовый callback
    const CGameObject* pThisGameObject = smart_cast<const CGameObject*>(this);
    VERIFY(pThisGameObject);

    //	SCRIPT_CALLBACK_EXECUTE_2(*m_pInfoCallback, pThisGameObject->lua_game_object(), info_index);
    //	pThisGameObject->callback(GameObject::eInventoryInfo)(pThisGameObject->lua_game_object(), *info_id);

    CInfoPortion info_portion;
    info_portion.Load(info_id);

    //запустить скриптовые функции
    info_portion.RunScriptActions(pThisGameObject);

    //выкинуть те info portions которые стали неактуальными
    for (const shared_str& name : info_portion.DisableInfos())
        TransferInfo(name, false);

    return true;
}
#ifdef DEBUG
void CInventoryOwner::DumpInfo() const
{
    KNOWN_INFO_VECTOR& known_info = m_known_info_registry->registry().objects();

    Msg("------------------------------------------");
    Msg("Start KnownInfo dump for [%s]", Name());
    auto it = known_info.begin();
    for (int i = 0; it != known_info.end(); ++it, ++i)
    {
        Msg("known info[%d]:%s", i, (*it).info_id.c_str());
    }
    Msg("------------------------------------------");
}
#endif

void CInventoryOwner::OnDisableInfo_domain(shared_str info_id) const
{
    VERIFY(info_id.size());
//удалить запись из реестра

#ifdef DEBUG
    if (psAI_Flags.test(aiInfoPortion))
        Msg("[%s] Disabled Info [%s]", Name(), info_id.c_str());
#endif

    KNOWN_INFO_VECTOR& known_info = m_known_info_registry->registry().objects();

    auto it = std::find_if(known_info.begin(), known_info.end(), CFindByIDPred(info_id));
    if (known_info.end() == it)
        return;
    known_info.erase(it);
}

void CInventoryOwner::TransferInfo_domain(shared_str info_id, bool add_info) const
{
    VERIFY(info_id.size());
    const IGameObject* pThisObject = smart_cast<const IGameObject*>(this);
    VERIFY(pThisObject);

    //отправляем от нашему PDA пакет информации с номером
    NET_Packet P;
    CGameObject::u_EventGen(P, GE_INFO_TRANSFER, pThisObject->ID());
    P.w_u16(pThisObject->ID()); //отправитель
    P.w_stringZ(info_id); //сообщение
    P.w_u8(add_info ? 1 : 0); //добавить/удалить информацию
    CGameObject::u_EventSend(P);

    CInfoPortion info_portion;
    info_portion.Load(info_id);
    {
        if (add_info)
            OnReceiveInfo(info_id);
        else
            OnDisableInfo(info_id);
    }
}

bool CInventoryOwner::HasInfo_domain(shared_str info_id) const
{
    VERIFY(info_id.size());
    const KNOWN_INFO_VECTOR* known_info = m_known_info_registry->registry().objects_ptr();
    if (!known_info)
        return false;

    if (std::find_if(known_info->begin(), known_info->end(), CFindByIDPred(info_id)) == known_info->end())
        return false;

    return true;
}

bool CInventoryOwner::GetInfo_domain(shared_str info_id, INFO_DATA& info_data) const
{
    VERIFY(info_id.size());
    const KNOWN_INFO_VECTOR* known_info = m_known_info_registry->registry().objects_ptr();
    if (!known_info)
        return false;

    auto it = std::find_if(known_info->cbegin(), known_info->cend(), CFindByIDPred(info_id));
    if (known_info->cend() == it)
        return false;

    info_data = *it;
    return true;
}

