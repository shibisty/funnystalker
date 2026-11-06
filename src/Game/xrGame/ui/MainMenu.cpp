#include "StdAfx.h"
#include "MainMenu.h"
#include "ui/rml_game.h" // net971 (U5.2)
#include "ui/UIDialogWnd.h"
#include "ui/UIMessageBoxEx.h"
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/IGame_Level.h"
#include "Engine/xrEngine/CameraManager.h"
#include "Engine/xrEngine/xr_level_controller.h"
#include "Engine/UI/xrUI/XML/UITextureMaster.h"
#include "ui/UIXmlInit.h"
#include <SDL.h>
#include "Engine/UI/xrUI/Buttons/UIBtnHint.h"
#include "Engine/UI/xrUI/Cursor/UICursor.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "Game/xrGame/entities/object_item_script.h"
#include "game/game_type.h"
#include "utils/RegistryFuncs.h"

#include "Core/xrCore/common/object_broker.h"

#include "Engine/xrEngine/xr_input.h"

// fwd. decl.
extern ENGINE_API bool bShowPauseString;

//#define DEMO_BUILD

// Порядок - как в CMainMenu::EErrorDlg.
constexpr cpcstr ErrMsgBoxTemplate[] =
{
    "message_box_invalid_pass",
    "message_box_invalid_host",
    "message_box_session_full",
    "message_box_server_reject",
    "message_box_different_version",
    "msg_box_kicked_by_server",
    "msg_box_error_loading",
};
static_assert(std::size(ErrMsgBoxTemplate) == CMainMenu::ErrMax, "ErrMsgBoxTemplate out of sync with EErrorDlg");

extern bool b_shniaganeed_pp;

CMainMenu* MainMenu() { return (CMainMenu*)g_pGamePersistent->m_pMainMenu; };


CMainMenu::CMainMenu()
{
    ZoneScoped;

    class CResetEventCb : public CEventNotifierCallbackWithCid
    {
        CMainMenu* m_mainmenu;

    public:
        CResetEventCb(CID cid, CMainMenu* mm) : CEventNotifierCallbackWithCid(cid), m_mainmenu(mm) {}
        void ProcessEvent() override
        {
            if (m_mainmenu->IsActive())
                m_mainmenu->ReloadUI();
            else
                m_mainmenu->DestroyInternal(true);
        }
    };

    m_script_reset_event_cid = ai().template Subscribe<CResetEventCb>(CAI_Space::EVENT_SCRIPT_ENGINE_RESET, this);

    m_Flags.zero();
    m_startDialog = NULL;
    m_screenshotFrame = u32(-1);
    if (Device.b_is_Ready)
        OnDeviceCreate();
    g_btnHint = NULL;
    g_statHint = NULL;
    m_deactivated_frame = 0;

    //-------------------------------------------

    m_NeedErrDialog = ErrNoError;
    m_start_time = 0;

    GetPlayerName();

    if (!GEnv.isDedicatedServer)
    {
        g_btnHint = xr_new<CUIButtonHint>();
        g_statHint = xr_new<CUIButtonHint>();

        // net181: слот на каждый шаблон, даже если шаблона нет в xml - раньше
        // pop_back сдвигал индексы EErrorDlg относительно m_pMB_ErrDlgs.
        for (cpcstr name : ErrMsgBoxTemplate)
        {
            CUIMessageBoxEx* msgBox = xr_new<CUIMessageBoxEx>();
            if (!msgBox->InitMessageBox(name))
                xr_delete(msgBox);
            m_pMB_ErrDlgs.push_back(msgBox);
        }
    }

    Device.seqFrame.Add(this, REG_PRIORITY_LOW - 1000);
}

CMainMenu::~CMainMenu()
{
    Device.seqFrame.Remove(this);

    xr_delete(g_btnHint);
    xr_delete(g_statHint);

    xr_delete(m_startDialog);

    delete_data(m_pMB_ErrDlgs);

    ai().Unsubscribe(m_script_reset_event_cid, CAI_Space::EVENT_SCRIPT_ENGINE_RESET);
}

