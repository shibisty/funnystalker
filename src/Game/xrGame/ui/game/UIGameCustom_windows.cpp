// net1213 (G3.1c-7): окна игрового UI - домен. Держатель CUIGameCustom (UIGameCustom.cpp) - механизм: кастомные
// статики, диалоги, список карт; создание/показ меню актёра, ПДА, главного окна, сообщений, рендер предметов
// актёра - здесь (DOMAIN, FILE_OVERRIDE в game_layers.py). Перенос без изменений кода.
#include "pch_script.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "UIGameCustom.h"
#include "level/Level.h"
#include "ui/UIXmlInit.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "Core/xrCore/common/object_broker.h"

#include "inventory/InventoryOwner.h"
#include "ui/UIActorMenu.h"
#include "ui/UIPdaWnd.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIMessagesWindow.h"
#include "ui/UIHudStatesWnd.h"
#include "actor/Actor.h"
#include "inventory/Inventory.h"
#include "game/game_cl_base.h"

#include "ui/UICellItem.h" //Alundaio
#include "ui/rml_game.h" // net975 (U5.3): HUD на новом интерфейсе
//#include "script_game_object.h" //Alundaio


EGameIDs ParseStringToGameType(const char* str);

struct predicate_find_stat
{
    const char* id;
    predicate_find_stat(const char* id) { this->id = id; }
    bool operator()(StaticDrawableWrapper* s) { return s->m_name == id; }
};

CUIGameCustom::CUIGameCustom()
{
    MsgConfig = nullptr;
    ActorMenu = nullptr;
    PdaMenu = nullptr;
    Window = nullptr;
    UIMainIngameWnd = nullptr;
    m_pMessagesWnd = nullptr;
    ShowGameIndicators(true);
    ShowCrosshair(true);

    InventoryUtilities::CreateShaders();
}

extern XRGAMEPLAY_DATA bool g_b_ClearGameCaptions; // net1244 (G1b.8): определение - UIGameCustom.cpp (механизм), его ставит сеть уровня

CUIGameCustom::~CUIGameCustom()
{
    InventoryUtilities::DestroyShaders();

    delete_data(CustomStatics);
    g_b_ClearGameCaptions = false;
}

void CUIGameCustom::OnUIReset()
{
    InventoryUtilities::DestroyShaders();
    InventoryUtilities::CreateShaders();
}

