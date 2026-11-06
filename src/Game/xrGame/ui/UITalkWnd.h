#pragma once
#include "UIDialogWnd.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "Engine/UI/xrUI/Buttons/UIButton.h"
#include "Engine/UI/xrUI/EditBox/UIEditBox.h"
#include "Engine/UI/xrUI/Windows/UIFrameWindow.h"
#include "gameplay/dialogs/PhraseDialogDefs.h"

class CActor;
class CInventoryOwner;
class CPhraseDialogManager;
class CUITalkDialogWnd;
// class CUITradeWnd;
///////////////////////////////////////
//
///////////////////////////////////////

class CUITalkWnd final : public CUIDialogWnd
{
private:
    typedef CUIDialogWnd inherited;
    ref_sound m_sound;
    void PlaySnd(LPCSTR text);
    void StopSnd();

public:
    CUITalkWnd();

    IC bool playing_sound() { return !!m_sound._feedback(); }
    IC CInventoryOwner* OthersInvOwner() const { return m_pOthersInvOwner; };
    void InitTalkWnd();

    virtual bool StopAnyMove() { return true; }
    bool NeedCursor() const override; // net978: при новом интерфейсе курсор - у него
    virtual void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = NULL);

    virtual void Draw();
    virtual void Update();

    virtual void Show(bool status);

    void Stop(); // deffered
    void StopTalk();

    void UpdateQuestions();
    void NeedUpdateQuestions();
    //инициализации начального диалога собеседника
    void InitOthersStartDialog();
    virtual bool OnKeyboardAction(int dik, EUIMessages keyboard_action);
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    void SwitchToTrade();
    void SwitchToUpgrade();
    void AddIconedMessage(LPCSTR caption, LPCSTR text, LPCSTR texture_name, LPCSTR templ_name);
    void AddIconedMessage(pcstr text, pcstr texture_name, Frect texture_rect, pcstr templ_name);

    pcstr GetDebugType() override { return "CUITalkWnd"; }

    // net162 (шаг 17.4): удалённый режим - окно клиента-марионетки. Логика
    // диалога идёт на сервере (mp/server/talk.h, mp/client/talk.h), окно только показывает вид и
    // отправляет выбор/закрытие.
    struct SRemoteLine
    {
        bool is_me;
        shared_str speaker;
        shared_str text;
    };
    struct SRemoteOption
    {
        shared_str text;
        shared_str value;
        bool finalizer;
    };
    struct SRemoteView
    {
        bool topic;
        bool trade{false};    // net166
        bool mechanic{false}; // net166
        xr_vector<SRemoteLine> answers;
        xr_vector<SRemoteOption> options;
    };
    void RemoteApply(CActor* actor, CInventoryOwner* partner, bool disable_break, const SRemoteView& view);
    void RemoteClose();
    bool IsRemote() const { return m_remote; }

protected:
    //диалог
    void InitTalkDialog();
    void AskQuestion();

    void SayPhrase(const shared_str& phrase_id);

    // Функции добавления строк в листы вопросов и ответов
public:
    void AddQuestion(const shared_str& text, const shared_str& id, int number, bool b_finalizer);
    void AddAnswer(const shared_str& text, LPCSTR SpeakerName);
    bool b_disable_break;

protected:
    CUITalkDialogWnd* UITalkDialogWnd;

    CActor* m_pActor;
    CInventoryOwner* m_pOurInvOwner;
    CInventoryOwner* m_pOthersInvOwner;

    CPhraseDialogManager* m_pOurDialogManager;
    CPhraseDialogManager* m_pOthersDialogManager;

    bool m_bNeedToUpdateQuestions;

    //текущий диалог, если NULL, то переходим в режим выбора темы
    DIALOG_SHARED_PTR m_pCurrentDialog;

    bool m_remote{false};         // net162: окно ведёт сервер
    bool m_remote_closing{false}; // net162: закрытие пришло с сервера - не отвечать ему
    bool m_remote_trade{false};    // net166: сервер разрешил торговлю
    bool m_remote_mechanic{false}; // net166: собеседник - механик
    void RemoteSendSelect(const shared_str& value); // net162/net186
    void RemoteSendClose();
    bool TopicMode();
    void ToTopicMode();
};