void CMainMenu::Activate(bool bActivate)
{
    if (m_Flags.test(flActive) == bActivate)
        return;
    if (m_Flags.test(flGameSaveScreenshot))
        return;
    if ((m_screenshotFrame == Device.dwFrame) || (m_screenshotFrame == Device.dwFrame - 1) ||
        (m_screenshotFrame == Device.dwFrame + 1))
        return;

    // net182: клиент-марионетка (сетевой клиент одиночной игры) живёт по времени
    // сервера: останавливать ему таймер и кадр уровня нельзя - мир у него встаёт,
    // пакеты копятся, а таймер расходится с серверным. Меню у него как в сетевой
    // игре: паузы таймера нет, уровень продолжает кадры, скрыт только его рендер.
    const bool puppet = g_pGameLevel && Level().IsPuppetClient();
    bool b_is_single = IsGameTypeSingle() && !puppet;

    if (GEnv.isDedicatedServer && bActivate)
        return;

    if (bActivate)
    {
        b_shniaganeed_pp = true;
        Device.Pause(TRUE, FALSE, TRUE, "mm_activate1");
        if (puppet)
            bShowPauseString = FALSE; // net182: мир на сервере не стоит - "пауза" врёт
        m_Flags.set(flActive | flNeedChangeCapture, TRUE);

        m_Flags.set(flRestoreCursor, GetUICursor().IsVisible());

        if (!ReloadUI())
        {
            // net182: окно меню не создалось (ошибка в ui_main_menu, пропущенная в
            // диалоге ошибки Lua). Раньше игра так и оставалась с надписью паузы,
            // курсором и без меню - выйти было некуда. Откатываем паузу.
            Msg("! main menu: ui_main_menu dialog was not created - menu stays closed");
            Device.Pause(FALSE, FALSE, TRUE, "mm_activate1 failed");
            bShowPauseString = FALSE;
            return;
        }

        m_Flags.set(flRestoreConsole, Console->bVisible);

        if (b_is_single)
            m_Flags.set(flRestorePause, Device.Paused());

        Console->Hide();

        if (b_is_single)
        {
            m_Flags.set(flRestorePauseStr, bShowPauseString);
            bShowPauseString = FALSE;
            if (!m_Flags.test(flRestorePause))
                Device.Pause(TRUE, TRUE, FALSE, "mm_activate2");
        }

        // net1004: при новом меню мир рисуется и дальше - правка настроек видна сразу, без выхода в игру
        m_keep_scene = g_pGameLevel && rml_game::menu_enabled();
        if (g_pGameLevel)
        {
            if (b_is_single)
            {
                Device.seqFrame.Remove(g_pGameLevel);
            }
            if (!m_keep_scene)
                Device.seqRender.Remove(g_pGameLevel);
            CCameraManager::ResetPP();
        };
        Device.seqRender.Add(this, 4); // 1-console 2-cursor 3-tutorial

        // net183: в меню оконного режима мышь не заперта в окне; системный
        // указатель ставим туда, где курсор игры, чтобы он не прыгнул.
        pInput->SetUIPointerMode(true);
        GetUICursor().SetUICursorPosition(GetUICursor().GetCursorPosition());

        Console->Execute("stat_memory");
    }
    else
    {
        m_deactivated_frame = Device.dwFrame;
        m_Flags.set(flActive, FALSE);
        pInput->SetUIPointerMode(false); // net183: в игре мышь снова в окне
        m_Flags.set(flNeedChangeCapture, TRUE);

        Device.seqRender.Remove(this);

        const bool show = Console->bVisible;
        if (show)
            Console->Hide();

        IR_Release();
        if (show)
            Console->Show();

        if (m_startDialog->IsShown())
            m_startDialog->HideDialog();
        if (rml_game::menu_enabled())
            rml_game::menu_close(); // net971

        CleanInternals();
        if (g_pGameLevel)
        {
            if (b_is_single)
            {
                Device.seqFrame.Add(g_pGameLevel);
            }
            if (!m_keep_scene)
                Device.seqRender.Add(g_pGameLevel);
        };
        m_keep_scene = false;
        if (m_Flags.test(flRestoreConsole))
            Console->Show();

        if (b_is_single)
        {
            if (!m_Flags.test(flRestorePause))
                Device.Pause(FALSE, TRUE, FALSE, "mm_deactivate1");

            bShowPauseString = m_Flags.test(flRestorePauseStr);
        }

        if (m_Flags.test(flRestoreCursor))
            GetUICursor().Show();

        Device.Pause(FALSE, TRUE, TRUE, "mm_deactivate2");

        /* Xottab_DUTY:

           Original code does Device.Reset() twice
           if we are in main menu and game level exist

           The first time is normal reset
           The second one happens when
           we are closing main menu

           Probable reason is that level needs to be precached

           I changed Mixed and Debug to do precache only
           instead of resetting entire Device

           XXX: find any problems that may happen
        */
        if (m_Flags.test(flNeedVidRestart))
        {
            m_Flags.set(flNeedVidRestart, FALSE);
#ifdef NDEBUG
            Device.Reset();
#else
            // Do only a precache for Debug and Mixed
            Device.PreCache(20, false);
#endif
        }
    }
}

