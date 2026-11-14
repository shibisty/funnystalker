#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API

class CUIWindow;
class CUIDialogWnd;
class CUICursor;
class CUIMessageBoxEx;

#include "Engine/xrEngine/IInputReceiver.h"
#include "Engine/xrEngine/IGame_Persistent.h"
#include "UIDialogHolder.h"
#include "Engine/UI/xrUI/Callbacks/UIWndCallback.h"
#include "Engine/UI/xrUI/ui_base.h"
#include "ai/ai_space.h"

class CMainMenu : public IMainMenu,
                  public IInputReceiver,
                  public pureRender,
                  public CDialogHolder,
                  public CUIWndCallback,
                  public CDeviceResetNotifier,
                  public CUIResetNotifier
{
    CUIDialogWnd* m_startDialog;

    enum
    {
        flRestoreConsole = (1 << 0),
        flRestorePause = (1 << 1),
        flRestorePauseStr = (1 << 2),
        flActive = (1 << 3),
        flNeedChangeCapture = (1 << 4),
        flRestoreCursor = (1 << 5),
        flGameSaveScreenshot = (1 << 6),
        flNeedVidRestart = (1 << 7),
        flNeedUIRestart = (1 << 8),
    };
    Flags16 m_Flags;
    string_path m_screenshot_name;
    u32 m_screenshotFrame;

    xr_vector<CUIWindow*> m_pp_draw_wnds;

public:
    // net181: диалоги GameSpy (CD-key, мастер-сервер, патчи, скачивание MP-карт) удалены.
    // Индекс - позиция шаблона в ErrMsgBoxTemplate (MainMenu.cpp).
    enum EErrorDlg
    {
        ErrInvalidPassword,
        ErrInvalidHost,
        ErrSessionFull,
        ErrServerReject,
        ErrDifferentVersion,
        SessionTerminate,
        LoadingError,
        ErrMax,
        ErrNoError = ErrMax,
    };

protected:
    EErrorDlg m_NeedErrDialog;
    u32 m_start_time;

    shared_str m_player_name;

    xr_vector<CUIMessageBoxEx*> m_pMB_ErrDlgs;
    bool ReloadUI();

public:
    u32 m_deactivated_frame;
    // net1004: новое меню (половина экрана) - мир под ним рисуется дальше (пауза времени, кадр уровня стоит):
    // настройки видны сразу. true - уровень оставлен в seqRender при открытии меню
    bool m_keep_scene = false;
    void DestroyInternal(bool bForce) override;

    CMainMenu();
    virtual ~CMainMenu();

    void Activate(bool bActive) override;
    bool IsActive() const override;
    bool CanSkipSceneRendering() override;

    bool IgnorePause() override { return true; }

    void IR_OnActivate() override;
    void IR_OnDeactivate() override;

    void IR_OnMousePress(int btn) override;
    void IR_OnMouseRelease(int btn) override;
    void IR_OnMouseHold(int btn) override;
    void IR_OnMouseWheel(float x, float y) override;
    void IR_OnMouseMove(int x, int y) override;

    void IR_OnKeyboardPress(int dik) override;
    void IR_OnKeyboardRelease(int dik) override;
    void IR_OnKeyboardHold(int dik) override;

    void IR_OnTextInput(pcstr text) override;

    void IR_OnControllerPress(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerRelease(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int dik, const ControllerAxisState& state) override;

    bool OnRenderPPUI_query();
    void OnRenderPPUI_main();
    void OnRenderPPUI_PP();

    void OnRender() override;
    void OnFrame(void) override;

    bool UseIndicators() override { return false; }
    void OnDeviceCreate();

    void Screenshot(IRender::ScreenshotMode mode = IRender::SM_NORMAL, LPCSTR name = 0);
    void RegisterPPDraw(CUIWindow* w);
    void UnregisterPPDraw(CUIWindow* w);

    void SetErrorDialog(EErrorDlg ErrDlg);
    EErrorDlg GetErrorDialogType() const { return m_NeedErrDialog; }
    void CheckForErrorDlg();

    pcstr GetDebugType() override { return "CMainMenu"; }
    bool FillDebugTree(const CUIDebugState& debugState) override;

    void OnSessionTerminate(LPCSTR reason);
    void OnLoadError(LPCSTR module);

    void SetNeedVidRestart();
    void OnDeviceReset() override;
    void OnUIReset() override;

    LPCSTR GetGameVersion();
    LPCSTR GetPlayerName();

    CEventNotifierCallback::CID m_script_reset_event_cid;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CDialogHolder, CUIDialogWnd, CUIWindow); // net1257: узел - в .cpp с script_register (домен)
};

extern XRGAMEPLAY_API CMainMenu* MainMenu();
