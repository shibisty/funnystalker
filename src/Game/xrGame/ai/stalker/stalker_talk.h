#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net1250 (G1b.18): разговор сталкера - компонент, не база. Раньше CAI_Stalker наследовал CAI_PhraseDialogManager
// (домен: диалоги, Lua, UI разговора), и механизм тащил его конструктор, деструктор (векторы
// intrusive_ptr<CPhraseDialog>) и все виртуальные методы. Теперь сталкер держит менеджер по указателю; создаёт,
// удаляет и сериализует стартовый диалог через эту таблицу (экземпляр - ai_stalker.cpp, заполняет домен
// gameplay/dialogs/stalker_dialogs.cpp при загрузке модуля). Доступ к менеджеру из домена -
// ai_phrase_dialog_manager()/phrase_dialog_manager() (gameplay/dialogs/AI_PhraseDialogManager.h).
class CAI_Stalker;
class CAI_PhraseDialogManager;

namespace stalker_talk
{
struct hooks_t
{
    CAI_PhraseDialogManager* (*create)(CAI_Stalker& owner){};
    void (*destroy)(CAI_PhraseDialogManager*& manager){};
    shared_str (*start_dialog)(CAI_PhraseDialogManager* manager){};
    void (*set_start_dialog)(CAI_PhraseDialogManager* manager, const shared_str& dialog){};
};
extern XRGAMEPLAY_DATA hooks_t hooks;

inline CAI_PhraseDialogManager* create(CAI_Stalker& owner) { return hooks.create ? hooks.create(owner) : nullptr; }
inline void destroy(CAI_PhraseDialogManager*& manager)
{
    if (manager)
        hooks.destroy(manager);
}
inline shared_str start_dialog(CAI_PhraseDialogManager* manager) { return manager ? hooks.start_dialog(manager) : shared_str(); }
inline void set_start_dialog(CAI_PhraseDialogManager* manager, const shared_str& dialog)
{
    if (manager)
        hooks.set_start_dialog(manager, dialog);
}
} // namespace stalker_talk
