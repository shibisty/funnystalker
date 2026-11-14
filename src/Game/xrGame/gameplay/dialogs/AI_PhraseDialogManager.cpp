///////////////////////////////////////////////////////////////
// AI_PhraseDialogManager.cpp
// Класс, от которого наследуются NPC персонажи, ведущие диалог
// с актером
//
///////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "AI_PhraseDialogManager.h"
#include "PhraseDialog.h"
#include "inventory/InventoryOwner.h"
#include "character_info.h"
#include "objects/base/GameObject.h"
#include "gameplay/relations/relation_registry.h"

CAI_PhraseDialogManager::CAI_PhraseDialogManager() = default;

void CAI_PhraseDialogManager::ReceivePhrase(DIALOG_SHARED_PTR& phrase_dialog)
{
    AnswerPhrase(phrase_dialog);
    CPhraseDialogManager::ReceivePhrase(phrase_dialog);
}
#include "ui/game/UIGameSP.h"
#include "level/Level.h"
#include "ui/UITalkWnd.h"
#include "mp/server/talk.h" // net162, net190

void CAI_PhraseDialogManager::AnswerPhrase(DIALOG_SHARED_PTR& phrase_dialog)
{
    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(dialog_object()); // net1250 (G1b.18)
    THROW(pInvOwner);
    CPhraseDialogManager* partner = phrase_dialog->OurPartner(this); // net1250 (G1b.18)
    CGameObject* pOthersGO = partner ? partner->dialog_object() : nullptr;
    THROW(pOthersGO);
    CInventoryOwner* pOthersIO = smart_cast<CInventoryOwner*>(pOthersGO);
    THROW(pOthersIO);

    if (!phrase_dialog->IsFinished())
    {
        CHARACTER_GOODWILL attitude = RELATION_REGISTRY().GetAttitude(pOthersIO, pInvOwner);

        xr_vector<int> phrases;
        CHARACTER_GOODWILL phrase_goodwill = NO_GOODWILL;
        //если не найдем более подходяещей выводим фразу
        //последнюю из списка (самую грубую)
        int phrase_num = phrase_dialog->PhraseList().size() - 1;
        for (u32 i = 0; i < phrase_dialog->PhraseList().size(); ++i)
        {
            phrase_goodwill = phrase_dialog->PhraseList()[phrase_num]->GoodwillLevel();
            if (attitude >= phrase_goodwill)
            {
                phrase_num = i;
                break;
            }
        }

        for (u32 i = 0; i < phrase_dialog->PhraseList().size(); i++)
        {
            if (phrase_goodwill == phrase_dialog->PhraseList()[phrase_num]->GoodwillLevel())
                phrases.push_back(i);
        }

        phrase_num = phrases[Random.randI(0, phrases.size())];

        shared_str phrase_id = phrase_dialog->PhraseList()[phrase_num]->GetID();

        // net162: разговор удалённого игрока идёт на сервере без окна - реплика
        // уходит в вид для его клиента (mp/server/talk.h), а не в серверное окно.
        if (!mp::server::talk::capture_answer(phrase_dialog->GetPhraseText(phrase_id), pInvOwner->Name()))
        {
            CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
            pGameSP->TalkMenu->AddAnswer(phrase_dialog->GetPhraseText(phrase_id), pInvOwner->Name());
        }

        CPhraseDialogManager::SayPhrase(phrase_dialog, phrase_id);
    }
}

void CAI_PhraseDialogManager::SetStartDialog(shared_str phrase_dialog) { m_sStartDialog = phrase_dialog; }
void CAI_PhraseDialogManager::SetDefaultStartDialog(shared_str phrase_dialog) { m_sDefaultStartDialog = phrase_dialog; }
void CAI_PhraseDialogManager::RestoreDefaultStartDialog() { m_sStartDialog = m_sDefaultStartDialog; }
void CAI_PhraseDialogManager::UpdateAvailableDialogs(CPhraseDialogManager* partner)
{
    m_AvailableDialogs.clear();
    m_CheckedDialogs.clear();

    if (m_sStartDialog.c_str())
        inherited::AddAvailableDialog(m_sStartDialog.c_str(), partner);
    inherited::AddAvailableDialog("hello_dialog", partner);

    inherited::UpdateAvailableDialogs(partner);
}
