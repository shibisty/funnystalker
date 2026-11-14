#include "StdAfx.h"
#include "CustomDetector.h"
#include "detector_component.h" // net1271
#include "entities/clsid_game.h" // net1340
#include "ui/ArtefactDetectorUI.h"
#include "ui/hud/HUDManager.h"
#include "inventory/Inventory.h"
#include "level/Level.h"
#include "gameplay/map/map_manager.h"
#include "effects/ActorEffector.h"
#include "actor/Actor.h"
#include "Engine/UI/xrUI/Windows/UIWindow.h"
#include "items/hud/player_hud.h"
#include "items/weapons/Weapon.h"

ITEM_INFO::ITEM_INFO() : snd_time(0), cur_period(0)
{
    pParticle = nullptr;
    curr_ref = nullptr;
}

ITEM_INFO::~ITEM_INFO()
{
    if (pParticle)
        CParticlesObject::Destroy(pParticle);
}

bool CCustomDetector::CheckCompatibilityInt(CHudItem* itm, u16* slot_to_activate)
{
    if (itm == nullptr)
        return true;

    CInventoryItem& iitm = itm->item();
    u32 slot = iitm.BaseSlot();
    bool bres = (slot == INV_SLOT_2 || slot == KNIFE_SLOT || slot == BOLT_SLOT);
    if (!bres && slot_to_activate)
    {
        *slot_to_activate = NO_ACTIVE_SLOT;
        if (m_pInventory->ItemFromSlot(BOLT_SLOT))
            *slot_to_activate = BOLT_SLOT;

        if (m_pInventory->ItemFromSlot(KNIFE_SLOT))
            *slot_to_activate = KNIFE_SLOT;

        if (m_pInventory->ItemFromSlot(INV_SLOT_3) && m_pInventory->ItemFromSlot(INV_SLOT_3)->BaseSlot() != INV_SLOT_3)
            *slot_to_activate = INV_SLOT_3;

        if (m_pInventory->ItemFromSlot(INV_SLOT_2) && m_pInventory->ItemFromSlot(INV_SLOT_2)->BaseSlot() != INV_SLOT_3)
            *slot_to_activate = INV_SLOT_2;

        if (*slot_to_activate != NO_ACTIVE_SLOT)
            bres = true;
    }

    if (itm->GetState() != CHUDState::eShowing)
        bres = bres && !itm->IsPending();

    if (bres)
    {
        CWeapon* W = smart_cast<CWeapon*>(itm);
        if (W)
            bres = bres && (W->GetState() != CHUDState::eBore) && (W->GetState() != CWeapon::eReload) &&
                (W->GetState() != CWeapon::eSwitch) && !W->IsZoomed();
    }
    return bres;
}

bool CCustomDetector::CheckCompatibility(CHudItem* itm)
{
    if (!inherited::CheckCompatibility(itm))
        return false;

    if (!CheckCompatibilityInt(itm, NULL))
    {
        HideDetector(true);
        return false;
    }
    return true;
}

void CCustomDetector::HideDetector(bool bFastMode)
{
    if (GetState() == eIdle)
        ToggleDetector(bFastMode);
}

void CCustomDetector::ShowDetector(bool bFastMode)
{
    if (GetState() == eHidden)
        ToggleDetector(bFastMode);
}

void CCustomDetector::ToggleDetector(bool bFastMode)
{
    m_bNeedActivation = false;
    m_bFastAnimMode = bFastMode;

    if (GetState() == eHidden)
    {
        PIItem iitem = m_pInventory->ActiveItem();
        CHudItem* itm = (iitem) ? iitem->cast_hud_item() : NULL;
        u16 slot_to_activate = NO_ACTIVE_SLOT;

        if (CheckCompatibilityInt(itm, &slot_to_activate))
        {
            if (slot_to_activate != NO_ACTIVE_SLOT)
            {
                m_pInventory->Activate(slot_to_activate);
                m_bNeedActivation = true;
            }
            else
            {
                SwitchState(eShowing);
                TurnDetectorInternal(true);
            }
        }
    }
    else if (GetState() == eIdle)
        SwitchState(eHiding);
}

void CCustomDetector::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);

    switch (S)
    {
    case eShowing:
    {
        g_player_hud->attach_item(this);
        m_sounds.PlaySound("sndShow", Fvector().set(0, 0, 0), this, true, false);
        PlayHUDMotion(m_bFastAnimMode ? "anm_show_fast" : "anm_show", "anim_show", FALSE /*TRUE*/, this, GetState());
        SetPending(TRUE);
    }
    break;
    case eHiding:
    {
        if (oldState != eHiding)
        {
            m_sounds.PlaySound("sndHide", Fvector().set(0, 0, 0), this, true, false);
            PlayHUDMotion(m_bFastAnimMode ? "anm_hide_fast" : "anm_hide", "anim_show", FALSE/*TRUE*/, this, GetState());
            SetPending(TRUE);
        }
    }
    break;
    case eIdle:
    {
        PlayAnimIdle();
        SetPending(FALSE);
    }
    break;
    }
}

