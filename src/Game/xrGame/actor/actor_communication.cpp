#include "pch_script.h"
#include "Actor.h"
#include "ui/game/UIGameSP.h"
#include "items/pda/PDA.h"
#include "level/Level.h"
#include "gameplay/dialogs/PhraseDialog.h"
#include "character_info.h"
#include "gameplay/relations/relation_registry.h"
#include "ai/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_registry_container.h"
#include "script/game_object/script_game_object.h"
#include "game/game_cl_base.h"
#include "server/xrServer.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_registry_wrappers.h"
#include "gameplay/map/map_manager.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIPdaWnd.h"
#include "ui/UIDiaryWnd.h"
#include "ui/UITalkWnd.h"
#include "objects/base/game_object_space.h"
#include "Engine/xrEngine/script/script_callback_ex.h"
#include "gameplay/encyclopedia/encyclopedia_article.h"
#include "gameplay/tasks/GametaskManager.h"
#include "gameplay/tasks/GameTaskDefs.h"
#include "gameplay/InfoPortion.h"
#include "inventory/Inventory.h"
#include "items/devices/CustomDetector.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/trader/ai_trader.h"
#include "gameplay/dialogs/Phrase.h" // net162
#include "player_msg.h" // net186
#include "mp/core/session.h" // net187
#include "mp/server/talk.h" // net190

void CActor::AddEncyclopediaArticle(const CInfoPortion* info_portion) const
{
    VERIFY(info_portion);
    ARTICLE_VECTOR& article_vector = encyclopedia_registry->registry().objects();

    auto last_end = article_vector.end();
    auto B = article_vector.begin();
    auto E = last_end;

    for (ARTICLE_ID_VECTOR::const_iterator it = info_portion->ArticlesDisable().begin();
        it != info_portion->ArticlesDisable().end(); it++)
    {
        FindArticleByIDPred pred(*it);
        last_end = std::remove_if(B, last_end, pred);
    }
    article_vector.erase(last_end, E);


    for (ARTICLE_ID_VECTOR::const_iterator it = info_portion->Articles().begin();
        it != info_portion->Articles().end(); it++)
    {
        FindArticleByIDPred pred(*it);
        if (std::find_if(article_vector.begin(), article_vector.end(), pred) != article_vector.end()) continue;

        CEncyclopediaArticle article;

        article.Load(*it);

        article_vector.emplace_back(*it, Level().GetGameTime(), article.data()->articleType);
        LPCSTR g, n;
        int _atype = article.data()->articleType;
        g = (article.data()->group).c_str();
        n = (article.data()->name).c_str();
        callback(GameObject::eArticleInfo)(lua_game_object(), g, n, _atype);

        /* XXX: Shadow of Chernobyl encyclopedia, return this code
        if (CurrentGameUI())
        {
            CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
            pda_section::part p = pda_section::encyclopedia;
            switch (article.data()->articleType)
            {
            case ARTICLE_DATA::eEncyclopediaArticle: p = pda_section::encyclopedia;
                break;
            case ARTICLE_DATA::eJournalArticle: p = pda_section::journal;
                break;
            case ARTICLE_DATA::eInfoArticle: p = pda_section::info;
                break;
            case ARTICLE_DATA::eTaskArticle: p = pda_section::quests;
                break;
            default: NODEFAULT;
            };
            pGameSP->PdaMenu->PdaContentsChanged(p);
        }
        */

        if (CurrentGameUI())
        {
            CurrentGameUI()->UpdatePda();
        }
    }

}

void CActor::AddGameTask(const CInfoPortion* info_portion) const
{
    VERIFY2(info_portion, "info_portion is nullptr");
    if (!info_portion)
    {
        Msg("! [%s] info_portion is nullptr!", __FUNCTION__);
        return;
    }
    const TASK_ID_VECTOR& tasks = info_portion->GameTasks();
    if (tasks.empty())
        return;

    for (const TASK_ID& taskId : tasks)
    {
        Level().GameTaskManager().GiveGameTaskToActor(taskId, 0);
    }
}

void CActor::AddGameNews(GAME_NEWS_DATA&& news_data)
{
    // Assign timestamp before passing the news to UI
    news_data.receive_time = Level().GetGameTime();

    if (CurrentGameUI())
    {
        CurrentGameUI()->UIMainIngameWnd->ReceiveNews(&news_data);
    }

    GAME_NEWS_VECTOR& news_vector = game_news_registry->registry().objects();
    news_vector.emplace_back(std::move(news_data));
}

