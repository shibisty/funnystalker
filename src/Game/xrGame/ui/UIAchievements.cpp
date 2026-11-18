#include "pch_script.h"
#include "UIAchievements.h"
#include "Engine/UI/xrUI/ScrollView/UIScrollView.h"
#include "UIXmlInit.h"
#include "UIHelper.h"
#include "Engine/UI/xrUI/Hint/UIHint.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "Engine/UI/xrUI/Cursor/UICursor.h"
#include "ai/ai_space.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "mp/client/pda.h" // net169, net193
#include "level/Level.h" // net169

CUIAchievements::CUIAchievements(CUIScrollView* parent)
    : CUIWindow(CUIAchievements::GetDebugType()), m_parent(parent)
{
    UI().Focus().RegisterFocusable(this);
}

CUIAchievements::~CUIAchievements()
{
    xr_delete(m_hint);
    UI().Focus().UnregisterFocusable(this);
}

void CUIAchievements::init_from_xml(CUIXml& xml)
{
    CUIXmlInit::InitWindow(xml, "achievements_itm", 0, this);

    XML_NODE stored_root = xml.GetLocalRoot();
    XML_NODE node = xml.NavigateToNode("achievements_itm", 0);
    xml.SetLocalRoot(node);

    m_name = UIHelper::CreateStatic(xml, "name", this);
    m_descr = UIHelper::CreateStatic(xml, "descr", this);
    m_icon = UIHelper::CreateStatic(xml, "icon", this);
    m_hint = UIHelper::CreateHint(xml, "hint_wnd");

    xml.SetLocalRoot(stored_root);
    Show(false);
}
void CUIAchievements::Update()
{
    if (ParentHasMe() && !m_repeat)
        return;

    // net169: у клиента-марионетки значение функтора (Lua хоста) - с сервера.
    bool value = false;
    if (Level().IsPuppetClient())
    {
        if (!mp::client::pda::achievement(m_functor_str, value))
            return;
    }
    else if (!ai().get_alife())
    {
        return; // net1417: симуляции нет - достижения сюжета спрашивать не у кого
    }
    else
    {
        luabind::functor<bool> f;
        R_ASSERT(GEnv.ScriptEngine->functor(m_functor_str, f));
        value = f();
    }
    if (value)
    {
        if (!ParentHasMe())
        {
            m_parent->AddWindow(this, false);
            Show(true);
        }
    }
    else
    {
        if (ParentHasMe())
        {
            m_parent->RemoveWindow(this);
            Show(false);
        }
    }
}
bool CUIAchievements::ParentHasMe()
{
    WINDOW_LIST::const_iterator it = std::find(m_parent->Items().begin(), m_parent->Items().end(), this);
    return it != m_parent->Items().end();
}
void CUIAchievements::SetName(LPCSTR name) { m_name->SetTextST(name); }
void CUIAchievements::SetDescription(LPCSTR desc)
{
    m_descr->SetTextST(desc);
    m_descr->AdjustHeightToText();
    Fvector2 descr_size = m_descr->GetWndSize();
    descr_size.y += 30.0f;
    if (descr_size.y > GetWndSize().y)
        SetWndSize(Fvector2().set(GetWndSize().x, descr_size.y));
}

void CUIAchievements::SetHint(LPCSTR hint) { m_hint->set_text(StringTable().translate(hint).c_str()); }
void CUIAchievements::SetIcon(LPCSTR icon) { m_icon->InitTexture(icon); }
void CUIAchievements::SetFunctor(LPCSTR func)
{
    //	string128 str = "xr_statistic.";
    xr_sprintf(m_functor_str, sizeof(m_functor_str), "%s", func);
}

void CUIAchievements::SetRepeatable(bool repeat) { m_repeat = repeat; }
void CUIAchievements::DrawHint()
{
    Frect r;
    GetAbsoluteRect(r);
    Fvector2 pos = UI().GetUICursor().GetCursorPosition();
    if (r.in(pos))
        m_hint->Draw();
}

void CUIAchievements::Reset()
{
    if (ParentHasMe())
    {
        m_parent->RemoveWindow(this);
        Show(false);
    }
    inherited::Reset();
}

// net991: для нового ПДА (rml_game)
pcstr CUIAchievements::RmlName() const { return m_name ? m_name->GetText() : ""; }
pcstr CUIAchievements::RmlDescription() const { return m_descr ? m_descr->GetText() : ""; }
pcstr CUIAchievements::RmlHint() const { return m_hint ? m_hint->get_text() : ""; }
pcstr CUIAchievements::RmlIcon() const { return m_icon ? m_icon->m_texture_name.c_str() : ""; }