bool CMainMenu::ReloadUI()
{
    if (m_startDialog)
    {
        if (m_startDialog->IsShown())
            m_startDialog->HideDialog();
        CleanInternals();
    }
    // net184: у клиента-марионетки фабрика создаёт скриптовые классы из их C++
    // предков (net158, CObjectItemScript::cpp_bases_only - Lua-часть объектов
    // мира исполняет хост). Под это попадало и окно главного меню: вместо
    // ui_main_menu.main_menu создавался голый CUIScriptWnd без детей - меню
    // "открывалось", но пустое и глухое к вводу. Интерфейс - не объект мира,
    // его Lua нужна и марионетке.
    const bool cpp_bases_only = CObjectItemScript::cpp_bases_only();
    CObjectItemScript::cpp_bases_only(false);
    IFactoryObject* dlg = NEW_INSTANCE(xray::make_clsid("MAIN_MNU"));
    CObjectItemScript::cpp_bases_only(cpp_bases_only);
    if (!dlg)
    {
        m_Flags.set(flActive | flNeedChangeCapture, FALSE);
        return false;
    }
    xr_delete(m_startDialog);

    m_startDialog = smart_cast<CUIDialogWnd*>(dlg);
    VERIFY(m_startDialog);
    m_startDialog->m_bWorkInPause = true;
    // net971 (U5.2): меню на новом интерфейсе - окно Lua создано (на нём держится логика CMainMenu), но не
    // показано; вместо него документ gamedata\ui\menu\main.rml. ui_rml_menu 0 - старое меню.
    if (rml_game::menu_enabled())
    {
        rml_game::menu_open();
        GetUICursor().Hide();
        return true;
    }
    m_startDialog->ShowDialog(true);
    return true;
}

bool CMainMenu::IsActive() const { return m_Flags.test(flActive); }
bool CMainMenu::CanSkipSceneRendering() { return IsActive() && !m_Flags.test(flGameSaveScreenshot) && !m_keep_scene; } // net1004

void CMainMenu::IR_OnActivate()
{
    MarkForemost(true);
}

void CMainMenu::IR_OnDeactivate()
{
    MarkForemost(false);
}

// IInputReceiver
void CMainMenu::IR_OnMousePress(int btn)
{
    if (!IsActive())
        return;

    IR_OnKeyboardPress(btn);
};

void CMainMenu::IR_OnMouseRelease(int btn)
{
    if (!IsActive())
        return;

    IR_OnKeyboardRelease(btn);
};

