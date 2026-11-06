#pragma once
#include "Engine/UI/xrUI/Windows/UIWindow.h"
#include "Engine/UI/xrUI/ProgressBar/UIProgressBar.h"

class XRUI_API CUIDoubleProgressBar final : public CUIWindow
{
public: // func
    CUIDoubleProgressBar();

    void InitFromXml(CUIXml& xml_doc, LPCSTR path);
    void SetTwoPos(float cur_value, float compare_value);

    pcstr GetDebugType() override { return "CUIDoubleProgressBar"; }
    void FillDebugInfo() override;

protected:
    CUIProgressBar m_progress_one;
    CUIProgressBar m_progress_two;

    u32 m_less_color; // red
    u32 m_more_color; // green

}; // class CUIDoubleProgressBar
