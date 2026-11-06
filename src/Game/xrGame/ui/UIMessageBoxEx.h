#pragma once
#include "UIDialogWnd.h"
#include "Engine/UI/xrUI/Callbacks/UIWndCallback.h"

class CUIMessageBox;

class CUIMessageBoxEx final : public CUIDialogWnd, public CUIWndCallback
{
public:
    CUIMessageBoxEx();
    virtual ~CUIMessageBoxEx();
    void SetText(LPCSTR text);
    LPCSTR GetText();
    virtual bool InitMessageBox(LPCSTR xml_template);
    virtual void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = NULL);

    LPCSTR GetHost();
    LPCSTR GetPassword();

    void SetTextEditURL(LPCSTR text);
    LPCSTR GetTextEditURL();

    CUIWndCallback::void_function func_on_ok;
    CUIWndCallback::void_function func_on_no;
    void OnOKClicked(CUIWindow*, void*);
    void OnNOClicked(CUIWindow*, void*);

    bool NeedCursor() const override;
    void Show(bool status) override; // net973 (U5.1): показ - новым интерфейсом, если включён
    bool NeedCenterCursor() const override { return false; }
    CUIMessageBox* m_pMessageBox;

private:
    bool m_rml{}; // net973: окно рисует новый интерфейс (старое скрыто, логика его)

    pcstr GetDebugType() override { return "CUIMessageBoxEx"; }
};