void CMainMenu::IR_OnMouseHold(int btn)
{
    if (!IsActive())
        return;

    IR_OnKeyboardHold(btn);
};

void CMainMenu::IR_OnMouseMove(int x, int y)
{
    if (!IsActive())
        return;
    CDialogHolder::IR_UIOnMouseMove(x, y);
};

bool IWantMyMouseBackScreamed = false;
void CMainMenu::IR_OnKeyboardPress(int dik)
{
    if (!IsActive())
        return;

    if ((pInput->iGetAsyncKeyState(SDL_SCANCODE_LALT) || pInput->iGetAsyncKeyState(SDL_SCANCODE_RALT))
        && (pInput->iGetAsyncKeyState(SDL_SCANCODE_LGUI) || pInput->iGetAsyncKeyState(SDL_SCANCODE_RGUI)))
    {
        IWantMyMouseBackScreamed = true;
        pInput->GrabInput(false);
        Device.SetWindowDraggable(true);
    }

    switch (GetBindedAction(dik))
    {
    case kSCREENSHOT:
        GEnv.Render->Screenshot();
        return;

    case kCONSOLE:
        Console->Show();
        return;

    case kEDITOR:
        Device.editor().SwitchToNextState();
        return;
    }

    CDialogHolder::IR_UIOnKeyboardPress(dik);
};

void CMainMenu::IR_OnKeyboardRelease(int dik)
{
    if (!IsActive())
        return;

    if (IWantMyMouseBackScreamed)
    {
        IWantMyMouseBackScreamed = false;
        pInput->GrabInput(true);
        Device.SetWindowDraggable(false);
    }

    CDialogHolder::IR_UIOnKeyboardRelease(dik);
};

void CMainMenu::IR_OnKeyboardHold(int dik)
{
    if (!IsActive())
        return;

    CDialogHolder::IR_UIOnKeyboardHold(dik);
};

void CMainMenu::IR_OnTextInput(pcstr text)
{
    if (!IsActive())
        return;

    CDialogHolder::IR_UIOnTextInput(text);
}

void CMainMenu::IR_OnMouseWheel(float x, float y)
{
    if (!IsActive())
        return;

    CDialogHolder::IR_UIOnMouseWheel(x, y);
}

void CMainMenu::IR_OnControllerPress(int dik, const ControllerAxisState& state)
{
    if (!IsActive())
        return;

    if (dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX)
    {
        IR_OnKeyboardPress(dik);
        return;
    }
    CDialogHolder::IR_UIOnControllerPress(dik, state);
}

void CMainMenu::IR_OnControllerRelease(int dik, const ControllerAxisState& state)
{
    if (!IsActive())
        return;

    if (dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX)
    {
        IR_OnKeyboardRelease(dik);
        return;
    }
    CDialogHolder::IR_UIOnControllerRelease(dik, state);
}

void CMainMenu::IR_OnControllerHold(int dik, const ControllerAxisState& state)
{
    if (!IsActive())
        return;

    if (dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX)
    {
        IR_OnKeyboardHold(dik);
        return;
    }
    CDialogHolder::IR_UIOnControllerHold(dik, state);
}

// net1004: при живой сцене меню-PP нет - иначе phase_combine выключает TAA/DLSS, туман, отражения, кубы окружения
bool CMainMenu::OnRenderPPUI_query() { return IsActive() && !m_Flags.test(flGameSaveScreenshot) && b_shniaganeed_pp && !m_keep_scene; }

void CMainMenu::OnRender()
{
    ZoneScoped;

    if (m_Flags.test(flGameSaveScreenshot))
        return;

    RenderMarkerScope marker(GEnv.Render, "main_menu"); // net333
    // net1004: RenderMenu - полноэкранная копия rt_Generic_0 (слой PP-UI старого меню) в итог кадра: при живой сцене
    // она затирала мир (оставалось небо, что лежало в rt_Generic_0). Новое меню рисует RmlUi поверх - копия не нужна
    if (!m_keep_scene)
        GEnv.Render->RenderMenu();
    if (!OnRenderPPUI_query())
    {
        DoRenderDialogs();
        UI().RenderFont();
    }
}