void CActor::ClearGameNews()
{
    GAME_NEWS_VECTOR& news_vector = game_news_registry->registry().objects();
    news_vector.clear();
    m_defferedMessages.clear();
}

bool CActor::OnReceiveInfo(shared_str info_id) const
{
    if (!CInventoryOwner::OnReceiveInfo(info_id))
        return false;

    CInfoPortion info_portion;
    info_portion.Load(info_id);

    AddEncyclopediaArticle(&info_portion);
    AddGameTask(&info_portion);

    callback(GameObject::eInventoryInfo)(lua_game_object(), info_id.c_str());

    if (!CurrentGameUI())
        return false;
    //только если находимся в режиме single
    CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
    if (!pGameSP)
        return false;

    if (pGameSP->TalkMenu->IsShown())
    {
        pGameSP->TalkMenu->NeedUpdateQuestions();
    }

    return true;
}

void CActor::OnDisableInfo(shared_str info_id) const
{
    CInventoryOwner::OnDisableInfo(info_id);

    if (!CurrentGameUI())
        return;

    //только если находимся в режиме single
    CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
    if (!pGameSP)
        return;

    if (pGameSP->TalkMenu->IsShown())
        pGameSP->TalkMenu->NeedUpdateQuestions();
}

void CActor::ReceivePhrase(DIALOG_SHARED_PTR& phrase_dialog)
{
    //только если находимся в режиме single
    CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
    if (!pGameSP)
        return;

    if (pGameSP->TalkMenu->IsShown())
        pGameSP->TalkMenu->NeedUpdateQuestions();

    CPhraseDialogManager::ReceivePhrase(phrase_dialog);
}

void CActor::UpdateAvailableDialogs(CPhraseDialogManager* partner)
{
    m_AvailableDialogs.clear();
    m_CheckedDialogs.clear();

    if (m_known_info_registry->registry().objects_ptr())
    {
        auto& infoPortionRegistry = *m_known_info_registry->registry().objects_ptr();
        for (const INFO_DATA& info_data : infoPortionRegistry)
        {
            //подгрузить кусочек информации с которым мы работаем
            CInfoPortion info_portion;
            info_portion.Load(info_data.info_id);

            const DIALOG_ID_VECTOR& names = info_portion.DialogNames();
            for (const shared_str& name : names)
                AddAvailableDialog(name.c_str(), partner);
        }
    }

    //добавить актерский диалог собеседника
    // net1250: у сталкера менеджер диалогов - компонент, объект за ним - dialog_object()
    CInventoryOwner* pInvOwnerPartner = partner ? smart_cast<CInventoryOwner*>(partner->dialog_object()) : nullptr;
    VERIFY(pInvOwnerPartner);

    for (u32 i = 0; i < pInvOwnerPartner->CharacterInfo().ActorDialogs().size(); i++)
        AddAvailableDialog(pInvOwnerPartner->CharacterInfo().ActorDialogs()[i], partner);

    CPhraseDialogManager::UpdateAvailableDialogs(partner);
}

void CActor::TryToTalk()
{
    if (!IsTalking())
    {
        RunTalkDialog(m_pPersonWeLookingAt, false);
    }
}

