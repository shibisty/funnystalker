#include "StdAfx.h"
#include "Engine/UI/xrUI/MessageBox/UIMessageBox.h"
#include "UIMessageBoxEx.h"
#include "UIDialogHolder.h"
#include "rml_game.h" // net973

CUIMessageBoxEx::CUIMessageBoxEx() : CUIDialogWnd(CUIMessageBoxEx::GetDebugType())
{
    m_pMessageBox = xr_new<CUIMessageBox>();
    m_pMessageBox->SetWindowName("msg_box");
    //	m_pMessageBox->SetAutoDelete(true);
    AttachChild(m_pMessageBox);
}

CUIMessageBoxEx::~CUIMessageBoxEx()
{
    if (m_rml)
        rml_game::msgbox_hide(this); // net973
    xr_delete(m_pMessageBox);
}

// net973 (U5.1): окно на новом интерфейсе. Старое остаётся в стеке диалогов (паузы, порядок, HideDialog из
// обратных вызовов - как было), но его содержимое не рисуется; кнопки нового окна жмут кнопки старого.
void CUIMessageBoxEx::Show(bool status)
{
    CUIDialogWnd::Show(status);
    if (status && !m_rml && rml_game::msgbox_enabled())
    {
        m_rml = true;
        m_pMessageBox->Show(false);
        rml_game::msgbox_show(this);
    }
    else if (!status && m_rml)
    {
        m_rml = false;
        m_pMessageBox->Show(true);
        rml_game::msgbox_hide(this);
    }
}

bool CUIMessageBoxEx::InitMessageBox(LPCSTR xml_template)
{
    // CUIDialogWnd::SetWndRect(Frect().set(0.0f,0.0f,1024.0f,768.0f));
    if (!m_pMessageBox->InitMessageBox(xml_template))
        return false;

    SetWndPos(m_pMessageBox->GetWndPos());
    SetWndSize(m_pMessageBox->GetWndSize());
    m_pMessageBox->SetWndPos(Fvector2().set(0, 0));

    AddCallback(
        m_pMessageBox, MESSAGE_BOX_YES_CLICKED, CUIWndCallback::void_function(this, &CUIMessageBoxEx::OnOKClicked));
    CUIMessageBox::E_MESSAGEBOX_STYLE style = m_pMessageBox->GetBoxStyle();
    if (style == CUIMessageBox::MESSAGEBOX_YES_NO || style == CUIMessageBox::MESSAGEBOX_QUIT_WINDOWS ||
        style == CUIMessageBox::MESSAGEBOX_QUIT_GAME)
        AddCallback(
            m_pMessageBox, MESSAGE_BOX_NO_CLICKED, CUIWndCallback::void_function(this, &CUIMessageBoxEx::OnNOClicked));

    return true;
}

void CUIMessageBoxEx::OnOKClicked(CUIWindow* w, void* d)
{
    if (!func_on_ok.empty())
    {
        func_on_ok(w, d);
    }
}

void CUIMessageBoxEx::OnNOClicked(CUIWindow* w, void* d)
{
    if (!func_on_no.empty())
    {
        func_on_no(w, d);
    }
}

bool CUIMessageBoxEx::NeedCursor() const
{
    if (m_rml)
        return false; // net973: курсор - у нового интерфейса
    if (pInput->IsCurrentInputTypeKeyboardMouse())
        return true;

    switch (m_pMessageBox->GetBoxStyle())
    {
    case CUIMessageBox::MESSAGEBOX_DIRECT_IP:
    case CUIMessageBox::MESSAGEBOX_PASSWORD:
    case CUIMessageBox::MESSAGEBOX_RA_LOGIN:
    case CUIMessageBox::MESSAGEBOX_YES_NO_COPY:
        return true;
    }

    return false;
}

void CUIMessageBoxEx::SetText(LPCSTR text) { m_pMessageBox->SetText(text); }
LPCSTR CUIMessageBoxEx::GetText() { return m_pMessageBox->GetText(); }
void CUIMessageBoxEx::SendMessage(CUIWindow* pWnd, s16 msg, void* pData /* = NULL */)
{
    CUIWndCallback::OnEvent(pWnd, msg, pData);
    if (pWnd == m_pMessageBox)
    {
        switch (msg)
        {
        case MESSAGE_BOX_OK_CLICKED:
        case MESSAGE_BOX_YES_CLICKED:
        case MESSAGE_BOX_NO_CLICKED:
        case MESSAGE_BOX_CANCEL_CLICKED:
        case MESSAGE_BOX_QUIT_WIN_CLICKED:
        case MESSAGE_BOX_QUIT_GAME_CLICKED: HideDialog();
        }

        if (GetMessageTarget())
            GetMessageTarget()->SendMessage(this, msg, pData);
    }
}

LPCSTR CUIMessageBoxEx::GetHost() { return m_pMessageBox->GetHost(); }
LPCSTR CUIMessageBoxEx::GetPassword() { return m_pMessageBox->GetPassword(); }

void CUIMessageBoxEx::SetTextEditURL(LPCSTR text) { m_pMessageBox->SetTextEditURL(text); }
LPCSTR CUIMessageBoxEx::GetTextEditURL() { return m_pMessageBox->GetTextEditURL(); }
