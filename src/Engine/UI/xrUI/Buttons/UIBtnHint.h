#pragma once
#include "Engine/UI/xrUI/Windows/UIFrameWindow.h"

class CUIStatic;
class CUIFrameLineWnd;

class XRUI_API CUIButtonHint final : public CUIFrameWindow
{
    CUIWindow* m_ownerWnd{};

    CUIStatic* m_text;
    CUIFrameLineWnd* m_border{};

    bool m_enabledOnFrame{};

public:
    CUIButtonHint();

    CUIWindow* Owner() const { return m_ownerWnd; }
    void Discard() { m_ownerWnd = nullptr; }
    void OnRender();
    void Draw_() { m_enabledOnFrame = true; }
    void SetHintText(CUIWindow* w, LPCSTR text);

    pcstr GetDebugType() override { return "CUIButtonHint"; }
};

XRUI_API extern CUIButtonHint* g_btnHint;
XRUI_API extern CUIButtonHint* g_statHint;