void CActor::RunTalkDialog(CInventoryOwner* talk_partner, bool disable_break)
{
    // Второй игрок (/listen): диалоги - Lua на хосте (dialog_manager, инфопоршни,
    // db.actor), у марионетки ничего этого нет, а окно разговора первым делом
    // ищет character info собеседника и падает в ch_info_get_from_id. Пока
    // разговоры второму игроку недоступны; торговля и задания - тем более.
    if (mp::current_role() == mp::Role::client) // net187
    {
        // net162: разговор клиента начинается на сервере - намерением use
        // (F по НПС уходит на сервер, xr_meet там зовёт run_talk_dialog), и
        // окно открывает вид с сервера (mp::client::talk::apply_view). Сюда клиент
        // попадает только по движковому пути TryToTalk - его не исполняем.
        return;
    }

    // net46: симметричный случай - хост нажимает Use, глядя на ВТОРОГО игрока
    // (m_pPersonWeLookingAt может указывать и на другого актёра, не только на
    // NPC). talk_partner->OfferTalk() не отличает игрока от NPC, и диалог
    // доходит до ch_info_get_from_id(id) с ID актёра второго игрока - тот вне
    // A-Life (m_bALifeControl=false, см. game_sv_single.cpp), реестр объектов
    // его не находит и падает с no_assert "Specified object hasn't been found
    // in the object registry!" (подтверждено логом). Другого актёра (то есть
    // другого игрока) собеседником не считаем.
    if (smart_cast<CActor*>(talk_partner))
        return;

    // net162 (шаг 17.4): актёр удалённого игрока на сервере - разговор идёт
    // здесь без окна, окно - у его клиента (mp/server/talk.h).
    if (const std::optional<mp::ServerAuthority> server = mp::as_server();
        server && mp::session::is_remote_player(*server, *this))
    {
        if (!IsTalking() && talk_partner->OfferTalk(this))
        {
            StartTalk(talk_partner);
            mp::server::talk::start(*server, *this, talk_partner, talk_partner->bDisableBreakDialog);
        }
        return;
    }

    //предложить поговорить с нами
    if (talk_partner->OfferTalk(this))
    {
        StartTalk(talk_partner);

        if (CurrentGameUI()->TopInputReceiver())
            CurrentGameUI()->TopInputReceiver()->HideDialog();

        //		smart_cast<CUIGameSP*>(CurrentGameUI())->StartTalk(disable_break);
        smart_cast<CUIGameSP*>(CurrentGameUI())->StartTalk(talk_partner->bDisableBreakDialog);
    }
}

void CActor::StartTalk(CInventoryOwner* talk_partner)
{
    PIItem det_active = inventory().ItemFromSlot(DETECTOR_SLOT);
    if (det_active)
    {
        CCustomDetector* det = smart_cast<CCustomDetector*>(det_active);
        det->HideDetector(true);
    }

    VERIFY(smart_cast<CGameObject*>(talk_partner));
    CInventoryOwner::StartTalk(talk_partner);
}

void CActor::NewPdaContact(CInventoryOwner* pInvOwner)
{
    if (!IsGameTypeSingle())
        return;

    auto entityAlive = smart_cast<CEntityAlive*>(pInvOwner);
    const bool isAlive = !!entityAlive->g_Alive();
    const bool isMonster = entityAlive->cast_base_monster(); // no sound for monsters
    CurrentGameUI()->UIMainIngameWnd->AnimateContacts(isAlive && !isMonster);

    Level().MapManager().AddRelationLocation(pInvOwner);
}

void CActor::LostPdaContact(CInventoryOwner* pInvOwner)
{
    CGameObject* GO = smart_cast<CGameObject*>(pInvOwner);
    if (GO)
    {
        for (u32 t = ALife::eRelationTypeFriend; t < ALife::eRelationTypeLast; ++t)
        {
            auto tt = static_cast<ALife::ERelationType>(t);
            Level().MapManager().RemoveMapLocation(RELATION_REGISTRY().GetSpotName(tt), GO->ID());
        }
        Level().MapManager().RemoveMapLocation("deadbody_location", GO->ID());
    };
}

void CActor::AddGameNews_deffered(GAME_NEWS_DATA&& news_data, u32 delay)
{
    m_defferedMessages.emplace_back(SDefNewsMsg{ std::move(news_data), Device.dwTimeGlobal + delay });
    std::sort(m_defferedMessages.begin(), m_defferedMessages.end());
}

void CActor::UpdateDefferedMessages()
{
    while (!m_defferedMessages.empty())
    {
        auto& [news_data, time] = m_defferedMessages.back();
        if (time <= Device.dwTimeGlobal)
        {
            AddGameNews(std::move(news_data));
            m_defferedMessages.pop_back();
        }
        else
            break;
    }
}

bool CActor::OnDialogSoundHandlerStart(CInventoryOwner* inv_owner, LPCSTR phrase)
{
    CAI_Trader* trader = smart_cast<CAI_Trader*>(inv_owner);
    if (!trader)
        return false;

    trader->dialog_sound_start(phrase);
    return true;
}

bool CActor::OnDialogSoundHandlerStop(CInventoryOwner* inv_owner)
{
    CAI_Trader* trader = smart_cast<CAI_Trader*>(inv_owner);
    if (!trader)
        return false;

    trader->dialog_sound_stop();
    return true;
}

#ifdef DEBUG
void CActor::DumpTasks() { Level().GameTaskManager().DumpTasks(); }
#endif // DEBUG
