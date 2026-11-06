// net190 (R3): разговор игрока на сервере - см. talk.h. Перенесён из
// actor_communication.cpp (net162, net166, net173) без изменения логики.
#include "pch_script.h"

#include "mp/core/session.h"
#include "mp/server/talk.h"

#include "actor/Actor.h"
#include "character_info.h"
#include "gameplay/dialogs/Phrase.h"
#include "gameplay/dialogs/PhraseDialog.h"
#include "gameplay/dialogs/PhraseDialogManager.h"
#include "inventory/InventoryOwner.h"

namespace mp::server::talk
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
    u16 partner{ u16(-1) };
    DIALOG_SHARED_PTR current;
    bool disable_break{ false };
};

static xr_map<u16, SSession> s_sessions;
static xr_vector<SAnswer>* s_sink = nullptr; // реплики идущего шага

bool capture_answer(pcstr text, pcstr speaker)
{
    if (!s_sink)
        return false;
    s_sink->push_back({ false, speaker, text });
    return true;
}

static void send_view(const ServerAuthority& server, CActor& actor, const SSession* s, const xr_vector<SAnswer>& answers, const xr_vector<SOption>& options,
    bool topic)
{
    const std::optional<mp::session::Owner> owner = mp::session::owner_of(server, actor); // net187
    if (!owner)
        return;
    // net186: вид - mp::protocol::DialogView (строк не больше max_lines).
    mp::protocol::DialogView view;
    view.open = s != nullptr;
    if (s)
    {
        view.partner = mp::object_id(s->partner);
        view.no_break = s->disable_break;
        // net166: флаги окна - как их видит сервер (торговлю разрешают
        // скрипты хоста: xr_meet -> enable_trade).
        if (CInventoryOwner* partner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(s->partner)))
        {
            view.trade = partner->IsTradeEnabled() && smart_cast<CInventoryOwner*>(&actor)->IsTradeEnabled();
            view.mechanic = partner->SpecificCharacter().upgrade_mechanic();
        }
        view.topic = topic;
        constexpr u32 max_lines = mp::protocol::DialogView::max_lines;
        const u32 na = std::min<u32>(u32(answers.size()), max_lines);
        for (u32 i = 0; i < na; ++i)
            view.answers.push_back({ answers[i].is_me, answers[i].speaker, answers[i].text });
        const u32 no = std::min<u32>(u32(options.size()), max_lines);
        for (u32 i = 0; i < no; ++i)
            view.options.push_back({ options[i].text, options[i].value, options[i].finalizer });
    }
    player_msg::to_client(server, owner->client, owner->actor, view);
    DiagMsg("~ net162 talk view -> client 0x%08x: actor #%u %s answers=%u options=%u topic=%d", owner->client.value(), u32(actor.ID()), s ? "open" : "close",
        u32(answers.size()), u32(options.size()), topic ? 1 : 0);
}

static void say(CActor& actor, SSession& s, const shared_str& phrase_id, xr_vector<SAnswer>& answers)
{
    CPhraseDialogManager* our = smart_cast<CPhraseDialogManager*>(&actor);
    answers.push_back({ true, actor.Name(), s.current->GetPhraseText(phrase_id) });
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
    return phrase->GetScriptHelper()
        ->Precondition(speaker, listener, s.current->GetDialogID().c_str(), s.current->GetLastPhraseID().c_str(), phrase->GetID().c_str());
}

// recheck (net173): после отклонённого выбора список фраз надо перепроверить -
// он строился шаг назад и мог устареть.
static bool build_options(CActor& actor, SSession& s, CInventoryOwner* partner, xr_vector<SAnswer>& answers, xr_vector<SOption>& options, bool recheck = false)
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
                options.push_back({ d->DialogCaption(), d->GetDialogID(), d->GetPhrase("0")->IsFinalizer() });
            return true;
        }
        if (!s.current->IsWeSpeaking(our))
            return false;
        // Одна «пустышка» - игрок ничего не выбирает, фраза говорится сама.
        if (!s.current->PhraseList().empty() && s.current->allIsDummy())
        {
            CPhrase* phrase = s.current->PhraseList()[size_t(Random.randI(int(s.current->PhraseList().size())))];
            say(actor, s, phrase->GetID(), answers);
            continue;
        }
        for (CPhrase* phrase : s.current->PhraseList())
            if (!recheck || phrase_still_valid(actor, partner, s, phrase))
                options.push_back({ s.current->GetPhraseText(phrase->GetID()), phrase->GetID(), phrase->IsFinalizer() });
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

void start(const ServerAuthority& server, CActor& actor, CInventoryOwner* partner, bool disable_break)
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
        answers.push_back({ false, partner->Name(), s.current->GetPhraseText("0") });
        other->SayPhrase(s.current, "0");
        if (!s.current || s.current->IsFinished())
            s.current = DIALOG_SHARED_PTR((CPhraseDialog*)nullptr);
    }
    const bool topic = build_options(actor, s, partner, answers, options);
    s_sink = nullptr;
    Msg("* net162 talk start: actor #%u with [%s] #%u", u32(actor.ID()), partner->Name(), u32(s.partner));
    send_view(server, actor, &s, answers, options, topic);
}

void select(const ServerAuthority& server, CActor& actor, pcstr value)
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
        close(server, actor);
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
                    DiagMsg("~ net173 talk select [%s]: precondition no longer holds for actor #%u", value, u32(actor.ID()));
                break;
            }
    }
    if (valid)
        say(actor, s, phrase_id, answers);
    else
        Msg("! net162 talk select [%s]: not available for actor #%u - resending view", value, u32(actor.ID()));
    const bool topic = build_options(actor, s, partner, answers, options, !valid);
    s_sink = nullptr;
    send_view(server, actor, &s, answers, options, topic);
}

void close(const ServerAuthority& server, CActor& actor)
{
    auto it = s_sessions.find(actor.ID());
    if (it != s_sessions.end())
        s_sessions.erase(it);
    if (actor.IsTalking())
        actor.StopTalk();
    send_view(server, actor, nullptr, {}, {}, false);
}

void update(const ServerAuthority& server, CActor& actor)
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
        close(server, actor);
    }
}
} // namespace mp::server::talk