void CMainMenu::OnRenderPPUI_main()
{
    if (!IsActive())
        return;

    if (m_Flags.test(flGameSaveScreenshot))
        return;

    UI().pp_start();

    if (OnRenderPPUI_query())
    {
        DoRenderDialogs();
        UI().RenderFont();
    }

    UI().pp_stop();
}

void CMainMenu::OnRenderPPUI_PP()
{
    if (!IsActive())
        return;

    if (m_Flags.test(flGameSaveScreenshot))
        return;

    UI().pp_start();

    for (auto& window : m_pp_draw_wnds)
        window->Draw();

    UI().pp_stop();
}
/*
void CMainMenu::StartStopMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    pDialog->m_bWorkInPause = true;
    CDialogHolder::StartStopMenu(pDialog, bDoHideIndicators);
}*/

// pureFrame
void CMainMenu::OnFrame()
{
    ZoneScoped;

    if (m_Flags.test(flNeedChangeCapture))
    {
        m_Flags.set(flNeedChangeCapture, FALSE);
        if (m_Flags.test(flActive))
            IR_Capture();
        else
            IR_Release();
    }
    CDialogHolder::OnFrame();

    // screenshot stuff
    if (m_Flags.test(flGameSaveScreenshot) && Device.dwFrame > m_screenshotFrame)
    {
        m_Flags.set(flGameSaveScreenshot, FALSE);
        CTimer shot_timer; // net925: снимок для сохранения (чтение кадра с GPU, уменьшение, BC1, запись)
        shot_timer.Start();
        GEnv.Render->Screenshot(IRender::SM_FOR_GAMESAVE, m_screenshot_name);
        Msg("~ save: screenshot %.1f ms (frame %u)", shot_timer.GetElapsed_sec() * 1000.f, Device.dwFrame);

        if (g_pGameLevel && m_Flags.test(flActive))
        {
            Device.seqFrame.Remove(g_pGameLevel);
            if (!m_keep_scene)
                Device.seqRender.Remove(g_pGameLevel);
        };

        if (m_Flags.test(flRestoreConsole))
            Console->Show();
    }

    if (IsActive())
    {
        CheckForErrorDlg();
        if (m_Flags.test(flNeedUIRestart))
        {
            m_Flags.set(flNeedUIRestart, false);
            ReloadUI();
            m_startDialog->SendMessage(m_startDialog, MAIN_MENU_RELOADED, NULL);
        }
    }
}

void CMainMenu::OnDeviceCreate() {}
void CMainMenu::Screenshot(IRender::ScreenshotMode mode, LPCSTR name)
{
    if (mode != IRender::SM_FOR_GAMESAVE)
    {
        GEnv.Render->Screenshot(mode, name);
    }
    else
    {
        m_Flags.set(flGameSaveScreenshot, TRUE);
        xr_strcpy(m_screenshot_name, name);
        if (g_pGameLevel && m_Flags.test(flActive))
        {
            Device.seqFrame.Add(g_pGameLevel);
            if (!m_keep_scene)
                Device.seqRender.Add(g_pGameLevel);
        };
        m_screenshotFrame = Device.dwFrame + 1;
        m_Flags.set(flRestoreConsole, Console->bVisible);
        Console->Hide();
    }
}

void CMainMenu::RegisterPPDraw(CUIWindow* w)
{
    UnregisterPPDraw(w);
    m_pp_draw_wnds.push_back(w);
}

void CMainMenu::UnregisterPPDraw(CUIWindow* w)
{
    m_pp_draw_wnds.erase(std::remove(m_pp_draw_wnds.begin(), m_pp_draw_wnds.end(), w), m_pp_draw_wnds.end());
}

