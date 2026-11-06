#pragma once
#include "Engine/UI/xrUI/Static/UIStatic.h"

class CUI3tButton;
class CUIEditBox;

class XRUI_API CUIMessageBox final : public CUIStatic
{
private:
    typedef CUIStatic inherited;

public:
    CUIMessageBox();
    virtual ~CUIMessageBox();

    //разновидности MessageBox
    typedef enum {
        MESSAGEBOX_OK,
        MESSAGEBOX_INFO,
        MESSAGEBOX_YES_NO,
        MESSAGEBOX_YES_NO_CANCEL,
        MESSAGEBOX_DIRECT_IP,
        MESSAGEBOX_PASSWORD,
        MESSAGEBOX_RA_LOGIN,
        MESSAGEBOX_QUIT_WINDOWS,
        MESSAGEBOX_QUIT_GAME,
        MESSAGEBOX_YES_NO_COPY
    } E_MESSAGEBOX_STYLE;

    virtual bool InitMessageBox(LPCSTR xml_template);
    void Clear();
    virtual void SetText(LPCSTR str);
    virtual LPCSTR GetText() const;
    LPCSTR GetHost();
    LPCSTR GetPassword();
    LPCSTR GetUserPassword();
    void SetUserPasswordMode(bool);
    void SetPasswordMode(bool);
    E_MESSAGEBOX_STYLE GetBoxStyle() { return m_eMessageBoxStyle; };
    void SetTextEditURL(LPCSTR text);
    LPCSTR GetTextEditURL();

    virtual bool OnMouseAction(float x, float y, EUIMessages mouse_action);
    virtual void SendMessage(CUIWindow* pWnd, s16 msg, void* pData);

    void OnYesOk();

    // net973 (U5.1): окно показывает новый интерфейс (xrUI), а логика остаётся здесь - те же сообщения
    // MESSAGE_BOX_*_CLICKED тем же получателям. Кнопка: 0 - да/ок, 1 - нет, 2 - отмена, 3 - копировать.
    enum E_BUTTON { BUTTON_YES_OK, BUTTON_NO, BUTTON_CANCEL, BUTTON_COPY, BUTTON_COUNT };
    pcstr ButtonText(int button) const; // nullptr - кнопки нет
    void PressButton(int button);
    // поля ввода: 0 - адрес, 1 - пароль, 2 - пароль пользователя, 3 - ссылка (копирование); nullptr - поля нет
    enum E_FIELD { FIELD_HOST, FIELD_PASSWORD, FIELD_USER_PASSWORD, FIELD_URL, FIELD_COUNT };
    pcstr FieldCaption(int field) const;
    pcstr FieldText(int field) const;
    void SetFieldText(int field, pcstr text);

    pcstr GetDebugType() override { return "CUIMessageBox"; }

protected:
    xr_string m_ret_val;
    CUI3tButton* m_UIButtonYesOk;
    CUI3tButton* m_UIButtonNo;
    CUI3tButton* m_UIButtonCancel;
    CUI3tButton* m_UIButtonCopy;

    CUIStatic* m_UIStaticPicture;
    CUIStatic* m_UIStaticText;
    CUIStatic* m_UIStaticHost;
    CUIStatic* m_UIStaticPass;
    CUIStatic* m_UIStaticUserPass;
    CUIEditBox* m_UIEditHost;
    CUIEditBox* m_UIEditPass;
    CUIEditBox* m_UIEditUserPass;
    CUIEditBox* m_UIEditURL;

    E_MESSAGEBOX_STYLE m_eMessageBoxStyle;
    bool m_allowInputHandling{};

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIStatic);
};