void CCustomDetector::OnAnimationEnd(u32 state)
{
    inherited::OnAnimationEnd(state);
    switch (state)
    {
    case eShowing:
    {
        SwitchState(eIdle);
        if (IsUsingCondition() && m_det->decay_rate > 0.f)
            this->SetCondition(-m_det->decay_rate);
    }
    break;
    case eHiding:
    {
        SwitchState(eHidden);
        TurnDetectorInternal(false);
        g_player_hud->detach_item(this);
    }
    break;
    }
}

void CCustomDetector::UpdateXForm() { CInventoryItem::UpdateXForm(); }
void CCustomDetector::OnActiveItem() { return; }
void CCustomDetector::OnHiddenItem() {}
CCustomDetector::CCustomDetector()
{
    m_ui = NULL;
    m_bFastAnimMode = false;
    m_bNeedActivation = false;
}

CCustomDetector::~CCustomDetector()
{
    m_artefacts.destroy();
    m_zones.destroy(); // net1340: было ~CScientificDetector
    TurnDetectorInternal(false);
    xr_delete(m_ui);
}

bool CCustomDetector::net_Spawn(CSE_Abstract* DC)
{
    TurnDetectorInternal(false);
    return (inherited::net_Spawn(DC));
}

void CCustomDetector::Load(LPCSTR section)
{
    m_hud_data->animation_slot = 7; // net1235: данные - в компоненте hud_item
    inherited::Load(section);

    m_det->af_radius = pSettings->read_if_exists<float>(section, "af_radius", 30.0f);
    m_det->af_vis_radius = pSettings->read_if_exists<float>(section, "af_vis_radius", 2.0f);
    m_det->decay_rate = READ_IF_EXISTS(pSettings, r_float, section, "decay_rate", 0.f); //Alundaio
    m_artefacts.load(section, "af");
    load_detector_kind(section); // net1340

    m_sounds.LoadSound(section, "snd_draw", "sndShow");
    m_sounds.LoadSound(section, "snd_holster", "sndHide");
    apply_detector_blueprint(); // net1271 (G4.8)
}

void CCustomDetector::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    update_zones(); // net1340

    if (!IsWorking())
        return;

    Position().set(H_Parent()->Position());

    Fvector P;
    P.set(H_Parent()->Position());

    if (IsUsingCondition() && GetCondition() <= 0.01f)
        return;

    m_artefacts.feel_touch_update(P, m_det->af_radius);
}

// net1340: было CScientificDetector::shedule_Update - аномалии вокруг (и когда детектор не в руке)
void CCustomDetector::update_zones()
{
    if (m_det_kind != detector_kind::scientific || !H_Parent())
        return;
    Fvector P;
    P.set(H_Parent()->Position());
    m_zones.feel_touch_update(P, m_det->af_radius);
}

bool CCustomDetector::IsWorking() { return m_bWorking && H_Parent() && H_Parent() == Level().CurrentViewEntity(); }
void CCustomDetector::UpfateWork()
{
    if (m_det_kind == detector_kind::scientific) // net1340: было CScientificDetector::UpfateWork
    {
        update_scientific();
        return;
    }
    UpdateAf();
    m_ui->update();
}

// net1340 (G4.42): вид детектора - см. CustomDetector.h
void CCustomDetector::load_detector_kind(LPCSTR section)
{
    switch (CLS_ID) // класс конфига - как регистрировала фабрика до net1340
    {
    case CLSID_DETECTOR_ADVANCED:
    case xray::make_clsid("DET_ADVA"): m_det_kind = detector_kind::advanced; break;
    case CLSID_DETECTOR_ELITE:
    case xray::make_clsid("DET_ELIT"): m_det_kind = detector_kind::elite; break;
    case CLSID_DETECTOR_SCIENTIFIC:
    case xray::make_clsid("DET_SCIE"): m_det_kind = detector_kind::scientific; break;
    default: m_det_kind = detector_kind::simple; break;
    }
    const auto parse = [this](pcstr v)
    {
        m_det_kind = !xr_strcmp(v, "advanced") ? detector_kind::advanced : !xr_strcmp(v, "elite") ? detector_kind::elite :
            !xr_strcmp(v, "scientific") ? detector_kind::scientific : detector_kind::simple;
    };
    if (pSettings->line_exist(section, "detector_ui"))
        parse(pSettings->r_string(section, "detector_ui"));
    shared_str bp;
    if (pSettings->line_exist(section, "blueprint"))
    {
        bp = pSettings->r_string(section, "blueprint");
        if (!pSettings->section_exist(bp))
            bp = nullptr;
    }
    if (bp.size() && pSettings->line_exist(bp, "detector.ui"))
        parse(pSettings->r_string(bp, "detector.ui"));
    static constexpr int rank_by_kind[] = {1, 2, 3, 3};
    m_artefacts.m_af_rank = pSettings->read_if_exists<int>(section, "af_rank_max", rank_by_kind[int(m_det_kind)]);
    if (bp.size())
        m_artefacts.m_af_rank = pSettings->read_if_exists<int>(bp, "detector.af_rank_max", m_artefacts.m_af_rank);
    if (m_det_kind == detector_kind::scientific)
        m_zones.load(section, "zone");
}