void CUIGameCustom::OnFrame()
{
    CDialogHolder::OnFrame();
    rml_game::game_frame(); // net977: отложенные действия нового интерфейса
    for (auto item : CustomStatics)
        item->Update();
    auto comparer = [](
        const StaticDrawableWrapper* s1, const StaticDrawableWrapper* s2) { return s1->IsActual() > s2->IsActual(); };
    std::sort(CustomStatics.begin(), CustomStatics.end(), comparer);
    while (!CustomStatics.empty() && !CustomStatics.back()->IsActual())
    {
        delete_data(CustomStatics.back());
        CustomStatics.pop_back();
    }
    if (g_b_ClearGameCaptions)
    {
        delete_data(CustomStatics);
        g_b_ClearGameCaptions = false;
    }
    Window->Update();
    // update windows
    if (GameIndicatorsShown() && psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
        UIMainIngameWnd->Update();
    m_pMessagesWnd->Update();
}

void CUIGameCustom::Render()
{
    rml_game::hud_frame(); // net975
    // net989 (U7.1): надписи и картинки HUD (custom statics), сетка прицела и рамки бинокля при новом HUD рисует он
    // (зеркало окон, rml_game::statics_frame)
    const bool rml = rml_game::hud_enabled();
    for (StaticDrawableWrapper* item : CustomStatics)
        if (!rml)
            item->Draw();
    Window->Draw();
    CEntity* pEntity = smart_cast<CEntity*>(Level().CurrentEntity());
    if (pEntity)
    {
        CActor* pActor = smart_cast<CActor*>(pEntity);
        if (pActor && pActor->HUDview() && pActor->g_Alive() &&
            psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        {
            CInventory& inventory = pActor->inventory();
            u16 lastSlot = inventory.LastSlot();
            for (u16 slot = inventory.FirstSlot(); slot <= lastSlot; slot++)
            {
                CInventoryItem* item = inventory.ItemFromSlot(slot);
                if (item && item->render_item_ui_query() && !rml)
                    item->render_item_ui();
            }
        }
        if (GameIndicatorsShown() && psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
            UIMainIngameWnd->Draw();
    }
    m_pMessagesWnd->Draw();
    DoRenderDialogs();
}

StaticDrawableWrapper* CUIGameCustom::AddCustomStatic_domain(const char* id, bool singleInstance, float ttlDefault /*= -1.0f*/)
{
    if (singleInstance)
    {
        const auto it = std::find_if(CustomStatics.begin(), CustomStatics.end(), predicate_find_stat(id));
        if (it != CustomStatics.end())
            return *it;
    }

    CustomStatics.push_back(xr_new<StaticDrawableWrapper>());
    StaticDrawableWrapper* sss = CustomStatics.back();
    sss->m_static = xr_new<CUIStatic>(id);
    sss->m_name = id;
    CUIXmlInit::InitStatic(*MsgConfig, id, 0, sss->m_static);
    float ttl = MsgConfig->ReadAttribFlt(id, 0, "ttl", ttlDefault);
    if (ttl > 0.0f)
        sss->m_endTime = Device.fTimeGlobal + ttl;
    return sss;
}

StaticDrawableWrapper* CUIGameCustom::GetCustomStatic(const char* id)
{
    auto it = std::find_if(CustomStatics.begin(), CustomStatics.end(), predicate_find_stat(id));
    if (it != CustomStatics.end())
        return *it;
    return nullptr;
}

void CUIGameCustom::RemoveCustomStatic(const char* id)
{
    auto it = std::find_if(CustomStatics.begin(), CustomStatics.end(), predicate_find_stat(id));
    if (it != CustomStatics.end())
    {
        delete_data(*it);
        CustomStatics.erase(it);
    }
}

void CUIGameCustom::OnInventoryAction(PIItem item, u16 actionType)
{
    if (ActorMenu->IsShown())
        ActorMenu->OnInventoryAction(item, actionType);
}

#include "ui/UIGameTutorial.h"
// XXX nitrocaster: move to appropriate header
extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

bool CUIGameCustom::ShowActorMenu()
{
    if (ActorMenu->IsShown())
    {
        ActorMenu->HideDialog();
    }
    else
    {
        HidePdaMenu();
        auto actor = smart_cast<CInventoryOwner*>(Level().CurrentViewEntity());
        VERIFY(actor);
        ActorMenu->SetActor(actor);
        ActorMenu->SetMenuMode(mmInventory);
        ActorMenu->ShowDialog(true);
    }
    return true;
}

void CUIGameCustom::HideActorMenu()
{
    if (ActorMenu->IsShown())
        ActorMenu->HideDialog();
}

//Alundaio:
void CUIGameCustom::UpdateActorMenu()
{
    if (ActorMenu->IsShown())
    {
        ActorMenu->UpdateActor();
        ActorMenu->RefreshCurrentItemCell();
    }
}

CScriptGameObject* CUIGameCustom::CurrentItemAtCell()
{
    CUICellItem* itm = ActorMenu->CurrentItem();
    if (!itm->m_pData)
        return nullptr;

    PIItem IItm = static_cast<PIItem>(itm->m_pData);
    if (!IItm)
        return nullptr;

    CGameObject* GO = smart_cast<CGameObject*>(IItm);

    if (GO)
        return GO->lua_game_object();

    return nullptr;
}
//-Alundaio

void CUIGameCustom::HideMessagesWindow()
{
    if (m_pMessagesWnd->IsShown())
        m_pMessagesWnd->Show(false);
}

void CUIGameCustom::ShowMessagesWindow()
{
    if (!m_pMessagesWnd->IsShown())
        m_pMessagesWnd->Show(true);
}

bool CUIGameCustom::ShowPdaMenu()
{
    if (PdaMenu->IsShown())
    {
        PdaMenu->HideDialog();
        return false;
    }
    HideActorMenu();
    PdaMenu->ShowDialog(true);
    return true;
}

void CUIGameCustom::HidePdaMenu()
{
    if (PdaMenu->IsShown())
        PdaMenu->HideDialog();
}

void CUIGameCustom::UnLoad()
{
    rml_game::hud_close(); // net975
    xr_delete(MsgConfig);
    xr_delete(ActorMenu);
    xr_delete(PdaMenu);
    xr_delete(Window);
    xr_delete(UIMainIngameWnd);
    xr_delete(m_pMessagesWnd);
}

void CUIGameCustom::Load()
{
    if (!g_pGameLevel)
        return;

    ZoneScoped;

    R_ASSERT(!MsgConfig);
    MsgConfig = xr_new<CUIXml>();
    MsgConfig->Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_custom_msgs.xml");
    R_ASSERT(!ActorMenu);
    ActorMenu = xr_new<CUIActorMenu>();
    R_ASSERT(!PdaMenu);
    PdaMenu = xr_new<CUIPdaWnd>();
    R_ASSERT(!Window);
    Window = xr_new<CUIWindow>("Window");
    R_ASSERT(!UIMainIngameWnd);
    UIMainIngameWnd = xr_new<CUIMainIngameWnd>();
    UIMainIngameWnd->Init();
    R_ASSERT(!m_pMessagesWnd);
    m_pMessagesWnd = xr_new<CUIMessagesWindow>();
    Init(0);
    Init(1);
    Init(2);
}

void CUIGameCustom::OnConnected_domain()
{
    if (!g_pGameLevel)
        return;
    if (!UIMainIngameWnd)
        Load();
    UIMainIngameWnd->OnConnected();
}

void CUIGameCustom::CommonMessageOut_domain(LPCSTR text) { m_pMessagesWnd->AddLogMessage(text); }
void CUIGameCustom::UpdatePda() { GetPdaMenu().UpdatePda(); }
void CUIGameCustom::update_fake_indicators(u8 type, float power)
{
    UIMainIngameWnd->get_hud_states()->FakeUpdateIndicatorType(type, power);
}

void CUIGameCustom::enable_fake_indicators(bool enable)
{
    UIMainIngameWnd->get_hud_states()->EnableFakeIndicators(enable);
}

bool CUIGameCustom::FillDebugTree(const CUIDebugState& debugState)
{
#ifndef MASTER_GOLD
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_OpenOnArrow;
    if (debugState.selected == this)
        flags |= ImGuiTreeNodeFlags_Selected;

    const bool open = ImGui::TreeNodeEx(this, flags, "Game UI (%s)", CUIGameCustom::GetDebugType());
    if (ImGui::IsItemClicked())
        debugState.select(this);

    if (open)
    {
        CDialogHolder::FillDebugTree(debugState);
        Window->FillDebugTree(debugState);
        ActorMenu->FillDebugTree(debugState);
        PdaMenu->FillDebugTree(debugState);
        UIMainIngameWnd->FillDebugTree(debugState);
        m_pMessagesWnd->FillDebugTree(debugState);
        for (const auto& custom_static : CustomStatics)
        {
            if (custom_static)
                custom_static->wnd()->FillDebugTree(debugState);
        }
        ImGui::TreePop();
    }

    return open;
#else
    UNUSED(debugState);
    return false;
#endif
}

void CUIGameCustom::FillDebugInfo()
{
#ifndef MASTER_GOLD
    CDialogHolder::FillDebugInfo();

    if (ImGui::CollapsingHeader(CUIGameCustom::GetDebugType()))
    {
        ImGui::Checkbox("Show game indicators", &showGameIndicators);
    }
#endif
}

// net1249 (G1b.17): регистрация тел CUIGameCustom в таблице механизма
static const bool s_ui_game_custom_hooks = []
{
    ui_game_custom_hooks.AddCustomStatic = &CUIGameCustom::AddCustomStatic_domain;
    ui_game_custom_hooks.CommonMessageOut = &CUIGameCustom::CommonMessageOut_domain;
    ui_game_custom_hooks.OnConnected = &CUIGameCustom::OnConnected_domain;
    return true;
}();
