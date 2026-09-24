#include "pch_script.h"
#include "Actor.h"
#include "UIGameSP.h"
#include "PDA.h"
#include "Level.h"
#include "PhraseDialog.h"
#include "character_info.h"
#include "relation_registry.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "alife_registry_container.h"
#include "script_game_object.h"
#include "game_cl_base.h"
#include "xrServer.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_registry_wrappers.h"
#include "map_manager.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIPdaWnd.h"
#include "ui/UIDiaryWnd.h"
#include "ui/UITalkWnd.h"
#include "game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "encyclopedia_article.h"
#include "GametaskManager.h"
#include "GameTaskDefs.h"
#include "InfoPortion.h"
#include "Inventory.h"
#include "CustomDetector.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/trader/ai_trader.h"
#include "remote_talk.h" // net162
#include "Phrase.h" // net162
#include "xrServerEntities/xrMessages.h" // net162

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
    CInventoryOwner* pInvOwnerPartner = smart_cast<CInventoryOwner*>(partner);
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
    if (Level().IsPuppetClient())
    {
        // net162: разговор клиента начинается на сервере - намерением use
        // (F по НПС уходит на сервер, xr_meet там зовёт run_talk_dialog), и
        // окно открывает вид с сервера (remote_talk::apply_view). Сюда клиент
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
    // здесь без окна, окно - у его клиента (remote_talk.h).
    if (remote_talk::is_remote_player(*this))
    {
        if (!IsTalking() && talk_partner->OfferTalk(this))
        {
            StartTalk(talk_partner);
            remote_talk::start(*this, talk_partner, talk_partner->bDisableBreakDialog);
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

// ---------------------------------------------------------------------------
// net162 (шаг 17.4): разговор игрока через сервер - см. remote_talk.h.
namespace remote_talk
{
struct SAnswer
{
    bool is_me;
    shared_str speaker;
    shared_str text;
};
struct SOption
{
    shared_str text;
    shared_str value;
    bool finalizer;
};
struct SSession
{
    u16 partner{u16(-1)};
    DIALOG_SHARED_PTR current;
    bool disable_break{false};
};

static xr_map<u16, SSession> s_sessions;
static xr_vector<SAnswer>* s_sink = nullptr; // реплики идущего шага
static constexpr u32 max_lines = 48;

static xrClientData* owner_client(CActor& actor)
{
    if (!OnServer() || !Level().Server)
        return nullptr;
    CSE_Abstract* e = Level().Server->ID_to_entity(actor.ID());
    if (!e || !e->owner || e->owner == Level().Server->GetServerClient())
        return nullptr;
    return e->owner;
}

bool is_remote_player(CActor& actor) { return owner_client(actor) != nullptr; }

bool capture_answer(pcstr text, pcstr speaker)
{
    if (!s_sink)
        return false;
    s_sink->push_back({false, speaker, text});
    return true;
}

static void send_view(CActor& actor, const SSession* s, const xr_vector<SAnswer>& answers,
    const xr_vector<SOption>& options, bool topic)
{
    xrClientData* cl = owner_client(actor);
    if (!cl)
        return;
    NET_Packet P;
    CGameObject::u_EventGen(P, GE_PLAYER_DIALOG_VIEW, actor.ID());
    P.w_u8(s ? 1 : 0); // 1 - окно открыто/обновлено, 0 - закрыть
    if (s)
    {
        P.w_u16(s->partner);
        // net166: флаги окна - как их видит сервер (торговлю разрешают
        // скрипты хоста: xr_meet -> enable_trade).
        u8 flags = s->disable_break ? 1 : 0;
        if (CInventoryOwner* partner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(s->partner)))
        {
            if (partner->IsTradeEnabled() && smart_cast<CInventoryOwner*>(&actor)->IsTradeEnabled())
                flags |= 2;
            if (partner->SpecificCharacter().upgrade_mechanic())
                flags |= 4;
        }
        P.w_u8(flags);
        P.w_u8(topic ? 1 : 0);
        const u32 na = std::min<u32>(u32(answers.size()), max_lines);
        P.w_u8(u8(na));
        for (u32 i = 0; i < na; ++i)
        {
            P.w_u8(answers[i].is_me ? 1 : 0);
            P.w_stringZ(answers[i].speaker);
            P.w_stringZ(answers[i].text);
        }
        const u32 no = std::min<u32>(u32(options.size()), max_lines);
        P.w_u8(u8(no));
        for (u32 i = 0; i < no; ++i)
        {
            P.w_stringZ(options[i].text);
            P.w_stringZ(options[i].value);
            P.w_u8(options[i].finalizer ? 1 : 0);
        }
    }
    Level().Server->SendTo(cl->ID, P, net_flags(TRUE, TRUE));
    Msg("~ net162 talk view -> client 0x%08x: actor #%u %s answers=%u options=%u topic=%d", cl->ID.value(),
        u32(actor.ID()), s ? "open" : "close", u32(answers.size()), u32(options.size()), topic ? 1 : 0);
}

static void say(CActor& actor, SSession& s, const shared_str& phrase_id, xr_vector<SAnswer>& answers)
{
    CPhraseDialogManager* our = smart_cast<CPhraseDialogManager*>(&actor);
    answers.push_back({true, actor.Name(), s.current->GetPhraseText(phrase_id)});
    our->SayPhrase(s.current, phrase_id); // ответ НПС - через capture_answer
    if (!s.current || s.current->IsFinished())
        s.current = DIALOG_SHARED_PTR((CPhraseDialog*)nullptr);
}

// Зеркало CUITalkWnd::UpdateQuestions. true - режим выбора темы.
// net173: предусловие фразы на текущий момент - как его считает
// CPhraseDialog::SayPhrase при построении списка: говорит актёр, предыдущую
// фразу сказал собеседник.
static bool phrase_still_valid(CActor& actor, CInventoryOwner* partner, const SSession& s, CPhrase* phrase)
{
    const CGameObject* speaker = &actor;
    const CGameObject* listener = smart_cast<const CGameObject*>(partner);
    return phrase->GetScriptHelper()->Precondition(speaker, listener, s.current->GetDialogID().c_str(),
        s.current->GetLastPhraseID().c_str(), phrase->GetID().c_str());
}

// recheck (net173): после отклонённого выбора список фраз надо перепроверить -
// он строился шаг назад и мог устареть.
static bool build_options(CActor& actor, SSession& s, CInventoryOwner* partner, xr_vector<SAnswer>& answers,
    xr_vector<SOption>& options, bool recheck = false)
{
    CPhraseDialogManager* our = smart_cast<CPhraseDialogManager*>(&actor);
    CPhraseDialogManager* other = smart_cast<CPhraseDialogManager*>(partner);
    for (int guard = 0; guard < 16; ++guard)
    {
        options.clear();
        if (!s.current)
        {
            our->UpdateAvailableDialogs(other);
            for (const DIALOG_SHARED_PTR& d : our->AvailableDialogs())
                options.push_back({d->DialogCaption(), d->GetDialogID(), d->GetPhrase("0")->IsFinalizer()});
            return true;
        }
        if (!s.current->IsWeSpeaking(our))
            return false;
        // Одна «пустышка» - игрок ничего не выбирает, фраза говорится сама.
        if (!s.current->PhraseList().empty() && s.current->allIsDummy())
        {
            CPhrase* phrase = s.current->PhraseList()[Random.randI(int(s.current->PhraseList().size()))];
            say(actor, s, phrase->GetID(), answers);
            continue;
        }
        for (CPhrase* phrase : s.current->PhraseList())
            if (!recheck || phrase_still_valid(actor, partner, s, phrase))
                options.push_back({s.current->GetPhraseText(phrase->GetID()), phrase->GetID(), phrase->IsFinalizer()});
        return false;
    }
    return !s.current;
}

static CInventoryOwner* partner_of(CActor& actor, const SSession& s)
{
    CInventoryOwner* partner = actor.GetTalkPartner();
    if (!partner)
        partner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(s.partner));
    return partner;
}

void start(CActor& actor, CInventoryOwner* partner, bool disable_break)
{
    SSession& s = s_sessions[actor.ID()];
    s = SSession();
    s.partner = partner->object_id();
    s.disable_break = disable_break;

    xr_vector<SAnswer> answers;
    xr_vector<SOption> options;
    s_sink = &answers;
    // Зеркало CUITalkWnd::InitOthersStartDialog: собеседник начинает сам.
    CPhraseDialogManager* our = smart_cast<CPhraseDialogManager*>(&actor);
    CPhraseDialogManager* other = smart_cast<CPhraseDialogManager*>(partner);
    other->UpdateAvailableDialogs(our);
    if (!other->AvailableDialogs().empty())
    {
        s.current = other->AvailableDialogs().front();
        other->InitDialog(our, s.current);
        answers.push_back({false, partner->Name(), s.current->GetPhraseText("0")});
        other->SayPhrase(s.current, "0");
        if (!s.current || s.current->IsFinished())
            s.current = DIALOG_SHARED_PTR((CPhraseDialog*)nullptr);
    }
    const bool topic = build_options(actor, s, partner, answers, options);
    s_sink = nullptr;
    Msg("* net162 talk start: actor #%u with [%s] #%u", u32(actor.ID()), partner->Name(), u32(s.partner));
    send_view(actor, &s, answers, options, topic);
}

void select(CActor& actor, pcstr value)
{
    auto it = s_sessions.find(actor.ID());
    if (it == s_sessions.end() || !actor.IsTalking())
    {
        Msg("! net162 talk select [%s]: actor #%u is not talking", value, u32(actor.ID()));
        return;
    }
    SSession& s = it->second;
    CInventoryOwner* partner = partner_of(actor, s);
    if (!partner)
    {
        close(actor);
        return;
    }
    CPhraseDialogManager* our = smart_cast<CPhraseDialogManager*>(&actor);
    CPhraseDialogManager* other = smart_cast<CPhraseDialogManager*>(partner);
    const shared_str id = value;

    xr_vector<SAnswer> answers;
    xr_vector<SOption> options;
    s_sink = &answers;
    shared_str phrase_id;
    bool valid = false;
    if (!s.current)
    {
        // Зеркало CUITalkWnd::AskQuestion, режим тем.
        // net173: список тем строился шаг назад; с тем же НПС мог говорить
        // другой игрок и изменить мир (взять/сдать квест) - пересчитать.
        our->UpdateAvailableDialogs(other);
        if (our->HaveAvailableDialog(id))
        {
            s.current = our->GetDialogByID(id);
            our->InitDialog(other, s.current);
            phrase_id = "0";
            valid = true;
        }
    }
    else
    {
        for (CPhrase* phrase : s.current->PhraseList())
            if (phrase->GetID() == id)
            {
                // net173: предусловие фразы проверялось, когда строился
                // список (CPhraseDialog::SayPhrase), а действие исполняется без
                // проверки. Два игрока у одного НПС видят одну «сдать квест» -
                // награда сработала бы дважды. Проверка на момент выбора, с теми
                // же аргументами: говорит актёр, предыдущую фразу сказал НПС.
                if (phrase_still_valid(actor, partner, s, phrase))
                {
                    phrase_id = id;
                    valid = true;
                }
                else
                    Msg("~ net173 talk select [%s]: precondition no longer holds for actor #%u", value,
                        u32(actor.ID()));
                break;
            }
    }
    if (valid)
        say(actor, s, phrase_id, answers);
    else
        Msg("! net162 talk select [%s]: not available for actor #%u - resending view", value, u32(actor.ID()));
    const bool topic = build_options(actor, s, partner, answers, options, !valid);
    s_sink = nullptr;
    send_view(actor, &s, answers, options, topic);
}

void close(CActor& actor)
{
    auto it = s_sessions.find(actor.ID());
    if (it != s_sessions.end())
        s_sessions.erase(it);
    if (actor.IsTalking())
        actor.StopTalk();
    send_view(actor, nullptr, {}, {}, false);
}

void update(CActor& actor)
{
    if (s_sessions.empty())
        return;
    auto it = s_sessions.find(actor.ID());
    if (it == s_sessions.end())
        return;
    // Партнёр прервал (бой, смерть, скрипт) - закрыть окно у клиента.
    if (!actor.IsTalking() || !partner_of(actor, it->second))
    {
        Msg("* net162 talk ended on server for actor #%u", u32(actor.ID()));
        close(actor);
    }
}

void apply_view(CActor& actor, NET_Packet& P)
{
    CUIGameSP* ui = smart_cast<CUIGameSP*>(CurrentGameUI());
    if (!ui)
        return;
    const bool open = P.r_u8() != 0;
    if (!open)
    {
        ui->TalkMenu->RemoteClose();
        return;
    }
    const u16 partner_id = P.r_u16();
    const u8 flags = P.r_u8(); // net166: 1 - нельзя прервать, 2 - торговля, 4 - механик
    const bool disable_break = (flags & 1) != 0;
    const bool topic = P.r_u8() != 0;

    CUITalkWnd::SRemoteView view;
    view.topic = topic;
    const u8 na = P.r_u8();
    for (u8 i = 0; i < na; ++i)
    {
        CUITalkWnd::SRemoteLine line;
        line.is_me = P.r_u8() != 0;
        P.r_stringZ(line.speaker);
        P.r_stringZ(line.text);
        view.answers.push_back(line);
    }
    const u8 no = P.r_u8();
    for (u8 i = 0; i < no; ++i)
    {
        CUITalkWnd::SRemoteOption option;
        P.r_stringZ(option.text);
        P.r_stringZ(option.value);
        option.finalizer = P.r_u8() != 0;
        view.options.push_back(option);
    }
    CInventoryOwner* partner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(partner_id));
    if (!partner)
    {
        Msg("! net162 talk view: partner #%u not found on client", u32(partner_id));
        return;
    }
    // net166: разрешение торговли на клиенте - как на сервере (окно торговли
    // проверяет его у обоих).
    if (flags & 2)
        partner->EnableTrade();
    else
        partner->DisableTrade();
    view.trade = (flags & 2) != 0;
    view.mechanic = (flags & 4) != 0;
    ui->TalkMenu->RemoteApply(&actor, partner, disable_break, view);
}
} // namespace remote_talk