void CCustomDetector::UpdateAf()
{
    switch (m_det_kind)
    {
    case detector_kind::simple: update_af_simple(); break;
    case detector_kind::advanced: update_af_advanced(); break;
    default: update_af_elite(); break;
    }
}

void CCustomDetector::UpdateVisibility()
{
    // check visibility
    attachable_hud_item* i0 = g_player_hud->attached_item(0);
    if (i0 && HudItemData())
    {
        bool bClimb = ((Actor()->MovingState() & mcClimb) != 0);
        if (bClimb)
        {
            HideDetector(true);
            m_bNeedActivation = true;
        }
        else
        {
            CWeapon* wpn = smart_cast<CWeapon*>(i0->m_parent_hud_item);
            if (wpn)
            {
                u32 state = wpn->GetState();
                if (wpn->IsZoomed() || state == CWeapon::eReload || state == CWeapon::eSwitch)
                {
                    HideDetector(true);
                    m_bNeedActivation = true;
                }
            }
        }
    }
    else if (m_bNeedActivation)
    {
        attachable_hud_item* i0 = g_player_hud->attached_item(0);
        bool bClimb = ((Actor()->MovingState() & mcClimb) != 0);
        if (!bClimb)
        {
            CHudItem* huditem = (i0) ? i0->m_parent_hud_item : NULL;
            bool bChecked = !huditem || CheckCompatibilityInt(huditem, 0);

            if (bChecked)
                ShowDetector(true);
        }
    }
}

void CCustomDetector::UpdateCL()
{
    inherited::UpdateCL();

    if (H_Parent() != Level().CurrentEntity())
        return;

    UpdateVisibility();
    if (!IsWorking())
        return;
    UpfateWork();
}

void CCustomDetector::OnH_A_Chield() { inherited::OnH_A_Chield(); }
void CCustomDetector::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    m_artefacts.clear();
    m_zones.clear(); // net1340: было CScientificDetector::OnH_B_Independent

	if (GetState() != eHidden)
	{
		// Detaching hud item and animation stop in OnH_A_Independent
		TurnDetectorInternal(false);
		SwitchState(eHidden);
	}
}

void CCustomDetector::OnMoveToRuck(const SInvItemPlace& prev)
{
    inherited::OnMoveToRuck(prev);
    if (prev.type == eItemPlaceSlot)
    {
        SwitchState(eHidden);
        g_player_hud->detach_item(this);
    }
    TurnDetectorInternal(false);
    StopCurrentAnimWithoutCallback();
}

void CCustomDetector::OnMoveToSlot(const SInvItemPlace& prev) { inherited::OnMoveToSlot(prev); }
void CCustomDetector::TurnDetectorInternal(bool b)
{
    m_bWorking = b;
    if (b && m_ui == NULL)
    {
        CreateUI();
    }
    else
    {
        //.		xr_delete			(m_ui);
    }

    UpdateNightVisionMode(b);
}

#include "game_base_space.h"
void CCustomDetector::UpdateNightVisionMode(bool b_on) {}
bool CAfList::feel_touch_contact(IGameObject* O)
{
    TypesMapIt it = m_TypesMap.find(O->cNameSect());

    bool res = (it != m_TypesMap.end());
    if (res)
    {
        CArtefact* pAf = smart_cast<CArtefact*>(O);

        if (pAf->GetAfRank() > m_af_rank)
            res = false;
    }
    return res;
}

// net1271 (G4.8): компонент `detector` - фасад (данные в классе), блюпринт `detector.*`
void CCustomDetector::add_own_components(gameplay::component_list& list)
{
    inherited::add_own_components(list);
    auto* c = xr_new<gameplay::detector_component>(*this);
    c->data() = *m_det; // net1284 (G4.14): данные - в компоненте
    m_det = &c->data();
    list.add(c);
}

void CCustomDetector::apply_detector_blueprint()
{
    const gameplay::component_list* list = components();
    if (!list || !list->blueprint().size())
        return;
    const shared_str& bp = list->blueprint();
    m_det->af_radius = pSettings->read_if_exists<float>(bp, "detector.af_radius", m_det->af_radius);
    m_det->af_vis_radius = pSettings->read_if_exists<float>(bp, "detector.af_vis_radius", m_det->af_vis_radius);
    m_det->decay_rate = pSettings->read_if_exists<float>(bp, "detector.decay_rate", m_det->decay_rate);
    Msg("net1271 detector [%s] blueprint [%s]: af_radius %.1f af_vis_radius %.1f", cNameSect().c_str(), bp.c_str(),
        m_det->af_radius, m_det->af_vis_radius);
}
