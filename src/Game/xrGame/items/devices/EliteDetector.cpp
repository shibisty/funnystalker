#include "StdAfx.h"
#include "CustomDetector.h"
#include "items/hud/player_hud.h"
#include "Engine/xrEngine/api/render/UIRender.h"
#include "ui/UIXmlInit.h"
#include "Engine/UI/xrUI/XML/xrUIXmlParser.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "ui/ArtefactDetectorUI.h"

constexpr cpcstr AF_SIGN = "af_sign";

// net1340 (G4.42): классов CEliteDetector/CScientificDetector нет - «Велес» и научный детектор это CCustomDetector с
// видами elite и scientific (экран-карта; у scientific - свои значки артефактов и аномалии)
void CCustomDetector::CreateUI()
{
    R_ASSERT(NULL == m_ui);
    switch (m_det_kind)
    {
    case detector_kind::simple:
    {
        auto* ui = xr_new<CUIArtefactDetectorSimple>();
        m_ui = ui;
        ui->construct(this);
        break;
    }
    case detector_kind::advanced:
    {
        auto* ui = xr_new<CUIArtefactDetectorAdv>();
        m_ui = ui;
        ui->construct(this);
        break;
    }
    default:
    {
        auto* ui = xr_new<CUIArtefactDetectorElite>();
        m_ui = ui;
        ui->construct(this);
        break;
    }
    }
}

void CCustomDetector::update_af_elite()
{
    CUIArtefactDetectorElite& ui = *static_cast<CUIArtefactDetectorElite*>(m_ui);
    ui.Clear();
    if (m_artefacts.m_ItemInfos.size() == 0)
        return;

    Fvector detector_pos = Position();
    for (const auto& itemInfo : m_artefacts.m_ItemInfos)
    {
        auto pAf = itemInfo.first;
        if (pAf->H_Parent())
            continue;

        ui.RegisterItemToDraw(pAf->Position(), AF_SIGN);

        if (pAf->CanBeInvisible())
        {
            float d = detector_pos.distance_to(pAf->Position());
            if (d < m_det->af_vis_radius)
                pAf->SwitchVisibility(true);
        }
    }
}

bool CCustomDetector::render_item_3d_ui_query()
{
    return (m_det_kind == detector_kind::elite || m_det_kind == detector_kind::scientific) && IsWorking();
}

void CCustomDetector::render_item_3d_ui()
{
    inherited::render_item_3d_ui();
    if (m_det_kind != detector_kind::elite && m_det_kind != detector_kind::scientific)
        return;
    R_ASSERT(HudItemData());
    static_cast<CUIArtefactDetectorElite*>(m_ui)->Draw();
    //	Restore cull mode
    GEnv.UIRender->CacheSetCullMode(IUIRender::cmCCW);
}

void fix_ws_wnd_size(CUIWindow* w, float kx)
{
    Fvector2 p = w->GetWndSize();
    p.x /= kx;
    w->SetWndSize(p);

    p = w->GetWndPos();
    p.x /= kx;
    w->SetWndPos(p);

    CUIWindow::WINDOW_LIST::iterator it = w->GetChildWndList().begin();
    CUIWindow::WINDOW_LIST::iterator it_e = w->GetChildWndList().end();

    for (; it != it_e; ++it)
    {
        CUIWindow* w2 = *it;
        fix_ws_wnd_size(w2, kx);
    }
}

void CUIArtefactDetectorElite::construct(CCustomDetector* p)
{
    m_parent = p;
    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_detector_artefact.xml");

    string512 buff;
    xr_strcpy(buff, p->ui_xml_tag());

    CUIXmlInit::InitWindow(uiXml, buff, 0, this);

    m_wrk_area = xr_new<CUIWindow>("Work area");

    xr_sprintf(buff, "%s:wrk_area", p->ui_xml_tag());

    CUIXmlInit::InitWindow(uiXml, buff, 0, m_wrk_area);
    m_wrk_area->SetAutoDelete(true);
    AttachChild(m_wrk_area);

    xr_sprintf(buff, "%s", p->ui_xml_tag());
    XML_NODE pStoredRoot = uiXml.GetLocalRoot();
    uiXml.SetLocalRoot(uiXml.NavigateToNode(buff, 0));

    const int num = uiXml.GetNodesNum(buff, 0, "palette");
    if (num > 0)
    {
        for (int idx = 0; idx < num; ++idx)
        {
            CUIStatic* S = xr_new<CUIStatic>("Palette");
            shared_str name = uiXml.ReadAttrib("palette", idx, "id");
            m_palette[name] = S;
            CUIXmlInit::InitStatic(uiXml, "palette", idx, S);
            S->SetAutoDelete(true);
            m_wrk_area->AttachChild(S);
            S->SetCustomDraw(true);
        }
    }
    else
    {
        CUIStatic* S = xr_new<CUIStatic>("Palette");
        m_palette[AF_SIGN] = S;
        CUIXmlInit::InitStatic(uiXml, AF_SIGN, 0, S);
        S->SetAutoDelete(true);
        m_wrk_area->AttachChild(S);
        S->SetCustomDraw(true);
    }
    uiXml.SetLocalRoot(pStoredRoot);

    Fvector _map_attach_p = pSettings->r_fvector3(m_parent->cNameSect(), "ui_p");
    Fvector _map_attach_r = pSettings->r_fvector3(m_parent->cNameSect(), "ui_r");

    _map_attach_r.mul(PI / 180.f);
    m_map_attach_offset.setHPB(_map_attach_r.x, _map_attach_r.y, _map_attach_r.z);
    m_map_attach_offset.translate_over(_map_attach_p);
}

