#pragma once
#include "Engine/UI/xrUI/Windows/UIWindow.h"

class CUIXml;
class CUIStatic;
class UIHint;
class CUIScrollView;

class CUIAchievements final : public CUIWindow
{
    typedef CUIWindow inherited;

private:
    CUIScrollView* m_parent{};
    CUIStatic* m_name{};
    CUIStatic* m_descr{};
    CUIStatic* m_icon{};
    UIHint* m_hint{};
    string128 m_functor_str;
    bool m_repeat{};

public:
    CUIAchievements(CUIScrollView* parent);
    virtual ~CUIAchievements();

    void init_from_xml(CUIXml& xml);
    void Update();

    void SetName(LPCSTR name);
    void SetDescription(LPCSTR desc);
    void SetHint(LPCSTR hint);
    void SetIcon(LPCSTR icon);
    void SetFunctor(LPCSTR func);
    void SetRepeatable(bool repeat);

    virtual void DrawHint();
    virtual void Reset();

    pcstr GetDebugType() override { return "CUIAchievements"; }

    // net991: для нового ПДА - получено ли (как показывает старое окно: в списке), тексты и значок
    bool RmlDone() { return ParentHasMe(); }
    pcstr RmlName() const;
    pcstr RmlDescription() const;
    pcstr RmlHint() const;
    pcstr RmlIcon() const;

protected:
    bool ParentHasMe();
};
