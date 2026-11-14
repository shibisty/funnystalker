// net1250 (G1b.18): менеджер диалогов сталкера - компонент (см. ai/stalker/stalker_talk.h). Собеседник в диалоге -
// менеджер; объект за ним даёт dialog_object() (у актёра и торговца менеджер - сам объект, у сталкера - владелец).
#include "pch_script.h"
#include "AI_PhraseDialogManager.h"
#include "PhraseDialog.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/stalker/stalker_talk.h"
#include "inventory/InventoryOwner.h"

namespace
{
class CStalkerDialogManager final : public CAI_PhraseDialogManager
{
public:
    explicit CStalkerDialogManager(CAI_Stalker& owner) : m_owner(owner) {}
    CGameObject* dialog_object() const override { return &m_owner; }

private:
    CAI_Stalker& m_owner;
};
} // namespace

CAI_PhraseDialogManager* ai_phrase_dialog_manager(CGameObject* object)
{
    if (!object)
        return nullptr;
    if (CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(object))
        return stalker->dialog_manager();
    return smart_cast<CAI_PhraseDialogManager*>(object);
}
CAI_PhraseDialogManager* ai_phrase_dialog_manager(CInventoryOwner* owner)
{
    return owner ? ai_phrase_dialog_manager(smart_cast<CGameObject*>(owner)) : nullptr;
}
CPhraseDialogManager* phrase_dialog_manager(CGameObject* object)
{
    if (!object)
        return nullptr;
    if (CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(object))
        return stalker->dialog_manager();
    return smart_cast<CPhraseDialogManager*>(object);
}
CPhraseDialogManager* phrase_dialog_manager(CInventoryOwner* owner)
{
    return owner ? phrase_dialog_manager(smart_cast<CGameObject*>(owner)) : nullptr;
}

static const bool s_stalker_talk_hooks = []
{
    stalker_talk::hooks_t& h = stalker_talk::hooks;
    h.create = [](CAI_Stalker& owner) -> CAI_PhraseDialogManager* { return xr_new<CStalkerDialogManager>(owner); };
    h.destroy = [](CAI_PhraseDialogManager*& m) { xr_delete(m); };
    h.start_dialog = [](CAI_PhraseDialogManager* m) { return m->GetStartDialog(); };
    h.set_start_dialog = [](CAI_PhraseDialogManager* m, const shared_str& d) { m->SetStartDialog(d); };
    return true;
}();