void CUIArtefactDetectorElite::update()
{
    inherited::update();
    CUIWindow::Update();
}

void CUIArtefactDetectorElite::Draw()
{
    Fmatrix LM;
    GetUILocatorMatrix(LM);

    IUIRender::ePointType bk = UI().m_currentPointType;

    UI().m_currentPointType = IUIRender::pttLIT;

    GEnv.UIRender->CacheSetXformWorld(LM);
    GEnv.UIRender->CacheSetCullMode(IUIRender::cmNONE);

    CUIWindow::Draw();

    //.	Frect r						= m_wrk_area->GetWndRect();
    Fvector2 wrk_sz = m_wrk_area->GetWndSize();
    Fvector2 rp;
    m_wrk_area->GetAbsolutePos(rp);

    Fmatrix M, Mc;
    float h, p;
    Device.vCameraDirection.getHP(h, p);
    Mc.setHPB(h, 0, 0);
    Mc.c.set(Device.vCameraPosition);
    M.invert(Mc);

    UI().ScreenFrustumLIT().CreateFromRect(Frect().set(rp.x, rp.y, wrk_sz.x, wrk_sz.y));

    xr_vector<SDrawOneItem>::const_iterator it = m_items_to_draw.begin();
    xr_vector<SDrawOneItem>::const_iterator it_e = m_items_to_draw.end();
    for (; it != it_e; ++it)
    {
        Fvector p = (*it).pos;
        Fvector pt3d;
        M.transform_tiny(pt3d, p);
        float kz = wrk_sz.y / m_parent->m_det->af_radius;
        pt3d.x *= kz;
        pt3d.z *= kz;

        pt3d.x += wrk_sz.x / 2.0f;
        pt3d.z -= wrk_sz.y;

        Fvector2 pos;
        pos.set(pt3d.x, -pt3d.z);
        pos.sub(rp);
        if (1 /* r.in(pos)*/)
        {
            (*it).pStatic->SetWndPos(pos);
            (*it).pStatic->Draw();
        }
    }

    UI().m_currentPointType = bk;
}

void CUIArtefactDetectorElite::GetUILocatorMatrix(Fmatrix& _m)
{
    Fmatrix trans = m_parent->HudItemData()->m_item_transform;
    u16 bid = m_parent->HudItemData()->m_model->LL_BoneID("cover");
    Fmatrix cover_bone = m_parent->HudItemData()->m_model->LL_GetTransform(bid);
    _m.mul(trans, cover_bone);
    _m.mulB_43(m_map_attach_offset);
}

void CUIArtefactDetectorElite::Clear() { m_items_to_draw.clear(); }
void CUIArtefactDetectorElite::RegisterItemToDraw(const Fvector& p, const shared_str& palette_idx)
{
    xr_map<shared_str, CUIStatic*>::iterator it = m_palette.find(palette_idx);
    if (it == m_palette.end())
    {
        Msg("! RegisterItemToDraw. static not found for [%s]", palette_idx.c_str());
        return;
    }
    CUIStatic* S = m_palette[palette_idx];
    SDrawOneItem itm(S, p);
    m_items_to_draw.push_back(itm);
}

// было CScientificDetector::UpfateWork - артефакты своими значками (палитра по секции) и аномалии
void CCustomDetector::update_scientific()
{
    CUIArtefactDetectorElite& ui = *static_cast<CUIArtefactDetectorElite*>(m_ui);
    ui.Clear();

    Fvector detector_pos = Position();

    for (const auto& [artefact, _] : m_artefacts.m_ItemInfos)
    {
        if (artefact->H_Parent())
            continue;

        ui.RegisterItemToDraw(artefact->Position(), artefact->cNameSect());

        if (artefact->CanBeInvisible())
        {
            float d = detector_pos.distance_to(artefact->Position());
            if (d < m_det->af_vis_radius)
                artefact->SwitchVisibility(true);
        }
    }

    for (const auto& [zone, _] : m_zones.m_ItemInfos)
        ui.RegisterItemToDraw(zone->Position(), zone->cNameSect());

    m_ui->update();
}