void CMainMenu::SetErrorDialog(EErrorDlg ErrDlg) { m_NeedErrDialog = ErrDlg; };
void CMainMenu::CheckForErrorDlg()
{
    if (m_NeedErrDialog == ErrNoError)
        return;
    if (CUIMessageBoxEx* dlg = size_t(m_NeedErrDialog) < m_pMB_ErrDlgs.size() ? m_pMB_ErrDlgs[m_NeedErrDialog] : nullptr)
        dlg->ShowDialog(false);
    m_NeedErrDialog = ErrNoError;
};

bool CMainMenu::FillDebugTree(const CUIDebugState& debugState)
{
#ifndef MASTER_GOLD
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_OpenOnArrow;
    if (debugState.selected == this)
        flags |= ImGuiTreeNodeFlags_Selected;

    const bool open = ImGui::TreeNodeEx(this, flags, "Main menu (%s)", GetDebugType());
    if (ImGui::IsItemClicked())
        debugState.select(this);

    if (open)
    {
        CDialogHolder::FillDebugTree(debugState);
        if (m_startDialog)
            m_startDialog->FillDebugTree(debugState);
        else
            ImGui::BulletText("Please, open main menu to see it's structure");
        ImGui::TreePop();
    }

    return open;
#else
    UNUSED(debugState);
    return false;
#endif
}

void CMainMenu::DestroyInternal(bool bForce)
{
    if (m_startDialog && ((m_deactivated_frame < Device.dwFrame + 4) || bForce))
    {
        m_startDialog->HideDialog();
        xr_delete(m_startDialog);
    }
}

void CMainMenu::OnSessionTerminate(LPCSTR reason)
{
    if (m_NeedErrDialog == SessionTerminate && (Device.dwTimeGlobal - m_start_time) < 8000)
        return;

    m_start_time = Device.dwTimeGlobal;
    LPCSTR str = StringTable().translate("ui_st_kicked_by_server").c_str();
    pstr text;

    if (reason && xr_strlen(reason) && reason[0] == '@')
    {
        STRCONCAT(text, reason + 1);
    }
    else
    {
        STRCONCAT(text, str, " ", reason);
    }

    if (m_pMB_ErrDlgs[SessionTerminate])
        m_pMB_ErrDlgs[SessionTerminate]->SetText(StringTable().translate(text).c_str());
    SetErrorDialog(CMainMenu::SessionTerminate);
}

void CMainMenu::OnLoadError(LPCSTR module)
{
    LPCSTR str = StringTable().translate("ui_st_error_loading").c_str();
    string1024 Text;
    strconcat(sizeof(Text), Text, str, " ");
    xr_strcat(Text, sizeof(Text), module);
    if (m_pMB_ErrDlgs[LoadingError])
        m_pMB_ErrDlgs[LoadingError]->SetText(Text);
    SetErrorDialog(CMainMenu::LoadingError);
}

void CMainMenu::SetNeedVidRestart() { m_Flags.set(flNeedVidRestart, TRUE); }
void CMainMenu::OnDeviceReset()
{
    if (IsActive() && g_pGameLevel)
        SetNeedVidRestart();
}

void CMainMenu::OnUIReset()
{
    // At this point, we may still be executing Lua script.
    // It is not safe to recreate the menu here.
    m_Flags.set(flNeedUIRestart, true);
}

// -------------------------------------------------------------------------------------------------

// net181: раньше - версия GameSpy (GAME_VERSION); теперь версия сборки движка.
LPCSTR CMainMenu::GetGameVersion()
{
    static string256 buff;
    xr_sprintf(buff, "build %u (%s)", Core.GetBuildId(), Core.GetBuildDate());
    return buff;
}

LPCSTR CMainMenu::GetPlayerName()
{
    string512 name;
    GetPlayerName_FromRegistry(name, sizeof(name));
    m_player_name = name;
    return m_player_name.c_str();
}
